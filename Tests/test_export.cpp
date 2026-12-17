// Phase 6 core tests (PLAN.md §3.5, §8): Export's offline renderer. N bars exactly in any meter;
// the notes on the grid; the same notes as the engine playing in real time with that seed; a new
// seed is a new variation; the buffer export is the buffer, looped, whatever Less says; every
// note inside the clip; the .mid round trip. Plain C++.
#include "TestUtil.h"
#include "FakeHost.h"
#include "core/engine/OfflineRenderer.h"
#include <map>
#include <random>
#include <set>
#include <tuple>

using namespace unztable;
using namespace testhost;
using testutil::check;

namespace
{
    struct Played { int64_t start, end; int pitch, velocity; };

    // The engine playing in real time from beat 0 at 48 kHz, as ticks (cut at `beats`).
    std::vector<Played> realTime (const Mood& mood, uint64_t seed, double beats, double bpm, int numerator, int denominator,
                                  const MemoryBuffer* buffer = nullptr)
    {
        Host h (seed);
        h.mood = mood;
        h.bpm = bpm;
        h.numerator = numerator;
        h.denominator = denominator;
        if (buffer != nullptr)
        {
            h.engine.restoreMemory (*buffer);
            h.mood.livMem = 1.0;
            h.mood.less = 0.0;
        }
        else
        {
            h.mood.livMem = 0.0;
        }
        h.run (beats, 333);
        h.setPlaying (false);
        h.block (64);
        const double ticksPerSample = 960.0 / h.spb();
        const int64_t endTick = std::llround (beats * 960.0);
        std::vector<Played> out;
        std::map<int, size_t> open;
        for (const auto& hit : h.hits)
        {
            const int key = hit.channel * 128 + hit.note;
            const int64_t tick = std::llround ((double) hit.sample * ticksPerSample);
            if (auto it = open.find (key); it != open.end())
            {
                out[it->second].end = tick;
                open.erase (it);
            }
            if (hit.on)
            {
                open[key] = out.size();
                out.push_back ({ tick, -1, hit.note, hit.velocity });
            }
        }
        std::vector<Played> kept;
        for (auto p : out)
            if (p.start < endTick)
            {
                p.end = std::clamp<int64_t> (p.end < 0 ? endTick : p.end, p.start + 1, endTick);
                kept.push_back (p);
            }
        std::stable_sort (kept.begin(), kept.end(), [] (const Played& a, const Played& b)
                          { return a.start != b.start ? a.start < b.start : a.pitch < b.pitch; });
        return kept;
    }

    bool same (const MidiSong& s, const std::vector<Played>& p)
    {
        if (s.notes.size() != p.size())
            return false;
        for (size_t i = 0; i < p.size(); ++i)
            if (s.notes[i].start != p[i].start || s.notes[i].end != p[i].end || s.notes[i].pitch != p[i].pitch
                || s.notes[i].velocity != p[i].velocity)
                return false;
        return true;
    }

    bool inside (const MidiSong& s)
    {
        for (const auto& n : s.notes)
            if (n.start < 0 || n.end <= n.start || n.end > s.lengthTicks)
                return false;
        return true;
    }

    // No note starts while the same pitch is still sounding.
    bool noOverlaps (const MidiSong& s)
    {
        std::map<int, int64_t> lastEnd;
        for (const auto& n : s.notes)
        {
            const int key = n.channel * 128 + n.pitch;
            if (auto it = lastEnd.find (key); it != lastEnd.end() && n.start < it->second)
                return false;
            lastEnd[key] = n.end;
        }
        return true;
    }

    Mood gridMood()
    {
        Mood m = singleSlotMood (1, 16);
        for (auto& n : m.notes)
            n = { -1, 0.0f };
        m.notes[0] = { 60, 100.0f };
        return m;
    }

    Mood randomMood (std::mt19937& rng)
    {
        std::uniform_real_distribution<double> u (0.0, 1.0);
        Mood m;
        for (auto& t : m.time)
        {
            t.numerator = 1 + (int) (u (rng) * 4);
            t.denominator = timeDenominators[(size_t) (u (rng) * (double) timeDenominators.size())];
            t.weight = (float) (u (rng) * 100.0);
        }
        m.ratio = 0.25 * std::pow (16.0, u (rng));
        for (auto& n : m.notes)
            n = { 36 + (int) (u (rng) * 60), (float) (u (rng) * 100.0) };
        m.bichordChance = u (rng);
        m.intervalA = -24 + (int) (u (rng) * 49);
        m.intervalB = -24 + (int) (u (rng) * 49);
        m.bichordSelection = u (rng);
        m.velocity = 1 + (int) (u (rng) * 127);
        m.velocityVariation = (int) (u (rng) * 127);
        m.less = u (rng) * 0.5;
        m.delay = u (rng);
        m.delayRandom = u (rng) < 0.5;
        m.delayDry = u (rng) < 0.5 ? DelayDry::Mute : DelayDry::Play;
        m.length = 0.01 + u (rng) * 0.99;
        m.lengthRandom = u (rng) < 0.5;
        return m;
    }
}

