#include "FaceplateFrame.h"
#include "BloomPass.h"
#include "PanelLabels.h"

#include <algorithm>
#include <cmath>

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

void drawKeyLegends(juce::Graphics& g, juce::Rectangle<int> rect, PanelKey key) {
    struct Line { juce::String text; float size; };
    Line lines[3];
    int count = 0;
    if (primary(key).isNotEmpty()) lines[count++] = { primary(key), rect.getHeight() * 0.40f };
    if (secondary(key).isNotEmpty()) lines[count++] = { secondary(key), rect.getHeight() * 0.22f };
    if (tertiary(key).isNotEmpty()) lines[count++] = { tertiary(key), rect.getHeight() * 0.18f };
    float total = 0.0f;
    for (int i = 0; i < count; ++i) total += lines[i].size;
    float y = static_cast<float>(rect.getY()) + (static_cast<float>(rect.getHeight()) - total) * 0.5f;
    g.setColour(juce::Colour(kLegend));
    for (int i = 0; i < count; ++i) {
        const int bandH = std::max(1, static_cast<int>(std::lround(lines[i].size)));
        const auto band = juce::Rectangle<int>(rect.getX() + 1, static_cast<int>(std::lround(y)),
                                                std::max(1, rect.getWidth() - 2), bandH);
        g.setFont(juce::Font(juce::FontOptions(std::max(6.0f, lines[i].size * 0.92f))));
        g.drawFittedText(lines[i].text, band, juce::Justification::centred, 1, 0.5f);
        y += lines[i].size;
    }
}

void fillDot(juce::Graphics& g, float dx, float dy, float dotW, float dotH, juce::Colour colour) {
    const int x0 = static_cast<int>(std::floor(dx));
    const int y0 = static_cast<int>(std::floor(dy));
    const int x1 = std::max(x0 + 1, static_cast<int>(std::floor(dx + dotW)));
    const int y1 = std::max(y0 + 1, static_cast<int>(std::floor(dy + dotH)));
    g.setColour(colour);
    g.fillRect(x0, y0, x1 - x0, y1 - y0);
}

void drawLcdField(juce::Graphics& g, const FaceplateView& view) {
    const auto glass = silkPx(SilkId::LcdGlass);
    if (view.romLoaded && view.displayOn) {
        juce::ColourGradient rad(juce::Colour(kLcdCenter),
                                 static_cast<float>(glass.getCentreX()),
                                 static_cast<float>(glass.getCentreY()),
                                 juce::Colour(kLcdEdge),
                                 static_cast<float>(glass.getX()),
                                 static_cast<float>(glass.getY()),
                                 true);
        g.setGradientFill(rad);
        g.fillRect(glass);
        return;
    }
    g.setColour(juce::Colour(kLcdUnlit));
    g.fillRect(glass);
}

void drawLcdGlyphs(juce::Graphics& g, const FaceplateView& view) {
    const auto glass = silkPx(SilkId::LcdGlass);
    if (view.romLoaded && view.displayOn) {
        const auto active = glass.reduced(4);
        const float cellW = static_cast<float>(active.getWidth()) / 40.0f;
        const float cellH = static_cast<float>(active.getHeight()) / 2.0f;
        const float charW = cellW * 0.84f;
        const float charH = cellH * 0.82f;
        const float dotW = charW / 5.0f;
        const float dotH = charH / 8.0f;
        const float padX = (cellW - charW) * 0.5f;
        const float padY = (cellH - charH) * 0.5f;
        const auto field = juce::Colour(kLcdCenter);
        const auto unlitDot = field.withBrightness(std::max(0.0f, field.getBrightness() - 0.08f));
        const auto litDot = juce::Colour(kLcdGlyph);

        for (int r = 0; r < HD44780::ROWS; ++r) {
            const auto& line = (r == 0) ? view.lcd.line0 : view.lcd.line1;
            for (int c = 0; c < HD44780::COLS; ++c) {
                const auto glyph = HD44780::getGlyph(line[static_cast<size_t>(c)], view.lcd.cgram);
                const bool cursor = view.lcd.cursorRow == r && view.lcd.cursorCol == c;
                const bool invert = cursor && view.lcd.blinkOn && view.blinkHigh;
                const bool underline = cursor && view.lcd.cursorOn;
                const float colX = static_cast<float>(active.getX()) + static_cast<float>(c) * cellW + padX;
                const float rowY = static_cast<float>(active.getY()) + static_cast<float>(r) * cellH + padY;
                for (int py = 0; py < 8; ++py) {
                    uint8_t bits = glyph[static_cast<size_t>(py)];
                    if (underline && py == 7) bits = 0x1F;
                    if (invert) bits = static_cast<uint8_t>((~bits) & 0x1F);
                    for (int px = 0; px < 5; ++px) {
                        const bool on = ((bits >> (4 - px)) & 1) != 0;
                        fillDot(g, colX + static_cast<float>(px) * dotW, rowY + static_cast<float>(py) * dotH,
                                dotW, dotH, on ? litDot : unlitDot);
                    }
                }
            }
        }
        return;
    }
    g.setColour(juce::Colour(kLcdHint));
    g.setFont(juce::Font(juce::FontOptions(std::max(8.0f, glass.getHeight() * 0.28f))));
    const auto top = glass.withHeight(glass.getHeight() * 2 / 5);
    const auto bottom = glass.withTrimmedTop(glass.getHeight() * 3 / 5);
    g.drawFittedText(view.unpoweredLcdLine0, top, juce::Justification::centred, 1, 0.7f);
    g.drawFittedText(view.unpoweredLcdLine1, bottom, juce::Justification::centred, 1, 0.7f);
}

