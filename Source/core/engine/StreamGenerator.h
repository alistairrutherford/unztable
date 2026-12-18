// The stream (PLAN.md §3.1): a sequence of onsets on the host's beat timeline. Plain C++, no
// allocation.
//
// After anchor (beat), the first onset is at that beat. Each step draws the onset's rhythmic
// value and note, its bichord, velocity, delay, length, whether Less mutes it and its Liv-Mem
// draw: exactly one draw from each of those sites per onset, used or not (Rng.h). It then moves
// the next onset on by the value's gap at the current Ratio. With a constant Ratio, the k-th
// onset's beat is the anchor plus the sum of the first k gaps, the same whatever the block size.
//
// A Ratio change rescales what is left of the current gap (setRatio), so the stream speeds up
// or slows down from where it is, without losing or repeating an onset.
//
// Re-sync (setResync, v1.1): with a period of R beats, a gap that would carry the stream past the
// next multiple of R (counted from beat 0) is cut short, so the next onset is exactly on it. A
// gap ending less than minGapBeats before it is stretched to it, so no onset lands just before
// the downbeat. The onset's delay and length follow its gap as cut. The draws are the same, so
// re-sync moves onsets without changing which values and notes are drawn.
#pragma once

#include "Mood.h"
#include "Rng.h"
#include "WeightedPick.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace unztable
{
    struct Onset
    {
        double beat = 0.0;
        double gapBeats = 0.0;
        int timeSlot = -1;
        int noteSlot = -1;   // -1: a rest (no note slot has weight)
        int note = -1;
        int secondNote = -1; // the bichord's note, -1 for none
        int velocity = 100;
        double delayBeats = 0.0;
        double lengthBeats = 0.0;
        bool muted = false;  // Less
        double livMemDraw = 0.0;   // in [0, 1): the onset sounds live if this ≥ Liv-Mem
    };

    class StreamGenerator
    {
    public:
        static constexpr uint64_t defaultSeed = 0x756e7a7461626c65ull;   // "unztable"

        explicit StreamGenerator (uint64_t seed = defaultSeed) noexcept { reseed (seed); }

        void reseed (uint64_t seed) noexcept { rng.seed (seed); }
        uint64_t getSeed() const noexcept { return rng.getSeed(); }
        StreamRng& random() noexcept { return rng; }

        // Restart: the next onset is at `beat`. The random sequences carry on (the stream never
        // repeats itself unless reseeded).
        void anchor (double beat, double ratio) noexcept
        {
            nextBeat = beat;
            lastBeat = beat;
            currentRatio = ratio;
            running = true;
        }

        // Re-sync every `beats` (0: off), from `now` on: the current gap is cut at the next
        // multiple if it now crosses one.
        void setResync (double beats, double now) noexcept
        {
            const double r = std::isfinite (beats) && beats > 0.0 ? beats : 0.0;
            if (r == resyncBeats)
                return;
            resyncBeats = r;
            clampToResync (now);
        }

        double getResyncBeats() const noexcept { return resyncBeats; }

        // The first multiple of the re-sync period after `beat` (one within minGapBeats after it
        // counts as reached), or infinity with re-sync off.
        double resyncAfter (double beat) const noexcept
        {
            if (resyncBeats <= 0.0)
                return std::numeric_limits<double>::infinity();
            return (std::floor ((beat + Mood::minGapBeats) / resyncBeats) + 1.0) * resyncBeats;
        }

        void stop() noexcept { running = false; }
        bool isRunning() const noexcept { return running; }
        double nextOnsetBeat() const noexcept { return nextBeat; }

        // A new Ratio from `now` on: the rest of the current gap is rescaled.
        void setRatio (double ratio, double now) noexcept
        {
            if (ratio == currentRatio)
                return;
            if (running && nextBeat > now && currentRatio > 0.0)
                nextBeat = now + (nextBeat - now) * (ratio / currentRatio);
            currentRatio = ratio;
            clampToResync (now);
        }

        // With nothing to play (no rhythmic value has weight), hold the stream: the next onset
        // is no earlier than `beat`.
        void holdUntil (double beat) noexcept
        {
            if (running && nextBeat < beat)
                nextBeat = beat;
        }

        // The next onset; moves the stream on by its gap. Needs mood.hasTime().
        Onset step (const Mood& mood) noexcept
        {
            Onset o;
            o.beat = nextBeat;

            std::array<float, numTimeSlots> timeWeights {};
            for (size_t i = 0; i < timeWeights.size(); ++i)
                timeWeights[i] = mood.time[i].weight;
            std::array<float, numNoteSlots> noteWeights {};
            for (size_t i = 0; i < noteWeights.size(); ++i)
                noteWeights[i] = mood.notes[i].isOn() ? mood.notes[i].weight : 0.0f;

            // One draw from each site per onset, used or not.
            const double uTime = rng[Draw::Time].uniform();
            const double uPitch = rng[Draw::Pitch].uniform();
            const double uBichord = rng[Draw::Bichord].uniform();
            const double uInterval = rng[Draw::BichordInterval].uniform();
            const double uVelocity = rng[Draw::Velocity].uniform();
            const double uDelay = rng[Draw::Delay].uniform();
            const double uLength = rng[Draw::Length].uniform();
            const double uLess = rng[Draw::Less].uniform();
            o.livMemDraw = rng[Draw::LivMem].uniform();

            o.timeSlot = weightedPick (timeWeights.data(), numTimeSlots, uTime);
            o.gapBeats = o.timeSlot >= 0 ? mood.time[static_cast<size_t> (o.timeSlot)].beats() * currentRatio
                                         : Mood::minGapBeats;
            if (o.gapBeats < Mood::minGapBeats)
                o.gapBeats = Mood::minGapBeats;
            if (const double downbeat = resyncAfter (o.beat); o.beat + o.gapBeats > downbeat - Mood::minGapBeats)
                o.gapBeats = downbeat - o.beat;

            o.noteSlot = weightedPick (noteWeights.data(), numNoteSlots, uPitch);
            o.note = o.noteSlot >= 0 ? mood.notes[static_cast<size_t> (o.noteSlot)].note : -1;

            if (o.note >= 0 && uBichord < unit (mood.bichordChance))
            {
                const int interval = std::clamp (uInterval < unit (mood.bichordSelection) ? mood.intervalB : mood.intervalA,
                                                 -Mood::maxInterval, Mood::maxInterval);
                const int second = o.note + interval;
                if (interval != 0 && second >= 0 && second <= 127)
                    o.secondNote = second;
            }

            o.velocity = varyVelocity (mood.velocity, mood.velocityMode, mood.velocityVariation, uVelocity);

            const double delay = unit (mood.delay);
            o.delayBeats = (mood.delayRandom ? uDelay * delay : delay) * o.gapBeats;

            const double length = std::isfinite (mood.length) ? std::clamp (mood.length, Mood::minLength, 1.0) : 1.0;
            o.lengthBeats = (mood.lengthRandom ? Mood::minLength + uLength * (length - Mood::minLength) : length) * o.gapBeats;

            o.muted = uLess < unit (mood.less);

            lastBeat = o.beat;
            nextBeat += o.gapBeats;
            return o;
        }

    private:
        // The next onset no later than the downbeat after the last one (not before `now`).
        void clampToResync (double now) noexcept
        {
            if (! running || resyncBeats <= 0.0)
                return;
            const double downbeat = resyncAfter (lastBeat);
            if (nextBeat > downbeat - Mood::minGapBeats && downbeat >= now)
                nextBeat = downbeat;
        }

        StreamRng rng;
        double nextBeat = 0.0, lastBeat = 0.0, resyncBeats = 0.0;
        double currentRatio = 1.0;
        bool running = false;
    };
}
