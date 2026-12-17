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
};

} // namespace tx802::faceplate
