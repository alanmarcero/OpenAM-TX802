#pragma once

#include "../hw/TX802Board.h"
#include "../suite/AbSlots.h"
#include "../suite/ExtendedSettings.h"
#include "../suite/ExtendedSettingsDialog.h"
#include "../suite/LastSessionState.h"
#include "../suite/LockFreeQueue.h"
#include "../suite/MidiCcMapping.h"
#include "../suite/MidiOutFramer.h"
#include "../suite/ParameterUndo.h"
#include "../suite/PatchBankManager.h"
#include "../suite/PostFxRack.h"
#include "../suite/SafetyLimiter.h"
#include "../suite/StandaloneAudioBridge.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace tx802 {

class OpenAMTX802Processor : public juce::AudioProcessor {
public:
    OpenAMTX802Processor();
    ~OpenAMTX802Processor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void reset() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "OpenAM-TX802"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    // EG rate 0 reaches its 96 dB floor in 503 s. The Post-FX output is then below -60 dBFS.
    double getTailLengthSeconds() const override { return 503.0; }

    int getNumPrograms() override { return 64; }
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& apvts() { return apvts_; }
    MidiCcMapping& midiCc() { return midiCc_; }
    const MidiCcMapping& midiCc() const { return midiCc_; }
    suite::PatchBankManager& patchManager() { return patchManager_; }
    suite::StateUndoManager& undoManager() { return undoMgr_; }
    suite::AbCompareSlots& abCompare() { return abSlots_; }
    const suite::MtsEspClient& mtsClient() const { return mtsClient_; }
    const suite::ExtendedSettings& extendedSettings() const { return extSettings_; }
    void applyExtendedSettings(const suite::ExtendedSettings& s);
    void saveDefaultSettings();

    // Hardware actions invoked from UI
    bool autoDiscoverAndLoadRom();
    bool loadFileFromDisk(const juce::File& file, juce::String& resultMessage);
    void setPanelKey(PanelKey key, bool down);
    void pressPanelKey(PanelKey key, int holdMs = 55);
    void toggleLatchKey(PanelKey key);
    bool isKeyLatched(PanelKey key) const;
    bool hasAnyLatchedKey() const;
    void clearLatchedKeys();
    void reboot(bool holdDiag89);
    void triggerTestChord();
    void stopTestChord();
    void sendVirtualMidiNote(int midiNote, bool isOn, int velocity = 108);
    void sendVirtualPitchBend(int value14Bit);
    void sendVirtualModWheel(int value7Bit);
    void midiPanic();
    void selectPerformance(int perfIndex0to63);
    void factoryResetSram();
    juce::StringArray getAllPerformanceNames();

    // Interactive 6-Op FM voice editor & TG / Operator utilities
    void setTgVoiceParam(int tg0to7, int opIdx0to5, TX802Board::VoiceField field, uint8_t value);
    void copyOperator(int tg0to7, int srcOp0to5, int dstOp0to5);
    void swapOperators(int tg0to7, int opA0to5, int opB0to5);
    void copyTgVoice(int srcTg0to7, int dstTg0to7);
    void swapTgVoices(int tgA0to7, int tgB0to7);

    // Patch/Bank, Undo/Redo, A/B, SysEx/ZIP/NVRAM & WAV preview workflows
    void rebuildPatchBanks();
    bool loadPatchRecord(const suite::PatchRecord& rec);
    bool saveCurrentUserPatch(const juce::String& name, const juce::String& category);
    bool createUserPatchBank(const juce::String& name);
    bool renameUserPatchBank(const juce::String& bankId, const juce::String& newName);
    bool duplicateUserPatchBank(const juce::String& bankId);
    bool deleteUserPatchBank(const juce::String& bankId);
    void initCurrentPatch();
    void revertCurrentPatch();
    void mutateCurrentPatch(float amount01);
    void copyPatchToClipboard();
    void pastePatchFromClipboard();
    void selectAbSlot(int slot);
    void copyActiveAbToOther();
    void pushUndoSnapshot();
    bool performUndo();
    bool performRedo();
    bool exportCurrentVoiceSysex(const juce::File& dest);
    bool exportPatchPackZip(const juce::File& dest);
    bool backupNvramToFile(const juce::File& dest);
    bool restoreNvramFromFile(const juce::File& src);
    bool loadVirtualCartridgeFile(const juce::File& file, juce::String& msg);
    suite::HardwareRomInfo buildHardwareRomInfo();
    juce::File renderPreviewWav();

    // Patch dirty tracking & deterministic showcase mode (for headless screenshots without ROM)
    bool isPatchDirty() const { return patchDirty_.load(std::memory_order_relaxed); }
    juce::String currentPatchDisplayName() const;
    void enablePreviewShowcase(bool enable);

    // Thread-safe UI snapshot
    struct TgInfo {
        std::string voiceName;
        uint8_t voiceNum = 0;
        uint8_t rxCh = 16;      // 0..15=Ch1..16, 16=OMNI, 17=OFF
        uint8_t outAssign = 3;  // 0=OFF, 1=I(L), 2=II(R), 3=I+II
        uint8_t volume = 95;
        uint8_t groupMaster = 0;
        float peak = 0.0f;
        bool led = false;
        int activeVoices = 0;
    };

