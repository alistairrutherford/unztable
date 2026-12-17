// Note-ons now, note-offs later (PLAN.md §3.3, §5). Plain C++, no allocation.
//
// Each (channel, note) has at most one sounding note and one pending note-off, kept in beats.
// The rules that keep receiving instruments sane:
//
//   - A note-on for a note already sounding ends it first, on the same sample (off, then on).
//     Its old pending note-off is dropped, so it can't cut the new note short.
//   - If the old note's off was due at or before the new onset, it goes out at its own sample.
//   - Two note-ons for one note on one sample (a live onset and a buffer event, say) are one
//     note, lasting the longer of the two.
//   - allOff ends every sounding note (transport stop, jump, reset).
//
// Every note-on therefore gets exactly one note-off, and no note-off goes out for a note that
// isn't sounding.
//
// Delayed notes (Delay, §3.3) wait as pending note-ons (at most 256) until their beat comes;
// firing one is a noteOn like any other. clearPending drops them (stop, jump).
#pragma once

#include "MidiEvents.h"
#include "StreamClock.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace unztable
{
    class NoteScheduler
    {
    public:
        static constexpr int numKeys = 16 * 128;

        NoteScheduler() noexcept
        {
            sounding.fill (false);
            offBeat.fill (0.0);
            onSample.fill (-1);
        }

        template <int N>
        void noteOn (const BlockSpan& span, double beat, int channel, int note, int velocity, double endBeat,
                     EventList<N>& out, uint8_t source = MidiEvent::live) noexcept
        {
            const size_t k = key (channel, note);
            const int sample = span.sampleAt (beat);
            if (sounding[k] && onSample[k] == sample && onBlock[k] == blockSerial)
            {
                offBeat[k] = std::max (offBeat[k], endBeat);
                return;
            }
            if (sounding[k])
            {
                const bool alreadyDue = offBeat[k] <= beat;
                out.push (MidiEvent::noteOff (alreadyDue ? span.sampleAt (offBeat[k]) : sample, channel, note));
                sounding[k] = false;
                --numSounding;
            }
            if (out.push (MidiEvent::noteOn (sample, channel, note, velocity, source)))
            {
                sounding[k] = true;
                offBeat[k] = endBeat;
                onSample[k] = sample;
                onBlock[k] = blockSerial;
                ++numSounding;
            }
        }

        // Every pending note-off due in this block (or overdue) goes out. It also closes the
        // block: note-ons after it belong to the next one.
        template <int N>
        void emitDue (const BlockSpan& span, EventList<N>& out) noexcept
        {
            ++blockSerial;
            if (numSounding == 0)
                return;
            for (size_t k = 0; k < sounding.size(); ++k)
                if (sounding[k] && span.isBeforeEnd (offBeat[k]))
                    end (k, span.sampleAt (offBeat[k]), out);
        }

        // Ends every sounding note at `sample`.
        template <int N>
        void allOff (int sample, EventList<N>& out) noexcept
        {
            if (numSounding == 0)
                return;
            for (size_t k = 0; k < sounding.size(); ++k)
                if (sounding[k])
                    end (k, sample, out);
        }

        //======================================================================================
        // Pending note-ons. false if the queue is full (the note is dropped).
        bool scheduleOn (double beat, int channel, int note, int velocity, double lengthBeats,
                         uint8_t source = MidiEvent::live) noexcept
        {
            if (numPending >= maxPending)
            {
                ++droppedPending;
                return false;
            }
            pending[static_cast<size_t> (numPending++)] = { beat, lengthBeats, channel, note, velocity, source };
            return true;
        }

        // The beat of the earliest pending note-on (infinity if none).
        double nextPendingBeat() const noexcept
        {
            double best = std::numeric_limits<double>::infinity();
            for (int i = 0; i < numPending; ++i)
                best = std::min (best, pending[static_cast<size_t> (i)].beat);
            return best;
        }

        // Plays the earliest pending note-on (the first scheduled, of equals).
        template <int N>
        void fireNextPending (const BlockSpan& span, EventList<N>& out) noexcept
        {
            if (numPending == 0)
                return;
            int best = 0;
            for (int i = 1; i < numPending; ++i)
                if (pending[static_cast<size_t> (i)].beat < pending[static_cast<size_t> (best)].beat)
                    best = i;
            const PendingOn p = pending[static_cast<size_t> (best)];
            for (int i = best + 1; i < numPending; ++i)   // keep the order of the rest
                pending[static_cast<size_t> (i - 1)] = pending[static_cast<size_t> (i)];
            --numPending;
            noteOn (span, p.beat, p.channel, p.note, p.velocity, p.beat + p.lengthBeats, out, p.source);
        }

        void clearPending() noexcept { numPending = 0; }
        int pendingCount() const noexcept { return numPending; }
        int droppedPendingCount() const noexcept { return droppedPending; }

        int soundingCount() const noexcept { return numSounding; }
        bool isSounding (int channel, int note) const noexcept { return sounding[key (channel, note)]; }

    private:
        static size_t key (int channel, int note) noexcept
        {
            return static_cast<size_t> ((channel & 0x0f) * 128 + (note & 0x7f));
        }

        template <int N>
        void end (size_t k, int sample, EventList<N>& out) noexcept
        {
            // A full list keeps the note sounding (its off goes out next block).
            if (out.push (MidiEvent::noteOff (sample, static_cast<int> (k / 128), static_cast<int> (k % 128))))
            {
                sounding[k] = false;
                --numSounding;
            }
        }

        struct PendingOn
        {
            double beat = 0.0, lengthBeats = 0.0;
            int channel = 0, note = 0, velocity = 0;
            uint8_t source = MidiEvent::live;
        };
        static constexpr int maxPending = 256;
        std::array<PendingOn, maxPending> pending {};
        int numPending = 0, droppedPending = 0;

        std::array<bool, numKeys> sounding {};
        std::array<double, numKeys> offBeat {};
        std::array<int, numKeys> onSample {};     // where each sounding note started,
        std::array<uint32_t, numKeys> onBlock {}; // and in which block (blockSerial)
        uint32_t blockSerial = 0;
        int numSounding = 0;
    };
}
