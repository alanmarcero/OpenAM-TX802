#include "../src/plugin/PluginProcessor.h"
#include "../src/plugin/PluginEditor.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <iostream>

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI juceInit;

    juce::String outPath = (argc > 1) ? juce::String(argv[1]) : juce::String("docs/screenshots/preview.png");
    juce::String romPath = (argc > 2) ? juce::String(argv[2]) : juce::String();

    tx802::OpenAMTX802Processor proc;
    proc.prepareToPlay(48000.0, 256);

    if (romPath.isNotEmpty()) {
        juce::String msg;
        if (!proc.loadFileFromDisk(juce::File(romPath), msg)) {
            std::cerr << "Failed to load ROM: " << msg << "\n";
            return 1;
        }
    }

    if (!proc.getUiSnapshot().romLoaded) {
        std::cerr << "No TX802 ROM loaded for screenshot!\n";
        return 2;
    }

    // Play a rich Cmaj7 chord so TG LEDs, per-TG meters, stereo Mix I/II VU, and voice count are live!
    proc.triggerTestChord();
    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    for (int i = 0; i < 16; ++i) {
        proc.processBlock(buf, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
    if (!ed) return 3;
    ed->setSize(ed->getWidth(), ed->getHeight());

    // Render crisp 2x HiDPI image
    constexpr float scale = 2.0f;
    juce::Image img(juce::Image::ARGB,
                    static_cast<int>(ed->getWidth() * scale),
                    static_cast<int>(ed->getHeight() * scale),
                    true);
    {
        juce::Graphics g(img);
        g.addTransform(juce::AffineTransform::scale(scale));
        ed->paintEntireComponent(g, true);
    }

    juce::File outFile = juce::File::getCurrentWorkingDirectory().getChildFile(outPath);
    outFile.getParentDirectory().createDirectory();
    if (outFile.existsAsFile()) outFile.deleteFile();
    juce::FileOutputStream fos(outFile);
    if (!fos.openedOk()) {
        std::cerr << "Failed to open output file: " << outFile.getFullPathName() << "\n";
        return 4;
    }
    juce::PNGImageFormat png;
    if (!png.writeImageToStream(img, fos)) {
        std::cerr << "Failed to write PNG!\n";
        return 5;
    }
    std::cout << "Saved screenshot (" << img.getWidth() << "x" << img.getHeight() << ") to: "
              << outFile.getFullPathName() << "\n";
    return 0;
}
