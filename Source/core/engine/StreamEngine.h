// The stream engine for one block (PLAN.md §5, "Block loop"): transport → onsets → notes.
// Plain C++, no allocation; the processor (Phase 4) and the tests' fake host drive it.
//
//   - Started or jumped: every sounding note ends at sample 0, and the stream restarts from the
//     bar line at or before the block. Onsets between that bar line and the block are drawn but
//     not played, so starting mid-bar gives the notes the stream would have played from the bar.
//   - Stopped: every sounding note ends at sample 0; nothing plays until the transport runs.
//   - Stopped, jumped or restarted: delayed notes still waiting are dropped.
//   - Playing: live onsets, buffer events and delayed notes play in time order up to the block's
//     end (at most maxEventsPerBlock of them; of equals, a delayed note, then a buffer event,
//     then a live onset), then the note-offs that fall due.
//   - An onset muted by Less plays nothing; otherwise its note (and bichord note) play at the
//     onset, or after its delay, or both (Delay Dry = Play). A delay shorter than a sample is no
//     delay. No note is shorter than 5 ms (or a sample).
//   - No rhythmic value with weight: the stream holds, and resumes at the first block that has
//     one. No note with weight: onsets are rests (the rhythm goes on, silently).
//
// Memory (§3.4). With Liv-Mem at 0 the buffer records: as the playhead passes a stretch of the
// loop, the events there are erased and the block's live onsets (before Less) written in, so it
// holds the last Buffer Length bars. A new Buffer Length while recording empties it. Above 0 the
// buffer is frozen and plays on the bar grid alongside the live stream: a live onset sounds if
// its Liv-Mem draw is at least Liv-Mem (chance 1 − L), a buffer event if a Buffer draw is below
// Liv-Mem (chance L), and Less then mutes either with its chance. At 100% only the buffer plays.
// A frozen buffer loops at the shorter of its own length and Buffer Length: a shorter Buffer
// Length plays just its start, a longer one repeats it.
//
// The message thread reads and replaces the buffer (copyMemory, restoreMemory) under a spin
// lock, held only to copy the events in use; the audio thread only tries it, briefly. A block
// that can't have it doesn't play the frozen buffer, and while recording keeps its onsets in a
// queue (up to 256 onsets, and 16 stretches of time): the next block that has the lock erases
// those stretches and adds the onsets, so recording loses nothing (memorySkips counts the
// blocks without the buffer).
//
// The random sequences never restart, so each loop pass or new start plays on rather than
// repeating; only reseed starts them over.
#pragma once

#include "MemoryBuffer.h"
#include "MidiEvents.h"
#include "Mood.h"
#include "NoteScheduler.h"
#include "StreamClock.h"
#include "StreamGenerator.h"
#include "Transport.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <limits>

namespace unztable
{
    class StreamEngine
    {
    public:
        static constexpr int maxEventsPerBlock = 256;   // live onsets + buffer events + delayed notes
        static constexpr int maxSkippedOnsets = 8192;   // drawn and not played after an anchor
        static constexpr int lockAttempts = 64;

        explicit StreamEngine (uint64_t initialSeed = StreamGenerator::defaultSeed) noexcept
            : generator (initialSeed), currentSeed (initialSeed) {}

        // Message thread: the next block starts the stream over with this seed, ending every note.
        void requestReseed (uint64_t seed) noexcept
        {
            pendingSeed.store (seed, std::memory_order_relaxed);
            reseedPending.store (true, std::memory_order_release);
        }

        // Any thread: the next block ends every note and treats the transport as just started.
        void requestReset() noexcept { resetPending.store (true, std::memory_order_release); }

        uint64_t getSeed() const noexcept { return currentSeed.load (std::memory_order_relaxed); }

        // Message thread: a copy of the buffer (for saving), and replacing it (restoring).
        void copyMemory (MemoryBuffer& dest) noexcept
        {
            memoryLock.lock();
            dest.copyFrom (memory);
            memoryLock.unlock();
        }

        void restoreMemory (const MemoryBuffer& source) noexcept
        {
            memoryLock.lock();
            memory.copyFrom (source);
            memoryLock.unlock();
        }

