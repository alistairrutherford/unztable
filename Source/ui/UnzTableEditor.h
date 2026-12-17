// The editor (PLAN.md §6): one resizable window, dark and light skins.
//
//   top bar      the name · the transport and Out light · Reseed · the skin
//   upper row    TIME (8 weight bars, their n/d, Ratio) · PITCH (16 weight bars, their notes,
//                Keys, Latch, Fill)
//   lower row    BICHORDS · PROCESS · MEMORY (buffer length, Play, Thru, Liv-Mem, the loop)
//   OUTPUT       the last 4 bars of output: live notes and buffer notes in two colours
//   Info View    what is under the mouse (InfoView.h); it replaces tooltips
//
// The sections sit in two rows, not the one row of five the plan first drew: the pools' bars
// and note names need the width (Pitch's 16 at the 720 px minimum are 26 px each).
//
// Everything a control sets is a host parameter; the editor keeps only its size and skin, in
// the processor's uiState (saved with the set). Refreshed at 30 Hz from the processor.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "InfoView.h"
#include "Sections.h"

namespace unztable
{
    class UnzTableProcessor;

    class UnzTableEditor : public juce::AudioProcessorEditor, private juce::Timer
    {
    public:
        explicit UnzTableEditor (UnzTableProcessor&);
        ~UnzTableEditor() override;

        static constexpr int defaultWidth = 860, defaultHeight = 560;
        static constexpr int minWidth = 720, minHeight = 480;
        static constexpr int maxWidth = 1800, maxHeight = 1200;

        void paint (juce::Graphics&) override;
        void resized() override;

        // "dark" or "light" (saved with the set).
        void setSkin (const juce::String& name);
        const juce::String& skinName() const noexcept { return style.skin->name; }

        // For tests (Tests/Snapshot): read the processor now, without waiting for the timer; the
        // parameters a control is bound to; where a parameter's control is (editor coordinates,
        // empty if none); the parts.
        void refreshNow() { timerCallback(); }
        const std::set<juce::String>& boundParameters() const noexcept { return bindings.boundIds(); }
        juce::Rectangle<int> areaFor (const juce::String& paramId);
        ui::TimePanel& getTime() noexcept { return time; }
        ui::PitchPanel& getPitch() noexcept { return pitch; }
        ui::BichordsPanel& getBichords() noexcept { return bichords; }
        ui::MemoryPanel& getMemory() noexcept { return memory; }
        ui::TraceView& getTrace() noexcept { return trace; }
        ui::TopBar& getTopBar() noexcept { return topBar; }

        // The Info View: the key of what is at `p` (editor coordinates; empty over nothing
        // described), and showing it as hovering does.
        juce::String infoKeyAt (juce::Point<int> p);
        void showInfoAt (juce::Point<int> p);
        ui::InfoView& infoView() noexcept { return info; }

        void mouseEnter (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;

    private:
        void timerCallback() override;
        juce::String titleFor (const juce::String& key) const;
        juce::String textFor (const juce::String& key) const;   // a text in place of the entry's, or empty
        void readTrace();

        UnzTableProcessor& processor;
        ui::Style style;
        ui::LookAndFeel lookAndFeel { style };
        ui::Bindings bindings;

        ui::TopBar topBar;
        ui::TimePanel time;
        ui::PitchPanel pitch;
        ui::BichordsPanel bichords;
        ui::ProcessPanel process;
        ui::MemoryPanel memory;
        ui::TraceView trace;
        ui::InfoView info;

        std::unique_ptr<MemoryBuffer> memoryCopy;   // large: on the heap
        int memoryTicks = 0;
        uint32_t lastNotes = 0;
        float outLight = 0.0f;
        bool sizeRestored = false;   // until then, resized() leaves the saved size alone

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UnzTableEditor)
    };
}
