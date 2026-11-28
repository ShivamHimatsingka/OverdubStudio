#pragma once
#include <juce_gui_extra/juce_gui_extra.h>

namespace Layout { inline int headerW = 262, trackH = 66; constexpr int rulerH = 30, chordH = 22, markerH = 18, tempoH = 34, sigH = 18; }

namespace Theme
{
    inline juce::Colour bg { 0xff131417 }, panel { 0xff1e1f24 }, panel2 { 0xff26282e }, raised { 0xff30323a },
                              line { 0xff0b0c0e }, grid { 0xff2c2e35 }, gridSoft { 0xff1f2126 },
                              text { 0xffdcdee4 }, dim { 0xff8d919c }, faint { 0xff5d616b },
                              accent { 0xff4f9dff }, rec { 0xffff4f4f }, cycle { 0xffe6c14b }, solo { 0xffe8c547 },
                              lcd { 0xff0c1015 }, lcdText { 0xffbfe0ff }, lcdDim { 0xff4f6a85 }, play { 0xff2f9e55 };

    inline const char* const accentNames[] = { "Blue", "Green", "Orange", "Violet", "Pink" };
    inline const juce::uint32 accentValues[] = { 0xff4f9dff, 0xff4cc38a, 0xffee9b3d, 0xff9b7bea, 0xffe27dbd };
    /** Chosen in Settings; takes effect the next time the app starts (colours are read when the windows are built). */
    inline void setAccent (int i) { accent = juce::Colour (accentValues[juce::jlimit (0, 4, i)]); }

    inline juce::Colour track (int i)
    {
        static const juce::uint32 c[8] = { 0xff3fb6a8, 0xff7b6cf6, 0xffe59a3a, 0xffe2557a, 0xff5fb85a, 0xff3e8fe0, 0xffc879d8, 0xffd8c24a };
        return juce::Colour (c[((i % 8) + 8) % 8]);
    }

