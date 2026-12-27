#include "YM2604_OPS2.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>

namespace tx802 {

std::array<uint16_t, 256> YM2604_OPS2::sLogSin_{};
std::array<uint16_t, 256> YM2604_OPS2::sExpTable_{};
std::array<double, 4097> YM2604_OPS2::sExp2Frac_{};
std::array<double, 28> YM2604_OPS2::sPow2Shift_{};
std::array<double, 64> YM2604_OPS2::sEgRateLut_{};
std::array<double, 256> YM2604_OPS2::sVolAttenLut_{};
std::array<uint8_t, 256> YM2604_OPS2::sAmAttenLut_{};
std::array<uint8_t, 64> YM2604_OPS2::sLfoSin64_{};

// XB223 IC11 timer tick: E-clock 9.4265MHz/4, OCR1=$2FDE (12254) -> 192.31475 Hz.
// Relative to OPS2 NATIVE_RATE (9.4265MHz/192): (192 / (4 * 12254)) = 48 / 12254 ticks/sample.
constexpr double kLfoTickPerSample = 48.0 / 12254.0;

void YM2604_OPS2::initTables() {
    static std::once_flag once;
    std::call_once(once, [] {
        constexpr double kPi = 3.14159265358979323846;
        // Exact 256-entry quarter-wave logsin table (256 counts = 6 dB = 1 bit shift)
        for (int i = 0; i < 256; ++i) {
            double s = std::sin(((i + 0.5) / 256.0) * (kPi * 0.5));
            double logVal = -std::log2(s) * 256.0;
            sLogSin_[i] = static_cast<uint16_t>(std::round(logVal));
        }
        // Exact 256-entry exp table: round((2^((255-i)/256) - 1) * 1024) -> 11-bit mantissa [1024..2047]
        for (int i = 0; i < 256; ++i) {
            double e = std::pow(2.0, (255 - i) / 256.0) * 1024.0;
            sExpTable_[i] = static_cast<uint16_t>(std::round(e));
        }
        for (int i = 0; i <= 4096; ++i) {
            sExp2Frac_[i] = std::exp2(static_cast<double>(i) / 4096.0);
        }
        for (int i = 0; i < 28; ++i) {
            sPow2Shift_[i] = std::ldexp(1.0, i - 4);
        }
        for (int r = 0; r < 64; ++r) {
            sEgRateLut_[r] = std::exp2((r - 44.0) * 0.25);
        }
        // YM3609 $101A attenuation law (verified from XB223 $E4F2): 1/32 oct (0.188 dB) per step, 255 = mute
        for (int a = 0; a < 255; ++a) {
            sVolAttenLut_[a] = std::exp2(-static_cast<double>(a) / 32.0);
        }
        sVolAttenLut_[255] = 0.0;
        // Clean-room XB223 $E4F2 AM table (within 1 LSB): linear depth x -> 1/32-octave attenuation, 255 = full depth
        for (int x = 0; x < 255; ++x) {
            sAmAttenLut_[x] = static_cast<uint8_t>(std::min(255.0, std::floor(-32.0 * std::log2((255.0 - x) / 256.0))));
        }
        sAmAttenLut_[255] = 255;
        // Clean-room quarter-wave 7-bit LFO sine table matching XB223 $E348-$E387 symmetry (within 1 LSB)
        for (int i = 0; i < 64; ++i) {
            double s = std::sin(((i + 0.5) / 128.0) * kPi) * 127.0;
            sLfoSin64_[i] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(s)), 0, 127));
        }
    });
}

int32_t YM2604_OPS2::lookupSinExp(uint32_t phase10, int32_t atten12) {
    if (atten12 >= 4096) return 0; // < -96 dB -> silent
    if (atten12 < 0) atten12 = 0;

    uint32_t quad = (phase10 >> 8) & 3;
    uint32_t idx = phase10 & 0xFF;
    if (quad & 1) idx = 255 - idx;

    int32_t totalLog = static_cast<int32_t>(sLogSin_[idx]) + atten12;
    int32_t shift = totalLog >> 8;
    if (shift >= 19) return 0;
    int32_t frac = totalLog & 0xFF;

    // 11-bit mantissa shifted left 7 -> 18-bit peak (~262144), preserving smooth -96 dB release tails
    int32_t mag = (static_cast<int32_t>(sExpTable_[frac]) << 7) >> shift;
    return (quad & 2) ? -mag : mag;
}

YM2604_OPS2::YM2604_OPS2() {
    initTables();
    reset();
}

void YM2604_OPS2::reset() {
    curCmd_ = 0;
    dataCount_ = 0;
    expectedData_ = 0;
    selectedTgParam_ = 0;
    selectedTgVoice_ = 0;
    selectedOp_ = 0;
    selectedVoice_ = 0;
    selectedAlgVoice_ = 0;

    for (int t = 0; t < NUM_TGS; ++t) {
        tgs_[t] = TgParams{};
        tgs_[t].groupMaster = static_cast<uint8_t>(t);
    }
    for (int v = 0; v < NUM_VOICES; ++v) {
        voices_[v] = Voice{};
    }
    mixLatch1_ = 0xFF;
    mixLatch2_ = 0xFF;
    resamplePhase_ = 0.0;
    std::memset(histL_, 0, sizeof(histL_));
    std::memset(histR_, 0, sizeof(histR_));
    std::memset(tgHist_, 0, sizeof(tgHist_));
    dcPrevInL_ = dcPrevOutL_ = 0.0f;
    dcPrevInR_ = dcPrevOutR_ = 0.0f;
    masterGainCur_ = -1.0f;
    masterGainLeft_ = 0;
    recon1_.reset();
    recon2_.reset();
    updateReconFilterCoeffs();
    tgPeak_.fill(0.0f);
    peakL_ = peakR_ = 0.0f;
    subCpuCommands_ = 0;
    keyOnCount_ = 0;
}

void YM2604_OPS2::setTgVolumeTrim(int tg0to7, float trim) {
    if (tg0to7 < 0 || tg0to7 >= NUM_TGS) return;
    tgVolumeTrim_[static_cast<size_t>(tg0to7)] = std::clamp(trim, 0.0f, 1.5f);
}

void YM2604_OPS2::setVintageDrift(float amount01) {
    vintageDrift_ = std::clamp(amount01, 0.0f, 1.0f);
}

void YM2604_OPS2::panicAllVoices() {
    for (auto& v : voices_) {
        v.active = false;
        v.keyDown = false;
        v.pegStage = 4;
        for (auto& op : v.ops) {
            op.envAtten = 4096.0;
            op.stage = 4;
            op.fbPrev1 = 0;
            op.fbPrev2 = 0;
        }
    }
    for (auto& tg : tgs_) tg.ledOn = false;
    std::memset(histL_, 0, sizeof(histL_));
    std::memset(histR_, 0, sizeof(histR_));
    std::memset(tgHist_, 0, sizeof(tgHist_));
    dcPrevInL_ = dcPrevOutL_ = dcPrevInR_ = dcPrevOutR_ = 0.0f;
    recon1_.reset();
    recon2_.reset();
    tgPeak_.fill(0.0f);
    peakL_ = peakR_ = 0.0f;
}

void YM2604_OPS2::updateReconFilterCoeffs() {
    // 4th-order Butterworth low-pass at native 49,096.354 Hz to suppress imaging/folding
    // when resampling down (e.g. 49.1 kHz -> 44.1 kHz).
    const double fc = std::clamp(std::min(19500.0, 0.43 * hostRate_), 3000.0, NATIVE_RATE * 0.44);
    const double w0 = 2.0 * 3.14159265358979323846 * fc / NATIVE_RATE;
    const double cw = std::cos(w0);
    const double sw = std::sin(w0);
    auto design = [&](Biquad& bq, double q) {
        const double alpha = sw / (2.0 * q);
        const double invA0 = 1.0 / (1.0 + alpha);
        bq.b0 = static_cast<float>(((1.0 - cw) * 0.5) * invA0);
        bq.b1 = static_cast<float>((1.0 - cw) * invA0);
        bq.b2 = bq.b0;
        bq.a1 = static_cast<float>((-2.0 * cw) * invA0);
        bq.a2 = static_cast<float>((1.0 - alpha) * invA0);
    };
    design(recon1_, 0.541196100146197); // 1 / (2 * cos(3*pi/8))
    design(recon2_, 1.3065629648763766); // 1 / (2 * cos(pi/8))
}

