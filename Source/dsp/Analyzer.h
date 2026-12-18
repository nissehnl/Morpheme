#pragma once

#include "../model/Kit.h"
#include <atomic>

namespace morpheme
{
    struct AnalysisProgress
    {
        std::atomic<float> value { 0.0f };
        std::atomic<bool> cancel { false };
    };

    /** Mono mix of all channels. */
    std::vector<float> mixToMono (const juce::AudioBuffer<float>& audio);

    /** Offline feature extraction + pitch marks. Returns null if cancelled. */
    std::shared_ptr<Analysis> analyseAudio (const juce::AudioBuffer<float>& audio, double sampleRate,
                                            AnalysisProgress* progress = nullptr);

    /** Cuts the sample into slices according to the settings (fast, message-thread safe). */
    std::vector<Slice> segment (const Analysis& analysis, const SampleData& sample,
                                const SliceSettings& settings, double tempoBpm);

    /** (Re)computes class, onset/coda, pitch and level of a slice from the analysis frames. */
    void classifySlice (Slice& slice, const Analysis& analysis);

    /** Moves a cut to the nearest zero crossing (within ~1.5 ms). */
    int64_t snapToZeroCrossing (const SampleData& sample, int64_t pos);

    /** Boundary times (source frames) of the slices, excluding 0 and the sample length. */
    std::vector<int64_t> innerBoundaries (const std::vector<Slice>& slices);
}
