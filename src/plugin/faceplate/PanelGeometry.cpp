#include "PanelGeometry.h"

#include <algorithm>
#include <cmath>

namespace tx802::faceplate {
namespace {

int mmToPx(float mm) {
    return static_cast<int>(std::lround(static_cast<double>(mm) * 3.0));
}

juce::Rectangle<int> toPx(MilliRect r) {
    return { mmToPx(r.xMm), mmToPx(r.yMm), mmToPx(r.wMm), mmToPx(r.hMm) };
}

MilliRect tgKeyMm(int index0to7) {
    return { 104.0f + static_cast<float>(index0to7) * 22.5f, 55.0f, 20.0f, 22.0f };
}

MilliRect modeKeyMm(int index0to7) {
    const int col = index0to7 % 4;
    const int row = index0to7 / 4;
    return { 292.0f + static_cast<float>(col) * 19.5f,
             12.0f + static_cast<float>(row) * 15.0f,
             18.0f,
             13.0f };
}

// Spec keypad order, not PanelKey numeric order.
// Row 0: 1 DEF, 2 GHI, 3 JKL, +1
// Row 1: 4 MNO, 5 PQR, 6 STU, -1
// Row 2: 7 VWX, 8 YZ!, 9 #&+, INT
// Row 3: 0 ABC, -, ENTER, CRT
bool keypadCell(PanelKey key, int& row, int& col) {
    switch (key) {
        case PanelKey::Key1: row = 0; col = 0; return true;
        case PanelKey::Key2: row = 0; col = 1; return true;
        case PanelKey::Key3: row = 0; col = 2; return true;
        case PanelKey::YesInc: row = 0; col = 3; return true;
        case PanelKey::Key4: row = 1; col = 0; return true;
        case PanelKey::Key5: row = 1; col = 1; return true;
        case PanelKey::Key6: row = 1; col = 2; return true;
        case PanelKey::NoDec: row = 1; col = 3; return true;
        case PanelKey::Key7: row = 2; col = 0; return true;
        case PanelKey::Key8: row = 2; col = 1; return true;
        case PanelKey::Key9: row = 2; col = 2; return true;
        case PanelKey::CursorLeft: row = 2; col = 3; return true;
        case PanelKey::Key0: row = 3; col = 0; return true;
        case PanelKey::Minus: row = 3; col = 1; return true;
        case PanelKey::Enter: row = 3; col = 2; return true;
        case PanelKey::CursorRight: row = 3; col = 3; return true;
        default: return false;
    }
}

MilliRect keypadMm(PanelKey key) {
    int row = 0;
    int col = 0;
    keypadCell(key, row, col);
    return { 376.0f + static_cast<float>(col) * 19.2f,
             12.0f + static_cast<float>(row) * 17.2f,
             18.0f,
             16.0f };
}

bool isKeypad(PanelKey key) {
    int row = 0;
    int col = 0;
    return keypadCell(key, row, col);
}

bool isMode(PanelKey key) {
    const auto v = static_cast<uint8_t>(key);
    return v >= static_cast<uint8_t>(PanelKey::PerfSelect)
        && v <= static_cast<uint8_t>(PanelKey::Store);
}

bool isTg(PanelKey key) {
    const auto v = static_cast<uint8_t>(key);
    return v >= static_cast<uint8_t>(PanelKey::TG1)
        && v <= static_cast<uint8_t>(PanelKey::TG8);
}

} // namespace

MilliRect silkMm(SilkId id) {
    switch (id) {
        case SilkId::EarLeft: return { 0.0f, 0.0f, 20.0f, 88.9f };
        case SilkId::EarRight: return { 460.0f, 0.0f, 20.0f, 88.9f };
        case SilkId::Chassis: return { 20.0f, 0.0f, 440.0f, 88.9f };
        case SilkId::Brand: return { 26.0f, 8.0f, 64.0f, 6.0f };
        case SilkId::Model: return { 26.0f, 16.0f, 70.0f, 11.0f };
        case SilkId::Subtitle: return { 26.0f, 29.0f, 72.0f, 5.0f };
        case SilkId::PowerCap: return { 30.0f, 42.0f, 16.0f, 14.0f };
        case SilkId::PowerLabel: return { 28.0f, 58.0f, 22.0f, 4.0f };
        case SilkId::PhonesBushing: return { 69.0f, 43.0f, 14.0f, 14.0f };
        case SilkId::PhonesLabel: return { 62.0f, 64.0f, 28.0f, 4.0f };
        case SilkId::LcdBezel: return { 104.0f, 6.0f, 178.0f, 38.0f };
        case SilkId::LcdGlass: return { 110.0f, 10.0f, 166.0f, 28.0f };
        case SilkId::GuideTabLeft: return { 150.0f, 40.0f, 12.0f, 3.0f };
        case SilkId::GuideTabRight: return { 168.0f, 40.0f, 12.0f, 3.0f };
        case SilkId::TgLabel: return { 104.0f, 46.0f, 178.0f, 4.0f };
        case SilkId::ModeLabel: return { 292.0f, 6.0f, 78.0f, 4.0f };
        case SilkId::CartridgeLabel: return { 292.0f, 42.0f, 76.0f, 4.0f };
        case SilkId::CartridgeWell: return { 292.0f, 47.0f, 76.0f, 34.0f };
        case SilkId::DataLabel: return { 376.0f, 6.0f, 78.0f, 4.0f };
        case SilkId::AssignLabel: return { 433.6f, 6.0f, 18.0f, 4.0f };
    }
    return {};
}

juce::Rectangle<int> silkPx(SilkId id) {
    return toPx(silkMm(id));
}

juce::Rectangle<int> panelKeyPx(PanelKey key) {
    if (isTg(key))
        return toPx(tgKeyMm(static_cast<int>(key) - static_cast<int>(PanelKey::TG1)));
    if (isMode(key))
        return toPx(modeKeyMm(static_cast<int>(key) - static_cast<int>(PanelKey::PerfSelect)));
    if (isKeypad(key))
        return toPx(keypadMm(key));
    return {};
}

juce::Rectangle<int> tgLedPx(int tgIndex0to7) {
    const auto key = tgKeyMm(tgIndex0to7);
    const float ledW = 5.0f;
    const float ledH = 2.0f;
    const MilliRect led { key.xMm + (key.wMm - ledW) * 0.5f, 51.0f, ledW, ledH };
    return toPx(led);
}

juce::String validateLayout() {
    const juce::Rectangle<int> rack { 0, 0, kRackPxW, kRackPxH };
    juce::Rectangle<int> keys[static_cast<int>(PanelKey::Count)];
    for (int i = 0; i < static_cast<int>(PanelKey::Count); ++i) {
        keys[i] = panelKeyPx(static_cast<PanelKey>(i));
        if (keys[i].isEmpty() || !rack.contains(keys[i]))
            return "key rect leaves 0,0,1440,267";
    }
    for (int i = 0; i < static_cast<int>(PanelKey::Count); ++i) {
        for (int j = i + 1; j < static_cast<int>(PanelKey::Count); ++j) {
            if (keys[i].intersects(keys[j]))
                return "key rects overlap";
        }
    }
    for (int i = 0; i < 8; ++i) {
        const auto led = tgLedPx(i);
        if (led.getWidth() != std::lround(5.0 * 3.0) || led.getHeight() != std::lround(2.0 * 3.0))
            return "TG LED must be 15 x 6 px";
    }

    int modeRight = 0;
    for (int i = static_cast<int>(PanelKey::PerfSelect); i <= static_cast<int>(PanelKey::Store); ++i)
        modeRight = std::max(modeRight, keys[i].getRight());
    for (int i = 0; i < static_cast<int>(PanelKey::PerfSelect); ++i) {
        if (keys[i].getX() < modeRight)
            return "keypad cell is left of the mode block";
    }

    const int lcdRight = silkPx(SilkId::LcdBezel).getRight();
    for (int i = static_cast<int>(PanelKey::PerfSelect); i <= static_cast<int>(PanelKey::Store); ++i) {
        if (keys[i].getX() < lcdRight)
            return "mode cell is left of the LCD bezel";
    }
    return {};
}

Material material(MaterialId id) {
    switch (id) {
        case MaterialId::ChassisPaint: return { 0x1C1C1Cu, 0.62f, 0.08f, 0.15f };
        case MaterialId::ScrewMetal: return { 0x8A8680u, 0.38f, 0.85f, 0.75f };
        case MaterialId::ButtonAbs: return { 0x141414u, 0.78f, 0.00f, 0.00f };
        case MaterialId::LcdGlass: return { 0xC8C8C8u, 0.08f, 0.00f, 0.00f };
        case MaterialId::PhonesNickel: return { 0xC4B8A4u, 0.35f, 0.90f, 0.10f };
        case MaterialId::CartridgeShell: return { 0x2A2A28u, 0.70f, 0.05f, 0.00f };
        case MaterialId::CardStock: return { 0xD9D4C8u, 0.92f, 0.00f, 0.00f };
    }
    return { 0, 1.0f, 0.0f, 0.0f };
}

} // namespace tx802::faceplate
