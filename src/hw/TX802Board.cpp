#include "TX802Board.h"
#include "../dsp/FMVoiceBank.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace tx802 {

TX802Board::TX802Board() {
    progRom_.fill(0xFF);
    sram_.fill(0x00);

    cpu_.setBusCallbacks(
        [this](uint16_t addr) { return busRead(addr); },
        [this](uint16_t addr, uint8_t val) { busWrite(addr, val); }
    );
    cpu_.setFastMemory(progRom_.data(), sram_.data(), sram_.data() + 0x4000, sram_.data() + 0x4000);
    cpu_.setPortCallbacks(
        [this](uint8_t reg) { return portRead(reg); },
        [this](uint8_t reg, uint8_t val) { portWrite(reg, val); }
    );
    cpu_.setSciTxCallback([this](uint8_t b) {
        if (midiOutCb_) midiOutCb_(b);
    });

    initializeFactorySram();
}

bool TX802Board::loadProgramRom(const std::vector<uint8_t>& romData) {
    if (romData.size() != PROG_ROM_SIZE)
        return false;

    // Verify TX802 XB224 signature: RESET vector at $FFFE should point into $8000-$FFFF
    uint16_t resetVec = static_cast<uint16_t>((romData[0x7FFE] << 8) | romData[0x7FFF]);
    if (resetVec < 0x8000 || resetVec == 0xFFFF)
        return false;

    // Look for "TX802" string somewhere in the ROM to ensure user didn't drop a wrong synth ROM
    bool foundSig = false;
    for (size_t i = 0; i + 5 <= romData.size(); ++i) {
        if (std::memcmp(&romData[i], "TX802", 5) == 0) {
            foundSig = true;
            break;
        }
    }
    if (!foundSig)
        return false;

    std::memcpy(progRom_.data(), romData.data(), PROG_ROM_SIZE);
    romLoaded_ = true;

    // Extract version banner (e.g. "TEST V1.5  17-JUN-88" at $D7F0)
    romVersion_ = "XB224";
    for (size_t i = 0; i + 12 <= romData.size(); ++i) {
        if (std::memcmp(&romData[i], "TEST V", 6) == 0) {
            std::string ver;
            for (size_t j = 0; j < 24 && i + j < romData.size(); ++j) {
                uint8_t c = romData[i + j];
                if (c < 0x20 || c > 0x7E) break;
                ver.push_back(static_cast<char>(c));
            }
            if (!ver.empty()) romVersion_ = ver;
            break;
        }
    }

    return true;
}

bool TX802Board::loadCompanionDataRom(const std::vector<uint8_t>& data) {
    return dataRom_.loadCustomRom(data);
}

void TX802Board::setClockScale(double pct) {
    clockScale_ = std::clamp(pct, 50.0, 200.0) * 0.01;
}

bool TX802Board::loadVirtualCartridge(const std::vector<uint8_t>& data) {
    virtualCart_.fill(0);
    // 4104-byte DX7/TX802 32-voice VMEM SysEx (F0 43 00 09 20 00 <4096 bytes> <csum> F7)
    if (data.size() >= 4104 && data[0] == 0xF0 && data[1] == 0x43 && data[3] == 0x09) {
        std::memcpy(virtualCart_.data(), data.data() + 6, 4096);
        virtualCartCount_ = 32;
        virtualCartLoaded_ = true;
        return true;
    }
    // Raw 32-voice (4096 bytes) or 64-voice (8192 bytes) RAM4 cartridge dump
    if (data.size() == 4096 || data.size() == 8192) {
        std::memcpy(virtualCart_.data(), data.data(), data.size());
        virtualCartCount_ = static_cast<int>(data.size() / 128);
        virtualCartLoaded_ = true;
        return true;
    }
    return false;
}

static std::string readPackedVoiceName(const uint8_t* packed128) {
    std::string s;
    s.reserve(10);
    for (int i = 0; i < 10; ++i) {
        uint8_t c = packed128[118 + i] & 0x7F;
        s.push_back((c >= 0x20 && c <= 0x7E) ? static_cast<char>(c) : ' ');
    }
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s.empty() ? "INIT VOICE" : s;
}

std::string TX802Board::getInternalVoiceName(int idx0to63) const {
    int idx = std::clamp(idx0to63, 0, 63);
    return readPackedVoiceName(&sram_[0x4000 + static_cast<size_t>(idx) * 128]);
}

std::string TX802Board::getPresetVoiceName(int bank0or1, int idx0to63) const {
    int idx = std::clamp(idx0to63, 0, 63);
    uint8_t bank = (bank0or1 == 0) ? 2 : 3;
    uint8_t packed[128];
    for (int j = 0; j < 128; ++j)
        packed[j] = dataRom_.readBank(bank, static_cast<uint16_t>(idx * 128 + j));
    return readPackedVoiceName(packed);
}

std::string TX802Board::getCartridgeVoiceName(int idx0to63) const {
    if (!virtualCartLoaded_ || virtualCartCount_ <= 0) return {};
    int idx = std::clamp(idx0to63, 0, virtualCartCount_ - 1);
    return readPackedVoiceName(&virtualCart_[static_cast<size_t>(idx) * 128]);
}

