#include "BloomPass.h"
#include "PanelGeometry.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <vector>

namespace tx802::faceplate {
namespace {

juce::PixelARGB* pixelAt(juce::Image::BitmapData& bits, int x, int y) {
    return reinterpret_cast<juce::PixelARGB*>(bits.getLinePointer(y) + static_cast<size_t>(x) * static_cast<size_t>(bits.pixelStride));
}

const juce::PixelARGB* pixelAt(const juce::Image::BitmapData& bits, int x, int y) {
    return reinterpret_cast<const juce::PixelARGB*>(bits.getLinePointer(y) + static_cast<size_t>(x) * static_cast<size_t>(bits.pixelStride));
}

uint8_t satAdd(int a, int b) {
    return static_cast<uint8_t>(std::min(255, a + b));
}

} // namespace

struct BloomPass::Renderer : public juce::OpenGLRenderer {
    explicit Renderer(BloomPass& owner) : owner_(owner) {}

    void newOpenGLContextCreated() override {
        static const char* vertex = R"(
            attribute vec2 position;
            attribute vec2 texCoordIn;
            varying vec2 uv;
            void main() {
                uv = texCoordIn;
                gl_Position = vec4(position, 0.0, 1.0);
            }
        )";
        static const char* fragment = R"(
            varying vec2 uv;
            uniform sampler2D tex;
            uniform vec2 texel;
            uniform float off;
            uniform float centerW;
            void main() {
                vec2 o = texel * off;
                float nW = (1.0 - centerW) * 0.25;
                vec4 c = texture2D(tex, uv) * centerW;
                c += texture2D(tex, uv + vec2( o.x,  o.y)) * nW;
                c += texture2D(tex, uv + vec2(-o.x,  o.y)) * nW;
                c += texture2D(tex, uv + vec2( o.x, -o.y)) * nW;
                c += texture2D(tex, uv + vec2(-o.x, -o.y)) * nW;
                gl_FragColor = c;
            }
        )";
        auto* ctx = juce::OpenGLContext::getCurrentContext();
        if (ctx == nullptr) return;
        shader_ = std::make_unique<juce::OpenGLShaderProgram>(*ctx);
        if (!shader_->addVertexShader(vertex) || !shader_->addFragmentShader(fragment) || !shader_->link())
            shader_.reset();
    }

    void renderOpenGL() override {
        auto* ctx = juce::OpenGLContext::getCurrentContext();
        if (ctx == nullptr) return;
        juce::OpenGLHelpers::clear(juce::Colours::transparentBlack);
        if (shader_ == nullptr) return;
        juce::Image job;
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            job = pending_;
            pending_ = {};
        }
        if (!job.isValid())
            return;
        if (blurToImage(job)) {
            const std::lock_guard<std::mutex> lock(mutex_);
            result_ = job;
            owner_.readbackOnce_.store(true);
            succeeded_ = true;
        }
    }

    void openGLContextClosing() override { shader_.reset(); }

    void submit(const juce::Image& image) {
        const std::lock_guard<std::mutex> lock(mutex_);
        pending_ = image;
        succeeded_ = false;
        result_ = {};
    }

    bool takeResult(juce::Image& image) {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (!succeeded_ || !result_.isValid()) return false;
        image = result_;
        return true;
    }

    BloomPass& owner_;
    std::unique_ptr<juce::OpenGLShaderProgram> shader_;
    std::mutex mutex_;
    juce::Image pending_;
    juce::Image result_;
    bool succeeded_ = false;

    bool blurToImage(juce::Image& image) {
        auto* ctx = juce::OpenGLContext::getCurrentContext();
        if (ctx == nullptr || shader_ == nullptr) return false;
        const int w = image.getWidth();
        const int h = image.getHeight();
        juce::OpenGLFrameBuffer a, b;
        if (!a.initialise(*ctx, image) || !b.initialise(*ctx, w, h)) return false;
        juce::OpenGLFrameBuffer* src = &a;
        juce::OpenGLFrameBuffer* dst = &b;
        for (int pass = 0; pass < BloomParams::kIterations; ++pass) {
            if (!dst->makeCurrentRenderingTarget()) return false;
            shader_->use();
            const GLuint tex = src->getTextureID();
            juce::gl::glBindTexture(juce::gl::GL_TEXTURE_2D, tex);
            shader_->setUniform("texel", 1.0f / static_cast<float>(std::max(1, w)), 1.0f / static_cast<float>(std::max(1, h)));
            shader_->setUniform("off", static_cast<float>(BloomParams::kKawaseOffset[pass]));
            shader_->setUniform("centerW", pass == BloomParams::kIterations - 1 ? (1.4f / 5.4f) : 0.2f);
            shader_->setUniform("tex", 0);
            const float verts[] = {
                -1.0f, -1.0f, 0.0f, 0.0f,
                 1.0f, -1.0f, 1.0f, 0.0f,
                -1.0f,  1.0f, 0.0f, 1.0f,
                 1.0f,  1.0f, 1.0f, 1.0f
            };
            GLuint vao = 0;
            GLuint vbo = 0;
            juce::gl::glGenVertexArrays(1, &vao);
            juce::gl::glGenBuffers(1, &vbo);
            juce::gl::glBindVertexArray(vao);
            juce::gl::glBindBuffer(juce::gl::GL_ARRAY_BUFFER, vbo);
            juce::gl::glBufferData(juce::gl::GL_ARRAY_BUFFER, sizeof(verts), verts, juce::gl::GL_STREAM_DRAW);
            const auto pos = juce::gl::glGetAttribLocation(shader_->getProgramID(), "position");
            const auto uv = juce::gl::glGetAttribLocation(shader_->getProgramID(), "texCoordIn");
            if (pos >= 0) {
                juce::gl::glEnableVertexAttribArray(static_cast<GLuint>(pos));
                juce::gl::glVertexAttribPointer(static_cast<GLuint>(pos), 2, juce::gl::GL_FLOAT, juce::gl::GL_FALSE, 16, nullptr);
            }
            if (uv >= 0) {
                juce::gl::glEnableVertexAttribArray(static_cast<GLuint>(uv));
                juce::gl::glVertexAttribPointer(static_cast<GLuint>(uv), 2, juce::gl::GL_FLOAT, juce::gl::GL_FALSE, 16, reinterpret_cast<void*>(sizeof(float) * 2));
            }
            juce::gl::glDrawArrays(juce::gl::GL_TRIANGLE_STRIP, 0, 4);
            juce::gl::glDeleteBuffers(1, &vbo);
            juce::gl::glDeleteVertexArrays(1, &vao);
            dst->releaseAsRenderingTarget();
            std::swap(src, dst);
        }
        juce::Image out(juce::Image::ARGB, w, h, false);
        juce::Image::BitmapData bits(out, juce::Image::BitmapData::writeOnly);
        juce::HeapBlock<juce::PixelARGB> raw(static_cast<size_t>(w * h));
        if (!src->readPixels(raw, juce::Rectangle<int>(0, 0, w, h), juce::OpenGLFrameBuffer::RowOrder::fromTopDown))
            return false;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                *pixelAt(bits, x, y) = raw[static_cast<size_t>(y * w + x)];
        image = out;
        return true;
    }
};

