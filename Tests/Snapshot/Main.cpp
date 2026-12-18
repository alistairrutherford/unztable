// The snapshot app (PLAN.md §8): the real processor and editor without a host.
//
//   1. snapshots   the editor at its default size (860×560), its smallest (720×480) and a large
//                  one (1200×800), in the light skin, and playing (the trace and the loop with
//                  live and buffer notes), each compared with Tests/fixtures/snapshot/*.png (at
//                  most 0.5% of pixels may differ by more than 24 levels: font rendering moves a
//                  little between macOS versions)
//   2. parameters  77 (76 frozen since Phase 4, Re-sync appended in 1.1): Tests/fixtures/parameters.txt lists them (index, ID, name, steps,
//                  default, range) and the list may only grow at its end; the defaults are the
//                  default Mood's; every value has a text
//   3. engine      the processor's notes are the core engine's, block for block, fed the same
//                  transport; Play off, a stopped transport and bypass end every note
//   4. thru, keys  Thru passes the input (notes, CC, pitch bend, SysEx) at its sample positions;
//                  off, the input is consumed; bypassed it always passes; Keys Input plays the
//                  held notes, with Latch
//   5. layout      stereo and mono outputs are accepted, an input bus isn't
//   6. state       parameters, seed and buffer restore into a new instance and save back
//                  identically; a restored frozen buffer plays the same notes; a version 1 state
//                  gives the defaults; empty, garbage and foreign data are ignored
//   7. realtime    no allocation in processBlock with everything running (a malloc hook counts
//                  every one on the audio thread); random automation leaves no stuck notes;
//                  64 instances made and destroyed
//   8. editor      every parameter has a control, inside the window at its smallest and default
//                  sizes, apart from every other one and found by the mouse at its centre (the
//                  Info View then names it); every control and display has an Info View entry;
//                  drawing weights, Fill, steppers; size and skin saved with the set; the trace
//                  shows the notes sent, live and from the buffer
//   9. export      the file the handle drags: in the export folder, named by the mood, its bars and seed,
//                  the renderer's notes for that seed at the host's tempo and meter; Keys Input's
//                  notes; the memory (looped) or why not; old files cleared; bars and source
//                  saved with the set
//  10. moods       every factory mood loads: the mood parameters set, Play, Thru, Keys Input,
//                  Latch, Buffer Length, Liv-Mem and the buffer left alone, the stream going on;
//                  "edited" after a change; a saved mood is a file that loads back exactly; a
//                  factory name is refused; the mood and "edited" saved with the set; a state
//                  from before moods is Init's; the mood bar steps and names it; the export is named by it
//  11. re-sync     (1.1) the parameter's values, read by the engine, a note on each N-bar downbeat
//                  at Ratio 1.06, kept by moods (Off from factory moods and 1.0 files)
//  12. clock       (1.1) the Standalone's internal clock: nothing in a host without a transport;
//                  the same notes as a host from beat 0 at 120 and at 90 bpm; Play off and on
//                  restarts from bar 1; a host transport wins; the tempo's range and state; the
//                  tempo in the top bar only on the clock, fitting at 720 px; an image of it
//
//   UnzTableSnapshot <fixtures dir> <output dir> [--update | --update-parameters | --no-pixels]
//
// --update writes new reference images. --update-parameters rewrites the parameter list (only
// after appending parameters: the frozen part must not change). --no-pixels renders the
// snapshots without comparing them. The images of this run are always written to the output
// dir, for a look.
#include <juce_audio_processors/juce_audio_processors.h>
#include "../../Source/plugin/UnzTableProcessor.h"
#include "../../Source/core/engine/FactoryMoods.h"
#include "../../Source/ui/UnzTableEditor.h"
#include <iostream>
#include <set>
#include <pthread.h>

using namespace unztable;

// Every allocation the watched thread makes (malloc, realloc, new: libmalloc's logger hook sees
// them all). Only a pthread_t compare inside: the hook runs within malloc.
extern "C" void (*malloc_logger) (uint32_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uint32_t);

namespace
{
    std::atomic<pthread_t> allocWatched { nullptr };
    std::atomic<int> allocCount { 0 };

    void allocLogger (uint32_t type, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uint32_t)
    {
        if ((type & 2) != 0 && allocWatched.load (std::memory_order_relaxed) == pthread_self())   // 2: an allocation
            allocCount.fetch_add (1, std::memory_order_relaxed);
    }

    // Counts the allocations this thread makes while it lives.
    struct AllocWatch
    {
        AllocWatch() { malloc_logger = allocLogger; allocWatched = pthread_self(); }
        ~AllocWatch() { allocWatched = nullptr; }
    };

    int failures = 0;
    bool comparePixels = true;

    void check (bool ok, const juce::String& what)
    {
        std::cout << (ok ? "  PASS  " : "  FAIL  ") << what << std::endl;
        failures += ok ? 0 : 1;
    }

    // Fraction of pixels that differ by more than `tolerance` in any channel (1 if sizes differ).
    double difference (const juce::Image& a, const juce::Image& b, int tolerance)
    {
        if (a.getWidth() != b.getWidth() || a.getHeight() != b.getHeight())
            return 1.0;
        const juce::Image::BitmapData da (a, juce::Image::BitmapData::readOnly), db (b, juce::Image::BitmapData::readOnly);
        long differing = 0;
        for (int y = 0; y < a.getHeight(); ++y)
            for (int x = 0; x < a.getWidth(); ++x)
            {
                const auto ca = da.getPixelColour (x, y), cb = db.getPixelColour (x, y);
                const int d = juce::jmax (std::abs (ca.getRed() - cb.getRed()), std::abs (ca.getGreen() - cb.getGreen()),
                                          std::abs (ca.getBlue() - cb.getBlue()));
                differing += d > tolerance ? 1 : 0;
            }
        return (double) differing / ((double) a.getWidth() * a.getHeight());
    }

    void snapshot (UnzTableEditor& editor, const juce::String& name, const juce::File& fixtures, const juce::File& out, bool update)
    {
        editor.refreshNow();
        const auto image = editor.createComponentSnapshot (editor.getLocalBounds(), true, 1.0f);
        const auto write = [&image] (const juce::File& f)
        {
            f.deleteFile();
            juce::FileOutputStream s (f);
            juce::PNGImageFormat().writeImageToStream (image, s);
        };
        write (out.getChildFile (name + ".png"));

        const auto reference = fixtures.getChildFile (name + ".png");
        if (! comparePixels)
        {
            check (image.isValid() && image.getWidth() == editor.getWidth(), name + ": rendered (pixels not compared)");
            return;
        }
        if (update || ! reference.existsAsFile())
        {
            write (reference);
            check (true, name + ": reference written (" + reference.getFullPathName() + ")");
            return;
        }
        const double d = difference (image, juce::ImageFileFormat::loadFrom (reference), 24);
        check (d <= 0.005, name + ": " + juce::String (d * 100.0, 3) + "% of pixels differ from the reference");
    }

    // A buffer of mixed events at spread sample positions.
    juce::MidiBuffer mixedInput()
    {
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        midi.addEvent (juce::MidiMessage::controllerEvent (2, 74, 33), 17);
        midi.addEvent (juce::MidiMessage::pitchWheel (1, 12000), 100);
        const juce::uint8 sysex[] = { 0x7d, 0x01, 0x02, 0x03 };
        midi.addEvent (juce::MidiMessage::createSysExMessage (sysex, (int) sizeof (sysex)), 200);
        midi.addEvent (juce::MidiMessage::noteOn (16, 127, (juce::uint8) 1), 300);
        midi.addEvent (juce::MidiMessage::noteOff (1, 60), 511);
        return midi;
    }

    bool sameEvents (const juce::MidiBuffer& a, const juce::MidiBuffer& b)
    {
        if (a.getNumEvents() != b.getNumEvents())
            return false;
        auto ia = a.begin(), ib = b.begin();
        for (; ia != a.end(); ++ia, ++ib)
        {
            const auto ma = (*ia).getMessage(), mb = (*ib).getMessage();
            if ((*ia).samplePosition != (*ib).samplePosition || ma.getRawDataSize() != mb.getRawDataSize()
                || std::memcmp (ma.getRawData(), mb.getRawData(), (size_t) ma.getRawDataSize()) != 0)
                return false;
        }
        return true;
    }

    bool silent (const juce::AudioBuffer<float>& audio)
    {
        for (int c = 0; c < audio.getNumChannels(); ++c)
            if (audio.getMagnitude (c, 0, audio.getNumSamples()) != 0.0f)
                return false;
        return true;
    }

    //==============================================================================================
    // A host's transport: plays from a ppq at a tempo, advancing by each block's samples.
    struct FakePlayHead : juce::AudioPlayHead
    {
        bool playing = true;
        double ppq = 0.0, bpm = 120.0, sampleRate = 48000.0;
        int numerator = 4, denominator = 4;

        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setIsPlaying (playing);
            info.setPpqPosition (ppq);
            info.setBpm (bpm);
            info.setTimeSignature (TimeSignature { numerator, denominator });
            const double bar = numerator * 4.0 / denominator;
            info.setPpqPositionOfLastBarStart (std::floor (ppq / bar + 1.0e-9) * bar);
            return info;
        }

        Transport transport() const
        {
            Transport t;
            t.sampleRate = sampleRate;
            t.playing = playing;
            t.ppq = ppq;
            t.bpm = bpm;
            t.numerator = numerator;
            t.denominator = denominator;
            t.hasBarStart = true;
            const double bar = t.barLength();
            t.barStartPpq = std::floor (ppq / bar + 1.0e-9) * bar;
            return t;
        }

