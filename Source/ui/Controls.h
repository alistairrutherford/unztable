// Controls bound to host parameters (PLAN.md §6).
//
//   InfoSource    what anything on screen says to the Info View (the key at a point) and the
//                 editor's tests (where a parameter's control is)
//   Bindings      the parameters, set from the UI as host gestures; records every parameter a
//                 control is bound to, so a test can check that every one is reachable
//   ParamControl  builds itself from the parameter's type: a choice is a menu, a bool a toggle,
//                 a number a bar slider (or a knob) showing the parameter's own text
//   SlotRow       a pool's slots: a weight bar each (drag, or draw across; double-click resets)
//                 over a label (Time: the value as a stacked fraction, click its numerator or
//                 denominator for a menu; Pitch: the note's name, click for a menu)
//   Stepper       − value +, also dragged up and down: Bichords' intervals
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Skin.h"
#include <array>
#include <set>

namespace unztable::ui
{
    class InfoSource
    {
    public:
        virtual ~InfoSource() = default;
        // The Info View key at a point (this component's coordinates), or empty.
        virtual juce::String infoKeyAt (juce::Point<int> p) = 0;
        // Where the control for a parameter is (this component's coordinates), or empty.
        virtual juce::Rectangle<int> areaFor (const juce::String& paramId) = 0;
    };

    class Bindings
    {
    public:
        explicit Bindings (juce::AudioProcessorValueTreeState& s) : state (s) {}

        juce::AudioProcessorValueTreeState& state;

        void bound (const juce::String& paramId) { ids.insert (paramId); }
        const std::set<juce::String>& boundIds() const noexcept { return ids; }

        juce::RangedAudioParameter* param (const juce::String& id) const { return state.getParameter (id); }
        float value (const juce::String& id) const;          // the plain value
        juce::String text (const juce::String& id) const;     // as the host shows it
        void set (const juce::String& id, float plainValue) const;   // one gesture
        void begin (const juce::String& id) const;
        void setInGesture (const juce::String& id, float plainValue) const;
        void end (const juce::String& id) const;

    private:
        std::set<juce::String> ids;
    };

    //==============================================================================================
    class ParamControl : public juce::Component, public InfoSource
    {
    public:
        // automatic: a menu, toggle or bar 22 px high; knob: a rotary with its value below; large: a
        // bar filling the bounds. A bar with the property "colour" = "buffer" fills in the buffer's
        // colour.
        enum class Look { automatic, knob, large };

        // `label` replaces the parameter's name as the caption; empty `showLabel` hides it.
        ParamControl (Bindings&, const Style&, const juce::String& paramId, const juce::String& label = {},
                      bool showLabel = true, Look look = Look::automatic);
        ~ParamControl() override;

        const juce::String& getParamId() const noexcept { return paramId; }
        juce::Component* getControl() const noexcept { return control.get(); }
        void setCaptionLeft (int width) { captionLeft = width; resized(); }
        void resized() override;

        juce::String infoKeyAt (juce::Point<int>) override { return paramId; }
        juce::Rectangle<int> areaFor (const juce::String& id) override;

        static constexpr int captionHeight = 14, controlHeight = 22;

    private:
        Bindings& bindings;
        const Style& style;
        juce::String paramId;
        bool showLabel = true;
        Look look;
        int captionLeft = 0;
        juce::Label caption;
        std::unique_ptr<juce::Component> control;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> comboAttachment;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> buttonAttachment;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> sliderAttachment;
    };

    //==============================================================================================
    class SlotRow : public juce::Component, public InfoSource
    {
    public:
        enum class Kind { time, pitch };

        SlotRow (Bindings&, const Style&, Kind, int firstSlot, int count);

        int labelHeight() const noexcept { return kind == Kind::time ? 28 : 16; }
        void refresh();   // repaints if a value changed

        // Keys Input (Pitch): slots 1-4 show the held notes, the others are dimmed.
        void setKeys (bool on, const std::array<int, 4>& pool);

        // Sets the weight of the bar under `p` from its height there, as the mouse does (one
        // host gesture a bar until endStroke, which the mouse's release calls).
        void setWeightAt (juce::Point<int> p);
        void endStroke();

        juce::String weightId (int i) const;
        juce::Rectangle<int> barBounds (int i) const;
        juce::Rectangle<int> labelBounds (int i) const;

        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;

        juce::String infoKeyAt (juce::Point<int> p) override;
        juce::Rectangle<int> areaFor (const juce::String& id) override;

    private:
        int slotAt (int x) const;
        void setWeight (int i, float weight);
        void showLabelMenu (int i, bool numerator);
        juce::String numId (int i) const;
        juce::String denId (int i) const;
        juce::String noteId (int i) const;

        Bindings& bindings;
        const Style& style;
        Kind kind;
        int first, count;
        bool keysOn = false;
        std::array<int, 4> keys { -1, -1, -1, -1 };
        std::set<int> touched;               // the slots this drag has changed (one gesture each)
        juce::Point<int> lastDrag;
        juce::Array<float> shown;            // the values painted, to repaint only on a change
    };

    //==============================================================================================
    class Stepper : public juce::Component, public InfoSource
    {
    public:
        Stepper (Bindings&, const Style&, const juce::String& paramId, const juce::String& label);

        void refresh();
        void step (int delta);   // one gesture
        void resized() override;
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;

        juce::String infoKeyAt (juce::Point<int>) override { return paramId; }
        juce::Rectangle<int> areaFor (const juce::String& id) override { return id == paramId ? valueArea.getUnion (minus).getUnion (plus) : juce::Rectangle<int>(); }

    private:
        Bindings& bindings;
        const Style& style;
        juce::String paramId, label, shownText;
        juce::Rectangle<int> minus, plus, valueArea;
        int dragStartValue = 0;
        bool dragging = false;
    };
}