void YM2604_OPS2::setHostSampleRate(double sampleRate) {
    if (sampleRate > 8000.0 && sampleRate <= 384000.0) {
        if (hostRate_ != sampleRate) {
            hostRate_ = sampleRate;
            updateReconFilterCoeffs();
        }
    }
}

static int commandDataLength(uint8_t cmd) {
    if (cmd >= 0x28 && cmd <= 0x2F) return 1; // TG LED / status
    switch (cmd) {
        case 0x00: return 4; // Op EG R1..R4
        case 0x04: return 4; // Op EG L1..L4
        case 0x08: return 2; // Op Frequency (16-bit)
        case 0x0A: return 1; // Op Detune
        case 0x0B: return 1; // Op Carrier/AMS/KRS
        case 0x0E: return 1; // Select Op (0..5)
        case 0x0F: return 1; // Select TG & Osc Sync
        case 0x1E: return 1; // Select Voice for Alg/FB
        case 0x1F: return 1; // Algorithm & Feedback
        case 0x20: return 8; // TG Group Map (8 bytes)
        case 0x30: return 2; // LFO Speed
        case 0x32: return 2; // LFO Delay
        case 0x36: return 1; // LFO Multi
        case 0x38: return 1; // LFO PMD
        case 0x39: return 1; // LFO PMS
        case 0x3A: return 2; // TG Master Tune + Transpose
        case 0x40: return 1; // LFO Waveform
        case 0x41: return 1; // LFO AMD
        case 0x47: return 1; // Portamento Rate
        case 0x49: return 1; // Portamento Mode
        case 0x4A: return 1; // Sustain/Porta Switch
        case 0x4B: return 1; // Poly/Mono
        case 0x4C: return 1; // LFO Key Sync
        case 0x4D: return 1; // Portamento Glissando
        case 0x4F: return 1; // Select TG for TG params
        case 0x50: return 2; // Pitch Bend
        case 0x52: return 5; // Real-time Mod Depths
        case 0x57: return 2; // TG Output Volume
        case 0x5F: return 1; // Select TG for Voice params
        case 0x60: return 4; // Pitch EG Rates
        case 0x68: return 8; // Pitch EG Levels (4 x 16-bit)
        case 0x71: return -1; // Variable-length Voice Gate / Key-Off stream!
        case 0x72: return 1; // Select Voice (0..15)
        case 0x73: return 2; // Voice Target Pitch
        case 0x74: return 2; // Voice Start Pitch
        case 0x75: return 6; // Voice Op Levels (OP6..OP1)
        case 0x7B: return 2; // Voice Micro-Detune
        case 0x7D: return 2; // Voice Initial PEG Pitch
        case 0x7E: return 1; // Voice Release/Damp Flag
        case 0x7F: return 2; // Voice Reset
        case 0x80: return 0; // Poly key-on begin
        case 0x81: return -1; // Variable-length Voice Key-On stream!
        case 0x82: return 0; // Key-on commit
        case 0x83: return 0; // Mono/first key-on begin
        default:   return 0;
    }
}

void YM2604_OPS2::receiveSubCpuByte(bool isData, uint8_t value) {
    if (!isData) {
        // New command byte ($D753)
        curCmd_ = value;
        dataCount_ = 0;
        expectedData_ = commandDataLength(value);
        ++subCpuCommands_;
        if (expectedData_ == 0) {
            executeSubCpuCommand(curCmd_, nullptr, 0);
        }
        return;
    }

    // Data byte ($D75E)
    if (expectedData_ == -1) {
        // Variable-length stream commands ($71 = key-off/mute, $81 = key-on)
        executeSubCpuCommand(curCmd_, &value, 1);
        return;
    }

    if (expectedData_ > 0 && dataCount_ < 16) {
        dataBuf_[dataCount_++] = value;
        if (dataCount_ == expectedData_) {
            executeSubCpuCommand(curCmd_, dataBuf_, dataCount_);
            dataCount_ = 0;
        }
    }
}