        void advance (int samples)
        {
            if (playing)
                ppq += samples * bpm / (60.0 * sampleRate);
        }
    };

    // A processor with a play head, ready to play.
    struct Rig
    {
        std::unique_ptr<UnzTableProcessor> p = std::make_unique<UnzTableProcessor>();
        FakePlayHead head;
        juce::AudioBuffer<float> audio { 2, 4096 };
        int64_t pos = 0;
        std::vector<std::pair<int64_t, juce::MidiMessage>> out;   // everything sent, absolute samples
        std::array<bool, 16 * 128> sounding {};
        int errors = 0;

        explicit Rig (int maxBlock = 4096)
        {
            p->setPlayConfigDetails (0, 2, head.sampleRate, maxBlock);
            p->prepareToPlay (head.sampleRate, maxBlock);
            p->setPlayHead (&head);
        }

        void set (const juce::String& id, float value)
        {
            auto* param = p->getParameterState().getParameter (id);
            param->setValueNotifyingHost (param->convertTo0to1 (value));
        }

        // One block: input `in` (if any), returns the output.
        juce::MidiBuffer block (int n, juce::MidiBuffer in = {}, bool bypassed = false)
        {
            juce::AudioBuffer<float> a (audio.getArrayOfWritePointers(), 2, n);
            if (bypassed)
                p->processBlockBypassed (a, in);
            else
                p->processBlock (a, in);
            for (const auto meta : in)
            {
                const auto m = meta.getMessage();
                if (meta.samplePosition < 0 || meta.samplePosition >= n)
                    ++errors;
                if (m.isNoteOn() || m.isNoteOff())
                {
                    const size_t k = (size_t) ((m.getChannel() - 1) * 128 + m.getNoteNumber());
                    if (m.isNoteOn() == sounding[k])
                        ++errors;   // on while sounding, or off while silent
                    sounding[k] = m.isNoteOn();
                }
                out.emplace_back (pos + meta.samplePosition, m);
            }
            pos += n;
            head.advance (n);
            return in;
        }

        void run (double beats, int size)
        {
            const auto until = pos + (int64_t) std::llround (beats * head.sampleRate * 60.0 / head.bpm);
            while (pos < until)
                block ((int) std::min<int64_t> (size, until - pos));
        }

        int numSounding() const { return (int) std::count (sounding.begin(), sounding.end(), true); }

        std::vector<int> notesOn() const
        {
            std::vector<int> v;
            for (const auto& [at, m] : out)
                if (m.isNoteOn())
                    v.push_back (m.getNoteNumber());
            return v;
        }
    };

    //==============================================================================================
    juce::String describe (juce::RangedAudioParameter& p, int index)
    {
        const auto& r = p.getNormalisableRange();
        return juce::String (index) + " " + p.getParameterID() + " | " + p.getName (64) + " | " + juce::String (p.getNumSteps())
             + " steps | default " + p.getText (p.getDefaultValue(), 64) + " | " + juce::String (r.start) + " .. " + juce::String (r.end);
    }

    void testParameters (const juce::File& fixturesRoot, bool update)
    {
        std::cout << "== parameters ==\n";
        UnzTableProcessor p;
        const auto& params = p.getParameters();
        check (params.size() == Parameters::count, juce::String (params.size()) + " parameters (PLAN.md, section 4: 76, and Re-sync appended in 1.1)");

        juce::StringArray lines;
        bool allRanged = true;
        for (int i = 0; i < params.size(); ++i)
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (params[i]))
                lines.add (describe (*r, i));
            else
                allRanged = false;
        check (allRanged, "every parameter has an ID");

        const auto fixture = fixturesRoot.getChildFile ("parameters.txt");
        if (update || ! fixture.existsAsFile())
        {
            fixture.replaceWithText (lines.joinIntoString ("\n") + "\n");
            check (true, "parameter list written (" + fixture.getFullPathName() + ")");
        }
        else
        {
            juce::StringArray frozen;
            frozen.addLines (fixture.loadFileAsString().trimEnd());
            int firstDiff = -1;
            for (int i = 0; i < frozen.size() && firstDiff < 0; ++i)
                if (i >= lines.size() || lines[i] != frozen[i])
                    firstDiff = i;
            check (firstDiff < 0 && lines.size() >= frozen.size(),
                   "the list matches Tests/fixtures/parameters.txt (" + juce::String (frozen.size()) + " frozen"
                       + (lines.size() > frozen.size() ? ", " + juce::String (lines.size() - frozen.size()) + " appended" : juce::String())
                       + (firstDiff >= 0 ? "; first difference at " + juce::String (firstDiff) + ": " + lines[firstDiff] : juce::String()) + ")");
        }

        const Mood m = p.moodFromParameters(), d;
        bool same = m.ratio == d.ratio && m.bichordChance == d.bichordChance && m.intervalA == d.intervalA && m.intervalB == d.intervalB
                 && m.bichordSelection == d.bichordSelection && m.velocity == d.velocity && m.velocityMode == d.velocityMode
                 && m.velocityVariation == d.velocityVariation && m.less == d.less && m.delay == d.delay
                 && m.delayRandom == d.delayRandom && m.delayDry == d.delayDry && std::abs (m.length - d.length) < 1e-9
                 && m.lengthRandom == d.lengthRandom && m.bufferBars == d.bufferBars && m.livMem == d.livMem
                 && m.resyncBars == d.resyncBars;
        for (size_t i = 0; i < m.time.size(); ++i)
            same &= m.time[i].numerator == d.time[i].numerator && m.time[i].denominator == d.time[i].denominator
                 && m.time[i].weight == d.time[i].weight;
        for (size_t i = 0; i < m.notes.size(); ++i)
            same &= m.notes[i].note == d.notes[i].note && m.notes[i].weight == d.notes[i].weight;
        check (same, "the defaults are the default mood (PLAN.md, section 3.2)");

        auto& s = p.getParameterState();
        check (s.getParameter (ids::ratio)->getValue() == 0.5f && s.getParameter (ids::ratio)->getText (0.0f, 16) == "0.25x"
                   && s.getParameter (ids::ratio)->getText (1.0f, 16) == "4.00x",
               "Ratio: 0.25x-4x on a log scale, 1x in the middle");
        check (s.getParameter (ids::note (11))->getCurrentValueAsText() == "Off" && s.getParameter (ids::note (0))->getCurrentValueAsText() == "C3"
                   && s.getParameter (ids::timeDen (0))->getCurrentValueAsText() == "1/16"
                   && s.getParameter (ids::intervalA)->getCurrentValueAsText() == "+7 st"
                   && s.getParameter (ids::bufferLength)->getCurrentValueAsText() == "4 bars",
               "values read as Live will show them (C3, Off, 1/16, +7 st, 4 bars)");

        // Live shows "<text> <label>": the texts carry their units, so no parameter has a label
        // (with one, Live showed "0.0 % %").
        bool noLabels = true;
        for (auto* param : params)
            noLabels &= param->getLabel().isEmpty();
        check (noLabels, "no unit labels (the texts carry the units, so Live doesn't show them twice)");

        // Every parameter at its extremes reads into a mood the engine accepts.
        bool sane = true;
        for (const float v : { 0.0f, 1.0f })
        {
            for (auto* param : params)
                param->setValueNotifyingHost (v);
            const Mood x = p.moodFromParameters();
            sane &= x.clampedRatio() >= Mood::minRatio && x.velocity >= 1 && x.length >= 0.01 && x.length <= 1.0
                  && x.bufferBars >= 1 && x.livMem >= 0.0 && x.livMem <= 1.0;
        }
        check (sane, "every parameter at 0 and at 1 gives a mood in range");
    }

    //==============================================================================================
    void testEngine()
    {
        std::cout << "== engine ==\n";
        {
            // The processor against the core engine, fed the same transport and mood.
            Rig r;
            r.set (ids::bichordChance, 30.0f);
            r.set (ids::delay, 40.0f);
            r.set (ids::delayRandom, 1.0f);
            r.set (ids::varAmount, 20.0f);
            r.set (ids::less, 10.0f);
            r.set (ids::length, 60.0f);
            r.set (ids::ratio, 0.9f);
            r.p->setSeed (77);
            const Mood mood = r.p->moodFromParameters();

            StreamEngine reference (77);
            BlockEvents events;
            FakePlayHead head = r.head;
            std::vector<std::pair<int64_t, std::array<juce::uint8, 3>>> expected, got;
            int64_t pos = 0;
            const int sizes[] = { 512, 128, 1000, 64, 2048, 333 };
            for (int b = 0; b < 400; ++b)
            {
                const int n = sizes[b % 6];
                reference.process (head.transport(), n, mood, events);
                for (const auto& e : events)
                    expected.push_back ({ pos + e.sample, { e.status, e.data1, e.data2 } });
                head.advance (n);
                r.block (n);
                pos += n;
            }
            for (const auto& [at, m] : r.out)
                got.push_back ({ at, { m.getRawData()[0], m.getRawData()[1], m.getRawData()[2] } });
            check (! expected.empty() && got == expected && r.errors == 0,
                   "the processor's notes are the core engine's, event for event (" + juce::String ((int) got.size()) + " events, blocks of 64-2048)");
            int ons = 0;
            for (const auto& [at, m] : r.out)
                ons += m.isNoteOn() ? 1 : 0;
            check (ons > 20 && r.p->notesOut.load() == (uint32_t) ons, "the Out counter counts its note-ons (" + juce::String (ons) + ")");
        }
        {
            Rig r;
            r.run (8.0, 512);
            const auto playing = r.out.size();
            r.set (ids::play, 0.0f);
            r.block (512);
            const auto offs = r.numSounding();
            r.run (8.0, 512);
            check (playing > 10 && offs == 0 && r.errors == 0, "Play off ends every note");
            const auto silentFrom = r.out.size();
            r.run (8.0, 512);
            check (r.out.size() == silentFrom, "and nothing plays while it is off");
            r.set (ids::play, 1.0f);
            r.run (8.0, 512);
            check (r.out.size() > silentFrom && r.errors == 0, "on again, the stream plays on");

            r.head.playing = false;
            r.block (512);
            check (r.numSounding() == 0 && r.errors == 0, "a stopped transport ends every note");
            r.head.playing = true;
            r.run (4.0, 512);
            r.block (512, {}, true);
            check (r.numSounding() == 0 && r.errors == 0, "bypass ends every note");
        }
        {
            Rig r;
            r.p->setPlayHead (nullptr);
            r.run (8.0, 512);
            check (r.out.empty(), "no transport (the Standalone app): nothing plays");
        }
    }

    //==============================================================================================
    void testThruAndKeys()
    {
        std::cout << "== thru ==\n";
        {
            Rig r;
            r.head.playing = false;
            juce::AudioBuffer<float> audio (2, 512);
            for (int c = 0; c < 2; ++c)
                juce::FloatVectorOperations::fill (audio.getWritePointer (c), 0.5f, 512);
            auto midi = mixedInput();
            r.p->processBlock (audio, midi);
            check (midi.isEmpty() && silent (audio), "Thru off (the default): the input is consumed, the audio silent");
            check (r.p->eventsIn.load() == 6, "the In counter counts the 6 events");

            r.set (ids::thru, 1.0f);
            midi = mixedInput();
            r.p->processBlock (audio, midi);
            check (sameEvents (midi, mixedInput()), "Thru on: every event comes out unchanged at its sample position (notes, CC, pitch bend, SysEx, channel 16)");

            r.set (ids::thru, 0.0f);
            auto bypassed = mixedInput();
            r.p->processBlockBypassed (audio, bypassed);
            check (sameEvents (bypassed, mixedInput()), "bypassed, every event passes whatever Thru is");

            juce::MidiBuffer empty;
            juce::AudioBuffer<float> none (2, 0);
            r.p->processBlock (none, empty);
            check (empty.isEmpty(), "a zero-length block with no MIDI gives no MIDI");

            check (r.p->acceptsMidi() && r.p->producesMidi() && ! r.p->isMidiEffect(), "an instrument that takes and produces MIDI (PLAN.md, section 2)");
            check (r.p->getName() == "UnzTable" && r.p->getNumPrograms() == 1 && r.p->getProgramName (0) == "Init", "name and the one program");
        }
        {
            Rig r;
            r.set (ids::thru, 1.0f);
            juce::MidiBuffer in;
            in.addEvent (juce::MidiMessage::controllerEvent (1, 1, 64), 100);
            in.addEvent (juce::MidiMessage::noteOn (2, 30, (juce::uint8) 90), 200);
            r.run (4.0, 512);
            const auto out = r.block (512, in);
            int stream = 0;
            bool cc = false, note = false;
            for (const auto meta : out)
            {
                const auto m = meta.getMessage();
                cc |= m.isController() && meta.samplePosition == 100;
                note |= m.isNoteOn() && m.getChannel() == 2 && m.getNoteNumber() == 30 && meta.samplePosition == 200;
                stream += m.isNoteOn() && m.getChannel() == 1 ? 1 : 0;
            }
            check (cc && note, "Thru on while playing: the input is merged with the stream at its positions");
        }

        std::cout << "== Keys Input ==\n";
        {
            Rig r;
            r.set (ids::keysInput, 1.0f);
            juce::MidiBuffer keys;
            keys.addEvent (juce::MidiMessage::noteOn (1, 50, (juce::uint8) 100), 0);
            keys.addEvent (juce::MidiMessage::noteOn (1, 57, (juce::uint8) 100), 0);
            r.block (512, keys);
            r.run (16.0, 512);
            juce::MidiBuffer release;
            release.addEvent (juce::MidiMessage::noteOff (1, 50), 0);
            release.addEvent (juce::MidiMessage::noteOff (1, 57), 0);
            r.block (512, release);
            const auto held = r.out.size();
            r.run (16.0, 512);
            const auto notes = r.notesOn();
            const bool onlyHeld = std::all_of (notes.begin(), notes.end(), [] (int n) { return n == 50 || n == 57; });
            check (! notes.empty() && onlyHeld && r.out.size() > held + 10 && r.errors == 0,
                   "Keys Input plays the held notes (50, 57) and, latched, goes on after they're released");

            r.set (ids::latch, 0.0f);
            r.run (1.0, 512);
            const auto unlatched = r.out.size();
            r.run (16.0, 512);
            int ons = 0;
            for (size_t i = unlatched; i < r.out.size(); ++i)
                ons += r.out[i].second.isNoteOn() ? 1 : 0;
            check (ons == 0, "Latch off with nothing held: silence");

            r.set (ids::keysInput, 0.0f);
            r.run (16.0, 512);
            const auto all = r.notesOn();
            check (std::any_of (all.begin() + (long) notes.size(), all.end(), [] (int n) { return n != 50 && n != 57; }),
                   "Keys Input off: the Notes pool plays again");
        }
    }

    void testLayout()
    {
        std::cout << "== layout ==\n";
        UnzTableProcessor p;
        juce::AudioProcessor::BusesLayout stereo, mono, withInput;
        stereo.outputBuses.add (juce::AudioChannelSet::stereo());
        mono.outputBuses.add (juce::AudioChannelSet::mono());
        withInput.inputBuses.add (juce::AudioChannelSet::stereo());
        withInput.outputBuses.add (juce::AudioChannelSet::stereo());
        check (p.checkBusesLayoutSupported (stereo), "stereo output is supported");
        check (p.checkBusesLayoutSupported (mono), "mono output is supported");
        check (! p.checkBusesLayoutSupported (withInput), "an audio input isn't");
        check (p.getTotalNumOutputChannels() == 2 && p.getTotalNumInputChannels() == 0, "the default is stereo out, no input");
    }

    //==============================================================================================
    void testState()
    {
        std::cout << "== state ==\n";
        Rig a;
        a.set (ids::bufferLength, 1.0f);   // 2 bars
        a.set (ids::bichordChance, 50.0f);
        a.set (ids::varAmount, 30.0f);
        a.set (ids::length, 50.0f);
        a.set (ids::note (11), 99.0f);
        a.set (ids::noteWeight (11), 40.0f);
        a.p->setSeed (0x0123456789abcdefull);
        a.run (8.0, 512);
        a.set (ids::livMem, 100.0f);
        a.run (8.0, 512);

        juce::MemoryBlock saved;
        a.p->getStateInformation (saved);
        const auto xml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), (int) saved.getSize());
        check (xml != nullptr && xml->hasTagName ("UnzTable") && xml->getIntAttribute ("version") == 3
                   && xml->getStringAttribute ("seed") == "0123456789abcdef" && xml->getChildByName ("PARAMETERS") != nullptr
                   && xml->getChildByName ("Memory") != nullptr,
               "the state is <UnzTable version=\"3\" seed=...> with the parameters, the buffer and the mood");

        Rig b;
        b.p->setStateInformation (saved.getData(), (int) saved.getSize());
        juce::MemoryBlock again;
        b.p->getStateInformation (again);
        auto ma = std::make_unique<MemoryBuffer>(), mb = std::make_unique<MemoryBuffer>();
        a.p->copyMemory (*ma);
        b.p->copyMemory (*mb);
        check (again == saved, "it restores into a new instance and saves back identically");
        check (*ma == *mb && ma->size() > 10 && ma->length() == 8.0 && b.p->getSeed() == 0x0123456789abcdefull
                   && b.p->moodFromParameters().notes[11].note == 99 && b.p->moodFromParameters().livMem == 1.0,
               "parameters, seed and buffer (" + juce::String (ma->size()) + " events) all come back");

        // Both jump to bar 9 and play 2 bars: at Liv-Mem 100% only the buffer plays.
        a.head.ppq = b.head.ppq = 32.0;
        const auto fromA = a.out.size();
        a.run (8.0, 512);
        b.run (8.0, 300);
        std::vector<std::pair<int64_t, int>> onsA, onsB;
        const int64_t startA = a.pos - (int64_t) std::llround (8.0 * 24000.0);
        for (size_t i = fromA; i < a.out.size(); ++i)
            if (a.out[i].second.isNoteOn())
                onsA.push_back ({ a.out[i].first - startA, a.out[i].second.getNoteNumber() });
        for (const auto& [at, m] : b.out)
            if (m.isNoteOn())
                onsB.push_back ({ at, m.getNoteNumber() });
        check (! onsA.empty() && onsA == onsB, "the restored frozen buffer plays the same notes (" + juce::String ((int) onsA.size()) + ")");

        UnzTableProcessor c;
        c.getParameterState().getParameter (ids::less)->setValueNotifyingHost (0.7f);
        juce::MemoryBlock v1;
        juce::AudioProcessor::copyXmlToBinary (juce::XmlElement ("UnzTable"), v1);
        if (auto x = juce::AudioProcessor::getXmlFromBinary (v1.getData(), (int) v1.getSize()))
        {
            x->setAttribute ("version", 1);
            juce::AudioProcessor::copyXmlToBinary (*x, v1);
        }
        c.setStateInformation (v1.getData(), (int) v1.getSize());
        auto mc = std::make_unique<MemoryBuffer>();
        c.copyMemory (*mc);
        check (c.moodFromParameters().less == 0.0 && c.getSeed() == StreamGenerator::defaultSeed && mc->empty(),
               "a Phase 0 state (version 1) gives the defaults");

        b.p->setStateInformation (nullptr, 0);
        const char garbage[] = "definitely not a plug-in state";
        b.p->setStateInformation (garbage, (int) sizeof (garbage));
        juce::MemoryBlock foreign;
        juce::AudioProcessor::copyXmlToBinary (juce::XmlElement ("ChordChimp"), foreign);
        b.p->setStateInformation (foreign.getData(), (int) foreign.getSize());
        juce::MemoryBlock after;
        b.p->getStateInformation (after);
        check (after == saved, "empty, garbage and another plug-in's state are ignored");

        auto damaged = xml->createDocument ({}).replace ("UZMEM 1", "UZMEM 9");
        juce::MemoryBlock bad;
        juce::AudioProcessor::copyXmlToBinary (*juce::parseXML (damaged), bad);
        UnzTableProcessor d;
        d.setStateInformation (bad.getData(), (int) bad.getSize());
        auto md = std::make_unique<MemoryBuffer>();
        d.copyMemory (*md);
        check (md->empty() && d.getSeed() == 0x0123456789abcdefull && d.moodFromParameters().notes[11].note == 99,
               "a damaged buffer alone is skipped; the parameters and seed still restore");
    }

    //==============================================================================================
    void testRealtime()
    {
        std::cout << "== realtime ==\n";
        {
            Rig r (2048);
            r.set (ids::thru, 1.0f);
            r.set (ids::bichordChance, 40.0f);
            r.set (ids::delay, 50.0f);
            r.set (ids::delayDry, 1.0f);
            r.set (ids::varAmount, 30.0f);
            r.set (ids::bufferLength, 0.0f);
            int allocations = 0;
            juce::MidiBuffer midi;
            midi.ensureSize (8192);
            juce::AudioBuffer<float> audio (2, 2048);
            for (int i = 0; i < 400; ++i)
            {
                if (i == 100) r.set (ids::livMem, 50.0f);
                if (i == 200) r.set (ids::keysInput, 1.0f);
                if (i == 300) r.set (ids::livMem, 0.0f);
                midi.clear();
                for (int k = 0; k < 32; ++k)
                    midi.addEvent (juce::MidiMessage::noteOn (1 + (k % 16), (i + k) % 128, (juce::uint8) 100), (k * 61) % 2048);
                allocCount = 0;
                {
                    AllocWatch watch;
                    r.p->processBlock (audio, midi);
                    if ((i % 5) == 0)
                        r.p->processBlockBypassed (audio, midi);
                }
                allocations += allocCount.load();
                r.head.advance (2048);
            }
            check (allocations == 0 && r.p->notesOut.load() > 100,
                   "no allocation in 400 blocks with the stream, Thru, Keys Input, memory and bypass (" + juce::String (allocations) + ")");
        }
        {
            // Random automation of every parameter, tempo, stops, jumps and block sizes.
            juce::Random rnd (4242);
            Rig r;
            const auto& params = r.p->getParameters();
            for (int b = 0; b < 3000; ++b)
            {
                const int a = rnd.nextInt (100);
                if (a < 20)
                {
                    auto* param = params[rnd.nextInt (params.size())];
                    // Thru would pass the random keys (unchecked); Play has its own test.
                    if (param != r.p->getParameterState().getParameter (ids::thru) && param != r.p->getParameterState().getParameter (ids::play))
                        param->setValueNotifyingHost (rnd.nextFloat());
                }
                else if (a < 22) r.head.playing = ! r.head.playing;
                else if (a < 23) r.head.ppq = rnd.nextInt (64) * 0.5;
                else if (a < 24) r.head.bpm = 60.0 + rnd.nextInt (200);
                else if (a < 25) r.p->setSeed ((uint64_t) rnd.nextInt64());   // as Reseed does, but reproducible
                if (! r.head.playing && rnd.nextInt (10) == 0)
                    r.head.playing = true;
                juce::MidiBuffer keys;
                const bool bypass = rnd.nextInt (50) == 0;   // passes the input: none then
                if (! bypass && rnd.nextInt (8) == 0)
                    keys.addEvent (juce::MidiMessage::noteOn (1, 40 + rnd.nextInt (40), (juce::uint8) 100), rnd.nextInt (64));
                if (! bypass && rnd.nextInt (8) == 0)
                    keys.addEvent (juce::MidiMessage::noteOff (1, 40 + rnd.nextInt (40)), 64 + rnd.nextInt (64));
                r.block (128 + rnd.nextInt (1900), keys, bypass);
            }
            r.head.playing = false;
            r.block (64);
            check (r.errors == 0 && r.numSounding() == 0 && r.out.size() > 100,
                   "3,000 blocks of random automation, stops, jumps, tempos and keys: no event errors, nothing left sounding ("
                       + juce::String ((int) r.out.size()) + " events)");
        }
        {
            std::vector<std::unique_ptr<UnzTableProcessor>> many;
            for (int i = 0; i < 64; ++i)
                many.push_back (std::make_unique<UnzTableProcessor>());
            many.clear();
            check (true, "64 instances made and destroyed");
        }
    }

    //==============================================================================================
    UnzTableEditor* openEditor (UnzTableProcessor& p, std::unique_ptr<juce::AudioProcessorEditor>& holder)
    {
        holder.reset (p.createEditorIfNeeded());
        return dynamic_cast<UnzTableEditor*> (holder.get());
    }

    void closeEditor (UnzTableProcessor& p, std::unique_ptr<juce::AudioProcessorEditor>& holder)
    {
        p.editorBeingDeleted (holder.get());
        holder.reset();
    }

    void testEditorLayout (UnzTableEditor& editor, UnzTableProcessor& p, int width, int height)
    {
        const juce::String size = juce::String (width) + "x" + juce::String (height);
        editor.setSize (width, height);
        editor.refreshNow();
        const auto& params = p.getParameters();
        const auto infoArea = editor.infoView().getBounds();
        std::vector<std::pair<juce::String, juce::Rectangle<int>>> areas;
        juce::StringArray missing, outside, unreachable, small;
        for (auto* base : params)
        {
            auto* rp = dynamic_cast<juce::RangedAudioParameter*> (base);
            const auto id = rp->getParameterID();
            const auto area = editor.areaFor (id);
            if (area.isEmpty())
            {
                missing.add (id);
                continue;
            }
            if (! editor.getLocalBounds().contains (area) || area.intersects (infoArea))
                outside.add (id);
            if (area.getWidth() < 10 || area.getHeight() < 10)
                small.add (id + " " + area.toString());
            if (editor.infoKeyAt (area.getCentre()) != id)
                unreachable.add (id + " (found " + editor.infoKeyAt (area.getCentre()) + ")");
            areas.emplace_back (id, area);
        }
        juce::StringArray overlapping;
        for (size_t i = 0; i < areas.size(); ++i)
            for (size_t j = i + 1; j < areas.size(); ++j)
                if (areas[i].second.intersects (areas[j].second))
                    overlapping.add (areas[i].first + "/" + areas[j].first);
        check (missing.isEmpty(), size + ": every parameter has a control on screen" + (missing.isEmpty() ? "" : " (missing: " + missing.joinIntoString (", ") + ")"));
        check (outside.isEmpty(), size + ": all inside the window, clear of the Info View" + (outside.isEmpty() ? "" : " (" + outside.joinIntoString (", ") + ")"));
        check (small.isEmpty(), size + ": none smaller than 10x10 px" + (small.isEmpty() ? "" : " (" + small.joinIntoString (", ") + ")"));
        check (overlapping.isEmpty(), size + ": no two overlap" + (overlapping.isEmpty() ? "" : " (" + overlapping.joinIntoString (", ") + ")"));
        check (unreachable.isEmpty(), size + ": the mouse finds each at its centre" + (unreachable.isEmpty() ? "" : " (" + unreachable.joinIntoString (", ") + ")"));
    }

    void testEditor()
    {
        std::cout << "== editor ==\n";
        UnzTableProcessor p;
        std::unique_ptr<juce::AudioProcessorEditor> holder;
        auto* editor = openEditor (p, holder);
        check (p.uiState.getNumProperties() == 0, "opening the editor stores nothing (the host isn't told the state changed)");

        // Every parameter bound, laid out and described.
        std::set<juce::String> all;
        juce::StringArray undescribed;
        for (auto* base : p.getParameters())
        {
            const auto id = dynamic_cast<juce::RangedAudioParameter*> (base)->getParameterID();
            all.insert (id);
            if (! ui::InfoView::has (id))
                undescribed.add (id);
        }
        check (editor->boundParameters() == all && all.size() == (size_t) Parameters::count,
               "all " + juce::String (Parameters::count) + " parameters are bound to a control (" + juce::String ((int) editor->boundParameters().size()) + ")");
        check (undescribed.isEmpty(), "the Info View describes every parameter" + (undescribed.isEmpty() ? "" : " (not: " + undescribed.joinIntoString (", ") + ")"));
        testEditorLayout (*editor, p, UnzTableEditor::minWidth, UnzTableEditor::minHeight);
        testEditorLayout (*editor, p, UnzTableEditor::defaultWidth, UnzTableEditor::defaultHeight);
        testEditorLayout (*editor, p, 1400, 900);

        // The Info View's other keys: each on a visible component the mouse finds.
        editor->setSize (UnzTableEditor::defaultWidth, UnzTableEditor::defaultHeight);
        juce::StringArray lost;
        for (const auto& key : ui::InfoView::keys())
        {
            if ((! key.startsWith ("ui.") && ! key.startsWith ("display.")) || key == "ui.tempo")   // the tempo: Standalone only (testClock)
                continue;
            juce::Component* c = nullptr;
            std::function<void (juce::Component&)> find = [&] (juce::Component& parent)
            {
                for (auto* child : parent.getChildren())
                {
                    if (child->getComponentID() == key)
                        c = child;
                    find (*child);
                }
            };
            find (*editor);
            bool visible = c != nullptr;
            for (auto* v = c; v != nullptr && v != editor; v = v->getParentComponent())
                visible &= v->isVisible() && ! v->getBounds().isEmpty();
            if (! visible || editor->infoKeyAt (editor->getLocalArea (c, c->getLocalBounds()).getCentre()) != key)
                lost.add (key);
        }
        check (lost.isEmpty(), "every button and display with an entry is on screen, where the mouse finds it" + (lost.isEmpty() ? "" : " (not: " + lost.joinIntoString (", ") + ")"));

        editor->showInfoAt (editor->areaFor (ids::noteWeight (2)).getCentre());
        check (editor->infoView().shownTitle() == "Note 3 Weight:  100" && editor->infoView().shownText().contains ("How often"),
               "pointing at a control shows its name, value and what it does (\"" + editor->infoView().shownTitle() + "\")");
        editor->showInfoAt (editor->areaFor (ids::timeDen (2)).getCentre());
        check (editor->infoView().shownTitle() == "Time 3 Den:  1/16", "a value's denominator has its own entry (\"" + editor->infoView().shownTitle() + "\")");
        editor->showInfoAt ({ 2, 2 });
        check (editor->infoView().shownTitle().isEmpty() && editor->infoView().shownText() == ui::InfoView::hint(), "elsewhere, the hint");

        // Drawing weights: the bar's height where the mouse is.
        auto& slots = editor->getTime().slots;
        const auto bar = slots.barBounds (5);
        slots.setWeightAt ({ bar.getCentreX(), bar.getY() });
        slots.endStroke();
        const float top = p.getParameterState().getRawParameterValue (ids::timeWeight (5))->load();
        slots.setWeightAt ({ bar.getCentreX(), bar.getBottom() - bar.getHeight() / 4 });
        slots.endStroke();
        const float quarter = p.getParameterState().getRawParameterValue (ids::timeWeight (5))->load();
        check (top == 100.0f && std::abs (quarter - 25.0f) <= 2.0f, "a weight bar takes the height clicked (top 100, a quarter up ~25: " + juce::String (quarter) + ")");

        // Steppers.
        editor->getBichords().intervalA.step (1);
        editor->getBichords().intervalB.step (-40);
        check (p.getParameterState().getRawParameterValue (ids::intervalA)->load() == 8.0f
                   && p.getParameterState().getRawParameterValue (ids::intervalB)->load() == -24.0f,
               "the interval steppers step by a semitone and stop at -24");

        // Fill.
        auto& pitch = editor->getPitch();
        const auto note = [&p] (int i) { return juce::roundToInt (p.getParameterState().getRawParameterValue (ids::note (i))->load()); };
        const auto weight = [&p] (int i) { return p.getParameterState().getRawParameterValue (ids::noteWeight (i))->load(); };
        pitch.fill (62, 0);   // D major
        check (note (0) == 62 && note (7) == 74 && note (14) == 86 && note (15) == -1 && weight (14) == 100.0f && weight (15) == 0.0f,
               "Fill: D major from D3 over two octaves (15 notes at 100, the rest off)");
        pitch.shiftOctave (1);
        check (note (0) == 74 && note (14) == 98 && note (15) == -1, "Octave up moves every note");
        pitch.fill (120, 13);
        pitch.shiftOctave (1);
        check (note (0) == 120 && note (7) == 127, "an octave that would leave 0-127 does nothing");
        pitch.fill (60, 10);
        bool same = true;
        const Mood d;
        for (int i = 0; i < numNoteSlots; ++i)
            same &= note (i) == d.notes[(size_t) i].note && weight (i) == d.notes[(size_t) i].weight;
        check (same, "C minor pentatonic from C3 is the default pool again");
        pitch.clear();
        bool cleared = true;
        for (int i = 0; i < numNoteSlots; ++i)
            cleared &= note (i) == -1 && weight (i) == 0.0f;
        check (cleared, "Clear turns every slot off");

        // Reseed.
        const auto seedBefore = p.getSeed();
        editor->getTopBar().reseed.onClick();
        check (p.getSeed() != seedBefore, "Reseed picks a new seed");

        // Size and skin: saved with the set, restored into a new instance.
        editor->setSize (900, 620);
        editor->setSkin ("light");
        check (p.uiState["skin"].toString() == "light" && (int) p.uiState["width"] == 900 && (int) p.uiState["height"] == 620,
               "the size and skin go into the state's UI");
        closeEditor (p, holder);
        juce::MemoryBlock saved;
        p.getStateInformation (saved);
        UnzTableProcessor q;
        q.setStateInformation (saved.getData(), (int) saved.getSize());
        auto* restored = openEditor (q, holder);
        check (restored->getWidth() == 900 && restored->getHeight() == 620 && restored->skinName() == "light",
               "a new instance opens at the saved size, in the saved skin");
        closeEditor (q, holder);
        UnzTableProcessor fresh;
        auto* plain = openEditor (fresh, holder);
        check (plain->getWidth() == UnzTableEditor::defaultWidth && plain->skinName() == "dark", "without a saved UI: 860x560, dark");
        closeEditor (fresh, holder);
    }

    void testTrace()
    {
        std::cout << "== trace ==\n";
        Rig rig;
        std::unique_ptr<juce::AudioProcessorEditor> holder;
        auto* editor = openEditor (*rig.p, holder);
        rig.set (ids::bufferLength, 1.0f);   // 2 bars
        for (int i = 0; i < 16; ++i)
        {
            rig.run (1.0, 512);
            editor->refreshNow();
        }
        const auto& notes = editor->getTrace().notes();
        const double now = rig.head.ppq;
        int liveInTrace = 0, bufferInTrace = 0, sent = 0;
        for (const auto& n : notes)
            (n.source == 1 ? bufferInTrace : liveInTrace) += 1;
        for (const auto& [at, m] : rig.out)
            if (m.isNoteOn() && (double) at / (rig.head.sampleRate * 60.0 / rig.head.bpm) >= now - 16.0)
                ++sent;
        check (liveInTrace == sent && bufferInTrace == 0 && sent > 20,
               "recording: the trace holds the last 4 bars' notes, all live (" + juce::String (liveInTrace) + " of " + juce::String (sent) + ")");
        check (editor->getMemory().loop.shownLoop() == 8.0 && editor->getMemory().loop.shownEvents() > 10,
               "the loop shows 2 bars and the notes recorded (" + juce::String (editor->getMemory().loop.shownEvents()) + ")");

        rig.set (ids::livMem, 100.0f);
        for (int i = 0; i < 16; ++i)
        {
            rig.run (1.0, 512);
            editor->refreshNow();
        }
        liveInTrace = bufferInTrace = 0;
        for (const auto& n : editor->getTrace().notes())
            (n.source == 1 ? bufferInTrace : liveInTrace) += 1;
        check (bufferInTrace > 20 && liveInTrace == 0, "frozen at 100%: the last 4 bars are all from the buffer (" + juce::String (bufferInTrace) + ")");

        // Back to the start: the trace clears.
        rig.head.ppq = 0.0;
        rig.run (0.5, 512);
        editor->refreshNow();
        bool fresh = true;
        for (const auto& n : editor->getTrace().notes())
            fresh &= n.start < 1.0;
        check (fresh, "a jump back clears the trace");

        // Keys Input: the held notes are published for the Pitch section.
        rig.set (ids::keysInput, 1.0f);
        juce::MidiBuffer in;
        in.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 0);
        in.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 100), 10);
        rig.block (256, in);
        check (rig.p->keysPool[0].load() == 64 && rig.p->keysPool[1].load() == 67 && rig.p->keysPool[2].load() == -1,
               "Keys Input's held notes are published for the editor");
        closeEditor (*rig.p, holder);
    }
    void testExport()
    {
        std::cout << "== export ==\n";
        Rig rig;
        rig.head.bpm = 100.0;
        rig.head.numerator = 3;
        rig.head.denominator = 4;
        rig.head.playing = false;
        rig.block (256);   // the host's tempo and meter, not playing
        auto& p = *rig.p;

        // An old export, to be cleared.
        auto folder = UnzTableProcessor::exportFolder();
        folder.createDirectory();
        auto old = folder.getChildFile ("UnzTable 4 bars old.mid");
        old.replaceWithText ("old");
        old.setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::days (2.0));

        juce::String error;
        const auto file = p.writeExport (error);
        const auto seedText = juce::String::toHexString ((juce::int64) p.lastExportSeed()).paddedLeft ('0', 16);
        check (file.existsAsFile() && error.isEmpty() && file.getParentDirectory() == folder
                   && file.getFileName() == "UnzTable Init 4 bars " + seedText + ".mid",
               "the export is written to the export folder as \"" + file.getFileName() + "\"");
        check (! old.existsAsFile(), "exports over a day old are cleared");

        juce::MemoryBlock bytes;
        file.loadFileAsData (bytes);
        ExportRequest request;
        request.bars = 4;
        request.seed = p.lastExportSeed();
        request.bpm = 100.0;
        request.numerator = 3;
        request.denominator = 4;
        request.name = "UnzTable Init 4 bars";
        const auto expected = writeMidiFile (renderExport (p.moodFromParameters(), request));
        check (bytes.getSize() == expected.size() && std::memcmp (bytes.getData(), expected.data(), expected.size()) == 0,
               "it is the renderer's song for that seed, at the host's tempo and meter (100 bpm, 3/4)");
        MidiSong song;
        std::string readError;
        readMidiFile ((const uint8_t*) bytes.getData(), bytes.getSize(), song, readError);
        check (song.lengthTicks == 4 * 3 * 960 && ! song.notes.empty() && song.numerator == 3, "4 bars of 3/4 exactly, with notes");

        const auto second = p.writeExport (error);
        check (second.existsAsFile() && second != file, "each export is a new variation (a new seed, a new file)");

        // Keys Input: the held notes.
        rig.set (ids::keysInput, 1.0f);
        juce::MidiBuffer in;
        in.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 0);
        in.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 100), 0);
        rig.block (256, in);
        const auto keysFile = p.writeExport (error);
        bytes.reset();   // loadFileAsData appends
        keysFile.loadFileAsData (bytes);
        readMidiFile ((const uint8_t*) bytes.getData(), bytes.getSize(), song, readError);
        bool onlyKeys = ! song.notes.empty();
        for (const auto& n : song.notes)
            onlyKeys &= n.pitch == 64 || n.pitch == 67;
        check (onlyKeys, "with Keys Input on, only the held notes (" + juce::String ((int) song.notes.size()) + " notes)");
        rig.set (ids::keysInput, 0.0f);

        // The memory: empty, then recorded.
        p.setExportsBuffer (true);
        error = {};
        check (! p.writeExport (error).existsAsFile() && error.contains ("memory is empty"), "the empty memory exports nothing, and says why");
        rig.set (ids::bufferLength, 1.0f);   // 2 bars of 3/4
        rig.head.playing = true;
        rig.run (14.0, 512);
        p.setExportBars (6);
        error = {};
        const auto memoryFile = p.writeExport (error);
        bytes.reset();
        memoryFile.loadFileAsData (bytes);
        readMidiFile ((const uint8_t*) bytes.getData(), bytes.getSize(), song, readError);
        const int64_t loop = 2 * 3 * 960;
        std::vector<std::vector<std::pair<int64_t, int>>> passes (3);
        for (const auto& n : song.notes)
            passes[(size_t) (n.start / loop)].push_back ({ n.start % loop, n.pitch });
        check (memoryFile.getFileName().startsWith ("UnzTable Init memory 6 bars ") && ! passes[0].empty() && passes[0] == passes[1] && passes[1] == passes[2],
               "the memory: 6 bars of the 2-bar loop, three identical passes (" + juce::String ((int) passes[0].size()) + " notes each)");

        // Saved with the set.
        juce::MemoryBlock saved;
        p.getStateInformation (saved);
        UnzTableProcessor restored;
        restored.setStateInformation (saved.getData(), (int) saved.getSize());
        check (restored.getExportBars() == 6 && restored.exportsBuffer(), "the length and source are saved with the set");
        UnzTableProcessor fresh;
        fresh.setExportBars (99);
        const bool high = fresh.getExportBars() == 32;
        fresh.setExportBars (0);
        check (high && fresh.getExportBars() == 1, "the length is kept to 1-32");
        juce::XmlElement phase5 ("UnzTable");
        phase5.setAttribute ("version", 2);
        juce::MemoryBlock old5;
        juce::AudioProcessor::copyXmlToBinary (phase5, old5);
        restored.setStateInformation (old5.getData(), (int) old5.getSize());
        check (restored.getExportBars() == 4 && ! restored.exportsBuffer(), "a state without them: 4 bars of a new variation");

        // The handle.
        UnzTableProcessor q;
        std::unique_ptr<juce::AudioProcessorEditor> holder;
        auto* editor = openEditor (q, holder);
        auto& handle = editor->getTopBar().exportHandle;
        const auto centre = editor->getLocalArea (&handle, handle.getLocalBounds()).getCentre();
        editor->showInfoAt (centre);
        check (editor->infoView().shownTitle() == "Export: 4 bars of a new variation", "the handle's Info View title says what it exports");
        handle.setBars (1);
        handle.setBuffer (true);
        check (! handle.prepareFile().existsAsFile(), "a drag of the empty memory hands over nothing");
        editor->showInfoAt (centre);
        check (editor->infoView().shownTitle().contains ("memory is empty"), "... and the Info View says why");
        handle.setBuffer (false);
        const auto dragged = handle.prepareFile();
        editor->showInfoAt (centre);
        check (dragged.existsAsFile() && dragged.getFileName().startsWith ("UnzTable Init 1 bar ") && editor->infoView().shownTitle() == "Export: 1 bar of a new variation",
               "a drag of 1 bar hands over \"" + dragged.getFileName() + "\"");
        closeEditor (q, holder);

        for (const auto& f : { file, second, keysFile, memoryFile, dragged })
            f.deleteFile();
    }
}

