#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

namespace tx802 {

namespace {

juce::String formatVoiceCode(uint8_t voiceNum) {
    if (voiceNum < 64)   return "I" + juce::String(voiceNum + 1).paddedLeft('0', 2);
    if (voiceNum < 128)  return "C" + juce::String(voiceNum - 63).paddedLeft('0', 2);
    if (voiceNum < 192)  return "A" + juce::String(voiceNum - 127).paddedLeft('0', 2);
    return "B" + juce::String(voiceNum - 191).paddedLeft('0', 2);
}

juce::String formatRxCh(uint8_t rxCh) {
    if (rxCh < 16)  return "CH" + juce::String(rxCh + 1);
    if (rxCh == 16) return "OMNI";
    return "OFF";
}

int qwertyKeyToMidiNote(int keyCode) {
    switch (keyCode) {
        case 'Z': case 'z': return 60; // C3
        case 'S': case 's': return 61;
        case 'X': case 'x': return 62; // D3
        case 'D': case 'd': return 63;
        case 'C': case 'c': return 64; // E3
        case 'V': case 'v': return 65; // F3
        case 'G': case 'g': return 66;
        case 'B': case 'b': return 67; // G3
        case 'H': case 'h': return 68;
        case 'N': case 'n': return 69; // A3
        case 'J': case 'j': return 70;
        case 'M': case 'm': return 71; // B3
        case ',':           return 72; // C4
        default: return -1;
    }
}

} // namespace

// ============================================================================
// TX802LookAndFeel (Custom Studio Rack Controls — Zero Stock JUCE Chrome)
// ============================================================================
TX802LookAndFeel::TX802LookAndFeel() {
    setColour(juce::TooltipWindow::backgroundColourId, juce::Colour(0xF20D1316));
    setColour(juce::TooltipWindow::textColourId,       juce::Colour(0xFFE2F0EE));
    setColour(juce::TooltipWindow::outlineColourId,    juce::Colour(0xFF34C49B));
    setColour(juce::PopupMenu::backgroundColourId,     juce::Colour(0xFF101619));
    setColour(juce::PopupMenu::textColourId,           juce::Colour(0xFFDCEAE8));
    setColour(juce::PopupMenu::highlightedBackgroundColourId, juce::Colour(0xFF1B3C33));
    setColour(juce::PopupMenu::highlightedTextColourId,       juce::Colour(0xFF68F8CC));
}

void TX802LookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button,
                                            const juce::Colour& backgroundColour,
                                            bool hovered, bool down)
{
    auto b = button.getLocalBounds().toFloat().reduced(0.5f);
    juce::Colour accent = button.findColour(juce::TextButton::buttonOnColourId);
    bool hasAccentPip = (accent.getAlpha() > 10 && button.getButtonText().length() > 1);

    g.setColour(juce::Colour(0xFF070A0C));
    g.fillRoundedRectangle(b, 4.0f);

    auto cap = b.reduced(1.0f);
    if (down) cap.translate(0.0f, 0.8f);

    juce::Colour base = backgroundColour;
    juce::Colour top = down ? base.darker(0.10f) : (hovered ? base.brighter(0.16f) : base.brighter(0.07f));
    juce::Colour bot = down ? base.darker(0.24f) : base.darker(0.18f);
    juce::ColourGradient grad(top, cap.getX(), cap.getY(), bot, cap.getX(), cap.getBottom(), false);
    g.setGradientFill(grad);
    g.fillRoundedRectangle(cap, 3.2f);

    g.setColour(juce::Colours::white.withAlpha(down ? 0.04f : (hovered ? 0.16f : 0.10f)));
    g.drawHorizontalLine(static_cast<int>(cap.getY() + 1.0f), cap.getX() + 3.0f, cap.getRight() - 3.0f);

    g.setColour(hovered ? accent.withAlpha(0.75f) : juce::Colour(0xFF36434A));
    g.drawRoundedRectangle(cap, 3.2f, hovered ? 1.0f : 0.8f);

    if (hasAccentPip) {
        float px = cap.getX() + 6.5f;
        float py = cap.getCentreY() - 2.2f;
        g.setColour(accent.withAlpha(hovered || down ? 0.35f : 0.16f));
        g.fillEllipse(px - 1.5f, py - 1.5f, 7.4f, 7.4f);
        g.setColour(accent.withAlpha(hovered || down ? 1.0f : 0.82f));
        g.fillEllipse(px, py, 4.4f, 4.4f);
    }
}

void TX802LookAndFeel::drawButtonText(juce::Graphics& g, juce::TextButton& button,
                                      bool hovered, bool down)
{
    auto b = button.getLocalBounds().toFloat().reduced(2.0f);
    if (down) b.translate(0.0f, 0.8f);
    juce::Colour accent = button.findColour(juce::TextButton::buttonOnColourId);
    bool hasPip = (accent.getAlpha() > 10 && button.getButtonText().length() > 1);
    if (hasPip) b.removeFromLeft(11.0f);

    g.setColour(hovered ? juce::Colour(0xFFF6FCFB) : juce::Colour(0xFFD8E5E8));
    g.setFont(juce::FontOptions(button.getButtonText().length() <= 1 ? 13.0f : 9.8f, juce::Font::bold));
    g.drawText(button.getButtonText(), b, juce::Justification::centred, false);
}

void TX802LookAndFeel::drawComboBox(juce::Graphics& g, int width, int height, bool isButtonDown,
                                    int, int, int, int, juce::ComboBox& box)
{
    auto b = juce::Rectangle<float>(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)).reduced(0.5f);

    juce::ColourGradient bg(juce::Colour(0xFF0A1013), b.getX(), b.getY(),
                            juce::Colour(0xFF10191D), b.getX(), b.getBottom(), false);
    g.setGradientFill(bg);
    g.fillRoundedRectangle(b, 4.0f);

    g.setColour(juce::Colour(0xFF34D4A4).withAlpha(0.85f));
    g.fillRoundedRectangle(b.getX() + 2.0f, b.getY() + 4.0f, 2.5f, b.getHeight() - 8.0f, 1.2f);

    bool hot = box.isMouseOver() || isButtonDown;
    g.setColour(hot ? juce::Colour(0xFF3CE0B0) : juce::Colour(0xFF2D3C44));
    g.drawRoundedRectangle(b, 4.0f, 1.0f);

    float arrowZoneX = b.getRight() - 24.0f;
    g.setColour(juce::Colour(0xFF1E2B31));
    g.drawVerticalLine(static_cast<int>(arrowZoneX), b.getY() + 4.0f, b.getBottom() - 4.0f);

    juce::Path arrow;
    float cx = arrowZoneX + 12.0f;
    float cy = b.getCentreY();
    arrow.startNewSubPath(cx - 4.2f, cy - 2.0f);
    arrow.lineTo(cx, cy + 2.5f);
    arrow.lineTo(cx + 4.2f, cy - 2.0f);
    g.setColour(hot ? juce::Colour(0xFF64F8CC) : juce::Colour(0xFF38C99E));
    g.strokePath(arrow, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void TX802LookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label) {
    label.setBounds(10, 1, box.getWidth() - 36, box.getHeight() - 2);
    label.setFont(juce::FontOptions(11.0f, juce::Font::bold));
}

void TX802LookAndFeel::drawToggleButton(juce::Graphics& g, juce::ToggleButton& button,
                                        bool hovered, bool down)
{
    auto b = button.getLocalBounds().toFloat().reduced(0.5f);
    bool on = button.getToggleState();

    g.setColour(juce::Colour(0xFF070A0C));
    g.fillRoundedRectangle(b, 4.0f);

    auto cap = b.reduced(1.0f);
    if (down) cap.translate(0.0f, 0.7f);

    juce::Colour bgTop = on ? juce::Colour(0xFF1A302B) : juce::Colour(0xFF1D2327);
    juce::Colour bgBot = on ? juce::Colour(0xFF11211D) : juce::Colour(0xFF13181B);
    juce::ColourGradient grad(bgTop, cap.getX(), cap.getY(), bgBot, cap.getX(), cap.getBottom(), false);
    g.setGradientFill(grad);
    g.fillRoundedRectangle(cap, 3.2f);

    g.setColour(on ? juce::Colour(0xFF38D4A6).withAlpha(hovered ? 0.95f : 0.65f)
                   : (hovered ? juce::Colour(0xFF4B5C64) : juce::Colour(0xFF2F3B41)));
    g.drawRoundedRectangle(cap, 3.2f, 0.95f);

    float lx = cap.getX() + 9.0f;
    float ly = cap.getCentreY();
    if (on) {
        g.setColour(juce::Colour(0xFF3CFFAE).withAlpha(0.28f));
        g.fillEllipse(lx - 5.5f, ly - 5.5f, 11.0f, 11.0f);
    }
    g.setColour(juce::Colour(0xFF0A1012));
    g.fillEllipse(lx - 3.8f, ly - 3.8f, 7.6f, 7.6f);
    g.setColour(on ? juce::Colour(0xFF4CFFB8) : juce::Colour(0xFF23302B));
    g.fillEllipse(lx - 2.8f, ly - 2.8f, 5.6f, 5.6f);
    if (on) {
        g.setColour(juce::Colours::white.withAlpha(0.75f));
        g.fillEllipse(lx - 1.4f, ly - 1.8f, 2.0f, 1.8f);
    }

    g.setColour(on ? juce::Colour(0xFFCCF8EA) : juce::Colour(0xFF8FA2AC));
    g.setFont(juce::FontOptions(9.6f, juce::Font::bold));
    g.drawText(button.getButtonText(), cap.withTrimmedLeft(18.0f).withTrimmedRight(4.0f),
               juce::Justification::centredLeft, false);
}

void TX802LookAndFeel::drawPopupMenuBackground(juce::Graphics& g, int width, int height) {
    auto r = juce::Rectangle<float>(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height));
    g.setColour(juce::Colour(0xFF0E1418));
    g.fillRect(r);
    g.setColour(juce::Colour(0xFF2F424A));
    g.drawRect(r.reduced(0.5f), 1.0f);
}

void TX802LookAndFeel::drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area,
                                         bool isSeparator, bool isActive, bool isHighlighted,
                                         bool isTicked, bool, const juce::String& text,
                                         const juce::String&, const juce::Drawable*, const juce::Colour*)
{
    if (isSeparator) {
        g.setColour(juce::Colour(0xFF223036));
        g.drawHorizontalLine(area.getCentreY(), static_cast<float>(area.getX() + 6), static_cast<float>(area.getRight() - 6));
        return;
    }
    auto r = area.reduced(2, 1);
    if (isHighlighted && isActive) {
        g.setColour(juce::Colour(0xFF1A3D34));
        g.fillRoundedRectangle(r.toFloat(), 3.0f);
    }
    g.setColour(isHighlighted ? juce::Colour(0xFF70FAD0) : (isTicked ? juce::Colour(0xFF44DCA8) : juce::Colour(0xFFD2E2E6)));
    g.setFont(juce::FontOptions(11.0f, isTicked ? juce::Font::bold : juce::Font::plain));
    g.drawText(text, r.withTrimmedLeft(8), juce::Justification::centredLeft, true);
}

// ============================================================================
// PrecisionKnob
// ============================================================================
PrecisionKnob::PrecisionKnob(const juce::String& title, const juce::String& suffix, double defaultVal)
    : title_(title), suffix_(suffix)
{
    setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    setDoubleClickReturnValue(true, defaultVal);
    setWantsKeyboardFocus(false);
    setTitle(title);
}

void PrecisionKnob::mouseDown(const juce::MouseEvent& e) {
    if (e.mods.isRightButtonDown() || e.mods.isAltDown()) {
        if (onRightClick) onRightClick();
        return;
    }
    juce::Slider::mouseDown(e);
}

void PrecisionKnob::mouseEnter(const juce::MouseEvent& e) {
    juce::Slider::mouseEnter(e);
    if (onHoverChanged) onHoverChanged(true);
}

void PrecisionKnob::mouseExit(const juce::MouseEvent& e) {
    juce::Slider::mouseExit(e);
    if (onHoverChanged) onHoverChanged(false);
}