bool TX802Board::loadVoiceIntoTg(int tg0to7, int sourceKind, int voiceIdx0to63) {
    int tg = std::clamp(tg0to7, 0, 7);
    int master = tgGroupMaster(tg);
    int idx = std::clamp(voiceIdx0to63, 0, 63);
    uint8_t packed[128]{};
    if (sourceKind == 0) {
        std::memcpy(packed, &sram_[0x4000 + static_cast<size_t>(idx) * 128], 128);
        sram_[0x1810 + master] = static_cast<uint8_t>(idx);
    } else if (sourceKind == 1) {
        for (int j = 0; j < 128; ++j) packed[j] = dataRom_.readBank(2, static_cast<uint16_t>(idx * 128 + j));
        sram_[0x1810 + master] = static_cast<uint8_t>(128 + idx);
    } else if (sourceKind == 2) {
        for (int j = 0; j < 128; ++j) packed[j] = dataRom_.readBank(3, static_cast<uint16_t>(idx * 128 + j));
        sram_[0x1810 + master] = static_cast<uint8_t>(192 + idx);
    } else if (sourceKind == 3 && virtualCartLoaded_ && idx < virtualCartCount_) {
        std::memcpy(packed, &virtualCart_[static_cast<size_t>(idx) * 128], 128);
        sram_[0x1810 + master] = static_cast<uint8_t>(64 + idx);
    } else {
        return false;
    }

    uint8_t* dst = &sram_[static_cast<size_t>(master) * 0x200];
    for (int op = 0; op < 6; ++op) {
        const uint8_t* src = packed + op * 17;
        uint8_t* o = dst + op * 21;
        for (int k = 0; k < 11; ++k) o[k] = src[k] & 0x7F;
        o[11] = src[11] & 0x03;
        o[12] = (src[11] >> 2) & 0x03;
        o[13] = src[12] & 0x07;
        o[20] = (src[12] >> 3) & 0x0F;
        o[14] = src[13] & 0x03;
        o[15] = (src[13] >> 2) & 0x07;
        o[16] = src[14] & 0x7F;
        o[17] = src[15] & 0x01;
        o[18] = (src[15] >> 1) & 0x1F;
        o[19] = src[16] & 0x7F;
    }
    for (int k = 0; k < 9; ++k) dst[126 + k] = packed[102 + k] & 0x7F;
    dst[135] = packed[111] & 0x07;
    dst[136] = (packed[111] >> 3) & 0x01;
    for (int k = 0; k < 4; ++k) dst[137 + k] = packed[112 + k] & 0x7F;
    dst[141] = packed[116] & 0x01;
    dst[142] = (packed[116] >> 1) & 0x07;
    dst[143] = (packed[116] >> 4) & 0x07;
    for (int k = 0; k < 11; ++k) dst[144 + k] = packed[117 + k] & 0x7F;
    dst[0x9B] = 0x3F;
    syncTgVoiceToSynth(master);
    return true;
}

void TX802Board::initializeFactorySram() {
    sram_.fill(0x00);

    // 1. Copy 64 Preset Bank A Voices into 64 Internal Voices (Bank 0 SRAM $6000-$7FFF -> sram_[0x4000..0x5FFF])
    for (size_t i = 0; i < 8192; ++i) {
        sram_[0x4000 + i] = dataRom_.readBank(2, static_cast<uint16_t>(i));
    }

    // 2. Copy 64 Additional Voice Parameter blocks into $39E6-$4065 (sram_[0x19E6..0x2065])
    for (int i = 0; i < 64; ++i) {
        for (int j = 0; j < 26; ++j) {
            sram_[0x19E6 + i * 26 + j] = dataRom_.readBank(1, static_cast<uint16_t>(0x1180 + i * 26 + j));
        }
    }

    // 3. Populate 64 Factory Performances at $4066-$5565 (sram_[0x2066..0x3565], 64 x 84 bytes)
    generateFactoryPerformances(&sram_[0x2066]);

    // 4. Populate System Setup defaults ($565C-$5669 -> sram_[0x365C..0x3669]), matching ROM $DBC2
    static constexpr uint8_t sysDefaults[14] = {
        0x00, 0x01, 0x11, 0x00, 0x01, 0x01, 0x01,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x01
    };
    std::memcpy(&sram_[0x365C], sysDefaults, 14);

    // 5. Populate default MIDI Controller mapping table ($566A-$56E3 -> sram_[0x366A..0x36E3])
    // Standard MIDI CC numbers mapped cleanly (CC1=Mod, CC2=Breath, CC4=Foot, CC5=PortaTime, CC7=Vol, CC64=Sustain, CC65=PortaSw)
    sram_[0x366A + 1]  = 1;
    sram_[0x366A + 2]  = 2;
    sram_[0x366A + 4]  = 4;
    sram_[0x366A + 5]  = 5;
    sram_[0x366A + 6]  = 6;
    sram_[0x366A + 7]  = 7;
    sram_[0x366A + 64] = 64;
    sram_[0x366A + 65] = 65;

    // 6. Program Change identity table ($56E4-$5763)
    for (int i = 0; i < 128; ++i)
        sram_[0x36E4 + i] = static_cast<uint8_t>(i);

    // 7. User Microtunings 1 & 2 ($5764-$5963): Equal Temperament
    for (int u = 0; u < 2; ++u) {
        for (int n = 0; n < 128; ++n) {
            uint16_t val = static_cast<uint16_t>((n << 8) & 0x7F00);
            sram_[0x3764 + u * 256 + n * 2 + 0] = static_cast<uint8_t>(val >> 8);
            sram_[0x3764 + u * 256 + n * 2 + 1] = static_cast<uint8_t>(val & 0xFF);
        }
    }

    // 8. Unpack Performance #0 ("TX802 STEREO E.PIANO") into active Performance edit buffer ($3800-$3873)
    // so boot starts immediately in Performance Select with Performance 1 loaded and ready to play!
    const uint8_t* p0 = &sram_[0x2066];
    for (int i = 0; i < 8; ++i) {
        sram_[0x1800 + i] = (p0[i] >> 5) & 7;      // $3800: TG group
        sram_[0x1808 + i] = p0[i] & 0x1F;          // $3808: RxCh (16=OMNI)
        sram_[0x1810 + i] = p0[8 + i];             // $3810: Voice #
        sram_[0x1858 + i] = p0[16 + i];            // $3858: Microtuning
        sram_[0x1820 + i] = p0[24 + i];            // $3820: Output Vol
        sram_[0x1818 + i] = (p0[32 + i] >> 3) & 0x0F; // $3818: Detune
        sram_[0x1850 + i] = (p0[32 + i] >> 2) & 0x01; // $3850: Alt Assign
        sram_[0x1828 + i] = p0[32 + i] & 0x03;        // $3828: Out Assign
        sram_[0x1830 + i] = p0[40 + i];            // $3830: Note Limit Low
        sram_[0x1838 + i] = p0[48 + i];            // $3838: Note Limit High
        sram_[0x1840 + i] = p0[56 + i] & 0x3F;     // $3840: Note Shift
        sram_[0x1848 + i] = (p0[56 + i] >> 6) & 1; // $3848: EG Forced Damp
    }
    std::memcpy(&sram_[0x1860], p0 + 64, 20);      // $3860: Performance Name

    // Active UI state ($5964..$5991): Performance Select, Perf #0, TG 1
    std::memset(&sram_[0x3964], 0, 0x30);
    sram_[0x397D] = 0; // Performance #0 (INT 01)
    sram_[0x3964] = 0; // Mode = Performance Select

    // Copy active voices into TG1..8 edit buffers ($2000..$2FFF) so initial boot uploads real sound!
    for (int tg = 0; tg < 8; ++tg) {
        uint8_t vnum = sram_[0x1810 + tg];
        // Unpack packed voice (128 bytes) into 256-byte edit buffer ($2000 + tg*0x200)
        uint8_t packed[128];
        if (vnum < 64) {
            std::memcpy(packed, &sram_[0x4000 + vnum * 128], 128);
        } else if (vnum >= 128 && vnum < 192) {
            for (int j = 0; j < 128; ++j) packed[j] = dataRom_.readBank(2, static_cast<uint16_t>((vnum - 128) * 128 + j));
        } else if (vnum >= 192) {
            for (int j = 0; j < 128; ++j) packed[j] = dataRom_.readBank(3, static_cast<uint16_t>((vnum - 192) * 128 + j));
        } else {
            std::memcpy(packed, &sram_[0x4000], 128);
        }

        uint8_t* dst = &sram_[tg * 0x200];
        // Unpack 6 operators (exact match with $CEA0..$CF06!)
        for (int op = 0; op < 6; ++op) {
            const uint8_t* src = packed + op * 17;
            uint8_t* o = dst + op * 21;
            for (int k = 0; k < 11; ++k) o[k] = src[k] & 0x7F;
            o[11] = src[11] & 0x03;        // LC
            o[12] = (src[11] >> 2) & 0x03; // RC
            o[13] = src[12] & 0x07;        // RS
            o[20] = (src[12] >> 3) & 0x0F; // DET
            o[14] = src[13] & 0x03;        // AMS
            o[15] = (src[13] >> 2) & 0x07; // KVS
            o[16] = src[14] & 0x7F;        // OL
            o[17] = src[15] & 0x01;        // MODE
            o[18] = (src[15] >> 1) & 0x1F; // FC
            o[19] = src[16] & 0x7F;        // FF
        }
        // Unpack common (exact match with $CF08..$CF4B!)
        for (int k = 0; k < 9; ++k) dst[126 + k] = packed[102 + k] & 0x7F; // PR1-4, PL1-4, ALG
        dst[135] = packed[111] & 0x07;        // FB
        dst[136] = (packed[111] >> 3) & 0x01; // OKS
        for (int k = 0; k < 4; ++k) dst[137 + k] = packed[112 + k] & 0x7F; // LFS, LFD, LPMD, LAMD
        dst[141] = packed[116] & 0x01;        // LKS
        dst[142] = (packed[116] >> 1) & 0x07; // LFW
        dst[143] = (packed[116] >> 4) & 0x07; // LPMS
        for (int k = 0; k < 11; ++k) dst[144 + k] = packed[117 + k] & 0x7F; // TRANS + 10-char Name
        dst[0x9B] = 0x3F; // All 6 operators enabled
        // Additional voice params at $9D..$C3
        for (int j = 0; j < 39; ++j)
            dst[0x9D + j] = dataRom_.readBank(0, static_cast<uint16_t>(0x0E40 + j));
    }
}

