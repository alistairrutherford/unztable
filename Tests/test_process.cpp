// Phase 2 core tests (PLAN.md §3.3, §8): Bichords, velocity variation, Less, Delay (fixed,
// random, dry note kept), Length (fixed, random, the 5 ms floor), that none of them moves the
// rhythm or the notes, determinism with everything on, a mid-bar start with delays, and a
// stuck-note fuzz over every parameter. Plain C++.
#include "TestUtil.h"
#include "FakeHost.h"
#include <cmath>
#include <map>
#include <random>
#include <set>
#include <vector>

using namespace unztable;
using namespace testhost;
using testutil::check;

namespace
{
    // |share − p| within 4 standard errors.
    bool shareNear (long hits, long n, double p)
    {
        const double share = (double) hits / (double) n;
        return std::abs (share - p) <= 4.0 * std::sqrt (p * (1.0 - p) / (double) n) + 1.0e-12;
    }

    std::string pct (long hits, long n) { return std::to_string (100.0 * (double) hits / (double) n).substr (0, 5) + "%"; }

    // The onsets a fresh engine (started at beat 0) plays: the same generator, stepped.
    std::vector<Onset> referenceOnsets (uint64_t seed, const Mood& m, int count)
    {
        StreamGenerator g (seed);
        g.anchor (0.0, m.clampedRatio());
        std::vector<Onset> v;
        for (int i = 0; i < count; ++i)
            v.push_back (g.step (m));
        return v;
    }

    int64_t sampleOf (double beat, double spb) { return (int64_t) std::floor (beat * spb + BlockSpan::epsilon); }

    // Notes played, with their note-on and note-off samples (an unfinished note has off = -1).
    struct Played
    {
        int note = 0, velocity = 0;
        int64_t on = 0, off = -1;
    };

    std::vector<Played> played (const Host& h)
    {
        std::vector<Played> v;
        std::map<int, size_t> open;
        for (const auto& hit : h.hits)
        {
            const int k = hit.channel * 128 + hit.note;
            if (hit.on)
            {
                open[k] = v.size();
                v.push_back ({ hit.note, hit.velocity, hit.sample, -1 });
            }
            else if (open.count (k) != 0)
            {
                v[open[k]].off = hit.sample;
                open.erase (k);
            }
        }
        return v;
    }

    // Note-ons grouped by sample.
    std::map<int64_t, std::vector<Hit>> onsBySample (const Host& h)
    {
        std::map<int64_t, std::vector<Hit>> m;
        for (const auto& o : h.ons())
            m[o.sample].push_back (o);
        return m;
    }

    Mood oneNoteMood (int note)
    {
        Mood m;
        for (auto& n : m.notes)
            n = { -1, 0.0f };
        m.notes[0] = { note, 100.0f };
        return m;
    }
}