void PrecisionKnob::paint(juce::Graphics& g) {
    auto b = getLocalBounds().toFloat();
    auto labelArea = b.removeFromBottom(12.0f);
    auto knobArea = b.reduced(2.0f);
    float side = std::min(knobArea.getWidth(), knobArea.getHeight());
    auto circle = knobArea.withSizeKeepingCentre(side, side);
    float cx = circle.getCentreX();
    float cy = circle.getCentreY();
    float outerR = side * 0.45f;
    float arcR = outerR - 3.0f;

    float norm = static_cast<float>((getValue() - getMinimum()) / std::max(1e-6, getMaximum() - getMinimum()));
    float startAng = juce::MathConstants<float>::pi * 1.25f;
    float endAng   = juce::MathConstants<float>::pi * 2.75f;
    float curAng   = startAng + norm * (endAng - startAng);

    for (int i = 0; i <= 10; ++i) {
        float t = static_cast<float>(i) / 10.0f;
        float a = startAng + t * (endAng - startAng);
        bool major = (i == 0 || i == 5 || i == 10);
        float r1 = outerR - 0.8f;
        float r2 = outerR + (major ? 2.6f : 1.5f);
        g.setColour((t <= norm + 0.01f) ? juce::Colour(0xFF42E0B0).withAlpha(0.75f)
                                        : juce::Colour(0xFF4E5E66).withAlpha(major ? 0.7f : 0.4f));
        g.drawLine(cx + std::sin(a) * r1, cy - std::cos(a) * r1,
                   cx + std::sin(a) * r2, cy - std::cos(a) * r2, major ? 1.1f : 0.8f);
    }

    juce::Path bgArc;
    bgArc.addCentredArc(cx, cy, arcR, arcR, 0.0f, startAng, endAng, true);
    g.setColour(juce::Colour(0xFF0E1417));
    g.strokePath(bgArc, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    juce::Path valArc;
    valArc.addCentredArc(cx, cy, arcR, arcR, 0.0f, startAng, curAng, true);
    g.setColour(juce::Colour(0xFF3AE0B0).withAlpha(0.24f));
    g.strokePath(valArc, juce::PathStrokeType(5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(juce::Colour(0xFF44E8B8));
    g.strokePath(valArc, juce::PathStrokeType(2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    auto cap = circle.reduced(6.2f);
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillEllipse(cap.translated(0.0f, 1.8f));

    juce::ColourGradient skirtGrad(juce::Colour(0xFF4A555C), cap.getX(), cap.getY(),
                                   juce::Colour(0xFF14191C), cap.getX(), cap.getBottom(), false);
    g.setGradientFill(skirtGrad);
    g.fillEllipse(cap);

    auto topFace = cap.reduced(2.4f);
    juce::ColourGradient faceGrad(juce::Colour(0xFF364148), topFace.getX(), topFace.getY(),
                                  juce::Colour(0xFF1C2227), topFace.getRight(), topFace.getBottom(), false);
    g.setGradientFill(faceGrad);
    g.fillEllipse(topFace);
    g.setColour(juce::Colours::white.withAlpha(0.16f));
    g.drawEllipse(topFace, 0.7f);

    float pr = topFace.getWidth() * 0.45f;
    float x1 = cx + std::sin(curAng) * (pr * 0.25f);
    float y1 = cy - std::cos(curAng) * (pr * 0.25f);
    float x2 = cx + std::sin(curAng) * pr;
    float y2 = cy - std::cos(curAng) * pr;
    g.setColour(juce::Colour(0xFFF2FAF8));
    g.drawLine(x1, y1, x2, y2, 1.9f);

    g.setColour(isMouseOverOrDragging() ? juce::Colour(0xFF64F8CC) : juce::Colour(0xFF9EB0BA));
    g.setFont(juce::FontOptions(8.6f, juce::Font::bold));
    juce::String txt = isMouseOverOrDragging()
        ? (juce::String(static_cast<int>(std::round(getValue() * 100.0))) + suffix_)
        : title_;
    g.drawText(txt, labelArea, juce::Justification::centred, false);
}

// ============================================================================
// HardwareWheel
// ============================================================================
HardwareWheel::HardwareWheel(juce::Colour accentCol, bool bipolarCenter)
    : accentCol_(accentCol), bipolarCenter_(bipolarCenter)
{
    setSliderStyle(juce::Slider::LinearVertical);
    setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    setDoubleClickReturnValue(true, bipolarCenter ? 8192.0 : 0.0);
    setWantsKeyboardFocus(false);
}

void HardwareWheel::paint(juce::Graphics& g) {
    auto b = getLocalBounds().toFloat().reduced(1.0f);

    g.setColour(juce::Colour(0xFF06090B));
    g.fillRoundedRectangle(b, 4.0f);
    g.setColour(juce::Colour(0xFF253137));
    g.drawRoundedRectangle(b, 4.0f, 0.9f);

    auto wheel = b.reduced(3.5f, 3.0f);
    juce::ColourGradient cyl(juce::Colour(0xFF151A1E), wheel.getX(), wheel.getY(),
                             juce::Colour(0xFF12161A), wheel.getX(), wheel.getBottom(), false);
    cyl.addColour(0.28, juce::Colour(0xFF2C343A));
    cyl.addColour(0.50, juce::Colour(0xFF39444C));
    cyl.addColour(0.75, juce::Colour(0xFF21282D));
    g.setGradientFill(cyl);
    g.fillRoundedRectangle(wheel, 2.5f);

    float norm = static_cast<float>((getValue() - getMinimum()) / std::max(1e-6, getMaximum() - getMinimum()));
    float markerY = wheel.getBottom() - 6.0f - norm * (wheel.getHeight() - 12.0f);

    g.setColour(juce::Colours::black.withAlpha(0.45f));
    for (float gy = wheel.getY() + 4.0f; gy < wheel.getBottom() - 3.0f; gy += 4.5f) {
        g.drawHorizontalLine(static_cast<int>(gy), wheel.getX() + 1.5f, wheel.getRight() - 1.5f);
        g.setColour(juce::Colours::white.withAlpha(0.06f));
        g.drawHorizontalLine(static_cast<int>(gy + 1.0f), wheel.getX() + 2.0f, wheel.getRight() - 2.0f);
        g.setColour(juce::Colours::black.withAlpha(0.45f));
    }

    if (bipolarCenter_) {
        g.setColour(juce::Colour(0xFF4C606A));
        g.drawHorizontalLine(static_cast<int>(b.getCentreY()), b.getX(), b.getX() + 3.0f);
        g.drawHorizontalLine(static_cast<int>(b.getCentreY()), b.getRight() - 3.0f, b.getRight());
    }

    auto notch = juce::Rectangle<float>(wheel.getX() + 1.5f, markerY - 2.5f, wheel.getWidth() - 3.0f, 5.0f);
    g.setColour(accentCol_.withAlpha(0.32f));
    g.fillRoundedRectangle(notch.expanded(1.2f), 2.0f);
    g.setColour(accentCol_);
    g.fillRoundedRectangle(notch, 1.5f);
    g.setColour(juce::Colours::white.withAlpha(0.65f));
    g.fillRoundedRectangle(notch.reduced(2.0f, 1.5f), 0.8f);
}

// ============================================================================
// HardwareKeyButton
// ============================================================================
HardwareKeyButton::HardwareKeyButton(PanelKey key, const juce::String& label, const juce::String& subLabel,
                                     juce::Colour baseCol, juce::Colour accentCol)
    : key_(key), label_(label), subLabel_(subLabel), baseCol_(baseCol), accentCol_(accentCol)
{
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setWantsKeyboardFocus(false);
    setTitle(subLabel.isNotEmpty() ? (label + " " + subLabel) : label);
}

void HardwareKeyButton::setLatched(bool l) {
    if (latched_ != l) { latched_ = l; repaint(); }
}

void HardwareKeyButton::setActiveGlow(bool g) {
    if (activeGlow_ != g) { activeGlow_ = g; repaint(); }
}

void HardwareKeyButton::setTgTelemetry(int tgIndex, const OpenAMTX802Processor::TgInfo& info, bool toMixI, bool toMixII) {
    isTgStrip_ = true;
    tgIndex_ = tgIndex;
    tgInfo_ = info;
    toMixI_ = toMixI;
    toMixII_ = toMixII;
    repaint();
}

void HardwareKeyButton::mouseDown(const juce::MouseEvent& e) {
    if (e.mods.isRightButtonDown()) {
        if (onToggleLatch) onToggleLatch(key_);
        return;
    }
    pressed_ = true;
    repaint();
    if (onPressChanged) onPressChanged(key_, true);
}

void HardwareKeyButton::mouseUp(const juce::MouseEvent& e) {
    if (e.mods.isRightButtonDown()) return;
    if (pressed_) {
        pressed_ = false;
        repaint();
        if (onPressChanged) onPressChanged(key_, false);
    }
}

void HardwareKeyButton::paint(juce::Graphics& g) {
    auto well = getLocalBounds().toFloat().reduced(0.5f);
    bool down = pressed_ || latched_;

    g.setColour(juce::Colour(0xFF070A0C));
    g.fillRoundedRectangle(well, 5.0f);
    g.setColour(juce::Colours::white.withAlpha(0.06f));
    g.drawHorizontalLine(static_cast<int>(well.getBottom() - 0.5f), well.getX() + 4.0f, well.getRight() - 4.0f);

    auto b = well.reduced(1.6f);
    if (down) b.translate(0.0f, 1.0f);

    juce::Colour topCol = down ? baseCol_.brighter(0.18f) : (hovered_ ? baseCol_.brighter(0.12f) : baseCol_.brighter(0.06f));
    juce::Colour botCol = down ? baseCol_.darker(0.08f)   : baseCol_.darker(0.22f);
    juce::ColourGradient grad(topCol, b.getX(), b.getY(), botCol, b.getX(), b.getBottom(), false);
    g.setGradientFill(grad);
    g.fillRoundedRectangle(b, 4.0f);

    g.setColour(juce::Colours::white.withAlpha(down ? 0.05f : (hovered_ ? 0.16f : 0.10f)));
    g.drawHorizontalLine(static_cast<int>(b.getY() + 1.0f), b.getX() + 4.0f, b.getRight() - 4.0f);

    if (activeGlow_ || latched_) {
        juce::Colour glowCol = latched_ ? juce::Colour(0xFFFFB84D) : accentCol_;
        juce::ColourGradient spill(glowCol.withAlpha(0.20f), b.getX(), b.getY(),
                                   juce::Colours::transparentBlack, b.getX(), b.getY() + b.getHeight() * 0.55f, false);
        g.setGradientFill(spill);
        g.fillRoundedRectangle(b, 4.0f);
    }

    juce::Colour border = latched_ ? juce::Colour(0xFFFFBC52)
                                   : (activeGlow_ ? accentCol_.withAlpha(0.95f)
                                                  : (hovered_ ? juce::Colour(0xFF4D5D66) : juce::Colour(0xFF2D383E)));
    g.setColour(border);
    g.drawRoundedRectangle(b, 4.0f, (latched_ || activeGlow_) ? 1.35f : 0.85f);

    auto stripe = juce::Rectangle<float>(b.getX() + 5.0f, b.getY() + 3.5f, b.getWidth() - 10.0f, 3.0f);
    if (activeGlow_ || down) {
        g.setColour(accentCol_.withAlpha(0.32f));
        g.fillRoundedRectangle(stripe.expanded(1.5f, 1.2f), 2.5f);
    }
    g.setColour(accentCol_.withAlpha(down || activeGlow_ ? 1.0f : 0.72f));
    g.fillRoundedRectangle(stripe, 1.5f);

    if (isTgStrip_) {
        auto content = b.reduced(5.0f, 8.0f);
        auto topRow = content.removeFromTop(14.5f);

        g.setColour(activeGlow_ ? juce::Colour(0xFF68FAD0) : juce::Colour(0xFFEAF3F5));
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText("TG" + juce::String(tgIndex_ + 1), topRow.removeFromLeft(28.0f), juce::Justification::centredLeft, false);

        for (int v = 0; v < 2; ++v) {
            bool vLit = (tgInfo_.activeVoices > v) || (v == 0 && tgInfo_.led);
            float lx = topRow.getRight() - 16.0f + static_cast<float>(v) * 8.5f;
            float ly = topRow.getCentreY() - 3.0f;
            if (vLit) {
                g.setColour(juce::Colour(0xFF40FF98).withAlpha(0.34f));
                g.fillEllipse(lx - 2.0f, ly - 2.0f, 10.0f, 10.0f);
            }
            g.setColour(juce::Colour(0xFF0A120E));
            g.fillEllipse(lx - 0.6f, ly - 0.6f, 7.2f, 7.2f);
            g.setColour(vLit ? juce::Colour(0xFF52FFA6) : juce::Colour(0xFF192822));
            g.fillEllipse(lx, ly, 6.0f, 6.0f);
            if (vLit) {
                g.setColour(juce::Colours::white.withAlpha(0.75f));
                g.fillEllipse(lx + 1.2f, ly + 1.0f, 2.0f, 1.8f);
            }
        }

        bool isLinked = (tgInfo_.groupMaster != tgIndex_);
        juce::String vCode = isLinked
            ? ("<- TG" + juce::String(tgInfo_.groupMaster + 1))
            : formatVoiceCode(tgInfo_.voiceNum);

        auto midRow = content.removeFromTop(15.0f);
        g.setColour(isLinked ? juce::Colour(0xFF84A6B2) : juce::Colour(0xFFE6F2F4));
        g.setFont(juce::FontOptions(10.0f, isLinked ? juce::Font::plain : juce::Font::bold));
        g.drawText(vCode, midRow, juce::Justification::centredLeft, false);

        auto botRow = content.removeFromTop(14.0f);
        g.setColour(juce::Colour(0xFF839BA4));
        g.setFont(juce::FontOptions(8.2f, juce::Font::bold));
        g.drawText(formatRxCh(tgInfo_.rxCh), botRow.removeFromLeft(30.0f), juce::Justification::centredLeft, false);

        juce::String mixStr = (toMixI_ && toMixII_) ? "I+II" : (toMixI_ ? "I(L)" : (toMixII_ ? "II(R)" : "OFF"));
        juce::Colour mixCol = (toMixI_ && toMixII_) ? juce::Colour(0xFF42E0B0)
                            : (toMixI_ ? juce::Colour(0xFF66C2FF)
                            : (toMixII_ ? juce::Colour(0xFFF0AA46) : juce::Colour(0xFF566268)));
        auto pill = botRow.removeFromRight(28.0f).reduced(0.0f, 0.8f);
        g.setColour(mixCol.withAlpha(0.14f));
        g.fillRoundedRectangle(pill, 2.0f);
        g.setColour(mixCol.withAlpha(0.55f));
        g.drawRoundedRectangle(pill, 2.0f, 0.65f);
        g.setColour(mixCol);
        g.setFont(juce::FontOptions(8.0f, juce::Font::bold));
        g.drawText(mixStr, pill, juce::Justification::centred, false);

        auto mRect = juce::Rectangle<float>(b.getX() + 5.0f, b.getBottom() - 6.5f, b.getWidth() - 10.0f, 3.0f);
        constexpr int segs = 8;
        float gap = 1.4f;
        float segW = (mRect.getWidth() - gap * (segs - 1)) / static_cast<float>(segs);
        float fillFrac = std::min(1.0f, tgInfo_.peak * 2.1f);
        int litSegs = static_cast<int>(std::ceil(fillFrac * segs));
        for (int s = 0; s < segs; ++s) {
            float sx = mRect.getX() + static_cast<float>(s) * (segW + gap);
            juce::Colour c = (s >= 7) ? juce::Colour(0xFFFF5E5E)
                           : (s >= 5 ? juce::Colour(0xFFF2B24C) : juce::Colour(0xFF3BE0AE));
            g.setColour(s < litSegs ? c : juce::Colour(0xFF0E1518));
            g.fillRoundedRectangle(sx, mRect.getY(), segW, mRect.getHeight(), 0.8f);
        }
        return;
    }

    auto textArea = b.reduced(3.0f, 7.5f);
    g.setColour(activeGlow_ ? juce::Colour(0xFFFFFFFF) : juce::Colour(0xFFEAF2F4));
    if (subLabel_.isNotEmpty()) {
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText(label_, textArea.removeFromTop(textArea.getHeight() * 0.56f), juce::Justification::centred, false);
        g.setColour(activeGlow_ ? accentCol_.brighter(0.35f) : juce::Colour(0xFF93AAB4));
        g.setFont(juce::FontOptions(8.6f, juce::Font::bold));
        g.drawText(subLabel_, textArea, juce::Justification::centred, false);
    } else {
        g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        g.drawText(label_, textArea, juce::Justification::centred, false);
    }

    if (latched_) {
        g.setColour(juce::Colour(0xFFFFBC52).withAlpha(0.35f));
        g.fillEllipse(b.getRight() - 11.5f, b.getY() + 7.5f, 8.0f, 8.0f);
        g.setColour(juce::Colour(0xFFFFC866));
        g.fillEllipse(b.getRight() - 9.8f, b.getY() + 9.2f, 4.6f, 4.6f);
    }
}

// ============================================================================
// FaceplateComponent (Exact 1140x608 / 1140x476 Dec 15 Hardware Rackmount Panel)
// ============================================================================
class OpenAMTX802Editor::FaceplateComponent : public juce::Component {
public:
    FaceplateComponent(OpenAMTX802Processor& proc, OpenAMTX802Editor& owner)
        : processor_(proc), owner_(owner)
    {
        setWantsKeyboardFocus(false);

        lcd_.onWheelStep = [this](int delta) {
            processor_.pressPanelKey(delta > 0 ? PanelKey::YesInc : PanelKey::NoDec, 45);
        };
        lcd_.setTitle("TX802 2x40 LCD Display");
        lcd_.setTooltip("Live 2x40 HD44780 LCD driven by TX802 XB224 ROM. Scroll mouse wheel for +1/-1.");
        addAndMakeVisible(lcd_);

        algDisplay_.setTitle("6-Operator FM Topology Display");
        algDisplay_.setTooltip("Live 6-operator FM Algorithm topology & operator levels (click FM EDIT to customize).");
        addAndMakeVisible(algDisplay_);

        miniKeyboard_.onNoteEvent = [this](int note, bool isOn, int vel) {
            processor_.sendVirtualMidiNote(note, isOn, vel);
        };
        miniKeyboard_.setTitle("On-Screen Audition Keyboard");
        miniKeyboard_.setTooltip("Playable 4-octave audition keyboard (drag for glissando; lower click = higher velocity).");
        addAndMakeVisible(miniKeyboard_);

        auto styleToolBtn = [](juce::TextButton& b, uint32_t bg, uint32_t pipAccent, const juce::String& tip) {
            b.setColour(juce::TextButton::buttonColourId,   juce::Colour(bg));
            b.setColour(juce::TextButton::buttonOnColourId, juce::Colour(pipAccent));
            b.setColour(juce::TextButton::textColourOffId,  juce::Colour(0xFFEAF2F4));
            b.setTooltip(tip);
            b.setTitle(b.getButtonText());
            b.setWantsKeyboardFocus(false);
        };

        styleToolBtn(prevPerfBtn_, 0xFF20282D, 0x00000000, "Previous Performance (-1)");
        styleToolBtn(nextPerfBtn_, 0xFF20282D, 0x00000000, "Next Performance (+1)");
        prevPerfBtn_.onClick = [this] {
            int cur = static_cast<int>(snap_.currentPerf);
            processor_.selectPerformance((cur + 63) % 64);
            owner_.refreshFromProcessor();
        };
        nextPerfBtn_.onClick = [this] {
            int cur = static_cast<int>(snap_.currentPerf);
            processor_.selectPerformance((cur + 1) % 64);
            owner_.refreshFromProcessor();
        };
        addAndMakeVisible(prevPerfBtn_);
        addAndMakeVisible(nextPerfBtn_);

        perfSelector_.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xFF0C1215));
        perfSelector_.setColour(juce::ComboBox::outlineColourId,    juce::Colour(0xFF2D3E46));
        perfSelector_.setColour(juce::ComboBox::textColourId,       juce::Colour(0xFFE2F6F0));
        perfSelector_.setColour(juce::ComboBox::arrowColourId,      juce::Colour(0xFF3EE0B0));
        perfSelector_.setTitle("Performance Selector");
        perfSelector_.setTooltip("Quick-select any of the 64 Internal Performances (routes through real TX802 keypad).");
        perfSelector_.setWantsKeyboardFocus(false);
        populatePerformanceMenu();
        perfSelector_.onChange = [this] {
            if (suppressPerfCombo_) return;
            int id = perfSelector_.getSelectedId();
            if (id >= 1 && id <= 64) {
                processor_.selectPerformance(id - 1);
                owner_.refreshFromProcessor();
            }
        };
        addAndMakeVisible(perfSelector_);

        struct KeyDef { PanelKey k; const char* lbl; const char* sub; uint32_t base; uint32_t acc; const char* tip; };
        const KeyDef defs[32] = {
            {PanelKey::Key0, "0", "", 0xFF20262A, 0xFF6B808C, "Keypad 0 (Right-click to latch)"},
            {PanelKey::Key1, "1", "", 0xFF20262A, 0xFF6B808C, "Keypad 1 / Op 1 (Hold ENTER + 1 in Voice Edit 1 to toggle Op 1)"},
            {PanelKey::Key2, "2", "", 0xFF20262A, 0xFF6B808C, "Keypad 2 / Op 2"},
            {PanelKey::Key3, "3", "", 0xFF20262A, 0xFF6B808C, "Keypad 3 / Op 3"},
            {PanelKey::Key4, "4", "", 0xFF20262A, 0xFF6B808C, "Keypad 4 / Op 4"},
            {PanelKey::Key5, "5", "", 0xFF20262A, 0xFF6B808C, "Keypad 5 / Op 5"},
            {PanelKey::Key6, "6", "", 0xFF20262A, 0xFF6B808C, "Keypad 6 / Op 6"},
            {PanelKey::Key7, "7", "", 0xFF20262A, 0xFF6B808C, "Keypad 7"},
            {PanelKey::Key8, "8", "", 0xFF20262A, 0xFF6B808C, "Keypad 8 (Hold 8+9 on boot for Service Diagnostics)"},
            {PanelKey::Key9, "9", "", 0xFF20262A, 0xFF6B808C, "Keypad 9 (Hold 8+9 on boot for Service Diagnostics)"},
            {PanelKey::CursorLeft,  "<", "CUR",    0xFF202A30, 0xFF4CB6C8, "Cursor Left (Left Arrow key)"},
            {PanelKey::CursorRight, ">", "CUR",    0xFF202A30, 0xFF4CB6C8, "Cursor Right (Right Arrow key)"},
            {PanelKey::Enter,  "ENTER", "OK",      0xFF2A3033, 0xFFF0A63E, "ENTER (Right-click to latch for operator toggle / diagnostic actions)"},
            {PanelKey::NoDec,  "-1", "NO/OFF",     0xFF222A2F, 0xFF4CB6C8, "Decrement / NO / OFF (Down Arrow or '-')"},
            {PanelKey::YesInc, "+1", "YES/ON",     0xFF222A2F, 0xFF4CB6C8, "Increment / YES / ON (Up Arrow or '+')"},
            {PanelKey::Minus,  "-", "SIGN",        0xFF22292D, 0xFF8A9DA8, "Negative Sign"},

            {PanelKey::PerfSelect,  "PERF",   "SELECT", 0xFF1A2A27, 0xFF34DFAC, "Performance Select mode (Play mode)"},
            {PanelKey::VoiceSelect, "VOICE",  "SELECT", 0xFF1A2A27, 0xFF34DFAC, "Voice Select mode (Assign voices per TG)"},
            {PanelKey::SystemSetup, "SYSTEM", "SETUP",  0xFF212635, 0xFF7D95F0, "System Setup (MIDI, Master Tune, Memory Protect, Microtuning)"},
            {PanelKey::Utility,     "UTILITY","",       0xFF212635, 0xFF7D95F0, "Utility (Init Performance/Voice, Copy Operator, Bulk Transmit)"},
            {PanelKey::PerfEdit,    "PERF",   "EDIT",   0xFF2F231E, 0xFFEC844B, "Performance Edit (1:RxCh 2:Out 3:Vol 4:Det 5:Lim 6:Shf 7:Microtune)"},
            {PanelKey::VoiceEdit1,  "VOICE",  "EDIT 1", 0xFF2F231E, 0xFFEC844B, "Voice Edit 1 (1:Osc 2:EG 3:KLS 4:Sns 5:Alg 6:LFO 7:PEG)"},
            {PanelKey::VoiceEdit2,  "VOICE",  "EDIT 2", 0xFF2F231E, 0xFFEC844B, "Voice Edit 2 (1:Poly/Mono 2:PB 3:Porta 4:MW 5:FC 6:BC 7:AT)"},
            {PanelKey::Store,       "STORE",  "MEM",    0xFF361E24, 0xFFF05468, "Store edited Performance or Voice into 24 KB battery-backed SRAM"},

            {PanelKey::TG1, "1", "TG 1", 0xFF1A2125, 0xFF34DFAC, "Tone Generator 1 (Voices 1-2)"},
            {PanelKey::TG2, "2", "TG 2", 0xFF1A2125, 0xFF34DFAC, "Tone Generator 2 (Voices 3-4)"},
            {PanelKey::TG3, "3", "TG 3", 0xFF1A2125, 0xFF34DFAC, "Tone Generator 3 (Voices 5-6)"},
            {PanelKey::TG4, "4", "TG 4", 0xFF1A2125, 0xFF34DFAC, "Tone Generator 4 (Voices 7-8)"},
            {PanelKey::TG5, "5", "TG 5", 0xFF1A2125, 0xFF34DFAC, "Tone Generator 5 (Voices 9-10)"},
            {PanelKey::TG6, "6", "TG 6", 0xFF1A2125, 0xFF34DFAC, "Tone Generator 6 (Voices 11-12)"},
            {PanelKey::TG7, "7", "TG 7", 0xFF1A2125, 0xFF34DFAC, "Tone Generator 7 (Voices 13-14)"},
            {PanelKey::TG8, "8", "TG 8", 0xFF1A2125, 0xFF34DFAC, "Tone Generator 8 (Voices 15-16)"},
        };

        for (const auto& d : defs) {
            size_t idx = static_cast<size_t>(d.k);
            auto btn = std::make_unique<HardwareKeyButton>(d.k, d.lbl, d.sub, juce::Colour(d.base), juce::Colour(d.acc));
            btn->setTooltip(d.tip);
            btn->onPressChanged = [this](PanelKey k, bool down) { processor_.setPanelKey(k, down); };
            btn->onToggleLatch = [this](PanelKey k) { processor_.toggleLatchKey(k); owner_.refreshFromProcessor(); };
            addAndMakeVisible(*btn);
            hwButtons_[idx] = std::move(btn);
        }

        styleToolBtn(loadRomBtn_,    0xFF1E2930, 0xFF56C2F0, "Load TX802 XB224 ROM (.bin / .zip), IC7/IC10 Data ROM, or DX7/TX802 SysEx (.syx)");
        styleToolBtn(testChordBtn_,  0xFF1B2B26, 0xFF3CE0AC, "Audition a 4-note Cmaj7 chord through the TX802 MIDI UART");
        styleToolBtn(panicBtn_,      0xFF2D1E22, 0xFFF05A68, "MIDI Panic: All Sound Off on Ch 1-16 & release any latched keys");
        styleToolBtn(diagBtn_,       0xFF2C241B, 0xFFF0A842, "Boot Yamaha TX802 holding 8+9 into TEST V1.5 17-JUN-88 hardware diagnostics");
        styleToolBtn(rebootBtn_,     0xFF22282C, 0xFF9EB0BA, "Power-cycle reset of the emulated HD63B03Y motherboard");
        styleToolBtn(clearLatchBtn_, 0xFF362A18, 0xFFFFC252, "Release all right-click latched hardware keys");
        styleToolBtn(fmEditBtn_,     0xFF172C28, 0xFF42F0BE, "Open Interactive 6-Operator FM Voice, Operator Copy/Swap & TG Trim Editor");

        loadRomBtn_.onClick    = [this] { owner_.openFileChooser(); };
        testChordBtn_.onClick  = [this] { processor_.triggerTestChord(); };
        panicBtn_.onClick      = [this] { miniKeyboard_.clearAllNotes(); processor_.midiPanic(); owner_.refreshFromProcessor(); };
        diagBtn_.onClick       = [this] { processor_.reboot(true); owner_.refreshFromProcessor(); };
        rebootBtn_.onClick     = [this] { processor_.reboot(false); owner_.refreshFromProcessor(); };
        clearLatchBtn_.onClick = [this] { processor_.clearLatchedKeys(); owner_.refreshFromProcessor(); };
        fmEditBtn_.onClick     = [this] { owner_.setOverlayMode(3); };

        addAndMakeVisible(loadRomBtn_);
        addAndMakeVisible(testChordBtn_);
        addAndMakeVisible(panicBtn_);
        addAndMakeVisible(diagBtn_);
        addAndMakeVisible(rebootBtn_);
        addAndMakeVisible(clearLatchBtn_);
        addAndMakeVisible(fmEditBtn_);
        clearLatchBtn_.setVisible(false);

        dacToggle_.setTitle("PCM54HP 16-Bit DAC");
        dacToggle_.setTooltip("Toggle authentic Burr-Brown PCM54HP 16-bit integer DAC quantization vs 32-bit clean output (right-click for Lock/CC)");
        dacToggle_.setWantsKeyboardFocus(false);
        dacToggle_.addMouseListener(this, false);
        addAndMakeVisible(dacToggle_);

        masterGainKnob_.onRightClick = [this] { processor_.midiCc().showMenu("masterGain", masterGainKnob_); };
        masterGainKnob_.onHoverChanged = [this](bool h) {
            if (h) owner_.updateHoverParam("masterGain", "Master output level before safety limiter (double-click = 100%)");
            else owner_.hoverBar_.clearInfo();
        };
        masterGainKnob_.onDragEnd = [this] { processor_.pushUndoSnapshot(); };
        addAndMakeVisible(masterGainKnob_);

        stereoWidthKnob_.onRightClick = [this] { processor_.midiCc().showMenu("stereoWidth", stereoWidthKnob_); };
        stereoWidthKnob_.onHoverChanged = [this](bool h) {
            if (h) owner_.updateHoverParam("stereoWidth", "Mix Bus I/II stereo width spread (double-click = 100%)");
            else owner_.hoverBar_.clearInfo();
        };
        stereoWidthKnob_.onDragEnd = [this] { processor_.pushUndoSnapshot(); };
        addAndMakeVisible(stereoWidthKnob_);

        pitchWheel_.setTitle("Pitch Bend Wheel");
        pitchWheel_.setTooltip("Pitch Bend Wheel (spring-returns to center on release)");
        pitchWheel_.setRange(0.0, 16383.0, 1.0);
        pitchWheel_.setValue(8192.0, juce::dontSendNotification);
        pitchWheel_.onValueChange = [this] { processor_.sendVirtualPitchBend(static_cast<int>(pitchWheel_.getValue())); };
        pitchWheel_.onDragEnd = [this] { pitchWheel_.setValue(8192.0, juce::sendNotificationSync); };
        addAndMakeVisible(pitchWheel_);

        modWheel_.setTitle("Modulation Wheel");
        modWheel_.setTooltip("Modulation Wheel (MIDI CC 1 -> TX802 LFO Pitch/Amp/EG modulation; double-click to reset)");
        modWheel_.setRange(0.0, 127.0, 1.0);
        modWheel_.setValue(0.0, juce::dontSendNotification);
        modWheel_.onValueChange = [this] { processor_.sendVirtualModWheel(static_cast<int>(modWheel_.getValue())); };
        addAndMakeVisible(modWheel_);

        gainAttach_ = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            processor_.apvts(), "masterGain", masterGainKnob_);
        widthAttach_ = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            processor_.apvts(), "stereoWidth", stereoWidthKnob_);
        dacAttach_ = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
            processor_.apvts(), "authenticDac", dacToggle_);
    }

    void mouseDown(const juce::MouseEvent& e) override {
        if (e.eventComponent == &dacToggle_ && (e.mods.isRightButtonDown() || e.mods.isAltDown())) {
            processor_.midiCc().showMenu("authenticDac", dacToggle_);
        }
    }

    void setScrollWheelEnabled(bool en) {
        masterGainKnob_.setScrollWheelEnabled(en);
        stereoWidthKnob_.setScrollWheelEnabled(en);
        pitchWheel_.setScrollWheelEnabled(en);
        modWheel_.setScrollWheelEnabled(en);
    }

    void setKeyboardVisible(bool vis) {
        kbVisible_ = vis;
        pitchWheel_.setVisible(vis);
        modWheel_.setVisible(vis);
        miniKeyboard_.setVisible(vis);
        repaint();
    }

    void setDragHover(bool h) {
        dragHover_ = h;
        repaint();
    }

    void setBlinkPhase(bool hi) { lcd_.setBlinkPhase(hi); }
    void clearKeyboardNotes() { miniKeyboard_.clearAllNotes(); }
    void setExternalNoteHighlight(int note, bool on) { miniKeyboard_.setExternalNoteHighlight(note, on); }

    void populatePerformanceMenu() {
        suppressPerfCombo_ = true;
        perfSelector_.clear(juce::dontSendNotification);
        auto names = processor_.getAllPerformanceNames();
        for (int i = 0; i < names.size(); ++i)
            perfSelector_.addItem(names[i], i + 1);
        suppressPerfCombo_ = false;
    }

    void updateFromSnapshot(const OpenAMTX802Processor::UiSnapshot& snap, const juce::String& statusBanner) {
        snap_ = snap;
        lcd_.setSnapshot(snap_.lcd, snap_.romLoaded, statusBanner);
        algDisplay_.setVoiceInfo(snap_.voiceInspector, snap_.selectedTg, snap_.romLoaded);
        miniKeyboard_.syncActiveNotes(snap_.activeNotes);

        suppressPerfCombo_ = true;
        if (perfSelector_.getSelectedId() != static_cast<int>(snap_.currentPerf) + 1)
            perfSelector_.setSelectedId(static_cast<int>(snap_.currentPerf) + 1, juce::dontSendNotification);
        suppressPerfCombo_ = false;

        clearLatchBtn_.setVisible(processor_.hasAnyLatchedKey());

        for (int i = 0; i < 32; ++i) {
            if (!hwButtons_[static_cast<size_t>(i)]) continue;
            hwButtons_[static_cast<size_t>(i)]->setLatched(processor_.isKeyLatched(static_cast<PanelKey>(i)));
        }
        for (int m = 0; m < 8; ++m)
            hwButtons_[static_cast<size_t>(16 + m)]->setActiveGlow(snap_.romLoaded && snap_.currentMode == m);
        for (int t = 0; t < 8; ++t) {
            auto& btn = hwButtons_[static_cast<size_t>(24 + t)];
            bool toI  = ((snap_.mixLatch1 & (1u << t)) == 0);
            bool toII = ((snap_.mixLatch2 & (1u << t)) == 0);
            btn->setTgTelemetry(t, snap_.tgs[static_cast<size_t>(t)], toI, toII);
            btn->setActiveGlow(snap_.romLoaded && snap_.selectedTg == t);
        }
        repaint();
    }

    void resized() override {
        if (!hwButtons_[0]) return;

        masterGainKnob_.setBounds(956, 12, 64, 54);
        stereoWidthKnob_.setBounds(1028, 12, 64, 54);

        prevPerfBtn_.setBounds(44, 78, 26, 26);
        perfSelector_.setBounds(74, 78, 284, 26);
        nextPerfBtn_.setBounds(362, 78, 26, 26);

        loadRomBtn_.setBounds(400, 78, 114, 26);
        testChordBtn_.setBounds(520, 78, 68, 26);
        panicBtn_.setBounds(594, 78, 64, 26);
        diagBtn_.setBounds(664, 78, 76, 26);
        rebootBtn_.setBounds(746, 78, 68, 26);
        dacToggle_.setBounds(822, 78, 134, 26);
        clearLatchBtn_.setBounds(960, 78, 62, 26);
        fmEditBtn_.setBounds(1026, 78, 70, 26);

        lcd_.setBounds(50, 120, 684, 100);
        algDisplay_.setBounds(745, 120, 345, 100);

        int tgX = 44, tgY = 252, tgW = 81, tgH = 74, tgGap = 6;
        for (int t = 0; t < 8; ++t)
            hwButtons_[static_cast<size_t>(24 + t)]->setBounds(tgX + t * (tgW + tgGap), tgY, tgW, tgH);

        const PanelKey modeGrid[2][4] = {
            {PanelKey::PerfSelect, PanelKey::VoiceSelect, PanelKey::SystemSetup, PanelKey::Utility},
            {PanelKey::PerfEdit,   PanelKey::VoiceEdit1,  PanelKey::VoiceEdit2,  PanelKey::Store}
        };
        int mX = 44, mY = 352, mW = 167, mH = 53, mGapX = 7, mGapY = 8;
        for (int r = 0; r < 2; ++r)
            for (int c = 0; c < 4; ++c)
                hwButtons_[static_cast<size_t>(modeGrid[r][c])]->setBounds(mX + c * (mW + mGapX), mY + r * (mH + mGapY), mW, mH);

        const PanelKey padGrid[4][4] = {
            {PanelKey::Key7, PanelKey::Key8, PanelKey::Key9, PanelKey::Minus},
            {PanelKey::Key4, PanelKey::Key5, PanelKey::Key6, PanelKey::YesInc},
            {PanelKey::Key1, PanelKey::Key2, PanelKey::Key3, PanelKey::NoDec},
            {PanelKey::Key0, PanelKey::CursorLeft, PanelKey::CursorRight, PanelKey::Enter}
        };
        int kX = 751, kY = 252, kW = 81, kH = 49, kGapX = 5, kGapY = 6;
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c)
                hwButtons_[static_cast<size_t>(padGrid[r][c])]->setBounds(kX + c * (kW + kGapX), kY + r * (kH + kGapY), kW, kH);

        pitchWheel_.setBounds(52, 486, 24, 83);
        modWheel_.setBounds(84, 486, 24, 83);
        miniKeyboard_.setBounds(118, 486, 972, 94);
    }

    void paint(juce::Graphics& g) override {
        auto bounds = getLocalBounds().toFloat();

        g.fillAll(juce::Colour(0xFF07090B));

        drawRackEar(g, juce::Rectangle<float>(3.0f, 6.0f, 25.0f, bounds.getHeight() - 12.0f), true);
        drawRackEar(g, juce::Rectangle<float>(bounds.getRight() - 28.0f, 6.0f, 25.0f, bounds.getHeight() - 12.0f), false);

        auto face = juce::Rectangle<float>(28.0f, 6.0f, bounds.getWidth() - 56.0f, bounds.getHeight() - 12.0f);
        juce::ColourGradient faceGrad(juce::Colour(0xFF20262B), face.getCentreX(), face.getY(),
                                      juce::Colour(0xFF13171A), face.getCentreX(), face.getBottom(), false);
        faceGrad.addColour(0.22, juce::Colour(0xFF1B2126));
        g.setGradientFill(faceGrad);
        g.fillRoundedRectangle(face, 4.0f);

        g.saveState();
        juce::Path faceClip;
        faceClip.addRoundedRectangle(face, 4.0f);
        g.reduceClipRegion(faceClip);
        for (int y = static_cast<int>(face.getY()); y < static_cast<int>(face.getBottom()); y += 3) {
            float alpha = ((y * 37) % 11 == 0) ? 0.026f : 0.012f;
            g.setColour(((y & 1) == 0 ? juce::Colours::white : juce::Colours::black).withAlpha(alpha));
            g.drawHorizontalLine(y, face.getX(), face.getRight());
        }
        juce::ColourGradient topSheen(juce::Colours::white.withAlpha(0.055f), face.getCentreX(), face.getY(),
                                      juce::Colours::transparentWhite, face.getCentreX(), face.getY() + 62.0f, false);
        g.setGradientFill(topSheen);
        g.fillRect(face.withHeight(64.0f));
        g.restoreState();

        g.setColour(juce::Colour(0xFF3E4B53).withAlpha(0.75f));
        g.drawHorizontalLine(static_cast<int>(face.getY() + 0.5f), face.getX() + 4.0f, face.getRight() - 4.0f);
        g.setColour(juce::Colour(0xFF2B353C));
        g.drawRoundedRectangle(face, 4.0f, 1.1f);

        auto badge = juce::Rectangle<float>(44.0f, 19.0f, 26.0f, 26.0f);
        g.setColour(juce::Colour(0xFF10181C));
        g.fillRoundedRectangle(badge, 5.0f);
        g.setColour(juce::Colour(0xFF38D9AA).withAlpha(0.8f));
        g.drawRoundedRectangle(badge, 5.0f, 1.1f);
        juce::Path wave;
        wave.startNewSubPath(badge.getX() + 4.0f, badge.getCentreY());
        wave.cubicTo(badge.getX() + 8.5f, badge.getY() + 4.0f,
                     badge.getX() + 12.5f, badge.getBottom() - 4.0f,
                     badge.getCentreX(), badge.getCentreY());
        wave.cubicTo(badge.getCentreX() + 3.5f, badge.getY() + 5.0f,
                     badge.getRight() - 6.5f, badge.getBottom() - 5.0f,
                     badge.getRight() - 4.0f, badge.getCentreY());
        g.setColour(juce::Colour(0xFF56F2C4));
        g.strokePath(wave, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        g.setColour(juce::Colour(0xFFF4FAFB));
        g.setFont(juce::FontOptions(20.5f, juce::Font::bold));
        g.drawText("YAMAHA  TX802", 78, 14, 195, 24, juce::Justification::centredLeft);

        auto specPill = juce::Rectangle<float>(252.0f, 18.0f, 100.0f, 16.0f);
        g.setColour(juce::Colour(0xFF142422));
        g.fillRoundedRectangle(specPill, 3.0f);
        g.setColour(juce::Colour(0xFF36C89E).withAlpha(0.55f));
        g.drawRoundedRectangle(specPill, 3.0f, 0.8f);
        g.setColour(juce::Colour(0xFF62EFC4));
        g.setFont(juce::FontOptions(8.4f, juce::Font::bold));
        g.drawText("8-TG  |  16-VOICE", specPill, juce::Justification::centred, false);

        g.setColour(juce::Colour(0xFF8CA2AD));
        g.setFont(juce::FontOptions(8.6f, juce::Font::bold));
        g.drawText("FM TONE GENERATOR  |  HD63B03Y / YM3609 / YM2604 / PCM54HP",
                   78, 39, 312, 14, juce::Justification::centredLeft, false);

        auto telBay = juce::Rectangle<float>(394.0f, 16.0f, 276.0f, 44.0f);
        g.setColour(juce::Colour(0xFF0A0F12));
        g.fillRoundedRectangle(telBay, 5.0f);
        g.setColour(juce::Colour(0xFF25323A));
        g.drawRoundedRectangle(telBay, 5.0f, 0.9f);

        float ledX = telBay.getX() + 12.0f, ledY = telBay.getY() + 10.0f;
        if (snap_.midiActivity) {
            g.setColour(juce::Colour(0xFFFFB84D).withAlpha(0.36f));
            g.fillEllipse(ledX - 3.5f, ledY - 3.5f, 15.0f, 15.0f);
        }
        g.setColour(juce::Colour(0xFF15120D));
        g.fillEllipse(ledX - 0.8f, ledY - 0.8f, 9.6f, 9.6f);
        g.setColour(snap_.midiActivity ? juce::Colour(0xFFFFC560) : juce::Colour(0xFF2D271E));
        g.fillEllipse(ledX, ledY, 8.0f, 8.0f);
        if (snap_.midiActivity) {
            g.setColour(juce::Colours::white.withAlpha(0.8f));
            g.fillEllipse(ledX + 1.5f, ledY + 1.2f, 2.4f, 2.0f);
        }
        g.setColour(juce::Colour(0xFF8EA3AE));
        g.setFont(juce::FontOptions(8.6f, juce::Font::bold));
        g.drawText("MIDI", static_cast<int>(ledX + 12), static_cast<int>(ledY - 2), 34, 12, juce::Justification::centredLeft);

        juce::String romStr = snap_.romLoaded ? juce::String(snap_.romVersion) : "NO XB224 ROM LOADED";
        g.setColour(snap_.romLoaded ? juce::Colour(0xFF44E6B8) : juce::Colour(0xFFEB8E48));
        g.setFont(juce::FontOptions(9.6f, juce::Font::bold));
        g.drawText(romStr, static_cast<int>(telBay.getX() + 60), static_cast<int>(telBay.getY() + 7),
                   static_cast<int>(telBay.getWidth() - 68), 14, juce::Justification::centredRight);

        g.setColour(juce::Colour(0xFF7B909B));
        g.setFont(juce::FontOptions(8.0f, juce::Font::bold));
        g.drawText("POLY " + juce::String(snap_.totalActiveVoices).paddedLeft('0', 2) + "/16",
                   static_cast<int>(telBay.getX() + 10), static_cast<int>(telBay.getY() + 25),
                   62, 12, juce::Justification::centredLeft);

        float dotStartX = telBay.getX() + 74.0f;
        float dotY = telBay.getY() + 28.0f;
        for (int v = 0; v < 16; ++v) {
            bool vOn = (v < snap_.totalActiveVoices);
            float dx = dotStartX + static_cast<float>(v) * 11.8f;
            if (vOn) {
                g.setColour(juce::Colour(0xFF3EFFA4).withAlpha(0.32f));
                g.fillEllipse(dx - 1.5f, dotY - 1.5f, 8.6f, 8.6f);
            }
            g.setColour(vOn ? juce::Colour(0xFF4CFFB2) : juce::Colour(0xFF172420));
            g.fillRoundedRectangle(dx, dotY, 6.2f, 5.6f, 1.6f);
        }

        auto vuBay = juce::Rectangle<float>(682.0f, 16.0f, 260.0f, 44.0f);
        g.setColour(juce::Colour(0xFF080D0F));
        g.fillRoundedRectangle(vuBay, 5.0f);
        g.setColour(juce::Colour(0xFF243138));
        g.drawRoundedRectangle(vuBay, 5.0f, 0.9f);

        g.setColour(juce::Colour(0xFF64BFFF));
        g.setFont(juce::FontOptions(8.0f, juce::Font::bold));
        g.drawText("MIX I",  static_cast<int>(vuBay.getX() + 6), static_cast<int>(vuBay.getY() + 6),  34, 11, juce::Justification::centredRight);
        g.setColour(juce::Colour(0xFFF0AA46));
        g.drawText("MIX II", static_cast<int>(vuBay.getX() + 6), static_cast<int>(vuBay.getY() + 20), 34, 11, juce::Justification::centredRight);

        auto vuL = juce::Rectangle<float>(vuBay.getX() + 46.0f, vuBay.getY() + 8.0f,  vuBay.getWidth() - 56.0f, 7.5f);
        auto vuR = juce::Rectangle<float>(vuBay.getX() + 46.0f, vuBay.getY() + 21.5f, vuBay.getWidth() - 56.0f, 7.5f);
        drawLedVuRow(g, vuL, snap_.peakL);
        drawLedVuRow(g, vuR, snap_.peakR);

        g.setColour(juce::Colour(0xFF5D707A));
        g.setFont(juce::FontOptions(7.2f, juce::Font::bold));
        g.drawText("-24", static_cast<int>(vuL.getX()),          static_cast<int>(vuBay.getBottom() - 12), 24, 10, juce::Justification::centredLeft);
        g.drawText("-12", static_cast<int>(vuL.getX() + 64),     static_cast<int>(vuBay.getBottom() - 12), 24, 10, juce::Justification::centred);
        g.drawText("-6",  static_cast<int>(vuL.getX() + 132),    static_cast<int>(vuBay.getBottom() - 12), 20, 10, juce::Justification::centred);
        g.setColour(juce::Colour(0xFFD65E64));
        g.drawText("0dB", static_cast<int>(vuL.getRight() - 24), static_cast<int>(vuBay.getBottom() - 12), 24, 10, juce::Justification::centredRight);

        g.setColour(juce::Colour(0xFF2ED4A4).withAlpha(0.85f));
        g.fillRect(44.0f, 69.0f, 690.0f, 1.6f);
        g.setColour(juce::Colour(0xFFE89E44).withAlpha(0.85f));
        g.fillRect(740.0f, 69.0f, 356.0f, 1.6f);

        auto displayBay = juce::Rectangle<float>(44.0f, 114.0f, 1052.0f, 112.0f);
        g.setColour(juce::Colour(0xFF040608));
        g.fillRoundedRectangle(displayBay, 7.0f);
        g.setColour(juce::Colour(0xFF39464E));
        g.drawRoundedRectangle(displayBay.reduced(0.5f), 7.0f, 1.1f);
        g.setColour(juce::Colour(0xFF141D21));
        g.fillRoundedRectangle(displayBay.reduced(3.0f), 5.0f);

        g.setColour(juce::Colour(0xFF223036));
        g.drawVerticalLine(739, displayBay.getY() + 8.0f, displayBay.getBottom() - 8.0f);

        auto drawSectionHeader = [&](const juce::String& title, float x, float y, float w, juce::Colour accent) {
            g.setColour(accent.withAlpha(0.9f));
            g.fillRoundedRectangle(x, y + 3.0f, 3.0f, 8.0f, 1.2f);
            g.setColour(juce::Colour(0xFF9EB3BE));
            g.setFont(juce::FontOptions(9.4f, juce::Font::bold));
            g.drawText(title, static_cast<int>(x + 7), static_cast<int>(y), static_cast<int>(w - 10), 14, juce::Justification::centredLeft);
            float textW = juce::GlyphArrangement::getStringWidth(juce::Font(juce::FontOptions(9.4f, juce::Font::bold)), title);
            float ruleX = x + 14.0f + textW;
            if (ruleX < x + w - 8.0f) {
                g.setColour(juce::Colour(0xFF2E3A42));
                g.drawHorizontalLine(static_cast<int>(y + 7.0f), ruleX, x + w);
            }
        };

        drawSectionHeader("TONE GENERATORS 1 - 8   [LIVE MIX I/II CROSSBAR & DUAL VOICE TELEMETRY]", 44.0f, 234.0f, 690.0f, juce::Colour(0xFF38DFAF));
        drawSectionHeader("FUNCTION / MODE SELECT", 44.0f, 334.0f, 690.0f, juce::Colour(0xFFEC844B));
        drawSectionHeader("DATA ENTRY / KEYPAD  (Right-click to latch)", 746.0f, 234.0f, 350.0f, juce::Colour(0xFFF0A63E));

        auto padWell = juce::Rectangle<float>(746.0f, 249.0f, 350.0f, 221.0f);
        g.setColour(juce::Colour(0xFF101417).withAlpha(0.75f));
        g.fillRoundedRectangle(padWell, 6.0f);
        g.setColour(juce::Colour(0xFF263036));
        g.drawRoundedRectangle(padWell, 6.0f, 0.9f);

        if (kbVisible_) {
            auto deck = juce::Rectangle<float>(44.0f, 478.0f, 1052.0f, 110.0f);
            g.setColour(juce::Colour(0xFF0A0D10));
            g.fillRoundedRectangle(deck, 6.0f);
            g.setColour(juce::Colour(0xFF2C373E));
            g.drawRoundedRectangle(deck, 6.0f, 1.0f);

            g.setColour(juce::Colour(0xFF89A0AC));
            g.setFont(juce::FontOptions(8.2f, juce::Font::bold));
            g.drawText("PB",  52, 571, 24, 12, juce::Justification::centred);
            g.drawText("MOD", 84, 571, 24, 12, juce::Justification::centred);
        }

        if (dragHover_) {
            g.setColour(juce::Colour(0xFF3AE0B0).withAlpha(0.16f));
            g.fillRoundedRectangle(face, 4.0f);
            g.setColour(juce::Colour(0xFF4CF5C4));
            g.drawRoundedRectangle(face.reduced(2.0f), 4.0f, 2.5f);
        }
    }

private:
    void drawRackScrew(juce::Graphics& g, float cx, float cy, float r) const {
        g.setColour(juce::Colour(0xFF06080A));
        g.fillEllipse(cx - r - 2.0f, cy - r - 2.0f, (r + 2.0f) * 2.0f, (r + 2.0f) * 2.0f);
        g.setColour(juce::Colour(0xFF2E383E));
        g.drawEllipse(cx - r - 1.5f, cy - r - 1.5f, (r + 1.5f) * 2.0f, (r + 1.5f) * 2.0f, 0.8f);

        juce::ColourGradient head(juce::Colour(0xFF6B7780), cx - r * 0.7f, cy - r * 0.7f,
                                  juce::Colour(0xFF20262B), cx + r * 0.8f, cy + r * 0.8f, false);
        g.setGradientFill(head);
        g.fillEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f);
        g.setColour(juce::Colours::white.withAlpha(0.22f));
        g.drawEllipse(cx - r + 0.4f, cy - r + 0.4f, (r - 0.4f) * 2.0f, (r - 0.4f) * 2.0f, 0.7f);

        float s = r * 0.56f;
        g.setColour(juce::Colour(0xFF0E1215));
        g.drawLine(cx - s, cy - s * 0.25f, cx + s, cy + s * 0.25f, 1.7f);
        g.drawLine(cx + s * 0.25f, cy - s, cx - s * 0.25f, cy + s, 1.7f);
    }

    void drawRackEar(juce::Graphics& g, juce::Rectangle<float> ear, bool isLeft) const {
        juce::ColourGradient earGrad(juce::Colour(0xFF20262B), ear.getX(), ear.getY(),
                                     juce::Colour(0xFF101417), ear.getX(), ear.getBottom(), false);
        g.setGradientFill(earGrad);
        g.fillRoundedRectangle(ear, 3.0f);

        g.setColour(juce::Colours::white.withAlpha(0.06f));
        float sheenX = isLeft ? ear.getX() + 3.0f : ear.getRight() - 4.0f;
        g.drawVerticalLine(static_cast<int>(sheenX), ear.getY() + 4.0f, ear.getBottom() - 4.0f);

        float seamX = isLeft ? ear.getRight() - 0.5f : ear.getX() + 0.5f;
        g.setColour(juce::Colour(0xFF06080A));
        g.drawVerticalLine(static_cast<int>(seamX), ear.getY(), ear.getBottom());

        const float slotYs[2] = { ear.getY() + 44.0f, ear.getBottom() - 44.0f };
        for (float sy : slotYs) {
            auto slot = juce::Rectangle<float>(ear.getCentreX() - 9.0f, sy - 6.0f, 18.0f, 12.0f);
            g.setColour(juce::Colour(0xFF050709));
            g.fillRoundedRectangle(slot, 6.0f);
            g.setColour(juce::Colour(0xFF354048).withAlpha(0.6f));
            g.drawRoundedRectangle(slot, 6.0f, 0.8f);
            drawRackScrew(g, ear.getCentreX(), sy, 5.2f);
        }

        auto grip = juce::Rectangle<float>(ear.getCentreX() - 3.5f, ear.getCentreY() - 54.0f, 7.0f, 108.0f);
        g.setColour(juce::Colour(0xFF0C1013));
        g.fillRoundedRectangle(grip, 3.5f);
        g.setColour(juce::Colour(0xFF2C353C));
        g.drawRoundedRectangle(grip, 3.5f, 0.7f);
    }

    void drawLedVuRow(juce::Graphics& g, juce::Rectangle<float> area, float level) const {
        constexpr int numSegs = 16;
        float gap = 2.0f;
        float segW = (area.getWidth() - gap * (numSegs - 1)) / static_cast<float>(numSegs);
        float perceptual = std::clamp(std::pow(std::max(0.0f, level), 0.62f) * 1.05f, 0.0f, 1.0f);
        int litCount = static_cast<int>(std::round(perceptual * numSegs));

        for (int i = 0; i < numSegs; ++i) {
            float sx = area.getX() + static_cast<float>(i) * (segW + gap);
            juce::Rectangle<float> seg(sx, area.getY(), segW, area.getHeight());
            bool isLit = (i < litCount);

            juce::Colour onCol = (i >= 14) ? juce::Colour(0xFFFF5258)
                               : (i >= 11  ? juce::Colour(0xFFF5B648)
                                           : juce::Colour(0xFF38E4B0));
            juce::Colour offCol = (i >= 14) ? juce::Colour(0xFF281216)
                                : (i >= 11  ? juce::Colour(0xFF261E11)
                                            : juce::Colour(0xFF10221C));

            if (isLit) {
                g.setColour(onCol.withAlpha(0.28f));
                g.fillRoundedRectangle(seg.expanded(1.0f), 1.6f);
                g.setColour(onCol);
                g.fillRoundedRectangle(seg, 1.2f);
            } else {
                g.setColour(offCol);
                g.fillRoundedRectangle(seg, 1.2f);
            }
        }
    }

    OpenAMTX802Processor& processor_;
    OpenAMTX802Editor& owner_;

    LcdComponent lcd_;
    AlgorithmDisplay algDisplay_;
    MiniKeyboard miniKeyboard_;
    std::array<std::unique_ptr<HardwareKeyButton>, 32> hwButtons_;

    juce::TextButton prevPerfBtn_{"<"};
    juce::ComboBox perfSelector_;
    juce::TextButton nextPerfBtn_{">"};

    juce::TextButton loadRomBtn_{"LOAD ROM / SYX"};
    juce::TextButton testChordBtn_{"CHORD"};
    juce::TextButton panicBtn_{"PANIC"};
    juce::TextButton diagBtn_{"DIAG 8+9"};
    juce::TextButton rebootBtn_{"REBOOT"};
    juce::TextButton clearLatchBtn_{"UNLATCH"};
    juce::TextButton fmEditBtn_{"FM EDIT"};
    juce::ToggleButton dacToggle_{"PCM54HP 16-BIT"};

    PrecisionKnob masterGainKnob_{"VOLUME", "%", 1.0};
    PrecisionKnob stereoWidthKnob_{"WIDTH", "%", 1.0};
    HardwareWheel pitchWheel_{juce::Colour(0xFF3FE0B0), true};
    HardwareWheel modWheel_{juce::Colour(0xFFF0A642), false};

    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> gainAttach_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> widthAttach_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> dacAttach_;

    OpenAMTX802Processor::UiSnapshot snap_{};
    bool kbVisible_ = true;
    bool dragHover_ = false;
    bool suppressPerfCombo_ = false;
};

