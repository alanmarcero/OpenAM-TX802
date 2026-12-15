#include "FMVoiceBank.h"
#include <algorithm>
#include <cstring>

namespace tx802 {

namespace {

constexpr uint8_t cl(int v, int lo, int hi) {
    return static_cast<uint8_t>(v < lo ? lo : (v > hi ? hi : v));
}

// Operator helper (NOTE: in DX7/TX802 voice order, v.op[0] = OP6 ... v.op[5] = OP1!)
PackedVoiceSpec::Op op(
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

PackedVoiceSpec makeVoice(
    const char* name, int alg1to32, int fb,
    int lfs = 35, int lfd = 0, int lpmd = 0, int lamd = 0, int lpms = 3, int lfw = 4, int trans = 24)
{
    PackedVoiceSpec v{};
    v.name = name;
    v.alg  = cl(alg1to32 - 1, 0, 31);
    v.fb   = cl(fb, 0, 7);
    v.oks  = 1;
    v.pr1  = 99; v.pr2 = 99; v.pr3 = 99; v.pr4 = 99;
    v.pl1  = 50; v.pl2 = 50; v.pl3 = 50; v.pl4 = 50;
    v.lfs  = cl(lfs, 0, 99);
    v.lfd  = cl(lfd, 0, 99);
    v.lpmd = cl(lpmd, 0, 99);
    v.lamd = cl(lamd, 0, 99);
    v.lks  = 0;
    v.lfw  = cl(lfw, 0, 5);
    v.lpms = cl(lpms, 0, 7);
    v.trans = cl(trans, 0, 48);
    for (int i = 0; i < 6; ++i)
        v.op[i] = op(99, 70, 50, 65, 99, 80, 0, 0, 0, 1);
    return v;
}

void setPeg(PackedVoiceSpec& v, int r1, int r2, int r3, int r4, int l1, int l2, int l3, int l4) {
    v.pr1 = cl(r1, 0, 99); v.pr2 = cl(r2, 0, 99); v.pr3 = cl(r3, 0, 99); v.pr4 = cl(r4, 0, 99);
    v.pl1 = cl(l1, 0, 99); v.pl2 = cl(l2, 0, 99); v.pl3 = cl(l3, 0, 99); v.pl4 = cl(l4, 0, 99);
}

// ============================================================================
// DISTINCT 6-OPERATOR FM VOICE DESIGNERS (AUTHENTIC DX7 / TX802 PROGRAMMING!)
// Every archetype uses true DX7 modulator levels (OL 80..99, L1..L3 88..99 where
// bright sustain is desired) and varied topologies across 20+ of the 32 algorithms.
// Reminder: v.op[0]=OP6, v.op[1]=OP5, v.op[2]=OP4, v.op[3]=OP3, v.op[4]=OP2, v.op[5]=OP1
// ============================================================================

// 1. Classic DX7 E.Piano 1 / Dyno Tine / Crystal EP (Alg 5: [6->5]+[4->3]+[2->1])
PackedVoiceSpec vEPiano(const char* name, int tineRatio, int tineOL, int bodyOL, int bodyRatio, int decay, int det, int tremAmd = 0, int tremSpd = 38) {
    auto v = makeVoice(name, 5, 6, tremSpd, 0, 0, tremAmd, 3, 4);
    int ams = tremAmd > 0 ? 2 : 0;
    // OP6->OP5: sparkling metallic tine transient (fast decay into pure glass tail)
    v.op[0] = op(99, 72, 46, 62, 99, 72, 0, 0, tineOL, tineRatio, 0, 7 + det, 6, 4, 0, 39, 0, 32, 0, 0);
    v.op[1] = op(99, 54, 34, 58, 99, 82, 0, 0, 82, 1, 0, 7 - det, 2, 3, ams, 39, 0, 18, 0, 0);
    // OP4->OP3: warm Rhodes bark body
    v.op[2] = op(99, 58, 36, 56, 99, 76, 20, 0, bodyOL, bodyRatio, 0, 7 + 1, 5, 2, 0, 39, 0, 26, 0, 0);
    v.op[3] = op(99, decay, 28, 56, 99, 90, 0, 0, 98, 1, 0, 7 - 1, 1, 2, ams);
    // OP2->OP1: harmonic fundamental + bell shimmer
    v.op[4] = op(99, 64, 38, 60, 99, 82, 10, 0, tineOL - 4, tineRatio, 0, 7, 5, 3, 0, 39, 0, 28, 0, 0);
    v.op[5] = op(99, decay + 2, 26, 58, 99, 92, 0, 0, 99, 1, 0, 7 + det, 1, 2, ams);
    return v;
}

// 2. Wurlitzer Reed / Electric Clavi-EP (Alg 14: [(6+5)->4->3] + [2->1])
PackedVoiceSpec vWurliReed(const char* name, int barkOL, int reedRatio, int tremAmd, int tremSpd, int decay) {
    auto v = makeVoice(name, 14, 5, tremSpd, 0, 0, tremAmd, 2, 4);
    int ams = tremAmd > 0 ? 3 : 0;
    v.op[0] = op(99, 78, 50, 68, 99, 62, 0, 0, barkOL, reedRatio, 0, 8, 6, 3);
    v.op[1] = op(99, 68, 42, 64, 99, 74, 35, 0, barkOL - 4, 2, 0, 6, 5, 2);
    v.op[2] = op(99, 56, 36, 62, 99, 86, 62, 0, 86, 1, 0, 7, 3, 2);
    v.op[3] = op(99, decay, 32, 64, 99, 90, 0, 0, 98, 1, 0, 7, 2, 2, ams);
    v.op[4] = op(99, 70, 44, 62, 99, 70, 20, 0, barkOL - 6, 3, 0, 8, 5, 3);
    v.op[5] = op(99, decay + 4, 34, 64, 99, 88, 0, 0, 96, 1, 0, 6, 2, 2, ams);
    return v;
}

// 3. Acoustic FM Grand / Tack / Honky-Tonk Piano (Alg 3: [6->5->4]+[3->2->1] or Alg 22)
PackedVoiceSpec vFmPiano(const char* name, int hammerOL, int brightOL, int detSpread, int decay, int alg = 3) {
    auto v = makeVoice(name, alg, 6, 30, 0, 0, 0, 2, 4);
    // Hammer thump + bright acoustic overtones rolling off smoothly across upper octaves
    v.op[0] = op(99, 84, 55, 70, 99, 52, 0, 0, hammerOL, 7, 0, 7 + detSpread, 6, 4, 0, 42, 0, 42, 0, 0);
    v.op[1] = op(99, 68, 42, 65, 99, 80, 30, 0, brightOL, 2, 0, 7 - detSpread, 4, 3, 0, 42, 0, 30, 0, 0);
    v.op[2] = op(99, decay, 32, 62, 99, 86, 0, 0, 97, 1, 0, 7 + detSpread, 2, 2);
    v.op[3] = op(99, 80, 48, 68, 99, 64, 0, 0, hammerOL - 4, 3, 0, 7 - detSpread, 5, 3, 0, 42, 0, 35, 0, 0);
    v.op[4] = op(99, 62, 38, 64, 99, 84, 36, 0, brightOL + 2, 1, 0, 7, 4, 3, 0, 42, 0, 28, 0, 0);
    v.op[5] = op(99, decay + 2, 30, 62, 99, 90, 0, 0, 99, 1, 0, 7 - detSpread, 2, 2);
    return v;
}

// 4. Punchy Solid / Lately / House / Acid / Slap / Fretless FM Bass (Varied Algs 16, 17, 18, 7, 10, 31!)
PackedVoiceSpec vSolidLatelyBass(const char* name, int alg, int fb, int biteOL, int biteR2, int ratioA, int ratioB, int subOL, int susL3 = 72) {
    auto v = makeVoice(name, alg, fb, 28, 0, 0, 0, 2, 0, 12); // -1 octave bass transpose!
    // Alg 16/17: [6->5 + 4->3 + 2] -> OP1 carrier! High modulator OL + snappy R2 = iconic TX81Z/DX7 metallic bass punch!
    v.op[0] = op(99, biteR2 + 6, 56, 78, 99, 78, 45, 0, biteOL, ratioA, 0, 8, 4, 2);
    v.op[1] = op(99, biteR2, 52, 76, 99, 84, 62, 0, 88, 1, 0, 6, 3, 2);
    v.op[2] = op(99, biteR2 + 12, 60, 78, 99, 62, 20, 0, biteOL - 2, ratioB, 0, 7, 5, 3);
    v.op[3] = op(99, 70, 50, 74, 99, 86, 72, 0, subOL, 0, 0, 7, 2, 1); // 0.5x sub harmonic punch!
    v.op[4] = op(99, biteR2 + 2, 50, 76, 99, 88, 76, 0, biteOL + 2, 1, 0, 8, 3, 2);
    v.op[5] = op(99, 66, 46, 78, 99, 94, susL3, 0, 99, 1, 0, 7, 1, 1);
    return v;
}

PackedVoiceSpec vSub808Bass(const char* name, int clickOL, int pitchDrop, int decay) {
    // Alg 31: [6->5] + 4 + 3 + 2 + 1 -> ultra-deep clean sub bass with booming 808 pitch-drop punch!
    auto v = makeVoice(name, 31, 4, 24, 0, 0, 0, 2, 4, 12);
    v.op[0] = op(99, 86, 70, 80, 99, 25, 0, 0, clickOL, 3, 0, 7, 4, 2);
    v.op[1] = op(99, 78, 55, 76, 99, 55, 0, 0, 84, 1, 0, 7, 2, 1);
    v.op[2] = op(99, decay + 6, 40, 74, 99, 85, 65, 0, 86, 1, 0, 8, 1, 1);
    v.op[3] = op(99, decay, 38, 72, 99, 92, 78, 0, 96, 0, 0, 7, 1, 1); // 0.5x deep sub
    v.op[4] = op(99, decay + 2, 38, 74, 99, 90, 74, 0, 92, 0, 0, 6, 1, 1); // 0.5x stereo warmth
    v.op[5] = op(99, decay, 36, 72, 99, 96, 86, 0, 99, 1, 0, 7, 1, 1);
    setPeg(v, 95, 76, 50, 50, 50 + pitchDrop, 50, 50, 50);
    return v;
}

PackedVoiceSpec vSlapBass(const char* name, int popOL, int twangRatio) {
    // Alg 7: [(6(fb)->5 + 4)->3] + [2->1] — explosive thumb slap + bright string ring!
    auto v = makeVoice(name, 7, 7, 30, 0, 0, 0, 2, 4, 12);
    v.op[0] = op(99, 86, 60, 80, 99, 45, 0, 0, popOL, twangRatio, 0, 9, 6, 3);
    v.op[1] = op(99, 78, 54, 76, 99, 76, 30, 0, 92, 1, 0, 6, 4, 2);
    v.op[2] = op(99, 88, 65, 80, 99, 25, 0, 0, 94, 7, 0, 7, 6, 4); // thumb-click spike!
    v.op[3] = op(99, 64, 42, 76, 99, 88, 58, 0, 98, 1, 0, 7, 2, 2);
    v.op[4] = op(99, 72, 48, 74, 99, 82, 48, 0, 88, 2, 0, 8, 4, 2);
    v.op[5] = op(99, 60, 40, 74, 99, 92, 68, 0, 99, 1, 0, 7, 1, 1);
    return v;
}

PackedVoiceSpec vFretlessBass(const char* name, int mwahOL, int pitchScoop) {
    // Alg 10: [(6+5)->4] + [3(fb)->2->1] — singing vocal mwah swell & pitch glide!
    auto v = makeVoice(name, 10, 5, 36, 35, 8, 0, 3, 4, 12);
    v.op[0] = op(72, 62, 44, 70, 99, 86, 68, 0, mwahOL, 2, 0, 8, 4, 2);
    v.op[1] = op(82, 58, 40, 70, 99, 82, 60, 0, mwahOL - 6, 3, 0, 6, 4, 2);
    v.op[2] = op(90, 56, 38, 72, 99, 92, 76, 0, 96, 1, 0, 7, 2, 1);
    v.op[3] = op(76, 60, 44, 70, 99, 84, 70, 0, 84, 1, 0, 7, 3, 1);
    v.op[4] = op(84, 58, 42, 70, 99, 88, 76, 0, 86, 1, 0, 8, 3, 1);
    v.op[5] = op(94, 54, 38, 72, 99, 94, 82, 0, 99, 1, 0, 7, 1, 1);
    setPeg(v, 82, 64, 50, 50, 50 - pitchScoop, 50, 50, 50);
    return v;
}

PackedVoiceSpec vAcidMoogBass(const char* name, int alg, int fb, int rezOL, int rezRatio, int sweepR2) {
    // Alg 1 / Alg 18: cascading FM filter-resonance sweep (squelchy 303/Minimoog bite!)
    auto v = makeVoice(name, alg, fb, 32, 0, 0, 0, 2, 4, 12);
    v.op[0] = op(99, sweepR2, 54, 78, 99, 86, 52, 0, rezOL, rezRatio, 0, 8, 4, 2);
    v.op[1] = op(99, sweepR2 - 4, 50, 76, 99, 92, 66, 0, 94, 1, 0, 6, 3, 2);
    v.op[2] = op(99, sweepR2 - 8, 48, 76, 99, 94, 74, 0, 92, 1, 0, 7, 2, 1);
    v.op[3] = op(99, 72, 48, 78, 99, 96, 82, 0, 98, 1, 0, 8, 1, 1);
    v.op[4] = op(99, sweepR2 + 4, 52, 76, 99, 88, 62, 0, rezOL - 2, 2, 0, 6, 4, 2);
    v.op[5] = op(99, 70, 46, 78, 99, 96, 84, 0, 99, 1, 0, 7, 1, 1);
    return v;
}

// 5. Blazing DX7 Brass / Synth Brass / Horns / Trumpets (Algs 22, 18, 2, 7, 19, 10!)
PackedVoiceSpec vBrassDX(const char* name, int alg, int fb, int atk, int brightOL, int det, int lipScoop = 2, int rel = 66) {
    // Authentic DX7 ROM Brass programming: musical sawtooth harmonics with upper-key KLS rolloff so chords stay silky, never aliased!
    auto v = makeVoice(name, alg, fb, 38, 32, 10, 0, 3, 4);
    int topOL = std::min(88, brightOL - 6);
    int midOL = std::min(90, brightOL - 4);
    v.op[0] = op(atk - 4, 62, 44, rel, 99, 96, 92, 0, topOL, 1, 0, 7 + det, 3, 2, 0, 48, 0, 28, 0, 0);
    v.op[1] = op(atk,     64, 46, rel, 99, 95, 91, 0, midOL, 1, 0, 7 - det, 2, 2, 0, 48, 0, 24, 0, 0);
    v.op[2] = op(atk + 4, 66, 48, rel, 99, 94, 90, 0, midOL - 2, 2, 0, 7 + 1, 2, 2, 0, 48, 0, 24, 0, 0);
    v.op[3] = op(atk + 8, 70, 52, rel, 99, 97, 94, 0, 97, 1, 0, 7 - 1, 1, 1);
    v.op[4] = op(atk - 2, 60, 44, rel, 99, 95, 90, 0, midOL, 1, 0, 7 - det, 3, 2, 0, 48, 0, 26, 0, 0);
    v.op[5] = op(atk + 6, 72, 54, rel, 99, 98, 95, 0, 99, 1, 0, 7 + det, 1, 1);
    if (lipScoop > 0)
        setPeg(v, 84, 62, 50, 50, 50 - lipScoop, 50, 50, 50);
    return v;
}

// 6. Lush Bowed Strings, Ensemble, Cinema Sweep Pads & Dark Drones (Algs 2, 21, 5, 1, 19, 25, 4!)
PackedVoiceSpec vStringsPad(const char* name, int alg, int fb, int atk, int modAtk, int rel, int brightOL, int modRatio, int det, int lfoSpd, int lfoPmd, int subOct = 0) {
    // Now that YM3609 has real attack jump + convex attack curve, atk=44..58 swells smoothly and audibly!
    auto v = makeVoice(name, alg, fb, lfoSpd, 12, lfoPmd, 0, 3, 4);
    int baseFc = subOct ? 0 : 1; // 0 = 0.5x sub-octave!
    v.op[0] = op(modAtk, 52, 42, rel, 99, 96, 94, 0, brightOL, modRatio, 0, 7 + det, 2, 1);
    v.op[1] = op(atk,    56, 46, rel, 99, 97, 95, 0, 94, baseFc, 0, 7 + det, 1, 1);
    v.op[2] = op(modAtk - 2, 50, 40, rel, 99, 95, 92, 0, brightOL - 2, 1, 0, 7 - det, 2, 1);
    v.op[3] = op(atk + 2, 58, 48, rel, 99, 98, 96, 0, 96, 1, 0, 7 - det, 1, 1);
    v.op[4] = op(modAtk + 2, 54, 44, rel, 99, 96, 93, 0, brightOL - 4, modRatio + 1, 0, 7, 2, 1);
    v.op[5] = op(atk + 4, 60, 50, rel, 99, 98, 96, 0, 98, 1, 0, 7, 1, 1);
    return v;
}

// 7. Crystalline Tubular Bells, Glass Chimes, Gamelan, Temple Gong (Algs 5, 19, 23, 29!)
PackedVoiceSpec vBellChime(const char* name, int alg, int fb, int rA, int fA, int rB, int fB, int decay, int shimmerOL, int carrierHi = 2) {
    auto v = makeVoice(name, alg, fb, 36, 0, 4, 0, 2, 4);
    // Inharmonic bell overtones (classic DX7 1:3.50, 1:7.07, 1:5.14, 1:11.2 ratios!)
    v.op[0] = op(99, decay + 12, 36, decay + 4, 99, 82, 0, 0, shimmerOL, rA, fA, 10, 4, 3);
    v.op[1] = op(99, decay + 2,  28, decay,     99, 86, 0, 0, 94, 1, 0, 6, 2, 2);
    v.op[2] = op(99, decay + 16, 40, decay + 6, 99, 76, 0, 0, shimmerOL - 2, rB, fB, 4, 4, 3);
    v.op[3] = op(99, decay + 4,  30, decay,     99, 88, 0, 0, 92, carrierHi, 0, 9, 2, 2);
    v.op[4] = op(99, 84,         46, 66,        99, 52, 0, 0, shimmerOL - 6, rA + 4, fA / 2, 7, 5, 4);
    v.op[5] = op(99, decay,      26, decay - 2, 99, 92, 0, 0, 99, 1, 0, 7, 1, 2);
    return v;
}

// 8. Mallets: Marimba, Xylophone, Vibraphone (with real motor tremolo!), Kalimba, Steel Drum
PackedVoiceSpec vMallet(const char* name, int alg, int knockRatio, int knockFine, int knockOL, int bodyDecay, int tremAmd = 0, int tremSpd = 46, int pitchHit = 0) {
    auto v = makeVoice(name, alg, 4, tremSpd, 0, 0, tremAmd, 2, 4);
    int ams = tremAmd > 0 ? 3 : 0;
    // Ultra-fast woody/metallic strike transient (R2=86 -> L2=0) into warm resonant bar!
    v.op[0] = op(99, 88, 66, 78, 99, 0, 0, 0, knockOL, knockRatio, knockFine, 8, 5, 3);
    v.op[1] = op(99, bodyDecay + 4, 46, bodyDecay + 8, 99, 72, 0, 0, 88, 1, 0, 6, 2, 2, ams);
    v.op[2] = op(99, 84, 60, 74, 99, 20, 0, 0, knockOL - 8, knockRatio + 2, knockFine / 2, 7, 4, 3);
    v.op[3] = op(99, bodyDecay, 42, bodyDecay + 6, 99, 78, 0, 0, 94, 1, 0, 8, 2, 2, ams);
    v.op[4] = op(99, 90, 70, 80, 99, 0, 0, 0, knockOL - 4, 4, 0, 7, 5, 4);
    v.op[5] = op(99, bodyDecay - 2, 38, bodyDecay + 4, 99, 84, 0, 0, 99, 1, 0, 7, 1, 2, ams);
    if (pitchHit != 0)
        setPeg(v, 96, 78, 50, 50, 50 + pitchHit, 50, 50, 50);
    return v;
}

// 9. Organs: Hammond Drawbar B3, Jazz Perc, Pipe/Cathedral, House Stab, Gospel Leslie, Combo Vox/Farfisa, Accordion
PackedVoiceSpec vOrganDrawbar(const char* name, int alg, int fb,
                              int fc6, int ol6, int fc5, int ol5, int fc4, int ol4,
                              int fc3, int ol3, int fc2, int ol2, int fc1, int ol1,
                              int percOp5 = 0, int rotSpd = 46, int rotPmd = 8, int rotAmd = 0)
{
    auto v = makeVoice(name, alg, fb, rotSpd, 0, rotPmd, rotAmd, 3, 4);
    int ams = rotAmd > 0 ? 2 : 0;
    v.op[0] = op(99, 99, 99, 80, 99, 99, 99, 0, ol6, fc6, 0, 9, 0, 1, ams);
    if (percOp5) {
        // Authentic Hammond 2nd/3rd harmonic percussion ping (snaps to 0!)
        v.op[1] = op(99, 84, 72, 82, 99, 0, 0, 0, ol5, fc5, 0, 7, 1, 2, 0);
    } else {
        v.op[1] = op(99, 99, 99, 80, 99, 99, 99, 0, ol5, fc5, 0, 5, 0, 1, ams);
    }
    v.op[2] = op(99, 99, 99, 80, 99, 99, 99, 0, ol4, fc4, 0, 8, 0, 1, ams);
    v.op[3] = op(99, 99, 99, 80, 99, 99, 99, 0, ol3, fc3, 0, 6, 0, 1, ams);
    v.op[4] = op(99, 99, 99, 80, 99, 99, 99, 0, ol2, fc2, 0, 8, 0, 1, ams);
    v.op[5] = op(99, 99, 99, 80, 99, 99, 99, 0, ol1, fc1, 0, 7, 0, 1, ams);
    return v;
}

// 10. Plucks: Clavinet D6, Harpsichord, Guitars, Concert Harp, Koto, Sitar, Banjo, Shamisen, Pizzicato
PackedVoiceSpec vPluck(const char* name, int alg, int fb, int modOL, int rA, int rB, int decay, int rel, int pitchBend = 0) {
    auto v = makeVoice(name, alg, fb, 32, 0, 0, 0, 2, 4);
    v.op[0] = op(99, decay + 10, 48, rel, 99, 84, 30, 0, modOL, rA, 0, 9, 4, 3);
    v.op[1] = op(99, decay + 6,  42, rel, 99, 88, 45, 0, 90, 1, 0, 6, 3, 2);
    v.op[2] = op(99, decay,      36, rel, 99, 90, 0,  0, 96, 1, 0, 7, 2, 2);
    v.op[3] = op(99, decay + 14, 52, rel, 99, 76, 20, 0, modOL - 2, rB, 0, 8, 5, 3);
    v.op[4] = op(99, decay + 8,  44, rel, 99, 86, 40, 0, 88, 2, 0, 6, 3, 2);
    v.op[5] = op(99, decay - 2,  32, rel, 99, 92, 0,  0, 99, 1, 0, 7, 1, 2);
    if (pitchBend != 0)
        setPeg(v, 92, 74, 50, 50, 50 + pitchBend, 50, 50, 50);
    return v;
}

// 11. Screaming Leads: Distorted FM Lead, Hard-Sync Lead, Hollow Square, Fifth Power Lead, Chiptune
PackedVoiceSpec vSynthLead(const char* name, int alg, int fb, int brightOL, int r6, int r4, int r2, int carrier2Fc, int vibSpd, int vibDly, int vibDepth, int syncPeg = 0) {
    auto v = makeVoice(name, alg, fb, vibSpd, vibDly, vibDepth, 0, 4, 4);
    int topOL = std::min(88, brightOL - 8);
    int midOL = std::min(90, brightOL - 6);
    v.op[0] = op(99, 74, 54, 76, 99, 96, 93, 0, topOL, r6, 0, 9, 2, 1, 0, 51, 0, 26, 0, 0);
    v.op[1] = op(99, 76, 56, 76, 99, 95, 92, 0, midOL, 1, 0, 5, 2, 1, 0, 51, 0, 22, 0, 0);
    v.op[2] = op(99, 76, 56, 76, 99, 95, 92, 0, midOL - 2, r4, 0, 7, 2, 1, 0, 51, 0, 22, 0, 0);
    v.op[3] = op(99, 80, 60, 78, 99, 98, 96, 0, 97, carrier2Fc, 0, 8, 1, 1);
    v.op[4] = op(99, 74, 54, 76, 99, 95, 92, 0, midOL - 2, r2, 0, 6, 2, 1, 0, 51, 0, 24, 0, 0);
    v.op[5] = op(99, 82, 62, 78, 99, 99, 97, 0, 99, 1, 0, 7, 1, 1);
    if (syncPeg != 0)
        setPeg(v, 88, 66, 50, 50, 50 + syncPeg, 50, 50, 50);
    return v;
}

// 12. Choir & Expressive Breathy Woodwinds (Shakuhachi, Pan Flute, Oboe, Clarinet, Vocal Choir!)
PackedVoiceSpec vChoirWind(const char* name, int alg, int fb, int atk, int breathOL, int breathDecay, int formantFc, int rel, int vibDly = 28, int vibPmd = 12) {
    auto v = makeVoice(name, alg, fb, 40, vibDly, vibPmd, 0, 3, 4);
    // OP6: high-feedback chiff/breath burst (decays quickly on flutes, sustains softly on choir!)
    v.op[0] = op(94, breathDecay, 50, rel, 99, breathDecay > 70 ? 25 : 88, breathDecay > 70 ? 0 : 80, 0, breathOL, 7, 37, 10, 4, 2);
    v.op[1] = op(atk + 4, 62, 48, rel, 99, 95, 92, 0, 88, formantFc, 0, 8, 2, 1);
    v.op[2] = op(atk,     60, 46, rel, 99, 94, 90, 0, 82, 2, 0, 6, 2, 1);
    v.op[3] = op(atk,     62, 48, rel, 99, 96, 94, 0, 96, 1, 0, 8, 1, 1);
    v.op[4] = op(atk + 2, 58, 44, rel, 99, 92, 88, 0, 78, 1, 0, 7, 2, 1);
    v.op[5] = op(atk,     64, 50, rel, 99, 98, 96, 0, 99, 1, 0, 6, 1, 1);
    return v;
}

// 13. True FM Percussion & Sci-Fi FX (Kick, Snare, Simmons Tom, Space Zap!)
PackedVoiceSpec vFmKick(const char* name) {
    // Alg 5: booming sub sine body + punchy beater click + massive Pitch EG drop (+3 octaves -> fundamental!)
    auto v = makeVoice(name, 5, 6, 30, 0, 0, 0, 2, 4, 12);
    v.op[0] = op(99, 92, 80, 85, 99, 0, 0, 0, 96, 5, 31, 7, 3, 2); // beater click noise
    v.op[1] = op(99, 82, 68, 80, 99, 0, 0, 0, 92, 1, 0,  7, 2, 1);
    v.op[2] = op(99, 86, 70, 80, 99, 0, 0, 0, 92, 2, 0,  7, 2, 1);
    v.op[3] = op(99, 68, 56, 74, 99, 60, 0, 0, 99, 1, 0, 7, 1, 1);
    v.op[4] = op(99, 88, 72, 82, 99, 0, 0, 0, 88, 1, 0,  7, 2, 1);
    v.op[5] = op(99, 64, 52, 72, 99, 68, 0, 0, 99, 0, 0, 7, 1, 1); // 0.5x sub thump!
    setPeg(v, 99, 76, 58, 50, 86, 48, 42, 42);
    return v;
}

PackedVoiceSpec vFmSnare(const char* name) {
    // Alg 19: FB=7 chaotic white-noise snare wires + 200Hz drum shell pop!
    auto v = makeVoice(name, 19, 7, 45, 0, 0, 0, 2, 5);
    v.op[0] = op(99, 74, 58, 76, 99, 70, 0, 0, 99, 11, 73, 12, 3, 2); // max FB=7 noise generator!
    v.op[1] = op(99, 72, 56, 76, 99, 45, 0, 0, 96, 7,  41, 4,  2, 2);
    v.op[2] = op(99, 70, 54, 74, 99, 40, 0, 0, 94, 5,  19, 10, 2, 2);
    v.op[3] = op(99, 88, 74, 82, 99, 0,  0, 0, 92, 3,  0,  7,  3, 2);
    v.op[4] = op(99, 82, 66, 78, 99, 30, 0, 0, 90, 2,  0,  7,  2, 2);
    v.op[5] = op(99, 74, 58, 74, 99, 50, 0, 0, 98, 1,  0,  7,  1, 1);
    setPeg(v, 99, 82, 60, 50, 68, 48, 46, 46);
    return v;
}

PackedVoiceSpec vSynthTom(const char* name) {
    // Alg 5: classic 80s Simmons/DX7 laser-tom downward pitch sweep!
    auto v = makeVoice(name, 5, 6, 32, 0, 0, 0, 2, 4);
    v.op[0] = op(99, 86, 68, 76, 99, 15, 0, 0, 92, 3, 41, 9, 4, 2);
    v.op[1] = op(99, 64, 50, 68, 99, 55, 0, 0, 92, 1, 0,  7, 2, 1);
    v.op[2] = op(99, 80, 60, 74, 99, 30, 0, 0, 88, 2, 0,  6, 3, 2);
    v.op[3] = op(99, 62, 48, 66, 99, 62, 0, 0, 96, 1, 0,  8, 1, 1);
    v.op[4] = op(99, 84, 62, 74, 99, 20, 0, 0, 86, 4, 0,  7, 3, 2);
    v.op[5] = op(99, 60, 46, 66, 99, 66, 0, 0, 99, 1, 0,  7, 1, 1);
    setPeg(v, 99, 68, 52, 50, 76, 46, 42, 42);
    return v;
}

PackedVoiceSpec vSpaceZap(const char* name) {
    // Alg 1: wild sci-fi FM laser / Sample-&-Hold alien arpeggio FX!
    auto v = makeVoice(name, 1, 7, 74, 0, 58, 0, 6, 5); // fast S&H LFO pitch mod!
    v.op[0] = op(99, 62, 44, 64, 99, 96, 84, 0, 98, 9, 53, 11, 2, 1);
    v.op[1] = op(99, 64, 46, 64, 99, 94, 80, 0, 94, 3, 17, 5,  2, 1);
    v.op[2] = op(99, 66, 48, 64, 99, 92, 78, 0, 92, 2, 0,  8,  1, 1);
    v.op[3] = op(99, 58, 42, 62, 99, 94, 72, 0, 98, 1, 0,  7,  1, 1);
    v.op[4] = op(99, 60, 44, 62, 99, 94, 82, 0, 95, 7, 29, 6,  2, 1);
    v.op[5] = op(99, 56, 40, 62, 99, 96, 76, 0, 99, 1, 0,  7,  1, 1);
    setPeg(v, 96, 64, 48, 50, 88, 34, 58, 40);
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
    std::array<PackedVoiceSpec, 64> v{};
    if (bankIndex == 0) {
        // =====================================================================
        // BANK A (Preset A01..A64): Studio Icons across all 8 instrument groups
        // =====================================================================
        // A01..A08: Electric Pianos & Acoustic Keys (radically distinct topologies!)
        v[0]  = vEPiano   ("E.PIANO 1 ", 14, 80, 74, 1, 44, 2,  0, 34); // Classic DX7 ROM 1A E.Piano 1
        v[1]  = vEPiano   ("CRYSTAL EP", 14, 89, 70, 2, 38, 4,  0, 38); // Bright glassy chime EP
        v[2]  = vEPiano   ("WARM RHODE", 3,  74, 84, 1, 48, 2, 68, 44); // Suitcase Rhodes w/ warm tremolo!
        v[3]  = vEPiano   ("DYNO TINE ", 7,  88, 76, 1, 40, 3,  0, 32); // LA Studio Dyno-My-Piano bell tine
        v[4]  = vWurliReed("WURLI REED", 88, 3,  78, 50, 52);           // Barking Wurlitzer 200A w/ 5.5Hz tremolo!
        v[5]  = vFmPiano  ("FM GRAND  ", 86, 84, 2,  46, 3);            // Acoustic FM Concert Grand (Alg 3)
        v[6]  = vFmPiano  ("HONKY PNO ", 92, 90, 6,  52, 22);           // Wide detuned Saloon Honky-Tonk (Alg 22)
        v[7]  = vEPiano   ("BALLAD EP ", 11, 82, 72, 1, 34, 4, 34, 30); // Long shimmering ballad tine EP

        // A09..A16: Iconic FM Basses (6 different algorithms & distinct characters!)
        v[8]  = vSolidLatelyBass("SOLID BASS", 16, 6, 90, 72, 2, 1, 84, 72); // Punchy Solid Bass (Alg 16)
        v[9]  = vSolidLatelyBass("LATELY BS ", 16, 7, 94, 76, 3, 2, 86, 64); // Aggressive Lately FM Bass (Alg 16)
        v[10] = vAcidMoogBass   ("SYNTH BASS",  1, 7, 94, 1, 68);            // Fat Minimoog-style FM saw bass (Alg 1)
        v[11] = vSlapBass       ("SLAP FM BS", 94, 3);                       // Explosive thumb-slap FM bass (Alg 7)
        v[12] = vSub808Bass     ("SUB FM BS ", 84, 22, 46);                  // Deep 808 sub-octave thump (Alg 31)
        v[13] = vSolidLatelyBass("HOUSE BASS", 18, 6, 92, 80, 3, 4, 78, 48); // Hollow woody 90s House Bass (Alg 18)
        v[14] = vFretlessBass   ("FRETLESS  ", 88, 4);                       // Singing vocal mwah Fretless (Alg 10)
        v[15] = vAcidMoogBass   ("ACID FM BS", 17, 7, 98, 2, 74);            // Squelchy resonant 303 Acid FM (Alg 17)

        // A17..A24: Blazing FM Brass & Analog Polysynths (Algs 22, 18, 2, 7, 1, 10, 19, 5)
        v[16] = vBrassDX("BRASS 1   ", 22, 7, 70, 94, 3, 2, 66); // Classic DX7 ROM 1A Brass 1 (Alg 22)
        v[17] = vBrassDX("ANALOG BRS", 18, 7, 64, 96, 4, 2, 62); // Massive Oberheim/Prophet saw brass (Alg 18)
        v[18] = vBrassDX("HORN SECT ",  2, 5, 58, 88, 3, 1, 58); // Orchestral horn section (Alg 2)
        v[19] = vBrassDX("SYNTH BRAS",  7, 7, 78, 96, 5, 2, 64); // 80s Jump poly synth brass (Alg 7)
        v[20] = vBrassDX("TRUMPET FM",  1, 6, 82, 92, 1, 3, 72); // Biting solo trumpet w/ lip slur (Alg 1)
        v[21] = vBrassDX("FRNCH HORN", 10, 4, 54, 82, 2, 1, 56); // Mellow golden French horn (Alg 10)
        v[22] = vBrassDX("STAB BRASS", 19, 7, 99, 98, 4, 2, 78); // Instant razor funk horn stab (Alg 19)
        v[23] = vBrassDX("WARM BRASS",  5, 5, 62, 86, 4, 1, 58); // Soft velvety synth brass (Alg 5)

        // A25..A32: Lush Bowed Strings, Cinema Sweep Pads & Dark Drones (real YM3609 attacks!)
        v[24] = vStringsPad("STRINGS 1 ",  2, 7, 50, 46, 52, 90, 1, 4, 38, 12, 0); // Symphonic bowed strings
        v[25] = vStringsPad("ENSEMBLE  ", 21, 6, 48, 44, 48, 88, 2, 5, 42, 14, 0); // Lush 4-carrier orchestra
        v[26] = vStringsPad("WARM PAD  ",  5, 4, 44, 40, 42, 80, 1, 4, 30, 10, 0); // Velvety Juno warm pad
        v[27] = vStringsPad("SWEEP PAD ",  1, 7, 48, 34, 44, 96, 2, 5, 28,  8, 0); // Dramatic rising FM filter sweep!
        v[28] = vStringsPad("GLASS PAD ", 19, 5, 46, 42, 42, 88, 5, 5, 34, 12, 0); // Shimmering icy glass wash
        v[29] = vStringsPad("SOLINA FM ", 25, 6, 56, 54, 54, 90, 2, 6, 52, 18, 0); // Classic 70s string-machine chorus!
        v[30] = vStringsPad("DARK DRONE",  4, 7, 40, 34, 38, 92, 1, 6, 22, 10, 1); // Brooding sub-octave sci-fi drone!
        v[31] = vStringsPad("CELLO SECT",  3, 6, 52, 48, 52, 88, 1, 3, 36, 10, 1); // Rich dark bowed cellos (-1 oct)

        // A33..A40: Bells, Chimes & Expressive Mallets
        v[32] = vBellChime("TUBULAR BL",  5, 5,  3, 50,  7,  7, 36, 92, 2);        // Authentic DX7 Tubular Bells!
        v[33] = vBellChime("CRYSTAL BL", 19, 4, 11, 14,  5, 28, 34, 90, 2);        // Ethereal crystalline bell
        v[34] = vMallet   ("MARIMBA   ",  5, 4,  0, 88, 68,  0, 36, 0);            // Woody resonant marimba bar
        v[35] = vMallet   ("VIBRAPHONE",  5, 3,  0, 76, 48, 86, 48, 0);            // Jazz vibes w/ classic motor tremolo!
        v[36] = vBellChime("GLOCKENSPL", 29, 3,  6, 20,  9, 40, 44, 92, 4);        // Bright high steel glockenspiel
        v[37] = vMallet   ("KALIMBA   ", 13, 6, 18, 92, 62,  0, 32, 2);            // Metallic thumb-piano pluck
        v[38] = vMallet   ("STEEL DRUM", 20, 2, 41, 90, 56,  0, 36, 4);            // Caribbean calypso steel pan
        v[39] = vBellChime("CHIME BELL", 23, 4, 13, 33,  7, 71, 32, 92, 3);        // Shimmering wind chimes

        // A41..A48: Organs (Drawbar B3, Jazz Perc, Pipe, House, Gospel Leslie, Combo, Reed, Cathedral)
        v[40] = vOrganDrawbar("FULL ORGAN", 32, 3,  8, 86, 6, 84, 4, 90, 3, 88, 2, 94, 1, 98, 0, 48,  8,  0);
        v[41] = vOrganDrawbar("JAZZ ORG 1", 31, 4,  6, 86, 3, 96, 4, 82, 2, 92, 1, 98, 0, 92, 1, 56, 12, 36); // Percussive 888 B3!
        v[42] = vOrganDrawbar("PIPE ORGAN", 24, 5,  4, 86, 8, 88, 4, 92, 2, 96, 1, 98, 0, 96, 0, 22,  3,  0); // 16'+8'+4' Cathedral Pipe!
        v[43] = vOrganDrawbar("HOUSE ORG ", 32, 4,  4, 88, 3, 96, 2, 94, 1, 98, 0, 86, 1, 94, 1, 42,  6,  0); // Snappy 90s House Organ!
        v[44] = vOrganDrawbar("GOSPEL ORG", 29, 7,  2, 92, 4, 90, 3, 92, 2, 94, 1, 98, 0, 94, 0, 62, 16, 68); // Overdriven fast-Leslie B3!
        v[45] = vOrganDrawbar("COMBO ORG ", 28, 7,  1, 92, 2, 92, 3, 90, 4, 94, 2, 92, 1, 96, 0, 50, 14,  0); // Biting 60s Vox/Farfisa combo
        v[46] = vOrganDrawbar("REED ORGAN", 14, 6,  3, 86, 2, 88, 1, 90, 1, 96, 2, 86, 1, 98, 0, 34,  6,  0); // Warm breathing harmonium
        v[47] = vOrganDrawbar("CATHEDRAL ", 25, 6,  2, 90, 6, 88, 4, 92, 2, 94, 1, 98, 0, 98, 0, 18,  2,  0); // Massive Gothic organ

        // A49..A56: Plucked Strings, Clavinet, Harpsichord & Ethnic
        v[48] = vPluck("CLAVINET  ",  4, 7, 94, 3, 4, 68, 76,  0); // Ultra-funky Stevie Wonder D6 Clav!
        v[49] = vPluck("HARPSICHOD", 22, 7, 92, 2, 4, 58, 74,  0); // Buzzing Baroque Harpsichord
        v[50] = vPluck("FM GUITAR ", 14, 5, 86, 2, 3, 52, 66,  0); // Crisp clean chorused FM guitar
        v[51] = vPluck("NYLON GTR ",  5, 3, 80, 2, 1, 50, 62,  0); // Warm Spanish classical nylon guitar
        v[52] = vPluck("CONC HARP ", 26, 3, 82, 3, 2, 42, 56,  0); // Shimmering orchestral concert harp
        v[53] = vPluck("KOTO PLUCK",  7, 6, 92, 4, 5, 58, 68,  5); // Japanese Koto w/ plectrum pitch bend!
        v[54] = vPluck("SITAR FM  ", 18, 7, 96, 5, 6, 48, 64, -4); // Hypnotic buzzing Indian Sitar!
        v[55] = vPluck("BANJO FM  ", 12, 6, 92, 3, 4, 68, 74,  2); // Snappy country banjo twang

        // A57..A64: Screaming Leads, Choir & Expressive Woodwinds
        v[56] = vSynthLead("FM LEAD 1 ",  1, 7, 96, 2, 1, 1, 1, 46, 28, 16, 0); // Screaming Jan Hammer distorted lead
        v[57] = vSynthLead("SYNC LEAD ", 16, 7, 98, 3, 5, 2, 1, 44, 24, 14, 14); // Tearing hard-sync FM lead w/ PEG sweep!
        v[58] = vSynthLead("SQUARE LD ", 28, 5, 92, 2, 2, 2, 1, 42, 20, 12, 0); // Hollow woody odd-harmonic square lead
        v[59] = vSynthLead("FIFTH LEAD", 31, 6, 90, 2, 3, 3, 3, 40, 22, 10, 0); // Prog-rock power-fifth lead!
        v[60] = vChoirWind("VOX CHOIR ", 20, 5, 48, 86, 50, 3, 46, 22, 12);    // Ethereal "Ahhh" vowel formant choir
        v[61] = vChoirWind("BREATH FLT", 19, 7, 66, 96, 82, 2, 62, 32, 14);    // Expressive chiffy Shakuhachi flute!
        v[62] = vChoirWind("PAN FLUTE ",  5, 6, 68, 92, 78, 3, 60, 26, 12);    // Airy Andean panpipe
        v[63] = vChoirWind("SYNTH OBOE", 14, 6, 70, 90, 54, 4, 64, 30, 14);    // Nasal expressive double-reed oboe
    } else {
        // =====================================================================
        // BANK B (Preset B01..B64): Modern FM, Ethereal Layers, Ethnic & Drums/FX
        // =====================================================================
        v[0]  = vEPiano   ("TX802 EP  ", 14, 84, 78, 1, 42, 3,  0, 36);
        v[1]  = vEPiano   ("CHORUS EP ", 14, 82, 76, 1, 40, 5, 42, 40);
        v[2]  = vEPiano   ("BELL PIANO",  7, 90, 74, 2, 36, 3,  0, 32);
        v[3]  = vEPiano   ("DREAM TINE", 14, 88, 72, 1, 30, 5, 48, 28);
        v[4]  = vWurliReed("FUNK CLAV ", 94, 4,  0, 36, 64);
        v[5]  = vFmPiano  ("TACK PIANO", 94, 92, 4, 56, 3);
        v[6]  = vEPiano   ("SOFT TINE ", 11, 74, 72, 1, 38, 2, 54, 38);
        v[7]  = vFmPiano  ("CLUB PIANO", 90, 88, 2, 52, 5);

        v[8]  = vSub808Bass     ("DEEP FM BS", 88, 16, 44);
        v[9]  = vSolidLatelyBass("PUNCH BASS", 16, 7, 96, 78, 2, 3, 82, 58);
        v[10] = vSolidLatelyBass("RUBBER BS ", 18, 6, 92, 70, 3, 1, 86, 66);
        v[11] = vSlapBass       ("DIGI BASS ", 96, 5);
        v[12] = vAcidMoogBass   ("MOOG FM BS",  1, 7, 96, 1, 64);
        v[13] = vFretlessBass   ("WOOD BASS ", 82, 2);
        v[14] = vSolidLatelyBass("ARP BASS  ", 16, 6, 94, 82, 2, 4, 76, 40);
        v[15] = vAcidMoogBass   ("TECHNO BS ", 17, 7, 99, 4, 78);

        v[16] = vBrassDX("OBX FM BRS", 18, 7, 68, 96, 5, 2, 62);
        v[17] = vBrassDX("JUPITER BR", 22, 6, 64, 94, 4, 1, 60);
        v[18] = vBrassDX("SAXOPHONE ",  1, 6, 74, 92, 1, 4, 68);
        v[19] = vBrassDX("TROMBONE  ",  2, 6, 66, 88, 1, 2, 64);
        v[20] = vBrassDX("BIG BAND  ",  7, 7, 78, 96, 4, 2, 66);
        v[21] = vBrassDX("POLY SAW  ", 19, 7, 86, 98, 5, 0, 62);
        v[22] = vBrassDX("FM POLYSYN",  5, 6, 76, 92, 4, 0, 58);
        v[23] = vBrassDX("SOFT FLUGL", 10, 4, 60, 82, 2, 1, 58);

        v[24] = vStringsPad("HEAVEN PAD", 19, 5, 42, 38, 38, 86, 3, 5, 30, 12, 0);
        v[25] = vStringsPad("ICE SWEEP ",  1, 7, 46, 32, 40, 96, 5, 6, 36, 14, 0);
        v[26] = vStringsPad("ANALOG STR", 21, 7, 50, 46, 48, 92, 1, 5, 40, 14, 0);
        v[27] = vStringsPad("AMBIENT FM",  5, 4, 38, 34, 34, 84, 3, 6, 22, 10, 1);
        v[28] = vStringsPad("NEBULA PAD",  4, 6, 42, 36, 38, 92, 2, 6, 26, 12, 0);
        v[29] = vStringsPad("VELVET STR",  2, 5, 46, 42, 44, 86, 1, 4, 32, 10, 0);
        v[30] = vStringsPad("CYBER WASH", 19, 7, 44, 34, 42, 96, 7, 6, 44, 18, 0);
        v[31] = vStringsPad("SOLO VIOLN",  1, 6, 58, 54, 58, 90, 1, 1, 48, 16, 0);

        v[32] = vBellChime("GAMELAN   ", 19, 6,  5, 37,  9, 61, 42, 94, 2);
        v[33] = vBellChime("ICE BELLS ",  5, 4, 11, 22,  7, 14, 34, 92, 2);
        v[34] = vMallet   ("CELESTA   ",  5, 4,  0, 82, 50,  0, 34, 0);
        v[35] = vMallet   ("XYLOPHONE ",  5, 3,  0, 92, 76,  0, 34, 0);
        v[36] = vBellChime("MUSIC BOX ", 29, 3,  8, 10,  4,  5, 44, 88, 4);
        v[37] = vBellChime("TEMPLE GNG",  4, 7,  2, 63,  5, 81, 26, 98, 1);
        v[38] = vBellChime("GLASS HARP",  5, 3,  6,  5,  3,  2, 36, 86, 2);
        v[39] = vBellChime("BELL TREE ", 23, 5, 13, 33, 11, 51, 30, 96, 4);

        v[40] = vOrganDrawbar("DRAWBAR 88", 32, 3,  0, 0,  0, 0,  4, 82, 3, 88, 2, 94, 1, 98, 0, 48, 10, 24);
        v[41] = vOrganDrawbar("PERC ORG  ", 31, 4,  5, 84, 5, 98, 4, 84, 3, 88, 2, 92, 1, 98, 1, 52, 10,  0);
        v[42] = vOrganDrawbar("FARFISA FM", 28, 7,  8, 90, 6, 88, 4, 92, 3, 90, 2, 94, 1, 96, 0, 56, 16,  0);
        v[43] = vOrganDrawbar("VOX CONT  ", 29, 6,  6, 88, 4, 90, 3, 88, 2, 92, 1, 96, 1, 92, 0, 48, 12,  0);
        v[44] = vOrganDrawbar("ACCORDION ", 14, 6,  4, 88, 3, 88, 2, 92, 2, 92, 1, 96, 1, 98, 0, 38,  8,  0);
        v[45] = vOrganDrawbar("HARMONICA ",  1, 6,  5, 88, 4, 86, 3, 90, 2, 92, 1, 96, 1, 98, 0, 46, 14,  0);
        v[46] = vOrganDrawbar("SUB ORGAN ", 32, 3,  4, 82, 2, 88, 2, 86, 1, 94, 0, 96, 0, 98, 0, 34,  6,  0);
        v[47] = vOrganDrawbar("THEATRE OR", 24, 5,  8, 88, 6, 86, 4, 92, 3, 90, 2, 94, 1, 98, 0, 54, 18, 40);

        v[48] = vPluck("JAZZ GTR  ",  5, 4, 80, 2, 1, 54, 66,  0);
        v[49] = vPluck("DIST FM GT",  1, 7, 99, 3, 2, 46, 68,  0);
        v[50] = vPluck("12STR GTR ", 22, 5, 88, 2, 4, 48, 62,  0);
        v[51] = vPluck("LUTE PLUCK", 14, 4, 84, 3, 2, 56, 66,  0);
        v[52] = vPluck("SHAMISEN  ",  7, 7, 94, 4, 5, 68, 74,  4);
        v[53] = vPluck("PLUCK SYN ", 16, 7, 96, 2, 3, 62, 70,  0);
        v[54] = vPluck("PIZZICATO ",  5, 3, 82, 2, 1, 74, 76,  0);
        v[55] = vPluck("CIMBALOM  ", 26, 6, 92, 5, 3, 50, 62,  0);

        v[56] = vSynthLead("SOLO LEAD ",  1, 7, 97, 2, 2, 1, 1, 48, 24, 18, 0);
        v[57] = vSynthLead("CHIPI LEAD", 28, 7, 96, 4, 2, 2, 2, 56,  0, 12, 0);
        v[58] = vChoirWind("ANGEL VOX ", 20, 4, 44, 84, 46, 4, 42, 18, 12);
        v[59] = vChoirWind("CLARINET  ", 14, 5, 68, 86, 64, 2, 62, 28, 10);
        v[60] = vFmKick   ("FM KICK   ");
        v[61] = vFmSnare  ("FM SNARE  ");
        v[62] = vSynthTom ("SYNTH TOM ");
        v[63] = vSpaceZap ("SPACE ZAP ");
    }

    for (int i = 0; i < 64; ++i) {
        auto packed = packVoice128(v[i]);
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

// 2-layer true TX802 stereo (TG1..4 -> Mix I Left, TG5..8 -> Mix II Right, 8+8 = 16 voices on OMNI)
PerfEntry makeStereoLayer(const char* name, uint8_t vL, uint8_t vR,
                          uint8_t volL = 95, uint8_t volR = 95,
                          uint8_t detL = 6, uint8_t detR = 8,
                          uint8_t shiftL = 24, uint8_t shiftR = 24)
{
    PerfEntry p{};
    p.name = name;
    p.group     = {0, 0, 0, 0, 4, 4, 4, 4};
    p.rxCh      = {16, 16, 16, 16, 16, 16, 16, 16};
    p.voice     = {vL, vL, vL, vL, vR, vR, vR, vR};
    p.vol       = {volL, volL, volL, volL, volR, volR, volR, volR};
    p.detune    = {detL, detL, detL, detL, detR, detR, detR, detR};
    p.altAssign = {0, 0, 0, 0, 0, 0, 0, 0};
    p.outAssign = {1, 1, 1, 1, 2, 2, 2, 2};
    p.loLimit   = {0, 0, 0, 0, 0, 0, 0, 0};
    p.hiLimit   = {127, 127, 127, 127, 127, 127, 127, 127};
    p.shift     = {shiftL, shiftL, shiftL, shiftL, shiftR, shiftR, shiftR, shiftR};
    return p;
}

// Full 16-voice polyphonic single voice (all 8 TGs grouped -> TG1, centered Mix I+II)
PerfEntry make16VoicePoly(const char* name, uint8_t voice, uint8_t vol = 97, uint8_t shift = 24) {
    PerfEntry p{};
    p.name = name;
    p.group     = {0, 0, 0, 0, 0, 0, 0, 0};
    p.rxCh      = {16, 16, 16, 16, 16, 16, 16, 16};
    p.voice     = {voice, voice, voice, voice, voice, voice, voice, voice};
    p.vol       = {vol, vol, vol, vol, vol, vol, vol, vol};
    p.detune    = {7, 7, 7, 7, 7, 7, 7, 7};
    p.altAssign = {0, 0, 0, 0, 0, 0, 0, 0};
    p.outAssign = {3, 3, 3, 3, 3, 3, 3, 3};
    p.loLimit   = {0, 0, 0, 0, 0, 0, 0, 0};
    p.hiLimit   = {127, 127, 127, 127, 127, 127, 127, 127};
    p.shift     = {shift, shift, shift, shift, shift, shift, shift, shift};
    return p;
}

// Keyboard split (Lower <= splitNote = TG1..4, Upper > splitNote = TG5..8, OMNI)
PerfEntry makeSplit(const char* name, uint8_t vLo, uint8_t vHi, uint8_t splitNote = 59) {
    PerfEntry p{};
    p.name = name;
    p.group     = {0, 0, 0, 0, 4, 4, 4, 4};
    p.rxCh      = {16, 16, 16, 16, 16, 16, 16, 16};
    p.voice     = {vLo, vLo, vLo, vLo, vHi, vHi, vHi, vHi};
    p.vol       = {96, 96, 96, 96, 95, 95, 95, 95};
    p.detune    = {7, 7, 7, 7, 7, 7, 7, 7};
    p.altAssign = {0, 0, 0, 0, 0, 0, 0, 0};
    p.outAssign = {3, 3, 3, 3, 3, 3, 3, 3};
    p.loLimit   = {0, 0, 0, 0, static_cast<uint8_t>(splitNote + 1), static_cast<uint8_t>(splitNote + 1),
                   static_cast<uint8_t>(splitNote + 1), static_cast<uint8_t>(splitNote + 1)};
    p.hiLimit   = {splitNote, splitNote, splitNote, splitNote, 127, 127, 127, 127};
    p.shift     = {24, 24, 24, 24, 24, 24, 24, 24};
    return p;
}

// 8-Part Multitimbral (MIDI Ch 1..8 -> TG 1..8, 2 voices per TG)
PerfEntry make8PartMulti(const char* name, std::array<uint8_t, 8> voices, std::array<uint8_t, 8> outs) {
    PerfEntry p{};
    p.name = name;
    p.group     = {0, 1, 2, 3, 4, 5, 6, 7};
    p.rxCh      = {0, 1, 2, 3, 4, 5, 6, 7};
    p.voice     = voices;
    p.vol       = {95, 95, 95, 95, 95, 95, 95, 95};
    p.detune    = {7, 7, 7, 7, 7, 7, 7, 7};
    p.altAssign = {0, 0, 0, 0, 0, 0, 0, 0};
    p.outAssign = outs;
    p.loLimit   = {0, 0, 0, 0, 0, 0, 0, 0};
    p.hiLimit   = {127, 127, 127, 127, 127, 127, 127, 127};
    p.shift     = {24, 24, 24, 24, 24, 24, 24, 24};
    return p;
}

// 8-Zone Playable OMNI Drum & Percussion Kit across C1..C5!
PerfEntry makeDrumKit(const char* name, std::array<uint8_t, 8> voices,
                      std::array<uint8_t, 8> lo, std::array<uint8_t, 8> hi,
                      std::array<uint8_t, 8> outs)
{
    PerfEntry p{};
    p.name = name;
    p.group     = {0, 1, 2, 3, 4, 5, 6, 7};
    p.rxCh      = {16, 16, 16, 16, 16, 16, 16, 16}; // OMNI so every zone plays live on the keyboard!
    p.voice     = voices;
    p.vol       = {98, 96, 95, 94, 94, 94, 92, 92};
    p.detune    = {7, 7, 7, 7, 7, 7, 7, 7};
    p.altAssign = {0, 0, 0, 0, 0, 0, 0, 0};
    p.outAssign = outs;
    p.loLimit   = lo;
    p.hiLimit   = hi;
    p.shift     = {24, 24, 24, 24, 24, 24, 24, 24};
    return p;
}
} // namespace

void generateFactoryPerformances(uint8_t* dst5376) {
    // Exact Bank A (128..191) and Bank B (192..255) voice constants matching generatePresetBank()
    constexpr uint8_t A = 128;
    constexpr uint8_t B = 192;

    // Bank A indices:
    // Keys   : A+0 E.PIANO 1, A+1 CRYSTAL EP, A+2 WARM RHODE, A+3 DYNO TINE, A+4 WURLI REED, A+5 FM GRAND, A+6 HONKY PNO, A+7 BALLAD EP
    // Basses : A+8 SOLID BASS, A+9 LATELY BS, A+10 SYNTH BASS, A+11 SLAP FM BS, A+12 SUB FM BS, A+13 HOUSE BASS, A+14 FRETLESS, A+15 ACID FM BS
    // Brass  : A+16 BRASS 1, A+17 ANALOG BRS, A+18 HORN SECT, A+19 SYNTH BRAS, A+20 TRUMPET FM, A+21 FRNCH HORN, A+22 STAB BRASS, A+23 WARM BRASS
    // Strings: A+24 STRINGS 1, A+25 ENSEMBLE, A+26 WARM PAD, A+27 SWEEP PAD, A+28 GLASS PAD, A+29 SOLINA FM, A+30 DARK DRONE, A+31 CELLO SECT
    // Bells  : A+32 TUBULAR BL, A+33 CRYSTAL BL, A+34 MARIMBA, A+35 VIBRAPHONE, A+36 GLOCKENSPL, A+37 KALIMBA, A+38 STEEL DRUM, A+39 CHIME BELL
    // Organs : A+40 FULL ORGAN, A+41 JAZZ ORG 1, A+42 PIPE ORGAN, A+43 HOUSE ORG, A+44 GOSPEL ORG, A+45 COMBO ORG, A+46 REED ORGAN, A+47 CATHEDRAL
    // Plucks : A+48 CLAVINET, A+49 HARPSICHOD, A+50 FM GUITAR, A+51 NYLON GTR, A+52 CONC HARP, A+53 KOTO PLUCK, A+54 SITAR FM, A+55 BANJO FM
    // Leads  : A+56 FM LEAD 1, A+57 SYNC LEAD, A+58 SQUARE LD, A+59 FIFTH LEAD, A+60 VOX CHOIR, A+61 BREATH FLT, A+62 PAN FLUTE, A+63 SYNTH OBOE
    // Bank B indices:
    // Keys   : B+0 TX802 EP, B+1 CHORUS EP, B+2 BELL PIANO, B+3 DREAM TINE, B+4 FUNK CLAV, B+5 TACK PIANO, B+6 SOFT TINE, B+7 CLUB PIANO
    // Basses : B+8 DEEP FM BS, B+9 PUNCH BASS, B+10 RUBBER BS, B+11 DIGI BASS, B+12 MOOG FM BS, B+13 WOOD BASS, B+14 ARP BASS, B+15 TECHNO BS
    // Brass  : B+16 OBX FM BRS, B+17 JUPITER BR, B+18 SAXOPHONE, B+19 TROMBONE, B+20 BIG BAND, B+21 POLY SAW, B+22 FM POLYSYN, B+23 SOFT FLUGL
    // Strings: B+24 HEAVEN PAD, B+25 ICE SWEEP, B+26 ANALOG STR, B+27 AMBIENT FM, B+28 NEBULA PAD, B+29 VELVET STR, B+30 CYBER WASH, B+31 SOLO VIOLN
    // Bells  : B+32 GAMELAN, B+33 ICE BELLS, B+34 CELESTA, B+35 XYLOPHONE, B+36 MUSIC BOX, B+37 TEMPLE GNG, B+38 GLASS HARP, B+39 BELL TREE
    // Organs : B+40 DRAWBAR 88, B+41 PERC ORG, B+42 FARFISA FM, B+43 VOX CONT, B+44 ACCORDION, B+45 HARMONICA, B+46 SUB ORGAN, B+47 THEATRE OR
    // Plucks : B+48 JAZZ GTR, B+49 DIST FM GT, B+50 12STR GTR, B+51 LUTE PLUCK, B+52 SHAMISEN, B+53 PLUCK SYN, B+54 PIZZICATO, B+55 CIMBALOM
    // Leads/FX: B+56 SOLO LEAD, B+57 CHIPI LEAD, B+58 ANGEL VOX, B+59 CLARINET, B+60 FM KICK, B+61 FM SNARE, B+62 SYNTH TOM, B+63 SPACE ZAP

    std::array<PerfEntry, 64> p{};

    // --- 01..16: Flagship Showcase (radically different instrument on every single step!) ---
    p[0]  = makeStereoLayer("TX802 STEREO E.PIANO", A+0,  A+1,  96, 94, 5, 9);        // E.Piano 1 + Crystal EP
    p[1]  = makeStereoLayer("ANALOG FM BRASS WIDE", A+17, A+16, 95, 95, 4, 10);       // Analog Brass + DX7 Brass 1
    p[2]  = makeStereoLayer("CRYSTAL EP & WARMPAD", A+1,  A+26, 94, 88, 6, 8);        // Crystal EP + Warm Pad
    p[3]  = makeStereoLayer("SOLID LATELY FM BASS", A+9,  A+8,  98, 94, 6, 8);        // Lately BS + Solid Bass stereo punch
    p[4]  = makeStereoLayer("WIDE SYMPHONIC STRNG", A+24, A+25, 95, 95, 4, 10);       // Strings 1 + Ensemble Orchestra
    p[5]  = makeStereoLayer("HEAVEN BELLS & CHOIR", A+33, A+60, 88, 96, 6, 8);        // Crystal Bell + Vox Choir
    p[6]  = make8PartMulti ("8-PART STUDIO MULTI ", {A+0, A+8, A+16, A+24, A+32, A+41, A+48, A+56}, {3, 3, 1, 2, 1, 2, 3, 3});
    p[7]  = makeSplit      ("BASS / E.PIANO SPLIT", A+8,  A+0,  59);                  // Solid Bass (<C3) / E.Piano 1 (>=C3)
    p[8]  = makeStereoLayer("WURLI TREMOLO REED  ", A+4,  A+2,  96, 92, 6, 8);        // Barking Wurlitzer + Suitcase Rhodes!
    p[9]  = makeStereoLayer("BIG 80S SYNTH BRASS ", A+19, B+16, 95, 95, 3, 11);       // Synth Brass + OBX FM Brass
    p[10] = makeStereoLayer("CATHEDRAL PIPE ORGAN", A+42, A+47, 94, 94, 6, 8);        // Pipe Organ + Gothic Cathedral
    p[11] = makeStereoLayer("GLASS HARP & NEBULA ", B+38, B+28, 90, 94, 6, 8);        // Glass Harp + Nebula Cinema Pad
    p[12] = make16VoicePoly("E.PIANO 1  (16-VOX) ", A+0,  98);                        // Pure 16-voice E.Piano 1
    p[13] = make16VoicePoly("TUBULAR BELLS 16-VOX", A+32, 97);                        // Authentic DX7 Tubular Bells
    p[14] = makeStereoLayer("JAZZ ORGAN ROTARY B3", A+41, A+44, 95, 92, 6, 8);        // Jazz Perc B3 + Gospel Leslie
    p[15] = make16VoicePoly("FUNK CLAVINET 16-VOX", A+48, 98);                        // Stevie Wonder D6 Clavinet!

    // --- 17..46: Hand-Crafted Stereo Layers — EVERY SINGLE ONE MATCHES ITS EXACT NAME! ---
    p[16] = makeStereoLayer("BALLAD TINE & STRING", A+7,  B+29, 94, 90, 6, 8);        // Ballad EP + Velvet Strings
    p[17] = makeStereoLayer("OCTAVE FM GRAND     ", A+5,  B+7,  95, 88, 6, 8, 24, 36);// FM Grand + Octave Club Piano (+12st)
    p[18] = makeStereoLayer("DEEP SUB & HOUSE BS ", A+12, A+13, 96, 94, 7, 7);        // 808 Sub Bass + Woody House Bass
    p[19] = makeStereoLayer("HORNS & STRINGS SECT", A+18, A+24, 94, 92, 5, 9);        // Horn Section + Symphonic Strings
    p[20] = makeStereoLayer("MARIMBA & VIBRAPHONE", A+34, A+35, 96, 92, 6, 8);        // Marimba + Motor-Tremolo Vibraphone
    p[21] = makeStereoLayer("KOTO & SHAKUHACHI   ", A+53, A+61, 95, 94, 6, 8);        // Japanese Koto + Breath Flute!
    p[22] = makeStereoLayer("SYNC LEAD DUO WIDE  ", A+57, B+56, 96, 94, 4, 10);       // Hard-Sync Lead + Solo FM Lead
    p[23] = makeStereoLayer("SOLINA ENSEMBLE WIDE", A+29, B+26, 94, 94, 4, 10);       // Solina String Machine + Analog Str
    p[24] = makeStereoLayer("WURLI & ORGAN LAYER ", A+4,  B+40, 94, 90, 6, 8);        // Wurlitzer Reed + Drawbar 88 Organ
    p[25] = makeStereoLayer("STEEL DRUM & KALIMBA", A+38, A+37, 96, 94, 6, 8);        // Calypso Steel Drum + Kalimba
    p[26] = makeStereoLayer("ANGEL VOX & ICE PAD ", B+58, B+25, 94, 90, 5, 9);        // Angel Choir + Ice Sweep Pad
    p[27] = makeStereoLayer("CLAV & BRASS STAB   ", B+4,  A+22, 94, 96, 6, 8);        // Funk Clav + Razor Brass Stab
    p[28] = makeStereoLayer("GOSPEL ORGAN STEREO ", A+44, A+40, 95, 92, 5, 9);        // Gospel Leslie B3 + Full Organ
    p[29] = makeStereoLayer("NYLON & 12-STR GTR  ", A+51, B+50, 95, 94, 5, 9);        // Classical Nylon + 12-String Guitar
    p[30] = makeStereoLayer("CELLO & VIOLIN DUO  ", A+31, B+31, 96, 92, 6, 8);        // Cello Section + Solo Violin
    p[31] = makeStereoLayer("FM POLY SAW STACK   ", B+21, B+22, 95, 95, 3, 11);       // Poly Saw + FM Polysynth Stack
    p[32] = makeStereoLayer("GAMELAN ORCHESTRA   ", B+32, A+32, 95, 90, 5, 9);        // Balinese Gamelan + Tubular Bells
    p[33] = makeStereoLayer("DREAM TINE AMBIENCE ", B+3,  B+24, 94, 90, 5, 9);        // Dream Tine + Heaven Pad
    p[34] = makeStereoLayer("OBX & JUPITER STACK ", B+16, B+17, 95, 95, 4, 10);       // OBX FM Brass + Jupiter Brass
    p[35] = makeStereoLayer("TECHNO ACID FM BASS ", A+15, B+15, 97, 95, 6, 8);        // Acid 303 FM + Techno FM Bass
    p[36] = makeStereoLayer("BREATH FLUTE & HARP ", A+61, A+52, 94, 92, 6, 8);        // Shakuhachi Flute + Concert Harp
    p[37] = makeStereoLayer("PAN FLUTE & WARM PAD", A+62, A+26, 95, 90, 6, 8);        // Andean Pan Flute + Warm Pad
    p[38] = makeStereoLayer("GLOCKEN & MUSIC BOX ", A+36, B+36, 94, 94, 6, 8);        // Glockenspiel + Music Box
    p[39] = makeStereoLayer("TEMPLE GONG DRONE   ", B+37, A+30, 94, 94, 5, 9);        // Temple Gong + Dark Sub Drone
    p[40] = makeStereoLayer("HARPSICHORD STEREO  ", A+49, B+51, 96, 90, 5, 9);        // Baroque Harpsichord + Lute Pluck
    p[41] = makeStereoLayer("SITAR & DRONE PAD   ", A+54, A+30, 96, 88, 6, 8);        // Buzzing Indian Sitar + Dark Drone
    p[42] = makeStereoLayer("DISTORTED FM GUITAR ", B+49, A+50, 96, 90, 5, 9);        // Distorted FM Guitar + Clean Guitar
    p[43] = makeStereoLayer("FIFTH POWER LEAD    ", A+59, A+56, 95, 93, 5, 9);        // Power Fifth Lead + Screaming FM Lead
    p[44] = makeStereoLayer("CYBER WASH SWEEP    ", B+30, A+27, 94, 94, 4, 10);       // Cyber Wash + Evolving Sweep Pad
    p[45] = makeStereoLayer("HONKY TONK SALOON   ", A+6,  B+5,  95, 94, 4, 10);       // Honky-Tonk + Tack Piano!

    // --- 47..52: Curated Keyboard Splits (Lower <= B2, Upper >= C3) ---
    p[46] = makeSplit("ACID / SYNC SPLIT   ", A+15, A+57, 59); // Acid FM Bass / Hard-Sync Lead
    p[47] = makeSplit("BASS / BRASS SPLIT  ", A+9,  A+16, 59); // Lately Bass / Brass 1
    p[48] = makeSplit("BASS / ORGAN SPLIT  ", A+10, A+41, 59); // Synth Bass / Jazz Organ
    p[49] = makeSplit("SLAP / CLAV SPLIT   ", A+11, A+48, 59); // Slap FM Bass / Clavinet
    p[50] = makeSplit("CELLO / BELL SPLIT  ", A+31, A+33, 59); // Cello Section / Crystal Bells
    p[51] = makeSplit("FRETLESS / FLT SPLIT", A+14, A+61, 59); // Fretless Bass / Breath Flute

    // --- 53..56: 8-Part Multitimbral Setups (each with a DIFFERENT Ch 1 hero instrument!) ---
    p[52] = make8PartMulti("8-PART FM BAND      ", {A+16, A+11, A+4,  A+48, A+41, B+49, A+56, A+22}, {3, 3, 1, 2, 3, 1, 2, 3});
    p[53] = make8PartMulti("8-PART ORCHESTRA    ", {A+24, A+31, A+18, A+21, A+61, A+63, A+52, A+32}, {1, 2, 3, 3, 1, 2, 3, 3});
    p[54] = make8PartMulti("8-PART SYNTHWAVE    ", {A+10, B+21, A+57, A+27, B+53, B+30, B+15, B+63}, {3, 1, 2, 3, 1, 2, 3, 3});
    p[55] = make8PartMulti("8-PART WORLD ETHNIC ", {A+53, A+54, A+62, A+37, A+38, B+32, B+52, B+37}, {1, 2, 3, 1, 2, 3, 1, 2});

    // --- 57..63: Pure 16-Voice Single-Instrument Classics ---
    p[56] = make16VoicePoly("SLAP FM BS (16-VOX) ", A+11, 98);
    p[57] = make16VoicePoly("DYNO TINE  (16-VOX) ", A+3,  98);
    p[58] = make16VoicePoly("HOUSE ORGAN (16-VOX)", A+43, 98);
    p[59] = make16VoicePoly("SQUARE LEAD (16-VOX)", A+58, 98);
    p[60] = make16VoicePoly("CONCERT HARP (16-VX)", A+52, 98);
    p[61] = make16VoicePoly("VOX CHOIR  (16-VOX) ", A+60, 98);
    p[62] = make16VoicePoly("SPACE ZAP FX (16-VX)", B+63, 98);

    // --- 64: Full 8-Zone Playable OMNI FM Drum & Percussion Kit across the Keyboard! ---
    p[63] = makeDrumKit("FM DRUM & PERC KIT  ",
                        {B+60, B+61, B+62, B+37, A+38, B+52, B+63, B+39},
                        {  0,   43,   48,   55,   60,   67,   72,   79},
                        { 42,   47,   54,   59,   66,   71,   78,  127},
                        {  3,    3,    1,    2,    1,    2,    3,    3});

    for (int i = 0; i < 64; ++i) {
        packPerformance84(p[i], dst5376 + i * 84);
    }
}

} // namespace tx802
