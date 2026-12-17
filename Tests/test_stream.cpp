// Phase 1 core tests (PLAN.md §8): the random numbers, the weighted pick, the stream's time and
// pitch pools, Ratio, determinism across block sizes and sample rates, the transport (start
// mid-bar, loops, stop, hold) and a stuck-note fuzz. Plain C++.
#include "TestUtil.h"
#include "FakeHost.h"
#include <cmath>
#include <algorithm>
#include <functional>
#include <random>
#include <sstream>
#include <vector>

using namespace unztable;
using namespace testhost;
using testutil::check;

int main()
{
    std::cout << "== Pcg32 ==\n";
    {
        Pcg32 r;
        r.seed (42u, 54u);
        const uint32_t expected[] = { 0xa15c02b7, 0x7b47f409, 0xba1d3330, 0x83d2f293, 0xbfa4784b, 0xcbed606e };
        bool same = true;
        for (auto e : expected)
            same &= r.next() == e;
        check (same, "seed (42, 54) gives the PCG reference sequence");

        Pcg32 a, b;
        a.seed (7, 1);
        b.seed (7, 2);
        int equal = 0;
        for (int i = 0; i < 1000; ++i)
            equal += a.next() == b.next() ? 1 : 0;
        check (equal < 3, "two sequences of one seed differ");

        Pcg32 u;
        u.seed (1, 1);
        double lo = 1.0, hi = 0.0, sum = 0.0;
        for (int i = 0; i < 100000; ++i)
        {
            const double x = u.uniform();
            lo = std::min (lo, x);
            hi = std::max (hi, x);
            sum += x;
        }
        check (lo >= 0.0 && hi < 1.0 && std::abs (sum / 100000.0 - 0.5) < 0.005, "uniform () is in [0, 1) with mean 1/2");

        std::vector<long> counts (7, 0);
        for (int i = 0; i < 70000; ++i)
            ++counts[(size_t) u.below (7)];
        int df = 0;
        const double chi = chiSquare (counts, std::vector<double> (7, 1.0 / 7.0), 70000, df);
        check (chi < chiCritical (df) && u.below (0) == 0, "below (7) is uniform (chi-square " + std::to_string (chi) + ")");

        StreamRng s1 (99), s2 (99);
        s1[Draw::Pitch].next();
        s1[Draw::Pitch].next();
        check (s1[Draw::Time].next() == s2[Draw::Time].next(), "drawing from one site leaves the others alone");

        // The sites are uncorrelated: over 10,000 seeds × 50 draws, every pair's correlation is
        // within 5 standard errors (0.007) of 0. (Plain PCG increments from one state weren't.)
        double worst = 0.0;
        for (int siteA = 0; siteA < (int) Draw::count; ++siteA)
            for (int siteB = siteA + 1; siteB < (int) Draw::count; ++siteB)
            {
                double sx = 0, sy = 0, sxx = 0, syy = 0, sxy = 0, cnt = 0;
                for (uint64_t seed = 0; seed < 10000; ++seed)
                {
                    StreamRng sr (seed);
                    for (int i = 0; i < 50; ++i)
                    {
                        const double x = sr[(Draw) siteA].uniform(), y = sr[(Draw) siteB].uniform();
                        sx += x; sy += y; sxx += x * x; syy += y * y; sxy += x * y; cnt += 1.0;
                    }
                }
                const double c = (cnt * sxy - sx * sy) / std::sqrt ((cnt * sxx - sx * sx) * (cnt * syy - sy * sy));
                worst = std::max (worst, std::abs (c));
            }
        check (worst < 0.007, "the draw sites are uncorrelated (largest |r| " + std::to_string (worst).substr (0, 6) + ")");
    }

    std::cout << "== weightedPick ==\n";
    {
        const float none[] = { 0.0f, -1.0f, NAN };
        check (weightedPick (none, 3, 0.5) == -1, "no positive weight picks nothing");
        const float w[] = { 0.0f, 1.0f, 0.0f, 3.0f, 0.0f };
        check (weightedPick (w, 5, 0.0) == 1 && weightedPick (w, 5, 0.2499) == 1 && weightedPick (w, 5, 0.25) == 3
                   && weightedPick (w, 5, 0.9999999) == 3,
               "cumulative boundaries: [0, 1/4) → 1, [1/4, 1) → 3");
        Pcg32 r;
        std::vector<long> counts (5, 0);
        for (int i = 0; i < 40000; ++i)
            ++counts[(size_t) weightedPick (w, 5, r.uniform())];
        check (counts[0] == 0 && counts[2] == 0 && counts[4] == 0, "zero weights are never picked");
        int df = 0;
        const double chi = chiSquare (counts, { 0.0, 0.25, 0.0, 0.75, 0.0 }, 40000, df);
        check (chi < chiCritical (df), "the shares match the weights (chi-square " + std::to_string (chi) + ")");
    }

    std::cout << "== time and pitch pools (100,000 onsets) ==\n";
    {
        Mood m;   // the default mood: 5 rhythmic values, 11 notes
        m.notes[3].weight = 300.0f;   // G3 three times as likely
        m.notes[12] = { -1, 100.0f }; // an off slot with weight: never played
        StreamGenerator g (1234);
        g.anchor (0.0, 1.0);
        std::vector<long> timeCounts (numTimeSlots, 0), noteCounts (numNoteSlots, 0);
        bool gapsRight = true;
        const long n = 100000;
        for (long i = 0; i < n; ++i)
        {
            const Onset o = g.step (m);
            ++timeCounts[(size_t) o.timeSlot];
            ++noteCounts[(size_t) o.noteSlot];
            gapsRight &= std::abs (o.gapBeats - m.time[(size_t) o.timeSlot].beats()) < 1.0e-12
                         && o.note == m.notes[(size_t) o.noteSlot].note;
        }
        std::vector<double> timeShares, noteShares;
        double tt = 0.0, nt = 0.0;
        for (const auto& t : m.time) tt += t.weight;
        for (const auto& t : m.time) timeShares.push_back (t.weight / tt);
        for (const auto& s : m.notes) nt += s.isOn() ? s.weight : 0.0f;
        for (const auto& s : m.notes) noteShares.push_back (s.isOn() ? s.weight / nt : 0.0);
        int df = 0;
        const double chiTime = chiSquare (timeCounts, timeShares, n, df);
        check (chiTime < chiCritical (df), "rhythmic values follow their weights (chi-square " + std::to_string (chiTime) + ", df " + std::to_string (df) + ")");
        check (timeCounts[5] == 0 && timeCounts[6] == 0 && timeCounts[7] == 0, "zero-weight rhythmic values never occur");
        const double chiNotes = chiSquare (noteCounts, noteShares, n, df);
        check (chiNotes < chiCritical (df), "notes follow their weights (chi-square " + std::to_string (chiNotes) + ", df " + std::to_string (df) + ")");
        long offSlots = 0;
        for (int i = 11; i < numNoteSlots; ++i)
            offSlots += noteCounts[(size_t) i];
        check (offSlots == 0, "off note slots never play, even with weight");
        check (gapsRight, "each gap is 4 · num/den beats of its value, each note its slot's");

        TimeSlot tuplet { 5, 24, 1.0f };
        check (std::abs (tuplet.beats() - 20.0 / 24.0) < 1e-12 && std::abs (TimeSlot { 0, 16, 1.0f }.beats() - 0.25) < 1e-12
                   && std::abs (TimeSlot { 99, 4, 1.0f }.beats() - 16.0) < 1e-12,
               "5/24 is 5/6 beat; numerators clamp to 1-16");
    }

    std::cout << "== the pitch draws don't move the rhythm ==\n";
    {
        Mood a, b;
        for (auto& s : b.notes)
            s.weight = 0.0f;
        b.notes[0].weight = 1.0f;   // one note only
        StreamGenerator ga (5), gb (5);
        ga.anchor (0.0, 1.0);
        gb.anchor (0.0, 1.0);
        bool same = true;
        for (int i = 0; i < 5000; ++i)
            same &= ga.step (a).beat == gb.step (b).beat;
        check (same, "changing the note weights leaves every onset where it was");
    }

    std::cout << "== Ratio ==\n";
    {
        Mood m;
        StreamGenerator g1 (77), g2 (77), gh (77);
        g1.anchor (0.0, 1.0);
        g2.anchor (0.0, 2.0);
        gh.anchor (0.0, 0.5);
        bool doubled = true, halved = true;
        for (int i = 0; i < 2000; ++i)
        {
            const Onset a = g1.step (m), b = g2.step (m), c = gh.step (m);
            doubled &= std::abs (b.beat - 2.0 * a.beat) < 1.0e-9 && b.timeSlot == a.timeSlot;
            halved &= std::abs (c.beat - 0.5 * a.beat) < 1.0e-9;
        }
        check (doubled, "Ratio 2 doubles every gap");
        check (halved, "Ratio 0.5 halves every gap");

        Mood r;
        r.ratio = 99.0;
        check (r.clampedRatio() == 4.0 && Mood { }.clampedRatio() == 1.0, "Ratio clamps to 0.25-4");
        r.ratio = NAN;
        check (r.clampedRatio() == 1.0, "a NaN Ratio is 1");

        // A change mid-gap, at a block boundary: the rest of the gap is rescaled; nothing lost or
        // repeated.
        Host ref (31), changed (31);
        ref.run (16.0, 512);
        const int changeBlock = 40;   // 40 · 512 samples = 0.853 beats
        changed.beforeBlock = [] (Host& h) { if (h.blockIndex == changeBlock) h.mood.ratio = 2.0; };
        changed.run (24.0, 512);
        const double spb = ref.spb();
        const auto beatOf = [spb] (const Hit& h) { return (double) h.sample / spb; };
        const double changeBeat = changeBlock * 512 / spb;
        const auto a = ref.ons(), b = changed.ons();
        size_t firstAfter = 0;
        while (firstAfter < a.size() && beatOf (a[firstAfter]) < changeBeat)
            ++firstAfter;
        bool before = b.size() > firstAfter;
        for (size_t i = 0; before && i < firstAfter; ++i)
            before = a[i] == b[i];
        check (before, "the onsets before the change are unchanged");
        bool notes = true;
        const size_t common = std::min (a.size(), b.size());
        for (size_t i = 0; i < common; ++i)
            notes &= a[i].note == b[i].note;
        check (notes && common > firstAfter + 20, "the same notes in the same order after it (none lost or repeated)");
        const double expected = changeBeat + (beatOf (a[firstAfter]) - changeBeat) * 2.0;
        check (std::abs (beatOf (b[firstAfter]) - expected) * spb < 1.5,
               "the first onset after it: the rest of its gap doubled");
        bool gaps = true;
        for (size_t i = firstAfter + 1; i < common; ++i)
            gaps &= std::abs ((double) (b[i].sample - b[i - 1].sample) - 2.0 * (double) (a[i].sample - a[i - 1].sample)) <= 2.0;
        check (gaps, "every later gap is doubled (within 2 samples)");
        check (ref.errors == 0 && changed.errors == 0, "no event errors" + (changed.firstError.empty() ? std::string() : ": " + changed.firstError));
    }

    std::cout << "== determinism ==\n";
    {
        for (const double rate : { 44100.0, 48000.0, 96000.0 })
        {
            std::vector<Hit> first;
            bool same = true;
            int errors = 0;
            for (const int size : { 32, 64, 441, 512, 1000, 2048 })
            {
                Host h (2024);
                h.sampleRate = rate;
                h.bpm = 133.0;
                h.mood.ratio = 0.73;
                h.mood.time[5].weight = 40.0f;   // 1/32
                h.mood.time[6] = { 5, 24, 25.0f };
                h.run (64.0, size);
                errors += h.errors;
                if (first.empty())
                    first = h.hits;
                else
                    same &= h.hits == first;
            }
            check (same && first.size() > 200 && errors == 0,
                   "at " + std::to_string ((int) rate) + " Hz: identical output at blocks of 32, 64, 441, 512, 1000, 2048 ("
                       + std::to_string (first.size()) + " events)");
        }

        Host h44 (8), h96 (8);
        h44.sampleRate = 44100.0;
        h96.sampleRate = 96000.0;
        h44.run (32.0, 512);
        h96.run (32.0, 512);
        bool sameBeats = h44.hits.size() == h96.hits.size();
        for (size_t i = 0; sameBeats && i < h44.hits.size(); ++i)
            sameBeats = h44.hits[i].note == h96.hits[i].note && h44.hits[i].on == h96.hits[i].on
                        && std::abs ((double) h44.hits[i].sample / h44.spb() - (double) h96.hits[i].sample / h96.spb()) < 1.5 / h44.spb();
        check (sameBeats, "44.1 and 96 kHz give the same notes at the same beats (within a sample)");

        Host s1 (1), s2 (2);
        s1.run (8.0, 512);
        s2.run (8.0, 512);
        check (s1.hits != s2.hits, "another seed gives another stream");

        // A reseed at block 100 restarts the stream from that block's bar with the seed's
        // sequence: the same notes as a fresh instance started at that block's position.
        Host r (1);
        r.beforeBlock = [] (Host& h) { if (h.blockIndex == 100) h.engine.requestReseed (1); };
        r.run (16.0, 512);
        const int64_t at = 100 * 512;
        std::vector<Hit> afterReseed;
        for (const auto& o : r.ons())
            if (o.block >= 100)
                afterReseed.push_back ({ o.sample - at, o.channel, o.note, o.velocity, true });
        Host fresh (1);
        fresh.relocate ((double) at / fresh.spb());
        fresh.run (16.0 - (double) at / fresh.spb(), 512);
        check (! afterReseed.empty() && afterReseed == fresh.ons() && r.errors == 0 && r.engine.getSeed() == 1,
               "requestReseed restarts the stream: from then on, as a fresh instance started there");
    }

    std::cout << "== transport ==\n";
    {
        // Starting mid-bar plays what the stream would have played from the bar.
        Host from0 (55), mid (55), midNoBar (55);
        from0.run (16.0, 512);
        mid.relocate (2.5);
        mid.run (13.5, 256);
        midNoBar.reportBarStart = false;
        midNoBar.relocate (2.5);
        midNoBar.run (13.5, 700);
        const int64_t offset = (int64_t) std::llround (2.5 * from0.spb());
        std::vector<Hit> expected;
        for (const auto& o : from0.ons())
            if (o.sample >= offset)
                expected.push_back ({ o.sample - offset, o.channel, o.note, o.velocity, true });
        check (mid.ons() == expected && ! expected.empty(), "starting at 2.5 plays the bar's stream from 2.5 on");
        check (midNoBar.ons() == expected, "…also when the host doesn't report the bar start");

        // Stop: every note ends at sample 0 of the first stopped block; then silence.
        Host s (3);
        s.mood.length = 1.0;
        s.run (3.3, 512);
        const int soundingBefore = s.numSounding();
        const size_t hitsBefore = s.hits.size();
        s.setPlaying (false);
        s.block (512);
        bool allAtZero = true;
        for (size_t i = hitsBefore; i < s.hits.size(); ++i)
            allAtZero &= ! s.hits[i].on && s.hits[i].sample == s.pos - 512;
        check (soundingBefore > 0 && s.numSounding() == 0 && allAtZero, "stopping ends every sounding note at sample 0");
        const size_t afterStop = s.hits.size();
        for (int i = 0; i < 20; ++i)
            s.block (512);
        check (s.hits.size() == afterStop, "nothing plays while stopped");

        // Restart after a relocation while stopped: anchors at that bar.
        s.relocate (6.3);
        s.setPlaying (true);
        const int64_t restartAt = s.pos;
        s.run (4.0, 512);
        bool laterThanStart = true;
        for (size_t i = afterStop; i < s.hits.size(); ++i)
            laterThanStart &= s.hits[i].sample >= restartAt;
        check (s.hits.size() > afterStop && laterThanStart && s.errors == 0, "restarting at 6.3 plays on from there");

        // A loop: each wrap ends every note at sample 0 and the stream plays on (not repeating).
        Host l (9);
        l.looping = true;
        l.loopStart = 0.0;
        l.loopEnd = 4.0;
        std::vector<int> wrapBlocks;
        l.beforeBlock = [&wrapBlocks] (Host& h) { if (h.ppq() >= h.loopEnd) wrapBlocks.push_back (h.blockIndex); };
        l.run (20.0, 500);
        bool wrapsClean = wrapBlocks.size() >= 4;
        std::vector<std::vector<int>> passes (wrapBlocks.size() + 1);
        for (const auto& hit : l.hits)
        {
            const auto pass = (size_t) (std::upper_bound (wrapBlocks.begin(), wrapBlocks.end(), hit.block) - wrapBlocks.begin());
            if (hit.on)
                passes[pass].push_back (hit.note);
        }
        // Each wrap block ends every sounding note at its first sample, before anything starts.
        for (const int wb : wrapBlocks)
        {
            bool offsFirst = true, seenOn = false;
            for (const auto& hit : l.hits)
                if (hit.block == wb)
                {
                    seenOn |= hit.on;
                    offsFirst &= hit.on || ! seenOn;
                }
            wrapsClean &= offsFirst;
        }
        for (size_t p = 0; p + 1 < passes.size(); ++p)
            wrapsClean &= ! passes[p].empty();
        check (wrapsClean && l.errors == 0, "a 4-beat loop wraps " + std::to_string (wrapBlocks.size()) + " times, with notes every pass and no event errors");
        check (passes.size() >= 3 && passes[0] != passes[1], "the second pass isn't a repeat of the first");

        // A hold: no rhythmic value with weight, then one again.
        Host hold (4);
        for (auto& t : hold.mood.time)
            t.weight = 0.0f;
        hold.run (4.0, 512);
        check (hold.hits.empty(), "with no rhythmic value weighted, nothing plays");
        hold.mood.time[0].weight = 1.0f;
        const int64_t resumeAt = hold.pos;
        hold.run (1.0, 512);
        check (! hold.hits.empty() && hold.hits.front().on && hold.hits.front().sample == resumeAt,
               "weighting one again resumes at the next block's first sample");

        // Rests: no note weighted; the rhythm goes on silently.
        Host rest (4);
        for (auto& n : rest.mood.notes)
            n.weight = 0.0f;
        rest.run (4.0, 512);
        check (rest.hits.empty() && rest.engine.onsets() > 4, "with no note weighted, onsets are rests");

        // Retrigger: one note, full length, back to back: off then on at the same sample.
        Host re (6);
        re.mood = singleSlotMood (1, 16);
        for (auto& n : re.mood.notes)
            n.weight = 0.0f;
        re.mood.notes[0].weight = 1.0f;
        re.run (2.0, 333);
        bool pairs = re.errors == 0 && re.hits.size() >= 15;
        for (size_t i = 1; pairs && i + 1 < re.hits.size(); i += 2)
            pairs = ! re.hits[i].on && re.hits[i + 1].on && re.hits[i].sample == re.hits[i + 1].sample;
        check (pairs, "the same note back to back goes off, on, on the same sample");
        check (re.hits.size() >= 2 && re.hits[1].sample - re.hits[0].sample == (int64_t) std::llround (0.25 * re.spb()),
               "1/16 at 120 bpm, 48 kHz is 6,000 samples");

        // A tempo change: ppq keeps its place; the next onset lands on its beat at the new tempo.
        Host t (12);
        t.mood = singleSlotMood (1, 4);
        t.run (2.0, 480);
        t.setTempo (90.0);
        const int64_t changeAt = t.pos;
        t.run (2.0, 480);
        const auto ons = t.ons();
        bool onBeats = ons.size() == 4;
        if (onBeats)
            onBeats = ons[2].sample == changeAt && ons[3].sample - ons[2].sample == (int64_t) std::llround (48000.0 * 60.0 / 90.0);
        check (onBeats, "after a tempo change, quarter notes are a 90 bpm beat apart");
    }

    std::cout << "== stuck-note fuzz ==\n";
    {
        std::mt19937 rnd (20261217);
        int errors = 0;
        std::string firstError;
        long events = 0;
        int leftSounding = 0;
        for (int run = 0; run < 40; ++run)
        {
            Host h ((uint64_t) rnd());
            h.sampleRate = std::array<double, 4> { 44100.0, 48000.0, 88200.0, 96000.0 }[rnd() % 4];
            h.bpm = 60.0 + (double) (rnd() % 240);
            h.numerator = 1 + (int) (rnd() % 7);
            h.denominator = std::array<int, 3> { 4, 8, 16 }[rnd() % 3];
            for (int b = 0; b < 1500; ++b)
            {
                const auto action = rnd() % 100;
                if (action < 6)
                    h.mood.ratio = 0.25 + (double) (rnd() % 1000) / 1000.0 * 3.75;
                else if (action < 10)
                {
                    // Mostly short values (as moods use), now and then anything up to 16/1.
                    const bool any = rnd() % 10 == 0;
                    const int num = any ? 1 + (int) (rnd() % 16) : 1 + (int) (rnd() % 3);
                    const int den = any ? timeDenominators[rnd() % timeDenominators.size()] : timeDenominators[6 + rnd() % 6];
                    h.mood.time[rnd() % numTimeSlots] = { num, den, (float) (rnd() % 3) * 50.0f };
                }
                else if (action < 14)
                    h.mood.notes[rnd() % numNoteSlots] = { (int) (rnd() % 140) - 6, (float) (rnd() % 3) * 50.0f };
                else if (action < 16)
                    h.mood.length = (double) (rnd() % 101) / 100.0;
                else if (action < 18)
                    h.mood.channel = (int) (rnd() % 16);
                else if (action < 19 || (! h.playing && action < 40))
                    h.setPlaying (! h.playing);
                else if (action < 22)
                    h.relocate ((double) (rnd() % 64) / 4.0);
                else if (action < 23)
                    h.setTempo (40.0 + (double) (rnd() % 260));
                else if (action < 24)
                    h.engine.requestReset();
                else if (action < 25)
                    h.engine.requestReseed (rnd());
                else if (action < 26)
                    for (auto& t : h.mood.time)
                        t.weight = 0.0f;
                h.block (1 + (int) (rnd() % 2048));
            }
            h.setPlaying (false);
            h.block (64);
            errors += h.errors;
            if (firstError.empty())
                firstError = h.firstError;
            events += (long) h.hits.size();
            leftSounding += h.numSounding() + h.engine.soundingCount();
        }
        check (errors == 0, "40 runs × 1,500 random blocks: no event errors" + (firstError.empty() ? std::string() : " (" + firstError + ")"));
        check (events > 5000, "the fuzz played " + std::to_string (events) + " events");
        check (leftSounding == 0, "every note ended after each run's final stop (" + std::to_string (leftSounding) + " left sounding)");
    }

    return testutil::finish ("test_stream");
}