int main()
{
    std::cout << "== N bars ==\n";
    {
        ExportRequest r;
        r.bars = 8;
        const auto song = renderExport (gridMood(), r);
        bool onGrid = true;
        for (size_t i = 0; i < song.notes.size(); ++i)
            onGrid &= song.notes[i].start == (int64_t) i * 240 && song.notes[i].pitch == 60;
        check (song.notes.size() == 128 && onGrid, "8 bars of 1/16 on one note: 128 notes, every one on the grid (240 ticks apart)");
        check (song.lengthTicks == 8 * 3840 && inside (song), "the song ends at 8 bars exactly, every note inside it");
        check (song.ppq == 960 && song.bpm == 120.0 && song.numerator == 4 && song.denominator == 4, "960 ticks a quarter, the tempo and meter given");

        Mood slow = gridMood();
        slow.ratio = 2.0;
        check (renderExport (slow, r).notes.size() == 64, "Ratio 2 halves them (64)");

        bool lengths = true;
        for (const auto& [bars, num, den] : std::vector<std::tuple<int, int, int>> { { 1, 4, 4 }, { 7, 3, 4 }, { 32, 4, 4 }, { 5, 7, 8 }, { 3, 6, 8 } })
        {
            ExportRequest q;
            q.bars = bars;
            q.numerator = num;
            q.denominator = den;
            const auto s = renderExport (Mood(), q);
            lengths &= s.lengthTicks == std::llround (bars * num * 4.0 / den * 960.0) && inside (s) && ! s.notes.empty();
        }
        check (lengths, "1, 7, 32, 5 and 3 bars in 4/4, 3/4, 7/8 and 6/8: each exactly its length");

        ExportRequest tooMany;
        tooMany.bars = 99;
        ExportRequest none;
        none.bars = 0;
        check (renderExport (Mood(), tooMany).lengthTicks == 32 * 3840 && renderExport (Mood(), none).lengthTicks == 3840,
               "bars are kept to 1-32");
    }

    std::cout << "== a variation of the stream ==\n";
    {
        const Mood m;
        ExportRequest r;
        r.bars = 8;
        r.seed = 0x1234;
        const auto a = renderExport (m, r);
        const auto again = renderExport (m, r);
        r.seed = 0x5678;
        const auto b = renderExport (m, r);
        check (same (a, realTime (m, 0x1234, 32.0, 120.0, 4, 4)), "the default mood: the same notes as the engine playing in real time with that seed");
        check (same (again, realTime (m, 0x1234, 32.0, 120.0, 4, 4)) && a.notes.size() == again.notes.size(), "the same seed gives the same export");
        bool differs = a.notes.size() != b.notes.size();
        for (size_t i = 0; ! differs && i < a.notes.size(); ++i)
            differs = a.notes[i].start != b.notes[i].start || a.notes[i].pitch != b.notes[i].pitch;
        check (differs, "a new seed gives a new variation");

        Mood live = m;
        live.livMem = 0.7;   // treated as 0
        check (same (renderExport (live, r), realTime (m, 0x5678, 32.0, 120.0, 4, 4)), "Liv-Mem is treated as 0 (the live stream alone)");

        std::mt19937 rng (7);
        int equal = 0, bounded = 0;
        const int runs = 40;
        for (int i = 0; i < runs; ++i)
        {
            const Mood rm = randomMood (rng);
            ExportRequest q;
            q.bars = 1 + (int) (rng() % 8);
            q.seed = rng();
            q.bpm = 60.0 + (double) (rng() % 120);
            q.numerator = 2 + (int) (rng() % 6);
            q.denominator = rng() % 2 == 0 ? 4 : 8;
            const auto s = renderExport (rm, q);
            equal += same (s, realTime (rm, q.seed, q.beats(), q.bpm, q.numerator, q.denominator)) ? 1 : 0;
            bounded += inside (s) && noOverlaps (s) && s.lengthTicks == std::llround (q.beats() * 960.0) ? 1 : 0;
        }
        check (equal == runs, "40 random moods, tempos and meters: each export equals the engine in real time (" + std::to_string (equal) + ")");
        check (bounded == runs, "… every note inside the clip, none overlapping its own pitch, the length exact");
    }

    std::cout << "== the buffer ==\n";
    {
        // Record 2 bars of a busy mood, then export the buffer for 6.
        Mood m;
        m.bufferBars = 2;
        m.bichordChance = 0.3;
        m.delay = 0.3;
        m.delayRandom = true;
        m.lengthRandom = true;
        Host h (99);
        h.mood = m;
        h.run (13.0, 512);
        auto buffer = std::make_unique<MemoryBuffer>();
        h.engine.copyMemory (*buffer);

        ExportRequest r;
        r.bars = 6;
        r.buffer = buffer.get();
        r.seed = 1;
        const auto song = renderExport (m, r);
        const int64_t loop = 2 * 3840;
        std::vector<std::vector<std::tuple<int64_t, int64_t, int, int>>> passes (3);
        for (const auto& n : song.notes)
        {
            const auto pass = (size_t) (n.start / loop);
            // A note across a pass's end is cut only in the last pass.
            const int64_t end = n.end - (int64_t) pass * loop;
            passes[pass].emplace_back (n.start - (int64_t) pass * loop, std::min (end, loop), n.pitch, n.velocity);
        }
        check (buffer->size() > 10 && ! passes[0].empty() && passes[0] == passes[1] && passes[1] == passes[2],
               "6 bars of a 2-bar buffer: three identical passes (" + std::to_string (passes[0].size()) + " notes each)");
        check (same (song, realTime (m, 1, 24.0, 120.0, 4, 4, buffer.get())), "the same notes as the buffer playing at Liv-Mem 100%");

        Mood thin = m;
        thin.less = 0.6;
        ExportRequest other = r;
        other.seed = 12345;
        check (same (renderExport (thin, other), realTime (m, 1, 24.0, 120.0, 4, 4, buffer.get())),
               "the buffer whatever Less and the seed say: the buffer exactly");

        // Its notes are the buffer's events.
        std::multiset<std::pair<int64_t, int>> fromBuffer, fromSong;
        for (int i = 0; i < buffer->size(); ++i)
        {
            const auto& e = (*buffer)[i];
            if (e.delayBeats == 0.0)
                fromBuffer.insert ({ std::llround (e.position * 960.0), (int) e.note });
        }
        for (const auto& n : song.notes)
            if (n.start < loop)
                fromSong.insert ({ n.start, (int) n.pitch });
        bool contained = true;
        for (const auto& e : fromBuffer)
            contained &= fromSong.count (e) >= fromBuffer.count (e);
        check (contained, "every undelayed buffer event is a note at its position, with its pitch");

        auto empty = std::make_unique<MemoryBuffer>();
        r.buffer = empty.get();
        check (renderExport (m, r).notes.empty() && renderExport (m, r).lengthTicks == 6 * 3840, "an empty buffer exports an empty clip of the bars asked");
    }

    std::cout << "== .mid ==\n";
    {
        ExportRequest r;
        r.bars = 4;
        r.seed = 42;
        r.bpm = 97.0;
        r.numerator = 7;
        r.denominator = 8;
        r.name = "UnzTable 4 bars";
        Mood m;
        m.bichordChance = 0.5;
        m.velocityVariation = 40;
        auto song = renderExport (m, r);
        const auto bytes = writeMidiFile (song);
        MidiSong back;
        std::string error;
        const bool read = readMidiFile (bytes.data(), bytes.size(), back, error);
        bool equal = read && back.notes.size() == song.notes.size();
        for (size_t i = 0; equal && i < song.notes.size(); ++i)
            equal = back.notes[i].start == song.notes[i].start && back.notes[i].end == song.notes[i].end
                 && back.notes[i].pitch == song.notes[i].pitch && back.notes[i].velocity == song.notes[i].velocity;
        check (equal, "write then read: the same notes (" + std::to_string (song.notes.size()) + ")");
        check (read && back.lengthTicks == song.lengthTicks && back.numerator == 7 && back.denominator == 8
                   && std::abs (back.bpm - 97.0) < 0.01 && back.name == "UnzTable 4 bars",
               "… the same length (the end of track at 4 bars), meter, tempo and name");

        MidiSong silent;
        silent.lengthTicks = 3840;
        MidiSong silentBack;
        const auto silentBytes = writeMidiFile (silent);
        check (readMidiFile (silentBytes.data(), silentBytes.size(), silentBack, error) && silentBack.notes.empty() && silentBack.lengthTicks == 3840,
               "an empty clip still lasts its bars");
    }

    return testutil::finish ("test_export");
}