void YM2604_OPS2::executeSubCpuCommand(uint8_t cmd, const uint8_t* d, int len) {
    if (cmd >= 0x28 && cmd <= 0x2F && len == 1) {
        int tg = cmd - 0x28;
        tgs_[tg].ledOn = (d[0] != 0);
        return;
    }

    switch (cmd) {
        case 0x00: { // Op EG R1..R4 (0..63)
            auto& op = tgs_[selectedTgVoice_].ops[selectedOp_];
            for (int i = 0; i < 4; ++i) op.egRate[i] = std::min<uint8_t>(63, d[i]);
            break;
        }
        case 0x04: { // Op EG L1..L4 (0..63 attenuation, 0=loudest, 63=silent)
            auto& op = tgs_[selectedTgVoice_].ops[selectedOp_];
            for (int i = 0; i < 4; ++i) op.egLevel[i] = std::min<uint8_t>(63, d[i]);
            break;
        }
        case 0x08: { // Op Frequency (16-bit)
            auto& op = tgs_[selectedTgVoice_].ops[selectedOp_];
            op.freqWord = static_cast<uint16_t>((d[0] << 8) | d[1]);
            break;
        }
        case 0x0A: { // Op Detune (signed -7..+7, encoded at $D2F6: det>=7 -> det-7, det<7 -> ~det)
            auto& op = tgs_[selectedTgVoice_].ops[selectedOp_];
            if (d[0] & 0x80) {
                int orig = static_cast<uint8_t>(~d[0]);
                op.detune = static_cast<int8_t>(std::clamp(orig - 7, -7, -1));
            } else {
                op.detune = static_cast<int8_t>(std::clamp<int>(d[0], 0, 7));
            }
            break;
        }
        case 0x0B: { // Op Carrier(bit6), AMS(bits5..3), KRS(bits2..0)
            auto& op = tgs_[selectedTgVoice_].ops[selectedOp_];
            op.isCarrier = (d[0] & 0x40) != 0;
            op.ams = (d[0] >> 3) & 0x07;
            op.krs = d[0] & 0x07;
            break;
        }
        case 0x0E: { // Select Operator (0..5: 0=OP6 .. 5=OP1)
            selectedOp_ = std::clamp<int>(d[0], 0, 5);
            break;
        }
        case 0x0F: { // Select TG (bits 2..0) & Osc Key Sync (bit 6 = sync ON, bit 7 = sync OFF)
            selectedTgVoice_ = d[0] & 0x07;
            tgs_[selectedTgVoice_].oscKeySync = (d[0] & 0x40) != 0;
            break;
        }
        case 0x1E: { // Select Voice (0..15) for Algorithm/Feedback
            selectedAlgVoice_ = d[0] & 0x0F;
            break;
        }
        case 0x1F: { // Algorithm (bits 7..3 = 0..31) & Feedback (bits 2..0 = 0..7)
            voices_[selectedAlgVoice_].algorithm = (d[0] >> 3) & 0x1F;
            voices_[selectedAlgVoice_].feedback = d[0] & 0x07;
            break;
        }
        case 0x20: { // TG Group Map (8 bytes: each TG -> its master TG 0..7)
            for (int i = 0; i < 8; ++i)
                tgs_[i].groupMaster = d[i] & 0x07;
            break;
        }
        case 0x30: tgs_[selectedTgParam_].lfoSpeed = static_cast<uint16_t>((d[0] << 8) | d[1]); break;
        case 0x32: tgs_[selectedTgParam_].lfoDelay = static_cast<uint16_t>((d[0] << 8) | d[1]); break;
        case 0x36: tgs_[selectedTgParam_].lfoMulti = d[0]; break;
        case 0x38: tgs_[selectedTgParam_].lfoPmd = d[0]; break;
        case 0x39: tgs_[selectedTgParam_].lfoPms = d[0]; break;
        case 0x3A: tgs_[selectedTgParam_].tgTune = static_cast<int16_t>((d[0] << 8) | d[1]); break;
        case 0x40: tgs_[selectedTgParam_].lfoWave = d[0]; break;
        case 0x41: tgs_[selectedTgParam_].lfoAmd = d[0]; break;
        case 0x47: tgs_[selectedTgParam_].portaRate = d[0]; break;
        case 0x49: tgs_[selectedTgParam_].portaMode = d[0]; break;
        case 0x4A: tgs_[selectedTgParam_].sustainPortaSw = d[0]; break;
        case 0x4B: tgs_[selectedTgParam_].monoMode = (d[0] & 1) != 0; break;
        case 0x4C: tgs_[selectedTgParam_].lfoKeySync = (d[0] & 1) != 0; break;
        case 0x4D: tgs_[selectedTgParam_].portaGliss = d[0]; break;
        case 0x4F: selectedTgParam_ = d[0] & 0x07; break;
        case 0x50: tgs_[selectedTgParam_].pitchBend = static_cast<int16_t>((d[0] << 8) | d[1]); break;
        case 0x52: { // Real-time modulation depths (Pitch, Amp, EG Bias, PitchBias16)
            auto& tg = tgs_[selectedTgParam_];
            tg.modPitch = d[0];
            tg.modAmp = d[1];
            tg.modEgBias = d[2];
            tg.ctrlPitchBias = static_cast<int16_t>((d[3] << 8) | d[4]);
            break;
        }
        case 0x57: { // TG Output Volume: d[0] = tg*2 + 1 (or tg*2), d[1] = inverse attenuation (0=0 dB, 255=silent)
            int tg = (d[0] >> 1) & 0x07;
            tgs_[tg].volumeAtten = d[1];
            break;
        }
        case 0x5F: {
            selectedTgVoice_ = d[0] & 0x07;
            selectedTgParam_ = d[0] & 0x07;
            break;
        }
        case 0x60: { // Pitch EG Rates for selectedVoice_
            auto& v = voices_[selectedVoice_];
            for (int i = 0; i < 4; ++i) v.pegRate[i] = d[i];
            break;
        }
        case 0x68: { // Pitch EG Levels (4 x signed 16-bit) for selectedVoice_
            auto& v = voices_[selectedVoice_];
            for (int i = 0; i < 4; ++i)
                v.pegLevel[i] = static_cast<int16_t>((d[i * 2] << 8) | d[i * 2 + 1]);
            break;
        }
        case 0x71: { // Voice Key-Off / Quick Damp: (voice << 2) | mode (0x42=KeyOff, 0x43=FastDamp)
            int voiceIdx = (d[0] >> 2) & 0x0F;
            uint8_t mode = d[0] & 0x03;
            if (mode == 0x02) triggerVoiceKeyOff(voiceIdx, false);
            else if (mode == 0x03) triggerVoiceKeyOff(voiceIdx, true);
            break;
        }
        case 0x72: selectedVoice_ = d[0] & 0x0F; break;
        case 0x73: { // Voice Target Pitch (16-bit unsigned log-pitch)
            voices_[selectedVoice_].targetPitch = static_cast<int32_t>((d[0] << 8) | d[1]);
            break;
        }
        case 0x74: { // Voice Immediate / Start Pitch
            voices_[selectedVoice_].currentPitch = static_cast<double>((d[0] << 8) | d[1]);
            break;
        }
        case 0x75: { // Per-voice Operator Note Attenuation (6 bytes: OP6..OP1)
            auto& v = voices_[selectedVoice_];
            for (int i = 0; i < 6; ++i) v.ops[i].noteAtten = d[i];
            break;
        }
        case 0x7B: { // Per-voice Micro-Detune (signed 16-bit)
            voices_[selectedVoice_].microDetune = static_cast<int16_t>((d[0] << 8) | d[1]);
            break;
        }
        case 0x7D: { // Initial Pitch EG pitch (we compute relative from pegLevel[3])
            // Note: firmware sends targetPitch + pegLevel[3] here; pegCurrent starts at pegLevel[3]
            voices_[selectedVoice_].pegCurrent = static_cast<double>(voices_[selectedVoice_].pegLevel[3]);
            break;
        }
        case 0x7E: { // Voice Release / Damp control
            if (d[0] == 0x04) {
                triggerVoiceKeyOff(selectedVoice_, false);
            }
            break;
        }
        case 0x7F: { // Voice Reset
            auto& v = voices_[selectedVoice_];
            v.active = false;
            v.keyDown = false;
            for (int i = 0; i < 6; ++i) {
                v.ops[i].envAtten = 4096.0;
                v.ops[i].stage = 4;
                v.ops[i].fbPrev1 = 0;
                v.ops[i].fbPrev2 = 0;
            }
            break;
        }
        case 0x81: { // Voice Key-On Trigger: (voice << 2) | 0x41
            int voiceIdx = (d[0] >> 2) & 0x0F;
            triggerVoiceKeyOn(voiceIdx);
            break;
        }
        case 0x80:
        case 0x82:
        case 0x83:
        default:
            break;
    }
}

void YM2604_OPS2::triggerVoiceKeyOn(int voiceIdx) {
    auto& v = voices_[voiceIdx];
    int tgIdx = voiceIdx >> 1;
    int masterTg = tgs_[tgIdx].groupMaster & 0x07;
    auto& tg = tgs_[tgIdx];
    auto& mtg = tgs_[masterTg];

    v.active = true;
    v.keyDown = true;
    ++keyOnCount_;

    // Pitch EG reset
    v.pegStage = 0;
    v.pegCurrent = static_cast<double>(v.pegLevel[3]);

    // LFO Key Sync & 2-stage delay reset (XB223 $E87F-$E8C1: instant threshold is $2600, phase resets to $7FFF)
    const bool instantLfo = (mtg.lfoDelay == 0x2600);
    double& lfoPhase = mtg.lfoMulti ? v.lfoPhase : mtg.lfoPhase;
    double& lfoDelay1 = mtg.lfoMulti ? v.lfoDelay1 : mtg.lfoDelay1;
    double& lfoDelay2 = mtg.lfoMulti ? v.lfoDelay2 : mtg.lfoDelay2;
    if (!instantLfo) {
        lfoDelay1 = 0.0;
        lfoDelay2 = 0.0;
    }
    if (mtg.lfoKeySync) {
        lfoPhase = static_cast<double>(0x7FFF) / 65536.0;
    }

    for (int i = 0; i < 6; ++i) {
        auto& os = v.ops[i];
        if (tg.oscKeySync) {
            os.phase = 0;
            os.fbPrev1 = 0;
            os.fbPrev2 = 0;
        }
        // Start from L4 level if idle, or continue smoothly from current level on retrigger (authentic DX7/YM3609)
        double l4Atten = (tg.ops[i].egLevel[3] >= 63) ? 4096.0 : static_cast<double>(tg.ops[i].egLevel[3]) * 64.0;
        if (os.stage >= 4)
            os.envAtten = std::min(4096.0, l4Atten);
        os.stage = 0;
    }
}

void YM2604_OPS2::triggerVoiceKeyOff(int voiceIdx, bool fastDamp) {
    auto& v = voices_[voiceIdx];
    v.keyDown = false;
    v.pegStage = 3;
    for (int i = 0; i < 6; ++i) {
        if (v.ops[i].stage < 4) {
            v.ops[i].stage = fastDamp ? 5 : 3;
        }
    }
}

