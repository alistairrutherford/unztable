#include "Parameters.h"

namespace unztable
{
    namespace
    {
        using Float = juce::AudioParameterFloat;
        using Int = juce::AudioParameterInt;
        using Bool = juce::AudioParameterBool;
        using Choice = juce::AudioParameterChoice;

        juce::ParameterID pid (const juce::String& id) { return { id, Parameters::versionHint }; }

        // 0-100 %, in steps of 0.1.
        std::unique_ptr<Float> percent (const juce::String& id, const juce::String& name, float defaultValue)
        {
            return std::make_unique<Float> (pid (id), name, juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), defaultValue,
                                            juce::AudioParameterFloatAttributes().withStringFromValueFunction (
                                                [] (float v, int) { return juce::String (v, 1) + " %"; }));
        }

        // A pool slot's weight: whole steps 0-100.
        std::unique_ptr<Int> weight (const juce::String& id, const juce::String& name, float defaultValue)
        {
            return std::make_unique<Int> (pid (id), name, 0, 100, juce::roundToInt (defaultValue));
        }

        juce::StringArray denominatorNames()
        {
            juce::StringArray names;
            for (const int d : timeDenominators)
                names.add ("1/" + juce::String (d));
            return names;
        }

        int denominatorIndex (int den)
        {
            for (size_t i = 0; i < timeDenominators.size(); ++i)
                if (timeDenominators[i] == den)
                    return (int) i;
            return 9;   // 16
        }

