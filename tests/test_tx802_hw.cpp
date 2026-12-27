#include "../src/hw/TX802Board.h"
#include "../src/suite/SafetyLimiter.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <numeric>
#include <string>
#include <vector>

using namespace tx802;

static bool readFileBytes(const std::string& path, std::vector<uint8_t>& out) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) return false;
    auto sz = f.tellg();
    if (sz <= 0) return false;
    out.resize(static_cast<size_t>(sz));
    f.seekg(0);
    f.read(reinterpret_cast<char*>(out.data()), sz);
    return f.good();
}

// Measure dominant fundamental frequency via Goertzel/DFT scan around expected pitch
static double measureDominantFreq(const std::vector<float>& buf, double sampleRate, double fMin, double fMax, double stepHz = 0.25) {
    // Analyze middle steady portion (skip initial 50ms attack transient)
    size_t start = static_cast<size_t>(sampleRate * 0.05);
    size_t len = std::min<size_t>(buf.size() - start, static_cast<size_t>(sampleRate * 0.4));
    if (len < 1024) return 0.0;

    double bestFreq = 0.0;
    double bestMag = -1.0;
    constexpr double TWO_PI = 6.283185307179586;

    for (double f = fMin; f <= fMax; f += stepHz) {
        double w = TWO_PI * f / sampleRate;
        double cosW = std::cos(w);
        double sinW = std::sin(w);
        double re = 0.0, im = 0.0;
        double c = 1.0, s = 0.0;
        for (size_t i = 0; i < len; ++i) {
            // Hann window
            double win = 0.5 * (1.0 - std::cos(TWO_PI * static_cast<double>(i) / static_cast<double>(len)));
            double x = static_cast<double>(buf[start + i]) * win;
            re += x * c;
            im -= x * s;
            double nc = c * cosW - s * sinW;
            double ns = s * cosW + c * sinW;
            c = nc; s = ns;
        }
        double mag = re * re + im * im;
        if (mag > bestMag) {
            bestMag = mag;
            bestFreq = f;
        }
    }
    return bestFreq;
}

static bool testCpuIsa() {
    std::cout << "[1/6] Testing HD63B03Y CPU ISA (AIM/OIM/EIM/TIM, MUL, XGDX, ABX, 16-bit)...\n";
    HD63B03Y cpu;
    std::array<uint8_t, 65536> mem{};
    mem.fill(0);
    // Reset vector -> $8000
    mem[0xFFFE] = 0x80; mem[0xFFFF] = 0x00;

    // Small test program at $8000:
    // LDAA #$0F; LDAB #$05; MUL (D=75=$004B); XGDX (X=$004B); LDAB #$05; ABX (X=$0050)
    // LDAA #$AA; STAA $40; OIM #$05, $40 (-> $AF); AIM #$F0, $40 (-> $A0); EIM #$FF, $40 (-> $5F)
    // STX $42; BRA *
    uint8_t prog[] = {
        0x86, 0x0F,       // LDAA #$0F
        0xC6, 0x05,       // LDAB #$05
        0x3D,             // MUL -> D = $004B
        0x18,             // XGDX -> X = $004B
        0xC6, 0x05,       // LDAB #$05
        0x3A,             // ABX -> X = $0050
        0x86, 0xAA,       // LDAA #$AA
        0x97, 0x40,       // STAA $40
        0x72, 0x05, 0x40, // OIM #$05, $40 -> $AF
        0x71, 0xF0, 0x40, // AIM #$F0, $40 -> $A0
        0x75, 0xFF, 0x40, // EIM #$FF, $40 -> $5F
        0xDF, 0x42,       // STX $42
        0x20, 0xFE        // BRA *
    };
    for (size_t i = 0; i < sizeof(prog); ++i) mem[0x8000 + i] = prog[i];

    cpu.setBusCallbacks(
        [&](uint16_t a) { return mem[a]; },
        [&](uint16_t a, uint8_t v) { mem[a] = v; }
    );
    cpu.reset();
    cpu.runCycles(200);

    bool ok = (!cpu.trapped())
        && (cpu.X() == 0x0050)
        && (cpu.readInternalRam(0x40) == 0x5F)
        && (cpu.readInternalRam(0x42) == 0x00)
        && (cpu.readInternalRam(0x43) == 0x50);
    if (!ok) {
        std::cerr << "  FAIL: X=" << std::hex << cpu.X()
                  << " iram[40]=" << int(cpu.readInternalRam(0x40)) << std::dec << "\n";
        return false;
    }
    std::cout << "  PASS (X=$0050, IRAM[$40]=$5F, 0 traps)\n";
    return true;
}


static double measureZeroCrossFreq(const std::vector<float>& buf, size_t start, size_t count, double sampleRate) {
    if (start + count > buf.size() || count < 32) return 0.0;
    int first = -1;
    int last = -1;
    int crossings = 0;
    for (size_t i = start + 1; i < start + count; ++i) {
        if (buf[i - 1] <= 0.0f && buf[i] > 0.0f) {
            if (first < 0) first = static_cast<int>(i);
            last = static_cast<int>(i);
            ++crossings;
        }
    }
    if (crossings < 2 || last <= first) return 0.0;
    return sampleRate * static_cast<double>(crossings - 1) / static_cast<double>(last - first);
}

