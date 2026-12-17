#include "ChassisBake.h"
#include "PanelGeometry.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace tx802::faceplate {
namespace {

struct V3 {
    float x, y, z;
};

struct RGB {
    float r, g, b;
};

V3 vnorm(V3 v) {
    const float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (len < 1.0e-6f) return { 0.0f, 0.0f, 1.0f };
    return { v.x / len, v.y / len, v.z / len };
}

RGB rgbOf(uint32_t c) {
    return { static_cast<float>((c >> 16) & 255u) / 255.0f,
             static_cast<float>((c >> 8) & 255u) / 255.0f,
             static_cast<float>(c & 255u) / 255.0f };
}

float cl01(float v) { return std::clamp(v, 0.0f, 1.0f); }

float ggxAnisoD(V3 h, float ax, float ay) {
    const float a = (h.x * h.x) / (ax * ax) + (h.y * h.y) / (ay * ay) + h.z * h.z;
    const float d = a * a;
    return 1.0f / (juce::MathConstants<float>::pi * ax * ay * std::max(d, 1.0e-8f));
}

float smithLambda(float vx, float vy, float vz, float ax, float ay) {
    const float vz2 = vz * vz;
    if (vz2 < 1.0e-8f) return 0.0f;
    const float t = (vx * vx * ax * ax + vy * vy * ay * ay) / vz2;
    return 0.5f * (-1.0f + std::sqrt(1.0f + t));
}

RGB shade(V3 n, float ao, Material mat) {
    n = vnorm(n);
    const RGB albedo = rgbOf(mat.albedo);
    const V3 keyL = vnorm({ LightRig::kKeyDir.x, LightRig::kKeyDir.y, LightRig::kKeyDir.z });
    const V3 fillL = vnorm({ LightRig::kFillDir.x, LightRig::kFillDir.y, LightRig::kFillDir.z });
    const RGB keyC = rgbOf(LightRig::kKeyColor);
    const RGB fillC = rgbOf(LightRig::kFillColor);
    const RGB ambC = rgbOf(LightRig::kAmbientColor);
    const RGB rimC = rgbOf(LightRig::kRimColor);
    const float ndk = std::max(0.0f, n.x * keyL.x + n.y * keyL.y + n.z * keyL.z);
    const float ndf = std::max(0.0f, n.x * fillL.x + n.y * fillL.y + n.z * fillL.z);
    const RGB lit {
        ambC.r * LightRig::kAmbient + keyC.r * LightRig::kKeyIntensity * ndk + fillC.r * LightRig::kFillIntensity * ndf,
        ambC.g * LightRig::kAmbient + keyC.g * LightRig::kKeyIntensity * ndk + fillC.g * LightRig::kFillIntensity * ndf,
        ambC.b * LightRig::kAmbient + keyC.b * LightRig::kKeyIntensity * ndk + fillC.b * LightRig::kFillIntensity * ndf
    };
    RGB out { albedo.r * ao * lit.r, albedo.g * ao * lit.g, albedo.b * ao * lit.b };

    const float rough2 = mat.roughness * mat.roughness;
    const float ax = std::max(rough2 * (1.0f + mat.anisotropy), 1.0e-4f);
    const float ay = std::max(rough2 * (1.0f - mat.anisotropy), 1.0e-4f);
    const RGB f0 {
        0.04f * (1.0f - mat.metalness) + albedo.r * mat.metalness,
        0.04f * (1.0f - mat.metalness) + albedo.g * mat.metalness,
        0.04f * (1.0f - mat.metalness) + albedo.b * mat.metalness
    };
    const V3 view { 0.0f, 0.0f, 1.0f };
    auto addSpec = [&](V3 l, float intensity, RGB col) {
        const float ndl = n.x * l.x + n.y * l.y + n.z * l.z;
        if (ndl <= 0.0f) return;
        const V3 h = vnorm({ l.x + view.x, l.y + view.y, l.z + view.z });
        const float ndv = std::max(n.z, 1.0e-4f);
        const float D = ggxAnisoD(h, ax, ay);
        const float G = 1.0f / ((1.0f + smithLambda(view.x, view.y, view.z, ax, ay))
                               * (1.0f + smithLambda(l.x, l.y, l.z, ax, ay)));
        const float fres = std::pow(1.0f - std::max(h.z, 0.0f), 5.0f);
        const float scale = D * G / std::max(4.0f * ndv, 1.0e-4f) * intensity;
        out.r += (f0.r + (1.0f - f0.r) * fres) * col.r * scale;
        out.g += (f0.g + (1.0f - f0.g) * fres) * col.g * scale;
        out.b += (f0.b + (1.0f - f0.b) * fres) * col.b * scale;
    };
    addSpec(keyL, LightRig::kKeyIntensity, keyC);
    addSpec(fillL, LightRig::kFillIntensity, fillC);
    if (n.y < LightRig::kRimNormalY) {
        out.r += rimC.r * LightRig::kRim;
        out.g += rimC.g * LightRig::kRim;
        out.b += rimC.b * LightRig::kRim;
    }
    return { cl01(out.r), cl01(out.g), cl01(out.b) };
}

void writePx(juce::Image::BitmapData& bits, int x, int y, RGB c) {
    bits.setPixelColour(x, y, juce::Colour::fromFloatRGBA(c.r, c.g, c.b, 1.0f));
}

V3 brush(V3 n, int y) {
    if ((y & 1) == 0)
        n.y += ((y & 2) == 0) ? 0.04f : -0.04f;
    return vnorm(n);
}

struct Disc {
    int cx, cy, r;
    int left, top, right, bottom;
};

bool inRect(int x, int y, juce::Rectangle<int> r) {
    return r.contains(x, y);
}

} // namespace

