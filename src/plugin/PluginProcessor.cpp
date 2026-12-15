#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <algorithm>

namespace tx802 {

juce::AudioProcessorValueTreeState::ParameterLayout OpenAMTX802Processor::createParameterLayout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"masterGain", 1}, "Master Volume",
        juce::NormalisableRange<float>(0.0f, 1.5f, 0.01f), 1.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"stereoWidth", 1}, "Stereo Mix Width",
        juce::NormalisableRange<float>(0.0f, 1.5f, 0.01f), 1.0f));
    params.push_back(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{"authenticDac", 1}, "PCM54HP 16-Bit DAC", true));
    return {params.begin(), params.end()};
}

OpenAMTX802Processor::OpenAMTX802Processor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts_(*this, nullptr, "OpenAM_TX802_State", createParameterLayout())
{
    latchedKeys_.fill(false);

    board_.setMidiOutCallback([this](uint8_t byte) {
        if (pendingMidiOut_.size() < 4096)
            pendingMidiOut_.push_back(byte);
    });

    autoDiscoverAndLoadRom();
    {
        juce::ScopedLock sl(boardLock_);
        captureSnapshotLocked();
    }
}

OpenAMTX802Processor::~OpenAMTX802Processor() = default;

bool OpenAMTX802Processor::tryLoadRomBytes(const std::vector<uint8_t>& bytes, const juce::String& sourceName, juce::String& msg) {
    if (bytes.size() != TX802Board::PROG_ROM_SIZE) {
        msg = "Expected 32 KB (32768 byte) TX802 ROM image.";
        return false;
    }

    juce::ScopedLock sl(boardLock_);
    if (board_.loadProgramRom(bytes)) {
        loadedRomName_ = sourceName;
        board_.powerOn(false);
        captureSnapshotLocked();
        msg = "Loaded TX802 Program ROM (" + juce::String(board_.romVersionString()) + ")";
        return true;
    }

    // Fallback: could be an original 32 KB IC7/IC10 Companion Data ROM
    if (board_.isRomLoaded() && board_.loadCompanionDataRom(bytes)) {
        board_.powerOn(false);
        captureSnapshotLocked();
        msg = "Loaded 32 KB IC7/IC10 Companion Data ROM: " + sourceName;
        return true;
    }

    msg = "File is 32 KB but not a valid Yamaha TX802 XB224 Program ROM.";
    return false;
}

bool OpenAMTX802Processor::tryLoadZipArchive(const juce::File& zipFile, juce::String& msg) {
    juce::ZipFile zip(zipFile);
    if (zip.getNumEntries() <= 0) {
        msg = "Could not open ZIP archive.";
        return false;
    }

    for (int i = 0; i < zip.getNumEntries(); ++i) {
        const auto* entry = zip.getEntry(i);
        if (!entry || entry->uncompressedSize != static_cast<int64_t>(TX802Board::PROG_ROM_SIZE))
            continue;
        auto stream = std::unique_ptr<juce::InputStream>(zip.createStreamForEntry(i));
        if (!stream) continue;
        std::vector<uint8_t> bytes(TX802Board::PROG_ROM_SIZE);
        if (stream->read(bytes.data(), static_cast<int>(bytes.size())) == static_cast<int>(bytes.size())) {
            juce::String innerMsg;
            if (tryLoadRomBytes(bytes, juce::File(entry->filename).getFileName(), innerMsg)) {
                loadedRomPath_ = zipFile.getFullPathName();
                msg = innerMsg;
                return true;
            }
        }
    }
    msg = "No valid 32 KB TX802 XB224 ROM found inside ZIP archive.";
    return false;
}

bool OpenAMTX802Processor::loadFileFromDisk(const juce::File& file, juce::String& resultMessage) {
    if (!file.existsAsFile()) {
        resultMessage = "File not found.";
        return false;
    }

    auto ext = file.getFileExtension().toLowerCase();
    if (ext == ".zip") {
        return tryLoadZipArchive(file, resultMessage);
    }

    if (ext == ".syx") {
        juce::MemoryBlock mb;
        if (!file.loadFileAsData(mb) || mb.getSize() == 0) {
            resultMessage = "Failed to read SysEx file.";
            return false;
        }
        juce::ScopedLock sl(boardLock_);
        if (!board_.isRomLoaded()) {
            resultMessage = "Load the TX802 XB224 ROM first before importing SysEx.";
            return false;
        }
        board_.sendMidiBytes(static_cast<const uint8_t*>(mb.getData()), mb.getSize());
        midiActivityHoldSamples_ = static_cast<int>(currentSampleRate_ * 0.25);
        resultMessage = "Streaming " + juce::String(mb.getSize()) + " SysEx bytes to TX802 MIDI UART.";
        return true;
    }

    juce::MemoryBlock mb;
    if (!file.loadFileAsData(mb)) {
        resultMessage = "Failed to read ROM file.";
        return false;
    }
    std::vector<uint8_t> bytes(mb.getSize());
    std::memcpy(bytes.data(), mb.getData(), mb.getSize());
    if (tryLoadRomBytes(bytes, file.getFileName(), resultMessage)) {
        loadedRomPath_ = file.getFullPathName();
        return true;
    }
    return false;
}

