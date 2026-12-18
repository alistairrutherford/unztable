// A mood (PLAN.md §3, §4): everything that shapes the stream, as plain values. The processor
// fills one from its parameters each block (Phase 4); the engine only reads it.
//
// Time pool and Ratio, Notes pool (Phase 1); Bichords and Process (Phase 2, §3.3); Memory
// (Phase 3, §3.4). Chances and fractions are 0-1 here (the parameters show them as %).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace unztable
{
    inline constexpr int numTimeSlots = 8;
    inline constexpr int numNoteSlots = 16;

    // The denominators a rhythmic value may have (PLAN.md §3.2): 1/1 … 1/32, with tuplets.
    inline constexpr std::array<int, 12> timeDenominators { 1, 2, 3, 4, 5, 6, 7, 8, 12, 16, 24, 32 };
    inline constexpr int minNumerator = 1, maxNumerator = 16;

    // A rhythmic value: numerator / denominator of a whole note, with a chance.
    struct TimeSlot
    {
        int numerator = 1, denominator = 16;
        float weight = 0.0f;

        // Its length in quarter-note beats (a whole note is 4), before Ratio.
        double beats() const noexcept
        {
            const int num = std::clamp (numerator, minNumerator, maxNumerator);
            const int den = denominator > 0 ? denominator : 16;
            return 4.0 * num / den;
        }
    };

    // A note of the pool: a MIDI note (-1: the slot is off) with a chance.
    struct NoteSlot
    {
        int note = -1;
        float weight = 0.0f;

        bool isOn() const noexcept { return note >= 0 && note <= 127; }
    };

    enum class VelocityMode : int { Add, Subtract, Both };
    enum class DelayDry : int { Mute, Play };

    // A chance or fraction clamped to 0-1 (NaN → 0).
    inline double unit (double x) noexcept { return std::isfinite (x) ? std::clamp (x, 0.0, 1.0) : 0.0; }

    // `base` varied by `amount` in `mode`'s direction, from u in [0, 1): every whole step in the
    // range is equally likely. Clamped to 1-127.
    inline int varyVelocity (int base, VelocityMode mode, int amount, double u) noexcept
    {
        base = std::clamp (base, 1, 127);
        amount = std::clamp (amount, 0, 127);
        const int lo = mode == VelocityMode::Add ? 0 : -amount;
        const int hi = mode == VelocityMode::Subtract ? 0 : amount;
        const int steps = hi - lo + 1;
        const int offset = lo + std::min (steps - 1, static_cast<int> (std::floor (u * steps)));
        return std::clamp (base + offset, 1, 127);
    }

    struct Mood
    {
        static constexpr double minRatio = 0.25, maxRatio = 4.0;
        static constexpr double minGapBeats = 1.0 / 64.0;   // keeps density bounded

        std::array<TimeSlot, numTimeSlots> time {{
            { 1, 16, 100.0f }, { 1, 8, 60.0f }, { 3, 16, 30.0f }, { 1, 12, 20.0f },
            { 1, 4, 15.0f },   { 1, 32, 0.0f }, { 1, 6, 0.0f },   { 1, 2, 0.0f } }};
        double ratio = 1.0;

        // Re-sync (v1.1, PLAN.md §10): every `resyncBars` bars (0: off) the stream lands on the
        // downbeat, whatever Ratio and the values have done to it since. The bars are counted from
        // the song's start (beat 0), as the memory's loop is.
        static constexpr std::array<int, 6> resyncChoices { 0, 1, 2, 4, 8, 16 };
        int resyncBars = 0;

        // C minor pentatonic over two octaves from C3 (Live's C3 is note 60).
        std::array<NoteSlot, numNoteSlots> notes {{
            { 60, 100.0f }, { 63, 100.0f }, { 65, 100.0f }, { 67, 100.0f }, { 70, 100.0f },
            { 72, 100.0f }, { 75, 100.0f }, { 77, 100.0f }, { 79, 100.0f }, { 82, 100.0f },
            { 84, 100.0f }, { -1, 0.0f },   { -1, 0.0f },   { -1, 0.0f },   { -1, 0.0f }, { -1, 0.0f } }};

        // Bichords: with `bichordChance`, a second note at interval A or B (semitones, ±24);
        // `bichordSelection` is the chance of B. A second note outside 0-127, or at interval 0,
        // is dropped.
        static constexpr int maxInterval = 24;
        double bichordChance = 0.0;
        int intervalA = 7, intervalB = 12;
        double bichordSelection = 0.0;

        // Process.
        int velocity = 100;                                  // 1-127
        VelocityMode velocityMode = VelocityMode::Both;
        int velocityVariation = 0;                           // 0-127
        double less = 0.0;                                   // chance an onset is muted
        double delay = 0.0;                                  // fraction of the gap
        bool delayRandom = false;                            // delay uniform in 0..delay
        DelayDry delayDry = DelayDry::Mute;                  // Play: the undelayed note sounds too
        static constexpr double minLength = 0.01;
        static constexpr double minLengthSeconds = 0.005;    // no note is shorter than 5 ms
        double length = 1.0;                                 // fraction of the gap, 0.01-1
        bool lengthRandom = false;                           // length uniform in 0.01..length

        int channel = 0;                                     // MIDI channel 0-15

        // Memory: the buffer's loop in bars (1, 2, 4, 8 or 16), and Liv-Mem: 0 records the live
        // stream; above 0 the buffer freezes and each buffer event sounds with this chance, each
        // live onset with 1 − it.
        static constexpr std::array<int, 5> bufferBarChoices { 1, 2, 4, 8, 16 };
        int bufferBars = 4;
        double livMem = 0.0;

        int clampedBufferBars() const noexcept { return std::clamp (bufferBars, 1, 16); }
        int clampedResyncBars() const noexcept { return std::clamp (resyncBars, 0, 16); }
        bool isRecording() const noexcept { return unit (livMem) <= 0.0; }

        double clampedRatio() const noexcept
        {
            return std::isfinite (ratio) ? std::clamp (ratio, minRatio, maxRatio) : 1.0;
        }

        // The gap after an onset of `slot`, in beats, at this Ratio.
        double gapBeats (int slot) const noexcept
        {
            return std::max (minGapBeats, time[static_cast<size_t> (slot)].beats() * clampedRatio());
        }

        bool hasTime() const noexcept
        {
            for (const auto& t : time)
                if (t.weight > 0.0f)
                    return true;
            return false;
        }
    };
}
