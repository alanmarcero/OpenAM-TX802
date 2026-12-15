#include "FMVoiceBank.h"
#include <algorithm>
#include <cstring>

namespace tx802 {

namespace {

constexpr uint8_t cl(int v, int lo, int hi) {
    return static_cast<uint8_t>(v < lo ? lo : (v > hi ? hi : v));
}

PackedVoiceSpec::Op makeOp(
    int r1, int r2, int r3, int r4,
    int l1, int l2, int l3, int l4,
    int ol, int fc, int ff = 0, int det = 7,
    int kvs = 2, int rs = 2, int ams = 0,
    int bp = 39, int ld = 0, int rd = 0, int lc = 0, int rc = 0, int mode = 0)
{
    PackedVoiceSpec::Op o{};
    o.r1 = cl(r1, 0, 99); o.r2 = cl(r2, 0, 99); o.r3 = cl(r3, 0, 99); o.r4 = cl(r4, 0, 99);
    o.l1 = cl(l1, 0, 99); o.l2 = cl(l2, 0, 99); o.l3 = cl(l3, 0, 99); o.l4 = cl(l4, 0, 99);
    o.bp = cl(bp, 0, 99); o.ld = cl(ld, 0, 99); o.rd = cl(rd, 0, 99);
    o.lc = cl(lc, 0, 3);  o.rc = cl(rc, 0, 3);
    o.rs = cl(rs, 0, 7);  o.ams = cl(ams, 0, 3); o.kvs = cl(kvs, 0, 7);
    o.ol = cl(ol, 0, 99); o.mode = cl(mode, 0, 1);
    o.fc = cl(fc, 0, 31); o.ff = cl(ff, 0, 99); o.det = cl(det, 0, 14);
    return o;
}

PackedVoiceSpec baseVoice(const char* name, int alg, int fb, int lfs = 35, int lpmd = 0, int lpms = 3, int lfw = 4) {
    PackedVoiceSpec v{};
    v.name = name;
    v.alg = cl(alg - 1, 0, 31); // 1-based DX7 alg -> 0-based
    v.fb = cl(fb, 0, 7);
    v.oks = 1;
    v.pr1 = 99; v.pr2 = 99; v.pr3 = 99; v.pr4 = 99;
    v.pl1 = 50; v.pl2 = 50; v.pl3 = 50; v.pl4 = 50;
    v.lfs = cl(lfs, 0, 99);
    v.lfd = 0;
    v.lpmd = cl(lpmd, 0, 99);
    v.lamd = 0;
    v.lks = 0;
    v.lfw = cl(lfw, 0, 5);
    v.lpms = cl(lpms, 0, 7);
    v.trans = 24; // C3
    for (int i = 0; i < 6; ++i)
        v.op[i] = makeOp(99, 70, 50, 65, 99, 80, 0, 0, 0, 1);
    return v;
}

// Archetype builders producing genuinely distinct, iconic 6-op FM instruments
PackedVoiceSpec buildEPiano(const char* name, int tineRatio, int tineLvl, int warmth, int decay, int detuneSpread, int chorusLfo) {
    // Alg 5: [6->5] + [4->3] + [2->1] (classic DX7 E.PIANO 1 topology!)
    auto v = baseVoice(name, 5, 6, 34, chorusLfo, 3, 4);
    // Pair 3 (OP6->OP5): Bell tine transient
    v.op[0] = makeOp(99, 68, 42, 60, 99, 65, 0, 0, tineLvl, tineRatio, 0, 7 + detuneSpread, 6, 4);
    v.op[1] = makeOp(99, 55, 36, 58, 99, 75, 0, 0, 78, 1, 0, 7 - detuneSpread, 3, 3, 0, 39, 0, 20, 0, 1);
    // Pair 2 (OP4->OP3): Warm body
    v.op[2] = makeOp(96, 52, 30, 55, 99, 72, 0, 0, warmth, 1, 0, 7 + 1, 4, 2);
    v.op[3] = makeOp(98, decay, 26, 56, 99, 85, 0, 0, 97, 1, 0, 7 - 1, 2, 2);
    // Pair 1 (OP2->OP1): Fundamental sustain + stereo warmth
    v.op[4] = makeOp(95, 58, 34, 58, 99, 78, 0, 0, warmth + 6, 14, 0, 7, 5, 3);
    v.op[5] = makeOp(99, decay + 2, 24, 58, 99, 86, 0, 0, 99, 1, 0, 7 + detuneSpread, 2, 2);
    return v;
}

PackedVoiceSpec buildFmBass(const char* name, int modIndex, int snapDecay, int ratio2, int fb, int subLvl) {
    // Alg 16 / Alg 1: punchy 6-op FM bass (Lately / Solid Bass style)
    auto v = baseVoice(name, 16, fb, 28, 0, 2, 0);
    // Carriers: OP1 (op[5]). Modulators: OP2->OP1, OP4->OP3->OP1, OP6->OP5->OP1
    v.op[0] = makeOp(99, snapDecay, 50, 75, 99, 45, 0, 0, modIndex, ratio2, 0, 8, 5, 2);
    v.op[1] = makeOp(99, snapDecay + 8, 45, 72, 99, 55, 0, 0, 74, 1, 0, 6, 4, 2);
    v.op[2] = makeOp(99, 74, 55, 75, 99, 30, 0, 0, 68, 2, 0, 7, 5, 3);
    v.op[3] = makeOp(99, 64, 48, 70, 99, 60, 0, 0, subLvl, 0, 0, 7, 3, 2); // 0.5x sub
    v.op[4] = makeOp(99, snapDecay + 4, 42, 74, 99, 62, 0, 0, modIndex - 4, 1, 0, 8, 4, 2);
    v.op[5] = makeOp(99, 62, 42, 72, 99, 82, 40, 0, 99, 1, 0, 7, 2, 1);
    return v;
}

PackedVoiceSpec buildBrass(const char* name, int atk, int bright, int fb, int detune) {
    // Alg 22: [6->5,4,3] + [2->1] or Alg 18 / Alg 2: rich poly brass
    auto v = baseVoice(name, 2, fb, 36, 4, 3, 4);
    v.op[0] = makeOp(atk, 55, 40, 60, 99, 86, 78, 0, bright, 1, 0, 7 + detune, 4, 2);
    v.op[1] = makeOp(atk + 4, 58, 42, 62, 99, 88, 82, 0, 82, 1, 0, 7 - detune, 3, 2);
    v.op[2] = makeOp(atk + 8, 60, 44, 62, 99, 90, 84, 0, 78, 2, 0, 7, 3, 2);
    v.op[3] = makeOp(atk + 12, 65, 50, 64, 99, 92, 86, 0, 96, 1, 0, 7 + 1, 2, 1);
    v.op[4] = makeOp(atk + 2, 54, 40, 62, 99, 85, 76, 0, bright - 4, 1, 0, 7 - detune, 4, 2);
    v.op[5] = makeOp(atk + 10, 66, 52, 64, 99, 94, 88, 0, 99, 1, 0, 7 - 1, 2, 1);
    v.pr1 = 78; v.pr2 = 60; v.pr3 = 50; v.pr4 = 50;
    v.pl1 = 48; v.pl2 = 50; v.pl3 = 50; v.pl4 = 50; // subtle brass lip pitch scoop
    return v;
}

PackedVoiceSpec buildStringsPad(const char* name, int atk, int rel, int bright, int detune, int lfoSpd) {
    // Alg 5: 3 independent detuned carrier/modulator pairs -> lush ensemble strings/pad
    auto v = baseVoice(name, 5, 5, lfoSpd, 10, 3, 4);
    v.op[0] = makeOp(atk - 4, 45, 35, rel, 99, 90, 85, 0, bright, 2, 0, 7 + detune, 2, 1);
    v.op[1] = makeOp(atk, 50, 40, rel, 99, 94, 90, 0, 92, 1, 0, 7 + detune, 1, 1);
    v.op[2] = makeOp(atk - 6, 42, 34, rel, 99, 88, 82, 0, bright + 4, 1, 0, 7 - detune, 2, 1);
    v.op[3] = makeOp(atk + 2, 52, 42, rel, 99, 95, 92, 0, 95, 1, 0, 7 - detune, 1, 1);
    v.op[4] = makeOp(atk - 2, 48, 36, rel, 99, 88, 84, 0, bright - 4, 3, 0, 7, 2, 1);
    v.op[5] = makeOp(atk + 4, 54, 44, rel, 99, 96, 92, 0, 96, 1, 0, 7, 1, 1);
    return v;
}

PackedVoiceSpec buildBellMallet(const char* name, int inharmCoarse, int inharmFine, int decay, int shimmer) {
    // Alg 5: crystalline FM bells / tubular / marimba / kalimba
    auto v = baseVoice(name, 5, 4, 38, 2, 2, 4);
    v.op[0] = makeOp(99, decay + 12, 30, decay, 99, 55, 0, 0, shimmer, inharmCoarse, inharmFine, 9, 5, 3);
    v.op[1] = makeOp(99, decay, 26, decay - 4, 99, 72, 0, 0, 92, 1, 0, 7, 3, 2);
    v.op[2] = makeOp(99, decay + 18, 34, decay + 4, 99, 48, 0, 0, shimmer - 6, inharmCoarse + 2, inharmFine / 2, 5, 5, 3);
    v.op[3] = makeOp(99, decay + 4, 28, decay, 99, 76, 0, 0, 90, 2, 0, 8, 3, 2);
    v.op[4] = makeOp(99, 82, 40, 62, 99, 30, 0, 0, 70, 7, 0, 7, 6, 4);
    v.op[5] = makeOp(99, decay - 2, 22, decay - 6, 99, 82, 0, 0, 97, 1, 0, 6, 2, 2);
    return v;
}

PackedVoiceSpec buildOrgan(const char* name, int r6, int r5, int r4, int r3, int r2, int r1, int clickLvl, int rotLfo) {
    // Alg 32: 6 additive drawbar carriers!
    auto v = baseVoice(name, 32, 3, rotLfo, 6, 2, 4);
    v.op[0] = makeOp(99, 99, 99, 75, 99, 99, 99, 0, r6 > 0 ? 78 : 0, std::max(0, r6), 0, 8, 0, 1);
    v.op[1] = makeOp(99, 84, 70, 78, 99, 0, 0, 0, clickLvl, std::max(0, r5), 0, 7, 1, 2); // percussion harmonic
    v.op[2] = makeOp(99, 99, 99, 75, 99, 99, 99, 0, r4 > 0 ? 84 : 0, std::max(0, r4), 0, 6, 0, 1);
    v.op[3] = makeOp(99, 99, 99, 75, 99, 99, 99, 0, r3 > 0 ? 88 : 0, std::max(0, r3), 0, 7, 0, 1);
    v.op[4] = makeOp(99, 99, 99, 75, 99, 99, 99, 0, r2 > 0 ? 92 : 0, std::max(0, r2), 0, 8, 0, 1);
    v.op[5] = makeOp(99, 99, 99, 75, 99, 99, 99, 0, r1 > 0 ? 96 : 0, std::max(0, r1), 0, 7, 0, 1);
    return v;
}

PackedVoiceSpec buildPluckGuitar(const char* name, int bright, int decay, int fb, int bodyRatio) {
    // Alg 4 / Alg 14: plucked strings, harp, clav, guitar, koto
    auto v = baseVoice(name, 4, fb, 30, 0, 2, 4);
    v.op[0] = makeOp(99, decay + 16, 44, 65, 99, 42, 0, 0, bright, bodyRatio, 0, 8, 5, 3);
    v.op[1] = makeOp(99, decay + 10, 40, 62, 99, 55, 0, 0, 78, 1, 0, 7, 4, 2);
    v.op[2] = makeOp(99, decay, 34, 60, 99, 70, 0, 0, 94, 1, 0, 6, 3, 2);
    v.op[3] = makeOp(99, decay + 20, 48, 66, 99, 36, 0, 0, bright - 4, bodyRatio + 1, 0, 7, 5, 3);
    v.op[4] = makeOp(99, decay + 12, 38, 62, 99, 58, 0, 0, 74, 2, 0, 8, 4, 2);
    v.op[5] = makeOp(99, decay - 2, 30, 58, 99, 78, 0, 0, 98, 1, 0, 7, 2, 2);
    return v;
}

PackedVoiceSpec buildLead(const char* name, int fb, int bright, int ratio, int vibDepth) {
    // Alg 1: screaming sync/FM synth lead
    auto v = baseVoice(name, 1, fb, 42, vibDepth, 4, 4);
    v.op[0] = makeOp(99, 70, 50, 72, 99, 88, 84, 0, bright, ratio, 0, 9, 3, 1);
    v.op[1] = makeOp(99, 72, 52, 72, 99, 86, 80, 0, 80, 1, 0, 5, 3, 1);
    v.op[2] = makeOp(99, 74, 54, 72, 99, 90, 86, 0, 76, 2, 0, 7, 2, 1);
    v.op[3] = makeOp(99, 78, 60, 74, 99, 94, 90, 0, 96, 1, 0, 8, 1, 1);
    v.op[4] = makeOp(99, 68, 48, 70, 99, 84, 78, 0, bright - 4, 1, 0, 6, 3, 1);
    v.op[5] = makeOp(99, 80, 62, 74, 99, 96, 92, 0, 99, 1, 0, 7, 1, 1);
    return v;
}

PackedVoiceSpec buildChoirWoodwind(const char* name, int atk, int formantRatio, int breathLvl, int rel) {
    // Alg 20: shared modulator into 2 carriers + vocal formant pair
    auto v = baseVoice(name, 5, 5, 36, 8, 3, 4);
    v.op[0] = makeOp(atk + 10, 60, 45, rel, 99, 78, 65, 0, breathLvl, 7, 30, 8, 3, 2);
    v.op[1] = makeOp(atk + 4, 58, 44, rel, 99, 85, 80, 0, 74, formantRatio, 0, 7, 2, 1);
    v.op[2] = makeOp(atk, 54, 42, rel, 99, 88, 82, 0, 68, 2, 0, 6, 2, 1);
    v.op[3] = makeOp(atk, 56, 44, rel, 99, 92, 88, 0, 93, 1, 0, 8, 1, 1);
    v.op[4] = makeOp(atk + 2, 52, 40, rel, 99, 86, 80, 0, 62, 1, 0, 7, 2, 1);
    v.op[5] = makeOp(atk, 58, 46, rel, 99, 95, 92, 0, 98, 1, 0, 6, 1, 1);
    return v;
}

PackedVoiceSpec buildPercFx(const char* name, int pitchDrop, int decay, int noiseRatio, int fb) {
    // Alg 3 / Alg 19: FM percussion / synth drum / sci-fi FX
    auto v = baseVoice(name, 19, fb, 58, 0, 3, 5);
    v.op[0] = makeOp(99, decay + 10, 45, decay, 99, 25, 0, 0, 92, noiseRatio, 47, 11, 4, 2);
    v.op[1] = makeOp(99, decay, 40, decay, 99, 40, 0, 0, 86, 3, 19, 4, 3, 2);
    v.op[2] = makeOp(99, decay + 6, 42, decay, 99, 30, 0, 0, 90, 1, 0, 7, 3, 2);
    v.op[3] = makeOp(99, decay + 14, 50, decay, 99, 20, 0, 0, 80, 5, 71, 9, 4, 2);
    v.op[4] = makeOp(99, decay + 8, 44, decay, 99, 35, 0, 0, 84, 2, 0, 6, 3, 2);
    v.op[5] = makeOp(99, decay - 4, 38, decay, 99, 50, 0, 0, 99, 1, 0, 7, 2, 1);
    v.pr1 = 92; v.pr2 = 72; v.pr3 = 50; v.pr4 = 50;
    v.pl1 = cl(50 + pitchDrop, 0, 99); v.pl2 = 50; v.pl3 = 46; v.pl4 = 46;
    return v;
}

} // namespace

std::array<uint8_t, 128> packVoice128(const PackedVoiceSpec& v) {
    std::array<uint8_t, 128> out{};
    out.fill(0);
    for (int i = 0; i < 6; ++i) {
        const auto& o = v.op[i];
        int base = i * 17;
        out[base + 0] = o.r1 & 0x7F;
        out[base + 1] = o.r2 & 0x7F;
        out[base + 2] = o.r3 & 0x7F;
        out[base + 3] = o.r4 & 0x7F;
        out[base + 4] = o.l1 & 0x7F;
        out[base + 5] = o.l2 & 0x7F;
        out[base + 6] = o.l3 & 0x7F;
        out[base + 7] = o.l4 & 0x7F;
        out[base + 8] = o.bp & 0x7F;
        out[base + 9] = o.ld & 0x7F;
        out[base + 10] = o.rd & 0x7F;
        out[base + 11] = static_cast<uint8_t>(((o.rc & 3) << 2) | (o.lc & 3));
        out[base + 12] = static_cast<uint8_t>(((o.det & 0x0F) << 3) | (o.rs & 0x07));
        out[base + 13] = static_cast<uint8_t>(((o.kvs & 0x07) << 2) | (o.ams & 0x03));
        out[base + 14] = o.ol & 0x7F;
        out[base + 15] = static_cast<uint8_t>(((o.fc & 0x1F) << 1) | (o.mode & 0x01));
        out[base + 16] = o.ff & 0x7F;
    }
    out[102] = v.pr1 & 0x7F;
    out[103] = v.pr2 & 0x7F;
    out[104] = v.pr3 & 0x7F;
    out[105] = v.pr4 & 0x7F;
    out[106] = v.pl1 & 0x7F;
    out[107] = v.pl2 & 0x7F;
    out[108] = v.pl3 & 0x7F;
    out[109] = v.pl4 & 0x7F;
    out[110] = v.alg & 0x1F;
    out[111] = static_cast<uint8_t>(((v.oks & 1) << 3) | (v.fb & 7));
    out[112] = v.lfs & 0x7F;
    out[113] = v.lfd & 0x7F;
    out[114] = v.lpmd & 0x7F;
    out[115] = v.lamd & 0x7F;
    out[116] = static_cast<uint8_t>(((v.lpms & 7) << 4) | ((v.lfw & 7) << 1) | (v.lks & 1));
    out[117] = v.trans & 0x7F;

    for (int i = 0; i < 10; ++i) out[118 + i] = ' ';
    if (v.name) {
        for (int i = 0; i < 10 && v.name[i] != '\0'; ++i)
            out[118 + i] = static_cast<uint8_t>(v.name[i]);
    }
    return out;
}

void generatePresetBank(int bankIndex, uint8_t* dst8192) {
    std::array<PackedVoiceSpec, 64> voices{};
    if (bankIndex == 0) {
        // Bank A (Preset A01..A64): Studio Essentials, Keys, Basses, Brass, Strings, Bells
        voices[0]  = buildEPiano("E.PIANO 1 ", 14, 72, 68, 42, 2, 0);
        voices[1]  = buildEPiano("CRYSTAL EP", 14, 82, 64, 38, 3, 2);
        voices[2]  = buildEPiano("WARM RHODE", 7,  64, 74, 46, 2, 4);
        voices[3]  = buildEPiano("DYNO TINE ", 14, 86, 62, 40, 2, 0);
        voices[4]  = buildEPiano("WURLI REED", 3,  74, 76, 52, 1, 6);
        voices[5]  = buildEPiano("FM GRAND  ", 4,  68, 72, 48, 2, 0);
        voices[6]  = buildEPiano("HONKY PNO ", 5,  72, 74, 52, 5, 0);
        voices[7]  = buildEPiano("BALLAD EP ", 14, 76, 66, 34, 3, 3);

        voices[8]  = buildFmBass("SOLID BASS", 82, 68, 2, 6, 74);
        voices[9]  = buildFmBass("LATELY BS ", 86, 66, 4, 7, 78);
        voices[10] = buildFmBass("SYNTH BASS", 78, 62, 1, 6, 80);
        voices[11] = buildFmBass("SLAP FM BS", 88, 74, 3, 5, 68);
        voices[12] = buildFmBass("SUB FM BS ", 66, 56, 1, 3, 88);
        voices[13] = buildFmBass("HOUSE BASS", 84, 72, 2, 7, 72);
        voices[14] = buildFmBass("FRETLESS  ", 70, 52, 1, 4, 74);
        voices[15] = buildFmBass("ACID FM BS", 90, 70, 3, 7, 70);

        voices[16] = buildBrass("BRASS 1   ", 68, 82, 6, 2);
        voices[17] = buildBrass("ANALOG BRS", 64, 86, 7, 3);
        voices[18] = buildBrass("HORN SECT ", 60, 76, 5, 2);
        voices[19] = buildBrass("SYNTH BRAS", 74, 88, 7, 4);
        voices[20] = buildBrass("TRUMPET FM", 78, 80, 5, 1);
        voices[21] = buildBrass("FRNCH HORN", 56, 72, 4, 2);
        voices[22] = buildBrass("STAB BRASS", 86, 90, 7, 3);
        voices[23] = buildBrass("WARM BRASS", 58, 74, 5, 3);

        voices[24] = buildStringsPad("STRINGS 1 ", 44, 48, 74, 3, 32);
        voices[25] = buildStringsPad("ENSEMBLE  ", 40, 44, 78, 4, 36);
        voices[26] = buildStringsPad("WARM PAD  ", 34, 38, 64, 3, 28);
        voices[27] = buildStringsPad("SWEEP PAD ", 30, 36, 82, 4, 24);
        voices[28] = buildStringsPad("GLASS PAD ", 36, 40, 72, 5, 34);
        voices[29] = buildStringsPad("SOLINA FM ", 48, 52, 80, 4, 44);
        voices[30] = buildStringsPad("DARK DRONE", 28, 32, 66, 5, 22);
        voices[31] = buildStringsPad("CELLO SECT", 46, 50, 70, 2, 30);

        voices[32] = buildBellMallet("TUBULAR BL", 3, 50, 36, 84);
        voices[33] = buildBellMallet("CRYSTAL BL", 7, 14, 32, 82);
        voices[34] = buildBellMallet("MARIMBA   ", 4, 0,  62, 72);
        voices[35] = buildBellMallet("VIBRAPHONE", 3, 0,  46, 64);
        voices[36] = buildBellMallet("GLOCKENSPL", 5, 28, 42, 86);
        voices[37] = buildBellMallet("KALIMBA   ", 6, 12, 58, 78);
        voices[38] = buildBellMallet("STEEL DRUM", 2, 41, 52, 82);
        voices[39] = buildBellMallet("CHIME BELL", 9, 20, 30, 86);

        voices[40] = buildOrgan("FULL ORGAN", 8, 6, 4, 3, 2, 1, 76, 48);
        voices[41] = buildOrgan("JAZZ ORG 1", 0, 3, 4, 3, 2, 1, 88, 54);
        voices[42] = buildOrgan("PIPE ORGAN", 8, 4, 4, 2, 1, 0, 0,  22);
        voices[43] = buildOrgan("HOUSE ORG ", 0, 4, 3, 2, 1, 0, 92, 42);
        voices[44] = buildOrgan("GOSPEL ORG", 6, 3, 4, 3, 2, 1, 84, 58);
        voices[45] = buildOrgan("COMBO ORG ", 8, 5, 4, 2, 2, 1, 70, 46);
        voices[46] = buildOrgan("REED ORGAN", 4, 3, 3, 2, 1, 1, 40, 32);
        voices[47] = buildOrgan("CATHEDRAL ", 8, 6, 4, 3, 1, 0, 20, 18);

        voices[48] = buildPluckGuitar("CLAVINET  ", 86, 66, 6, 3);
        voices[49] = buildPluckGuitar("HARPSICHOD", 84, 58, 7, 4);
        voices[50] = buildPluckGuitar("FM GUITAR ", 78, 52, 5, 2);
        voices[51] = buildPluckGuitar("NYLON GTR ", 68, 50, 3, 2);
        voices[52] = buildPluckGuitar("CONC HARP ", 72, 44, 3, 3);
        voices[53] = buildPluckGuitar("KOTO PLUCK", 82, 56, 6, 5);
        voices[54] = buildPluckGuitar("SITAR FM  ", 88, 48, 7, 6);
        voices[55] = buildPluckGuitar("BANJO FM  ", 84, 64, 5, 4);

        voices[56] = buildLead("FM LEAD 1 ", 7, 86, 2, 10);
        voices[57] = buildLead("SYNC LEAD ", 7, 90, 3, 12);
        voices[58] = buildLead("SQUARE LD ", 5, 80, 2, 8);
        voices[59] = buildLead("FIFTH LEAD", 6, 82, 3, 6);
        voices[60] = buildChoirWoodwind("VOX CHOIR ", 44, 3, 64, 44);
        voices[61] = buildChoirWoodwind("BREATH FLT", 58, 2, 72, 56);
        voices[62] = buildChoirWoodwind("PAN FLUTE ", 62, 3, 76, 58);
        voices[63] = buildChoirWoodwind("SYNTH OBOE", 66, 4, 68, 60);
    } else {
        // Bank B (Preset B01..B64): Modern FM, Ethereal, Percussion, Ethnic, Splits, FX
        voices[0]  = buildEPiano("TX802 EP  ", 14, 78, 70, 40, 3, 2);
        voices[1]  = buildEPiano("CHORUS EP ", 14, 74, 72, 42, 4, 5);
        voices[2]  = buildEPiano("BELL PIANO", 7,  80, 66, 36, 2, 0);
        voices[3]  = buildEPiano("DREAM TINE", 14, 84, 62, 30, 4, 4);
        voices[4]  = buildEPiano("FUNK CLAV ", 5,  84, 78, 64, 1, 0);
        voices[5]  = buildEPiano("TACK PIANO", 6,  80, 74, 56, 3, 0);
        voices[6]  = buildEPiano("SOFT TINE ", 14, 62, 68, 38, 2, 3);
        voices[7]  = buildEPiano("CLUB PIANO", 3,  76, 76, 54, 2, 0);

        voices[8]  = buildFmBass("DEEP FM BS", 76, 60, 1, 5, 86);
        voices[9]  = buildFmBass("PUNCH BASS", 88, 74, 2, 7, 74);
        voices[10] = buildFmBass("RUBBER BS ", 82, 64, 3, 6, 76);
        voices[11] = buildFmBass("DIGI BASS ", 86, 70, 5, 6, 70);
        voices[12] = buildFmBass("MOOG FM BS", 80, 58, 1, 7, 82);
        voices[13] = buildFmBass("WOOD BASS ", 64, 62, 2, 3, 80);
        voices[14] = buildFmBass("ARP BASS  ", 84, 76, 2, 6, 72);
        voices[15] = buildFmBass("TECHNO BS ", 92, 72, 4, 7, 74);

        voices[16] = buildBrass("OBX FM BRS", 66, 84, 7, 4);
        voices[17] = buildBrass("JUPITER BR", 62, 82, 6, 3);
        voices[18] = buildBrass("SAXOPHONE ", 70, 78, 6, 1);
        voices[19] = buildBrass("TROMBONE  ", 64, 74, 5, 1);
        voices[20] = buildBrass("BIG BAND  ", 76, 86, 7, 3);
        voices[21] = buildBrass("POLY SAW  ", 80, 88, 7, 4);
        voices[22] = buildBrass("FM POLYSYN", 72, 82, 6, 3);
        voices[23] = buildBrass("SOFT FLUGL", 58, 68, 4, 2);

        voices[24] = buildStringsPad("HEAVEN PAD", 30, 34, 72, 4, 28);
        voices[25] = buildStringsPad("ICE SWEEP ", 32, 36, 84, 5, 36);
        voices[26] = buildStringsPad("ANALOG STR", 42, 46, 76, 3, 34);
        voices[27] = buildStringsPad("AMBIENT FM", 26, 30, 68, 5, 20);
        voices[28] = buildStringsPad("NEBULA PAD", 28, 32, 78, 4, 26);
        voices[29] = buildStringsPad("VELVET STR", 38, 42, 66, 3, 30);
        voices[30] = buildStringsPad("CYBER WASH", 34, 38, 86, 5, 40);
        voices[31] = buildStringsPad("SOLO VIOLN", 52, 56, 74, 1, 44);

        voices[32] = buildBellMallet("GAMELAN   ", 5, 37, 42, 86);
        voices[33] = buildBellMallet("ICE BELLS ", 11, 22, 34, 84);
        voices[34] = buildBellMallet("CELESTA   ", 4, 0,  48, 70);
        voices[35] = buildBellMallet("XYLOPHONE ", 3, 0,  72, 76);
        voices[36] = buildBellMallet("MUSIC BOX ", 8, 10, 44, 78);
        voices[37] = buildBellMallet("TEMPLE GNG", 2, 63, 24, 90);
        voices[38] = buildBellMallet("GLASS HARP", 6, 5,  36, 74);
        voices[39] = buildBellMallet("BELL TREE ", 13, 33, 30, 88);

        voices[40] = buildOrgan("DRAWBAR 88", 0, 0, 4, 3, 2, 1, 60, 46);
        voices[41] = buildOrgan("PERC ORG  ", 0, 5, 4, 3, 2, 1, 94, 50);
        voices[42] = buildOrgan("FARFISA FM", 8, 6, 4, 3, 2, 1, 78, 56);
        voices[43] = buildOrgan("VOX CONT  ", 6, 4, 3, 2, 1, 1, 66, 48);
        voices[44] = buildOrgan("ACCORDION ", 4, 3, 2, 2, 1, 1, 0,  38);
        voices[45] = buildOrgan("HARMONICA ", 5, 4, 3, 2, 1, 1, 0,  44);
        voices[46] = buildOrgan("SUB ORGAN ", 4, 2, 2, 1, 1, 0, 45, 34);
        voices[47] = buildOrgan("THEATRE OR", 8, 6, 4, 3, 2, 1, 74, 52);

        voices[48] = buildPluckGuitar("JAZZ GTR  ", 66, 54, 4, 2);
        voices[49] = buildPluckGuitar("DIST FM GT", 92, 48, 7, 3);
        voices[50] = buildPluckGuitar("12STR GTR ", 78, 48, 4, 2);
        voices[51] = buildPluckGuitar("LUTE PLUCK", 74, 56, 4, 3);
        voices[52] = buildPluckGuitar("SHAMISEN  ", 86, 66, 6, 4);
        voices[53] = buildPluckGuitar("PLUCK SYN ", 84, 60, 6, 2);
        voices[54] = buildPluckGuitar("PIZZICATO ", 68, 68, 3, 2);
        voices[55] = buildPluckGuitar("CIMBALOM  ", 82, 52, 5, 5);

        voices[56] = buildLead("SOLO LEAD ", 7, 88, 2, 14);
        voices[57] = buildLead("CHIPI LEAD", 6, 84, 4, 6);
        voices[58] = buildChoirWoodwind("ANGEL VOX ", 38, 4, 68, 40);
        voices[59] = buildChoirWoodwind("CLARINET  ", 64, 3, 58, 60);
        voices[60] = buildPercFx("FM KICK   ", 32, 70, 2, 5);
        voices[61] = buildPercFx("FM SNARE  ", 18, 72, 9, 7);
        voices[62] = buildPercFx("SYNTH TOM ", 26, 60, 3, 4);
        voices[63] = buildPercFx("SPACE ZAP ", 44, 54, 11, 7);
    }

    for (int i = 0; i < 64; ++i) {
        auto packed = packVoice128(voices[i]);
        std::memcpy(dst8192 + i * 128, packed.data(), 128);
    }
}

namespace {
struct PerfEntry {
    const char* name; // 20 chars
    std::array<uint8_t, 8> group;    // TG group assignment (0..7)
    std::array<uint8_t, 8> rxCh;     // 0..15=Ch1..16, 16=OMNI, 17=OFF
    std::array<uint8_t, 8> voice;    // 0..63 Int, 128..191 Preset A, 192..255 Preset B
    std::array<uint8_t, 8> vol;      // 0..99
    std::array<uint8_t, 8> detune;   // 0..14 (7=0)
    std::array<uint8_t, 8> altAssign;// 0/1
    std::array<uint8_t, 8> outAssign;// 0=off, 1=I(L), 2=II(R), 3=I+II
    std::array<uint8_t, 8> loLimit;  // 0..127
    std::array<uint8_t, 8> hiLimit;  // 0..127
    std::array<uint8_t, 8> shift;    // 0..48 (24=0)
};

void packPerformance84(const PerfEntry& p, uint8_t* dst) {
    for (int i = 0; i < 8; ++i)
        dst[0 + i] = static_cast<uint8_t>(((p.group[i] & 7) << 5) | (p.rxCh[i] & 0x1F));
    for (int i = 0; i < 8; ++i)
        dst[8 + i] = p.voice[i];
    for (int i = 0; i < 8; ++i)
        dst[16 + i] = 0x00; // Equal temperament
    for (int i = 0; i < 8; ++i)
        dst[24 + i] = p.vol[i];
    for (int i = 0; i < 8; ++i)
        dst[32 + i] = static_cast<uint8_t>(((p.detune[i] & 0x0F) << 3) | ((p.altAssign[i] & 1) << 2) | (p.outAssign[i] & 3));
    for (int i = 0; i < 8; ++i)
        dst[40 + i] = p.loLimit[i];
    for (int i = 0; i < 8; ++i)
        dst[48 + i] = p.hiLimit[i];
    for (int i = 0; i < 8; ++i)
        dst[56 + i] = static_cast<uint8_t>(p.shift[i] & 0x3F);
    for (int i = 0; i < 20; ++i)
        dst[64 + i] = ' ';
    for (int i = 0; i < 20 && p.name[i] != '\0'; ++i)
        dst[64 + i] = static_cast<uint8_t>(p.name[i]);
}

// Helper: 2-layer stereo 8-voice+8-voice (4 TGs Left, 4 TGs Right = 16 voices total on OMNI)
PerfEntry makeStereoLayer(const char* name, uint8_t vL, uint8_t vR, uint8_t volL = 95, uint8_t volR = 95, uint8_t detL = 6, uint8_t detR = 8, uint8_t shiftR = 24) {
    PerfEntry p{};
    p.name = name;
    // TG 0..3 grouped -> TG0 (8 voices, Mix I = Left); TG 4..7 grouped -> TG4 (8 voices, Mix II = Right)
    p.group = {0, 0, 0, 0, 4, 4, 4, 4};
    p.rxCh  = {16, 16, 16, 16, 16, 16, 16, 16}; // OMNI so any MIDI channel plays immediately!
    p.voice = {vL, vL, vL, vL, vR, vR, vR, vR};
    p.vol   = {volL, volL, volL, volL, volR, volR, volR, volR};
    p.detune = {detL, detL, detL, detL, detR, detR, detR, detR};
    p.altAssign = {0, 0, 0, 0, 0, 0, 0, 0};
    p.outAssign = {1, 1, 1, 1, 2, 2, 2, 2}; // Mix I (L) & Mix II (R) -> true TX802 stereo width!
    p.loLimit = {0, 0, 0, 0, 0, 0, 0, 0};
    p.hiLimit = {127, 127, 127, 127, 127, 127, 127, 127};
    p.shift   = {24, 24, 24, 24, shiftR, shiftR, shiftR, shiftR};
    return p;
}

// Helper: Full 16-voice polyphonic single voice (all 8 TGs grouped -> TG0, stereo Mix I+II)
PerfEntry make16VoicePoly(const char* name, uint8_t voice, uint8_t vol = 96) {
    PerfEntry p{};
    p.name = name;
    p.group = {0, 0, 0, 0, 0, 0, 0, 0};
    p.rxCh  = {16, 16, 16, 16, 16, 16, 16, 16}; // OMNI
    p.voice = {voice, voice, voice, voice, voice, voice, voice, voice};
    p.vol   = {vol, vol, vol, vol, vol, vol, vol, vol};
    p.detune = {7, 7, 7, 7, 7, 7, 7, 7};
    p.altAssign = {0, 0, 0, 0, 0, 0, 0, 0};
    p.outAssign = {3, 3, 3, 3, 3, 3, 3, 3}; // Mix I + II (Center stereo)
    p.loLimit = {0, 0, 0, 0, 0, 0, 0, 0};
    p.hiLimit = {127, 127, 127, 127, 127, 127, 127, 127};
    p.shift   = {24, 24, 24, 24, 24, 24, 24, 24};
    return p;
}

// Helper: Keyboard split (Lower = TG0..3, Upper = TG4..7)
PerfEntry makeSplit(const char* name, uint8_t vLo, uint8_t vHi, uint8_t splitNote = 59) {
    PerfEntry p{};
    p.name = name;
    p.group = {0, 0, 0, 0, 4, 4, 4, 4};
    p.rxCh  = {16, 16, 16, 16, 16, 16, 16, 16};
    p.voice = {vLo, vLo, vLo, vLo, vHi, vHi, vHi, vHi};
    p.vol   = {94, 94, 94, 94, 94, 94, 94, 94};
    p.detune = {7, 7, 7, 7, 7, 7, 7, 7};
    p.altAssign = {0, 0, 0, 0, 0, 0, 0, 0};
    p.outAssign = {3, 3, 3, 3, 3, 3, 3, 3};
    p.loLimit = {0, 0, 0, 0, static_cast<uint8_t>(splitNote + 1), static_cast<uint8_t>(splitNote + 1), static_cast<uint8_t>(splitNote + 1), static_cast<uint8_t>(splitNote + 1)};
    p.hiLimit = {splitNote, splitNote, splitNote, splitNote, 127, 127, 127, 127};
    p.shift   = {24, 24, 24, 24, 24, 24, 24, 24};
    return p;
}

// Helper: 8-Part Multitimbral (MIDI Ch 1..8 -> TG 1..8)
PerfEntry make8PartMulti(const char* name, std::array<uint8_t, 8> voices, std::array<uint8_t, 8> outs) {
    PerfEntry p{};
    p.name = name;
    p.group = {0, 1, 2, 3, 4, 5, 6, 7};
    p.rxCh  = {0, 1, 2, 3, 4, 5, 6, 7}; // MIDI Ch 1..8
    p.voice = voices;
    p.vol   = {92, 92, 92, 92, 92, 92, 92, 92};
    p.detune = {7, 7, 7, 7, 7, 7, 7, 7};
    p.altAssign = {0, 0, 0, 0, 0, 0, 0, 0};
    p.outAssign = outs;
    p.loLimit = {0, 0, 0, 0, 0, 0, 0, 0};
    p.hiLimit = {127, 127, 127, 127, 127, 127, 127, 127};
    p.shift   = {24, 24, 24, 24, 24, 24, 24, 24};
    return p;
}
} // namespace

void generateFactoryPerformances(uint8_t* dst5376) {
    constexpr uint8_t A = 128; // Preset A01..A64
    constexpr uint8_t B = 192; // Preset B01..B64

    std::array<PerfEntry, 64> perfs{};
    perfs[0]  = makeStereoLayer("TX802 STEREO E.PIANO", A + 0,  A + 1,  96, 94, 6, 8);
    perfs[1]  = makeStereoLayer("ANALOG FM BRASS WIDE", A + 17, A + 16, 95, 95, 5, 9);
    perfs[2]  = makeStereoLayer("CRYSTAL EP & WARMPAD", A + 1,  A + 26, 95, 84, 6, 8);
    perfs[3]  = make16VoicePoly("SOLID LATELY FM BASS", A + 9,  98);
    perfs[4]  = makeStereoLayer("WIDE SYMPHONIC STRNG", A + 24, A + 25, 94, 94, 5, 9);
    perfs[5]  = makeStereoLayer("HEAVEN BELLS & CHOIR", A + 33, A + 60, 88, 92, 6, 8);
    perfs[6]  = make8PartMulti ("8-PART STUDIO MULTI ", {A+0, A+8, A+16, A+24, A+32, A+40, A+48, A+56}, {3, 3, 1, 2, 1, 2, 3, 3});
    perfs[7]  = makeSplit      ("BASS / E.PIANO SPLIT", A + 8,  A + 0,  59);
    perfs[8]  = makeStereoLayer("DYNO RHODES CHORUS  ", A + 3,  B + 0,  95, 95, 5, 9);
    perfs[9]  = makeStereoLayer("BIG 80S SYNTH BRASS ", A + 19, B + 16, 95, 95, 4, 10);
    perfs[10] = makeStereoLayer("CATHEDRAL PIPE ORGAN", A + 42, A + 47, 94, 92, 6, 8);
    perfs[11] = makeStereoLayer("GLASS HARP & NEBULA ", B + 38, B + 28, 90, 90, 6, 8);
    perfs[12] = make16VoicePoly("E.PIANO 1  (16-VOX) ", A + 0,  98);
    perfs[13] = make16VoicePoly("TUBULAR BELLS 16-VOX", A + 32, 96);
    perfs[14] = make16VoicePoly("JAZZ ORGAN ROTARY   ", A + 41, 96);
    perfs[15] = make16VoicePoly("FUNK CLAVINET 16-VOX", A + 48, 97);

    // Fill remaining 48 performances with curated stereo layers, splits, 16-voice polys, and multis
    const char* extraNames[48] = {
        "BALLAD TINE & STRING", "OCTAVE FM GRAND     ", "DEEP SUB & HOUSE BS ", "HORNS & STRINGS SECT",
        "MARIMBA & VIBRAPHONE", "KOTO & SHAKUHACHI   ", "SYNC LEAD DUO WIDE  ", "SOLINA ENSEMBLE WIDE",
        "WURLI & ORGAN LAYER ", "STEEL DRUM & KALIMBA", "ANGEL VOX & ICE PAD ", "CLAV & BRASS STAB   ",
        "GOSPEL ORGAN STEREO ", "NYLON & 12-STR GTR  ", "CELLO & VIOLIN DUO  ", "FM POLY SAW STACK   ",
        "GAMELAN ORCHESTRA   ", "DREAM TINE AMBIENCE ", "OBX & JUPITER STACK ", "TECHNO ACID BASS    ",
        "BREATH FLUTE & HARP ", "PAN FLUTE & PAD     ", "GLOCKEN & MUSIC BOX ", "TEMPLE GONG DRONE   ",
        "HARPSICHORD STEREO  ", "SITAR & DRONE PAD   ", "JAZZ GUITAR & BASS  ", "FIFTH LEAD STACK    ",
        "CYBER WASH STEREO   ", "VELVET STRINGS WIDE ", "ACID / LEAD SPLIT   ", "BASS / BRASS SPLIT  ",
        "BASS / ORGAN SPLIT  ", "BASS / CLAV SPLIT   ", "STRINGS / BELL SPLIT", "PAD / FLUTE SPLIT   ",
        "8-PART FM BAND      ", "8-PART ORCHESTRA    ", "8-PART SYNTHWAVE    ", "8-PART PERC & FX    ",
        "TX802 EP  (16-VOX)  ", "WARM RHODES (16-VOX)", "CHORUS EP  (16-VOX) ", "HOUSE ORGAN (16-VOX)",
        "CONCERT HARP (16-VX)", "VOX CHOIR  (16-VOX) ", "FM LEAD 1  (16-VOX) ", "FM DRUM KIT (MULTI) "
    };

    for (int i = 0; i < 48; ++i) {
        int idx = 16 + i;
        if (i < 30) {
            uint8_t v1 = static_cast<uint8_t>(A + ((i * 2) % 64));
            uint8_t v2 = static_cast<uint8_t>(B + ((i * 2 + 1) % 64));
            uint8_t shift2 = (i == 1) ? 36 : 24; // Octave grand on #17
            perfs[idx] = makeStereoLayer(extraNames[i], v1, v2, 94, 92, 6, 8, shift2);
        } else if (i < 36) {
            uint8_t vLo = static_cast<uint8_t>(A + 8 + (i - 30));
            uint8_t vHi = static_cast<uint8_t>(A + ((i - 30) * 8) % 64);
            perfs[idx] = makeSplit(extraNames[i], vLo, vHi, 59);
        } else if (i < 40) {
            uint8_t base = static_cast<uint8_t>((i & 1) ? B : A);
            perfs[idx] = make8PartMulti(extraNames[i],
                {uint8_t(base+0), uint8_t(base+8), uint8_t(base+16), uint8_t(base+24),
                 uint8_t(base+32), uint8_t(base+40), uint8_t(base+48), uint8_t(base+56)},
                {3, 3, 1, 2, 1, 2, 3, 3});
        } else if (i < 47) {
            static constexpr uint8_t singleVoices[7] = {B+0, A+2, B+1, A+43, A+52, A+60, A+56};
            perfs[idx] = make16VoicePoly(extraNames[i], singleVoices[i - 40], 96);
        } else {
            perfs[idx] = make8PartMulti(extraNames[i],
                {B+60, B+61, B+62, B+63, A+8, A+0, A+16, A+56},
                {3, 3, 1, 2, 3, 3, 1, 2});
        }
    }

    for (int i = 0; i < 64; ++i) {
        packPerformance84(perfs[i], dst5376 + i * 84);
    }
}

} // namespace tx802
