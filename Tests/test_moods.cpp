// Phase 8 core tests (PLAN.md §3.6, §8): the factory moods. Init is the default mood; every
// mood is named, described, within the parameters' ranges and silent about the Memory section;
// each plays (4 bars rendered by Export's renderer) only notes from its pool and its bichord
// intervals, the same way twice; no two are the same; and each does what its name says where
// that can be checked: five notes against four, the drum slices on 36-51, hats on the hat
// notes, a bass below C3, rain sparser than Init, a pair on every comping onset. Plain C++.
#include "TestUtil.h"
#include "core/engine/FactoryMoods.h"
#include "core/engine/OfflineRenderer.h"
#include <map>
#include <set>

using namespace unztable;
using testutil::check;

namespace
{
    // The fields a mood sets (not Memory, not the channel).
    bool sameMood (const Mood& a, const Mood& b)
    {
        for (size_t i = 0; i < (size_t) numTimeSlots; ++i)
            if (a.time[i].numerator != b.time[i].numerator || a.time[i].denominator != b.time[i].denominator
                || a.time[i].weight != b.time[i].weight)
                return false;
        for (size_t i = 0; i < (size_t) numNoteSlots; ++i)
            if (a.notes[i].note != b.notes[i].note || a.notes[i].weight != b.notes[i].weight)
                return false;
        return a.ratio == b.ratio && a.bichordChance == b.bichordChance && a.intervalA == b.intervalA
            && a.intervalB == b.intervalB && a.bichordSelection == b.bichordSelection && a.velocity == b.velocity
            && a.velocityMode == b.velocityMode && a.velocityVariation == b.velocityVariation && a.less == b.less
            && a.delay == b.delay && a.delayRandom == b.delayRandom && a.delayDry == b.delayDry
            && a.length == b.length && a.lengthRandom == b.lengthRandom;
    }

    bool inRanges (const Mood& m)
    {
        bool ok = m.ratio >= Mood::minRatio && m.ratio <= Mood::maxRatio && m.hasTime();
        for (const auto& t : m.time)
        {
            ok = ok && t.numerator >= minNumerator && t.numerator <= maxNumerator && t.weight >= 0.0f && t.weight <= 100.0f;
            ok = ok && std::find (timeDenominators.begin(), timeDenominators.end(), t.denominator) != timeDenominators.end();
            ok = ok && t.weight == (float) (int) t.weight;   // the parameter's whole steps
        }
        bool anyNote = false;
        for (const auto& n : m.notes)
        {
            ok = ok && n.note >= -1 && n.note <= 127 && n.weight >= 0.0f && n.weight <= 100.0f && n.weight == (float) (int) n.weight;
            ok = ok && (n.isOn() || n.weight == 0.0f);
            anyNote = anyNote || (n.isOn() && n.weight > 0.0f);
        }
        const auto unit = [] (double x) { return x >= 0.0 && x <= 1.0; };
        return ok && anyNote && unit (m.bichordChance) && unit (m.bichordSelection) && unit (m.less) && unit (m.delay)
            && std::abs (m.intervalA) <= Mood::maxInterval && std::abs (m.intervalB) <= Mood::maxInterval
            && m.velocity >= 1 && m.velocity <= 127 && m.velocityVariation >= 0 && m.velocityVariation <= 127
            && m.length >= Mood::minLength && m.length <= 1.0;
    }

    MidiSong render (const Mood& m, uint64_t seed, int bars = 4)
    {
        ExportRequest r;
        r.bars = bars;
        r.seed = seed;
        return renderExport (m, r);
    }

    const FactoryMood* find (const std::string& name)
    {
        for (const auto& f : factoryMoods())
            if (f.name == name)
                return &f;
        return nullptr;
    }
}

