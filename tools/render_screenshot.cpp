#include "../src/plugin/PluginProcessor.h"
#include "../src/plugin/PluginEditor.h"
#include "../src/plugin/StudioShelf.h"
#include "../src/plugin/faceplate/PanelGeometry.h"
#include "../src/plugin/faceplate/PanelLabels.h"
#include "../src/plugin/faceplate/ChassisBake.h"
#include "../src/plugin/faceplate/FaceplateFrame.h"
#include "../src/plugin/faceplate/BloomPass.h"
#include "../src/suite/WavDragButton.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <vector>

namespace {

// Collects label and button text, including tab pages that are not on screen.
void collectTexts(juce::Component& root, juce::StringArray& out) {
    if (auto* l = dynamic_cast<juce::Label*>(&root))
        out.add(l->getText());
    if (auto* b = dynamic_cast<juce::Button*>(&root))
        out.add(b->getButtonText());
    if (auto* te = dynamic_cast<juce::TextEditor*>(&root))
        out.add(te->getText());
    if (auto* tabs = dynamic_cast<juce::TabbedComponent*>(&root)) {
        for (int i = 0; i < tabs->getNumTabs(); ++i)
            collectTexts(*tabs->getTabContentComponent(i), out);
    }
    for (auto* child : root.getChildren())
        collectTexts(*child, out);
}

template <typename T>
void collectComponents(juce::Component& root, std::vector<T*>& out) {
    if (auto* c = dynamic_cast<T*>(&root))
        out.push_back(c);
    for (auto* child : root.getChildren())
        collectComponents(*child, out);
}

// Sends a mouse down and up to the widget itself, without its mouse listeners.
void clickWidget(juce::Component& widget, juce::ModifierKeys mods) {
    const juce::Point<float> pos(widget.getWidth() * 0.9f, widget.getHeight() * 0.5f);
    const auto now = juce::Time::getCurrentTime();
    const juce::MouseEvent e(juce::Desktop::getInstance().getMainMouseSource(), pos, mods,
                             juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                             juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX,
                             juce::MouseInputSource::defaultTiltY, &widget, &widget, now, pos, now, 1, false);
    widget.mouseDown(e);
    widget.mouseUp(e);
}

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