    inline juce::Font font (float h, bool bold = false)
    {
        return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain));
    }

    inline juce::Font mono (float h, bool bold = false)
    {
        return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), h, bold ? juce::Font::bold : juce::Font::plain));
    }

    inline float gainToPos (float g) { return std::cbrt (juce::jlimit (0.0f, 1.4f, g) / 1.4f); }
    inline float posToGain (float p) { return 1.4f * p * p * p; }
    inline juce::String dbText (float g)
    {
        if (g <= 0.001f) return "-inf";
        const float d = 20.0f * std::log10 (g);
        return (d > 0.05f ? "+" : "") + juce::String (d, 1);
    }

    inline float meterPos (float peak)
    {
        const float db = peak > 0.00001f ? 20.0f * std::log10 (peak) : -90.0f;
        return juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 66.0f);       // -60 dB at the bottom, +6 dB at the top
    }

    /** One meter bar: a dark well with fine segments, green to amber to red. */
    inline void drawMeter (juce::Graphics& g, juce::Rectangle<float> r, float peak, float hold = 0.0f)
    {
        g.setColour (juce::Colour (0xff08090b));
        g.fillRoundedRectangle (r, 1.5f);
        const float f = meterPos (peak);
        if (f > 0.0f)
        {
            juce::ColourGradient grad (juce::Colour (0xffff3b3b), r.getX(), r.getY(), juce::Colour (0xff1f9d4d), r.getX(), r.getBottom(), false);
            grad.addColour (0.09, juce::Colour (0xffff3b3b));
            grad.addColour (0.10, juce::Colour (0xffffc53d));
            grad.addColour (0.26, juce::Colour (0xffe4d24a));
            grad.addColour (0.30, juce::Colour (0xff45d476));
            g.setGradientFill (grad);
            g.fillRoundedRectangle (r.withTop (r.getBottom() - r.getHeight() * f), 1.5f);
        }
        if (r.getHeight() > 40.0f)       // segment lines
        {
            g.setColour (juce::Colour (0xff08090b).withAlpha (0.55f));
            for (float y = r.getBottom() - 3.0f; y > r.getY(); y -= 3.0f) g.fillRect (r.getX(), y, r.getWidth(), 1.0f);
        }
        if (hold > 0.0005f)
        {
            const float hy = r.getBottom() - r.getHeight() * meterPos (hold);
            g.setColour (hold >= 1.0f ? juce::Colour (0xffff5a5a) : juce::Colour (0xffe8eaee));
            g.fillRect (r.getX(), juce::jmax (r.getY(), hy - 1.0f), r.getWidth(), 1.5f);
        }
    }

    /** A meter with one bar (mono) or two (stereo). */
    inline void drawChannelMeter (juce::Graphics& g, juce::Rectangle<float> r, float left, float right, bool stereo, float holdL = 0.0f, float holdR = 0.0f)
    {
        if (! stereo) { drawMeter (g, r.withSizeKeepingCentre (juce::jmin (r.getWidth(), 7.0f), r.getHeight()), juce::jmax (left, right), juce::jmax (holdL, holdR)); return; }
        const float w = (r.getWidth() - 2.0f) * 0.5f;
        drawMeter (g, r.withWidth (w), left, holdL);
        drawMeter (g, r.withLeft (r.getRight() - w), right, holdR);
    }

    /** dB marks beside a fader whose travel is `r` (top = fader fully up). */
    inline void drawFaderScale (juce::Graphics& g, juce::Rectangle<float> r, bool labels)
    {
        static const float marks[] = { 6.0f, 3.0f, 0.0f, -3.0f, -6.0f, -10.0f, -15.0f, -20.0f, -30.0f, -40.0f, -60.0f };
        g.setFont (juce::Font (juce::FontOptions (8.0f)));
        for (float db : marks)
        {
            const float pos = gainToPos (std::pow (10.0f, db / 20.0f));
            const float y = r.getBottom() - pos * r.getHeight();
            const bool major = db == 0.0f || db == 6.0f || db == -6.0f || db == -20.0f || db == -40.0f;
            g.setColour (db == 0.0f ? juce::Colour (0xffb9bcc5) : juce::Colour (0xff5d616b));
            g.fillRect (r.getRight() - (major ? 6.0f : 3.5f), y - 0.5f, major ? 6.0f : 3.5f, 1.0f);
            if (labels && major)
                g.drawText (juce::String ((int) std::abs (db)), juce::Rectangle<float> (r.getX() - 4.0f, y - 5.0f, r.getWidth() - 4.0f, 10.0f), juce::Justification::centredRight);
        }
    }

    /** A knob with a value arc, a shaded cap and a pointer. `pos` is 0..1; `bipolar` draws the arc from the centre. */
    inline void drawKnob (juce::Graphics& g, juce::Rectangle<float> area, float pos, juce::Colour accentCol, bool bipolar = false, bool enabled = true)
    {
        const float d = juce::jmin (area.getWidth(), area.getHeight());
        auto r = area.withSizeKeepingCentre (d, d).reduced (1.0f);
        const float a0 = juce::MathConstants<float>::pi * 1.25f, a1 = juce::MathConstants<float>::pi * 2.75f;
        const float a = a0 + pos * (a1 - a0);
        const float arcW = juce::jmax (2.0f, d * 0.075f);
        auto arcR = r.reduced (arcW * 0.5f);
        juce::Path track; track.addCentredArc (arcR.getCentreX(), arcR.getCentreY(), arcR.getWidth() / 2, arcR.getHeight() / 2, 0.0f, a0, a1, true);
        g.setColour (juce::Colour (0xff0b0c0f));
        g.strokePath (track, juce::PathStrokeType (arcW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        const float from = bipolar ? (a0 + a1) * 0.5f : a0;
        if (enabled && std::abs (a - from) > 0.01f)
        {
            juce::Path val; val.addCentredArc (arcR.getCentreX(), arcR.getCentreY(), arcR.getWidth() / 2, arcR.getHeight() / 2, 0.0f, juce::jmin (from, a), juce::jmax (from, a), true);
            g.setColour (accentCol);
            g.strokePath (val, juce::PathStrokeType (arcW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        auto cap = r.reduced (arcW + d * 0.07f);
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillEllipse (cap.translated (0.0f, d * 0.045f).expanded (1.0f));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff62666f), cap.getCentreX(), cap.getY(), juce::Colour (0xff23252a), cap.getCentreX(), cap.getBottom(), false));
        g.fillEllipse (cap);
        auto face = cap.reduced (juce::jmax (1.0f, d * 0.035f));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3d4048), face.getCentreX(), face.getY(), juce::Colour (0xff2a2c32), face.getCentreX(), face.getBottom(), false));
        g.fillEllipse (face);
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.drawEllipse (cap.reduced (0.5f), 1.0f);
        juce::Path ptr;
        const float len = face.getWidth() * 0.5f;
        ptr.addRoundedRectangle (-juce::jmax (1.0f, d * 0.03f), -len + 1.5f, juce::jmax (2.0f, d * 0.06f), len * 0.55f, 1.0f);
        g.setColour (enabled ? juce::Colour (0xfff2f3f6) : juce::Colour (0xff7a7d86));
        g.fillPath (ptr, juce::AffineTransform::rotation (a).translated (face.getCentreX(), face.getCentreY()));
    }

    /** A fader: a recessed slot and a cap with finger grooves. `y` is the cap's centre. */
    inline void drawFader (juce::Graphics& g, float cx, float top, float bottom, float y, float capW = 22.0f, float capH = 34.0f)
    {
        juce::Rectangle<float> slot (cx - 2.5f, top, 5.0f, bottom - top);
        g.setColour (juce::Colour (0xff050607)); g.fillRoundedRectangle (slot, 2.5f);
        g.setColour (juce::Colours::white.withAlpha (0.06f)); g.drawRoundedRectangle (slot.expanded (0.5f), 3.0f, 1.0f);
        juce::Rectangle<float> cap (cx - capW * 0.5f, y - capH * 0.5f, capW, capH);
        g.setColour (juce::Colours::black.withAlpha (0.5f)); g.fillRoundedRectangle (cap.translated (0.0f, 3.0f).expanded (1.0f, 0.0f), 3.0f);
        juce::ColourGradient grad (juce::Colour (0xffd2d4da), cap.getX(), cap.getY(), juce::Colour (0xff6a6d76), cap.getX(), cap.getBottom(), false);
        grad.addColour (0.18, juce::Colour (0xff9da0a9));
        grad.addColour (0.47, juce::Colour (0xffc7c9cf));
        grad.addColour (0.53, juce::Colour (0xff80838c));
        grad.addColour (0.85, juce::Colour (0xffa6a9b1));
        g.setGradientFill (grad);
        g.fillRoundedRectangle (cap, 3.0f);
        g.setColour (juce::Colours::black.withAlpha (0.28f));
        for (float k : { -0.34f, -0.22f, 0.22f, 0.34f }) g.fillRect (cap.getX() + 2.0f, y + k * capH - 0.5f, capW - 4.0f, 1.0f);
        g.setColour (juce::Colour (0xff17181c)); g.fillRect (cap.getX() + 1.0f, y - 1.0f, capW - 2.0f, 2.0f);
        g.setColour (juce::Colours::black.withAlpha (0.7f)); g.drawRoundedRectangle (cap, 3.0f, 1.0f);
    }

    inline void noFocus (juce::Component& c) { c.setWantsKeyboardFocus (false); c.setMouseClickGrabsKeyboardFocus (false); }
}

