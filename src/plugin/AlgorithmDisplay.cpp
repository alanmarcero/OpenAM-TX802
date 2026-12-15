#include "AlgorithmDisplay.h"
#include <array>
#include <cmath>

namespace tx802 {

namespace {

struct OpNode {
    int opNum; // 1..6 (human DX7 numbering)
    float gx;  // grid column 0..4
    float gy;  // grid row 0..3 (3 = bottom carrier bus)
};

struct AlgEdge {
    int srcOp; // 1..6 modulator
    int dstOp; // 1..6 modulated
};

struct AlgLayout {
    std::array<OpNode, 6> nodes;
    int edgeCount;
    std::array<AlgEdge, 8> edges;
    int fbSrc;   // 1..6 operator feeding back
    int fbDst;   // 1..6 operator receiving feedback
    uint8_t carrierMask; // bit (op-1) = 1 if carrier (bit 0 = OP1 .. bit 5 = OP6)
};

// Visually balanced grid layouts for all 32 Yamaha DX7/TX802 FM algorithms
static AlgLayout getAlgorithmLayout(int alg0to31) {
    switch (alg0to31 & 31) {
        case 0:  return {{{{1,1,3},{2,1,2},{3,3,3},{4,3,2},{5,3,1},{6,3,0}}}, 4, {{{2,1},{6,5},{5,4},{4,3}}}, 6, 6, 0x05};
        case 1:  return {{{{1,1,3},{2,1,2},{3,3,3},{4,3,2},{5,3,1},{6,3,0}}}, 4, {{{2,1},{6,5},{5,4},{4,3}}}, 2, 2, 0x05};
        case 2:  return {{{{1,1.2f,3},{2,1.2f,2},{3,1.2f,1},{4,3.2f,3},{5,3.2f,2},{6,3.2f,1}}}, 4, {{{3,2},{2,1},{6,5},{5,4}}}, 6, 6, 0x09};
        case 3:  return {{{{1,1.2f,3},{2,1.2f,2},{3,1.2f,1},{4,3.2f,3},{5,3.2f,2},{6,3.2f,1}}}, 4, {{{3,2},{2,1},{6,5},{5,4}}}, 4, 6, 0x09};
        case 4:  return {{{{1,0.75f,3},{2,0.75f,1.45f},{3,2.05f,3},{4,2.05f,1.45f},{5,3.35f,3},{6,3.35f,1.45f}}}, 3, {{{2,1},{4,3},{6,5}}}, 6, 6, 0x15};
        case 5:  return {{{{1,0.75f,3},{2,0.75f,1.45f},{3,2.05f,3},{4,2.05f,1.45f},{5,3.35f,3},{6,3.35f,1.45f}}}, 3, {{{2,1},{4,3},{6,5}}}, 5, 6, 0x15};
        case 6:  return {{{{1,0.8f,3},{2,0.8f,2},{3,2.8f,3},{4,2.2f,2},{5,3.4f,2},{6,3.4f,1}}}, 4, {{{2,1},{6,5},{5,3},{4,3}}}, 6, 6, 0x05};
        case 7:  return {{{{1,0.8f,3},{2,0.8f,2},{3,2.8f,3},{4,2.2f,2},{5,3.4f,2},{6,3.4f,1}}}, 4, {{{2,1},{6,5},{5,3},{4,3}}}, 4, 4, 0x05};
        case 8:  return {{{{1,0.8f,3},{2,0.8f,2},{3,2.8f,3},{4,2.2f,2},{5,3.4f,2},{6,3.4f,1}}}, 4, {{{2,1},{6,5},{5,3},{4,3}}}, 2, 2, 0x05};
        case 9:  return {{{{1,1.0f,3},{2,1.0f,2},{3,1.0f,1},{4,3.0f,3},{5,2.4f,2},{6,3.6f,2}}}, 4, {{{3,2},{2,1},{5,4},{6,4}}}, 3, 3, 0x09};
        case 10: return {{{{1,1.0f,3},{2,1.0f,2},{3,1.0f,1},{4,3.0f,3},{5,2.4f,2},{6,3.6f,2}}}, 4, {{{3,2},{2,1},{5,4},{6,4}}}, 6, 6, 0x09};
        case 11: return {{{{1,0.7f,3},{2,0.7f,2},{3,2.9f,3},{4,1.9f,1.7f},{5,2.9f,1.7f},{6,3.85f,1.7f}}}, 4, {{{2,1},{4,3},{5,3},{6,3}}}, 2, 2, 0x05};
        case 12: return {{{{1,0.7f,3},{2,0.7f,2},{3,2.9f,3},{4,1.9f,1.7f},{5,2.9f,1.7f},{6,3.85f,1.7f}}}, 4, {{{2,1},{4,3},{5,3},{6,3}}}, 6, 6, 0x05};
        case 13: return {{{{1,0.8f,3},{2,0.8f,2},{3,2.9f,3},{4,2.9f,2},{5,2.3f,1},{6,3.5f,1}}}, 4, {{{2,1},{5,4},{6,4},{4,3}}}, 6, 6, 0x05};
        case 14: return {{{{1,0.8f,3},{2,0.8f,2},{3,2.9f,3},{4,2.9f,2},{5,2.3f,1},{6,3.5f,1}}}, 4, {{{2,1},{5,4},{6,4},{4,3}}}, 2, 2, 0x05};
        case 15: return {{{{1,2.2f,3},{2,1.0f,2},{3,2.2f,2},{4,2.2f,1},{5,3.4f,2},{6,3.4f,1}}}, 5, {{{2,1},{4,3},{3,1},{6,5},{5,1}}}, 6, 6, 0x01};
        case 16: return {{{{1,2.2f,3},{2,1.0f,2},{3,2.2f,2},{4,2.2f,1},{5,3.4f,2},{6,3.4f,1}}}, 5, {{{2,1},{4,3},{3,1},{6,5},{5,1}}}, 2, 2, 0x01};
        case 17: return {{{{1,2.2f,3},{2,1.0f,2},{3,2.2f,2},{4,3.4f,2},{5,3.4f,1},{6,3.4f,0}}}, 5, {{{2,1},{3,1},{6,5},{5,4},{4,1}}}, 3, 3, 0x01};
        case 18: return {{{{1,0.8f,3},{2,0.8f,2},{3,0.8f,1},{4,2.4f,3},{5,3.6f,3},{6,3.0f,1.65f}}}, 4, {{{3,2},{2,1},{6,4},{6,5}}}, 6, 6, 0x19};
        case 19: return {{{{1,0.6f,3},{2,1.6f,3},{3,1.1f,1.65f},{4,3.2f,3},{5,2.65f,1.65f},{6,3.75f,1.65f}}}, 4, {{{3,1},{3,2},{5,4},{6,4}}}, 3, 3, 0x0B};
        case 20: return {{{{1,0.5f,3},{2,1.5f,3},{3,1.0f,1.55f},{4,2.7f,3},{5,3.7f,3},{6,3.2f,1.55f}}}, 4, {{{3,1},{3,2},{6,4},{6,5}}}, 3, 3, 0x1B};
        case 21: return {{{{1,0.5f,3},{2,0.5f,1.55f},{3,1.8f,3},{4,2.8f,3},{5,3.8f,3},{6,2.8f,1.55f}}}, 4, {{{2,1},{6,3},{6,4},{6,5}}}, 6, 6, 0x1D};
        case 22: return {{{{1,0.4f,3},{2,1.4f,3},{3,1.4f,1.55f},{4,2.6f,3},{5,3.7f,3},{6,3.15f,1.55f}}}, 3, {{{3,2},{6,4},{6,5}}}, 6, 6, 0x1B};
        case 23: return {{{{1,0.3f,3},{2,1.1f,3},{3,2.0f,3},{4,2.9f,3},{5,3.8f,3},{6,2.9f,1.5f}}}, 3, {{{6,3},{6,4},{6,5}}}, 6, 6, 0x1F};
        case 24: return {{{{1,0.3f,3},{2,1.1f,3},{3,1.9f,3},{4,2.8f,3},{5,3.7f,3},{6,3.25f,1.5f}}}, 2, {{{6,4},{6,5}}}, 6, 6, 0x1F};
        case 25: return {{{{1,0.4f,3},{2,1.4f,3},{3,1.4f,1.55f},{4,3.1f,3},{5,2.5f,1.55f},{6,3.7f,1.55f}}}, 3, {{{3,2},{5,4},{6,4}}}, 6, 6, 0x0B};
        case 26: return {{{{1,0.4f,3},{2,1.4f,3},{3,1.4f,1.55f},{4,3.1f,3},{5,2.5f,1.55f},{6,3.7f,1.55f}}}, 3, {{{3,2},{5,4},{6,4}}}, 3, 3, 0x0B};
        case 27: return {{{{1,0.8f,3},{2,0.8f,2},{3,2.2f,3},{4,2.2f,2},{5,2.2f,1},{6,3.6f,3}}}, 3, {{{2,1},{5,4},{4,3}}}, 5, 5, 0x25};
        case 28: return {{{{1,0.4f,3},{2,1.3f,3},{3,2.3f,3},{4,2.3f,1.55f},{5,3.5f,3},{6,3.5f,1.55f}}}, 2, {{{4,3},{6,5}}}, 6, 6, 0x17};
        case 29: return {{{{1,0.4f,3},{2,1.3f,3},{3,2.4f,3},{4,2.4f,2},{5,2.4f,1},{6,3.6f,3}}}, 2, {{{5,4},{4,3}}}, 5, 5, 0x27};
        case 30: return {{{{1,0.3f,3},{2,1.1f,3},{3,1.9f,3},{4,2.7f,3},{5,3.6f,3},{6,3.6f,1.5f}}}, 1, {{{6,5}}}, 6, 6, 0x1F};
        default: return {{{{1,0.2f,3},{2,0.92f,3},{3,1.64f,3},{4,2.36f,3},{5,3.08f,3},{6,3.8f,3}}}, 0, {}, 6, 6, 0x3F};
    }
}

} // namespace

AlgorithmDisplay::AlgorithmDisplay() {
    setOpaque(false);
}

void AlgorithmDisplay::setVoiceInfo(const TX802Board::VoiceInspector& info, int selectedTg, bool romLoaded) {
    info_ = info;
    selectedTg_ = selectedTg;
    romLoaded_ = romLoaded;
    repaint();
}

void AlgorithmDisplay::paint(juce::Graphics& g) {
    auto b = getLocalBounds().toFloat();

    // Recessed oscilloscope-style smoked CRT glass bay
    juce::ColourGradient bgGrad(juce::Colour(0xFF0A1013), b.getX(), b.getY(),
                                juce::Colour(0xFF060A0C), b.getX(), b.getBottom(), false);
    g.setGradientFill(bgGrad);
    g.fillRoundedRectangle(b, 5.0f);

    // Subtle oscilloscope reticle grid inside the display
    g.saveState();
    juce::Path clip;
    clip.addRoundedRectangle(b.reduced(1.5f), 4.0f);
    g.reduceClipRegion(clip);
    g.setColour(juce::Colour(0xFF1A2C32).withAlpha(0.32f));
    for (float x = b.getX() + 18.0f; x < b.getRight(); x += 18.0f)
        g.drawVerticalLine(static_cast<int>(x), b.getY() + 22.0f, b.getBottom() - 2.0f);
    for (float y = b.getY() + 34.0f; y < b.getBottom(); y += 18.0f)
        g.drawHorizontalLine(static_cast<int>(y), b.getX() + 2.0f, b.getRight() - 2.0f);
    g.restoreState();

    // Inner bezel outline
    g.setColour(juce::Colour(0xFF213138));
    g.drawRoundedRectangle(b.reduced(0.5f), 5.0f, 1.0f);

    if (!romLoaded_) {
        g.setColour(juce::Colour(0xFF546872));
        g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText("FM TOPOLOGY INSPECTOR  (LIVE SRAM)", b, juce::Justification::centred);
        return;
    }

    auto inner = b.reduced(8.0f, 4.5f);
    auto header = inner.removeFromTop(17.0f);

    // Header badge: [TG1] E.PIANO 1      ALG 05  FB 6  POLY
    auto tgPill = header.removeFromLeft(30.0f).reduced(0.0f, 1.5f);
    g.setColour(juce::Colour(0xFF133A30));
    g.fillRoundedRectangle(tgPill, 2.5f);
    g.setColour(juce::Colour(0xFF3CE0B2).withAlpha(0.7f));
    g.drawRoundedRectangle(tgPill, 2.5f, 0.8f);
    g.setColour(juce::Colour(0xFF64F8CC));
    g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
    g.drawText("TG" + juce::String(selectedTg_ + 1), tgPill, juce::Justification::centred, false);

    header.removeFromLeft(5.0f);
    g.setColour(juce::Colour(0xFFDFF4EE));
    g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
    juce::String voiceName = juce::String(info_.voiceName).trimEnd();
    g.drawText(voiceName, header.removeFromLeft(116.0f), juce::Justification::centredLeft, false);

    // Right metadata pill
    g.setColour(juce::Colour(0xFFEFAD52));
    g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
    juce::String meta = "ALG " + juce::String(info_.algorithm + 1).paddedLeft('0', 2)
                      + " | FB " + juce::String(info_.feedback)
                      + (info_.monoMode ? " | MONO" : " | POLY");
    g.drawText(meta, header, juce::Justification::centredRight, false);

    // Subtle header rule
    g.setColour(juce::Colour(0xFF1D3036));
    g.drawHorizontalLine(static_cast<int>(inner.getY() + 1), inner.getX(), inner.getRight());
    inner.removeFromTop(4.0f);

    // Left 54%: Live 6-operator Algorithm routing diagram
    // Right 46%: 6-operator ratio + segmented level meter + numeric OL
    auto diagArea = inner.removeFromLeft(inner.getWidth() * 0.54f);
    inner.removeFromLeft(5.0f);
    auto opBarsArea = inner;

    // Subtle vertical divider between diagram and operator bars
    g.setColour(juce::Colour(0xFF1A292E));
    g.drawVerticalLine(static_cast<int>(diagArea.getRight() + 2.0f), inner.getY(), inner.getBottom());

    auto layout = getAlgorithmLayout(info_.algorithm);

    // Compute screen positions for OP1..OP6
    std::array<juce::Point<float>, 7> pos{};
    float boxW = std::min(22.0f, diagArea.getWidth() / 5.4f);
    float boxH = std::min(16.0f, diagArea.getHeight() / 4.1f);
    float xSpan = diagArea.getWidth() - boxW - 18.0f;
    float ySpan = diagArea.getHeight() - boxH - 14.0f;

    for (const auto& n : layout.nodes) {
        float cx = diagArea.getX() + 7.0f + boxW * 0.5f + (n.gx / 4.0f) * xSpan;
        float cy = diagArea.getY() + 6.0f + boxH * 0.5f + (n.gy / 3.0f) * ySpan;
        pos[static_cast<size_t>(n.opNum)] = {cx, cy};
    }

    // Carrier output sum bus across bottom with soft emerald glow
    float busY = diagArea.getBottom() - 2.5f;
    g.setColour(juce::Colour(0xFF38E0AE).withAlpha(0.18f));
    g.drawLine(diagArea.getX() + 6.0f, busY, diagArea.getRight() - 6.0f, busY, 3.2f);
    g.setColour(juce::Colour(0xFF32B890));
    g.drawLine(diagArea.getX() + 6.0f, busY, diagArea.getRight() - 6.0f, busY, 1.1f);
    for (int op = 1; op <= 6; ++op) {
        if (layout.carrierMask & (1u << (op - 1))) {
            auto p = pos[static_cast<size_t>(op)];
            g.setColour(juce::Colour(0xFF3CD4A6));
            g.drawLine(p.x, p.y + boxH * 0.5f, p.x, busY, 1.2f);
            g.fillEllipse(p.x - 1.8f, busY - 1.8f, 3.6f, 3.6f);
        }
    }

    // Modulation edges with tiny downward arrowheads
    for (int e = 0; e < layout.edgeCount; ++e) {
        auto p1 = pos[static_cast<size_t>(layout.edges[static_cast<size_t>(e)].srcOp)];
        auto p2 = pos[static_cast<size_t>(layout.edges[static_cast<size_t>(e)].dstOp)];
        float x1 = p1.x, y1 = p1.y + boxH * 0.5f;
        float x2 = p2.x, y2 = p2.y - boxH * 0.5f;
        g.setColour(juce::Colour(0xFF7CA4B8));
        g.drawLine(x1, y1, x2, y2, 1.2f);
        // Tiny target dot
        g.setColour(juce::Colour(0xFFA8D4E8));
        g.fillEllipse(x2 - 1.5f, y2 - 2.2f, 3.0f, 3.0f);
    }

    // Feedback loop with amber phosphor glow when FB > 0
    if (layout.fbSrc >= 1 && layout.fbDst >= 1) {
        auto ps = pos[static_cast<size_t>(layout.fbSrc)];
        auto pd = pos[static_cast<size_t>(layout.fbDst)];
        float loopX = std::min(diagArea.getRight() - 3.0f, std::max(ps.x, pd.x) + boxW * 0.72f);
        float topY = std::max(diagArea.getY() + 1.5f, pd.y - boxH * 0.72f);
        juce::Path fbPath;
        fbPath.startNewSubPath(ps.x + boxW * 0.5f, ps.y);
        fbPath.lineTo(loopX, ps.y);
        fbPath.lineTo(loopX, topY);
        fbPath.lineTo(pd.x, topY);
        fbPath.lineTo(pd.x, pd.y - boxH * 0.5f);
        if (info_.feedback > 0) {
            g.setColour(juce::Colour(0xFFF0A642).withAlpha(0.28f));
            g.strokePath(fbPath, juce::PathStrokeType(3.0f));
            g.setColour(juce::Colour(0xFFF5B656));
            g.strokePath(fbPath, juce::PathStrokeType(1.2f));
            g.fillEllipse(pd.x - 1.5f, pd.y - boxH * 0.5f - 2.2f, 3.0f, 3.0f);
        } else {
            g.setColour(juce::Colour(0xFF354248));
            g.strokePath(fbPath, juce::PathStrokeType(1.0f));
        }
    }

    // 6 Operator tiles (Carriers: luminous jade-emerald; Modulators: crisp cool steel-amber)
    for (const auto& n : layout.nodes) {
        int opNum = n.opNum;        // 1..6
        int romIdx = 6 - opNum;     // 0=OP6 .. 5=OP1
        bool enabled = ((info_.opEnableMask >> romIdx) & 1) != 0;
        bool carrier = ((layout.carrierMask >> (opNum - 1)) & 1) != 0;
        uint8_t ol = info_.ops[static_cast<size_t>(romIdx)].ol;
        bool active = enabled && ol > 0;

        auto c = pos[static_cast<size_t>(opNum)];
        juce::Rectangle<float> r(c.x - boxW * 0.5f, c.y - boxH * 0.5f, boxW, boxH);

        if (active && carrier) {
            g.setColour(juce::Colour(0xFF38E0AE).withAlpha(0.16f));
            g.fillRoundedRectangle(r.expanded(1.5f), 3.8f);
        }

        juce::Colour fill = active
            ? (carrier ? juce::Colour(0xFF144236) : juce::Colour(0xFF18242D))
            : juce::Colour(0xFF101518);
        juce::Colour stroke = active
            ? (carrier ? juce::Colour(0xFF4BF0C0) : juce::Colour(0xFF7CA4BA))
            : juce::Colour(0xFF2D383E);

        g.setColour(fill);
        g.fillRoundedRectangle(r, 3.0f);
        g.setColour(stroke);
        g.drawRoundedRectangle(r, 3.0f, carrier ? 1.3f : 1.0f);

        g.setColour(active ? juce::Colour(0xFFF2FAF8) : juce::Colour(0xFF4D5A61));
        g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
        g.drawText(juce::String(opNum), r, juce::Justification::centred, false);
    }

    // Right side: OP1..OP6 ratio + segmented level meter + exact OL readout
    float rowH = opBarsArea.getHeight() / 6.0f;
    for (int opNum = 1; opNum <= 6; ++opNum) {
        int romIdx = 6 - opNum;
        const auto& op = info_.ops[static_cast<size_t>(romIdx)];
        bool enabled = ((info_.opEnableMask >> romIdx) & 1) != 0;
        bool carrier = ((layout.carrierMask >> (opNum - 1)) & 1) != 0;

        auto row = opBarsArea.withY(opBarsArea.getY() + static_cast<float>(opNum - 1) * rowH).withHeight(rowH - 1.0f);

        auto idBox = row.removeFromLeft(13.0f);
        g.setColour(carrier ? juce::Colour(0xFF4BF0C0) : juce::Colour(0xFF93AAB6));
        g.setFont(juce::FontOptions(8.8f, juce::Font::bold));
        g.drawText(juce::String(opNum), idBox, juce::Justification::centredLeft, false);

        auto freqBox = row.removeFromLeft(31.0f);
        juce::String fStr;
        if (op.mode == 0) {
            double ratio = (op.fc == 0 ? 0.5 : static_cast<double>(op.fc)) * (1.0 + op.ff / 100.0);
            fStr = juce::String(ratio, (ratio < 10.0) ? 2 : 1);
        } else {
            fStr = "FIX";
        }
        g.setColour(enabled ? juce::Colour(0xFFC2D4DC) : juce::Colour(0xFF48545A));
        g.setFont(juce::FontOptions(8.2f, juce::Font::plain));
        g.drawText(fStr, freqBox, juce::Justification::centredLeft, false);

        auto olBox = row.removeFromRight(18.0f);
        g.setColour(enabled ? (carrier ? juce::Colour(0xFF7BE8C6) : juce::Colour(0xFFE8B46E))
                            : juce::Colour(0xFF465258));
        g.setFont(juce::FontOptions(8.0f, juce::Font::bold));
        g.drawText(juce::String(op.ol).paddedLeft('0', 2), olBox, juce::Justification::centredRight, false);

        // Segmented 10-cell bar meter
        auto barRect = row.reduced(2.0f, 2.6f);
        constexpr int segs = 10;
        float gap = 1.2f;
        float segW = (barRect.getWidth() - gap * (segs - 1)) / static_cast<float>(segs);
        int litSegs = enabled ? static_cast<int>(std::round((op.ol / 99.0f) * segs)) : 0;
        juce::Colour onCol = carrier ? juce::Colour(0xFF3CE0B0) : juce::Colour(0xFFEA9C46);

        for (int s = 0; s < segs; ++s) {
            float sx = barRect.getX() + static_cast<float>(s) * (segW + gap);
            g.setColour(s < litSegs ? onCol : juce::Colour(0xFF152025));
            g.fillRoundedRectangle(sx, barRect.getY(), segW, barRect.getHeight(), 0.9f);
        }
    }

    // Subtle glass top sheen matching the LCD beside it
    juce::ColourGradient gloss(juce::Colours::white.withAlpha(0.055f), b.getX(), b.getY(),
                               juce::Colours::transparentWhite, b.getX() + 20.0f, b.getY() + b.getHeight() * 0.36f, false);
    g.setGradientFill(gloss);
    g.fillRoundedRectangle(b.reduced(1.5f).withHeight(b.getHeight() * 0.38f), 4.0f);
}

} // namespace tx802
