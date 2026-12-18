#include "InfoView.h"

namespace unztable::ui
{
    namespace
    {
        struct Info { const char* key; const char* title; const char* text; };

        // One entry per control (or slot family) and display: what it does, and what its
        // settings mean, in a line or two. UTF-8.
        const Info table[] = {
            // ---- The top bar -------------------------------------------------------------------
            { "ui.export", "Export",
              "Drag into a clip slot or the Arrangement: N bars of a new variation of these settings (a new seed each drag), or of the memory. Click for the length and source." },
            { "ui.mood", "Mood",
              "Click for the moods: the factory set and your own, and Save to keep these settings as a mood. A mood leaves Play, Thru, Keys, Latch and the Memory section alone." },
            { "ui.moodPrevious", "Previous mood", "Loads the mood before this one in the list." },
            { "ui.moodNext", "Next mood", "Loads the mood after this one in the list." },
            { "ui.reseed", "Reseed", "Starts the stream over with a new random seed. The seed is saved with the set, so a stream you like comes back." },
            { "ui.skin", "Skin", "Dark or light." },
            { "ui.tempo", "Tempo",
              "The Standalone's own clock (it has no host transport): drag up or down, double-click for 120. Play starts the stream from bar 1, in 4/4." },
            { "display.transport", "Transport", "Whether the stream is playing: with the host's transport, Play on and the device on." },

            // ---- Time ----------------------------------------------------------------------------
            { "timeWeight", "Time weight",
              "How often this rhythmic value is picked: drag up and down, or across the bars to draw. 0: never. Double-click: its default." },
            { "timeNum", "Time numerator", "The value's numerator (1-16): click for a menu. 3 over 16 is a dotted eighth." },
            { "timeDen", "Time denominator", "The value's denominator: click for a menu. 12, 24 and 6 are triplets; 5 and 7 quintuplets and septuplets." },
            { "ratio", "Ratio",
              "Scales every rhythmic value together: 2x slower, 0.5x faster. Not 1x, the stream drifts off the grid: the accelerando feel." },
            { "resync", "Re-sync",
              "Every N bars the stream lands on the downbeat again, however Ratio and the values have moved it: the gap that would cross it is cut short. Off: it drifts freely." },

            // ---- Pitch ---------------------------------------------------------------------------
            { "noteWeight", "Note weight", "How often this note is picked: drag up and down, or across the bars to draw. Double-click: its default." },
            { "note", "Note", "The slot's note: click for a menu (Off leaves the slot out). With Keys on, slots 1-4 give their weights to the held notes." },
            { "keysInput", "Keys", "Plays the notes held on UnzTable's track (up to 4) in place of the pool, with slots 1-4's weights." },
            { "latch", "Latch", "Keys: the last notes held keep playing after you let go. Off: let go and the stream rests." },
            { "ui.fill", "Fill", "Fills the pool from a scale and root, two octaves up from Note 1's octave. Also: an octave up or down, or Clear." },

            // ---- Bichords ------------------------------------------------------------------------
            { "bichordChance", "Bichord chance", "How often an onset plays a second note with it." },
            { "intervalA", "Interval A", "The second note's distance from the first, in semitones (up to two octaves either way). Click - or +, or drag." },
            { "intervalB", "Interval B", "The other interval a second note may take. Click - or +, or drag." },
            { "bichordSelection", "Selection", "Between the two intervals: left always A, right always B, in between a mix." },

            // ---- Process -------------------------------------------------------------------------
            { "velocity", "Velocity", "The notes' velocity, before Variation." },
            { "varMode", "Variation mode", "Which way Variation moves the velocity: Add (up), Subtract (down) or Both." },
            { "varAmount", "Variation", "How far each note's velocity may move, at random, from Velocity." },
            { "less", "Less", "Thins the stream: the chance an onset stays silent. The rhythm and notes of the rest don't move." },
            { "delay", "Delay", "Pushes notes later, by this share of the gap to the next onset." },
            { "delayRandom", "Delay random", "On: each note's delay is picked at random, up to Delay." },
            { "delayDry", "Delay dry", "Mute: only the delayed note sounds. Play: the note sounds on time and again, delayed." },
            { "length", "Length", "How long notes last, as a share of the gap to the next onset. 100%: legato." },
            { "lengthRandom", "Length random", "On: each note's length is picked at random, up to Length." },

            // ---- Memory --------------------------------------------------------------------------
            { "bufferLength", "Buffer length", "How many bars the memory holds and loops." },
            { "livMem", "Liv-Mem",
              "0%: the stream plays live and the memory records it. Above: the memory freezes and loops; this is the chance a note comes from it, not the live stream." },
            { "display.loop", "Memory", "The memory's loop and where it is now. Red dot: recording. Hollow: frozen." },
            { "play", "Play", "Off: the stream stops (its notes end), whatever the transport does." },
            { "thru", "Thru", "On: the notes and other MIDI coming into UnzTable's track pass through, with the stream." },

            // ---- The trace -----------------------------------------------------------------------
            { "display.trace", "Output", "The last 4 bars UnzTable played: live notes in its colour, notes from the memory in violet." },
        };

        const Info* find (const juce::String& key)
        {
            if (key.isEmpty())
                return nullptr;
            for (const auto& i : table)
                if (key == i.key)
                    return &i;
            return nullptr;
        }
    }

    juce::String InfoView::entryKey (const juce::String& key)
    {
        if (find (key) != nullptr)
            return key;
        const auto family = key.removeCharacters ("0123456789");
        return find (family) != nullptr ? family : juce::String();
    }

    juce::String InfoView::titleFor (const juce::String& key)
    {
        const auto* i = find (entryKey (key));
        return i != nullptr ? juce::String::fromUTF8 (i->title) : juce::String();
    }

    juce::String InfoView::textFor (const juce::String& key)
    {
        const auto* i = find (entryKey (key));
        return i != nullptr ? juce::String::fromUTF8 (i->text) : juce::String();
    }

    bool InfoView::has (const juce::String& key) { return entryKey (key).isNotEmpty(); }

    juce::StringArray InfoView::keys()
    {
        juce::StringArray out;
        for (const auto& i : table)
            out.add (i.key);
        return out;
    }

    juce::String InfoView::hint() { return "Point at a control or display to see what it does."; }

    void InfoView::showKey (const juce::String& newKey, const juce::String& title, const juce::String& textNow)
    {
        const bool known = has (newKey);
        const auto newTitle = ! known ? juce::String() : title.isNotEmpty() ? title : titleFor (newKey);
        const auto newText = ! known ? hint() : textNow.isNotEmpty() ? textNow : textFor (newKey);
        key = known ? newKey : juce::String();
        if (newTitle == shownTitleText && newText == text)
            return;
        shownTitleText = newTitle;
        text = newText;
        repaint();
    }

    void InfoView::paint (juce::Graphics& g)
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (style().panel);
        g.fillRoundedRectangle (r, 6.0f);
        r = r.reduced (12.0f, 5.0f);
        if (shownTitleText.isNotEmpty())
        {
            g.setColour (style().text);
            g.setFont (font (12.5f, true));
            g.drawText (shownTitleText, r.removeFromTop (16.0f), juce::Justification::centredLeft);
        }
        g.setColour (shownTitleText.isEmpty() ? style().dim : style().text.withAlpha (0.85f));
        g.setFont (font (12.0f));
        g.drawFittedText (text, r.toNearestInt(), juce::Justification::topLeft, 2, 1.0f);
    }
}