class OverdubLook : public juce::LookAndFeel_V4
{
public:
    OverdubLook()
    {
        setColour (juce::ResizableWindow::backgroundColourId, Theme::bg);
        setColour (juce::TextButton::buttonColourId, Theme::raised);
        setColour (juce::TextButton::buttonOnColourId, Theme::accent);
        setColour (juce::TextButton::textColourOffId, Theme::text);
        setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        setColour (juce::ComboBox::backgroundColourId, Theme::raised);
        setColour (juce::ComboBox::outlineColourId, juce::Colour (0xff3d4049));
        setColour (juce::ComboBox::textColourId, Theme::text);
        setColour (juce::PopupMenu::backgroundColourId, Theme::panel2);
        setColour (juce::PopupMenu::textColourId, Theme::text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, Theme::accent.darker (0.3f));
        setColour (juce::Slider::thumbColourId, Theme::accent);
        setColour (juce::Slider::trackColourId, Theme::accent.darker (0.4f));
        setColour (juce::Slider::backgroundColourId, juce::Colour (0xff0e0f12));
        setColour (juce::ListBox::backgroundColourId, Theme::panel);
        setColour (juce::ScrollBar::thumbColourId, juce::Colour (0xff4a4d57));
        setColour (juce::Label::textColourId, Theme::text);
        setColour (juce::AlertWindow::backgroundColourId, Theme::panel2);
        setColour (juce::AlertWindow::textColourId, Theme::text);
    }