BloomPass::BloomPass() = default;

BloomPass::~BloomPass() {
    context_.detach();
    renderer_.reset();
}

juce::Image BloomPass::makeEmissive(const FaceplateView& view, int targetW, int targetH) {
    const int safeW = std::max(1, targetW);
    const int safeH = std::max(1, targetH);
    const int w = std::min(safeW, BloomParams::kMaxWidthPx);
    const int h = std::max(1, static_cast<int>(std::lround(static_cast<double>(safeH) * static_cast<double>(w) / static_cast<double>(safeW))));
    juce::Image img(juce::Image::ARGB, w, h, true);
    const bool lcd = view.romLoaded && view.displayOn;
    bool anyLed = false;
    for (bool on : view.tgLedOn) anyLed = anyLed || on;
    if (!lcd && !anyLed) return img;

    const float sx = static_cast<float>(w) / static_cast<float>(kRackPxW);
    const float sy = static_cast<float>(h) / static_cast<float>(kRackPxH);
    juce::Graphics g(img);
    auto scaled = [&](juce::Rectangle<int> r) {
        return juce::Rectangle<float>(static_cast<float>(r.getX()) * sx,
                                      static_cast<float>(r.getY()) * sy,
                                      static_cast<float>(r.getWidth()) * sx,
                                      static_cast<float>(r.getHeight()) * sy);
    };
    auto emit = [](juce::Colour c, float gain) {
        const float peak = std::max(0.01f, std::max(c.getFloatRed(), std::max(c.getFloatGreen(), c.getFloatBlue())));
        const float s = gain / peak;
        return juce::Colour::fromFloatRGBA(std::min(1.0f, c.getFloatRed() * s),
                                           std::min(1.0f, c.getFloatGreen() * s),
                                           std::min(1.0f, c.getFloatBlue() * s),
                                           1.0f);
    };
    if (lcd) {
        g.setColour(emit(juce::Colour(kLcdCenter), BloomParams::kLcdGain));
        g.fillRect(scaled(silkPx(SilkId::LcdGlass)));
    }
    if (anyLed) {
        g.setColour(emit(juce::Colour(kLedOn), BloomParams::kLedGain));
        for (int i = 0; i < 8; ++i)
            if (view.tgLedOn[static_cast<size_t>(i)])
                g.fillRect(scaled(tgLedPx(i)));
    }
    return img;
}

