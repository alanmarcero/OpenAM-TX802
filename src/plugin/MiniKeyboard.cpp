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

void MiniKeyboard::mouseUp(const juce::MouseEvent&) {
    if (currentMouseNote_ >= 0) {
        activeNotes_[static_cast<size_t>(currentMouseNote_)] = false;
        if (onNoteEvent) onNoteEvent(currentMouseNote_, false, 0);
        currentMouseNote_ = -1;
        repaint();
    }
}

void MiniKeyboard::paint(juce::Graphics& g) {
    auto b = getLocalBounds().toFloat();
    g.setColour(juce::Colour(0xFF1C1C1C));
    g.fillRect(b);

    auto darken = [](juce::Colour c) {
        return c.withBrightness(std::max(0.0f, c.getBrightness() - 0.08f));
    };

    int wIdx = 0;
    for (int n = START_NOTE; n < START_NOTE + NUM_NOTES; ++n) {
        if (isBlackKey(n)) continue;
        auto r = whiteKeyRect(wIdx++).reduced(0.4f, 0.2f);
        const bool on = activeNotes_[static_cast<size_t>(n)];
        if (on) r.translate(0.0f, 1.0f);
        juce::Colour top(0xFFE6E2DA);
        juce::Colour front(0xFFCFCBC3);
        if (on) { top = darken(top); front = darken(front); }
        auto face = r.withTrimmedBottom(r.getHeight() * 0.22f);
        auto lip = r.withTop(face.getBottom());
        g.setColour(top);
        g.fillRect(face);
        g.setColour(front);
        g.fillRect(lip);
        g.setColour(juce::Colour(0xFF1A1A1A).withAlpha(0.35f));
        g.drawRect(r, 0.6f);
    }

    for (int n = START_NOTE; n < START_NOTE + NUM_NOTES; ++n) {
        if (!isBlackKey(n)) continue;
        auto r = blackKeyRect(n);
        const bool on = activeNotes_[static_cast<size_t>(n)];
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.fillRect(r.translated(1.0f, 2.0f));
        if (on) r.translate(0.0f, 1.0f);
        juce::Colour body(0xFF141414);
        if (on) body = darken(body);
        g.setColour(body);
        g.fillRect(r);
        g.setColour(juce::Colour(0xFF3A3A3A));
        g.fillRect(r.getX(), r.getY(), r.getWidth(), 1.0f);
    }
}

} // namespace tx802
