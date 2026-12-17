// Picks an index by weight from one uniform draw (PLAN.md §3.2). Plain C++, no allocation.
#pragma once

namespace unztable
{
    // The total of the positive weights (negative, zero and NaN weights count as 0).
    inline double totalWeight (const float* weights, int n) noexcept
    {
        double total = 0.0;
        for (int i = 0; i < n; ++i)
            if (weights[i] > 0.0f)
                total += static_cast<double> (weights[i]);
        return total;
    }

    // An index with probability weight / total, from u in [0, 1); -1 if no weight is positive.
    // A zero (or negative, or NaN) weight is never picked.
    inline int weightedPick (const float* weights, int n, double u) noexcept
    {
        const double total = totalWeight (weights, n);
        if (! (total > 0.0))
            return -1;
        const double target = u * total;
        double acc = 0.0;
        int last = -1;
        for (int i = 0; i < n; ++i)
        {
            if (! (weights[i] > 0.0f))
                continue;
            acc += static_cast<double> (weights[i]);
            last = i;
            if (target < acc)
                return i;
        }
        return last;   // u * total rounded up to the total
    }
}