int main()
{
    const long n = 100000;

    std::cout << "== Bichords ==\n";
    {
        Mood m;
        m.bichordChance = 0.3;
        m.bichordSelection = 0.25;
        m.intervalA = 7;
        m.intervalB = 12;
        StreamGenerator g (11);
        g.anchor (0.0, 1.0);
        long bichords = 0, bs = 0;
        bool intervals = true;
        for (long i = 0; i < n; ++i)
        {
            const Onset o = g.step (m);
            if (o.secondNote < 0)
                continue;
            ++bichords;
            const int interval = o.secondNote - o.note;
            bs += interval == 12 ? 1 : 0;
            intervals &= interval == 7 || interval == 12;
        }
        check (shareNear (bichords, n, 0.3), "Chance 30%: " + pct (bichords, n) + " of onsets are bichords");
        check (shareNear (bs, bichords, 0.25), "Selection 25%: " + pct (bs, bichords) + " of them take interval B");
        check (intervals, "the second note is the first plus interval A (+7) or B (+12)");

        const auto count = [] (Mood mood, long steps)
        {
            StreamGenerator gen (12);
            gen.anchor (0.0, 1.0);
            long c = 0;
            for (long i = 0; i < steps; ++i)
                c += gen.step (mood).secondNote >= 0 ? 1 : 0;
            return c;
        };
        Mood never = m, always = m;
        never.bichordChance = 0.0;
        always.bichordChance = 1.0;
        check (count (never, 10000) == 0 && count (always, 10000) == 10000, "Chance 0% never, 100% always");

        Mood high = oneNoteMood (120);
        high.bichordChance = 1.0;
        high.intervalA = 12;
        Mood zero = oneNoteMood (60);
        zero.bichordChance = 1.0;
        zero.intervalA = 0;
        Mood wide = oneNoteMood (60);
        wide.bichordChance = 1.0;
        wide.intervalA = -99;   // clamps to -24
        StreamGenerator gw (1);
        gw.anchor (0.0, 1.0);
        check (count (high, 1000) == 0 && count (zero, 1000) == 0 && gw.step (wide).secondNote == 36,
               "a second note above 127 or at interval 0 is dropped; intervals clamp to ±24");

        // Through the engine: both notes on one sample, one velocity, ending together.
        Host h (13);
        h.mood.bichordChance = 1.0;
        h.mood.intervalA = -5;
        h.mood.length = 0.5;
        h.mood.velocityVariation = 30;
        h.run (8.0, 512);
        bool pairs = h.errors == 0 && ! h.hits.empty();
        for (const auto& [sample, ons] : onsBySample (h))
            pairs &= ons.size() == 2 && ons[0].velocity == ons[1].velocity && std::abs (ons[0].note - ons[1].note) == 5;
        std::map<int64_t, std::set<int64_t>> offsByOn;
        for (const auto& q : played (h))
            if (q.off >= 0)
                offsByOn[q.on].insert (q.off);
        bool together = ! offsByOn.empty();
        for (const auto& [on, offs] : offsByOn)
            together &= offs.size() == 1;
        check (pairs, "every onset plays two notes on one sample with one velocity, a fourth apart");
        check (together, "the two notes end on the same sample");
    }

    std::cout << "== velocity ==\n";
    {
        const auto values = [] (int base, VelocityMode mode, int amount)
        {
            std::set<int> v;
            for (int i = 0; i < 2000; ++i)
                v.insert (varyVelocity (base, mode, amount, (i + 0.5) / 2000.0));
            return v;
        };
        const auto range = [] (int lo, int hi)
        {
            std::set<int> v;
            for (int i = lo; i <= hi; ++i)
                v.insert (i);
            return v;
        };
        check (values (60, VelocityMode::Add, 20) == range (60, 80), "Add 20 to 60: every value 60-80");
        check (values (60, VelocityMode::Subtract, 20) == range (40, 60), "Subtract 20 from 60: every value 40-60");
        check (values (60, VelocityMode::Both, 20) == range (40, 80), "Both, 20 around 60: every value 40-80");
        check (values (60, VelocityMode::Both, 0) == range (60, 60), "no variation: always the base");
        check (values (120, VelocityMode::Add, 50) == range (120, 127) && values (5, VelocityMode::Subtract, 50) == range (1, 5)
                   && values (0, VelocityMode::Add, 0) == range (1, 1) && values (64, VelocityMode::Both, 999) == range (1, 127),
               "results clamp to 1-127; the base to 1-127; the amount to 0-127");

        Mood m;
        m.velocity = 64;
        m.velocityMode = VelocityMode::Both;
        m.velocityVariation = 10;
        StreamGenerator g (14);
        g.anchor (0.0, 1.0);
        std::vector<long> counts (21, 0);
        double sum = 0.0;
        for (long i = 0; i < n; ++i)
        {
            const int v = g.step (m).velocity;
            ++counts[(size_t) (v - 54)];
            sum += v;
        }
        int df = 0;
        const double chi = chiSquare (counts, std::vector<double> (21, 1.0 / 21.0), n, df);
        check (chi < chiCritical (df) && std::abs (sum / (double) n - 64.0) < 0.1,
               "Both 10 around 64: uniform over 54-74 (chi-square " + std::to_string (chi) + ", df 20), mean 64");
    }

    std::cout << "== Less ==\n";
    {
        Mood m;
        m.less = 0.4;
        StreamGenerator g (15);
        g.anchor (0.0, 1.0);
        long muted = 0;
        for (long i = 0; i < n; ++i)
            muted += g.step (m).muted ? 1 : 0;
        check (shareNear (muted, n, 0.4), "Less 40%: " + pct (muted, n) + " of onsets muted");

        Host all (16);
        all.mood.less = 1.0;
        all.run (8.0, 512);
        check (all.hits.empty() && all.engine.onsets() > 16, "Less 100%: silence, while the rhythm runs on");

        Host ref (17), less (17);
        less.mood.less = 0.5;
        ref.run (16.0, 512);
        less.run (16.0, 512);
        const auto refOns = onsBySample (ref), lessOns = onsBySample (less);
        bool subset = ! lessOns.empty() && lessOns.size() < refOns.size();
        for (const auto& [sample, ons] : lessOns)
            subset &= refOns.count (sample) != 0 && refOns.at (sample)[0].note == ons[0].note;
        check (subset, "Less only removes onsets: the rest keep their place and note (" + std::to_string (lessOns.size()) + " of "
                           + std::to_string (refOns.size()) + " sound)");

        Host pairs (18);
        pairs.mood.less = 0.5;
        pairs.mood.bichordChance = 1.0;
        pairs.run (16.0, 512);
        bool together = ! pairs.hits.empty();
        for (const auto& [sample, ons] : onsBySample (pairs))
            together &= ons.size() == 2;
        check (together, "a bichord is muted whole, never one note of it");
    }

    std::cout << "== Delay ==\n";
    {
        // Fixed 50%, dry muted: each note-on is half its gap late.
        Host h (19);
        h.mood.delay = 0.5;
        h.mood.length = 0.25;
        h.run (16.0, 512);
        const double spb = h.spb();
        const auto onsets = referenceOnsets (19, h.mood, 200);
        std::vector<int64_t> expected;
        for (const auto& o : onsets)
            if (o.beat + o.delayBeats < 16.0)
                expected.push_back (sampleOf (o.beat + 0.5 * o.gapBeats, spb));
        const auto ons = h.ons();
        bool late = ons.size() == expected.size() && h.errors == 0;
        for (size_t i = 0; late && i < ons.size(); ++i)
            late = std::abs (ons[i].sample - expected[i]) <= 1 && ons[i].note == onsets[i].note;
        check (late, "Delay 50%: every note-on is half its gap after its onset (" + std::to_string (ons.size()) + " notes)");

        // Random: uniform in 0..50% of the gap.
        Host r (20);
        r.mood.delay = 0.5;
        r.mood.delayRandom = true;
        r.mood.length = 0.25;
        r.run (64.0, 512);
        const auto ro = referenceOnsets (20, r.mood, 2000);
        const auto rons = r.ons();
        double lo = 1.0, hi = 0.0;
        bool inRange = rons.size() > 100;
        for (size_t i = 0; inRange && i < rons.size(); ++i)
        {
            const double frac = ((double) rons[i].sample / spb - ro[i].beat) / ro[i].gapBeats;
            inRange = frac >= -1.0 / (spb * ro[i].gapBeats) && frac <= 0.5 + 1.0 / (spb * ro[i].gapBeats);
            lo = std::min (lo, frac);
            hi = std::max (hi, frac);
        }
        check (inRange && lo < 0.03 && hi > 0.47, "Delay Random 50%: delays spread over 0-50% of the gap ("
                                                      + std::to_string (lo).substr (0, 5) + "-" + std::to_string (hi).substr (0, 5) + ")");

        // Dry kept: the onset sounds, then again after the delay (same note: off, on).
        Host d (21);
        d.mood.delay = 0.5;
        d.mood.delayDry = DelayDry::Play;
        d.mood.length = 1.0;
        d.run (8.0, 512);
        const auto dOn = referenceOnsets (21, d.mood, 100);
        const auto dons = d.ons();
        bool doubled = d.errors == 0 && dons.size() >= 20;
        for (size_t i = 0; doubled && i < 10; ++i)
        {
            doubled = std::abs (dons[2 * i].sample - sampleOf (dOn[i].beat, spb)) <= 1
                      && std::abs (dons[2 * i + 1].sample - sampleOf (dOn[i].beat + dOn[i].delayBeats, spb)) <= 1
                      && dons[2 * i].note == dOn[i].note && dons[2 * i + 1].note == dOn[i].note;
        }
        check (doubled, "Dry Play: each onset sounds at its beat and again half a gap later");
        bool cut = true;
        for (const auto& p : played (d))
            if (p.off >= 0)
                cut &= p.off > p.on;
        check (cut, "the dry note ends where its delayed copy starts, never on its own note-on");

        Host z (22), plain (22);
        z.mood.delay = 0.0;
        z.mood.delayDry = DelayDry::Play;
        z.run (8.0, 512);
        plain.run (8.0, 512);
        check (z.hits == plain.hits, "Delay 0% with Dry Play plays each note once");

        // Delay 100%: a note lands on the next onset; a bichord delays whole.
        Host full (23);
        full.mood.delay = 1.0;
        full.mood.bichordChance = 1.0;
        full.run (8.0, 512);
        const auto fo = referenceOnsets (23, full.mood, 100);
        const auto fons = onsBySample (full);
        bool onNext = full.errors == 0 && fons.size() > 10;
        size_t i = 0;
        for (const auto& [sample, group] : fons)
        {
            onNext &= group.size() == 2 && std::abs (sample - sampleOf (fo[i + 1].beat, spb)) <= 1;
            ++i;
        }
        check (onNext, "Delay 100%: each bichord sounds whole on the next onset's beat");

        // Stopping drops what is still waiting.
        Host s (24);
        s.mood = singleSlotMood (1, 4);
        s.mood.delay = 0.9;
        s.run (2.3, 480);
        s.setPlaying (false);
        s.block (480);
        const size_t afterStop = s.hits.size();
        for (int b = 0; b < 100; ++b)
            s.block (480);
        check (s.hits.size() == afterStop && s.numSounding() == 0 && s.errors == 0, "stopping drops delayed notes still waiting");
    }

    std::cout << "== Length ==\n";
    {
        Host h (25);
        h.mood.length = 0.5;
        h.run (16.0, 512);
        const double spb = h.spb();
        const auto onsets = referenceOnsets (25, h.mood, 200);
        const auto p = played (h);
        bool halves = p.size() > 30;
        for (size_t i = 0; halves && i + 1 < p.size(); ++i)
            halves = std::abs ((double) (p[i].off - p[i].on) - 0.5 * onsets[i].gapBeats * spb) <= 1.0;
        check (halves, "Length 50%: every note lasts half its gap");

        Host r (26);
        r.mood.length = 0.5;
        r.mood.lengthRandom = true;
        r.run (64.0, 512);
        const auto ro = referenceOnsets (26, r.mood, 2000);
        const auto rp = played (r);
        double lo = 1.0, hi = 0.0;
        bool inRange = rp.size() > 100;
        for (size_t i = 0; inRange && i + 1 < rp.size(); ++i)
        {
            const double frac = (double) (rp[i].off - rp[i].on) / (ro[i].gapBeats * spb);
            const double tol = 1.0 / (ro[i].gapBeats * spb);
            inRange = frac >= 0.01 - tol && frac <= 0.5 + tol;
            lo = std::min (lo, frac);
            hi = std::max (hi, frac);
        }
        check (inRange && lo < 0.04 && hi > 0.47, "Length Random 50%: lengths spread over 1-50% of the gap ("
                                                      + std::to_string (lo).substr (0, 5) + "-" + std::to_string (hi).substr (0, 5) + ")");

        Host shortest (27);
        shortest.mood = singleSlotMood (1, 32);
        shortest.bpm = 300.0;
        shortest.mood.length = 0.0;   // clamps to 1%: 12 samples, raised to 5 ms
        shortest.run (8.0, 256);
        bool floor5 = shortest.hits.size() > 20;
        for (const auto& q : played (shortest))
            if (q.off >= 0)
                floor5 &= q.off - q.on == 240;
        check (floor5, "no note is shorter than 5 ms (1% of a 1/32 at 300 bpm is 12 samples; they last 240)");
    }

    std::cout << "== none of it moves the rhythm or the notes ==\n";
    {
        Mood plain, busy;
        busy.bichordChance = 0.7;
        busy.bichordSelection = 0.5;
        busy.velocityVariation = 40;
        busy.less = 0.3;
        busy.delay = 0.8;
        busy.delayRandom = true;
        busy.delayDry = DelayDry::Play;
        busy.length = 0.6;
        busy.lengthRandom = true;
        StreamGenerator a (28), b (28);
        a.anchor (0.0, 1.0);
        b.anchor (0.0, 1.0);
        bool same = true;
        for (int i = 0; i < 20000; ++i)
        {
            const Onset x = a.step (plain), y = b.step (busy);
            same &= x.beat == y.beat && x.note == y.note && x.timeSlot == y.timeSlot;
        }
        check (same, "with every Process setting and bichords on, each onset keeps its beat and note");
    }

    const auto everything = [] (Mood& m)
    {
        m.bichordChance = 0.4;
        m.bichordSelection = 0.5;
        m.intervalA = 7;
        m.intervalB = -12;
        m.velocityVariation = 30;
        m.less = 0.2;
        m.delay = 0.7;
        m.delayRandom = true;
        m.delayDry = DelayDry::Play;
        m.length = 0.8;
        m.lengthRandom = true;
        m.ratio = 0.81;
    };

    std::cout << "== determinism with everything on ==\n";
    {
        std::vector<Hit> first;
        bool same = true;
        int errors = 0;
        for (const int size : { 32, 441, 512, 2048 })
        {
            Host h (29);
            everything (h.mood);
            h.run (48.0, size);
            errors += h.errors;
            if (first.empty())
                first = h.hits;
            else
                same &= h.hits == first;
        }
        check (same && errors == 0 && first.size() > 300, "identical output at blocks of 32, 441, 512 and 2048 ("
                                                              + std::to_string (first.size()) + " events)");

        Host from0 (30), mid (30);
        everything (from0.mood);
        everything (mid.mood);
        from0.run (16.0, 512);
        mid.relocate (2.5);
        mid.run (13.5, 300);
        const int64_t offset = (int64_t) std::llround (2.5 * from0.spb());
        std::vector<std::pair<int64_t, int>> expected, got;
        for (const auto& o : from0.ons())
            if (o.sample >= offset)
                expected.push_back ({ o.sample - offset, o.note });
        for (const auto& o : mid.ons())
            got.push_back ({ o.sample, o.note });
        std::sort (expected.begin(), expected.end());
        std::sort (got.begin(), got.end());
        check (! expected.empty() && got == expected && mid.errors == 0,
               "starting at 2.5 plays the same notes, including delayed notes of onsets before 2.5");
    }

    std::cout << "== stuck-note fuzz (every parameter) ==\n";
    {
        std::mt19937 rnd (20261218);
        int errors = 0, left = 0;
        long events = 0;
        std::string firstError;
        for (int run = 0; run < 40; ++run)
        {
            Host h ((uint64_t) rnd());
            h.sampleRate = std::array<double, 3> { 44100.0, 48000.0, 96000.0 }[rnd() % 3];
            h.bpm = 60.0 + (double) (rnd() % 240);
            for (int b = 0; b < 1500; ++b)
            {
                const auto a = rnd() % 100;
                const auto unitRand = [&rnd] { return (double) (rnd() % 1001) / 1000.0; };
                if (a < 5) h.mood.ratio = 0.25 + unitRand() * 3.75;
                else if (a < 8) h.mood.time[rnd() % numTimeSlots] = { 1 + (int) (rnd() % 3), timeDenominators[6 + rnd() % 6], (float) (rnd() % 3) * 50.0f };
                else if (a < 11) h.mood.notes[rnd() % numNoteSlots] = { (int) (rnd() % 140) - 6, (float) (rnd() % 3) * 50.0f };
                else if (a < 14) h.mood.bichordChance = unitRand();
                else if (a < 16) h.mood.intervalA = (int) (rnd() % 61) - 30;
                else if (a < 18) h.mood.intervalB = (int) (rnd() % 61) - 30;
                else if (a < 20) h.mood.bichordSelection = unitRand();
                else if (a < 22) h.mood.velocity = (int) (rnd() % 140) - 6;
                else if (a < 24) h.mood.velocityVariation = (int) (rnd() % 140);
                else if (a < 25) h.mood.velocityMode = (VelocityMode) (rnd() % 3);
                else if (a < 28) h.mood.less = unitRand();
                else if (a < 32) h.mood.delay = unitRand();
                else if (a < 34) h.mood.delayRandom = ! h.mood.delayRandom;
                else if (a < 36) h.mood.delayDry = h.mood.delayDry == DelayDry::Play ? DelayDry::Mute : DelayDry::Play;
                else if (a < 40) h.mood.length = unitRand();
                else if (a < 42) h.mood.lengthRandom = ! h.mood.lengthRandom;
                else if (a < 43) h.mood.channel = (int) (rnd() % 16);
                else if (a < 45 || (! h.playing && a < 60)) h.setPlaying (! h.playing);
                else if (a < 47) h.relocate ((double) (rnd() % 64) / 4.0);
                else if (a < 48) h.setTempo (60.0 + (double) (rnd() % 240));
                else if (a < 49) h.engine.requestReset();
                else if (a < 50) h.engine.requestReseed (rnd());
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
        check (errors == 0, "40 runs × 1,500 random blocks: no event errors" + (firstError.empty() ? std::string() : " (" + firstError + ")"));
        check (events > 5000, "the fuzz played " + std::to_string (events) + " events");
        check (left == 0, "every note ended after each run's final stop");
    }

    return testutil::finish ("test_process");
}
