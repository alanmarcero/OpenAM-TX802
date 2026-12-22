#pragma once

#include "../hw/HD44780.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

namespace tx802 {

class LcdComponent : public juce::Component, public juce::SettableTooltipClient {
public:
    LcdComponent();

    std::function<void(int delta)> onWheelStep;

    void setSnapshot(const HD44780::Snapshot& snap, bool romLoaded, const juce::String& statusHint);
    void setBlinkPhase(bool blinkHigh);
    void setScrollWheelEnabled(bool en) noexcept { scrollWheelEnabled_ = en; }

    void paint(juce::Graphics& g) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

private:
    HD44780::Snapshot snap_{};
    bool romLoaded_ = false;
    bool blinkHigh_ = true;
    bool scrollWheelEnabled_ = true;
    juce::String statusHint_;
};

} // namespace tx802
