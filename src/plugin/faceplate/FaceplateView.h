#pragma once

#include "../../hw/HD44780.h"
#include <juce_core/juce_core.h>
#include <array>

namespace tx802::faceplate {

struct FaceplateView {
    bool romLoaded = false;
    bool displayOn = false;
    bool blinkHigh = false;
    bool dragHover = false;
    bool cartInserted = false;
    HD44780::Snapshot lcd{};
    std::array<bool, 8> tgLedOn{};
    std::array<bool, 32> keyDown{};
    std::array<bool, 32> keyHover{};
    juce::String unpoweredLcdLine0;
    juce::String unpoweredLcdLine1;

    bool operator==(const FaceplateView& o) const noexcept {
        return romLoaded == o.romLoaded
            && displayOn == o.displayOn
            && blinkHigh == o.blinkHigh
            && dragHover == o.dragHover
            && cartInserted == o.cartInserted
            && lcd.displayOn == o.lcd.displayOn
            && lcd.cursorOn == o.lcd.cursorOn
            && lcd.blinkOn == o.lcd.blinkOn
            && lcd.cursorRow == o.lcd.cursorRow
            && lcd.cursorCol == o.lcd.cursorCol
            && lcd.line0 == o.lcd.line0
            && lcd.line1 == o.lcd.line1
            && lcd.cgram == o.lcd.cgram
            && tgLedOn == o.tgLedOn
            && keyDown == o.keyDown
            && keyHover == o.keyHover
            && unpoweredLcdLine0 == o.unpoweredLcdLine0
            && unpoweredLcdLine1 == o.unpoweredLcdLine1;
    }

    bool operator!=(const FaceplateView& o) const noexcept { return !(*this == o); }
};

} // namespace tx802::faceplate
