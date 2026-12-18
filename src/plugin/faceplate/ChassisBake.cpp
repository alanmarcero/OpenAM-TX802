#include "ChassisBake.h"
#include "PanelGeometry.h"

#include <algorithm>

namespace tx802::faceplate {
namespace {

void drawScrew(juce::Graphics& g, float xMm, float yMm) {
    const float cx = xMm * 3.0f;
    const float cy = yMm * 3.0f;
    const float sw = 7.0f * 3.0f;
    const float sh = 12.0f * 3.0f;
    const float rad = 2.35f * 3.0f;
    juce::Rectangle<float> slot(cx - sw * 0.5f, cy - sh * 0.5f, sw, sh);
    g.setColour(juce::Colour(0xFF070708));
    g.fillRoundedRectangle(slot, 3.0f);
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillRect(slot.getX() + 2.0f, slot.getY() + 1.0f, slot.getWidth() - 4.0f, 3.0f);
    juce::Rectangle<float> head(cx - rad, cy - rad, rad * 2.0f, rad * 2.0f);
    juce::ColourGradient metal(juce::Colour(0xFFD2CBC0), head.getX(), head.getY(),
                               juce::Colour(0xFF6E6A64), head.getRight(), head.getBottom(), true);
    g.setGradientFill(metal);
    g.fillEllipse(head);
    g.setColour(juce::Colour(0xFF2C2A28));
    g.drawLine(cx - rad * 0.62f, cy, cx + rad * 0.62f, cy, 1.25f);
}

void drawPhones(juce::Graphics& g) {
    auto b = silkPx(SilkId::PhonesBushing).toFloat();
    const auto c = b.getCentre();
    const float r = b.getWidth() * 0.5f;
    g.setColour(juce::Colour(0xFF0A0A0C));
    g.fillEllipse(b.expanded(2.2f));
    juce::ColourGradient nut(juce::Colour(0xFFE6DCC8), c.x - r * 0.4f, c.y - r * 0.8f,
                             juce::Colour(0xFF7A7060), c.x + r, c.y + r, true);
    g.setGradientFill(nut);
    g.fillEllipse(b);
    g.setColour(juce::Colour(0xFF101010));
    g.fillEllipse(b.reduced(r * 0.46f));
    g.setColour(juce::Colours::white.withAlpha(0.28f));
    g.drawEllipse(b.reduced(1.4f), 1.15f);
}

void drawTab(juce::Graphics& g, SilkId id) {
    auto t = silkPx(id).toFloat();
    g.setColour(juce::Colour(0xFF141210));
    g.fillRect(t.translated(0.0f, 0.8f));
    g.setColour(juce::Colour(0xFFD5D0C4));
    g.fillRect(t);
    g.setColour(juce::Colour(0xFF8A8478));
    g.fillRect(t.getX(), t.getY(), t.getWidth(), 1.0f);
    g.setColour(juce::Colour(0xFFF3EFE4));
    g.fillRect(t.getX(), t.getBottom() - 1.0f, t.getWidth(), 1.0f);
}

void paintPlate(juce::Graphics& g) {
    const auto plate = juce::Rectangle<float>(0.0f, 0.0f, static_cast<float>(kRackPxW), static_cast<float>(kRackPxH));
    juce::ColourGradient base(juce::Colour(0xFF1C1C1F), 0.0f, 0.0f,
                              juce::Colour(0xFF0D0D0F), 220.0f, static_cast<float>(kRackPxH), false);
    g.setGradientFill(base);
    g.fillRect(plate);

    juce::ColourGradient sheen(juce::Colours::white.withAlpha(0.018f), 180.0f, 24.0f,
                               juce::Colours::transparentBlack, 1100.0f, 170.0f, false);
    g.setGradientFill(sheen);
    g.fillRect(0.0f, 18.0f, static_cast<float>(kRackPxW), 80.0f);

    g.setColour(juce::Colour(0xFF242426));
    g.fillRect(0.0f, 0.0f, static_cast<float>(kRackPxW), 1.0f);
    g.setColour(juce::Colour(0xFF050506));
    g.fillRect(0.0f, static_cast<float>(kRackPxH) - 3.0f, static_cast<float>(kRackPxW), 3.0f);
    g.setColour(juce::Colour(0xFF080809));
    g.fillRect(59.0f, 0.0f, 1.5f, static_cast<float>(kRackPxH));
    g.fillRect(1379.0f, 0.0f, 1.5f, static_cast<float>(kRackPxH));

    drawScrew(g, 10.0f, 18.0f);
    drawScrew(g, 10.0f, 70.9f);
    drawScrew(g, 470.0f, 18.0f);
    drawScrew(g, 470.0f, 70.9f);

    const auto bezel = silkPx(SilkId::LcdBezel).toFloat();
    const auto glass = silkPx(SilkId::LcdGlass).toFloat();
    g.setColour(juce::Colours::black.withAlpha(0.50f));
    g.fillRect(bezel.getX() + 3.0f, bezel.getBottom(), bezel.getWidth() - 2.0f, 8.0f);

    g.setColour(juce::Colour(0xFF18181A));
    g.fillRect(bezel);
    g.setColour(juce::Colour(0xFF323234));
    g.fillRect(bezel.getX(), bezel.getY(), bezel.getWidth(), 1.0f);
    g.fillRect(bezel.getX(), bezel.getY(), 1.0f, bezel.getHeight());
    g.setColour(juce::Colour(0xFF070708));
    g.fillRect(bezel.getX(), bezel.getBottom() - 1.6f, bezel.getWidth(), 1.6f);
    g.fillRect(bezel.getRight() - 1.6f, bezel.getY(), 1.6f, bezel.getHeight());

    const auto cavity = glass.expanded(3.0f);
    g.setColour(juce::Colour(0xFF040405));
    g.fillRect(cavity);
    g.setColour(juce::Colours::black.withAlpha(0.75f));
    g.fillRect(cavity.getX(), cavity.getY(), cavity.getWidth(), 3.0f);

    for (int i = 0; i < static_cast<int>(PanelKey::Count); ++i) {
        auto well = panelKeyPx(static_cast<PanelKey>(i)).toFloat().expanded(1.3f);
        g.setColour(juce::Colour(0xFF060607));
        g.fillRoundedRectangle(well, 2.6f);
        g.setColour(juce::Colours::black.withAlpha(0.70f));
        g.fillRect(well.getX() + 1.5f, well.getY(), well.getWidth() - 3.0f, 2.6f);
    }

    for (int i = 0; i < 8; ++i) {
        auto led = tgLedPx(i).toFloat().expanded(1.2f, 1.0f);
        g.setColour(juce::Colour(0xFF050505));
        g.fillRoundedRectangle(led, 2.0f);
        g.setColour(juce::Colour(kLedOff));
        g.fillRoundedRectangle(tgLedPx(i).toFloat(), 1.6f);
    }

    auto power = silkPx(SilkId::PowerCap).toFloat().expanded(1.6f);
    g.setColour(juce::Colour(0xFF050506));
    g.fillRoundedRectangle(power, 2.2f);
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillRect(power.getX() + 1.0f, power.getY(), power.getWidth() - 2.0f, 3.0f);

    drawPhones(g);

    auto well = silkPx(SilkId::CartridgeWell).toFloat();
    g.setColour(juce::Colour(0xFF121214));
    g.fillRoundedRectangle(well, 2.0f);
    auto mouth = well.reduced(5.0f, 6.0f);
    g.setColour(juce::Colour(0xFF040405));
    g.fillRect(mouth);
    g.setColour(juce::Colours::black.withAlpha(0.80f));
    g.fillRect(mouth.getX(), mouth.getY(), mouth.getWidth(), 9.0f);
    g.setColour(juce::Colour(0xFF3A3A3E));
    g.fillRect(mouth.getX() + 2.0f, mouth.getBottom() - 1.4f, mouth.getWidth() - 4.0f, 1.2f);
    g.setColour(juce::Colour(0xFF2A2A2E));
    g.fillRect(well.getX() + 3.0f, well.getY() + 5.0f, 2.0f, well.getHeight() - 10.0f);
    g.fillRect(well.getRight() - 5.0f, well.getY() + 5.0f, 2.0f, well.getHeight() - 10.0f);

    drawTab(g, SilkId::GuideTabLeft);
    drawTab(g, SilkId::GuideTabRight);
}

} // namespace

const juce::Image& ChassisBake::litChassis(int widthPx, int heightPx) {
    if (chassis_.isValid() && bakedW_ == widthPx && bakedH_ == heightPx)
        return chassis_;

    const int w = std::max(1, widthPx);
    const int h = std::max(1, heightPx);
    chassis_ = juce::Image(juce::Image::ARGB, w, h, true);
    bakedW_ = widthPx;
    bakedH_ = heightPx;
    ++bakeCount_;

    juce::Graphics g(chassis_);
    const float sx = static_cast<float>(w) / static_cast<float>(kRackPxW);
    const float sy = static_cast<float>(h) / static_cast<float>(kRackPxH);
    g.addTransform(juce::AffineTransform::scale(sx, sy));
    paintPlate(g);
    return chassis_;
}

const juce::Image& ChassisBake::keyCap(int state) {
    state = std::clamp(state, 0, 2);
    if (caps_[state].isValid())
        return caps_[state];

    juce::Image img(juce::Image::ARGB, 64, 48, true);
    juce::Graphics g(img);
    auto face = juce::Rectangle<float>(4.0f, 3.0f, 56.0f, 40.0f);
    const auto top = state == 2 ? juce::Colour(0xFF121214)
                    : state == 1 ? juce::Colour(0xFF34343A)
                                 : juce::Colour(0xFF2A2A2E);
    const auto bot = state == 2 ? juce::Colour(0xFF08080A) : juce::Colour(0xFF121214);
    juce::ColourGradient grad(top, face.getX(), face.getY(), bot, face.getRight(), face.getBottom(), false);
    g.setGradientFill(grad);
    g.fillRoundedRectangle(face, 3.0f);
    g.setColour(juce::Colours::white.withAlpha(state == 2 ? 0.04f : 0.18f));
    g.drawLine(face.getX() + 3.0f, face.getY() + 1.4f, face.getRight() - 3.0f, face.getY() + 1.4f, 1.2f);
    caps_[state] = std::move(img);
    return caps_[state];
}

} // namespace tx802::faceplate
