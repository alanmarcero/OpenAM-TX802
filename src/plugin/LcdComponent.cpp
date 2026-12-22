#include "LcdComponent.h"

namespace tx802 {

LcdComponent::LcdComponent() {
    setOpaque(false);
}

void LcdComponent::setSnapshot(const HD44780::Snapshot& snap, bool romLoaded, const juce::String& statusHint) {
    snap_ = snap;
    romLoaded_ = romLoaded;
    statusHint_ = statusHint;
}

void LcdComponent::setBlinkPhase(bool blinkHigh) {
    blinkHigh_ = blinkHigh;
}

void LcdComponent::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) {
    if (!scrollWheelEnabled_ || !onWheelStep || std::abs(wheel.deltaY) < 0.01f) return;
    onWheelStep(wheel.deltaY > 0.0f ? 1 : -1);
}

void LcdComponent::paint(juce::Graphics&) {}

} // namespace tx802
