#pragma once
#include "PluginProcessor.h"
class MorphemeEditor final : public juce::AudioProcessorEditor
{
public:
    explicit MorphemeEditor (MorphemeProcessor& p) : AudioProcessorEditor (p) { setSize (400, 300); }
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colours::black); }
};
