#pragma once
#include <cstdint>

#include "PluginEditor.h"

namespace tx802 {

class StudioShelf : public juce::Component {
public:
    StudioShelf(OpenAMTX802Processor& proc, OpenAMTX802Editor& owner);

    void setKeyboardVisible(bool visible);
    void setScrollWheelEnabled(bool enabled);
    void populatePerformanceMenu();
    void updateFromSnapshot(const OpenAMTX802Processor::UiSnapshot& snap);
    void clearKeyboardNotes();
    void setExternalNoteHighlight(int note, bool on);

    void mouseDown(const juce::MouseEvent& e) override;
    void paint(juce::Graphics& g) override;
    void resized() override;

    MiniKeyboard& miniKeyboard() { return miniKeyboard_; }
    const MiniKeyboard& miniKeyboard() const { return miniKeyboard_; }
    HardwareWheel& pitchWheel() { return pitchWheel_; }
    const HardwareWheel& pitchWheel() const { return pitchWheel_; }
    HardwareWheel& modWheel() { return modWheel_; }
    const HardwareWheel& modWheel() const { return modWheel_; }
    juce::Component& loadRomButton() { return loadRomBtn_; }
    const juce::Component& loadRomButton() const { return loadRomBtn_; }

private:
    OpenAMTX802Processor& processor_;
    OpenAMTX802Editor& owner_;

    AlgorithmDisplay algDisplay_;
    MiniKeyboard miniKeyboard_;

    MenuClickGuard<juce::TextButton> prevPerfBtn_{"<"};
    juce::ComboBox perfSelector_;
    MenuClickGuard<juce::TextButton> nextPerfBtn_{">"};

    MenuClickGuard<juce::TextButton> loadRomBtn_{"LOAD ROM / SYX"};
    MenuClickGuard<juce::TextButton> testChordBtn_{"CHORD"};
    MenuClickGuard<juce::TextButton> panicBtn_{"PANIC"};
    MenuClickGuard<juce::TextButton> diagBtn_{"DIAG 8+9"};
    MenuClickGuard<juce::TextButton> rebootBtn_{"REBOOT"};
    MenuClickGuard<juce::TextButton> clearLatchBtn_{"UNLATCH"};
    MenuClickGuard<juce::TextButton> fmEditBtn_{"FM EDIT"};
    MenuClickGuard<juce::ToggleButton> dacToggle_{"PCM54HP 16-BIT"};

    PrecisionKnob masterGainKnob_{"VOLUME", "%", 1.0};
    PrecisionKnob stereoWidthKnob_{"WIDTH", "%", 1.0};
    HardwareWheel pitchWheel_{juce::Colour(0xFF3FE0B0), true};
    HardwareWheel modWheel_{juce::Colour(0xFFF0A642), false};

    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> gainAttach_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> widthAttach_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> dacAttach_;

    uint8_t currentPerf_ = 0;
    uint32_t lastCcRev_ = 0;
    bool kbVisible_ = true;
    bool suppressPerfCombo_ = false;
};

} // namespace tx802