const juce::Image& ChassisBake::litChassis(int widthPx, int heightPx) {
    if (chassis_.isValid() && bakedW_ == widthPx && bakedH_ == heightPx)
        return chassis_;

    chassis_ = juce::Image(juce::Image::ARGB, std::max(1, widthPx), std::max(1, heightPx), true);
    bakedW_ = widthPx;
    bakedH_ = heightPx;
    ++bakeCount_;

    const auto paint = material(MaterialId::ChassisPaint);
    const auto screwMat = material(MaterialId::ScrewMetal);
    const auto nickel = material(MaterialId::PhonesNickel);
    const auto card = material(MaterialId::CardStock);

    std::vector<juce::Rectangle<int>> keys;
    keys.reserve(32);
    for (int i = 0; i < static_cast<int>(PanelKey::Count); ++i)
        keys.push_back(panelKeyPx(static_cast<PanelKey>(i)));

    const auto bezel = silkPx(SilkId::LcdBezel);
    const auto phones = silkPx(SilkId::PhonesBushing);
    const auto tabL = silkPx(SilkId::GuideTabLeft);
    const auto tabR = silkPx(SilkId::GuideTabRight);

    auto slot = [](float xMm, float yMm) {
        const int cx = static_cast<int>(std::lround(static_cast<double>(xMm) * 3.0));
        const int cy = static_cast<int>(std::lround(static_cast<double>(yMm) * 3.0));
        const int w = static_cast<int>(std::lround(7.0 * 3.0));
        const int h = static_cast<int>(std::lround(12.0 * 3.0));
        Disc d;
        d.cx = cx;
        d.cy = cy;
        d.r = static_cast<int>(std::lround(2.2 * 3.0));
        d.left = cx - w / 2;
        d.top = cy - h / 2;
        d.right = d.left + w;
        d.bottom = d.top + h;
        return d;
    };
    const Disc screws[4] = {
        slot(10.0f, 18.0f), slot(10.0f, 70.9f), slot(470.0f, 18.0f), slot(470.0f, 70.9f)
    };

    juce::Image::BitmapData bits(chassis_, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < heightPx; ++y) {
        for (int x = 0; x < widthPx; ++x) {
            Material mat = paint;
            V3 n { 0.0f, 0.0f, 1.0f };
            float ao = 1.0f;

            const Disc* hitScrew = nullptr;
            bool inSlot = false;
            for (const auto& s : screws) {
                if (x >= s.left && x < s.right && y >= s.top && y < s.bottom) {
                    inSlot = true;
                    const int dx = x - s.cx;
                    const int dy = y - s.cy;
                    if (dx * dx + dy * dy <= s.r * s.r) hitScrew = &s;
                }
            }

            if (hitScrew != nullptr) {
                mat = screwMat;
                const float dx = static_cast<float>(x - hitScrew->cx);
                const float dy = static_cast<float>(y - hitScrew->cy);
                const float dist = std::sqrt(dx * dx + dy * dy);
                const float radial = 0.35f * (hitScrew->r > 0 ? dist / static_cast<float>(hitScrew->r) : 0.0f);
                if (dist > 0.5f)
                    n = { -dx / dist * radial, -dy / dist * radial, 1.0f };
                ao = 0.9f;
            } else if (inSlot) {
                ao = 0.40f;
            } else if (phones.contains(x, y)) {
                mat = nickel;
                const float dx = static_cast<float>(x) - phones.getCentreX();
                const float dy = static_cast<float>(y) - phones.getCentreY();
                const float dist = std::sqrt(dx * dx + dy * dy);
                const float radius = std::max(1.0f, phones.getWidth() * 0.5f);
                const float radial = 0.22f * std::min(dist / radius, 1.0f);
                if (dist > 0.5f)
                    n = { dx / dist * radial, dy / dist * radial, 1.0f };
            } else if (inRect(x, y, tabL) || inRect(x, y, tabR)) {
                mat = card;
            } else {
                for (const auto& key : keys) {
                    if (!key.contains(x, y)) continue;
                    const int edge = std::min(std::min(x - key.getX(), key.getRight() - 1 - x),
                                               std::min(y - key.getY(), key.getBottom() - 1 - y));
                    if (edge < 2) {
                        const float dx = key.getCentreX() - static_cast<float>(x);
                        const float dy = key.getCentreY() - static_cast<float>(y);
                        const float dist = std::sqrt(dx * dx + dy * dy);
                        const float amt = 0.45f * (1.0f - static_cast<float>(edge) / 2.0f);
                        if (dist > 0.5f)
                            n = { dx / dist * amt, dy / dist * amt, 1.0f };
                    }
                    if (key.reduced(1).contains(x, y))
                        ao = 0.72f;
                    if (key.getRight() - x <= 3 || key.getBottom() - y <= 3)
                        ao = 0.55f;
                    break;
                }
                if (bezel.contains(x, y)) {
                    const int edge = std::min(std::min(x - bezel.getX(), bezel.getRight() - 1 - x),
                                               std::min(y - bezel.getY(), bezel.getBottom() - 1 - y));
                    if (edge < 3 && n.x == 0.0f && n.y == 0.0f) {
                        const float dx = static_cast<float>(x) - bezel.getCentreX();
                        const float dy = static_cast<float>(y) - bezel.getCentreY();
                        const float dist = std::sqrt(dx * dx + dy * dy);
                        const float amt = 0.35f * (1.0f - static_cast<float>(edge) / 3.0f);
                        if (dist > 0.5f)
                            n = { dx / dist * amt, dy / dist * amt, 1.0f };
                    }
                } else if (x >= bezel.getX() && x < bezel.getRight()
                           && y >= bezel.getBottom() && y < bezel.getBottom() + 6) {
                    ao = std::min(ao, 0.72f);
                }
            }

            writePx(bits, x, y, shade(brush(n, y), ao, mat));
        }
    }
    return chassis_;
}

