#pragma once

#include "PanelGeometry.h"

namespace tx802::faceplate {

juce::String primary(PanelKey key);
juce::String secondary(PanelKey key);
juce::String tertiary(PanelKey key);
juce::String silkText(SilkId id);
juce::String validateLabels();

} // namespace tx802::faceplate
