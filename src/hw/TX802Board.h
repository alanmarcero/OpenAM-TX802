#pragma once

#include "HD63B03Y.h"
#include "HD44780.h"
#include "CompanionDataRom.h"
#include "../dsp/YM2604_OPS2.h"

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <vector>

namespace tx802 {

// All 32 hardware front-panel buttons on the Yamaha TX802
enum class PanelKey : uint8_t {
    // Keypad (Row 0 & Row 1, logical $00..$0F)
    Key0 = 0, Key1, Key2, Key3, Key4, Key5, Key6, Key7,
    Key8, Key9, CursorLeft, CursorRight, Enter, NoDec, YesInc, Minus,
    // Mode buttons (Row 2, logical $10..$17)
    PerfSelect = 16, VoiceSelect, SystemSetup, Utility,
    PerfEdit, VoiceEdit1, VoiceEdit2, Store,
    // Tone Generator 1..8 buttons (Row 3, logical $18..$1F)
    TG1 = 24, TG2, TG3, TG4, TG5, TG6, TG7, TG8,
    Count = 32
};

// Complete Yamaha TX802 hardware motherboard emulator.
// Executes the real XB224 Master OS ROM (IC6 27C256) on HD63B03Y @ 2.0 MHz,
// wired to 24 KB battery-backed SRAM (IC7-IC9), 32 KB Companion Data ROM,
// 2x40 HD44780 LCD, 32-key front panel matrix, SCI MIDI UART, $1C00/$1E00
// Mix Bus I/II latches, and YM3609 + YM2604 + PCM54HP FM Tone Generator.
class TX802Board {
public:
    static constexpr double CPU_CLOCK_HZ = 2000000.0; // 2.0 MHz E-clock (8 MHz / 4)
    static constexpr size_t PROG_ROM_SIZE = 32768;    // $8000-$FFFF (XB224 IC6 27C256)
    static constexpr size_t SRAM_SIZE = 24576;        // $2000-$5FFF (16KB) + Bank 0 $6000-$7FFF (8KB)

    TX802Board();

    // Load 32 KB XB224 Program ROM binary (returns true if valid TX802 XB224 ROM)
    bool loadProgramRom(const std::vector<uint8_t>& romData);
    bool isRomLoaded() const { return romLoaded_; }
    const std::string& romVersionString() const { return romVersion_; }
    const std::array<uint8_t, PROG_ROM_SIZE>& programRomBytes() const { return progRom_; }

    // Optional: load original 32 KB IC7/IC10 Data ROM (otherwise uses built-in clean-room ROM)
    bool loadCompanionDataRom(const std::vector<uint8_t>& data);

    // Optional: load Virtual RAM4 Cartridge voice bank (32 or 64 packed voices, or 4104-byte DX7 VMEM .syx)
    bool loadVirtualCartridge(const std::vector<uint8_t>& data);
    bool hasVirtualCartridge() const { return virtualCartLoaded_; }
    int virtualCartVoiceCount() const { return virtualCartCount_; }
    std::string getCartridgeVoiceName(int idx0to63) const;
    std::string getInternalVoiceName(int idx0to63) const;
    std::string getPresetVoiceName(int bank0or1, int idx0to63) const;

    // Load a voice directly into TG edit buffer (sourceKind: 0=Internal, 1=PresetA, 2=PresetB, 3=Cartridge)
    bool loadVoiceIntoTg(int tg0to7, int sourceKind, int voiceIdx0to63);

    // Performance / MIDI / Clock controls
    void setTurboMidi(bool enabled) { turboMidi_ = enabled; }
    bool isTurboMidi() const { return turboMidi_; }
    void setClockScale(double pct);
    double clockScalePct() const { return clockScale_ * 100.0; }

    // Initialize 24 KB SRAM with factory Performances, Voices, System Setup, and Microtunings
    void initializeFactorySram();

    // Power-on reset (optionally hold 8+9 to boot into Yamaha TEST V1.5 service diagnostics)
    void powerOn(bool holdDiag89 = false);

    // Advance CPU + audio in lockstep for `numSamples` stereo frames at `sampleRate`
    void processAudio(float* outL, float* outR, int numSamples, double sampleRate);
    void processAudioMulti(float* outL, float* outR, float* const tgOut[8], int numSamples, double sampleRate);

