// The factory moods (PLAN.md §3.6, Phase 8): Init (every default) and twelve more, each a whole
// Mood: the Time pool and Ratio, the Notes pool, Bichords and Process. A mood says nothing
// about Play, Thru, Keys Input, Latch or the Memory section (Buffer Length, Liv-Mem, the
// buffer): loading one leaves them alone, so a frozen loop survives a change of mood. Their
// Memory fields stay at the defaults and are never read.
//
// Plain C++ (the core tests render every one); built once, on first use, on the message thread.
#pragma once

#include "Mood.h"
#include <initializer_list>
#include <string>
#include <vector>

namespace unztable
{
    struct FactoryMood
    {
        std::string name;
        std::string about;   // one line for the Info View
        Mood mood;
    };

    namespace moods
    {
        // Slots in order; the rest off (weight 0; a time slot keeps 1/16, a note slot is -1).
        inline std::array<TimeSlot, numTimeSlots> times (std::initializer_list<TimeSlot> list)
        {
            std::array<TimeSlot, numTimeSlots> t;
            t.fill ({ 1, 16, 0.0f });
            size_t i = 0;
            for (const auto& s : list)
                if (i < t.size())
                    t[i++] = s;
            return t;
        }

        inline std::array<NoteSlot, numNoteSlots> pool (std::initializer_list<NoteSlot> list)
        {
            std::array<NoteSlot, numNoteSlots> n;
            n.fill ({ -1, 0.0f });
            size_t i = 0;
            for (const auto& s : list)
                if (i < n.size())
                    n[i++] = s;
            return n;
        }

