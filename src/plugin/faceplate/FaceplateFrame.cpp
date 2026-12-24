#include "FaceplateFrame.h"
#include "BloomPass.h"
#include "PanelLabels.h"

#include <algorithm>
#include <cmath>

namespace tx802::faceplate {
namespace {

juce::Font faceFont(const char* name, float size, int style) {
    return juce::Font(juce::FontOptions(name, std::max(6.0f, size), style));
}

bool isModeKey(PanelKey key) {
    const auto v = static_cast<uint8_t>(key);
    return v >= static_cast<uint8_t>(PanelKey::PerfSelect)
        && v <= static_cast<uint8_t>(PanelKey::Store);
}

bool isTgKey(PanelKey key) {
    const auto v = static_cast<uint8_t>(key);
    return v >= static_cast<uint8_t>(PanelKey::TG1)
        && v <= static_cast<uint8_t>(PanelKey::TG8);
}

void drawSilkLine(juce::Graphics& g, SilkId id, juce::Colour colour, float size, bool bold, float kern, float xScale = 1.0f) {
    const auto text = silkText(id);
    if (text.isEmpty()) return;
    auto font = faceFont("Helvetica Neue", size, bold ? juce::Font::bold : juce::Font::plain);
    font.setExtraKerningFactor(kern);
    font.setHorizontalScale(xScale);
    g.setColour(colour);
    g.setFont(font);
    g.drawFittedText(text, silkPx(id), juce::Justification::centred, 1, 0.82f);
}

void drawPanelSilk(juce::Graphics& g) {
    const auto white = juce::Colour(kSilkWhite);
    const auto red = juce::Colour(kSilkRed);
    drawSilkLine(g, SilkId::Brand, white, 13.0f, false, 0.06f);
    drawSilkLine(g, SilkId::Model, red, 27.0f, true, 0.01f, 1.15f);
    drawSilkLine(g, SilkId::Subtitle, white, 10.0f, false, 0.08f);
    drawSilkLine(g, SilkId::PowerLabel, white, 9.0f, false, 0.14f);
    drawSilkLine(g, SilkId::PhonesLabel, white, 9.0f, false, 0.12f);
    drawSilkLine(g, SilkId::TgLabel, white, 9.5f, false, 0.04f);
    drawSilkLine(g, SilkId::ModeLabel, white, 9.0f, false, 0.10f);
    drawSilkLine(g, SilkId::CartridgeLabel, white, 9.0f, false, 0.12f);
    drawSilkLine(g, SilkId::DataLabel, white, 9.0f, false, 0.10f);
    drawSilkLine(g, SilkId::AssignLabel, white, 9.0f, false, 0.10f);
}

void drawKeyLegends(juce::Graphics& g, juce::Rectangle<float> rect, PanelKey key, bool down) {
    auto ink = juce::Colour(kLegend);
    auto sub = juce::Colour(0xFFD0D0CC);
    if (down) {
        ink = ink.withMultipliedBrightness(0.70f);
        sub = sub.withMultipliedBrightness(0.70f);
    }

    if (isTgKey(key)) {
        g.setColour(ink);
        g.setFont(faceFont("Helvetica Neue", rect.getHeight() * 0.50f, juce::Font::bold));
        g.drawText(primary(key), rect, juce::Justification::centred, false);
        return;
    }

    if (isModeKey(key)) {
        g.setColour(ink);
        g.setFont(faceFont("Avenir Next Condensed", rect.getHeight() * 0.30f, juce::Font::bold));
        g.drawFittedText(primary(key), rect.reduced(2.0f, 3.0f).toNearestInt(),
                         juce::Justification::centred, 2, 0.78f);
        return;
    }

    struct Line { juce::String text; juce::Colour colour; float size; };
    Line lines[3];
    int count = 0;
    if (primary(key).isNotEmpty())
        lines[count++] = { primary(key), ink, rect.getHeight() * (tertiary(key).isNotEmpty() ? 0.30f : 0.40f) };
    if (secondary(key).isNotEmpty())
        lines[count++] = { secondary(key), sub, rect.getHeight() * 0.20f };
    if (tertiary(key).isNotEmpty())
        lines[count++] = { tertiary(key), sub, rect.getHeight() * 0.16f };
    float total = 0.0f;
    for (int i = 0; i < count; ++i) total += lines[i].size;
    float y = rect.getY() + (rect.getHeight() - total) * 0.48f;
    for (int i = 0; i < count; ++i) {
        const auto band = juce::Rectangle<float>(rect.getX() + 1.0f, y, rect.getWidth() - 2.0f, lines[i].size);
        g.setColour(lines[i].colour);
        g.setFont(faceFont(i == 0 ? "Helvetica Neue" : "Avenir Next Condensed",
                           std::max(7.0f, lines[i].size * 0.92f),
                           i == 0 ? juce::Font::bold : juce::Font::plain));
        g.drawFittedText(lines[i].text, band.toNearestInt(), juce::Justification::centred, 1, 0.7f);
        y += lines[i].size;
    }
}

void drawKeyCap(juce::Graphics& g, juce::Rectangle<float> rect, bool down, bool hover) {
    g.setColour(juce::Colours::black.withAlpha(down ? 0.25f : 0.45f));
    g.fillRoundedRectangle(rect.translated(0.5f, down ? 0.6f : 1.8f), 2.2f);

    auto wall = rect.translated(0.0f, down ? 0.4f : 1.3f);
    g.setColour(juce::Colour(0xFF08080A));
    g.fillRoundedRectangle(wall, 2.2f);

    auto face = rect.withTrimmedBottom(down ? 0.4f : 1.2f);
    const auto top = down ? juce::Colour(0xFF121214)
                          : (hover ? juce::Colour(0xFF34343A) : juce::Colour(0xFF2A2A2E));
    const auto bot = down ? juce::Colour(0xFF08080A) : juce::Colour(0xFF121214);
    juce::ColourGradient grad(top, face.getX(), face.getY(), bot, face.getRight(), face.getBottom(), false);
    g.setGradientFill(grad);
    g.fillRoundedRectangle(face, 2.0f);

    g.setColour(juce::Colours::white.withAlpha(down ? 0.05f : 0.20f));
    g.drawLine(face.getX() + 2.0f, face.getY() + 1.15f, face.getRight() - 2.0f, face.getY() + 1.15f, 1.05f);
    g.setColour(juce::Colours::black.withAlpha(0.45f));
    g.drawLine(face.getX() + 2.0f, face.getBottom() - 1.0f, face.getRight() - 2.0f, face.getBottom() - 1.0f, 1.0f);
}

void drawKeys(juce::Graphics& g, const FaceplateView& view) {
    for (int i = 0; i < static_cast<int>(PanelKey::Count); ++i) {
        const auto key = static_cast<PanelKey>(i);
        const bool down = view.keyDown[static_cast<size_t>(i)];
        const bool hover = view.keyHover[static_cast<size_t>(i)];
        auto rect = panelKeyPx(key).toFloat().reduced(1.5f);
        if (down) rect.translate(0.0f, 1.0f);
        drawKeyCap(g, rect, down, hover);
    }
}

void drawKeyLegendsAll(juce::Graphics& g, const FaceplateView& view) {
    for (int i = 0; i < static_cast<int>(PanelKey::Count); ++i) {
        const auto key = static_cast<PanelKey>(i);
        const bool down = view.keyDown[static_cast<size_t>(i)];
        auto rect = panelKeyPx(key).toFloat().reduced(1.5f);
        if (down) rect.translate(0.0f, 1.0f);
        drawKeyLegends(g, rect, key, down);
    }
}

void drawPowerCap(juce::Graphics& g) {
    auto r = silkPx(SilkId::PowerCap).toFloat().reduced(2.0f);
    juce::ColourGradient grad(juce::Colour(0xFF4C4A46), r.getX(), r.getY(),
                              juce::Colour(0xFF1A1A1C), r.getX(), r.getBottom(), false);
    g.setGradientFill(grad);
    g.fillRoundedRectangle(r, 1.8f);
    g.setColour(juce::Colours::white.withAlpha(0.28f));
    g.drawLine(r.getX() + 2.0f, r.getY() + 1.4f, r.getRight() - 2.0f, r.getY() + 1.4f, 1.15f);
    g.setColour(juce::Colour(0xFF0A0A0C));
    g.fillRoundedRectangle(r.getCentreX() - 7.0f, r.getCentreY() - 1.1f, 14.0f, 2.2f, 0.6f);
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.drawLine(r.getX() + 2.0f, r.getBottom() - 1.2f, r.getRight() - 2.0f, r.getBottom() - 1.2f, 1.0f);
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
    const auto glass = silkPx(SilkId::LcdGlass).toFloat();
    if (view.romLoaded && view.displayOn) {
        juce::ColourGradient field(juce::Colour(kLcdCenter), glass.getCentreX(), glass.getCentreY(),
                                   juce::Colour(kLcdEdge), glass.getX(), glass.getY(), true);
        g.setGradientFill(field);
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
        const auto litDot = juce::Colour(kLcdGlyph);
        const auto field = juce::Colour(kLcdCenter);

        for (int r = 0; r < HD44780::ROWS; ++r) {
            const auto& line = (r == 0) ? view.lcd.line0 : view.lcd.line1;
            for (int c = 0; c < HD44780::COLS; ++c) {
                const auto glyph = HD44780::getGlyph(line[static_cast<size_t>(c)], view.lcd.cgram);
                const bool cursor = view.lcd.cursorRow == r && view.lcd.cursorCol == c;
                const bool invert = cursor && view.lcd.blinkOn && view.blinkHigh;
                const bool underline = cursor && view.lcd.cursorOn;
                const float colX = static_cast<float>(active.getX()) + static_cast<float>(c) * cellW + padX;
                const float rowY = static_cast<float>(active.getY()) + static_cast<float>(r) * cellH + padY;
                if (invert)
                    fillDot(g, colX, rowY, charW, charH, litDot);
                for (int py = 0; py < 8; ++py) {
                    uint8_t bits = glyph[static_cast<size_t>(py)];
                    if (underline && py == 7) bits = 0x1F;
                    if (invert) bits = static_cast<uint8_t>((~bits) & 0x1F);
                    for (int px = 0; px < 5; ++px) {
                        const bool on = ((bits >> (4 - px)) & 1) != 0;
                        if (!on) continue;
                        fillDot(g, colX + static_cast<float>(px) * dotW, rowY + static_cast<float>(py) * dotH,
                                dotW, dotH, invert ? field : litDot);
                    }
                }
            }
        }
        return;
    }
    g.setColour(juce::Colour(kLcdHint));
    g.setFont(faceFont("Helvetica Neue", std::max(8.0f, glass.getHeight() * 0.26f), juce::Font::plain));
    const auto top = glass.withHeight(glass.getHeight() * 2 / 5);
    const auto bottom = glass.withTrimmedTop(glass.getHeight() * 3 / 5);
    g.drawFittedText(view.unpoweredLcdLine0, top, juce::Justification::centred, 1, 0.7f);
    g.drawFittedText(view.unpoweredLcdLine1, bottom, juce::Justification::centred, 1, 0.7f);
}

void drawSharpLeds(juce::Graphics& g, const FaceplateView& view) {
    for (int i = 0; i < 8; ++i) {
        const auto led = tgLedPx(i).toFloat();
        if (view.tgLedOn[static_cast<size_t>(i)]) {
            g.setColour(juce::Colour(kLedOn));
            g.fillRect(led);
            g.setColour(juce::Colour(0xFFFFE8E4));
            g.fillRect(led.getX(), led.getY(), led.getWidth(), 1.0f);
        } else {
            g.setColour(juce::Colour(kLedOff));
            g.fillRoundedRectangle(led, 1.5f);
            g.setColour(juce::Colours::black.withAlpha(0.40f));
            g.drawRoundedRectangle(led, 1.5f, 0.6f);
        }
    }
}

void drawGlassSpecular(juce::Graphics& g) {
    const auto glass = silkPx(SilkId::LcdGlass).toFloat();
    g.setColour(juce::Colours::white.withAlpha(0.10f));
    g.fillRect(glass.getX(), glass.getY(), glass.getWidth(), glass.getHeight() * 0.40f);
    g.setColour(juce::Colours::white.withAlpha(0.18f));
    g.fillRect(glass.getX(), glass.getY(), glass.getWidth(), 1.0f);
}

void withLayout(juce::Graphics& g, int w, int h) {
    const float sx = static_cast<float>(w) / static_cast<float>(kRackPxW);
    const float sy = static_cast<float>(h) / static_cast<float>(kRackPxH);
    g.addTransform(juce::AffineTransform::scale(sx, sy));
}

} // namespace

void FaceplateFrame::composite(juce::Image& target, const FaceplateView& view, ChassisBake& bake, BloomPass* bloomOrNull) {
    juce::ignoreUnused(bloomOrNull);
    if (target.getWidth() < 1 || target.getHeight() < 1) return;
    const int w = target.getWidth();
    const int h = target.getHeight();

    {
        juce::Graphics g(target);
        g.drawImageAt(bake.litChassis(w, h), 0, 0);
    }
    {
        juce::Graphics g(target);
        withLayout(g, w, h);
        drawKeys(g, view);
        drawPowerCap(g);
        drawLcdField(g, view);
    }

    auto emissive = BloomPass::makeEmissive(view, w, h);
    BloomPass::kawaseCpu(emissive);
    BloomPass::addInto(target, emissive);

    {
        juce::Graphics g(target);
        withLayout(g, w, h);
        drawLcdGlyphs(g, view);
        drawGlassSpecular(g);
        drawSharpLeds(g, view);
        drawKeyLegendsAll(g, view);
        drawPanelSilk(g);
        if (view.cartInserted) {
            auto shell = silkPx(SilkId::CartridgeWell).toFloat().reduced(10.0f, 12.0f);
            juce::ColourGradient card(juce::Colour(0xFF3A3A38), shell.getX(), shell.getY(),
                                      juce::Colour(0xFF1A1A18), shell.getX(), shell.getBottom(), false);
            g.setGradientFill(card);
            g.fillRoundedRectangle(shell, 1.5f);
        }
        if (view.dragHover) {
            g.setColour(juce::Colour(kSilkRed));
            g.drawRect(juce::Rectangle<int>(0, 0, kRackPxW, kRackPxH).reduced(2), 1);
        }
    }
}

} // namespace tx802::faceplate
