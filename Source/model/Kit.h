#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <memory>
#include <vector>
#include <cstdint>

namespace morpheme
{
    //==========================================================================
    enum class SliceClass : uint8_t { Voiced = 0, Fricative, Plosive, Breath, Silence };
    inline constexpr int kNumClasses = 5;
    inline constexpr const char* kClassNames[kNumClasses] = { "Vowel", "Fricative", "Plosive", "Breath", "Silence" };
    inline constexpr const char* kClassShort[kNumClasses] = { "V", "F", "P", "B", "S" };

    enum class SliceMode : uint8_t { Syllables = 0, Phonemes, Words, Transients, Grid, Manual };
    inline constexpr int kNumModes = 6;
    inline constexpr const char* kModeNames[kNumModes] = { "Syllables", "Phonemes", "Words", "Transients", "Grid", "Manual" };

    enum class LoopMode : uint8_t { Off = 0, Forward, PingPong };
    inline constexpr const char* kLoopNames[3] = { "Off", "Forward", "Ping-Pong" };

    /** Bits for per-slice parameter locks (randomizer leaves locked parameters alone). */
    enum LockBit : uint32_t
    {
        lockPitch   = 1u << 0,
        lockFormant = 1u << 1,
        lockGain    = 1u << 2,
        lockPan     = 1u << 3,
        lockReverse = 1u << 4,
        lockTrim    = 1u << 5,
        lockStretch = 1u << 6,
        lockOrder   = 1u << 7,
        lockAll     = 0xffu
    };

    //==========================================================================
    struct SliceParams
    {
        float pitchSemis = 0.0f;   // -24..24 (integer steps)
        float pitchCents = 0.0f;   // -100..100
        float formant    = 0.0f;   // semitones, -12..12 (formant-preserving mode only)
        float gainDb     = 0.0f;   // -24..12
        float pan        = 0.0f;   // -1..1
        float stretch    = 1.0f;   // length multiplier, 0.25..4 (formant-preserving mode only)
        float trimStart  = 0.0f;   // fraction of the slice removed from the start
        float trimEnd    = 0.0f;   // fraction of the slice removed from the end
        float attackMs   = 2.0f;
        float releaseMs  = 12.0f;
        bool  reverse    = false;
        bool  psola      = true;   // true = formant-preserving, false = classic resampling
        LoopMode loop    = LoopMode::Off;
        int   choke      = 1;      // 0 = none, 1..8

        bool operator== (const SliceParams&) const = default;
    };

    struct Slice
    {
        int64_t start = 0, end = 0;          // source frames, [start, end)
        SliceClass cls   = SliceClass::Voiced;
        SliceClass onset = SliceClass::Voiced; // consonant at the start (Voiced = none)
        SliceClass coda  = SliceClass::Voiced; // consonant at the end (Voiced = none)
        float pitchHz    = 0.0f;             // median pitch of voiced frames, 0 = none
        float levelDb    = -100.0f;          // mean level
        SliceParams p;
        uint32_t locks = 0;                  // LockBit mask

        int64_t length() const noexcept { return end - start; }
    };

    //==========================================================================
    /** Decoded source audio at its original sample rate. Immutable once published. */
    struct SampleData
    {
        juce::AudioBuffer<float> audio;
        double sampleRate = 44100.0;
        juce::String name, path;
        juce::MemoryBlock flac;   // lossless copy for embedding in the plugin state (may be empty)
        bool embed = true;
    };

    /** A copy of the source resampled to the playback rate. */
    struct PlaybackBuffer
    {
        juce::AudioBuffer<float> audio;
        double sampleRate = 0.0;
    };

    /** Per-frame features (hop = Analysis::hopSeconds). */
    struct FrameFeatures
    {
        float rmsDb = -100.0f, sonDb = -100.0f, highDb = -100.0f;
        float centroid = 0.0f, flatness = 0.0f, flux = 0.0f, hfc = 0.0f, zcr = 0.0f;
        float aperiodicity = 1.0f, pitchHz = 0.0f, change = 0.0f;
        bool  voiced = false, silent = true;
    };