void TX802Board::powerOn(bool holdDiag89) {
    bankReg_ = 0;
    cpu_.setFastMemory(progRom_.data(), sram_.data(), sram_.data() + 0x4000, sram_.data() + 0x4000);
    port2Ddr_ = 0x80;
    port2Data_ = 0xFF;
    port5Data_ = 0xF7;
    keyMatrix_.fill(0);
    scheduledReleases_.clear();
    midiRxFifo_.clear();
    nextMidiRxCycle_ = 0;
    cpuCycleAccum_ = 0.0;

    lcd_.reset();
    synth_.reset();

    if (holdDiag89) {
        setKeyDown(PanelKey::Key8, true);
        setKeyDown(PanelKey::Key9, true);
    }

    if (!romLoaded_) return;

    cpu_.reset();

    // Fast-forward past the hardware power-on splash & Sub-CPU boot initialization
    // Notice $8074 calls JSR $D78D with A=2 (~2 seconds delay loop in hardware);
    // in normal mode we advance past init so the unit boots cleanly and promptly!
    if (holdDiag89) {
        // Hold 8+9 through the HD44780 power-up delay ($F9A7) until the firmware enters
        // the diagnostic main loop ($D7DC..$D7EE), then release 8+9 cleanly.
        for (int i = 0; i < 4000; ++i) {
            cpu_.runCycles(2000);
            if (cpu_.PC() >= 0xD7DC && cpu_.PC() <= 0xD7EE) {
                cpu_.runCycles(40000);
                break;
            }
        }
        setKeyDown(PanelKey::Key8, false);
        setKeyDown(PanelKey::Key9, false);
        runMilliseconds(40.0);
    } else {
        // Boot through the entire initialization sequence until main loop ($808C) is reached
        // (Caps at 8M cycles = 4 simulated seconds so even the 2s boot banner completes cleanly!)
        for (int i = 0; i < 4000; ++i) {
            cpu_.runCycles(2000); // 1 ms chunks
            if (cpu_.PC() >= 0x808C && cpu_.PC() <= 0x809F) {
                // Run another 50 ms so initial display & Sub-CPU upload fully settle
                cpu_.runCycles(100000);
                break;
            }
        }
    }
}