static bool testDspRegressions() {
    std::cout << "[1b/6] Testing DSP regressions (cmd $57, LFO depth/LFD/key-sync/S&H)...\n";
    constexpr double kSr = YM2604_OPS2::NATIVE_RATE;
    auto setupCarrier = [](YM2604_OPS2& s, int tg, uint8_t volAtten) {
        auto sc = [&](uint8_t c) { s.receiveSubCpuByte(false, c); };
        auto sd = [&](uint8_t d) { s.receiveSubCpuByte(true, d); };
        const uint8_t voiceIdx = static_cast<uint8_t>(tg * 2);
        s.setHostSampleRate(kSr);
        s.setMixLatch1(static_cast<uint8_t>(~(1u << tg)));
        s.setMixLatch2(static_cast<uint8_t>(~(1u << tg)));
        sc(0x5F); sd(static_cast<uint8_t>(tg));
        sc(0x0F); sd(static_cast<uint8_t>(0x40 | tg));
        sc(0x0E); sd(5);
        sc(0x00); sd(63); sd(63); sd(63); sd(63);
        sc(0x04); sd(0); sd(0); sd(0); sd(63);
        sc(0x08); sd(0x00); sd(0x00); // Ratio 1.0
        sc(0x0B); sd(0x40 | (7 << 3)); // Carrier, AMS=7
        sc(0x1E); sd(voiceIdx);
        sc(0x1F); sd(31 << 3); // Alg 32 (pure carrier)
        sc(0x57); sd(static_cast<uint8_t>(tg * 2 + 1)); sd(volAtten);
        sc(0x4F); sd(static_cast<uint8_t>(tg));
        sc(0x3A); sd(0x00); sd(0x00);
        sc(0x72); sd(voiceIdx);
        sc(0x73); sd(0xA3); sd(0x2C); // 440.0 Hz (0xA32C in 4096/oct with 0 tgTune)
        sc(0x74); sd(0xA3); sd(0x2C);
        sc(0x75); sd(255); sd(255); sd(255); sd(255); sd(255); sd(0x0F);
    };
    auto peakRange = [](const std::vector<float>& buf, size_t start, size_t count) {
        float pk = 0.0f;
        for (size_t i = start; i < start + count && i < buf.size(); ++i)
            pk = std::max(pk, std::abs(buf[i]));
        return pk;
    };
    auto send = [](YM2604_OPS2& s, uint8_t cmd, std::initializer_list<uint8_t> data) {
        s.receiveSubCpuByte(false, cmd);
        for (uint8_t b : data) s.receiveSubCpuByte(true, b);
    };

    // TX802-001: Built-in CompanionDataRom $6C00 polarity & OutVol=95/99 scaling + direct $57 gain law
    CompanionDataRom cdr;
    const uint8_t v0 = cdr.readBank(0, 0x0C00 + 0);
    const uint8_t v95 = cdr.readBank(0, 0x0C00 + 95);
    const uint8_t v99 = cdr.readBank(0, 0x0C00 + 99);
    const uint8_t v127 = cdr.readBank(0, 0x0C00 + 127);
    if (v0 != 255 || v95 != 20 || v99 != 17 || v127 != 0) {
        std::cerr << "  FAIL: CompanionDataRom $6C00 mismatch (v0=" << int(v0)
                  << " v95=" << int(v95) << " v99=" << int(v99) << " v127=" << int(v127) << ")\n";
        return false;
    }
    auto renderVolPeak = [&](uint8_t atten) {
        YM2604_OPS2 s;
        setupCarrier(s, 0, atten);
        send(s, 0x81, {0x00});
        std::vector<float> l(2048), r(2048);
        s.renderBlock(l.data(), r.data(), 2048);
        return peakRange(l, 512, 1536);
    };
    const float pk0 = renderVolPeak(0);
    const float pk17 = renderVolPeak(17);
    const float pk255 = renderVolPeak(255);
    const double db17 = 20.0 * std::log10(std::max(1e-9f, pk17 / std::max(1e-9f, pk0)));
    if (!(pk0 > 0.1f && pk255 == 0.0f && std::abs(db17 - (-3.20)) < 0.25)) {
        std::cerr << "  FAIL: cmd $57 attenuation law wrong (pk0=" << pk0 << " pk17=" << pk17
                  << " db17=" << db17 << " pk255=" << pk255 << ")\n";
        return false;
    }

    // TX802-002 (a) & TX802-003 (b): Square wave LKS=ON resets to $7FFF -> crosses to -128 on tick 1;
    // PMD=255, PMS=255 swings +11.77 / -11.86 semitones (~868.4 Hz / ~221.8 Hz around 440 Hz).
    {
        YM2604_OPS2 s;
        setupCarrier(s, 0, 0);
        send(s, 0x30, {0x16, 0x80}); // LFS=70 (~16.90 Hz -> half-cycle ~29.6 ms)
        send(s, 0x32, {0x26, 0x00}); // LFD=0 (instant)
        send(s, 0x38, {255});        // PMD=99
        send(s, 0x39, {255});        // PMS=7
        send(s, 0x40, {3});          // Square
        send(s, 0x4C, {1});          // LKS=ON
        send(s, 0x81, {0x00});
        const int n = static_cast<int>(kSr * 0.06);
        std::vector<float> l(static_cast<size_t>(n)), r(static_cast<size_t>(n));
        s.renderBlock(l.data(), r.data(), n);
        const double fLow = measureZeroCrossFreq(l, static_cast<size_t>(kSr * 0.004), static_cast<size_t>(kSr * 0.020), kSr);
        const double fHigh = measureZeroCrossFreq(l, static_cast<size_t>(kSr * 0.034), static_cast<size_t>(kSr * 0.020), kSr);
        if (fLow < 218.0 || fLow > 226.0 || fHigh < 855.0 || fHigh > 882.0) {
            std::cerr << "  FAIL: LFO PMD/PMS depth or LKS=$7FFF wrong (fLow=" << fLow
                      << " expected ~221.8, fHigh=" << fHigh << " expected ~868.4)\n";
            return false;
        }
    }

    // TX802-002 (b): LFD=99 (0x0080) must NOT delay modPitch or modAmp ($52), while gating lfoPmd/lfoAmd
    {
        auto runMod = [&](uint8_t lfoPmd, uint8_t lfoAmd, uint8_t modPitch, uint8_t modAmp) {
            YM2604_OPS2 s;
            setupCarrier(s, 0, 0);
            send(s, 0x30, {0x16, 0x80}); // 16.9 Hz
            send(s, 0x32, {0x00, 0x80}); // LFD=99 (2.662 s dead + 2.662 s ramp)
            send(s, 0x38, {lfoPmd});
            send(s, 0x41, {lfoAmd});
            send(s, 0x39, {255});        // PMS=7
            send(s, 0x40, {3});          // Square
            send(s, 0x4C, {1});          // LKS=ON
            send(s, 0x52, {modPitch, modAmp, 0, 0, 0});
            send(s, 0x81, {0x00});
            const int n = static_cast<int>(kSr * 0.06);
            std::vector<float> l(static_cast<size_t>(n)), r(static_cast<size_t>(n));
            s.renderBlock(l.data(), r.data(), n);
            return l;
        };
        const auto mp = runMod(0, 0, 255, 0);
        const double fLowMp = measureZeroCrossFreq(mp, static_cast<size_t>(kSr * 0.004), static_cast<size_t>(kSr * 0.020), kSr);
        const auto ma = runMod(0, 0, 0, 255);
        const float pkNegMa = peakRange(ma, static_cast<size_t>(kSr * 0.004), static_cast<size_t>(kSr * 0.020));
        const float pkPosMa = peakRange(ma, static_cast<size_t>(kSr * 0.034), static_cast<size_t>(kSr * 0.020));
        const auto gated = runMod(255, 255, 0, 0);
        const double fGated = measureZeroCrossFreq(gated, static_cast<size_t>(kSr * 0.004), static_cast<size_t>(kSr * 0.020), kSr);
        const float pkNegG = peakRange(gated, static_cast<size_t>(kSr * 0.004), static_cast<size_t>(kSr * 0.020));
        const float pkPosG = peakRange(gated, static_cast<size_t>(kSr * 0.034), static_cast<size_t>(kSr * 0.020));
        if (fLowMp < 218.0 || fLowMp > 226.0 || pkPosMa <= pkNegMa * 10.0f ||
            fGated < 432.0 || fGated > 448.0 || pkPosG > pkNegG * 1.1f) {
            std::cerr << "  FAIL: LFD modPitch/modAmp gating wrong (fLowMp=" << fLowMp
                      << " pkNegMa=" << pkNegMa << " pkPosMa=" << pkPosMa
                      << " fGated=" << fGated << " pkNegG=" << pkNegG << " pkPosG=" << pkPosG << ")\n";
            return false;
        }
    }

    // TX802-003 (a): 2-stage LFO delay at LFD=99 (0x0080): dead until ~2.662 s, ~half at 3.994 s, full at 5.325 s
    {
        YM2604_OPS2 s;
        setupCarrier(s, 0, 0);
        send(s, 0x30, {0x16, 0x80}); // 16.9 Hz (cycle ~59.16 ms)
        send(s, 0x32, {0x00, 0x80}); // LFD=99
        send(s, 0x38, {255});
        send(s, 0x39, {255});
        send(s, 0x40, {3});          // Square
        send(s, 0x4C, {1});          // LKS=ON
        send(s, 0x81, {0x00});
        // Render 5.5 s in 0.01 s chunks, tracking min frequency inside 65 ms windows around 2.55 s, 4.00 s, 5.45 s
        auto sampleMinFreq = [&](double targetSec) {
            const size_t win = static_cast<size_t>(kSr * 0.012);
            const size_t targetStart = static_cast<size_t>(kSr * targetSec);
            std::vector<float> buf(static_cast<size_t>(kSr * 0.08)), dummy(static_cast<size_t>(kSr * 0.08));
            s.renderBlock(buf.data(), dummy.data(), static_cast<int>(buf.size()));
            double minF = 1e9;
            for (size_t off = 0; off + win <= buf.size(); off += static_cast<size_t>(kSr * 0.005)) {
                double f = measureZeroCrossFreq(buf, off, win, kSr);
                if (f > 50.0) minF = std::min(minF, f);
            }
            (void)targetStart;
            return minF;
        };
        auto skipSec = [&](double sec) {
            int rem = static_cast<int>(kSr * sec);
            std::vector<float> l(4096), r(4096);
            while (rem > 0) {
                int chunk = std::min(rem, 4096);
                s.renderBlock(l.data(), r.data(), chunk);
                rem -= chunk;
            }
        };
        skipSec(2.50);
        const double fDead = sampleMinFreq(2.50);   // 2.50..2.58 s (< 2.662 s) -> ~440 Hz
        skipSec(1.37);
        const double fMid = sampleMinFreq(3.95);    // 3.95..4.03 s (~50% ramp) -> ~313 Hz
        skipSec(1.37);
        const double fFull = sampleMinFreq(5.40);   // 5.40..5.48 s (> 5.325 s) -> ~222 Hz
        if (fDead < 430.0 || fDead > 450.0 || fMid < 290.0 || fMid > 340.0 || fFull < 218.0 || fFull > 228.0) {
            std::cerr << "  FAIL: 2-stage LFO delay wrong (fDead=" << fDead
                      << " fMid=" << fMid << " fFull=" << fFull << ")\n";
            return false;
        }
    }

    // TX802-003 (c): S&H triggers on 0x7FFF->0x8000 overflow (not wrap) with per-TG 8-bit LCG seeds
    auto measureShSeq = [&](int tg) {
        YM2604_OPS2 s;
        setupCarrier(s, tg, 0);
        send(s, 0x30, {0x16, 0x80}); // 16.90 Hz (cycle 59.16 ms, half-cycle wrap 29.58 ms)
        send(s, 0x32, {0x26, 0x00});
        send(s, 0x38, {255});
        send(s, 0x39, {255});
        send(s, 0x40, {5});          // S&H
        send(s, 0x4C, {1});          // LKS=ON
        send(s, 0x81, {static_cast<uint8_t>((tg * 2) << 2)});
        const int n = static_cast<int>(kSr * 0.09);
        std::vector<float> l(static_cast<size_t>(n)), r(static_cast<size_t>(n));
        s.renderBlock(l.data(), r.data(), n);
        // Window 1: after initial Key-On crossing (t=4..24ms)
        // Window 2: after half-cycle wrap (t=34..54ms) -> MUST equal Window 1!
        // Window 3: after next 0x7FFF->0x8000 crossing (t=64..84ms) -> 2nd LCG byte!
        return std::array<double, 3>{
            measureZeroCrossFreq(l, static_cast<size_t>(kSr * 0.004), static_cast<size_t>(kSr * 0.020), kSr),
            measureZeroCrossFreq(l, static_cast<size_t>(kSr * 0.034), static_cast<size_t>(kSr * 0.020), kSr),
            measureZeroCrossFreq(l, static_cast<size_t>(kSr * 0.064), static_cast<size_t>(kSr * 0.020), kSr),
        };
    };
    const auto sh0 = measureShSeq(0); // seed 0x01: 0x01 (+1 -> 440.0 Hz), then 0xB4 (-76 -> 293.6 Hz)
    const auto sh1 = measureShSeq(1); // seed 0x03: 0x03 (+3 -> 444.8 Hz), then 0x1C (+28 -> 509.0 Hz)
    if (std::abs(sh0[0] - 440.0) > 4.0 || std::abs(sh0[1] - sh0[0]) > 4.0 || std::abs(sh0[2] - 293.6) > 4.0 ||
        std::abs(sh1[0] - 444.8) > 4.0 || std::abs(sh1[1] - sh1[0]) > 4.0 || std::abs(sh1[2] - 509.0) > 5.0) {
        std::cerr << "  FAIL: S&H overflow/LCG mismatch TG0=[" << sh0[0] << "," << sh0[1] << "," << sh0[2]
                  << "] TG1=[" << sh1[0] << "," << sh1[1] << "," << sh1[2] << "]\n";
        return false;
    }

    // Smooth release tail regression: soft-velocity carrier (noteAtten=0x2F) must fade smoothly through <-60 dB to <-95 dB with zero abrupt cliff
    {
        YM2604_OPS2 s;
        setupCarrier(s, 0, 0);
        s.setAuthenticDac16(false);
        send(s, 0x0E, {5});
        send(s, 0x00, {63, 63, 63, 38});
        send(s, 0x75, {255, 255, 255, 255, 255, 0x2F});
        send(s, 0x81, {0x00});
        constexpr int kWin = 480; // 10 ms @ 48 kHz
        std::vector<float> winL(kWin), winR(kWin);
        std::vector<float> holdL(kWin * 10), holdR(kWin * 10);
        s.renderBlock(holdL.data(), holdR.data(), kWin * 10);

        send(s, 0x71, {0x02});
        std::vector<double> windowsDb(80);
        std::generate(windowsDb.begin(), windowsDb.end(), [&] {
            s.renderBlock(winL.data(), winR.data(), kWin);
            const double sumSq = std::inner_product(winL.begin(), winL.end(), winL.begin(), 0.0)
                               + std::inner_product(winR.begin(), winR.end(), winR.begin(), 0.0);
            const double rms = std::sqrt(sumSq / static_cast<double>(2 * kWin));
            return 20.0 * std::log10(std::max(rms, 1.0e-9));
        });

        const auto cliffIt = std::adjacent_find(windowsDb.begin(), windowsDb.end(), [](double prev, double next) {
            return prev > -85.0 && (prev - next) > 12.0;
        });
        const auto spikeIt = std::adjacent_find(windowsDb.begin(), windowsDb.end(), [](double prev, double next) {
            return next > -90.0 && (next - prev) > 2.0;
        });
        const auto tailWindows = std::count_if(windowsDb.begin(), windowsDb.end(), [](double db) {
            return db < -60.0 && db > -88.0;
        });
        if (windowsDb.front() < -35.0 || windowsDb.back() > -95.0
            || cliffIt != windowsDb.end() || spikeIt != windowsDb.end() || tailWindows < 5) {
            std::cerr << "  FAIL: release tail not smooth (start=" << windowsDb.front()
                      << " end=" << windowsDb.back() << " tailWins=" << tailWindows << ")\n";
            return false;
        }
    }

    // LFO AM + EG bias follow XB223 $E4B5-$E4E1 and the $E4F2 log table (AMS 7 = 3000 counts = 70.55 dB):
    // bias 128 -> 32/255 depth, a square LFO trough at AMD 255 -> 224/255, bias 255 -> full depth on both LFO halves.
    {
        auto amPeaks = [&](uint8_t amd, uint8_t bias) {
            YM2604_OPS2 s;
            setupCarrier(s, 0, 0);
            s.setAuthenticDac16(false);
            send(s, 0x30, {0x16, 0x80}); // 16.9 Hz square, LKS: -128 for the first 29.6 ms, then +127
            send(s, 0x32, {0x26, 0x00});
            send(s, 0x40, {3});
            send(s, 0x4C, {1});
            send(s, 0x41, {amd});
            send(s, 0x52, {0, 0, bias, 0, 0});
            send(s, 0x81, {0x00});
            const int n = static_cast<int>(kSr * 0.06);
            std::vector<float> l(static_cast<size_t>(n)), r(static_cast<size_t>(n));
            s.renderBlock(l.data(), r.data(), n);
            return std::array<float, 2>{peakRange(l, static_cast<size_t>(kSr * 0.004), static_cast<size_t>(kSr * 0.020)),
                                        peakRange(l, static_cast<size_t>(kSr * 0.034), static_cast<size_t>(kSr * 0.020))};
        };
        const auto ref = amPeaks(0, 0);
        const auto bias128 = amPeaks(0, 128);
        const auto trough = amPeaks(255, 0);
        const auto fullBias = amPeaks(255, 255);
        auto relDb = [&](float pk) { return 20.0 * std::log10(std::max(1e-12f, pk) / ref[0]); };
        if (std::abs(relDb(bias128[0]) + 8.84) > 0.3 || std::abs(relDb(trough[0]) + 61.97) > 0.5
            || std::abs(relDb(fullBias[0]) + 70.55) > 0.5 || std::abs(relDb(fullBias[1]) + 70.55) > 0.5) {
            std::cerr << "  FAIL: AM/EG bias law wrong (bias128=" << relDb(bias128[0]) << " dB, trough=" << relDb(trough[0])
                      << " dB, bias255=" << relDb(fullBias[0]) << "/" << relDb(fullBias[1]) << " dB)\n";
            return false;
        }
    }

    // $6B00 rate table follows XB536, and porta/PEG step the rate byte per 192.3 Hz XB223 tick:
    // an octave glide at byte 39 (porta time 50) ends at 0.284 s, a PEG octave sweep at byte 79 (rate 70) at 0.270 s.
    {
        const int r0 = cdr.readBank(0, 0x0B00), r70 = cdr.readBank(0, 0x0B00 + 70);
        const int r90 = cdr.readBank(0, 0x0B00 + 90), r99 = cdr.readBank(0, 0x0B00 + 99);
        if (r0 != 1 || r70 != 79 || r90 != 171 || r99 != 255) {
            std::cerr << "  FAIL: CompanionDataRom $6B00 mismatch (R0=" << r0 << " R70=" << r70 << " R90=" << r90 << " R99=" << r99 << ")\n";
            return false;
        }
        auto sweepFreqs = [&](bool usePeg) {
            YM2604_OPS2 s;
            setupCarrier(s, 0, 0);
            if (usePeg) {
                send(s, 0x60, {79, 0xFF, 0xFF, 0xFF});
                send(s, 0x68, {0, 0, 0, 0, 0, 0, 0xF0, 0x00}); // starts one octave down
            } else {
                send(s, 0x47, {39});
                send(s, 0x74, {0x93, 0x2C}); // glides up from 220 Hz
            }
            send(s, 0x81, {0x00});
            const int n = static_cast<int>(kSr * 0.34);
            std::vector<float> l(static_cast<size_t>(n)), r(static_cast<size_t>(n));
            s.renderBlock(l.data(), r.data(), n);
            return std::array<double, 2>{measureZeroCrossFreq(l, static_cast<size_t>(kSr * 0.20), static_cast<size_t>(kSr * 0.04), kSr),
                                         measureZeroCrossFreq(l, static_cast<size_t>(kSr * 0.30), static_cast<size_t>(kSr * 0.04), kSr)};
        };
        for (bool usePeg : {false, true}) {
            const auto f = sweepFreqs(usePeg);
            if (f[0] > 430.0 || std::abs(f[1] - 440.0) > 2.0) {
                std::cerr << "  FAIL: " << (usePeg ? "PEG" : "portamento") << " octave sweep timing wrong (f@0.20-0.24 s="
                          << f[0] << " Hz, f@0.30-0.34 s=" << f[1] << " Hz)\n";
                return false;
            }
        }
    }

    // A TG trim or width step at a block boundary ramps: the first 8 samples stay within 1.1x of the unchanged level
    {
        auto stepRatio = [&](bool stepWidth) {
            YM2604_OPS2 a, b;
            for (auto* s : {&a, &b}) {
                setupCarrier(*s, 0, 0);
                s->setMixLatch2(0xFF); // TG 1 on Mix I only
                send(*s, 0x81, {0x00});
            }
            std::vector<float> la(2048), ra(2048), lb(2048), rb(2048);
            a.renderBlock(la.data(), ra.data(), 2048);
            b.renderBlock(lb.data(), rb.data(), 2048);
            if (stepWidth) b.setStereoWidth(0.0f);
            else b.setTgVolumeTrim(0, 0.0f);
            a.renderBlock(la.data(), ra.data(), 8);
            b.renderBlock(lb.data(), rb.data(), 8);
            double sumA = 0.0, sumB = 0.0;
            for (size_t i = 0; i < 8; ++i) {
                sumA += std::abs(la[i]);
                sumB += std::abs(lb[i]);
            }
            return sumB / sumA;
        };
        const double trimRatio = stepRatio(false), widthRatio = stepRatio(true);
        if (trimRatio < 1.0 / 1.1 || widthRatio < 1.0 / 1.1) {
            std::cerr << "  FAIL: TG trim and width steps must ramp (first 8 samples at " << trimRatio << " and "
                      << widthRatio << " of the unchanged level)\n";
            return false;
        }
    }

    // $52 pitch bias adds to the 4096/oct note pitch word unscaled (XB223 $E439): $0555 = +4 semitones
    {
        YM2604_OPS2 s;
        setupCarrier(s, 0, 0);
        send(s, 0x52, {0, 0, 0, 0x05, 0x55});
        send(s, 0x81, {0x00});
        const int n = static_cast<int>(kSr * 0.1);
        std::vector<float> l(static_cast<size_t>(n)), r(static_cast<size_t>(n));
        s.renderBlock(l.data(), r.data(), n);
        const double f = measureZeroCrossFreq(l, static_cast<size_t>(kSr * 0.02), static_cast<size_t>(kSr * 0.06), kSr);
        if (std::abs(f - 554.37) > 3.0) {
            std::cerr << "  FAIL: $52 pitch bias $0555 must raise 440 Hz by 4 semitones (f=" << f << ")\n";
            return false;
        }
    }

    // EG rate 0 (voice R 0-1) releases no faster than rate 1
    {
        auto releasePeak = [&](uint8_t rate) {
            YM2604_OPS2 s;
            setupCarrier(s, 0, 0);
            send(s, 0x00, {63, 63, 63, rate});
            send(s, 0x81, {0x00});
            const int n = static_cast<int>(kSr * 4.0);
            std::vector<float> l(static_cast<size_t>(n)), r(static_cast<size_t>(n));
            s.renderBlock(l.data(), r.data(), 2048);
            send(s, 0x71, {0x02});
            s.renderBlock(l.data(), r.data(), n);
            return peakRange(l, static_cast<size_t>(n) - 2048, 2048);
        };
        const float pk0 = releasePeak(0), pk1 = releasePeak(1);
        if (pk0 < pk1) {
            std::cerr << "  FAIL: EG rate 0 must release no faster than rate 1 (peak 4 s after key-off: rate 0 " << pk0
                      << ", rate 1 " << pk1 << ")\n";
            return false;
        }
    }

    std::cout << "  PASS (cmd $57 law, PMD/PMS ~23.6 st, LFD gating, 2-stage delay, LKS=$7FFF, S&H per-TG LCG, smooth -96 dB release)\n";
    return true;
}

