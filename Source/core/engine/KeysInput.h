// Keys Input (PLAN.md §3.2): the held incoming notes as the note pool. Plain C++, no allocation.
//
//   - The pool is up to 4 notes, in the order they were pressed; a fifth replaces the oldest.
//   - Latch on (the default): releasing keys keeps the pool. The first key pressed when none
//     are held starts a new pool; keys pressed while others are held join it.
//   - Latch off: the pool is the (up to 4) newest keys held now; none held, an empty pool, and
//     the stream rests (open question 4: silence).
//   - Turning Latch on keeps what is held now; turning it off drops what is no longer held.
//
// applyTo puts the pool in a mood's Notes: slot i plays pool note i with slot i's weight, and
// the other slots are off. Notes are tracked by number, whatever their channel.
#pragma once

#include "Mood.h"
#include <algorithm>
#include <array>
#include <cstdint>

namespace unztable
{
    class KeysInput
    {
    public:
        static constexpr int maxPool = 4;
        static constexpr int maxHeld = 128;

        void noteOn (int note) noexcept
        {
            if (note < 0 || note > 127)
                return;
            if (latch && heldCount == 0)
                latchedCount = 0;
            if (! isHeld (note))
                held[static_cast<size_t> (heldCount++)] = static_cast<uint8_t> (note);
            if (latch)
                add (latched, latchedCount, note);
        }

        void noteOff (int note) noexcept
        {
            for (int i = 0; i < heldCount; ++i)
                if (held[static_cast<size_t> (i)] == note)
                {
                    for (int j = i + 1; j < heldCount; ++j)
                        held[static_cast<size_t> (j - 1)] = held[static_cast<size_t> (j)];
                    --heldCount;
                    return;
                }
        }

        // All notes off (CC 120 / 123): every key is released; a latched pool stays.
        void releaseAll() noexcept { heldCount = 0; }

        // Forgets everything, latched pool included.
        void clear() noexcept
        {
            heldCount = 0;
            latchedCount = 0;
        }

        void setLatch (bool on) noexcept
        {
            if (on == latch)
                return;
            latch = on;
            if (on)
            {
                // Keep what is held now.
                latchedCount = 0;
                for (int i = 0; i < heldCount; ++i)
                    add (latched, latchedCount, held[static_cast<size_t> (i)]);
            }
        }

        bool isLatched() const noexcept { return latch; }
        int heldNow() const noexcept { return heldCount; }

        int poolSize() const noexcept { return latch ? latchedCount : std::min (heldCount, maxPool); }

        int poolNote (int i) const noexcept
        {
            if (latch)
                return latched[static_cast<size_t> (i)];
            return held[static_cast<size_t> (heldCount - std::min (heldCount, maxPool) + i)];
        }

        void applyTo (Mood& m) const noexcept
        {
            const int n = poolSize();
            for (int i = 0; i < numNoteSlots; ++i)
            {
                auto& slot = m.notes[static_cast<size_t> (i)];
                if (i < n)
                    slot.note = poolNote (i);
                else
                    slot = { -1, 0.0f };
            }
        }

    private:
        bool isHeld (int note) const noexcept
        {
            for (int i = 0; i < heldCount; ++i)
                if (held[static_cast<size_t> (i)] == note)
                    return true;
            return false;
        }

        // Appends `note` to a pool unless it is there; a full pool drops its oldest.
        static void add (std::array<uint8_t, maxPool>& pool, int& count, int note) noexcept
        {
            for (int i = 0; i < count; ++i)
                if (pool[static_cast<size_t> (i)] == note)
                    return;
            if (count == maxPool)
            {
                for (int i = 1; i < maxPool; ++i)
                    pool[static_cast<size_t> (i - 1)] = pool[static_cast<size_t> (i)];
                --count;
            }
            pool[static_cast<size_t> (count++)] = static_cast<uint8_t> (note);
        }

        std::array<uint8_t, maxHeld> held {};
        int heldCount = 0;
        std::array<uint8_t, maxPool> latched {};
        int latchedCount = 0;
        bool latch = true;
    };
}