void TX802Board::keyToMatrixRowBit(PanelKey key, int& row, int& bit) {
    uint8_t k = static_cast<uint8_t>(key);
    if (k < 8) {
        row = 0; bit = k;
    } else if (k < 16) {
        row = 1; bit = k - 8;
    } else if (k < 24) {
        // Verified from ROM lookup table $AE87..$AE8E:
        // Bit 0->$17(Store), Bit 1->$16(V2), Bit 2->$15(V1), Bit 3->$14(PE),
        // Bit 4->$10(PS),    Bit 5->$11(VS), Bit 6->$12(SY), Bit 7->$13(UT)
        row = 2;
        static constexpr int modeToBit[8] = {4, 5, 6, 7, 3, 2, 1, 0};
        bit = modeToBit[k - 16];
    } else {
        row = 3; bit = k - 24;
    }
}

void TX802Board::setKeyDown(PanelKey key, bool down) {
    if (static_cast<uint8_t>(key) >= 32) return;
    int row = 0, bit = 0;
    keyToMatrixRowBit(key, row, bit);
    if (down)
        keyMatrix_[row] |= static_cast<uint8_t>(1u << bit);
    else
        keyMatrix_[row] &= static_cast<uint8_t>(~(1u << bit));
}

void TX802Board::pressKey(PanelKey key, int holdMs) {
    setKeyDown(key, true);
    uint64_t relCycle = cpu_.totalCycles() + static_cast<uint64_t>(holdMs * 2000.0);
    // Update existing scheduled release or push a new one
    for (auto& sr : scheduledReleases_) {
        if (sr.key == key) {
            sr.releaseAtCycle = relCycle;
            return;
        }
    }
    scheduledReleases_.push_back({key, relCycle});
}

bool TX802Board::isKeyDown(PanelKey key) const {
    if (static_cast<uint8_t>(key) >= 32) return false;
    int row = 0, bit = 0;
    keyToMatrixRowBit(key, row, bit);
    return (keyMatrix_[row] & (1u << bit)) != 0;
}

void TX802Board::releaseAllKeys() {
    keyMatrix_.fill(0);
    scheduledReleases_.clear();
}

uint8_t TX802Board::readKeyMatrixColumn() const {
    // Verified from $AE97-$AECC:
    // Row 0: bit 0 active low (port2Ddr & 0x01 && !(port2Data & 0x01))
    // Row 1: bit 1 active low
    // Row 2: bit 2 active low
    // Row 3: bit 5 active low ($DF)
    uint8_t drivenLow = static_cast<uint8_t>(port2Ddr_ & (~port2Data_));
    uint8_t col = 0;
    if (drivenLow & 0x01) col |= keyMatrix_[0];
    if (drivenLow & 0x02) col |= keyMatrix_[1];
    if (drivenLow & 0x04) col |= keyMatrix_[2];
    if (drivenLow & 0x20) col |= keyMatrix_[3];
    return col;
}

uint8_t TX802Board::busRead(uint16_t addr) {
    if (addr >= 0x8000) {
        return progRom_[addr - 0x8000];
    }
    if (addr >= 0x6000) {
        uint16_t off = static_cast<uint16_t>(addr - 0x6000);
        if (bankReg_ == 0x00) {
            return sram_[0x4000 + off]; // IC9 Bank 0 SRAM (8 KB)
        }
        if (bankReg_ >= 0x10 && bankReg_ <= 0x13) {
            return dataRom_.readBank(static_cast<uint8_t>(bankReg_ - 0x10), off);
        }
        return 0xFF; // Unpopulated cartridge slot
    }
    if (addr >= 0x2000) {
        return sram_[addr - 0x2000]; // IC7 ($2000-$3FFF) + IC8 ($4000-$5FFF)
    }
    if (addr == 0x1000) {
        return readKeyMatrixColumn();
    }
    if (addr == 0x1600) {
        return lcd_.readStatus();
    }
    if (addr == 0x1601) {
        return lcd_.readData();
    }
    return 0xFF;
}

void TX802Board::busWrite(uint16_t addr, uint8_t val) {
    if (addr >= 0x8000) {
        return; // Program ROM is read-only
    }
    if (addr >= 0x6000) {
        if (bankReg_ == 0x00) {
            sram_[0x4000 + (addr - 0x6000)] = val;
        }
        return;
    }
    if (addr >= 0x2000) {
        sram_[addr - 0x2000] = val;
        return;
    }
    switch (addr) {
        case 0x1200: {
            bankReg_ = val;
            const uint8_t* bankR = nullptr;
            uint8_t* bankW = nullptr;
            if (val == 0x00) {
                bankR = sram_.data() + 0x4000;
                bankW = sram_.data() + 0x4000;
            }
            if (val >= 0x10 && val <= 0x13)
                bankR = dataRom_.raw().data() + (static_cast<size_t>(val - 0x10) << 13);
            cpu_.setFastMemory(progRom_.data(), sram_.data(), bankR, bankW);
            break;
        }
        case 0x1600:
            lcd_.writeCommand(val);
            break;
        case 0x1601:
            lcd_.writeData(val);
            break;
        case 0x1C00:
            synth_.setMixLatch1(val);
            break;
        case 0x1E00:
            synth_.setMixLatch2(val);
            break;
        default:
            break;
    }
}

uint8_t TX802Board::portRead(uint8_t reg) {
    switch (reg) {
        case 0x01: return port2Ddr_;
        case 0x03: return port2Data_;
        case 0x15:
            // Port 5: bit 7 = output (Sub-CPU CMD/DATA), bits 1..0 = Cartridge detect (0x03 = No Cart),
            // bit 6 = Write Protect switch (0x40 = unprotected)
            return static_cast<uint8_t>((port5Data_ & 0xA8) | 0x43);
        default:
            return 0xFF;
    }
}

void TX802Board::portWrite(uint8_t reg, uint8_t val) {
    switch (reg) {
        case 0x01: port2Ddr_ = val; break;
        case 0x03: port2Data_ = val; break;
        case 0x15: port5Data_ = val; break;
        case 0x17: {
            // Port 6 Data write -> Strobe byte to Sub-CPU!
            // Verified from $D753/$D75E: Port 5 bit 7 == 0 -> Command, bit 7 == 1 -> Data
            bool isData = (port5Data_ & 0x80) != 0;
            synth_.receiveSubCpuByte(isData, val);
            cpu_.setPort6Ack(true); // Sub-CPU acknowledges immediately
            break;
        }
        default:
            break;
    }
}

