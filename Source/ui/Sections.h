// The editor's parts (PLAN.md §6).
//
//   TopBar         the name, the transport, the Out light, Export, Reseed and the skin
//   ExportHandle   drag it into the host: N bars of a new variation (or of the memory) as a
//                  .mid; click it for the length and the source
//   TimePanel      8 weight bars over their n/d (click to change), the Ratio knob
//   PitchPanel     16 weight bars over their note names (click to change); Keys, Latch, Fill
//   BichordsPanel  chance, intervals A and B (steppers), Selection between them
//   ProcessPanel   velocity (+ variation and its mode), less, delay (+ random, dry), length (+ random)
//   MemoryPanel    buffer length, Play, Thru, the large Liv-Mem bar and the loop with its playhead
//   TraceView      the last 4 bars of output, live notes and buffer notes in two colours
#pragma once

#include "Controls.h"
#include "../core/engine/MemoryBuffer.h"
#include <memory>
#include <vector>

namespace unztable
{
    class UnzTableProcessor;
}

namespace unztable::ui
{
    // A section: a rounded panel with its title; children go in body().
    class Panel : public juce::Component
    {
    public:
        Panel (const Style& s, const juce::String& t) : style (s), title (t) {}
        void paint (juce::Graphics&) override;

        static constexpr int headerHeight = 24, padding = 8, gap = 6;
        juce::Rectangle<int> header() const { return getLocalBounds().removeFromTop (headerHeight).reduced (padding, 3).withTrimmedLeft (titleWidth()); }
        juce::Rectangle<int> body() const { return getLocalBounds().withTrimmedTop (headerHeight).reduced (padding, 0).withTrimmedBottom (padding); }

    protected:
        int titleWidth() const;
        const Style& style;
        juce::String title;
    };

    //==============================================================================================
    class ExportHandle : public juce::Component
    {
    public:
        ExportHandle (UnzTableProcessor&, const Style&);

        // What it does now (the Info View's title): the bars and source, or why the last drag
        // gave nothing.
        juce::String status() const;
        // The file a drag hands over (the tests call it; a drag calls it once it starts).
        juce::File prepareFile();
        void setBars (int bars);
        void setBuffer (bool buffer);
        void refresh();   // repaints if the bars or source changed (state restored)

        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;

    private:
        void showMenu();
        UnzTableProcessor& processor;
        const Style& style;
        juce::String error;
        int shownBars = 0;
        bool shownBuffer = false, dragging = false, dragged = false;
    };

    // The mood (PLAN.md §3.6, Phase 8): previous, the name (a star when edited; click for the
    // list, Save and the folder), next.
    class MoodBar : public juce::Component
    {
    public:
        MoodBar (UnzTableProcessor&, const Style&);

        void refresh();                 // repaints if the name or "edited" changed
        juce::String shownName() const; // "Name", or "Name *" when edited
        void showMenu();
        void askToSave();               // the Save dialog (async)

        void paint (juce::Graphics&) override;
        void resized() override;

        struct Step : public juce::Button
        {
            Step (const Style& s, bool next);
            void paintButton (juce::Graphics&, bool over, bool down) override;
            const Style& style;
            const bool forward;
        };

    private:
        struct Name : public juce::Component
        {
            explicit Name (MoodBar& b) : bar (b) { setComponentID ("ui.mood"); setMouseCursor (juce::MouseCursor::PointingHandCursor); }
            void mouseDown (const juce::MouseEvent&) override { bar.showMenu(); }
            MoodBar& bar;
        };

        void save (const juce::String& name, bool confirmed);
        void tell (const juce::String& title, const juce::String& message);

        UnzTableProcessor& processor;
        const Style& style;
        Step previous, next;
        Name name { *this };
        juce::String shown;
        std::unique_ptr<juce::AlertWindow> dialog;
    };

    class TopBar : public juce::Component
    {
    public:
        TopBar (UnzTableProcessor&, const Style&, std::function<void()> onReseed, std::function<void()> onSkin);

        // internalClock: the Standalone's own clock is in use, so the tempo shows.
        void setState (bool streamPlaying, bool transportPlaying, float outLight, const juce::String& skinName,
                       bool internalClock = false);
        void paint (juce::Graphics&) override;
        void resized() override;

