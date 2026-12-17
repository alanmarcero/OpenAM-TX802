#include "PluginEditor.h"
#include "StudioShelf.h"
#include "faceplate/BloomPass.h"
#include "faceplate/FaceplateFrame.h"
#include "faceplate/FactoryHits.h"
#include "faceplate/FaceplateView.h"
#include "faceplate/PanelGeometry.h"
#include <algorithm>
#include <cmath>

namespace tx802 {

namespace {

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

    g.setColour(juce::Colour(faceplate::kSilkRed).withAlpha(0.85f));
    g.fillRoundedRectangle(b.getX() + 2.0f, b.getY() + 4.0f, 2.5f, b.getHeight() - 8.0f, 1.2f);

    bool hot = box.isMouseOver() || isButtonDown;
    g.setColour(hot ? juce::Colour(faceplate::kSilkRed) : juce::Colour(0xFF2D3C44));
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
    g.setColour(hot ? juce::Colour(faceplate::kSilkWhite) : juce::Colour(faceplate::kSilkRed));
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
    g.setColour(on ? juce::Colour(faceplate::kSilkRed) : juce::Colour(0xFF23302B));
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
        g.setColour((t <= norm + 0.01f) ? juce::Colour(faceplate::kSilkRed).withAlpha(0.75f)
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
    g.setColour(juce::Colour(faceplate::kSilkRed).withAlpha(0.24f));
    g.strokePath(valArc, juce::PathStrokeType(5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(juce::Colour(faceplate::kSilkRed));
    g.strokePath(valArc, juce::PathStrokeType(2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    auto cap = circle.reduced(6.2f);
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillEllipse(cap.translated(0.0f, 1.8f));

    juce::ColourGradient skirtGrad(juce::Colour(0xFF8A8680), cap.getX(), cap.getY(),
                                   juce::Colour(0xFF2A2A28), cap.getX(), cap.getBottom(), false);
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
    g.setColour(juce::Colour(faceplate::kSilkRed));
    g.drawLine(x1, y1, x2, y2, 1.9f);

    g.setColour(juce::Colour(faceplate::kSilkWhite));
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
    g.setColour(juce::Colour(0xFF1C1C1C).withMultipliedBrightness(0.40f));
    g.fillRoundedRectangle(b, 3.0f);

    auto wheel = b.reduced(4.0f, 6.0f);
    g.setColour(juce::Colour(0xFF141414));
    g.fillRoundedRectangle(wheel, 2.0f);
    g.setColour(juce::Colours::white.withAlpha(0.06f));
    g.drawHorizontalLine(static_cast<int>(wheel.getY() + 1.0f), wheel.getX() + 1.0f, wheel.getRight() - 1.0f);

    const float norm = static_cast<float>((getValue() - getMinimum()) / std::max(1e-6, getMaximum() - getMinimum()));
    const float markerY = wheel.getBottom() - 4.0f - norm * (wheel.getHeight() - 8.0f);
    g.setColour(juce::Colour(faceplate::kSilkWhite).withAlpha(0.9f));
    g.drawHorizontalLine(static_cast<int>(markerY), wheel.getX() + 1.0f, wheel.getRight() - 1.0f);
    juce::ignoreUnused(bipolarCenter_, accentCol_);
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
        if (auto* p = getParentComponent()) p->repaint();
        return;
    }
    pressed_ = true;
    repaint();
    if (auto* p = getParentComponent()) p->repaint();
    if (onPressChanged) onPressChanged(key_, true);
}

void HardwareKeyButton::mouseUp(const juce::MouseEvent& e) {
    if (e.mods.isRightButtonDown()) return;
    if (pressed_) {
        pressed_ = false;
        repaint();
        if (auto* p = getParentComponent()) p->repaint();
        if (onPressChanged) onPressChanged(key_, false);
    }
}

void HardwareKeyButton::paint(juce::Graphics&) {}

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

        struct KeyDef { PanelKey k; const char* lbl; const char* sub; const char* tip; };
        const KeyDef defs[32] = {
            {PanelKey::Key0, "0", "", "Keypad 0 (Right-click to latch)"},
            {PanelKey::Key1, "1", "", "Keypad 1 / Op 1 (Hold ENTER + 1 in Voice Edit 1 to toggle Op 1)"},
            {PanelKey::Key2, "2", "", "Keypad 2 / Op 2"},
            {PanelKey::Key3, "3", "", "Keypad 3 / Op 3"},
            {PanelKey::Key4, "4", "", "Keypad 4 / Op 4"},
            {PanelKey::Key5, "5", "", "Keypad 5 / Op 5"},
            {PanelKey::Key6, "6", "", "Keypad 6 / Op 6"},
            {PanelKey::Key7, "7", "", "Keypad 7"},
            {PanelKey::Key8, "8", "", "Keypad 8 (Hold 8+9 on boot for Service Diagnostics)"},
            {PanelKey::Key9, "9", "", "Keypad 9 (Hold 8+9 on boot for Service Diagnostics)"},
            {PanelKey::CursorLeft,  "<", "CUR", "Cursor Left (Left Arrow key)"},
            {PanelKey::CursorRight, ">", "CUR", "Cursor Right (Right Arrow key)"},
            {PanelKey::Enter,  "ENTER", "OK", "ENTER (Right-click to latch for operator toggle / diagnostic actions)"},
            {PanelKey::NoDec,  "-1", "NO/OFF", "Decrement / NO / OFF (Down Arrow or '-')"},
            {PanelKey::YesInc, "+1", "YES/ON", "Increment / YES / ON (Up Arrow or '+')"},
            {PanelKey::Minus,  "-", "SIGN", "Negative Sign"},

            {PanelKey::PerfSelect,  "PERF",   "SELECT", "Performance Select mode (Play mode)"},
            {PanelKey::VoiceSelect, "VOICE",  "SELECT", "Voice Select mode (Assign voices per TG)"},
            {PanelKey::SystemSetup, "SYSTEM", "SETUP", "System Setup (MIDI, Master Tune, Memory Protect, Microtuning)"},
            {PanelKey::Utility,     "UTILITY","", "Utility (Init Performance/Voice, Copy Operator, Bulk Transmit)"},
            {PanelKey::PerfEdit,    "PERF",   "EDIT", "Performance Edit (1:RxCh 2:Out 3:Vol 4:Det 5:Lim 6:Shf 7:Microtune)"},
            {PanelKey::VoiceEdit1,  "VOICE",  "EDIT 1", "Voice Edit 1 (1:Osc 2:EG 3:KLS 4:Sns 5:Alg 6:LFO 7:PEG)"},
            {PanelKey::VoiceEdit2,  "VOICE",  "EDIT 2", "Voice Edit 2 (1:Poly/Mono 2:PB 3:Porta 4:MW 5:FC 6:BC 7:AT)"},
            {PanelKey::Store,       "STORE",  "MEM", "Store edited Performance or Voice into 24 KB battery-backed SRAM"},

            {PanelKey::TG1, "1", "TG 1", "Tone Generator 1 (Voices 1-2)"},
            {PanelKey::TG2, "2", "TG 2", "Tone Generator 2 (Voices 3-4)"},
            {PanelKey::TG3, "3", "TG 3", "Tone Generator 3 (Voices 5-6)"},
            {PanelKey::TG4, "4", "TG 4", "Tone Generator 4 (Voices 7-8)"},
            {PanelKey::TG5, "5", "TG 5", "Tone Generator 5 (Voices 9-10)"},
            {PanelKey::TG6, "6", "TG 6", "Tone Generator 6 (Voices 11-12)"},
            {PanelKey::TG7, "7", "TG 7", "Tone Generator 7 (Voices 13-14)"},
            {PanelKey::TG8, "8", "TG 8", "Tone Generator 8 (Voices 15-16)"},
        };

        for (const auto& d : defs) {
            size_t idx = static_cast<size_t>(d.k);
            auto btn = std::make_unique<HardwareKeyButton>(d.k, d.lbl, d.sub, juce::Colour(0xFF141414), juce::Colour(0xFF141414));
            btn->setTooltip(d.tip);
            btn->onPressChanged = [this](PanelKey k, bool down) { processor_.setPanelKey(k, down); };
            btn->onToggleLatch = [this](PanelKey k) { processor_.toggleLatchKey(k); owner_.refreshFromProcessor(); };
            addAndMakeVisible(*btn);
            hwButtons_[idx] = std::move(btn);
        }

        bloomHost_.setInterceptsMouseClicks(false, false);
        bloomHost_.setBounds(0, 0, 1, 1);
        addChildComponent(bloomHost_);

        powerCap_.onClick = [this] { processor_.reboot(false); owner_.refreshFromProcessor(); };
        cartSlot_.onClick = [this] { owner_.openFileChooser(); };
        addAndMakeVisible(powerCap_);
        addAndMakeVisible(cartSlot_);
        addAndMakeVisible(phones_);
    }

    const juce::Component& powerCap() const { return powerCap_; }
    const juce::Component& cartridgeSlot() const { return cartSlot_; }

    juce::Rectangle<int> keyBounds(PanelKey key) const {
        const auto idx = static_cast<size_t>(key);
        if (idx >= hwButtons_.size() || !hwButtons_[idx]) return {};
        return hwButtons_[idx]->getBounds();
    }

    void setKeyboardVisible(bool) {}

    void setDragHover(bool h) {
        dragHover_ = h;
        view_.dragHover = h;
        repaint();
    }

    void setBlinkPhase(bool hi) {
        blinkHigh_ = hi;
        lcd_.setBlinkPhase(hi);
        view_.blinkHigh = hi;
    }

    void updateFromSnapshot(const OpenAMTX802Processor::UiSnapshot& snap, const juce::String& statusBanner) {
        snap_ = snap;
        lcd_.setSnapshot(snap_.lcd, snap_.romLoaded, statusBanner);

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

        view_.romLoaded = snap_.romLoaded;
        view_.displayOn = snap_.lcd.displayOn;
        view_.blinkHigh = blinkHigh_;
        view_.dragHover = dragHover_;
        view_.cartInserted = snap_.cartridgeLoaded;
        view_.lcd = snap_.lcd;
        for (int i = 0; i < 8; ++i)
            view_.tgLedOn[static_cast<size_t>(i)] = snap_.tgs[static_cast<size_t>(i)].led
                || snap_.tgs[static_cast<size_t>(i)].activeVoices > 0;
        for (int i = 0; i < 32; ++i) {
            const auto& btn = hwButtons_[static_cast<size_t>(i)];
            view_.keyDown[static_cast<size_t>(i)] = btn && btn->isDown();
            view_.keyHover[static_cast<size_t>(i)] = btn && btn->isHovered();
        }
        view_.unpoweredLcdLine0 = "NO TX802 XB224 ROM LOADED";
        view_.unpoweredLcdLine1 = statusBanner.isNotEmpty()
            ? statusBanner
            : "Click LOAD ROM / SYX or drop Yamaha TX802 v1.5 .bin / .zip here";
        repaint();
    }

    void resized() override {
        if (!hwButtons_[0]) return;
        lcd_.setBounds(faceplate::silkPx(faceplate::SilkId::LcdGlass));
        powerCap_.setBounds(faceplate::silkPx(faceplate::SilkId::PowerCap));
        cartSlot_.setBounds(faceplate::silkPx(faceplate::SilkId::CartridgeWell));
        phones_.setBounds(faceplate::silkPx(faceplate::SilkId::PhonesBushing));
        for (int i = 0; i < 32; ++i)
            hwButtons_[static_cast<size_t>(i)]->setBounds(faceplate::panelKeyPx(static_cast<PanelKey>(i)));
    }

    void paint(juce::Graphics& g) override {
        if (getWidth() < 1 || getHeight() < 1) return;
        for (int i = 0; i < 32; ++i) {
            const auto& btn = hwButtons_[static_cast<size_t>(i)];
            if (!btn) continue;
            view_.keyDown[static_cast<size_t>(i)] = btn->isDown();
            view_.keyHover[static_cast<size_t>(i)] = btn->isHovered();
        }
        faceplate::BloomPass* bloom = nullptr;
        if (getPeer() != nullptr) {
            bloomHost_.setVisible(true);
            if (!bloomAttached_)
                bloomAttached_ = bloom_.attachFbo(bloomHost_);
            if (bloomAttached_)
                bloom = &bloom_;
        }
        juce::Image frame(juce::Image::ARGB, getWidth(), getHeight(), true);
        faceplate::FaceplateFrame::composite(frame, view_, chassis_, bloom);
        g.drawImageAt(frame, 0, 0);
    }

    OpenAMTX802Processor& processor_;
    OpenAMTX802Editor& owner_;

    LcdComponent lcd_;
    std::array<std::unique_ptr<HardwareKeyButton>, 32> hwButtons_;

    faceplate::PowerCap powerCap_;
    faceplate::CartridgeSlot cartSlot_;
    faceplate::PhonesJack phones_;
    faceplate::ChassisBake chassis_;
    faceplate::BloomPass bloom_;
    juce::Component bloomHost_;
    bool bloomAttached_ = false;
    faceplate::FaceplateView view_{};
    OpenAMTX802Processor::UiSnapshot snap_{};
    bool dragHover_ = false;
    bool blinkHigh_ = false;
};

class OpenAMTX802Editor::RackAndShelf : public juce::Component {
public:
    RackAndShelf(OpenAMTX802Processor& proc, OpenAMTX802Editor& owner)
        : plate_(proc, owner), shelf_(proc, owner)
    {
        addAndMakeVisible(plate_);
        addAndMakeVisible(shelf_);
    }

    void resized() override {
        plate_.setBounds(0, 0, faceplate::kRackPxW, faceplate::kRackPxH);
        shelf_.setBounds(0, faceplate::kRackPxH, getWidth(), std::max(0, getHeight() - faceplate::kRackPxH));
    }

    void setKeyboardVisible(bool vis) {
        plate_.setKeyboardVisible(vis);
        shelf_.setKeyboardVisible(vis);
    }
    void setDragHover(bool h) { plate_.setDragHover(h); }
    void setBlinkPhase(bool hi) { plate_.setBlinkPhase(hi); }
    void clearKeyboardNotes() { shelf_.clearKeyboardNotes(); }
    void setExternalNoteHighlight(int note, bool on) { shelf_.setExternalNoteHighlight(note, on); }
    void populatePerformanceMenu() { shelf_.populatePerformanceMenu(); }
    void setScrollWheelEnabled(bool en) { shelf_.setScrollWheelEnabled(en); }
    void updateFromSnapshot(const OpenAMTX802Processor::UiSnapshot& snap, const juce::String& status) {
        plate_.updateFromSnapshot(snap, status);
        shelf_.updateFromSnapshot(snap);
    }

    juce::Rectangle<int> keyBounds(PanelKey key) const { return plate_.keyBounds(key); }
    bool auditionKeyboardOnShelf() const {
        auto& kb = shelf_.miniKeyboard();
        return kb.isVisible() && kb.getHeight() > 0 && kb.getParentComponent() == &shelf_;
    }
    bool wheelsVisible() const {
        auto& pitch = shelf_.pitchWheel();
        auto& mod = shelf_.modWheel();
        return pitch.isVisible() && mod.isVisible() && pitch.getWidth() >= 16 && mod.getWidth() >= 16;
    }
    bool toolRowVisible() const {
        auto& btn = shelf_.loadRomButton();
        return btn.isVisible() && btn.getHeight() > 0 && btn.getParentComponent() == &shelf_;
    }
    bool powerOnFace() const {
        return plate_.powerCap().getParentComponent() == &plate_
            && plate_.powerCap().getBounds() == faceplate::silkPx(faceplate::SilkId::PowerCap);
    }
    bool cartridgeOnFace() const {
        return plate_.cartridgeSlot().getParentComponent() == &plate_
            && plate_.cartridgeSlot().getBounds() == faceplate::silkPx(faceplate::SilkId::CartridgeWell);
    }

private:
    FaceplateComponent plate_;
    StudioShelf shelf_;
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
        titleLbl_.setColour(juce::Label::textColourId, juce::Colour(faceplate::kSilkWhite));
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
        if (rack_) rack_->clearKeyboardNotes();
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

    rack_ = std::make_unique<RackAndShelf>(processor_, *this);
    rack_->setKeyboardVisible(keyboardVisible_);
    addAndMakeVisible(*rack_);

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
    if (rack_) rack_->setKeyboardVisible(visible);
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
    const auto th = suite::ToolbarTheme::forTheme(s.theme, juce::Colour(faceplate::kSilkRed));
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
    if (rack_) rack_->setScrollWheelEnabled(s.scrollWheelEnabled);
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
        patchBrowser_->setTheme(suite::ToolbarTheme::forTheme(processor_.extendedSettings().theme, juce::Colour(faceplate::kSilkRed)));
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
        settingsDialog_->setTheme(suite::ToolbarTheme::forTheme(processor_.extendedSettings().theme, juce::Colour(faceplate::kSilkRed)));
        addAndMakeVisible(*settingsDialog_);
    } else if (mode == 3) {
        fmOverlay_ = std::make_unique<FmEditorOverlay>(processor_, [this] { setOverlayMode(0); });
        addAndMakeVisible(*fmOverlay_);
    }

    resized();
}

void OpenAMTX802Editor::populatePerformanceMenu() {
    if (rack_) rack_->populatePerformanceMenu();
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
    if (rack_) rack_->setDragHover(true);
}

void OpenAMTX802Editor::fileDragExit(const juce::StringArray&) {
    if (rack_) rack_->setDragHover(false);
}

void OpenAMTX802Editor::filesDropped(const juce::StringArray& files, int, int) {
    if (rack_) rack_->setDragHover(false);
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
        if (rack_) rack_->clearKeyboardNotes();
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
        if (rack_) rack_->setExternalNoteHighlight(note, true);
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
            if (rack_) rack_->setExternalNoteHighlight(note, false);
            processor_.sendVirtualMidiNote(note, false, 0);
        }
    }
    return false;
}