    // Advance CPU only for `milliseconds` (useful for headless boot/UI tests)
    void runMilliseconds(double ms);

    // Front panel 32-switch matrix control
    void setKeyDown(PanelKey key, bool down);
    void pressKey(PanelKey key, int holdMs = 45);
    bool isKeyDown(PanelKey key) const;
    void releaseAllKeys();

    // Inject MIDI bytes (Note On/Off, CC, Pitch Bend, Program Change, SysEx) into SCI UART
    void sendMidiBytes(const uint8_t* data, size_t len);
    void sendMidiNoteOn(uint8_t ch0to15, uint8_t note, uint8_t velocity);
    void sendMidiNoteOff(uint8_t ch0to15, uint8_t note);
    void sendMidiCC(uint8_t ch0to15, uint8_t cc, uint8_t value);
    void sendMidiPitchBend(uint8_t ch0to15, int value14Bit);
    void sendMidiProgramChange(uint8_t ch0to15, uint8_t program);

    // Optional callback for MIDI TX bytes emitted by the TX802 firmware (SysEx bulk dumps, diag tests)
    void setMidiOutCallback(std::function<void(uint8_t)> cb) { midiOutCb_ = std::move(cb); }

    // Battery-backed 24 KB SRAM serialization for DAW state save/restore
    std::vector<uint8_t> saveSramState() const;
    bool loadSramState(const std::vector<uint8_t>& state);

    // Live unsaved edit-buffer snapshot (TG1..8 voice edit buffers + active performance edit buffer + UI state)
    static constexpr size_t LIVE_EDIT_SIZE = 4096 + 116 + 48;
    std::vector<uint8_t> saveLiveEditBuffer() const;
    bool loadLiveEditBuffer(const std::vector<uint8_t>& buf);

    // Export active TG's live 6-op voice as a spec-compliant 163-byte Yamaha DX7/TX802 VCED SysEx
    bool exportSingleVoiceSysex(int tg0to7, std::vector<uint8_t>& out) const;

    // Interactive 6-Op FM voice editor mutations (writes active TG SRAM edit buffer + syncs OPS2 immediately)
    enum class VoiceField : uint8_t {
        Algorithm = 0, Feedback, OpEnableMask,
        OpOl, OpFc, OpFf, OpR1, OpR4
    };
    void setTgVoiceParam(int tg0to7, int opIdx0to5, VoiceField field, uint8_t value);
    void copyOperator(int tg0to7, int srcOp0to5, int dstOp0to5);
    void swapOperators(int tg0to7, int opA0to5, int opB0to5);
    void copyTgVoice(int srcTg0to7, int dstTg0to7);
    void swapTgVoices(int tgA0to7, int tgB0to7);
    void syncTgVoiceToSynth(int tg0to7);

    // Quick-access helpers inspecting live TX802 SRAM state (read-only)
    uint8_t currentPerformanceNumber() const { return sram_[0x597D - 0x2000] & 0x3F; } // 0..63
    void setActivePerformanceIndexDirect(int idx0to63);
    uint8_t currentMode() const { return sram_[0x5964 - 0x2000]; }              // 0=PS,1=VS,2=SY,3=UT,4=PE,5=V1,6=V2,7=ST
    uint8_t currentSelectedTg() const { return sram_[0x596B - 0x2000] & 7; }
    std::string currentPerformanceName() const;
    std::string tgVoiceName(int tg0to7) const;
    // Zero-allocation C-string copy helpers safe for real-time audio-thread snapshots
    void copyPerformanceName(int idx0to63, char* dst, size_t dstSize) const noexcept;
    void copyCurrentPerformanceName(char* dst, size_t dstSize) const noexcept;
    void copyTgVoiceName(int tg0to7, char* dst, size_t dstSize) const noexcept;
    void copyRomVersion(char* dst, size_t dstSize) const noexcept;
    uint8_t tgMidiChannel(int tg0to7) const;    // 0..15=Ch1..16, 16=OMNI, 17=OFF
    uint8_t tgOutputAssign(int tg0to7) const;   // 0=OFF, 1=I(L), 2=II(R), 3=I+II
    uint8_t tgOutputVolume(int tg0to7) const;   // 0..99
    uint8_t tgVoiceNumber(int tg0to7) const;    // 0..255
    uint8_t tgGroupMaster(int tg0to7) const;    // 0..7

