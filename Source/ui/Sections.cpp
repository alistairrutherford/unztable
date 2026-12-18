#include "Sections.h"
#include "../plugin/MoodLibrary.h"
#include "../core/engine/Scales.h"
#include "../plugin/Parameters.h"
#include "../plugin/UnzTableProcessor.h"

namespace unztable::ui
{
    namespace
    {
        // A captioned control's cell: a caption over a 22 px control.
        constexpr int cell = ParamControl::captionHeight + ParamControl::controlHeight;

        // Splits `r` into `n` columns with `gap` between them.
        std::vector<juce::Rectangle<int>> columns (juce::Rectangle<int> r, int n, int gap)
        {
            std::vector<juce::Rectangle<int>> out;
            const float w = (float) (r.getWidth() - gap * (n - 1)) / (float) n;
            for (int i = 0; i < n; ++i)
            {
                const int x0 = r.getX() + juce::roundToInt ((w + (float) gap) * (float) i);
                const int x1 = r.getX() + juce::roundToInt ((w + (float) gap) * (float) i + w);
                out.push_back ({ x0, r.getY(), x1 - x0, r.getHeight() });
            }
            return out;
        }
    }

    //==============================================================================================
    int Panel::titleWidth() const
    {
        juce::GlyphArrangement ga;
        ga.addLineOfText (font (11.5f, true), title, 0.0f, 0.0f);
        return juce::roundToInt (ga.getBoundingBox (0, -1, true).getWidth()) + 12;
    }

