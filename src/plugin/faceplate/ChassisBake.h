#pragma once

#include <juce_graphics/juce_graphics.h>

namespace tx802::faceplate {

class ChassisBake {
public:
    const juce::Image& litChassis(int widthPx, int heightPx);
    const juce::Image& keyCap(int state);
    int bakeCount() const { return bakeCount_; }

private:
    juce::Image chassis_;
    juce::Image caps_[3];
    int bakedW_ = 0;
    int bakedH_ = 0;
    int bakeCount_ = 0;
};

} // namespace tx802::faceplate