void BloomPass::kawaseCpu(juce::Image& image) {
    if (!image.isValid() || image.getWidth() < 1 || image.getHeight() < 1) return;
    const int w = image.getWidth();
    const int h = image.getHeight();
    const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
    std::vector<float> bufA(n * 4);
    std::vector<float> bufB(n * 4);
    {
        juce::Image::BitmapData in(image, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const auto* p = in.getLinePointer(y) + static_cast<size_t>(x) * static_cast<size_t>(in.pixelStride);
                float* d = bufA.data() + (static_cast<size_t>(y * w + x) * 4);
                d[0] = p[0];
                d[1] = p[1];
                d[2] = p[2];
                d[3] = p[3];
            }
        }
    }

    // Offsets 1, 2, 4, 8 on a 960-wide mask die out before 10 px past the bezel,
    // so that mask is box-downsampled once first. Smaller images stay full resolution.
    const int maxOffset = BloomParams::kKawaseOffset[BloomParams::kIterations - 1];
    const bool half = w >= maxOffset * 8 && h >= maxOffset * 8;
    const int bw = half ? w / 2 : w;
    const int bh = half ? h / 2 : h;
    std::vector<float> smallA;
    std::vector<float> smallB;
    float* src = bufA.data();
    float* dst = bufB.data();
    if (half) {
        smallA.resize(static_cast<size_t>(bw * bh) * 4);
        smallB.resize(smallA.size());
        for (int y = 0; y < bh; ++y) {
            for (int x = 0; x < bw; ++x) {
                float acc[4] = {};
                for (int dy = 0; dy < 2; ++dy) {
                    for (int dx = 0; dx < 2; ++dx) {
                        const float* p = bufA.data() + (static_cast<size_t>((y * 2 + dy) * w + (x * 2 + dx)) * 4);
                        acc[0] += p[0];
                        acc[1] += p[1];
                        acc[2] += p[2];
                        acc[3] += p[3];
                    }
                }
                float* o = smallA.data() + (static_cast<size_t>(y * bw + x) * 4);
                o[0] = acc[0] * 0.25f;
                o[1] = acc[1] * 0.25f;
                o[2] = acc[2] * 0.25f;
                o[3] = acc[3] * 0.25f;
            }
        }
        src = smallA.data();
        dst = smallB.data();
    }

    for (int pass = 0; pass < BloomParams::kIterations; ++pass) {
        const int offset = BloomParams::kKawaseOffset[pass];
        // Average the five taps. The last pass keeps a slightly higher center
        // weight so one lamp still has a peak after the halo has spread.
        const float centerW = pass == BloomParams::kIterations - 1 ? 1.4f : 1.0f;
        const float div = centerW + 4.0f;
        const int taps[4][2] = { { -offset, -offset }, { offset, -offset }, { -offset, offset }, { offset, offset } };
        for (int y = 0; y < bh; ++y) {
            for (int x = 0; x < bw; ++x) {
                const float* c = src + (static_cast<size_t>(y * bw + x) * 4);
                float acc[4] = { c[0] * centerW, c[1] * centerW, c[2] * centerW, c[3] * centerW };
                for (const auto& tap : taps) {
                    const int sx = std::clamp(x + tap[0], 0, bw - 1);
                    const int sy = std::clamp(y + tap[1], 0, bh - 1);
                    const float* p = src + (static_cast<size_t>(sy * bw + sx) * 4);
                    acc[0] += p[0];
                    acc[1] += p[1];
                    acc[2] += p[2];
                    acc[3] += p[3];
                }
                float* o = dst + (static_cast<size_t>(y * bw + x) * 4);
                o[0] = acc[0] / div;
                o[1] = acc[1] / div;
                o[2] = acc[2] / div;
                o[3] = acc[3] / div;
            }
        }
        std::swap(src, dst);
    }

    auto at = [&](int x, int y, int c) {
        x = std::clamp(x, 0, bw - 1);
        y = std::clamp(y, 0, bh - 1);
        return src[(static_cast<size_t>(y * bw + x) * 4) + static_cast<size_t>(c)];
    };
    juce::Image::BitmapData out(image, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            auto* o = out.getLinePointer(y) + static_cast<size_t>(x) * static_cast<size_t>(out.pixelStride);
            for (int c = 0; c < 3; ++c) {
                float v = at(x, y, c);
                if (half) {
                    const float fx = (static_cast<float>(x) + 0.5f) * static_cast<float>(bw) / static_cast<float>(w) - 0.5f;
                    const float fy = (static_cast<float>(y) + 0.5f) * static_cast<float>(bh) / static_cast<float>(h) - 0.5f;
                    const int x0 = static_cast<int>(std::floor(fx));
                    const int y0 = static_cast<int>(std::floor(fy));
                    const float tx = fx - static_cast<float>(x0);
                    const float ty = fy - static_cast<float>(y0);
                    const float v00 = at(x0, y0, c);
                    const float v10 = at(x0 + 1, y0, c);
                    const float v01 = at(x0, y0 + 1, c);
                    const float v11 = at(x0 + 1, y0 + 1, c);
                    v = (v00 * (1.0f - tx) + v10 * tx) * (1.0f - ty)
                        + (v01 * (1.0f - tx) + v11 * tx) * ty;
                }
                const int q = std::clamp(static_cast<int>(std::lround(v)), 0, 255);
                o[c] = static_cast<juce::uint8>(q);
            }
            o[3] = 255;
        }
    }
}

