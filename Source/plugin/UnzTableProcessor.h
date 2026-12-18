// The plug-in (PLAN.md §5). A VST3 instrument with a silent audio output whose MIDI output is
// the stream: in Live, another track takes it with "MIDI From: <track> → UnzTable" (§2).
//
// Each block (audio thread, no allocation):
//   1. the parameters → a Mood (Parameters.h);
//   2. the incoming notes → Keys Input; with Keys Input on, the held notes are the pool;
//   3. the host transport → the engine, as stopped when Play is off (so its notes end);
//   4. the output: the engine's notes, plus the input when Thru is on.
// Bypassed, the stream stops (its notes end) and the input passes through unchanged.
//
// Two builds from UnzTable.jucer: the VST3 instrument and the Standalone app (which has no
// transport, so the stream stays still: open question 5).
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "../core/engine/KeysInput.h"
#include "../core/engine/MemoryBuffer.h"
#include "../core/engine/OfflineRenderer.h"
#include "../core/engine/StreamEngine.h"
#include "MoodLibrary.h"
#include "Parameters.h"
#include <array>
#include <atomic>
#include <memory>

namespace unztable
{
    class UnzTableProcessor : public juce::AudioProcessor
    {
    public:
        UnzTableProcessor();
        ~UnzTableProcessor() override = default;

        void prepareToPlay (double sampleRate, int samplesPerBlock) override;
        void releaseResources() override {}
        bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
        void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
        using AudioProcessor::processBlock;
        using AudioProcessor::processBlockBypassed;

        juce::AudioProcessorEditor* createEditor() override;
        bool hasEditor() const override { return true; }

        const juce::String getName() const override { return JucePlugin_Name; }
        bool acceptsMidi() const override { return true; }
        bool producesMidi() const override { return true; }
        bool isMidiEffect() const override { return false; }
        double getTailLengthSeconds() const override { return 0.0; }

        // One program, named as the mood: the moods are in the editor, not host programs
        // (MoodLibrary.h says why).
        int getNumPrograms() override { return 1; }
        int getCurrentProgram() override { return 0; }
        void setCurrentProgram (int) override {}
        const juce::String getProgramName (int) override { return getMoodName(); }
        void changeProgramName (int, const juce::String&) override {}

        // The saved state (version 3):
        //   <UnzTable version="3" seed="<16 hex digits>">
        //     <PARAMETERS .../>           the parameters (AudioProcessorValueTreeState)
        //     <Memory>UZMEM 1 …</Memory>  the buffer (MemoryBuffer::serialize)
        //     <UI width=… height=… skin=…/>  the editor's own preferences (Phase 5)
        //     <Export bars="4" source="live"/>  Export's length and source (Phase 6)
        //     <Clock bpm="120"/>          the internal clock's tempo (1.1; 120 if missing)
        //     <Mood name="…"><PARAM id=… value=…/>…</Mood>  the mood loaded last and its values,
        //                                 so "edited" survives a reload (Phase 8)
        //   </UnzTable>
        // A version 1 state (Phase 0) restores the defaults; a state without a Mood (Phases 4-7)
        // is Init's. setStateInformation ignores data that isn't UnzTable's (empty, damaged,
        // another plug-in's) and keeps the current state; a damaged Memory or seed alone is
        // skipped, keeping the rest. Restoring never applies a mood: the parameters are the set's.
        void getStateInformation (juce::MemoryBlock& destData) override;
        void setStateInformation (const void* data, int sizeInBytes) override;
        static constexpr int stateVersion = 3;
        static constexpr const char* stateType = "UnzTable";

        juce::AudioProcessorValueTreeState& getParameterState() noexcept { return parameters; }

        // The stream's seed (saved with the set); reseed picks a new one at random. Both take
        // effect at the next block, which ends every note and starts the stream over.
        uint64_t getSeed() const noexcept { return seed.load (std::memory_order_relaxed); }
        void setSeed (uint64_t);
        void reseed();

        // Message thread: the memory buffer (a copy), and the mood the parameters make now.
        void copyMemory (MemoryBuffer& dest) { engine->copyMemory (dest); }
        const StreamEngine& getEngine() const noexcept { return *engine; }   // its memory display atomics
        Mood moodFromParameters() const;

        // Activity for the editor (written by the audio thread, read by the message thread):
        // MIDI events received, notes sent, whether the host transport is playing, whether the
        // stream is (transport, Play and not bypassed), the beat at the end of the last block
        // and the bar's length in beats.
        std::atomic<uint32_t> eventsIn { 0 }, notesOut { 0 };
        std::atomic<bool> transportPlaying { false }, streamPlaying { false };
        std::atomic<double> beatNow { 0.0 }, barBeats { 4.0 };

        // The Keys Input pool now (up to 4 notes, in order; -1 past its size).
        std::array<std::atomic<int>, KeysInput::maxPool> keysPool { { -1, -1, -1, -1 } };

