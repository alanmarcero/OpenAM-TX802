#pragma once

#include <array>
#include <cstdint>

namespace tx802 {

struct PackedVoiceSpec {
    struct Op {
        uint8_t r1, r2, r3, r4;
        uint8_t l1, l2, l3, l4;
        uint8_t bp, ld, rd, lc, rc;
        uint8_t rs, ams, kvs, ol;
        uint8_t mode, fc, ff, det;
    };
    std::array<Op, 6> op; // [0]=OP6 .. [5]=OP1
    uint8_t pr1, pr2, pr3, pr4;
    uint8_t pl1, pl2, pl3, pl4;
    uint8_t alg, fb, oks;
    uint8_t lfs, lfd, lpmd, lamd, lks, lfw, lpms;
    uint8_t trans;
    const char* name; // 10 chars
};

// Pack a 6-op FM voice into the exact 128-byte Yamaha DX7II/TX802 packed voice format
std::array<uint8_t, 128> packVoice128(const PackedVoiceSpec& v);

// Fill 8192-byte Bank A (64 voices, $12:$6000-$7FFF) or Bank B (64 voices, $13:$6000-$7FFF)
void generatePresetBank(int bankIndex, uint8_t* dst8192);

// Fill 64 factory Internal Performances (64 x 84 bytes at SRAM $4066-$5565)
void generateFactoryPerformances(uint8_t* dst5376);

} // namespace tx802