void YM2604_OPS2::updateLfo(double& phase, double& delay1, double& delay2, uint8_t& sh,
                            int tgIdx, uint16_t speed, uint16_t delay, uint8_t wave,
                            int8_t& outRaw, uint8_t& outDelayHi) {
    static constexpr uint8_t kShSeeds[NUM_TGS] = {0x01, 0x03, 0x05, 0x07, 0x0B, 0x0D, 0x11, 0x13};

    // 2-stage LFO delay (XB223 $E2AC-$E2CB): Stage 1 dead delay ($1C), then Stage 2 linear ramp ($1E)
    if (delay == 0x2600) {
        delay1 = 1.0;
        delay2 = 1.0;
    } else {
        const double delayInc = (static_cast<double>(delay) / 65535.0) * kLfoTickPerSample;
        if (delay1 < 1.0) {
            delay1 = std::min(1.0, delay1 + delayInc);
        } else if (delay2 < 1.0) {
            delay2 = std::min(1.0, delay2 + delayInc);
        }
    }
    outDelayHi = static_cast<uint8_t>(std::min<uint32_t>(255u, static_cast<uint32_t>(delay2 * 65535.0) >> 8));

    // 16-bit phase accumulator advance; detect signed 16-bit overflow (0x7FFF -> 0x8000, i.e. crossing 0.5)
    const double oldPhase = phase;
    const double inc = (static_cast<double>(speed) / 65536.0) * kLfoTickPerSample;
    phase += inc;
    const bool crossedHalf = (oldPhase < 0.5 && phase >= 0.5);
    if (phase >= 1.0)
        phase -= 1.0;

    const uint16_t p16 = static_cast<uint16_t>(phase * 65536.0);
    const uint8_t a = static_cast<uint8_t>(p16 >> 8);
    const uint8_t w = (wave < 6) ? wave : 0; // XB223 $E2E3-$E2E7: wave >= 6 wraps to 0
    switch (w) {
        case 0: { // Triangle ($E2FD-$E307)
            uint8_t hi = static_cast<uint8_t>((p16 << 1) >> 8);
            if (p16 & 0x8000u) hi = static_cast<uint8_t>(~hi);
            outRaw = static_cast<int8_t>(static_cast<uint8_t>(hi + 0x80u));
            break;
        }
        case 1: // Saw Down ($E309-$E30A)
            outRaw = static_cast<int8_t>(static_cast<uint8_t>(~a));
            break;
        case 2: // Saw Up ($E30A)
            outRaw = static_cast<int8_t>(a);
            break;
        case 3: // Square ($E30C-$E312)
            outRaw = (a & 0x80u) ? static_cast<int8_t>(-128) : static_cast<int8_t>(127);
            break;
        case 4: { // Sine ($E314-$E328)
            uint8_t b = a & 0x3Fu;
            if (a & 0x40u) b ^= 0x3Fu;
            uint8_t m = sLfoSin64_[b];
            if (a & 0x80u) m = static_cast<uint8_t>(~m);
            outRaw = static_cast<int8_t>(m);
            break;
        }
        case 5: // Sample & Hold ($E32A-$E347): updates on 0x7FFF->0x8000 overflow with per-TG 8-bit LCG
            if (crossedHalf) {
                sh = static_cast<uint8_t>(sh * 0xB3u + kShSeeds[tgIdx & 7]);
            }
            outRaw = static_cast<int8_t>(sh);
            break;
    }
}