        juce::TextButton reseed { "Reseed" }, skin { "Dark" };
        ExportHandle exportHandle;
        MoodBar moodBar;
        juce::Slider tempo;   // the internal clock's tempo (Standalone only)

    private:
        UnzTableProcessor& processor;
        const Style& style;
        bool stream = false, transport = false, showVersion = true;
        float light = 0.0f;
        juce::Component transportArea;   // for the Info View
    };

    //==============================================================================================
    class TimePanel : public Panel
    {
    public:
        TimePanel (Bindings&, const Style&);
        void resized() override;
        void refresh() { slots.refresh(); }

        SlotRow slots;
        ParamControl ratio, resync;
    };

    class PitchPanel : public Panel
    {
    public:
        PitchPanel (Bindings&, const Style&);
        void resized() override;
        void refresh (bool keysOn, const std::array<int, 4>& pool) { slots.setKeys (keysOn, pool); slots.refresh(); }

        // Fill (also for tests): the pool from a scale at `root`, two octaves; every note an
        // octave up or down (when all fit); every slot off.
        void fill (int root, int scaleIndex);
        void shiftOctave (int delta);
        void clear();
        int fillRoot() const;   // Note 1, else C3

        SlotRow slots;
        ParamControl keys, latch;
        juce::TextButton fillButton { juce::String (juce::CharPointer_UTF8 ("Fill \xe2\x96\xbe")) };

    private:
        void showFillMenu();
        Bindings& bindings;
        int lastScale = 10;   // Minor Pentatonic
    };

    class BichordsPanel : public Panel
    {
    public:
        BichordsPanel (Bindings&, const Style&);
        void resized() override;
        void refresh() { intervalA.refresh(); intervalB.refresh(); }

        ParamControl chance;
        Stepper intervalA, intervalB;
        ParamControl selection;
    };

    class ProcessPanel : public Panel
    {
    public:
        ProcessPanel (Bindings&, const Style&);
        void resized() override;

        ParamControl velocity, varAmount, varMode, less, delay, delayRandom, delayDry, length, lengthRandom;
    };

    // The memory's loop: its bars, its notes (as ticks by pitch), the playhead, and a dot that is
    // red and full while recording, hollow while frozen.
    class LoopView : public juce::Component
    {
    public:
        explicit LoopView (const Style&);
        // `beat`: the transport's; `loopBeats`: the loop now (0: frozen and empty).
        void setState (double beat, double loopBeats, double barBeats, bool recording, bool playing);
        void setMemory (const MemoryBuffer&);
        void paint (juce::Graphics&) override;

        double shownLoop() const noexcept { return loop; }
        int shownEvents() const noexcept { return (int) ticks.size(); }

    private:
        const Style& style;
        double now = 0.0, loop = 0.0, bar = 4.0;
        bool recording = true, playing = false;
        struct Tick { float position, pitch; };
        std::vector<Tick> ticks;   // position 0-1 in the loop, pitch 0-1 within the buffer's range
    };

    class MemoryPanel : public Panel
    {
    public:
        MemoryPanel (Bindings&, const Style&);
        void resized() override;

        ParamControl bufferLength, play, thru, livMem;
        LoopView loop;
    };

    //==============================================================================================
    class TraceView : public juce::Component
    {
    public:
        explicit TraceView (const Style&);

        struct Note
        {
            double start = 0.0, end = -1.0;   // end < start: still sounding
            int note = 60, velocity = 100, source = 0;
        };

        // A note-on or off (velocity 0) at `beat` from the processor's trace queue.
        void add (double beat, int note, int velocity, int source);
        // The transport now: the trace scrolls while playing and holds when stopped; a jump back
        // (a loop, a restart) clears it.
        void setNow (double beat, double barBeats, bool playing);

        const std::vector<Note>& notes() const noexcept { return shown; }
        void paint (juce::Graphics&) override;

        static constexpr int bars = 4;

    private:
        void forgetOld();
        const Style& style;
        std::vector<Note> shown;
        double now = 0.0, bar = 4.0;
        bool playing = false;
    };
}
