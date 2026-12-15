#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace tx802 {

// Clean-room 32 KB Companion Data & Preset ROM (IC7/IC10, mapped to $6000-$7FFF
// via bank register $1200 values $10, $11, $12, $13).
// Provides exact Yamaha log-frequency, KLS, EG/OL, velocity, volume, and microtuning
// tables, CGRAM icon sets, 100 LCD screen templates, and 128 6-op FM Preset Voices.
// Also supports replacing the 32 KB image with an original user-supplied IC7/IC10 dump.
class CompanionDataRom {
public:
    static constexpr size_t SIZE = 32768; // 4 x 8 KB banks ($10..$13)

    CompanionDataRom();

    void buildCleanRoom();
    bool loadCustomRom(const std::vector<uint8_t>& data);
    bool isCustomLoaded() const { return customLoaded_; }

    uint8_t readBank(uint8_t bankIndex0to3, uint16_t offset0to1FFF) const {
        size_t idx = (static_cast<size_t>(bankIndex0to3 & 3) << 13) | (offset0to1FFF & 0x1FFF);
        return rom_[idx];
    }

    const std::array<uint8_t, SIZE>& raw() const { return rom_; }

private:
    void write16(size_t off, uint16_t val);
    void writeStr(size_t off, const char* str, size_t maxLen, bool nullTerminate);

    std::array<uint8_t, SIZE> rom_{};
    bool customLoaded_ = false;
};

} // namespace tx802
