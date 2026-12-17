// The tests' fake host (PLAN.md §8): plays StreamEngine block by block with a transport that can
// loop, relocate, stop and change tempo, and checks every block's events. Also the chi-square
// helpers. Shared by test_stream.cpp and test_process.cpp.
#pragma once

#include "TestUtil.h"
#include "core/engine/StreamEngine.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

namespace testhost
{
    using namespace unztable;

    // The chi-square statistic's critical value at p = 0.01, by degrees of freedom.
    inline double chiCritical (int df)
    {
        static const double table[] = { 0.0, 6.635, 9.210, 11.345, 13.277, 15.086, 16.812, 18.475, 20.090,
                                        21.666, 23.209, 24.725, 26.217, 27.688, 29.141, 30.578,
                                        32.000, 33.409, 34.805, 36.191, 37.566 };
        return df >= 1 && df <= 20 ? table[df] : 1.0e9;
    }

    // Chi-square of observed counts against expected shares (only shares > 0 count).
    inline double chiSquare (const std::vector<long>& counts, const std::vector<double>& shares, long n, int& df)
    {
        double chi = 0.0;
        df = -1;
        for (size_t i = 0; i < counts.size(); ++i)
        {
            if (shares[i] <= 0.0)
                continue;
            const double expected = shares[i] * (double) n;
            const double d = (double) counts[i] - expected;
            chi += d * d / expected;
            ++df;
        }
        return chi;
    }

    struct Hit
    {
        int64_t sample = 0;
        int channel = 0, note = 0, velocity = 0;
        bool on = false;
        int block = 0;
        int source = 0;   // a note-on's MidiEvent::source (not compared)

        bool operator== (const Hit& o) const
        {
            return sample == o.sample && channel == o.channel && note == o.note && velocity == o.velocity && on == o.on;
        }
    };

    // A fake host: plays the engine block by block. ppq at a block's start is worked out from
    // the sample position (as hosts do), so it doesn't depend on the block size. It can loop
    // (wrapping at the first block at or after the loop end), relocate, stop and change tempo.
    // It checks every block's events: in range, sorted, no note-on for a sounding note and no
    // note-off for a silent one.
    struct Host
    {
        StreamEngine engine;
        Mood mood;
        double sampleRate = 48000.0, bpm = 120.0;
        bool playing = true;
        int numerator = 4, denominator = 4;
        bool reportBarStart = true;
        bool looping = false;
        double loopStart = 0.0, loopEnd = 4.0;

        int64_t pos = 0;                 // absolute samples
        double ppqBase = 0.0;            // ppq at posBase
        int64_t posBase = 0;
        int blockIndex = 0;

        std::vector<Hit> hits;
        std::vector<bool> sounding = std::vector<bool> (16 * 128, false);
        int errors = 0;
        std::string firstError;
        BlockEvents out;
        std::function<void (Host&)> beforeBlock;

        explicit Host (uint64_t seed = StreamGenerator::defaultSeed) : engine (seed) {}

        double spb() const { return sampleRate * 60.0 / bpm; }
        double ppq() const { return ppqBase + (double) (pos - posBase) / spb(); }

        void relocate (double newPpq) { ppqBase = newPpq; posBase = pos; }
        void setTempo (double newBpm) { ppqBase = ppq(); posBase = pos; bpm = newBpm; }
        void setPlaying (bool p)
        {
            if (playing == p)
                return;
            ppqBase = ppq();
            posBase = pos;
            playing = p;
        }

        void error (const std::string& what)
        {
            if (errors++ == 0)
                firstError = what;
        }

        void block (int n)
        {
            if (beforeBlock)
                beforeBlock (*this);
            if (playing && looping && ppq() >= loopEnd)
                relocate (loopStart + std::fmod (ppq() - loopStart, loopEnd - loopStart));

            Transport t;
            t.sampleRate = sampleRate;
            t.bpm = bpm;
            t.playing = playing;
            t.ppq = playing ? ppq() : ppqBase;
            t.numerator = numerator;
            t.denominator = denominator;
            if (reportBarStart)
            {
                t.hasBarStart = true;
                t.barStartPpq = std::floor (t.ppq / t.barLength() + 1.0e-9) * t.barLength();
            }
            engine.process (t, n, mood, out);

            int last = 0;
            for (const auto& e : out)
            {
                std::ostringstream where;
                where << "block " << blockIndex << " sample " << e.sample << " note " << e.note();
                if (e.sample < 0 || e.sample >= n)
                    error ("event outside the block: " + where.str());
                if (e.sample < last)
                    error ("events not sorted: " + where.str());
                last = e.sample;
                const size_t k = (size_t) (e.channel() * 128 + e.note());
                if (e.isNoteOn())
                {
                    if (sounding[k])
                        error ("note-on for a sounding note: " + where.str());
                    sounding[k] = true;
                }
                else if (e.isNoteOff())
                {
                    if (! sounding[k])
                        error ("note-off for a silent note: " + where.str());
                    sounding[k] = false;
                }
                hits.push_back ({ pos + e.sample, e.channel(), e.note(), e.velocity(), e.isNoteOn(), blockIndex, e.source });
            }
            if (out.dropped > 0)
                error ("events dropped (list full)");
            if (playing)
                pos += n;
            else
            {
                pos += n;
                posBase = pos;
            }
            ++blockIndex;
        }

        // Plays `beats` worth of samples at the current tempo, in blocks of `size`.
        void run (double beats, int size)
        {
            const auto until = pos + (int64_t) std::llround (beats * spb());
            while (pos < until)
                block ((int) std::min<int64_t> (size, until - pos));
        }

        int numSounding() const
        {
            int n = 0;
            for (bool s : sounding)
                n += s ? 1 : 0;
            return n;
        }

        std::vector<Hit> ons() const
        {
            std::vector<Hit> v;
            for (const auto& h : hits)
                if (h.on)
                    v.push_back (h);
            return v;
        }
    };

    inline Mood singleSlotMood (int num, int den)
    {
        Mood m;
        for (auto& t : m.time)
            t.weight = 0.0f;
        m.time[0] = { num, den, 100.0f };
        return m;
    }
}