bool OpenAMTX802Processor::autoDiscoverAndLoadRom() {
    std::vector<juce::File> searchDirs;
    searchDirs.push_back(juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                             .getChildFile("OpenAM-TX802").getChildFile("ROMs"));
    searchDirs.push_back(juce::File::getSpecialLocation(juce::File::userHomeDirectory)
                             .getChildFile("Downloads"));
    searchDirs.push_back(juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory());
    searchDirs.push_back(juce::File::getSpecialLocation(juce::File::currentApplicationFile).getParentDirectory());

    juce::String msg;
    for (const auto& dir : searchDirs) {
        if (!dir.isDirectory()) continue;
        // Check .bin / .rom first, then .zip matching tx802/xb224
        for (const auto& f : dir.findChildFiles(juce::File::findFiles, false, "*.bin;*.rom;*.zip")) {
            auto lower = f.getFileName().toLowerCase();
            if (lower.contains("tx802") || lower.contains("xb224") || lower.contains("802")) {
                if (loadFileFromDisk(f, msg))
                    return true;
            }
        }
    }
    return false;
}

void OpenAMTX802Processor::prepareToPlay(double sampleRate, int /*samplesPerBlock*/) {
    currentSampleRate_ = sampleRate > 0 ? sampleRate : 48000.0;
    juce::ScopedLock sl(boardLock_);
    board_.synth().setHostSampleRate(currentSampleRate_);
}

void OpenAMTX802Processor::releaseResources() {}

bool OpenAMTX802Processor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void OpenAMTX802Processor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    buffer.clear();

    if (buffer.getNumChannels() < 2 || numSamples <= 0)
        return;

    float gain = apvts_.getRawParameterValue("masterGain")->load();
    float width = apvts_.getRawParameterValue("stereoWidth")->load();
    bool dac16 = apvts_.getRawParameterValue("authenticDac")->load() > 0.5f;

    juce::ScopedLock sl(boardLock_);
    board_.synth().setMasterGain(gain);
    board_.synth().setStereoWidth(width);
    board_.synth().setAuthenticDac16(dac16);

    // Handle active test chord auto-release timer
    if (testChordActive_) {
        if (testChordRemainingSamples_ <= numSamples) {
            for (uint8_t n : kTestChordNotes) {
                board_.sendMidiNoteOff(0, n);
                activeMidiNotes_[n] = false;
            }
            testChordActive_ = false;
            testChordRemainingSamples_ = 0;
        } else {
            testChordRemainingSamples_ -= numSamples;
        }
    }

    // Stream host MIDI events into the TX802 HD63B03Y SCI UART at their exact sample offsets
    float* outL = buffer.getWritePointer(0);
    float* outR = buffer.getWritePointer(1);

    int cursor = 0;
    for (const auto metadata : midiMessages) {
        int evPos = std::clamp(metadata.samplePosition, cursor, numSamples);
        if (evPos > cursor) {
            board_.processAudio(outL + cursor, outR + cursor, evPos - cursor, currentSampleRate_);
            cursor = evPos;
        }
        const auto msg = metadata.getMessage();
        const uint8_t* raw = msg.getRawData();
        int rawSize = msg.getRawDataSize();
        if (raw && rawSize > 0) {
            board_.sendMidiBytes(raw, static_cast<size_t>(rawSize));
            if (msg.isNoteOn()) {
                int nn = msg.getNoteNumber();
                if (nn >= 0 && nn < 128) activeMidiNotes_[static_cast<size_t>(nn)] = true;
            } else if (msg.isNoteOff()) {
                int nn = msg.getNoteNumber();
                if (nn >= 0 && nn < 128) activeMidiNotes_[static_cast<size_t>(nn)] = false;
            } else if (msg.isAllNotesOff() || msg.isAllSoundOff()) {
                activeMidiNotes_.fill(false);
            }
            midiActivityHoldSamples_ = static_cast<int>(currentSampleRate_ * 0.12);
        }
    }

    if (cursor < numSamples) {
        board_.processAudio(outL + cursor, outR + cursor, numSamples - cursor, currentSampleRate_);
    }

    // Emit any outgoing MIDI/SysEx bytes produced by the TX802 SCI transmitter
    midiMessages.clear();
    if (!pendingMidiOut_.empty()) {
        // Basic framing for SysEx or short messages emitted by firmware
        size_t i = 0;
        while (i < pendingMidiOut_.size()) {
            uint8_t b = pendingMidiOut_[i];
            if (b == 0xF0) {
                size_t end = i + 1;
                while (end < pendingMidiOut_.size() && pendingMidiOut_[end] != 0xF7) ++end;
                if (end < pendingMidiOut_.size()) {
                    midiMessages.addEvent(juce::MidiMessage(pendingMidiOut_.data() + i, static_cast<int>(end - i + 1)), 0);
                    i = end + 1;
                    continue;
                }
                break;
            }
            ++i;
        }
        pendingMidiOut_.clear();
    }

    if (midiActivityHoldSamples_ > 0)
        midiActivityHoldSamples_ = std::max(0, midiActivityHoldSamples_ - numSamples);

    captureSnapshotLocked();
    board_.synth().decayMeters(0.84f);
}

