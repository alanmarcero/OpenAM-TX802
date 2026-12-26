#include "MiniKeyboard.h"
#include <algorithm>

namespace tx802 {

MiniKeyboard::MiniKeyboard() {
    activeNotes_.fill(false);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

bool MiniKeyboard::isBlackKey(int midiNote) {
    int pc = midiNote % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

static int countWhiteKeys() {
    int cnt = 0;
    for (int n = MiniKeyboard::START_NOTE; n < MiniKeyboard::START_NOTE + MiniKeyboard::NUM_NOTES; ++n) {
        int pc = n % 12;
        if (!(pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10)) ++cnt;
    }
    return cnt;
}

juce::Rectangle<float> MiniKeyboard::whiteKeyRect(int whiteIdx) const {
    auto b = getLocalBounds().toFloat().reduced(2.0f, 2.5f);
    float w = b.getWidth() / static_cast<float>(countWhiteKeys());
    return {b.getX() + static_cast<float>(whiteIdx) * w, b.getY(), w, b.getHeight()};
}

juce::Rectangle<float> MiniKeyboard::blackKeyRect(int midiNote) const {
    int wIdx = 0;
    for (int n = START_NOTE; n < midiNote; ++n) {
        if (!isBlackKey(n)) ++wIdx;
    }
    auto b = getLocalBounds().toFloat().reduced(2.0f, 2.5f);
    float w = b.getWidth() / static_cast<float>(countWhiteKeys());
    float bw = w * 0.62f;
    float bh = b.getHeight() * 0.60f;
    return {b.getX() + static_cast<float>(wIdx) * w - bw * 0.5f, b.getY(), bw, bh};
}

int MiniKeyboard::hitTestNote(juce::Point<float> pt, int& outVelocity) const {
    for (int n = START_NOTE; n < START_NOTE + NUM_NOTES; ++n) {
        if (isBlackKey(n)) {
            auto r = blackKeyRect(n);
            if (r.contains(pt)) {
                float relY = std::clamp((pt.y - r.getY()) / std::max(1.0f, r.getHeight()), 0.0f, 1.0f);
                outVelocity = std::clamp(static_cast<int>(55 + relY * 72.0f), 40, 127);
                return n;
            }
        }
    }
    int wIdx = 0;
    for (int n = START_NOTE; n < START_NOTE + NUM_NOTES; ++n) {
        if (!isBlackKey(n)) {
            auto r = whiteKeyRect(wIdx++);
            if (r.contains(pt)) {
                float relY = std::clamp((pt.y - r.getY()) / std::max(1.0f, r.getHeight()), 0.0f, 1.0f);
                outVelocity = std::clamp(static_cast<int>(50 + relY * 77.0f), 40, 127);
                return n;
            }
        }
    }
    outVelocity = 100;
    return -1;
}

void MiniKeyboard::setExternalNoteHighlight(int midiNote, bool active) {
    if (midiNote >= 0 && midiNote < 128 && activeNotes_[static_cast<size_t>(midiNote)] != active) {
        activeNotes_[static_cast<size_t>(midiNote)] = active;
        repaint();
    }
}

void MiniKeyboard::syncActiveNotes(const std::array<bool, 128>& notes) {
    bool changed = false;
    for (int n = START_NOTE; n < START_NOTE + NUM_NOTES; ++n) {
        bool v = notes[static_cast<size_t>(n)] || (n == currentMouseNote_);
        if (activeNotes_[static_cast<size_t>(n)] != v) {
            activeNotes_[static_cast<size_t>(n)] = v;
            changed = true;
        }
    }
    if (changed) repaint();
}

void MiniKeyboard::clearAllNotes() {
    if (currentMouseNote_ >= 0 && onNoteEvent)
        onNoteEvent(currentMouseNote_, false, 0);
    currentMouseNote_ = -1;
    activeNotes_.fill(false);
    repaint();
}

void MiniKeyboard::mouseDown(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu() || e.mods.isAltDown() || e.mods.isMiddleButtonDown())
        return;
    int vel = 104;
    int note = hitTestNote(e.position, vel);
    if (note >= 0) {
        currentMouseNote_ = note;
        activeNotes_[static_cast<size_t>(note)] = true;
        if (onNoteEvent) onNoteEvent(note, true, vel);
        repaint();
    }
}

void MiniKeyboard::mouseDrag(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu() || e.mods.isAltDown() || e.mods.isMiddleButtonDown())
        return;
    int vel = 104;
    int note = hitTestNote(e.position, vel);
    if (note != currentMouseNote_) {
        if (currentMouseNote_ >= 0) {
            activeNotes_[static_cast<size_t>(currentMouseNote_)] = false;
            if (onNoteEvent) onNoteEvent(currentMouseNote_, false, 0);
        }
        currentMouseNote_ = note;
        if (note >= 0) {
            activeNotes_[static_cast<size_t>(note)] = true;
            if (onNoteEvent) onNoteEvent(note, true, vel);
        }
        repaint();
    }
}

void MiniKeyboard::mouseUp(const juce::MouseEvent& e) {
    if (e.mods.isRightButtonDown() && !e.mods.isLeftButtonDown())
        return;
    if (currentMouseNote_ >= 0) {
        activeNotes_[static_cast<size_t>(currentMouseNote_)] = false;
        if (onNoteEvent) onNoteEvent(currentMouseNote_, false, 0);
        currentMouseNote_ = -1;
        repaint();
    }
}

void MiniKeyboard::paint(juce::Graphics& g) {
    auto b = getLocalBounds().toFloat();
    juce::ColourGradient bed(juce::Colour(0xFF161618), 0.0f, 0.0f,
                             juce::Colour(0xFF0C0C0E), 0.0f, b.getHeight(), false);
    g.setGradientFill(bed);
    g.fillRect(b);
    g.setColour(juce::Colour(0xFF2A2A2C));
    g.fillRect(0.0f, 0.0f, b.getWidth(), 2.0f);

    int wIdx = 0;
    for (int n = START_NOTE; n < START_NOTE + NUM_NOTES; ++n) {
        if (isBlackKey(n)) continue;
        auto r = whiteKeyRect(wIdx++).reduced(0.7f, 0.4f);
        const bool on = activeNotes_[static_cast<size_t>(n)];
        if (on) r.translate(0.0f, 1.2f);
        auto face = r.withTrimmedBottom(r.getHeight() * 0.18f);
        auto lip = r.withTop(face.getBottom());
        juce::Colour topL = on ? juce::Colour(0xFFC8C2B6) : juce::Colour(0xFFF1EBE1);
        juce::Colour topR = on ? juce::Colour(0xFFB4AEA2) : juce::Colour(0xFFD9D3C7);
        juce::ColourGradient faceGrad(topL, face.getX(), face.getY(), topR, face.getRight(), face.getBottom(), false);
        g.setGradientFill(faceGrad);
        g.fillRect(face);
        g.setColour(on ? juce::Colour(0xFFA39D92) : juce::Colour(0xFFC4BEB2));
        g.fillRect(lip);
        g.setColour(juce::Colour(0xFF8E887E));
        g.fillRect(face.getX(), face.getBottom() - 1.0f, face.getWidth(), 1.0f);
        g.setColour(juce::Colours::white.withAlpha(on ? 0.10f : 0.35f));
        g.fillRect(face.getX(), face.getY(), face.getWidth(), 1.0f);
        g.setColour(juce::Colours::black.withAlpha(0.22f));
        g.fillRect(r.getRight() - 1.1f, r.getY(), 1.1f, r.getHeight());
    }

    for (int n = START_NOTE; n < START_NOTE + NUM_NOTES; ++n) {
        if (!isBlackKey(n)) continue;
        auto r = blackKeyRect(n).reduced(0.4f, 0.0f);
        const bool on = activeNotes_[static_cast<size_t>(n)];
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.fillRect(r.translated(0.8f, 2.4f));
        if (on) r.translate(0.0f, 1.1f);
        juce::ColourGradient body(on ? juce::Colour(0xFF1A1A1C) : juce::Colour(0xFF2A2A2E),
                                  r.getX(), r.getY(),
                                  juce::Colour(0xFF050506), r.getRight(), r.getBottom(), false);
        g.setGradientFill(body);
        g.fillRect(r);
        g.setColour(juce::Colours::white.withAlpha(on ? 0.06f : 0.16f));
        g.fillRect(r.getX() + 1.0f, r.getY(), std::max(1.0f, r.getWidth() - 2.0f), 1.4f);
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.fillRect(r.getRight() - 1.3f, r.getY(), 1.3f, r.getHeight());
    }
}

} // namespace tx802
