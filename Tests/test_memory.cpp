// Phase 3 core tests (PLAN.md §3.4, §8): the memory buffer (order, erasing, capacity, the saved
// text), recording the last N bars like a tape, the frozen loop at Liv-Mem 100% (identical
// every pass), the live/buffer mix, Less on the buffer, freezing and unfreezing, Buffer Length
// changes, saving and restoring, the lock between threads, determinism with Liv-Mem moving, and
// a stuck-note fuzz. Plain C++.
#include "TestUtil.h"
#include "FakeHost.h"
#include <atomic>
#include <cmath>
#include <map>
#include <random>
#include <thread>
#include <vector>

using namespace unztable;
using namespace testhost;
using testutil::check;

namespace
{
    bool shareNear (uint64_t hits, uint64_t n, double p)
    {
        const double share = (double) hits / (double) n;
        return n > 0 && std::abs (share - p) <= 4.0 * std::sqrt (p * (1.0 - p) / (double) n) + 1.0e-12;
    }

    std::string pct (uint64_t hits, uint64_t n) { return std::to_string (100.0 * (double) hits / (double) n).substr (0, 5) + "%"; }

    MemoryEvent ev (double position, int note = 60, int second = -1, int velocity = 100, double delay = 0.0, double length = 0.25)
    {
        return { position, delay, length, (int16_t) note, (int16_t) second, (int16_t) velocity };
    }

    std::vector<double> positions (const MemoryBuffer& m)
    {
        std::vector<double> v;
        for (int i = 0; i < m.size(); ++i)
            v.push_back (m[i].position);
        return v;
    }

    // A note-on relative to the start of its loop pass.
    struct Rel
    {
        int64_t offset = 0;
        int note = 0, velocity = 0;
        bool on = true;
        bool operator== (const Rel& o) const { return offset == o.offset && note == o.note && velocity == o.velocity && on == o.on; }
    };

    // Each pass's events (ons, or ons and offs), relative to the pass start.
    std::map<int64_t, std::vector<Rel>> passes (const Host& h, double loopBeats, bool withOffs = false)
    {
        const auto passSamples = (int64_t) std::llround (loopBeats * h.spb());
        std::map<int64_t, std::vector<Rel>> m;
        for (const auto& hit : h.hits)
            if (hit.on || withOffs)
                m[hit.sample / passSamples].push_back ({ hit.sample % passSamples, hit.note, hit.velocity, hit.on });
        return m;
    }

    // The stream's onsets from beat 0 (a fresh engine with this seed and mood).
    std::vector<Onset> reference (uint64_t seed, const Mood& m, double untilBeat)
    {
        StreamGenerator g (seed);
        g.anchor (0.0, m.clampedRatio());
        std::vector<Onset> v;
        while (g.nextOnsetBeat() < untilBeat)
            v.push_back (g.step (m));
        return v;
    }

    MemoryEvent fromOnset (const Onset& o, double loopBeats)
    {
        return { o.beat - std::floor (o.beat / loopBeats) * loopBeats, o.delayBeats, o.lengthBeats, (int16_t) o.note,
                 (int16_t) o.secondNote, (int16_t) o.velocity };
    }

    // Buffer contents equal, positions within 1e-9 beat.
    bool sameEvents (const MemoryBuffer& m, std::vector<MemoryEvent> expected)
    {
        std::stable_sort (expected.begin(), expected.end(), [] (const auto& a, const auto& b) { return a.position < b.position; });
        if ((int) expected.size() != m.size())
            return false;
        for (int i = 0; i < m.size(); ++i)
        {
            const auto& a = m[i];
            const auto& b = expected[(size_t) i];
            if (std::abs (a.position - b.position) > 1.0e-9 || a.note != b.note || a.secondNote != b.secondNote
                || a.velocity != b.velocity || std::abs (a.delayBeats - b.delayBeats) > 1.0e-12
                || std::abs (a.lengthBeats - b.lengthBeats) > 1.0e-12)
                return false;
        }
        return true;
    }

    // Sets Liv-Mem / Buffer Length when the host reaches a beat (at a block start).
    struct Schedule
    {
        std::vector<std::pair<double, double>> livMem;    // (beat, value)
        std::vector<std::pair<double, int>> bars;

