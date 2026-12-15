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

void LcdComponent::paint(juce::Graphics& g) {
    auto bounds = getLocalBounds().toFloat();

    // Deeply recessed LCD cutout frame inside the smoked-glass display bay
    g.setColour(juce::Colour(0xFF050809));
    g.fillRoundedRectangle(bounds, 5.0f);
    g.setColour(juce::Colour(0xFF1F2B2E));
    g.drawRoundedRectangle(bounds.reduced(0.5f), 5.0f, 1.0f);

    auto glass = bounds.reduced(3.5f);

    // Authentic Yamaha TX802 electroluminescent jade-emerald backlight with radial center bloom
    if (romLoaded_) {
        juce::ColourGradient rad(
            juce::Colour(0xFF2F6947), glass.getCentreX(), glass.getCentreY(),
            juce::Colour(0xFF122C1E), glass.getX() - 25.0f, glass.getY() - 10.0f, true);
        rad.addColour(0.55, juce::Colour(0xFF224E35));
        g.setGradientFill(rad);
        g.fillRoundedRectangle(glass, 3.0f);
    } else {
        juce::ColourGradient rad(
            juce::Colour(0xFF402A18), glass.getCentreX(), glass.getCentreY(),
            juce::Colour(0xFF1B120B), glass.getX(), glass.getY(), true);
        g.setGradientFill(rad);
        g.fillRoundedRectangle(glass, 3.0f);
    }

    // Recessed inner cast shadow along top and left bezel lip
    juce::ColourGradient topShadow(juce::Colours::black.withAlpha(0.55f), glass.getX(), glass.getY(),
                                   juce::Colours::transparentBlack, glass.getX(), glass.getY() + 11.0f, false);
    g.setGradientFill(topShadow);
    g.fillRoundedRectangle(glass.withHeight(12.0f), 3.0f);

    juce::ColourGradient leftShadow(juce::Colours::black.withAlpha(0.40f), glass.getX(), glass.getY(),
                                    juce::Colours::transparentBlack, glass.getX() + 10.0f, glass.getY(), false);
    g.setGradientFill(leftShadow);
    g.fillRoundedRectangle(glass.withWidth(11.0f), 3.0f);

    // Subtle dark bezel inner stroke
    g.setColour(juce::Colours::black.withAlpha(0.65f));
    g.drawRoundedRectangle(glass.reduced(0.5f), 3.0f, 1.2f);

    auto activeArea = glass.reduced(11.0f, 9.0f);

    if (!romLoaded_) {
        g.setColour(juce::Colour(0xFFFFCA75));
        g.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 15.0f, juce::Font::bold));
        g.drawText("NO TX802 XB224 ROM LOADED", activeArea.removeFromTop(activeArea.getHeight() * 0.52f),
                   juce::Justification::centred, false);
        g.setColour(juce::Colour(0xFFE0A858).withAlpha(0.88f));
        g.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 12.0f, juce::Font::plain));
        g.drawText(statusHint_.isNotEmpty() ? statusHint_ : "Click LOAD ROM / SYX or drop Yamaha TX802 v1.5 .bin / .zip here",
                   activeArea, juce::Justification::centred, false);
        return;
    }

    if (!snap_.displayOn) return;

    // 40 columns x 2 rows of authentic 5x8 HD44780 dot-matrix cells
    constexpr int cols = HD44780::COLS;
    constexpr int rows = HD44780::ROWS;

    float cellW = activeArea.getWidth() / static_cast<float>(cols);
    float cellH = activeArea.getHeight() / static_cast<float>(rows);
    float charW = cellW * 0.84f;
    float charH = cellH * 0.82f;
    float dotW = charW / 5.0f;
    float dotH = charH / 8.0f;
    float padX = (cellW - charW) * 0.5f;
    float padY = (cellH - charH) * 0.5f;

    juce::Colour dotOff   = juce::Colour(0xFF102819).withAlpha(0.46f);
    juce::Colour dotOn    = juce::Colour(0xFFD0FFDA);
    juce::Colour dotCore  = juce::Colour(0xFFEEFFF1);
    juce::Colour dotBloom = juce::Colour(0xFF4AFF90).withAlpha(0.22f);
    juce::Colour dotWide  = juce::Colour(0xFF38FF88).withAlpha(0.08f);

    for (int r = 0; r < rows; ++r) {
        const auto& line = (r == 0) ? snap_.line0 : snap_.line1;
        float rowY = activeArea.getY() + static_cast<float>(r) * cellH + padY;

        for (int c = 0; c < cols; ++c) {
            float colX = activeArea.getX() + static_cast<float>(c) * cellW + padX;
            uint8_t ch = line[static_cast<size_t>(c)];
            auto glyph = HD44780::getGlyph(ch, snap_.cgram);

            bool isCursorCell = (snap_.cursorRow == r && snap_.cursorCol == c);
            bool invertBlink = isCursorCell && snap_.blinkOn && blinkHigh_;
            bool underline = isCursorCell && snap_.cursorOn;

            for (int py = 0; py < 8; ++py) {
                uint8_t rowBits = glyph[static_cast<size_t>(py)];
                if (underline && py == 7) rowBits = 0x1F;
                if (invertBlink) rowBits = static_cast<uint8_t>((~rowBits) & 0x1F);

                float dy = rowY + static_cast<float>(py) * dotH;
                for (int px = 0; px < 5; ++px) {
                    bool lit = ((rowBits >> (4 - px)) & 1) != 0;
                    float dx = colX + static_cast<float>(px) * dotW;
                    juce::Rectangle<float> dotRect(dx + 0.35f, dy + 0.35f,
                                                   std::max(1.0f, dotW - 0.7f),
                                                   std::max(1.0f, dotH - 0.7f));
                    if (lit) {
                        g.setColour(dotWide);
                        g.fillRect(dotRect.expanded(1.4f));
                        g.setColour(dotBloom);
                        g.fillRect(dotRect.expanded(0.6f));
                        g.setColour(dotOn);
                        g.fillRect(dotRect);
                        g.setColour(dotCore.withAlpha(0.55f));
                        g.fillRect(dotRect.reduced(0.35f));
                    } else {
                        g.setColour(dotOff);
                        g.fillRect(dotRect);
                    }
                }
            }
        }
    }

    // Subtle crisp glass specular reflection across upper glass edge
    juce::ColourGradient gloss(juce::Colours::white.withAlpha(0.09f), glass.getX(), glass.getY(),
                               juce::Colours::transparentWhite, glass.getX() + 35.0f, glass.getY() + glass.getHeight() * 0.44f, false);
    g.setGradientFill(gloss);
    g.fillRoundedRectangle(glass.withHeight(glass.getHeight() * 0.46f), 2.5f);
}

} // namespace tx802
