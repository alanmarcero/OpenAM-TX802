#include "ChassisBake.h"
#include "PanelGeometry.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace tx802::faceplate {
namespace {

struct Rgb {
    float r;
    float g;
    float b;
};

struct V3 {
    float x;
    float y;
    float z;
};

struct Light {
    V3 dir;
    float intensity;
    Rgb color;
};

struct Rig {
    Light key;
    Light fill;
    Rgb ambient;
    Rgb rim;
};

float dot(V3 a, V3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

V3 cross(V3 a, V3 b) {
    return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}

V3 normalize(V3 v) {
    const float len = std::sqrt(dot(v, v));
    if (len < 1.0e-8f) return { 0.0f, 0.0f, 1.0f };
    return { v.x / len, v.y / len, v.z / len };
}

Rgb unpack(uint32_t c) {
    return { static_cast<float>((c >> 16) & 255u) / 255.0f,
             static_cast<float>((c >> 8) & 255u) / 255.0f,
             static_cast<float>(c & 255u) / 255.0f };
}

Rig makeRig() {
    Rig rig;
    rig.key.dir = normalize({ LightRig::kKeyDir.x, LightRig::kKeyDir.y, LightRig::kKeyDir.z });
    rig.key.intensity = LightRig::kKeyIntensity;
    rig.key.color = unpack(LightRig::kKeyColor);
    rig.fill.dir = normalize({ LightRig::kFillDir.x, LightRig::kFillDir.y, LightRig::kFillDir.z });
    rig.fill.intensity = LightRig::kFillIntensity;
    rig.fill.color = unpack(LightRig::kFillColor);
    rig.ambient = unpack(LightRig::kAmbientColor);
    rig.rim = unpack(LightRig::kRimColor);
    return rig;
}

Rgb shade(const Material& mat, V3 n, float ao, const Rig& rig) {
    n = normalize(n);
    const float rough2 = mat.roughness * mat.roughness;
    const float ax = std::max(1.0e-3f, rough2 * (1.0f + mat.anisotropy));
    const float ay = std::max(1.0e-3f, rough2 * (1.0f - mat.anisotropy));
    const Rgb albedo = unpack(mat.albedo);
    const float metal = std::clamp(mat.metalness, 0.0f, 1.0f);
    const Rgb f0 {
        0.04f + (albedo.r - 0.04f) * metal,
        0.04f + (albedo.g - 0.04f) * metal,
        0.04f + (albedo.b - 0.04f) * metal
    };
    const float ndlKey = std::max(0.0f, dot(n, rig.key.dir));
    const float ndlFill = std::max(0.0f, dot(n, rig.fill.dir));
    const float kd = ao * (1.0f - metal);
    Rgb out {
        albedo.r * kd * (rig.ambient.r * LightRig::kAmbient
                         + rig.key.color.r * LightRig::kKeyIntensity * ndlKey
                         + rig.fill.color.r * LightRig::kFillIntensity * ndlFill),
        albedo.g * kd * (rig.ambient.g * LightRig::kAmbient
                         + rig.key.color.g * LightRig::kKeyIntensity * ndlKey
                         + rig.fill.color.g * LightRig::kFillIntensity * ndlFill),
        albedo.b * kd * (rig.ambient.b * LightRig::kAmbient
                         + rig.key.color.b * LightRig::kKeyIntensity * ndlKey
                         + rig.fill.color.b * LightRig::kFillIntensity * ndlFill)
    };

    V3 t { 1.0f, 0.0f, 0.0f };
    const float along = dot(n, t);
    t.x -= n.x * along;
    t.y -= n.y * along;
    t.z -= n.z * along;
    t = normalize(t);
    const V3 b = cross(n, t);
    const float noV = std::max(n.z, 0.0f);

    auto addSpec = [&](const Light& light, float noL) {
        if (noL <= 0.0f || noV <= 1.0e-4f) return;
        const V3 h = normalize({ light.dir.x, light.dir.y, light.dir.z + 1.0f });
        const float noH = std::max(0.0f, dot(n, h));
        const float toH = dot(t, h);
        const float boH = dot(b, h);
        const float horiz = (toH / ax) * (toH / ax) + (boH / ay) * (boH / ay) + noH * noH;
        const float D = 1.0f / (3.14159265f * ax * ay * horiz * horiz);
        const float lambdaV = noL * std::sqrt(ax * ax * t.z * t.z + ay * ay * b.z * b.z + noV * noV);
        const float toL = dot(t, light.dir);
        const float boL = dot(b, light.dir);
        const float lambdaL = noV * std::sqrt(ax * ax * toL * toL + ay * ay * boL * boL + noL * noL);
        const float vis = 0.5f / std::max(1.0e-4f, lambdaV + lambdaL);
        const float voH = std::clamp(h.z, 0.0f, 1.0f);
        const float fall = 1.0f - voH;
        const float fall2 = fall * fall;
        const float fc = fall2 * fall2 * fall;
        const float weight = D * vis * noL * light.intensity;
        out.r += (f0.r + (1.0f - f0.r) * fc) * light.color.r * weight;
        out.g += (f0.g + (1.0f - f0.g) * fc) * light.color.g * weight;
        out.b += (f0.b + (1.0f - f0.b) * fc) * light.color.b * weight;
    };
    addSpec(rig.key, ndlKey);
    addSpec(rig.fill, ndlFill);

    if (n.y < LightRig::kRimNormalY) {
        out.r += rig.rim.r * LightRig::kRim;
        out.g += rig.rim.g * LightRig::kRim;
        out.b += rig.rim.b * LightRig::kRim;
    }
    return { std::clamp(out.r, 0.0f, 1.0f), std::clamp(out.g, 0.0f, 1.0f), std::clamp(out.b, 0.0f, 1.0f) };
}

float edgeDistance(juce::Rectangle<float> r, float lx, float ly, int& side) {
    const float left = lx - r.getX();
    const float right = r.getRight() - lx;
    const float top = ly - r.getY();
    const float bottom = r.getBottom() - ly;
    side = 0;
    float edge = left;
    if (right < edge) { edge = right; side = 1; }
    if (top < edge) { edge = top; side = 2; }
    if (bottom < edge) { edge = bottom; side = 3; }
    return edge;
}

V3 tilt(int side, float slope, bool outward) {
    float dx = 0.0f;
    float dy = 0.0f;
    if (side == 0) dx = outward ? -1.0f : 1.0f;
    else if (side == 1) dx = outward ? 1.0f : -1.0f;
    else if (side == 2) dy = outward ? -1.0f : 1.0f;
    else dy = outward ? 1.0f : -1.0f;
    return normalize({ dx * slope, dy * slope, 1.0f });
}

struct Screw {
    float cx;
    float cy;
};

struct PlateGeo {
    Material paint;
    Material screw;
    Material nickel;
    Material card;
    juce::Rectangle<float> bezel;
    juce::Rectangle<float> phones;
    juce::Rectangle<float> tabL;
    juce::Rectangle<float> tabR;
    std::vector<juce::Rectangle<float>> holes;
    Screw screws[4];
    float slotW;
    float slotH;
    float headR;
};

PlateGeo makeGeo() {
    PlateGeo g;
    g.paint = material(MaterialId::ChassisPaint);
    g.screw = material(MaterialId::ScrewMetal);
    g.nickel = material(MaterialId::PhonesNickel);
    g.card = material(MaterialId::CardStock);
    g.bezel = silkPx(SilkId::LcdBezel).toFloat();
    g.phones = silkPx(SilkId::PhonesBushing).toFloat();
    g.tabL = silkPx(SilkId::GuideTabLeft).toFloat();
    g.tabR = silkPx(SilkId::GuideTabRight).toFloat();
    g.holes.reserve(static_cast<size_t>(PanelKey::Count) + 2);
    for (int i = 0; i < static_cast<int>(PanelKey::Count); ++i)
        g.holes.push_back(panelKeyPx(static_cast<PanelKey>(i)).toFloat().reduced(1.0f));
    g.holes.push_back(silkPx(SilkId::PowerCap).toFloat().reduced(1.0f));
    g.holes.push_back(silkPx(SilkId::CartridgeWell).toFloat().reduced(1.0f));
    const float ys[2] = { 18.0f, 70.9f };
    const float xs[2] = { 10.0f, 470.0f };
    int n = 0;
    for (float x : xs)
        for (float y : ys)
            g.screws[n++] = { x * 3.0f, y * 3.0f };
    g.slotW = 7.0f * 3.0f;
    g.slotH = 12.0f * 3.0f;
    g.headR = 3.0f * 3.0f;
    return g;
}

void samplePlate(const PlateGeo& geo, float lx, float ly, Material& mat, V3& n, float& ao) {
    mat = geo.paint;
    n = { 0.0f, 0.0f, 1.0f };
    ao = 1.0f;

    if (geo.bezel.contains(lx, ly)) {
        int side = 0;
        if (edgeDistance(geo.bezel, lx, ly, side) < 3.0f)
            n = tilt(side, 0.35f, true);
    }
    if (lx >= geo.bezel.getX() && lx < geo.bezel.getRight()
        && ly >= geo.bezel.getBottom() && ly < geo.bezel.getBottom() + 6.0f)
        ao = 0.72f;

    for (const auto& hole : geo.holes) {
        if (!hole.contains(lx, ly)) continue;
        const float right = hole.getRight() - lx;
        const float bottom = hole.getBottom() - ly;
        int side = 0;
        if (edgeDistance(hole, lx, ly, side) < 2.0f)
            n = tilt(side, 0.45f, false);
        if (bottom < 3.0f || right < 3.0f)
            ao = std::min(ao, 0.55f);
    }

    if (geo.tabL.contains(lx, ly) || geo.tabR.contains(lx, ly)) {
        mat = geo.card;
        n = { 0.0f, 0.0f, 1.0f };
        ao = 1.0f;
    }

    const float pdx = lx - geo.phones.getCentreX();
    const float pdy = ly - geo.phones.getCentreY();
    const float rx = geo.phones.getWidth() * 0.5f;
    const float ry = geo.phones.getHeight() * 0.5f;
    if (rx > 1.0f && ry > 1.0f) {
        const float nx = pdx / rx;
        const float ny = pdy / ry;
        const float ell = nx * nx + ny * ny;
        if (ell <= 1.0f) {
            if (ell <= 0.20f) {
                mat = geo.paint;
                n = { 0.0f, 0.0f, 1.0f };
                ao = 0.40f;
            } else {
                mat = geo.nickel;
                n = normalize({ nx * 0.35f, ny * 0.35f, 1.0f });
                ao = 1.0f;
            }
        }
    }

    for (const auto& screw : geo.screws) {
        const float dx = lx - screw.cx;
        const float dy = ly - screw.cy;
        if (std::abs(dx) > geo.slotW * 0.5f || std::abs(dy) > geo.slotH * 0.5f) continue;
        const float dist = std::sqrt(dx * dx + dy * dy);
        if (dist <= geo.headR && geo.headR > 0.0f) {
            mat = geo.screw;
            const float u = dx / geo.headR;
            const float v = dy / geo.headR;
            n = normalize({ u * 0.35f, v * 0.35f, 1.0f });
            ao = 1.0f;
        } else {
            mat = geo.paint;
            n = { 0.0f, 0.0f, 1.0f };
            ao = 0.40f;
        }
    }
}

void paintLit(juce::Image& image) {
    const int w = image.getWidth();
    const int h = image.getHeight();
    const PlateGeo geo = makeGeo();
    const Rig rig = makeRig();
    juce::Image::BitmapData bits(image, juce::Image::BitmapData::readWrite);
    for (int y = 0; y < h; ++y) {
        const float ly = (static_cast<float>(y) + 0.5f) * static_cast<float>(kRackPxH) / static_cast<float>(h);
        for (int x = 0; x < w; ++x) {
            const float lx = (static_cast<float>(x) + 0.5f) * static_cast<float>(kRackPxW) / static_cast<float>(w);
            Material mat;
            V3 n;
            float ao = 1.0f;
            samplePlate(geo, lx, ly, mat, n, ao);
            n.y += (y & 1) == 0 ? 0.04f : -0.04f;
            const Rgb c = shade(mat, n, ao, rig);
            bits.setPixelColour(x, y, juce::Colour::fromFloatRGBA(c.r, c.g, c.b, 1.0f));
        }
    }
}

} // namespace

const juce::Image& ChassisBake::litChassis(int widthPx, int heightPx) {
    if (chassis_.isValid() && bakedW_ == widthPx && bakedH_ == heightPx)
        return chassis_;

    const int w = std::max(1, widthPx);
    const int h = std::max(1, heightPx);
    chassis_ = juce::Image(juce::Image::ARGB, w, h, true);
    bakedW_ = widthPx;
    bakedH_ = heightPx;
    ++bakeCount_;
    paintLit(chassis_);
    return chassis_;
}

const juce::Image& ChassisBake::keyCap(int state) {
    state = std::clamp(state, 0, 2);
    if (caps_[state].isValid())
        return caps_[state];

    const Material abs = material(MaterialId::ButtonAbs);
    const Rig rig = makeRig();
    juce::Image img(juce::Image::ARGB, 64, 48, true);
    juce::Image::BitmapData bits(img, juce::Image::BitmapData::readWrite);
    for (int y = 3; y < 43; ++y) {
        for (int x = 4; x < 60; ++x) {
            Rgb c = shade(abs, { 0.0f, 0.0f, 1.0f }, 1.0f, rig);
            if (y == 3 && state == 2) {
                c.r *= 0.75f;
                c.g *= 0.75f;
                c.b *= 0.75f;
            } else if (y == 3 && state == 1) {
                c.r = std::min(1.0f, c.r + 0.06f);
                c.g = std::min(1.0f, c.g + 0.06f);
                c.b = std::min(1.0f, c.b + 0.06f);
            }
            bits.setPixelColour(x, y, juce::Colour::fromFloatRGBA(c.r, c.g, c.b, 1.0f));
        }
    }
    caps_[state] = std::move(img);
    return caps_[state];
}

} // namespace tx802::faceplate
