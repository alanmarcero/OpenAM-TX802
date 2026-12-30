#pragma once

#include "PluginProcessor.h"
#include "LcdComponent.h"
#include "AlgorithmDisplay.h"
#include "MiniKeyboard.h"
#include "../suite/ExtendedSettingsDialog.h"
#include "../suite/PatchBrowserComponent.h"
#include "../suite/SuiteToolbar.h"
#include <juce_gui_extra/juce_gui_extra.h>
#include <array>
#include <functional>
#include <memory>
#include <utility>

namespace tx802 {

// Custom TX802 industrial rackmount LookAndFeel (eliminates stock JUCE widget chrome)
class TX802LookAndFeel : public juce::LookAndFeel_V4 {
public:
    TX802LookAndFeel();

    void drawButtonBackground(juce::Graphics& g, juce::Button& button,
                              const juce::Colour& backgroundColour,
                              bool shouldDrawButtonAsHighlighted,
                              bool shouldDrawButtonAsDown) override;
    void drawButtonText(juce::Graphics& g, juce::TextButton& button,
                        bool shouldDrawButtonAsHighlighted,
                        bool shouldDrawButtonAsDown) override;

    void drawComboBox(juce::Graphics& g, int width, int height, bool isButtonDown,
                      int buttonX, int buttonY, int buttonW, int buttonH,
                      juce::ComboBox& box) override;
    void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override;

    void drawToggleButton(juce::Graphics& g, juce::ToggleButton& button,
                          bool shouldDrawButtonAsHighlighted,
                          bool shouldDrawButtonAsDown) override;

    void drawPopupMenuBackground(juce::Graphics& g, int width, int height) override;
    void drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area,
                           bool isSeparator, bool isActive, bool isHighlighted,
                           bool isTicked, bool hasSubMenu,
                           const juce::String& text, const juce::String& shortcutKeyText,
                           const juce::Drawable* icon, const juce::Colour* textColour) override;
};

// Hardware tactile switch button supporting left-click momentary press AND right-click latch/hold,
// plus optional rich TG multitimbral status overlay (voice badge, Mix I/II bus, MIDI ch, dual voice LEDs, meter).
class HardwareKeyButton : public juce::Component, public juce::SettableTooltipClient {
public:
    HardwareKeyButton(PanelKey key, const juce::String& label, const juce::String& subLabel,
                      juce::Colour baseCol, juce::Colour accentCol);
    ~HardwareKeyButton() override;

    std::function<void(PanelKey, bool)> onPressChanged;
    std::function<void(PanelKey)> onToggleLatch;

    void setLatched(bool l);
    void setActiveGlow(bool g);
    void setTgTelemetry(int tgIndex, const OpenAMTX802Processor::TgInfo& info, bool toMixI, bool toMixII);

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseEnter(const juce::MouseEvent&) override {
        if (hovered_) return;
        hovered_ = true;
        if (auto* p = getParentComponent()) p->repaint();
    }
    void mouseExit(const juce::MouseEvent&) override {
        if (!hovered_) return;
        hovered_ = false;
        if (auto* p = getParentComponent()) p->repaint();
    }
    bool isDown() const { return pressed_ || latched_; }
    bool isHovered() const { return hovered_; }

private:
    PanelKey key_;
    juce::String label_;
    juce::String subLabel_;
    juce::Colour baseCol_;
    juce::Colour accentCol_;
    bool pressed_ = false;
    bool latched_ = false;
    bool hovered_ = false;
    bool activeGlow_ = false;

    bool isTgStrip_ = false;
    int tgIndex_ = 0;
    OpenAMTX802Processor::TgInfo tgInfo_{};
    bool toMixI_ = false;
    bool toMixII_ = false;
};

// Machined brushed-aluminum rotary knob with calibrated radial ticks, emerald arc,
// double-click reset, Shift fine drag, scroll toggle, hover readout, and right-click CC/Lock menu.
class PrecisionKnob : public juce::Slider {
public:
    PrecisionKnob(const juce::String& title, const juce::String& suffix, double defaultVal = 1.0);