void OpenAMTX802Processor::captureSnapshotLocked() {
    UiSnapshot s;
    s.lcd = board_.lcd().snapshot();
    auto tel = board_.synth().getTelemetry();
    for (int i = 0; i < 8; ++i) {
        s.tgs[i].voiceName = board_.tgVoiceName(i);
        s.tgs[i].voiceNum = board_.tgVoiceNumber(i);
        s.tgs[i].rxCh = board_.tgMidiChannel(i);
        s.tgs[i].outAssign = board_.tgOutputAssign(i);
        s.tgs[i].volume = board_.tgOutputVolume(i);
        s.tgs[i].groupMaster = board_.tgGroupMaster(i);
        s.tgs[i].peak = tel.tgPeak[i];
        s.tgs[i].led = tel.tgLed[i];
        s.tgs[i].activeVoices = tel.tgActiveVoices[i];
    }
    s.totalActiveVoices = tel.totalActiveVoices;
    s.peakL = tel.peakL;
    s.peakR = tel.peakR;
    s.currentPerf = board_.currentPerformanceNumber();
    s.currentMode = board_.currentMode();
    s.selectedTg = board_.currentSelectedTg();
    s.voiceInspector = board_.inspectTgVoice(s.selectedTg);
    s.mixLatch1 = board_.synth().mixLatch1();
    s.mixLatch2 = board_.synth().mixLatch2();
    s.perfName = board_.currentPerformanceName();
    s.romVersion = board_.romVersionString();
    s.romFileName = loadedRomName_.toStdString();
    s.romLoaded = board_.isRomLoaded();
    s.customDataRomLoaded = board_.dataRom().isCustomLoaded();
    s.midiActivity = midiActivityHoldSamples_ > 0;
    s.subCpuCommands = tel.subCpuCommands;
    s.activeNotes = activeMidiNotes_;

    const juce::SpinLock::ScopedLockType sl(snapLock_);
    cachedSnap_ = std::move(s);
}

OpenAMTX802Processor::UiSnapshot OpenAMTX802Processor::getUiSnapshot() {
    const juce::SpinLock::ScopedLockType sl(snapLock_);
    return cachedSnap_;
}

void OpenAMTX802Processor::setPanelKey(PanelKey key, bool down) {
    juce::ScopedLock sl(boardLock_);
    uint8_t idx = static_cast<uint8_t>(key);
    if (idx < 32 && latchedKeys_[idx]) {
        board_.setKeyDown(key, true);
        return;
    }
    board_.setKeyDown(key, down);
}

void OpenAMTX802Processor::pressPanelKey(PanelKey key, int holdMs) {
    juce::ScopedLock sl(boardLock_);
    board_.pressKey(key, holdMs);
}

void OpenAMTX802Processor::toggleLatchKey(PanelKey key) {
    juce::ScopedLock sl(boardLock_);
    uint8_t idx = static_cast<uint8_t>(key);
    if (idx >= 32) return;
    latchedKeys_[idx] = !latchedKeys_[idx];
    board_.setKeyDown(key, latchedKeys_[idx]);
}