static bool testSafetyLimiterSoftClipKnee() {
    std::cout << "[1c/6] Testing SafetyLimiter SoftClip knee...\n";
    suite::SafetyLimiter lim;
    lim.prepare(48000.0);
    std::vector<float> sine(4800);
    for (size_t i = 0; i < sine.size(); ++i)
        sine[i] = 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265358979 * 1000.0 * static_cast<double>(i) / 48000.0));
    auto quiet = sine;
    lim.process(quiet.data(), nullptr, static_cast<int>(quiet.size()));
    std::vector<float> loud(sine.size());
    std::transform(sine.begin(), sine.end(), loud.begin(), [](float x) { return 4.0f * x; });
    lim.process(loud.data(), nullptr, static_cast<int>(loud.size()));
    const float loudPeak = std::accumulate(loud.begin(), loud.end(), 0.0f, [](float m, float x) { return std::max(m, std::fabs(x)); });
    if (quiet != sine || loudPeak > 0.96605088f) {
        std::cerr << "  FAIL: SoftClip must pass a -6 dBFS sine unchanged and keep +6 dBFS under -0.3 dB (peak=" << loudPeak << ")\n";
        return false;
    }
    std::cout << "  PASS (-6 dBFS bit-identical, +6 dBFS peak " << loudPeak << ")\n";
    return true;
}

