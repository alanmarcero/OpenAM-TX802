#pragma once

#include "../hw/TX802Board.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include <string>

namespace tx802 {

class OpenAMTX802Processor : public juce::AudioProcessor {
public:
    OpenAMTX802Processor();
    ~OpenAMTX802Processor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "OpenAM TX802"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }

    int getNumPrograms() override { return 64; }
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& apvts() { return apvts_; }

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
    void sendVirtualMidiNote(int midiNote, bool isOn, int velocity = 108);
    void sendVirtualPitchBend(int value14Bit);
    void sendVirtualModWheel(int value7Bit);
    void midiPanic();
    void selectPerformance(int perfIndex0to63);
    void factoryResetSram();
    juce::StringArray getAllPerformanceNames();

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
        TX802Board::VoiceInspector voiceInspector{};
        int totalActiveVoices = 0;
        float peakL = 0.0f;
        float peakR = 0.0f;
        uint8_t currentPerf = 0;
        uint8_t currentMode = 0;
        uint8_t selectedTg = 0;
        uint8_t mixLatch1 = 0xFF;
        uint8_t mixLatch2 = 0xFF;
        std::string perfName;
        std::string romVersion;
        std::string romFileName;
        bool romLoaded = false;
        bool customDataRomLoaded = false;
        bool midiActivity = false;
        uint64_t subCpuCommands = 0;
        std::array<bool, 128> activeNotes{};
    };

    UiSnapshot getUiSnapshot();

    // Access board for offscreen test/screenshot tools
    void lockAndRunBoard(std::function<void(TX802Board&)> fn);

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    bool tryLoadRomBytes(const std::vector<uint8_t>& bytes, const juce::String& sourceName, juce::String& msg);
    bool tryLoadZipArchive(const juce::File& zipFile, juce::String& msg);
    void captureSnapshotLocked();

    juce::AudioProcessorValueTreeState apvts_;
    juce::CriticalSection boardLock_;
    TX802Board board_;

    std::array<bool, 32> latchedKeys_{};
    juce::String loadedRomPath_;
    juce::String loadedRomName_;
    double currentSampleRate_ = 48000.0;
    int midiActivityHoldSamples_ = 0;

    // Test chord scheduler (runs in audio thread)
    int testChordRemainingSamples_ = 0;
    bool testChordActive_ = false;
    static constexpr std::array<uint8_t, 4> kTestChordNotes = {60, 64, 67, 71};
    std::array<bool, 128> activeMidiNotes_{};

    // Pending MIDI TX bytes from TX802 SCI UART -> host MIDI out
    std::vector<uint8_t> pendingMidiOut_;

    // Snapshot cache
    juce::SpinLock snapLock_;
    UiSnapshot cachedSnap_{};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OpenAMTX802Processor)
};

} // namespace tx802