namespace
{
    //==============================================================================================
    float valueOf (UnzTableProcessor& p, const juce::String& id)
    {
        auto* param = p.getParameterState().getParameter (id);
        return param->convertFrom0to1 (param->getValue());
    }

    void testMoods()
    {
        std::cout << "== moods ==\n";
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("UnzTable Mood Test");
        folder.deleteRecursively();
        MoodLibrary::setUserFolderForTests (folder);

        Rig rig;
        auto& p = *rig.p;
        auto& moods = p.getMoods();
        moods.rescan();
        const auto& factory = factoryMoods();
        check (moods.getEntries().size() == (int) factory.size() && p.getMoodName() == "Init" && ! p.moodEdited() && moods.current() == 0,
               "a new instance: " + juce::String (moods.getEntries().size()) + " factory moods, Init loaded and not edited");
        check (p.getProgramName (0) == "Init" && p.getNumPrograms() == 1, "one host program, named as the mood");

        int moodParams = 0;
        for (auto* param : p.getParameters())
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (param); r != nullptr && Parameters::isMoodParameter (r->getParameterID()))
                ++moodParams;
        check (moodParams == Parameters::moodParameterCount && (int) Parameters::moodValues (Mood()).size() == moodParams,
               juce::String (moodParams) + " mood parameters: all but Play, Thru, Keys Input, Latch, Buffer Length and Liv-Mem");