    // 3. Mono buffer processBlock safety — both 128 and 2048 (>1024) samples!
    {
        for (int n : {128, 2048}) {
            juce::AudioBuffer<float> monoBuf(1, n);
            juce::MidiBuffer mb;
            mb.addEvent(juce::MidiMessage::controllerEvent(1, 120, 0), 0);
            mb.addEvent(juce::MidiMessage::controllerEvent(1, 121, 0), 16);
            mb.addEvent(juce::MidiMessage::controllerEvent(1, 123, 0), 32);
            proc.processBlock(monoBuf, mb);
            for (int i = 0; i < n; ++i) {
                if (!std::isfinite(monoBuf.getSample(0, i)))
                    return fail("Non-finite sample in mono processBlock");
            }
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
        auto* dac = proc.apvts().getParameter("authenticDac");
        dac->setValueNotifyingHost(0.6f);
        proc.setStateInformation(stateV2.getData(), static_cast<int>(stateV2.getSize()));
        auto restored = proc.getUiSnapshot();
        if (restored.voiceInspector.algorithm != 11 || restored.voiceInspector.ops[5].ol != 77)
            return fail("Live unsaved edit buffer did not survive state save/restore");
        if (dac->getValue() != 1.0f)
            return fail("State restore must snap a raw 0.6 DAC value back to on");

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
        // The browser appends the patch count, so a bank name must not carry its own.
        for (const auto& bank : proc.patchManager().banks())
            if (bank.name.endsWith(" (" + juce::String(static_cast<int>(bank.patches.size())) + ")"))
                return fail(("Bank name carries a patch count: " + bank.name).toRawUTF8());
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
            return fail("exportCurrentVoiceSysex must produce 163-byte VCED SysEx");
        tmpSyx.deleteFile();
    }

    // 6b. Regression: Virtual RAM4 Cartridge .syx load without ROM must NOT self-deadlock on boardMutex_!
    {
        const auto cartSyx = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("tx802_cart_deadlock_test.syx");
        std::vector<uint8_t> vmem(4104, 0);
        vmem[0] = 0xF0; vmem[1] = 0x43; vmem[2] = 0x00; vmem[3] = 0x09; vmem[4] = 0x20; vmem[5] = 0x00;
        vmem[4103] = 0xF7;
        cartSyx.replaceWithData(vmem.data(), vmem.size());
        juce::String msg;
        const bool ok = proc.loadFileFromDisk(cartSyx, msg);
        cartSyx.deleteFile();
        if (!ok)
            return fail("Loading 4104-byte Virtual RAM4 cartridge .syx without ROM failed (or deadlocked)");
        juce::AudioBuffer<float> cartBuf(2, 64);
        juce::MidiBuffer cartMidi;
        proc.processBlock(cartBuf, cartMidi);
        if (!proc.getUiSnapshot().cartridgeLoaded)
            return fail("cartridgeLoaded must follow hasVirtualCartridge");
    }

    // 6c. Regression: lockMasterSection preserved across setStateInformation when incoming blob has lock=false
    {
        juce::MemoryBlock unlockedState;
        auto s0 = proc.extendedSettings();
        s0.rt.lockMasterSection = false;
        s0.rt.masterVolumeDb = 0.0f;
        s0.rt.limiterMode = static_cast<int>(suite::SafetyLimiter::Mode::SoftClip);
        proc.applyExtendedSettings(s0);
        if (auto* p = proc.apvts().getParameter("masterGain")) p->setValueNotifyingHost(p->convertTo0to1(1.0f));
        proc.getStateInformation(unlockedState);

        auto sLocked = proc.extendedSettings();
        sLocked.rt.lockMasterSection = true;
        sLocked.rt.masterVolumeDb = -6.0f;
        sLocked.rt.limiterMode = static_cast<int>(suite::SafetyLimiter::Mode::Brickwall);
        sLocked.rt.limiterCeilingDb = -2.5f;
        proc.applyExtendedSettings(sLocked);
        if (auto* p = proc.apvts().getParameter("masterGain")) p->setValueNotifyingHost(p->convertTo0to1(0.45f));

        // Save a locked project snapshot to verify cold recall into an unlocked instance preserves masterGain
        juce::MemoryBlock lockedState;
        proc.getStateInformation(lockedState);

        proc.setStateInformation(unlockedState.getData(), static_cast<int>(unlockedState.getSize()));
        const auto& after = proc.extendedSettings().rt;
        const float mgAfter = proc.apvts().getRawParameterValue("masterGain")->load();
        if (!after.lockMasterSection || std::abs(after.masterVolumeDb - (-6.0f)) > 0.05f
            || after.limiterMode != static_cast<int>(suite::SafetyLimiter::Mode::Brickwall)
            || std::abs(after.limiterCeilingDb - (-2.5f)) > 0.05f
            || std::abs(mgAfter - 0.45f) > 0.02f)
            return fail("lockMasterSection failed to protect master volume/limiter/ceiling across setStateInformation");

        {
            tx802::OpenAMTX802Processor freshProc;
            freshProc.setStateInformation(lockedState.getData(), static_cast<int>(lockedState.getSize()));
            if (!freshProc.extendedSettings().rt.lockMasterSection
                || std::abs(freshProc.apvts().getRawParameterValue("masterGain")->load() - 0.45f) > 0.02f
                || std::abs(freshProc.extendedSettings().rt.limiterCeilingDb - (-2.5f)) > 0.05f)
                return fail("Reopening a locked-master project into a fresh unlocked instance clobbered masterGain");
        }

        // Regression: WavDragButton / MidiDragButton overwrite cleanly without appending to existing files
        {
            juce::AudioBuffer<float> wavBuf(2, 256);
            wavBuf.clear();
            const auto f1 = suite::WavDragButton::writeTempWav("tx802_overwrite_test", wavBuf, 48000.0);
            const auto sz1 = f1.getSize();
            const auto f2 = suite::WavDragButton::writeTempWav("tx802_overwrite_test", wavBuf, 48000.0);
            const auto sz2 = f2.getSize();
            f2.deleteFile();
            if (sz1 <= 44 || sz2 != sz1)
                return fail("WavDragButton::writeTempWav appended instead of overwriting");

            juce::MidiMessageSequence seq;
            seq.addEvent(juce::MidiMessage::noteOn(1, 60, 0.8f), 0.0);
            seq.addEvent(juce::MidiMessage::noteOff(1, 60), 240.0);
            const auto m1 = suite::MidiDragButton::writeTempMidi("tx802_overwrite_test", seq, 120.0);
            const auto msz1 = m1.getSize();
            const auto m2 = suite::MidiDragButton::writeTempMidi("tx802_overwrite_test", seq, 120.0);
            const auto msz2 = m2.getSize();
            m2.deleteFile();
            if (msz1 <= 14 || msz2 != msz1)
                return fail("MidiDragButton::writeTempMidi appended instead of overwriting");
        }

        sLocked.rt.lockMasterSection = false;
        proc.applyExtendedSettings(sLocked);

        // Locked parameter preserved on clipboard paste, but still undoable via performUndo()
        if (auto* p = proc.apvts().getParameter("stereoWidth")) p->setValueNotifyingHost(p->convertTo0to1(0.30f));
        proc.copyPatchToClipboard();
        if (auto* p = proc.apvts().getParameter("stereoWidth")) p->setValueNotifyingHost(p->convertTo0to1(1.10f));
        proc.pushUndoSnapshot();
        proc.midiCc().setLocked("stereoWidth", true);
        proc.pastePatchFromClipboard();
        if (std::abs(proc.apvts().getRawParameterValue("stereoWidth")->load() - 1.10f) > 0.02f)
            return fail("Locked stereoWidth was overwritten by pastePatchFromClipboard");
        if (auto* p = proc.apvts().getParameter("stereoWidth")) p->setValueNotifyingHost(p->convertTo0to1(0.80f));
        proc.pushUndoSnapshot();
        proc.performUndo();
        if (std::abs(proc.apvts().getRawParameterValue("stereoWidth")->load() - 1.10f) > 0.02f)
            return fail("Undo failed to restore user's own edit to locked stereoWidth");
        proc.midiCc().setLocked("stereoWidth", false);
    }

    // 6d. Regression: LastSessionState restart recall + setCurrentProgram without ROM
    {
        const auto tmpSess = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("tx802_session_test_" + juce::String::toHexString(juce::Random::getSystemRandom().nextInt64()) + ".bin");
        {
            tx802::OpenAMTX802Processor pA;
            pA.lastSessionForTesting().enableForTesting(tmpSess);
            pA.setCurrentProgram(5);
            if (pA.getCurrentProgram() != 5)
                return fail("setCurrentProgram(5) without ROM did not update getCurrentProgram()");
            if (auto* p = pA.apvts().getParameter("stereoWidth"))
                p->setValueNotifyingHost(p->convertTo0to1(0.62f));
            if (!pA.lastSessionForTesting().isDirty())
                return fail("LastSessionState not marked dirty on param/program change");
        }
        if (!tmpSess.existsAsFile())
            return fail("LastSessionState failed to flush on ~OpenAMTX802Processor()");
        {
            tx802::OpenAMTX802Processor pB;
            pB.lastSessionForTesting().enableForTesting(tmpSess);
            if (pB.getCurrentProgram() != 5)
                return fail("LastSessionState restart did not recall Performance index 5");
            const float sw = pB.apvts().getRawParameterValue("stereoWidth")->load();
            if (std::abs(sw - 0.62f) > 0.02f)
                return fail("LastSessionState restart did not recall stereoWidth");
        }
        tmpSess.deleteFile();

        // Crash recovery reads the file that the Standalone app writes (src/suite/LowLatencyStandaloneApp.cpp).
        juce::PropertiesFile::Options standaloneOptions;
        standaloneOptions.applicationName = "OpenAM-TX802";
        standaloneOptions.filenameSuffix = ".settings";
        standaloneOptions.osxLibrarySubFolder = "Application Support";
        if (proc.lastSessionForTesting().standaloneSettingsFile() != standaloneOptions.getDefaultFile())
            return fail("Crash recovery must check the Standalone app settings file");

        // Validators, test hosts, and Python wrappers do not overwrite the last-session file.
        if (!suite::LastSessionState::isPluginHelperProcessName("auvaltool")
            || !suite::LastSessionState::isPluginHelperProcessName("pluginval")
            || !suite::LastSessionState::isPluginHelperProcessName("vst3plugintesthost")
            || !suite::LastSessionState::isPluginHelperProcessName("python")
            || !suite::LastSessionState::isPluginHelperProcessName("python3")
            || !suite::LastSessionState::isPluginHelperProcessName("python3.12")
            || !suite::LastSessionState::isPluginHelperProcessName("pythonw"))
            return fail("Helper process names (validators, test hosts, python) must be excluded");
        if (suite::LastSessionState::isPluginHelperProcessName("reaper"))
            return fail("A DAW must not count as a helper process");
    }

    // 6e. Dual-board 32-voice routing, idle board 1 gating, sustain/mono handling, and /32 telemetry
    {
        auto dualProc = std::make_unique<tx802::OpenAMTX802Processor>();
        dualProc->prepareToPlay(48000.0, 256);

        if (!dualProc->buildHardwareRomInfo().dspTelemetry.contains("/32"))
            return fail("ROM telemetry must report 32-voice capacity");

        juce::AudioBuffer<float> buf(2, 256);
        juce::MidiBuffer midi;
        for (int i = 0; i < 4; ++i) {
            midi.clear();
            dualProc->processBlock(buf, midi);
        }
        if (dualProc->board1StepCountForTesting() != 0)
            return fail("Idle board 1 must not step during processBlock");

        // Route 32 simultaneous poly notes across boards 0 and 1 (16 each).
        midi.clear();
        for (int n = 36; n < 68; ++n)
            midi.addEvent(juce::MidiMessage::noteOn(1, n, static_cast<juce::uint8>(100)), 0);
        dualProc->processBlock(buf, midi);
        if (dualProc->boardRouterForTesting().heldCount(0) != 16
            || dualProc->boardRouterForTesting().heldCount(1) != 16)
            return fail("32 simultaneous notes must split 16/16 across both boards");
        if (dualProc->board1StepCountForTesting() == 0)
            return fail("Board 1 must step once notes are routed to it");

        if (dualProc->getUiSnapshot().romLoaded) {
            for (int i = 0; i < 24; ++i) {
                midi.clear();
                dualProc->processBlock(buf, midi);
            }
            if (dualProc->getUiSnapshot().totalActiveVoices < 28)
                return fail("Dual stacked boards with ROM loaded must sustain >24 simultaneous voices");
        }

        // Sustain down + release all 32 notes tracks 16/16 sustained, then sustain up + CC 120 returns board 1 to idle.
        midi.clear();
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 0);
        for (int n = 36; n < 68; ++n)
            midi.addEvent(juce::MidiMessage::noteOff(1, n), 1);
        dualProc->processBlock(buf, midi);
        if (dualProc->boardRouterForTesting().heldCount(0) != 0
            || dualProc->boardRouterForTesting().heldCount(1) != 0
            || dualProc->boardRouterForTesting().sustainedCount(0) != 16
            || dualProc->boardRouterForTesting().sustainedCount(1) != 16)
            return fail("Sustained release must preserve 16/16 board ownership");

        midi.clear();
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 0), 0);
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 120, 0), 1);
        dualProc->processBlock(buf, midi);
        if (dualProc->boardRouterForTesting().sustainedCount(0) != 0
            || dualProc->boardRouterForTesting().sustainedCount(1) != 0)
            return fail("Sustain off / CC 120 must clear sustained board counts");

        for (int i = 0; i < 32; ++i) {
            midi.clear();
            dualProc->processBlock(buf, midi);
        }
        const uint64_t settledSteps = dualProc->board1StepCountForTesting();
        for (int i = 0; i < 4; ++i) {
            midi.clear();
            dualProc->processBlock(buf, midi);
        }
        if (dualProc->board1StepCountForTesting() != settledSteps)
            return fail("Board 1 must return to idle after notes and sync window finish");

        // Mono voice mode keeps all notes on board 0.
        auto monoSram = dualProc->boardForTesting(0).saveSramState();
        monoSram[0xAC] = 1;
        dualProc->boardForTesting(0).loadSramState(monoSram);
        midi.clear();
        for (int n = 48; n < 52; ++n)
            midi.addEvent(juce::MidiMessage::noteOn(1, n, static_cast<juce::uint8>(100)), 0);
        dualProc->processBlock(buf, midi);
        if (dualProc->boardRouterForTesting().heldCount(0) != 4
            || dualProc->boardRouterForTesting().heldCount(1) != 0)
            return fail("Mono mode must route all notes strictly to board 0");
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

        // Extended Settings hides the controls and tuning buttons that no TX802 code reads.
        juce::StringArray settingsTexts;
        collectTexts(*txEd, settingsTexts);
        if (!settingsTexts.contains("Velocity Curve:"))
            return fail("Settings dialog must show the wired Velocity Curve");
        for (const char* unread : {"Realtime Quality:", "Offline Render Quality:", "HW Safety Buffer:", "CPU Multicore Processing",
                                   "OpenGL UI Acceleration (restart editor)", "Aftertouch Curve:", "Pitch Bend Override:",
                                   "Enable MPE (Per-Note Bend / Slide CC74 / Pressure)", "Assignable Macros (1-8):",
                                   "Master A4 (Hz):", "Fine Tune (cents):", "Polyphony Limit (0=Def):", "Stereo Voice Spread:",
                                   "Voice Steal Priority:", "Mono Note Priority:", "Load Scala (.scl)...",
                                   "Load Keyboard Map (.kbm)...", "Load AnaMark (.tun)...", "Reset to 12-TET"}) {
            if (settingsTexts.contains(unread))
                return fail(unread);
        }
        // The Guide tab names only drop types the editor accepts, and not the hidden MID button.
        juce::String guide;
        for (const auto& t : settingsTexts)
            if (t.startsWith("QUICK-START")) guide = t;
        if (guide.isEmpty() || guide.contains("MID toolbar"))
            return fail("Guide tab must not name the hidden MID button");
        for (const auto& token : juce::StringArray::fromTokens(guide, " ,()\n", ""))
            if (token.startsWithChar('.') && token.length() > 1 && !txEd->isInterestedInFileDrag({"x" + token}))
                return fail(("Guide names a file type the editor rejects: " + token).toRawUTF8());
        txEd->setOverlayMode(3); // Interactive 6-Op FM Editor

        // A right-click or Alt-click on a TG trim slider or the DAC switch keeps the value.
        const juce::ModifierKeys menuClicks[] = {juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier),
                                                 juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier)};
        std::vector<tx802::MenuClickGuard<juce::Slider>*> trims;
        collectComponents(*txEd, trims);
        if (trims.size() != 8)
            return fail("FM editor must show 8 guarded TG trim sliders");
        const juce::ModifierKeys leftClick(juce::ModifierKeys::leftButtonModifier);
        for (auto* trim : trims) {
            for (const auto mods : menuClicks) {
                trim->setValue(trim->proportionOfLengthToValue(0.3), juce::sendNotificationSync);
                const double before = trim->getValue();
                clickWidget(*trim, mods);
                if (std::abs(trim->getValue() - before) > 1e-6)
                    return fail("A menu click changed a TG trim slider");
            }
        }
        const double trimBefore = trims[0]->getValue();
        clickWidget(*trims[0], leftClick);
        if (std::abs(trims[0]->getValue() - trimBefore) < 1e-6)
            return fail("A left click must move a TG trim slider");
        std::vector<tx802::MenuClickGuard<juce::ToggleButton>*> dacSwitches;
        collectComponents(*txEd, dacSwitches);
        if (dacSwitches.size() != 1)
            return fail("Studio shelf must show one guarded DAC switch");
        const bool dacBefore = dacSwitches[0]->getToggleState();
        for (const auto mods : menuClicks) {
            clickWidget(*dacSwitches[0], mods);
            if (dacSwitches[0]->getToggleState() != dacBefore)
                return fail("A menu click toggled the DAC switch");
        }
        clickWidget(*dacSwitches[0], leftClick);
        if (dacSwitches[0]->getToggleState() == dacBefore)
            return fail("A left click must toggle the DAC switch");
        clickWidget(*dacSwitches[0], leftClick);

        // Direct value entry formats & parses human units, and every parameter round-trips getText <-> getValueForText & "0".
        if (auto* p = proc.apvts().getParameter("masterGain"))
            p->setValueNotifyingHost(p->convertTo0to1(1.0f));
        if (proc.midiCc().formattedValueFor("masterGain") != "100%")
            return fail("formattedValueFor(masterGain) at 1.0 must be 100%");
        if (!proc.midiCc().setParamFromText("masterGain", "50%")
            || std::abs(proc.apvts().getRawParameterValue("masterGain")->load() - 0.50f) > 0.02f)
            return fail("setParamFromText(masterGain, 50%) must set 0.50");
        if (!proc.midiCc().setParamFromText("masterGain", "0")
            || std::abs(proc.apvts().getRawParameterValue("masterGain")->load()) > 0.01f)
            return fail("setParamFromText(masterGain, 0) must set 0%");
        proc.midiCc().setParamFromText("masterGain", "100%");

        for (auto* baseParam : proc.getParameters()) {
            auto* rp = dynamic_cast<juce::RangedAudioParameter*>(baseParam);
            if (rp == nullptr) continue;
            for (const float step : {0.0f, 0.25f, 0.5f, 1.0f}) {
                const auto txt = rp->getText(step, 64).trim();
                const float parsed = rp->getValueForText(txt);
                if (!std::isfinite(parsed) || rp->getText(std::clamp(parsed, 0.0f, 1.0f), 64).trim() != txt)
                    return fail(("Parameter text round-trip failed: " + rp->paramID + " (" + txt + ")").toRawUTF8());
            }
            if (!std::isfinite(rp->getValueForText("0")))
                return fail(("Parameter bare '0' parse failed: " + rp->paramID).toRawUTF8());
        }

        // Reset to default & double-click reset must clear active MIDI CC override even when host value is already at default.
        proc.midiCc().assignCc("masterGain", 7);
        proc.midiCc().applyCc(7, 0);
        if (std::abs(proc.midiCc().valueFor("masterGain")) > 0.02f)
            return fail("CC7=0 must override masterGain to 0");
        proc.midiCc().resetParamToDefault("masterGain");
        if (std::abs(proc.midiCc().valueFor("masterGain") - 1.0f) > 0.02f)
            return fail("resetParamToDefault must clear CC override even when host value is already 1.0");
        proc.midiCc().applyCc(7, 0);
        proc.midiCc().clearOverride("masterGain");
        if (std::abs(proc.midiCc().valueFor("masterGain") - 1.0f) > 0.02f)
            return fail("clearOverride must restore default host value 1.0");
        proc.midiCc().assignCc("masterGain", -1);

        // MiniKeyboard ignores right-click/Alt-click down and secondary right-button mouseUp, and releases on off-keybed drag.
        {
            std::vector<tx802::MiniKeyboard*> kbs;
            collectComponents(*txEd, kbs);
            if (kbs.size() != 1)
                return fail("Editor must expose MiniKeyboard");
            auto* kb = kbs[0];
            int noteEvents = 0;
            int lastNote = -1;
            bool lastOn = false;
            auto prevCb = kb->onNoteEvent;
            kb->onNoteEvent = [&](int n, bool on, int) { ++noteEvents; lastNote = n; lastOn = on; };
            const auto keyPt = kb->getLocalBounds().getCentre().toFloat();
            auto src = juce::Desktop::getInstance().getMainMouseSource();
            auto mkEv = [&](juce::Point<float> pt, juce::ModifierKeys m) {
                return juce::MouseEvent(src, pt, m, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, kb, kb,
                                        juce::Time::getCurrentTime(), pt, juce::Time::getCurrentTime(), 1, false);
            };
            kb->mouseDown(mkEv(keyPt, juce::ModifierKeys::rightButtonModifier));
            kb->mouseDown(mkEv(keyPt, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier)));
            if (noteEvents != 0)
                return fail("MiniKeyboard must ignore right-click and Alt-click");
            kb->mouseDown(mkEv(keyPt, juce::ModifierKeys::leftButtonModifier));
            if (!lastOn || lastNote < 0)
                return fail("MiniKeyboard left-click must trigger Note-On");
            const int held = lastNote;
            kb->mouseUp(mkEv(keyPt, juce::ModifierKeys::rightButtonModifier));
            if (!lastOn || lastNote != held)
                return fail("Secondary right-button mouseUp must not release held left-button key");
            kb->mouseDrag(mkEv({-20.0f, -20.0f}, juce::ModifierKeys::leftButtonModifier));
            if (lastOn || lastNote != held)
                return fail("Off-keybed glissando drag must release active mouse note");
            kb->mouseUp(mkEv({-20.0f, -20.0f}, juce::ModifierKeys::leftButtonModifier));
            kb->onNoteEvent = std::move(prevCb);
        }

        // All three overlays (Browser, Settings, FM Editor) keep every control on screen across zoom steps & keyboard state.
        for (const float scale : {1.0f, 0.75f, 0.5f}) {
            for (const bool keyboard : {true, false}) {
                txEd->applyScale(scale);
                txEd->setKeyboardVisible(keyboard);
                const auto contentArea = txEd->getLocalBounds()
                                             .withTrimmedTop(suite::SuiteToolbar::kBarHeight)
                                             .withTrimmedBottom(suite::HoverInfoBar::kBarHeight);
                for (const int mode : {1, 2, 3}) {
                    txEd->setOverlayMode(mode);
                    juce::Component* overlay = nullptr;
                    for (auto* c : txEd->getChildren())
                        if (c->isVisible() && (dynamic_cast<suite::PatchBrowserComponent*>(c) != nullptr
                                               || dynamic_cast<suite::ExtendedSettingsDialog*>(c) != nullptr
                                               || c->getTitle() == "TX802 6-Operator FM Voice Editor"))
                            overlay = c;
                    if (overlay == nullptr)
                        return fail("Overlay did not open");
                    const auto shown = txEd->getLocalArea(overlay, overlay->getLocalBounds());
                    if (!contentArea.contains(shown))
                        return fail("Overlay must stay between the toolbar and the hover bar");
                    for (auto* c : overlay->getChildren())
                        if (c->isVisible() && !c->getBounds().isEmpty()
                            && !shown.contains(txEd->getLocalArea(c, c->getLocalBounds())))
                            return fail(("Overlay control is cut off: " + c->getTitle() + c->getName()).toRawUTF8());
                    if (auto* settings = dynamic_cast<suite::ExtendedSettingsDialog*>(overlay)) {
                        std::vector<juce::TabbedComponent*> tabComps;
                        collectComponents(*settings, tabComps);
                        for (auto* tabs : tabComps) {
                            for (int ti = 0; ti < tabs->getNumTabs(); ++ti) {
                                tabs->setCurrentTabIndex(ti, false);
                                if (auto* page = tabs->getTabContentComponent(ti)) {
                                    for (auto* pc : page->getChildren()) {
                                        if (pc->isVisible() && !pc->getBounds().isEmpty()
                                            && !shown.expanded(1).contains(txEd->getLocalArea(pc, pc->getLocalBounds())))
                                            return fail(("Settings tab control is cut off: " + tabs->getTabNames()[ti]).toRawUTF8());
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        // Right-clicking or Alt-clicking browser Close button must not close the browser.
        txEd->applyScale(1.0f);
        txEd->setKeyboardVisible(true);
        txEd->setOverlayMode(1);
        {
            std::vector<juce::TextButton*> browserBtns;
            for (auto* c : txEd->getChildren())
                if (auto* pb = dynamic_cast<suite::PatchBrowserComponent*>(c))
                    collectComponents(*pb, browserBtns);
            juce::TextButton* closeB = nullptr;
            for (auto* b : browserBtns)
                if (b->getButtonText() == "Close") closeB = b;
            if (closeB == nullptr)
                return fail("PatchBrowser Close button not found");
            for (const auto mods : menuClicks) {
                clickWidget(*closeB, mods);
                if (!closeB->getParentComponent()->isVisible())
                    return fail("Right-click or Alt-click on Browser Close closed the browser");
            }
        }
        // At each zoom step, the toolbar fits the editor, and no toolbar control is cut off.
        std::vector<suite::SuiteToolbar*> bars;
        collectComponents(*txEd, bars);
        if (bars.size() != 1)
            return fail("Editor must show one toolbar");
        std::vector<suite::HoverInfoBar*> hoverBars;
        collectComponents(*txEd, hoverBars);
        if (hoverBars.size() != 1 || hoverBars[0]->versionText() != "v" JucePlugin_VersionString)
            return fail("HoverInfoBar must display the plugin version string");
        for (const float scale : {0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 2.0f}) {
            txEd->applyScale(scale);
            if (txEd->getLocalArea(bars[0], bars[0]->getLocalBounds().toFloat()).getRight() > static_cast<float>(txEd->getWidth()) + 0.5f)
                return fail("Toolbar must fit the editor width");
            for (auto* c : bars[0]->getChildren())
                if (c->getBounds().isEmpty() || !bars[0]->getLocalBounds().contains(c->getBounds()))
                    return fail(("Toolbar control is cut off: " + c->getTitle()).toRawUTF8());
        }
        txEd->applyScale(1.0f);
        txEd->setKeyboardVisible(true);
        txEd->setOverlayMode(0);

        // When the edit buffer name differs from the stored slot, the selector shows the edit buffer name.
        std::vector<tx802::StudioShelf*> shelves;
        collectComponents(*txEd, shelves);
        std::vector<juce::ComboBox*> combos;
        collectComponents(*txEd, combos);
        juce::ComboBox* perfBox = nullptr;
        for (auto* c : combos)
            if (c->getTitle() == "Performance Selector") perfBox = c;
        if (shelves.size() != 1 || perfBox == nullptr)
            return fail("Studio shelf must show the performance selector");
        auto seeded = proc.getUiSnapshot();
        seeded.romLoaded = true;
        seeded.currentPerf = 0;
        seeded.perfName = "ALAN M BANK A";
        shelves[0]->updateFromSnapshot(seeded);
        if (perfBox->getText() != "01 : ALAN M BANK A (edit)")
            return fail(("Selector must name the seeded edit buffer, not " + perfBox->getText()).toRawUTF8());
        shelves[0]->updateFromSnapshot(proc.getUiSnapshot());

        // The LIM button is lit only while the limiter is on, after a click or a host change.
        std::vector<juce::Button*> buttons;
        collectComponents(*txEd, buttons);
        juce::Button* limBtn = nullptr;
        juce::Button* prevBtn = nullptr;
        for (auto* b : buttons) {
            if (b->getTitle() == "Safety Limiter") limBtn = b;
            if (b->getTitle() == "Previous Patch") prevBtn = b;
        }
        if (limBtn == nullptr || prevBtn == nullptr)
            return fail("Toolbar LIM and Previous Patch buttons not found");
        const auto darkColour = prevBtn->findColour(juce::TextButton::buttonColourId);
        while (limBtn->getButtonText() != "LIM:-")
            limBtn->onClick();
        if (limBtn->findColour(juce::TextButton::buttonColourId) != darkColour)
            return fail("LIM button must go dark when a click turns the limiter off");
        limBtn->onClick();
        if (limBtn->findColour(juce::TextButton::buttonColourId) == darkColour)
            return fail("LIM button must light when a click turns the limiter on");
        auto hostOff = proc.extendedSettings();
        hostOff.rt.limiterMode = 0;
        proc.applyExtendedSettings(hostOff);
        txEd->refreshFromProcessor();
        if (limBtn->getButtonText() != "LIM:-" || limBtn->findColour(juce::TextButton::buttonColourId) != darkColour)
            return fail("LIM button must go dark when the host turns the limiter off");

#if JUCE_MAC
        // A ctrl-click opens the menu of the master gain and width knobs.
        std::vector<tx802::PrecisionKnob*> knobs;
        collectComponents(*txEd, knobs);
        if (knobs.size() != 2)
            return fail("Studio shelf must show the master gain and width knobs");
        for (auto* knob : knobs) {
            bool menuOpened = false;
            knob->onRightClick = [&menuOpened] { menuOpened = true; };
            clickWidget(*knob, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::ctrlModifier));
            if (!menuOpened)
                return fail("A ctrl-click must open the knob menu");
        }
#endif

        if (txEd->panelKeyBoundsForTest(tx802::PanelKey::TG1)
                != tx802::faceplate::panelKeyPx(tx802::PanelKey::TG1))
            return fail("TG1 must be placed from PanelGeometry");
        if (txEd->panelKeyBoundsForTest(tx802::PanelKey::Enter).getX()
                <= txEd->panelKeyBoundsForTest(tx802::PanelKey::Store).getRight())
            return fail("keypad must sit to the right of STORE/COMPARE");
        if (!txEd->auditionKeyboardIsOnShelfForTest())
            return fail("audition keyboard must sit under the 2U plate");
        if (!txEd->wheelsVisibleForTest())
            return fail("pitch and mod wheels must be visible in the default layout");
        txEd->setKeyboardVisible(false);
        if (!txEd->toolRowVisibleForTest())
            return fail("LOAD ROM row must stay when the keyboard is hidden");
        txEd->setKeyboardVisible(true);
        if (!txEd->powerCapIsOnFaceForTest())
            return fail("POWER must be on the 2U plate");
        if (!txEd->cartridgeSlotIsOnFaceForTest())
            return fail("CARTRIDGE must be on the 2U plate");

        // Interactive MIDI Learn: arm, ignore CC 120/121/123, capture CC 0-119 through processBlock,
        // immediate value apply, flushHostNotification(), unlearn, and banner + Esc cancel.
        {
            auto* widthParam = proc.apvts().getParameter("stereoWidth");
            if (widthParam != nullptr)
                widthParam->setValueNotifyingHost(widthParam->convertTo0to1(1.0f));
            const int baseChildren = txEd->getNumChildComponents();
            proc.midiCc().startLearn("stereoWidth", txEd);
            if (!proc.midiCc().isLearning("stereoWidth")
                || widthParam == nullptr
                || proc.midiCc().learningDisplayName() != widthParam->getName(64)
                || txEd->getNumChildComponents() != baseChildren + 1)
                return fail("MIDI Learn did not arm or attach banner to TX802 editor");

            juce::AudioBuffer<float> mlBuf(2, 128);
            juce::MidiBuffer modeMsgs;
            modeMsgs.addEvent(juce::MidiMessage::controllerEvent(1, 120, 0), 0);
            modeMsgs.addEvent(juce::MidiMessage::controllerEvent(1, 121, 0), 1);
            modeMsgs.addEvent(juce::MidiMessage::controllerEvent(1, 123, 0), 2);
            proc.processBlock(mlBuf, modeMsgs);
            if (!proc.midiCc().isLearning("stereoWidth") || proc.midiCc().assignment("stereoWidth") != -1)
                return fail("CC 120/121/123 hijacked armed MIDI Learn");

            juce::MidiBuffer cc0;
            cc0.addEvent(juce::MidiMessage::controllerEvent(1, 0, 127), 0);
            proc.processBlock(mlBuf, cc0);
            if (proc.midiCc().isLearning()
                || proc.midiCc().assignment("stereoWidth") != 0
                || !proc.midiCc().hasMapping(0)
                || std::abs(proc.midiCc().valueFor("stereoWidth") - 1.5f) > 0.02f
                || !proc.midiCc().flushHostNotification()
                || proc.midiCc().flushHostNotification())
                return fail("MIDI Learn failed to capture CC 0, apply immediately, or flush host notification");

            proc.midiCc().startLearn("stereoWidth", txEd);
            juce::MidiBuffer cc74;
            cc74.addEvent(juce::MidiMessage::controllerEvent(1, 74, 0), 0);
            proc.processBlock(mlBuf, cc74);
            if (proc.midiCc().isLearning()
                || proc.midiCc().assignment("stereoWidth") != 74
                || std::abs(proc.midiCc().valueFor("stereoWidth")) > 0.02f
                || !proc.midiCc().flushHostNotification()
                || proc.midiCc().hasMapping(0))
                return fail("MIDI Learn failed to rebind to CC 74 or clear previous CC mask");

            proc.midiCc().assignCc("stereoWidth", -1);
            if (proc.midiCc().assignment("stereoWidth") != -1
                || proc.midiCc().hasMapping(74)
                || std::abs(proc.midiCc().valueFor("stereoWidth") - 1.0f) > 0.02f)
                return fail("MIDI Unlearn did not clear mapping or restore host value");

            txEd->setOverlayMode(3);
            proc.midiCc().cancelLearn();
            const int overlayChildren = txEd->getNumChildComponents();
            proc.midiCc().startLearn("tg1_vol", txEd);
            if (txEd->getNumChildComponents() != overlayChildren + 1)
                return fail("MIDI Learn banner did not attach with FM Edit overlay open");
            const bool escConsumed = txEd->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
            if (!escConsumed || proc.midiCc().isLearning() || txEd->getNumChildComponents() != overlayChildren)
                return fail("Esc did not cancel MIDI Learn and detach banner cleanly");
            txEd->setOverlayMode(0);
        }
    }

    if (tx802::faceplate::validateLayout().isNotEmpty())
        return fail(tx802::faceplate::validateLayout().toRawUTF8());
    if (tx802::faceplate::validateLabels().isNotEmpty())
        return fail(tx802::faceplate::validateLabels().toRawUTF8());
    if (tx802::faceplate::material(tx802::faceplate::MaterialId::ChassisPaint).roughness != 0.62f)
        return fail("chassis roughness");
    if (tx802::faceplate::kLedOn != 0xFFE23A2Eu)
        return fail("LED must be LN242RP red");
    if (tx802::faceplate::primary(tx802::PanelKey::Store) != "STORE/COMPARE")
        return fail("STORE/COMPARE key top");
    if (tx802::faceplate::panelKeyPx(tx802::PanelKey::TG1).getY()
            <= tx802::faceplate::silkPx(tx802::faceplate::SilkId::LcdBezel).getBottom())
        return fail("TG row must sit below the LCD");

    {
        tx802::faceplate::ChassisBake bake;
        auto first = bake.litChassis(1440, 267);
        if (first.getWidth() != 1440 || first.isNull())
            return fail("chassis bake size");
        bake.litChassis(1440, 267);
        if (bake.bakeCount() != 1)
            return fail("chassis rebaked at the same size");
        const auto px = first.getPixelAt(720, 20);
        if (px.getBrightness() > 0.25f)
            return fail("open plate should be matte black, not a gray UI panel");
    }

    {
        tx802::faceplate::ChassisBake caps;
        tx802::faceplate::FaceplateView upView;
        juce::Image upImg(juce::Image::ARGB, 1440, 267, true);
        tx802::faceplate::FaceplateFrame::composite(upImg, upView, caps, nullptr);
        const auto store = tx802::faceplate::panelKeyPx(tx802::PanelKey::Store);
        const auto up = upImg.getPixelAt(store.getCentreX(), store.getCentreY());

        tx802::faceplate::FaceplateView downView;
        downView.keyDown[static_cast<size_t>(tx802::PanelKey::Store)] = true;
        juce::Image downImg(juce::Image::ARGB, 1440, 267, true);
        tx802::faceplate::FaceplateFrame::composite(downImg, downView, caps, nullptr);
        const auto down = downImg.getPixelAt(store.getCentreX(), store.getCentreY());
        if (down.getBrightness() + 0.02f >= up.getBrightness())
            return fail("a held STORE/COMPARE cap must sit darker in the well");

        const auto model = tx802::faceplate::silkPx(tx802::faceplate::SilkId::Model);
        const auto word = upImg.getPixelAt(model.getCentreX(), model.getCentreY());
        if (word.getRed() <= word.getGreen() + 40)
            return fail("TX802 wordmark must stay red");
    }

    {
        auto dist2 = [](juce::Colour a, juce::Colour b) {
            const int dr = static_cast<int>(a.getRed()) - static_cast<int>(b.getRed());
            const int dg = static_cast<int>(a.getGreen()) - static_cast<int>(b.getGreen());
            const int db = static_cast<int>(a.getBlue()) - static_cast<int>(b.getBlue());
            return dr * dr + dg * dg + db * db;
        };
        auto litDotOfA = []() {
            const auto glass = tx802::faceplate::silkPx(tx802::faceplate::SilkId::LcdGlass);
            const auto active = glass.reduced(4);
            const float cellW = static_cast<float>(active.getWidth()) / 40.0f;
            const float cellH = static_cast<float>(active.getHeight()) / 2.0f;
            const float charW = cellW * 0.84f;
            const float charH = cellH * 0.82f;
            const float dotW = charW / 5.0f;
            const float dotH = charH / 8.0f;
            const float padX = (cellW - charW) * 0.5f;
            const float padY = (cellH - charH) * 0.5f;
            const auto glyph = tx802::HD44780::getGlyph(static_cast<uint8_t>('A'), {});
            for (int py = 0; py < 8; ++py) {
                const uint8_t bits = glyph[static_cast<size_t>(py)];
                for (int px = 0; px < 5; ++px) {
                    if (((bits >> (4 - px)) & 1) == 0) continue;
                    const float dx = static_cast<float>(active.getX()) + padX + static_cast<float>(px) * dotW;
                    const float dy = static_cast<float>(active.getY()) + padY + static_cast<float>(py) * dotH;
                    const int x0 = static_cast<int>(std::floor(dx));
                    const int y0 = static_cast<int>(std::floor(dy));
                    const int x1 = std::max(x0 + 1, static_cast<int>(std::floor(dx + dotW)));
                    const int y1 = std::max(y0 + 1, static_cast<int>(std::floor(dy + dotH)));
                    return juce::Point<int>((x0 + x1) / 2, (y0 + y1) / 2);
                }
            }
            return juce::Point<int>(active.getX(), active.getY());
        };

        tx802::faceplate::ChassisBake lcdBake;
        tx802::faceplate::FaceplateView view;
        view.romLoaded = true;
        view.displayOn = true;
        view.lcd.line0[0] = 'A';
        view.tgLedOn[0] = true;
        juce::Image litImg(juce::Image::ARGB, 1440, 267, true);
        tx802::faceplate::FaceplateFrame::composite(litImg, view, lcdBake, nullptr);
        const auto dot = litDotOfA();
        const auto glass = tx802::faceplate::silkPx(tx802::faceplate::SilkId::LcdGlass);
        const auto glyphPx = litImg.getPixelAt(dot.x, dot.y);
        const auto marginPx = litImg.getPixelAt(glass.getX() + 2, glass.getY() + 2);
        if (glyphPx.getBrightness() >= marginPx.getBrightness())
            return fail("lit LCD glyph must be darker than the backlight");
        const auto led = tx802::faceplate::tgLedPx(0);
        const auto ledPx = litImg.getPixelAt(led.getCentreX(), led.getCentreY());
        const auto red = juce::Colour(tx802::faceplate::kLedOn);
        const auto mint = juce::Colour(0xFF52FFA6);
        if (dist2(ledPx, red) >= dist2(ledPx, mint))
            return fail("TG lamp must be LN242RP red");

        tx802::faceplate::FaceplateView off;
        juce::Image offImg(juce::Image::ARGB, 1440, 267, true);
        tx802::faceplate::FaceplateFrame::composite(offImg, off, lcdBake, nullptr);
        if (offImg.getPixelAt(glass.getCentreX(), glass.getCentreY()).getBrightness() >= 0.2f)
            return fail("unpowered LCD glass must stay dark");
    }

    {
        tx802::faceplate::FaceplateView dark;
        for (int i = 0; i < 32; ++i) dark.keyDown[static_cast<size_t>(i)] = true;
        auto mask = tx802::faceplate::BloomPass::makeEmissive(dark, 1440, 267);
        if (mask.getPixelAt(mask.getWidth() / 2, mask.getHeight() / 2).getAlpha() != 0)
            return fail("held keys must not be emissive");

        tx802::faceplate::FaceplateView lit;
        lit.romLoaded = true;
        lit.displayOn = true;
        lit.lcd.line0[0] = 'A';
        lit.tgLedOn[0] = true;
        auto em = tx802::faceplate::BloomPass::makeEmissive(lit, 1440, 267);
        const auto model = tx802::faceplate::silkPx(tx802::faceplate::SilkId::Model);
        const int mx = model.getCentreX() * em.getWidth() / 1440;
        const int my = model.getCentreY() * em.getHeight() / 267;
        if (em.getPixelAt(mx, my).getAlpha() != 0)
            return fail("TX802 wordmark must not be in the emissive mask");

        juce::Image dot(juce::Image::ARGB, 32, 32, true);
        dot.setPixelAt(16, 16, juce::Colours::white);
        tx802::faceplate::BloomPass::kawaseCpu(dot);
        if (dot.getPixelAt(16, 16).getBrightness() <= dot.getPixelAt(4, 4).getBrightness())
            return fail("Kawase must spread a point into a halo");

        tx802::faceplate::ChassisBake bloomBake;
        juce::Image bloomImg(juce::Image::ARGB, 1440, 267, true);
        tx802::faceplate::FaceplateFrame::composite(bloomImg, lit, bloomBake, nullptr);
        const auto glass = tx802::faceplate::silkPx(tx802::faceplate::SilkId::LcdGlass);
        const auto bezel = tx802::faceplate::silkPx(tx802::faceplate::SilkId::LcdBezel);
        auto glyphDot = [&]() {
            const auto active = glass.reduced(4);
            const float cellW = static_cast<float>(active.getWidth()) / 40.0f;
            const float cellH = static_cast<float>(active.getHeight()) / 2.0f;
            const float charW = cellW * 0.84f;
            const float charH = cellH * 0.82f;
            const float dotW = charW / 5.0f;
            const float dotH = charH / 8.0f;
            const float padX = (cellW - charW) * 0.5f;
            const float padY = (cellH - charH) * 0.5f;
            const auto glyph = tx802::HD44780::getGlyph(static_cast<uint8_t>('A'), {});
            for (int py = 0; py < 8; ++py) {
                const uint8_t bits = glyph[static_cast<size_t>(py)];
                for (int px = 0; px < 5; ++px) {
                    if (((bits >> (4 - px)) & 1) == 0) continue;
                    const float dx = static_cast<float>(active.getX()) + padX + static_cast<float>(px) * dotW;
                    const float dy = static_cast<float>(active.getY()) + padY + static_cast<float>(py) * dotH;
                    const int x0 = static_cast<int>(std::floor(dx));
                    const int y0 = static_cast<int>(std::floor(dy));
                    const int x1 = std::max(x0 + 1, static_cast<int>(std::floor(dx + dotW)));
                    const int y1 = std::max(y0 + 1, static_cast<int>(std::floor(dy + dotH)));
                    return juce::Point<int>((x0 + x1) / 2, (y0 + y1) / 2);
                }
            }
            return juce::Point<int>(glass.getCentreX(), glass.getCentreY());
        }();
        if (bloomImg.getPixelAt(glyphDot.x, glyphDot.y).getBrightness()
                >= bloomImg.getPixelAt(glass.getX() + 2, glass.getY() + 2).getBrightness())
            return fail("bloom must not turn LCD glyphs into lamps");
        const int outsideX = bezel.getCentreX();
        const int outsideY = std::max(0, bezel.getY() - 10);
        if (bloomImg.getPixelAt(outsideX, outsideY).getBrightness()
                <= bloomImg.getPixelAt(1, 1).getBrightness())
            return fail("LCD halo must brighten the plate outside the bezel");

        std::array<double, 20> samples{};
        for (int i = 0; i < 20; ++i) {
            juce::Image frame(juce::Image::ARGB, 1440, 267, true);
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            tx802::faceplate::FaceplateFrame::composite(frame, lit, bloomBake, nullptr);
            samples[static_cast<size_t>(i)] = juce::Time::getMillisecondCounterHiRes() - t0;
        }
        std::sort(samples.begin(), samples.end());
        const double median = 0.5 * (samples[9] + samples[10]);
        const double maxMedianMs = juce::SystemStats::getEnvironmentVariable("CI", {}).isNotEmpty() ? 80.0 : 16.0;
        if (median > maxMedianMs)
            return fail("composite median exceeds budget");
    }

    // A 0 dBFS note with the slowest EG release (rate 0) and the maximum Post-FX ring ends within the tail.
    {
        const double tail = proc.getTailLengthSeconds();
        constexpr double sr = 48000.0;
        constexpr int kBlock = 480;
        tx802::YM2604_OPS2 eng;
        eng.setHostSampleRate(sr);
        eng.setMixLatch1(0xFE);
        eng.setMixLatch2(0xFE);
        auto send = [&eng](uint8_t cmd, std::initializer_list<uint8_t> data) {
            eng.receiveSubCpuByte(false, cmd);
            for (const uint8_t d : data) eng.receiveSubCpuByte(true, d);
        };
        // TG 1 plays one carrier with R4 = 0. At 120 Hz, both delay taps hold whole cycles, so the echoes add in phase.
        send(0x5F, {0});
        send(0x0F, {0x40});
        send(0x0E, {5});
        send(0x00, {63, 63, 63, 0});
        send(0x04, {0, 0, 0, 63});
        send(0x08, {0, 0});
        send(0x0B, {0x40});
        send(0x1E, {0});
        send(0x1F, {31 << 3});
        send(0x57, {0, 0});
        send(0x72, {0});
        send(0x73, {0x85, 0x2E});
        send(0x74, {0x85, 0x2E});
        send(0x75, {255, 255, 255, 255, 255, 0x04});
        send(0x81, {0x00});
        std::vector<float> l(4096), r(4096);
        eng.renderBlock(l.data(), r.data(), 4096);
        float peak = 0.0f;
        for (size_t i = 2048; i < 4096; ++i)
            peak = std::max({peak, std::abs(l[i]), std::abs(r[i])});
        const float gain = 1.0f / peak;
        suite::PostFxRack fx;
        fx.prepare(sr);
        suite::PostFxRack::Params fxp;
        fxp.enabled = true;
        fxp.delayOn = true;
        fxp.delayDiv = 5; // A half note at 30 BPM clamps to the 1.9 s maximum.
        fxp.delayFeedback = 0.88f;
        fxp.delayDamp = 0.0f;
        fxp.delayMix = 1.0f;
        fxp.reverbOn = true;
        fxp.reverbSize = 0.95f;
        fxp.reverbDamp = 0.0f;
        fxp.reverbMix = 1.0f;
        const int noteOff = static_cast<int>(2.0 * sr);
        const int total = static_cast<int>((2.0 + tail + 5.0) * sr);
        int lastLoud = 0;
        for (int start = 0; start < total; start += kBlock) {
            if (start == noteOff)
                send(0x71, {0x02});
            eng.renderBlock(l.data(), r.data(), kBlock);
            for (int i = 0; i < kBlock; ++i) {
                l[size_t(i)] *= gain;
                r[size_t(i)] *= gain;
            }
            fx.process(l.data(), r.data(), kBlock, fxp, 30.0);
            for (int i = 0; i < kBlock; ++i)
                if (std::max(std::abs(l[size_t(i)]), std::abs(r[size_t(i)])) >= 1.0e-3f)
                    lastLoud = start + i;
        }
        const double ring = (lastLoud - noteOff) / sr;
        std::cout << "Tail: output falls below -60 dBFS " << ring << " s after note-off; tail " << tail << " s\n";
        if (ring >= tail)
            return fail("The slowest EG release through the Post-FX must end within the reported tail");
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
#if JUCE_LINUX
    juce::JUCEApplicationBase::createInstance = []() -> juce::JUCEApplicationBase* { return nullptr; };
#endif
    juce::ScopedJuceInitialiser_GUI juceInit;

    bool verifyUi = false;
    bool showcase = false;
    int overlayMode = 0;
    float uiScale = 1.0f;
    juce::String outPath = "docs/screenshots/preview.png";
    juce::String romPath;

    for (int i = 1; i < argc; ++i) {
        juce::String arg(argv[i]);
        if (arg == "--verify-ui") verifyUi = true;
        else if (arg == "--showcase") showcase = true;
        else if (arg == "--overlay" && i + 1 < argc) overlayMode = juce::String(argv[++i]).getIntValue();
        else if (arg == "--scale" && i + 1 < argc) uiScale = juce::String(argv[++i]).getFloatValue();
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
    txEd->applyScale(uiScale);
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