// ============================================================================
// Interactive 6-Op FM Voice, Operator & TG Trim Editor Overlay (Phase 3)
// ============================================================================
class OpenAMTX802Editor::FmEditorOverlay : public juce::Component {
public:
    FmEditorOverlay(OpenAMTX802Processor& proc, std::function<void()> onClose)
        : proc_(proc), onClose_(std::move(onClose))
    {
        setTitle("TX802 6-Operator FM Voice Editor");

        titleLbl_.setText("TX802 INTERACTIVE 6-OP FM VOICE & TG MIXER EDITOR", juce::dontSendNotification);
        titleLbl_.setFont(juce::FontOptions(14.0f, juce::Font::bold));
        titleLbl_.setColour(juce::Label::textColourId, juce::Colour(0xFF48F0C0));
        addAndMakeVisible(titleLbl_);

        closeBtn_.setButtonText("Close");
        closeBtn_.onClick = [this] { if (onClose_) onClose_(); };
        addAndMakeVisible(closeBtn_);

        for (int t = 1; t <= 8; ++t) {
            tgSel_.addItem("TG " + juce::String(t), t);
            copyTgDst_.addItem("-> TG " + juce::String(t), t);
        }
        tgSel_.setSelectedId(1, juce::dontSendNotification);
        tgSel_.onChange = [this] { activeTg_ = std::clamp(tgSel_.getSelectedId() - 1, 0, 7); syncFromBoard(); };
        addAndMakeVisible(tgSel_);

        copyTgDst_.setSelectedId(2, juce::dontSendNotification);
        addAndMakeVisible(copyTgDst_);

        copyTgBtn_.setButtonText("Copy TG");
        copyTgBtn_.onClick = [this] {
            proc_.copyTgVoice(activeTg_, std::clamp(copyTgDst_.getSelectedId() - 1, 0, 7));
            syncFromBoard();
        };
        addAndMakeVisible(copyTgBtn_);

        swapTgBtn_.setButtonText("Swap TG");
        swapTgBtn_.onClick = [this] {
            proc_.swapTgVoices(activeTg_, std::clamp(copyTgDst_.getSelectedId() - 1, 0, 7));
            syncFromBoard();
        };
        addAndMakeVisible(swapTgBtn_);

        algLbl_.setText("Algorithm:", juce::dontSendNotification);
        addAndMakeVisible(algLbl_);
        algSlider_.setSliderStyle(juce::Slider::LinearHorizontal);
        algSlider_.setTextBoxStyle(juce::Slider::TextBoxRight, false, 36, 20);
        algSlider_.setRange(1.0, 32.0, 1.0);
        algSlider_.onValueChange = [this] {
            if (suppress_) return;
            proc_.setTgVoiceParam(activeTg_, 0, TX802Board::VoiceField::Algorithm,
                                  static_cast<uint8_t>(static_cast<int>(algSlider_.getValue()) - 1));
        };
        addAndMakeVisible(algSlider_);

        fbLbl_.setText("Feedback:", juce::dontSendNotification);
        addAndMakeVisible(fbLbl_);
        fbSlider_.setSliderStyle(juce::Slider::LinearHorizontal);
        fbSlider_.setTextBoxStyle(juce::Slider::TextBoxRight, false, 36, 20);
        fbSlider_.setRange(0.0, 7.0, 1.0);
        fbSlider_.onValueChange = [this] {
            if (suppress_) return;
            proc_.setTgVoiceParam(activeTg_, 0, TX802Board::VoiceField::Feedback,
                                  static_cast<uint8_t>(fbSlider_.getValue()));
        };
        addAndMakeVisible(fbSlider_);

        for (int opNum = 1; opNum <= 6; ++opNum) {
            opSrcBox_.addItem("OP " + juce::String(opNum), opNum);
            opDstBox_.addItem("OP " + juce::String(opNum), opNum);
        }
        opSrcBox_.setSelectedId(1, juce::dontSendNotification);
        opDstBox_.setSelectedId(2, juce::dontSendNotification);
        addAndMakeVisible(opSrcBox_);
        addAndMakeVisible(opDstBox_);

        copyOpBtn_.setButtonText("Copy Op");
        copyOpBtn_.onClick = [this] {
            int s = 6 - opSrcBox_.getSelectedId();
            int d = 6 - opDstBox_.getSelectedId();
            proc_.copyOperator(activeTg_, s, d);
            syncFromBoard();
        };
        addAndMakeVisible(copyOpBtn_);

        swapOpBtn_.setButtonText("Swap Op");
        swapOpBtn_.onClick = [this] {
            int a = 6 - opSrcBox_.getSelectedId();
            int b = 6 - opDstBox_.getSelectedId();
            proc_.swapOperators(activeTg_, a, b);
            syncFromBoard();
        };
        addAndMakeVisible(swapOpBtn_);

        // OP1..OP6 rows (UI index 0=OP1 .. 5=OP6, romIdx = 5 - uiIdx)
        for (int i = 0; i < 6; ++i) {
            auto& r = opRows_[static_cast<size_t>(i)];
            const int romIdx = 5 - i;
            r.enable.setButtonText("OP" + juce::String(i + 1));
            r.enable.onClick = [this] {
                if (suppress_) return;
                uint8_t mask = 0;
                for (int k = 0; k < 6; ++k) {
                    if (opRows_[static_cast<size_t>(k)].enable.getToggleState())
                        mask |= static_cast<uint8_t>(1u << (5 - k));
                }
                proc_.setTgVoiceParam(activeTg_, 0, TX802Board::VoiceField::OpEnableMask, mask);
            };
            addAndMakeVisible(r.enable);

            auto setupS = [this, romIdx](juce::Slider& s, double lo, double hi, TX802Board::VoiceField field) {
                s.setSliderStyle(juce::Slider::LinearHorizontal);
                s.setTextBoxStyle(juce::Slider::TextBoxRight, false, 34, 18);
                s.setRange(lo, hi, 1.0);
                s.onValueChange = [this, romIdx, field, &s] {
                    if (suppress_) return;
                    proc_.setTgVoiceParam(activeTg_, romIdx, field, static_cast<uint8_t>(s.getValue()));
                };
                addAndMakeVisible(s);
            };
            setupS(r.ol, 0.0, 99.0, TX802Board::VoiceField::OpOl);
            setupS(r.fc, 0.0, 31.0, TX802Board::VoiceField::OpFc);
            setupS(r.ff, 0.0, 99.0, TX802Board::VoiceField::OpFf);
            setupS(r.r1, 0.0, 99.0, TX802Board::VoiceField::OpR1);
            setupS(r.r4, 0.0, 99.0, TX802Board::VoiceField::OpR4);
        }

        // TG 1..8 Volume Trim sliders (APVTS automatable + right-click CC/Lock!)
        for (int t = 0; t < 8; ++t) {
            auto& row = tgTrim_[static_cast<size_t>(t)];
            const juce::String id = "tg" + juce::String(t + 1) + "_vol";
            row.id = id;
            row.lbl.setText("TG" + juce::String(t + 1) + " Trim", juce::dontSendNotification);
            row.lbl.setFont(juce::FontOptions(10.5f, juce::Font::bold));
            addAndMakeVisible(row.lbl);

            row.slider.setSliderStyle(juce::Slider::LinearHorizontal);
            row.slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 40, 18);
            row.slider.setDoubleClickReturnValue(true, 1.0);
            row.slider.addMouseListener(this, false);
            addAndMakeVisible(row.slider);
            row.attach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
                proc_.apvts(), id, row.slider);
        }

        syncFromBoard();
    }

    void mouseDown(const juce::MouseEvent& e) override {
        if (!e.mods.isRightButtonDown() && !e.mods.isAltDown()) return;
        for (auto& r : tgTrim_) {
            if (e.eventComponent == &r.slider) {
                proc_.midiCc().showMenu(r.id, r.slider);
                return;
            }
        }
    }

    void syncFromBoard() {
        suppress_ = true;
        TX802Board::VoiceInspector vi;
        proc_.lockAndRunBoard([&](TX802Board& b) {
            vi = b.inspectTgVoice(activeTg_);
        });
        algSlider_.setValue(static_cast<double>(vi.algorithm + 1), juce::dontSendNotification);
        fbSlider_.setValue(static_cast<double>(vi.feedback), juce::dontSendNotification);
        for (int i = 0; i < 6; ++i) {
            const int romIdx = 5 - i;
            auto& r = opRows_[static_cast<size_t>(i)];
            r.enable.setToggleState(((vi.opEnableMask >> romIdx) & 1) != 0, juce::dontSendNotification);
            r.ol.setValue(vi.ops[static_cast<size_t>(romIdx)].ol, juce::dontSendNotification);
            r.fc.setValue(vi.ops[static_cast<size_t>(romIdx)].fc, juce::dontSendNotification);
            r.ff.setValue(vi.ops[static_cast<size_t>(romIdx)].ff, juce::dontSendNotification);
            r.r1.setValue(vi.ops[static_cast<size_t>(romIdx)].r1, juce::dontSendNotification);
            r.r4.setValue(vi.ops[static_cast<size_t>(romIdx)].r4, juce::dontSendNotification);
        }
        suppress_ = false;
    }

    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colour(0xF20D1216));
        g.setColour(juce::Colour(0xFF38DFAF));
        g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(4.0f), 6.0f, 1.4f);

        const int contentW = std::max(600, getWidth() - 96);
        const int colW = contentW / 5;
        g.setColour(juce::Colour(0xFF88A4B0));
        g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
        const int y = 84;
        g.drawText("OP", 18, y, 58, 16, juce::Justification::centredLeft);
        static constexpr const char* kHdrs[5] = {
            "OUTPUT LEVEL", "COARSE RATIO", "FINE", "ATTACK R1", "RELEASE R4"
        };
        for (int c = 0; c < 5; ++c)
            g.drawText(kHdrs[c], 84 + c * colW, y, colW - 8, 16, juce::Justification::centredLeft);
        g.drawText("TG 1-8 MULTI-OUT VOLUME TRIM (Right-click Lock/CC)", 18, 298, 460, 16, juce::Justification::centredLeft);
    }

    void resized() override {
        auto r = getLocalBounds().reduced(14);
        auto hdr = r.removeFromTop(28);
        closeBtn_.setBounds(hdr.removeFromRight(68));
        hdr.removeFromRight(8);
        swapTgBtn_.setBounds(hdr.removeFromRight(76));
        hdr.removeFromRight(4);
        copyTgBtn_.setBounds(hdr.removeFromRight(76));
        hdr.removeFromRight(4);
        copyTgDst_.setBounds(hdr.removeFromRight(92));
        hdr.removeFromRight(6);
        tgSel_.setBounds(hdr.removeFromRight(80));
        titleLbl_.setBounds(hdr);

        r.removeFromTop(8);
        auto algRow = r.removeFromTop(26);
        algLbl_.setBounds(algRow.removeFromLeft(74));
        algSlider_.setBounds(algRow.removeFromLeft(180));
        algRow.removeFromLeft(16);
        fbLbl_.setBounds(algRow.removeFromLeft(72));
        fbSlider_.setBounds(algRow.removeFromLeft(140));
        algRow.removeFromLeft(24);
        opSrcBox_.setBounds(algRow.removeFromLeft(76));
        algRow.removeFromLeft(4);
        opDstBox_.setBounds(algRow.removeFromLeft(76));
        algRow.removeFromLeft(6);
        copyOpBtn_.setBounds(algRow.removeFromLeft(76));
        algRow.removeFromLeft(4);
        swapOpBtn_.setBounds(algRow.removeFromLeft(76));

        const int contentW = std::max(600, getWidth() - 96);
        const int colW = contentW / 5;
        const int opTop = 104;
        for (int i = 0; i < 6; ++i) {
            auto& row = opRows_[static_cast<size_t>(i)];
            const int y = opTop + i * 30;
            row.enable.setBounds(16, y, 60, 24);
            row.ol.setBounds(82 + 0 * colW, y, colW - 8, 24);
            row.fc.setBounds(82 + 1 * colW, y, colW - 8, 24);
            row.ff.setBounds(82 + 2 * colW, y, colW - 8, 24);
            row.r1.setBounds(82 + 3 * colW, y, colW - 8, 24);
            row.r4.setBounds(82 + 4 * colW, y, colW - 8, 24);
        }

        const int trimTop = 320;
        const int halfW = std::max(300, (getWidth() - 48) / 2);
        for (int t = 0; t < 8; ++t) {
            const int col = t / 4;
            const int rw = t % 4;
            const int x = 16 + col * (halfW + 16);
            const int y = trimTop + rw * 30;
            tgTrim_[static_cast<size_t>(t)].lbl.setBounds(x, y, 64, 22);
            tgTrim_[static_cast<size_t>(t)].slider.setBounds(x + 68, y, halfW - 76, 22);
        }
    }

