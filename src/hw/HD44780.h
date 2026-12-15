#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace tx802 {

// Authentic Hitachi HD44780A00 2x40 dot-matrix LCD controller ($1600/$1601).
// Implements DDRAM, CGRAM (with read-back as used by TX802 firmware $FD52),
// 5x8 character ROM including arrows ($7E/$7F) and solid block ($FF), and cursor state.
class HD44780 {
public:
    static constexpr int COLS = 40;
    static constexpr int ROWS = 2;

    HD44780();

    void reset();

    // Bus interface ($1600 = command/status, $1601 = data)
    void writeCommand(uint8_t cmd);
    void writeData(uint8_t data);
    uint8_t readStatus() const;
    uint8_t readData();

    // Render / query helpers for UI & headless tests
    struct Snapshot {
        std::array<uint8_t, COLS> line0{};
        std::array<uint8_t, COLS> line1{};
        std::array<uint8_t, 64> cgram{};
        bool displayOn = true;
        bool cursorOn = false;
        bool blinkOn = false;
        int cursorRow = 0;
        int cursorCol = 0;
    };

    Snapshot snapshot() const;
    std::string lineString(int row) const;

    // 5x8 pixel bitmap for character code (0..7 = CGRAM, others = HD44780A00 CGROM)
    static std::array<uint8_t, 8> getGlyph(uint8_t code, const std::array<uint8_t, 64>& cgram);

private:
    std::array<uint8_t, 128> ddram_{};
    std::array<uint8_t, 64> cgram_{};

    uint8_t addrCounter_ = 0;
    bool inCgram_ = false;
    bool increment_ = true;
    bool displayShift_ = false;
    bool displayOn_ = true;
    bool cursorOn_ = false;
    bool blinkOn_ = false;
    uint8_t readBuf_ = 0;
};

} // namespace tx802
