#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Tx802PresetData.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
#include <immintrin.h>
#endif

namespace tx802 {

namespace {

void copyStrToFixed(char* dst, size_t dstSize, const std::string& src) {
    if (dstSize == 0) return;
    const size_t n = std::min(dstSize - 1, src.size());
    if (n > 0) std::memcpy(dst, src.data(), n);
    dst[n] = '\0';
}

void copyStrToFixed(char* dst, size_t dstSize, const char* src) {
    if (dstSize == 0) return;
    if (src == nullptr) { dst[0] = '\0'; return; }
    const size_t len = std::strlen(src);
    const size_t n = std::min(dstSize - 1, len);
    if (n > 0) std::memcpy(dst, src, n);
    dst[n] = '\0';
}

juce::String inferCategory(const juce::String& name) {
    const auto u = name.toUpperCase();
    if (u.contains("BASS")) return "Bass";
    if (u.contains("LEAD") || u.contains("SOLO") || u.contains("SYNC")) return "Lead";
    if (u.contains("PAD") || u.contains("ATMOS") || u.contains("WARM")) return "Pad";
    if (u.contains("PIANO") || u.contains("EP") || u.contains("CLAV") || u.contains("ORGAN") || u.contains("HARPSI") || u.contains("KEY")) return "Keys";
    if (u.contains("PLUCK") || u.contains("GUITAR") || u.contains("HARP") || u.contains("KOTO") || u.contains("BELL") || u.contains("MARIMBA")) return "Pluck";
    if (u.contains("BRASS") || u.contains("HORN") || u.contains("TRUMPET") || u.contains("SAX")) return "Brass";
    if (u.contains("STR") || u.contains("VIOLIN") || u.contains("CELLO") || u.contains("ORCH")) return "Strings";
    if (u.contains("DRUM") || u.contains("PERC") || u.contains("KIT") || u.contains("TIMP")) return "Percussion/Drum";
    if (u.contains("FX") || u.contains("SWEEP") || u.contains("NOISE")) return "FX";
    return "Init/Other";
}

} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout OpenAMTX802Processor::createParameterLayout() {
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    auto pctFmt = [](float v, int) {
        return juce::String(static_cast<int>(std::round(v * 100.0f))) + "%";
    };
    auto pctParse = [](const juce::String& s) {
        return s.trim().trimCharactersAtEnd("% ").getFloatValue() * 0.01f;
    };

    auto masterGrp = std::make_unique<juce::AudioProcessorParameterGroup>("master", "Master & Hardware", "|");
    masterGrp->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"masterGain", 1}, "Master Volume",
        juce::NormalisableRange<float>(0.0f, 1.5f, 0.01f), 1.0f,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction(pctFmt)
            .withValueFromStringFunction(pctParse)));
    masterGrp->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"stereoWidth", 1}, "Stereo Mix Width",
        juce::NormalisableRange<float>(0.0f, 1.5f, 0.01f), 1.0f,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction(pctFmt)
            .withValueFromStringFunction(pctParse)));
    masterGrp->addChild(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{"authenticDac", 1}, "PCM54HP 16-Bit DAC", true));
    layout.add(std::move(masterGrp));

    auto tgGrp = std::make_unique<juce::AudioProcessorParameterGroup>("tgs", "Tone Generators 1-8", "|");
    for (int t = 1; t <= 8; ++t) {
        tgGrp->addChild(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{"tg" + juce::String(t) + "_vol", 1},
            "TG " + juce::String(t) + " Volume Trim",
            juce::NormalisableRange<float>(0.0f, 1.5f, 0.01f), 1.0f,
            juce::AudioParameterFloatAttributes()
                .withStringFromValueFunction(pctFmt)
                .withValueFromStringFunction(pctParse)));
    }
    layout.add(std::move(tgGrp));
    return layout;
}

OpenAMTX802Processor::OpenAMTX802Processor()
    : AudioProcessor(BusesProperties()
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withOutput("TG 1-2", juce::AudioChannelSet::stereo(), false)
                         .withOutput("TG 3-4", juce::AudioChannelSet::stereo(), false)
                         .withOutput("TG 5-6", juce::AudioChannelSet::stereo(), false)
                         .withOutput("TG 7-8", juce::AudioChannelSet::stereo(), false)),
      apvts_(*this, nullptr, "OpenAM_TX802_State", createParameterLayout()),
      midiCc_(apvts_),
      patchManager_("OpenAM-TX802"),
      lastSession_(*this, "OpenAM-TX802")
{
    for (auto& k : latchedKeys_) k.store(false, std::memory_order_relaxed);
    activeMidiNotes_.fill(false);

    ccMasterGain_ = midiCc_.findEntry("masterGain");
    ccStereoWidth_ = midiCc_.findEntry("stereoWidth");
    ccAuthenticDac_ = midiCc_.findEntry("authenticDac");
    for (int t = 0; t < 8; ++t)
        ccTgVol_[static_cast<size_t>(t)] = midiCc_.findEntry("tg" + juce::String(t + 1) + "_vol");

    // Load persisted default preferences if present (Post-FX remains bypassed by default)
    if (auto xml = juce::parseXML(defaultSettingsFile()))
        extSettings_.fromXml(xml.get());
    extSettings_.rt.postFx.enabled = false;
    if (auto* p = apvts_.getParameter("authenticDac"))
        p->setValueNotifyingHost(extSettings_.rt.authenticDac ? 1.0f : 0.0f);
    rtSettingsBuf_.publish(extSettings_.rt);

    board_.setMidiOutCallback([this](uint8_t byte) {
        midiOutRing_.push(byte);
    });

    {
        std::lock_guard<std::mutex> lk(boardMutex_);
        seedDefaultAlanMBankLocked(true);
    }
    if (autoDiscoverAndLoadRom()) {
        std::lock_guard<std::mutex> lk(boardMutex_);
        seedDefaultAlanMBankLocked(true);
    }
    activePatchUri_ = "tx802://voice/int/0";
    activePatchName_ = "I01 " + juce::String(board_.getInternalVoiceName(0));
    rebuildPatchBanks();

    {
        std::lock_guard<std::mutex> lk(boardMutex_);
        publishSnapshotLocked(0.0f, 0.0f, 0.0f, false, 0.0f);
    }

    lastLoadedPatchBlock_ = capturePatchStateBlock();
    abSlots_.captureCurrentIntoActive(lastLoadedPatchBlock_);
    undoMgr_.reset(lastLoadedPatchBlock_);
    lastSession_.initialize();
}

OpenAMTX802Processor::~OpenAMTX802Processor() {
    lastSession_.shutdown();
}

juce::File OpenAMTX802Processor::userBanksDir() const {
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
        .getChildFile("OpenAM-TX802").getChildFile("UserBanks");
}

juce::File OpenAMTX802Processor::defaultSettingsFile() const {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("OpenAM").getChildFile("OpenAM-TX802_defaults.xml");
}

void OpenAMTX802Processor::applyExtendedSettings(const suite::ExtendedSettings& s) {
    extSettings_ = s;
    rtSettingsBuf_.publish(extSettings_.rt);
    if (auto* p = apvts_.getParameter("authenticDac")) {
        const float want = s.rt.authenticDac ? 1.0f : 0.0f;
        if (std::abs(p->getValue() - want) > 0.25f)
            p->setValueNotifyingHost(want);
    }
    updateLatencyOnMessageThread();
    lastSession_.markDirty();
}

void OpenAMTX802Processor::saveDefaultSettings() {
    auto f = defaultSettingsFile();
    f.getParentDirectory().createDirectory();
    if (auto xml = extSettings_.toXml())
        xml->writeTo(f);
}

void OpenAMTX802Processor::updateLatencyOnMessageThread() {
    const auto mode = suite::SafetyLimiter::effectiveMode(extSettings_.rt.limiterMode, extSettings_.rt.zeroLatencyMode);
    const int lat = suite::SafetyLimiter::latencyForMode(mode);
    if (getLatencySamples() != lat)
        setLatencySamples(lat);
}

void OpenAMTX802Processor::clearAuxDelay() noexcept {
    for (auto& ch : auxDelayRing_)
        ch.fill(0.0f);
    auxDelayPos_ = 0;
    auxDelayActive_ = false;
}

void OpenAMTX802Processor::seedDefaultAlanMBankLocked(bool singleVoicePerf) {
    const auto* raw = reinterpret_cast<const uint8_t*>(tx802presets::Alan_M_TX802_Bank_A_syx);
    const size_t rawLen = static_cast<size_t>(tx802presets::Alan_M_TX802_Bank_A_syxSize);
    if (raw == nullptr || rawLen < 8208)
        return;
    auto sram = board_.saveSramState();
    if (sram.size() != TX802Board::SRAM_SIZE)
        return;
    std::memcpy(&sram[0x4000], raw + 6, 4096);
    std::memcpy(&sram[0x5000], raw + 4104 + 6, 4096);
    if (singleVoicePerf) {
        for (size_t i = 0; i < 8; ++i) {
            sram[0x1800 + i] = 0;   // Master TG 0 (16-voice polyphonic single voice)
            sram[0x1808 + i] = 16;  // OMNI
            sram[0x1810 + i] = 0;   // Internal Voice 0
            sram[0x1818 + i] = 7;   // Detune 0
            sram[0x1820 + i] = 98;  // Volume
            sram[0x1828 + i] = 3;   // Out I+II
            sram[0x1830 + i] = 0;   // Note Low C-2
            sram[0x1838 + i] = 127; // Note High G8
            sram[0x1840 + i] = 24;  // Note Shift 0st
            sram[0x1848 + i] = 0;
            sram[0x1850 + i] = 0;
            sram[0x1858 + i] = 0;
        }
        static constexpr const char kPerfLabel[21] = "ALAN M BANK A       ";
        std::memcpy(&sram[0x1860], kPerfLabel, 20);
    }
    board_.loadSramState(sram);
    secondary_->board.loadSramState(sram);
    if (singleVoicePerf) {
        board_.loadVoiceIntoTg(0, 0, 0);
        secondary_->board.loadVoiceIntoTg(0, 0, 0);
    }
}

bool OpenAMTX802Processor::tryLoadRomBytes(const std::vector<uint8_t>& bytes, const juce::String& sourceName, juce::String& msg) {
    if (bytes.size() != TX802Board::PROG_ROM_SIZE) {
        msg = "Expected 32 KB (32768 byte) TX802 ROM image.";
        return false;
    }

    std::lock_guard<std::mutex> lk(boardMutex_);
    if (board_.loadProgramRom(bytes)) {
        secondary_->board.loadProgramRom(bytes);
        loadedRomName_ = sourceName;
        copyStrToFixed(loadedRomNameBuf_.data(), loadedRomNameBuf_.size(), loadedRomName_.toRawUTF8());
        romSha256Hex_ = juce::String(suite::sha256Hex(bytes.data(), bytes.size()));
        romCrc32Hex_ = juce::String::formatted("%08X", suite::crc32(bytes.data(), bytes.size()));
        board_.powerOn(false);
        secondary_->board.powerOn(false);
        diagMode_ = false;
        resetDualRoutingLocked();
        const bool keepVoiceMode = !activePatchUri_.startsWith("tx802://perf/");
        seedDefaultAlanMBankLocked(keepVoiceMode);
        previewShowcase_.store(false, std::memory_order_relaxed);
        publishSnapshotLocked(0.0f, 0.0f, 0.0f, false, 0.0f);
        msg = "Loaded TX802 Program ROM (" + juce::String(board_.romVersionString()) + ")";
        return true;
    }

    if (board_.isRomLoaded() && board_.loadCompanionDataRom(bytes)) {
        secondary_->board.loadCompanionDataRom(bytes);
        board_.powerOn(false);
        secondary_->board.powerOn(false);
        diagMode_ = false;
        resetDualRoutingLocked();
        publishSnapshotLocked(0.0f, 0.0f, 0.0f, false, 0.0f);
        msg = "Loaded 32 KB IC7/IC10 Companion Data ROM: " + sourceName;
        return true;
    }

    msg = "File is 32 KB but not a valid TX802 XB224 Program ROM.";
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
        if (!entry) continue;
        if (entry->uncompressedSize == static_cast<int64_t>(TX802Board::PROG_ROM_SIZE)) {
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
        if (juce::String(entry->filename).toLowerCase().endsWith(".syx")) {
            auto stream = std::unique_ptr<juce::InputStream>(zip.createStreamForEntry(i));
            if (!stream) continue;
            juce::MemoryBlock mb;
            stream->readIntoMemoryBlock(mb);
            if (mb.getSize() >= 4096) {
                std::vector<uint8_t> v(mb.getSize());
                std::memcpy(v.data(), mb.getData(), mb.getSize());
                bool loadedCart = false;
                {
                    std::lock_guard<std::mutex> lk(boardMutex_);
                    loadedCart = board_.loadVirtualCartridge(v);
                    if (loadedCart)
                        secondary_->board.loadVirtualCartridge(v);
                }
                if (loadedCart) {
                    msg = "Loaded Virtual RAM4 Cartridge from ZIP: " + juce::File(entry->filename).getFileName();
                    rebuildPatchBanks();
                    return true;
                }
            }
        }
    }
    msg = "No valid 32 KB TX802 XB224 ROM or SysEx bank found inside ZIP archive.";
    return false;
}