bool OpenAMTX802Processor::isKeyLatched(PanelKey key) const {
    uint8_t idx = static_cast<uint8_t>(key);
    return idx < 32 ? latchedKeys_[idx] : false;
}

bool OpenAMTX802Processor::hasAnyLatchedKey() const {
    for (bool b : latchedKeys_) if (b) return true;
    return false;
}

void OpenAMTX802Processor::clearLatchedKeys() {
    juce::ScopedLock sl(boardLock_);
    latchedKeys_.fill(false);
    board_.releaseAllKeys();
}

void OpenAMTX802Processor::sendVirtualPitchBend(int value14Bit) {
    juce::ScopedLock sl(boardLock_);
    if (!board_.isRomLoaded()) return;
    board_.sendMidiPitchBend(0, value14Bit);
    midiActivityHoldSamples_ = static_cast<int>(currentSampleRate_ * 0.12);
}

void OpenAMTX802Processor::sendVirtualModWheel(int value7Bit) {
    juce::ScopedLock sl(boardLock_);
    if (!board_.isRomLoaded()) return;
    board_.sendMidiCC(0, 1, static_cast<uint8_t>(std::clamp(value7Bit, 0, 127)));
    midiActivityHoldSamples_ = static_cast<int>(currentSampleRate_ * 0.12);
}

void OpenAMTX802Processor::midiPanic() {
    juce::ScopedLock sl(boardLock_);
    latchedKeys_.fill(false);
    activeMidiNotes_.fill(false);
    board_.releaseAllKeys();
    testChordActive_ = false;
    testChordRemainingSamples_ = 0;
    if (!board_.isRomLoaded()) return;
    for (uint8_t ch = 0; ch < 16; ++ch) {
        board_.sendMidiCC(ch, 64, 0);   // Sustain pedal off
        board_.sendMidiCC(ch, 123, 0);  // All Notes Off
    }
    board_.sendMidiPitchBend(0, 8192);
    board_.sendMidiCC(0, 1, 0);
}

juce::StringArray OpenAMTX802Processor::getAllPerformanceNames() {
    juce::StringArray arr;
    juce::ScopedLock sl(boardLock_);
    auto sram = board_.saveSramState();
    for (int idx = 0; idx < 64; ++idx) {
        size_t off = (0x4066 - 0x2000) + static_cast<size_t>(idx) * 84 + 64;
        std::string nm;
        for (int i = 0; i < 20; ++i) {
            uint8_t c = sram[off + i];
            nm.push_back((c >= 0x20 && c <= 0x7E) ? static_cast<char>(c) : ' ');
        }
        arr.add(juce::String(idx + 1).paddedLeft('0', 2) + " : " + juce::String(nm).trimEnd());
    }
    return arr;
}

void OpenAMTX802Processor::reboot(bool holdDiag89) {
    juce::ScopedLock sl(boardLock_);
    latchedKeys_.fill(false);
    activeMidiNotes_.fill(false);
    testChordActive_ = false;
    board_.powerOn(holdDiag89);
    captureSnapshotLocked();
}

void OpenAMTX802Processor::factoryResetSram() {
    juce::ScopedLock sl(boardLock_);
    latchedKeys_.fill(false);
    activeMidiNotes_.fill(false);
    testChordActive_ = false;
    board_.initializeFactorySram();
    if (board_.isRomLoaded())
        board_.powerOn(false);
    captureSnapshotLocked();
}

void OpenAMTX802Processor::triggerTestChord() {
    juce::ScopedLock sl(boardLock_);
    if (!board_.isRomLoaded()) return;
    for (uint8_t n : kTestChordNotes) {
        board_.sendMidiNoteOff(0, n);
        board_.sendMidiNoteOn(0, n, 108);
        activeMidiNotes_[n] = true;
    }
    testChordActive_ = true;
    testChordRemainingSamples_ = static_cast<int>(currentSampleRate_ * 1.15);
    midiActivityHoldSamples_ = static_cast<int>(currentSampleRate_ * 0.25);
}

void OpenAMTX802Processor::sendVirtualMidiNote(int midiNote, bool isOn, int velocity) {
    juce::ScopedLock sl(boardLock_);
    if (!board_.isRomLoaded()) return;
    uint8_t n = static_cast<uint8_t>(std::clamp(midiNote, 0, 127));
    activeMidiNotes_[n] = isOn;
    if (isOn)
        board_.sendMidiNoteOn(0, n, static_cast<uint8_t>(std::clamp(velocity, 1, 127)));
    else
        board_.sendMidiNoteOff(0, n);
    midiActivityHoldSamples_ = static_cast<int>(currentSampleRate_ * 0.12);
}