void YM2604_OPS2::renderNativeSample(float& outL, float& outR, float* tgOutOpt) {
    // 1. Advance shared TG LFOs
    for (int t = 0; t < NUM_TGS; ++t) {
        auto& tg = tgs_[t];
        updateLfo(tg.lfoPhase, tg.lfoDelay1, tg.lfoDelay2, tg.lfoSh, t,
                  tg.lfoSpeed, tg.lfoDelay, tg.lfoWave, tg.lfoLastRaw, tg.lfoDelayEnvHi);
    }

    // 2. Render all 16 voices into 8 TG stereo/mono buses
    std::array<double, NUM_TGS> tgSum{};
    tgSum.fill(0.0);

    for (int vIdx = 0; vIdx < NUM_VOICES; ++vIdx) {
        auto& v = voices_[vIdx];
        if (!v.active) continue;

        int tgIdx = vIdx >> 1;
        int masterTgIdx = tgs_[tgIdx].groupMaster & 0x07;
        const auto& tg = tgs_[tgIdx];
        const auto& mtg = tgs_[masterTgIdx];

        // Portamento slew (XB223 $E390-$E42B): each timer tick steps rate * ((|diff| >> 10) + 1), or rate * 3 with glissando
        if (mtg.portaRate == 0xFF || std::abs(v.currentPitch - v.targetPitch) < 0.5) {
            v.currentPitch = static_cast<double>(v.targetPitch);
        } else {
            const int stepFactor = (mtg.portaGliss != 0) ? 3 : (static_cast<int>(std::abs(v.currentPitch - v.targetPitch)) >> 10) + 1;
            double portaSpeed = mtg.portaRate * stepFactor * kLfoTickPerSample;
            if (v.currentPitch < v.targetPitch)
                v.currentPitch = std::min(static_cast<double>(v.targetPitch), v.currentPitch + portaSpeed);
            else
                v.currentPitch = std::max(static_cast<double>(v.targetPitch), v.currentPitch - portaSpeed);
        }

        double pitchNow = v.currentPitch;
        if (mtg.portaGliss != 0 && v.currentPitch != static_cast<double>(v.targetPitch)) {
            constexpr double kSemi = 4096.0 / 12.0;
            pitchNow = std::round(pitchNow / kSemi) * kSemi;
        }

        // Pitch EG advance (4 stages; stages 0..2 while keyDown, stage 3 on release).
        // XB223 $E644-$E6BA steps the raw rate byte per timer tick; 0xFF jumps to the level.
        if (v.pegStage < 4) {
            int st = v.pegStage;
            double target = static_cast<double>(v.pegLevel[st]);
            uint8_t pr = v.pegRate[st];
            if (pr == 0xFF) {
                v.pegCurrent = target;
                if (st < 2) v.pegStage++;
                else if (st == 3) v.pegStage = 4;
            } else {
                double step = pr * kLfoTickPerSample;
                if (v.pegCurrent < target) {
                    v.pegCurrent += step;
                    if (v.pegCurrent >= target) {
                        v.pegCurrent = target;
                        if (st < 2) v.pegStage++;
                        else if (st == 3) v.pegStage = 4;
                    }
                } else if (v.pegCurrent > target) {
                    v.pegCurrent -= step;
                    if (v.pegCurrent <= target) {
                        v.pegCurrent = target;
                        if (st < 2) v.pegStage++;
                        else if (st == 3) v.pegStage = 4;
                    }
                } else {
                    if (st < 2) v.pegStage++;
                    else if (st == 3) v.pegStage = 4;
                }
            }
        }

        // LFO undelayed raw sample + delay envelope high byte (shared master TG or voice-local if LFO Multi)
        int8_t lfoRaw = mtg.lfoLastRaw;
        uint8_t delayEnvHi = mtg.lfoDelayEnvHi;
        if (mtg.lfoMulti) {
            updateLfo(v.lfoPhase, v.lfoDelay1, v.lfoDelay2, v.lfoSh, masterTgIdx,
                      mtg.lfoSpeed, mtg.lfoDelay, mtg.lfoWave, lfoRaw, delayEnvHi);
        }

        // Total LFO Pitch Modulation (exact XB223 $E607-$E62E math -> 16384/oct * 0.25 = 4096/oct).
        // LFD gates ONLY lfoPmd; real-time modPitch ($52 d[0]) is added after delay gating.
        const uint32_t delayedPmd = (static_cast<uint32_t>(mtg.lfoPmd) * delayEnvHi) >> 8;
        const uint8_t totalPmd = static_cast<uint8_t>(std::min<uint32_t>(255u, delayedPmd + mtg.modPitch));
        const uint8_t absLfo = static_cast<uint8_t>((lfoRaw < 0) ? -static_cast<int>(lfoRaw) : static_cast<int>(lfoRaw));
        const uint8_t absSignedPms = static_cast<uint8_t>((static_cast<uint32_t>(absLfo) * mtg.lfoPms) >> 8);
        const int32_t pmProd = static_cast<int32_t>(static_cast<uint32_t>(absSignedPms) * totalPmd);
        const int32_t pitchMod16 = ((lfoRaw < 0) ? -pmProd : pmProd) >> 1;
        const double lfoPitchMod = static_cast<double>(pitchMod16) * 0.25;

        // Total LFO Amplitude Modulation + EG Bias (XB223 $E4B5-$E4E1: LFD gates ONLY lfoAmd, not modAmp $52 d[1]).
        // The firmware clamps the depth to 255 - bias, adds the bias, and maps the sum through the $E4F2 table.
        const uint32_t delayedAmd = (static_cast<uint32_t>(mtg.lfoAmd) * delayEnvHi) >> 8;
        const uint32_t amDepth = std::min<uint32_t>(255u, delayedAmd + mtg.modAmp);
        const uint32_t clampedDepth = std::min<uint32_t>(255u, amDepth + mtg.modEgBias) - mtg.modEgBias;
        const uint32_t amIndex = ((clampedDepth * static_cast<uint32_t>(127 - lfoRaw)) >> 8) + mtg.modEgBias;
        const double lfoAmpMod = sAmAttenLut_[amIndex] / 255.0; // 0 = no attenuation, 1 = full AMS depth

        // Effective base pitch for Ratio mode:
        // Verified from XB224 ROM:
        //   $62 Note Pitch, $3A TG Tune, and $68 Pitch EG ($9912: ADDD $C8,X) are all 4096 counts/octave (1.0x).
        //   $50 Pitch Bend ($88E0) is 16384 counts/octave (0.25x).
        //   $52 Ctrl Pitch Bias adds to the note pitch word unscaled (XB223 $E439).
        //   $7B Micro-Detune ($97BB) provides per-TG stereo chorus detuning.
        double driftCounts = 0.0;
        if (vintageDrift_ > 1.0e-4f) {
            static constexpr double kVoiceDrift[NUM_VOICES] = {
                -0.82, 0.65, -0.41, 0.93, -0.74, 0.52, -0.33, 0.87,
                 0.44, -0.91, 0.61, -0.56, 0.78, -0.29, 0.36, -0.68
            };
            driftCounts = kVoiceDrift[vIdx] * static_cast<double>(vintageDrift_) * 48.0; // up to ~14 cents
        }

        double basePitch = pitchNow
                         + static_cast<double>(mtg.tgTune)
                         + static_cast<double>(mtg.pitchBend) * 0.25
                         + static_cast<double>(mtg.ctrlPitchBias)
                         + v.pegCurrent
                         + static_cast<double>(v.microDetune) * 0.5
                         + lfoPitchMod
                         + driftCounts;

        // Key Rate Scaling note factor (0..31 across keyboard)
        int krsNote = std::clamp(static_cast<int>((v.targetPitch - 0x1000) / 1024), 0, 31);

        // 3. Step all 6 operator envelopes & compute effective log-attenuation (12-bit: 0..4096)
        std::array<int32_t, NUM_OPS> opAtten{};
        std::array<uint32_t, NUM_OPS> opPhase10{};
        bool anyCarrierAlive = false;

        for (int opIdx = 0; opIdx < NUM_OPS; ++opIdx) {
            const auto& opP = tg.ops[opIdx];
            auto& opS = v.ops[opIdx];

            // Advance EG
            if (opS.stage == 5) {
                // Fast voice-steal / forced damp (~6 ms)
                opS.envAtten += 14.0;
                if (opS.envAtten >= 4096.0) {
                    opS.envAtten = 4096.0;
                    opS.stage = 4;
                }
            } else if (opS.stage < 4) {
                int st = opS.stage;
                double targetAtten = static_cast<double>(opP.egLevel[st]) * 64.0;
                if (opP.egLevel[st] >= 63) targetAtten = 4096.0;

                int rate = static_cast<int>(opP.egRate[st]) + ((opP.krs * krsNote) >> 4);
                rate = std::clamp(rate, 0, 63);

                if (opS.envAtten > targetAtten) {
                    // Rising (decreasing attenuation) — Authentic YM3609/DX7 silicon behavior:
                    // 1) Immediate jump from silence (< -55.8 dB / atten > 2380) to 2380 so slow pads don't wait in dead silence
                    // 2) Convex exponential attack curve matching hardware DX7/TX802 timings across R1=0..99
                    if (rate >= 63) {
                        opS.envAtten = targetAtten;
                        if (st < 2) opS.stage++;
                        else if (st == 3) opS.stage = 4;
                    } else {
                        if (opS.envAtten > 2380.0 && targetAtten < 2380.0)
                            opS.envAtten = 2380.0;
                        double rb = sEgRateLut_[rate];
                        double step = rb * (0.28 + (opS.envAtten - targetAtten) * 0.0011);
                        opS.envAtten -= step;
                        if (opS.envAtten <= targetAtten) {
                            opS.envAtten = targetAtten;
                            if (st < 2) opS.stage++;
                            else if (st == 3) opS.stage = 4;
                        }
                    }
                } else if (opS.envAtten < targetAtten) {
                    // Falling (increasing attenuation) — linear in dB (= exponential amplitude decay)
                    double step = (rate >= 63) ? 4096.0 : (sEgRateLut_[rate] * 0.34);
                    opS.envAtten += step;
                    if (opS.envAtten >= targetAtten) {
                        opS.envAtten = targetAtten;
                        if (st < 2) opS.stage++;
                        else if (st == 3) opS.stage = 4;
                    }
                } else {
                    if (st < 2) opS.stage++;
                    else if (st == 3) opS.stage = 4;
                }
            }

            const bool carrierRisingInRelease = (opS.stage == 3 && opP.egLevel[3] < 60 && opS.envAtten > static_cast<double>(opP.egLevel[3]) * 64.0);
            if (opP.isCarrier && (opS.stage < 4 || opS.stage == 5) && (opS.envAtten < 4092.0 || carrierRisingInRelease) && opS.noteAtten < 0xFE) {
                anyCarrierAlive = true;
            }

            // Combine EG attenuation + per-voice note attenuation ($75: 0x04..0xFF -> 0..4096) + AMS LFO + EG Bias
            int32_t noteAtten12 = (opS.noteAtten >= 0xFE) ? 4096 : std::max(0, static_cast<int32_t>(opS.noteAtten) - 4) * 16;
            // Authentic exponential AMS depth table (AMS=1: ~5dB, AMS=2: ~11dB, AMS=3: ~25dB, up to AMS=7)
            static constexpr double kAmsScale[8] = {0.0, 220.0, 480.0, 1050.0, 1450.0, 1900.0, 2400.0, 3000.0};
            int32_t amsAtten12 = 0;
            if (opP.ams > 0) {
                double amsScale = kAmsScale[opP.ams & 7];
                amsAtten12 = static_cast<int32_t>(lfoAmpMod * amsScale);
            }
            opAtten[opIdx] = static_cast<int32_t>(opS.envAtten) + noteAtten12 + amsAtten12;

            // Compute exact YM2604 phase increment
            // Verified formula: f = (49096.354 / 2^17) * 2^(P / 4096)
            // With 24-bit phase accumulator: phaseInc = (f / 49096.354) * 2^24 = 2^(P / 4096 + 7)
            double opPWord;
            double detuneHzInc = 0.0;
            if (opP.freqWord & 1) {
                // Fixed-frequency mode
                opPWord = static_cast<double>(opP.freqWord & 0xFFFE) + static_cast<double>(opP.detune) * 2.0;
            } else {
                // Ratio mode + authentic operator detune (cents + subtle constant-Hz beating)
                opPWord = basePitch + static_cast<double>(opP.freqWord) + static_cast<double>(opP.detune) * 4.2;
                detuneHzInc = static_cast<double>(opP.detune) * (0.14 * 16777216.0 / NATIVE_RATE);
            }
            double x = std::clamp(opPWord * (1.0 / 4096.0) + 7.0, -4.0, 22.8);
            int xi = static_cast<int>(x);
            if (static_cast<double>(xi) > x) --xi;
            double xf = (x - static_cast<double>(xi)) * 4096.0;
            int idx = static_cast<int>(xf);
            double frac = xf - static_cast<double>(idx);
            double mant = sExp2Frac_[idx] + (sExp2Frac_[idx + 1] - sExp2Frac_[idx]) * frac;
            double incF = mant * sPow2Shift_[xi + 4] + detuneHzInc;
            if (incF < 0.0) incF = 0.0;
            opS.phase = (opS.phase + static_cast<uint32_t>(incF)) & 0xFFFFFFu;
            opPhase10[opIdx] = (opS.phase >> 14) & 0x3FFu;
        }

        if (!anyCarrierAlive && !v.keyDown) {
            v.active = false;
            continue;
        }

        // 4. Evaluate 6-operator FM graph for the active algorithm (0..31 -> Alg 1..32)
        // Exact YM2604 / DX7 modulation index calibration (with 16x sub-LSB lookupSinExp precision):
        // Nominal OL=99, KVS=0 sends noteAtten=$0F -> lookupSinExp peak = 162752 (10172 * 16).
        // (162752 * 13) >> 10 = 2066 in 10-bit phase (1024 = 2*pi) -> exact DX7 4*pi rad max modulation index!
        // Feedback: (avg * 13) >> (19 - fb) -> FB=7 gives pi rad, FB=6 gives 0.5*pi rad (classic crisp sawtooth).
        auto evalOp = [&](int idx, int32_t modIn) -> int32_t {
            int32_t modShift = (modIn * 13) >> 10;
            uint32_t ph = (opPhase10[idx] + static_cast<uint32_t>(modShift)) & 0x3FFu;
            return lookupSinExp(ph, opAtten[idx]);
        };

        auto evalFbOp = [&](int idx) -> int32_t {
            auto& os = v.ops[idx];
            int32_t fbMod = 0;
            if (v.feedback > 0) {
                // Authentic DX7 2-sample averaged feedback (prevents Nyquist oscillation!)
                // Exact YM21280/YM2604 calibration: FB=7 @ OL=99, KVS=0 -> pi rad (516 in 10-bit phase = rich musical sawtooth)
                int32_t avg = (os.fbPrev1 + os.fbPrev2) >> 1;
                fbMod = (avg * 13) >> (19 - v.feedback); // fb=7 -> >>12 (pi @ OL99), fb=6 -> >>13 (0.5*pi)
            }
            uint32_t ph = (opPhase10[idx] + static_cast<uint32_t>(fbMod)) & 0x3FFu;
            int32_t out = lookupSinExp(ph, opAtten[idx]);
            os.fbPrev2 = os.fbPrev1;
            os.fbPrev1 = out;
            return out;
        };

        // Note indexing: o[0]=OP6, o[1]=OP5, o[2]=OP4, o[3]=OP3, o[4]=OP2, o[5]=OP1
        int32_t o6 = 0, o5 = 0, o4 = 0, o3 = 0, o2 = 0, o1 = 0;
        int32_t carrierSum = 0;

        switch (v.algorithm & 31) {
            case 0: // Alg 1: [6(fb)->5->4->3] + [2->1]
                o6 = evalFbOp(0); o5 = evalOp(1, o6); o4 = evalOp(2, o5); o3 = evalOp(3, o4);
                o2 = evalOp(4, 0); o1 = evalOp(5, o2);
                carrierSum = o1 + o3;
                break;
            case 1: // Alg 2: [6->5->4->3] + [2(fb)->1]
                o6 = evalOp(0, 0); o5 = evalOp(1, o6); o4 = evalOp(2, o5); o3 = evalOp(3, o4);
                o2 = evalFbOp(4); o1 = evalOp(5, o2);
                carrierSum = o1 + o3;
                break;
            case 2: // Alg 3: [6(fb)->5->4] + [3->2->1]
                o6 = evalFbOp(0); o5 = evalOp(1, o6); o4 = evalOp(2, o5);
                o3 = evalOp(3, 0); o2 = evalOp(4, o3); o1 = evalOp(5, o2);
                carrierSum = o1 + o4;
                break;
            case 3: { // Alg 4: [6->5->4(fb->6)] + [3->2->1]
                int32_t fbMod = (v.feedback > 0) ? ((((v.ops[2].fbPrev1 + v.ops[2].fbPrev2) >> 1) * 13) >> (19 - v.feedback)) : 0;
                o6 = lookupSinExp((opPhase10[0] + static_cast<uint32_t>(fbMod)) & 0x3FFu, opAtten[0]);
                o5 = evalOp(1, o6); o4 = evalOp(2, o5);
                v.ops[2].fbPrev2 = v.ops[2].fbPrev1; v.ops[2].fbPrev1 = o4;
                o3 = evalOp(3, 0); o2 = evalOp(4, o3); o1 = evalOp(5, o2);
                carrierSum = o1 + o4;
                break;
            }
            case 4: // Alg 5: [6(fb)->5] + [4->3] + [2->1]
                o6 = evalFbOp(0); o5 = evalOp(1, o6);
                o4 = evalOp(2, 0); o3 = evalOp(3, o4);
                o2 = evalOp(4, 0); o1 = evalOp(5, o2);
                carrierSum = o1 + o3 + o5;
                break;
            case 5: { // Alg 6: [6->5(fb->6)] + [4->3] + [2->1]
                int32_t fbMod = (v.feedback > 0) ? ((((v.ops[1].fbPrev1 + v.ops[1].fbPrev2) >> 1) * 13) >> (19 - v.feedback)) : 0;
                o6 = lookupSinExp((opPhase10[0] + static_cast<uint32_t>(fbMod)) & 0x3FFu, opAtten[0]);
                o5 = evalOp(1, o6);
                v.ops[1].fbPrev2 = v.ops[1].fbPrev1; v.ops[1].fbPrev1 = o5;
                o4 = evalOp(2, 0); o3 = evalOp(3, o4);
                o2 = evalOp(4, 0); o1 = evalOp(5, o2);
                carrierSum = o1 + o3 + o5;
                break;
            }
            case 6: // Alg 7: [(6(fb)->5 + 4)->3] + [2->1]
                o6 = evalFbOp(0); o5 = evalOp(1, o6); o4 = evalOp(2, 0); o3 = evalOp(3, o5 + o4);
                o2 = evalOp(4, 0); o1 = evalOp(5, o2);
                carrierSum = o1 + o3;
                break;
            case 7: // Alg 8: [(6->5 + 4(fb))->3] + [2->1]
                o6 = evalOp(0, 0); o5 = evalOp(1, o6); o4 = evalFbOp(2); o3 = evalOp(3, o5 + o4);
                o2 = evalOp(4, 0); o1 = evalOp(5, o2);
                carrierSum = o1 + o3;
                break;
            case 8: // Alg 9: [(6->5 + 4)->3] + [2(fb)->1]
                o6 = evalOp(0, 0); o5 = evalOp(1, o6); o4 = evalOp(2, 0); o3 = evalOp(3, o5 + o4);
                o2 = evalFbOp(4); o1 = evalOp(5, o2);
                carrierSum = o1 + o3;
                break;
            case 9: // Alg 10: [(6+5)->4] + [3(fb)->2->1]
                o6 = evalOp(0, 0); o5 = evalOp(1, 0); o4 = evalOp(2, o6 + o5);
                o3 = evalFbOp(3); o2 = evalOp(4, o3); o1 = evalOp(5, o2);
                carrierSum = o1 + o4;
                break;
            case 10: // Alg 11: [(6(fb)+5)->4] + [3->2->1]
                o6 = evalFbOp(0); o5 = evalOp(1, 0); o4 = evalOp(2, o6 + o5);
                o3 = evalOp(3, 0); o2 = evalOp(4, o3); o1 = evalOp(5, o2);
                carrierSum = o1 + o4;
                break;
            case 11: // Alg 12: [(6+5+4)->3] + [2(fb)->1]
                o6 = evalOp(0, 0); o5 = evalOp(1, 0); o4 = evalOp(2, 0); o3 = evalOp(3, o6 + o5 + o4);
                o2 = evalFbOp(4); o1 = evalOp(5, o2);
                carrierSum = o1 + o3;
                break;
            case 12: // Alg 13: [(6(fb)+5+4)->3] + [2->1]
                o6 = evalFbOp(0); o5 = evalOp(1, 0); o4 = evalOp(2, 0); o3 = evalOp(3, o6 + o5 + o4);
                o2 = evalOp(4, 0); o1 = evalOp(5, o2);
                carrierSum = o1 + o3;
                break;
            case 13: // Alg 14: [(6(fb)+5)->4->3] + [2->1]
                o6 = evalFbOp(0); o5 = evalOp(1, 0); o4 = evalOp(2, o6 + o5); o3 = evalOp(3, o4);
                o2 = evalOp(4, 0); o1 = evalOp(5, o2);
                carrierSum = o1 + o3;
                break;
            case 14: // Alg 15: [(6+5)->4->3] + [2(fb)->1]
                o6 = evalOp(0, 0); o5 = evalOp(1, 0); o4 = evalOp(2, o6 + o5); o3 = evalOp(3, o4);
                o2 = evalFbOp(4); o1 = evalOp(5, o2);
                carrierSum = o1 + o3;
                break;
            case 15: // Alg 16: [6(fb)->5 + 4->3 + 2] -> 1
                o6 = evalFbOp(0); o5 = evalOp(1, o6);
                o4 = evalOp(2, 0); o3 = evalOp(3, o4);
                o2 = evalOp(4, 0);
                o1 = evalOp(5, o5 + o3 + o2);
                carrierSum = o1;
                break;
            case 16: // Alg 17: [6->5 + 4->3 + 2(fb)] -> 1
                o6 = evalOp(0, 0); o5 = evalOp(1, o6);
                o4 = evalOp(2, 0); o3 = evalOp(3, o4);
                o2 = evalFbOp(4);
                o1 = evalOp(5, o5 + o3 + o2);
                carrierSum = o1;
                break;
            case 17: // Alg 18: [6->5->4 + 3(fb) + 2] -> 1
                o6 = evalOp(0, 0); o5 = evalOp(1, o6); o4 = evalOp(2, o5);
                o3 = evalFbOp(3); o2 = evalOp(4, 0);
                o1 = evalOp(5, o4 + o3 + o2);
                carrierSum = o1;
                break;
            case 18: // Alg 19: [6(fb)->5, 6(fb)->4] + [3->2->1]
                o6 = evalFbOp(0); o5 = evalOp(1, o6); o4 = evalOp(2, o6);
                o3 = evalOp(3, 0); o2 = evalOp(4, o3); o1 = evalOp(5, o2);
                carrierSum = o1 + o4 + o5;
                break;
            case 19: // Alg 20: [(6+5)->4] + [3(fb)->2, 3(fb)->1]
                o6 = evalOp(0, 0); o5 = evalOp(1, 0); o4 = evalOp(2, o6 + o5);
                o3 = evalFbOp(3); o2 = evalOp(4, o3); o1 = evalOp(5, o3);
                carrierSum = o1 + o2 + o4;
                break;
            case 20: // Alg 21: [6->5, 6->4] + [3(fb)->2, 3(fb)->1]
                o6 = evalOp(0, 0); o5 = evalOp(1, o6); o4 = evalOp(2, o6);
                o3 = evalFbOp(3); o2 = evalOp(4, o3); o1 = evalOp(5, o3);
                carrierSum = o1 + o2 + o4 + o5;
                break;
            case 21: // Alg 22: [6(fb)->5,4,3] + [2->1]
                o6 = evalFbOp(0); o5 = evalOp(1, o6); o4 = evalOp(2, o6); o3 = evalOp(3, o6);
                o2 = evalOp(4, 0); o1 = evalOp(5, o2);
                carrierSum = o1 + o3 + o4 + o5;
                break;
            case 22: // Alg 23: [6(fb)->5,4] + [3->2] + 1
                o6 = evalFbOp(0); o5 = evalOp(1, o6); o4 = evalOp(2, o6);
                o3 = evalOp(3, 0); o2 = evalOp(4, o3); o1 = evalOp(5, 0);
                carrierSum = o1 + o2 + o4 + o5;
                break;
            case 23: // Alg 24: [6(fb)->5,4,3] + 2 + 1
                o6 = evalFbOp(0); o5 = evalOp(1, o6); o4 = evalOp(2, o6); o3 = evalOp(3, o6);
                o2 = evalOp(4, 0); o1 = evalOp(5, 0);
                carrierSum = o1 + o2 + o3 + o4 + o5;
                break;
            case 24: // Alg 25: [6(fb)->5,4] + 3 + 2 + 1
                o6 = evalFbOp(0); o5 = evalOp(1, o6); o4 = evalOp(2, o6);
                o3 = evalOp(3, 0); o2 = evalOp(4, 0); o1 = evalOp(5, 0);
                carrierSum = o1 + o2 + o3 + o4 + o5;
                break;
            case 25: // Alg 26: [(6(fb)+5)->4] + [3->2] + 1
                o6 = evalFbOp(0); o5 = evalOp(1, 0); o4 = evalOp(2, o6 + o5);
                o3 = evalOp(3, 0); o2 = evalOp(4, o3); o1 = evalOp(5, 0);
                carrierSum = o1 + o2 + o4;
                break;
            case 26: // Alg 27: [(6+5)->4] + [3(fb)->2] + 1
                o6 = evalOp(0, 0); o5 = evalOp(1, 0); o4 = evalOp(2, o6 + o5);
                o3 = evalFbOp(3); o2 = evalOp(4, o3); o1 = evalOp(5, 0);
                carrierSum = o1 + o2 + o4;
                break;
            case 27: // Alg 28: 6 + [5(fb)->4->3] + [2->1]
                o6 = evalOp(0, 0);
                o5 = evalFbOp(1); o4 = evalOp(2, o5); o3 = evalOp(3, o4);
                o2 = evalOp(4, 0); o1 = evalOp(5, o2);
                carrierSum = o1 + o3 + o6;
                break;
            case 28: // Alg 29: [6(fb)->5] + [4->3] + 2 + 1
                o6 = evalFbOp(0); o5 = evalOp(1, o6);
                o4 = evalOp(2, 0); o3 = evalOp(3, o4);
                o2 = evalOp(4, 0); o1 = evalOp(5, 0);
                carrierSum = o1 + o2 + o3 + o5;
                break;
            case 29: // Alg 30: 6 + [5(fb)->4->3] + 2 + 1
                o6 = evalOp(0, 0);
                o5 = evalFbOp(1); o4 = evalOp(2, o5); o3 = evalOp(3, o4);
                o2 = evalOp(4, 0); o1 = evalOp(5, 0);
                carrierSum = o1 + o2 + o3 + o6;
                break;
            case 30: // Alg 31: [6(fb)->5] + 4 + 3 + 2 + 1
                o6 = evalFbOp(0); o5 = evalOp(1, o6);
                o4 = evalOp(2, 0); o3 = evalOp(3, 0); o2 = evalOp(4, 0); o1 = evalOp(5, 0);
                carrierSum = o1 + o2 + o3 + o4 + o5;
                break;
            case 31: // Alg 32: 6(fb) + 5 + 4 + 3 + 2 + 1
                o6 = evalFbOp(0); o5 = evalOp(1, 0); o4 = evalOp(2, 0);
                o3 = evalOp(3, 0); o2 = evalOp(4, 0); o1 = evalOp(5, 0);
                carrierSum = o1 + o2 + o3 + o4 + o5 + o6;
                break;
        }

        // Balanced carrier-count output scaling so 1-carrier basses/leads punch alongside 3-carrier EPs & 6-carrier organs
        static constexpr double kAlgNorm[32] = {
            // 1..6: 2,2,2,2,3,3
            1.0/36000.0, 1.0/36000.0, 1.0/36000.0, 1.0/36000.0, 1.0/46000.0, 1.0/46000.0,
            // 7..15: 2 carriers each
            1.0/36000.0, 1.0/36000.0, 1.0/36000.0, 1.0/36000.0, 1.0/36000.0,
            1.0/36000.0, 1.0/36000.0, 1.0/36000.0, 1.0/36000.0,
            // 16..18: 1 carrier each
            1.0/26000.0, 1.0/26000.0, 1.0/26000.0,
            // 19..20: 3 carriers; 21..23: 4 carriers; 24..25: 5 carriers
            1.0/46000.0, 1.0/46000.0, 1.0/52000.0, 1.0/52000.0, 1.0/52000.0, 1.0/58000.0, 1.0/58000.0,
            // 26..28: 3 carriers; 29..30: 4 carriers; 31: 5 carriers; 32: 6 carriers
            1.0/46000.0, 1.0/46000.0, 1.0/46000.0, 1.0/52000.0, 1.0/52000.0, 1.0/58000.0, 1.0/64000.0
        };
        double voiceOut = static_cast<double>(carrierSum) * (kAlgNorm[v.algorithm & 31] * 0.0625);
        tgSum[tgIdx] += voiceOut;
    }

    // 5. Burr-Brown PCM54HP 16-bit DAC quantization per TG + $1C00/$1E00 Mix Bus I/II analog crossbar
    double mixI = 0.0;
    double mixII = 0.0;
    // Slew TG trims and width by at most their full 0-1.5 range per 5 ms (245 samples) to avoid block-rate zipper steps.
    constexpr float kTrimSlew = 1.5f / 245.0f;

    for (int t = 0; t < NUM_TGS; ++t) {
        auto& trim = tgTrimCur_[static_cast<size_t>(t)];
        trim += std::clamp(tgVolumeTrim_[static_cast<size_t>(t)] - trim, -kTrimSlew, kTrimSlew);
        double gain = sVolAttenLut_[tgs_[t].volumeAtten] * static_cast<double>(trim);
        double tgSig = tgSum[t] * gain;

        // Authentic Burr-Brown PCM54HP 16-bit integer DAC stage
        if (authenticDac16_) {
            double clamped = std::clamp(tgSig, -1.0, 1.0);
            int32_t q16 = static_cast<int32_t>(std::lrint(clamped * 32767.0));
            tgSig = static_cast<double>(q16) * (1.0 / 32768.0);
        }

        if (tgOutOpt != nullptr)
            tgOutOpt[t] = static_cast<float>(std::clamp(tgSig, -1.5, 1.5));

        float absTg = static_cast<float>(std::abs(tgSig));
        if (absTg > tgPeak_[t]) tgPeak_[t] = absTg;

        // Active-LOW analog crossbar latches ($1C00 = Mix I Left, $1E00 = Mix II Right)
        bool toMixI = ((mixLatch1_ & (1u << t)) == 0);
        bool toMixII = ((mixLatch2_ & (1u << t)) == 0);
        if (toMixI && toMixII) {
            // Centered: -3 dB equal-power sum into both Mix I & II
            mixI += tgSig * 0.70710678;
            mixII += tgSig * 0.70710678;
        } else if (toMixI) {
            mixI += tgSig;
        } else if (toMixII) {
            mixII += tgSig;
        }
    }

    // Smooth masterGain over 5 ms (245 samples at native 49,096.354 Hz) to avoid block-rate zipper steps.
    constexpr int kMasterRampLen = 245;
    if (masterGainCur_ < 0.0f) {
        masterGainCur_ = masterGainTarget_ = masterGain_;
        masterGainLeft_ = 0;
    } else if (std::fabs(masterGain_ - masterGainTarget_) > 0.0f) {
        masterGainTarget_ = masterGain_;
        masterGainStep_ = (masterGainTarget_ - masterGainCur_) / static_cast<float>(kMasterRampLen);
        masterGainLeft_ = kMasterRampLen;
    }
    if (masterGainLeft_ > 0)
        masterGainCur_ = (--masterGainLeft_ > 0) ? (masterGainCur_ + masterGainStep_) : masterGainTarget_;

    // Apply stereo width & gentle analog output stage soft saturation
    double mid = 0.5 * (mixI + mixII);
    stereoWidthCur_ += std::clamp(stereoWidth_ - stereoWidthCur_, -kTrimSlew, kTrimSlew);
    double side = 0.5 * (mixI - mixII) * static_cast<double>(stereoWidthCur_);
    double l = (mid + side) * static_cast<double>(masterGainCur_) * 1.15;
    double r = (mid - side) * static_cast<double>(masterGainCur_) * 1.15;

    // Gentle analog op-amp headroom protection (transparent up to ~0.92, C^1 soft knee above: 0.08 * 12.5 = 1.0)
    auto softClip = [](double x) -> float {
        if (x > 0.92) return static_cast<float>(0.92 + 0.08 * std::tanh((x - 0.92) * 12.5));
        if (x < -0.92) return static_cast<float>(-0.92 + 0.08 * std::tanh((x + 0.92) * 12.5));
        return static_cast<float>(x);
    };

    float sl = softClip(l);
    float sr = softClip(r);

    // Subtle analog output DC blocker (5 Hz high-pass)
    float dcl = sl - dcPrevInL_ + 0.99935f * dcPrevOutL_;
    dcPrevInL_ = sl; dcPrevOutL_ = dcl;
    float dcr = sr - dcPrevInR_ + 0.99935f * dcPrevOutR_;
    dcPrevInR_ = sr; dcPrevOutR_ = dcr;

    // 4th-order Butterworth post-DAC reconstruction low-pass (suppresses foldback into host band)
    auto stepBq = [](Biquad& bq, float inL, float inR, float& oL, float& oR) {
        oL = bq.b0 * inL + bq.z1L;
        bq.z1L = bq.b1 * inL - bq.a1 * oL + bq.z2L;
        bq.z2L = bq.b2 * inL - bq.a2 * oL;
        oR = bq.b0 * inR + bq.z1R;
        bq.z1R = bq.b1 * inR - bq.a1 * oR + bq.z2R;
        bq.z2R = bq.b2 * inR - bq.a2 * oR;
    };
    float mL = 0.0f, mR = 0.0f;
    stepBq(recon1_, dcl, dcr, mL, mR);
    stepBq(recon2_, mL, mR, outL, outR);

    float al = std::abs(outL);
    float ar = std::abs(outR);
    if (al > peakL_) peakL_ = al;
    if (ar > peakR_) peakR_ = ar;
}