        // The performance and the memory, set away from their defaults, with a frozen buffer.
        rig.set (ids::bufferLength, 1.0f);
        rig.run (8.0, 512);
        rig.set (ids::livMem, 60.0f);
        rig.set (ids::thru, 1.0f);
        rig.set (ids::latch, 1.0f);
        auto before = std::make_unique<MemoryBuffer>();

        // Each factory mood: the parameters are the mood's (as the core reads them back).
        bool allMatch = true, aloneAll = true, playing = true;
        for (int i = 0; i < (int) factory.size(); ++i)
        {
            const auto notesBefore = rig.notesOn().size();
            p.copyMemory (*before);
            moods.load (i);
            const auto read = p.moodFromParameters();
            const auto& m = factory[(size_t) i].mood;
            bool same = std::abs (read.ratio - m.ratio) < 1.0e-4 && read.velocity == m.velocity && read.velocityMode == m.velocityMode
                     && read.intervalA == m.intervalA && read.intervalB == m.intervalB && read.delayDry == m.delayDry
                     && read.delayRandom == m.delayRandom && read.lengthRandom == m.lengthRandom
                     && std::abs (read.less - m.less) < 1.0e-3 && std::abs (read.delay - m.delay) < 1.0e-3
                     && std::abs (read.bichordChance - m.bichordChance) < 1.0e-3 && std::abs (read.length - m.length) < 1.0e-3;
            for (size_t t = 0; t < (size_t) numTimeSlots; ++t)
                same = same && read.time[t].numerator == m.time[t].numerator && read.time[t].denominator == m.time[t].denominator
                            && read.time[t].weight == m.time[t].weight;
            for (size_t n = 0; n < (size_t) numNoteSlots; ++n)
                same = same && read.notes[n].note == m.notes[n].note && read.notes[n].weight == m.notes[n].weight;
            if (! same)
                std::cout << "  differs: " << factory[(size_t) i].name << "\n";
            allMatch = allMatch && same && p.getMoodName() == juce::String (factory[(size_t) i].name) && ! p.moodEdited();

            auto now = std::make_unique<MemoryBuffer>();
            p.copyMemory (*now);
            aloneAll = aloneAll && valueOf (p, ids::play) == 1.0f && valueOf (p, ids::thru) == 1.0f && valueOf (p, ids::keysInput) == 0.0f
                     && valueOf (p, ids::latch) == 1.0f && valueOf (p, ids::bufferLength) == 1.0f
                     && std::abs (valueOf (p, ids::livMem) - 60.0f) < 0.01f && *now == *before;
            rig.set (ids::livMem, 0.0f);   // hear the mood itself for a bar
            rig.run (4.0, 512);
            rig.set (ids::livMem, 60.0f);
            playing = playing && rig.notesOn().size() > notesBefore;
        }
        check (allMatch, "every factory mood sets the mood parameters to its values, by name, not edited");
        check (aloneAll, "and leaves Play, Thru, Keys Input, Latch, Buffer Length, Liv-Mem and the buffer alone");
        check (playing && rig.numSounding() <= 4, "the stream plays on through every change of mood");

