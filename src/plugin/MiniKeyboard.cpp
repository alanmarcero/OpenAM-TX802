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

    // Recessed matte ebony keybed housing
    g.setColour(juce::Colour(0xFF06090B));
    g.fillRoundedRectangle(b, 4.0f);

    // Subtle Yamaha crimson felt strip peeking at the very top of the keybed
    g.setColour(juce::Colour(0xFF5A1A22));
    g.fillRect(b.getX() + 2.0f, b.getY() + 1.5f, b.getWidth() - 4.0f, 2.2f);

    // Draw ivory white keys
    int wIdx = 0;
    for (int n = START_NOTE; n < START_NOTE + NUM_NOTES; ++n) {
        if (isBlackKey(n)) continue;
        auto r = whiteKeyRect(wIdx++).reduced(0.55f, 0.4f);
        bool on = activeNotes_[static_cast<size_t>(n)];

        juce::Colour top = on ? juce::Colour(0xFF4AF0C2) : juce::Colour(0xFFDFE5E8);
        juce::Colour mid = on ? juce::Colour(0xFF34C99F) : juce::Colour(0xFFCFD8DD);
        juce::Colour bot = on ? juce::Colour(0xFF1F8F70) : juce::Colour(0xFFB3BFC7);

        juce::ColourGradient kg(top, r.getX(), r.getY(), bot, r.getX(), r.getBottom(), false);
        kg.addColour(0.78, mid);
        g.setGradientFill(kg);
        g.fillRoundedRectangle(r, 2.2f);

        // Front ivory key lip bevel
        auto lip = r.withTop(r.getBottom() - 4.0f);
        g.setColour(on ? juce::Colour(0xFF146850) : juce::Colour(0xFF8C9AA3));
        g.fillRoundedRectangle(lip, 1.5f);

        // Key side highlight
        g.setColour(juce::Colours::white.withAlpha(on ? 0.30f : 0.42f));
        g.drawVerticalLine(static_cast<int>(r.getX() + 1.0f), r.getY() + 3.0f, r.getBottom() - 4.0f);

        // Subtle dark separator outline
        g.setColour(juce::Colour(0xFF151B1F));
        g.drawRoundedRectangle(r, 2.2f, 0.75f);

        // Glowing key LED dot cleanly positioned above the C-octave text zone
        if (on) {
            float dotX = r.getCentreX() - 2.6f;
            float dotY = r.getBottom() - 25.5f;
            g.setColour(juce::Colour(0xFF98FFE0).withAlpha(0.35f));
            g.fillEllipse(dotX - 2.0f, dotY - 2.0f, 9.2f, 9.2f);
            g.setColour(juce::Colour(0xFFE0FFF4).withAlpha(0.95f));
            g.fillEllipse(dotX, dotY, 5.2f, 5.2f);
        }

        // Yamaha C-octave markers (C3 = MIDI 60)
        if (n % 12 == 0) {
            int oct = (n / 12) - 2;
            g.setColour(on ? juce::Colour(0xFF06261D) : juce::Colour(0xFF53636C));
            g.setFont(juce::FontOptions(8.2f, juce::Font::bold));
            g.drawText("C" + juce::String(oct), r.withTrimmedBottom(4.5f).removeFromBottom(11.0f),
                       juce::Justification::centred, false);
        }
    }

    // Draw ebony black keys with soft drop shadow & beveled top crown
    for (int n = START_NOTE; n < START_NOTE + NUM_NOTES; ++n) {
        if (!isBlackKey(n)) continue;
        auto r = blackKeyRect(n);
        bool on = activeNotes_[static_cast<size_t>(n)];

        // Cast drop shadow onto neighboring white keys
        g.setColour(juce::Colours::black.withAlpha(0.42f));
        g.fillRoundedRectangle(r.translated(1.5f, 2.2f), 2.0f);

        juce::Colour top = on ? juce::Colour(0xFF42E6B8) : juce::Colour(0xFF2E363C);
        juce::Colour bot = on ? juce::Colour(0xFF1D7E62) : juce::Colour(0xFF0D1114);
        juce::ColourGradient kg(top, r.getX(), r.getY(), bot, r.getX(), r.getBottom(), false);
        g.setGradientFill(kg);
        g.fillRoundedRectangle(r, 2.0f);

        // Angled front bevel & upper ridge crown
        auto crown = r.reduced(2.0f, 2.0f).withTrimmedBottom(5.0f);
        juce::ColourGradient crownGrad(
            on ? juce::Colour(0xFF6EFAD0) : juce::Colour(0xFF3E4850), crown.getX(), crown.getY(),
            on ? juce::Colour(0xFF28A480) : juce::Colour(0xFF1B2025), crown.getX(), crown.getBottom(), false);
        g.setGradientFill(crownGrad);
        g.fillRoundedRectangle(crown, 1.2f);

        g.setColour(juce::Colours::white.withAlpha(on ? 0.35f : 0.14f));
        g.drawHorizontalLine(static_cast<int>(crown.getBottom()), crown.getX() + 1.0f, crown.getRight() - 1.0f);

        g.setColour(juce::Colour(0xFF070A0C));
        g.drawRoundedRectangle(r, 2.0f, 0.8f);
    }

    // Realistic keybed chassis overhang cast shadow across top of all keys
    juce::ColourGradient overhang(juce::Colours::black.withAlpha(0.52f), b.getX(), b.getY() + 2.0f,
                                  juce::Colours::transparentBlack, b.getX(), b.getY() + 11.0f, false);
    g.setGradientFill(overhang);
    g.fillRect(b.getX() + 2.0f, b.getY() + 2.0f, b.getWidth() - 4.0f, 9.0f);

    // Outer recessed bezel border
    g.setColour(juce::Colour(0xFF232E34));
    g.drawRoundedRectangle(b.reduced(0.5f), 4.0f, 1.0f);
}

} // namespace tx802
