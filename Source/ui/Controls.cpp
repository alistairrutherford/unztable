#include "Controls.h"
#include "../plugin/Parameters.h"

namespace unztable::ui
{
    float Bindings::value (const juce::String& id) const
    {
        auto* p = state.getRawParameterValue (id);
        return p != nullptr ? p->load() : 0.0f;
    }

    juce::String Bindings::text (const juce::String& id) const
    {
        auto* p = param (id);
        return p != nullptr ? p->getCurrentValueAsText() : juce::String();
    }

    void Bindings::set (const juce::String& id, float plainValue) const
    {
        begin (id);
        setInGesture (id, plainValue);
        end (id);
    }

    void Bindings::begin (const juce::String& id) const
    {
        if (auto* p = param (id))
            p->beginChangeGesture();
    }

    void Bindings::setInGesture (const juce::String& id, float plainValue) const
    {
        if (auto* p = param (id))
            p->setValueNotifyingHost (p->convertTo0to1 (plainValue));
    }

    void Bindings::end (const juce::String& id) const
    {
        if (auto* p = param (id))
            p->endChangeGesture();
    }

    //==============================================================================================
    ParamControl::ParamControl (Bindings& b, const Style& s, const juce::String& id, const juce::String& label, bool show, Look l)
        : bindings (b), style (s), paramId (id), showLabel (show), look (l)
    {
        caption.setJustificationType (juce::Justification::centredLeft);
        caption.setInterceptsMouseClicks (false, false);
        caption.setFont (font (11.0f));
        caption.setBorderSize ({ 0, 1, 0, 0 });   // in line with the control's left edge
        addAndMakeVisible (caption);

        auto* p = bindings.param (id);
        jassert (p != nullptr);
        if (p == nullptr)
            return;
        bindings.bound (id);
        const juce::String text = label.isNotEmpty() ? label : p->getName (64);
        caption.setText (text, juce::dontSendNotification);

        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (p))
        {
            auto box = std::make_unique<juce::ComboBox>();
            box->addItemList (choice->choices, 1);
            comboAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (bindings.state, id, *box);
            control = std::move (box);
        }
        else if (dynamic_cast<juce::AudioParameterBool*> (p) != nullptr)
        {
            auto button = std::make_unique<juce::TextButton> (text);
            button->setClickingTogglesState (true);
            buttonAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (bindings.state, id, *button);
            control = std::move (button);
            showLabel = false;
        }
        else
        {
            const auto sliderStyle = look == Look::knob ? juce::Slider::RotaryHorizontalVerticalDrag : juce::Slider::LinearBar;
            auto slider = std::make_unique<juce::Slider> (sliderStyle, look == Look::knob ? juce::Slider::TextBoxBelow : juce::Slider::TextBoxAbove);
            slider->setVelocityBasedMode (false);
            if (look == Look::knob)
            {
                slider->setRotaryParameters (juce::degreesToRadians (225.0f), juce::degreesToRadians (495.0f), true);
                slider->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 16);
            }
            sliderAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (bindings.state, id, *slider);
            // Double-click: the default.
            slider->setDoubleClickReturnValue (true, (double) p->convertFrom0to1 (p->getDefaultValue()));
            control = std::move (slider);
        }
        caption.setVisible (showLabel);
        addAndMakeVisible (*control);
    }

    ParamControl::~ParamControl()
    {
        comboAttachment.reset();
        buttonAttachment.reset();
        sliderAttachment.reset();
    }

    void ParamControl::resized()
    {
        auto r = getLocalBounds();
        if (caption.isVisible() && captionLeft > 0)
            caption.setBounds (r.removeFromLeft (captionLeft));
        else if (caption.isVisible())
            caption.setBounds (r.removeFromTop (juce::jmin (captionHeight, r.getHeight() / 2)));
        if (control == nullptr)
            return;
        if (look != Look::automatic)
            control->setBounds (r);
        else if (caption.isVisible())
            control->setBounds (r.withSizeKeepingCentre (r.getWidth(), juce::jmin (r.getHeight(), controlHeight)));
        else
            control->setBounds (r.removeFromBottom (juce::jmin (r.getHeight(), controlHeight)));   // in line with captioned bars
    }

    juce::Rectangle<int> ParamControl::areaFor (const juce::String& id)
    {
        return id == paramId && control != nullptr ? control->getBounds() : juce::Rectangle<int>();
    }

    //==============================================================================================
    SlotRow::SlotRow (Bindings& b, const Style& s, Kind k, int firstSlot, int n)
        : bindings (b), style (s), kind (k), first (firstSlot), count (n)
    {
        for (int i = 0; i < count; ++i)
        {
            bindings.bound (weightId (i));
            if (kind == Kind::time)
            {
                bindings.bound (numId (i));
                bindings.bound (denId (i));
            }
            else
            {
                bindings.bound (noteId (i));
            }
        }
        setRepaintsOnMouseActivity (false);
    }

    juce::String SlotRow::weightId (int i) const { return kind == Kind::time ? ids::timeWeight (first + i) : ids::noteWeight (first + i); }
    juce::String SlotRow::numId (int i) const { return ids::timeNum (first + i); }
    juce::String SlotRow::denId (int i) const { return ids::timeDen (first + i); }
    juce::String SlotRow::noteId (int i) const { return ids::note (first + i); }

    juce::Rectangle<int> SlotRow::barBounds (int i) const
    {
        const float w = (float) getWidth() / (float) count;
        const int x0 = juce::roundToInt (w * (float) i), x1 = juce::roundToInt (w * (float) (i + 1));
        return { x0 + 1, 0, juce::jmax (1, x1 - x0 - 2), juce::jmax (1, getHeight() - labelHeight() - 2) };
    }

    juce::Rectangle<int> SlotRow::labelBounds (int i) const
    {
        const auto bar = barBounds (i);
        return { bar.getX(), getHeight() - labelHeight(), bar.getWidth(), labelHeight() };
    }

    int SlotRow::slotAt (int x) const
    {
        return juce::jlimit (0, count - 1, (int) std::floor ((float) x * (float) count / (float) juce::jmax (1, getWidth())));
    }

    void SlotRow::setKeys (bool on, const std::array<int, 4>& pool)
    {
        if (on == keysOn && pool == keys)
            return;
        keysOn = on;
        keys = pool;
        repaint();
    }

    void SlotRow::refresh()
    {
        juce::Array<float> now;
        for (int i = 0; i < count; ++i)
        {
            now.add (bindings.value (weightId (i)));
            if (kind == Kind::time)
            {
                now.add (bindings.value (numId (i)));
                now.add (bindings.value (denId (i)));
            }
            else
            {
                now.add (bindings.value (noteId (i)));
            }
        }
        if (now != shown)
        {
            shown = now;
            repaint();
        }
    }

    void SlotRow::paint (juce::Graphics& g)
    {
        const auto& k = style();
        const auto accent = k.live;
        for (int i = 0; i < count; ++i)
        {
            const int slot = first + i;
            const bool dim = kind == Kind::pitch && (keysOn ? slot >= 4 : bindings.value (noteId (i)) < 0.0f);
            const auto bar = barBounds (i).toFloat();
            g.setColour (k.raised);
            g.fillRoundedRectangle (bar, 3.0f);
            const float w = bindings.value (weightId (i)) / 100.0f;
            if (w > 0.0f)
            {
                g.setColour (accent.withAlpha (dim ? 0.25f : 0.75f));
                g.fillRoundedRectangle (bar.withTop (bar.getBottom() - bar.getHeight() * w), 3.0f);
            }

            const auto label = labelBounds (i).toFloat();
            if (kind == Kind::time)
            {
                const auto num = juce::String (juce::roundToInt (bindings.value (numId (i))));
                const auto den = bindings.text (denId (i)).fromFirstOccurrenceOf ("/", false, false);
                g.setColour (w > 0.0f ? k.text : k.faint);
                g.setFont (font (11.0f, true));
                auto top = label.withHeight (label.getHeight() * 0.5f), bottom = label.withTrimmedTop (label.getHeight() * 0.5f);
                g.drawText (num, top, juce::Justification::centredBottom);
                g.drawText (den, bottom, juce::Justification::centredTop);
                g.setColour (k.faint);
                g.fillRect (juce::Rectangle<float> (label.getCentreX() - 5.0f, label.getCentreY() - 0.5f, 10.0f, 1.0f));
            }
            else
            {
                juce::String name;
                juce::Colour colour = dim ? k.faint : k.text;
                if (keysOn && slot < 4)
                {
                    name = keys[(size_t) slot] >= 0 ? Parameters::noteName (keys[(size_t) slot]) : juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x94"));
                    colour = k.live;
                }
                else
                {
                    name = Parameters::noteName (juce::roundToInt (bindings.value (noteId (i))));
                    if (name == "Off")
                        name = juce::String (juce::CharPointer_UTF8 ("\xc2\xb7"));
                }
                g.setColour (colour);
                g.setFont (font (10.5f, true));
                g.drawFittedText (name, label.toNearestInt(), juce::Justification::centred, 1, 0.7f);
            }
        }
    }

    void SlotRow::setWeight (int i, float weight)
    {
        const auto id = weightId (i);
        if (touched.insert (i).second)
            bindings.begin (id);
        bindings.setInGesture (id, juce::jlimit (0.0f, 100.0f, weight));
    }

    void SlotRow::setWeightAt (juce::Point<int> p)
    {
        const int i = slotAt (p.x);
        const auto bar = barBounds (i);
        const float w = 100.0f * (float) (bar.getBottom() - p.y) / (float) juce::jmax (1, bar.getHeight());
        setWeight (i, (float) juce::roundToInt (juce::jlimit (0.0f, 100.0f, w)));
    }

    void SlotRow::mouseDown (const juce::MouseEvent& e)
    {
        const auto p = e.getPosition();
        const int i = slotAt (p.x);
        if (p.y >= getHeight() - labelHeight())
        {
            showLabelMenu (i, p.y < getHeight() - labelHeight() / 2);
            return;
        }
        endStroke();
        setWeightAt (p);
        lastDrag = p;
        refresh();
    }

    void SlotRow::mouseDrag (const juce::MouseEvent& e)
    {
        if (e.mouseDownPosition.y >= (float) (getHeight() - labelHeight()))
            return;
        // Every bar between the last point and this one, so a fast stroke leaves no gaps.
        const auto p = e.getPosition();
        const int from = slotAt (lastDrag.x), to = slotAt (p.x);
        if (from == to)
            setWeightAt (p);
        else
            for (int i = from; i != to + (to > from ? 1 : -1); i += (to > from ? 1 : -1))
            {
                const auto bar = barBounds (i);
                const float t = (float) (bar.getCentreX() - lastDrag.x) / (float) juce::jmax (1, p.x - lastDrag.x);
                const int y = juce::roundToInt ((float) lastDrag.y + juce::jlimit (0.0f, 1.0f, t) * (float) (p.y - lastDrag.y));
                setWeightAt ({ bar.getCentreX(), i == to ? p.y : y });
            }
        lastDrag = p;
        refresh();
    }

    void SlotRow::mouseUp (const juce::MouseEvent&) { endStroke(); }

    void SlotRow::endStroke()
    {
        for (int i : touched)
            bindings.end (weightId (i));
        touched.clear();
    }

    void SlotRow::mouseDoubleClick (const juce::MouseEvent& e)
    {
        if (e.getPosition().y >= getHeight() - labelHeight())
            return;
        const auto id = weightId (slotAt (e.getPosition().x));
        if (auto* p = bindings.param (id))
            bindings.set (id, p->convertFrom0to1 (p->getDefaultValue()));
        refresh();
    }

    void SlotRow::showLabelMenu (int i, bool numerator)
    {
        juce::PopupMenu menu;
        juce::String id;
        if (kind == Kind::time)
        {
            if (numerator)
            {
                id = numId (i);
                const int current = juce::roundToInt (bindings.value (id));
                menu.addSectionHeader ("Time " + juce::String (first + i + 1) + " numerator");
                for (int n = minNumerator; n <= maxNumerator; ++n)
                    menu.addItem (n, juce::String (n), true, n == current);
            }
            else
            {
                id = denId (i);
                const int current = juce::roundToInt (bindings.value (id));
                menu.addSectionHeader ("Time " + juce::String (first + i + 1) + " denominator");
                for (size_t d = 0; d < timeDenominators.size(); ++d)
                    menu.addItem ((int) d + 1, "1/" + juce::String (timeDenominators[d]), true, (int) d == current);
            }
        }
        else
        {
            id = noteId (i);
            const int current = juce::roundToInt (bindings.value (id));
            menu.addSectionHeader ("Note " + juce::String (first + i + 1));
            menu.addItem (1000, "Off", true, current < 0);
            for (int octave = -2; octave <= 8; ++octave)
            {
                juce::PopupMenu sub;
                for (int pc = 0; pc < 12; ++pc)
                {
                    const int note = (octave + 2) * 12 + pc;
                    if (note <= 127)
                        sub.addItem (note + 1, Parameters::noteName (note), true, note == current);
                }
                menu.addSubMenu ("Octave " + juce::String (octave), sub, true, nullptr, current >= 0 && current / 12 == octave + 2);
            }
        }
        const bool isNum = kind == Kind::time && numerator, isDen = kind == Kind::time && ! numerator;
        juce::Component::SafePointer<SlotRow> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (labelBounds (i))),
                            [safe, id, isNum, isDen] (int result)
                            {
                                if (safe == nullptr || result == 0)
                                    return;
                                const float v = isNum ? (float) result : isDen ? (float) (result - 1) : result == 1000 ? -1.0f : (float) (result - 1);
                                safe->bindings.set (id, v);
                                safe->refresh();
                            });
    }

    juce::String SlotRow::infoKeyAt (juce::Point<int> p)
    {
        const int i = slotAt (p.x);
        if (p.y < getHeight() - labelHeight())
            return weightId (i);
        if (kind == Kind::pitch)
            return noteId (i);
        return p.y < getHeight() - labelHeight() / 2 ? numId (i) : denId (i);
    }

    juce::Rectangle<int> SlotRow::areaFor (const juce::String& id)
    {
        for (int i = 0; i < count; ++i)
        {
            const auto label = labelBounds (i);
            if (id == weightId (i))
                return barBounds (i);
            if (kind == Kind::pitch && id == noteId (i))
                return label;
            if (kind == Kind::time && id == numId (i))
                return label.withHeight (label.getHeight() / 2);
            if (kind == Kind::time && id == denId (i))
                return label.withTrimmedTop (label.getHeight() / 2);
        }
        return {};
    }

    //==============================================================================================
    Stepper::Stepper (Bindings& b, const Style& s, const juce::String& id, const juce::String& l)
        : bindings (b), style (s), paramId (id), label (l)
    {
        bindings.bound (id);
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    }

    void Stepper::refresh()
    {
        const auto t = bindings.text (paramId);
        if (t != shownText)
        {
            shownText = t;
            repaint();
        }
    }

    void Stepper::step (int delta)
    {
        auto* p = bindings.param (paramId);
        if (p == nullptr)
            return;
        const auto& range = p->getNormalisableRange();
        const float v = juce::jlimit (range.start, range.end, bindings.value (paramId) + (float) delta);
        bindings.set (paramId, v);
        refresh();
    }

    void Stepper::resized()
    {
        auto r = getLocalBounds();
        r.removeFromTop (ParamControl::captionHeight);
        r = r.withSizeKeepingCentre (r.getWidth(), juce::jmin (r.getHeight(), ParamControl::controlHeight));
        const int button = juce::jlimit (14, 22, r.getWidth() / 5);
        minus = r.removeFromLeft (button);
        plus = r.removeFromRight (button);
        valueArea = r;
    }

    void Stepper::paint (juce::Graphics& g)
    {
        const auto& k = style();
        g.setColour (k.dim);
        g.setFont (font (11.0f));
        g.drawText (label, getLocalBounds().removeFromTop (ParamControl::captionHeight), juce::Justification::centredLeft);

        const auto all = minus.getUnion (plus).toFloat().reduced (0.5f);
        g.setColour (k.raised);
        g.fillRoundedRectangle (all, 4.0f);
        g.setColour (k.outline);
        g.drawRoundedRectangle (all, 4.0f, 1.0f);
        g.drawVerticalLine (minus.getRight(), all.getY(), all.getBottom());
        g.drawVerticalLine (plus.getX(), all.getY(), all.getBottom());
        g.setColour (k.dim);
        g.setFont (font (14.0f, true));
        g.drawText (juce::CharPointer_UTF8 ("\xe2\x88\x92"), minus, juce::Justification::centred);
        g.drawText ("+", plus, juce::Justification::centred);
        g.setColour (k.text);
        g.setFont (font (12.0f));
        g.drawFittedText (bindings.text (paramId), valueArea.reduced (2, 0), juce::Justification::centred, 1, 0.8f);
    }

    void Stepper::mouseDown (const juce::MouseEvent& e)
    {
        if (minus.contains (e.getPosition()))
            step (-1);
        else if (plus.contains (e.getPosition()))
            step (1);
        else
        {
            dragging = true;
            dragStartValue = juce::roundToInt (bindings.value (paramId));
            bindings.begin (paramId);
        }
    }

    void Stepper::mouseDrag (const juce::MouseEvent& e)
    {
        if (! dragging)
            return;
        auto* p = bindings.param (paramId);
        const auto& range = p->getNormalisableRange();
        const int v = dragStartValue - e.getDistanceFromDragStartY() / 6;   // 6 px a semitone
        bindings.setInGesture (paramId, juce::jlimit (range.start, range.end, (float) v));
        refresh();
    }

    void Stepper::mouseUp (const juce::MouseEvent&)
    {
        if (dragging)
            bindings.end (paramId);
        dragging = false;
    }
}
