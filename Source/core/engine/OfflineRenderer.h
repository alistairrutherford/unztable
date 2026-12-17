// Export's renderer (PLAN.md §3.5): N bars of the stream, offline, as a MIDI song. The same
// StreamEngine the plug-in plays, run from beat 0 (a bar line) at the host's tempo and meter
// with its own seed, so an export is a new variation that obeys the mood exactly as playing
// would. Plain C++; it allocates (the song, the engine), so message thread only.
//
//   live    Liv-Mem treated as 0: the live stream alone
//   buffer  the memory buffer given, frozen at 100% and without Less: the buffer exactly, looped
//           to N bars (as it plays at Liv-Mem 100%, loop length min(Buffer Length, its own))
//
// Notes still sounding at the end are cut there, and the song ends at N bars exactly (Live sizes
// a dropped clip to the end of track).
#pragma once

#include "../midiio/MidiFile.h"
#include "MemoryBuffer.h"
#include "Mood.h"
#include "StreamEngine.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

namespace unztable
{
    struct ExportRequest
    {
        static constexpr int minBars = 1, maxBars = 32;
        static constexpr int ppq = 960;
        static constexpr double sampleRate = 48000.0;   // the engine's clock; notes land on ticks
        static constexpr int blockSize = 512;

        int bars = 4;
        uint64_t seed = StreamGenerator::defaultSeed;
        double bpm = 120.0;
        int numerator = 4, denominator = 4;
        const MemoryBuffer* buffer = nullptr;            // non-null: export the buffer
        std::string name;

        double barBeats() const noexcept { return numerator > 0 && denominator > 0 ? numerator * 4.0 / denominator : 4.0; }
        double beats() const noexcept { return std::clamp (bars, minBars, maxBars) * barBeats(); }
    };

    inline MidiSong renderExport (Mood mood, const ExportRequest& request)
    {
        MidiSong song;
        song.ppq = ExportRequest::ppq;
        song.bpm = request.bpm > 0.0 ? request.bpm : 120.0;
        song.numerator = request.numerator > 0 ? request.numerator : 4;
        song.denominator = request.denominator > 0 ? request.denominator : 4;
        song.name = request.name;

        auto engine = std::make_unique<StreamEngine> (request.seed);
        if (request.buffer != nullptr)
        {
            engine->restoreMemory (*request.buffer);
            mood.livMem = 1.0;
            mood.less = 0.0;
        }
        else
        {
            mood.livMem = 0.0;
        }

        Transport t;
        t.sampleRate = ExportRequest::sampleRate;
        t.bpm = song.bpm;
        t.numerator = song.numerator;
        t.denominator = song.denominator;
        t.hasBarStart = true;
        const double spb = t.samplesPerBeat();
        const double beats = request.beats();
        const int64_t totalSamples = std::llround (beats * spb);
        const int64_t endTick = std::llround (beats * song.ppq);
        const auto tickOf = [&] (int64_t sample) { return std::llround ((double) sample * song.ppq / spb); };

        std::vector<int> open (16 * 128, -1);   // (channel, note) → its note in song.notes
        auto events = std::make_unique<BlockEvents>();
        const auto collect = [&] (int64_t blockStart)
        {
            for (const auto& e : *events)
            {
                if (! e.isNoteOn() && ! e.isNoteOff())
                    continue;
                const size_t key = (size_t) (e.channel() * 128 + e.note());
                const int64_t tick = tickOf (blockStart + e.sample);
                if (open[key] >= 0)
                {
                    song.notes[(size_t) open[key]].end = tick;
                    open[key] = -1;
                }
                if (e.isNoteOn())
                {
                    open[key] = (int) song.notes.size();
                    song.notes.push_back ({ tick, -1, (uint8_t) e.note(), (uint8_t) e.velocity(), (uint8_t) e.channel() });
                }
            }
        };

        for (int64_t pos = 0; pos < totalSamples;)
        {
            const int n = (int) std::min<int64_t> (ExportRequest::blockSize, totalSamples - pos);
            t.playing = true;
            t.ppq = (double) pos / spb;
            t.barStartPpq = std::floor (t.ppq / t.barLength() + 1.0e-9) * t.barLength();
            engine->process (t, n, mood, *events);
            collect (pos);
            pos += n;
        }
        // Stop: every note still sounding ends at the end.
        t.playing = false;
        t.ppq = beats;
        engine->process (t, ExportRequest::blockSize, mood, *events);
        collect (totalSamples);

        std::vector<MidiNote> kept;
        kept.reserve (song.notes.size());
        for (auto n : song.notes)
        {
            if (n.start >= endTick)
                continue;
            n.end = std::clamp<int64_t> (n.end < 0 ? endTick : n.end, n.start + 1, endTick);
            kept.push_back (n);
        }
        std::stable_sort (kept.begin(), kept.end(), [] (const MidiNote& a, const MidiNote& b)
        {
            return a.start != b.start ? a.start < b.start : a.pitch < b.pitch;
        });
        song.notes = std::move (kept);
        song.lengthTicks = endTick;
        return song;
    }
}