static inline float hermite4(float y0, float y1, float y2, float y3, float t) {
    float c0 = y1;
    float c1 = 0.5f * (y2 - y0);
    float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + c0;
}

void YM2604_OPS2::renderBlock(float* outL, float* outR, int numSamples) {
    renderBlockMulti(outL, outR, nullptr, numSamples);
}

void YM2604_OPS2::renderBlockMulti(float* outL, float* outR, float* const tgOut[NUM_TGS], int numSamples) {
    if (!outL || !outR || numSamples <= 0) return;
    bool anyTgOut = false;
    if (tgOut != nullptr) {
        for (int t = 0; t < NUM_TGS; ++t) {
            if (tgOut[t] != nullptr) {
                anyTgOut = true;
                break;
            }
        }
    }

    double ratio = NATIVE_RATE / hostRate_;
    for (int i = 0; i < numSamples; ++i) {
        while (resamplePhase_ >= 1.0) {
            float nl = 0.0f, nr = 0.0f;
            float nTg[NUM_TGS]{};
            renderNativeSample(nl, nr, anyTgOut ? nTg : nullptr);
            histL_[0] = histL_[1]; histL_[1] = histL_[2]; histL_[2] = histL_[3]; histL_[3] = nl;
            histR_[0] = histR_[1]; histR_[1] = histR_[2]; histR_[2] = histR_[3]; histR_[3] = nr;
            if (anyTgOut) {
                for (int t = 0; t < NUM_TGS; ++t) {
                    tgHist_[t][0] = tgHist_[t][1];
                    tgHist_[t][1] = tgHist_[t][2];
                    tgHist_[t][2] = tgHist_[t][3];
                    tgHist_[t][3] = nTg[t];
                }
            }
            resamplePhase_ -= 1.0;
        }
        float frac = static_cast<float>(resamplePhase_);
        outL[i] = hermite4(histL_[0], histL_[1], histL_[2], histL_[3], frac);
        outR[i] = hermite4(histR_[0], histR_[1], histR_[2], histR_[3], frac);
        if (anyTgOut) {
            for (int t = 0; t < NUM_TGS; ++t) {
                if (tgOut[t] != nullptr)
                    tgOut[t][i] = hermite4(tgHist_[t][0], tgHist_[t][1], tgHist_[t][2], tgHist_[t][3], frac);
            }
        }
        resamplePhase_ += ratio;
    }
    auto flushDn = [](float& v) { if (std::abs(v) < 1.0e-24f) v = 0.0f; };
    flushDn(dcPrevOutL_); flushDn(dcPrevOutR_);
    flushDn(recon1_.z1L); flushDn(recon1_.z2L); flushDn(recon1_.z1R); flushDn(recon1_.z2R);
    flushDn(recon2_.z1L); flushDn(recon2_.z2L); flushDn(recon2_.z1R); flushDn(recon2_.z2R);
}

YM2604_OPS2::Telemetry YM2604_OPS2::getTelemetry() const {
    Telemetry t{};
    t.tgPeak = tgPeak_;
    t.peakL = peakL_;
    t.peakR = peakR_;
    t.subCpuCommands = subCpuCommands_;
    t.keyOnCount = keyOnCount_;
    int total = 0;
    for (int i = 0; i < NUM_TGS; ++i) {
        int vCnt = (voices_[i * 2].active ? 1 : 0) + (voices_[i * 2 + 1].active ? 1 : 0);
        t.tgActiveVoices[i] = vCnt;
        t.tgLed[i] = tgs_[i].ledOn || (vCnt > 0);
        total += vCnt;
    }
    t.totalActiveVoices = total;
    return t;
}

bool YM2604_OPS2::hasActiveVoices() const noexcept {
    return std::any_of(voices_.begin(), voices_.end(), [](const Voice& v) { return v.active; });
}

void YM2604_OPS2::decayMeters(float factor) {
    for (auto& p : tgPeak_) p *= factor;
    peakL_ *= factor;
    peakR_ *= factor;
}

} // namespace tx802