bool OpenAMTX802Processor::loadVirtualCartridgeFile(const juce::File& file, juce::String& msg) {
    juce::MemoryBlock mb;
    if (!file.existsAsFile() || !file.loadFileAsData(mb) || mb.getSize() == 0) {
        msg = "Could not read cartridge file.";
        return false;
    }
    std::vector<uint8_t> bytes(mb.getSize());
    std::memcpy(bytes.data(), mb.getData(), mb.getSize());
    bool ok = false;
    {
        std::lock_guard<std::mutex> lk(boardMutex_);
        ok = board_.loadVirtualCartridge(bytes);
        if (ok)
            secondary_->board.loadVirtualCartridge(bytes);
    }
    if (!ok) {
        msg = "Expected 4104-byte DX7/TX802 VMEM .syx or 4KB/8KB RAM4 bank.";
        return false;
    }
    rebuildPatchBanks();
    msg = "Loaded Virtual RAM4 Cartridge: " + file.getFileName();
    return true;
}

bool OpenAMTX802Processor::loadFileFromDisk(const juce::File& file, juce::String& resultMessage) {
    if (!file.existsAsFile()) {
        resultMessage = "File not found.";
        return false;
    }

    auto ext = file.getFileExtension().toLowerCase();
    if (ext == ".zip") {
        const bool ok = tryLoadZipArchive(file, resultMessage);
        if (ok) rebuildPatchBanks();
        return ok;
    }

    if (ext == ".syx") {
        juce::MemoryBlock mb;
        if (!file.loadFileAsData(mb) || mb.getSize() == 0) {
            resultMessage = "Failed to read SysEx file.";
            return false;
        }
        std::vector<uint8_t> bytes(mb.getSize());
        std::memcpy(bytes.data(), mb.getData(), mb.getSize());
        bool hasCart = false;
        bool romLoaded = false;
        {
            std::lock_guard<std::mutex> lk(boardMutex_);
            if (bytes.size() >= 4104 && bytes[0] == 0xF0 && bytes[1] == 0x43 && bytes[3] == 0x09) {
                board_.loadVirtualCartridge(bytes);
                secondary_->board.loadVirtualCartridge(bytes);
            }
            hasCart = board_.hasVirtualCartridge();
            romLoaded = board_.isRomLoaded();
            if (romLoaded) {
                sendMirrorMidiLocked(bytes.data(), bytes.size());
                midiActivityHoldSamples_ = static_cast<int>(currentSampleRate_ * 0.25);
            }
        }
        rebuildPatchBanks();
        if (!romLoaded) {
            resultMessage = hasCart
                ? "Loaded 32-voice Virtual RAM4 Cartridge (load XB224 ROM to stream live SysEx)."
                : "Load the TX802 XB224 ROM first before importing SysEx.";
            return hasCart;
        }
        resultMessage = "Streaming " + juce::String(mb.getSize()) + " SysEx bytes to TX802 MIDI UART.";
        return true;
    }

    if (ext == ".oamtx") {
        juce::MemoryBlock mb;
        if (file.loadFileAsData(mb) && mb.getSize() > 0) {
            applyPatchStateBlock(mb, true);
            resultMessage = "Loaded patch: " + file.getFileNameWithoutExtension();
            return true;
        }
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
        rebuildPatchBanks();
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

void OpenAMTX802Processor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    currentSampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    const int allocSize = std::max(4096, samplesPerBlock);
    monoScratchR_.assign(static_cast<size_t>(allocSize), 0.0f);
    deferredMidi_.ensureSize(4096);

    const auto limMode = suite::SafetyLimiter::effectiveMode(extSettings_.rt.limiterMode, extSettings_.rt.zeroLatencyMode);
    postFx_.prepare(currentSampleRate_);
    postFx_.reset();
    limiter_.prepare(currentSampleRate_);
    limiter_.setMode(limMode);
    clearAuxDelay();
    midiOutFramer_.reset();
    lastHostPlaying_ = false;
    clockPhasePulses_ = 0.0;

    {
        std::lock_guard<std::mutex> lk(boardMutex_);
        board_.synth().setHostSampleRate(currentSampleRate_);
        board_.synth().panicAllVoices();
        secondary_->board.synth().setHostSampleRate(currentSampleRate_);
        secondary_->board.synth().panicAllVoices();
        resetDualRoutingLocked();
        board1StepCount_ = 0;
    }

    setLatencySamples(suite::SafetyLimiter::latencyForMode(limMode));
    isPrepared_.store(true, std::memory_order_release);
}

void OpenAMTX802Processor::releaseResources() {
    isPrepared_.store(false, std::memory_order_release);
}

void OpenAMTX802Processor::reset() {
    postFx_.reset();
    limiter_.reset();
    clearAuxDelay();
    midiOutFramer_.reset();
    std::lock_guard<std::mutex> lk(boardMutex_);
    resetDualRoutingLocked();
    board_.synth().panicAllVoices();
    secondary_->board.synth().panicAllVoices();
}

bool OpenAMTX802Processor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto& mainOut = layouts.getMainOutputChannelSet();
    if (mainOut != juce::AudioChannelSet::stereo() && mainOut != juce::AudioChannelSet::mono())
        return false;
    for (int bus = 1; bus < layouts.outputBuses.size(); ++bus) {
        const auto& set = layouts.outputBuses.getReference(bus);
        if (!set.isDisabled() && set != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

void OpenAMTX802Processor::enqueueUiCmd(const UiCmd& cmd) {
    if (!isPrepared_.load(std::memory_order_acquire)) {
        std::lock_guard<std::mutex> lk(boardMutex_);
        uiCmdFifo_.push(cmd);
        drainUiCommandsLocked();
        publishSnapshotLocked(0.0f, 0.0f, 0.0f, false, 0.0f);
        return;
    }
    uiCmdFifo_.push(cmd);
}

void OpenAMTX802Processor::resetDualRoutingLocked() {
    boardRouter_.reset();
    board1WakeSamples_ = 0;
    activeMidiNotes_.fill(false);
    activeNotesChLo_.fill(0);
    activeNotesChHi_.fill(0);
    testChordActive_ = false;
    testChordRemainingSamples_ = 0;
}

void OpenAMTX802Processor::sendMirrorMidiLocked(const uint8_t* data, size_t len) {
    board_.sendMidiBytes(data, len);
    if (diagMode_)
        return;
    secondary_->board.sendMidiBytes(data, len);
    board1WakeSamples_ = std::max(board1WakeSamples_, static_cast<int>(currentSampleRate_ * kBoard1SyncWakeSec));
}

void OpenAMTX802Processor::sendNoteOnLocked(uint8_t ch, uint8_t note, uint8_t velocity) {
    const uint8_t c = ch & 0x0Fu;
    const uint8_t n = note & 0x7Fu;
    const uint8_t v = velocity & 0x7Fu;
    const bool mono = diagMode_ || board_.isChannelMono(c, n);
    if (mono && boardRouter_.ownerOf(c, n) == 1) {
        boardRouter_.routeNoteOff(c, n);
        secondary_->board.sendMidiNoteOff(c, n);
        board1WakeSamples_ = std::max(board1WakeSamples_, static_cast<int>(currentSampleRate_ * kBoard1SyncWakeSec));
    }
    const int target = boardRouter_.routeNoteOn(
        c, n, mono,
        board_.synth().getTelemetry().totalActiveVoices,
        secondary_->board.synth().getTelemetry().totalActiveVoices);
    TX802Board& dst = (target == 1) ? secondary_->board : board_;
    dst.sendMidiNoteOn(c, n, v);
    if (target == 1)
        board1WakeSamples_ = std::max(board1WakeSamples_, static_cast<int>(currentSampleRate_ * kBoard1SyncWakeSec));
}

void OpenAMTX802Processor::sendNoteOffLocked(uint8_t ch, uint8_t note, uint8_t releaseVel) {
    const uint8_t c = ch & 0x0Fu;
    const uint8_t n = note & 0x7Fu;
    const uint8_t msg[3] = {static_cast<uint8_t>(0x80u | c), n, static_cast<uint8_t>(releaseVel & 0x7Fu)};
    const int owner = boardRouter_.routeNoteOff(c, n);
    if (owner >= 0) {
        TX802Board& dst = (owner == 1) ? secondary_->board : board_;
        dst.sendMidiBytes(msg, 3);
        if (owner == 1)
            board1WakeSamples_ = std::max(board1WakeSamples_, static_cast<int>(currentSampleRate_ * kBoard1SyncWakeSec));
        return;
    }
    board_.sendMidiBytes(msg, 3);
    if (!diagMode_ && (secondary_->board.synth().hasActiveVoices() || board1WakeSamples_ > 0)) {
        secondary_->board.sendMidiBytes(msg, 3);
        board1WakeSamples_ = std::max(board1WakeSamples_, static_cast<int>(currentSampleRate_ * kBoard1SyncWakeSec));
    }
}

void OpenAMTX802Processor::drainUiCommandsLocked() {
    const int panelWake = static_cast<int>(currentSampleRate_ * 0.25);
    UiCmd cmd;
    while (uiCmdFifo_.pop(cmd)) {
        switch (cmd.type) {
            case UiCmd::Type::PanelKeyState: {
                const auto key = static_cast<PanelKey>(cmd.a);
                const bool down = (cmd.b != 0);
                if (cmd.a >= 0 && cmd.a < 32) {
                    const auto idx = static_cast<size_t>(cmd.a);
                    if (latchedKeys_[idx].load(std::memory_order_relaxed)) {
                        board_.setKeyDown(key, true);
                        if (!diagMode_) { secondary_->board.setKeyDown(key, true); board1WakeSamples_ = std::max(board1WakeSamples_, panelWake); }
                        keyHoldSamples_[idx] = 0;
                        keyPendingUp_[idx] = false;
                    } else if (down) {
                        board_.setKeyDown(key, true);
                        if (!diagMode_) { secondary_->board.setKeyDown(key, true); board1WakeSamples_ = std::max(board1WakeSamples_, panelWake); }
                        keyPendingUp_[idx] = false;
                        keyHoldSamples_[idx] = std::max(256, static_cast<int>(currentSampleRate_ * 0.055));
                    } else if (keyHoldSamples_[idx] > 0) {
                        keyPendingUp_[idx] = true;
                    } else {
                        board_.setKeyDown(key, false);
                        if (!diagMode_) { secondary_->board.setKeyDown(key, false); board1WakeSamples_ = std::max(board1WakeSamples_, panelWake); }
                        keyPendingUp_[idx] = false;
                    }
                }
                break;
            }
            case UiCmd::Type::PanelKeyPress:
                board_.pressKey(static_cast<PanelKey>(cmd.a), cmd.b);
                if (!diagMode_) { secondary_->board.pressKey(static_cast<PanelKey>(cmd.a), cmd.b); board1WakeSamples_ = std::max(board1WakeSamples_, panelWake); }
                break;
            case UiCmd::Type::ToggleLatch: {
                if (cmd.a >= 0 && cmd.a < 32) {
                    const bool next = !latchedKeys_[static_cast<size_t>(cmd.a)].load(std::memory_order_relaxed);
                    latchedKeys_[static_cast<size_t>(cmd.a)].store(next, std::memory_order_relaxed);
                    board_.setKeyDown(static_cast<PanelKey>(cmd.a), next);
                    if (!diagMode_) { secondary_->board.setKeyDown(static_cast<PanelKey>(cmd.a), next); board1WakeSamples_ = std::max(board1WakeSamples_, panelWake); }
                }
                break;
            }
            case UiCmd::Type::ClearLatches:
                for (auto& k : latchedKeys_) k.store(false, std::memory_order_relaxed);
                board_.releaseAllKeys();
                secondary_->board.releaseAllKeys();
                if (!diagMode_) board1WakeSamples_ = std::max(board1WakeSamples_, panelWake);
                break;
            case UiCmd::Type::NoteOn: {
                const uint8_t n = static_cast<uint8_t>(std::clamp(cmd.a, 0, 127));
                const uint8_t v = static_cast<uint8_t>(std::clamp(cmd.b, 1, 127));
                activeMidiNotes_[n] = true;
                if (board_.isRomLoaded()) sendNoteOnLocked(0, n, v);
                midiActivityHoldSamples_ = static_cast<int>(currentSampleRate_ * 0.12);
                break;
            }
            case UiCmd::Type::NoteOff: {
                const uint8_t n = static_cast<uint8_t>(std::clamp(cmd.a, 0, 127));
                activeMidiNotes_[n] = false;
                if (board_.isRomLoaded()) sendNoteOffLocked(0, n);
                midiActivityHoldSamples_ = static_cast<int>(currentSampleRate_ * 0.12);
                break;
            }
            case UiCmd::Type::PitchBend:
                if (board_.isRomLoaded()) {
                    const int v = std::clamp(cmd.a, 0, 16383);
                    const uint8_t msg[3] = {0xE0u, static_cast<uint8_t>(v & 0x7F), static_cast<uint8_t>((v >> 7) & 0x7F)};
                    sendMirrorMidiLocked(msg, 3);
                }
                midiActivityHoldSamples_ = static_cast<int>(currentSampleRate_ * 0.12);
                break;
            case UiCmd::Type::ModWheel:
                if (board_.isRomLoaded()) {
                    const uint8_t msg[3] = {0xB0u, 1u, static_cast<uint8_t>(std::clamp(cmd.a, 0, 127))};
                    sendMirrorMidiLocked(msg, 3);
                }
                midiActivityHoldSamples_ = static_cast<int>(currentSampleRate_ * 0.12);
                break;
            case UiCmd::Type::Panic:
                for (auto& k : latchedKeys_) k.store(false, std::memory_order_relaxed);
                board_.releaseAllKeys();
                secondary_->board.releaseAllKeys();
                board_.synth().panicAllVoices();
                secondary_->board.synth().panicAllVoices();
                resetDualRoutingLocked();
                if (board_.isRomLoaded()) {
                    for (uint8_t ch = 0; ch < 16; ++ch) {
                        const uint8_t c64[3] = {static_cast<uint8_t>(0xB0u | ch), 64u, 0u};
                        const uint8_t c120[3] = {static_cast<uint8_t>(0xB0u | ch), 120u, 0u};
                        const uint8_t c123[3] = {static_cast<uint8_t>(0xB0u | ch), 123u, 0u};
                        sendMirrorMidiLocked(c64, 3);
                        sendMirrorMidiLocked(c120, 3);
                        sendMirrorMidiLocked(c123, 3);
                    }
                    const uint8_t pb[3] = {0xE0u, 0x00u, 0x40u};
                    const uint8_t mw[3] = {0xB0u, 1u, 0u};
                    sendMirrorMidiLocked(pb, 3);
                    sendMirrorMidiLocked(mw, 3);
                }
                break;
            case UiCmd::Type::TestChord:
                if (board_.isRomLoaded()) {
                    for (uint8_t n : kTestChordNotes) {
                        sendNoteOffLocked(0, n);
                        sendNoteOnLocked(0, n, 108);
                        activeMidiNotes_[n] = true;
                    }
                    testChordActive_ = true;
                    testChordRemainingSamples_ = static_cast<int>(currentSampleRate_ * 1.15);
                    midiActivityHoldSamples_ = static_cast<int>(currentSampleRate_ * 0.25);
                }
                break;
            case UiCmd::Type::StopTestChord:
                if (testChordActive_) {
                    for (uint8_t n : kTestChordNotes) {
                        if (board_.isRomLoaded()) sendNoteOffLocked(0, n);
                        activeMidiNotes_[n] = false;
                    }
                    testChordActive_ = false;
                    testChordRemainingSamples_ = 0;
                }
                break;
            case UiCmd::Type::SetVoiceParam:
                board_.setTgVoiceParam(cmd.a, cmd.b, static_cast<TX802Board::VoiceField>(cmd.c), static_cast<uint8_t>(cmd.d));
                secondary_->board.setTgVoiceParam(cmd.a, cmd.b, static_cast<TX802Board::VoiceField>(cmd.c), static_cast<uint8_t>(cmd.d));
                patchDirty_.store(true, std::memory_order_relaxed);
                break;
            case UiCmd::Type::CopyOp:
                board_.copyOperator(cmd.a, cmd.b, cmd.c);
                secondary_->board.copyOperator(cmd.a, cmd.b, cmd.c);
                patchDirty_.store(true, std::memory_order_relaxed);
                break;
            case UiCmd::Type::SwapOp:
                board_.swapOperators(cmd.a, cmd.b, cmd.c);
                secondary_->board.swapOperators(cmd.a, cmd.b, cmd.c);
                patchDirty_.store(true, std::memory_order_relaxed);
                break;
            case UiCmd::Type::CopyTg:
                board_.copyTgVoice(cmd.a, cmd.b);
                secondary_->board.copyTgVoice(cmd.a, cmd.b);
                patchDirty_.store(true, std::memory_order_relaxed);
                break;
            case UiCmd::Type::SwapTg:
                board_.swapTgVoices(cmd.a, cmd.b);
                secondary_->board.swapTgVoices(cmd.a, cmd.b);
                patchDirty_.store(true, std::memory_order_relaxed);
                break;
            case UiCmd::Type::None:
            default:
                break;
        }
    }
}

void OpenAMTX802Processor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    buffer.clear();
    if (bypassReleased_)
        return;
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    if (!lock.owns_lock())
        return;
    deferredMidi_.clear();
    for (uint8_t ch = 0; ch < 16; ++ch) {
        const uint8_t susOff[3] = { static_cast<uint8_t>(0xB0u | ch), 64u, 0u };
        const uint8_t allOff[3] = { static_cast<uint8_t>(0xB0u | ch), 123u, 0u };
        board_.sendMidiBytes(susOff, 3);
        board_.sendMidiBytes(allOff, 3);
        secondary_->board.sendMidiBytes(susOff, 3);
        secondary_->board.sendMidiBytes(allOff, 3);
    }
    board_.synth().panicAllVoices();
    secondary_->board.synth().panicAllVoices();
    resetDualRoutingLocked();
    bypassReleased_ = true;
}

void OpenAMTX802Processor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    juce::ScopedNoDenormals noDenormals;
    bypassReleased_ = false;
    const auto t0 = std::chrono::steady_clock::now();

    const int numSamples = buffer.getNumSamples();
    buffer.clear();
    const int totalBufCh = buffer.getNumChannels();
    if (totalBufCh < 1 || numSamples <= 0) {
        for (const auto meta : midiMessages)
            deferredMidi_.addEvent(meta.data, meta.numBytes, 0);
        midiMessages.clear();
        return;
    }

    const int mainCh = std::min(totalBufCh, std::max(1, getChannelCountOfBus(false, 0)));
    float* outL = buffer.getWritePointer(0);
    float* outR = (mainCh > 1) ? buffer.getWritePointer(1) : outL;
    float* renderR = outR;
    if (mainCh == 1 && static_cast<int>(monoScratchR_.size()) >= numSamples) {
        std::fill_n(monoScratchR_.data(), static_cast<size_t>(numSamples), 0.0f);
        renderR = monoScratchR_.data();
    }

    const suite::RtSettings rt = rtSettingsBuf_.read();

    // Non-blocking try_lock with bounded pause-spin on audio thread
    std::unique_lock<std::mutex> lock(boardMutex_, std::try_to_lock);
    int retry = 0;
    while (!lock.owns_lock() && retry < 8) {
        int spin = 0;
        while (spin < 64) {
#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
            _mm_pause();
#elif defined(__aarch64__)
            __asm__ __volatile__("yield" ::: "memory");
#endif
            ++spin;
        }
        (void)lock.try_lock();
        ++retry;
    }
    if (!lock.owns_lock()) {
        for (const auto meta : midiMessages)
            deferredMidi_.addEvent(meta.data, meta.numBytes, 0);
        midiMessages.clear();
        return;
    }
    if (!deferredMidi_.isEmpty()) {
        deferredMidi_.addEvents(midiMessages, 0, -1, 0);
        midiMessages.swapWith(deferredMidi_);
        deferredMidi_.clear();
    }

    drainUiCommandsLocked();

    auto syncSynthParams = [&]() {
        const float gain = MidiCcMapping::valueForEntry(ccMasterGain_);
        const float width = MidiCcMapping::valueForEntry(ccStereoWidth_);
        const bool dac16 = (MidiCcMapping::valueForEntry(ccAuthenticDac_) > 0.5f);

        board_.synth().setMasterGain(gain);
        board_.synth().setStereoWidth(width);
        board_.synth().setAuthenticDac16(dac16);
        secondary_->board.synth().setMasterGain(gain);
        secondary_->board.synth().setStereoWidth(width);
        secondary_->board.synth().setAuthenticDac16(dac16);

        for (int t = 0; t < 8; ++t) {
            const float trim = MidiCcMapping::valueForEntry(ccTgVol_[static_cast<size_t>(t)]);
            board_.synth().setTgVolumeTrim(t, trim);
            secondary_->board.synth().setTgVolumeTrim(t, trim);
        }
    };

    board_.setTurboMidi(rt.turboMidi);
    board_.setClockScale(rt.dspClockPercent);
    board_.synth().setVintageDrift(rt.vintageDrift);
    secondary_->board.setTurboMidi(rt.turboMidi);
    secondary_->board.setClockScale(rt.dspClockPercent);
    secondary_->board.synth().setVintageDrift(rt.vintageDrift);
    syncSynthParams();

    // DAW playhead tempo + MIDI Clock (0xF8 / 0xFA / 0xFC) bridge
    double hostBpm = 120.0;
    if (auto* ph = getPlayHead()) {
        if (auto pos = ph->getPosition()) {
            if (auto bpm = pos->getBpm(); bpm.hasValue() && *bpm > 20.0 && *bpm < 360.0)
                hostBpm = *bpm;
            const bool isPlaying = pos->getIsPlaying();
            if (isPlaying && !lastHostPlaying_ && board_.isRomLoaded()) {
                const uint8_t startByte = 0xFA;
                board_.sendMidiBytes(&startByte, 1);
                clockPhasePulses_ = 0.0;
            } else if (!isPlaying && lastHostPlaying_ && board_.isRomLoaded()) {
                const uint8_t stopByte = 0xFC;
                board_.sendMidiBytes(&stopByte, 1);
            }
            if (isPlaying && board_.isRomLoaded()) {
                const double pulsesPerSample = (hostBpm / 60.0) * 24.0 / currentSampleRate_;
                clockPhasePulses_ += pulsesPerSample * static_cast<double>(numSamples);
                while (clockPhasePulses_ >= 1.0) {
                    const uint8_t clk = 0xF8;
                    board_.sendMidiBytes(&clk, 1);
                    clockPhasePulses_ -= 1.0;
                }
            }
            lastHostPlaying_ = isPlaying;
        }
    }

    // Active test chord auto-release
    if (testChordActive_) {
        if (testChordRemainingSamples_ <= numSamples) {
            for (uint8_t n : kTestChordNotes) {
                sendNoteOffLocked(0, n);
                activeMidiNotes_[n] = false;
            }
            testChordActive_ = false;
            testChordRemainingSamples_ = 0;
        } else {
            testChordRemainingSamples_ -= numSamples;
        }
    }

    // Determine active optional TG aux output buses (TG 1-2, TG 3-4, TG 5-6, TG 7-8)
    float* tgPtrs[8]{};
    bool anyAuxBus = false;
    int chOffset = getChannelCountOfBus(false, 0);
    const int totalBuses = getBusCount(false);
    for (int b = 1; b < totalBuses && b <= 4; ++b) {
        const int busCh = getChannelCountOfBus(false, b);
        if (auto* bus = getBus(false, b); bus != nullptr && bus->isEnabled() && busCh >= 2 && chOffset + 2 <= totalBufCh) {
            tgPtrs[(b - 1) * 2]     = buffer.getWritePointer(chOffset);
            tgPtrs[(b - 1) * 2 + 1] = buffer.getWritePointer(chOffset + 1);
            anyAuxBus = true;
        }
        chOffset += busCh;
    }

    auto renderSlice = [&](int start, int count) {
        if (count <= 0) return;
        float* sliceTg[8]{};
        if (anyAuxBus) {
            for (int t = 0; t < 8; ++t)
                sliceTg[t] = (tgPtrs[t] != nullptr) ? (tgPtrs[t] + start) : nullptr;
        }
        board_.processAudioMulti(outL + start, renderR + start, anyAuxBus ? sliceTg : nullptr, count, currentSampleRate_);

        const bool pendingRx = secondary_->board.isRomLoaded() && secondary_->board.hasPendingMidiRx();
        const bool pendingKeys = secondary_->board.isRomLoaded() && secondary_->board.hasActivePanelKeys();
        const bool board1Active = !diagMode_ && (
            boardRouter_.heldCount(1) > 0
            || boardRouter_.sustainedCount(1) > 0
            || pendingRx
            || pendingKeys
            || secondary_->board.synth().hasActiveVoices()
            || board1WakeSamples_ > 0);
        if (!board1Active)
            return;

        ++board1StepCount_;
        float board1Peak = 0.0f;
        int rendered = 0;
        while (rendered < count) {
            const int chunk = std::min(SecondaryBoard::kChunk, count - rendered);
            float* b1Tg[8]{};
            if (anyAuxBus) {
                for (int t = 0; t < 8; ++t)
                    b1Tg[t] = (sliceTg[t] != nullptr) ? secondary_->tgScratch[static_cast<size_t>(t)].data() : nullptr;
            }
            secondary_->board.processAudioMulti(secondary_->scratchL.data(), secondary_->scratchR.data(),
                                      anyAuxBus ? b1Tg : nullptr, chunk, currentSampleRate_);
            const int dstOff = start + rendered;
            for (int i = 0; i < chunk; ++i) {
                const float l1 = secondary_->scratchL[static_cast<size_t>(i)];
                const float r1 = secondary_->scratchR[static_cast<size_t>(i)];
                outL[dstOff + i] += l1;
                renderR[dstOff + i] += r1;
                board1Peak = std::max(board1Peak, std::max(std::abs(l1), std::abs(r1)));
            }
            if (anyAuxBus) {
                for (int t = 0; t < 8; ++t) {
                    if (sliceTg[t] == nullptr) continue;
                    const auto& src = secondary_->tgScratch[static_cast<size_t>(t)];
                    for (int i = 0; i < chunk; ++i)
                        sliceTg[t][rendered + i] += src[static_cast<size_t>(i)];
                }
            }
            rendered += chunk;
        }

        if (board1WakeSamples_ > 0)
            board1WakeSamples_ = std::max(0, board1WakeSamples_ - count);
        if (pendingRx || pendingKeys || (secondary_->board.isRomLoaded() && (secondary_->board.hasPendingMidiRx() || secondary_->board.hasActivePanelKeys())))
            board1WakeSamples_ = std::max(board1WakeSamples_, static_cast<int>(currentSampleRate_ * kBoard1SyncWakeSec));
        if (secondary_->board.synth().hasActiveVoices())
            board1WakeSamples_ = std::max(board1WakeSamples_, static_cast<int>(currentSampleRate_ * 0.05));
        if (board1Peak > 1.0e-5f)
            board1WakeSamples_ = std::max(board1WakeSamples_, static_cast<int>(currentSampleRate_ * 0.02));
    };

    // Sample-accurate host MIDI dispatch
    int cursor = 0;
    for (const auto metadata : midiMessages) {
        const int evPos = std::clamp(metadata.samplePosition, cursor, numSamples);
        if (evPos > cursor) {
            renderSlice(cursor, evPos - cursor);
            cursor = evPos;
        }

        const auto msg = metadata.getMessage();
        const uint8_t* raw = msg.getRawData();
        const int rawSize = msg.getRawDataSize();
        if (!raw || rawSize <= 0) continue;

        if (!msg.isSysEx() && msg.getChannel() > 0 && rt.midiChannelFilter > 0 && msg.getChannel() != rt.midiChannelFilter)
            continue;

        if (msg.isController()) {
            const int cc = msg.getControllerNumber();
            const int val = msg.getControllerValue();
            if (cc == 120) {
                resetDualRoutingLocked();
                board_.synth().panicAllVoices();
                secondary_->board.synth().panicAllVoices();
                sendMirrorMidiLocked(raw, static_cast<size_t>(rawSize));
                continue;
            }
            if (cc == 121) {
                midiCc_.clearPerformance();
                syncSynthParams();
                const uint8_t ch = static_cast<uint8_t>(std::max(0, msg.getChannel() - 1));
                boardRouter_.setSustain(ch, false);
                const uint8_t pb[3] = {static_cast<uint8_t>(0xE0u | ch), 0x00u, 0x40u};
                const uint8_t mw[3] = {static_cast<uint8_t>(0xB0u | ch), 1u, 0u};
                const uint8_t sus[3] = {static_cast<uint8_t>(0xB0u | ch), 64u, 0u};
                sendMirrorMidiLocked(pb, 3);
                sendMirrorMidiLocked(mw, 3);
                sendMirrorMidiLocked(sus, 3);
                sendMirrorMidiLocked(raw, static_cast<size_t>(rawSize));
                continue;
            }
            if (cc == 123) {
                const uint8_t ch = static_cast<uint8_t>(raw[0] & 0x0Fu);
                activeNotesChLo_[ch] = 0;
                activeNotesChHi_[ch] = 0;
                const uint8_t susOff[3] = {static_cast<uint8_t>(0xB0u | ch), 64u, 0u};
                sendMirrorMidiLocked(susOff, 3);
                boardRouter_.releaseChannel(ch, [&](int owner, uint8_t n) {
                    TX802Board& dst = (owner == 1) ? secondary_->board : board_;
                    dst.sendMidiNoteOff(ch, n);
                    if (owner == 1)
                        board1WakeSamples_ = std::max(board1WakeSamples_, static_cast<int>(currentSampleRate_ * kBoard1SyncWakeSec));
                });
                uint64_t anyLo = 0, anyHi = 0;
                for (size_t c = 0; c < 16; ++c) { anyLo |= activeNotesChLo_[c]; anyHi |= activeNotesChHi_[c]; }
                for (size_t n = 0; n < 64; ++n) {
                    activeMidiNotes_[n] = ((anyLo >> n) & 1ULL) != 0;
                    activeMidiNotes_[n + 64] = ((anyHi >> n) & 1ULL) != 0;
                }
                sendMirrorMidiLocked(raw, static_cast<size_t>(rawSize));
                continue;
            }
            if (midiCc_.applyCc(cc, val)) {
                syncSynthParams();
                midiActivityHoldSamples_ = static_cast<int>(currentSampleRate_ * 0.12);
                continue;
            }
            if (cc == 64) {
                const int clamped = std::clamp(val, 0, 127);
                const uint8_t effVal = static_cast<uint8_t>(rt.sustainInverted ? (127 - clamped) : clamped);
                boardRouter_.setSustain(static_cast<uint8_t>(raw[0] & 0x0Fu), effVal >= 64);
                uint8_t susMsg[3] = {raw[0], 64, effVal};
                sendMirrorMidiLocked(susMsg, 3);
                midiActivityHoldSamples_ = static_cast<int>(currentSampleRate_ * 0.12);
                continue;
            }
        }

        if (msg.isProgramChange()) {
            if (rt.ignoreProgramChange) continue;
            midiCc_.clearPerformance();
            sendMirrorMidiLocked(raw, static_cast<size_t>(rawSize));
            midiActivityHoldSamples_ = static_cast<int>(currentSampleRate_ * 0.12);
            continue;
        }

        if (msg.isNoteOn()) {
            const int nn = suite::applyScaleLock(msg.getNoteNumber(), rt.scaleLockRoot,
                                                 static_cast<suite::ScaleLockType>(rt.scaleLockType));
            const uint8_t vel = static_cast<uint8_t>(suite::shapeVelocity127(msg.getVelocity(), rt.velocityCurve));
            if (nn >= 0 && nn < 128) {
                activeMidiNotes_[static_cast<size_t>(nn)] = true;
                const size_t ch = raw[0] & 0x0Fu;
                if (nn < 64) activeNotesChLo_[ch] |= (1ULL << nn);
                else         activeNotesChHi_[ch] |= (1ULL << (nn - 64));
            }
            sendNoteOnLocked(static_cast<uint8_t>(raw[0] & 0x0Fu), static_cast<uint8_t>(nn & 0x7F), vel);
            midiActivityHoldSamples_ = static_cast<int>(currentSampleRate_ * 0.12);
            continue;
        }

        if (msg.isNoteOff()) {
            const int nn = suite::applyScaleLock(msg.getNoteNumber(), rt.scaleLockRoot,
                                                 static_cast<suite::ScaleLockType>(rt.scaleLockType));
            if (nn >= 0 && nn < 128) {
                const size_t ch = raw[0] & 0x0Fu;
                if (nn < 64) activeNotesChLo_[ch] &= ~(1ULL << nn);
                else         activeNotesChHi_[ch] &= ~(1ULL << (nn - 64));
                bool stillHeld = false;
                for (size_t c = 0; c < 16; ++c) {
                    const uint64_t m = (nn < 64) ? activeNotesChLo_[c] : activeNotesChHi_[c];
                    if ((m >> (nn & 63)) & 1ULL) { stillHeld = true; break; }
                }
                activeMidiNotes_[static_cast<size_t>(nn)] = stillHeld;
            }
            const uint8_t relVel = rawSize > 2 ? raw[2] : uint8_t(0);
            sendNoteOffLocked(static_cast<uint8_t>(raw[0] & 0x0Fu), static_cast<uint8_t>(nn & 0x7F), relVel);
            midiActivityHoldSamples_ = static_cast<int>(currentSampleRate_ * 0.12);
            continue;
        }

        sendMirrorMidiLocked(raw, static_cast<size_t>(rawSize));
        midiActivityHoldSamples_ = static_cast<int>(currentSampleRate_ * 0.12);
    }

    if (cursor < numSamples)
        renderSlice(cursor, numSamples - cursor);

    for (size_t i = 0; i < keyHoldSamples_.size(); ++i) {
        if (keyHoldSamples_[i] <= 0) continue;
        keyHoldSamples_[i] -= numSamples;
        if (keyHoldSamples_[i] > 0) continue;
        keyHoldSamples_[i] = 0;
        if (!keyPendingUp_[i]) continue;
        keyPendingUp_[i] = false;
        if (!latchedKeys_[i].load(std::memory_order_relaxed)) {
            board_.setKeyDown(static_cast<PanelKey>(i), false);
            if (!diagMode_) {
                secondary_->board.setKeyDown(static_cast<PanelKey>(i), false);
                board1WakeSamples_ = std::max(board1WakeSamples_, static_cast<int>(currentSampleRate_ * 0.25));
            }
        }
    }

    // Optional bypassable modern Post-FX Rack (bypassed by default for authentic dry TX802 sound)
    postFx_.process(outL, renderR, numSamples, rt.postFx, hostBpm);

    // Master output trim (dB) + Safety Limiter
    const auto limMode = suite::SafetyLimiter::effectiveMode(rt.limiterMode, rt.zeroLatencyMode);
    limiter_.setMasterVolumeDb(rt.masterVolumeDb);
    limiter_.setMode(limMode);
    limiter_.setCeilingDb(rt.limiterCeilingDb);
    limiter_.process(outL, renderR, numSamples);

    // Match Main Output's 64-sample Lookahead PDC latency on active TG aux output buses (without limiting dry stems)
    const bool delayAux = (limMode == suite::SafetyLimiter::Mode::Lookahead);
    if (delayAux && !auxDelayActive_) {
        clearAuxDelay();
    }
    auxDelayActive_ = delayAux;
    if (delayAux && anyAuxBus) {
        for (int i = 0; i < numSamples; ++i) {
            const size_t pos = static_cast<size_t>(auxDelayPos_);
            for (int t = 0; t < kAuxDelayCh; ++t) {
                if (tgPtrs[t] == nullptr) {
                    auxDelayRing_[static_cast<size_t>(t)][pos] = 0.0f;
                    continue;
                }
                const float dry = tgPtrs[t][i];
                tgPtrs[t][i] = auxDelayRing_[static_cast<size_t>(t)][pos];
                auxDelayRing_[static_cast<size_t>(t)][pos] = dry;
            }
            auxDelayPos_ = (auxDelayPos_ + 1) & (kAuxDelaySize - 1);
        }
    } else if (delayAux) {
        for (auto& ch : auxDelayRing_)
            ch.fill(0.0f);
        auxDelayPos_ = 0;
    }

    // Standalone Metronome & WAV recorder tap
    auto& bridge = suite::StandaloneAudioBridge::instance();
    bridge.mixMetronomeIfEnabled(outL, renderR, numSamples, currentSampleRate_);
    const float* tapPtrs[2] = {outL, renderR};
    bridge.tapAudioBlock(tapPtrs, 2, numSamples);

    if (mainCh == 1 && renderR != outL) {
        for (int i = 0; i < numSamples; ++i)
            outL[i] = 0.5f * (outL[i] + renderR[i]);
    }

    // Zero-allocation streaming MidiOutFramer (fixes multi-block SysEx & non-SysEx TX drops!)
    midiMessages.clear();
    uint8_t outByte = 0;
    while (midiOutRing_.pop(outByte)) {
        midiOutFramer_.pushByte(outByte, 0, [&](const uint8_t* bytes, int len, int pos) {
            midiMessages.addEvent(bytes, len, pos);
        });
    }

    if (midiActivityHoldSamples_ > 0)
        midiActivityHoldSamples_ = std::max(0, midiActivityHoldSamples_ - numSamples);

    const double elapsedUs = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
    const double budgetUs = (static_cast<double>(numSamples) / currentSampleRate_) * 1.0e6;
    const float blockCpu = budgetUs > 1.0 ? static_cast<float>(std::clamp((elapsedUs / budgetUs) * 100.0, 0.0, 100.0)) : 0.0f;
    cpuLoadPct_ = 0.88f * cpuLoadPct_ + 0.12f * blockCpu;

    publishSnapshotLocked(limiter_.peakL(), limiter_.peakR(), limiter_.gainReductionDb(), limiter_.clipped(), cpuLoadPct_);
    board_.synth().decayMeters(0.84f);
    secondary_->board.synth().decayMeters(0.84f);
}

void OpenAMTX802Processor::buildShowcaseSnapshot(UiSnapshotPod& pod) const {
    pod.romLoaded = true;
    pod.previewShowcase = true;
    pod.lcd.displayOn = true;
    pod.lcd.cursorOn = false;
    pod.lcd.blinkOn = false;
    const char* l0 = "PERFORMANCE INT 01 TX802 STEREO E.PIANO ";
    const char* l1 = "TG1:I01 E.PIANO 1  TG2:I02 TINE EP  I+II";
    pod.lcd.line0.fill(' ');
    pod.lcd.line1.fill(' ');
    for (size_t i = 0; i < 40 && l0[i] != '\0'; ++i) pod.lcd.line0[i] = static_cast<uint8_t>(l0[i]);
    for (size_t i = 0; i < 40 && l1[i] != '\0'; ++i) pod.lcd.line1[i] = static_cast<uint8_t>(l1[i]);

    pod.currentPerf = 0;
    pod.currentMode = 0;
    pod.selectedTg = 0;
    pod.mixLatch1 = 0xAA;
    pod.mixLatch2 = 0x55;
    pod.totalActiveVoices = 8;
    pod.peakL = 0.68f;
    pod.peakR = 0.64f;
    pod.grDb = 0.0f;
    pod.clipped = false;
    pod.cpuPct = 7.0f;
    pod.midiActivity = true;
    copyStrToFixed(pod.perfName, sizeof(pod.perfName), "TX802 STEREO E.PIANO");
    copyStrToFixed(pod.romVersion, sizeof(pod.romVersion), "XB224 v1.5 (PREVIEW)");
    copyStrToFixed(pod.romFileName, sizeof(pod.romFileName), "Preview Mode");

    for (int t = 0; t < 8; ++t) {
        copyStrToFixed(pod.tgs[static_cast<size_t>(t)].voiceName, sizeof(pod.tgs[0].voiceName),
                       board_.tgVoiceName(t));
        pod.tgs[static_cast<size_t>(t)].voiceNum = board_.tgVoiceNumber(t);
        pod.tgs[static_cast<size_t>(t)].rxCh = board_.tgMidiChannel(t);
        pod.tgs[static_cast<size_t>(t)].outAssign = board_.tgOutputAssign(t);
        pod.tgs[static_cast<size_t>(t)].volume = board_.tgOutputVolume(t);
        pod.tgs[static_cast<size_t>(t)].groupMaster = board_.tgGroupMaster(t);
        pod.tgs[static_cast<size_t>(t)].activeVoices = (t < 4) ? 2 : 0;
        pod.tgs[static_cast<size_t>(t)].led = (t < 4);
        pod.tgs[static_cast<size_t>(t)].peak = (t < 4) ? (0.42f - 0.05f * static_cast<float>(t)) : 0.0f;
    }

    const auto vi = board_.inspectTgVoice(0);
    copyStrToFixed(pod.inspectorVoiceName, sizeof(pod.inspectorVoiceName), vi.voiceName);
    pod.inspectorAlgorithm = vi.algorithm;
    pod.inspectorFeedback = vi.feedback;
    pod.inspectorOpMask = vi.opEnableMask;
    pod.inspectorLfoWave = vi.lfoWave;
    pod.inspectorLfoSpeed = vi.lfoSpeed;
    pod.inspectorMonoMode = vi.monoMode;
    pod.inspectorOps = vi.ops;
    size_t tgIdx = 0;
    while (tgIdx < 8) {
        auto& tv = pod.tgVoices[tgIdx];
        board_.inspectTgVoiceFixed(static_cast<int>(tgIdx), tv.voiceName, sizeof(tv.voiceName),
                                   tv.algorithm, tv.feedback, tv.opEnableMask,
                                   tv.lfoWave, tv.lfoSpeed, tv.monoMode, tv.ops);
        ++tgIdx;
    }

    pod.activeNotes.fill(false);
    pod.activeNotes[60] = true;
    pod.activeNotes[64] = true;
    pod.activeNotes[67] = true;
    pod.activeNotes[71] = true;
}

void OpenAMTX802Processor::publishSnapshotLocked(float peakL, float peakR, float grDb, bool clipped, float cpuPct) {
    PerfNameTable names{};
    int perfIdx = 0;
    while (perfIdx < 64) {
        board_.copyPerformanceName(perfIdx, names[static_cast<size_t>(perfIdx)].data(),
                                   names[static_cast<size_t>(perfIdx)].size());
        ++perfIdx;
    }
    perfNamesBuf_.publish(names);

    UiSnapshotPod pod{};
    if (!board_.isRomLoaded() && previewShowcase_.load(std::memory_order_relaxed)) {
        buildShowcaseSnapshot(pod);
        snapPodBuf_.publish(pod);
        return;
    }

    pod.lcd = board_.lcd().snapshot();
    const auto tel = board_.synth().getTelemetry();
    const auto tel1 = secondary_->board.synth().getTelemetry();
    for (int i = 0; i < 8; ++i) {
        auto& dst = pod.tgs[static_cast<size_t>(i)];
        board_.copyTgVoiceName(i, dst.voiceName, sizeof(dst.voiceName));
        dst.voiceNum = board_.tgVoiceNumber(i);
        dst.rxCh = board_.tgMidiChannel(i);
        dst.outAssign = board_.tgOutputAssign(i);
        dst.volume = board_.tgOutputVolume(i);
        dst.groupMaster = board_.tgGroupMaster(i);
        dst.peak = std::max(tel.tgPeak[static_cast<size_t>(i)], tel1.tgPeak[static_cast<size_t>(i)]);
        dst.led = tel.tgLed[static_cast<size_t>(i)] || tel1.tgLed[static_cast<size_t>(i)];
        dst.activeVoices = tel.tgActiveVoices[static_cast<size_t>(i)] + tel1.tgActiveVoices[static_cast<size_t>(i)];
    }

    pod.totalActiveVoices = tel.totalActiveVoices + tel1.totalActiveVoices;
    pod.peakL = peakL;
    pod.peakR = peakR;
    pod.grDb = grDb;
    pod.clipped = clipped;
    pod.cpuPct = cpuPct;
    pod.currentPerf = board_.currentPerformanceNumber();
    pod.currentMode = board_.currentMode();
    pod.selectedTg = board_.currentSelectedTg();

    board_.inspectTgVoiceFixed(pod.selectedTg, pod.inspectorVoiceName, sizeof(pod.inspectorVoiceName),
                               pod.inspectorAlgorithm, pod.inspectorFeedback, pod.inspectorOpMask,
                               pod.inspectorLfoWave, pod.inspectorLfoSpeed, pod.inspectorMonoMode,
                               pod.inspectorOps);
    size_t tgIdx = 0;
    while (tgIdx < 8) {
        auto& tv = pod.tgVoices[tgIdx];
        board_.inspectTgVoiceFixed(static_cast<int>(tgIdx), tv.voiceName, sizeof(tv.voiceName),
                                   tv.algorithm, tv.feedback, tv.opEnableMask,
                                   tv.lfoWave, tv.lfoSpeed, tv.monoMode, tv.ops);
        ++tgIdx;
    }

    pod.mixLatch1 = board_.synth().mixLatch1();
    pod.mixLatch2 = board_.synth().mixLatch2();
    board_.copyCurrentPerformanceName(pod.perfName, sizeof(pod.perfName));
    board_.copyRomVersion(pod.romVersion, sizeof(pod.romVersion));
    copyStrToFixed(pod.romFileName, sizeof(pod.romFileName), loadedRomNameBuf_.data());
    pod.romLoaded = board_.isRomLoaded();
    pod.cartridgeLoaded = board_.hasVirtualCartridge();
    pod.previewShowcase = false;
    pod.customDataRomLoaded = board_.dataRom().isCustomLoaded();
    pod.midiActivity = midiActivityHoldSamples_ > 0;
    pod.subCpuCommands = tel.subCpuCommands;
    pod.activeNotes = activeMidiNotes_;

    snapPodBuf_.publish(pod);
}

OpenAMTX802Processor::UiSnapshot OpenAMTX802Processor::getUiSnapshot() const {
    const auto pod = snapPodBuf_.read();
    UiSnapshot s{};
    s.lcd = pod.lcd;
    for (int i = 0; i < 8; ++i) {
        const auto& src = pod.tgs[static_cast<size_t>(i)];
        auto& dst = s.tgs[static_cast<size_t>(i)];
        dst.voiceName = src.voiceName;
        dst.voiceNum = src.voiceNum;
        dst.rxCh = src.rxCh;
        dst.outAssign = src.outAssign;
        dst.volume = src.volume;
        dst.groupMaster = src.groupMaster;
        dst.peak = src.peak;
        dst.led = src.led;
        dst.activeVoices = src.activeVoices;

        const auto& vsrc = pod.tgVoices[static_cast<size_t>(i)];
        auto& vdst = s.tgVoices[static_cast<size_t>(i)];
        vdst.voiceName = vsrc.voiceName;
        vdst.algorithm = vsrc.algorithm;
        vdst.feedback = vsrc.feedback;
        vdst.opEnableMask = vsrc.opEnableMask;
        vdst.lfoWave = vsrc.lfoWave;
        vdst.lfoSpeed = vsrc.lfoSpeed;
        vdst.monoMode = vsrc.monoMode;
        vdst.ops = vsrc.ops;
    }
    s.voiceInspector.voiceName = pod.inspectorVoiceName;
    s.voiceInspector.algorithm = pod.inspectorAlgorithm;
    s.voiceInspector.feedback = pod.inspectorFeedback;
    s.voiceInspector.opEnableMask = pod.inspectorOpMask;
    s.voiceInspector.lfoWave = pod.inspectorLfoWave;
    s.voiceInspector.lfoSpeed = pod.inspectorLfoSpeed;
    s.voiceInspector.monoMode = pod.inspectorMonoMode;
    s.voiceInspector.ops = pod.inspectorOps;
    s.totalActiveVoices = pod.totalActiveVoices;
    s.peakL = pod.peakL;
    s.peakR = pod.peakR;
    s.grDb = pod.grDb;
    s.clipped = pod.clipped;
    s.cpuPct = pod.cpuPct;
    s.currentPerf = pod.currentPerf;
    s.currentMode = pod.currentMode;
    s.selectedTg = pod.selectedTg;
    s.mixLatch1 = pod.mixLatch1;
    s.mixLatch2 = pod.mixLatch2;
    s.perfName = pod.perfName;
    s.romVersion = pod.romVersion;
    s.romFileName = pod.romFileName;
    s.romLoaded = pod.romLoaded;
    s.cartridgeLoaded = pod.cartridgeLoaded;
    s.previewShowcase = pod.previewShowcase;
    s.customDataRomLoaded = pod.customDataRomLoaded;
    s.midiActivity = pod.midiActivity;
    s.subCpuCommands = pod.subCpuCommands;
    s.activeNotes = pod.activeNotes;
    return s;
}

void OpenAMTX802Processor::enablePreviewShowcase(bool enable) {
    previewShowcase_.store(enable, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lk(boardMutex_);
    publishSnapshotLocked(0.0f, 0.0f, 0.0f, false, 0.0f);
}

void OpenAMTX802Processor::setPanelKey(PanelKey key, bool down) {
    enqueueUiCmd({UiCmd::Type::PanelKeyState, static_cast<int>(key), down ? 1 : 0, 0, 0});
}

void OpenAMTX802Processor::pressPanelKey(PanelKey key, int holdMs) {
    enqueueUiCmd({UiCmd::Type::PanelKeyPress, static_cast<int>(key), holdMs, 0, 0});
}

void OpenAMTX802Processor::toggleLatchKey(PanelKey key) {
    enqueueUiCmd({UiCmd::Type::ToggleLatch, static_cast<int>(key), 0, 0, 0});
}

bool OpenAMTX802Processor::isKeyLatched(PanelKey key) const {
    const uint8_t idx = static_cast<uint8_t>(key);
    return idx < 32 ? latchedKeys_[idx].load(std::memory_order_relaxed) : false;
}

bool OpenAMTX802Processor::hasAnyLatchedKey() const {
    for (const auto& b : latchedKeys_) {
        if (b.load(std::memory_order_relaxed)) return true;
    }
    return false;
}

void OpenAMTX802Processor::clearLatchedKeys() {
    enqueueUiCmd({UiCmd::Type::ClearLatches, 0, 0, 0, 0});
}

void OpenAMTX802Processor::sendVirtualPitchBend(int value14Bit) {
    enqueueUiCmd({UiCmd::Type::PitchBend, value14Bit, 0, 0, 0});
}

void OpenAMTX802Processor::sendVirtualModWheel(int value7Bit) {
    enqueueUiCmd({UiCmd::Type::ModWheel, value7Bit, 0, 0, 0});
}

void OpenAMTX802Processor::midiPanic() {
    enqueueUiCmd({UiCmd::Type::Panic, 0, 0, 0, 0});
}

void OpenAMTX802Processor::triggerTestChord() {
    enqueueUiCmd({UiCmd::Type::TestChord, 0, 0, 0, 0});
}

void OpenAMTX802Processor::stopTestChord() {
    enqueueUiCmd({UiCmd::Type::StopTestChord, 0, 0, 0, 0});
}

void OpenAMTX802Processor::sendVirtualMidiNote(int midiNote, bool isOn, int velocity) {
    enqueueUiCmd({isOn ? UiCmd::Type::NoteOn : UiCmd::Type::NoteOff, midiNote, velocity, 0, 0});
}

void OpenAMTX802Processor::setTgVoiceParam(int tg0to7, int opIdx0to5, TX802Board::VoiceField field, uint8_t value) {
    enqueueUiCmd({UiCmd::Type::SetVoiceParam, tg0to7, opIdx0to5, static_cast<int>(field), static_cast<int>(value)});
    lastSession_.markDirty();
}

void OpenAMTX802Processor::copyOperator(int tg0to7, int srcOp0to5, int dstOp0to5) {
    enqueueUiCmd({UiCmd::Type::CopyOp, tg0to7, srcOp0to5, dstOp0to5, 0});
    pushUndoSnapshot();
}

void OpenAMTX802Processor::swapOperators(int tg0to7, int opA0to5, int opB0to5) {
    enqueueUiCmd({UiCmd::Type::SwapOp, tg0to7, opA0to5, opB0to5, 0});
    pushUndoSnapshot();
}

void OpenAMTX802Processor::copyTgVoice(int srcTg0to7, int dstTg0to7) {
    enqueueUiCmd({UiCmd::Type::CopyTg, srcTg0to7, dstTg0to7, 0, 0});
    pushUndoSnapshot();
}

void OpenAMTX802Processor::swapTgVoices(int tgA0to7, int tgB0to7) {
    enqueueUiCmd({UiCmd::Type::SwapTg, tgA0to7, tgB0to7, 0, 0});
    pushUndoSnapshot();
}

juce::StringArray OpenAMTX802Processor::getAllPerformanceNames() {
    juce::StringArray arr;
    std::lock_guard<std::mutex> lk(boardMutex_);
    auto sram = board_.saveSramState();
    for (int idx = 0; idx < 64; ++idx) {
        const size_t off = (0x4066 - 0x2000) + static_cast<size_t>(idx) * 84 + 64;
        std::string nm;
        for (int i = 0; i < 20; ++i) {
            const uint8_t c = sram[off + static_cast<size_t>(i)];
            nm.push_back((c >= 0x20 && c <= 0x7E) ? static_cast<char>(c) : ' ');
        }
        arr.add(juce::String(idx + 1).paddedLeft('0', 2) + " : " + juce::String(nm).trimEnd());
    }
    return arr;
}

void OpenAMTX802Processor::reboot(bool holdDiag89) {
    std::lock_guard<std::mutex> lk(boardMutex_);
    for (auto& k : latchedKeys_) k.store(false, std::memory_order_relaxed);
    resetDualRoutingLocked();
    diagMode_ = holdDiag89;
    board_.powerOn(holdDiag89);
    if (!holdDiag89)
        secondary_->board.powerOn(false);
    publishSnapshotLocked(0.0f, 0.0f, 0.0f, false, 0.0f);
}

void OpenAMTX802Processor::factoryResetSram() {
    std::lock_guard<std::mutex> lk(boardMutex_);
    for (auto& k : latchedKeys_) k.store(false, std::memory_order_relaxed);
    resetDualRoutingLocked();
    diagMode_ = false;
    board_.initializeFactorySram();
    secondary_->board.initializeFactorySram();
    if (board_.isRomLoaded()) {
        board_.powerOn(false);
        secondary_->board.powerOn(false);
    }
    publishSnapshotLocked(0.0f, 0.0f, 0.0f, false, 0.0f);
    patchDirty_.store(false, std::memory_order_relaxed);
}

void OpenAMTX802Processor::selectPerformance(int perfIndex0to63) {
    const int target = std::clamp(perfIndex0to63, 0, 63);
    midiCc_.clearPerformance();
    {
        std::lock_guard<std::mutex> lk(boardMutex_);
        for (TX802Board* bp : {&board_, &secondary_->board}) {
            auto& b = *bp;
            if (!b.isRomLoaded()) {
                b.setActivePerformanceIndexDirect(target);
                continue;
            }
            b.releaseAllKeys();
            b.pressKey(PanelKey::PerfSelect, 35);
            b.runMilliseconds(65.0);
            const int num = target + 1;
            if (num >= 10) {
                b.pressKey(static_cast<PanelKey>(num / 10), 35);
                b.runMilliseconds(65.0);
            }
            b.pressKey(static_cast<PanelKey>(num % 10), 35);
            b.runMilliseconds(65.0);
            b.pressKey(PanelKey::Enter, 40);
            b.runMilliseconds(60.0);
            uint64_t prevCmds = b.synth().getTelemetry().subCpuCommands;
            int quietSlices = 0;
            for (int slice = 0; slice < 24; ++slice) {
                b.runMilliseconds(15.0);
                const uint64_t curCmds = b.synth().getTelemetry().subCpuCommands;
                if (curCmds == prevCmds) {
                    if (++quietSlices >= 2) break;
                    continue;
                }
                prevCmds = curCmds;
                quietSlices = 0;
            }
        }
        resetDualRoutingLocked();
        publishSnapshotLocked(0.0f, 0.0f, 0.0f, false, 0.0f);
    }
    activePatchName_ = getProgramName(target);
    activePatchUri_ = "tx802://perf/" + juce::String(target);
    patchDirty_.store(false, std::memory_order_relaxed);
    lastLoadedPatchBlock_ = capturePatchStateBlock();
    patchManager_.recordRecent(activePatchUri_);
    updateHostDisplay(ChangeDetails().withProgramChanged(true).withNonParameterStateChanged(true));
    lastSession_.markDirty();
}

int OpenAMTX802Processor::getCurrentProgram() {
    return static_cast<int>(snapPodBuf_.read().currentPerf);
}

void OpenAMTX802Processor::setCurrentProgram(int index) {
    selectPerformance(index);
}

const juce::String OpenAMTX802Processor::getProgramName(int index) {
    const int idx = std::clamp(index, 0, 63);
    const auto names = perfNamesBuf_.read();
    return juce::String(idx + 1).paddedLeft('0', 2) + " "
         + juce::String(names[static_cast<size_t>(idx)].data()).trimEnd();
}

juce::String OpenAMTX802Processor::currentPatchDisplayName() const {
    if (activePatchUri_.startsWith("tx802://voice/") && activePatchName_.isNotEmpty())
        return activePatchName_;
    const auto snap = getUiSnapshot();
    if (snap.romLoaded && !snap.perfName.empty()) {
        return juce::String(static_cast<int>(snap.currentPerf) + 1).paddedLeft('0', 2)
             + " " + juce::String(snap.perfName).trimEnd();
    }
    return activePatchName_;
}

void OpenAMTX802Processor::rebuildPatchBanks() {
    std::vector<suite::BankRecord> banks;
    std::lock_guard<std::mutex> lk(boardMutex_);
    const auto sram = board_.saveSramState();

    // Bank 1 (Default): Alan M Bank A (64 Internal SRAM Voices)
    {
        suite::BankRecord b;
        b.id = "tx802_int_voice";
        b.name = "Alan M Bank A";
        b.kind = suite::BankKind::Factory;
        b.readOnly = true;
        for (int i = 0; i < 64; ++i) {
            const juce::String nm(board_.getInternalVoiceName(i));
            suite::PatchRecord rec;
            rec.uri = "tx802://voice/int/" + juce::String(i);
            rec.bankId = b.id;
            rec.slotIndex = i;
            rec.name = "I" + juce::String(i + 1).paddedLeft('0', 2) + " " + nm;
            rec.nativeCategory = "Alan M FM";
            rec.stdCategory = inferCategory(nm);
            rec.readOnly = true;
            rec.contentHash = suite::fnv1a64(&sram[0x4000 + static_cast<size_t>(i) * 128], 128);
            b.patches.push_back(std::move(rec));
        }
        banks.push_back(std::move(b));
    }

    // Bank 2 & 3: Factory Preset ROM Bank A & B (64 each)
    for (int pb = 0; pb < 2; ++pb) {
        suite::BankRecord b;
        b.id = (pb == 0) ? "tx802_rom_a" : "tx802_rom_b";
        b.name = (pb == 0) ? "Preset ROM Bank A" : "Preset ROM Bank B";
        b.kind = suite::BankKind::Factory;
        b.readOnly = true;
        const char prefix = (pb == 0) ? 'A' : 'B';
        for (int i = 0; i < 64; ++i) {
            const juce::String nm(board_.getPresetVoiceName(pb, i));
            uint8_t packed[128]{};
            for (int j = 0; j < 128; ++j)
                packed[j] = board_.dataRom().readBank(static_cast<uint8_t>(2 + pb), static_cast<uint16_t>(i * 128 + j));
            suite::PatchRecord rec;
            rec.uri = "tx802://voice/rom" + juce::String(pb == 0 ? "a/" : "b/") + juce::String(i);
            rec.bankId = b.id;
            rec.slotIndex = i;
            rec.name = juce::String::charToString(prefix) + juce::String(i + 1).paddedLeft('0', 2) + " " + nm;
            rec.nativeCategory = (pb == 0) ? "ROM A" : "ROM B";
            rec.stdCategory = inferCategory(nm);
            rec.readOnly = true;
            rec.contentHash = suite::fnv1a64(packed, 128);
            b.patches.push_back(std::move(rec));
        }
        banks.push_back(std::move(b));
    }

    // Bank 4: 64 Factory Internal Performances
    {
        suite::BankRecord b;
        b.id = "tx802_int_perf";
        b.name = "Internal Performances";
        b.kind = suite::BankKind::HardwareRom;
        b.readOnly = true;
        for (int i = 0; i < 64; ++i) {
            const size_t off = (0x4066 - 0x2000) + static_cast<size_t>(i) * 84;
            std::string nm;
            for (int c = 0; c < 20; ++c) {
                const uint8_t ch = sram[off + 64 + static_cast<size_t>(c)];
                nm.push_back((ch >= 0x20 && ch <= 0x7E) ? static_cast<char>(ch) : ' ');
            }
            const juce::String clean = juce::String(nm).trimEnd();
            suite::PatchRecord rec;
            rec.uri = "tx802://perf/" + juce::String(i);
            rec.bankId = b.id;
            rec.slotIndex = i;
            rec.name = juce::String(i + 1).paddedLeft('0', 2) + " " + (clean.isEmpty() ? juce::String("Performance") : clean);
            rec.nativeCategory = "Performance";
            rec.stdCategory = inferCategory(clean);
            rec.readOnly = true;
            rec.contentHash = suite::fnv1a64(&sram[off], 84);
            b.patches.push_back(std::move(rec));
        }
        banks.push_back(std::move(b));
    }

    // Virtual RAM4 Cartridge Slot
    {
        suite::BankRecord b;
        b.id = "tx802_ram4_cart";
        b.name = board_.hasVirtualCartridge() ? "RAM4 Cartridge (Loaded)" : "RAM4 Cartridge Slot (Empty)";
        b.kind = suite::BankKind::Cartridge;
        b.readOnly = true;
        for (int i = 0; i < board_.virtualCartVoiceCount(); ++i) {
            const juce::String nm(board_.getCartridgeVoiceName(i));
            suite::PatchRecord rec;
            rec.uri = "tx802://voice/cart/" + juce::String(i);
            rec.bankId = b.id;
            rec.slotIndex = i;
            rec.name = "C" + juce::String(i + 1).paddedLeft('0', 2) + " " + nm;
            rec.nativeCategory = "RAM4";
            rec.stdCategory = inferCategory(nm);
            rec.readOnly = true;
            rec.contentHash = suite::fnv1a64(rec.name.toRawUTF8(), static_cast<size_t>(rec.name.getNumBytesAsUTF8()));
            b.patches.push_back(std::move(rec));
        }
        banks.push_back(std::move(b));
    }

    // User Bank files (*.oamtx, *.syx, and *.zip archives) — root + custom sub-folders + external sources
    auto scanUserBank = [&](const juce::String& bankId, const juce::String& bankName, const juce::File& folder,
                            bool readOnly = false, bool recursive = true) {
        suite::BankRecord b;
        b.id = bankId;
        b.name = bankName;
        b.kind = suite::BankKind::User;
        b.readOnly = readOnly;
        b.originalIndex = static_cast<int>(banks.size());
        b.folderPath = folder;
        const auto files = suite::PatchBankManager::collectPatchFiles(
            folder, ".oamtx;.syx", patchManager_.zipCacheDirectory(), recursive);
        int idx = 0;
        for (const auto& f : files) {
            suite::PatchRecord rec;
            rec.uri = "file://" + f.getFullPathName();
            rec.bankId = b.id;
            rec.slotIndex = idx++;
            rec.name = f.getFileNameWithoutExtension();
            rec.stdCategory = inferCategory(rec.name);
            rec.readOnly = readOnly;
            rec.sourceFile = f;
            rec.contentHash = suite::fnv1a64(rec.name.toRawUTF8(), static_cast<size_t>(rec.name.getNumBytesAsUTF8()));
            b.patches.push_back(std::move(rec));
        }
        banks.push_back(std::move(b));
    };

    const auto rootDir = userBanksDir();
    scanUserBank("tx802_user", "User Patches", rootDir, false, false);
    if (rootDir.isDirectory()) {
        for (const auto& sub : rootDir.findChildFiles(juce::File::findDirectories, false)) {
            if (sub.isSymbolicLink()) continue;
            scanUserBank("tx802_user_" + sub.getFileName(), sub.getFileName(), sub, false, true);
        }
    }
    for (const auto& src : patchManager_.externalSources()) {
        if (!src.enabled) continue;
        const juce::File target(src.path);
        if (!target.exists()) continue;
        scanUserBank("ext_" + src.id, target.getFileNameWithoutExtension(), target, true, true);
    }

    patchManager_.setBanks(std::move(banks));
}

bool OpenAMTX802Processor::loadPatchRecord(const suite::PatchRecord& rec) {
    if (rec.uri.startsWith("tx802://perf/")) {
        const int idx = rec.uri.fromLastOccurrenceOf("/", false, false).getIntValue();
        selectPerformance(idx);
        return true;
    }
    if (rec.uri.startsWith("tx802://voice/")) {
        int sourceKind = 0;
        if (rec.uri.contains("/int/")) sourceKind = 0;
        else if (rec.uri.contains("/roma/")) sourceKind = 1;
        else if (rec.uri.contains("/romb/")) sourceKind = 2;
        else if (rec.uri.contains("/cart/")) sourceKind = 3;
        const int idx = rec.uri.fromLastOccurrenceOf("/", false, false).getIntValue();
        bool ok = false;
        {
            std::lock_guard<std::mutex> lk(boardMutex_);
            const int tg = board_.currentSelectedTg();
            ok = board_.loadVoiceIntoTg(tg, sourceKind, idx);
            if (ok)
                secondary_->board.loadVoiceIntoTg(tg, sourceKind, idx);
            publishSnapshotLocked(0.0f, 0.0f, 0.0f, false, 0.0f);
        }
        if (ok) {
            activePatchName_ = rec.name;
            activePatchUri_ = rec.uri;
            patchDirty_.store(false, std::memory_order_relaxed);
            lastLoadedPatchBlock_ = capturePatchStateBlock();
            patchManager_.recordRecent(rec.uri);
            pushUndoSnapshot();
        }
        return ok;
    }
    if (rec.sourceFile.existsAsFile()) {
        if (rec.sourceFile.hasFileExtension(".syx")) {
            const auto uri = rec.uri;
            const auto name = rec.name;
            juce::String msg;
            const bool ok = loadFileFromDisk(rec.sourceFile, msg);
            if (ok) {
                activePatchName_ = name;
                activePatchUri_ = uri;
                patchDirty_.store(false, std::memory_order_relaxed);
                patchManager_.recordRecent(uri);
            }
            return ok;
        }
        juce::MemoryBlock mb;
        if (rec.sourceFile.loadFileAsData(mb) && mb.getSize() > 0) {
            applyPatchStateBlock(mb, true);
            activePatchName_ = rec.name;
            activePatchUri_ = rec.uri;
            patchDirty_.store(false, std::memory_order_relaxed);
            lastLoadedPatchBlock_ = mb;
            patchManager_.recordRecent(rec.uri);
            return true;
        }
    }
    return false;
}

bool OpenAMTX802Processor::saveCurrentUserPatch(const juce::String& name, const juce::String& category) {
    const juce::String safe = name.trim().isEmpty() ? juce::String("TX802 Patch") : name.trim();
    const auto dir = userBanksDir();
    dir.createDirectory();
    const auto out = dir.getChildFile(juce::File::createLegalFileName(safe) + ".oamtx");
    const auto mb = capturePatchStateBlock();
    if (!out.replaceWithData(mb.getData(), mb.getSize()))
        return false;
    activePatchName_ = safe;
    activePatchUri_ = "file://" + out.getFullPathName();
    patchDirty_.store(false, std::memory_order_relaxed);
    lastLoadedPatchBlock_ = mb;
    rebuildPatchBanks();
    if (category.isNotEmpty()) {
        suite::PatchMetaOverlay meta = patchManager_.metadataFor(activePatchUri_);
        meta.customCategory = category;
        patchManager_.setMetadata(activePatchUri_, meta);
    }
    return true;
}

bool OpenAMTX802Processor::createUserPatchBank(const juce::String& name) {
    const auto safe = juce::File::createLegalFileName(name.trim());
    if (safe.isEmpty()) return false;
    const bool ok = userBanksDir().getChildFile(safe).createDirectory().wasOk();
    rebuildPatchBanks();
    return ok;
}

bool OpenAMTX802Processor::renameUserPatchBank(const juce::String& bankId, const juce::String& newName) {
    const auto safe = juce::File::createLegalFileName(newName.trim());
    if (safe.isEmpty() || bankId == "tx802_user") return false;
    for (const auto& b : patchManager_.banks()) {
        if (b.id == bankId && b.kind == suite::BankKind::User && b.folderPath.isDirectory()) {
            const bool ok = b.folderPath.moveFileTo(b.folderPath.getParentDirectory().getChildFile(safe));
            rebuildPatchBanks();
            return ok;
        }
    }
    return false;
}

bool OpenAMTX802Processor::duplicateUserPatchBank(const juce::String& bankId) {
    for (const auto& b : patchManager_.banks()) {
        if (b.id == bankId && b.kind == suite::BankKind::User && b.folderPath.isDirectory()) {
            const auto dst = userBanksDir().getChildFile(b.folderPath.getFileName() + " Copy");
            const bool ok = b.folderPath.copyDirectoryTo(dst);
            rebuildPatchBanks();
            return ok;
        }
    }
    return false;
}

bool OpenAMTX802Processor::deleteUserPatchBank(const juce::String& bankId) {
    if (bankId == "tx802_user") return false;
    for (const auto& b : patchManager_.banks()) {
        if (b.id == bankId && b.kind == suite::BankKind::User && b.folderPath.isDirectory()) {
            const bool ok = b.folderPath.deleteRecursively();
            rebuildPatchBanks();
            return ok;
        }
    }
    return false;
}

void OpenAMTX802Processor::initCurrentPatch() {
    pushUndoSnapshot();
    factoryResetSram();
    activePatchName_ = "01 TX802 STEREO E.PIANO";
    patchDirty_.store(false, std::memory_order_relaxed);
    lastLoadedPatchBlock_ = capturePatchStateBlock();
}

void OpenAMTX802Processor::revertCurrentPatch() {
    if (lastLoadedPatchBlock_.getSize() > 0) {
        applyPatchStateBlock(lastLoadedPatchBlock_);
        patchDirty_.store(false, std::memory_order_relaxed);
    }
}

void OpenAMTX802Processor::mutateCurrentPatch(float amount01) {
    pushUndoSnapshot();
    suite::PatchBankManager::mutateApvtsParameters(
        apvts_, amount01,
        [this](const juce::String& id) { return midiCc_.isLocked(id); },
        [this](const juce::String& id) { return extSettings_.rt.lockMasterSection && id == "masterGain"; });
    // Also subtly mutate active TG operator levels / feedback within musical bounds
    juce::Random rng;
    std::lock_guard<std::mutex> lk(boardMutex_);
    const int tg = board_.currentSelectedTg();
    const auto vi = board_.inspectTgVoice(tg);
    const int deltaFb = static_cast<int>(std::round((rng.nextFloat() * 2.0f - 1.0f) * 3.0f * amount01));
    const uint8_t nextFb = static_cast<uint8_t>(std::clamp(static_cast<int>(vi.feedback) + deltaFb, 0, 7));
    board_.setTgVoiceParam(tg, 0, TX802Board::VoiceField::Feedback, nextFb);
    secondary_->board.setTgVoiceParam(tg, 0, TX802Board::VoiceField::Feedback, nextFb);
    for (int op = 0; op < 6; ++op) {
        const int deltaOl = static_cast<int>(std::round((rng.nextFloat() * 2.0f - 1.0f) * 24.0f * amount01));
        const int nextOl = std::clamp(static_cast<int>(vi.ops[static_cast<size_t>(op)].ol) + deltaOl, 0, 99);
        board_.setTgVoiceParam(tg, op, TX802Board::VoiceField::OpOl, static_cast<uint8_t>(nextOl));
        secondary_->board.setTgVoiceParam(tg, op, TX802Board::VoiceField::OpOl, static_cast<uint8_t>(nextOl));
    }
    publishSnapshotLocked(0.0f, 0.0f, 0.0f, false, 0.0f);
    patchDirty_.store(true, std::memory_order_relaxed);
}

void OpenAMTX802Processor::copyPatchToClipboard() {
    clipboardPatchBlock_ = capturePatchStateBlock();
}

void OpenAMTX802Processor::pastePatchFromClipboard() {
    if (clipboardPatchBlock_.getSize() > 0) {
        pushUndoSnapshot();
        applyPatchStateBlock(clipboardPatchBlock_, true);
        patchDirty_.store(true, std::memory_order_relaxed);
    }
}

void OpenAMTX802Processor::selectAbSlot(int slot) {
    abSlots_.selectSlot(slot,
        [this]() { return capturePatchStateBlock(); },
        [this](const juce::MemoryBlock& mb) { applyPatchStateBlock(mb); });
}

void OpenAMTX802Processor::copyActiveAbToOther() {
    abSlots_.copyActiveToOther([this]() { return capturePatchStateBlock(); });
}

void OpenAMTX802Processor::pushUndoSnapshot() {
    undoMgr_.pushSnapshot(capturePatchStateBlock());
}

bool OpenAMTX802Processor::performUndo() {
    juce::MemoryBlock out;
    if (!undoMgr_.undo(out)) return false;
    applyPatchStateBlock(out);
    return true;
}

bool OpenAMTX802Processor::performRedo() {
    juce::MemoryBlock out;
    if (!undoMgr_.redo(out)) return false;
    applyPatchStateBlock(out);
    return true;
}

bool OpenAMTX802Processor::exportCurrentVoiceSysex(const juce::File& dest) {
    std::vector<uint8_t> syx;
    {
        std::lock_guard<std::mutex> lk(boardMutex_);
        if (!board_.exportSingleVoiceSysex(board_.currentSelectedTg(), syx))
            return false;
    }
    return dest.replaceWithData(syx.data(), syx.size());
}

bool OpenAMTX802Processor::exportPatchPackZip(const juce::File& dest) {
    const auto tmpDir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("OpenAM_TX802_Export");
    tmpDir.createDirectory();
    const auto syxFile = tmpDir.getChildFile("TX802_ActiveVoice.syx");
    const auto stateFile = tmpDir.getChildFile("TX802_State.oamtx");
    exportCurrentVoiceSysex(syxFile);
    const auto mb = capturePatchStateBlock();
    stateFile.replaceWithData(mb.getData(), mb.getSize());
    return suite::PatchBankManager::exportFilesToZip(dest, {syxFile, stateFile});
}

bool OpenAMTX802Processor::backupNvramToFile(const juce::File& dest) {
    std::vector<uint8_t> sram;
    {
        std::lock_guard<std::mutex> lk(boardMutex_);
        sram = board_.saveSramState();
    }
    return dest.replaceWithData(sram.data(), sram.size());
}

bool OpenAMTX802Processor::restoreNvramFromFile(const juce::File& src) {
    juce::MemoryBlock mb;
    if (!src.existsAsFile() || !src.loadFileAsData(mb) || mb.getSize() != TX802Board::SRAM_SIZE)
        return false;
    std::vector<uint8_t> bytes(TX802Board::SRAM_SIZE);
    std::memcpy(bytes.data(), mb.getData(), TX802Board::SRAM_SIZE);
    {
        std::lock_guard<std::mutex> lk(boardMutex_);
        if (!board_.loadSramState(bytes)) return false;
        secondary_->board.loadSramState(bytes);
        diagMode_ = false;
        resetDualRoutingLocked();
        if (board_.isRomLoaded()) {
            board_.powerOn(false);
            secondary_->board.powerOn(false);
        }
        publishSnapshotLocked(0.0f, 0.0f, 0.0f, false, 0.0f);
    }
    rebuildPatchBanks();
    return true;
}

suite::HardwareRomInfo OpenAMTX802Processor::buildHardwareRomInfo() {
    suite::HardwareRomInfo info;
    info.isHardwareEmulator = true;
    info.expectedFiles = "TX802 XB224 IC6 27C256 (32 KB .bin / .rom / .zip)";
    info.loadedPath = loadedRomPath_;
    info.sha256 = romSha256Hex_.isEmpty() ? juce::String("(No ROM loaded)") : romSha256Hex_;
    info.crc32Hex = romCrc32Hex_.isEmpty() ? juce::String("--------") : romCrc32Hex_;
    const auto snap = getUiSnapshot();
    info.firmwareRevision = snap.romLoaded ? juce::String(snap.romVersion) : juce::String("Not loaded");
    info.dspTelemetry = "HD63B03Y @ 2.0 MHz (x2) | YM2604 OPS2 49.096 kHz | Voices: "
                      + juce::String(snap.totalActiveVoices) + "/" + juce::String(kMaxVoices) + " | CPU: "
                      + juce::String(snap.cpuPct, 1) + "%";
    return info;
}

juce::File OpenAMTX802Processor::renderPreviewWav() {
    const auto out = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("OpenAM_TX802_Preview.wav");
    constexpr double sr = 48000.0;
    constexpr int totalFrames = 48000 * 2;
    juce::AudioBuffer<float> wavBuf(2, totalFrames);
    wavBuf.clear();

    // Render clean FM preview chord (either from live ROM or clean 2-op sine EP fallback when no ROM present)
    const auto snap = getUiSnapshot();
    if (snap.romLoaded && !snap.previewShowcase) {
        std::lock_guard<std::mutex> lk(boardMutex_);
        for (uint8_t n : kTestChordNotes) board_.sendMidiNoteOn(0, n, 108);
        constexpr int blk = 256;
        for (int pos = 0; pos < totalFrames; pos += blk) {
            if (pos == 36000) {
                for (uint8_t n : kTestChordNotes) board_.sendMidiNoteOff(0, n);
            }
            const int n = std::min(blk, totalFrames - pos);
            board_.processAudio(wavBuf.getWritePointer(0) + pos, wavBuf.getWritePointer(1) + pos, n, sr);
        }
    } else {
        static constexpr double kFreqs[4] = {261.63, 329.63, 392.00, 493.88};
        for (int i = 0; i < totalFrames; ++i) {
            const double t = static_cast<double>(i) / sr;
            const double env = std::exp(-t * 2.2) * (1.0 - std::exp(-t * 140.0));
            double sL = 0.0, sR = 0.0;
            for (int k = 0; k < 4; ++k) {
                const double mod = std::sin(2.0 * juce::MathConstants<double>::pi * kFreqs[k] * 14.0 * t) * std::exp(-t * 10.0) * 1.1;
                const double car = std::sin(2.0 * juce::MathConstants<double>::pi * kFreqs[k] * t + mod);
                sL += car * ((k & 1) == 0 ? 0.22 : 0.16);
                sR += car * ((k & 1) == 1 ? 0.22 : 0.16);
            }
            wavBuf.setSample(0, i, static_cast<float>(sL * env));
            wavBuf.setSample(1, i, static_cast<float>(sR * env));
        }
    }

    if (out.existsAsFile()) out.deleteFile();
    juce::WavAudioFormat wav;
    if (auto stream = std::unique_ptr<juce::OutputStream>(out.createOutputStream().release())) {
        const auto opts = juce::AudioFormatWriterOptions{}
                              .withSampleRate(sr)
                              .withNumChannels(2)
                              .withBitsPerSample(16);
        if (auto writer = wav.createWriterFor(stream, opts)) {
            writer->writeFromAudioSampleBuffer(wavBuf, 0, totalFrames);
        }
    }
    return out;
}

juce::MemoryBlock OpenAMTX802Processor::capturePatchStateBlock() {
    juce::MemoryBlock mb;
    getStateInformation(mb);
    return mb;
}

void OpenAMTX802Processor::applyPatchStateBlock(const juce::MemoryBlock& mb, bool preserveLocked) {
    if (mb.getSize() == 0) return;

    // Preserve currently locked APVTS parameters & MIDI CC lock map across patch loads/pastes,
    // while allowing Undo/Redo/A-B/Revert to restore the user's exact edit snapshot.
    std::vector<std::pair<juce::String, float>> lockedVals;
    juce::ValueTree savedCcTree("SavedMidiCc");
    if (preserveLocked) {
        for (auto* p : getParameters()) {
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p)) {
                const auto id = ranged->getParameterID();
                if (midiCc_.isLocked(id))
                    lockedVals.emplace_back(id, ranged->getValue());
            }
        }
        midiCc_.writeState(savedCcTree);
    }

    setStateInformation(mb.getData(), static_cast<int>(mb.getSize()));

    if (preserveLocked) {
        midiCc_.restoreState(savedCcTree);
        for (const auto& [id, normVal] : lockedVals) {
            if (auto* p = apvts_.getParameter(id))
                p->setValueNotifyingHost(normVal);
        }
    }
}

