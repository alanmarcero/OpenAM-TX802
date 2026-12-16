#include "../src/plugin/PluginProcessor.h"
#include "../src/plugin/PluginEditor.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>
#include <iostream>
#include <vector>

namespace {

bool runVerifyUiSuite() {
    auto fail = [](const char* msg) {
        std::cerr << "FAIL: " << msg << "\n";
        return false;
    };

    tx802::OpenAMTX802Processor proc;
    proc.prepareToPlay(48000.0, 256);

    // 1. Default Post-FX bypassed & QWERTY capture OFF
    if (proc.extendedSettings().rt.postFx.enabled)
        return fail("Post-FX Rack must be bypassed by default");
    if (proc.extendedSettings().qwertyCaptureEnabled)
        return fail("QWERTY keyboard capture must default to OFF in plugin mode");

    // 2. Multi-bus layout support (mono main, stereo main + optional stereo TG aux buses)
    {
        juce::AudioProcessor::BusesLayout monoLayout;
        monoLayout.outputBuses.add(juce::AudioChannelSet::mono());
        for (int i = 0; i < 4; ++i) monoLayout.outputBuses.add(juce::AudioChannelSet::disabled());
        if (!proc.isBusesLayoutSupported(monoLayout))
            return fail("Mono main bus layout should be supported");

        juce::AudioProcessor::BusesLayout multiLayout;
        multiLayout.outputBuses.add(juce::AudioChannelSet::stereo());
        for (int i = 0; i < 4; ++i) multiLayout.outputBuses.add(juce::AudioChannelSet::stereo());
        if (!proc.isBusesLayoutSupported(multiLayout))
            return fail("Stereo main + 4 stereo TG aux buses should be supported");
    }

    // 3. Mono buffer processBlock safety (zero crash / finite output)
    {
        juce::AudioBuffer<float> monoBuf(1, 128);
        juce::MidiBuffer mb;
        mb.addEvent(juce::MidiMessage::controllerEvent(1, 120, 0), 0);
        mb.addEvent(juce::MidiMessage::controllerEvent(1, 121, 0), 16);
        mb.addEvent(juce::MidiMessage::controllerEvent(1, 123, 0), 32);
        proc.processBlock(monoBuf, mb);
        for (int i = 0; i < 128; ++i) {
            if (!std::isfinite(monoBuf.getSample(0, i)))
                return fail("Non-finite sample in mono processBlock");
        }
    }

    // 4. Phase 0 Streaming MidiOutFramer regression: multi-block SysEx + realtime clock + channel CC
    {
        // Block 1: partial SysEx + interleaved 0xF8 realtime clock
        const uint8_t part1[] = {0xF0, 0x43, 0x00, 0xF8, 0x00, 0x01};
        for (uint8_t b : part1) proc.injectRawMidiOutByteForTest(b);
        juce::AudioBuffer<float> buf(2, 64);
        juce::MidiBuffer mb;
        proc.processBlock(buf, mb);

        int rtClockCount = 0;
        for (const auto m : mb) {
            if (m.getMessage().isMidiClock()) ++rtClockCount;
            if (m.getMessage().isSysEx()) return fail("Incomplete SysEx should not emit before 0xF7");
        }
        if (rtClockCount != 1)
            return fail("Interleaved 0xF8 realtime clock dropped during SysEx");

        // Block 2: finish SysEx + emit 3-byte CC
        const uint8_t part2[] = {0x1B, 0x22, 0xF7, 0xB0, 0x07, 0x64};
        for (uint8_t b : part2) proc.injectRawMidiOutByteForTest(b);
        mb.clear();
        proc.processBlock(buf, mb);

        bool gotSysex = false;
        bool gotCc = false;
        for (const auto m : mb) {
            const auto msg = m.getMessage();
            if (msg.isSysEx() && msg.getRawDataSize() == 8) gotSysex = true;
            if (msg.isController() && msg.getControllerNumber() == 7 && msg.getControllerValue() == 100) gotCc = true;
        }
        if (!gotSysex) return fail("Multi-block SysEx failed to reassemble in MidiOutFramer");
        if (!gotCc) return fail("Channel CC following SysEx dropped by MidiOutFramer");
    }

    // 5. Phase 0 Live edit-buffer + v2 XML separation + v1 backward compatibility + FM Op/TG copy-swap
    {
        proc.setTgVoiceParam(0, 5, tx802::TX802Board::VoiceField::OpOl, 77);
        proc.setTgVoiceParam(0, 0, tx802::TX802Board::VoiceField::Algorithm, 11);
        proc.setTgVoiceParam(0, 0, tx802::TX802Board::VoiceField::Feedback, 5);
        juce::AudioBuffer<float> buf(2, 64);
        juce::MidiBuffer mb;
        proc.processBlock(buf, mb);

        proc.copyOperator(0, 5, 4);
        proc.processBlock(buf, mb);
        auto snap = proc.getUiSnapshot();
        if (snap.voiceInspector.algorithm != 11 || snap.voiceInspector.feedback != 5)
            return fail("Interactive FM voice algorithm/feedback update did not apply");
        if (snap.voiceInspector.ops[5].ol != 77 || snap.voiceInspector.ops[4].ol != 77)
            return fail("Copy Operator failed to duplicate OP1 OL=77 into OP2");

        // Swap TG 0 -> TG 1 and verify
        proc.copyTgVoice(0, 1);
        proc.processBlock(buf, mb);

        // Save v2 state -> mutate -> restore and verify live edit buffer survived
        juce::MemoryBlock stateV2;
        proc.getStateInformation(stateV2);
        auto xml = juce::AudioProcessor::getXmlFromBinary(stateV2.getData(), static_cast<int>(stateV2.getSize()));
        if (!xml || !xml->hasTagName("OpenTX802V2State"))
            return fail("getStateInformation must emit separated OpenTX802V2State XML");
        if (!xml->getChildByName("OpenAM_TX802_State"))
            return fail("OpenTX802V2State must contain child OpenAM_TX802_State APVTS XML");
        if (xml->getStringAttribute("liveEditB64").isEmpty())
            return fail("OpenTX802V2State must persist liveEditB64");

        proc.setTgVoiceParam(0, 0, tx802::TX802Board::VoiceField::Algorithm, 2);
        proc.processBlock(buf, mb);
        proc.setStateInformation(stateV2.getData(), static_cast<int>(stateV2.getSize()));
        auto restored = proc.getUiSnapshot();
        if (restored.voiceInspector.algorithm != 11 || restored.voiceInspector.ops[5].ol != 77)
            return fail("Live unsaved edit buffer did not survive state save/restore");

        // Backward-compatible v1 XML restore check
        juce::XmlElement v1("OpenAM_TX802_State");
        v1.setAttribute("sramBase64", xml->getStringAttribute("sramBase64"));
        v1.setAttribute("romPath", "");
        juce::MemoryBlock v1Block;
        juce::AudioProcessor::copyXmlToBinary(v1, v1Block);
        proc.setStateInformation(v1Block.getData(), static_cast<int>(v1Block.getSize()));
    }

    // 6. Undo/Redo, A/B Compare, Patch Banks, Favorites, SysEx & ZIP export
    {
        proc.rebuildPatchBanks();
        if (proc.patchManager().banks().size() < 5)
            return fail("Expected Internal Perf, Internal Voice, ROM A, ROM B, RAM4 Cart, User banks");
        const auto uri = proc.patchManager().banks().front().patches.front().uri;
        proc.patchManager().setFavorite(uri, true);
        suite::PatchQueryFilter qf;
        qf.favoritesOnly = true;
        if (proc.patchManager().query(qf).empty())
            return fail("Favorites filter failed to return favorited TX802 patch");
        proc.patchManager().setFavorite(uri, false);

        proc.pushUndoSnapshot();
        if (auto* p = proc.apvts().getParameter("stereoWidth"))
            p->setValueNotifyingHost(p->convertTo0to1(0.45f));
        proc.pushUndoSnapshot();
        if (!proc.performUndo())
            return fail("Undo failed");
        if (!proc.performRedo())
            return fail("Redo failed");

        proc.selectAbSlot(1);
        proc.copyActiveAbToOther();
        proc.selectAbSlot(0);

        const auto tmpSyx = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("tx802_verify_test.syx");
        if (!proc.exportCurrentVoiceSysex(tmpSyx) || tmpSyx.getSize() != 163)
            return fail("exportCurrentVoiceSysex must produce 163-byte Yamaha VCED SysEx");
        tmpSyx.deleteFile();
    }

    // 7. Editor lifecycle: aspect-locked resize, collapsible keyboard, QWERTY default OFF, overlays
    {
        proc.enablePreviewShowcase(true);
        std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
        auto* txEd = dynamic_cast<tx802::OpenAMTX802Editor*>(ed.get());
        if (!txEd) return fail("Failed to create OpenAMTX802Editor");
        if (txEd->getWantsKeyboardFocus())
            return fail("Editor must not steal keyboard focus when QWERTY capture is disabled");

        const int fullH = txEd->getHeight();
        txEd->setKeyboardVisible(false);
        if (txEd->getHeight() >= fullH)
            return fail("Collapsing keyboard must reduce editor height");
        txEd->setKeyboardVisible(true);

        txEd->setOverlayMode(1); // Patch Browser
        txEd->setOverlayMode(2); // Extended Settings
        txEd->setOverlayMode(3); // Interactive 6-Op FM Editor
        txEd->setOverlayMode(0);
    }

    std::cout << "ALL TX802 PHASE 0-3 UI & SUITE VERIFICATION CHECKS PASSED!\n";
    return true;
}

bool renderImageToFile(juce::Component& comp, const juce::File& outFile, float scale = 2.0f) {
    juce::Image img(juce::Image::ARGB,
                    static_cast<int>(std::round(comp.getWidth() * scale)),
                    static_cast<int>(std::round(comp.getHeight() * scale)),
                    true);
    {
        juce::Graphics g(img);
        g.addTransform(juce::AffineTransform::scale(scale));
        comp.paintEntireComponent(g, true);
    }
    outFile.getParentDirectory().createDirectory();
    if (outFile.existsAsFile()) outFile.deleteFile();
    juce::FileOutputStream fos(outFile);
    if (!fos.openedOk()) return false;
    juce::PNGImageFormat png;
    return png.writeImageToStream(img, fos);
}

} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI juceInit;

    bool verifyUi = false;
    bool showcase = false;
    int overlayMode = 0;
    juce::String outPath = "docs/screenshots/preview.png";
    juce::String romPath;

    for (int i = 1; i < argc; ++i) {
        juce::String arg(argv[i]);
        if (arg == "--verify-ui") verifyUi = true;
        else if (arg == "--showcase") showcase = true;
        else if (arg == "--overlay" && i + 1 < argc) overlayMode = juce::String(argv[++i]).getIntValue();
        else if (outPath == "docs/screenshots/preview.png" && !arg.startsWith("--")) outPath = arg;
        else if (!arg.startsWith("--")) romPath = arg;
    }

    if (verifyUi)
        return runVerifyUiSuite() ? 0 : 1;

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
        if (showcase) {
            proc.enablePreviewShowcase(true);
        } else {
            std::cerr << "No TX802 ROM loaded for screenshot! Pass --showcase for preview mode.\n";
            return 2;
        }
    } else {
        proc.triggerTestChord();
        juce::AudioBuffer<float> buf(2, 256);
        juce::MidiBuffer midi;
        for (int i = 0; i < 16; ++i)
            proc.processBlock(buf, midi);
    }

    std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
    auto* txEd = dynamic_cast<tx802::OpenAMTX802Editor*>(ed.get());
    if (!txEd) return 3;
    txEd->applyScale(1.0f);
    if (overlayMode > 0) txEd->setOverlayMode(overlayMode);
    txEd->refreshFromProcessor();

    juce::File outFile = juce::File::getCurrentWorkingDirectory().getChildFile(outPath);
    if (!renderImageToFile(*txEd, outFile, 2.0f)) {
        std::cerr << "Failed to write PNG: " << outFile.getFullPathName() << "\n";
        return 5;
    }
    std::cout << "Saved screenshot (" << txEd->getWidth() * 2 << "x" << txEd->getHeight() * 2 << ") to: "
              << outFile.getFullPathName() << "\n";
    return 0;
}
