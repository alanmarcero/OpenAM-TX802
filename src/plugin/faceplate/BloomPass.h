#pragma once

#include "FaceplateView.h"
#include <juce_opengl/juce_opengl.h>
#include <atomic>
#include <memory>

namespace tx802::faceplate {

class BloomPass {
public:
    BloomPass();
    ~BloomPass();

    static juce::Image makeEmissive(const FaceplateView& view, int targetW, int targetH);
    static void kawaseCpu(juce::Image& image);
    static void addInto(juce::Image& target, const juce::Image& blurredLowRes);

    bool attachFbo(juce::Component& oneByOneHost);
    void kawase(juce::Image& image);

private:
    struct Renderer;
    std::unique_ptr<Renderer> renderer_;
    juce::OpenGLContext context_;
    std::atomic<bool> readbackOnce_ { false };
};

} // namespace tx802::faceplate
