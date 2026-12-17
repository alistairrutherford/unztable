// The engine's MIDI output for one block: short messages at sample offsets, in a fixed-capacity
// list (no allocation). Plain C++.
#pragma once

#include <array>
#include <cstdint>

namespace unztable
{
    struct MidiEvent
    {
        int sample = 0;
        uint8_t status = 0, data1 = 0, data2 = 0;
        uint8_t source = 0;   // a note-on's origin, for the editor's trace: 0 live, 1 the buffer

        int channel() const noexcept { return status & 0x0f; }
        int note() const noexcept { return data1; }
        int velocity() const noexcept { return data2; }
        bool isNoteOn() const noexcept { return (status & 0xf0) == 0x90 && data2 > 0; }
        bool isNoteOff() const noexcept { return (status & 0xf0) == 0x80 || ((status & 0xf0) == 0x90 && data2 == 0); }

        static constexpr uint8_t live = 0, buffer = 1;

        static MidiEvent noteOn (int sample, int channel, int note, int velocity, uint8_t source = live) noexcept
        {
            return { sample, static_cast<uint8_t> (0x90 | (channel & 0x0f)), static_cast<uint8_t> (note & 0x7f),
                     static_cast<uint8_t> (velocity < 1 ? 1 : (velocity > 127 ? 127 : velocity)), source };
        }

        static MidiEvent noteOff (int sample, int channel, int note) noexcept
        {
            return { sample, static_cast<uint8_t> (0x80 | (channel & 0x0f)), static_cast<uint8_t> (note & 0x7f), 0 };
        }
    };

    template <int Capacity>
    struct EventList
    {
        static constexpr int capacity = Capacity;
        std::array<MidiEvent, Capacity> events {};
        int count = 0;
        int dropped = 0;   // pushes refused because the list was full

        void clear() noexcept { count = 0; dropped = 0; }
        bool empty() const noexcept { return count == 0; }
        const MidiEvent* begin() const noexcept { return events.data(); }
        const MidiEvent* end() const noexcept { return events.data() + count; }
        const MidiEvent& operator[] (int i) const noexcept { return events[static_cast<size_t> (i)]; }

        bool push (const MidiEvent& e) noexcept
        {
            if (count >= Capacity)
            {
                ++dropped;
                return false;
            }
            events[static_cast<size_t> (count++)] = e;
            return true;
        }

        // Stable sort by sample. At the same sample, note-offs go before everything else (so a
        // note that ends and starts again on one sample reaches the instrument as off, on), in
        // channel and note order: the order doesn't then depend on which block an off fell due
        // in. Everything else keeps the order it was pushed in.
        void sortBySample() noexcept
        {
            const auto before = [] (const MidiEvent& a, const MidiEvent& b)
            {
                if (a.sample != b.sample)
                    return a.sample < b.sample;
                const bool aOff = a.isNoteOff(), bOff = b.isNoteOff();
                if (aOff != bOff)
                    return aOff;
                return aOff && (a.channel() * 128 + a.note()) < (b.channel() * 128 + b.note());
            };
            for (int i = 1; i < count; ++i)
            {
                const MidiEvent e = events[static_cast<size_t> (i)];
                int j = i;
                while (j > 0 && before (e, events[static_cast<size_t> (j - 1)]))
                {
                    events[static_cast<size_t> (j)] = events[static_cast<size_t> (j - 1)];
                    --j;
                }
                events[static_cast<size_t> (j)] = e;
            }
        }
    };

    using BlockEvents = EventList<1024>;
}