        inline std::vector<FactoryMood> make()
        {
            std::vector<FactoryMood> all;
            const auto add = [&all] (const char* name, const char* about, auto&& setup)
            {
                FactoryMood f { name, about, Mood() };
                setup (f.mood);
                all.push_back (f);
            };

            add ("Init", "Every default: C minor pentatonic over two octaves, mostly 16ths and 8ths.", [] (Mood&) {});

            add ("Sparse Ambient", "Long, quiet notes from a wide Lydian pool, with gaps and the odd fifth or octave above.", [] (Mood& m)
            {
                m.time = times ({ { 1, 2, 60 }, { 1, 4, 40 }, { 3, 8, 50 }, { 1, 1, 30 }, { 3, 4, 25 } });
                m.notes = pool ({ { 48, 100 }, { 55, 70 }, { 62, 60 }, { 64, 80 }, { 66, 50 }, { 69, 60 },
                                  { 71, 70 }, { 74, 50 }, { 76, 60 }, { 79, 40 }, { 81, 30 }, { 83, 30 } });
                m.bichordChance = 0.35; m.intervalA = 7; m.intervalB = 12; m.bichordSelection = 0.4;
                m.velocity = 64; m.velocityMode = VelocityMode::Both; m.velocityVariation = 24;
                m.less = 0.3; m.delay = 0.35; m.delayRandom = true;
            });

            add ("Broken Techno Hats", "General MIDI hats (closed, pedal, open) in 16ths with skips, 32nd flams and dotted pushes.", [] (Mood& m)
            {
                m.time = times ({ { 1, 16, 100 }, { 1, 32, 22 }, { 3, 16, 30 }, { 1, 8, 25 }, { 1, 12, 8 } });
                m.notes = pool ({ { 42, 100 }, { 44, 35 }, { 46, 18 } });
                m.velocity = 96; m.velocityMode = VelocityMode::Subtract; m.velocityVariation = 28;
                m.less = 0.18; m.length = 0.25;
            });

            add ("Five Against Four", "8th notes at Ratio 0.8: five notes in the time of four, around the bar. A marimba pentatonic.", [] (Mood& m)
            {
                m.time = times ({ { 1, 8, 100 }, { 1, 4, 20 } });
                m.ratio = 0.8;
                m.notes = pool ({ { 60, 100 }, { 62, 100 }, { 64, 100 }, { 67, 100 }, { 69, 100 },
                                  { 72, 100 }, { 74, 100 }, { 76, 100 }, { 79, 100 }, { 81, 100 } });
                m.bichordChance = 0.2; m.intervalA = -5; m.intervalB = 12; m.bichordSelection = 0.5;
                m.velocity = 88; m.velocityVariation = 18; m.length = 0.45;
            });

            add ("Triplet Trap Rolls", "Hats in triplets with 24th rolls and the odd open hat (General MIDI 42 and 46).", [] (Mood& m)
            {
                m.time = times ({ { 1, 12, 100 }, { 1, 24, 45 }, { 1, 6, 30 }, { 1, 8, 20 }, { 1, 3, 10 } });
                m.notes = pool ({ { 42, 100 }, { 46, 12 } });
                m.velocity = 92; m.velocityVariation = 30; m.less = 0.05; m.length = 0.35;
            });

            add ("Slow Ratio Drift", "Quarters and 8ths at Ratio 1.06, so the phrase slides slowly against the bar. D Dorian.", [] (Mood& m)
            {
                m.time = times ({ { 1, 4, 100 }, { 1, 8, 50 }, { 3, 8, 35 } });
                m.ratio = 1.06;
                m.notes = pool ({ { 50, 100 }, { 53, 60 }, { 55, 50 }, { 57, 80 }, { 60, 60 },
                                  { 62, 90 }, { 64, 40 }, { 65, 50 }, { 69, 60 }, { 72, 40 } });
                m.bichordChance = 0.25; m.intervalA = 7; m.intervalB = 3; m.bichordSelection = 0.3;
                m.velocity = 80; m.velocityVariation = 15; m.length = 0.9;
            });

            add ("Drum Slice Shuffle", "Notes 36-51 (C1 to D#2): the slices of a sliced loop or a Drum Rack's pads, shuffled.", [] (Mood& m)
            {
                m.time = times ({ { 1, 16, 100 }, { 1, 8, 60 }, { 3, 16, 40 }, { 1, 32, 12 }, { 1, 4, 15 } });
                const float w[numNoteSlots] { 100, 70, 90, 50, 60, 40, 80, 40, 55, 35, 45, 30, 30, 20, 25, 20 };
                for (int i = 0; i < numNoteSlots; ++i)
                    m.notes[(size_t) i] = { 36 + i, w[i] };
                m.velocity = 100; m.velocityMode = VelocityMode::Subtract; m.velocityVariation = 30;
                m.less = 0.1; m.length = 0.8;
            });

            add ("Glass Arpeggio", "Fast, high A minor pentatonic in 16ths and 32nds, with octaves and soft echoes.", [] (Mood& m)
            {
                m.time = times ({ { 1, 16, 100 }, { 1, 32, 35 }, { 1, 12, 20 } });
                m.notes = pool ({ { 69, 100 }, { 72, 90 }, { 74, 80 }, { 76, 90 }, { 79, 80 }, { 81, 70 },
                                  { 84, 60 }, { 86, 50 }, { 88, 50 }, { 91, 40 }, { 93, 30 } });
                m.bichordChance = 0.3; m.intervalA = 12; m.intervalB = 7; m.bichordSelection = 0.3;
                m.velocity = 78; m.velocityVariation = 22;
                m.delay = 0.25; m.delayRandom = true; m.delayDry = DelayDry::Play; m.length = 0.6;
            });

            add ("Dub Stabs", "Short D minor two-note stabs on dotted values, each with its echo half a gap later.", [] (Mood& m)
            {
                m.time = times ({ { 3, 16, 100 }, { 1, 4, 70 }, { 3, 8, 40 }, { 1, 2, 20 }, { 1, 8, 15 } });
                m.notes = pool ({ { 50, 100 }, { 53, 70 }, { 57, 80 }, { 60, 50 }, { 62, 90 }, { 65, 60 }, { 69, 50 } });
                m.bichordChance = 0.85; m.intervalA = 7; m.intervalB = 3; m.bichordSelection = 0.35;
                m.velocity = 90; m.velocityMode = VelocityMode::Subtract; m.velocityVariation = 12;
                m.less = 0.2; m.delay = 0.5; m.delayDry = DelayDry::Play; m.length = 0.25;
            });

            add ("Low Wander", "A bass line around C1-C2: C minor pentatonic in 8ths and 16ths, the root most often.", [] (Mood& m)
            {
                m.time = times ({ { 1, 8, 100 }, { 1, 16, 55 }, { 3, 16, 35 }, { 1, 4, 25 } });
                m.notes = pool ({ { 36, 100 }, { 39, 60 }, { 41, 70 }, { 43, 80 }, { 46, 50 }, { 48, 40 } });
                m.bichordChance = 0.1; m.intervalA = 12; m.intervalB = -12; m.bichordSelection = 0.5;
                m.velocity = 105; m.velocityMode = VelocityMode::Subtract; m.velocityVariation = 15;
                m.less = 0.12; m.length = 0.8;
            });

            add ("Odd Tuplets", "Quintuplets and septuplets (1/5, 1/7 and their pairs) over E Phrygian.", [] (Mood& m)
            {
                m.time = times ({ { 1, 5, 100 }, { 1, 7, 80 }, { 2, 7, 40 }, { 2, 5, 40 }, { 1, 3, 20 }, { 3, 7, 15 } });
                m.notes = pool ({ { 52, 100 }, { 53, 70 }, { 55, 60 }, { 57, 80 }, { 59, 70 },
                                  { 60, 60 }, { 62, 50 }, { 64, 90 }, { 65, 50 }, { 67, 40 } });
                m.bichordChance = 0.15; m.intervalA = 7; m.intervalB = 5; m.bichordSelection = 0.4;
                m.velocity = 84; m.velocityVariation = 20; m.length = 0.7;
            });

            add ("Rain on Glass", "Sparse, soft, very short plinks high up in a whole-tone scale; most of the 32nds are skipped.", [] (Mood& m)
            {
                m.time = times ({ { 1, 32, 100 }, { 1, 16, 70 }, { 1, 24, 40 }, { 1, 12, 20 } });
                m.notes = pool ({ { 74, 100 }, { 76, 100 }, { 78, 100 }, { 80, 100 }, { 82, 100 },
                                  { 84, 100 }, { 86, 80 }, { 88, 60 }, { 90, 40 } });
                m.velocity = 52; m.velocityVariation = 40;
                m.less = 0.75; m.delay = 0.3; m.delayRandom = true; m.length = 0.2; m.lengthRandom = true;
            });

            add ("Two-Note Comping", "Every onset a third pair (major or minor) in F, on quarters and dotted 8ths, loosely timed.", [] (Mood& m)
            {
                m.time = times ({ { 1, 4, 100 }, { 3, 8, 60 }, { 1, 2, 40 }, { 1, 8, 20 } });
                m.notes = pool ({ { 53, 100 }, { 55, 60 }, { 57, 80 }, { 60, 90 }, { 62, 60 },
                                  { 64, 70 }, { 65, 80 }, { 67, 50 }, { 69, 60 }, { 72, 40 } });
                m.bichordChance = 1.0; m.intervalA = 4; m.intervalB = 3; m.bichordSelection = 0.5;
                m.velocity = 76; m.velocityVariation = 14; m.delay = 0.12; m.delayRandom = true; m.length = 0.55;
            });

            return all;
        }
    }

    // Init first, then the rest in the browser's order.
    inline const std::vector<FactoryMood>& factoryMoods()
    {
        static const std::vector<FactoryMood> all = moods::make();
        return all;
    }
}