        // Audio thread. `out` is cleared, then filled with this block's events, sorted.
        void process (const Transport& transport, int numSamples, const Mood& mood, BlockEvents& out) noexcept
        {
            out.clear();
            if (numSamples <= 0)
                return;

            bool restart = false;
            if (reseedPending.exchange (false, std::memory_order_acquire))
            {
                generator.reseed (pendingSeed.load (std::memory_order_relaxed));
                restart = true;
            }
            if (resetPending.exchange (false, std::memory_order_acquire))
                restart = true;
            if (restart)
            {
                clock.reset();
                generator.stop();
            }
            currentSeed.store (generator.getSeed(), std::memory_order_relaxed);

            const BlockSpan span = clock.advance (transport, numSamples);
            const double ratio = mood.clampedRatio();

            if (restart || span.change == BlockSpan::Change::Stopped || span.change == BlockSpan::Change::Jumped)
            {
                scheduler.clearPending();
                scheduler.allOff (0, out);
            }
            if (span.change != BlockSpan::Change::None || restart)
                dropUnrecorded();
            if (span.change == BlockSpan::Change::Stopped || ! span.playing)
            {
                generator.stop();
                out.sortBySample();
                return;
            }
            if (span.change == BlockSpan::Change::Started || span.change == BlockSpan::Change::Jumped)
                generator.anchor (span.anchorPpq, ratio);

            generator.setRatio (ratio, span.startPpq);
            generator.setResync (mood.clampedResyncBars() * span.barLength, span.startPpq);

            const double livMem = unit (mood.livMem);
            const bool recording = livMem <= 0.0;
            const double loopBeats = mood.clampedBufferBars() * span.barLength;
            const bool haveMemory = memoryLock.tryLock (lockAttempts);
            if (haveMemory)
            {
                if (recording)
                    memory.setLength (loopBeats);
                // Catch up on recording blocks that couldn't have the buffer.
                for (int i = 0; i < missedCount; ++i)
                    memory.eraseSpan (missed[static_cast<size_t> (i)].from, missed[static_cast<size_t> (i)].to);
                for (int i = 0; i < unrecordedCount; ++i)
                    record (unrecorded[static_cast<size_t> (i)]);
                dropUnrecorded();
                if (recording)
                    memory.eraseSpan (span.startPpq, span.endPpq());
            }
            else
            {
                memorySkips.fetch_add (1, std::memory_order_relaxed);
                if (recording)
                    addMissed (span.startPpq, span.endPpq());
            }
            BufferCursor cursor;
            if (haveMemory && ! recording && ! memory.empty())
                cursor.start (memory, span, std::min (loopBeats, memory.length()));
            if (haveMemory)
            {
                const double shown = recording ? loopBeats : (memory.empty() ? 0.0 : std::min (loopBeats, memory.length()));
                memoryLoop.store (shown, std::memory_order_relaxed);
                memoryEvents.store (memory.size(), std::memory_order_relaxed);
            }
            memoryRecording.store (recording, std::memory_order_relaxed);

            const bool hasTime = mood.hasTime();
            if (! hasTime)
            {
                generator.holdUntil (span.endPpq());
            }
            else
            {
                // Onsets before the block (after an anchor): drawn, not played or recorded; a
                // delayed note of one that falls in or after the block still plays.
                for (int skipped = 0; skipped < maxSkippedOnsets && span.isBefore (generator.nextOnsetBeat()); ++skipped)
                {
                    const Onset o = generator.step (mood);
                    if (! o.muted && o.livMemDraw >= livMem)
                        play (span, notesOf (o), mood, out, true);
                }
                if (span.isBefore (generator.nextOnsetBeat()))
                    generator.anchor (span.startPpq, ratio);   // too far behind: start here
            }

            const double never = std::numeric_limits<double>::infinity();
            for (int n = 0; n < maxEventsPerBlock; ++n)
            {
                const double delayed = scheduler.nextPendingBeat();
                const double buffered = cursor.nextBeat (memory);
                const double onset = hasTime ? generator.nextOnsetBeat() : never;
                const bool delayedDue = span.isBeforeEnd (delayed), bufferDue = span.isBeforeEnd (buffered),
                           onsetDue = span.isBeforeEnd (onset);

                if (delayedDue && (! bufferDue || delayed <= buffered) && (! onsetDue || delayed <= onset))
                {
                    scheduler.fireNextPending (span, out);
                }
                else if (bufferDue && (! onsetDue || buffered <= onset))
                {
                    const MemoryEvent& e = cursor.take (memory);
                    ++stats.bufferEvents;
                    auto& r = generator.random()[Draw::Buffer];
                    const bool sounds = r.uniform() < livMem;
                    const bool muted = r.uniform() < unit (mood.less);
                    if (sounds && ! muted)
                    {
                        ++stats.bufferPlayed;
                        play (span, { buffered, e.note, e.secondNote, e.velocity, e.delayBeats, e.lengthBeats, MidiEvent::buffer }, mood, out, false);
                    }
                }
                else if (onsetDue)
                {
                    const Onset o = generator.step (mood);
                    ++onsetCount;
                    if (o.note >= 0)
                    {
                        ++stats.liveOnsets;
                        if (recording)
                        {
                            const MemoryEvent e { o.beat, o.delayBeats, o.lengthBeats, static_cast<int16_t> (o.note),
                                                  static_cast<int16_t> (o.secondNote), static_cast<int16_t> (o.velocity) };
                            if (haveMemory)
                                record (e);
                            else if (unrecordedCount < maxUnrecorded)
                                unrecorded[static_cast<size_t> (unrecordedCount++)] = e;
                        }
                        if (! o.muted && o.livMemDraw >= livMem)
                        {
                            ++stats.livePlayed;
                            play (span, notesOf (o), mood, out, false);
                        }
                    }
                }
                else
                {
                    break;
                }
            }
            // Beyond the cap, the block's other onsets and buffer events are dropped (the stream
            // moves on); its delayed notes play at the next block's start.
            while (hasTime && span.isBeforeEnd (generator.nextOnsetBeat()))
                generator.step (mood);

            if (haveMemory)
                memoryLock.unlock();

            scheduler.emitDue (span, out);
            out.sortBySample();
        }

