#include "UnzTableEditor.h"
#include "../plugin/UnzTableProcessor.h"

namespace unztable
{
    namespace
    {
        const juce::Identifier widthId ("width"), heightId ("height"), skinId ("skin");

        // Every component under `c` (itself included), depth first.
        void forEachComponent (juce::Component& c, const std::function<void (juce::Component&)>& f)
        {
            f (c);
            for (auto* child : c.getChildren())
                forEachComponent (*child, f);
        }
    }

    UnzTableEditor::UnzTableEditor (UnzTableProcessor& p)
        : AudioProcessorEditor (p), processor (p), bindings (p.getParameterState()),
          topBar (p, style, [this] { processor.reseed(); }, [this] { setSkin (skinName() == "dark" ? "light" : "dark"); }),
          time (bindings, style), pitch (bindings, style), bichords (bindings, style), process (bindings, style),
          memory (bindings, style), trace (style), info (style), memoryCopy (std::make_unique<MemoryBuffer>())
    {
        // The saved preferences first: setResizeLimits and the first layouts would otherwise
        // store the minimum over the saved size. Nothing is stored until the editor is up, so
        // opening it doesn't tell the host the state changed.
        auto& ui = processor.uiState;
        style.skin = &ui::Skin::named (ui.getProperty (skinId, "dark").toString());
        lookAndFeel.applySkin();
        for (auto* c : std::initializer_list<juce::Component*> { &topBar, &time, &pitch, &bichords, &process, &memory, &trace, &info })
            addAndMakeVisible (c);
        setLookAndFeel (&lookAndFeel);   // after the children: their text boxes are made again in it
        addMouseListener (this, true);   // hovering over any child updates the Info View

        const int width = juce::jlimit (minWidth, maxWidth, (int) ui.getProperty (widthId, defaultWidth));
        const int height = juce::jlimit (minHeight, maxHeight, (int) ui.getProperty (heightId, defaultHeight));
        setResizable (true, true);
        setResizeLimits (minWidth, minHeight, maxWidth, maxHeight);
        setSize (width, height);
        sizeRestored = true;

        lastNotes = processor.notesOut.load (std::memory_order_relaxed);
        timerCallback();
        startTimerHz (30);
    }

    UnzTableEditor::~UnzTableEditor()
    {
        stopTimer();
        setLookAndFeel (nullptr);
    }

    void UnzTableEditor::setSkin (const juce::String& name)
    {
        style.skin = &ui::Skin::named (name);
        lookAndFeel.applySkin();
        sendLookAndFeelChange();
        processor.uiState.setProperty (skinId, style.skin->name, nullptr);
        timerCallback();
        repaint();
    }

    void UnzTableEditor::paint (juce::Graphics& g)
    {
        g.fillAll (style().background);
    }

    void UnzTableEditor::resized()
    {
        constexpr int margin = 10, gap = 8;
        auto r = getLocalBounds().reduced (margin, 0);
        topBar.setBounds (r.removeFromTop (44).reduced (2, 0));
        r.removeFromBottom (margin);
        info.setBounds (r.removeFromBottom (ui::InfoView::stripHeight));
        r.removeFromBottom (gap);
        trace.setBounds (r.removeFromBottom (juce::jlimit (60, 120, getHeight() / 7)));
        r.removeFromBottom (gap);

        // The lower row has a fixed height (three rows of captioned controls); the pools' row
        // takes the rest.
        auto lower = r.removeFromBottom (juce::jlimit (144, 176, r.getHeight() / 2));
        r.removeFromBottom (gap);
        const int timeWidth = juce::roundToInt ((float) (r.getWidth() - gap) * 0.37f);
        time.setBounds (r.removeFromLeft (timeWidth));
        r.removeFromLeft (gap);
        pitch.setBounds (r);

        const int w = lower.getWidth() - gap * 2;
        bichords.setBounds (lower.removeFromLeft (juce::roundToInt ((float) w * 0.25f)));
        lower.removeFromLeft (gap);
        process.setBounds (lower.removeFromLeft (juce::roundToInt ((float) w * 0.45f)));
        lower.removeFromLeft (gap);
        memory.setBounds (lower);

        if (sizeRestored)
        {
            processor.uiState.setProperty (widthId, getWidth(), nullptr);
            processor.uiState.setProperty (heightId, getHeight(), nullptr);
        }
    }

    juce::Rectangle<int> UnzTableEditor::areaFor (const juce::String& paramId)
    {
        juce::Rectangle<int> found;
        forEachComponent (*this, [&] (juce::Component& c)
        {
            if (! found.isEmpty())
                return;
            if (auto* source = dynamic_cast<ui::InfoSource*> (&c))
            {
                const auto local = source->areaFor (paramId);
                if (! local.isEmpty())
                    found = getLocalArea (&c, local);
            }
        });
        return found;
    }

