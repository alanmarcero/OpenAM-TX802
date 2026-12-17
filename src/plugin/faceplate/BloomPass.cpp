#include "BloomPass.h"
#include "PanelGeometry.h"

#include <algorithm>
#include <cmath>
#include <mutex>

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
            void main() {
                vec2 o = texel * off;
                vec4 c = texture2D(tex, uv);
                c += texture2D(tex, uv + vec2( o.x,  o.y));
                c += texture2D(tex, uv + vec2(-o.x,  o.y));
                c += texture2D(tex, uv + vec2( o.x, -o.y));
                c += texture2D(tex, uv + vec2(-o.x, -o.y));
                gl_FragColor = c * 0.2;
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
    const int w = std::min(safeW, std::min(BloomParams::kMaxWidthPx, 512));
    const int h = std::max(1, static_cast<int>(std::lround(static_cast<double>(safeH) * static_cast<double>(w) / static_cast<double>(safeW))));
    juce::Image img(juce::Image::ARGB, w, h, true);
    const bool lcd = view.romLoaded && view.displayOn;
    bool anyLed = false;
    for (bool on : view.tgLedOn) anyLed = anyLed || on;
    if (!lcd && !anyLed) return img;

    const float sx = static_cast<float>(w) / static_cast<float>(safeW);
    const float sy = static_cast<float>(h) / static_cast<float>(safeH);
    juce::Graphics g(img);
    auto scaled = [&](juce::Rectangle<int> r) {
        return juce::Rectangle<float>(static_cast<float>(r.getX()) * sx,
                                      static_cast<float>(r.getY()) * sy,
                                      static_cast<float>(r.getWidth()) * sx,
                                      static_cast<float>(r.getHeight()) * sy);
    };
    if (lcd) {
        const float gain = BloomParams::kLcdGain;
        g.setColour(juce::Colour::fromFloatRGBA(gain, gain, gain, gain));
        g.fillRect(scaled(silkPx(SilkId::LcdGlass)));
    }
    if (anyLed) {
        const float gain = BloomParams::kLedGain;
        g.setColour(juce::Colour::fromFloatRGBA(gain, gain, gain, gain));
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
    juce::Image tmp(juce::Image::ARGB, w, h, false);
    juce::Image* src = &image;
    juce::Image* dst = &tmp;
    for (int pass = 0; pass < BloomParams::kIterations; ++pass) {
        const int offset = BloomParams::kKawaseOffset[pass];
        const int taps[5][2] = { { 0, 0 }, { -offset, -offset }, { offset, -offset }, { -offset, offset }, { offset, offset } };
        {
            juce::Image::BitmapData in(*src, juce::Image::BitmapData::readOnly);
            juce::Image::BitmapData out(*dst, juce::Image::BitmapData::writeOnly);
            const int stride = in.pixelStride;
            for (int y = 0; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    const auto* center = in.getLinePointer(y) + static_cast<size_t>(x) * static_cast<size_t>(stride);
                    int acc[4] = { center[0] * 4, center[1] * 4, center[2] * 4, center[3] * 4 };
                    for (int t = 1; t < 5; ++t) {
                        const int sx = std::clamp(x + taps[t][0], 0, w - 1);
                        const int sy = std::clamp(y + taps[t][1], 0, h - 1);
                        const auto* p = in.getLinePointer(sy) + static_cast<size_t>(sx) * static_cast<size_t>(stride);
                        acc[0] += p[0];
                        acc[1] += p[1];
                        acc[2] += p[2];
                        acc[3] += p[3];
                    }
                    auto* o = out.getLinePointer(y) + static_cast<size_t>(x) * static_cast<size_t>(out.pixelStride);
                    o[0] = static_cast<juce::uint8>((acc[0] + 4) / 8);
                    o[1] = static_cast<juce::uint8>((acc[1] + 4) / 8);
                    o[2] = static_cast<juce::uint8>((acc[2] + 4) / 8);
                    o[3] = 255;
                }
            }
        }
        std::swap(src, dst);
    }
    if (src != &image)
        image = *src;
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
    for (int y = 0; y < th; ++y) {
        const int sy = std::min(sh - 1, y * sh / th);
        const auto* srcRow = src.getLinePointer(sy);
        auto* dstRow = dst.getLinePointer(y);
        for (int x = 0; x < tw; ++x) {
            const int sx = std::min(sw - 1, x * sw / tw);
            const auto* s = srcRow + static_cast<size_t>(sx) * static_cast<size_t>(src.pixelStride);
            auto* d = dstRow + static_cast<size_t>(x) * static_cast<size_t>(dst.pixelStride);
            d[0] = satAdd(d[0], s[0]);
            d[1] = satAdd(d[1], s[1]);
            d[2] = satAdd(d[2], s[2]);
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