        int soundingCount() const noexcept { return scheduler.soundingCount(); }
        uint64_t onsets() const noexcept { return onsetCount; }
        int memorySkipCount() const noexcept { return memorySkips.load (std::memory_order_relaxed); }

        // For the editor (any thread), as of the last playing block: the loop the buffer records
        // or plays, in beats (0: frozen and empty), whether it records, and its event count. The
        // loop's playhead at beat b is b mod loop.
        double memoryLoopBeats() const noexcept { return memoryLoop.load (std::memory_order_relaxed); }
        bool memoryIsRecording() const noexcept { return memoryRecording.load (std::memory_order_relaxed); }
        int memoryEventCount() const noexcept { return memoryEvents.load (std::memory_order_relaxed); }

        // Counts for the tests (audio thread).
        struct Stats
        {
            uint64_t liveOnsets = 0, livePlayed = 0;      // onsets with a note; those that sounded
            uint64_t bufferEvents = 0, bufferPlayed = 0;  // buffer events reached; those that sounded
        };
        const Stats& getStats() const noexcept { return stats; }

    private:
        static constexpr int maxUnrecorded = 256, maxMissed = 16;
        struct Stretch { double from = 0.0, to = 0.0; };

        // Writes an event whose position is still its absolute beat.
        void record (MemoryEvent e) noexcept
        {
            e.position = memory.positionOf (e.position);
            memory.insert (e);
        }

        void dropUnrecorded() noexcept
        {
            unrecordedCount = 0;
            missedCount = 0;
        }

        // A recording stretch to erase later; one that follows on from the last extends it.
        void addMissed (double from, double to) noexcept
        {
            if (missedCount > 0 && (missed[static_cast<size_t> (missedCount - 1)].to == from || missedCount == maxMissed))
                missed[static_cast<size_t> (missedCount - 1)].to = to;
            else
                missed[static_cast<size_t> (missedCount++)] = { from, to };
        }

        // What an onset or a buffer event plays.
        struct Notes
        {
            double beat = 0.0;
            int note = -1, secondNote = -1, velocity = 100;
            double delayBeats = 0.0, lengthBeats = 0.0;
            uint8_t source = MidiEvent::live;
        };

