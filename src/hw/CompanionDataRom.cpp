#include "CompanionDataRom.h"
#include "../dsp/FMVoiceBank.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace tx802 {

CompanionDataRom::CompanionDataRom() {
    buildCleanRoom();
}

bool CompanionDataRom::loadCustomRom(const std::vector<uint8_t>& data) {
    if (data.size() != SIZE)
        return false;
    std::memcpy(rom_.data(), data.data(), SIZE);
    customLoaded_ = true;
    return true;
}

void CompanionDataRom::write16(size_t off, uint16_t val) {
    if (off + 1 < SIZE) {
        rom_[off] = static_cast<uint8_t>((val >> 8) & 0xFF);
        rom_[off + 1] = static_cast<uint8_t>(val & 0xFF);
    }
}

void CompanionDataRom::writeStr(size_t off, const char* str, size_t maxLen, bool nullTerminate) {
    size_t n = std::strlen(str);
    size_t copyLen = std::min(n, nullTerminate ? (maxLen > 0 ? maxLen - 1 : 0) : maxLen);
    for (size_t i = 0; i < copyLen && off + i < SIZE; ++i)
        rom_[off + i] = static_cast<uint8_t>(str[i]);
    if (nullTerminate && off + copyLen < SIZE)
        rom_[off + copyLen] = 0;
}

