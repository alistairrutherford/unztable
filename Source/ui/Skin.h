// UnzTable's look (PLAN.md §6): dark and light skins, fonts, and a LookAndFeel that follows the
// skin. Every component in Source/ui paints from the editor's Style, so a skin change is one
// call (UnzTableEditor::setSkin).
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace unztable::ui
{
    struct Skin
    {
        juce::String name;
        juce::Colour background, panel, raised, outline, text, dim, faint;
        juce::Colour live;      // the live stream: the accent
        juce::Colour buffer;    // the memory buffer's notes
        juce::Colour record;    // recording
        juce::Colour onText;    // text on an accent fill

        static const Skin& dark();
        static const Skin& light();
        static const Skin& named (const juce::String& name);   // dark for anything unknown
    };

    // What every component paints from.
    struct Style
    {
        const Skin* skin = &Skin::dark();
        const Skin& operator()() const noexcept { return *skin; }
    };

    inline juce::Font font (float height, bool bold = false)
    {
        return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
    }

    class LookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        explicit LookAndFeel (const Style&);
        void applySkin();   // after the style's skin changes

        void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
        void drawButtonText (juce::Graphics&, juce::TextButton&, bool highlighted, bool down) override;
        void drawComboBox (juce::Graphics&, int width, int height, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
        juce::Font getComboBoxFont (juce::ComboBox&) override { return font (12.5f); }
        juce::Font getTextButtonFont (juce::TextButton&, int) override { return font (12.0f, true); }
        juce::Font getLabelFont (juce::Label&) override { return font (11.5f); }
        juce::Font getPopupMenuFont() override { return font (14.0f); }
        void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
        void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                               juce::Slider::SliderStyle, juce::Slider&) override;
        void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
        juce::Label* createSliderTextBox (juce::Slider&) override;

    private:
        const Style& style;
    };
}
