#pragma once

#include "ChassisBake.h"
#include "FaceplateView.h"

namespace tx802::faceplate {

class BloomPass;

class FaceplateFrame {
public:
    static void composite(juce::Image& target, const FaceplateView& view, ChassisBake& bake, BloomPass* bloomOrNull);
};

} // namespace tx802::faceplate