        // Edited, then stepping.
        moods.load (2);
        rig.set (ids::less, valueOf (p, ids::less) + 10.0f);
        check (p.moodEdited(), "changing a mood parameter marks the mood edited");
        rig.set (ids::livMem, 20.0f);
        moods.load (2);
        rig.set (ids::livMem, 30.0f);
        check (! p.moodEdited(), "reloading clears it; Liv-Mem (not in a mood) doesn't mark it");
        moods.step (1);
        const auto after2 = p.getMoodName();
        moods.load (0);
        moods.step (-1);
        check (after2 == juce::String (factory[3].name) && p.getMoodName() == juce::String (factory.back().name),
               "Next and Previous step through the list and wrap");

        // Saving.
        moods.load (5);
        rig.set (ids::ratio, 1.5f);
        rig.set (ids::note (15), 100.0f);
        rig.set (ids::noteWeight (15), 77.0f);
        const auto edited = p.currentMoodTree();
        auto refused = moods.save ("Dub Stabs");
        check (refused.failed() && ! folder.getChildFile ("Dub Stabs.xml").exists(), "a factory mood's name is refused: " + refused.getErrorMessage());
        const auto saved = moods.save ("  My Mood/1  ");
        const auto file = folder.getChildFile ("My Mood1.xml");
        check (saved.wasOk() && file.existsAsFile() && p.getMoodName() == "My Mood1" && ! p.moodEdited(),
               "Save writes " + file.getFileName() + " (a legal file name) and makes it the loaded mood");
        const auto tree = MoodLibrary::readFile (file);
        check (tree.hasType (MoodLibrary::fileTag) && tree.getNumChildren() == Parameters::moodParameterCount
                   && tree.getProperty ("version").toString() == JucePlugin_VersionString
                   && tree.getChildWithProperty ("id", ids::livMem).isValid() == false,
               "the file: <UnzTableMood> with the " + juce::String (Parameters::moodParameterCount) + " mood parameters and the version, no Memory");

