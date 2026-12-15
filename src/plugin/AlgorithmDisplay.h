#pragma once

#include "../hw/TX802Board.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace tx802 {

// Live 6-operator FM Algorithm topology & operator readout component.
// Reads directly from the active TG's SRAM voice edit buffer ($2000 + tg*$200).
class AlgorithmDisplay : public juce::Component, public juce::SettableTooltipClient {
public:
    AlgorithmDisplay();

    void setVoiceInfo(const TX802Board::VoiceInspector& info, int selectedTg, bool romLoaded);
    void paint(juce::Graphics& g) override;

private:
    TX802Board::VoiceInspector info_{};
    int selectedTg_ = 0;
    bool romLoaded_ = false;
};

} // namespace tx802