private:
    struct OpRow {
        juce::ToggleButton enable;
        juce::Slider ol, fc, ff, r1, r4;
    };
    struct TgTrimRow {
        juce::String id;
        juce::Label lbl;
        juce::Slider slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attach;
    };

    OpenAMTX802Processor& proc_;
    std::function<void()> onClose_;
    int activeTg_ = 0;
    bool suppress_ = false;

    juce::Label titleLbl_, algLbl_, fbLbl_;
    juce::TextButton closeBtn_, copyTgBtn_, swapTgBtn_, copyOpBtn_, swapOpBtn_;
    juce::ComboBox tgSel_, copyTgDst_, opSrcBox_, opDstBox_;
    juce::Slider algSlider_, fbSlider_;
    std::array<OpRow, 6> opRows_;
    std::array<TgTrimRow, 8> tgTrim_;
};

// ============================================================================
// OpenAMTX802Editor
// ============================================================================
OpenAMTX802Editor::OpenAMTX802Editor(OpenAMTX802Processor& p)
    : AudioProcessorEditor(&p), processor_(p)
{
    setLookAndFeel(&laf_);
    qwertyNotesDown_.fill(false);

    const auto& ext = processor_.extendedSettings();
    keyboardVisible_ = ext.keyboardVisible;
    hoverBarVisible_ = ext.hoverBarEnabled;
    setWantsKeyboardFocus(ext.qwertyCaptureEnabled);

    if (ext.tooltipsEnabled)
        tooltipWindow_ = std::make_unique<juce::TooltipWindow>(this, 450);

    suite::SuiteToolbar::Callbacks cb;
    cb.onOpenBrowser = [this] { setOverlayMode(activeOverlay_ == 1 ? 0 : 1); };
    cb.onPrevPatch = [this] {
        const int cur = static_cast<int>(snap_.currentPerf);
        processor_.selectPerformance((cur + 63) % 64);
        refreshFromProcessor();
    };
    cb.onNextPatch = [this] {
        const int cur = static_cast<int>(snap_.currentPerf);
        processor_.selectPerformance((cur + 1) % 64);
        refreshFromProcessor();
    };
    cb.onUndo = [this] { processor_.performUndo(); refreshFromProcessor(); };
    cb.onRedo = [this] { processor_.performRedo(); refreshFromProcessor(); };
    cb.onSelectAb = [this](int slot) { processor_.selectAbSlot(slot); refreshFromProcessor(); };
    cb.onCopyAb = [this] { processor_.copyActiveAbToOther(); };
    cb.onPanic = [this] {
        if (faceplate_) faceplate_->clearKeyboardNotes();
        processor_.midiPanic();
        refreshFromProcessor();
    };
    cb.onMasterVolumeChanged = [this](float db) {
        auto s = processor_.extendedSettings();
        s.rt.masterVolumeDb = db;
        processor_.applyExtendedSettings(s);
    };
    cb.onLimiterModeChanged = [this](int mode) {
        auto s = processor_.extendedSettings();
        s.rt.limiterMode = mode;
        processor_.applyExtendedSettings(s);
    };
    cb.onMasterLockToggled = [this](bool locked) {
        auto s = processor_.extendedSettings();
        s.rt.lockMasterSection = locked;
        processor_.applyExtendedSettings(s);
    };
    cb.onTogglePostFx = [this] {
        auto s = processor_.extendedSettings();
        s.rt.postFx.enabled = !s.rt.postFx.enabled;
        processor_.applyExtendedSettings(s);
        if (toolbar_) toolbar_->setPostFxActive(s.rt.postFx.enabled);
    };
    cb.onZoomSelected = [this](float sc) { applyScale(sc); };
    cb.onToggleKeyboard = [this] { setKeyboardVisible(!keyboardVisible_); };
    cb.onOpenSettings = [this] { setOverlayMode(activeOverlay_ == 2 ? 0 : 2); };
    cb.onRenderWav = [this] { return processor_.renderPreviewWav(); };

    toolbar_ = std::make_unique<suite::SuiteToolbar>(std::move(cb), false, true, true);
    addAndMakeVisible(*toolbar_);

    faceplate_ = std::make_unique<FaceplateComponent>(processor_, *this);
    faceplate_->setKeyboardVisible(keyboardVisible_);
    addAndMakeVisible(*faceplate_);

    addAndMakeVisible(hoverBar_);
    hoverBar_.setVisible(hoverBarVisible_);

    updateThemeAndSettings();

    const int baseH = logicalContentHeight();
    setResizable(true, true);
    updateAspectConstraints();
    const float initScale = std::clamp(ext.uiScale, 0.5f, 2.0f);
    setSize(static_cast<int>(std::round(static_cast<float>(kFaceplateW) * initScale)),
            static_cast<int>(std::round(static_cast<float>(baseH) * initScale)));

    refreshFromProcessor();
    startTimerHz(30);
}

