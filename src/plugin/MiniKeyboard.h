#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>

namespace tx802 {

// Playable 4-octave studio audition keyboard (C1..C5 Yamaha / MIDI 36..84) with
// drag-glissando, vertical velocity sensitivity, beveled ivory/ebony keys, and live MIDI highlight sync.
class MiniKeyboard : public juce::Component, public juce::SettableTooltipClient {
public:
    static constexpr int START_NOTE = 36; // C1 (Yamaha) / C2 (MIDI)
    static constexpr int NUM_NOTES = 49;  // 4 octaves + top C

    MiniKeyboard();

    std::function<void(int midiNote, bool isOn, int velocity)> onNoteEvent;

    void setExternalNoteHighlight(int midiNote, bool active);
    void syncActiveNotes(const std::array<bool, 128>& notes);
    void clearAllNotes();

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;

private:
    static bool isBlackKey(int midiNote);
    int hitTestNote(juce::Point<float> pt, int& outVelocity) const;
    juce::Rectangle<float> whiteKeyRect(int whiteIdx) const;
    juce::Rectangle<float> blackKeyRect(int midiNote) const;

    std::array<bool, 128> activeNotes_{};
    int currentMouseNote_ = -1;
};

} // namespace tx802