        void attach (Host& h)
        {
            h.beforeBlock = [this] (Host& host)
            {
                for (const auto& [beat, v] : livMem)
                    if (host.ppq() >= beat - 1.0e-9)
                        host.mood.livMem = v;
                for (const auto& [beat, v] : bars)
                    if (host.ppq() >= beat - 1.0e-9)
                        host.mood.bufferBars = v;
            };
        }
    };

    void everything (Mood& m)
    {
        m.bichordChance = 0.4;
        m.bichordSelection = 0.5;
        m.intervalB = -12;
        m.velocityVariation = 30;
        m.delay = 0.6;
        m.delayRandom = true;
        m.delayDry = DelayDry::Play;
        m.length = 0.7;
        m.lengthRandom = true;
    }
}

int main()
{
    std::cout << "== the buffer ==\n";
    {
        MemoryBuffer m;
        m.setLength (8.0);
        m.insert (ev (3.0, 63));
        m.insert (ev (1.0, 61));
        m.insert (ev (2.0, 62));
        m.insert (ev (1.0, 71));
        check (positions (m) == std::vector<double> { 1.0, 1.0, 2.0, 3.0 } && m[0].note == 61 && m[1].note == 71,
               "events stay in position order (equal positions in the order written)");

        MemoryBuffer w;
        w.setLength (8.0);
        for (double p : { 0.0, 0.5, 3.0, 7.0, 7.9 })
            w.insert (ev (p));
        w.eraseSpan (14.9, 17.0);   // positions 6.9 → 8 and 0 → 1
        check (positions (w) == std::vector<double> { 3.0 }, "erasing across the loop end wraps (beats 14.9-17 in an 8-beat loop)");
        w.insert (ev (1.0));
        w.eraseSpan (2.0, 2.0);
        w.eraseSpan (3.0, 3.0 + 1.0e-9);
        check (positions (w) == std::vector<double> { 1.0 }, "an empty span erases nothing; [3, 3+ε) erases the event at 3");
        w.eraseSpan (100.0, 108.0);
        check (w.empty(), "a span of a whole loop empties it");
        check (w.positionOf (-1.0) == 7.0 && w.positionOf (16.5) == 0.5 && w.positionOf (8.0) == 0.0, "beats fold into [0, length)");

        MemoryBuffer full;
        full.setLength (16.0);
        for (int i = 0; i <= MemoryBuffer::capacity; ++i)
            full.insert (ev (i * 16.0 / (MemoryBuffer::capacity + 1)));
        check (full.size() == MemoryBuffer::capacity && full.droppedCount() == 1, "4,096 events fit; the 4,097th is dropped");

        full.setLength (16.0);
        const int kept = full.size();
        full.setLength (8.0);
        check (kept == MemoryBuffer::capacity && full.empty() && full.length() == 8.0, "the same length keeps the events; a new one empties the buffer");

        std::cout << "== the saved text ==\n";
        MemoryBuffer a;
        a.setLength (32.0);
        std::mt19937 rnd (5);
        for (int i = 0; i < 300; ++i)
            a.insert (ev (std::uniform_real_distribution<double> (0.0, 32.0) (rnd), (int) (rnd() % 128), (int) (rnd() % 129) - 1,
                          1 + (int) (rnd() % 127), std::uniform_real_distribution<double> (0.0, 3.0) (rnd),
                          std::uniform_real_distribution<double> (0.0, 3.0) (rnd)));
        MemoryBuffer b;
        std::string error;
        check (MemoryBuffer::parse (a.serialize(), b, error) && b == a, "300 events round-trip exactly through the text");
        MemoryBuffer empty, e2;
        empty.setLength (4.0);
        e2.setLength (12.0);
        e2.insert (ev (1.0));
        check (MemoryBuffer::parse (empty.serialize(), e2, error) && e2 == empty, "an empty buffer round-trips too");

        const std::string good = a.serialize();
        const auto rejects = [&] (const std::string& text)
        {
            MemoryBuffer dest = a;
            std::string err;
            return ! MemoryBuffer::parse (text, dest, err) && ! err.empty() && dest == a;
        };
        const auto replaceFirstEvent = [&] (const std::string& line)
        {
            const auto nl = good.find ('\n');
            const auto nl2 = good.find ('\n', nl + 1);
            return good.substr (0, nl + 1) + line + good.substr (nl2);
        };
        check (rejects ("") && rejects ("garbage") && rejects ("UZMEM 2 32 0\n") && rejects ("UZMEM 1 -4 0\n")
                   && rejects ("UZMEM 1 nan 0\n") && rejects ("UZMEM 1 4 5000\n") && rejects ("UZMEM 1 4 2\n1 60 -1 100 0 0.25\n"),
               "a bad header, version, length or count is refused, leaving the buffer as it was");
        check (rejects (replaceFirstEvent ("1 128 -1 100 0 0.25")) && rejects (replaceFirstEvent ("1 60 -2 100 0 0.25"))
                   && rejects (replaceFirstEvent ("1 60 -1 0 0 0.25")) && rejects (replaceFirstEvent ("32 60 -1 100 0 0.25"))
                   && rejects (replaceFirstEvent ("-1 60 -1 100 0 0.25")) && rejects (replaceFirstEvent ("1 60 -1 100 nan 0.25"))
                   && rejects (replaceFirstEvent ("1 60 -1 100 0 999")) && rejects (good + "extra"),
               "an event out of range (note, bichord, velocity, position, NaN, length) or trailing data is refused");
    }

    std::cout << "== recording: the last N bars ==\n";
    {
        Host h (40);
        h.mood.bufferBars = 1;   // 4 beats
        h.mood.less = 0.5;
        h.mood.length = 0.5;
        h.mood.bichordChance = 0.3;
        h.run (10.0, 480);
        MemoryBuffer m;
        h.engine.copyMemory (m);
        std::vector<MemoryEvent> expected;
        for (const auto& o : reference (40, h.mood, 10.0))
            if (o.beat >= 6.0 && o.note >= 0)
                expected.push_back (fromOnset (o, 4.0));
        long sounded = 0;
        for (const auto& o : h.ons())
            sounded += (double) o.sample / h.spb() >= 6.0 ? 1 : 0;
        check (m.length() == 4.0 && sameEvents (m, expected), "after 10 beats a 1-bar buffer holds the onsets of beats 6-10 ("
                                                                  + std::to_string (m.size()) + " events)");
        check (m.size() > (int) sounded, "it keeps onsets Less muted (before Less): " + std::to_string (m.size()) + " stored, "
                                             + std::to_string (sounded) + " notes heard");
    }

    std::cout << "== Liv-Mem 100%: the frozen loop ==\n";
    {
        Host h (41);
        h.mood.bufferBars = 1;
        h.mood.length = 0.5;
        Schedule s;
        s.livMem = { { 8.0, 1.0 } };
        s.attach (h);
        h.run (8.0, 480);
        const auto liveBefore = h.engine.getStats().livePlayed;
        h.run (16.0, 480);
        const auto p = passes (h, 4.0);
        bool same = p.size() == 6 && ! p.at (1).empty();
        for (int64_t c = 2; same && c < 6; ++c)
            same = p.at (c) == p.at (1);
        check (same, "passes 3-6 (frozen) are pass 2 (the last recorded) note for note");
        check (h.engine.getStats().livePlayed == liveBefore && h.engine.onsets() > 40,
               "no live onset sounds at 100%, while the stream runs on underneath");
        bool tagged = true;
        int ons = 0;
        for (const auto& o : h.ons())
        {
            const bool frozen = (double) o.sample / h.spb() >= 8.0;
            tagged &= o.source == (frozen ? MidiEvent::buffer : MidiEvent::live);
            ++ons;
        }
        check (tagged && ons > 20, "every note-on says where it came from: live before the freeze, the buffer after (for the trace)");

        Host busy (42);
        busy.mood.bufferBars = 2;
        everything (busy.mood);
        Schedule s2;
        s2.livMem = { { 16.0, 1.0 } };
        s2.attach (busy);
        busy.run (56.0, 512);
        const auto bp = passes (busy, 8.0, true);
        bool busySame = bp.size() == 7 && bp.at (3).size() > 10;
        for (int64_t c = 4; busySame && c < 7; ++c)
            busySame = bp.at (c) == bp.at (3);
        check (busySame && busy.errors == 0, "with bichords, velocity, random delays (dry kept) and lengths: frozen passes 4-7 are identical, offs included");
    }

    std::cout << "== the mix ==\n";
    {
        for (const double L : { 0.5, 0.25 })
        {
            Host h (43);
            h.mood.bufferBars = 4;
            Schedule s;
            s.livMem = { { 16.0, L } };
            s.attach (h);
            h.run (16.0, 512);
            const auto before = h.engine.getStats();
            h.run (400.0, 512);
            const auto after = h.engine.getStats();
            const auto live = after.liveOnsets - before.liveOnsets, livePlayed = after.livePlayed - before.livePlayed;
            check (shareNear (livePlayed, live, 1.0 - L) && shareNear (after.bufferPlayed, after.bufferEvents, L),
                   "Liv-Mem " + std::to_string ((int) (L * 100)) + "%: " + pct (livePlayed, live) + " of live onsets and "
                       + pct (after.bufferPlayed, after.bufferEvents) + " of buffer events sound");
        }

        Host l (44);
        l.mood.bufferBars = 1;
        l.mood.less = 0.3;
        Schedule s;
        s.livMem = { { 4.0, 1.0 } };
        s.attach (l);
        l.run (200.0, 512);
        const auto st = l.engine.getStats();
        check (shareNear (st.bufferPlayed, st.bufferEvents, 0.7), "Less 30% thins the frozen loop: " + pct (st.bufferPlayed, st.bufferEvents) + " sound");
    }

    std::cout << "== freezing and unfreezing ==\n";
    {
        // Record beats 0-4 (a 1-bar loop), freeze for 4-10, record again 10-11: the buffer holds
        // beats 0-2 and 3-4 of the first recording and 10-11 at positions 2-3.
        Host h (45);
        h.mood.bufferBars = 1;
        h.mood.length = 0.5;
        Schedule s;
        s.livMem = { { 4.0, 1.0 }, { 10.0, 0.0 } };
        s.attach (h);
        h.run (11.0, 480);
        MemoryBuffer m;
        h.engine.copyMemory (m);
        std::vector<MemoryEvent> expected;
        for (const auto& o : reference (45, h.mood, 11.0))
            if (o.note >= 0 && ((o.beat < 2.0) || (o.beat >= 3.0 && o.beat < 4.0) || o.beat >= 10.0))
                expected.push_back (fromOnset (o, 4.0));
        check (sameEvents (m, expected), "recording resumes from where the playhead is; the rest of the loop keeps the frozen take");

        const auto p = passes (h, 4.0);
        std::vector<Rel> firstHalf;
        for (const auto& r : p.at (0))
            if (r.offset < (int64_t) std::llround (2.0 * h.spb()))
                firstHalf.push_back (r);
        std::vector<Rel> frozenStart;
        for (const auto& r : p.at (2))
            if (r.offset < (int64_t) std::llround (2.0 * h.spb()))
                frozenStart.push_back (r);
        check (p.at (1) == p.at (0) && frozenStart == firstHalf, "while frozen (beats 4-10) the loop replays the first take");
    }

    std::cout << "== Buffer Length ==\n";
    {
        Host h (46);
        h.mood.bufferBars = 2;
        h.mood.length = 0.5;
        Schedule s;
        s.livMem = { { 8.0, 1.0 } };
        s.bars = { { 16.0, 1 } };
        s.attach (h);
        h.run (32.0, 480);
        MemoryBuffer m;
        h.engine.copyMemory (m);
        std::vector<Rel> firstBar;
        const auto spb = h.spb();
        for (int i = 0; i < m.size(); ++i)
            if (m[i].position < 4.0)
                firstBar.push_back ({ (int64_t) std::floor (m[i].position * spb + BlockSpan::epsilon), m[i].note, m[i].velocity, true });
        const auto p = passes (h, 4.0);
        bool shorter = ! firstBar.empty() && m.length() == 8.0;
        for (int64_t c = 4; shorter && c < 8; ++c)
            shorter = p.at (c) == firstBar;
        check (shorter, "frozen, a shorter Buffer Length loops just the buffer's first bar (the buffer itself is kept)");

        Host g (52);
        g.mood.bufferBars = 1;
        g.mood.length = 0.5;
        Schedule s3;
        s3.livMem = { { 4.0, 1.0 } };
        s3.bars = { { 8.0, 4 } };
        s3.attach (g);
        g.run (24.0, 480);
        const auto gp = passes (g, 4.0);
        bool repeats = gp.size() == 6 && ! gp.at (0).empty();
        for (int64_t c = 1; repeats && c < 6; ++c)
            repeats = gp.at (c) == gp.at (0);
        check (repeats, "frozen, a longer Buffer Length repeats the 1-bar take every bar rather than leaving 3 bars silent");

        Host r (47);
        r.mood.bufferBars = 2;
        Schedule s2;
        s2.bars = { { 8.0, 1 } };
        s2.attach (r);
        r.run (8.0 + 0.5, 480);
        MemoryBuffer rm;
        r.engine.copyMemory (rm);
        bool onlyNew = rm.length() == 4.0 && ! rm.empty();
        for (int i = 0; i < rm.size(); ++i)
            onlyNew &= rm[i].position < 0.5 + 1.0e-9;
        check (onlyNew, "recording, a new Buffer Length starts the buffer afresh");
    }

    std::cout << "== saving and restoring ==\n";
    {
        Host a (48);
        a.mood.bufferBars = 4;
        a.mood.bichordChance = 0.5;
        a.mood.velocityVariation = 40;
        a.mood.length = 0.4;
        Schedule s;
        s.livMem = { { 16.0, 1.0 } };
        s.attach (a);
        a.run (16.0, 512);
        MemoryBuffer saved;
        a.engine.copyMemory (saved);
        a.run (16.0, 512);
        const std::string text = saved.serialize();

        Host b (999);   // another seed: only the buffer can make them agree
        b.mood = a.mood;
        b.mood.livMem = 1.0;
        MemoryBuffer loaded;
        std::string error;
        const bool parsed = MemoryBuffer::parse (text, loaded, error);
        b.engine.restoreMemory (loaded);
        b.relocate (16.0);
        b.run (16.0, 300);
        std::vector<Rel> fromA, fromB;
        const auto start = (int64_t) std::llround (16.0 * a.spb());
        for (const auto& o : a.ons())
            if (o.sample >= start)
                fromA.push_back ({ o.sample - start, o.note, o.velocity, true });
        for (const auto& o : b.ons())
            fromB.push_back ({ o.sample, o.note, o.velocity, true });
        check (parsed && ! fromA.empty() && fromA == fromB,
               "a buffer saved as text and restored into another instance plays the same frozen loop (" + std::to_string (fromA.size()) + " notes)");
    }

    std::cout << "== the lock, from another thread ==\n";
    {
        Host h (49);
        h.mood.bufferBars = 1;
        std::atomic<bool> done { false };
        std::atomic<int> copies { 0 }, bad { 0 };
        std::thread other ([&]
        {
            auto copy = std::make_unique<MemoryBuffer>();
            while (! done.load())
            {
                h.engine.copyMemory (*copy);
                for (int i = 1; i < copy->size(); ++i)
                    if ((*copy)[i - 1].position > (*copy)[i].position || (*copy)[i].position >= copy->length())
                        bad.fetch_add (1);
                if (copies.fetch_add (1) % 50 == 0)
                    h.engine.restoreMemory (*copy);
            }
        });
        Schedule s;
        s.livMem = { { 0.0, 0.0 }, { 20.0, 0.6 }, { 40.0, 0.0 }, { 60.0, 1.0 } };
        s.attach (h);
        h.run (80.0, 64);
        done = true;
        other.join();
        check (copies.load() > 100 && bad.load() == 0 && h.errors == 0,
               std::to_string (copies.load()) + " copies and restores while playing: every copy whole and in order, no event errors ("
                   + std::to_string (h.engine.memorySkipCount()) + " blocks left the buffer alone)");
    }

    std::cout << "== recording under contention ==\n";
    {
        // The same recording run, alone and with another thread copying the buffer non-stop:
        // blocks that can't have the buffer catch up later, so both end with the same buffer.
        const auto setUp = [] (Host& h)
        {
            h.mood = singleSlotMood (1, 32);
            h.mood.bufferBars = 2;
            h.mood.bichordChance = 0.3;
            h.mood.delay = 0.5;
            h.mood.delayRandom = true;
        };
        Host alone (51), busy (51);
        setUp (alone);
        setUp (busy);
        alone.run (30.0, 64);
        std::atomic<bool> done { false };
        std::thread copier ([&]
        {
            auto copy = std::make_unique<MemoryBuffer>();
            while (! done.load())
                busy.engine.copyMemory (*copy);
        });
        busy.run (30.0, 64);
        done = true;
        copier.join();
        auto a = std::make_unique<MemoryBuffer>(), b = std::make_unique<MemoryBuffer>();
        alone.engine.copyMemory (*a);
        busy.engine.copyMemory (*b);
        check (*a == *b && a->size() > 40 && busy.hits == alone.hits,
               "with a thread copying it non-stop (" + std::to_string (busy.engine.memorySkipCount())
                   + " blocks without the buffer) the recording and the output match a run alone (" + std::to_string (a->size()) + " events)");
    }

    std::cout << "== one note, one sample ==\n";
    {
        // Two note-ons for one note on one sample are one note, lasting the longer.
        NoteScheduler sch;
        BlockSpan span;
        span.playing = true;
        span.startPpq = 0.0;
        span.samplesPerBeat = 1000.0;
        span.sampleRate = 48000.0;
        span.numSamples = 4000;
        BlockEvents out;
        sch.noteOn (span, 1.0, 0, 60, 100, 1.5, out);
        sch.noteOn (span, 1.0, 0, 60, 90, 2.5, out);
        sch.noteOn (span, 1.0, 0, 64, 90, 1.25, out);
        sch.noteOn (span, 1.0, 0, 64, 80, 1.1, out);
        sch.emitDue (span, out);
        out.sortBySample();
        std::vector<std::string> got;
        for (const auto& e : out)
            got.push_back (std::to_string (e.sample) + (e.isNoteOn() ? " on " : " off ") + std::to_string (e.note()));
        check (got == std::vector<std::string> { "1000 on 60", "1000 on 64", "1250 off 64", "2500 off 60" },
               "two note-ons for one note on one sample make one note, ending at the later end");

        // In the next block, a note-on on the same sample index is a retrigger as before.
        BlockSpan next = span;
        next.startPpq = 4.0;
        BlockEvents out2;
        sch.noteOn (next, 5.0, 0, 60, 100, 6.0, out2);
        sch.noteOn (next, 5.5, 0, 60, 100, 6.0, out2);
        sch.emitDue (next, out2);
        out2.sortBySample();
        got.clear();
        for (const auto& e : out2)
            got.push_back (std::to_string (e.sample) + (e.isNoteOn() ? " on " : " off ") + std::to_string (e.note()));
        check (got == std::vector<std::string> { "1000 on 60", "1500 off 60", "1500 on 60", "2000 off 60" },
               "a note-on for a sounding note on a later sample still ends it first");
    }

    std::cout << "== determinism with Liv-Mem moving ==\n";
    {
        std::vector<Hit> first;
        bool same = true;
        int errors = 0;
        for (const int size : { 32, 64, 480, 1000 })
        {
            Host h (50);
            h.mood.bufferBars = 2;
            everything (h.mood);
            h.mood.less = 0.15;
            Schedule s;
            s.livMem = { { 8.0, 1.0 }, { 16.0, 0.5 }, { 24.0, 0.0 }, { 28.0, 0.7 } };
            s.attach (h);
            h.run (40.0, size);
            errors += h.errors;
            if (first.empty())
                first = h.hits;
            else
                same &= h.hits == first;
        }
        check (same && errors == 0 && first.size() > 200, "identical output at blocks of 32, 64, 480 and 1000 (" + std::to_string (first.size()) + " events)");
    }

    std::cout << "== stuck-note fuzz (with memory) ==\n";
    {
        std::mt19937 rnd (20261219);
        int errors = 0, left = 0;
        long events = 0;
        std::string firstError;
        auto saved = std::make_unique<MemoryBuffer>();
        for (int run = 0; run < 30; ++run)
        {
            Host h ((uint64_t) rnd());
            h.sampleRate = std::array<double, 3> { 44100.0, 48000.0, 96000.0 }[rnd() % 3];
            h.bpm = 60.0 + (double) (rnd() % 240);
            h.numerator = 2 + (int) (rnd() % 6);
            everything (h.mood);
            for (int b = 0; b < 1500; ++b)
            {
                const auto a = rnd() % 100;
                const auto unitRand = [&rnd] { return (double) (rnd() % 1001) / 1000.0; };
                if (a < 6) h.mood.livMem = std::array<double, 4> { 0.0, 0.0, 1.0, unitRand() }[rnd() % 4];
                else if (a < 8) h.mood.bufferBars = Mood::bufferBarChoices[rnd() % 5];
                else if (a < 9) h.engine.copyMemory (*saved);
                else if (a < 10) h.engine.restoreMemory (*saved);
                else if (a < 13) h.mood.less = unitRand();
                else if (a < 16) h.mood.delay = unitRand();
                else if (a < 18) h.mood.delayDry = h.mood.delayDry == DelayDry::Play ? DelayDry::Mute : DelayDry::Play;
                else if (a < 21) h.mood.length = unitRand();
                else if (a < 24) h.mood.ratio = 0.25 + unitRand() * 3.75;
                else if (a < 26) h.mood.bichordChance = unitRand();
                else if (a < 27) h.mood.channel = (int) (rnd() % 16);
                else if (a < 29 || (! h.playing && a < 45)) h.setPlaying (! h.playing);
                else if (a < 31) h.relocate ((double) (rnd() % 64) / 4.0);
                else if (a < 32) h.setTempo (60.0 + (double) (rnd() % 240));
                else if (a < 33) h.numerator = 2 + (int) (rnd() % 6);
                else if (a < 34) h.engine.requestReset();
                else if (a < 35) h.engine.requestReseed (rnd());
                else if (a < 36)
                {
                    // One or two pitches only: live, buffer and delayed notes collide on them.
                    const bool narrow = rnd() % 2 == 0;
                    for (size_t i = 0; i < h.mood.notes.size(); ++i)
                        h.mood.notes[i].weight = narrow ? (i < 2 ? 100.0f : 0.0f) : (i < 11 ? 100.0f : 0.0f);
                }
                h.block (1 + (int) (rnd() % 2048));
            }
            h.setPlaying (false);
            h.block (64);
            errors += h.errors;
            if (firstError.empty())
                firstError = h.firstError;
            events += (long) h.hits.size();
            left += h.numSounding() + h.engine.soundingCount();
        }
        check (errors == 0, "30 runs × 1,500 random blocks: no event errors" + (firstError.empty() ? std::string() : " (" + firstError + ")"));
        check (events > 5000, "the fuzz played " + std::to_string (events) + " events");
        check (left == 0, "every note ended after each run's final stop");
    }

    std::cout << "== collision fuzz: live, buffer and delayed notes on one grid ==\n";
    {
        // Ratio 1, values on a 1/16 grid, delays of 0 or a whole gap, two pitches, Liv-Mem
        // between 0 and 1: live onsets, buffer events and delayed notes keep landing on one
        // note and sample.
        std::mt19937 rnd (31337);
        int errors = 0, left = 0;
        long events = 0;
        std::string firstError;
        for (int run = 0; run < 20; ++run)
        {
            Host h ((uint64_t) rnd());
            h.mood = singleSlotMood (1, 16);
            h.mood.time[1] = { 1, 8, 50.0f };
            h.mood.bufferBars = 1;
            h.mood.bichordChance = 0.3;
            h.mood.intervalA = 12;
            for (size_t i = 0; i < h.mood.notes.size(); ++i)
                h.mood.notes[i] = { i < 2 ? 60 + 12 * (int) i : -1, i < 2 ? 100.0f : 0.0f };
            for (int b = 0; b < 1500; ++b)
            {
                const auto a = rnd() % 100;
                if (a < 8) h.mood.livMem = std::array<double, 4> { 0.0, 0.3, 0.5, 0.8 }[rnd() % 4];
                else if (a < 12) h.mood.delay = rnd() % 2 == 0 ? 0.0 : 1.0;
                else if (a < 14) h.mood.delayDry = h.mood.delayDry == DelayDry::Play ? DelayDry::Mute : DelayDry::Play;
                else if (a < 16) h.mood.length = std::array<double, 3> { 0.3, 1.0, 1.0 }[rnd() % 3];
                else if (a < 17) h.setPlaying (! h.playing);
                else if (a < 18 || ! h.playing) h.setPlaying (true);
                h.block (1 + (int) (rnd() % 1024));
            }
            h.setPlaying (false);
            h.block (64);
            errors += h.errors;
            if (firstError.empty())
                firstError = h.firstError;
            events += (long) h.hits.size();
            left += h.numSounding() + h.engine.soundingCount();
        }
        check (errors == 0 && left == 0 && events > 3000,
               "20 runs × 1,500 random blocks: no event errors, nothing left sounding (" + std::to_string (events) + " events)"
                   + (firstError.empty() ? std::string() : " (" + firstError + ")"));
    }

    return testutil::finish ("test_memory");
}