void OpenAMTX802Editor::timerCallback() {
    ++blinkTicks_;
    if (rack_) rack_->setBlinkPhase((blinkTicks_ / 12) % 2 == 0);
    refreshFromProcessor();
}

void OpenAMTX802Editor::refreshFromProcessor() {
    snap_ = processor_.getUiSnapshot();
    if (rack_) rack_->updateFromSnapshot(snap_, statusBanner_);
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

juce::Rectangle<int> OpenAMTX802Editor::panelKeyBoundsForTest(PanelKey key) const {
    return rack_ ? rack_->keyBounds(key) : juce::Rectangle<int>{};
}

bool OpenAMTX802Editor::auditionKeyboardIsOnShelfForTest() const {
    return rack_ && rack_->auditionKeyboardOnShelf();
}

bool OpenAMTX802Editor::wheelsVisibleForTest() const {
    return rack_ && rack_->wheelsVisible();
}

bool OpenAMTX802Editor::toolRowVisibleForTest() const {
    return rack_ && rack_->toolRowVisible();
}

bool OpenAMTX802Editor::powerCapIsOnFaceForTest() const {
    return rack_ && rack_->powerOnFace();
}

bool OpenAMTX802Editor::cartridgeSlotIsOnFaceForTest() const {
    return rack_ && rack_->cartridgeOnFace();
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

    if (rack_) {
        const int fpH = keyboardVisible_ ? kFaceplateFullH : kFaceplateNoKbH;
        const float sx = static_cast<float>(b.getWidth()) / static_cast<float>(kFaceplateW);
        const float sy = static_cast<float>(b.getHeight()) / static_cast<float>(fpH);
        const float sc = std::min(sx, sy);
        rack_->setTransform(juce::AffineTransform());
        rack_->setBounds(0, 0, kFaceplateW, fpH);
        const float dx = static_cast<float>(b.getX()) + (static_cast<float>(b.getWidth()) - static_cast<float>(kFaceplateW) * sc) * 0.5f;
        const float dy = static_cast<float>(b.getY()) + (static_cast<float>(b.getHeight()) - static_cast<float>(fpH) * sc) * 0.5f;
        rack_->setTransform(juce::AffineTransform::scale(sc).translated(dx, dy));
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
