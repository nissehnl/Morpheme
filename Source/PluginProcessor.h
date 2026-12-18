#pragma once

#include <map>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "model/Kit.h"
#include "model/Randomizer.h"
#include "dsp/Analyzer.h"
#include "dsp/Sampler.h"

#ifndef MORPHEME_GENERATOR
 #define MORPHEME_GENERATOR 0
#endif

/** True in the generator build (no MIDI; the internal sequencer is the sound source). */
inline constexpr bool kIsGenerator = MORPHEME_GENERATOR != 0;

namespace ParamID
{
    inline constexpr auto pitch      = "pitch";
    inline constexpr auto formant    = "formant";
    inline constexpr auto glide      = "glide";
    inline constexpr auto velSens    = "velSens";
    inline constexpr auto attack     = "attack";
    inline constexpr auto decay      = "decay";
    inline constexpr auto sustain    = "sustain";
    inline constexpr auto release    = "release";
    inline constexpr auto filterType = "filterType";
    inline constexpr auto cutoff     = "cutoff";
    inline constexpr auto resonance  = "resonance";
    inline constexpr auto output     = "output";
    inline constexpr auto polyphony  = "polyphony";
    inline constexpr auto playMode   = "playMode";
    inline constexpr auto keyMode    = "keyMode";
    inline constexpr auto rootNote   = "rootNote";
    inline constexpr auto bendRange  = "bendRange";
    inline constexpr auto seqOn      = "seqOn";
    inline constexpr auto seqTempo   = "seqTempo";
}

