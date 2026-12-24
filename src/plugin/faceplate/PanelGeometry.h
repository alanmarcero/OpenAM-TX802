#pragma once

#include "../../hw/TX802Board.h"
#include <juce_graphics/juce_graphics.h>
#include <cstdint>

namespace tx802::faceplate {

struct MilliRect {
    float xMm;
    float yMm;
    float wMm;
    float hMm;
};

constexpr int kRackPxW = 1440;
constexpr int kRackPxH = 267;

enum class SilkId {
    EarLeft,
    EarRight,
    Chassis,
    Brand,
    Model,
    Subtitle,
    PowerCap,
    PowerLabel,
    PhonesBushing,
    PhonesLabel,
    LcdBezel,
    LcdGlass,
    GuideTabLeft,
    GuideTabRight,
    TgLabel,
    ModeLabel,
    CartridgeLabel,
    CartridgeWell,
    DataLabel,
    AssignLabel
};

constexpr uint32_t kSilkWhite = 0xFFE6E6E2u;
constexpr uint32_t kSilkRed = 0xFFC4161Cu;
constexpr uint32_t kLegend = 0xFFF2F2F0u;
constexpr uint32_t kLcdCenter = 0xFFB7D24Au;
constexpr uint32_t kLcdEdge = 0xFF7FA338u;
constexpr uint32_t kLcdGlyph = 0xFF1C2412u;
constexpr uint32_t kLcdUnlit = 0xFF2A2E22u;
constexpr uint32_t kLcdHint = 0xFFC8C4B8u;
constexpr uint32_t kLedOn = 0xFFE23A2Eu;
constexpr uint32_t kLedOff = 0xFF3A1210u;

enum class MaterialId {
    ChassisPaint,
    ScrewMetal,
    ButtonAbs,
    LcdGlass,
    PhonesNickel,
    CartridgeShell,
    CardStock
};

struct Material {
    uint32_t albedo;
    float roughness;
    float metalness;
    float anisotropy;
};

struct Vec3 {
    float x;
    float y;
    float z;
};

struct LightRig {
    static constexpr Vec3 kKeyDir { -0.35f, -0.80f, 0.48f };
    static constexpr float kKeyIntensity = 0.62f;
    static constexpr uint32_t kKeyColor = 0xFFF4F0E8u;
    static constexpr Vec3 kFillDir { 0.70f, -0.15f, 0.55f };
    static constexpr float kFillIntensity = 0.16f;
    static constexpr uint32_t kFillColor = 0xFFD8D4CCu;
    static constexpr float kAmbient = 0.18f;
    static constexpr uint32_t kAmbientColor = 0xFFC8C6C2u;
    static constexpr float kRim = 0.15f;
    static constexpr uint32_t kRimColor = 0xFFF0E6D4u;
    static constexpr float kRimNormalY = -0.65f;
};

struct BloomParams {
    static constexpr int kIterations = 4;
    static constexpr int kKawaseOffset[4] = { 1, 2, 4, 8 };
    static constexpr float kThreshold = 0.25f;
    static constexpr float kLcdGain = 0.42f;
    static constexpr float kLedGain = 0.28f;
    static constexpr int kMaxWidthPx = 960;
};

MilliRect silkMm(SilkId id);
juce::Rectangle<int> silkPx(SilkId id);
juce::Rectangle<int> panelKeyPx(PanelKey key);
juce::Rectangle<int> tgLedPx(int tgIndex0to7);
juce::String validateLayout();
Material material(MaterialId id);

} // namespace tx802::faceplate