OpenAMTX802Editor::~OpenAMTX802Editor() {
    stopTimer();
    setLookAndFeel(nullptr);
}

int OpenAMTX802Editor::logicalContentHeight() const {
    return suite::SuiteToolbar::kBarHeight
         + (keyboardVisible_ ? kFaceplateFullH : kFaceplateNoKbH)
         + (hoverBarVisible_ ? suite::HoverInfoBar::kBarHeight : 0);
}

void OpenAMTX802Editor::updateAspectConstraints() {
    const int lh = logicalContentHeight();
    if (auto* c = getConstrainer()) {
        c->setFixedAspectRatio(static_cast<double>(kFaceplateW) / static_cast<double>(lh));
        c->setSizeLimits(kFaceplateW / 2, lh / 2, kFaceplateW * 2, lh * 2);
    }
}

void OpenAMTX802Editor::setKeyboardVisible(bool visible) {
    if (keyboardVisible_ == visible) return;
    keyboardVisible_ = visible;
    if (faceplate_) faceplate_->setKeyboardVisible(visible);
    if (toolbar_) toolbar_->setKeyboardVisibleState(visible);

    auto s = processor_.extendedSettings();
    s.keyboardVisible = visible;
    processor_.applyExtendedSettings(s);

    const float curScale = static_cast<float>(getWidth()) / static_cast<float>(kFaceplateW);
    updateAspectConstraints();
    const int newH = static_cast<int>(std::round(static_cast<float>(logicalContentHeight()) * curScale));
    setSize(getWidth(), newH);
    resized();
}

