#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Engine.h"
#include "Params.h"

class WaveCMIProcessor : public juce::AudioProcessor {
public:
    WaveCMIProcessor();
    ~WaveCMIProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override { resetReq = true; }
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

    // ---- called from the editor (message thread) ----
    void uiSetParam(const juce::String& id, double value);        // UI -> host-visible parameter
    void uiSetStructural(int reg, const juce::String& key, double v);
    void uiSetRegisterPcm(int reg, double rate, const juce::String& b64); // empty b64 = clear
    void uiNote(int n, double vel, bool on);
    void uiPanic();
    void uiSetSeq(const juce::var& ev, double len, double tempo);
    void uiTransport(bool play, double tempo);
    void uiSetPatch(const juce::var& patch, const juce::var& swp);
    void uiSetState(const juce::String& json) { const juce::ScopedLock sl(stateLock); uiState = json; }
    juce::String getUiState() { const juce::ScopedLock sl(stateLock); return uiState; }
    void recArm(double thr);
    void recStop();
    bool takeRecording(juce::String& b64, double& rate);      // returns true once when a recording finished
    float getRecLevel() const { return recLevel.load(); }

    // status for the UI
    struct Status { std::vector<std::array<double, 3>> voices; double lv[8]; double beat; bool hostPlaying; };
    Status getStatus();
    std::atomic<int> uiScaleIndex{0};
    std::atomic<bool> sliderDirty{false};

    static juce::String int16ToB64(const float* d, size_t n);
    static std::vector<float> b64ToFloat(const juce::String& b64);

private:
    wcmi::Engine engine;
    std::vector<std::atomic<float>*> regRaw[wcmi::NREG];
    std::vector<std::atomic<float>*> globRaw;

    // buffers (message thread owns 'current'; audio thread swaps 'pending' in under try-lock)
    juce::SpinLock swapLock;
    std::shared_ptr<wcmi::Buffer> current[wcmi::NREG], pending[wcmi::NREG], active[wcmi::NREG];
    bool hasPending[wcmi::NREG] = {};
    struct Trash { std::shared_ptr<wcmi::Buffer> b; juce::uint32 t; };
    std::vector<Trash> trash;
    wcmi::RegParams structural[wcmi::NREG];
    bool structPending[wcmi::NREG] = {};
    std::vector<wcmi::SeqEvent> seqPending, seqStore; bool seqHasPending = false; double seqLen = 4, seqTempo = 120;
    juce::String seqString;
    int patch[3] = {wcmi::SL_VIBRATO, wcmi::SL_FILTER, wcmi::SL_VOLUME}, swp[2] = {wcmi::SW_SUSTAIN, wcmi::SW_LOOP};
    std::atomic<int> patchA[3], swpA[2];
    std::atomic<bool> internalPlay{false};
    std::atomic<double> internalTempo{120};
    std::atomic<bool> panicReq{false}, resetReq{false};

    struct NoteMsg { int n; float v; bool on; };
    juce::AbstractFifo noteFifo{512};
    std::array<NoteMsg, 512> notes;

    // recording from the input bus
    std::vector<float> recBuf; std::atomic<int> recPos{0}; std::atomic<bool> recArmed{false}, recRunning{false}, recDone{false};
    std::atomic<float> recLevel{0}; float recThr = 0.04f; double recRate = 44100;

    juce::CriticalSection stateLock; juce::String uiState;
    juce::SpinLock statusLock; Status status;
    double sampleRateHz = 44100;

    void readParams();
    void applyPendingSwaps();
    void freeOldTrash();
    void rebuildFromStructural(int r);
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(WaveCMIProcessor)
};