void CompanionDataRom::buildCleanRoom() {
    rom_.fill(0x00);
    customLoaded_ = false;

    // =========================================================================
    // BANK $10 (offset 0x0000 .. 0x1FFF -> CPU $6000 .. $7FFF)
    // =========================================================================

    // 1. $6000: Error / Status Message Pointer Table (9 entries) + strings at $6020
    const char* errMsgs[9] = {
        "MIDI framing error!                     ",
        "MIDI buffer full!                       ",
        "Check sum error!                        ",
        "MIDI data error!                        ",
        "No cartridge!                           ",
        "Cartridge write protected!              ",
        "Unformatted cartridge!                  ",
        "Memory protected!                       ",
        "Completed!                              "
    };
    size_t strCur = 0x0020;
    for (int i = 0; i < 9; ++i) {
        write16(i * 2, static_cast<uint16_t>(0x6000 + strCur));
        size_t len = std::strlen(errMsgs[i]);
        writeStr(strCur, errMsgs[i], len + 1, true);
        strCur += len + 1;
    }

    // 2. $6200: 22-byte ($16) Status / Prompt strings (indices 0..11)
    const char* status22[12] = {
        "Are you sure?        ",
        "Completed!           ",
        "Memory protected!    ",
        "No cartridge!        ",
        "Unformatted cart!    ",
        "Cartridge protected! ",
        "Wrong cartridge!     ",
        "Cartridge error!     ",
        "MIDI buffer full!    ",
        "MIDI data error!     ",
        "Check sum error!     ",
        "Battery low!         "
    };
    for (int i = 0; i < 12; ++i) {
        writeStr(0x0200 + i * 0x16, status22[i], 0x16, true);
    }

    // 3. $6400..$64FF: 4 x 64-byte HD44780 CGRAM custom character banks
    // Bank 0 ($6400): General / Bar meters & indicators (unique bytes at +2 and +8)
    static constexpr uint8_t cgram0[64] = {
        // Char 0: empty slot / subtle dot
        0x00,0x00,0x00,0x04,0x00,0x00,0x00,0x00,
        // Char 1: small right arrow / selection marker
        0x08,0x0C,0x0E,0x0F,0x0E,0x0C,0x08,0x00,
        // Char 2: 2-row meter bar
        0x00,0x00,0x00,0x00,0x00,0x1F,0x1F,0x00,
        // Char 3: 4-row meter bar
        0x00,0x00,0x00,0x1F,0x1F,0x1F,0x1F,0x00,
        // Char 4: 6-row meter bar
        0x00,0x1F,0x1F,0x1F,0x1F,0x1F,0x1F,0x00,
        // Char 5: full block
        0x1F,0x1F,0x1F,0x1F,0x1F,0x1F,0x1F,0x00,
        // Char 6: stereo/mix marker
        0x00,0x0E,0x1F,0x1F,0x1F,0x0E,0x00,0x00,
        // Char 7: active operator badge
        0x1F,0x11,0x15,0x15,0x15,0x11,0x1F,0x00,
    };
    // Bank 1 ($6440): Performance Edit CGRAM (Mix I / Mix II / Stereo / Off)
    static constexpr uint8_t cgram1[64] = {
        0x00,0x04,0x0E,0x04,0x00,0x00,0x00,0x00,
        0x04,0x04,0x04,0x04,0x04,0x04,0x04,0x00,
        0x0A,0x0A,0x0A,0x0A,0x0A,0x0A,0x0A,0x00,
        0x0E,0x11,0x11,0x11,0x11,0x11,0x0E,0x00,
        0x00,0x00,0x1F,0x00,0x00,0x00,0x00,0x00,
        0x1F,0x1F,0x1F,0x1F,0x1F,0x1F,0x1F,0x00,
        0x04,0x0E,0x1F,0x04,0x04,0x04,0x00,0x00,
        0x04,0x04,0x04,0x1F,0x0E,0x04,0x00,0x00,
    };
    // Bank 2 ($6480): Voice Edit 1 (EG / Operator icons)
    static constexpr uint8_t cgram2[64] = {
        0x00,0x00,0x01,0x00,0x00,0x00,0x00,0x1F,
        0x00,0x00,0x00,0x00,0x00,0x00,0x1F,0x1F,
        0x00,0x00,0x00,0x00,0x00,0x1F,0x1F,0x1F,
        0x00,0x00,0x00,0x00,0x1F,0x1F,0x1F,0x1F,
        0x00,0x00,0x00,0x1F,0x1F,0x1F,0x1F,0x1F,
        0x00,0x00,0x1F,0x1F,0x1F,0x1F,0x1F,0x1F,
        0x00,0x1F,0x1F,0x1F,0x1F,0x1F,0x1F,0x1F,
        0x1F,0x1F,0x1F,0x1F,0x1F,0x1F,0x1F,0x1F,
    };
    // Bank 3 ($64C0): Fractional Scaling bar graphs
    static constexpr uint8_t cgram3[64] = {
        0x00,0x00,0x02,0x00,0x00,0x00,0x00,0x1F,
        0x00,0x00,0x00,0x00,0x00,0x00,0x1F,0x1F,
        0x00,0x00,0x00,0x00,0x00,0x1F,0x1F,0x1F,
        0x00,0x00,0x00,0x00,0x1F,0x1F,0x1F,0x1F,
        0x00,0x00,0x00,0x1F,0x1F,0x1F,0x1F,0x1F,
        0x00,0x00,0x1F,0x1F,0x1F,0x1F,0x1F,0x1F,
        0x00,0x1F,0x1F,0x1F,0x1F,0x1F,0x1F,0x1F,
        0x1F,0x1F,0x1F,0x1F,0x1F,0x1F,0x1F,0x1F,
    };
    std::memcpy(&rom_[0x0400], cgram0, 64);
    std::memcpy(&rom_[0x0440], cgram1, 64);
    std::memcpy(&rom_[0x0480], cgram2, 64);
    std::memcpy(&rom_[0x04C0], cgram3, 64);

    // 4. $6500: Fixed Frequency Display Table (100 x 16-bit big-endian: 1000..9772)
    for (int f = 0; f < 100; ++f) {
        int hz1000 = static_cast<int>(std::round(1000.0 * std::pow(10.0, f / 100.0)));
        if (hz1000 > 9999) hz1000 = 9999;
        write16(0x0500 + f * 2, static_cast<uint16_t>(hz1000));
    }

    // 5. $6600 (KLS Exponential curve) & $6680 (KLS Linear curve), 64 bytes each
    for (int d = 0; d < 64; ++d) {
        double norm = std::min(1.0, d / 33.0);
        int expVal = static_cast<int>(std::round(255.0 * (std::pow(2.0, norm * 4.0) - 1.0) / 15.0));
        int linVal = static_cast<int>(std::round(255.0 * norm));
        rom_[0x0600 + d] = static_cast<uint8_t>(std::clamp(expVal, 0, 255));
        rom_[0x0680 + d] = static_cast<uint8_t>(std::clamp(linVal, 0, 255));
    }

    // 6. $6700: Semitone -> LogPitch high byte table (128 bytes)
    // Verified from $D5D2 / $D5EB (SUBD #$3EA8) and $D50C ($6715 = $6700 + 21):
    // table[0] = 0, table[i] = floor((i - 1) * 4 / 3) so table[48] = $3E -> $3EA8 (0 offset at neutral 24+24).
    rom_[0x0700] = 0;
    for (int i = 1; i < 128; ++i) {
        rom_[0x0700 + i] = static_cast<uint8_t>(((i - 1) * 4) / 3);
    }

    // 7. $6780: Ratio Coarse Frequency Table (32 x 16-bit big-endian, 4096/octave)
    // Verified from $D331 + $D349 (ADDD #$232C): ratio 1.00 = 0x0000, 0.50 = 0xF000 (-4096)
    for (int c = 0; c < 32; ++c) {
        double ratio = (c == 0) ? 0.5 : static_cast<double>(c);
        int16_t val = static_cast<int16_t>(std::round(std::log2(ratio) * 4096.0));
        write16(0x0780 + c * 2, static_cast<uint16_t>(val));
    }

    // 8. $6800: Ratio Fine Frequency Table (100 x 16-bit big-endian, 4096/octave)
    for (int f = 0; f < 100; ++f) {
        uint16_t val = static_cast<uint16_t>(std::round(std::log2(1.0 + f / 100.0) * 4096.0));
        write16(0x0800 + f * 2, val);
    }

    // 9. $6A00: DX7/TX802 Output Level & EG Level Attenuation Table (100 bytes: 0..127)
    // Exact DX7 level curve inverted to attenuation (0 = loudest @ OL=99, 127 = silent @ OL=0)
    static constexpr uint8_t dx7OutLvl[20] = {
        0, 5, 9, 13, 17, 20, 23, 25, 27, 29,
        31, 33, 35, 37, 39, 41, 42, 43, 45, 46
    };
    for (int lv = 0; lv < 100; ++lv) {
        int out = (lv < 20) ? dx7OutLvl[lv] : (lv + 28); // 99 -> 127
        int atten = std::clamp(127 - out, 0, 127);
        rom_[0x0A00 + lv] = static_cast<uint8_t>(atten);
    }

    // 10. $6A80: Pitch EG Level Table (100 bytes: 0..99 -> 0x00..0xFF, 50 -> 0x80 = 0 shift)
    for (int pl = 0; pl < 100; ++pl) {
        int val = 0x80;
        if (pl < 50)
            val = static_cast<int>(std::round(pl * (128.0 / 50.0)));
        else if (pl > 50)
            val = 128 + static_cast<int>(std::round((pl - 50) * (127.0 / 49.0)));
        rom_[0x0A80 + pl] = static_cast<uint8_t>(std::clamp(val, 0, 255));
    }

    // 11. $6B00: Pitch EG / Portamento Rate Table (100 bytes, 99 -> 0xFF instant).
    // Clean-room piecewise-linear curve through 18 knots, within 1 LSB of XB536.
    static constexpr int kRateKnots[18][2] = {
        {0, 1}, {26, 15}, {41, 28}, {50, 41}, {63, 64}, {69, 76}, {75, 94}, {79, 110}, {84, 135},
        {90, 171}, {92, 185}, {93, 193}, {94, 202}, {95, 211}, {96, 232}, {97, 243}, {98, 254}, {99, 255}};
    for (int k = 0; k < 17; ++k) {
        const int r0 = kRateKnots[k][0], v0 = kRateKnots[k][1];
        const int r1 = kRateKnots[k + 1][0], v1 = kRateKnots[k + 1][1];
        for (int r = r0; r <= r1; ++r)
            rom_[0x0B00 + r] = static_cast<uint8_t>(std::lround(v0 + (v1 - v0) * (r - r0) / static_cast<double>(r1 - r0)));
    }

    // 12. $6B80: MIDI Velocity Attenuation Table (128 bytes: vel 127 -> 0x00, vel 0 -> 0x80)
    for (int vel = 0; vel < 128; ++vel) {
        double norm = (127 - vel) / 127.0;
        int atten = static_cast<int>(std::round(128.0 * std::pow(norm, 1.35)));
        rom_[0x0B80 + vel] = static_cast<uint8_t>(std::clamp(atten, 0, 128));
    }

    // 13. $6C00: TG Output Volume Attenuation Table (128 bytes: YM3609 $101A inverse attenuation,
    //     1/32 oct [0.188 dB] per step; 0 = 0 dB unity at vol=126..127, 255 = silent at vol=0).
    //     Clean-room curve matching XB536 IC10 within 0.38 dB (exact at 0, 1, 20, 50, 70, 90, 95, 99, 126, 127).
    auto volToAtten = [](int vol) -> uint8_t {
        if (vol <= 0) return 255;
        if (vol <= 19) return static_cast<uint8_t>(std::clamp(static_cast<int>(std::round(232.0 - (vol - 1) * (142.0 / 18.0))), 0, 255));
        if (vol < 28) return static_cast<uint8_t>(std::clamp(static_cast<int>(std::round(85.0 - (vol - 20) * (22.0 / 7.0))), 0, 255));
        if (vol < 126) return static_cast<uint8_t>(std::clamp(static_cast<int>(std::round(63.0 * (126 - vol) / 98.0)), 0, 255));
        return 0;
    };
    for (int vol = 0; vol < 128; ++vol) {
        rom_[0x0C00 + vol] = volToAtten(vol);
    }

    // 14. $6C80: Controller Pitch Bias Table (64 bytes: 0..50 -> 0..255)
    for (int i = 0; i < 64; ++i) {
        int v = (i >= 50) ? 255 : static_cast<int>(std::round(i * (255.0 / 50.0)));
        rom_[0x0C80 + i] = static_cast<uint8_t>(std::clamp(v, 0, 255));
    }

    // 15. $6D00: Voice Parameter Max Table (21 op maxes + 31 common maxes = 52 bytes)
    static constexpr uint8_t opMax[21] = {
        99, 99, 99, 99,  // R1..R4
        99, 99, 99, 99,  // L1..L4
        99, 99, 99,      // BP, LD, RD
        3, 3,            // LC, RC
        7, 3, 7, 99,     // RS, AMS, KVS, OL
        1, 31, 99, 14    // MODE, FC, FF, DET
    };
    static constexpr uint8_t commonMax[31] = {
        99, 99, 99, 99,  // PR1..PR4
        99, 99, 99, 99,  // PL1..PL4
        31, 7, 1,        // ALG, FB, OKS
        99, 99, 99, 99,  // LFS, LFD, LPMD, LAMD
        1, 5, 7, 48,     // LKS, LFW, LPMS, TRANS
        0x7E,0x7E,0x7E,0x7E,0x7E,0x7E,0x7E,0x7E,0x7E,0x7E, // Name 10 chars
        0x3F, 0x05       // Op enable mask, edit op
    };
    std::memcpy(&rom_[0x0D00], opMax, 21);
    std::memcpy(&rom_[0x0D15], commonMax, 31);

    // 16. $6D34: Additional Voice Parameter Max Table (39 bytes, $9D..$C3)
    static constexpr uint8_t addMax[39] = {
        1,1,1,1,1,1,     // $9D..$A2: Fractional scaling on/off x6
        7,7,7,7,7,7,     // $A3..$A8: Op AMS 0..7 x6
        3, 1, 1,         // $A9: PEG range (0..3), $AA: LFO multi (0..1), $AB: PEG vel (0..1)
        1, 12, 12, 2,    // $AC: Poly/Mono (0..1), $AD: PB Range (0..12), $AE: PB Step (0..12), $AF: PB Mode (0..2)
        7, 1, 1, 99,     // $B0: Random Pitch (0..7), $B1: Porta Mode (0..1), $B2: Porta Gliss (0..1), $B3: Porta Time (0..99)
        99,99,99,        // $B4..$B6: Mod Wheel: Pitch, Amp, EG Bias
        99,99,99,99,     // $B7..$BA: Foot Ctrl 1: Pitch, Amp, EG Bias, Vol
        99,99,99,99,     // $BB..$BE: Breath: Pitch, Amp, EG Bias, Pitch Bias
        99,99,99,99,     // $BF..$C2: Aftertouch: Pitch, Amp, EG Bias, Pitch Bias
        7                // $C3: PEG Rate Scale (0..7)
    };
    std::memcpy(&rom_[0x0D34], addMax, 39);

    // 17. $6D80: Init Voice Table (21 op init + 29 common init = 50 bytes)
    static constexpr uint8_t opInit[21] = {
        99, 99, 99, 99,  // R1..R4
        99, 99, 99, 0,   // L1..L4
        39, 0, 0,        // BP=C3, LD=0, RD=0
        0, 0,            // LC, RC
        0, 0, 0, 0,      // RS, AMS, KVS, OL (OP1 gets set to 99 at $8D1C!)
        0, 1, 0, 7       // MODE=ratio, FC=1, FF=0, DET=0(7)
    };
    static constexpr uint8_t commonInit[29] = {
        99, 99, 99, 99,  // PR1..PR4
        50, 50, 50, 50,  // PL1..PL4
        0, 0, 1,         // ALG=1(0), FB=0, OKS=1
        35, 0, 0, 0,     // LFS, LFD, LPMD, LAMD
        1, 0, 3, 24,     // LKS, LFW, LPMS, TRANS=C3(24)
        'I','N','I','T',' ','V','O','I','C','E'
    };
    std::memcpy(&rom_[0x0D80], opInit, 21);
    std::memcpy(&rom_[0x0D95], commonInit, 29);

    // 18. $6E00: Init Performance Table (12 repeated TG params + 20-char name)
    // Order matches $3800..$385F blocks of 8 bytes each:
    // $3800: TG group (0), $3808: RxCh (16=OMNI), $3810: Voice (128=A01),
    // $3818: Detune (7), $3820: OutVol (95), $3828: OutAssign (3=I+II),
    // $3830: LoLimit (0), $3838: HiLimit (127), $3840: NoteShift (24),
    // $3848: EG Damp (0), $3850: AltAssign (0), $3858: Microtuning (0)
    static constexpr uint8_t perfInit12[12] = {
        0, 16, 128, 7, 95, 3, 0, 127, 24, 0, 0, 0
    };
    std::memcpy(&rom_[0x0E00], perfInit12, 12);
    writeStr(0x0E0C, "INIT PERFORMANCE    ", 20, false);

    // 19. $6E40: Init Additional Voice Params (39 bytes, $9D..$C3)
    static constexpr uint8_t addInit[39] = {
        0,0,0,0,0,0,     // $9D..$A2: Fractional scaling off
        0,0,0,0,0,0,     // $A3..$A8: Op AMS 0
        0, 0, 0,         // $A9..$AB: PEG range 8oct, LFO single, PEG vel off
        0, 2, 0, 0,      // $AC..$AF: Poly(0), PB Range=2, PB Step=0, PB Mode=normal
        0, 0, 0, 0,      // $B0..$B3: Random pitch=0, Porta mode=retain, gliss=off, time=0
        50, 0, 0,        // $B4..$B6: Mod Wheel -> Pitch=50
        0, 0, 0, 0,      // $B7..$BA: Foot Ctrl 1
        0, 0, 0, 50,     // $BB..$BE: Breath (Pitch Bias center=50)
        0, 0, 0, 50,     // $BF..$C2: Aftertouch (Pitch Bias center=50)
        0                // $C3: PEG Rate Scale=0
    };
    std::memcpy(&rom_[0x0E40], addInit, 39);

    // 20. $6E80: Init Packed Additional Voice Params (26 bytes, verified from $8783-$8804)
    std::array<uint8_t, 26> addPacked{};
    addPacked.fill(0);
    addPacked[5]  = (2 << 2) | 0; // Bits 5..2 = PB Range (2), Bits 1..0 = Poly Mode (0)
    addPacked[9]  = 50;           // $B4: Mod Wheel -> Pitch = 50
    addPacked[19] = 50;           // $BE: Breath Pitch Bias center = 50
    addPacked[23] = 50;           // $C2: Aftertouch Pitch Bias center = 50
    std::memcpy(&rom_[0x0E80], addPacked.data(), 26);

    // 21. $6FD0: 24 x 2-byte Bar Graph Pairs (row2, row1) using CGRAM 0..7
    for (int i = 0; i < 24; ++i) {
        int lvl = std::clamp(i, 0, 16);
        uint8_t bot = static_cast<uint8_t>(lvl >= 8 ? 7 : lvl);
        uint8_t top = static_cast<uint8_t>(lvl > 8 ? (lvl - 9) : 0x20);
        rom_[0x0FD0 + i * 2 + 0] = bot;
        rom_[0x0FD0 + i * 2 + 1] = top;
    }

    // 22. $7000: 9 x 15-byte MIDI Controller Names
    const char* ctrlNames[9] = {
        "Modulation     ", "Breath Control ", "Foot Control   ",
        "Portamento Time", "Data Entry     ", "Main Volume    ",
        "Sustain Switch ", "Portamento SW  ", "Off            "
    };
    for (int i = 0; i < 9; ++i)
        writeStr(0x1000 + i * 15, ctrlNames[i], 15, false);

    // 23. $7090: 12 x 2-byte Microtuning Key Names & $70A8: 4 x 2-byte User suffixes
    const char* keyNames[12] = {"C ","C#","D ","D#","E ","F ","F#","G ","G#","A ","A#","B "};
    for (int i = 0; i < 12; ++i)
        writeStr(0x1090 + i * 2, keyNames[i], 2, false);
    const char* userSuf[4] = {" 1"," 2"," 3"," 4"};
    for (int i = 0; i < 4; ++i)
        writeStr(0x10A8 + i * 2, userSuf[i], 2, false);

    // 24. $70C0: 6 x 8-byte LFO Waveform Names
    const char* lfoWaves[6] = {
        "triangle", "saw down", "saw up  ", "square  ", "sine    ", "s/hold  "
    };
    for (int i = 0; i < 6; ++i)
        writeStr(0x10C0 + i * 8, lfoWaves[i], 8, false);

    // 25. $7F00: 13 x 11-byte Microtuning Preset Names
    const char* mtNames[13] = {
        "Equal      ", "Pure(major)", "Pure(minor)", "Mean tone  ",
        "Pythagorean", "Werckmeistr", "Kirnberger ", "Vallotti&Yg",
        "1/4 shifted", "1/4 tone   ", "1/8 tone   ", "User       ", "Cartridge  "
    };
    for (int i = 0; i < 13; ++i)
        writeStr(0x1F00 + i * 11, mtNames[i], 11, false);

    // 26. $7FA0: 4 x 16-byte Portamento Mode Names
    const char* portaModes[4] = {
        "Retain          ", "Follow          ", "Fingered        ", "Full time       "
    };
    for (int i = 0; i < 4; ++i)
        writeStr(0x1FA0 + i * 16, portaModes[i], 16, false);

    // 27. $7100: 100 x 16-bit Screen Template Pointers ($71C8..$7EFF)
    // Compact templates (null-terminated) that align with XB224's screen field writers
    const char* defaultTmpl = "TX802 SYSTEM                                                                    ";
    size_t tmplCur = 0x11C8;
    uint16_t defaultAddr = static_cast<uint16_t>(0x6000 + tmplCur);
    writeStr(tmplCur, defaultTmpl, 81, true);
    tmplCur += 81;
    for (int i = 0; i < 100; ++i)
        write16(0x1100 + i * 2, defaultAddr);

    auto setTemplate = [&](int idx, const char* text) {
        size_t len = std::strlen(text);
        if (tmplCur + len + 1 >= 0x1F00) return;
        write16(0x1100 + idx * 2, static_cast<uint16_t>(0x6000 + tmplCur));
        writeStr(tmplCur, text, len + 1, true);
        tmplCur += len + 1;
    };

    // Key TX802 LCD Screen Templates (2 x 40 = 80 chars, aligned to firmware column writes)
    setTemplate(99, "            OPENAM  TX802               " "       FM TONE GENERATOR  V1.5          ");
    setTemplate(1,  "SYSTEM SETUP                            " "1:MIDI 2:Ctl 3:Pgm 4:MTr 5:Prt 6:Tne 7:B");
    setTemplate(2,  "SYSTEM SETUP  <MIDI>                    " "                                        ");
    setTemplate(4,  "SYSTEM SETUP  <MIDI Control>            " "                                        ");
    setTemplate(6,  "SYSTEM SETUP  <Program Change Table>    " "                                        ");
    setTemplate(7,  "SYSTEM SETUP  <MIDI Bulk / SysEx>       " "                                        ");
    setTemplate(8,  "SYSTEM SETUP  <Memory Protect>          " "                                        ");
    setTemplate(10, "SYSTEM SETUP  <Micro Tuning Edit>       " "                                        ");
    setTemplate(12, "SYSTEM SETUP  <Master Tuning>           " "  Master Tune =                         ");
    setTemplate(14, "SYSTEM SETUP  <Cartridge Format>        " "                                        ");
    setTemplate(15, "SYSTEM SETUP  <Cartridge Save/Load>     " "                                        ");
    setTemplate(16, "SYSTEM SETUP  <Battery Voltage>         " "  Battery Check = OK (3.1V)             ");
    setTemplate(18, "UTILITY       <Transmit Bulk>           " "                                        ");
    setTemplate(20, "UTILITY                                 " "1:InitPerf 2:InitVce 3:CopyOp 4:BulkTx  ");
    setTemplate(60, "PERFORMANCE EDIT                        " "1:Rch 2:Out 3:Vol 4:Det 5:Lim 6:Shf 7:MT");
    setTemplate(61, "PERF EDIT <RxCh>  1    2    3    4   5-8" "                                        ");
    setTemplate(62, "PERF EDIT <Out>   1    2    3    4   5-8" "                                        ");
    setTemplate(63, "PERF EDIT <Vol>   1    2    3    4   5-8" "                                        ");
    setTemplate(64, "PERF EDIT <Det>   1    2    3    4   5-8" "                                        ");
    setTemplate(65, "PERF EDIT <LoLim> 1    2    3    4   5-8" "                                        ");
    setTemplate(66, "PERF EDIT <HiLim> 1    2    3    4   5-8" "                                        ");
    setTemplate(67, "PERF EDIT <Shift> 1    2    3    4   5-8" "                                        ");
    setTemplate(68, "PERF EDIT <Damp>  1    2    3    4   5-8" "                                        ");
    setTemplate(69, "PERF EDIT <Alt>   1    2    3    4   5-8" "                                        ");
    setTemplate(72, "VOICE EDIT 1       " "                     " "1:Osc 2:EG 3:KLS 4:Sns 5:Alg 6:LFO 7:PEG");
    setTemplate(73, "VOICE EDIT 1 <Osc> " "                     " "  OP  Mode=       Freq=        Det=     ");
    setTemplate(74, "VOICE EDIT 1 <EG>  " "                     " "  OP  R1=   R2=   R3=   R4=             ");
    setTemplate(75, "VOICE EDIT 1 <KLS> " "                     " "  OP  BP=     LD=   RD=   LC=    RC=    ");
    setTemplate(76, "VOICE EDIT 1 <Sns> " "                     " "  OP  RS=  AMS=  KVS=  OL=              ");
    setTemplate(77, "VOICE EDIT 1 <Alg> " "                     " "  Alg=   Fb=  Sync=    Ops=123456       ");
    setTemplate(79, "VOICE EDIT 1 <Frac>" "                     " "                                        ");
    setTemplate(80, "VOICE EDIT 1 <LFO> " "                     " "  Wave=         Spd=   Dly=  PMD=  AMD= ");
    setTemplate(81, "VOICE EDIT 1 <PEG> " "                     " "  PR1=  PR2=  PR3=  PR4=                ");
    setTemplate(82, "VOICE EDIT 1 <Name>" "                     " "                                        ");
    setTemplate(84, "VOICE EDIT 2       " "                     " "1:P/M 2:PB 3:Prt 4:MW 5:FC 6:BC 7:AT 8:R");
    setTemplate(85, "VOICE EDIT 2 <Mode>" "                     " "  Key Assign Mode =                     ");
    setTemplate(86, "VOICE EDIT 2 <PB>  " "                     " "  Range=   Step=   Mode=                ");
    setTemplate(87, "VOICE EDIT 2 <Prt> " "                     " "  Mode=                 Gliss=   Time=  ");
    setTemplate(88, "VOICE EDIT 2 <MW>  " "                     " "  Pitch=   Amp=   EG Bias=              ");
    setTemplate(89, "VOICE EDIT 2 <FC1> " "                     " "  Pitch=   Amp=   EG=   Vol=            ");
    setTemplate(90, "VOICE EDIT 2 <BC>  " "                     " "  Pitch=   Amp=   EG=   PBias=          ");
    setTemplate(91, "VOICE EDIT 2 <AT>  " "                     " "  Pitch=   Amp=   EG=   PBias=          ");
    setTemplate(92, "VOICE EDIT 2 <Rnd> " "                     " "  Random Pitch=   PEG Rng=   LFO=       ");
    setTemplate(94, "STORE  <Performance>                    " "                                        ");
    setTemplate(95, "STORE  <Voice>                          " "                                        ");
    setTemplate(96, "STORE  <Micro Tuning>                   " "                                        ");

    // =========================================================================
    // BANK $11 (offset 0x2000 .. 0x3FFF -> CPU $6000 .. $7FFF)
    // =========================================================================
    constexpr size_t B11 = 0x2000;

    // 1. $6000 (11 x 46 bytes = 23 intervals/scale) & $6200 (11 x 24 bytes = 12 key starts/scale)
    // Exact 11 TX802 Preset Microtuning Scales in cents relative to C:
    static constexpr double scaleCents[11][12] = {
        // 0: Equal Temperament
        {0, 100, 200, 300, 400, 500, 600, 700, 800, 900, 1000, 1100},
        // 1: Pure (Major)
        {0, 111.73, 203.91, 315.64, 386.31, 498.04, 590.22, 701.96, 813.69, 884.36, 996.09, 1088.27},
        // 2: Pure (Minor)
        {0, 111.73, 203.91, 315.64, 386.31, 498.04, 590.22, 701.96, 813.69, 884.36, 1017.60, 1088.27},
        // 3: Meantone
        {0, 76.05, 193.16, 310.26, 386.31, 503.42, 579.47, 696.58, 772.63, 889.74, 1006.84, 1082.89},
        // 4: Pythagorean
        {0, 90.22, 203.91, 294.13, 407.82, 498.04, 611.73, 701.96, 792.18, 905.87, 996.09, 1109.78},
        // 5: Werckmeister III
        {0, 90.22, 192.18, 294.13, 390.22, 498.04, 588.27, 696.09, 792.18, 888.27, 996.09, 1092.18},
        // 6: Kirnberger III
        {0, 90.22, 193.16, 294.13, 386.31, 498.04, 590.22, 696.58, 792.18, 889.74, 996.09, 1088.27},
        // 7: Vallotti & Young
        {0, 94.13, 196.09, 298.04, 392.18, 501.96, 592.18, 698.04, 796.09, 894.13, 1000.00, 1090.22},
        // 8: 1/4 Shifted Equal (adds +50 cents)
        {50, 150, 250, 350, 450, 550, 650, 750, 850, 950, 1050, 1150},
        // 9: 1/4 Tone (50 cents per key -> 600 cents per 12 keys)
        {0, 50, 100, 150, 200, 250, 300, 350, 400, 450, 500, 550},
        // 10: 1/8 Tone (25 cents per key -> 300 cents per 12 keys)
        {0, 25, 50, 75, 100, 125, 150, 175, 200, 225, 250, 275},
    };
    constexpr double kCountsPerCent = 4096.0 / 1200.0;
    // Verified: MIDI 0 (C-2) starts at -1 semitone (-341 = 0xFEAB) so MIDI 69 (A4) = 0x5AA8 (+0x1000+0x1558+0x232C = 0xA32C = 440.00 Hz!)
    constexpr int kMidi0Start = -341;

    for (int sc = 0; sc < 11; ++sc) {
        double octaveSpanCents = (sc == 9) ? 600.0 : (sc == 10 ? 300.0 : 1200.0);
        // Compute 12 interval steps in counts, guaranteeing exact sum per 12 notes
        int stepCounts[12]{};
        int prev = static_cast<int>(std::round(scaleCents[sc][0] * kCountsPerCent));
        for (int n = 0; n < 12; ++n) {
            double nextCents = (n == 11) ? (scaleCents[sc][0] + octaveSpanCents) : scaleCents[sc][n + 1];
            int cur = static_cast<int>(std::round(nextCents * kCountsPerCent));
            stepCounts[n] = cur - prev;
            prev = cur;
        }
        // Write 23 intervals (2 cycles - 1) so rotating by key (0..11) via $CB7C yields any key rotation
        for (int j = 0; j < 23; ++j) {
            uint16_t step = static_cast<uint16_t>(stepCounts[(j + 1) % 12]);
            // Note: $CB7C computes offset = 0x16 - key*2 -> for key=0, offset=22 (index 11)!
            // Let's align index (11 - key + m) so key=0 starts at interval 0!
            (void)step;
        }
        // Exact alignment for $CB7C:
        // At key=k (0..11), $CB7C adds (22 - 2*k) bytes -> word index (11 - k).
        // Then $CB3D reads 12 consecutive words starting at word index (11 - k)!
        // For key=0: reads indices 11..22 -> must be stepCounts[0..11]!
        // For key=k: reads indices (11-k)..(22-k) -> wraps seamlessly by putting stepCounts[(w - 11 + 12) % 12]!
        for (int w = 0; w < 23; ++w) {
            int sIdx = ((w - 11) % 12 + 12) % 12;
            write16(B11 + 0x0000 + sc * 0x2E + w * 2, static_cast<uint16_t>(stepCounts[sIdx]));
        }
        // Starting values at $6200 + sc * 24 + key * 2
        for (int k = 0; k < 12; ++k) {
            int startOffset = kMidi0Start + static_cast<int>(std::round((scaleCents[sc][0] - (sc == 8 ? 0.0 : 0.0)) * kCountsPerCent));
            if (sc == 8) startOffset = kMidi0Start + static_cast<int>(std::round(50.0 * kCountsPerCent));
            write16(B11 + 0x0200 + sc * 0x18 + k * 2, static_cast<uint16_t>(startOffset));
        }
    }

    // 2. $6340: TG Group Upload Offset Table (64 bytes) + Suffix Lists at $6380..$63A3 (36 bytes)
    // Verified from $D4CA-$D4E6 and $D1F5-$D256:
    // idx = (tg << 3) | count -> list is {tg, tg+1, ..., min(7, tg+count) | 0x80}
    size_t suffixStart[8]{};
    size_t curSuf = 0x0380;
    for (int endTg = 0; endTg < 8; ++endTg) {
        suffixStart[endTg] = curSuf;
        for (int t = 0; t <= endTg; ++t) {
            uint8_t b = static_cast<uint8_t>(t | (t == endTg ? 0x80 : 0x00));
            rom_[B11 + curSuf++] = b;
        }
    }
    for (int tg = 0; tg < 8; ++tg) {
        for (int cnt = 0; cnt < 8; ++cnt) {
            int idx = (tg << 3) | cnt;
            int endTg = std::min(7, tg + cnt);
            size_t entryAddr = 0x0340 + idx;
            size_t targetAddr = suffixStart[endTg] + tg;
            rom_[B11 + entryAddr] = static_cast<uint8_t>(targetAddr - entryAddr);
        }
    }

    // 3. $63FC ("--- ") & $6400 (128 x 4-byte MIDI Note Names "C-2 ".."G 8 ")
    writeStr(B11 + 0x03FC, "--- ", 4, false);
    static constexpr const char* noteLetters[12] = {
        "C ", "C#", "D ", "D#", "E ", "F ", "F#", "G ", "G#", "A ", "A#", "B "
    };
    for (int n = 0; n < 128; ++n) {
        int oct = (n / 12) - 2; // MIDI 0 = C-2, MIDI 24 = C0, MIDI 60 = C3, MIDI 127 = G8
        char buf[5];
        buf[0] = noteLetters[n % 12][0];
        buf[1] = noteLetters[n % 12][1];
        if (oct < 0) {
            buf[2] = '-';
            buf[3] = static_cast<char>('0' + (-oct));
        } else {
            buf[2] = static_cast<char>('0' + oct);
            buf[3] = ' ';
        }
        buf[4] = '\0';
        writeStr(B11 + 0x0400 + n * 4, buf, 4, false);
    }

    // 4. $6600: System / MIDI Menu Labels (14 bytes each)
    const char* sysLabels[12] = {
        "MIDI Ch       ", "Device Number ", "Bulk Protect  ", "Program Chg   ",
        "Control Chg   ", "Pitch Bend    ", "Note On/Off   ", "Local Control ",
        "SysEx Enable  ", "Active Sense  ", "Cartridge     ", "Master Tune   "
    };
    for (int i = 0; i < 12; ++i)
        writeStr(B11 + 0x0600 + i * 14, sysLabels[i], 14, false);

    // 5. $7180 (Bank A) & $7980 (Bank B): 64 x 26-byte Additional Voice Parameter blocks each
    for (int i = 0; i < 64; ++i) {
        std::memcpy(&rom_[B11 + 0x1180 + i * 26], addPacked.data(), 26);
        std::memcpy(&rom_[B11 + 0x1980 + i * 26], addPacked.data(), 26);
    }

    // =========================================================================
    // BANKS $12 & $13 (offset 0x4000 .. 0x7FFF): 128 Preset FM Voices (A & B)
    // =========================================================================
    generatePresetBank(0, &rom_[0x4000]); // Bank A (64 voices)
    generatePresetBank(1, &rom_[0x6000]); // Bank B (64 voices)
}

} // namespace tx802