void OpenAMTX802Editor::applyScale(float scale) {
    const int lh = logicalContentHeight();
    if (scale < 0.0f) {
        const auto disp = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        if (disp != nullptr) {
            const auto area = disp->userArea;
            const float fitW = static_cast<float>(area.getWidth() - 48) / static_cast<float>(kFaceplateW);
            const float fitH = static_cast<float>(area.getHeight() - 72) / static_cast<float>(lh);
            scale = std::clamp(std::min(fitW, fitH), 0.5f, 2.0f);
        } else {
            scale = 1.0f;
        }
    }
    scale = std::clamp(scale, 0.5f, 2.0f);
    const int w = static_cast<int>(std::round(static_cast<float>(kFaceplateW) * scale));
    const int h = static_cast<int>(std::round(static_cast<float>(lh) * scale));
    setSize(w, h);
    auto s = processor_.extendedSettings();
    s.uiScale = scale;
    processor_.applyExtendedSettings(s);
}

void OpenAMTX802Editor::updateThemeAndSettings() {
    const auto& s = processor_.extendedSettings();
    const auto th = suite::ToolbarTheme::forTheme(s.theme, juce::Colour(0xFF34D4A4));
    if (toolbar_) {
        toolbar_->setTheme(th);
        toolbar_->setMasterState(s.rt.masterVolumeDb, s.rt.limiterMode, s.rt.lockMasterSection);
        toolbar_->setPostFxActive(s.rt.postFx.enabled);
        toolbar_->setKeyboardVisibleState(keyboardVisible_);
    }
    hoverBar_.setTheme(th);
    hoverBarVisible_ = s.hoverBarEnabled;
    hoverBar_.setVisible(hoverBarVisible_);
    setWantsKeyboardFocus(s.qwertyCaptureEnabled);
    if (faceplate_) faceplate_->setScrollWheelEnabled(s.scrollWheelEnabled);
    if (s.tooltipsEnabled && !tooltipWindow_)
        tooltipWindow_ = std::make_unique<juce::TooltipWindow>(this, 450);
    else if (!s.tooltipsEnabled)
        tooltipWindow_.reset();
}

