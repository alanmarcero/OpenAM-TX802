#include "FactoryHits.h"

namespace tx802::faceplate {

PowerCap::PowerCap() {
    setTitle("Power Switch");
    setTooltip("Power-cycle reset of the emulated TX802 motherboard");
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void PowerCap::mouseUp(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu() || e.mods.isAltDown() || e.mods.isMiddleButtonDown())
        return;
    if (e.mouseWasClicked() && onClick)
        onClick();
}

CartridgeSlot::CartridgeSlot() {
    setTitle("Cartridge Slot");
    setTooltip("Click to load a Virtual RAM4 Cartridge, TX802 ROM, or SysEx file");
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void CartridgeSlot::mouseUp(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu() || e.mods.isAltDown() || e.mods.isMiddleButtonDown())
        return;
    if (e.mouseWasClicked() && onClick)
        onClick();
}

PhonesJack::PhonesJack() {
    setTooltip("Phones monitor the plugin outputs. Performance volume is on the LCD.");
}

} // namespace tx802::faceplate
