// The host transport as the stream sees it (PLAN.md §3.1, "Host sync"). Plain C++.
//
// Each block becomes a BlockSpan: where it starts in beats (the host's ppq), how many samples a
// beat is, and what changed since the last block: the transport started, stopped, or jumped (a
// loop wrap or a relocation: a ppq discontinuity beyond half a block). On a start or a jump the
// span carries an anchor, the bar line at or before the block, where the stream restarts.
//
// Beats map to samples with sampleAt: floor ((beat - start) · samplesPerBeat + ε). A beat is in
// the block when that sample is below the block length, so a beat lands in the same absolute
// sample whatever the block size.
#pragma once

#include "Transport.h"
#include <algorithm>
#include <cmath>

namespace unztable
{
    struct BlockSpan
    {
        enum class Change { None, Started, Stopped, Jumped };

        Change change = Change::None;
        bool playing = false;
        double startPpq = 0.0;          // the block's first sample, in beats
        double samplesPerBeat = 22050.0;
        double sampleRate = 44100.0;
        double barLength = 4.0;         // beats in a bar
        int numSamples = 0;
        double anchorPpq = 0.0;         // with Started / Jumped: the bar line to restart from

        static constexpr double epsilon = 1.0e-6;   // samples

        // Where `beat` falls, in samples from the block start (unclamped).
        double offset (double beat) const noexcept { return (beat - startPpq) * samplesPerBeat + epsilon; }

        // Before the block's first sample.
        bool isBefore (double beat) const noexcept { return offset (beat) < 0.0; }

        // Before the block's end (so in it, or earlier).
        bool isBeforeEnd (double beat) const noexcept { return offset (beat) < static_cast<double> (numSamples); }

        // The sample of `beat` in this block, clamped to it.
        int sampleAt (double beat) const noexcept
        {
            const double s = std::floor (offset (beat));
            if (! (s > 0.0))
                return 0;
            return static_cast<int> (std::min (s, static_cast<double> (std::max (0, numSamples - 1))));
        }

        double endPpq() const noexcept { return startPpq + numSamples / samplesPerBeat; }
    };

    class StreamClock
    {
    public:
        // The bar line at or before the transport's position.
        static double barAtOrBefore (const Transport& t) noexcept
        {
            const double bar = t.barLength() > 0.0 ? t.barLength() : 4.0;
            if (t.hasBarStart && std::isfinite (t.barStartPpq) && t.barStartPpq <= t.ppq + 1.0e-9
                && t.ppq - t.barStartPpq < bar + 1.0e-9)
                return t.barStartPpq;
            return std::floor (t.ppq / bar + 1.0e-9) * bar;
        }

        BlockSpan advance (const Transport& t, int numSamples) noexcept
        {
            BlockSpan span;
            span.numSamples = std::max (0, numSamples);
            span.samplesPerBeat = t.samplesPerBeat() > 0.0 ? t.samplesPerBeat() : 22050.0;
            span.sampleRate = t.sampleRate > 0.0 ? t.sampleRate : 44100.0;
            span.barLength = t.barLength() > 0.0 ? t.barLength() : 4.0;
            span.startPpq = std::isfinite (t.ppq) ? t.ppq : 0.0;
            span.playing = t.playing;

            if (! t.playing)
            {
                span.change = wasPlaying ? BlockSpan::Change::Stopped : BlockSpan::Change::None;
                wasPlaying = false;
                return span;
            }

            const double blockBeats = span.numSamples / span.samplesPerBeat;
            if (! wasPlaying)
                span.change = BlockSpan::Change::Started;
            else if (std::abs (span.startPpq - expectedPpq) > std::max (0.5 * lastBlockBeats, 1.0e-4))
                span.change = BlockSpan::Change::Jumped;

            if (span.change != BlockSpan::Change::None)
                span.anchorPpq = barAtOrBefore (t);

            wasPlaying = true;
            expectedPpq = span.startPpq + blockBeats;
            lastBlockBeats = blockBeats;
            return span;
        }

        // Forget the transport: the next playing block counts as a start.
        void reset() noexcept { wasPlaying = false; }

    private:
        bool wasPlaying = false;
        double expectedPpq = 0.0, lastBlockBeats = 0.0;
    };
}