void OpenAMTX802Processor::selectPerformance(int perfIndex0to63) {
    juce::ScopedLock sl(boardLock_);
    if (!board_.isRomLoaded()) return;
    int target = std::clamp(perfIndex0to63, 0, 63);
    // Route authentically through the TX802 hardware panel keys:
    // PerfSelect -> (tens digit if >=10) -> ones digit -> Enter!
    board_.releaseAllKeys();
    board_.pressKey(PanelKey::PerfSelect, 35);
    board_.runMilliseconds(65.0);
    int num = target + 1;
    if (num >= 10) {
        board_.pressKey(static_cast<PanelKey>(num / 10), 35);
        board_.runMilliseconds(65.0);
    }
    board_.pressKey(static_cast<PanelKey>(num % 10), 35);
    board_.runMilliseconds(65.0);
    board_.pressKey(PanelKey::Enter, 40);
    board_.runMilliseconds(60.0);
    // Wait until the 2 MHz HD63B03Y finishes unpacking and uploading all active TGs (1-group ~70ms, 8-group ~260ms)
    uint64_t prevCmds = board_.synth().getTelemetry().subCpuCommands;
    int quietSlices = 0;
    for (int slice = 0; slice < 24; ++slice) {
        board_.runMilliseconds(15.0);
        uint64_t curCmds = board_.synth().getTelemetry().subCpuCommands;
        if (curCmds == prevCmds) {
            if (++quietSlices >= 2) break;
        } else {
            prevCmds = curCmds;
            quietSlices = 0;
        }
    }
    captureSnapshotLocked();
}

int OpenAMTX802Processor::getCurrentProgram() {
    return static_cast<int>(getUiSnapshot().currentPerf);
}

void OpenAMTX802Processor::setCurrentProgram(int index) {
    selectPerformance(index);
}

const juce::String OpenAMTX802Processor::getProgramName(int index) {
    juce::ScopedLock sl(boardLock_);
    int idx = std::clamp(index, 0, 63);
    auto sram = board_.saveSramState();
    size_t off = (0x4066 - 0x2000) + static_cast<size_t>(idx) * 84 + 64;
    std::string nm;
    for (int i = 0; i < 20; ++i) {
        uint8_t c = sram[off + i];
        nm.push_back((c >= 0x20 && c <= 0x7E) ? static_cast<char>(c) : ' ');
    }
    return juce::String(idx + 1).paddedLeft('0', 2) + " " + juce::String(nm).trimEnd();
}

void OpenAMTX802Processor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = apvts_.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    if (!xml) return;

    juce::ScopedLock sl(boardLock_);
    auto sram = board_.saveSramState();
    xml->setAttribute("sramBase64", juce::Base64::toBase64(sram.data(), sram.size()));
    xml->setAttribute("romPath", loadedRomPath_);
    copyXmlToBinary(*xml, destData);
}

void OpenAMTX802Processor::setStateInformation(const void* data, int sizeInBytes) {
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (!xml || !xml->hasTagName(apvts_.state.getType()))
        return;

    apvts_.replaceState(juce::ValueTree::fromXml(*xml));

    auto savedRomPath = xml->getStringAttribute("romPath");
    if (savedRomPath.isNotEmpty() && !board_.isRomLoaded()) {
        juce::String msg;
        loadFileFromDisk(juce::File(savedRomPath), msg);
    }

    auto sramB64 = xml->getStringAttribute("sramBase64");
    if (sramB64.isNotEmpty()) {
        juce::MemoryOutputStream mos;
        if (juce::Base64::convertFromBase64(mos, sramB64) && mos.getDataSize() == TX802Board::SRAM_SIZE) {
            std::vector<uint8_t> bytes(TX802Board::SRAM_SIZE);
            std::memcpy(bytes.data(), mos.getData(), TX802Board::SRAM_SIZE);
            juce::ScopedLock sl(boardLock_);
            board_.loadSramState(bytes);
            if (board_.isRomLoaded())
                board_.powerOn(false);
            captureSnapshotLocked();
        }
    }
}

void OpenAMTX802Processor::lockAndRunBoard(std::function<void(TX802Board&)> fn) {
    juce::ScopedLock sl(boardLock_);
    fn(board_);
    captureSnapshotLocked();
}

juce::AudioProcessorEditor* OpenAMTX802Processor::createEditor() {
    return new OpenAMTX802Editor(*this);
}

} // namespace tx802

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new tx802::OpenAMTX802Processor();
}