class MorphemeProcessor final : public juce::AudioProcessor,
                                public juce::ChangeBroadcaster,
                                private juce::Timer
{
public:
    MorphemeProcessor();
    ~MorphemeProcessor() override;

    //==============================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Morpheme"; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.5; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

    //==============================================================================
    // Kit access (message thread)
    morpheme::KitPtr getKit() const { return liveKit.load(); }

    /** Copies the current kit, applies fn and publishes the result. */
    void updateKit (const std::function<void (morpheme::Kit&)>& fn, const juce::String& label, bool addToHistory = true);
    /** Pushes the live kit as a history step (after a continuous edit such as a drag). */
    void commitHistory (const juce::String& label);

    bool canUndo() const;
    bool canRedo() const;
    void undo();
    void redo();
    void jumpToHistory (int index);
    juce::StringArray getHistoryLabels() const;
    int getHistoryIndex() const;

    // loading / analysis
    bool loadFile (const juce::File& file);        // async
    bool loadFileSync (const juce::File& file);    // blocking (tools, tests)
    static bool isSupportedFile (const juce::String& path);
    static juce::String getSupportedWildcard();
    bool isBusy() const noexcept { return busy.load(); }
    float getProgress() const noexcept { return progress.value.load(); }
    juce::String getStatus() const;
    void waitUntilIdle (int timeoutMs = 60000);

    // slicing
    void setSliceSettings (const morpheme::SliceSettings& s, bool addToHistory = true);
    void setClassMask (uint32_t mask);
    void moveBoundary (int sliceIndex, int64_t newStart, bool snap, bool addToHistory);
    void addBoundary (int64_t position);
    void removeBoundary (int sliceIndex);   // merges slice with the previous one
    void mergeSlices (int first, int last);
    void resetSliceParams (int sliceIndex); // -1 = all

    // selection (shared with the audio thread for chromatic mode)
    int getSelectedSlice() const noexcept { return selectedSlice.load(); }
    void setSelectedSlice (int s);

    // randomizer + generator
    morpheme::RandomSettings randomSettings;
    morpheme::GeneratorSettings generatorSettings;
    void roll (uint32_t categoryMask, int onlySlice = -1);
    void generatePattern();

    // preview
    void previewSlice (int slice, bool on, float velocity = 0.85f);
    void previewNote (int note, bool on, float velocity = 0.85f);

    // transport / meters for the GUI
    const std::array<morpheme::SamplerEngine::VoiceInfo, morpheme::SamplerEngine::kMaxVoices>& getVoiceInfo() const { return engine.getVoiceInfo(); }
    int getSequencerStep() const noexcept { return seqStepShown.load(); }
    double getHostBpm() const noexcept { return hostBpm.load(); }
    std::atomic<float> outputPeak { 0.0f };

    // export
    juce::File exportSliceWav (int slice);
    juce::File exportPatternWav();
    juce::File exportPatternMidi();
    bool renderSlice (int slice, juce::AudioBuffer<float>& out, double& rate);
    bool renderPattern (juce::AudioBuffer<float>& out, double& rate, double bpm);

    // embedding
    void setEmbedAudio (bool embed);
    bool getEmbedAudio() const;

    morpheme::GlobalParams readGlobalParams() const;

    // presets (global parameters + randomizer/generator settings) and kits (everything incl. sample)
    juce::String getPresetName() const { return presetName; }
    void loadFactoryPreset (int index);
    bool saveUserPreset (const juce::File& file);
    bool loadUserPreset (const juce::File& file);
    bool saveKit (const juce::File& file);
    bool loadKit (const juce::File& file);
    static juce::File getUserFolder (const juce::String& sub);   // Documents/Morpheme/<sub>

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    juce::ValueTree randomToTree() const;
    void treeToRandom (const juce::ValueTree& r);
    void applyParams (const std::map<juce::String, float>& values);
    juce::String presetName { "Init" };
    void publish (morpheme::KitPtr kit, const juce::String& label, bool addToHistory);
    void timerCallback() override;

    struct LoadResult;
    std::shared_ptr<LoadResult> runLoad (const juce::File& file, morpheme::AnalysisProgress& prog, juce::String& error);
    void applyLoadResult (std::shared_ptr<LoadResult>, const juce::File&);
    void startBackgroundAnalysis (std::shared_ptr<const morpheme::SampleData> sample);
    void startPlaybackResample (std::shared_ptr<const morpheme::SampleData> sample, double rate);
    void setStatus (const juce::String&);

    juce::ValueTree kitToTree (const morpheme::Kit& kit) const;
    void treeToKit (const juce::ValueTree& tree);

    void handleSequencer (juce::MidiBuffer& midi, int numSamples);
    void runEngine (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi, const morpheme::GlobalParams& gp);

    //==============================================================================
    std::atomic<std::shared_ptr<const morpheme::Kit>> liveKit;
    mutable juce::CriticalSection kitLock;
    struct HistoryEntry { morpheme::KitPtr kit; juce::String label; };
    std::vector<HistoryEntry> history;
    int historyIndex = -1;
    std::vector<morpheme::KitPtr> graveyard;

    std::atomic<int> selectedSlice { 0 };

    // background work
    juce::ThreadPool pool { 1 };
    morpheme::AnalysisProgress progress;
    std::atomic<bool> busy { false };
    std::atomic<int> generation { 0 };
    mutable juce::CriticalSection statusLock;
    juce::String status;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
    juce::AudioFormatManager formats;
    bool embedAudio = true;

    // audio
    morpheme::SamplerEngine engine;
    double currentRate = 0.0;
    std::atomic<double> hostBpm { 120.0 };

    struct PreviewEvent { int slice; int note; bool on; float velocity; };
    juce::AbstractFifo previewFifo { 128 };
    std::array<PreviewEvent, 128> previewEvents;

    // sequencer state (audio thread)
    double seqPpq = 0.0;            // internal clock (standalone)
    bool seqWasPlaying = false;
    int64_t seqLastStepIndex = std::numeric_limits<int64_t>::min();
    struct PendingOff { int note; int samplesLeft; };
    std::array<PendingOff, 128> pendingOffs {};
    int numPendingOffs = 0;
    std::atomic<int> seqStepShown { -1 };
    std::array<float, 128> pendingStepPitch {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MorphemeProcessor)
};