    juce::Font getTextButtonFont (juce::TextButton&, int h) override { return Theme::font (juce::jmin (12.0f, h * 0.6f)); }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& c, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        auto col = c;
        if (down) col = col.darker (0.2f); else if (over) col = col.brighter (0.08f);
        g.setGradientFill (juce::ColourGradient (col.brighter (0.10f), 0, r.getY(), col.darker (0.12f), 0, r.getBottom(), false));
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (juce::Colours::white.withAlpha (0.07f));
        g.drawRoundedRectangle (r.reduced (1.0f), 4.0f, 1.0f);
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.drawRoundedRectangle (r, 5.0f, 1.0f);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float, juce::Slider& s) override
    {
        const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0 && std::abs (s.getMinimum() + s.getMaximum()) < 1.0e-6;
        Theme::drawKnob (g, juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h), pos, s.findColour (juce::Slider::thumbColourId), bipolar, s.isEnabled());
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float mn, float mx, juce::Slider::SliderStyle style, juce::Slider& s) override
    {
        if (style == juce::Slider::LinearVertical)
        {
            Theme::drawFader (g, (float) x + (float) w / 2, (float) y, (float) (y + h), pos, juce::jmin (22.0f, (float) w - 2.0f), 34.0f);
            return;
        }
        if (style == juce::Slider::LinearHorizontal)
        {
            const float cy = (float) y + (float) h / 2;
            juce::Rectangle<float> slot ((float) x, cy - 2.0f, (float) w, 4.0f);
            g.setColour (juce::Colour (0xff07080a)); g.fillRoundedRectangle (slot, 2.0f);
            g.setColour (s.findColour (juce::Slider::trackColourId).brighter (0.3f)); g.fillRoundedRectangle (slot.withRight (pos), 2.0f);
            juce::Rectangle<float> knob (pos - 6.5f, cy - 6.5f, 13.0f, 13.0f);
            g.setColour (juce::Colours::black.withAlpha (0.5f)); g.fillEllipse (knob.translated (0.0f, 1.5f));
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xfff0f1f4), 0, knob.getY(), juce::Colour (0xff9da0a9), 0, knob.getBottom(), false));
            g.fillEllipse (knob);
            return;
        }
        LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, mn, mx, style, s);
    }
    int getSliderThumbRadius (juce::Slider& s) override { return s.getSliderStyle() == juce::Slider::LinearVertical ? 17 : 7; }
};