    void Panel::paint (juce::Graphics& g)
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (style().panel);
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (style().outline.withAlpha (0.6f));
        g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);
        g.setColour (style().dim);
        g.setFont (font (11.5f, true));
        g.drawText (title, getLocalBounds().removeFromTop (headerHeight).reduced (padding, 0), juce::Justification::centredLeft);
    }

    //==============================================================================================
    ExportHandle::ExportHandle (UnzTableProcessor& p, const Style& s) : processor (p), style (s)
    {
        setComponentID ("ui.export");
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        refresh();
    }

    juce::String ExportHandle::status() const
    {
        if (error.isNotEmpty())
            return error;
        const int bars = processor.getExportBars();
        return "Export: " + juce::String (bars) + (bars == 1 ? " bar of " : " bars of ")
             + (processor.exportsBuffer() ? "the memory" : "a new variation");
    }

    void ExportHandle::refresh()
    {
        if (processor.getExportBars() != shownBars || processor.exportsBuffer() != shownBuffer)
        {
            shownBars = processor.getExportBars();
            shownBuffer = processor.exportsBuffer();
            repaint();
        }
    }

    void ExportHandle::setBars (int bars)
    {
        processor.setExportBars (bars);
        error = {};
        refresh();
    }

    void ExportHandle::setBuffer (bool buffer)
    {
        processor.setExportsBuffer (buffer);
        error = {};
        refresh();
    }

    juce::File ExportHandle::prepareFile()
    {
        error = {};
        const auto file = processor.writeExport (error);
        repaint();
        return file;
    }

    void ExportHandle::paint (juce::Graphics& g)
    {
        const auto& k = style();
        const auto accent = shownBuffer ? k.buffer : k.live;
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (k.raised);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (error.isNotEmpty() ? k.record : accent);
        g.drawRoundedRectangle (r, 4.0f, dragging ? 2.0f : 1.0f);

        // Grip dots, the text, and a mark for the menu.
        auto grip = r.removeFromLeft (16.0f).reduced (5.0f, 7.0f);
        g.setColour (accent);
        for (int row = 0; row < 3; ++row)
            for (int col = 0; col < 2; ++col)
                g.fillEllipse (grip.getX() + (float) col * 4.0f, grip.getY() + (float) row * grip.getHeight() / 2.5f, 2.5f, 2.5f);
        juce::Path arrow;
        const float ax = r.getRight() - 9.0f, ay = r.getCentreY();
        arrow.addTriangle (ax - 3.5f, ay - 2.0f, ax + 3.5f, ay - 2.0f, ax, ay + 2.5f);
        g.setColour (k.dim);
        g.fillPath (arrow);
        g.setColour (k.text);
        g.setFont (font (12.0f, true));
        const juce::String text = (shownBuffer ? "Memory " : "Export ") + juce::String (shownBars) + (shownBars == 1 ? " bar" : " bars");
        g.drawFittedText (text, r.withTrimmedRight (16.0f).toNearestInt(), juce::Justification::centred, 1, 0.8f);
    }

    void ExportHandle::mouseDown (const juce::MouseEvent&)
    {
        dragging = dragged = false;
    }

    void ExportHandle::mouseDrag (const juce::MouseEvent& e)
    {
        if (dragged || e.getDistanceFromDragStart() < 4)
            return;
        dragged = true;   // one export a drag
        const auto file = prepareFile();
        if (! file.existsAsFile())
            return;
        dragging = true;
        repaint();
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this,
                                                                    [safe = juce::Component::SafePointer<ExportHandle> (this)]
        {
            if (safe != nullptr)
            {
                safe->dragging = false;
                safe->repaint();
            }
        });
    }

    void ExportHandle::mouseUp (const juce::MouseEvent&)
    {
        if (! dragged)
            showMenu();
        dragging = false;
        repaint();
    }

    void ExportHandle::showMenu()
    {
        juce::PopupMenu menu, bars;
        const int current = processor.getExportBars();
        for (int b = ExportRequest::minBars; b <= ExportRequest::maxBars; ++b)
            bars.addItem (b, juce::String (b) + (b == 1 ? " bar" : " bars"), true, b == current);
        menu.addSectionHeader ("Drag the handle into a clip slot or the Arrangement");
        menu.addSubMenu ("Length: " + juce::String (current) + (current == 1 ? " bar" : " bars"), bars);
        menu.addSeparator();
        menu.addItem (100, "A new variation (a new seed each drag)", true, ! processor.exportsBuffer());
        menu.addItem (101, "The memory, looped", true, processor.exportsBuffer());
        juce::Component::SafePointer<ExportHandle> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe] (int result)
        {
            if (safe == nullptr || result == 0)
                return;
            if (result >= ExportRequest::minBars && result <= ExportRequest::maxBars)
                safe->setBars (result);
            else
                safe->setBuffer (result == 101);
        });
    }

    //==============================================================================================
    MoodBar::Step::Step (const Style& s, bool isNext)
        : juce::Button (isNext ? "Next mood" : "Previous mood"), style (s), forward (isNext)
    {
        setComponentID (isNext ? "ui.moodNext" : "ui.moodPrevious");
    }

    void MoodBar::Step::paintButton (juce::Graphics& g, bool over, bool down)
    {
        const auto& k = style();
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (down ? k.raised.brighter (0.1f) : k.raised);
        g.fillRoundedRectangle (r, 4.0f);
        const auto c = r.getCentre();
        juce::Path tri;
        const float w = 3.5f, h = 4.5f;
        if (forward)
            tri.addTriangle (c.x - w + 1.0f, c.y - h, c.x - w + 1.0f, c.y + h, c.x + w + 1.0f, c.y);
        else
            tri.addTriangle (c.x + w - 1.0f, c.y - h, c.x + w - 1.0f, c.y + h, c.x - w - 1.0f, c.y);
        g.setColour (over ? k.text : k.dim);
        g.fillPath (tri);
    }

    MoodBar::MoodBar (UnzTableProcessor& p, const Style& s)
        : processor (p), style (s), previous (s, false), next (s, true)
    {
        previous.onClick = [this] { processor.getMoods().rescan(); processor.getMoods().step (-1); refresh(); };
        next.onClick = [this] { processor.getMoods().rescan(); processor.getMoods().step (1); refresh(); };
        addAndMakeVisible (previous);
        addAndMakeVisible (name);
        addAndMakeVisible (next);
        shown = shownName();
    }

    juce::String MoodBar::shownName() const
    {
        return processor.getMoodName() + (processor.moodEdited() ? " *" : "");
    }

    void MoodBar::refresh()
    {
        if (auto now = shownName(); now != shown)
        {
            shown = now;
            repaint();
        }
    }

    void MoodBar::resized()
    {
        auto r = getLocalBounds().withSizeKeepingCentre (getWidth(), 24);
        previous.setBounds (r.removeFromLeft (22));
        next.setBounds (r.removeFromRight (22));
        r.reduce (3, 0);
        name.setBounds (r);
    }

    void MoodBar::paint (juce::Graphics& g)
    {
        const auto& k = style();
        const auto r = name.getBounds().toFloat();
        g.setColour (k.raised);
        g.fillRoundedRectangle (r, 4.0f);
        auto t = name.getBounds().reduced (8, 0);
        const auto caret = t.removeFromRight (10).toFloat().withSizeKeepingCentre (8.0f, 5.0f);
        juce::Path down;
        down.addTriangle (caret.getX(), caret.getY(), caret.getRight(), caret.getY(), caret.getCentreX(), caret.getBottom());
        g.setColour (k.dim);
        g.fillPath (down);
        g.setColour (k.text);
        g.setFont (font (12.5f, true));
        g.drawFittedText (shown, t.withTrimmedRight (4), juce::Justification::centredLeft, 1, 0.8f);
    }

    void MoodBar::showMenu()
    {
        auto& moods = processor.getMoods();
        moods.rescan();
        const auto& entries = moods.getEntries();
        const int at = moods.current();
        constexpr int loadBase = 1, saveItem = 10000, folderItem = 10001;

        juce::PopupMenu menu;
        menu.addSectionHeader ("Factory moods");
        bool userHeader = false;
        for (int i = 0; i < entries.size(); ++i)
        {
            if (entries[i].factory < 0 && ! userHeader)
            {
                menu.addSectionHeader ("Your moods");
                userHeader = true;
            }
            menu.addItem (loadBase + i, entries[i].name, true, i == at);
        }
        menu.addSeparator();
        menu.addItem (saveItem, "Save as a mood...");
        menu.addItem (folderItem, "Show the moods folder");

        juce::Component::SafePointer<MoodBar> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&name), [safe] (int result)
        {
            if (safe == nullptr || result == 0)
                return;
            if (result == saveItem)
                safe->askToSave();
            else if (result == folderItem)
            {
                const auto folder = MoodLibrary::userFolder();
                folder.createDirectory();
                folder.startAsProcess();
            }
            else
                safe->processor.getMoods().load (result - loadBase);
            safe->refresh();
        });
    }

    void MoodBar::askToSave()
    {
        const auto current = processor.getMoodName();
        const bool factory = processor.getMoods().isFactoryName (current);
        dialog = std::make_unique<juce::AlertWindow> ("Save as a mood",
                     "The mood parameters (not Play, Thru, Keys, Latch or Memory) go to a file in "
                     + MoodLibrary::userFolder().getFullPathName() + ".",
                     juce::MessageBoxIconType::NoIcon, this);
        dialog->addTextEditor ("name", factory ? juce::String() : current, "Name:");
        dialog->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
        dialog->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<MoodBar> safe (this);
        dialog->enterModalState (true, juce::ModalCallbackFunction::create ([safe] (int result)
        {
            if (safe == nullptr || safe->dialog == nullptr)
                return;
            const auto text = safe->dialog->getTextEditorContents ("name");
            safe->dialog.reset();
            if (result == 1)
                safe->save (text, false);
        }), false);
    }

    void MoodBar::save (const juce::String& moodName, bool confirmed)
    {
        auto& moods = processor.getMoods();
        if (! confirmed && moods.fileExists (moodName) && ! moods.isFactoryName (moodName))
        {
            juce::Component::SafePointer<MoodBar> safe (this);
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Replace the mood?",
                "There is a mood called \"" + moodName.trim() + "\" already. Replace it with these settings?",
                "Replace", "Cancel", this, juce::ModalCallbackFunction::create ([safe, moodName] (int ok)
                {
                    if (safe != nullptr && ok != 0)
                        safe->save (moodName, true);
                }));
            return;
        }
        if (const auto result = moods.save (moodName); result.failed())
            tell ("The mood wasn't saved", result.getErrorMessage());
        refresh();
    }

    void MoodBar::tell (const juce::String& title, const juce::String& message)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, title, message, "OK", this);
    }

    //==============================================================================================
    TopBar::TopBar (UnzTableProcessor& p, const Style& s, std::function<void()> onReseed, std::function<void()> onSkin)
        : exportHandle (p, s), moodBar (p, s), processor (p), style (s)
    {
        addAndMakeVisible (moodBar);
        tempo.setComponentID ("ui.tempo");
        tempo.setSliderStyle (juce::Slider::LinearBarVertical);
        tempo.setRange (UnzTableProcessor::minClockBpm, UnzTableProcessor::maxClockBpm, 1.0);
        tempo.setTextValueSuffix (" bpm");
        tempo.setDoubleClickReturnValue (true, UnzTableProcessor::defaultClockBpm);
        tempo.setValue (p.getClockBpm(), juce::dontSendNotification);
        tempo.onValueChange = [this] { processor.setClockBpm (tempo.getValue()); };
        addChildComponent (tempo);
        reseed.setComponentID ("ui.reseed");
        skin.setComponentID ("ui.skin");
        transportArea.setComponentID ("display.transport");
        transportArea.setInterceptsMouseClicks (true, false);
        reseed.onClick = std::move (onReseed);
        skin.onClick = std::move (onSkin);
        addAndMakeVisible (reseed);
        addAndMakeVisible (skin);
        addAndMakeVisible (transportArea);
        addAndMakeVisible (exportHandle);
    }

    void TopBar::setState (bool streamPlaying, bool transportPlaying, float outLight, const juce::String& skinName,
                           bool internalClock)
    {
        if (internalClock != tempo.isVisible())
        {
            tempo.setVisible (internalClock);
            resized();
            repaint();
        }
        if (internalClock && ! tempo.isMouseButtonDown() && tempo.getValue() != processor.getClockBpm())
            tempo.setValue (processor.getClockBpm(), juce::dontSendNotification);   // a restored state
        const auto skinText = skinName == "light" ? "Light" : "Dark";
        if (streamPlaying == stream && transportPlaying == transport && outLight == light && skin.getButtonText() == skinText)
            return;
        stream = streamPlaying;
        transport = transportPlaying;
        light = outLight;
        skin.setButtonText (skinText);
        repaint();
    }

    void TopBar::resized()
    {
        auto r = getLocalBounds();
        skin.setBounds (r.removeFromRight (64).withSizeKeepingCentre (64, 24));
        r.removeFromRight (6);
        reseed.setBounds (r.removeFromRight (72).withSizeKeepingCentre (72, 24));
        r.removeFromRight (6);
        exportHandle.setBounds (r.removeFromRight (124).withSizeKeepingCentre (124, 24));
        r.removeFromRight (16);

        // From the left: the name (104), the version when there's room, the mood, the transport.
        r.removeFromLeft (104);
        showVersion = r.getWidth() >= 400;
        if (showVersion)
            r.removeFromLeft (56);
        r.removeFromLeft (8);
        // The Standalone's tempo goes before the transport: the mood bar gives up a little room.
        const int tempoWidth = tempo.isVisible() ? 8 + 72 + 8 : 0;
        const int transportWidth = 96 + tempoWidth;
        moodBar.setBounds (r.removeFromLeft (juce::jlimit (tempo.isVisible() ? 140 : 160, 260, r.getWidth() - transportWidth)));
        if (tempo.isVisible())
        {
            r.removeFromLeft (8);
            tempo.setBounds (r.removeFromLeft (72).withSizeKeepingCentre (72, 24));
            r.removeFromLeft (8);
        }
        transportArea.setBounds (r.removeFromRight (juce::jmin (150, juce::jmax (0, r.getWidth()))));
    }

    void TopBar::paint (juce::Graphics& g)
    {
        const auto& k = style();
        auto r = getLocalBounds();
        g.setColour (k.text);
        g.setFont (font (20.0f, true));
        g.drawText ("UnzTable", r.removeFromLeft (104), juce::Justification::centredLeft);
        if (showVersion)
        {
            g.setColour (k.faint);
            g.setFont (font (11.5f));
            g.drawText (juce::String ("v") + JucePlugin_VersionString, r.removeFromLeft (56), juce::Justification::centredLeft);
        }

        // The transport: the stream's state, and the Out light.
        auto t = transportArea.getBounds();
        const auto dot = t.removeFromRight (14).toFloat().withSizeKeepingCentre (10.0f, 10.0f);
        g.setColour (k.raised);
        g.fillEllipse (dot);
        g.setColour (k.live.withAlpha (light));
        g.fillEllipse (dot);
        t.removeFromRight (8);
        const juce::String state = stream ? "Playing" : transport ? "Play is off" : "Stopped";
        g.setColour (stream ? k.live : k.dim);
        g.setFont (font (12.5f, true));
        g.drawText (state, t, juce::Justification::centredRight);
    }

    //==============================================================================================
    TimePanel::TimePanel (Bindings& b, const Style& s)
        : Panel (s, "TIME"), slots (b, s, SlotRow::Kind::time, 0, numTimeSlots),
          ratio (b, s, ids::ratio, "Ratio", true, ParamControl::Look::knob),
          resync (b, s, ids::resync, "Re-sync")
    {
        addAndMakeVisible (slots);
        addAndMakeVisible (ratio);
        addAndMakeVisible (resync);
    }

    void TimePanel::resized()
    {
        auto r = body();
        auto knob = r.removeFromRight (juce::jlimit (60, 84, r.getWidth() / 4));
        r.removeFromRight (gap + 2);
        slots.setBounds (r);
        // Re-sync in the header (as Pitch's Keys, Latch and Fill), over the knob it goes with.
        resync.setCaptionLeft (50);
        resync.setBounds (header().withTrimmedTop (-1).removeFromRight (50 + 76));
        ratio.setBounds (knob.withSizeKeepingCentre (knob.getWidth(), juce::jmin (knob.getHeight(), knob.getWidth() + 40)));
    }

    //==============================================================================================
    PitchPanel::PitchPanel (Bindings& b, const Style& s)
        : Panel (s, "PITCH"), slots (b, s, SlotRow::Kind::pitch, 0, numNoteSlots),
          keys (b, s, ids::keysInput, "Keys", false), latch (b, s, ids::latch, "Latch", false), bindings (b)
    {
        fillButton.setComponentID ("ui.fill");
        fillButton.onClick = [this] { showFillMenu(); };
        for (auto* c : std::initializer_list<juce::Component*> { &slots, &keys, &latch, &fillButton })
            addAndMakeVisible (c);
    }

    void PitchPanel::resized()
    {
        auto h = header().withTrimmedTop (-1);
        fillButton.setBounds (h.removeFromRight (56));
        h.removeFromRight (gap);
        latch.setBounds (h.removeFromRight (52));
        h.removeFromRight (gap);
        keys.setBounds (h.removeFromRight (48));
        slots.setBounds (body());
    }

    int PitchPanel::fillRoot() const
    {
        const int first = juce::roundToInt (bindings.value (ids::note (0)));
        return first >= 0 ? first : 60;
    }

    void PitchPanel::fill (int root, int scaleIndex)
    {
        lastScale = scaleIndex;
        const auto notes = fillFromScale (root, scaleIndex, 2);
        for (int i = 0; i < numNoteSlots; ++i)
        {
            const int n = notes[(size_t) i];
            bindings.set (ids::note (i), (float) n);
            bindings.set (ids::noteWeight (i), n >= 0 ? 100.0f : 0.0f);
        }
        slots.refresh();
    }

    void PitchPanel::shiftOctave (int delta)
    {
        bool fits = true;
        for (int i = 0; i < numNoteSlots; ++i)
        {
            const int n = juce::roundToInt (bindings.value (ids::note (i)));
            fits &= n < 0 || (n + 12 * delta >= 0 && n + 12 * delta <= 127);
        }
        if (! fits)
            return;
        for (int i = 0; i < numNoteSlots; ++i)
            if (const int n = juce::roundToInt (bindings.value (ids::note (i))); n >= 0)
                bindings.set (ids::note (i), (float) (n + 12 * delta));
        slots.refresh();
    }

    void PitchPanel::clear()
    {
        for (int i = 0; i < numNoteSlots; ++i)
        {
            bindings.set (ids::note (i), -1.0f);
            bindings.set (ids::noteWeight (i), 0.0f);
        }
        slots.refresh();
    }

    void PitchPanel::showFillMenu()
    {
        const int root = fillRoot();
        juce::PopupMenu menu, roots;
        menu.addSectionHeader ("Fill from " + Parameters::noteName (root) + ", two octaves");
        for (int s = 0; s < (int) scales.size(); ++s)
            menu.addItem (1 + s, scales[(size_t) s].name, true, s == lastScale);
        const int octaveBase = root - root % 12;
        for (int pc = 0; pc < 12 && octaveBase + pc <= 127; ++pc)
            roots.addItem (100 + pc, Parameters::noteName (octaveBase + pc), true, octaveBase + pc == root);
        menu.addSubMenu ("Root", roots);
        menu.addSeparator();
        menu.addItem (200, "Octave up");
        menu.addItem (201, "Octave down");
        menu.addItem (202, "Clear");
        juce::Component::SafePointer<PitchPanel> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&fillButton),
                            [safe, root, octaveBase] (int result)
                            {
                                if (safe == nullptr || result == 0)
                                    return;
                                if (result >= 1 && result <= (int) scales.size())
                                    safe->fill (root, result - 1);
                                else if (result >= 100 && result < 112)
                                    safe->fill (octaveBase + result - 100, safe->lastScale);
                                else if (result == 200 || result == 201)
                                    safe->shiftOctave (result == 200 ? 1 : -1);
                                else if (result == 202)
                                    safe->clear();
                            });
    }

    //==============================================================================================
    BichordsPanel::BichordsPanel (Bindings& b, const Style& s)
        : Panel (s, "BICHORDS"), chance (b, s, ids::bichordChance, "Chance"),
          intervalA (b, s, ids::intervalA, "Interval A"), intervalB (b, s, ids::intervalB, "Interval B"),
          selection (b, s, ids::bichordSelection, juce::String (juce::CharPointer_UTF8 ("Selection  A \xe2\x86\x94 B")))
    {
        for (auto* c : std::initializer_list<juce::Component*> { &chance, &intervalA, &intervalB, &selection })
            addAndMakeVisible (c);
    }

    void BichordsPanel::resized()
    {
        auto r = body();
        const int spare = juce::jmax (0, (r.getHeight() - 3 * cell) / 3);
        chance.setBounds (r.removeFromTop (cell));
        r.removeFromTop (spare);
        auto steppers = columns (r.removeFromTop (cell), 2, gap);
        intervalA.setBounds (steppers[0]);
        intervalB.setBounds (steppers[1]);
        r.removeFromTop (spare);
        selection.setBounds (r.removeFromTop (cell));
    }

    //==============================================================================================
    ProcessPanel::ProcessPanel (Bindings& b, const Style& s)
        : Panel (s, "PROCESS"),
          velocity (b, s, ids::velocity, "Velocity"), varAmount (b, s, ids::varAmount, "Variation"),
          varMode (b, s, ids::varMode, "Mode"), less (b, s, ids::less, "Less"), delay (b, s, ids::delay, "Delay"),
          delayRandom (b, s, ids::delayRandom, "Random"), delayDry (b, s, ids::delayDry, "Dry"),
          length (b, s, ids::length, "Length"), lengthRandom (b, s, ids::lengthRandom, "Random")
    {
        for (auto* c : std::initializer_list<juce::Component*> { &velocity, &varAmount, &varMode, &less, &delay,
                                                                 &delayRandom, &delayDry, &length, &lengthRandom })
            addAndMakeVisible (c);
    }

    void ProcessPanel::resized()
    {
        // Four columns, as the four processes; each one's settings under it.
        auto cols = columns (body(), 4, gap + 2);
        const int spare = juce::jmax (0, (body().getHeight() - 3 * cell) / 3);
        const auto stack = [spare] (juce::Rectangle<int> r, std::initializer_list<juce::Component*> parts)
        {
            for (auto* c : parts)
            {
                c->setBounds (r.removeFromTop (cell));
                r.removeFromTop (spare);
            }
        };
        stack (cols[0], { &velocity, &varAmount, &varMode });
        stack (cols[1], { &less });
        stack (cols[2], { &delay, &delayRandom, &delayDry });
        stack (cols[3], { &length, &lengthRandom });
    }

    //==============================================================================================
    LoopView::LoopView (const Style& s) : style (s)
    {
        setComponentID ("display.loop");
    }

    void LoopView::setState (double beat, double loopBeats, double barBeats, bool rec, bool isPlaying)
    {
        if (beat == now && loopBeats == loop && barBeats == bar && rec == recording && isPlaying == playing)
            return;
        now = beat;
        loop = loopBeats;
        bar = barBeats > 0.0 ? barBeats : 4.0;
        recording = rec;
        playing = isPlaying;
        repaint();
    }

    void LoopView::setMemory (const MemoryBuffer& m)
    {
        ticks.clear();
        if (m.empty() || ! (m.length() > 0.0))
        {
            repaint();
            return;
        }
        int lo = 127, hi = 0;
        for (int i = 0; i < m.size(); ++i)
        {
            lo = juce::jmin (lo, (int) m[i].note);
            hi = juce::jmax (hi, (int) m[i].note);
        }
        const float span = (float) juce::jmax (12, hi - lo);
        const float mid = (float) (lo + hi) * 0.5f;
        for (int i = 0; i < m.size(); ++i)
            ticks.push_back ({ (float) (m[i].position / m.length()), juce::jlimit (0.0f, 1.0f, 0.5f + ((float) m[i].note - mid) / span) });
        repaint();
    }

    void LoopView::paint (juce::Graphics& g)
    {
        const auto& k = style();
        auto r = getLocalBounds().toFloat();
        g.setColour (k.raised);
        g.fillRoundedRectangle (r, 4.0f);

        // The dot: red while recording, hollow while frozen.
        auto dotArea = r.removeFromLeft (18.0f);
        const auto dot = dotArea.withSizeKeepingCentre (8.0f, 8.0f);
        g.setColour (recording ? k.record.withAlpha (playing ? 1.0f : 0.45f) : k.buffer);
        if (recording)
            g.fillEllipse (dot);
        else
            g.drawEllipse (dot, 1.5f);
        r = r.reduced (2.0f, 3.0f);

        if (! (loop > 0.0))
        {
            g.setColour (k.faint);
            g.setFont (font (11.0f));
            g.drawText ("empty", r, juce::Justification::centredLeft);
            return;
        }
        // Bar lines.
        g.setColour (k.outline);
        for (double b = bar; b < loop - 1.0e-6; b += bar)
            g.fillRect (juce::Rectangle<float> (r.getX() + r.getWidth() * (float) (b / loop), r.getY(), 1.0f, r.getHeight()));
        // The notes: frozen in the buffer's colour; while recording, the live stream's.
        g.setColour ((recording ? k.live : k.buffer).withAlpha (0.8f));
        for (const auto& t : ticks)
            g.fillRect (juce::Rectangle<float> (r.getX() + r.getWidth() * t.position, r.getBottom() - 2.0f - (r.getHeight() - 4.0f) * t.pitch, 2.0f, 2.0f));
        // The playhead.
        const double phase = now - std::floor (now / loop) * loop;
        g.setColour (k.text.withAlpha (playing ? 0.9f : 0.35f));
        g.fillRect (juce::Rectangle<float> (r.getX() + r.getWidth() * (float) (phase / loop) - 0.5f, r.getY() - 2.0f, 1.5f, r.getHeight() + 4.0f));
    }

    //==============================================================================================
    MemoryPanel::MemoryPanel (Bindings& b, const Style& s)
        : Panel (s, "MEMORY"), bufferLength (b, s, ids::bufferLength, "Buffer"), play (b, s, ids::play, "Play", false),
          thru (b, s, ids::thru, "Thru", false), livMem (b, s, ids::livMem, "Liv-Mem", true, ParamControl::Look::large), loop (s)
    {
        if (auto* slider = dynamic_cast<juce::Slider*> (livMem.getControl()))
            slider->getProperties().set ("colour", "buffer");
        for (auto* c : std::initializer_list<juce::Component*> { &bufferLength, &play, &thru, &livMem, &loop })
            addAndMakeVisible (c);
    }

    void MemoryPanel::resized()
    {
        auto r = body();
        auto top = r.removeFromTop (cell);
        auto cols = columns (top, 3, gap);
        bufferLength.setBounds (cols[0]);
        play.setBounds (cols[1]);
        thru.setBounds (cols[2]);
        r.removeFromTop (gap);
        // Liv-Mem: a caption over a bar 24-40 px high; the loop under it.
        const int loopHeight = juce::jlimit (20, 40, r.getHeight() / 3);
        loop.setBounds (r.removeFromBottom (loopHeight));
        r.removeFromBottom (gap);
        livMem.setBounds (r.withHeight (juce::jmin (r.getHeight(), ParamControl::captionHeight + 40)));
    }

    //==============================================================================================
    TraceView::TraceView (const Style& s) : style (s)
    {
        setComponentID ("display.trace");
    }

    void TraceView::add (double beat, int note, int velocity, int source)
    {
        if (velocity > 0)
        {
            shown.push_back ({ beat, -1.0, note, velocity, source });
            return;
        }
        for (auto it = shown.rbegin(); it != shown.rend(); ++it)
            if (it->note == note && it->end < it->start)
            {
                it->end = juce::jmax (beat, it->start);
                return;
            }
    }

    void TraceView::setNow (double beat, double barBeats, bool isPlaying)
    {
        const double newBar = barBeats > 0.0 ? barBeats : 4.0;
        if (isPlaying && beat < now - 1.0e-3)
            shown.clear();   // the transport went back
        if (beat == now && newBar == bar && isPlaying == playing)
            return;
        if (isPlaying)
            now = beat;
        bar = newBar;
        playing = isPlaying;
        forgetOld();
        repaint();
    }

    void TraceView::forgetOld()
    {
        const double from = now - bar * bars;
        shown.erase (std::remove_if (shown.begin(), shown.end(),
                                     [from] (const Note& n) { return n.end >= n.start && n.end < from; }),
                     shown.end());
        if (shown.size() > 4096)
            shown.erase (shown.begin(), shown.begin() + (long) (shown.size() - 4096));
    }

    void TraceView::paint (juce::Graphics& g)
    {
        const auto& k = style();
        auto r = getLocalBounds().toFloat();
        g.setColour (k.panel);
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (k.outline.withAlpha (0.6f));
        g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);

        auto head = r.removeFromTop (18.0f).reduced (8.0f, 0.0f);
        g.setColour (k.dim);
        g.setFont (font (11.5f, true));
        g.drawText ("OUTPUT", head, juce::Justification::centredLeft);
        // The legend.
        g.setFont (font (11.0f));
        const auto legend = [&] (const juce::String& text, juce::Colour c)
        {
            auto area = head.removeFromRight (58.0f);
            g.setColour (c);
            g.fillRoundedRectangle (area.removeFromLeft (12.0f).withSizeKeepingCentre (10.0f, 4.0f), 1.5f);
            g.setColour (k.dim);
            g.drawText (text, area.withTrimmedLeft (4.0f), juce::Justification::centredLeft);
        };
        legend ("memory", k.buffer);
        legend ("live", k.live);

        r = r.reduced (8.0f, 0.0f).withTrimmedBottom (6.0f);
        const double window = bar * bars, from = now - window;
        const auto xOf = [&] (double beat) { return r.getX() + r.getWidth() * (float) ((beat - from) / window); };

        // Bar lines (bars counted from beat 0).
        for (double b = std::ceil (from / bar) * bar; b <= now; b += bar)
        {
            g.setColour (k.outline);
            g.fillRect (juce::Rectangle<float> (xOf (b), r.getY(), 1.0f, r.getHeight()));
        }
        if (shown.empty())
        {
            g.setColour (k.faint);
            g.setFont (font (11.5f));
            g.drawText (playing ? "" : "Notes appear here while the transport plays.", r, juce::Justification::centred);
            return;
        }

        int lo = 127, hi = 0;
        for (const auto& n : shown)
        {
            lo = juce::jmin (lo, n.note);
            hi = juce::jmax (hi, n.note);
        }
        if (hi - lo < 12)
        {
            const int pad = (12 - (hi - lo)) / 2;
            lo -= pad;
            hi = lo + 12;
        }
        const float rowH = r.getHeight() / (float) (hi - lo + 1);
        g.saveState();
        g.reduceClipRegion (r.toNearestInt());
        for (const auto& n : shown)
        {
            const double end = n.end >= n.start ? n.end : now;
            if (end < from)
                continue;
            const float x0 = xOf (n.start), x1 = juce::jmax (x0 + 2.0f, xOf (end));
            const float y = r.getBottom() - rowH * (float) (n.note - lo + 1);
            const auto c = n.source == 1 ? k.buffer : k.live;
            g.setColour (c.withAlpha (0.45f + 0.55f * (float) n.velocity / 127.0f));
            g.fillRoundedRectangle (juce::Rectangle<float> (x0, y + 0.5f, x1 - x0, juce::jmax (1.5f, rowH - 1.0f)), 1.0f);
        }
        g.restoreState();
    }
}
