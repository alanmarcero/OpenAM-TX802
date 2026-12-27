#pragma once

#include <array>
#include <atomic>
#include <cstdint>

namespace tx802 {

// Hardware-level Sub-CPU (HD63C03YP) + YM3609 (EGM) + YM2604 (OPS2) +
// PCM54HP 16-bit DAC + $1C00/$1E00 Mix Bus I/II Crossbar.
// Decodes all 38 inter-CPU parallel port commands directly from the live
// TX802 XB224 Master OS ROM and renders 16-voice x 6-operator FM audio
// at the native 49,096.354 Hz OPS2 clock, resampled to the host sample rate.
class YM2604_OPS2 {
public:
    static constexpr double NATIVE_RATE = 9426500.0 / 192.0; // 49,096.354167 Hz
    static constexpr int NUM_TGS = 8;
    static constexpr int NUM_VOICES = 16;
    static constexpr int NUM_OPS = 6; // [0]=OP6 .. [5]=OP1

    YM2604_OPS2();

    void reset();
    void setHostSampleRate(double sampleRate);
    void setAuthenticDac16(bool enabled) { authenticDac16_ = enabled; }
    void setStereoWidth(float width) { stereoWidth_ = width; }
    void setMasterGain(float gain) { masterGain_ = gain; }
    void setTgVolumeTrim(int tg0to7, float trim);
    void setVintageDrift(float amount01);
    void panicAllVoices();

    // Called directly by TX802Board when HD63B03Y writes Port 6 ($17)
    // isData = (Port5 & 0x80) != 0 (0 = command $D753, 1 = data $D75E)
    void receiveSubCpuByte(bool isData, uint8_t value);

    // Hardware Mix Bus I ($1C00) and Mix Bus II ($1E00) active-low latches
    void setMixLatch1(uint8_t val) { mixLatch1_ = val; }
    void setMixLatch2(uint8_t val) { mixLatch2_ = val; }
    uint8_t mixLatch1() const { return mixLatch1_; }
    uint8_t mixLatch2() const { return mixLatch2_; }

    // Render `numSamples` stereo frames at host sample rate
    void renderBlock(float* outL, float* outR, int numSamples);
    // Render main stereo mix plus optional per-TG audio outputs (tgOut[0..7] may contain nullptr entries)
    void renderBlockMulti(float* outL, float* outR, float* const tgOut[NUM_TGS], int numSamples);

    // Live telemetry for UI meters & verification tests
    struct Telemetry {
        std::array<float, NUM_TGS> tgPeak{};
        std::array<bool, NUM_TGS> tgLed{};
        std::array<int, NUM_TGS> tgActiveVoices{};
        int totalActiveVoices = 0;
        float peakL = 0.0f;
        float peakR = 0.0f;
        uint64_t subCpuCommands = 0;
        uint64_t keyOnCount = 0;
    };
    Telemetry getTelemetry() const;
    bool hasActiveVoices() const noexcept;
    void decayMeters(float factor = 0.88f);

private:
    struct OpParams {
        std::array<uint8_t, 4> egRate{63, 40, 25, 40};  // 0..63
        std::array<uint8_t, 4> egLevel{0, 10, 63, 63};  // 0..63 attenuation (0=loudest, 63=silent)
        uint16_t freqWord = 0x232C; // bit0=0 Ratio, bit0=1 Fixed
        int8_t detune = 0;          // -7..+7
        uint8_t krs = 0;            // 0..7
        uint8_t ams = 0;            // 0..7
        bool isCarrier = false;
    };

    struct TgParams {
        std::array<OpParams, NUM_OPS> ops{};
        uint8_t groupMaster = 0;
        bool oscKeySync = true;
        uint16_t lfoSpeed = 0x0200;
        uint16_t lfoDelay = 0x2600;
        uint8_t lfoMulti = 0;
        uint8_t lfoPmd = 0;
        uint8_t lfoPms = 0;
        uint8_t lfoAmd = 0;
        uint8_t lfoWave = 0;
        bool lfoKeySync = false;
        int16_t tgTune = 0x1558;
        uint8_t portaRate = 0xFF;
        uint8_t portaMode = 0;
        uint8_t portaGliss = 0;
        uint8_t sustainPortaSw = 0x7F;
        bool monoMode = false;
        int16_t pitchBend = 0;
        uint8_t modPitch = 0;
        uint8_t modAmp = 0;
        uint8_t modEgBias = 0;
        int16_t ctrlPitchBias = 0;
        uint8_t volumeAtten = 0; // 0..255 inverse attenuation from $57 (0=0 dB, 255=silent)
        bool ledOn = false;

        // Shared TG LFO state (XB223 $1C, $1E, $20, $22, $23)
        double lfoPhase = 0.0;
        double lfoDelay1 = 1.0;       // Stage 1 dead-delay accumulator [0..1]
        double lfoDelay2 = 1.0;       // Stage 2 linear-ramp accumulator [0..1]
        uint8_t lfoSh = 0;            // 8-bit S&H LCG state
        int8_t lfoLastRaw = 0;        // Undelayed signed LFO output [-128..127]
        uint8_t lfoDelayEnvHi = 255;  // Delay ramp high byte [0..255]
    };

