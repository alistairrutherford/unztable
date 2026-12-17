// The Info View (as ChordChimp's, NoteCap's and Live's own): a strip along the bottom of the
// editor that says what the thing under the mouse does, in a bold title and a line or two of
// text; elsewhere a short hint. It replaces tooltips.
//
// Every description is in one table (InfoView.cpp), keyed by what is pointed at: a parameter's
// ID, or its family for the numbered slots ("time3Weight" → "timeWeight", "note5" → "note"),
// "ui.…" for the buttons that aren't parameters and "display.…" for the trace and the loop
// strip. For a parameter the editor puts its name and current value in the title.
#pragma once

#include "Skin.h"

namespace unztable::ui
{
    class InfoView : public juce::Component
    {
    public:
        explicit InfoView (const Style& s) : style (s) {}

        static constexpr int stripHeight = 50;

        // A key's table entry: the key itself, else its family (the digits taken out).
        static juce::String entryKey (const juce::String& key);
        static juce::String titleFor (const juce::String& key);
        static juce::String textFor (const juce::String& key);
        static bool has (const juce::String& key);
        static juce::StringArray keys();
        static juce::String hint();

        // Shows the key's entry, with `title` and `text` in place of its own when there are
        // some; the hint for an empty or unknown key.
        void showKey (const juce::String& key, const juce::String& title = {}, const juce::String& text = {});
        const juce::String& shownKey() const noexcept { return key; }
        const juce::String& shownTitle() const noexcept { return shownTitleText; }
        const juce::String& shownText() const noexcept { return text; }

        void paint (juce::Graphics&) override;

    private:
        const Style& style;
        juce::String key, shownTitleText, text { hint() };
    };
}