        const int mine = moods.current();
        moods.load (0);
        check (mine == (int) factory.size() && valueOf (p, ids::ratio) == 1.0f, "your moods follow the factory ones");
        moods.load (mine);
        check (p.currentMoodTree().isEquivalentTo (edited.createCopy().setProperty ("name", "My Mood1", nullptr)) && valueOf (p, ids::noteWeight (15)) == 77.0f,
               "it loads back exactly");

        // A file with a value missing, one out of range and an unknown id.
        juce::XmlElement partial (MoodLibrary::fileTag);
        partial.setAttribute ("name", "Partial");
        auto* r = partial.createNewChildElement ("PARAM");
        r->setAttribute ("id", ids::ratio);
        r->setAttribute ("value", 99.0);
        auto* u = partial.createNewChildElement ("PARAM");
        u->setAttribute ("id", "fromTheFuture");
        u->setAttribute ("value", 1.0);
        partial.writeTo (folder.getChildFile ("Partial.xml"));
        folder.getChildFile ("Broken.xml").replaceWithText ("<UnzTableMood name=\"Broken\">\n  <PARAM id=\"ratio\" value=\"2\"/>\n");   // cut short
        folder.getChildFile ("Broken 2.xml").replaceWithText ("<UnzTableMood");
        moods.rescan();
        int partialAt = -1;
        bool brokenRefused = true;
        const auto nameBefore = p.getMoodName();
        for (int i = 0; i < moods.getEntries().size(); ++i)
        {
            if (moods.getEntries()[i].name == "Partial")
                partialAt = i;
            if (moods.getEntries()[i].factory < 0 && moods.getEntries()[i].name.startsWith ("Broken"))
                brokenRefused = brokenRefused && ! moods.load (i) && p.getMoodName() == nameBefore;
        }
        moods.load (partialAt);
        check (valueOf (p, ids::ratio) == 4.0f && valueOf (p, ids::less) == 0.0f && valueOf (p, ids::noteWeight (15)) == 0.0f
                   && p.moodFromParameters().notes[0].note == Mood().notes[0].note,
               "a file's missing values take their defaults, out-of-range ones are clamped, unknown ids ignored");
        check (brokenRefused, "a file cut short (two ways) doesn't load and changes nothing");
        check (moods.getEntries()[(int) factory.size()].name == "Broken" && moods.getEntries().getLast().name == "Partial",
               "your moods are in name order");

