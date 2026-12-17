// Phase 4 core tests: Keys Input (PLAN.md §3.2): the pool from held keys, Latch, the 4-note
// limit, the weights of slots 1-4, and the stream playing only the pool. Plain C++.
#include "TestUtil.h"
#include "FakeHost.h"
#include "core/engine/KeysInput.h"
#include "core/engine/Scales.h"
#include <set>
#include <vector>

using namespace unztable;
using namespace testhost;
using testutil::check;

namespace
{
    std::vector<int> pool (const KeysInput& k)
    {
        std::vector<int> v;
        for (int i = 0; i < k.poolSize(); ++i)
            v.push_back (k.poolNote (i));
        return v;
    }
}

int main()
{
    std::cout << "== Latch on (the default) ==\n";
    {
        KeysInput k;
        check (k.isLatched() && k.poolSize() == 0, "Latch is on and the pool starts empty");
        k.noteOn (60);
        k.noteOn (64);
        check (pool (k) == std::vector<int> { 60, 64 }, "held keys make the pool, in the order pressed");
        k.noteOff (60);
        k.noteOff (64);
        check (pool (k) == std::vector<int> { 60, 64 } && k.heldNow() == 0, "released, the pool stays");
        k.noteOn (67);
        check (pool (k) == std::vector<int> { 67 }, "a key pressed when none are held starts a new pool");
        k.noteOn (70);
        k.noteOff (67);
        k.noteOn (72);
        check (pool (k) == std::vector<int> { 67, 70, 72 }, "keys pressed while another is held join it");
        k.noteOn (74);
        k.noteOn (76);
        check (pool (k) == std::vector<int> { 70, 72, 74, 76 }, "a fifth note replaces the oldest");
        k.noteOn (74);
        check (pool (k) == std::vector<int> { 70, 72, 74, 76 }, "a note already in the pool isn't added twice");
        k.releaseAll();
        check (k.heldNow() == 0 && k.poolSize() == 4, "all notes off releases the keys and keeps the latched pool");
        k.clear();
        check (k.poolSize() == 0, "clear empties it");
        k.noteOn (-1);
        k.noteOn (128);
        check (k.poolSize() == 0 && k.heldNow() == 0, "notes outside 0-127 are ignored");
    }

    std::cout << "== Latch off ==\n";
    {
        KeysInput k;
        k.setLatch (false);
        k.noteOn (60);
        k.noteOn (64);
        check (pool (k) == std::vector<int> { 60, 64 }, "the pool is the held keys");
        k.noteOff (60);
        check (pool (k) == std::vector<int> { 64 }, "a released key leaves it");
        for (int n : { 65, 67, 69, 71 })
            k.noteOn (n);
        check (pool (k) == std::vector<int> { 65, 67, 69, 71 }, "of more than 4 held, the newest 4");
        k.noteOff (71);
        check (pool (k) == std::vector<int> { 64, 65, 67, 69 }, "and when one is released the next newest comes back");
        k.releaseAll();
        check (k.poolSize() == 0, "none held: an empty pool");

        k.noteOn (50);
        k.noteOn (52);
        k.setLatch (true);
        k.noteOff (50);
        k.noteOff (52);
        check (pool (k) == std::vector<int> { 50, 52 }, "turning Latch on keeps what is held");
        k.setLatch (false);
        check (k.poolSize() == 0, "turning it off drops what is no longer held");
    }

    std::cout << "== the pool in a mood ==\n";
    {
        Mood m;
        m.notes[0].weight = 10.0f;
        m.notes[1].weight = 20.0f;
        m.notes[2].weight = 30.0f;
        KeysInput k;
        k.noteOn (40);
        k.noteOn (45);
        k.applyTo (m);
        bool restOff = true;
        for (int i = 2; i < numNoteSlots; ++i)
            restOff &= ! m.notes[(size_t) i].isOn() && m.notes[(size_t) i].weight == 0.0f;
        check (m.notes[0].note == 40 && m.notes[0].weight == 10.0f && m.notes[1].note == 45 && m.notes[1].weight == 20.0f && restOff,
               "slot i plays pool note i with slot i's weight; the rest are off");

        Host h (61);
        KeysInput keys;
        keys.noteOn (50);
        keys.noteOn (57);
        keys.noteOn (62);
        keys.applyTo (h.mood);
        h.run (64.0, 512);
        std::set<int> heard;
        for (const auto& o : h.ons())
            heard.insert (o.note);
        check (heard == std::set<int> { 50, 57, 62 } && h.errors == 0, "the stream plays the held notes and only those");

        Host e (61);
        KeysInput none;
        none.setLatch (false);
        none.applyTo (e.mood);
        e.run (16.0, 512);
        check (e.ons().empty() && e.engine.onsets() > 10, "an empty pool is silence while the rhythm runs on");
    }

    std::cout << "== Fill from scale ==\n";
    {
        const Mood d;
        const auto pent = fillFromScale (60, 10);   // C minor pentatonic from C3, two octaves
        bool same = true;
        for (size_t i = 0; i < 16; ++i)
            same &= pent[i] == d.notes[i].note;
        check (same, "C minor pentatonic from C3 over two octaves is the default pool (11 notes, the top C included)");

        const auto major = fillFromScale (62, 0, 1);
        check (major[0] == 62 && major[7] == 74 && major[8] == -1, "D major over one octave: 8 notes, D3 to D4");
        const auto chromatic = fillFromScale (48, 13);
        check (chromatic[15] == 63 && chromatic[0] == 48, "chromatic stops at 16 notes");
        const auto high = fillFromScale (120, 0);
        bool inRange = true;
        int count = 0;
        for (int n : high)
        {
            inRange &= n == -1 || (n >= 120 && n <= 127);
            count += n >= 0 ? 1 : 0;
        }
        check (inRange && count == 5, "notes above 127 are left out (G8 major: 120, 122, 124, 125, 127)");
        bool allAscending = true;
        for (int s = 0; s < (int) scales.size(); ++s)
        {
            const auto f = fillFromScale (60, s, 2);
            for (size_t i = 1; i < 16 && f[i] >= 0; ++i)
                allAscending &= f[i] > f[i - 1];
            allAscending &= f[0] == 60;
        }
        check (allAscending && fillFromScale (60, 99)[0] == -1 && fillFromScale (-1, 0)[0] == -1,
               "every scale starts on the root and ascends; a bad scale or root fills nothing");
    }

    return testutil::finish ("test_keys");
}