        // The notes sent, for the editor's trace: a single-producer, single-consumer queue the
        // audio thread fills (dropping notes when it is full) and the editor empties.
        struct TraceNote
        {
            double beat = 0.0;
            int16_t note = 0;
            uint8_t velocity = 0;   // 0: a note-off
            uint8_t source = 0;     // MidiEvent::live or MidiEvent::buffer
        };
        static constexpr int traceCapacity = 4096;
        int readTrace (TraceNote* dest, int max);   // message thread: what has arrived, oldest first

        // The editor's preferences (size, skin), saved with the set. Message thread.
        juce::ValueTree uiState { "UI" };

        // Export (PLAN.md §3.5), message thread: N bars (1-32) of a new variation of the mood
        // now (a fresh seed), or of the memory buffer, written as a .mid to the temp folder for
        // the editor's handle to drag into the host. Empty, with `error`, if there is nothing to
        // export. Old exports (over a day) are deleted. Its length and source are saved with the
        // set.
        juce::File writeExport (juce::String& error);
        int getExportBars() const noexcept { return exportBars; }

        // The internal clock (v1.1, PLAN.md §10, question 5): in the Standalone, which has no host
        // transport, the stream runs on its own clock in 4/4 at this tempo (saved in the state),
        // from bar 1 whenever Play turns on. In a host it never runs: the stream plays only with
        // the transport. usesInternalClock: as of the last block.
        static constexpr double minClockBpm = 40.0, maxClockBpm = 240.0, defaultClockBpm = 120.0;
        double getClockBpm() const noexcept { return clockBpm.load (std::memory_order_relaxed); }
        void setClockBpm (double bpm) noexcept
        {
            clockBpm.store (std::isfinite (bpm) ? juce::jlimit (minClockBpm, maxClockBpm, bpm) : defaultClockBpm, std::memory_order_relaxed);
        }
        bool usesInternalClock() const noexcept { return internalClockRunning.load (std::memory_order_relaxed); }
        bool internalClockAllowed() const noexcept { return clockAllowed.load (std::memory_order_relaxed); }
        void setInternalClockAllowed (bool allowed) noexcept { clockAllowed.store (allowed, std::memory_order_relaxed); }   // tests
        void setExportBars (int bars) noexcept { exportBars = juce::jlimit (ExportRequest::minBars, ExportRequest::maxBars, bars); }
        bool exportsBuffer() const noexcept { return exportBuffer; }
        void setExportsBuffer (bool buffer) noexcept { exportBuffer = buffer; }
        uint64_t lastExportSeed() const noexcept { return exportSeed; }
        static juce::File exportFolder();

        // The mood the stream plays now: the parameters, with Keys Input's held notes as the
        // pool when it is on (as the audio thread last saw them).
        Mood playingMood() const;

        // Moods (PLAN.md §3.6), message thread. applyMood sets every mood parameter to the
        // tree's value (its default where the tree has none) and makes it the loaded mood; the
        // stream carries on. currentMoodTree is the mood parameters now, as a mood file's tree.
        // The mood is "edited" once a mood parameter differs from what was loaded.
        MoodLibrary& getMoods() noexcept { return *moods; }
        void applyMood (const juce::ValueTree& mood, const juce::String& name);
        juce::ValueTree currentMoodTree() const;
        juce::String getMoodName() const;
        juce::String getMoodAbout() const;   // a factory mood's line, else empty
        bool moodEdited() const;

        // The host's tempo and meter, as of the last block (120, 4/4 before any).
        std::atomic<double> hostBpm { 120.0 };
        std::atomic<int> hostNumerator { 4 }, hostDenominator { 4 };

        static constexpr int midiCapacity = 8192;   // bytes reserved for the output buffer

    private:
        static BusesProperties makeBuses();
        void run (juce::AudioBuffer<float>&, juce::MidiBuffer&, bool bypassed);
        Transport readTransport (bool& hasPosition) const;   // hasPosition: a host transport (a ppq position)

        juce::AudioProcessorValueTreeState parameters;
        ParameterReader reader;
        std::unique_ptr<StreamEngine> engine;   // large (the buffer): on the heap
        Mood mood;
        KeysInput keys;
        BlockEvents events;
        juce::MidiBuffer output;
        std::atomic<uint64_t> seed { StreamGenerator::defaultSeed };
        juce::AbstractFifo traceFifo { traceCapacity };
        std::array<TraceNote, traceCapacity> trace {};
        void pushTrace (const Transport&, int numSamples);
        int exportBars = 4;
        std::atomic<double> clockBpm { defaultClockBpm };
        std::atomic<bool> clockAllowed { false }, internalClockRunning { false };
        double clockPpq = 0.0;   // audio thread
        bool exportBuffer = false;
        uint64_t exportSeed = 0;

        std::unique_ptr<MoodLibrary> moods;
        juce::CriticalSection moodLock;      // the name and values (the host may save off the message thread)
        juce::String moodName { "Init" };
        std::vector<float> loadedMood;        // per parameter (getParameters' order): its value
                                              // as loaded (0-1), or -1 for a non-mood parameter
        void setLoadedMood (const juce::ValueTree& mood, const juce::String& name);
        juce::ValueTree loadedMoodTree() const;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UnzTableProcessor)
    };
}