    struct UiSnapshot {
        HD44780::Snapshot lcd{};
        std::array<TgInfo, 8> tgs{};
        std::array<TX802Board::VoiceInspector, 8> tgVoices{};
        TX802Board::VoiceInspector voiceInspector{};
        int totalActiveVoices = 0;
        float peakL = 0.0f;
        float peakR = 0.0f;
        float grDb = 0.0f;
        bool clipped = false;
        float cpuPct = 0.0f;
        uint8_t currentPerf = 0;
        uint8_t currentMode = 0;
        uint8_t selectedTg = 0;
        uint8_t mixLatch1 = 0xFF;
        uint8_t mixLatch2 = 0xFF;
        std::string perfName;
        std::string romVersion;
        std::string romFileName;
        bool romLoaded = false;
        bool cartridgeLoaded = false;
        bool previewShowcase = false;
        bool customDataRomLoaded = false;
        bool midiActivity = false;
        uint64_t subCpuCommands = 0;
        std::array<bool, 128> activeNotes{};
    };

    UiSnapshot getUiSnapshot() const;

    // Access board for offscreen test/screenshot tools
    void lockAndRunBoard(std::function<void(TX802Board&)> fn);

    static constexpr int kNumBoards = DualBoardRouter::kNumBoards;
    static constexpr int kMaxVoices = kNumBoards * YM2604_OPS2::NUM_VOICES;

    // Helpers for regression tests verifying MidiOutFramer, dual-board routing and LastSessionState
    void injectRawMidiOutByteForTest(uint8_t b) { midiOutRing_.push(b); }
    suite::LastSessionState& lastSessionForTesting() { return lastSession_; }
    const DualBoardRouter& boardRouterForTesting() const { return boardRouter_; }
    uint64_t board1StepCountForTesting() const { return board1StepCount_; }
    TX802Board& boardForTesting(int idx) { return (idx == 1) ? secondary_->board : board_; }

private:
    struct UiCmd {
        enum class Type : uint8_t {
            None = 0,
            PanelKeyState,
            PanelKeyPress,
            ToggleLatch,
            ClearLatches,
            NoteOn,
            NoteOff,
            PitchBend,
            ModWheel,
            Panic,
            TestChord,
            StopTestChord,
            SetVoiceParam,
            CopyOp,
            SwapOp,
            CopyTg,
            SwapTg
        } type = Type::None;
        int a = 0;
        int b = 0;
        int c = 0;
        int d = 0;
    };

    // Zero-allocation POD snapshot transferred lock-free from Audio -> UI via TripleBuffer
    struct TgInfoPod {
        char voiceName[12]{};
        uint8_t voiceNum = 0;
        uint8_t rxCh = 16;
        uint8_t outAssign = 3;
        uint8_t volume = 95;
        uint8_t groupMaster = 0;
        float peak = 0.0f;
        bool led = false;
        int activeVoices = 0;
    };

    struct TgVoicePod {
        char voiceName[12]{};
        uint8_t algorithm = 0;
        uint8_t feedback = 0;
        uint8_t opEnableMask = 0x3F;
        uint8_t lfoWave = 0;
        uint8_t lfoSpeed = 35;
        bool monoMode = false;
        std::array<TX802Board::VoiceInspector::OpInfo, 6> ops{};
    };

    struct UiSnapshotPod {
        HD44780::Snapshot lcd{};
        std::array<TgInfoPod, 8> tgs{};
        std::array<TgVoicePod, 8> tgVoices{};
        char inspectorVoiceName[12]{};
        uint8_t inspectorAlgorithm = 0;
        uint8_t inspectorFeedback = 0;
        uint8_t inspectorOpMask = 0x3F;
        uint8_t inspectorLfoWave = 0;
        uint8_t inspectorLfoSpeed = 35;
        bool inspectorMonoMode = false;
        std::array<TX802Board::VoiceInspector::OpInfo, 6> inspectorOps{};
        int totalActiveVoices = 0;
        float peakL = 0.0f;
        float peakR = 0.0f;
        float grDb = 0.0f;
        bool clipped = false;
        float cpuPct = 0.0f;
        uint8_t currentPerf = 0;
        uint8_t currentMode = 0;
        uint8_t selectedTg = 0;
        uint8_t mixLatch1 = 0xFF;
        uint8_t mixLatch2 = 0xFF;
        char perfName[24]{};
        char romVersion[32]{};
        char romFileName[64]{};
        bool romLoaded = false;
        bool cartridgeLoaded = false;
        bool previewShowcase = false;
        bool customDataRomLoaded = false;
        bool midiActivity = false;
        uint64_t subCpuCommands = 0;
        std::array<bool, 128> activeNotes{};
    };

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void seedDefaultAlanMBankLocked(bool singleVoicePerf);
    bool tryLoadRomBytes(const std::vector<uint8_t>& bytes, const juce::String& sourceName, juce::String& msg);
    bool tryLoadZipArchive(const juce::File& zipFile, juce::String& msg);
    void enqueueUiCmd(const UiCmd& cmd);
    void drainUiCommandsLocked();
    void sendNoteOnLocked(uint8_t ch, uint8_t note, uint8_t velocity);
    void sendNoteOffLocked(uint8_t ch, uint8_t note, uint8_t releaseVel = 0);
    void sendMirrorMidiLocked(const uint8_t* data, size_t len);
    void resetDualRoutingLocked();
    void publishSnapshotLocked(float peakL, float peakR, float grDb, bool clipped, float cpuPct);
    void buildShowcaseSnapshot(UiSnapshotPod& pod) const;
    juce::MemoryBlock capturePatchStateBlock();
    void applyPatchStateBlock(const juce::MemoryBlock& mb, bool preserveLocked = false);
    void updateLatencyOnMessageThread();
    void clearAuxDelay() noexcept;
    juce::File userBanksDir() const;
    juce::File defaultSettingsFile() const;

