#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

namespace tx802::faceplate {

class PowerCap : public juce::Component, public juce::SettableTooltipClient {
public:
    PowerCap();
    std::function<void()> onClick;
    void paint(juce::Graphics&) override {}
    void mouseUp(const juce::MouseEvent& e) override;
};

class CartridgeSlot : public juce::Component, public juce::SettableTooltipClient {
public:
    CartridgeSlot();
    std::function<void()> onClick;
    void paint(juce::Graphics&) override {}
    void mouseUp(const juce::MouseEvent& e) override;
};

class PhonesJack : public juce::Component, public juce::SettableTooltipClient {
public:
    PhonesJack();
    void paint(juce::Graphics&) override {}
};

} // namespace tx802::faceplate