        juce::String semitones (int v) { return (v > 0 ? "+" : "") + juce::String (v) + " st"; }
    }

    juce::NormalisableRange<float> Parameters::ratioRange()
    {
        const auto from01 = [] (float, float, float x) { return (float) (Mood::minRatio * std::pow (16.0, (double) x)); };
        const auto to01 = [] (float, float, float v)
        {
            return (float) (std::log ((double) v / Mood::minRatio) / std::log (16.0));
        };
        return { (float) Mood::minRatio, (float) Mood::maxRatio, from01, to01 };
    }

    juce::String Parameters::noteName (int note)
    {
        return note < 0 ? juce::String ("Off") : juce::MidiMessage::getMidiNoteName (note, true, true, 3);
    }

    bool Parameters::isMoodParameter (const juce::String& id)
    {
        return id != ids::play && id != ids::thru && id != ids::keysInput && id != ids::latch
            && id != ids::bufferLength && id != ids::livMem;
    }

    std::vector<std::pair<juce::String, float>> Parameters::moodValues (const Mood& m)
    {
        std::vector<std::pair<juce::String, float>> v;
        v.reserve ((size_t) moodParameterCount);
        v.emplace_back (ids::ratio, (float) m.clampedRatio());
        for (int i = 0; i < numTimeSlots; ++i)
        {
            const auto& t = m.time[(size_t) i];
            v.emplace_back (ids::timeNum (i), (float) juce::jlimit (minNumerator, maxNumerator, t.numerator));
            v.emplace_back (ids::timeDen (i), (float) denominatorIndex (t.denominator));
            v.emplace_back (ids::timeWeight (i), (float) juce::roundToInt (juce::jlimit (0.0f, 100.0f, t.weight)));
        }
        for (int i = 0; i < numNoteSlots; ++i)
        {
            const auto& n = m.notes[(size_t) i];
            v.emplace_back (ids::note (i), (float) juce::jlimit (-1, 127, n.note));
            v.emplace_back (ids::noteWeight (i), (float) juce::roundToInt (juce::jlimit (0.0f, 100.0f, n.weight)));
        }
        const auto percentOf = [] (double x) { return (float) (unit (x) * 100.0); };
        v.emplace_back (ids::bichordChance, percentOf (m.bichordChance));
        v.emplace_back (ids::intervalA, (float) juce::jlimit (-Mood::maxInterval, Mood::maxInterval, m.intervalA));
        v.emplace_back (ids::intervalB, (float) juce::jlimit (-Mood::maxInterval, Mood::maxInterval, m.intervalB));
        v.emplace_back (ids::bichordSelection, percentOf (m.bichordSelection));
        v.emplace_back (ids::velocity, (float) juce::jlimit (1, 127, m.velocity));
        v.emplace_back (ids::varMode, (float) (int) m.velocityMode);
        v.emplace_back (ids::varAmount, (float) juce::jlimit (0, 127, m.velocityVariation));
        v.emplace_back (ids::less, percentOf (m.less));
        v.emplace_back (ids::delay, percentOf (m.delay));
        v.emplace_back (ids::delayRandom, m.delayRandom ? 1.0f : 0.0f);
        v.emplace_back (ids::delayDry, (float) (int) m.delayDry);
        v.emplace_back (ids::length, (float) (juce::jlimit (Mood::minLength, 1.0, m.length) * 100.0));
        v.emplace_back (ids::lengthRandom, m.lengthRandom ? 1.0f : 0.0f);
        int resyncIndex = 0;
        for (size_t i = 0; i < Mood::resyncChoices.size(); ++i)
            if (Mood::resyncChoices[i] == m.clampedResyncBars())
                resyncIndex = (int) i;
        v.emplace_back (ids::resync, (float) resyncIndex);
        jassert ((int) v.size() == moodParameterCount);
        return v;
    }

    juce::AudioProcessorValueTreeState::ParameterLayout Parameters::createLayout()
    {
        const Mood d;   // the defaults
        juce::AudioProcessorValueTreeState::ParameterLayout layout;

        // Global (5).
        layout.add (std::make_unique<Bool> (pid (ids::play), "Play", true));
        layout.add (std::make_unique<Bool> (pid (ids::thru), "Thru", false));
        layout.add (std::make_unique<Bool> (pid (ids::keysInput), "Keys Input", false));
        layout.add (std::make_unique<Bool> (pid (ids::latch), "Latch", true));
        layout.add (std::make_unique<Float> (pid (ids::ratio), "Ratio", ratioRange(), (float) d.ratio,
                                             juce::AudioParameterFloatAttributes().withStringFromValueFunction (
                                                 [] (float v, int) { return juce::String (v, 2) + "x"; })));

        // Time (24).
        for (int i = 0; i < numTimeSlots; ++i)
        {
            const auto& t = d.time[(size_t) i];
            const juce::String n = "Time " + juce::String (i + 1);
            layout.add (std::make_unique<Int> (pid (ids::timeNum (i)), n + " Num", minNumerator, maxNumerator, t.numerator));
            layout.add (std::make_unique<Choice> (pid (ids::timeDen (i)), n + " Den", denominatorNames(), denominatorIndex (t.denominator)));
            layout.add (weight (ids::timeWeight (i), n + " Weight", t.weight));
        }

        // Pitch (32).
        for (int i = 0; i < numNoteSlots; ++i)
        {
            const auto& s = d.notes[(size_t) i];
            const juce::String n = "Note " + juce::String (i + 1);
            layout.add (std::make_unique<Int> (pid (ids::note (i)), n, -1, 127, s.note, juce::AudioParameterIntAttributes()
                                                   .withStringFromValueFunction ([] (int v, int) { return noteName (v); })));
            layout.add (weight (ids::noteWeight (i), n + " Weight", s.weight));
        }

        // Bichords (4).
        const auto interval = juce::AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return semitones (v); });
        layout.add (percent (ids::bichordChance, "Bichord Chance", (float) d.bichordChance * 100.0f));
        layout.add (std::make_unique<Int> (pid (ids::intervalA), "Interval A", -Mood::maxInterval, Mood::maxInterval, d.intervalA, interval));
        layout.add (std::make_unique<Int> (pid (ids::intervalB), "Interval B", -Mood::maxInterval, Mood::maxInterval, d.intervalB, interval));
        layout.add (percent (ids::bichordSelection, "Selection", (float) d.bichordSelection * 100.0f));

        // Process (9).
        layout.add (std::make_unique<Int> (pid (ids::velocity), "Velocity", 1, 127, d.velocity));
        layout.add (std::make_unique<Choice> (pid (ids::varMode), "Var Mode", juce::StringArray { "Add", "Subtract", "Both" },
                                              (int) d.velocityMode));
        layout.add (std::make_unique<Int> (pid (ids::varAmount), "Var Amount", 0, 127, d.velocityVariation));
        layout.add (percent (ids::less, "Less", (float) d.less * 100.0f));
        layout.add (percent (ids::delay, "Delay", (float) d.delay * 100.0f));
        layout.add (std::make_unique<Bool> (pid (ids::delayRandom), "Delay Random", d.delayRandom));
        layout.add (std::make_unique<Choice> (pid (ids::delayDry), "Delay Dry", juce::StringArray { "Mute", "Play" }, (int) d.delayDry));
        layout.add (std::make_unique<Float> (pid (ids::length), "Length", juce::NormalisableRange<float> (1.0f, 100.0f, 0.1f),
                                             (float) d.length * 100.0f,
                                             juce::AudioParameterFloatAttributes().withStringFromValueFunction (
                                                 [] (float v, int) { return juce::String (v, 1) + " %"; })));
        layout.add (std::make_unique<Bool> (pid (ids::lengthRandom), "Length Random", d.lengthRandom));

        // Memory (2).
        juce::StringArray bars;
        int barsIndex = 0;
        for (size_t i = 0; i < Mood::bufferBarChoices.size(); ++i)
        {
            const int b = Mood::bufferBarChoices[i];
            bars.add (juce::String (b) + (b == 1 ? " bar" : " bars"));
            if (b == d.bufferBars)
                barsIndex = (int) i;
        }
        layout.add (std::make_unique<Choice> (pid (ids::bufferLength), "Buffer Length", bars, barsIndex));
        layout.add (percent (ids::livMem, "Liv-Mem", (float) d.livMem * 100.0f));

        // Appended in v1.1 (the list is frozen; PLAN.md §4, §10).
        juce::StringArray resync;
        for (const int b : Mood::resyncChoices)
            resync.add (b == 0 ? juce::String ("Off") : juce::String (b) + (b == 1 ? " bar" : " bars"));
        layout.add (std::make_unique<Choice> (juce::ParameterID { ids::resync, 2 }, "Re-sync", resync, 0));   // version hint 2: new in 1.1

        return layout;
    }

    ParameterReader::ParameterReader (juce::AudioProcessorValueTreeState& s)
    {
        const auto raw = [&s] (const juce::String& id)
        {
            auto* p = s.getRawParameterValue (id);
            jassert (p != nullptr);
            return p;
        };
        play_ = raw (ids::play);
        thru_ = raw (ids::thru);
        keysInput_ = raw (ids::keysInput);
        latch_ = raw (ids::latch);
        ratio_ = raw (ids::ratio);
        for (int i = 0; i < numTimeSlots; ++i)
        {
            timeNum_[(size_t) i] = raw (ids::timeNum (i));
            timeDen_[(size_t) i] = raw (ids::timeDen (i));
            timeWeight_[(size_t) i] = raw (ids::timeWeight (i));
        }
        for (int i = 0; i < numNoteSlots; ++i)
        {
            note_[(size_t) i] = raw (ids::note (i));
            noteWeight_[(size_t) i] = raw (ids::noteWeight (i));
        }
        bichordChance_ = raw (ids::bichordChance);
        intervalA_ = raw (ids::intervalA);
        intervalB_ = raw (ids::intervalB);
        bichordSelection_ = raw (ids::bichordSelection);
        velocity_ = raw (ids::velocity);
        varMode_ = raw (ids::varMode);
        varAmount_ = raw (ids::varAmount);
        less_ = raw (ids::less);
        delay_ = raw (ids::delay);
        delayRandom_ = raw (ids::delayRandom);
        delayDry_ = raw (ids::delayDry);
        length_ = raw (ids::length);
        lengthRandom_ = raw (ids::lengthRandom);
        bufferLength_ = raw (ids::bufferLength);
        livMem_ = raw (ids::livMem);
        resync_ = raw (ids::resync);
    }

    void ParameterReader::readInto (Mood& m) const noexcept
    {
        m.ratio = (double) get (ratio_);
        for (size_t i = 0; i < (size_t) numTimeSlots; ++i)
        {
            m.time[i].numerator = getInt (timeNum_[i]);
            m.time[i].denominator = timeDenominators[(size_t) juce::jlimit (0, (int) timeDenominators.size() - 1, getInt (timeDen_[i]))];
            m.time[i].weight = (float) getInt (timeWeight_[i]);
        }
        for (size_t i = 0; i < (size_t) numNoteSlots; ++i)
        {
            m.notes[i].note = getInt (note_[i]);
            m.notes[i].weight = (float) getInt (noteWeight_[i]);
        }
        m.bichordChance = get (bichordChance_) / 100.0;
        m.intervalA = getInt (intervalA_);
        m.intervalB = getInt (intervalB_);
        m.bichordSelection = get (bichordSelection_) / 100.0;
        m.velocity = getInt (velocity_);
        m.velocityMode = (VelocityMode) juce::jlimit (0, 2, getInt (varMode_));
        m.velocityVariation = getInt (varAmount_);
        m.less = get (less_) / 100.0;
        m.delay = get (delay_) / 100.0;
        m.delayRandom = on (delayRandom_);
        m.delayDry = (DelayDry) juce::jlimit (0, 1, getInt (delayDry_));
        m.length = get (length_) / 100.0;
        m.lengthRandom = on (lengthRandom_);
        m.bufferBars = Mood::bufferBarChoices[(size_t) juce::jlimit (0, (int) Mood::bufferBarChoices.size() - 1, getInt (bufferLength_))];
        m.livMem = get (livMem_) / 100.0;
        m.resyncBars = Mood::resyncChoices[(size_t) juce::jlimit (0, (int) Mood::resyncChoices.size() - 1, getInt (resync_))];
    }
}