const juce::Image& ChassisBake::keyCap(int state) {
    state = std::clamp(state, 0, 2);
    if (caps_[state].isValid())
        return caps_[state];

    juce::Image img(juce::Image::ARGB, 64, 48, true);
    const auto absMat = material(MaterialId::ButtonAbs);
    {
    juce::Image::BitmapData bits(img, juce::Image::BitmapData::writeOnly);
    const juce::Rectangle<int> cap(4, 3, 56, 42);
    for (int y = 0; y < 48; ++y) {
        for (int x = 0; x < 64; ++x) {
            V3 n { 0.0f, 0.0f, 1.0f };
            float ao = 0.55f;
            if (cap.contains(x, y)) {
                ao = 1.0f;
                const int edge = std::min(std::min(x - cap.getX(), cap.getRight() - 1 - x),
                                           std::min(y - cap.getY(), cap.getBottom() - 1 - y));
                if (edge < 2) {
                    const float dx = cap.getCentreX() - static_cast<float>(x);
                    const float dy = cap.getCentreY() - static_cast<float>(y);
                    const float dist = std::sqrt(dx * dx + dy * dy);
                    const float amt = 0.28f * (1.0f - static_cast<float>(std::max(edge, 0)) / 2.0f);
                    if (dist > 0.5f)
                        n = { dx / dist * amt, dy / dist * amt, 1.0f };
                }
            }
            RGB c = shade(brush(n, y), ao, cap.contains(x, y) ? absMat : material(MaterialId::ChassisPaint));
            if (cap.contains(x, y) && y == cap.getY()) {
                if (state == 1) {
                    c.r = cl01(c.r + 0.06f);
                    c.g = cl01(c.g + 0.06f);
                    c.b = cl01(c.b + 0.06f);
                } else if (state == 2) {
                    c.r = cl01(c.r * 0.70f);
                    c.g = cl01(c.g * 0.70f);
                    c.b = cl01(c.b * 0.70f);
                }
            }
            if (state == 2 && cap.contains(x, y)) {
                c.r = cl01(c.r * 0.90f);
                c.g = cl01(c.g * 0.90f);
                c.b = cl01(c.b * 0.90f);
            }
            writePx(bits, x, y, c);
        }
    }
    }
    caps_[state] = std::move(img);
    return caps_[state];
}

} // namespace tx802::faceplate
