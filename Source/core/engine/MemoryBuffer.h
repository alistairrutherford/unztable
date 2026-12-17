// The Memory section's buffer (PLAN.md §3.4): a tape of the stream's events over a loop of
// Buffer Length bars. Plain C++; no allocation except in serialize and parse (message thread).
//
// Events are kept in position order (beats from the loop's start, 0 ≤ position < length). They
// are the stream's processed onsets before Less: note, bichord note, velocity, and the delay and
// length the onset drew, in beats. Muted onsets are stored too, so Less thins a frozen loop
// afresh each pass. Rests are not stored.
//
// The loop sits on the host's bar grid: cycle k covers beats [k·length, (k+1)·length).
//
// Saved as text (serialize / parse): a header "UZMEM 1 <length> <count>", then one line per
// event, "<position> <note> <secondNote> <velocity> <delay> <length>", doubles printed to 17
// significant digits so they read back exactly.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <sstream>
#include <string>
#include <thread>

namespace unztable
{
    struct MemoryEvent
    {
        double position = 0.0;      // beats from the loop's start
        double delayBeats = 0.0;
        double lengthBeats = 0.0;
        int16_t note = 60;
        int16_t secondNote = -1;    // -1: none
        int16_t velocity = 100;

        bool operator== (const MemoryEvent& o) const noexcept
        {
            return position == o.position && delayBeats == o.delayBeats && lengthBeats == o.lengthBeats && note == o.note
                && secondNote == o.secondNote && velocity == o.velocity;
        }
        bool operator!= (const MemoryEvent& o) const noexcept { return ! (*this == o); }
    };

    class MemoryBuffer
    {
    public:
        static constexpr int capacity = 4096;
        static constexpr double maxLengthBeats = 1024.0;              // 16 bars of up to 64 beats
        static constexpr double maxEventBeats = 256.0;                // a 16/1 gap at Ratio 4

        double length() const noexcept { return loopLength; }
        int size() const noexcept { return count; }
        bool empty() const noexcept { return count == 0; }
        int droppedCount() const noexcept { return dropped; }
        const MemoryEvent& operator[] (int i) const noexcept { return events[static_cast<size_t> (i)]; }

        void clear() noexcept { count = 0; }

        // Copies only the events in use (operator= would copy all 4,096 slots).
        void copyFrom (const MemoryBuffer& o) noexcept
        {
            if (&o == this)
                return;
            loopLength = o.loopLength;
            count = o.count;
            dropped = o.dropped;
            std::copy (o.events.begin(), o.events.begin() + count, events.begin());
        }

        // A new loop length empties the buffer.
        void setLength (double beats) noexcept
        {
            if (beats != loopLength)
            {
                loopLength = beats;
                count = 0;
            }
        }

        // `beat` folded into the loop: [0, length).
        double positionOf (double beat) const noexcept
        {
            if (! (loopLength > 0.0))
                return 0.0;
            const double p = beat - std::floor (beat / loopLength) * loopLength;
            return p >= loopLength || p < 0.0 ? 0.0 : p;
        }

        // The first event at or after `position`.
        int lowerBound (double position) const noexcept
        {
            int lo = 0, hi = count;
            while (lo < hi)
            {
                const int mid = (lo + hi) / 2;
                if (events[static_cast<size_t> (mid)].position < position)
                    lo = mid + 1;
                else
                    hi = mid;
            }
            return lo;
        }

        // Adds an event in position order (after any at the same position). false if full.
        bool insert (const MemoryEvent& e) noexcept
        {
            if (count >= capacity)
            {
                ++dropped;
                return false;
            }
            int at = lowerBound (e.position);
            while (at < count && events[static_cast<size_t> (at)].position == e.position)
                ++at;
            for (int i = count; i > at; --i)
                events[static_cast<size_t> (i)] = events[static_cast<size_t> (i - 1)];
            events[static_cast<size_t> (at)] = e;
            ++count;
            return true;
        }

        // Erases the events the playhead passes from beat `from` to beat `to` (folded into the
        // loop; a span of a whole loop or more empties it).
        void eraseSpan (double from, double to) noexcept
        {
            if (count == 0 || ! (to > from) || ! (loopLength > 0.0))
                return;
            if (to - from >= loopLength)
            {
                count = 0;
                return;
            }
            const double a = positionOf (from);
            const double b = a + (to - from);
            if (b <= loopLength)
                erase (a, b);
            else
            {
                erase (a, loopLength);
                erase (0.0, b - loopLength);
            }
        }