void OpenAMTX802Editor::updateHoverParam(const juce::String& paramId, const juce::String& desc) {
    auto* param = processor_.apvts().getParameter(paramId);
    if (!param) return;
    const juce::String valStr = param->getCurrentValueAsText();
    const int cc = processor_.midiCc().assignment(paramId);
    const bool locked = processor_.midiCc().isLocked(paramId);
    const bool learning = processor_.midiCc().isLearning(paramId);
    hoverBar_.setInfo(param->getName(32), valStr, cc, locked, learning, desc);
}

void OpenAMTX802Editor::setOverlayMode(int mode) {
    activeOverlay_ = mode;
    if (patchBrowser_) patchBrowser_->setVisible(false);
    if (settingsDialog_) settingsDialog_->setVisible(false);
    if (fmOverlay_) fmOverlay_->setVisible(false);

    if (mode == 1) {
        processor_.rebuildPatchBanks();
        suite::PatchBrowserComponent::Callbacks cb;
        cb.onLoadPatch = [this](const suite::PatchRecord& rec) {
            processor_.loadPatchRecord(rec);
            refreshFromProcessor();
        };
        cb.onAutoAudition = [this] { processor_.triggerTestChord(); };
        cb.onSavePatch = [this](const juce::String& name, const juce::String& cat) {
            processor_.saveCurrentUserPatch(name, cat);
            refreshFromProcessor();
        };
        cb.onSavePatchAs = cb.onSavePatch;
        cb.onRevertPatch = [this] { processor_.revertCurrentPatch(); refreshFromProcessor(); };
        cb.onInitPatch = [this] { processor_.initCurrentPatch(); refreshFromProcessor(); };
        cb.onMutatePatch = [this](float amt) { processor_.mutateCurrentPatch(amt); refreshFromProcessor(); };
        cb.onCopyPatch = [this] { processor_.copyPatchToClipboard(); };
        cb.onPastePatch = [this] { processor_.pastePatchFromClipboard(); refreshFromProcessor(); };
        cb.onImportFiles = [this] { openFileChooser(); };
        cb.onExportSyx = [this] {
            fileChooser_ = std::make_unique<juce::FileChooser>("Export TX802 Active Voice SysEx (.syx)",
                juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("TX802_Voice.syx"), "*.syx");
            fileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                [this](const juce::FileChooser& fc) {
                    const auto f = fc.getResult();
                    if (f != juce::File()) processor_.exportCurrentVoiceSysex(f);
                });
        };
        cb.onExportZip = [this] {
            fileChooser_ = std::make_unique<juce::FileChooser>("Export TX802 Patch Pack (.zip)",
                juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("TX802_Pack.zip"), "*.zip");
            fileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                [this](const juce::FileChooser& fc) {
                    const auto f = fc.getResult();
                    if (f != juce::File()) processor_.exportPatchPackZip(f);
                });
        };
        cb.onCreateUserBank = [this](const juce::String& n) { processor_.createUserPatchBank(n); if (patchBrowser_) patchBrowser_->reload(); };
        cb.onRenameUserBank = [this](const juce::String& id, const juce::String& n) { processor_.renameUserPatchBank(id, n); if (patchBrowser_) patchBrowser_->reload(); };
        cb.onDuplicateUserBank = [this](const juce::String& id) { processor_.duplicateUserPatchBank(id); if (patchBrowser_) patchBrowser_->reload(); };
        cb.onDeleteUserBank = [this](const juce::String& id) { processor_.deleteUserPatchBank(id); if (patchBrowser_) patchBrowser_->reload(); };
        cb.onLoadCartridge = [this](const juce::String&) { openFileChooser(); };
        cb.onClose = [this] { setOverlayMode(0); };

        patchBrowser_ = std::make_unique<suite::PatchBrowserComponent>(processor_.patchManager(), std::move(cb));
        patchBrowser_->setTheme(suite::ToolbarTheme::forTheme(processor_.extendedSettings().theme, juce::Colour(0xFF34D4A4)));
        addAndMakeVisible(*patchBrowser_);
    } else if (mode == 2) {
        auto hwInfo = processor_.buildHardwareRomInfo();
        hwInfo.onBrowseRom = [this] { openFileChooser(); };
        hwInfo.onBackupNvram = [this] {
            fileChooser_ = std::make_unique<juce::FileChooser>("Backup TX802 24KB SRAM (.bin)",
                juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("TX802_SRAM.bin"), "*.bin");
            fileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                [this](const juce::FileChooser& fc) {
                    const auto f = fc.getResult();
                    if (f != juce::File()) processor_.backupNvramToFile(f);
                });
        };
        hwInfo.onRestoreNvram = [this] {
            fileChooser_ = std::make_unique<juce::FileChooser>("Restore TX802 24KB SRAM (.bin)",
                juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.bin");
            fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                [this](const juce::FileChooser& fc) {
                    const auto f = fc.getResult();
                    if (f.existsAsFile()) { processor_.restoreNvramFromFile(f); refreshFromProcessor(); }
                });
        };

        suite::ExtendedSettingsDialog::Callbacks cb;
        cb.onSettingsChanged = [this](const suite::ExtendedSettings& next) {
            const bool kbChanged = (next.keyboardVisible != keyboardVisible_);
            const bool hbChanged = (next.hoverBarEnabled != hoverBarVisible_);
            processor_.applyExtendedSettings(next);
            updateThemeAndSettings();
            if (kbChanged) setKeyboardVisible(next.keyboardVisible);
            else if (hbChanged) {
                updateAspectConstraints();
                resized();
            }
        };
        cb.onSaveDefaults = [this] { processor_.saveDefaultSettings(); };
        cb.onSaveCcProfile = [this](const juce::File& f) {
            juce::ValueTree vt("CcProfile");
            processor_.midiCc().writeState(vt);
            if (auto x = vt.createXml()) x->writeTo(f);
        };
        cb.onLoadCcProfile = [this](const juce::File& f) {
            if (auto x = juce::parseXML(f))
                processor_.midiCc().restoreState(juce::ValueTree::fromXml(*x));
        };
        cb.onClose = [this] { setOverlayMode(0); };

        settingsDialog_ = std::make_unique<suite::ExtendedSettingsDialog>(
            processor_.extendedSettings(), &processor_.midiCc(), &processor_.mtsClient(),
            hwInfo, std::move(cb), "OpenAM-TX802");
        settingsDialog_->setTheme(suite::ToolbarTheme::forTheme(processor_.extendedSettings().theme, juce::Colour(0xFF34D4A4)));
        addAndMakeVisible(*settingsDialog_);
    } else if (mode == 3) {
        fmOverlay_ = std::make_unique<FmEditorOverlay>(processor_, [this] { setOverlayMode(0); });
        addAndMakeVisible(*fmOverlay_);
    }

    resized();
}

