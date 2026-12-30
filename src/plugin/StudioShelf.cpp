#include <algorithm>
#include "StudioShelf.h"
#include "faceplate/PanelGeometry.h"

namespace tx802 {

StudioShelf::StudioShelf(OpenAMTX802Processor& proc, OpenAMTX802Editor& owner)
    : processor_(proc), owner_(owner)
{
    setWantsKeyboardFocus(false);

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
        b.setColour(juce::TextButton::buttonColourId, juce::Colour(bg));
        b.setColour(juce::TextButton::buttonOnColourId, juce::Colour(pipAccent));
        b.setColour(juce::TextButton::textColourOffId, juce::Colour(0xFFEAF2F4));
        b.setTooltip(tip);
        b.setTitle(b.getButtonText());
        b.setWantsKeyboardFocus(false);
    };

    styleToolBtn(prevPerfBtn_, 0xFF20282D, 0x00000000, "Previous Performance (-1)");
    styleToolBtn(nextPerfBtn_, 0xFF20282D, 0x00000000, "Next Performance (+1)");
    prevPerfBtn_.onClick = [this] {
        processor_.selectPerformance((static_cast<int>(currentPerf_) + 63) % 64);
        owner_.refreshFromProcessor();
    };
    nextPerfBtn_.onClick = [this] {
        processor_.selectPerformance((static_cast<int>(currentPerf_) + 1) % 64);
        owner_.refreshFromProcessor();
    };
    addAndMakeVisible(prevPerfBtn_);
    addAndMakeVisible(nextPerfBtn_);

