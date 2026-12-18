#pragma once

#include <functional>
#include <vector>
#include "Randomizer.h"

namespace morpheme
{
    /**
        A sound preset: the global parameters plus randomizer and generator settings.
        It never touches the sample, the slices or per-slice edits, so a preset can be
        tried on any loaded voice. Parameters a preset does not name go back to default.
    */
    struct FactoryPreset
    {
        const char* name;
        std::vector<std::pair<const char*, float>> params;   // plain (unnormalised) values
        std::function<void (RandomSettings&, GeneratorSettings&)> setup;
    };

    inline void enableOnly (RandomSettings& rs, std::initializer_list<std::pair<RandomCategory, float>> cats)
    {
        rs.enabled.fill (false);
        for (auto [c, a] : cats) { rs.enabled[(size_t) c] = true; rs.amount[(size_t) c] = a; }
    }

    inline const std::vector<FactoryPreset>& factoryPresets()
    {
        using C = RandomCategory;
        static const std::vector<FactoryPreset> list
        {
            { "Init", {}, [] (RandomSettings&, GeneratorSettings&) {} },

            { "Syllable Chop",
              { { "release", 40.0f }, { "velSens", 0.8f } },
              [] (RandomSettings& rs, GeneratorSettings& gs)
              {
                  enableOnly (rs, { { C::Order, 0.75f }, { C::Reverse, 0.15f }, { C::Gain, 0.2f } });
                  gs.density = 0.65f; gs.repetition = 0.55f; gs.variation = 0.35f;
              } },

            { "Gated Stutter",
              { { "playMode", 1.0f }, { "attack", 0.5f }, { "decay", 180.0f }, { "sustain", 0.6f }, { "release", 18.0f } },
              [] (RandomSettings& rs, GeneratorSettings& gs)
              {
                  enableOnly (rs, { { C::Order, 0.8f }, { C::Reverse, 0.35f }, { C::Trim, 0.5f }, { C::Gaps, 0.45f } });
                  rs.intensity = 0.85f;
                  gs.density = 0.85f; gs.repetition = 0.75f; gs.variation = 0.3f; gs.rate = 3; gs.length = 32;
              } },

            { "Formant Choir",
              { { "attack", 180.0f }, { "release", 900.0f }, { "polyphony", 32.0f }, { "formant", -1.5f },
                { "filterType", 1.0f }, { "cutoff", 6500.0f }, { "resonance", 0.1f }, { "velSens", 0.4f } },
              [] (RandomSettings& rs, GeneratorSettings& gs)
              {
                  enableOnly (rs, { { C::Pitch, 0.6f }, { C::Stretch, 0.5f }, { C::Pan, 0.7f }, { C::Formant, 0.25f } });
                  rs.scaleLock = true; rs.key = 9; rs.scale = 2;   // A minor
                  gs.density = 0.35f; gs.rate = 1; gs.variation = 0.2f;
              } },

            { "Chipmunk Chatter",
              { { "pitch", 7.0f }, { "formant", 4.0f }, { "release", 30.0f } },
              [] (RandomSettings& rs, GeneratorSettings& gs)
              {
                  enableOnly (rs, { { C::Order, 0.9f }, { C::Pitch, 0.3f }, { C::Pan, 0.4f } });
                  gs.density = 0.9f; gs.repetition = 0.4f; gs.variation = 0.6f;
              } },

            { "Deep Narrator",
              { { "pitch", -7.0f }, { "formant", -3.0f }, { "filterType", 1.0f }, { "cutoff", 4200.0f }, { "release", 120.0f } },
              [] (RandomSettings& rs, GeneratorSettings& gs)
              {
                  enableOnly (rs, { { C::Order, 0.5f }, { C::Stretch, 0.35f } });
                  rs.wordLike = true;
                  gs.density = 0.5f; gs.rate = 1;
              } },

            { "Robot Monotone",
              { { "keyMode", 1.0f }, { "polyphony", 1.0f }, { "glide", 60.0f }, { "filterType", 3.0f },
                { "cutoff", 1800.0f }, { "resonance", 0.35f }, { "release", 80.0f } },
              [] (RandomSettings& rs, GeneratorSettings& gs)
              {
                  enableOnly (rs, { { C::Order, 0.6f }, { C::Formant, 0.5f } });
                  gs.density = 0.7f; gs.repetition = 0.8f;
              } },

            { "Lo-Fi Phone",
              { { "filterType", 3.0f }, { "cutoff", 1500.0f }, { "resonance", 0.45f }, { "output", 3.0f }, { "release", 50.0f } },
              [] (RandomSettings& rs, GeneratorSettings& gs)
              {
                  enableOnly (rs, { { C::Order, 0.7f }, { C::Gaps, 0.35f }, { C::Trim, 0.3f } });
                  gs.swing = 0.3f;
              } },

            { "Whisper Glitch",
              { { "filterType", 2.0f }, { "cutoff", 700.0f }, { "resonance", 0.2f }, { "release", 25.0f } },
              [] (RandomSettings& rs, GeneratorSettings& gs)
              {
                  enableOnly (rs, { { C::Order, 0.8f }, { C::Reverse, 0.6f }, { C::Stretch, 0.6f }, { C::Trim, 0.6f } });
                  rs.preferVowels = false; rs.noDoubleBreath = false;
                  rs.classWeight = { 0.4f, 1.0f, 0.8f, 0.8f };
                  gs.density = 0.75f; gs.rate = 3; gs.length = 32;
              } },

            { "Scatter Melody",
              { { "release", 160.0f }, { "glide", 25.0f } },
              [] (RandomSettings& rs, GeneratorSettings& gs)
              {
                  enableOnly (rs, { { C::Order, 0.6f }, { C::Pitch, 0.85f }, { C::Pan, 0.3f } });
                  rs.scaleLock = true; rs.key = 0; rs.scale = 12;   // C minor pentatonic
                  rs.preferVowels = true; rs.classWeight = { 1.0f, 0.3f, 0.3f, 0.0f };
                  gs.density = 0.6f; gs.swing = 0.25f; gs.variation = 0.5f;
              } },
        };
        return list;
    }
}