void OpenAMTX802Processor::getStateInformation(juce::MemoryBlock& destData) {
    auto root = std::make_unique<juce::XmlElement>("OpenTX802V2State");
    root->setAttribute("version", 2);

    auto apvtsState = apvts_.copyState();
    midiCc_.writeState(apvtsState);
    if (auto apvtsXml = apvtsState.createXml())
        root->addChildElement(apvtsXml.release());

    std::vector<uint8_t> sram(TX802Board::SRAM_SIZE);
    std::vector<uint8_t> liveEdit(TX802Board::LIVE_EDIT_SIZE);
    juce::String romPathCopy;
    int currentPerf = 0;
    {
        std::lock_guard<std::mutex> lk(boardMutex_);
        board_.copySramState(sram.data());
        board_.copyLiveEditBuffer(liveEdit.data());
        romPathCopy = loadedRomPath_;
        currentPerf = static_cast<int>(board_.currentPerformanceNumber());
    }
    root->setAttribute("sramBase64", juce::Base64::toBase64(sram.data(), sram.size()));
    root->setAttribute("liveEditB64", juce::Base64::toBase64(liveEdit.data(), liveEdit.size()));
    root->setAttribute("romPath", romPathCopy);
    root->setAttribute("currentPerf", currentPerf);

    if (auto extXml = extSettings_.toXml())
        root->addChildElement(extXml.release());
    if (auto abXml = abSlots_.toXml())
        root->addChildElement(abXml.release());

    copyXmlToBinary(*root, destData);
}