        bool operator== (const MemoryBuffer& o) const noexcept
        {
            if (loopLength != o.loopLength || count != o.count)
                return false;
            for (int i = 0; i < count; ++i)
                if (events[static_cast<size_t> (i)] != o.events[static_cast<size_t> (i)])
                    return false;
            return true;
        }
        bool operator!= (const MemoryBuffer& o) const noexcept { return ! (*this == o); }

        //==========================================================================================
        // Message thread.
        std::string serialize() const
        {
            std::string s;
            char line[192];
            std::snprintf (line, sizeof (line), "UZMEM 1 %.17g %d\n", loopLength, count);
            s += line;
            for (int i = 0; i < count; ++i)
            {
                const auto& e = events[static_cast<size_t> (i)];
                std::snprintf (line, sizeof (line), "%.17g %d %d %d %.17g %.17g\n", e.position, (int) e.note,
                               (int) e.secondNote, (int) e.velocity, e.delayBeats, e.lengthBeats);
                s += line;
            }
            return s;
        }

        // Reads what serialize wrote into `dest`. Anything malformed or out of range: false,
        // with `error`, and `dest` is left alone.
        static bool parse (const std::string& text, MemoryBuffer& dest, std::string& error)
        {
            std::istringstream in (text);
            std::string magic;
            int version = 0, n = -1;
            double length = 0.0;
            if (! (in >> magic >> version >> length >> n) || magic != "UZMEM")
                return fail (error, "not a memory buffer");
            if (version != 1)
                return fail (error, "unknown version " + std::to_string (version));
            if (! std::isfinite (length) || ! (length > 0.0) || length > maxLengthBeats)
                return fail (error, "bad loop length");
            if (n < 0 || n > capacity)
                return fail (error, "bad event count");

            auto staged = std::make_unique<MemoryBuffer>();
            staged->loopLength = length;
            for (int i = 0; i < n; ++i)
            {
                MemoryEvent e;
                int note = 0, second = 0, velocity = 0;
                if (! (in >> e.position >> note >> second >> velocity >> e.delayBeats >> e.lengthBeats))
                    return fail (error, "event " + std::to_string (i) + " is incomplete");
                const bool ok = std::isfinite (e.position) && e.position >= 0.0 && e.position < length
                             && note >= 0 && note <= 127 && second >= -1 && second <= 127 && velocity >= 1 && velocity <= 127
                             && std::isfinite (e.delayBeats) && e.delayBeats >= 0.0 && e.delayBeats <= maxEventBeats
                             && std::isfinite (e.lengthBeats) && e.lengthBeats >= 0.0 && e.lengthBeats <= maxEventBeats;
                if (! ok)
                    return fail (error, "event " + std::to_string (i) + " is out of range");
                e.note = static_cast<int16_t> (note);
                e.secondNote = static_cast<int16_t> (second);
                e.velocity = static_cast<int16_t> (velocity);
                staged->insert (e);
            }
            std::string rest;
            if (in >> rest)
                return fail (error, "unexpected data after the events");
            dest.copyFrom (*staged);
            return true;
        }

    private:
        static bool fail (std::string& error, const std::string& what)
        {
            error = what;
            return false;
        }

        // Removes the events with from ≤ position < to.
        void erase (double from, double to) noexcept
        {
            const int a = lowerBound (from), b = lowerBound (to);
            if (b <= a)
                return;
            const int removed = b - a;
            for (int i = b; i < count; ++i)
                events[static_cast<size_t> (i - removed)] = events[static_cast<size_t> (i)];
            count -= removed;
        }

        std::array<MemoryEvent, capacity> events {};
        int count = 0;
        int dropped = 0;
        double loopLength = 16.0;
    };

    // A lock for the buffer between the audio thread (which only tries, briefly) and the message
    // thread (which holds it just long enough to copy the buffer).
    class SpinLock
    {
    public:
        bool tryLock() noexcept { return ! flag.test_and_set (std::memory_order_acquire); }

        // Audio thread: a bounded number of tries, never a wait.
        bool tryLock (int attempts) noexcept
        {
            for (int i = 0; i < attempts; ++i)
                if (tryLock())
                    return true;
            return false;
        }

        // Message thread: waits, yielding.
        void lock() noexcept
        {
            while (! tryLock())
                std::this_thread::yield();
        }

        void unlock() noexcept { flag.clear (std::memory_order_release); }

    private:
        std::atomic_flag flag = ATOMIC_FLAG_INIT;
    };
}