    // Live 6-operator FM Voice Inspector (read directly from active TG's SRAM edit buffer)
    struct VoiceInspector {
        std::string voiceName;
        uint8_t algorithm = 0;   // 0..31 (Alg 1..32)
        uint8_t feedback = 0;    // 0..7
        uint8_t opEnableMask = 0x3F; // bits 0..5 = OP6..OP1 enabled ($9B,X)
        uint8_t lfoWave = 0;     // 0..5
        uint8_t lfoSpeed = 35;   // 0..99
        bool monoMode = false;
        struct OpInfo {
            uint8_t ol = 0;      // 0..99
            uint8_t mode = 0;    // 0=ratio, 1=fixed
            uint8_t fc = 1;      // 0..31
            uint8_t ff = 0;      // 0..99
            uint8_t det = 7;     // 0..14
            uint8_t r1 = 99, r4 = 50;
        };
        std::array<OpInfo, 6> ops{}; // [0]=OP6 .. [5]=OP1
    };
    VoiceInspector inspectTgVoice(int tg0to7) const;
    // Zero-allocation RT-safe variant writing directly into fixed caller fields
    void inspectTgVoiceFixed(int tg0to7, char* voiceNameDst, size_t voiceNameSize,
                             uint8_t& algorithm, uint8_t& feedback, uint8_t& opEnableMask,
                             uint8_t& lfoWave, uint8_t& lfoSpeed, bool& monoMode,
                             std::array<VoiceInspector::OpInfo, 6>& ops) const noexcept;

    // Direct hardware inspection
    HD63B03Y& cpu() { return cpu_; }
    const HD63B03Y& cpu() const { return cpu_; }
    const HD44780& lcd() const { return lcd_; }
    YM2604_OPS2& synth() { return synth_; }
    const YM2604_OPS2& synth() const { return synth_; }
    const CompanionDataRom& dataRom() const { return dataRom_; }

private:
    uint8_t busRead(uint16_t addr);
    void busWrite(uint16_t addr, uint8_t val);
    uint8_t portRead(uint8_t reg);
    void portWrite(uint8_t reg, uint8_t val);
    uint8_t readKeyMatrixColumn() const;
    void tickMidiAndKeys(uint64_t cpuCyclesDelta);

    static void keyToMatrixRowBit(PanelKey key, int& row, int& bit);

    HD63B03Y cpu_;
    HD44780 lcd_;
    CompanionDataRom dataRom_;
    YM2604_OPS2 synth_;

    std::array<uint8_t, PROG_ROM_SIZE> progRom_{};
    std::array<uint8_t, SRAM_SIZE> sram_{}; // [0x0000..0x3FFF] = $2000..$5FFF, [0x4000..0x5FFF] = Bank 0 $6000..$7FFF

    bool romLoaded_ = false;
    std::string romVersion_;

    // Hardware registers
    uint8_t bankReg_ = 0;       // $1200
    uint8_t port2Ddr_ = 0x80;   // $01
    uint8_t port2Data_ = 0xFF;  // $03
    uint8_t port5Data_ = 0xF7;  // $15 (bit 7 = SubCPU CMD/DATA; bits 1..0 = cart detect 0x03 = no cart)

    // 4 x 8 front panel switch matrix (active-HIGH when pressed)
    std::array<uint8_t, 4> keyMatrix_{};
    struct ScheduledRelease {
        PanelKey key;
        uint64_t releaseAtCycle;
    };
    std::vector<ScheduledRelease> scheduledReleases_;

    // Paced MIDI RX FIFO -> SCI UART (1 byte per 640 CPU cycles = 31,250 bps, or 48 cycles in Turbo mode)
    std::deque<uint8_t> midiRxFifo_;
    uint64_t nextMidiRxCycle_ = 0;
    bool turboMidi_ = false;
    double clockScale_ = 1.0;

    // Virtual RAM4 Cartridge slot (up to 64 packed 128-byte DX7/TX802 voices)
    std::array<uint8_t, 64 * 128> virtualCart_{};
    int virtualCartCount_ = 0;
    bool virtualCartLoaded_ = false;

    // Fractional CPU cycle accumulator across audio blocks
    double cpuCycleAccum_ = 0.0;

    std::function<void(uint8_t)> midiOutCb_;
};

} // namespace tx802