void OpenAMTX802Processor::setStateInformation(const void* data, int sizeInBytes) {
    if (lastSession_.shouldIgnoreIncomingState())
        return;

    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (!xml) return;

    {
        auto suppress = lastSession_.suppressMarkingDirty();

        const bool isV2 = xml->hasTagName("OpenTX802V2State");
        const bool isV1 = xml->hasTagName(apvts_.state.getType());
        if (!isV2 && !isV1)
            return;

        // 1. Restore APVTS + MIDI CC mappings cleanly (preserve locked master section if configured BEFORE fromXml!)
        const bool prevLock = extSettings_.rt.lockMasterSection;
        const float prevMasterDb = extSettings_.rt.masterVolumeDb;
        const int prevLimiterMode = extSettings_.rt.limiterMode;
        const float prevLimiterCeilingDb = extSettings_.rt.limiterCeilingDb;
        const float savedMasterGain = apvts_.getRawParameterValue("masterGain")->load();
        if (isV2) {
            if (auto* apvtsXml = xml->getChildByName(apvts_.state.getType())) {
                auto vt = juce::ValueTree::fromXml(*apvtsXml);
                apvts_.replaceState(vt);
                midiCc_.restoreState(vt);
            }
            if (auto* extXml = xml->getChildByName("OpenAMExtendedSettings")) {
                extSettings_.fromXml(extXml);
                if (prevLock) {
                    extSettings_.rt.lockMasterSection = true;
                    extSettings_.rt.masterVolumeDb = prevMasterDb;
                    extSettings_.rt.limiterMode = prevLimiterMode;
                    extSettings_.rt.limiterCeilingDb = prevLimiterCeilingDb;
                }
                rtSettingsBuf_.publish(extSettings_.rt);
                updateLatencyOnMessageThread();
            }
            if (auto* abXml = xml->getChildByName("OpenAMAbCompare"))
                abSlots_.fromXml(abXml);
        } else {
            // Backward-compatible v1 blob: strip non-parameter hardware attributes before replacing APVTS state
            juce::XmlElement cleanApvts(*xml);
            cleanApvts.removeAttribute("sramBase64");
            cleanApvts.removeAttribute("romPath");
            auto vt = juce::ValueTree::fromXml(cleanApvts);
            apvts_.replaceState(vt);
            midiCc_.restoreState(vt);
        }
        // replaceState skips a bool that rounds to the saved value, so a raw host value such as 0.6 stays.
        for (auto* param : getParameters())
            if (auto* boolParam = dynamic_cast<juce::AudioParameterBool*>(param))
                param->setValue(boolParam->get() ? 1.0f : 0.0f);

        if (prevLock) {
            if (auto* p = apvts_.getParameter("masterGain"))
                p->setValueNotifyingHost(p->convertTo0to1(savedMasterGain));
        }

        // 2. Reload ROM whenever savedRomPath is non-empty and differs from currently loaded ROM path
        const auto savedRomPath = xml->getStringAttribute("romPath");
        if (savedRomPath.isNotEmpty() && savedRomPath != loadedRomPath_) {
            const juce::File romFile(savedRomPath);
            if (romFile.existsAsFile()) {
                juce::String msg;
                loadFileFromDisk(romFile, msg);
            }
        }

        // 3. Restore 24 KB SRAM -> powerOn -> overlay unsaved live edit buffer (preserving edits!)
        const auto sramB64 = xml->getStringAttribute("sramBase64");
        const auto liveB64 = xml->getStringAttribute("liveEditB64");
        {
            std::lock_guard<std::mutex> lk(boardMutex_);
            if (sramB64.isNotEmpty()) {
                juce::MemoryOutputStream mos;
                if (juce::Base64::convertFromBase64(mos, sramB64) && mos.getDataSize() == TX802Board::SRAM_SIZE) {
                    std::vector<uint8_t> bytes(TX802Board::SRAM_SIZE);
                    std::memcpy(bytes.data(), mos.getData(), TX802Board::SRAM_SIZE);
                    board_.loadSramState(bytes);
                    secondary_->board.loadSramState(bytes);
                    if (board_.isRomLoaded()) {
                        board_.powerOn(false);
                        secondary_->board.powerOn(false);
                    }
                }
            }
            if (liveB64.isNotEmpty()) {
                juce::MemoryOutputStream mos;
                if (juce::Base64::convertFromBase64(mos, liveB64) && mos.getDataSize() == TX802Board::LIVE_EDIT_SIZE) {
                    std::vector<uint8_t> liveBytes(TX802Board::LIVE_EDIT_SIZE);
                    std::memcpy(liveBytes.data(), mos.getData(), TX802Board::LIVE_EDIT_SIZE);
                    board_.loadLiveEditBuffer(liveBytes);
                    secondary_->board.loadLiveEditBuffer(liveBytes);
                }
            }
            const int savedPerfAttr = xml->getIntAttribute("currentPerf", -1);
            if (savedPerfAttr >= 0 && savedPerfAttr < 64 && !board_.isRomLoaded()) {
                board_.setActivePerformanceIndexDirect(savedPerfAttr);
                secondary_->board.setActivePerformanceIndexDirect(savedPerfAttr);
            }
            diagMode_ = false;
            resetDualRoutingLocked();
            publishSnapshotLocked(0.0f, 0.0f, 0.0f, false, 0.0f);
        }

        const int savedPerf = xml->getIntAttribute("currentPerf", -1);
        if (savedPerf >= 0 && savedPerf < 64)
            activePatchName_ = getProgramName(savedPerf);
        patchDirty_.store(false, std::memory_order_relaxed);
    }

    lastSession_.onExternalStateRestored();
}

void OpenAMTX802Processor::lockAndRunBoard(std::function<void(TX802Board&)> fn) {
    std::lock_guard<std::mutex> lk(boardMutex_);
    fn(board_);
    publishSnapshotLocked(0.0f, 0.0f, 0.0f, false, 0.0f);
}

juce::AudioProcessorEditor* OpenAMTX802Processor::createEditor() {
    return new OpenAMTX802Editor(*this);
}

} // namespace tx802

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new tx802::OpenAMTX802Processor();
}