void TX802Board::sendMidiBytes(const uint8_t* data, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        if (midiRxFifo_.size() < 65536)
            midiRxFifo_.push_back(data[i]);
    }
}

void TX802Board::sendMidiNoteOn(uint8_t ch0to15, uint8_t note, uint8_t velocity) {
    uint8_t msg[3] = {
        static_cast<uint8_t>(0x90 | (ch0to15 & 0x0F)),
        static_cast<uint8_t>(note & 0x7F),
        static_cast<uint8_t>(velocity & 0x7F)
    };
    sendMidiBytes(msg, 3);
}

void TX802Board::sendMidiNoteOff(uint8_t ch0to15, uint8_t note) {
    uint8_t msg[3] = {
        static_cast<uint8_t>(0x80 | (ch0to15 & 0x0F)),
        static_cast<uint8_t>(note & 0x7F),
        0x00
    };
    sendMidiBytes(msg, 3);
}

void TX802Board::sendMidiCC(uint8_t ch0to15, uint8_t cc, uint8_t value) {
    uint8_t msg[3] = {
        static_cast<uint8_t>(0xB0 | (ch0to15 & 0x0F)),
        static_cast<uint8_t>(cc & 0x7F),
        static_cast<uint8_t>(value & 0x7F)
    };
    sendMidiBytes(msg, 3);
}

void TX802Board::sendMidiPitchBend(uint8_t ch0to15, int value14Bit) {
    int v = std::clamp(value14Bit, 0, 16383);
    uint8_t msg[3] = {
        static_cast<uint8_t>(0xE0 | (ch0to15 & 0x0F)),
        static_cast<uint8_t>(v & 0x7F),
        static_cast<uint8_t>((v >> 7) & 0x7F)
    };
    sendMidiBytes(msg, 3);
}

void TX802Board::sendMidiProgramChange(uint8_t ch0to15, uint8_t program) {
    uint8_t msg[2] = {
        static_cast<uint8_t>(0xC0 | (ch0to15 & 0x0F)),
        static_cast<uint8_t>(program & 0x7F)
    };
    sendMidiBytes(msg, 2);
}

void TX802Board::tickMidiAndKeys(uint64_t /*cpuCyclesDelta*/) {
    uint64_t now = cpu_.totalCycles();

    // Deliver queued MIDI bytes into HD63B03Y SCI UART at 31,250 bps (640 E-cycles) or Turbo (48 E-cycles)
    const uint64_t byteInterval = turboMidi_ ? 48u : 640u;
    if (!midiRxFifo_.empty() && now >= nextMidiRxCycle_ && cpu_.isSciRxReady()) {
        if (cpu_.receiveSciByte(midiRxFifo_.front())) {
            midiRxFifo_.pop_front();
            nextMidiRxCycle_ = now + byteInterval;
        }
    }

    // Release timed key presses
    for (auto it = scheduledReleases_.begin(); it != scheduledReleases_.end(); ) {
        if (now >= it->releaseAtCycle) {
            setKeyDown(it->key, false);
            it = scheduledReleases_.erase(it);
        } else {
            ++it;
        }
    }
}

void TX802Board::runMilliseconds(double ms) {
    if (!romLoaded_) return;
    uint64_t totalCyc = static_cast<uint64_t>(ms * (CPU_CLOCK_HZ / 1000.0));
    uint64_t done = 0;
    while (done < totalCyc) {
        uint64_t chunk = std::min<uint64_t>(256, totalCyc - done);
        cpu_.runCycles(chunk);
        tickMidiAndKeys(chunk);
        done += chunk;
    }
}

void TX802Board::processAudio(float* outL, float* outR, int numSamples, double sampleRate) {
    processAudioMulti(outL, outR, nullptr, numSamples, sampleRate);
}

void TX802Board::processAudioMulti(float* outL, float* outR, float* const tgOut[8], int numSamples, double sampleRate) {
    synth_.setHostSampleRate(sampleRate);

    if (!romLoaded_) {
        std::memset(outL, 0, sizeof(float) * static_cast<size_t>(numSamples));
        std::memset(outR, 0, sizeof(float) * static_cast<size_t>(numSamples));
        if (tgOut != nullptr) {
            for (int t = 0; t < 8; ++t) {
                if (tgOut[t] != nullptr)
                    std::memset(tgOut[t], 0, sizeof(float) * static_cast<size_t>(numSamples));
            }
        }
        return;
    }

    // Slice audio into sub-blocks (~32 samples = ~0.67 ms @ 48 kHz) so MIDI UART events,
    // front-panel scans, and Sub-CPU key-ons stay tightly time-aligned with audio synthesis!
    constexpr int SUB_BLOCK = 32;
    int offset = 0;
    double cycPerSample = (CPU_CLOCK_HZ * clockScale_) / sampleRate;

    while (offset < numSamples) {
        int n = std::min(SUB_BLOCK, numSamples - offset);
        cpuCycleAccum_ += static_cast<double>(n) * cycPerSample;
        uint64_t targetCyc = (cpuCycleAccum_ >= 1.0) ? static_cast<uint64_t>(cpuCycleAccum_) : 0ULL;

        // Run CPU in fine steps so MIDI UART receives at true 31,250 bps pacing,
        // carrying actual instruction overshoot debt in cpuCycleAccum_.
        uint64_t totalRan = 0;
        while (totalRan < targetCyc) {
            uint64_t stepCyc = std::min<uint64_t>(256, targetCyc - totalRan);
            uint64_t ran = cpu_.runCycles(stepCyc);
            tickMidiAndKeys(ran);
            totalRan += ran;
        }
        cpuCycleAccum_ -= static_cast<double>(totalRan);

        float* subTg[8]{};
        if (tgOut != nullptr) {
            for (int t = 0; t < 8; ++t)
                subTg[t] = (tgOut[t] != nullptr) ? (tgOut[t] + offset) : nullptr;
        }
        synth_.renderBlockMulti(outL + offset, outR + offset, tgOut != nullptr ? subTg : nullptr, n);
        offset += n;
    }
}