    struct OpState {
        uint32_t phase = 0;        // 24-bit phase accumulator (top 10 bits -> sine index)
        double envAtten = 4096.0;  // 0.0 = 0 dB loudest, 4096.0 = 96 dB silent
        int stage = 4;             // 0=R1, 1=R2, 2=R3, 3=R4(release), 4=idle, 5=fast damp
        uint8_t noteAtten = 0xFF;  // 0x04..0xFF from $75
        int32_t fbPrev1 = 0;
        int32_t fbPrev2 = 0;
    };

    struct Voice {
        uint8_t algorithm = 0;     // 0..31
        uint8_t feedback = 0;      // 0..7
        bool active = false;
        bool keyDown = false;
        int32_t targetPitch = 0x6AA8;
        double currentPitch = 0x6AA8;
        int16_t microDetune = 0;

        // Pitch EG
        std::array<uint8_t, 4> pegRate{255, 255, 255, 255};
        std::array<int16_t, 4> pegLevel{0, 0, 0, 0};
        double pegCurrent = 0.0;
        int pegStage = 4;

        // Voice-local LFO (for LFO Multi mode)
        double lfoPhase = 0.0;
        double lfoDelay1 = 1.0;
        double lfoDelay2 = 1.0;
        uint8_t lfoSh = 0;

        std::array<OpState, NUM_OPS> ops{};
    };

    void executeSubCpuCommand(uint8_t cmd, const uint8_t* data, int len);
    void triggerVoiceKeyOn(int voiceIdx);
    void triggerVoiceKeyOff(int voiceIdx, bool fastDamp);
    void renderNativeSample(float& outL, float& outR, float* tgOutOpt);
    static void updateLfo(double& phase, double& delay1, double& delay2, uint8_t& sh,
                          int tgIdx, uint16_t speed, uint16_t delay, uint8_t wave,
                          int8_t& outRaw, uint8_t& outDelayHi);

    static int32_t lookupSinExp(uint32_t phase10, int32_t atten12);
    static void initTables();
    void updateReconFilterCoeffs();

    struct Biquad {
        float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
        float z1L = 0.0f, z2L = 0.0f, z1R = 0.0f, z2R = 0.0f;
        void reset() { z1L = z2L = z1R = z2R = 0.0f; }
    };

    // Hardware lookup tables (256-entry quarter-wave logsin & exp + fast rate/exp2 LUTs)
    static std::array<uint16_t, 256> sLogSin_;
    static std::array<uint16_t, 256> sExpTable_;
    static std::array<double, 4097> sExp2Frac_;
    static std::array<double, 28> sPow2Shift_;
    static std::array<double, 64> sEgRateLut_;
    static std::array<double, 256> sVolAttenLut_;
    static std::array<uint8_t, 256> sAmAttenLut_;
    static std::array<uint8_t, 64> sLfoSin64_;

    // Sub-CPU protocol state machine
    uint8_t curCmd_ = 0;
    uint8_t dataBuf_[16]{};
    int dataCount_ = 0;
    int expectedData_ = 0;
    int selectedTgParam_ = 0;  // Set by $4F
    int selectedTgVoice_ = 0;  // Set by $5F / $0F
    int selectedOp_ = 0;       // Set by $0E
    int selectedVoice_ = 0;    // Set by $72
    int selectedAlgVoice_ = 0; // Set by $1E

    // Synth state
    std::array<TgParams, NUM_TGS> tgs_{};
    std::array<Voice, NUM_VOICES> voices_{};
    uint8_t mixLatch1_ = 0xFF; // Active-low Mix I (L)
    uint8_t mixLatch2_ = 0xFF; // Active-low Mix II (R)

    // Resampler (native 49,096.354 Hz -> host sample rate) with 4-point Hermite cubic
    double hostRate_ = 48000.0;
    double resamplePhase_ = 0.0;
    float histL_[4]{};
    float histR_[4]{};
    float tgHist_[NUM_TGS][4]{};
    // Subtle post-DAC analog reconstruction filter (4-pole Butterworth) + DC blocker
    float dcPrevInL_ = 0.0f, dcPrevOutL_ = 0.0f;
    float dcPrevInR_ = 0.0f, dcPrevOutR_ = 0.0f;
    Biquad recon1_{};
    Biquad recon2_{};

    bool authenticDac16_ = true;
    float stereoWidth_ = 1.0f;
    float masterGain_ = 1.0f;
    float masterGainCur_ = -1.0f;
    float masterGainTarget_ = 1.0f;
    float masterGainStep_ = 0.0f;
    int masterGainLeft_ = 0;
    float vintageDrift_ = 0.0f;
    std::array<float, NUM_TGS> tgVolumeTrim_{1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    std::array<float, NUM_TGS> tgTrimCur_{1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    float stereoWidthCur_ = 1.0f;

    // Telemetry
    mutable std::array<float, NUM_TGS> tgPeak_{};
    mutable float peakL_ = 0.0f;
    mutable float peakR_ = 0.0f;
    uint64_t subCpuCommands_ = 0;
    uint64_t keyOnCount_ = 0;
};

} // namespace tx802