    std::function<void()> onRightClick;
    std::function<void()> onDoubleClickReset;
    std::function<void(bool)> onHoverChanged;
    std::function<double()> displayValueGetter;

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseEnter(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;

private:
    juce::String title_;
    juce::String suffix_;
};

// Skips the widget's own handling of a right-click or Alt-click.
// A mouse listener opens the parameter menu for that click.
template <typename Widget>
class MenuClickGuard final : public Widget {
public:
    using Widget::Widget;
    std::function<void()> onDoubleClickReset;

    void mouseDown(const juce::MouseEvent& e) override {
        menuClick_ = e.mods.isPopupMenu() || e.mods.isAltDown() || e.mods.isMiddleButtonDown();
        if (!menuClick_) Widget::mouseDown(e);
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (!menuClick_) Widget::mouseDrag(e);
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if (e.mods.isRightButtonDown() && !e.mods.isLeftButtonDown()) {
            menuClick_ = false;
            return;
        }
        if (!std::exchange(menuClick_, false)) Widget::mouseUp(e);
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu() || e.mods.isAltDown() || e.mods.isMiddleButtonDown()) return;
        if (onDoubleClickReset) onDoubleClickReset();
        Widget::mouseDoubleClick(e);
    }

private:
    bool menuClick_ = false;
};

// Knurled cylindrical hardware Pitch Bend / Modulation wheel in recessed well
class HardwareWheel : public juce::Slider {
public:
    HardwareWheel(juce::Colour accentCol, bool bipolarCenter);
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;

private:
    juce::Colour accentCol_;
    bool bipolarCenter_ = false;
    bool ignoredClick_ = false;
};

class StudioShelf;

class OpenAMTX802Editor : public juce::AudioProcessorEditor,
                           public juce::FileDragAndDropTarget,
                           private juce::Timer {
public:
    explicit OpenAMTX802Editor(OpenAMTX802Processor& p);
    ~OpenAMTX802Editor() override;

    static constexpr int kFaceplateW = 1440;
    static constexpr int kFaceplateFullH = 415;
    static constexpr int kFaceplateNoKbH = 303;

    void paint(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;
    bool keyStateChanged(bool isKeyDown) override;
    void focusLost(FocusChangeType cause) override;

    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray&, int, int) override;
    void fileDragExit(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray& files, int, int) override;

    void refreshFromProcessor();
    void setOverlayMode(int mode); // 0=None, 1=PatchBrowser, 2=Settings, 3=FmEditor
    void setKeyboardVisible(bool visible);
    bool isKeyboardVisible() const { return keyboardVisible_; }
    void applyScale(float scale);

    juce::Rectangle<int> panelKeyBoundsForTest(PanelKey key) const;
    bool auditionKeyboardIsOnShelfForTest() const;
    bool wheelsVisibleForTest() const;
    bool toolRowVisibleForTest() const;
    bool powerCapIsOnFaceForTest() const;
    bool cartridgeSlotIsOnFaceForTest() const;

private:
    class FaceplateComponent;
    class RackAndShelf;
    class FmEditorOverlay;
    friend class StudioShelf;

    void timerCallback() override;
    void openFileChooser();
    void populatePerformanceMenu();
    void updateThemeAndSettings();
    void updateHoverParam(const juce::String& paramId, const juce::String& desc);
    int logicalContentHeight() const;
    void updateAspectConstraints();
    void releaseQwertyNotes();

    OpenAMTX802Processor& processor_;
    TX802LookAndFeel laf_;
    std::unique_ptr<juce::TooltipWindow> tooltipWindow_;
    std::unique_ptr<suite::SuiteToolbar> toolbar_;
    suite::HoverInfoBar hoverBar_;
    std::unique_ptr<RackAndShelf> rack_;

    std::unique_ptr<suite::PatchBrowserComponent> patchBrowser_;
    std::unique_ptr<suite::ExtendedSettingsDialog> settingsDialog_;
    std::unique_ptr<FmEditorOverlay> fmOverlay_;

    std::unique_ptr<juce::FileChooser> fileChooser_;
    OpenAMTX802Processor::UiSnapshot snap_{};
    juce::String statusBanner_;
    int blinkTicks_ = 0;
    bool keyboardVisible_ = true;
    bool hoverBarVisible_ = true;
    bool wasLearning_ = false;
    int activeOverlay_ = 0;
    std::array<bool, 128> qwertyNotesDown_{};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OpenAMTX802Editor)
};

} // namespace tx802
