#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

// The light macOS look of Logic Pro's dialogs and settings windows (measured from its own windows): white controls with a hairline border, a blue stepper
// capsule on pop-up buttons, blue check boxes and a blue default button, black text on a pale grey window.
namespace MacUI
{
    inline juce::Colour window() { return juce::Colour (0xff292d30); }
    inline juce::Colour sheet() { return juce::Colour (0xff2c3033); }
    inline juce::Colour well() { return juce::Colour (0xff1f2224); }
    inline juce::Colour border() { return juce::Colour (0xff4a4e51); }
    inline juce::Colour text() { return juce::Colour (0xfff2f2f2); }
    inline juce::Colour dim() { return juce::Colour (0xff8f9396); }
    inline juce::Colour blue() { return juce::Colour (0xff3478f6); }

    /** The little two-chevron stepper capsule at the right end of a pop-up button. */
    inline void drawStepper (juce::Graphics& g, juce::Rectangle<float> r)
    {
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff5b9bff), r.getX(), r.getY(), juce::Colour (0xff2f6fe8), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, 5.0f);
        juce::Path up, dn; const float cx = r.getCentreX(), cy = r.getCentreY();
        up.startNewSubPath (cx - 3.2f, cy - 1.6f); up.lineTo (cx, cy - 4.4f); up.lineTo (cx + 3.2f, cy - 1.6f);
        dn.startNewSubPath (cx - 3.2f, cy + 1.6f); dn.lineTo (cx, cy + 4.4f); dn.lineTo (cx + 3.2f, cy + 1.6f);
        g.setColour (juce::Colours::white);
        g.strokePath (up, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.strokePath (dn, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    inline void drawCheck (juce::Graphics& g, juce::Rectangle<float> r, bool on, bool enabled = true)
    {
        if (on) { g.setGradientFill (juce::ColourGradient (juce::Colour (0xff5b9bff), r.getX(), r.getY(), juce::Colour (0xff2f6fe8), r.getX(), r.getBottom(), false)); g.fillRoundedRectangle (r, 4.0f); }
        else { g.setColour (enabled ? juce::Colour (0xff393d40) : juce::Colour (0xff2c2f31)); g.fillRoundedRectangle (r, 4.0f); g.setColour (border()); g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f); }
        if (on)
        {
            juce::Path p; p.startNewSubPath (r.getX() + r.getWidth() * 0.26f, r.getCentreY()); p.lineTo (r.getX() + r.getWidth() * 0.43f, r.getBottom() - r.getHeight() * 0.28f); p.lineTo (r.getRight() - r.getWidth() * 0.24f, r.getY() + r.getHeight() * 0.26f);
            g.setColour (juce::Colours::white); g.strokePath (p, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }
}

class MacLook : public juce::LookAndFeel_V4
{
public:
    MacLook()
    {
        setColour (juce::TextButton::buttonColourId, juce::Colour (0xff393d40).withAlpha (0.99f));
        setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff55595d).withAlpha (0.99f));
        setColour (juce::AlertWindow::backgroundColourId, MacUI::sheet()); setColour (juce::AlertWindow::textColourId, MacUI::text()); setColour (juce::AlertWindow::outlineColourId, MacUI::border());
        setColour (juce::ComboBox::textColourId, MacUI::text());
        setColour (juce::Label::textColourId, MacUI::text());
        setColour (juce::ToggleButton::textColourId, MacUI::text());
        setColour (juce::TextButton::textColourOffId, MacUI::text());
        setColour (juce::TextButton::textColourOnId, MacUI::text());
        setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff1f2224));
        setColour (juce::TextEditor::textColourId, MacUI::text());
        setColour (juce::TextEditor::outlineColourId, MacUI::border());
        setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (0xff6ea4f7));
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff393d40));
        setColour (juce::PopupMenu::textColourId, MacUI::text());
        setColour (juce::PopupMenu::highlightedBackgroundColourId, MacUI::blue());
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return juce::Font (juce::FontOptions (13.5f)); }
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return juce::Font (juce::FontOptions (13.5f)); }
    juce::Font getLabelFont (juce::Label&) override { return juce::Font (juce::FontOptions (13.5f)); }
    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        auto r = juce::Rectangle<float> (0.5f, 0.5f, (float) w - 1.0f, (float) h - 1.0f);
        const bool en = box.isEnabled();
        
        g.setColour (en ? juce::Colour (0xff393d40) : juce::Colour (0xff2c2f31)); g.fillRoundedRectangle (r, 6.0f);
        g.setColour (MacUI::border()); g.drawRoundedRectangle (r, 6.0f, 1.0f);
        if (en) MacUI::drawStepper (g, juce::Rectangle<float> ((float) w - 20.0f, 3.0f, 16.0f, (float) h - 6.0f));
    }
    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override { label.setBounds (8, 1, box.getWidth() - 32, box.getHeight() - 2); label.setFont (getComboBoxFont (box)); }
    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float mn, float mx, juce::Slider::SliderStyle st, juce::Slider& sl) override
    {
        if (st == juce::Slider::LinearBar)      // a value field: white box with the number
        {
            auto r = juce::Rectangle<float> ((float) x + 0.5f, (float) y + 0.5f, (float) w - 1.0f, (float) h - 1.0f);
            g.setColour (juce::Colour (0xff393d40)); g.fillRoundedRectangle (r, 4.0f); g.setColour (MacUI::border()); g.drawRoundedRectangle (r, 4.0f, 1.0f);
            return;
        }
        if (st == juce::Slider::LinearHorizontal)
        {
            const float cy = (float) y + (float) h * 0.5f;
            g.setColour (juce::Colour (0xff4a4e51)); g.fillRoundedRectangle ((float) x, cy - 2.0f, (float) w, 4.0f, 2.0f);
            g.setColour (MacUI::blue()); g.fillRoundedRectangle ((float) x, cy - 2.0f, pos - (float) x, 4.0f, 2.0f);
            g.setColour (juce::Colours::white); g.fillEllipse (pos - 8.0f, cy - 8.0f, 16.0f, 16.0f); g.setColour (MacUI::border()); g.drawEllipse (pos - 8.0f, cy - 8.0f, 16.0f, 16.0f, 1.0f);
            return;
        }
        LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, mn, mx, st, sl);
    }
    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool, bool) override
    {
        const float s = juce::jmin (16.0f, (float) b.getHeight() - 2.0f);
        MacUI::drawCheck (g, juce::Rectangle<float> (1.0f, ((float) b.getHeight() - s) * 0.5f, s, s), b.getToggleState(), b.isEnabled());
        g.setColour (b.isEnabled() ? MacUI::text() : MacUI::dim()); g.setFont (juce::Font (juce::FontOptions (13.5f)));
        g.drawText (b.getButtonText(), (int) s + 10, 0, b.getWidth() - (int) s - 10, b.getHeight(), juce::Justification::centredLeft, true);
    }
    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& c, bool, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        const bool primary = c.getAlpha() == 255 && c != juce::Colour (0xff000000);
        if (primary)
        {
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff5b9bff), r.getX(), r.getY(), juce::Colour (0xff2f6fe8), r.getX(), r.getBottom(), false)); g.fillRoundedRectangle (r, 6.0f);
            if (down) { g.setColour (juce::Colours::black.withAlpha (0.12f)); g.fillRoundedRectangle (r, 6.0f); }
            return;
        }
        
        g.setColour (down ? juce::Colour (0xff2c2f31) : b.getToggleState() ? juce::Colour (0xff55595d) : juce::Colour (0xff393d40)); g.fillRoundedRectangle (r, 6.0f);
        g.setColour (MacUI::border()); g.drawRoundedRectangle (r, 6.0f, 1.0f);
    }
    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool) override
    {
        const bool primary = b.findColour (juce::TextButton::buttonColourId).getAlpha() == 255 && b.findColour (juce::TextButton::buttonColourId) != juce::Colour (0xff000000);
        g.setColour (primary ? juce::Colours::white : (b.isEnabled() ? MacUI::text() : MacUI::dim())); g.setFont (getTextButtonFont (b, b.getHeight()));
        g.drawText (b.getButtonText(), b.getLocalBounds().reduced (4, 0), juce::Justification::centred, true);
    }
};

