#include "FactoryHits.h"

namespace tx802::faceplate {

void PowerCap::mouseUp(const juce::MouseEvent& e) {
    if (e.mouseWasClicked() && onClick)
        onClick();
}

void CartridgeSlot::mouseUp(const juce::MouseEvent& e) {
    if (e.mouseWasClicked() && onClick)
        onClick();
}

PhonesJack::PhonesJack() {
    setTooltip("Phones monitor the plugin outputs. Performance volume is on the LCD.");
}

} // namespace tx802::faceplate