/** A drawn transport/toolbar button. */
class IconButton : public juce::Component, public juce::SettableTooltipClient
{
public:
    enum Kind { Play, Stop, Record, Home, Cycle, Metronome, Text, Pause, Undo, Redo, Screens, Fullscreen };
    IconButton (Kind k, juce::String label = {}) : kind (k), text (std::move (label)) { Theme::noFocus (*this); }
    std::function<void()> onClick;
    juce::Colour onColour = Theme::accent;
    void setOn (bool b) { if (on != b) { on = b; repaint(); } }
    void setEnabledLook (bool e) { if (enabledLook != e) { enabledLook = e; repaint(); } }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        auto base = on ? onColour : Theme::raised;
        if (down) base = base.darker (0.2f); else if (over) base = base.brighter (0.08f);
        g.setGradientFill (juce::ColourGradient (base.brighter (0.08f), 0, 0, base.darker (0.12f), 0, r.getBottom(), false));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.drawRoundedRectangle (r, 6.0f, 1.0f);
        const bool darkInk = on && kind == Cycle;
        if (! enabledLook) g.setOpacity (0.35f);
        g.setColour (kind == Record && ! on ? Theme::rec : (darkInk ? juce::Colour (0xff1a1500) : (on ? juce::Colours::white : Theme::text)));
        auto c = r.getCentre();
        juce::Path p;
        switch (kind)
        {
            case Play:   p.addTriangle (c.x - 5, c.y - 7, c.x - 5, c.y + 7, c.x + 7, c.y); break;
            case Stop:   p.addRoundedRectangle (c.x - 5.5f, c.y - 5.5f, 11, 11, 1.5f); break;
            case Record: p.addEllipse (c.x - 6, c.y - 6, 12, 12); break;
            case Home:   p.addRectangle (c.x - 7, c.y - 6, 2.5f, 12); p.addTriangle (c.x + 7, c.y - 6, c.x + 7, c.y + 6, c.x - 3, c.y); break;
            case Cycle:
            {
                juce::Path loop;
                loop.addRoundedRectangle (c.x - 8, c.y - 4.5f, 16, 9, 4.5f);
                g.strokePath (loop, juce::PathStrokeType (2.0f));
                p.addTriangle (c.x + 1, c.y - 8, c.x + 1, c.y - 1, c.x + 5.5f, c.y - 4.5f);
                break;
            }
            case Metronome:
                p.startNewSubPath (c.x - 6, c.y + 7); p.lineTo (c.x - 2.5f, c.y - 7); p.lineTo (c.x + 2.5f, c.y - 7); p.lineTo (c.x + 6, c.y + 7); p.closeSubPath();
                g.strokePath (p, juce::PathStrokeType (1.6f)); p.clear();
                g.drawLine (c.x, c.y + 5, c.x + 5, c.y - 5, 1.6f);
                break;
            case Pause:  p.addRoundedRectangle (c.x - 5.5f, c.y - 6, 4, 12, 1.0f); p.addRoundedRectangle (c.x + 1.5f, c.y - 6, 4, 12, 1.0f); break;
            case Undo: case Redo:
            {
                const float s = kind == Undo ? -1.0f : 1.0f;
                juce::Path arc; arc.addCentredArc (c.x, c.y + 1.5f, 6.0f, 5.0f, 0.0f, s < 0 ? -1.6f : 1.6f, s < 0 ? 2.2f : -2.2f, true);
                g.strokePath (arc, juce::PathStrokeType (1.8f));
                p.addTriangle (c.x + s * 7.5f, c.y - 2.5f, c.x + s * 1.0f, c.y - 5.5f, c.x + s * 1.0f, c.y + 1.0f);
                break;
            }
            case Screens:
                for (int i = 0; i < 2; ++i) for (int j = 0; j < 2; ++j) p.addRoundedRectangle (c.x - 6.5f + i * 7.0f, c.y - 6.5f + j * 7.0f, 6.0f, 6.0f, 1.0f);
                break;
            case Fullscreen:
                p.addRectangle (c.x - 7, c.y - 7, 4, 1.6f); p.addRectangle (c.x - 7, c.y - 7, 1.6f, 4); p.addRectangle (c.x + 3, c.y - 7, 4, 1.6f); p.addRectangle (c.x + 5.4f, c.y - 7, 1.6f, 4);
                p.addRectangle (c.x - 7, c.y + 5.4f, 4, 1.6f); p.addRectangle (c.x - 7, c.y + 3, 1.6f, 4); p.addRectangle (c.x + 3, c.y + 5.4f, 4, 1.6f); p.addRectangle (c.x + 5.4f, c.y + 3, 1.6f, 4);
                break;
            case Text:
                g.setFont (Theme::font (11.0f, true));
                g.drawText (text, getLocalBounds(), juce::Justification::centred);
                break;
        }
        g.fillPath (p);
    }
    void mouseEnter (const juce::MouseEvent&) override { over = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { over = false; repaint(); }
    void mouseDown (const juce::MouseEvent&) override { down = true; repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        down = false; repaint();
        if (getLocalBounds().contains (e.getPosition()) && onClick) onClick();
    }

private:
    Kind kind; juce::String text;
    bool on = false, over = false, down = false, enabledLook = true;
};

/** A thin draggable bar between two panels. */
class Divider : public juce::Component
{
public:
    explicit Divider (bool isVertical) : vertical (isVertical) { setMouseCursor (vertical ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor); }
    std::function<void (int)> onDrag;        // distance moved since the last call (positive = right / down)
    std::function<void()> onDone;
    void paint (juce::Graphics& g) override
    {
        g.setColour (over || dragging ? Theme::accent.withAlpha (0.8f) : Theme::line);
        if (vertical) g.fillRect (getWidth() / 2, 0, 1, getHeight()); else g.fillRect (0, getHeight() / 2, getWidth(), 1);
    }
    void mouseEnter (const juce::MouseEvent&) override { over = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { over = false; repaint(); }
    void mouseDown (const juce::MouseEvent& e) override { dragging = true; last = vertical ? e.getScreenX() : e.getScreenY(); repaint(); }
    void mouseDrag (const juce::MouseEvent& e) override { const int now = vertical ? e.getScreenX() : e.getScreenY(); if (onDrag && now != last) onDrag (now - last); last = now; }
    void mouseUp (const juce::MouseEvent&) override { dragging = false; repaint(); if (onDone) onDone(); }
private:
    bool vertical, over = false, dragging = false; int last = 0;
};