/** One shared light look for small windows that are created on the fly. */
inline MacLook& macLook() { static MacLook m; return m; }

/** A page of labelled controls on the pale window, as in Logic's settings panes: labels right-aligned at 240 pt, controls from 252 pt, optional notes in grey. */
class FormPane : public juce::Component
{
public:
    struct Row { juce::String label; juce::Component* ctrl = nullptr; int w = 220, h = 26; juce::String note; };
    std::vector<Row> rows; juce::OwnedArray<juce::Component> owned;
    template <class T> T* add (const juce::String& label, T* c, int w = 220, int h = 26) { owned.add (c); addAndMakeVisible (c); rows.push_back ({ label, c, w, h, {} }); return c; }
    void note (const juce::String& text) { rows.push_back ({ {}, nullptr, 0, 0, text }); }
    void resized() override
    {
        int y = 26;
        for (auto& r : rows)
        {
            if (r.ctrl != nullptr) { r.ctrl->setBounds (252, y, r.w, r.h); y += juce::jmax (r.h, 22) + 14; }
            else y += 40;
        }
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (MacUI::window());
        int y = 26;
        for (auto& r : rows)
        {
            if (r.ctrl != nullptr)
            {
                g.setColour (MacUI::text()); g.setFont (juce::Font (juce::FontOptions (13.5f)));
                if (r.label.isNotEmpty()) g.drawText (r.label, 10, y, 232, r.h, juce::Justification::centredRight);
                y += juce::jmax (r.h, 22) + 14;
            }
            else { g.setColour (MacUI::dim()); g.setFont (juce::Font (juce::FontOptions (13.0f))); g.drawFittedText (r.note, 252, y - 6, getWidth() - 280, 40, juce::Justification::topLeft, 2); y += 40; }
        }
    }
};
