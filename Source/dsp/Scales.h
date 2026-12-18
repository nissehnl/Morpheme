#pragma once

#include <array>
#include <cmath>
#include <cstdint>

namespace morpheme
{
    // Pitch-class bitmask: bit 0 = C, bit 11 = B
    using NoteMask = uint16_t;

    inline constexpr const char* kNoteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

    struct ScaleDef
    {
        const char* name;
        std::array<int, 12> degrees; // 1 = in scale, relative to root
    };

    inline constexpr std::array<ScaleDef, 16> kScales { {
        { "Chromatic",          { 1,1,1,1,1,1,1,1,1,1,1,1 } },
        { "Major",              { 1,0,1,0,1,1,0,1,0,1,0,1 } },
        { "Minor",              { 1,0,1,1,0,1,0,1,1,0,1,0 } },
        { "Harmonic Minor",     { 1,0,1,1,0,1,0,1,1,0,0,1 } },
        { "Melodic Minor",      { 1,0,1,1,0,1,0,1,0,1,0,1 } },
        { "Dorian",             { 1,0,1,1,0,1,0,1,0,1,1,0 } },
        { "Phrygian",           { 1,1,0,1,0,1,0,1,1,0,1,0 } },
        { "Phrygian Dominant",  { 1,1,0,0,1,1,0,1,1,0,1,0 } },
        { "Lydian",             { 1,0,1,0,1,0,1,1,0,1,0,1 } },
        { "Mixolydian",         { 1,0,1,0,1,1,0,1,0,1,1,0 } },
        { "Locrian",            { 1,1,0,1,0,1,1,0,1,0,1,0 } },
        { "Major Pentatonic",   { 1,0,1,0,1,0,0,1,0,1,0,0 } },
        { "Minor Pentatonic",   { 1,0,0,1,0,1,0,1,0,0,1,0 } },
        { "Blues",              { 1,0,0,1,0,1,1,1,0,0,1,0 } },
        { "Hungarian Minor",    { 1,0,1,1,0,0,1,1,1,0,0,1 } },
        { "Whole Tone",         { 1,0,1,0,1,0,1,0,1,0,1,0 } },
    } };

    inline constexpr const char* kFlatNames[12] = { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };

    /** True if the key/scale reads more naturally with flats (based on its relative major). */
    inline bool prefersFlats (int key, int scaleIndex) noexcept
    {
        // offset from the mode's root to its relative major root
        static constexpr int relMajorOffset[16] = { 0, 0, 3, 3, 3, 10, 8, 8, 7, 5, 1, 0, 3, 3, 3, 0 };
        const int rel = (key + relMajorOffset[scaleIndex]) % 12;
        return rel == 5 || rel == 10 || rel == 3 || rel == 8 || rel == 1;
    }

    inline const char* noteName (int pitchClass, bool flats) noexcept
    {
        const int pc = ((pitchClass % 12) + 12) % 12;
        return flats ? kFlatNames[pc] : kNoteNames[pc];
    }

    inline NoteMask scaleMask (int key, int scaleIndex) noexcept
    {
        const auto& s = kScales[(size_t) scaleIndex];
        NoteMask m = 0;
        for (int i = 0; i < 12; ++i)
            if (s.degrees[(size_t) i])
                m |= (NoteMask) (1u << ((key + i) % 12));
        return m;
    }

    inline bool maskHas (NoteMask m, int note) noexcept
    {
        return (m >> (((note % 12) + 12) % 12)) & 1u;
    }

    inline float hzToMidi (float hz) noexcept { return 69.0f + 12.0f * std::log2 (hz / 440.0f); }
    inline float midiToHz (float m) noexcept  { return 440.0f * std::exp2 ((m - 69.0f) / 12.0f); }
}