void drawSharpLeds(juce::Graphics& g, const FaceplateView& view) {
    for (int i = 0; i < 8; ++i) {
        const auto led = tgLedPx(i);
        if (view.tgLedOn[static_cast<size_t>(i)]) {
            g.setColour(juce::Colour(kLedOn));
            g.fillRect(led);
            g.setColour(juce::Colour(0xFFFFE8E4));
            g.fillRect(led.getX(), led.getY(), 1, 1);
        } else {
            g.setColour(juce::Colour(kLedOff));
            g.fillRect(led);
        }
    }
}

void drawKeys(juce::Graphics& g, const FaceplateView& view, ChassisBake& bake) {
    for (int i = 0; i < static_cast<int>(PanelKey::Count); ++i) {
        const auto key = static_cast<PanelKey>(i);
        const bool down = view.keyDown[static_cast<size_t>(i)];
        const int state = down ? 2 : (view.keyHover[static_cast<size_t>(i)] ? 1 : 0);
        const auto rect = panelKeyPx(key).translated(0, down ? 1 : 0);
        g.setOpacity(1.0f);
        g.drawImage(bake.keyCap(state), rect.toFloat());
        drawKeyLegends(g, rect, key);
    }
}

const juce::Image& restingPlate(ChassisBake& bake, int w, int h) {
    static juce::Image cached;
    static int cachedW = 0;
    static int cachedH = 0;
    if (cached.isValid() && cachedW == w && cachedH == h)
        return cached;
    cached = juce::Image(juce::Image::ARGB, w, h, true);
    {
        juce::Graphics g(cached);
        g.drawImageAt(bake.litChassis(w, h), 0, 0);
    }
    blendSilk(cached);
    {
        juce::Graphics g(cached);
        drawKeys(g, {}, bake);
    }
    cachedW = w;
    cachedH = h;
    return cached;
}

void drawChangedKeys(juce::Graphics& g, const FaceplateView& view, ChassisBake& bake, const juce::Image& chassis) {
    for (int i = 0; i < static_cast<int>(PanelKey::Count); ++i) {
        const bool down = view.keyDown[static_cast<size_t>(i)];
        const bool hover = view.keyHover[static_cast<size_t>(i)];
        if (!down && !hover) continue;
        const auto key = static_cast<PanelKey>(i);
        const auto hole = panelKeyPx(key).expanded(1);
        g.saveState();
        g.reduceClipRegion(hole);
        g.drawImageAt(chassis, 0, 0);
        g.restoreState();
        const int state = down ? 2 : 1;
        const auto rect = panelKeyPx(key).translated(0, down ? 1 : 0);
        g.drawImage(bake.keyCap(state), rect.toFloat());
        drawKeyLegends(g, rect, key);
    }
}

void drawGlassSpecular(juce::Graphics& g) {
    const auto glass = silkPx(SilkId::LcdGlass).toFloat();
    g.setColour(juce::Colours::white.withAlpha(0.10f));
    g.fillRect(glass.withHeight(glass.getHeight() * 0.40f));
    g.setColour(juce::Colours::white.withAlpha(0.18f));
    g.fillRect(glass.getX(), glass.getY(), glass.getWidth(), 1.0f);
}

void FaceplateFrame::composite(juce::Image& target, const FaceplateView& view, ChassisBake& bake, BloomPass* bloomOrNull) {
    if (target.getWidth() < 1 || target.getHeight() < 1) return;
    const int w = target.getWidth();
    const int h = target.getHeight();
    const auto& chassis = bake.litChassis(w, h);
    const auto& plate = restingPlate(bake, w, h);
    {
        juce::Graphics g(target);
        g.drawImageAt(plate, 0, 0);
        drawChangedKeys(g, view, bake, chassis);
        drawLcdField(g, view);
    }
    auto emissive = BloomPass::makeEmissive(view, w, h);
    if (bloomOrNull != nullptr) bloomOrNull->kawase(emissive);
    else BloomPass::kawaseCpu(emissive);
    BloomPass::addInto(target, emissive);
    {
        juce::Graphics g(target);
        drawLcdGlyphs(g, view);
        drawSharpLeds(g, view);
        if (view.romLoaded && view.displayOn)
            drawGlassSpecular(g);
        auto power = silkPx(SilkId::PowerCap).toFloat().translated(0.0f, 1.0f).reduced(1.0f);
        g.setColour(juce::Colour(0xFF101010));
        g.fillRoundedRectangle(power, 2.0f);
        if (view.cartInserted) {
            g.setColour(juce::Colour(0xFF2A2A28));
            g.fillRect(silkPx(SilkId::CartridgeWell).reduced(8, 10));
        }
        if (view.dragHover) {
            g.setColour(juce::Colour(kSilkRed));
            g.drawRect(juce::Rectangle<int>(0, 0, target.getWidth(), target.getHeight()).reduced(2), 1);
        }
    }
}

} // namespace tx802::faceplate