    juce::String UnzTableEditor::infoKeyAt (juce::Point<int> p)
    {
        // The innermost thing under the point that says something: an InfoSource asks its own
        // key; anything else by its component ID. (From the children down: the editor's own
        // getComponentAt needs it to be on screen.)
        juce::Component* hit = nullptr;
        for (int i = getNumChildComponents(); --i >= 0 && hit == nullptr;)
        {
            auto* child = getChildComponent (i);
            if (child->isVisible() && child->getBounds().contains (p))
                hit = child->getComponentAt (child->getLocalPoint (this, p));
        }
        for (auto* c = hit; c != nullptr && c != this; c = c->getParentComponent())
        {
            juce::String key;
            if (auto* source = dynamic_cast<ui::InfoSource*> (c))
                key = source->infoKeyAt (c->getLocalPoint (this, p));
            else
                key = c->getComponentID();
            if (ui::InfoView::has (key))
                return key;
        }
        return {};
    }

    juce::String UnzTableEditor::titleFor (const juce::String& key) const
    {
        // A parameter: its name and value now; anything else: its entry's title.
        if (auto* p = bindings.param (key))
            return p->getName (64) + ":  " + p->getCurrentValueAsText();
        if (key == "ui.export")
            return topBar.exportHandle.status();
        if (key == "ui.mood")
            return "Mood:  " + processor.getMoodName() + (processor.moodEdited() ? "  (edited)" : "");
        return {};
    }

    juce::String UnzTableEditor::textFor (const juce::String& key) const
    {
        // A factory mood: its own line first.
        if (key == "ui.mood")
            if (const auto about = processor.getMoodAbout(); about.isNotEmpty())
                return about + "  Click for the moods, or to save these settings as one.";
        return {};
    }

    void UnzTableEditor::showInfoAt (juce::Point<int> p)
    {
        const auto key = infoKeyAt (p);
        info.showKey (key, titleFor (key), textFor (key));
    }

    void UnzTableEditor::mouseEnter (const juce::MouseEvent& e) { showInfoAt (e.getEventRelativeTo (this).getPosition()); }
    void UnzTableEditor::mouseMove (const juce::MouseEvent& e)  { showInfoAt (e.getEventRelativeTo (this).getPosition()); }
    void UnzTableEditor::mouseDrag (const juce::MouseEvent& e)  { showInfoAt (e.getEventRelativeTo (this).getPosition()); }

    void UnzTableEditor::mouseExit (const juce::MouseEvent& e)
    {
        // Moving between children also sends exits: clear only on leaving the editor.
        if (! getLocalBounds().contains (e.getEventRelativeTo (this).getPosition()))
            info.showKey ({});
    }

    void UnzTableEditor::readTrace()
    {
        std::array<UnzTableProcessor::TraceNote, 256> chunk;
        for (int n; (n = processor.readTrace (chunk.data(), (int) chunk.size())) > 0;)
            for (int i = 0; i < n; ++i)
                trace.add (chunk[(size_t) i].beat, chunk[(size_t) i].note, chunk[(size_t) i].velocity, chunk[(size_t) i].source);
    }

    void UnzTableEditor::timerCallback()
    {
        const bool streamPlaying = processor.streamPlaying.load (std::memory_order_relaxed);
        const double beat = processor.beatNow.load (std::memory_order_relaxed);
        const double bar = processor.barBeats.load (std::memory_order_relaxed);

        const auto notes = processor.notesOut.load (std::memory_order_relaxed);
        outLight = notes != lastNotes ? 1.0f : juce::jmax (0.0f, outLight - 0.08f);
        lastNotes = notes;
        topBar.setState (streamPlaying, processor.transportPlaying.load (std::memory_order_relaxed), outLight, skinName(),
                        processor.usesInternalClock());
        topBar.exportHandle.refresh();
        topBar.moodBar.refresh();

        time.refresh();
        std::array<int, 4> pool {};
        for (size_t i = 0; i < pool.size(); ++i)
            pool[i] = processor.keysPool[i].load (std::memory_order_relaxed);
        pitch.refresh (bindings.value (ids::keysInput) >= 0.5f, pool);
        bichords.refresh();

        readTrace();
        trace.setNow (beat, bar, streamPlaying);

        // The memory: its loop every tick; its notes (a copy, under the engine's lock) 5 times a
        // second, and at once when the loop changes.
        // Before the first block that plays (a set just opened), the loop is the buffer's own.
        const double played = processor.getEngine().memoryLoopBeats();
        if (++memoryTicks >= 6 || played != memory.loop.shownLoop())
        {
            memoryTicks = 0;
            processor.copyMemory (*memoryCopy);
            memory.loop.setMemory (*memoryCopy);
        }
        const double loopBeats = played > 0.0 ? played : (memoryCopy->empty() ? 0.0 : memoryCopy->length());
        const bool recording = bindings.value (ids::livMem) <= 0.0f;   // as the engine decides
        memory.loop.setState (beat, loopBeats, bar, recording, streamPlaying);

        // A value changing under the mouse (dragged, automated) shows in the Info View's title.
        if (info.shownKey().isNotEmpty())
            info.showKey (info.shownKey(), titleFor (info.shownKey()), textFor (info.shownKey()));
    }
}