        static Notes notesOf (const Onset& o) noexcept
        {
            return { o.beat, o.note, o.secondNote, o.velocity, o.delayBeats, o.lengthBeats };
        }

        // The buffer's events in the block's time order, over as many loop passes as the block
        // spans. Events at or beyond the loop length (a frozen buffer longer than Buffer Length)
        // are passed over.
        struct BufferCursor
        {
            bool active = false;
            double loop = 0.0, cycleStart = 0.0;
            int index = 0;
            const BlockSpan* span = nullptr;

            void start (const MemoryBuffer& m, const BlockSpan& s, double loopBeats) noexcept
            {
                if (! (loopBeats > 0.0))
                    return;
                active = true;
                span = &s;
                loop = loopBeats;
                // A little before the block (perhaps in the previous pass): an event a hair before
                // its start can still round onto its first sample. skipBefore drops the rest.
                const double from = s.startPpq - 1.0e-6;
                cycleStart = std::floor (from / loop) * loop;
                index = m.lowerBound (from - cycleStart);
                skipBefore (m);
            }

            double nextBeat (const MemoryBuffer& m) noexcept
            {
                if (! active)
                    return std::numeric_limits<double>::infinity();
                settle (m);
                return active ? cycleStart + m[index].position : std::numeric_limits<double>::infinity();
            }

            const MemoryEvent& take (const MemoryBuffer& m) noexcept { return m[index++]; }

        private:
            // Moves past the end of the events (or the loop) into the next pass, while that pass
            // still starts before the block ends.
            void settle (const MemoryBuffer& m) noexcept
            {
                for (int guard = 0; guard < 1024; ++guard)
                {
                    if (index < m.size() && m[index].position < loop)
                        return;
                    cycleStart += loop;
                    index = 0;
                    if (! span->isBeforeEnd (cycleStart) || m.empty())
                        break;
                }
                active = false;
            }

            // Events whose beat is before the block (the sample rounding at its start).
            void skipBefore (const MemoryBuffer& m) noexcept
            {
                settle (m);
                while (active && span->isBefore (cycleStart + m[index].position))
                {
                    ++index;
                    settle (m);
                }
            }
        };

        // Plays notes now and/or later (skipped: only what falls at or after the block).
        void play (const BlockSpan& span, const Notes& o, const Mood& mood, BlockEvents& out, bool skipped) noexcept
        {
            if (o.note < 0)
                return;
            const int channel = std::clamp (mood.channel, 0, 15);
            // At least 5 ms, and a sample, so a note-off never lands on its own note-on's sample.
            const double minBeats = std::max (Mood::minLengthSeconds * span.sampleRate, 1.0) / span.samplesPerBeat;
            const double length = std::max (o.lengthBeats, minBeats);
            const bool delayed = o.delayBeats * span.samplesPerBeat >= 1.0;
            const double delayedBeat = o.beat + o.delayBeats;
            for (const int note : { o.note, o.secondNote })
            {
                if (note < 0)
                    continue;
                if (! skipped && (! delayed || mood.delayDry == DelayDry::Play))
                    scheduler.noteOn (span, o.beat, channel, note, o.velocity, o.beat + length, out, o.source);
                if (delayed && ! (skipped && span.isBefore (delayedBeat)))
                    scheduler.scheduleOn (delayedBeat, channel, note, o.velocity, length, o.source);
            }
        }

        StreamClock clock;
        StreamGenerator generator;
        NoteScheduler scheduler;
        MemoryBuffer memory;
        SpinLock memoryLock;
        std::array<MemoryEvent, maxUnrecorded> unrecorded {};   // positions are absolute beats here
        int unrecordedCount = 0;
        std::array<Stretch, maxMissed> missed {};
        int missedCount = 0;
        uint64_t onsetCount = 0;
        Stats stats;

        std::atomic<bool> reseedPending { false }, resetPending { false };
        std::atomic<uint64_t> pendingSeed { 0 }, currentSeed { StreamGenerator::defaultSeed };
        std::atomic<int> memorySkips { 0 };
        std::atomic<double> memoryLoop { 0.0 };
        std::atomic<bool> memoryRecording { true };
        std::atomic<int> memoryEvents { 0 };
    };
}
