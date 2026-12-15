#pragma once

#include "PluginProcessor.h"
#include "LcdComponent.h"
#include "AlgorithmDisplay.h"
#include "MiniKeyboard.h"
#include <juce_gui_extra/juce_gui_extra.h>
#include <array>
#include <memory>

namespace tx802 {

// Custom Yamaha TX802 industrial rackmount LookAndFeel (eliminates stock JUCE widget chrome)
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

    std::function<void(PanelKey, bool)> onPressChanged;
    std::function<void(PanelKey)> onToggleLatch;

    void setLatched(bool l);
    void setActiveGlow(bool g);
    void setTgTelemetry(int tgIndex, const OpenAMTX802Processor::TgInfo& info, bool toMixI, bool toMixII);

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseEnter(const juce::MouseEvent&) override { hovered_ = true; repaint(); }
    void mouseExit(const juce::MouseEvent&) override { hovered_ = false; repaint(); }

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

    // Optional rich TG strip display
    bool isTgStrip_ = false;
    int tgIndex_ = 0;
    OpenAMTX802Processor::TgInfo tgInfo_{};
    bool toMixI_ = false;
    bool toMixII_ = false;
};

// Machined brushed-aluminum rotary knob with calibrated radial ticks & emerald arc
class PrecisionKnob : public juce::Slider {
public:
    PrecisionKnob(const juce::String& title, const juce::String& suffix);
    void paint(juce::Graphics& g) override;

private:
    juce::String title_;
    juce::String suffix_;
};

// Knurled cylindrical hardware Pitch Bend / Modulation wheel in recessed well
class HardwareWheel : public juce::Slider {
public:
    HardwareWheel(juce::Colour accentCol, bool bipolarCenter);
    void paint(juce::Graphics& g) override;

private:
    juce::Colour accentCol_;
    bool bipolarCenter_ = false;
};

class OpenAMTX802Editor : public juce::AudioProcessorEditor,
                           public juce::FileDragAndDropTarget,
                           private juce::Timer {
public:
    explicit OpenAMTX802Editor(OpenAMTX802Processor& p);
    ~OpenAMTX802Editor() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;
    bool keyStateChanged(bool isKeyDown) override;

    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray&, int, int) override { dragHover_ = true; repaint(); }
    void fileDragExit(const juce::StringArray&) override { dragHover_ = false; repaint(); }
    void filesDropped(const juce::StringArray& files, int, int) override;

    void refreshFromProcessor();

private:
    void timerCallback() override;
    void openFileChooser();
    void populatePerformanceMenu();

    void drawRackEar(juce::Graphics& g, juce::Rectangle<float> ear, bool isLeft) const;
    void drawRackScrew(juce::Graphics& g, float cx, float cy, float radius) const;
    void drawLedVuRow(juce::Graphics& g, juce::Rectangle<float> area, float level) const;

    OpenAMTX802Processor& processor_;
    TX802LookAndFeel laf_;
    juce::TooltipWindow tooltipWindow_{this, 450};

    LcdComponent lcd_;
    AlgorithmDisplay algDisplay_;
    MiniKeyboard miniKeyboard_;

    std::array<std::unique_ptr<HardwareKeyButton>, 32> hwButtons_;

    // Performance quick-browser
    juce::TextButton prevPerfBtn_{"<"};
    juce::ComboBox perfSelector_;
    juce::TextButton nextPerfBtn_{">"};

    // Utility toolbar controls
    juce::TextButton loadRomBtn_{"LOAD ROM / SYX"};
    juce::TextButton testChordBtn_{"CHORD"};
    juce::TextButton panicBtn_{"PANIC"};
    juce::TextButton diagBtn_{"DIAG 8+9"};
    juce::TextButton rebootBtn_{"REBOOT"};
    juce::TextButton clearLatchBtn_{"UNLATCH"};
    juce::ToggleButton dacToggle_{"PCM54HP 16-BIT"};

    PrecisionKnob masterGainKnob_{"VOLUME", "%"};
    PrecisionKnob stereoWidthKnob_{"WIDTH", "%"};
    HardwareWheel pitchWheel_{juce::Colour(0xFF3FE0B0), true};
    HardwareWheel modWheel_{juce::Colour(0xFFF0A642), false};

    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> gainAttach_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> widthAttach_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> dacAttach_;

    std::unique_ptr<juce::FileChooser> fileChooser_;

    OpenAMTX802Processor::UiSnapshot snap_{};
    juce::String statusBanner_;
    int blinkTicks_ = 0;
    bool dragHover_ = false;
    bool suppressPerfCombo_ = false;
    std::array<bool, 128> qwertyNotesDown_{};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OpenAMTX802Editor)
};

} // namespace tx802
