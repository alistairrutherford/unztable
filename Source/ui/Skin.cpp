#include "Skin.h"

namespace unztable::ui
{
    const Skin& Skin::dark()
    {
        static const Skin s { "dark",
                              juce::Colour (0xff121417), juce::Colour (0xff1b1e23), juce::Colour (0xff272b32), juce::Colour (0xff343a44),
                              juce::Colour (0xffe8e9ec), juce::Colour (0xff99a0ab), juce::Colour (0xff5d6472),
                              juce::Colour (0xff4fd1b5), juce::Colour (0xffa58bf2), juce::Colour (0xfff2555a),
                              juce::Colour (0xff10261f) };
        return s;
    }

    const Skin& Skin::light()
    {
        static const Skin s { "light",
                              juce::Colour (0xffe9ebef), juce::Colour (0xfff7f8fa), juce::Colour (0xffe1e4e9), juce::Colour (0xffc5cad3),
                              juce::Colour (0xff1c1f24), juce::Colour (0xff59606c), juce::Colour (0xff9aa1ad),
                              juce::Colour (0xff119a80), juce::Colour (0xff7552d1), juce::Colour (0xffdf3b41),
                              juce::Colour (0xffffffff) };
        return s;
    }

    const Skin& Skin::named (const juce::String& name) { return name == "light" ? light() : dark(); }

    //==============================================================================================
    LookAndFeel::LookAndFeel (const Style& s) : style (s) { applySkin(); }

    void LookAndFeel::applySkin()
    {
        const auto& k = style();
        setColourScheme ({ k.background, k.panel, k.raised, k.outline, k.text, k.live, k.background, k.raised, k.text });
        setColour (juce::ComboBox::backgroundColourId, k.raised);
        setColour (juce::ComboBox::outlineColourId, k.outline);
        setColour (juce::ComboBox::textColourId, k.text);
        setColour (juce::ComboBox::arrowColourId, k.dim);
        setColour (juce::PopupMenu::backgroundColourId, k.panel);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, k.raised);
        setColour (juce::PopupMenu::textColourId, k.text);
        setColour (juce::PopupMenu::highlightedTextColourId, k.text);
        setColour (juce::PopupMenu::headerTextColourId, k.dim);
        setColour (juce::TextButton::buttonColourId, k.raised);
        setColour (juce::TextButton::buttonOnColourId, k.live);
        setColour (juce::TextButton::textColourOffId, k.dim);
        setColour (juce::TextButton::textColourOnId, k.onText);
        setColour (juce::Label::textColourId, k.dim);
        setColour (juce::Slider::backgroundColourId, k.raised);
        setColour (juce::Slider::trackColourId, k.live.withAlpha (0.6f));
        setColour (juce::Slider::thumbColourId, k.live);
        setColour (juce::Slider::rotarySliderFillColourId, k.live);
        setColour (juce::Slider::rotarySliderOutlineColourId, k.raised);
        setColour (juce::Slider::textBoxTextColourId, k.text);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        setColour (juce::TooltipWindow::backgroundColourId, k.raised);
        setColour (juce::TooltipWindow::textColourId, k.text);
    }

    void LookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& base, bool highlighted, bool down)
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        auto c = b.getToggleState() ? b.findColour (juce::TextButton::buttonOnColourId) : base;
        if (! b.isEnabled())
            c = c.withAlpha (0.4f);
        else if (down)
            c = c.brighter (0.12f);
        else if (highlighted)
            c = c.brighter (0.06f);
        g.setColour (c);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (style().outline.withAlpha (b.getToggleState() ? 0.0f : 1.0f));
        g.drawRoundedRectangle (r, 4.0f, 1.0f);
    }

    void LookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
    {
        g.setFont (getTextButtonFont (b, b.getHeight()));
        g.setColour (b.findColour (b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId)
                         .withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.5f));
        g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (3, 2), juce::Justification::centred, 1, 0.9f);
    }

    void LookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
    {
        const auto r = juce::Rectangle<int> (width, height).toFloat().reduced (0.5f);
        g.setColour (box.findColour (juce::ComboBox::backgroundColourId));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (box.findColour (juce::ComboBox::outlineColourId));
        g.drawRoundedRectangle (r, 4.0f, 1.0f);
        juce::Path arrow;
        const float ax = (float) width - 9.0f, ay = (float) height * 0.5f;
        arrow.addTriangle (ax - 3.5f, ay - 2.0f, ax + 3.5f, ay - 2.0f, ax, ay + 2.5f);
        g.setColour (box.findColour (juce::ComboBox::arrowColourId).withAlpha (box.isEnabled() ? 1.0f : 0.4f));
        g.fillPath (arrow);
    }

    void LookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
    {
        label.setBounds (2, 1, box.getWidth() - 16, box.getHeight() - 2);
        label.setBorderSize ({ 1, 4, 1, 2 });
        label.setFont (getComboBoxFont (box));
    }

    void LookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                                        juce::Slider::SliderStyle sliderStyle, juce::Slider& s)
    {
        const auto r = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (0.5f);
        if (sliderStyle == juce::Slider::LinearBar || sliderStyle == juce::Slider::LinearBarVertical)
        {
            g.setColour (s.findColour (juce::Slider::backgroundColourId));
            g.fillRoundedRectangle (r, 4.0f);
            const auto fill = sliderStyle == juce::Slider::LinearBar ? r.withRight (juce::jmax (r.getX(), pos))
                                                                     : r.withTop (juce::jmin (r.getBottom(), pos));
            g.setColour (s.getProperties()["colour"] == juce::var ("buffer") ? style().buffer.withAlpha (0.7f)
                                                                              : s.findColour (juce::Slider::trackColourId));
            g.fillRoundedRectangle (fill, 4.0f);
            g.setColour (style().outline);
            g.drawRoundedRectangle (r, 4.0f, 1.0f);
            return;
        }
        LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, 0.0f, 0.0f, sliderStyle, s);
    }

    void LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s)
    {
        const auto r = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (3.0f);
        const float radius = juce::jmin (r.getWidth(), r.getHeight()) * 0.5f;
        const auto c = r.getCentre();
        const float angle = start + pos * (end - start);
        const float thickness = juce::jmax (3.0f, radius * 0.18f);

        juce::Path track, value;
        track.addCentredArc (c.x, c.y, radius - thickness, radius - thickness, 0.0f, start, end, true);
        g.setColour (s.findColour (juce::Slider::rotarySliderOutlineColourId));
        g.strokePath (track, juce::PathStrokeType (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        // From the middle (1x), so slower and faster read as two directions.
        const float mid = (start + end) * 0.5f;
        value.addCentredArc (c.x, c.y, radius - thickness, radius - thickness, 0.0f, juce::jmin (mid, angle), juce::jmax (mid, angle), true);
        g.setColour (s.findColour (juce::Slider::rotarySliderFillColourId));
        g.strokePath (value, juce::PathStrokeType (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const auto tip = c.getPointOnCircumference (radius - thickness * 2.2f, angle);
        g.setColour (style().text);
        g.drawLine ({ c.getPointOnCircumference (radius * 0.15f, angle), tip }, 2.0f);
    }

    juce::Label* LookAndFeel::createSliderTextBox (juce::Slider& s)
    {
        auto* l = LookAndFeel_V4::createSliderTextBox (s);
        l->setFont (font (12.0f));
        l->setColour (juce::Label::textColourId, style().text);
        l->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
        l->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
        return l;
    }
}