    perfSelector_.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xFF161618));
    perfSelector_.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xFF2A2A2E));
    perfSelector_.setColour(juce::ComboBox::textColourId, juce::Colour(0xFFE8E6E2));
    perfSelector_.setColour(juce::ComboBox::arrowColourId, juce::Colour(0xFFE8E6E2));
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

    styleToolBtn(loadRomBtn_, 0xFF1E2930, 0xFF56C2F0, "Load TX802 XB224 ROM (.bin / .zip), IC7/IC10 Data ROM, or DX7/TX802 SysEx (.syx)");
    styleToolBtn(testChordBtn_, 0xFF1B2B26, 0xFF3CE0AC, "Audition a 4-note Cmaj7 chord through the TX802 MIDI UART");
    styleToolBtn(panicBtn_, 0xFF2D1E22, 0xFFF05A68, "MIDI Panic: All Sound Off on Ch 1-16 & release any latched keys");
    styleToolBtn(diagBtn_, 0xFF2C241B, 0xFFF0A842, "Boot TX802 holding 8+9 into TEST V1.5 17-JUN-88 hardware diagnostics");
    styleToolBtn(rebootBtn_, 0xFF22282C, 0xFF9EB0BA, "Power-cycle reset of the emulated HD63B03Y motherboard");
    styleToolBtn(clearLatchBtn_, 0xFF362A18, 0xFFFFC252, "Release all right-click latched hardware keys");
    styleToolBtn(fmEditBtn_, 0xFF172C28, 0xFF42F0BE, "Open Interactive 6-Operator FM Voice, Operator Copy/Swap & TG Trim Editor");

    loadRomBtn_.onClick = [this] { owner_.openFileChooser(); };
    testChordBtn_.onClick = [this] { processor_.triggerTestChord(); };
    panicBtn_.onClick = [this] { miniKeyboard_.clearAllNotes(); processor_.midiPanic(); owner_.refreshFromProcessor(); };
    diagBtn_.onClick = [this] { processor_.reboot(true); owner_.refreshFromProcessor(); };
    rebootBtn_.onClick = [this] { processor_.reboot(false); owner_.refreshFromProcessor(); };
    clearLatchBtn_.onClick = [this] { processor_.clearLatchedKeys(); owner_.refreshFromProcessor(); };
    fmEditBtn_.onClick = [this] { owner_.setOverlayMode(3); };

    addAndMakeVisible(loadRomBtn_);
    addAndMakeVisible(testChordBtn_);
    addAndMakeVisible(panicBtn_);
    addAndMakeVisible(diagBtn_);
    addAndMakeVisible(rebootBtn_);
    addAndMakeVisible(clearLatchBtn_);
    addAndMakeVisible(fmEditBtn_);
    clearLatchBtn_.setVisible(false);

    dacToggle_.setTitle("PCM54HP 16-Bit DAC");
    dacToggle_.setTooltip("Toggle authentic PCM54HP 16-bit integer DAC quantization vs 32-bit clean output (right-click for Lock/CC)");
    dacToggle_.setWantsKeyboardFocus(false);
    dacToggle_.addMouseListener(this, false);
    addAndMakeVisible(dacToggle_);

    masterGainKnob_.displayValueGetter = [this]() -> double {
        return static_cast<double>(processor_.midiCc().valueFor("masterGain"));
    };
    masterGainKnob_.onRightClick = [this] { processor_.midiCc().showMenu("masterGain", masterGainKnob_); };
    masterGainKnob_.onDoubleClickReset = [this] { processor_.midiCc().clearOverride("masterGain"); };
    masterGainKnob_.onHoverChanged = [this](bool h) {
        if (processor_.midiCc().isLearning())
            return;
        if (h) { owner_.updateHoverParam("masterGain", "Master output level before safety limiter (double-click = 100%)"); return; }
        owner_.hoverBar_.clearInfo();
    };
    masterGainKnob_.onValueChange = [this] {
        if (masterGainKnob_.isMouseOverOrDragging())
            owner_.updateHoverParam("masterGain", "Master output level before safety limiter (double-click = 100%)");
    };
    masterGainKnob_.onDragEnd = [this] { processor_.pushUndoSnapshot(); };
    addAndMakeVisible(masterGainKnob_);

    stereoWidthKnob_.displayValueGetter = [this]() -> double {
        return static_cast<double>(processor_.midiCc().valueFor("stereoWidth"));
    };
    stereoWidthKnob_.onRightClick = [this] { processor_.midiCc().showMenu("stereoWidth", stereoWidthKnob_); };
    stereoWidthKnob_.onDoubleClickReset = [this] { processor_.midiCc().clearOverride("stereoWidth"); };
    stereoWidthKnob_.onHoverChanged = [this](bool h) {
        if (processor_.midiCc().isLearning())
            return;
        if (h) { owner_.updateHoverParam("stereoWidth", "Mix Bus I/II stereo width spread (double-click = 100%)"); return; }
        owner_.hoverBar_.clearInfo();
    };
    stereoWidthKnob_.onValueChange = [this] {
        if (stereoWidthKnob_.isMouseOverOrDragging())
            owner_.updateHoverParam("stereoWidth", "Mix Bus I/II stereo width spread (double-click = 100%)");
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

void StudioShelf::mouseDown(const juce::MouseEvent& e) {
    if (e.eventComponent == &dacToggle_ && (e.mods.isPopupMenu() || e.mods.isAltDown()))
        processor_.midiCc().showMenu("authenticDac", dacToggle_);
}

void StudioShelf::setScrollWheelEnabled(bool enabled) {
    masterGainKnob_.setScrollWheelEnabled(enabled);
    stereoWidthKnob_.setScrollWheelEnabled(enabled);
    pitchWheel_.setScrollWheelEnabled(enabled);
    modWheel_.setScrollWheelEnabled(enabled);
}

void StudioShelf::setKeyboardVisible(bool visible) {
    kbVisible_ = visible;
    pitchWheel_.setVisible(visible);
    modWheel_.setVisible(visible);
    miniKeyboard_.setVisible(visible);
    algDisplay_.setVisible(visible);
    resized();
}

void StudioShelf::clearKeyboardNotes() {
    miniKeyboard_.clearAllNotes();
    if (std::abs(pitchWheel_.getValue() - 8192.0) > 0.5) {
        pitchWheel_.setValue(8192.0, juce::dontSendNotification);
        processor_.sendVirtualPitchBend(8192);
    }
}

void StudioShelf::setExternalNoteHighlight(int note, bool on) {
    miniKeyboard_.setExternalNoteHighlight(note, on);
}

void StudioShelf::populatePerformanceMenu() {
    suppressPerfCombo_ = true;
    perfSelector_.clear(juce::dontSendNotification);
    auto names = processor_.getAllPerformanceNames();
    for (int i = 0; i < names.size(); ++i)
        perfSelector_.addItem(names[i], i + 1);
    suppressPerfCombo_ = false;
}

void StudioShelf::updateFromSnapshot(const OpenAMTX802Processor::UiSnapshot& snap) {
    currentPerf_ = snap.currentPerf;
    algDisplay_.setVoiceInfo(snap.voiceInspector, snap.selectedTg, snap.romLoaded);
    miniKeyboard_.syncActiveNotes(snap.activeNotes);

    suppressPerfCombo_ = true;
    // The LCD shows the edit buffer. If its name differs from the stored slot, for example the
    // seeded ALAN M BANK A buffer, the selector shows the edit buffer and not the stored slot.
    const int perfId = static_cast<int>(snap.currentPerf) + 1;
    const auto editLabel = juce::String(perfId).paddedLeft('0', 2) + " : " + juce::String(snap.perfName).trimEnd();
    if (!snap.romLoaded || perfSelector_.getItemText(perfId - 1) == editLabel) {
        if (perfSelector_.getSelectedId() != perfId)
            perfSelector_.setSelectedId(perfId, juce::dontSendNotification);
    } else if (perfSelector_.getText() != editLabel + " (edit)") {
        perfSelector_.setText(editLabel + " (edit)", juce::dontSendNotification);
    }
    suppressPerfCombo_ = false;

    const uint32_t ccRev = processor_.midiCc().revision();
    if (ccRev != lastCcRev_) {
        lastCcRev_ = ccRev;
        masterGainKnob_.repaint();
        stereoWidthKnob_.repaint();
        const bool dacOn = processor_.midiCc().valueFor("authenticDac") > 0.5f;
        if (!dacToggle_.isMouseButtonDown() && dacToggle_.getToggleState() != dacOn)
            dacToggle_.setToggleState(dacOn, juce::dontSendNotification);
    }

    clearLatchBtn_.setVisible(processor_.hasAnyLatchedKey());
}

void StudioShelf::paint(juce::Graphics& g) {
    juce::ColourGradient plate(juce::Colour(0xFF18181A), 0.0f, 0.0f,
                               juce::Colour(0xFF0C0C0E), 0.0f, static_cast<float>(getHeight()), false);
    g.setGradientFill(plate);
    g.fillAll();
    g.setColour(juce::Colour(0xFF323234));
    g.fillRect(0, 0, getWidth(), 1);
    g.setColour(juce::Colour(0xFF050506));
    g.fillRect(0, 34, getWidth(), 2);

    if (!kbVisible_) return;
    auto bed = getLocalBounds().withTrimmedTop(36);
    auto slot = bed.withWidth(100).reduced(8, 6).toFloat();
    g.setColour(juce::Colour(0xFF060607));
    g.fillRoundedRectangle(slot, 4.0f);
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillRect(slot.getX(), slot.getY(), slot.getWidth(), 5.0f);

    auto card = algDisplay_.getBounds().toFloat().translated(1.5f, 2.5f);
    g.setColour(juce::Colours::black.withAlpha(0.42f));
    g.fillRoundedRectangle(card, 2.0f);

    g.setColour(juce::Colour(faceplate::kSilkWhite));
    auto labelFont = juce::Font(juce::FontOptions("Helvetica Neue", 8.5f, juce::Font::bold));
    labelFont.setExtraKerningFactor(0.08f);
    g.setFont(labelFont);
    auto pitchLabel = pitchWheel_.getBounds().withY(bed.getBottom() - 13).withHeight(12);
    auto modLabel = modWheel_.getBounds().withY(bed.getBottom() - 13).withHeight(12);
    g.drawFittedText("PITCH", pitchLabel, juce::Justification::centred, 1);
    g.drawFittedText("MOD", modLabel, juce::Justification::centred, 1);
}

void StudioShelf::resized() {
    const int y = 5;
    const int h = 26;
    prevPerfBtn_.setBounds(8, y, 26, h);
    perfSelector_.setBounds(38, y, 280, h);
    nextPerfBtn_.setBounds(322, y, 26, h);
    loadRomBtn_.setBounds(360, y, 148, h);
    testChordBtn_.setBounds(514, y, 72, h);
    panicBtn_.setBounds(592, y, 70, h);
    diagBtn_.setBounds(668, y, 88, h);
    rebootBtn_.setBounds(762, y, 78, h);
    dacToggle_.setBounds(846, y, 156, h);
    clearLatchBtn_.setBounds(1008, y, 84, h);
    fmEditBtn_.setBounds(1098, y, 86, h);
    masterGainKnob_.setBounds(1200, 1, 52, 34);
    stereoWidthKnob_.setBounds(1260, 1, 52, 34);

    if (!kbVisible_)
        return;

    auto bed = getLocalBounds().withTrimmedTop(36);
    if (bed.getHeight() <= 0)
        return;
    pitchWheel_.setBounds(bed.getX() + 16, bed.getY() + 8, 24, std::max(16, bed.getHeight() - 28));
    modWheel_.setBounds(bed.getX() + 48, bed.getY() + 8, 24, std::max(16, bed.getHeight() - 28));
    algDisplay_.setBounds(bed.getRight() - 220, bed.getY() + 8, 208, std::max(16, bed.getHeight() - 16));
    const int kbX = bed.getX() + 96;
    const int kbW = std::max(16, algDisplay_.getX() - 8 - kbX);
    miniKeyboard_.setBounds(kbX, bed.getY() + 8, kbW, std::max(16, bed.getHeight() - 16));
}

} // namespace tx802