    /** Results of the offline analysis of a sample (independent of slicing settings). */
    struct Analysis
    {
        double sourceRate = 44100.0;
        double hopSeconds = 0.005;
        std::vector<FrameFeatures> frames;
        float floorDb = -90.0f, peakDb = 0.0f, silenceDb = -60.0f;

        // pitch marks for formant-preserving playback (source frames)
        std::vector<double> marks;
        std::vector<float>  markPeriod;   // local period in source frames
        std::vector<uint8_t> markVoiced;

        int frameAt (int64_t sourceFrame) const noexcept
        {
            const int f = (int) std::llround ((double) sourceFrame / (sourceRate * hopSeconds));
            return juce::jlimit (0, juce::jmax (0, (int) frames.size() - 1), f);
        }
        int64_t frameToSource (int f) const noexcept { return (int64_t) std::llround (f * hopSeconds * sourceRate); }
    };

    //==========================================================================
    struct Step
    {
        int   pad = -1;          // -1 = rest
        float velocity = 0.8f;   // 0..1
        float gate = 0.9f;       // fraction of a step, 0.1..4
        int   pitch = 0;         // semitone offset

        bool operator== (const Step&) const = default;
    };

    struct Pattern
    {
        static constexpr int kMaxSteps = 64;
        int numSteps = 16;
        int rate = 2;            // index into kRateNames
        float swing = 0.0f;      // 0..1
        std::array<Step, kMaxSteps> steps {};
    };
    inline constexpr int kNumRates = 5;
    inline constexpr const char* kRateNames[kNumRates] = { "1/4", "1/8", "1/16", "1/32", "1/16T" };
    inline double rateInBeats (int r) noexcept
    {
        switch (r) { case 0: return 1.0; case 1: return 0.5; case 3: return 0.125; case 4: return 1.0 / 6.0; default: return 0.25; }
    }

    //==========================================================================
    struct SliceSettings
    {
        SliceMode mode = SliceMode::Syllables;
        float sensitivity = 0.5f;     // 0..1
        float minLengthMs = 60.0f;
        int gridDivision = 2;         // index into kGridNames
        bool operator== (const SliceSettings&) const = default;
    };
    inline constexpr int kNumGrid = 5;
    inline constexpr const char* kGridNames[kNumGrid] = { "1 Bar", "1/2", "1/4", "1/8", "1/16" };
    inline double gridInBeats (int g) noexcept { return 4.0 / (double) (1 << juce::jlimit (0, 4, g)); }

    inline constexpr int kMaxPads = 128;

    /** Everything the audio thread needs, as an immutable snapshot. */
    struct Kit
    {
        std::shared_ptr<const SampleData> sample;
        std::shared_ptr<const Analysis> analysis;      // may be null while analysing
        std::shared_ptr<const PlaybackBuffer> playback; // may be null or at another rate

        SliceSettings settings;
        uint32_t classMask = 0x0f;      // classes mapped to pads (bit per SliceClass); silence hidden
        std::vector<Slice> slices;
        std::vector<int> keyMap;        // pad -> slice index (-1 = empty)
        Pattern pattern;
        double tempoHint = 120.0;

        bool hasSample() const noexcept { return sample != nullptr && sample->audio.getNumSamples() > 0; }
        int numPads() const noexcept { return (int) keyMap.size(); }
        int sliceForPad (int pad) const noexcept
        {
            return juce::isPositiveAndBelow (pad, (int) keyMap.size()) ? keyMap[(size_t) pad] : -1;
        }
        bool classVisible (SliceClass c) const noexcept { return (classMask >> (int) c) & 1u; }

        /** Rebuilds the default pad mapping: visible slices in time order. */
        void rebuildKeyMap()
        {
            keyMap.clear();
            for (int i = 0; i < (int) slices.size() && (int) keyMap.size() < kMaxPads; ++i)
                if (classVisible (slices[(size_t) i].cls))
                    keyMap.push_back (i);
        }

        int padForSlice (int slice) const noexcept
        {
            for (int i = 0; i < (int) keyMap.size(); ++i)
                if (keyMap[(size_t) i] == slice) return i;
            return -1;
        }
    };

    using KitPtr = std::shared_ptr<const Kit>;
}
