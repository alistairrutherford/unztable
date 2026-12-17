// Random numbers for the stream (PLAN.md §3.1). Plain C++, no allocation.
//
// Pcg32 is O'Neill's PCG-XSH-RR 64/32. StreamRng keeps one Pcg32 per draw site (time, pitch,
// bichord, velocity, ...), each its own sequence from the same seed. Every onset takes exactly
// one draw from each site it uses, whatever the parameters, so changing one parameter (say the
// note weights) never reshuffles another site's decisions (the rhythm).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace unztable
{
    class Pcg32
    {
    public:
        Pcg32() noexcept { seed (0x853c49e6748fea9bull, 0xda3e39cb94b95bdbull); }

        void seed (uint64_t initState, uint64_t sequence) noexcept
        {
            state = 0;
            inc = (sequence << 1u) | 1u;
            next();
            state += initState;
            next();
        }

        uint32_t next() noexcept
        {
            const uint64_t old = state;
            state = old * 6364136223846793005ull + inc;
            const auto xorshifted = static_cast<uint32_t> (((old >> 18u) ^ old) >> 27u);
            const auto rot = static_cast<uint32_t> (old >> 59u);
            return (xorshifted >> rot) | (xorshifted << ((32u - rot) & 31u));
        }

        // Uniform in [0, 1), 32 bits of resolution.
        double uniform() noexcept { return static_cast<double> (next()) * (1.0 / 4294967296.0); }

        // Uniform integer in [0, n), unbiased (Lemire's method). n = 0 gives 0.
        uint32_t below (uint32_t n) noexcept
        {
            if (n == 0)
                return 0;
            uint64_t m = static_cast<uint64_t> (next()) * n;
            auto low = static_cast<uint32_t> (m);
            if (low < n)
            {
                const uint32_t threshold = (0u - n) % n;
                while (low < threshold)
                {
                    m = static_cast<uint64_t> (next()) * n;
                    low = static_cast<uint32_t> (m);
                }
            }
            return static_cast<uint32_t> (m >> 32u);
        }

        bool operator== (const Pcg32& o) const noexcept { return state == o.state && inc == o.inc; }

    private:
        uint64_t state = 0, inc = 0;
    };

    // The draw sites, each with its own sequence. Append only: the order is part of what a
    // seed means.
    enum class Draw : int
    {
        Time,             // which rhythmic value
        Pitch,            // which note
        Bichord,          // whether a second note sounds
        BichordInterval,  // interval A or B
        Velocity,
        Delay,
        Length,
        Less,             // muting
        LivMem,           // live or buffer, for a live onset
        Buffer,           // a buffer event: whether it sounds, then whether Less mutes it
        count
    };

    class StreamRng
    {
    public:
        explicit StreamRng (uint64_t s = 0) noexcept { seed (s); }

        // Each site's state and sequence come from SplitMix64 over the seed: PCG sequences that
        // share a starting state and differ only in their increment are correlated.
        void seed (uint64_t s) noexcept
        {
            seedValue = s;
            uint64_t x = s;
            for (auto& stream : streams)
            {
                const uint64_t state = splitMix64 (x);
                const uint64_t sequence = splitMix64 (x);
                stream.seed (state, sequence);
            }
        }

        static uint64_t splitMix64 (uint64_t& x) noexcept
        {
            uint64_t z = (x += 0x9e3779b97f4a7c15ull);
            z = (z ^ (z >> 30u)) * 0xbf58476d1ce4e5b9ull;
            z = (z ^ (z >> 27u)) * 0x94d049bb133111ebull;
            return z ^ (z >> 31u);
        }

        uint64_t getSeed() const noexcept { return seedValue; }
        Pcg32& operator[] (Draw d) noexcept { return streams[static_cast<size_t> (d)]; }

    private:
        std::array<Pcg32, static_cast<size_t> (Draw::count)> streams;
        uint64_t seedValue = 0;
    };
}
