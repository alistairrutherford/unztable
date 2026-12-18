// v1.1 core tests (PLAN.md §10, question 3): Re-sync. Off, the stream drifts off the bar at Ratio
// 1.06; every 1, 2 or 4 bars it lands on the downbeat (in 4/4 and 3/4), never just before it,
// whatever the block size; the notes drawn are the same as without it, in the same order; a
// Ratio change or Re-sync turned on in mid-gap still lands on the next downbeat; the note before
// a downbeat ends by it; Export renders it. Plain C++.
#include "TestUtil.h"
#include "FakeHost.h"
#include "core/engine/OfflineRenderer.h"
#include <set>

using namespace unztable;
using namespace testhost;
using testutil::check;

namespace
{
    constexpr double spb = 24000.0;   // samples a beat at 48 kHz, 120 bpm

    Mood drifting (int resyncBars)
    {
        Mood m = singleSlotMood (1, 8);
        m.time[1] = { 3, 16, 60.0f };
        m.time[2] = { 1, 12, 40.0f };
        m.ratio = 1.06;
        m.resyncBars = resyncBars;
        return m;
    }

    std::vector<Hit> play (const Mood& m, double beats, int block, int numerator = 4, uint64_t seed = 99)
    {
        Host h (seed);
        h.mood = m;
        h.numerator = numerator;
        h.run (beats, block);
        if (h.errors != 0)
            std::cout << "  host errors: " << h.errors << "\n";
        return h.ons();
    }

    // Downbeats (every `periodBeats`) in [0, beats) with an onset exactly on them.
    int onDownbeats (const std::vector<Hit>& ons, double periodBeats, double beats, int& total)
    {
        std::set<int64_t> at;
        for (const auto& h : ons)
            at.insert (h.sample);
        int n = 0;
        total = 0;
        for (double b = 0.0; b < beats - 1.0e-9; b += periodBeats, ++total)
            n += at.count ((int64_t) std::llround (b * spb)) ? 1 : 0;
        return n;
    }

    // Onsets that land less than 1/64 beat before a downbeat of the period.
    int justBefore (const std::vector<Hit>& ons, double periodBeats)
    {
        int n = 0;
        const auto period = (int64_t) std::llround (periodBeats * spb);
        const auto window = (int64_t) (spb / 64.0);
        for (const auto& h : ons)
        {
            const int64_t toNext = period - h.sample % period;
            if (toNext < window && toNext != period)
                ++n;
        }
        return n;
    }
}