static bool testDualBoardRouting() {
    std::cout << "[1d/6] Testing DualBoardRouter (32-voice routing, Note Off ownership, sustain, mono, loudness parity)...\n";
    DualBoardRouter router;

    // 32 simultaneous polyphonic notes split evenly: 16 on board 0, 16 on board 1.
    std::array<int, 32> assigned{};
    for (int i = 0; i < 32; ++i)
        assigned[static_cast<size_t>(i)] = router.routeNoteOn(0, static_cast<uint8_t>(36 + i), false, 0, 0);
    if (router.heldCount(0) != 16 || router.heldCount(1) != 16) {
        std::cerr << "  FAIL: expected 16/16 held split, got " << router.heldCount(0) << "/" << router.heldCount(1) << "\n";
        return false;
    }

    // Every Note Off hits the exact board that received its Note On.
    for (int i = 0; i < 32; ++i) {
        const int owner = router.routeNoteOff(0, static_cast<uint8_t>(36 + i));
        if (owner != assigned[static_cast<size_t>(i)]) {
            std::cerr << "  FAIL: Note Off owner mismatch for note " << (36 + i) << "\n";
            return false;
        }
    }
    if (router.heldCount(0) != 0 || router.heldCount(1) != 0 || router.routeNoteOff(0, 60) != -1) {
        std::cerr << "  FAIL: held counts not cleared or orphan Note Off did not return -1\n";
        return false;
    }

    // Least-busy routing sends to the quieter board under uneven active voice load.
    const int balanced = router.routeNoteOn(0, 60, false, 6, 0);
    if (balanced != 1) {
        std::cerr << "  FAIL: least-busy routing expected board 1, got " << balanced << "\n";
        return false;
    }
    router.routeNoteOff(0, 60);

    // Sustain pedal balances 24 sequential NoteOn+NoteOff events 12/12 across both boards.
    router.reset();
    router.setSustain(0, true);
    for (int i = 0; i < 24; ++i) {
        const uint8_t note = static_cast<uint8_t>(48 + i);
        router.routeNoteOn(0, note, false, 0, 0);
        router.routeNoteOff(0, note);
    }
    if (router.sustainedCount(0) != 12 || router.sustainedCount(1) != 12) {
        std::cerr << "  FAIL: expected 12/12 sustained split, got " << router.sustainedCount(0) << "/" << router.sustainedCount(1) << "\n";
        return false;
    }
    router.setSustain(0, false);
    if (router.sustainedCount(0) != 0 || router.sustainedCount(1) != 0) {
        std::cerr << "  FAIL: sustain release did not clear sustained counts\n";
        return false;
    }

    // Mono mode keeps all notes on board 0; TX802Board::isChannelMono reflects edit buffer $AC.
    router.reset();
    for (int i = 0; i < 4; ++i) {
        if (router.routeNoteOn(0, static_cast<uint8_t>(48 + i), true, 0, 0) != 0) {
            std::cerr << "  FAIL: mono mode routed a note to board 1\n";
            return false;
        }
    }
    if (router.heldCount(0) != 4 || router.heldCount(1) != 0) {
        std::cerr << "  FAIL: mono mode held counts wrong\n";
        return false;
    }
    TX802Board monoBoard;
    if (monoBoard.isChannelMono(0, 60)) {
        std::cerr << "  FAIL: default factory board should be polyphonic on ch 0\n";
        return false;
    }
    auto monoSram = monoBoard.saveSramState();
    monoSram[0xAC] = 1;
    monoBoard.loadSramState(monoSram);
    if (!monoBoard.isChannelMono(0, 60)) {
        std::cerr << "  FAIL: setting TG 0 $AC=1 must report mono on ch 0\n";
        return false;
    }

    // Dual YM2604_OPS2: 32 simultaneous voices active and identical single-voice loudness vs 1 board.
    auto setupBoard = [](YM2604_OPS2& s) {
        auto send = [&](uint8_t cmd, std::initializer_list<uint8_t> d) {
            s.receiveSubCpuByte(false, cmd);
            for (uint8_t b : d) s.receiveSubCpuByte(true, b);
        };
        s.setHostSampleRate(48000.0);
        s.setMixLatch1(0x00);
        s.setMixLatch2(0x00);
        for (uint8_t tg = 0; tg < 8; ++tg) {
            send(0x5F, {tg});
            send(0x0F, {static_cast<uint8_t>(0x40u | tg)});
            send(0x0E, {5});
            send(0x00, {63, 63, 63, 40});
            send(0x04, {0, 0, 0, 63});
            send(0x08, {0, 0});
            send(0x0B, {0x40});
            send(0x57, {static_cast<uint8_t>(tg * 2 + 1), 17});
            send(0x4F, {tg});
            send(0x3A, {0, 0});
            for (uint8_t v = 0; v < 2; ++v) {
                const uint8_t vi = static_cast<uint8_t>(tg * 2 + v);
                send(0x1E, {vi});
                send(0x1F, {31 << 3});
            }
        }
    };
    auto triggerVoice = [](YM2604_OPS2& s, uint8_t vIdx, uint16_t pitch) {
        auto send = [&](uint8_t cmd, std::initializer_list<uint8_t> d) {
            s.receiveSubCpuByte(false, cmd);
            for (uint8_t b : d) s.receiveSubCpuByte(true, b);
        };
        send(0x72, {vIdx});
        send(0x73, {static_cast<uint8_t>(pitch >> 8), static_cast<uint8_t>(pitch & 0xFF)});
        send(0x74, {static_cast<uint8_t>(pitch >> 8), static_cast<uint8_t>(pitch & 0xFF)});
        send(0x75, {255, 255, 255, 255, 255, 0x0F});
        send(0x81, {static_cast<uint8_t>(vIdx << 2)});
    };

    YM2604_OPS2 singleBoard, stacked0, stacked1;
    setupBoard(singleBoard);
    setupBoard(stacked0);
    setupBoard(stacked1);
    triggerVoice(singleBoard, 0, 0xA32C);
    triggerVoice(stacked0, 0, 0xA32C);
    std::vector<float> sL(1024), sR(1024), b0L(1024), b0R(1024), b1L(1024), b1R(1024);
    singleBoard.renderBlock(sL.data(), sR.data(), 1024);
    stacked0.renderBlock(b0L.data(), b0R.data(), 1024);
    stacked1.renderBlock(b1L.data(), b1R.data(), 1024);
    float maxDiff = 0.0f;
    for (size_t i = 0; i < 1024; ++i)
        maxDiff = std::max(maxDiff, std::abs(sL[i] - (b0L[i] + b1L[i])));
    if (maxDiff > 1.0e-6f) {
        std::cerr << "  FAIL: single-voice loudness differs from 1 board (maxDiff=" << maxDiff << ")\n";
        return false;
    }
    for (uint8_t v = 0; v < 16; ++v) {
        triggerVoice(stacked0, v, static_cast<uint16_t>(0x9000 + v * 170));
        triggerVoice(stacked1, v, static_cast<uint16_t>(0x9080 + v * 170));
    }
    stacked0.renderBlock(b0L.data(), b0R.data(), 512);
    stacked1.renderBlock(b1L.data(), b1R.data(), 512);
    const int totalVoices = stacked0.getTelemetry().totalActiveVoices + stacked1.getTelemetry().totalActiveVoices;
    if (totalVoices != 32 || !stacked0.hasActiveVoices() || !stacked1.hasActiveVoices()) {
        std::cerr << "  FAIL: expected 32 active voices across 2 stacked boards, got " << totalVoices << "\n";
        return false;
    }

    std::cout << "  PASS (32-voice routing, Note Off ownership, sustain, mono, 0 dB single-voice parity)\n";
    return true;
}