void OpenAMTX802Editor::populatePerformanceMenu() {
    if (faceplate_) faceplate_->populatePerformanceMenu();
}

void OpenAMTX802Editor::openFileChooser() {
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Load Yamaha TX802 XB224 ROM (.bin / .zip), SysEx (.syx), or Patch (.oamtx)",
        juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Downloads"),
        "*.bin;*.rom;*.zip;*.syx;*.oamtx");

    auto flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
    fileChooser_->launchAsync(flags, [this](const juce::FileChooser& fc) {
        auto f = fc.getResult();
        if (f.existsAsFile()) {
            juce::String msg;
            processor_.loadFileFromDisk(f, msg);
            statusBanner_ = msg;
            populatePerformanceMenu();
            refreshFromProcessor();
        }
    });
}

bool OpenAMTX802Editor::isInterestedInFileDrag(const juce::StringArray& files) {
    for (const auto& f : files) {
        auto lower = f.toLowerCase();
        if (lower.endsWith(".bin") || lower.endsWith(".rom") || lower.endsWith(".zip")
            || lower.endsWith(".syx") || lower.endsWith(".oamtx"))
            return true;
    }
    return false;
}

void OpenAMTX802Editor::fileDragEnter(const juce::StringArray&, int, int) {
    if (faceplate_) faceplate_->setDragHover(true);
}

void OpenAMTX802Editor::fileDragExit(const juce::StringArray&) {
    if (faceplate_) faceplate_->setDragHover(false);
}

void OpenAMTX802Editor::filesDropped(const juce::StringArray& files, int, int) {
    if (faceplate_) faceplate_->setDragHover(false);
    for (const auto& f : files) {
        juce::String msg;
        processor_.loadFileFromDisk(juce::File(f), msg);
        statusBanner_ = msg;
    }
    populatePerformanceMenu();
    refreshFromProcessor();
}

bool OpenAMTX802Editor::keyPressed(const juce::KeyPress& key) {
    if (key.getModifiers().isCommandDown() && (key.getKeyCode() == 'Z' || key.getKeyCode() == 'z')) {
        if (key.getModifiers().isShiftDown()) processor_.performRedo();
        else processor_.performUndo();
        refreshFromProcessor();
        return true;
    }
    if (key == juce::KeyPress::escapeKey) {
        if (activeOverlay_ != 0) { setOverlayMode(0); return true; }
        if (faceplate_) faceplate_->clearKeyboardNotes();
        processor_.midiPanic();
        return true;
    }
    const bool qwertyOn = (processor_.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
                       || processor_.extendedSettings().qwertyCaptureEnabled;
    if (!qwertyOn)
        return false;

    int c = key.getKeyCode();
    if (c >= '0' && c <= '9') {
        processor_.pressPanelKey(static_cast<PanelKey>(c - '0'));
        return true;
    }
    if (key == juce::KeyPress::returnKey) { processor_.pressPanelKey(PanelKey::Enter); return true; }
    if (key == juce::KeyPress::leftKey)   { processor_.pressPanelKey(PanelKey::CursorLeft); return true; }
    if (key == juce::KeyPress::rightKey)  { processor_.pressPanelKey(PanelKey::CursorRight); return true; }
    if (key == juce::KeyPress::upKey || c == '+' || c == '=') { processor_.pressPanelKey(PanelKey::YesInc); return true; }
    if (key == juce::KeyPress::downKey || c == '-') { processor_.pressPanelKey(PanelKey::NoDec); return true; }

    int note = qwertyKeyToMidiNote(c);
    if (note >= 0 && !qwertyNotesDown_[static_cast<size_t>(note)]) {
        qwertyNotesDown_[static_cast<size_t>(note)] = true;
        if (faceplate_) faceplate_->setExternalNoteHighlight(note, true);
        processor_.sendVirtualMidiNote(note, true, 108);
        return true;
    }
    return false;
}

bool OpenAMTX802Editor::keyStateChanged(bool) {
    const bool qwertyOn = (processor_.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
                       || processor_.extendedSettings().qwertyCaptureEnabled;
    if (!qwertyOn)
        return false;
    static constexpr int keys[] = {'Z','S','X','D','C','V','G','B','H','N','J','M',','};
    for (int kc : keys) {
        int note = qwertyKeyToMidiNote(kc);
        if (note >= 0 && qwertyNotesDown_[static_cast<size_t>(note)] && !juce::KeyPress::isKeyCurrentlyDown(kc)) {
            qwertyNotesDown_[static_cast<size_t>(note)] = false;
            if (faceplate_) faceplate_->setExternalNoteHighlight(note, false);
            processor_.sendVirtualMidiNote(note, false, 0);
        }
    }
    return false;
}

void OpenAMTX802Editor::timerCallback() {
    ++blinkTicks_;
    if (faceplate_) faceplate_->setBlinkPhase((blinkTicks_ / 12) % 2 == 0);
    refreshFromProcessor();
}

void OpenAMTX802Editor::refreshFromProcessor() {
    snap_ = processor_.getUiSnapshot();
    if (faceplate_) faceplate_->updateFromSnapshot(snap_, statusBanner_);
    if (toolbar_) {
        const auto& ext = processor_.extendedSettings();
        toolbar_->setPatchDisplay(processor_.currentPatchDisplayName(), processor_.isPatchDirty());
        toolbar_->setUndoState(processor_.undoManager().canUndo(), processor_.undoManager().canRedo());
        toolbar_->setAbState(processor_.abCompare().activeSlot());
        toolbar_->setMasterState(ext.rt.masterVolumeDb, ext.rt.limiterMode, ext.rt.lockMasterSection);
        toolbar_->setPostFxActive(ext.rt.postFx.enabled);
        toolbar_->updateTelemetry(snap_.peakL, snap_.peakR, snap_.grDb, snap_.clipped,
                                  snap_.totalActiveVoices, snap_.cpuPct);
    }
}

void OpenAMTX802Editor::paint(juce::Graphics& g) {
    g.fillAll(juce::Colour(0xFF07090B));
}

void OpenAMTX802Editor::resized() {
    auto b = getLocalBounds();
    const int topH = suite::SuiteToolbar::kBarHeight;
    const int botH = hoverBarVisible_ ? suite::HoverInfoBar::kBarHeight : 0;

    if (toolbar_) toolbar_->setBounds(b.removeFromTop(topH));
    if (hoverBarVisible_) hoverBar_.setBounds(b.removeFromBottom(botH));

    if (faceplate_) {
        const int fpH = keyboardVisible_ ? kFaceplateFullH : kFaceplateNoKbH;
        const float sx = static_cast<float>(b.getWidth()) / static_cast<float>(kFaceplateW);
        const float sy = static_cast<float>(b.getHeight()) / static_cast<float>(fpH);
        const float sc = std::min(sx, sy);
        faceplate_->setTransform(juce::AffineTransform());
        faceplate_->setBounds(0, 0, kFaceplateW, fpH);
        const float dx = static_cast<float>(b.getX()) + (static_cast<float>(b.getWidth()) - static_cast<float>(kFaceplateW) * sc) * 0.5f;
        const float dy = static_cast<float>(b.getY()) + (static_cast<float>(b.getHeight()) - static_cast<float>(fpH) * sc) * 0.5f;
        faceplate_->setTransform(juce::AffineTransform::scale(sc).translated(dx, dy));
    }

    const auto overlayBounds = b.reduced(16, 10);
    if (patchBrowser_ && patchBrowser_->isVisible()) patchBrowser_->setBounds(overlayBounds);
    if (settingsDialog_ && settingsDialog_->isVisible()) settingsDialog_->setBounds(overlayBounds);
    if (fmOverlay_ && fmOverlay_->isVisible()) fmOverlay_->setBounds(overlayBounds);

    if (getWidth() > 0 && getHeight() > 0) {
        const float sc = static_cast<float>(getWidth()) / static_cast<float>(kFaceplateW);
        const int pct = static_cast<int>(std::round(sc * 100.0f));
        if (toolbar_) toolbar_->setZoomPercent(pct);
    }
}

} // namespace tx802
