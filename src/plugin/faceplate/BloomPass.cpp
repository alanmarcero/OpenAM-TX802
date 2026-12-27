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
        g.fillRect(scaled(silkPx(SilkId::LcdGlass)).toNearestInt());
    }
    if (anyLed) {
        g.setColour(emit(juce::Colour(kLedOn), BloomParams::kLedGain));
        for (int i = 0; i < 8; ++i)
            if (view.tgLedOn[static_cast<size_t>(i)])
                g.fillRect(scaled(tgLedPx(i)).toNearestInt());
    }
    return img;
}

void BloomPass::kawaseCpu(juce::Image& image) {
    if (!image.isValid() || image.getWidth() < 1 || image.getHeight() < 1) return;
    const int w = image.getWidth();
    const int h = image.getHeight();
    const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
    thread_local std::vector<float> bufA;
    thread_local std::vector<float> bufB;
    bufA.resize(n * 4);
    bufB.resize(n * 4);
    {
        juce::Image::BitmapData in(image, juce::Image::BitmapData::readOnly);
        const size_t stride = static_cast<size_t>(in.pixelStride);
        int y = 0;
        while (y < h) {
            const auto* row = in.getLinePointer(y);
            float* d = bufA.data() + static_cast<size_t>(y * w) * 4;
            int x = 0;
            while (x < w) {
                const auto* p = row + static_cast<size_t>(x) * stride;
                d[0] = p[0];
                d[1] = p[1];
                d[2] = p[2];
                d[3] = p[3];
                d += 4;
                ++x;
            }
            ++y;
        }
    }

    float* src = bufA.data();
    float* dst = bufB.data();
    int pass = 0;
    while (pass < BloomParams::kIterations) {
        const int offset = BloomParams::kKawaseOffset[pass];
        // The last pass keeps a higher center weight so a single texel stays the peak.
        const float centerW = pass == BloomParams::kIterations - 1 ? 1.4f : 1.0f;
        const float invDiv = 1.0f / (centerW + 4.0f);
        int y = 0;
        while (y < h) {
            const size_t sy0 = static_cast<size_t>(std::clamp(y - offset, 0, h - 1) * w) * 4;
            const size_t sy1 = static_cast<size_t>(std::clamp(y + offset, 0, h - 1) * w) * 4;
            const size_t cy = static_cast<size_t>(y * w) * 4;
            int x = 0;
            while (x < w) {
                const size_t sx0 = static_cast<size_t>(std::clamp(x - offset, 0, w - 1)) * 4;
                const size_t sx1 = static_cast<size_t>(std::clamp(x + offset, 0, w - 1)) * 4;
                const float* c = src + cy + static_cast<size_t>(x) * 4;
                const float* p00 = src + sy0 + sx0;
                const float* p10 = src + sy0 + sx1;
                const float* p01 = src + sy1 + sx0;
                const float* p11 = src + sy1 + sx1;
                float* o = dst + cy + static_cast<size_t>(x) * 4;
                o[0] = (c[0] * centerW + p00[0] + p10[0] + p01[0] + p11[0]) * invDiv;
                o[1] = (c[1] * centerW + p00[1] + p10[1] + p01[1] + p11[1]) * invDiv;
                o[2] = (c[2] * centerW + p00[2] + p10[2] + p01[2] + p11[2]) * invDiv;
                o[3] = (c[3] * centerW + p00[3] + p10[3] + p01[3] + p11[3]) * invDiv;
                ++x;
            }
            ++y;
        }
        std::swap(src, dst);
        ++pass;
    }

    juce::Image::BitmapData out(image, juce::Image::BitmapData::writeOnly);
    const size_t outStride = static_cast<size_t>(out.pixelStride);
    int y = 0;
    while (y < h) {
        auto* row = out.getLinePointer(y);
        const float* s = src + static_cast<size_t>(y * w) * 4;
        int x = 0;
        while (x < w) {
            auto* o = row + static_cast<size_t>(x) * outStride;
            o[0] = static_cast<juce::uint8>(std::clamp(static_cast<int>(s[0] + 0.5f), 0, 255));
            o[1] = static_cast<juce::uint8>(std::clamp(static_cast<int>(s[1] + 0.5f), 0, 255));
            o[2] = static_cast<juce::uint8>(std::clamp(static_cast<int>(s[2] + 0.5f), 0, 255));
            o[3] = 255;
            s += 4;
            ++x;
        }
        ++y;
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
    const size_t dstStride = static_cast<size_t>(dst.pixelStride);
    const size_t srcStride = static_cast<size_t>(src.pixelStride);
    const float scaleX = static_cast<float>(sw) / static_cast<float>(tw);
    const float scaleY = static_cast<float>(sh) / static_cast<float>(th);
    const float maxX = static_cast<float>(sw - 1);
    const float maxY = static_cast<float>(sh - 1);

    int y = 0;
    while (y < th) {
        const float fy = std::clamp((static_cast<float>(y) + 0.5f) * scaleY - 0.5f, 0.0f, maxY);
        const int y0 = static_cast<int>(fy);
        const int y1 = std::min(sh - 1, y0 + 1);
        const float ty = fy - static_cast<float>(y0);
        const float wy0 = 1.0f - ty;
        const float wy1 = ty;
        const auto* srcRow0 = src.getLinePointer(y0);
        const auto* srcRow1 = src.getLinePointer(y1);
        auto* dstRow = dst.getLinePointer(y);
        int x = 0;
        while (x < tw) {
            auto* d = dstRow + static_cast<size_t>(x) * dstStride;
            const float fx = std::clamp((static_cast<float>(x) + 0.5f) * scaleX - 0.5f, 0.0f, maxX);
            const int x0 = static_cast<int>(fx);
            const int x1 = std::min(sw - 1, x0 + 1);
            const auto* p00 = srcRow0 + static_cast<size_t>(x0) * srcStride;
            const auto* p10 = srcRow0 + static_cast<size_t>(x1) * srcStride;
            const auto* p01 = srcRow1 + static_cast<size_t>(x0) * srcStride;
            const auto* p11 = srcRow1 + static_cast<size_t>(x1) * srcStride;
            const uint32_t anyRgb = static_cast<uint32_t>(p00[0] | p00[1] | p00[2]
                                                        | p10[0] | p10[1] | p10[2]
                                                        | p01[0] | p01[1] | p01[2]
                                                        | p11[0] | p11[1] | p11[2]);
            if (anyRgb != 0u) {
                const float tx = fx - static_cast<float>(x0);
                const float w00 = (1.0f - tx) * wy0;
                const float w10 = tx * wy0;
                const float w01 = (1.0f - tx) * wy1;
                const float w11 = tx * wy1;
                const int b0 = static_cast<int>(p00[0] * w00 + p10[0] * w10 + p01[0] * w01 + p11[0] * w11 + 0.5f);
                const int b1 = static_cast<int>(p00[1] * w00 + p10[1] * w10 + p01[1] * w01 + p11[1] * w11 + 0.5f);
                const int b2 = static_cast<int>(p00[2] * w00 + p10[2] * w10 + p01[2] * w01 + p11[2] * w11 + 0.5f);
                d[0] = satAdd(d[0], std::clamp(b0, 0, 255));
                d[1] = satAdd(d[1], std::clamp(b1, 0, 255));
                d[2] = satAdd(d[2], std::clamp(b2, 0, 255));
            }
            d[3] = 255;
            ++x;
        }
        ++y;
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
