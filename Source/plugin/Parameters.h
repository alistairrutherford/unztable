// The host parameters (PLAN.md §4): 77, in the plan's order (Re-sync, the 77th, appended in 1.1). **Frozen** since Phase 4: Live
// keeps a plug-in's parameter list in its sets (§2, point 5), so IDs, order, ranges and
// defaults never change; new parameters are only ever appended. Tests/fixtures/parameters.txt
// holds the list, and the snapshot test fails on any change but an append.
//
// Percentages are 0-100 here and 0-1 in the Mood. The defaults are the default Mood's.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "../core/engine/KeysInput.h"
#include "../core/engine/Mood.h"
#include <array>
#include <atomic>
#include <utility>
#include <vector>

namespace unztable
{
    namespace ids
    {
        inline const juce::String play = "play", thru = "thru", keysInput = "keysInput", latch = "latch", ratio = "ratio";
        inline juce::String timeNum (int slot) { return "time" + juce::String (slot + 1) + "Num"; }
        inline juce::String timeDen (int slot) { return "time" + juce::String (slot + 1) + "Den"; }
        inline juce::String timeWeight (int slot) { return "time" + juce::String (slot + 1) + "Weight"; }
        inline juce::String note (int slot) { return "note" + juce::String (slot + 1); }
        inline juce::String noteWeight (int slot) { return "note" + juce::String (slot + 1) + "Weight"; }
        inline const juce::String bichordChance = "bichordChance", intervalA = "intervalA", intervalB = "intervalB",
                                  bichordSelection = "bichordSelection";
        inline const juce::String velocity = "velocity", varMode = "varMode", varAmount = "varAmount", less = "less",
                                  delay = "delay", delayRandom = "delayRandom", delayDry = "delayDry", length = "length",
                                  lengthRandom = "lengthRandom";
        inline const juce::String bufferLength = "bufferLength", livMem = "livMem";
        inline const juce::String resync = "resync";   // v1.1, appended
    }

    struct Parameters
    {
        static constexpr int count = 77;
        static constexpr int versionHint = 1;

        static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

        // Ratio's range: 0.25-4 on a log scale, 1 in the middle.
        static juce::NormalisableRange<float> ratioRange();

        // A note's name as Live shows it (C3 = 60), or "Off" for -1.
        static juce::String noteName (int note);

        // Moods (PLAN.md §3.6): every parameter but Play, Thru, Keys Input, Latch and the Memory
        // section (Buffer Length, Liv-Mem), so a mood leaves the performance and the buffer alone.
        static bool isMoodParameter (const juce::String& id);
        static constexpr int moodParameterCount = 71;

        // A mood's values for the mood parameters, as plain values (a choice's index, a bool's
        // 0 or 1, a percentage 0-100), in the parameters' order.
        static std::vector<std::pair<juce::String, float>> moodValues (const Mood&);
    };

    // The parameters' values, read lock-free on the audio thread (and anywhere else).
    class ParameterReader
    {
    public:
        explicit ParameterReader (juce::AudioProcessorValueTreeState&);

        bool play() const noexcept { return on (play_); }
        bool thru() const noexcept { return on (thru_); }
        bool keysInput() const noexcept { return on (keysInput_); }
        bool latch() const noexcept { return on (latch_); }

        // Every Mood field the parameters set (channel and the rest keep `m`'s values).
        void readInto (Mood& m) const noexcept;

    private:
        static bool on (const std::atomic<float>* p) noexcept { return p->load (std::memory_order_relaxed) >= 0.5f; }
        static float get (const std::atomic<float>* p) noexcept { return p->load (std::memory_order_relaxed); }
        static int getInt (const std::atomic<float>* p) noexcept { return juce::roundToInt (get (p)); }

        const std::atomic<float>* play_ = nullptr;
        const std::atomic<float>* thru_ = nullptr;
        const std::atomic<float>* keysInput_ = nullptr;
        const std::atomic<float>* latch_ = nullptr;
        const std::atomic<float>* ratio_ = nullptr;
        std::array<const std::atomic<float>*, numTimeSlots> timeNum_ {}, timeDen_ {}, timeWeight_ {};
        std::array<const std::atomic<float>*, numNoteSlots> note_ {}, noteWeight_ {};
        const std::atomic<float>* bichordChance_ = nullptr;
        const std::atomic<float>* intervalA_ = nullptr;
        const std::atomic<float>* intervalB_ = nullptr;
        const std::atomic<float>* bichordSelection_ = nullptr;
        const std::atomic<float>* velocity_ = nullptr;
        const std::atomic<float>* varMode_ = nullptr;
        const std::atomic<float>* varAmount_ = nullptr;
        const std::atomic<float>* less_ = nullptr;
        const std::atomic<float>* delay_ = nullptr;
        const std::atomic<float>* delayRandom_ = nullptr;
        const std::atomic<float>* delayDry_ = nullptr;
        const std::atomic<float>* length_ = nullptr;
        const std::atomic<float>* lengthRandom_ = nullptr;
        const std::atomic<float>* bufferLength_ = nullptr;
        const std::atomic<float>* livMem_ = nullptr;
        const std::atomic<float>* resync_ = nullptr;
    };
}