int main(int argc, char** argv) {
    if (!testCpuIsa()) return 1;
    if (!testDspRegressions()) return 1;
    if (!testSafetyLimiterSoftClipKnee()) return 1;
    if (!testDualBoardRouting()) return 1;
    if (argc > 1 && std::string(argv[1]) == "--cpu-only") return 0;

    std::string romPath = (argc > 1)
        ? argv[1]
        : R"(C:\Users\Alan\.gemini\antigravity-cli\brain\1c165f84-c578-4b56-837e-cee5fa8fec53\scratch\rom\1.5\Yamaha TX802-1.5  XB224 IC6 27C256.bin)";

    std::vector<uint8_t> romBytes;
    if (!readFileBytes(romPath, romBytes)) {
        std::cerr << "ERROR: Could not read ROM file: " << romPath << "\n";
        return 2;
    }

    // [2/6] Boot real XB224 ROM in normal Performance mode
    std::cout << "[2/6] Booting real TX802 XB224 v1.5 ROM...\n";
    TX802Board board;
    if (!board.loadProgramRom(romBytes)) {
        std::cerr << "  FAIL: loadProgramRom rejected ROM!\n";
        return 3;
    }
    board.powerOn(false);

    std::string l0 = board.lcd().lineString(0);
    std::string l1 = board.lcd().lineString(1);
    std::cout << "  ROM Version: " << board.romVersionString() << "\n";
    std::cout << "  LCD Line 0 : |" << l0 << "|\n";
    std::cout << "  LCD Line 1 : |" << l1 << "|\n";
    std::cout << "  PC=$" << std::hex << board.cpu().PC()
              << " MixI=$" << int(board.synth().mixLatch1())
              << " MixII=$" << int(board.synth().mixLatch2())
              << std::dec << " SubCPU cmds=" << board.synth().getTelemetry().subCpuCommands << "\n";

    if (board.cpu().trapped()) {
        std::cerr << "  FAIL: CPU hit TRAP!\n";
        return 4;
    }
    if (l0.find("PERFORMANCE") == std::string::npos) {
        std::cerr << "  FAIL: Expected 'PERFORMANCE' on LCD line 0 after boot!\n";
        return 5;
    }
    if (board.synth().mixLatch1() == 0xFF && board.synth().mixLatch2() == 0xFF) {
        std::cerr << "  FAIL: Mix Bus I & II both muted after boot!\n";
        return 6;
    }
    std::cout << "  PASS (Real firmware booted cleanly, LCD active, Sub-CPU initialized, Mix I/II routed)\n";

    // [3/6] Test 8+9 Hardware Service Diagnostics & TEST-01 RAM (IC7, IC8, IC9)
    std::cout << "[3/6] Testing Hardware Diagnostics (hold 8+9 on boot -> TEST V1.5 & TEST-01 RAM)...\n";
    TX802Board diagBoard;
    diagBoard.loadProgramRom(romBytes);
    diagBoard.powerOn(true);
    std::string dl0 = diagBoard.lcd().lineString(0);
    std::string dl1 = diagBoard.lcd().lineString(1);
    std::cout << "  DIAG Line 0: |" << dl0 << "|\n";
    std::cout << "  DIAG Line 1: |" << dl1 << "|\n";
    if (dl0.find("TEST V1.5") == std::string::npos) {
        std::cerr << "  FAIL: Expected 'TEST V1.5' in diagnostic mode!\n";
        return 7;
    }
    // Wait for 8+9 release debounce, then press ENTER and give enough time for $DB8D + TEST-01 RAM (IC7-IC9)
    diagBoard.runMilliseconds(80.0);
    diagBoard.pressKey(PanelKey::Enter, 90);
    diagBoard.runMilliseconds(1800.0);
    uint8_t diagStep = diagBoard.cpu().readInternalRam(0x013E);
    uint8_t diagErr  = diagBoard.cpu().readInternalRam(0xC8);
    std::string ramL0 = diagBoard.lcd().lineString(0);
    std::string ramL1 = diagBoard.lcd().lineString(1);
    std::cout << "  After ENTER: testStep=$" << std::hex << int(diagStep)
              << " PC=$" << diagBoard.cpu().PC() << " lastKey=$" << int(diagBoard.cpu().readInternalRam(0x79))
              << " ramErr=$" << int(diagErr) << std::dec << "\n";
    std::cout << "  After ENTER Line 0: |" << ramL0 << "|\n";
    std::cout << "  After ENTER Line 1: |" << ramL1 << "|\n";
    if (diagBoard.cpu().trapped() || diagStep < 2 || diagErr != 0) {
        std::cerr << "  FAIL: RAM diagnostic did not pass IC7-IC9 (step=" << int(diagStep) << " err=" << int(diagErr) << ")!\n";
        return 8;
    }
    std::cout << "  PASS (TEST V1.5 service menu & 24 KB SRAM IC7-IC9 passed -> advanced to TEST-02 LCD)\n";

    // [4/6] Front-Panel Navigation across Modes & Performance Switching
    std::cout << "[4/6] Testing 32-key Front Panel Matrix (PS/VS/PE/V1/V2/SY/+1/-1)...\n";
    auto tapAndLog = [&](const char* label, PanelKey k) {
        board.pressKey(k, 50);
        board.runMilliseconds(120.0);
        std::cout << "  [" << label << "] L0: |" << board.lcd().lineString(0) << "|\n";
        std::cout << "           L1: |" << board.lcd().lineString(1) << "|\n";
    };
    tapAndLog("+1 Perf2", PanelKey::YesInc);
    uint8_t pAfterInc = board.currentPerformanceNumber();
    tapAndLog("-1 Perf1", PanelKey::NoDec);
    uint8_t pAfterDec = board.currentPerformanceNumber();
    tapAndLog("VoiceSel", PanelKey::VoiceSelect);
    tapAndLog("PerfEdit", PanelKey::PerfEdit);
    tapAndLog("VoiceEd1", PanelKey::VoiceEdit1);
    tapAndLog("VoiceEd2", PanelKey::VoiceEdit2);
    tapAndLog("SysSetup", PanelKey::SystemSetup);
    tapAndLog("PerfSel ", PanelKey::PerfSelect);

    if (board.cpu().trapped() || pAfterInc != 1 || pAfterDec != 0) {
        std::cerr << "  FAIL: Front panel navigation error (pInc=" << int(pAfterInc) << " pDec=" << int(pAfterDec) << ")\n";
        return 9;
    }
    std::cout << "  PASS (All front-panel modes & performance selection working via real firmware)\n";

    // [5/6] MIDI UART -> Sub-CPU -> YM2604 Audio Synthesis & Pitch Calibration Verification (A4 = 440.0 Hz!)
    std::cout << "[5/6] Testing MIDI UART -> YM2604 Audio & Pitch Calibration (A4 = 440.0 Hz)...\n";
    // Switch to Performance #13 (index 12: "E.PIANO 1 (16-VOX)" - single voice, zero detune, 16-voice poly!)
    // Actually let's use Performance #1 (Stereo E.Piano, Mix I=L, Mix II=R) first to verify stereo separation,
    // AND let's test A4 (MIDI 69) pitch on Performance #13 (zero detune)!
    constexpr double SR = 48000.0;
    constexpr int BLOCK = 256;

    // First: Stereo Layer Test on Performance #1 (C3 + E3 + G3 + B3 chord)
    board.sendMidiNoteOn(0, 60, 110);
    board.sendMidiNoteOn(0, 64, 105);
    board.sendMidiNoteOn(0, 67, 105);
    board.sendMidiNoteOn(0, 71, 100);

    std::vector<float> chordL(static_cast<size_t>(SR * 0.5), 0.0f);
    std::vector<float> chordR(static_cast<size_t>(SR * 0.5), 0.0f);
    for (size_t pos = 0; pos < chordL.size(); pos += BLOCK) {
        int n = static_cast<int>(std::min<size_t>(BLOCK, chordL.size() - pos));
        board.processAudio(chordL.data() + pos, chordR.data() + pos, n, SR);
    }

    double rmsL = 0, rmsR = 0, diffRms = 0;
    float maxAbs = 0;
    bool hasNan = false;
    for (size_t i = 0; i < chordL.size(); ++i) {
        if (!std::isfinite(chordL[i]) || !std::isfinite(chordR[i])) hasNan = true;
        rmsL += chordL[i] * chordL[i];
        rmsR += chordR[i] * chordR[i];
        double d = chordL[i] - chordR[i];
        diffRms += d * d;
        maxAbs = std::max(maxAbs, std::max(std::abs(chordL[i]), std::abs(chordR[i])));
    }
    rmsL = std::sqrt(rmsL / chordL.size());
    rmsR = std::sqrt(rmsR / chordR.size());
    diffRms = std::sqrt(diffRms / chordL.size());
    auto telem = board.synth().getTelemetry();
    std::cout << "  Chord RMS L=" << rmsL << " R=" << rmsR << " StereoDiff=" << diffRms
              << " Peak=" << maxAbs << " ActiveVoices=" << telem.totalActiveVoices
              << " KeyOns=" << telem.keyOnCount << "\n";

    auto sramDbg = board.saveSramState();
    std::cout << "  DBG: $46=" << std::hex << ((board.cpu().readInternalRam(0x46)<<8)|board.cpu().readInternalRam(0x47))
              << " $48=" << ((board.cpu().readInternalRam(0x48)<<8)|board.cpu().readInternalRam(0x49))
              << " $4B=" << int(board.cpu().readInternalRam(0x4B))
              << " $4C=" << int(board.cpu().readInternalRam(0x4C))
              << " $4D=" << int(board.cpu().readInternalRam(0x4D))
              << " $98=" << int(board.cpu().readInternalRam(0x98))
              << " $5663=" << int(sramDbg[0x5663-0x2000])
              << " $3880=" << int(sramDbg[0x3880-0x2000]) << "," << int(sramDbg[0x3884-0x2000])
              << " $5992=" << int(sramDbg[0x5992-0x2000]) << "," << int(sramDbg[0x5996-0x2000])
              << std::dec << "\n";
    if (hasNan || rmsL < 0.01 || rmsR < 0.01 || diffRms < 0.002 || telem.keyOnCount < 4) {
        std::cerr << "  FAIL: Stereo chord synthesis verification failed!\n";
        return 10;
    }

    // Release chord
    board.sendMidiNoteOff(0, 60);
    board.sendMidiNoteOff(0, 64);
    board.sendMidiNoteOff(0, 67);
    board.sendMidiNoteOff(0, 71);
    std::vector<float> tmpL(static_cast<size_t>(SR * 0.4)), tmpR(static_cast<size_t>(SR * 0.4));
    for (size_t pos = 0; pos < tmpL.size(); pos += BLOCK) {
        int n = static_cast<int>(std::min<size_t>(BLOCK, tmpL.size() - pos));
        board.processAudio(tmpL.data() + pos, tmpR.data() + pos, n, SR);
    }

    // Now test exact A4 (MIDI 69 = 440.00 Hz) pitch calibration on Performance 13 (16-voice zero-detune E.PIANO 1)
    for (int i = 0; i < 12; ++i) {
        board.pressKey(PanelKey::YesInc, 45);
        board.runMilliseconds(130.0);
    }
    uint8_t savedPerfNum = board.currentPerformanceNumber();
    std::cout << "  Pitch test perf #" << int(savedPerfNum + 1)
              << ": '" << board.currentPerformanceName() << "'\n";

    board.sendMidiNoteOn(0, 69, 110); // A4 = 440.00 Hz!
    std::vector<float> a4L(static_cast<size_t>(SR * 0.5)), a4R(static_cast<size_t>(SR * 0.5));
    for (size_t pos = 0; pos < a4L.size(); pos += BLOCK) {
        int n = static_cast<int>(std::min<size_t>(BLOCK, a4L.size() - pos));
        board.processAudio(a4L.data() + pos, a4R.data() + pos, n, SR);
    }
    double measuredA4 = measureDominantFreq(a4L, SR, 380.0, 500.0, 0.25);
    double centsErr = 1200.0 * std::log2(measuredA4 / 440.0);
    std::cout << "  Measured A4 (MIDI 69): " << measuredA4 << " Hz (error: " << centsErr << " cents)\n";
    if (std::abs(centsErr) > 15.0) {
        std::cerr << "  FAIL: A4 pitch calibration error exceeds 15 cents!\n";
        return 11;
    }

    // Also test C3 (MIDI 60 = 261.63 Hz)
    board.sendMidiNoteOff(0, 69);
    board.processAudio(tmpL.data(), tmpR.data(), static_cast<int>(SR * 0.25), SR);
    board.sendMidiNoteOn(0, 60, 110);
    std::vector<float> c3L(static_cast<size_t>(SR * 0.5)), c3R(static_cast<size_t>(SR * 0.5));
    for (size_t pos = 0; pos < c3L.size(); pos += BLOCK) {
        int n = static_cast<int>(std::min<size_t>(BLOCK, c3L.size() - pos));
        board.processAudio(c3L.data() + pos, c3R.data() + pos, n, SR);
    }
    double measuredC3 = measureDominantFreq(c3L, SR, 220.0, 300.0, 0.25);
    double c3Err = 1200.0 * std::log2(measuredC3 / 261.625565);
    std::cout << "  Measured C3 (MIDI 60): " << measuredC3 << " Hz (error: " << c3Err << " cents)\n";
    if (std::abs(c3Err) > 15.0) {
        std::cerr << "  FAIL: C3 pitch calibration error exceeds 15 cents!\n";
        return 12;
    }
    std::cout << "  PASS (Pitch calibration accurate within cents across octaves!)\n";

    // [5b] Verify Pitch Bend (+2 semitones on A4 -> B4 ~493.88 Hz) & 16-Voice Full Polyphony
    std::cout << "[5b] Testing Pitch Bend (+2 semitones -> B4) & 16-voice polyphony...\n";
    board.sendMidiNoteOff(0, 60);
    board.processAudio(tmpL.data(), tmpR.data(), static_cast<int>(SR * 0.2), SR);
    board.sendMidiPitchBend(0, 16383); // Full up (+2 semitones)
    board.sendMidiNoteOn(0, 69, 110);
    std::vector<float> pbL(static_cast<size_t>(SR * 0.5)), pbR(static_cast<size_t>(SR * 0.5));
    for (size_t pos = 0; pos < pbL.size(); pos += BLOCK) {
        int n = static_cast<int>(std::min<size_t>(BLOCK, pbL.size() - pos));
        board.processAudio(pbL.data() + pos, pbR.data() + pos, n, SR);
    }
    double measuredB4 = measureDominantFreq(pbL, SR, 450.0, 530.0, 0.25);
    double b4Err = 1200.0 * std::log2(measuredB4 / 493.8833);
    std::cout << "  Measured A4 + Full PB (+2st): " << measuredB4 << " Hz (error vs B4: " << b4Err << " cents)\n";
    board.sendMidiPitchBend(0, 8192); // Center
    board.sendMidiNoteOff(0, 69);
    if (std::abs(b4Err) > 25.0) {
        std::cerr << "  FAIL: Pitch Bend calibration off!\n";
        return 15;
    }

    // Switch to Perf #13 (16-voice single voice E.PIANO 1) and test 16 simultaneous notes!
    board.pressKey(PanelKey::PerfSelect, 40); board.runMilliseconds(80);
    board.pressKey(PanelKey::Key1, 40);       board.runMilliseconds(80);
    board.pressKey(PanelKey::Key3, 40);       board.runMilliseconds(80);
    board.pressKey(PanelKey::Enter, 45);      board.runMilliseconds(120);
    uint8_t polyPerf = board.currentPerformanceNumber();
    std::cout << "  Keypad direct select -> Perf #" << int(polyPerf + 1) << ": '" << board.currentPerformanceName() << "'\n";
    for (uint8_t n = 48; n < 64; ++n) board.sendMidiNoteOn(0, n, 100);
    for (size_t pos = 0; pos < tmpL.size(); pos += BLOCK) {
        int n = static_cast<int>(std::min<size_t>(BLOCK, tmpL.size() - pos));
        board.processAudio(tmpL.data() + pos, tmpR.data() + pos, n, SR);
    }
    auto polyTel = board.synth().getTelemetry();
    std::cout << "  16-note cluster ActiveVoices=" << polyTel.totalActiveVoices << "/16\n";
    if (polyPerf != 12 || polyTel.totalActiveVoices < 15) {
        std::cerr << "  FAIL: Keypad direct select or 16-voice polyphony failed!\n";
        return 16;
    }
    savedPerfNum = polyPerf;
    std::cout << "  PASS (Pitch bend accurate, keypad Perf #13 direct select works, 16-voice polyphony active!)\n";

    // [6/6] Battery-backed 24 KB SRAM State Save/Restore Test
    std::cout << "[6/6] Testing 24 KB SRAM state save & restore...\n";
    auto saved = board.saveSramState();
    TX802Board board2;
    board2.loadProgramRom(romBytes);
    if (!board2.loadSramState(saved)) {
        std::cerr << "  FAIL: loadSramState failed!\n";
        return 13;
    }
    board2.powerOn(false);
    if (board2.currentPerformanceNumber() != savedPerfNum) {
        std::cerr << "  FAIL: Restored performance mismatch: got " << int(board2.currentPerformanceNumber())
                  << " expected " << int(savedPerfNum) << "\n";
        return 14;
    }
    std::cout << "  PASS (Full 24 KB SRAM state persisted & rebooted on Performance #" << int(savedPerfNum + 1) << "!)\n";

    // [6b] DSP regressions: fastDamp ($71 0x43) ~6ms ramp & 49.1k->44.1k reconstruction filter anti-alias
    {
        YM2604_OPS2 s;
        s.setHostSampleRate(YM2604_OPS2::NATIVE_RATE);
        s.setMixLatch1(0xFE); s.setMixLatch2(0xFE);
        auto sc = [&](uint8_t c) { s.receiveSubCpuByte(false, c); };
        auto sd = [&](uint8_t d) { s.receiveSubCpuByte(true, d); };
        sc(0x5F); sd(0); sc(0x0F); sd(0x40); sc(0x0E); sd(5);
        sc(0x00); sd(63); sd(63); sd(63); sd(40);
        sc(0x04); sd(0); sd(0); sd(0); sd(63);
        sc(0x08); sd(0x23); sd(0x2C); sc(0x0B); sd(0x40);
        sc(0x1E); sd(0); sc(0x1F); sd(31 << 3); sc(0x57); sd(0); sd(0);
        sc(0x72); sd(0); sc(0x73); sd(0x6A); sd(0xA8); sc(0x74); sd(0x6A); sd(0xA8);
        sc(0x75); sd(255); sd(255); sd(255); sd(255); sd(255); sd(0x0F);
        sc(0x81); sd(0x41);
        std::vector<float> aL(512), aR(512);
        s.renderBlock(aL.data(), aR.data(), 512);
        sc(0x71); sd(0x43); // fastDamp
        s.renderBlock(aL.data(), aR.data(), 10);
        const int act10 = s.getTelemetry().totalActiveVoices;
        s.renderBlock(aL.data(), aR.data(), 500);
        const int act510 = s.getTelemetry().totalActiveVoices;
        if (act10 != 1 || act510 != 0) {
            std::cerr << "  FAIL: fastDamp ramp broken (act10=" << act10 << " act510=" << act510 << ")\n";
            return 17;
        }

        // 23.2 kHz fixed sine resampled 49.1k -> 44.1k must be attenuated below -35 dB
        s.reset();
        s.setHostSampleRate(44100.0);
        s.setMixLatch1(0xFE); s.setMixLatch2(0xFE);
        sc(0x5F); sd(0); sc(0x0F); sd(0x40); sc(0x0E); sd(5);
        sc(0x00); sd(63); sd(63); sd(63); sd(40);
        sc(0x04); sd(0); sd(0); sd(0); sd(63);
        sc(0x08); sd(0xFE); sd(0x9F); sc(0x0B); sd(0x40);
        sc(0x1E); sd(0); sc(0x1F); sd(31 << 3); sc(0x57); sd(0); sd(0);
        sc(0x72); sd(0); sc(0x75); sd(255); sd(255); sd(255); sd(255); sd(255); sd(0x0F);
        sc(0x81); sd(0x41);
        std::vector<float> rL(8192), rR(8192);
        s.renderBlock(rL.data(), rR.data(), 8192);
        double alSq = 0.0;
        for (size_t i = 1024; i < 8192; ++i) alSq += rL[i] * rL[i];
        double alDb = 20.0 * std::log10(std::sqrt(alSq / 7168.0) + 1e-18);
        if (alDb > -35.0) {
            std::cerr << "  FAIL: 23.2 kHz foldback too loud: " << alDb << " dB\n";
            return 18;
        }
        std::cout << "  PASS (fastDamp ramp active & 23.2 kHz foldback=" << alDb << " dB)\n";

        // Regression: LFO speed $30 = 0x1680 (LFS=70 -> ~16.86 Hz) & portamento glissando ($4D)
        s.reset();
        s.setHostSampleRate(YM2604_OPS2::NATIVE_RATE);
        s.setMixLatch1(0xFE); s.setMixLatch2(0xFE);
        sc(0x5F); sd(0); sc(0x0F); sd(0x40); sc(0x0E); sd(5);
        sc(0x00); sd(63); sd(63); sd(63); sd(63);
        sc(0x04); sd(0); sd(0); sd(0); sd(63);
        sc(0x08); sd(0x00); sd(0x00); sc(0x0B); sd(0x40 | (7 << 3));
        sc(0x1E); sd(0); sc(0x1F); sd(31 << 3); sc(0x57); sd(0); sd(0);
        sc(0x4F); sd(0); sc(0x3A); sd(0); sd(0);
        sc(0x30); sd(0x16); sd(0x80); sc(0x32); sd(0x26); sd(0x00); sc(0x40); sd(3); sc(0x41); sd(255);
        sc(0x72); sd(0); sc(0x73); sd(0xA6); sd(0x20); sc(0x74); sd(0xA6); sd(0x20);
        sc(0x75); sd(255); sd(255); sd(255); sd(255); sd(255); sd(0x0F);
        sc(0x81); sd(0x41);
        const int nSec = static_cast<int>(YM2604_OPS2::NATIVE_RATE);
        std::vector<float> lL(nSec), lR(nSec);
        s.renderBlock(lL.data(), lR.data(), nSec);
        int transitions = 0; bool prevHi = false;
        float maxPk = 0.0f;
        for (float v : lL) maxPk = std::max(maxPk, std::abs(v));
        for (int i = 0; i + 256 <= nSec; i += 256) {
            float pk = 0.0f; for (int k = 0; k < 256; ++k) pk = std::max(pk, std::abs(lL[size_t(i + k)]));
            bool hi = pk > maxPk * 0.5f;
            if (i > 0 && hi != prevHi) ++transitions;
            prevHi = hi;
        }
        const double lfoHz = transitions * 0.5;
        if (lfoHz < 14.0 || lfoHz > 20.0) {
            std::cerr << "  FAIL: LFO speed $30=0x1680 measured " << lfoHz << " Hz (expected ~16.9 Hz)\n";
            return 19;
        }
        auto renderGlide = [&](uint8_t gliss) {
            s.reset(); s.setHostSampleRate(48000.0); s.setMixLatch1(0xFE); s.setMixLatch2(0xFE);
            sc(0x5F); sd(0); sc(0x0F); sd(0x40); sc(0x0E); sd(5);
            sc(0x00); sd(63); sd(63); sd(63); sd(63); sc(0x04); sd(0); sd(0); sd(0); sd(63);
            sc(0x08); sd(0); sd(0); sc(0x0B); sd(0x40);
            sc(0x1E); sd(0); sc(0x1F); sd(31 << 3); sc(0x57); sd(0); sd(0);
            sc(0x4F); sd(0); sc(0x3A); sd(0); sd(0); sc(0x47); sd(80); sc(0x4D); sd(gliss);
            sc(0x72); sd(0); sc(0x74); sd(0x96); sd(0x20); sc(0x73); sd(0xA6); sd(0x20);
            sc(0x75); sd(255); sd(255); sd(255); sd(255); sd(255); sd(0x0F);
            sc(0x81); sd(0x41);
            std::vector<float> gL(12000), gR(12000);
            s.renderBlock(gL.data(), gR.data(), 12000);
            return gL;
        };
        auto gSmooth = renderGlide(0);
        auto gGliss = renderGlide(1);
        float maxGdiff = 0.0f;
        for (size_t i = 0; i < gSmooth.size(); ++i) maxGdiff = std::max(maxGdiff, std::abs(gSmooth[i] - gGliss[i]));
        if (maxGdiff < 0.02f) {
            std::cerr << "  FAIL: portamento glissando $4D had no effect (maxDiff=" << maxGdiff << ")\n";
            return 20;
        }
        std::cout << "  PASS (LFO $30=0x1680=" << lfoHz << " Hz, portaGliss diff=" << maxGdiff << ")\n";

        // Soft-clip knee at 0.92 must be C^1 continuous (slope 1.0 across knee, bounded < 1.0)
        auto peakForGain = [&](float mg) {
            s.reset(); s.setHostSampleRate(48000.0); s.setMixLatch1(0xFE); s.setMixLatch2(0xFE);
            s.setMasterGain(mg);
            sc(0x5F); sd(0); sc(0x0F); sd(0x40); sc(0x0E); sd(5);
            sc(0x00); sd(63); sd(63); sd(63); sd(63); sc(0x04); sd(0); sd(0); sd(0); sd(63);
            sc(0x08); sd(0); sd(0); sc(0x0B); sd(0x40);
            sc(0x1E); sd(0); sc(0x1F); sd(31 << 3); sc(0x57); sd(0); sd(0);
            sc(0x72); sd(0); sc(0x74); sd(0x96); sd(0x20); sc(0x73); sd(0x96); sd(0x20);
            sc(0x75); sd(255); sd(255); sd(255); sd(255); sd(255); sd(0x0F);
            sc(0x81); sd(0x41);
            std::vector<float> cL(2048), cR(2048);
            s.renderBlock(cL.data(), cR.data(), 2048);
            float pk = 0.0f;
            for (int i = 512; i < 2048; ++i) pk = std::max(pk, std::abs(cL[size_t(i)]));
            return pk;
        };
        const float pRef = peakForGain(1.0f);
        const float gAt090 = 0.90f / std::max(1e-6f, pRef);
        const float p090 = peakForGain(gAt090);
        const float p094 = peakForGain(gAt090 * (0.94f / 0.90f));
        const float p400 = peakForGain(gAt090 * (4.00f / 0.90f));
        const float slope = (p094 - p090) / 0.04f;
        // Post-clip 4th-order Butterworth reconstruction LPF adds ~5% Gibbs overshoot on heavily flattened peaks.
        if (!(p090 > 0.89f && p090 < 0.91f && slope > 0.95f && p400 < 1.15f)) {
            std::cerr << "  FAIL: softClip knee not C^1 (p090=" << p090 << " p094=" << p094
                      << " slope=" << slope << " p400=" << p400 << ")\n";
            return 21;
        }
        std::cout << "  PASS (softClip C^1 knee slope=" << slope << " p090=" << p090 << " p094=" << p094 << " p400=" << p400 << ")\n";

        // Wave 5D regression: rising release (L3=63 -> L4=38, above 2380 jump threshold) must stay alive and rise
        s.reset(); s.setHostSampleRate(48000.0); s.setMixLatch1(0xFE); s.setMixLatch2(0xFE); s.setMasterGain(1.0f);
        sc(0x5F); sd(0); sc(0x0F); sd(0x40); sc(0x0E); sd(5);
        sc(0x00); sd(63); sd(63); sd(63); sd(52); sc(0x04); sd(0); sd(63); sd(63); sd(38);
        sc(0x08); sd(0); sd(0); sc(0x0B); sd(0x40);
        sc(0x1E); sd(0); sc(0x1F); sd(31 << 3); sc(0x57); sd(0); sd(0);
        sc(0x72); sd(0); sc(0x74); sd(0x96); sd(0x20); sc(0x73); sd(0x96); sd(0x20);
        sc(0x75); sd(255); sd(255); sd(255); sd(255); sd(255); sd(0x04);
        sc(0x81); sd(0x00); // key on voice 0 (R1..R3=63, L3=63 -> immediately settles at 4096)
        std::vector<float> rrL(4096), rrR(4096);
        s.renderBlock(rrL.data(), rrR.data(), 2048);
        float prePk = 0.0f;
        for (int i = 1536; i < 2048; ++i) prePk = std::max(prePk, std::abs(rrL[size_t(i)]));
        sc(0x71); sd(0x02); // key off voice 0 -> stage 3 rising from 4096 -> 38*64=2432 (> 2380)
        s.renderBlock(rrL.data(), rrR.data(), 4096);
        float relPk = 0.0f;
        for (int i = 64; i < 4096; ++i) relPk = std::max(relPk, std::abs(rrL[size_t(i)]));
        if (!(prePk < 1e-4f && relPk > 1e-4f)) {
            std::cerr << "  FAIL: rising release L3=63->L4=38 died prematurely (prePk=" << prePk << " relPk=" << relPk << ")\n";
            return 22;
        }
        std::cout << "  PASS (rising release L3=63->L4=38 prePk=" << prePk << " relPk=" << relPk << ")\n";
    }

    // [6c] Real XB536 IC10 $6C00 parity & OutVol=0/95/99/127 verification (when path passed as argv[2])
    if (argc > 2) {
        std::vector<uint8_t> xb536Bytes;
        if (!readFileBytes(argv[2], xb536Bytes)) {
            std::cerr << "  FAIL: Could not read XB536 IC10 ROM: " << argv[2] << "\n";
            return 23;
        }
        TX802Board bBuiltIn, bReal;
        bBuiltIn.loadProgramRom(romBytes);
        bBuiltIn.powerOn(false);
        bReal.loadProgramRom(romBytes);
        if (!bReal.loadCompanionDataRom(xb536Bytes)) {
            std::cerr << "  FAIL: loadCompanionDataRom rejected XB536 IC10\n";
            return 24;
        }
        bReal.powerOn(false);
        // Verify $6C00 bytes and <= 0.5 dB parity across vol=0..127
        if (bReal.dataRom().readBank(0, 0x0C00 + 0) != 255 ||
            bReal.dataRom().readBank(0, 0x0C00 + 95) != 20 ||
            bReal.dataRom().readBank(0, 0x0C00 + 99) != 17 ||
            bReal.dataRom().readBank(0, 0x0C00 + 127) != 0) {
            std::cerr << "  FAIL: XB536 $6C00 unexpected bytes\n";
            return 25;
        }
        for (int v = 0; v < 128; ++v) {
            const int d = std::abs(int(bReal.dataRom().readBank(0, 0x0C00 + v)) - int(bBuiltIn.dataRom().readBank(0, 0x0C00 + v)));
            if (d * (6.0206 / 32.0) > 0.5) {
                std::cerr << "  FAIL: built-in vs XB536 $6C00[" << v << "] diff > 0.5 dB\n";
                return 26;
            }
        }
        auto playRms = [&](TX802Board& b) {
            b.sendMidiNoteOn(0, 60, 110);
            b.sendMidiNoteOn(0, 64, 105);
            b.sendMidiNoteOn(0, 67, 105);
            std::vector<float> l(static_cast<size_t>(SR * 0.4)), r(static_cast<size_t>(SR * 0.4));
            for (size_t pos = 0; pos < l.size(); pos += BLOCK) {
                int n = static_cast<int>(std::min<size_t>(BLOCK, l.size() - pos));
                b.processAudio(l.data() + pos, r.data() + pos, n, SR);
            }
            double sq = 0.0;
            for (size_t i = 0; i < l.size(); ++i) sq += l[i] * l[i] + r[i] * r[i];
            return std::sqrt(sq / (2.0 * l.size()));
        };
        // Compare RMS on the exact same voices (copy only real XB536 $6C00 into built-in image)
        // since full XB536 also replaces factory preset Banks $12/$13.
        std::vector<uint8_t> realTableOnly(bBuiltIn.dataRom().raw().begin(), bBuiltIn.dataRom().raw().end());
        std::copy_n(xb536Bytes.begin() + 0x0C00, 128, realTableOnly.begin() + 0x0C00);
        TX802Board bRealTable;
        bRealTable.loadProgramRom(romBytes);
        bRealTable.loadCompanionDataRom(realTableOnly);
        bRealTable.powerOn(false);
        const double rmsBuiltIn = playRms(bBuiltIn);
        const double rmsRealTable = playRms(bRealTable);
        const double rmsReal = playRms(bReal);
        const double diffDb = 20.0 * std::log10(std::max(1e-9, rmsRealTable) / std::max(1e-9, rmsBuiltIn));
        if (rmsReal < 0.05 || std::abs(diffDb) > 0.5) {
            std::cerr << "  FAIL: XB536 $6C00 vs built-in RMS mismatch (realFull=" << rmsReal
                      << " realTable=" << rmsRealTable << " builtIn=" << rmsBuiltIn << " diffDb=" << diffDb << ")\n";
            return 27;
        }
        // Check OutVol=0 silent, OutVol=99 loud, OutVol=127 unity using real XB536 table bytes
        auto testOutVol = [&](int vol) {
            YM2604_OPS2 s;
            s.setHostSampleRate(SR);
            s.setMixLatch1(0xFE); s.setMixLatch2(0xFE);
            auto sc = [&](uint8_t c) { s.receiveSubCpuByte(false, c); };
            auto sd = [&](uint8_t d) { s.receiveSubCpuByte(true, d); };
            sc(0x5F); sd(0); sc(0x0F); sd(0x40); sc(0x0E); sd(5);
            sc(0x00); sd(63); sd(63); sd(63); sd(63); sc(0x04); sd(0); sd(0); sd(0); sd(63);
            sc(0x08); sd(0); sd(0); sc(0x0B); sd(0x40);
            sc(0x1E); sd(0); sc(0x1F); sd(31 << 3);
            sc(0x57); sd(1); sd(bReal.dataRom().readBank(0, 0x0C00 + vol));
            sc(0x72); sd(0); sc(0x73); sd(0xA3); sd(0x2C); sc(0x74); sd(0xA3); sd(0x2C);
            sc(0x75); sd(255); sd(255); sd(255); sd(255); sd(255); sd(0x0F);
            sc(0x81); sd(0x00);
            std::vector<float> l(2048), r(2048);
            s.renderBlock(l.data(), r.data(), 2048);
            float pk = 0.0f;
            for (int i = 512; i < 2048; ++i) pk = std::max(pk, std::abs(l[size_t(i)]));
            return pk;
        };
        const float pkV0 = testOutVol(0), pkV99 = testOutVol(99), pkV127 = testOutVol(127);
        if (!(pkV0 == 0.0f && pkV99 > pkV127 * 0.65f && pkV127 > 0.1f)) {
            std::cerr << "  FAIL: XB536 OutVol scaling wrong (v0=" << pkV0 << " v99=" << pkV99 << " v127=" << pkV127 << ")\n";
            return 28;
        }
        std::cout << "  PASS (Real XB536 IC10 RMS=" << rmsReal << " builtIn=" << rmsBuiltIn
                  << " diff=" << diffDb << " dB; OutVol 0=" << pkV0 << " 99=" << pkV99 << " 127=" << pkV127 << ")\n";
    }

    std::cout << "\nALL 6 HARDWARE VERIFICATION SUITES PASSED!\n";
    return 0;
}