int main()
{
    std::cout << "== off ==\n";
    {
        int total = 0;
        const int hit = onDownbeats (play (drifting (0), 64.0, 512), 4.0, 64.0, total);
        check (hit < total - 4, "Re-sync off at Ratio 1.06: only " + std::to_string (hit) + " of " + std::to_string (total) + " bars start with an onset (it drifts)");
    }

    std::cout << "== every N bars ==\n";
    for (int bars : { 1, 2, 4 })
    {
        int total = 0;
        const auto ons = play (drifting (bars), 64.0, 512);
        const int hit = onDownbeats (ons, 4.0 * bars, 64.0, total);
        check (hit == total && justBefore (ons, 4.0 * bars) == 0,
               "every " + std::to_string (bars) + " bar(s): an onset on each of the " + std::to_string (total) + " downbeats, none just before");
    }
    {
        int total = 0;
        const auto ons = play (drifting (2), 48.0, 512, 3);
        check (onDownbeats (ons, 6.0, 48.0, total) == total && justBefore (ons, 6.0) == 0, "in 3/4, every 2 bars = every 6 beats");
    }
    {
        // With 1/4 only at Ratio 1.06 the gap (1.06) passes the bar every time: 3 full gaps and
        // one cut to 0.82.
        Mood m = singleSlotMood (1, 4);
        m.ratio = 1.06;
        m.resyncBars = 1;
        const auto ons = play (m, 16.0, 256);
        bool ok = ons.size() == 16;
        for (size_t i = 0; ok && i < ons.size(); ++i)
        {
            const double inBar = std::fmod ((double) ons[i].sample / spb, 4.0);
            const double expect = (double) (i % 4) * 1.06;
            ok = std::abs (inBar - expect) < 1.0 / spb + 1e-9;
        }
        check (ok, "1/4 at 1.06x: 0, 1.06, 2.12, 3.18 in every bar (" + std::to_string (ons.size()) + " onsets in 4 bars)");
    }

    std::cout << "== the same draws ==\n";
    {
        const auto a = play (drifting (0), 64.0, 512), b = play (drifting (1), 64.0, 512);
        bool same = a.size() > 60 && b.size() > 60;
        for (size_t i = 0; same && i < 60; ++i)
            same = a[i].note == b[i].note && a[i].velocity == b[i].velocity;
        check (same, "the notes and velocities come in the same order with Re-sync on (" + std::to_string (a.size()) + " and " + std::to_string (b.size()) + " onsets)");
    }
    {
        const auto ref = play (drifting (2), 32.0, 512);
        bool same = true;
        for (int size : { 64, 333, 2048 })
            same = same && play (drifting (2), 32.0, size) == ref;
        check (same, "the same samples whatever the block size (64, 333, 512, 2048)");
    }

    std::cout << "== changes mid-gap ==\n";
    {
        Host h (5);
        h.mood = singleSlotMood (1, 2);
        h.mood.resyncBars = 1;
        h.mood.ratio = 1.0;
        h.beforeBlock = [] (Host& host)
        {
            const double beat = host.ppq();
            // Mid-gap, in bar 3: the remaining half-note gap stretched 4x, past the downbeat.
            host.mood.ratio = beat >= 9.0 ? 4.0 : 1.0;
        };
        h.run (24.0, 256);
        int total = 0;
        check (onDownbeats (h.ons(), 4.0, 24.0, total) == total && h.errors == 0,
               "Ratio 1 → 4 in mid-gap: every downbeat still has its onset");
    }
    {
        Host h (6);
        h.mood = drifting (0);
        h.beforeBlock = [] (Host& host) { host.mood.resyncBars = host.ppq() >= 21.3 ? 1 : 0; };
        h.run (40.0, 256);
        std::set<int64_t> at;
        for (const auto& o : h.ons())
            at.insert (o.sample);
        bool all = true;
        for (int bar = 6; bar < 10; ++bar)
            all = all && at.count ((int64_t) (bar * 4 * spb)) == 1;
        check (all && h.errors == 0, "turned on mid-bar: from the next downbeat on, every bar starts with an onset");
    }

    std::cout << "== lengths and Export ==\n";
    {
        Mood m = singleSlotMood (1, 4);
        m.ratio = 1.06;
        m.resyncBars = 1;
        m.notes[0] = { 60, 100.0f };
        for (size_t i = 1; i < m.notes.size(); ++i)
            m.notes[i] = { -1, 0.0f };
        Host h (8);
        h.mood = m;
        h.run (16.0, 512);
        bool endsByDownbeat = h.errors == 0;
        int64_t lastOn = -1;
        for (const auto& x : h.hits)
        {
            if (x.on)
                lastOn = x.sample;
            else if (lastOn >= 0)
            {
                const auto downbeat = ((lastOn / 96000) + 1) * 96000;
                endsByDownbeat = endsByDownbeat && x.sample <= downbeat;
            }
        }
        check (endsByDownbeat, "Length 100 %: the note before a downbeat ends by it (one pitch, no overlap errors)");
    }
    {
        ExportRequest r;
        r.bars = 8;
        r.seed = 42;
        const auto song = renderExport (drifting (1), r);
        std::set<int64_t> starts;
        for (const auto& n : song.notes)
            starts.insert (n.start);
        bool all = true;
        for (int bar = 0; bar < 8; ++bar)
            all = all && starts.count ((int64_t) bar * 4 * ExportRequest::ppq) == 1;
        check (all, "Export: 8 bars with a note on each downbeat");
    }

    return testutil::finish ("test_resync");
}