std::vector<uint8_t> TX802Board::saveSramState() const {
    return std::vector<uint8_t>(sram_.begin(), sram_.end());
}

void TX802Board::copySramState(uint8_t* dst) const noexcept {
    if (dst == nullptr)
        return;
    std::memcpy(dst, sram_.data(), SRAM_SIZE);
}

bool TX802Board::loadSramState(const std::vector<uint8_t>& state) {
    if (state.size() != SRAM_SIZE)
        return false;
    std::memcpy(sram_.data(), state.data(), SRAM_SIZE);
    return true;
}

std::vector<uint8_t> TX802Board::saveLiveEditBuffer() const {
    std::vector<uint8_t> buf(LIVE_EDIT_SIZE, 0);
    copyLiveEditBuffer(buf.data());
    return buf;
}

void TX802Board::copyLiveEditBuffer(uint8_t* dst) const noexcept {
    if (dst == nullptr)
        return;
    std::memcpy(dst, &sram_[0x0000], 4096);
    std::memcpy(dst + 4096, &sram_[0x1800], 116);
    std::memcpy(dst + 4096 + 116, &sram_[0x3964], 48);
}

bool TX802Board::loadLiveEditBuffer(const std::vector<uint8_t>& buf) {
    if (buf.size() != LIVE_EDIT_SIZE)
        return false;
    std::memcpy(&sram_[0x0000], buf.data(), 4096);
    std::memcpy(&sram_[0x1800], buf.data() + 4096, 116);
    std::memcpy(&sram_[0x3964], buf.data() + 4096 + 116, 48);
    for (int tg = 0; tg < 8; ++tg)
        syncTgVoiceToSynth(tg);
    return true;
}

bool TX802Board::exportSingleVoiceSysex(int tg0to7, std::vector<uint8_t>& out) const {
    int tg = std::clamp(tg0to7, 0, 7);
    int master = tgGroupMaster(tg);
    const uint8_t* src = &sram_[static_cast<size_t>(master) * 0x200];

    out.clear();
    out.reserve(163);
    // DX7/TX802 VCED 1-voice dump header: F0 43 00 00 01 1B (155 bytes) <checksum> F7
    out.push_back(0xF0);
    out.push_back(0x43);
    out.push_back(0x00);
    out.push_back(0x00);
    out.push_back(0x01);
    out.push_back(0x1B);

    uint32_t sum = 0;
    for (int i = 0; i < 155; ++i) {
        uint8_t b = src[i] & 0x7F;
        out.push_back(b);
        sum += b;
    }
    uint8_t csum = static_cast<uint8_t>((-static_cast<int>(sum)) & 0x7F);
    out.push_back(csum);
    out.push_back(0xF7);
    return true;
}

void TX802Board::syncTgVoiceToSynth(int tg0to7) {
    int tg = std::clamp(tg0to7, 0, 7);
    int master = tgGroupMaster(tg);
    const uint8_t* buf = &sram_[static_cast<size_t>(master) * 0x200];
    uint8_t alg = buf[0x86] & 0x1F;
    uint8_t fb = buf[0x87] & 0x07;
    uint8_t oks = buf[0x88] & 0x01;
    uint8_t enMask = buf[0x9B] & 0x3F;

    static constexpr uint8_t kCarrierMask[32] = {
        0x05,0x05,0x09,0x09,0x15,0x15,0x05,0x05,
        0x05,0x09,0x09,0x05,0x05,0x05,0x05,0x01,
        0x01,0x01,0x19,0x0B,0x1B,0x1D,0x1B,0x1F,
        0x1F,0x0B,0x0B,0x25,0x17,0x27,0x1F,0x3F
    };
    uint8_t cMask = kCarrierMask[alg];

    auto sendCmd = [this](uint8_t cmd) { synth_.receiveSubCpuByte(false, cmd); };
    auto sendDat = [this](uint8_t d)   { synth_.receiveSubCpuByte(true, d); };

    // Apply to all TGs linked to this master (including master itself)
    for (int t = 0; t < 8; ++t) {
        if (tgGroupMaster(t) != master && t != master) continue;
        // Update algorithm & feedback on both voices of this TG
        for (int v = 0; v < 2; ++v) {
            sendCmd(0x1E); sendDat(static_cast<uint8_t>(t * 2 + v));
            sendCmd(0x1F); sendDat(static_cast<uint8_t>((alg << 3) | fb));
        }
        sendCmd(0x0F); sendDat(static_cast<uint8_t>(t | (oks ? 0x40 : 0x80)));
        for (int op = 0; op < 6; ++op) {
            const uint8_t* o = buf + op * 21;
            sendCmd(0x0E); sendDat(static_cast<uint8_t>(op));
            // EG rates 0..99 -> 0..63
            sendCmd(0x00);
            for (int r = 0; r < 4; ++r)
                sendDat(static_cast<uint8_t>(std::min<int>(63, (o[r] * 63) / 99)));
            // EG levels (0=loudest, 63=silent)
            bool enabled = ((enMask >> op) & 1) != 0;
            uint8_t ol = enabled ? std::min<uint8_t>(99, o[16]) : 0;
            sendCmd(0x04);
            for (int l = 0; l < 4; ++l) {
                int lv = (std::min<int>(99, o[4 + l]) * ol) / 99;
                sendDat(static_cast<uint8_t>(std::clamp(63 - (lv * 63) / 99, 0, 63)));
            }
            // Frequency word matching YM2604 log pitch (bit 0 = 1 Fixed Hz, bit 0 = 0 Ratio)
            uint8_t mode = o[17] & 1;
            uint8_t fc = o[18] & 0x1F;
            uint8_t ff = std::min<uint8_t>(99, o[19]);
            uint16_t fword = 0;
            if (mode) {
                double hz = std::pow(10.0, static_cast<double>(fc & 3) + static_cast<double>(ff) * 0.01);
                double p = std::log2(hz * (131072.0 / YM2604_OPS2::NATIVE_RATE)) * 4096.0;
                fword = static_cast<uint16_t>(std::clamp(static_cast<int>(std::round(p)), 0, 0xFFFE)) | 1u;
            } else {
                double ratio = (fc == 0 ? 0.5 : static_cast<double>(fc)) * (1.0 + ff / 100.0);
                fword = static_cast<uint16_t>(std::clamp(static_cast<int>(std::round(std::log2(std::max(0.25, ratio)) * 4096.0 + 0x232C)), 0, 0xFFFE)) & 0xFFFEu;
            }
            sendCmd(0x08); sendDat(static_cast<uint8_t>(fword >> 8)); sendDat(static_cast<uint8_t>(fword & 0xFF));
            // Detune encoded identically to XB224 $D2F6 (det >= 7 -> det - 7, det < 7 -> ~det)
            uint8_t det = std::min<uint8_t>(14, o[20]);
            uint8_t detByte = (det >= 7) ? static_cast<uint8_t>(det - 7) : static_cast<uint8_t>(~det);
            sendCmd(0x0A); sendDat(detByte);
            // Carrier / AMS / KRS
            int opNum = 6 - op; // 1..6
            bool isCar = ((cMask >> (opNum - 1)) & 1) != 0;
            uint8_t ams = o[14] & 0x03;
            uint8_t krs = o[13] & 0x07;
            sendCmd(0x0B); sendDat(static_cast<uint8_t>((isCar ? 0x40 : 0x00) | (ams << 3) | krs));
        }
    }
}

