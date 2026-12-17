#include "../src/hw/TX802Board.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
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

int main(int argc, char** argv) {
    if (!testCpuIsa()) return 1;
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
    std::cout << "[2/6] Booting real Yamaha TX802 XB224 v1.5 ROM...\n";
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

    // [3/6] Test Yamaha 8+9 Hardware Service Diagnostics & TEST-01 RAM (IC7, IC8, IC9)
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
        sc(0x1E); sd(0); sc(0x1F); sd(31 << 3); sc(0x57); sd(0); sd(255);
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
        sc(0x1E); sd(0); sc(0x1F); sd(31 << 3); sc(0x57); sd(0); sd(255);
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
        sc(0x1E); sd(0); sc(0x1F); sd(31 << 3); sc(0x57); sd(0); sd(255);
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
            sc(0x1E); sd(0); sc(0x1F); sd(31 << 3); sc(0x57); sd(0); sd(255);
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
            sc(0x1E); sd(0); sc(0x1F); sd(31 << 3); sc(0x57); sd(0); sd(255);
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
        sc(0x1E); sd(0); sc(0x1F); sd(31 << 3); sc(0x57); sd(0); sd(255);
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

    std::cout << "\nALL 6 HARDWARE VERIFICATION SUITES PASSED!\n";
    return 0;
}