        // The state.
        for (int i = 0; i < moods.getEntries().size(); ++i)
            if (moods.getEntries()[i].name == "My Mood1")
                moods.load (i);
        rig.set (ids::velocity, 33.0f);
        juce::MemoryBlock state;
        p.getStateInformation (state);
        Rig other;
        other.p->setStateInformation (state.getData(), (int) state.getSize());
        check (other.p->getMoodName() == "My Mood1" && other.p->moodEdited() && valueOf (*other.p, ids::velocity) == 33.0f,
               "the mood's name and \"edited\" come back with the set");
        juce::MemoryBlock again;
        other.p->getStateInformation (again);
        check (again == state, "and save back identically");
        auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
        xml->removeChildElement (xml->getChildByName ("Mood"), true);
        xml->setAttribute ("version", 2);
        juce::MemoryBlock v2;
        juce::AudioProcessor::copyXmlToBinary (*xml, v2);
        UnzTableProcessor old;
        old.setStateInformation (v2.getData(), (int) v2.getSize());
        check (old.getMoodName() == "Init" && old.moodEdited() && valueOf (old, ids::velocity) == 33.0f,
               "a Phase 4-7 state (no mood) keeps its parameters and reads as Init, edited");

        // The mood bar and the export.
        {
            std::unique_ptr<juce::AudioProcessorEditor> holder (p.createEditorIfNeeded());
            auto* editor = dynamic_cast<UnzTableEditor*> (holder.get());
            auto& bar = editor->getTopBar().moodBar;
            editor->refreshNow();
            check (bar.shownName() == "My Mood1 *", "the mood bar shows \"" + bar.shownName() + "\"");
            moods.load (1);
            editor->refreshNow();
            const auto at = editor->getLocalArea (&bar, bar.getLocalBounds()).getCentre();
            editor->showInfoAt (at);
            editor->refreshNow();   // the timer refreshes what is shown: it must keep the mood's line
            check (editor->infoView().shownTitle() == "Mood:  " + juce::String (factory[1].name)
                       && editor->infoView().shownText().startsWith (factory[1].about),
                   "hovering on it, the Info View names the mood and says what it is");
            const auto prevArea = editor->getLocalArea (&bar, bar.getLocalBounds().removeFromLeft (10));
            check (editor->infoKeyAt (prevArea.getCentre()) == "ui.moodPrevious", "the arrows have Info View entries");
            const bool inside = editor->getLocalBounds().contains (editor->getLocalArea (&bar, bar.getLocalBounds()));
            editor->setSize (UnzTableEditor::minWidth, UnzTableEditor::minHeight);
            const auto small = editor->getLocalArea (&bar, bar.getLocalBounds());
            check (inside && small.getWidth() >= 160 && editor->getLocalBounds().contains (small)
                       && ! small.intersects (editor->getLocalArea (&editor->getTopBar().exportHandle, editor->getTopBar().exportHandle.getLocalBounds())),
                   "it fits at the smallest size (" + juce::String (small.getWidth()) + " px), clear of the export handle");
            p.editorBeingDeleted (editor);
        }
        juce::String error;
        const auto exported = p.writeExport (error);
        check (exported.getFileName().startsWith ("UnzTable " + juce::String (factory[1].name) + " 4 bars "), "the export is named by the mood: " + exported.getFileName());
        juce::MemoryBlock bytes;
        exported.loadFileAsData (bytes);
        const auto* d = (const uint8_t*) bytes.getData();
        int names = 0;
        const juce::String expectName = "UnzTable " + juce::String (factory[1].name) + " 4 bars";
        for (size_t i = 0; i + 3 + (size_t) expectName.length() < bytes.getSize(); ++i)
            if (d[i] == 0xff && d[i + 1] == 0x03 && d[i + 2] == (uint8_t) expectName.length()
                && juce::String::fromUTF8 ((const char*) d + i + 3, expectName.length()) == expectName)
                ++names;
        check (names == 2, "both of the file's tracks carry the name (so the clip gets it)");

        folder.deleteRecursively();
        MoodLibrary::setUserFolderForTests ({});
    }
}

namespace
{
    //==============================================================================================
    // v1.1: Re-sync as a parameter, and the internal clock (PLAN.md §10, questions 3 and 5).
    std::vector<std::pair<int64_t, int>> noteOns (const Rig& r)
    {
        std::vector<std::pair<int64_t, int>> v;
        for (const auto& [at, m] : r.out)
            if (m.isNoteOn())
                v.push_back ({ at, m.getNoteNumber() });
        return v;
    }

    void testResyncParameter()
    {
        std::cout << "== re-sync ==\n";
        Rig rig;
        auto& p = *rig.p;
        auto* param = p.getParameterState().getParameter (ids::resync);
        check (param->getCurrentValueAsText() == "Off" && param->getText (1.0f, 16) == "16 bars" && param->getNumSteps() == 6,
               "Re-sync: Off, 1 bar ... 16 bars, Off by default");
        rig.set (ids::resync, 2.0f);   // 2 bars
        check (p.moodFromParameters().resyncBars == 2, "the engine reads it (2 bars)");

        // Ratio 1.06 with 1/8 and 3/16: an onset on every second downbeat.
        rig.set (ids::ratio, 1.06f);
        rig.set (ids::timeDen (0), 7.0f);   // 1/8 (index 7 of the denominators is 8)
        rig.run (32.0, 333);
        std::set<int64_t> at;
        for (const auto& [sample, note] : noteOns (rig))
            at.insert (sample);
        bool all = true;
        for (int bar = 0; bar < 8; bar += 2)
            all = all && at.count ((int64_t) bar * 4 * 24000) == 1;
        check (all && rig.errors == 0, "playing: a note on every second downbeat, at Ratio 1.06 (" + juce::String ((int) at.size()) + " onsets)");

        // Moods: a factory mood sets it Off; a saved mood keeps it; a 1.0 file (none) loads Off.
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("UnzTable Resync Test");
        folder.deleteRecursively();
        MoodLibrary::setUserFolderForTests (folder);
        auto& moods = p.getMoods();
        rig.set (ids::resync, 3.0f);   // 4 bars
        moods.save ("With Resync");
        moods.rescan();
        moods.load (0);
        const bool factoryOff = p.moodFromParameters().resyncBars == 0;
        moods.load (moods.getEntries().size() - 1);
        const bool kept = p.moodFromParameters().resyncBars == 4;
        auto tree = MoodLibrary::readFile (folder.getChildFile ("With Resync.xml"));
        tree.removeChild (tree.getChildWithProperty ("id", ids::resync), nullptr);
        if (auto xml = tree.createXml())
            xml->writeTo (folder.getChildFile ("From One.xml"));
        moods.rescan();
        for (int i = 0; i < moods.getEntries().size(); ++i)
            if (moods.getEntries()[i].name == "From One")
                moods.load (i);
        check (factoryOff && kept && p.moodFromParameters().resyncBars == 0 && p.getMoodName() == "From One",
               "moods: a factory mood sets it Off, a saved mood keeps 4 bars, a 1.0 mood file (no Re-sync) loads Off");
        folder.deleteRecursively();
        MoodLibrary::setUserFolderForTests ({});
    }