void BloomPass::addInto(juce::Image& target, const juce::Image& blurredLowRes) {
    if (!target.isValid() || !blurredLowRes.isValid()) return;
    const int tw = target.getWidth();
    const int th = target.getHeight();
    const int sw = blurredLowRes.getWidth();
    const int sh = blurredLowRes.getHeight();
    if (tw < 1 || th < 1 || sw < 1 || sh < 1) return;
    juce::Image::BitmapData dst(target, juce::Image::BitmapData::readWrite);
    juce::Image::BitmapData src(blurredLowRes, juce::Image::BitmapData::readOnly);
    // One low-res texel past the 960-wide halo is still brighter than the ear.
    // Taking the brighter neighbor keeps that fringe without lifting the LCD field.
    auto at = [&](int x, int y, int c) {
        const auto* p = src.getLinePointer(y) + static_cast<size_t>(x) * static_cast<size_t>(src.pixelStride);
        return static_cast<int>(p[c]);
    };
    for (int y = 0; y < th; ++y) {
        const int sy = std::min(sh - 1, y * sh / th);
        const int sy1 = std::min(sh - 1, sy + 1);
        auto* dstRow = dst.getLinePointer(y);
        for (int x = 0; x < tw; ++x) {
            const int sx = std::min(sw - 1, x * sw / tw);
            const int sx1 = std::min(sw - 1, sx + 1);
            auto* d = dstRow + static_cast<size_t>(x) * static_cast<size_t>(dst.pixelStride);
            for (int c = 0; c < 3; ++c) {
                const int s = std::max(std::max(at(sx, sy, c), at(sx1, sy, c)),
                                        std::max(at(sx, sy1, c), at(sx1, sy1, c)));
                d[c] = satAdd(d[c], s);
            }
            d[3] = 255;
        }
    }
}

bool BloomPass::attachFbo(juce::Component& oneByOneHost) {
    if (context_.isAttached())
        return readbackOnce_.load();
    renderer_ = std::make_unique<Renderer>(*this);
    context_.setRenderer(renderer_.get());
    context_.attachTo(oneByOneHost);
    return context_.isAttached();
}

void BloomPass::kawase(juce::Image& image) {
    if (renderer_ == nullptr || !context_.isAttached()) {
        kawaseCpu(image);
        return;
    }
    juce::Image copy = image;
    bool ok = false;
    context_.executeOnGLThread([&](juce::OpenGLContext&) {
        if (renderer_->blurToImage(copy)) {
            readbackOnce_.store(true);
            ok = true;
        }
    }, true);
    if (readbackOnce_.load() && ok)
        image = copy;
    else
        kawaseCpu(image);
}

} // namespace tx802::faceplate
