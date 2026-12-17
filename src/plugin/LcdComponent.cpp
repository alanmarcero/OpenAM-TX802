#include "LcdComponent.h"

namespace tx802 {

LcdComponent::LcdComponent() {
    setOpaque(false);
}

void LcdComponent::setSnapshot(const HD44780::Snapshot& snap, bool romLoaded, const juce::String& statusHint) {
    snap_ = snap;
    romLoaded_ = romLoaded;
    statusHint_ = statusHint;
    repaint();
}

void LcdComponent::setBlinkPhase(bool blinkHigh) {
    if (blinkHigh_ != blinkHigh) {
        blinkHigh_ = blinkHigh;
        if (snap_.blinkOn || snap_.cursorOn)
            repaint();
    }
}

void LcdComponent::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) {
    if (!onWheelStep || std::abs(wheel.deltaY) < 0.01f) return;
    onWheelStep(wheel.deltaY > 0.0f ? 1 : -1);
}

void LcdComponent::paint(juce::Graphics&) {}

} // namespace tx802
