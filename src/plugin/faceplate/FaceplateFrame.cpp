#include "FaceplateFrame.h"
#include "PanelLabels.h"

namespace tx802::faceplate {
namespace {

juce::Colour inkColour(uint32_t argb) {
    return juce::Colour(argb);
}

void drawSilkLine(juce::Graphics& g, SilkId id, uint32_t colour, bool bold, float kern, float xScale) {
    const auto text = silkText(id);
    if (text.isEmpty()) return;
    const auto r = silkPx(id);
    auto font = juce::Font(juce::FontOptions(std::max(7.0f, static_cast<float>(r.getHeight()) * 0.86f),
                                              bold ? juce::Font::bold : juce::Font::plain));
    font.setExtraKerningFactor(kern);
    g.setColour(inkColour(colour));
    g.setFont(font);
    if (std::abs(xScale - 1.0f) > 0.001f) {
        g.saveState();
        g.addTransform(juce::AffineTransform::scale(xScale, 1.0f, static_cast<float>(r.getCentreX()),
                                                     static_cast<float>(r.getCentreY())));
        g.drawFittedText(text, r, juce::Justification::centred, 1, 0.6f);
        g.restoreState();
    } else {
        g.drawFittedText(text, r, juce::Justification::centred, 1, 0.6f);
    }
}

void blendSilk(juce::Image& target) {
    juce::Image ink(juce::Image::ARGB, target.getWidth(), target.getHeight(), true);
    {
        juce::Graphics g(ink);
        drawSilkLine(g, SilkId::Yamaha, kSilkWhite, false, 0.06f, 1.0f);
        drawSilkLine(g, SilkId::Model, kSilkRed, true, 0.0f, 1.15f);
        drawSilkLine(g, SilkId::Subtitle, kSilkWhite, false, 0.0f, 1.0f);
        drawSilkLine(g, SilkId::PowerLabel, kSilkWhite, false, 0.0f, 1.0f);
        drawSilkLine(g, SilkId::PhonesLabel, kSilkWhite, false, 0.0f, 1.0f);
        drawSilkLine(g, SilkId::TgLabel, kSilkWhite, false, 0.0f, 1.0f);
        drawSilkLine(g, SilkId::ModeLabel, kSilkWhite, false, 0.0f, 1.0f);
        drawSilkLine(g, SilkId::CartridgeLabel, kSilkWhite, false, 0.0f, 1.0f);
        drawSilkLine(g, SilkId::DataLabel, kSilkWhite, false, 0.0f, 1.0f);
    }

    juce::Image::BitmapData src(ink, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData dst(target, juce::Image::BitmapData::readWrite);
    for (int y = 0; y < target.getHeight(); ++y) {
        for (int x = 0; x < target.getWidth(); ++x) {
            const auto s = src.getPixelColour(x, y);
            const float a = s.getFloatAlpha();
            if (a <= 0.0f) continue;
            const auto d = dst.getPixelColour(x, y);
            const float lr = d.getFloatRed() * 0.92f;
            const float lg = d.getFloatGreen() * 0.92f;
            const float lb = d.getFloatBlue() * 0.92f;
            const float ir = lr * 0.30f + s.getFloatRed() * 0.70f;
            const float ig = lg * 0.30f + s.getFloatGreen() * 0.70f;
            const float ib = lb * 0.30f + s.getFloatBlue() * 0.70f;
            dst.setPixelColour(x, y, juce::Colour::fromFloatRGBA(
                d.getFloatRed() * (1.0f - a) + ir * a,
                d.getFloatGreen() * (1.0f - a) + ig * a,
                d.getFloatBlue() * (1.0f - a) + ib * a,
                1.0f));
        }
    }
}

} // namespace

void FaceplateFrame::composite(juce::Image& target, const FaceplateView& view, ChassisBake& bake, BloomPass* bloomOrNull) {
    juce::ignoreUnused(view, bloomOrNull);
    if (target.getWidth() < 1 || target.getHeight() < 1) return;
    const auto& chassis = bake.litChassis(target.getWidth(), target.getHeight());
    juce::Graphics g(target);
    g.drawImageAt(chassis, 0, 0);
    blendSilk(target);
}

} // namespace tx802::faceplate