void TX802Board::setTgVoiceParam(int tg0to7, int opIdx0to5, VoiceField field, uint8_t value) {
    int tg = std::clamp(tg0to7, 0, 7);
    int master = tgGroupMaster(tg);
    int op = std::clamp(opIdx0to5, 0, 5);
    uint8_t* buf = &sram_[static_cast<size_t>(master) * 0x200];
    uint8_t* o = buf + op * 21;

    switch (field) {
        case VoiceField::Algorithm:    buf[0x86] = std::min<uint8_t>(31, value); break;
        case VoiceField::Feedback:     buf[0x87] = std::min<uint8_t>(7, value);  break;
        case VoiceField::OpEnableMask: buf[0x9B] = value & 0x3F;                 break;
        case VoiceField::OpOl:         o[16] = std::min<uint8_t>(99, value);     break;
        case VoiceField::OpFc:         o[18] = std::min<uint8_t>(31, value);     break;
        case VoiceField::OpFf:         o[19] = std::min<uint8_t>(99, value);     break;
        case VoiceField::OpR1:         o[0]  = std::min<uint8_t>(99, value);     break;
        case VoiceField::OpR4:         o[3]  = std::min<uint8_t>(99, value);     break;
    }
    syncTgVoiceToSynth(master);
}

void TX802Board::copyOperator(int tg0to7, int srcOp0to5, int dstOp0to5) {
    int tg = std::clamp(tg0to7, 0, 7);
    int master = tgGroupMaster(tg);
    int s = std::clamp(srcOp0to5, 0, 5);
    int d = std::clamp(dstOp0to5, 0, 5);
    if (s == d) return;
    uint8_t* buf = &sram_[static_cast<size_t>(master) * 0x200];
    std::memcpy(buf + d * 21, buf + s * 21, 21);
    syncTgVoiceToSynth(master);
}

void TX802Board::swapOperators(int tg0to7, int opA0to5, int opB0to5) {
    int tg = std::clamp(tg0to7, 0, 7);
    int master = tgGroupMaster(tg);
    int a = std::clamp(opA0to5, 0, 5);
    int b = std::clamp(opB0to5, 0, 5);
    if (a == b) return;
    uint8_t* buf = &sram_[static_cast<size_t>(master) * 0x200];
    uint8_t tmp[21];
    std::memcpy(tmp, buf + a * 21, 21);
    std::memcpy(buf + a * 21, buf + b * 21, 21);
    std::memcpy(buf + b * 21, tmp, 21);
    syncTgVoiceToSynth(master);
}

void TX802Board::copyTgVoice(int srcTg0to7, int dstTg0to7) {
    int s = std::clamp(srcTg0to7, 0, 7);
    int d = std::clamp(dstTg0to7, 0, 7);
    if (s == d) return;
    std::memcpy(&sram_[static_cast<size_t>(d) * 0x200], &sram_[static_cast<size_t>(s) * 0x200], 0x200);
    sram_[0x1810 + d] = sram_[0x1810 + s];
    syncTgVoiceToSynth(d);
}

void TX802Board::swapTgVoices(int tgA0to7, int tgB0to7) {
    int a = std::clamp(tgA0to7, 0, 7);
    int b = std::clamp(tgB0to7, 0, 7);
    if (a == b) return;
    std::array<uint8_t, 0x200> tmp{};
    std::memcpy(tmp.data(), &sram_[static_cast<size_t>(a) * 0x200], 0x200);
    std::memcpy(&sram_[static_cast<size_t>(a) * 0x200], &sram_[static_cast<size_t>(b) * 0x200], 0x200);
    std::memcpy(&sram_[static_cast<size_t>(b) * 0x200], tmp.data(), 0x200);
    std::swap(sram_[0x1810 + a], sram_[0x1810 + b]);
    syncTgVoiceToSynth(a);
    syncTgVoiceToSynth(b);
}

void TX802Board::setActivePerformanceIndexDirect(int idx0to63) {
    sram_[0x597D - 0x2000] = static_cast<uint8_t>(std::clamp(idx0to63, 0, 63));
}

void TX802Board::copyPerformanceName(int idx0to63, char* dst, size_t dstSize) const noexcept {
    if (dst == nullptr || dstSize == 0) return;
    const int idx = std::clamp(idx0to63, 0, 63);
    const size_t off = (0x4066 - 0x2000) + static_cast<size_t>(idx) * 84 + 64;
    const size_t n = std::min<size_t>(dstSize - 1, 20);
    for (size_t i = 0; i < n; ++i) {
        const uint8_t c = sram_[off + i];
        dst[i] = (c >= 0x20 && c <= 0x7E) ? static_cast<char>(c) : ' ';
    }
    dst[n] = '\0';
}