    void testClock (const juce::File& fixtures, const juce::File& out, bool update)
    {
        std::cout << "== internal clock ==\n";
        {
            Rig host;   // a host with no transport (not the Standalone): nothing plays
            host.p->setPlayHead (nullptr);
            host.run (8.0, 512);
            check (! host.p->internalClockAllowed() && ! host.p->usesInternalClock() && host.out.empty(),
                   "in a plug-in host with no transport, nothing plays (the clock is the Standalone's only)");
        }

        // The Standalone at 120 bpm plays what a host playing from beat 0 at 120 bpm plays.
        Rig solo, hosted;
        solo.p->setInternalClockAllowed (true);
        solo.p->setPlayHead (nullptr);
        solo.run (16.0, 512);
        hosted.run (16.0, 512);
        const auto a = noteOns (solo), b = noteOns (hosted);
        check (solo.p->usesInternalClock() && ! a.empty() && a == b && solo.errors == 0,
               "the Standalone's clock at 120 bpm plays the same notes as a host from beat 0 (" + juce::String ((int) a.size()) + ")");

        // Play off stops it and rewinds; Play on starts again from bar 1.
        solo.set (ids::play, 0.0f);
        solo.run (2.0, 512);
        const bool silent = solo.numSounding() == 0;
        const auto before = solo.out.size();
        const auto restart = solo.pos;
        solo.set (ids::play, 1.0f);
        solo.run (1.0, 512);
        bool onBar = false;
        for (size_t i = before; i < solo.out.size(); ++i)
            if (solo.out[i].second.isNoteOn())
            {
                onBar = solo.out[i].first == restart;
                break;
            }
        check (silent && onBar && std::abs (solo.p->beatNow.load() - 1.0) < 0.05,
               "Play off ends every note; Play on starts again from bar 1 (first note at once, beat " + juce::String (solo.p->beatNow.load(), 2) + ")");

        // JUCE's Standalone player: a playhead with the time in samples only. That is no transport.
        struct TimeOnly : juce::AudioPlayHead
        {
            int64_t samples = 0;
            juce::Optional<PositionInfo> getPosition() const override
            {
                PositionInfo info;
                info.setTimeInSamples (samples);
                info.setTimeInSeconds ((double) samples / 48000.0);
                return info;
            }
        } timeOnly;
        Rig player;
        player.p->setInternalClockAllowed (true);
        player.p->setPlayHead (&timeOnly);
        player.run (16.0, 512);
        check (player.p->usesInternalClock() && noteOns (player) == b,
               "with JUCE's Standalone playhead (time only, no ppq), the clock runs: the same notes");

        // The tempo: 90 bpm plays as a host at 90 bpm does.
        Rig slow, slowHost;
        slow.p->setInternalClockAllowed (true);
        slow.p->setPlayHead (nullptr);
        slow.p->setClockBpm (90.0);
        slow.head.bpm = slowHost.head.bpm = 90.0;   // the rigs time their runs by it
        slow.run (8.0, 400);
        slowHost.run (8.0, 400);
        check (noteOns (slow) == noteOns (slowHost) && ! noteOns (slow).empty(), "at 90 bpm, the same notes as a host at 90 bpm");

        // A host transport wins over the clock, even in the Standalone.
        Rig stopped;
        stopped.p->setInternalClockAllowed (true);
        stopped.head.playing = false;
        stopped.run (4.0, 512);
        check (! stopped.p->usesInternalClock() && stopped.out.empty(), "with a host transport (stopped), the clock doesn't run");

        // The tempo's range and state.
        UnzTableProcessor p;
        p.setClockBpm (1000.0);
        const bool clampedHigh = p.getClockBpm() == UnzTableProcessor::maxClockBpm;
        p.setClockBpm (std::nan (""));
        const bool nanDefault = p.getClockBpm() == UnzTableProcessor::defaultClockBpm;
        p.setClockBpm (97.0);
        juce::MemoryBlock state;
        p.getStateInformation (state);
        UnzTableProcessor q;
        q.setStateInformation (state.getData(), (int) state.getSize());
        auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
        xml->removeChildElement (xml->getChildByName ("Clock"), true);
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary (*xml, old);
        UnzTableProcessor r;
        r.setClockBpm (150.0);
        r.setStateInformation (old.getData(), (int) old.getSize());
        check (clampedHigh && nanDefault && q.getClockBpm() == 97.0 && r.getClockBpm() == 120.0,
               "the tempo: 40-240 bpm, saved with the state (97 back), 120 from a 1.0 state");

        // The editor: the tempo shows only on the clock, fits, and has an Info View entry.
        {
            std::unique_ptr<juce::AudioProcessorEditor> holder (hosted.p->createEditorIfNeeded());
            auto* editor = dynamic_cast<UnzTableEditor*> (holder.get());
            editor->refreshNow();
            check (! editor->getTopBar().tempo.isVisible(), "in a host, no tempo in the top bar");
            hosted.p->editorBeingDeleted (editor);
        }
        {
            std::unique_ptr<juce::AudioProcessorEditor> holder (solo.p->createEditorIfNeeded());
            auto* editor = dynamic_cast<UnzTableEditor*> (holder.get());
            auto& bar = editor->getTopBar();
            bool fits = true;
            for (const int width : { UnzTableEditor::minWidth, UnzTableEditor::defaultWidth })
            {
                editor->setSize (width, UnzTableEditor::defaultHeight);
                editor->refreshNow();
                const auto t = editor->getLocalArea (&bar.tempo, bar.tempo.getLocalBounds());
                const auto m = editor->getLocalArea (&bar.moodBar, bar.moodBar.getLocalBounds());
                const auto e = editor->getLocalArea (&bar.exportHandle, bar.exportHandle.getLocalBounds());
                fits = fits && bar.tempo.isVisible() && t.getWidth() == 72 && editor->getLocalBounds().contains (t)
                    && ! t.intersects (m) && ! t.intersects (e) && m.getWidth() >= 140;
            }
            editor->setSize (UnzTableEditor::defaultWidth, UnzTableEditor::defaultHeight);
            editor->refreshNow();
            const auto centre = editor->getLocalArea (&bar.tempo, bar.tempo.getLocalBounds()).getCentre();
            check (fits && editor->infoKeyAt (centre) == "ui.tempo" && bar.tempo.getTextFromValue (bar.tempo.getValue()) == "120 bpm",
                   "on the clock, the tempo (\"120 bpm\") shows by the transport, fits at 720 and 860 px, and has an Info View entry");
            bar.tempo.setValue (132.0, juce::sendNotificationSync);
            check (solo.p->getClockBpm() == 132.0, "dragging it sets the clock's tempo");
            bar.tempo.setValue (120.0, juce::sendNotificationSync);
            snapshot (*editor, "editor-standalone", fixtures, out, update);
            solo.p->editorBeingDeleted (editor);
        }
    }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 3)
    {
        std::cerr << "usage: UnzTableSnapshot <fixtures dir> <output dir> [--update | --update-parameters | --no-pixels]\n";
        return 2;
    }
    const juce::File fixtures (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]));
    const juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]));
    const bool update = argc > 3 && juce::String (argv[3]) == "--update";
    comparePixels = ! (argc > 3 && juce::String (argv[3]) == "--no-pixels");
    fixtures.createDirectory();
    out.createDirectory();

    std::cout << "== snapshots ==\n";
    {
        UnzTableProcessor processor;
        std::unique_ptr<juce::AudioProcessorEditor> base (processor.createEditorIfNeeded());
        auto* editor = dynamic_cast<UnzTableEditor*> (base.get());
        check (editor != nullptr, "the editor opens");
        if (editor == nullptr)
            return 1;
        check (editor->getWidth() == UnzTableEditor::defaultWidth && editor->getHeight() == UnzTableEditor::defaultHeight,
               "it opens at 860x560");
        snapshot (*editor, "editor", fixtures, out, update);
        // A host resizes through the constrainer (setBoundsConstrained), not setSize.
        editor->setBoundsConstrained ({ 0, 0, 100, 100 });
        check (editor->isResizable() && editor->getWidth() == UnzTableEditor::minWidth && editor->getHeight() == UnzTableEditor::minHeight,
               "it is resizable and can't be made smaller than 720x480");
        snapshot (*editor, "editor-small", fixtures, out, update);
        editor->setSize (1200, 800);
        snapshot (*editor, "editor-large", fixtures, out, update);
        editor->setSize (UnzTableEditor::defaultWidth, UnzTableEditor::defaultHeight);
        editor->setSkin ("light");
        snapshot (*editor, "editor-light", fixtures, out, update);
        processor.editorBeingDeleted (editor);
    }
    {
        // Playing: 4 bars recorded into a 2-bar buffer, then 4 frozen at 50%, so the trace has
        // both colours and the loop its notes.
        Rig rig;
        std::unique_ptr<juce::AudioProcessorEditor> holder (rig.p->createEditorIfNeeded());
        auto* editor = dynamic_cast<UnzTableEditor*> (holder.get());
        rig.set (ids::bufferLength, 1.0f);
        rig.set (ids::bichordChance, 25.0f);
        rig.run (16.0, 512);
        editor->refreshNow();
        rig.set (ids::livMem, 50.0f);
        rig.run (16.0, 512);
        editor->refreshNow();
        snapshot (*editor, "editor-playing", fixtures, out, update);
        rig.p->editorBeingDeleted (editor);
    }
    {
        // The README's picture (docs/screenshot.png, copied by run_snapshot.sh --readme): a
        // factory mood playing, the loop half in, at 2x for high-density screens. Not compared.
        Rig rig;
        std::unique_ptr<juce::AudioProcessorEditor> holder (rig.p->createEditorIfNeeded());
        auto* editor = dynamic_cast<UnzTableEditor*> (holder.get());
        auto& moods = rig.p->getMoods();
        for (int i = 0; i < moods.getEntries().size(); ++i)
            if (moods.getEntries()[i].name == "Glass Arpeggio")
                moods.load (i);
        rig.set (ids::bufferLength, 1.0f);   // 2 bars
        rig.run (24.0, 512);
        editor->refreshNow();
        rig.set (ids::livMem, 40.0f);
        rig.run (12.0, 512);
        editor->refreshNow();
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
        const auto file = out.getChildFile ("readme.png");
        file.deleteFile();
        juce::FileOutputStream stream (file);
        check (rig.p->getMoodName() == "Glass Arpeggio" && image.getWidth() == 2 * editor->getWidth()
                   && juce::PNGImageFormat().writeImageToStream (image, stream),
               "the README picture: Glass Arpeggio playing, at 2x (" + file.getFileName() + ")");
        rig.p->editorBeingDeleted (editor);
    }

    testParameters (fixtures.getParentDirectory(), argc > 3 && juce::String (argv[3]) == "--update-parameters");
    testEngine();
    testThruAndKeys();
    testLayout();
    testState();
    testRealtime();
    testEditor();
    testTrace();
    testExport();
    testMoods();
    testResyncParameter();
    testClock (fixtures, out, update);

    std::cout << (failures == 0 ? "\nUnzTableSnapshot: all passed\n" : "\n*** UnzTableSnapshot: " + std::to_string (failures) + " failure(s)\n");
    return failures == 0 ? 0 : 1;
}