int main()
{
    const auto& all = factoryMoods();
    std::cout << "== the set ==\n";
    check (all.size() == 13, "13 factory moods (Init and twelve)");
    check (! all.empty() && all.front().name == "Init" && sameMood (all.front().mood, Mood()), "Init is first and is the default mood");

    std::set<std::string> names;
    bool named = true, described = true, memoryAlone = true, ranges = true;
    for (const auto& f : all)
    {
        names.insert (f.name);
        named = named && ! f.name.empty() && f.name.size() <= 24
             && f.name.find_first_not_of ("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 -") == std::string::npos;
        described = described && f.about.size() >= 20 && f.about.size() <= 120;
        memoryAlone = memoryAlone && f.mood.bufferBars == Mood().bufferBars && f.mood.livMem == 0.0 && f.mood.channel == 0;
        if (! inRanges (f.mood))
        {
            ranges = false;
            std::cout << "  out of range: " << f.name << "\n";
        }
    }
    check (names.size() == all.size(), "every name is different");
    check (named, "names are short and plain (letters, digits, spaces, hyphens; at most 24)");
    check (described, "each has a one-line description (20-120 characters)");
    check (memoryAlone, "none sets the Memory section (Buffer Length, Liv-Mem) or the channel");
    check (ranges, "every value is within its parameter's range and steps");

    bool distinct = true;
    for (size_t i = 0; i < all.size(); ++i)
        for (size_t j = i + 1; j < all.size(); ++j)
            distinct = distinct && ! sameMood (all[i].mood, all[j].mood);
    check (distinct, "no two moods are the same");

    std::cout << "== each plays its pool ==\n";
    for (const auto& f : all)
    {
        std::set<int> allowed;
        for (const auto& n : f.mood.notes)
            if (n.isOn() && n.weight > 0.0f)
            {
                allowed.insert (n.note);
                if (f.mood.bichordChance > 0.0)
                {
                    allowed.insert (n.note + f.mood.intervalA);
                    allowed.insert (n.note + f.mood.intervalB);
                }
            }
        const auto song = render (f.mood, 7);
        bool fromPool = ! song.notes.empty(), inClip = true, velocities = true;
        for (const auto& n : song.notes)
        {
            fromPool = fromPool && allowed.count (n.pitch) == 1;
            inClip = inClip && n.start >= 0 && n.end <= song.lengthTicks && n.end > n.start;
            velocities = velocities && n.velocity >= 1 && n.velocity <= 127;
        }
        const auto again = render (f.mood, 7);
        bool same = again.notes.size() == song.notes.size();
        for (size_t i = 0; same && i < song.notes.size(); ++i)
            same = again.notes[i].start == song.notes[i].start && again.notes[i].pitch == song.notes[i].pitch
                && again.notes[i].end == song.notes[i].end && again.notes[i].velocity == song.notes[i].velocity;
        check (fromPool && inClip && velocities && same,
               f.name + ": " + std::to_string (song.notes.size()) + " notes in 4 bars, all from its pool and intervals, in the clip, the same twice");
    }

    std::cout << "== each does what its name says ==\n";
    const int ppq = ExportRequest::ppq;
    {
        const auto* f = find ("Five Against Four");
        const auto song = render (f->mood, 11);
        bool onFifths = ! song.notes.empty();
        for (const auto& n : song.notes)
            onFifths = onFifths && n.start % (ppq * 2 / 5) == 0;   // 0.4 beats = 384 ticks
        check (onFifths, "Five Against Four: every onset on a multiple of 0.4 beats (5 in the time of 4 8ths)");
    }
    {
        const auto song = render (find ("Drum Slice Shuffle")->mood, 3);
        bool slices = ! song.notes.empty();
        std::set<int> used;
        for (const auto& n : song.notes)
        {
            slices = slices && n.pitch >= 36 && n.pitch <= 51;
            used.insert (n.pitch);
        }
        check (slices && used.size() >= 10, "Drum Slice Shuffle: notes 36-51 only, " + std::to_string (used.size()) + " different ones in 4 bars");
    }
    for (const char* name : { "Broken Techno Hats", "Triplet Trap Rolls" })
    {
        const auto song = render (find (name)->mood, 5);
        bool hats = ! song.notes.empty();
        for (const auto& n : song.notes)
            hats = hats && (n.pitch == 42 || n.pitch == 44 || n.pitch == 46);
        check (hats, std::string (name) + ": General MIDI hats only (42, 44, 46)");
    }
    {
        const auto song = render (find ("Triplet Trap Rolls")->mood, 5);
        bool triplets = true;
        for (const auto& n : song.notes)
            triplets = triplets && n.start % (ppq / 6) == 0;   // a 24th: 160 ticks (8ths are 3 of them)
        check (triplets, "Triplet Trap Rolls: every onset on the 24th grid");
    }
    {
        const auto song = render (find ("Low Wander")->mood, 9);
        bool low = ! song.notes.empty();
        for (const auto& n : song.notes)
            low = low && n.pitch <= 60;
        check (low, "Low Wander: nothing above C3 (60)");
    }
    {
        size_t rain = 0, init = 0;
        for (uint64_t s = 1; s <= 8; ++s)
        {
            rain += render (find ("Rain on Glass")->mood, s).notes.size();
            init += render (all.front().mood, s).notes.size();
        }
        // Rain's mean gap is under half Init's, but 75 % of its onsets are skipped.
        check (rain * 3 < init * 2 && rain > 0, "Rain on Glass: sparse (" + std::to_string (rain) + " notes in 8 takes, Init " + std::to_string (init) + ")");
    }
    {
        const auto song = render (find ("Two-Note Comping")->mood, 13);
        std::map<int64_t, std::vector<int>> onsets;
        for (const auto& n : song.notes)
            onsets[n.start].push_back (n.pitch);
        bool pairs = ! onsets.empty();
        for (auto& [tick, pitches] : onsets)
        {
            std::sort (pitches.begin(), pitches.end());
            pairs = pairs && pitches.size() == 2 && (pitches[1] - pitches[0] == 3 || pitches[1] - pitches[0] == 4);
        }
        check (pairs, "Two-Note Comping: every onset a pair a third apart (" + std::to_string (onsets.size()) + " onsets)");
    }
    {
        const auto& m = find ("Slow Ratio Drift")->mood;
        check (m.ratio > 1.0 && m.ratio < 1.1, "Slow Ratio Drift: Ratio a little above 1");
        const auto& dub = find ("Dub Stabs")->mood;
        check (dub.delayDry == DelayDry::Play && dub.delay >= 0.4 && ! dub.delayRandom, "Dub Stabs: each stab with its echo (Delay Dry: Play)");
    }

    return testutil::finish ("test_moods");
}