void TX802Board::copyCurrentPerformanceName(char* dst, size_t dstSize) const noexcept {
    if (dst == nullptr || dstSize == 0) return;
    const size_t n = std::min<size_t>(dstSize - 1, 20);
    for (size_t i = 0; i < n; ++i) {
        const uint8_t c = sram_[0x1860 + i];
        dst[i] = (c >= 0x20 && c <= 0x7E) ? static_cast<char>(c) : ' ';
    }
    dst[n] = '\0';
}

void TX802Board::copyTgVoiceName(int tg0to7, char* dst, size_t dstSize) const noexcept {
    if (dst == nullptr || dstSize == 0) return;
    const int tg = std::clamp(tg0to7, 0, 7);
    const int master = tgGroupMaster(tg);
    const uint8_t* buf = &sram_[static_cast<size_t>(master) * 0x200];
    const size_t n = std::min<size_t>(dstSize - 1, 10);
    for (size_t i = 0; i < n; ++i) {
        const uint8_t c = buf[0x91 + i];
        dst[i] = (c >= 0x20 && c <= 0x7E) ? static_cast<char>(c) : ' ';
    }
    dst[n] = '\0';
}

void TX802Board::copyRomVersion(char* dst, size_t dstSize) const noexcept {
    if (dst == nullptr || dstSize == 0) return;
    const size_t n = std::min(dstSize - 1, romVersion_.size());
    if (n > 0) std::memcpy(dst, romVersion_.data(), n);
    dst[n] = '\0';
}

std::string TX802Board::currentPerformanceName() const {
    char tmp[21]{};
    copyCurrentPerformanceName(tmp, sizeof(tmp));
    return std::string(tmp);
}

std::string TX802Board::tgVoiceName(int tg0to7) const {
    char tmp[11]{};
    copyTgVoiceName(tg0to7, tmp, sizeof(tmp));
    return std::string(tmp);
}

uint8_t TX802Board::tgMidiChannel(int tg0to7) const {
    return sram_[0x1808 + std::clamp(tg0to7, 0, 7)];
}

uint8_t TX802Board::tgOutputAssign(int tg0to7) const {
    return sram_[0x1828 + std::clamp(tg0to7, 0, 7)] & 3;
}

uint8_t TX802Board::tgOutputVolume(int tg0to7) const {
    return sram_[0x1820 + std::clamp(tg0to7, 0, 7)];
}

uint8_t TX802Board::tgVoiceNumber(int tg0to7) const {
    return sram_[0x1810 + std::clamp(tg0to7, 0, 7)];
}

uint8_t TX802Board::tgGroupMaster(int tg0to7) const {
    return sram_[0x1800 + std::clamp(tg0to7, 0, 7)] & 7;
}

bool TX802Board::hasActivePanelKeys() const noexcept {
    if (!scheduledReleases_.empty())
        return true;
    return std::any_of(keyMatrix_.begin(), keyMatrix_.end(), [](uint8_t row) { return row != 0; });
}

bool TX802Board::isChannelMono(uint8_t ch0to15, uint8_t note0to127) const noexcept {
    const uint8_t ch = ch0to15 & 0x0Fu;
    const uint8_t note = note0to127 & 0x7Fu;
    for (int t = 0; t < 8; ++t) {
        const uint8_t rxCh = sram_[0x1808 + static_cast<size_t>(t)];
        if (rxCh != ch && rxCh != 16)
            continue;
        const uint8_t lo = sram_[0x1830 + static_cast<size_t>(t)];
        const uint8_t hi = sram_[0x1838 + static_cast<size_t>(t)];
        if (note < lo || note > hi)
            continue;
        const uint8_t master = sram_[0x1800 + static_cast<size_t>(t)] & 7u;
        if ((sram_[static_cast<size_t>(master) * 0x200 + 0xAC] & 1u) != 0)
            return true;
    }
    return false;
}

void TX802Board::inspectTgVoiceFixed(int tg0to7, char* voiceNameDst, size_t voiceNameSize,
                                     uint8_t& algorithm, uint8_t& feedback, uint8_t& opEnableMask,
                                     uint8_t& lfoWave, uint8_t& lfoSpeed, bool& monoMode,
                                     std::array<VoiceInspector::OpInfo, 6>& ops) const noexcept {
    const int tg = std::clamp(tg0to7, 0, 7);
    const int master = tgGroupMaster(tg);
    const uint8_t* buf = &sram_[static_cast<size_t>(master) * 0x200];

    copyTgVoiceName(tg, voiceNameDst, voiceNameSize);
    algorithm = buf[0x86] & 0x1F;
    feedback  = buf[0x87] & 0x07;
    opEnableMask = buf[0x9B] & 0x3F;
    lfoSpeed  = buf[0x89] & 0x7F;
    lfoWave   = buf[0x8E] & 0x07;
    monoMode  = (buf[0xAC] & 1) != 0;

    for (int i = 0; i < 6; ++i) {
        const uint8_t* o = buf + i * 21;
        ops[static_cast<size_t>(i)].r1   = o[0];
        ops[static_cast<size_t>(i)].r4   = o[3];
        ops[static_cast<size_t>(i)].ol   = o[16];
        ops[static_cast<size_t>(i)].mode = o[17] & 1;
        ops[static_cast<size_t>(i)].fc   = o[18] & 0x1F;
        ops[static_cast<size_t>(i)].ff   = o[19] & 0x7F;
        ops[static_cast<size_t>(i)].det  = o[20] & 0x0F;
    }
}

TX802Board::VoiceInspector TX802Board::inspectTgVoice(int tg0to7) const {
    VoiceInspector vi;
    char nm[12]{};
    inspectTgVoiceFixed(tg0to7, nm, sizeof(nm),
                        vi.algorithm, vi.feedback, vi.opEnableMask,
                        vi.lfoWave, vi.lfoSpeed, vi.monoMode, vi.ops);
    vi.voiceName = nm;
    return vi;
}

} // namespace tx802
