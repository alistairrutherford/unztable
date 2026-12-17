// Fill from scale (PLAN.md §3.2): the Notes pool's 16 slots from a root note and a scale. A UI
// helper, not a parameter: the editor sets the Note and Weight parameters from the result.
// Plain C++.
#pragma once

#include <array>
#include <cstdint>

namespace unztable
{
    struct Scale
    {
        const char* name;
        int size;
        std::array<int8_t, 12> steps;   // semitones above the root, ascending
    };

    inline constexpr std::array<Scale, 14> scales {{
        { "Major",            7,  { 0, 2, 4, 5, 7, 9, 11 } },
        { "Natural Minor",    7,  { 0, 2, 3, 5, 7, 8, 10 } },
        { "Harmonic Minor",   7,  { 0, 2, 3, 5, 7, 8, 11 } },
        { "Melodic Minor",    7,  { 0, 2, 3, 5, 7, 9, 11 } },
        { "Dorian",           7,  { 0, 2, 3, 5, 7, 9, 10 } },
        { "Phrygian",         7,  { 0, 1, 3, 5, 7, 8, 10 } },
        { "Lydian",           7,  { 0, 2, 4, 6, 7, 9, 11 } },
        { "Mixolydian",       7,  { 0, 2, 4, 5, 7, 9, 10 } },
        { "Locrian",          7,  { 0, 1, 3, 5, 6, 8, 10 } },
        { "Major Pentatonic", 5,  { 0, 2, 4, 7, 9 } },
        { "Minor Pentatonic", 5,  { 0, 3, 5, 7, 10 } },
        { "Blues",            6,  { 0, 3, 5, 6, 7, 10 } },
        { "Whole Tone",       6,  { 0, 2, 4, 6, 8, 10 } },
        { "Chromatic",        12, { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } },
    }};

    // The scale's notes from `rootNote` up `octaves` octaves (the top root included), at most 16;
    // the other slots are -1 (off). Notes above 127 are left out.
    inline std::array<int, 16> fillFromScale (int rootNote, int scaleIndex, int octaves = 2) noexcept
    {
        std::array<int, 16> notes;
        notes.fill (-1);
        if (scaleIndex < 0 || scaleIndex >= (int) scales.size() || rootNote < 0 || rootNote > 127)
            return notes;
        const auto& s = scales[(size_t) scaleIndex];
        const int top = rootNote + 12 * octaves;
        size_t n = 0;
        for (int octave = 0; n < notes.size(); ++octave)
            for (int i = 0; i < s.size && n < notes.size(); ++i)
            {
                const int note = rootNote + 12 * octave + s.steps[(size_t) i];
                if (note > top || note > 127)
                    return notes;
                notes[n++] = note;
            }
        return notes;
    }
}