    juce::AudioProcessorValueTreeState apvts_;
    MidiCcMapping midiCc_;
    suite::PatchBankManager patchManager_;
    suite::StateUndoManager undoMgr_;
    suite::AbCompareSlots abSlots_;
    suite::ExtendedSettings extSettings_;
    suite::MtsEspClient mtsClient_;
    suite::PostFxRack postFx_;
    suite::SafetyLimiter limiter_;

    const MidiCcMapping::Entry* ccMasterGain_ = nullptr;
    const MidiCcMapping::Entry* ccStereoWidth_ = nullptr;
    const MidiCcMapping::Entry* ccAuthenticDac_ = nullptr;
    std::array<const MidiCcMapping::Entry*, 8> ccTgVol_{};

    // Heap-owned secondary board + scratch keeps OpenAMTX802Processor compact for 1 MB Windows stacks.
    struct SecondaryBoard {
        TX802Board board;
        static constexpr int kChunk = 256;
        std::array<float, kChunk> scratchL{};
        std::array<float, kChunk> scratchR{};
        std::array<std::array<float, kChunk>, 8> tgScratch{};
    };

    mutable std::mutex boardMutex_;
    TX802Board board_;
    std::unique_ptr<SecondaryBoard> secondary_ = std::make_unique<SecondaryBoard>();
    DualBoardRouter boardRouter_;
    static constexpr double kBoard1SyncWakeSec = 0.10;
    int board1WakeSamples_ = 0;
    uint64_t board1StepCount_ = 0;
    bool diagMode_ = false;
    suite::SpscRing<UiCmd, 256> uiCmdFifo_;
    suite::SpscRing<uint8_t, 4096> midiOutRing_;
    suite::MidiOutFramer<4096> midiOutFramer_;
    using PerfNameTable = std::array<std::array<char, 21>, 64>;
    mutable suite::TripleBuffer<UiSnapshotPod> snapPodBuf_;
    mutable suite::TripleBuffer<PerfNameTable> perfNamesBuf_;
    suite::TripleBuffer<suite::RtSettings> rtSettingsBuf_;

    std::array<std::atomic<bool>, 32> latchedKeys_{};
    std::array<int, 32> keyHoldSamples_{};
    std::array<bool, 32> keyPendingUp_{};
    juce::String loadedRomPath_;
    juce::String loadedRomName_;
    std::array<char, 64> loadedRomNameBuf_{};
    juce::String romSha256Hex_;
    juce::String romCrc32Hex_;
    juce::String activePatchName_{"01 TX802 STEREO E.PIANO"};
    juce::String activePatchUri_;
    juce::MemoryBlock lastLoadedPatchBlock_;
    juce::MemoryBlock clipboardPatchBlock_;
    std::atomic<bool> patchDirty_{false};
    std::atomic<bool> previewShowcase_{false};
    std::atomic<bool> isPrepared_{false};

    double currentSampleRate_ = 48000.0;
    int midiActivityHoldSamples_ = 0;
    int testChordRemainingSamples_ = 0;
    bool testChordActive_ = false;
    static constexpr std::array<uint8_t, 4> kTestChordNotes = {60, 64, 67, 71};
    std::array<bool, 128> activeMidiNotes_{};
    std::array<uint64_t, 16> activeNotesChLo_{};
    std::array<uint64_t, 16> activeNotesChHi_{};
    static constexpr int kAuxDelayCh = 8;
    static constexpr int kAuxDelaySize = suite::SafetyLimiter::kLookaheadSamples;
    std::array<std::array<float, kAuxDelaySize>, kAuxDelayCh> auxDelayRing_{};
    int auxDelayPos_ = 0;
    bool auxDelayActive_ = false;
    std::vector<float> monoScratchR_;
    juce::MidiBuffer deferredMidi_;
    bool bypassReleased_ = false;

    // DAW playhead MIDI clock bridge (24 PPQN)
    bool lastHostPlaying_ = false;
    double clockPhasePulses_ = 0.0;
    float cpuLoadPct_ = 0.0f;

    // MUST be declared last so ~LastSessionState() flushes before boardMutex_/board_/apvts_ are destroyed.
    suite::LastSessionState lastSession_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OpenAMTX802Processor)
};

} // namespace tx802
