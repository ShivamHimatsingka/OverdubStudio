#pragma once
#include "NativeMenu.h"
#include <juce_gui_extra/juce_gui_extra.h>

// ======================================================================================================================
// Overdub Studio design system.
//
// One place defines how everything looks: the palette, the type scale, the metrics, the vector icons and every control.
// The look is a flat, dense, dark macOS style: charcoal surfaces separated by hairlines instead of outlines and bevels,
// small radii, the system font, a single blue accent, saturated track colours, and controls that stay quiet until they
// are hovered or switched on.
// ======================================================================================================================

namespace Layout { inline int headerW = 325, trackH = 65; constexpr int rulerH = 38, chordH = 22, markerH = 18, tempoH = 34, sigH = 18; }

namespace Theme
{
    // ---------- palette ----------
    // Logic Pro 13 ultra-dark look: a near-black window, panels one step lighter, glass capsules above them.
    // Colours measured from Logic Pro's own window on this Mac (a screenshot of its Tracks window): mid-grey panels, a darker canvas, a light-grey control bar.
    inline juce::Colour bg { 0xff141414 },          // canvases: the empty timeline and the editors (measured in Logic Pro 13.0)
                        panel { 0xff262626 },        // inspector, track list, mixer strips
                        panel2 { 0xff262626 },       // toolbars, tab bars, headers
                        raised { 0xff373737 },       // controls at rest
                        line { 0xff0b0b0b },         // separators between panels
                        grid { 0xff1f1f1f }, gridSoft { 0xff1b1b1b },
                        barBg { 0xff26292d }, barInk { 0xffe0e0e0 },   // Logic Pro 13: the control bar is dark blue-grey with light icons
                        text { 0xfff2f2f2 }, dim { 0xffb4b4b4 }, faint { 0xff808080 },
                        accent { 0xff0a84ff }, rec { 0xffff4256 }, cycle { 0xfff5c443 }, solo { 0xfff5c443 },
                        lcd { 0xff101010 }, lcdText { 0xffc9dcf0 }, lcdDim { 0xff3c4048 }, play { 0xff34c759 };

    /** The one material of the interface: a rounded glass capsule (vertical gradient, bright inner top edge, faint border). Every group, segment and
        button background is drawn with this so that the whole window shares the same surface. */
    inline void drawGlass (juce::Graphics& g, juce::Rectangle<float> r, float radius, bool lifted = false)
    {
        // one material for every group, segment and button: a soft vertical gradient, a bright hairline along the top inside edge and a dark hairline outside
        const float rad = juce::jmin (radius, 8.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (lifted ? 0.20f : 0.125f), 0.0f, r.getY(),
                                                 juce::Colours::white.withAlpha (lifted ? 0.11f : 0.045f), 0.0f, r.getBottom(), false));
        g.fillRoundedRectangle (r, rad);
        g.setColour (juce::Colours::black.withAlpha (0.38f)); g.drawRoundedRectangle (r.expanded (0.5f), rad + 0.5f, 1.0f);
        juce::Path top; top.addRoundedRectangle (r.getX() + 0.5f, r.getY() + 0.5f, r.getWidth() - 1.0f, juce::jmax (2.0f, rad * 2.0f), rad, rad, true, true, false, false);
        g.saveState(); g.reduceClipRegion (r.getSmallestIntegerContainer().withHeight (2));
        g.setColour (juce::Colours::white.withAlpha (lifted ? 0.30f : 0.20f)); g.strokePath (top, juce::PathStrokeType (1.0f));
        g.restoreState();
    }

    inline const char* const accentNames[] = { "Blue", "Green", "Orange", "Violet", "Pink" };
    inline const juce::uint32 accentValues[] = { 0xff0a84ff, 0xff30d158, 0xffff9f0a, 0xffbf5af2, 0xffff6482 };
    /** Chosen in Settings; takes effect the next time the app starts (colours are read when the windows are built). */
    inline void setAccent (int i) { accent = juce::Colour (accentValues[juce::jlimit (0, 4, i)]); }

    inline juce::Colour hairline() { return juce::Colours::white.withAlpha (0.08f); }
    inline juce::Colour fillSoft()  { return juce::Colours::white.withAlpha (0.07f); }
    inline juce::Colour fillOn()    { return juce::Colours::white.withAlpha (0.17f); }

    inline juce::Colour track (int i)
    {
        static const juce::uint32 c[8] = { 0xff3b9a98, 0xff513fa6, 0xffb27a28, 0xffa8445f, 0xff4ca143, 0xff446ea6, 0xff9a4fb0, 0xffb09a36 };       // region colours sampled in Logic Pro 13
        return juce::Colour (c[((i % 8) + 8) % 8]);
    }

    // ---------- type scale (the system font, in a few fixed steps) ----------
    /** The type of the whole interface is San Francisco, the macOS system font (JUCE's own default on the Mac is Lucida Grande, a font Apple retired years ago).
        Sizes are lifted a little so small labels stay readable on a Retina display; bold means Semibold, as in the Apple apps. */
    inline float scaled (float h) { return h < 11.0f ? h + 1.5f : h * 1.07f; }
    inline juce::Font font (float h, bool bold = false)
    {
        return juce::Font (juce::FontOptions().withName (".AppleSystemUIFont").withStyle (bold ? "Semibold" : "Regular").withHeight (scaled (h)));
    }
    inline juce::Font mono (float h, bool bold = false)
    {
        return juce::Font (juce::FontOptions().withName (".AppleSystemUIFontMonospaced").withStyle (bold ? "Semibold" : "Regular").withHeight (scaled (h)));
    }
    inline juce::Font caption() { return font (9.5f, true); }          // tiny upper-case labels
    inline juce::Font label()   { return font (11.0f); }
    inline juce::Font body()    { return font (12.0f); }
    inline juce::Font title()   { return font (12.5f, true); }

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

    // ---------- meters ----------
    /** One meter bar: a dark well with a smooth green, yellow and red column cut into fine segments. */
    inline void drawMeter (juce::Graphics& g, juce::Rectangle<float> r, float peak, float hold = 0.0f)
    {
        const float f = meterPos (peak);
        const float segH = r.getWidth() < 9.0f ? 2.2f : 2.8f, gap = 1.2f;
        const int n = juce::jmax (1, (int) (r.getHeight() / (segH + gap)));
        for (int i = 0; i < n; ++i)
        {
            const float frac = ((float) i + 0.5f) / (float) n;
            const float y = r.getBottom() - (float) (i + 1) * (segH + gap) + gap;
            juce::Colour c = frac < 0.70f ? juce::Colour (0xff3bd15a) : frac < 0.80f ? juce::Colour (0xffa6df3f) : frac < 0.90f ? juce::Colour (0xfff5d533) : juce::Colour (0xffff4538);
            g.setColour (frac <= f ? c : juce::Colours::white.withAlpha (0.055f));
            g.fillRoundedRectangle (r.getX(), y, r.getWidth(), segH, 0.8f);
        }
        if (hold > 0.0005f)
        {
            const float hy = r.getBottom() - r.getHeight() * meterPos (hold);
            g.setColour (hold >= 1.0f ? juce::Colour (0xffff5a5a) : juce::Colours::white.withAlpha (0.9f));
            g.fillRect (r.getX(), juce::jmax (r.getY(), hy - 1.0f), r.getWidth(), 1.4f);
        }
    }

    /** A meter with one bar (mono) or two (stereo). */
    inline void drawChannelMeter (juce::Graphics& g, juce::Rectangle<float> r, float left, float right, bool stereo, float holdL = 0.0f, float holdR = 0.0f)
    {
        if (! stereo) { drawMeter (g, r.withSizeKeepingCentre (juce::jmin (r.getWidth(), 5.0f), r.getHeight()), juce::jmax (left, right), juce::jmax (holdL, holdR)); return; }
        const float w = (r.getWidth() - 1.0f) * 0.5f;
        drawMeter (g, r.withWidth (w), left, holdL);
        drawMeter (g, r.withLeft (r.getRight() - w), right, holdR);
    }

    /** dB marks beside a fader whose travel is `r` (top = fader fully up). */
    inline void drawFaderScale (juce::Graphics& g, juce::Rectangle<float> r, bool labels)
    {
        static const float marks[] = { 6.0f, 3.0f, 0.0f, -3.0f, -6.0f, -9.0f, -12.0f, -15.0f, -18.0f, -21.0f, -24.0f, -30.0f, -35.0f, -40.0f, -45.0f, -50.0f, -60.0f };
        const bool dense = r.getHeight() > 150.0f;
        g.setFont (font (dense ? 8.0f : 8.5f));
        for (float db : marks)
        {
            const float pos = gainToPos (std::pow (10.0f, db / 20.0f));
            const float y = r.getBottom() - pos * r.getHeight();
            const bool major = db == 0.0f || db == 6.0f || db == -6.0f || db == -20.0f || db == -40.0f || db == -24.0f || db == -12.0f || db == -60.0f || db == -3.0f || db == -9.0f;
            const bool shown = dense ? true : (db == 0.0f || db == 6.0f || db == -6.0f || db == -20.0f || db == -40.0f || db == -60.0f);
            g.setColour (db == 0.0f ? juce::Colours::white.withAlpha (0.7f) : juce::Colours::white.withAlpha (0.22f));
            g.fillRect (r.getRight() - (major ? 5.0f : 3.0f), y - 0.5f, major ? 5.0f : 3.0f, 1.0f);
            if (labels && shown)
            {
                g.setColour (faint);
                g.drawText (juce::String ((int) std::abs (db)), juce::Rectangle<float> (r.getX() - 4.0f, y - 5.0f, r.getWidth() - 6.0f, 10.0f), juce::Justification::centredRight);
            }
        }
    }

    // ---------- knob and fader ----------
    /** A flat knob: a thin value ring around a dark disc with a pointer. `pos` is 0..1; `bipolar` draws the ring from the centre. */
    inline void drawKnob (juce::Graphics& g, juce::Rectangle<float> area, float pos, juce::Colour accentCol, bool bipolar = false, bool enabled = true)
    {
        const float d = juce::jmin (area.getWidth(), area.getHeight());
        auto r = area.withSizeKeepingCentre (d, d).reduced (1.0f);
        const float a0 = juce::MathConstants<float>::pi * 1.25f, a1 = juce::MathConstants<float>::pi * 2.75f;
        const float a = a0 + pos * (a1 - a0);
        const float arcW = juce::jmax (1.5f, d * 0.06f);
        auto arcR = r.reduced (arcW * 0.5f);
        juce::Path ring; ring.addCentredArc (arcR.getCentreX(), arcR.getCentreY(), arcR.getWidth() / 2, arcR.getHeight() / 2, 0.0f, a0, a1, true);
        g.setColour (juce::Colours::white.withAlpha (0.09f));
        g.strokePath (ring, juce::PathStrokeType (arcW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        const float from = bipolar ? (a0 + a1) * 0.5f : a0;
        if (enabled && std::abs (a - from) > 0.01f)
        {
            juce::Path val; val.addCentredArc (arcR.getCentreX(), arcR.getCentreY(), arcR.getWidth() / 2, arcR.getHeight() / 2, 0.0f, juce::jmin (from, a), juce::jmax (from, a), true);
            g.setColour (accentCol);
            g.strokePath (val, juce::PathStrokeType (arcW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        auto disc = r.reduced (arcW + d * 0.12f);
        g.setColour (juce::Colour (0xff303036)); g.fillEllipse (disc);
        g.setColour (juce::Colours::white.withAlpha (0.16f)); g.drawEllipse (disc.reduced (0.5f), 1.0f);
        const auto c = disc.getCentre(); const float r0 = disc.getWidth() * 0.18f, r1 = disc.getWidth() * 0.46f;
        g.setColour (enabled ? juce::Colours::white.withAlpha (0.95f) : faint);
        g.drawLine (c.x + std::sin (a) * r0, c.y - std::cos (a) * r0, c.x + std::sin (a) * r1, c.y - std::cos (a) * r1, juce::jmax (1.6f, d * 0.06f));
    }

    /** A fader: a thin groove and a plain, flat, light-grey cap with one dark line across its middle. `y` is the cap's centre. */
    inline void drawFader (juce::Graphics& g, float cx, float top, float bottom, float y, float capW = 24.0f, float capH = 36.0f)
    {
        capW = juce::jmin (capW, 26.0f); capH = juce::jmin (capH, 38.0f);
        juce::Rectangle<float> slot (cx - 1.5f, top + 3.0f, 3.0f, bottom - top - 6.0f);
        g.setColour (juce::Colours::black.withAlpha (0.75f)); g.fillRoundedRectangle (slot, 1.5f);
        g.setColour (juce::Colours::white.withAlpha (0.10f)); g.drawRoundedRectangle (slot.expanded (0.5f), 2.0f, 0.8f);
        juce::Rectangle<float> cap (cx - capW * 0.5f, y - capH * 0.5f, capW, capH);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffd9d9de), cap.getX(), cap.getY(), juce::Colour (0xffbdbdc4), cap.getX(), cap.getBottom(), false));
        g.fillRoundedRectangle (cap, 3.0f);
        g.setColour (juce::Colour (0xff1c1c20)); g.fillRect (cap.getX() + 1.5f, cap.getCentreY() - 0.9f, capW - 3.0f, 1.8f);
    }

    // ---------- Logic Pro's own controls, drawn from measurements of its mixer (points; 1 pt = 2 pixels on a retina screen) ----------
    /** A raised push button: a dark outline with a shadow line below, a light 1 pt highlight along the top and a body that darkens slightly towards the bottom. */
    inline void drawBevelButton (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour body = juce::Colour (0xff676767), bool pressed = false, float rad = 4.0f)
    {
        // Logic Pro 13 is flat: the grey of the old bevel buttons becomes #373737, coloured bodies (green instrument, blue effect) keep their hue
        if (body == juce::Colour (0xff676767) || body == juce::Colour (0xff6a6a6a)) body = juce::Colour (0xff373737);
        if (pressed) body = body.darker (0.25f);
        g.setColour (body); g.fillRoundedRectangle (r, juce::jmax (rad, 5.0f));
    }
    /** An empty slot: a flat inset a shade darker than the strip. */
    inline void drawRecessedSlot (juce::Graphics& g, juce::Rectangle<float> r, float rad = 3.5f)
    {
        g.setColour (juce::Colour (0xff1e1e1e)); g.fillRoundedRectangle (r, juce::jmax (rad, 5.0f));
    }
    /** Logic's fader cap, 17 x 35 pt: a brushed grey top band, ridged bands that are darker above the centre line and lighter below it, a dark line across the middle, and a soft shadow. */
    inline void drawLogicFaderCap (juce::Graphics& g, float cx, float cy, float w = 17.0f, float h = 35.0f)
    {
        // Logic Pro 13: a flat translucent grey rounded cap with one white line across the middle
        juce::Rectangle<float> r (cx - w * 0.5f, cy - h * 0.5f, w, h);
        g.setColour (juce::Colour (0xff8d8e91)); g.fillRoundedRectangle (r, 4.0f);
        g.setColour (juce::Colours::white.withAlpha (0.14f)); g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
        g.setColour (juce::Colours::white); g.fillRect (r.getX() + 1.5f, cy - 0.5f, w - 3.0f, 1.0f);
    }
    /** Logic's pan knob: a dark 3/4 ring around a grey disc, a dark pointer and, at the centre position, a green tick on the ring. */
    /** The blue rubber knob of Logic's own plug-in windows: a metallic ring, a blue disc, a white pointer and a ring of tick dots. */
    inline void drawLogicFxKnob (juce::Graphics& g, juce::Rectangle<float> area, float pos, bool enabled = true)
    {
        const float d = juce::jmin (area.getWidth(), area.getHeight());
        auto r = area.withSizeKeepingCentre (d, d);
        const float a0 = juce::MathConstants<float>::pi * 1.25f, a1 = juce::MathConstants<float>::pi * 2.75f, a = a0 + pos * (a1 - a0);
        const auto c = r.getCentre(); const float rad = d * 0.5f;
        g.setColour (juce::Colour (0xff6a6a6a));
        for (int i = 0; i <= 10; ++i) { const float t = a0 + (a1 - a0) * (float) i / 10.0f; const float rr = rad * 0.97f; g.fillEllipse (c.x + std::sin (t) * rr - 1.8f, c.y - std::cos (t) * rr - 1.8f, 3.6f, 3.6f); }
        auto ring = r.reduced (d * 0.12f);
        g.setColour (juce::Colours::black.withAlpha (0.3f)); g.fillEllipse (ring.translated (0.0f, 1.5f));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xfff4f4f4), ring.getX(), ring.getY(), juce::Colour (0xff7a7a7a), ring.getX(), ring.getBottom(), false)); g.fillEllipse (ring);
        auto disc = ring.reduced (d * 0.05f);
        g.setGradientFill (juce::ColourGradient (enabled ? juce::Colour (0xff4a7fd8) : juce::Colour (0xff8a8a8a), disc.getCentreX(), disc.getY(), enabled ? juce::Colour (0xff1f4f9c) : juce::Colour (0xff666666), disc.getCentreX(), disc.getBottom(), false)); g.fillEllipse (disc);
        g.setColour (juce::Colours::black.withAlpha (0.25f)); g.drawEllipse (disc, 1.0f);
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.drawLine (c.x + std::sin (a) * disc.getWidth() * 0.12f + 0.8f, c.y - std::cos (a) * disc.getWidth() * 0.12f + 0.8f, c.x + std::sin (a) * disc.getWidth() * 0.47f + 0.8f, c.y - std::cos (a) * disc.getWidth() * 0.47f + 0.8f, 2.6f);
        g.setColour (juce::Colours::white);
        g.drawLine (c.x + std::sin (a) * disc.getWidth() * 0.12f, c.y - std::cos (a) * disc.getWidth() * 0.12f, c.x + std::sin (a) * disc.getWidth() * 0.47f, c.y - std::cos (a) * disc.getWidth() * 0.47f, 2.4f);
    }
    /** ChromaVerb's knob: a white disc with a grey ring, a thin pointer and an orange arc for the value. */
    inline void drawChromaKnob (juce::Graphics& g, juce::Rectangle<float> area, float pos, bool enabled = true, juce::Colour arc = juce::Colour (0xffe8694a), bool dark = false)
    {
        const float d = juce::jmin (area.getWidth(), area.getHeight());
        auto r = area.withSizeKeepingCentre (d, d).reduced (3.0f);
        const float a0 = juce::MathConstants<float>::pi * 1.25f, a1 = juce::MathConstants<float>::pi * 2.75f, a = a0 + pos * (a1 - a0);
        auto ring = r.reduced (2.0f);
        juce::Path track; track.addCentredArc (ring.getCentreX(), ring.getCentreY(), ring.getWidth() * 0.5f, ring.getHeight() * 0.5f, 0.0f, a0, a1, true);
        g.setColour (juce::Colour (dark ? 0xff4a5568 : 0xff9a9a9c)); g.strokePath (track, juce::PathStrokeType (2.0f));
        if (dark) g.setGradientFill (juce::ColourGradient (juce::Colour (0xff8a8f99), r.getX(), r.getY(), juce::Colour (0xff3a3f48), r.getX(), r.getBottom(), false)); else g.setGradientFill (juce::ColourGradient (juce::Colours::white, r.getX(), r.getY(), juce::Colour (0xffe8e8e8), r.getX(), r.getBottom(), false)); g.fillEllipse (r.reduced (3.0f));
        if (enabled) { juce::Path val; val.addCentredArc (ring.getCentreX(), ring.getCentreY(), ring.getWidth() * 0.5f, ring.getHeight() * 0.5f, 0.0f, a0, a, true); g.setColour (arc); g.strokePath (val, juce::PathStrokeType (3.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }
        const auto c = r.getCentre(); const float r0 = r.getWidth() * 0.06f, r1 = r.getWidth() * 0.40f;
        g.setColour (dark ? juce::Colours::white : arc); g.drawLine (c.x + std::sin (a) * r0, c.y - std::cos (a) * r0, c.x + std::sin (a) * r1, c.y - std::cos (a) * r1, 1.4f);
    }
    inline void drawLogicPanKnob (juce::Graphics& g, juce::Rectangle<float> area, float pos01)
    {
        const float d = juce::jmin (area.getWidth(), area.getHeight());
        auto r = area.withSizeKeepingCentre (d, d);
        const float a0 = juce::MathConstants<float>::pi * 1.25f, a1 = juce::MathConstants<float>::pi * 2.75f, a = a0 + pos01 * (a1 - a0);
        auto ring = r.reduced (1.6f);
        juce::Path arc; arc.addCentredArc (ring.getCentreX(), ring.getCentreY(), ring.getWidth() * 0.5f, ring.getHeight() * 0.5f, 0.0f, a0, a1, true);
        g.setColour (juce::Colour (0xff3c3c3c)); g.strokePath (arc, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        if (std::abs (pos01 - 0.5f) < 0.02f) { g.setColour (juce::Colour (0xff59b45a)); g.fillRect (r.getCentreX() - 0.4f, r.getY() - 0.2f, 0.8f, 3.2f); }
        auto disc = r.reduced (d * 0.16f);
        g.setColour (juce::Colours::black.withAlpha (0.25f)); g.fillEllipse (disc.translated (0.0f, 0.8f));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff9a9a9a), disc.getX(), disc.getY(), juce::Colour (0xff808080), disc.getX(), disc.getBottom(), false)); g.fillEllipse (disc);
        const auto c = disc.getCentre(); const float r0 = disc.getWidth() * 0.22f, r1 = disc.getWidth() * 0.46f;
        g.setColour (juce::Colour (0xff262626));
        g.drawLine (c.x + std::sin (a) * r0, c.y - std::cos (a) * r0, c.x + std::sin (a) * r1, c.y - std::cos (a) * r1, 1.2f);
    }

    /** Shortens a name from the middle with an ellipsis, as Logic's mixer name bars do ("Studi...rand"). */
    inline juce::String fitMiddle (const juce::Font& f, const juce::String& t, int maxW)
    {
        if ((int) juce::GlyphArrangement::getStringWidth (f, t) <= maxW || t.length() < 5) return t;
        int keep = t.length() - 1;
        while (keep > 2)
        {
            const int a = (keep + 1) / 2, b = keep / 2;
            const auto cand = t.substring (0, a) + "..." + t.substring (t.length() - b);
            if ((int) juce::GlyphArrangement::getStringWidth (f, cand) <= maxW) return cand;
            --keep;
        }
        return t.substring (0, 2) + "...";
    }
    inline void noFocus (juce::Component& c) { c.setWantsKeyboardFocus (false); c.setMouseClickGrabsKeyboardFocus (false); }

    /** A small rounded button as used on track headers and channel strips (M, S, R, I): flat when off, lit with its colour when on. */
    inline void drawSquare (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& s, bool on, juce::Colour onCol, juce::Colour onText, bool dimmed = false)
    {
        auto rf = r.toFloat();
        g.setColour (on ? onCol : juce::Colours::white.withAlpha (0.08f));
        g.fillRoundedRectangle (rf, 3.5f);
        if (! on) { g.setColour (hairline()); g.drawRoundedRectangle (rf.reduced (0.5f), 3.5f, 0.8f); }
        g.setColour (on ? onText : (dimmed ? faint : dim));
        g.setFont (font (juce::jmin (10.5f, rf.getHeight() * 0.62f), true));
        g.drawText (s, r, juce::Justification::centred);
    }
}

// ======================================================================================================================
class OverdubLook : public juce::LookAndFeel_V4
{
public:
    OverdubLook()
    {
        setDefaultSansSerifTypefaceName (".AppleSystemUIFont");
        setColour (juce::ResizableWindow::backgroundColourId, Theme::bg);
        setColour (juce::TextButton::buttonColourId, Theme::fillSoft());
        setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff4a4a4a));
        setColour (juce::TextButton::textColourOffId, Theme::text);
        setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        setColour (juce::ToggleButton::textColourId, Theme::text);
        setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff1a1a1e));
        setColour (juce::ComboBox::outlineColourId, Theme::hairline());
        setColour (juce::ComboBox::textColourId, Theme::text);
        setColour (juce::ComboBox::arrowColourId, Theme::dim);
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff1f1f22));
        setColour (juce::PopupMenu::textColourId, Theme::text);
        setColour (juce::PopupMenu::headerTextColourId, Theme::dim);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, Theme::accent);
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
        setColour (juce::Slider::thumbColourId, Theme::accent);
        setColour (juce::Slider::trackColourId, Theme::accent);
        setColour (juce::Slider::backgroundColourId, juce::Colour (0xff0e0e11));
        setColour (juce::Slider::textBoxTextColourId, Theme::text);
        setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::white.withAlpha (0.06f));
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
        setColour (juce::ListBox::backgroundColourId, Theme::bg);
        setColour (juce::ListBox::outlineColourId, Theme::line);
        setColour (juce::TableHeaderComponent::backgroundColourId, Theme::panel2);
        setColour (juce::TableHeaderComponent::textColourId, Theme::dim);
        setColour (juce::TableHeaderComponent::outlineColourId, Theme::line);
        setColour (juce::TableHeaderComponent::highlightColourId, Theme::raised);
        setColour (juce::ScrollBar::thumbColourId, juce::Colours::white.withAlpha (0.28f));
        setColour (juce::Label::textColourId, Theme::text);
        setColour (juce::TextEditor::backgroundColourId, juce::Colours::white.withAlpha (0.07f));
        setColour (juce::TextEditor::textColourId, Theme::text);
        setColour (juce::TextEditor::outlineColourId, Theme::hairline());
        setColour (juce::TextEditor::focusedOutlineColourId, Theme::accent);
        setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xf0303034));
        setColour (juce::TooltipWindow::textColourId, Theme::text);
        setColour (juce::TooltipWindow::outlineColourId, Theme::hairline());
        setColour (juce::AlertWindow::backgroundColourId, juce::Colour (0xff1f1f22));
        setColour (juce::AlertWindow::textColourId, Theme::text);
        setColour (juce::AlertWindow::outlineColourId, Theme::hairline());
        setColour (juce::TableHeaderComponent::backgroundColourId, Theme::panel2);
        setColour (juce::TableHeaderComponent::textColourId, Theme::dim);
        setColour (juce::TableHeaderComponent::outlineColourId, Theme::line);
        setColour (juce::DocumentWindow::textColourId, Theme::text);
    }

    // ---------- buttons ----------
    juce::Font getTextButtonFont (juce::TextButton&, int h) override { return Theme::font (juce::jmin (11.5f, h * 0.55f)); }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& c, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        const bool on = b.getToggleState();
        const bool primary = ! on && c.getAlpha() == 255;          // a solid button colour marks the default action of a dialog
        const float radius = primary ? r.getHeight() * 0.5f : 7.0f;
        juce::Colour fill = on ? b.findColour (juce::TextButton::buttonOnColourId) : c;
        if (primary) { fill = c; if (over) fill = fill.brighter (0.1f); if (down) fill = fill.darker (0.2f); }
        else if (! on) { fill = Theme::fillSoft(); if (over) fill = juce::Colours::white.withAlpha (0.12f); if (down) fill = juce::Colours::white.withAlpha (0.18f); }
        else { if (down) fill = fill.darker (0.2f); else if (over) fill = fill.brighter (0.1f); }
        if (! b.isEnabled()) fill = fill.withMultipliedAlpha (0.4f);
        const int edges = b.getConnectedEdgeFlags();
        if (edges != 0 && ! primary)       // buttons that touch their neighbour form one segmented control
        {
            const bool cl = (edges & juce::Button::ConnectedOnLeft) != 0, cr = (edges & juce::Button::ConnectedOnRight) != 0;
            juce::Path p; p.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), 6.0f, 6.0f, ! cl, ! cr, ! cl, ! cr);
            g.setColour (on ? juce::Colour (0xff4f4f4f) : juce::Colour (over ? 0xff414141 : 0xff373737)); g.fillPath (p);
            if (cl) { g.setColour (juce::Colours::black.withAlpha (0.35f)); g.fillRect (r.getX(), r.getY() + 3.0f, 1.0f, r.getHeight() - 6.0f); }
            return;
        }
        if (! on && ! primary)
        {
            g.setColour (juce::Colour (over ? 0xff414141 : 0xff373737)); g.fillRoundedRectangle (r, juce::jmin (radius, 5.5f));
            if (down) { g.setColour (juce::Colours::black.withAlpha (0.25f)); g.fillRoundedRectangle (r, radius); }
            if (! b.isEnabled()) { g.setColour (Theme::bg.withAlpha (0.5f)); g.fillRoundedRectangle (r, radius); }
            return;
        }
        g.setColour (fill); g.fillRoundedRectangle (r, radius);
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool) override
    {
        auto r = b.getLocalBounds().toFloat();
        const float s = juce::jmin (14.0f, r.getHeight() - 2.0f);
        juce::Rectangle<float> box (r.getX() + 1.0f, r.getCentreY() - s / 2, s, s);
        const bool on = b.getToggleState();
        g.setColour (on ? Theme::accent : (over ? juce::Colours::white.withAlpha (0.16f) : juce::Colours::white.withAlpha (0.10f)));
        g.fillRoundedRectangle (box, 3.5f);
        if (! on) { g.setColour (Theme::hairline()); g.drawRoundedRectangle (box.reduced (0.5f), 3.5f, 0.8f); }
        if (on)
        {
            juce::Path p; p.startNewSubPath (box.getX() + s * 0.26f, box.getCentreY() + s * 0.02f); p.lineTo (box.getX() + s * 0.43f, box.getCentreY() + s * 0.22f); p.lineTo (box.getX() + s * 0.76f, box.getCentreY() - s * 0.22f);
            g.setColour (juce::Colours::white); g.strokePath (p, juce::PathStrokeType (1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        g.setColour (b.findColour (juce::ToggleButton::textColourId).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.4f));
        g.setFont (Theme::label());
        g.drawText (b.getButtonText(), r.withTrimmedLeft (s + 7.0f), juce::Justification::centredLeft, true);
    }

    // ---------- combo box and menus ----------
    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        auto r = juce::Rectangle<float> (0.5f, 0.5f, (float) w - 1.0f, (float) h - 1.0f);
        const bool plain = (bool) box.getProperties().getWithDefault ("plain", false);
        if (plain) { if (box.isMouseOver()) { g.setColour (juce::Colours::white.withAlpha (0.08f)); g.fillRoundedRectangle (r, 5.0f); } }
        else { g.setColour (box.isMouseOver() ? juce::Colour (0xff414141) : juce::Colour (0xff373737)); g.fillRoundedRectangle (r, 5.0f); }
        const float cx = (float) w - 11.0f, cy = (float) h * 0.5f;
        juce::Path up, dn;
        up.startNewSubPath (cx - 3.0f, cy - 1.8f); up.lineTo (cx, cy - 4.6f); up.lineTo (cx + 3.0f, cy - 1.8f);
        dn.startNewSubPath (cx - 3.0f, cy + 1.8f); dn.lineTo (cx, cy + 4.6f); dn.lineTo (cx + 3.0f, cy + 1.8f);
        g.setColour (box.isEnabled() ? Theme::dim : Theme::faint);
        g.strokePath (up, juce::PathStrokeType (1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.strokePath (dn, juce::PathStrokeType (1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return Theme::font (14.5f); }
    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override { label.setBounds (7, 1, box.getWidth() - 24, box.getHeight() - 2); label.setFont (getComboBoxFont (box)); }

    void drawPopupMenuBackground (juce::Graphics& g, int w, int h) override
    {
        auto r = juce::Rectangle<float> (0.5f, 0.5f, (float) w - 1.0f, (float) h - 1.0f);
        g.setColour (juce::Colour (0xfa2a2a2e)); g.fillRoundedRectangle (r, 7.0f);
        g.setColour (juce::Colours::white.withAlpha (0.12f)); g.drawRoundedRectangle (r, 7.0f, 0.8f);
    }
    int getPopupMenuBorderSize() override { return 5; }
    void drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive, bool isHighlighted, bool isTicked, bool hasSubMenu,
                            const juce::String& text, const juce::String& shortcut, const juce::Drawable*, const juce::Colour* textColour) override
    {
        if (isSeparator) { g.setColour (juce::Colours::white.withAlpha (0.10f)); g.fillRect (area.getX() + 8, area.getCentreY(), area.getWidth() - 16, 1); return; }
        auto r = area.reduced (3, 0).toFloat();
        if (isHighlighted && isActive) { g.setColour (Theme::accent); g.fillRoundedRectangle (r, 4.0f); }
        const auto ink = (isHighlighted && isActive) ? juce::Colours::white : (textColour != nullptr ? *textColour : findColour (juce::PopupMenu::textColourId)).withMultipliedAlpha (isActive ? 1.0f : 0.4f);
        g.setColour (ink); g.setFont (Theme::body());
        auto t = area.reduced (14, 0);
        if (isTicked)
        {
            juce::Path p; const float x = (float) area.getX() + 9.0f, y = (float) area.getCentreY();
            p.startNewSubPath (x - 3.2f, y + 0.2f); p.lineTo (x - 1.0f, y + 2.6f); p.lineTo (x + 3.4f, y - 2.8f);
            g.strokePath (p, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        g.drawText (text, t, juce::Justification::centredLeft, true);
        if (shortcut.isNotEmpty()) { g.setColour (ink.withMultipliedAlpha (0.6f)); g.setFont (Theme::label()); g.drawText (shortcut, t.withTrimmedRight (hasSubMenu ? 12 : 0), juce::Justification::centredRight); }
        if (hasSubMenu)
        {
            juce::Path p; const float x = (float) area.getRight() - 12.0f, y = (float) area.getCentreY();
            p.startNewSubPath (x - 1.5f, y - 3.5f); p.lineTo (x + 2.0f, y); p.lineTo (x - 1.5f, y + 3.5f);
            g.setColour (ink); g.strokePath (p, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }
    void getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator, int standardHeight, int& w, int& h) override
    {
        if (isSeparator) { w = 50; h = 9; return; }
        juce::LookAndFeel_V4::getIdealPopupMenuItemSize (text, false, 22, w, h);
        h = 22; juce::ignoreUnused (standardHeight);
        w = juce::jmax (w, 120) + 8;
    }
    void drawPopupMenuSectionHeader (juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& text) override
    {
        g.setColour (Theme::faint); g.setFont (Theme::caption());
        g.drawText (text.toUpperCase(), area.reduced (14, 0).withTrimmedTop (4), juce::Justification::centredLeft);
    }

    // ---------- text fields ----------
    void drawLabel (juce::Graphics& g, juce::Label& l) override
    {
        g.fillAll (l.findColour (juce::Label::backgroundColourId));
        if (l.isBeingEdited()) return;
        g.setColour (l.findColour (juce::Label::textColourId).withMultipliedAlpha (l.isEnabled() ? 1.0f : 0.5f));
        g.setFont (getLabelFont (l));
        g.drawText (l.getText(), getLabelBorderSize (l).subtractedFrom (l.getLocalBounds()), l.getJustificationType(), true);
    }
    void fillTextEditorBackground (juce::Graphics& g, int w, int h, juce::TextEditor& e) override
    { g.setColour (e.findColour (juce::TextEditor::backgroundColourId)); g.fillRoundedRectangle (0.0f, 0.0f, (float) w, (float) h, 4.0f); }
    void drawTextEditorOutline (juce::Graphics& g, int w, int h, juce::TextEditor& e) override
    {
        if (! e.hasKeyboardFocus (true)) return;
        g.setColour (Theme::accent);
        g.drawRoundedRectangle (0.5f, 0.5f, (float) w - 1.0f, (float) h - 1.0f, 5.0f, 1.4f);
    }

    // ---------- sliders ----------
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float, juce::Slider& s) override
    {
        if (s.getProperties().contains ("chromaKnob")) { const bool darkK = s.getProperties().contains ("alchemy"); Theme::drawChromaKnob (g, juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h), pos, s.isEnabled(), darkK ? juce::Colour (0xff4aa3df) : juce::Colour (0xffe8694a), darkK); return; }
        if (s.getProperties().contains ("logicFxKnob")) { Theme::drawLogicFxKnob (g, juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h), pos, s.isEnabled()); return; }
        if (s.getProperties().contains ("logicKnob")) { Theme::drawLogicPanKnob (g, juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h), pos); return; }
        const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0 && std::abs (s.getMinimum() + s.getMaximum()) < 1.0e-6;
        Theme::drawKnob (g, juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h), pos, s.findColour (juce::Slider::thumbColourId), bipolar, s.isEnabled());
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float mn, float mx, juce::Slider::SliderStyle style, juce::Slider& s) override
    {
        if (style == juce::Slider::LinearVertical)
        {
            if (s.getProperties().contains ("logicFader")) return;          // the channel strip paints its own fader
            Theme::drawFader (g, (float) x + (float) w / 2, (float) y, (float) (y + h), pos, juce::jmin (24.0f, (float) w - 2.0f), 36.0f);
            return;
        }
        if (style == juce::Slider::LinearHorizontal && s.getProperties().contains ("panelSlider"))
        {
            const float cy = (float) y + (float) h * 0.5f;
            g.setColour (juce::Colour (0xff4b4b4b)); g.fillRoundedRectangle ((float) x, cy - 2.5f, (float) w, 5.0f, 2.5f);
            g.setColour (juce::Colour (0xff8c8c8c)); g.fillEllipse (pos - 10.0f, cy - 10.0f, 20.0f, 20.0f);
            return;
        }
        if (style == juce::Slider::LinearHorizontal && s.getProperties().contains ("zoomSlider"))      // Logic Pro 13: a thin dark track and a plain light knob, no fill
        {
            const float cy = (float) y + (float) h / 2;
            g.setColour (juce::Colour (0xff3d3d3d)); g.fillRoundedRectangle ((float) x + 2.0f, cy - 1.5f, (float) w - 4.0f, 3.0f, 1.5f);
            g.setColour (juce::Colour (0xffe6e6e6)); g.fillEllipse (pos - 7.0f, cy - 7.0f, 14.0f, 14.0f);
            return;
        }
        if (style == juce::Slider::LinearHorizontal)
        {
            const float cy = (float) y + (float) h / 2;
            juce::Rectangle<float> slot ((float) x + 2.0f, cy - 1.5f, (float) w - 4.0f, 3.0f);
            g.setColour (juce::Colours::white.withAlpha (0.14f)); g.fillRoundedRectangle (slot, 1.5f);
            g.setColour (s.isEnabled() ? s.findColour (juce::Slider::trackColourId) : Theme::faint); g.fillRoundedRectangle (slot.withRight (pos), 1.5f);
            juce::Rectangle<float> knob (pos - 5.5f, cy - 5.5f, 11.0f, 11.0f);
            g.setColour (juce::Colours::black.withAlpha (0.4f)); g.fillEllipse (knob.translated (0.0f, 1.0f));
            g.setColour (juce::Colour (0xfff2f2f5)); g.fillEllipse (knob);
            return;
        }
        if (style == juce::Slider::LinearBar)
        {
            if (s.isMouseOver (true)) { g.setColour (juce::Colours::white.withAlpha (0.08f)); g.fillRoundedRectangle (juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h), 5.0f); }
            return;
        }
        LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, mn, mx, style, s);
    }
    int getSliderThumbRadius (juce::Slider& s) override { return s.getSliderStyle() == juce::Slider::LinearVertical ? 18 : 6; }
    juce::Font getLabelFont (juce::Label& l) override { if (dynamic_cast<juce::ComboBox*> (l.getParentComponent()) != nullptr) return Theme::font (14.5f); return Theme::label(); }

    // ---------- scroll bars (thin, quiet) ----------
    int getDefaultScrollbarWidth() override { return 11; }
    int getTabButtonBestWidth (juce::TabBarButton& b, int depth) override { return (int) juce::GlyphArrangement::getStringWidth (Theme::font (12.5f, true), b.getButtonText()) + 36 + 0 * depth; }
    void drawTabAreaBehindFrontButton (juce::TabbedButtonBar& bar, juce::Graphics& g, int w, int h) override
    {
        juce::ignoreUnused (bar);
        g.setColour (Theme::line); g.fillRect (0, h - 1, w, 1);
    }
    void drawTabButton (juce::TabBarButton& b, juce::Graphics& g, bool over, bool down) override
    {
        juce::ignoreUnused (down);
        auto r = b.getActiveArea();
        const bool front = b.isFrontTab();
        if (front) { g.setColour (Theme::accent.withAlpha (0.28f)); g.fillRoundedRectangle (r.toFloat().reduced (4.0f, 4.0f), 5.0f); }
        else if (over) { g.setColour (Theme::fillSoft()); g.fillRoundedRectangle (r.toFloat().reduced (4.0f, 4.0f), 5.0f); }
        g.setColour (front ? Theme::text : Theme::dim); g.setFont (Theme::font (12.5f, front));
        g.drawText (b.getButtonText(), r, juce::Justification::centred);
    }
    void drawTableHeaderColumn (juce::Graphics& g, juce::TableHeaderComponent& h, const juce::String& name, int id, int w, int ht, bool over, bool down, int flags) override
    {
        g.setColour (over || down ? Theme::raised : Theme::panel2); g.fillRect (0, 0, w, ht);
        g.setColour (Theme::line); g.fillRect (w - 1, 0, 1, ht); g.fillRect (0, ht - 1, w, 1);
        g.setColour (Theme::dim); g.setFont (Theme::font (11.0f, true));
        g.drawText (name, 8, 0, w - 24, ht, juce::Justification::centredLeft, true);
        if ((flags & (juce::TableHeaderComponent::sortedForwards | juce::TableHeaderComponent::sortedBackwards)) != 0)
        {
            juce::Path p; const bool fwd = (flags & juce::TableHeaderComponent::sortedForwards) != 0; const float cx = (float) w - 12.0f, cy = (float) ht * 0.5f;
            if (fwd) p.addTriangle (cx - 4, cy + 2, cx + 4, cy + 2, cx, cy - 3); else p.addTriangle (cx - 4, cy - 2, cx + 4, cy - 2, cx, cy + 3);
            g.setColour (Theme::dim); g.fillPath (p);
        }
        juce::ignoreUnused (h, id);
    }
    void drawScrollbar (juce::Graphics& g, juce::ScrollBar& sb, int x, int y, int w, int h, bool vertical, int thumbStart, int thumbSize, bool over, bool down) override
    {
        juce::ignoreUnused (x, y, w, h);
        if (thumbSize <= 0) return;
        auto thumb = vertical ? juce::Rectangle<float> ((float) sb.getWidth() - 7.0f, (float) thumbStart + 1.0f, 5.0f, (float) thumbSize - 2.0f)
                              : juce::Rectangle<float> ((float) thumbStart + 1.0f, (float) sb.getHeight() - 7.0f, (float) thumbSize - 2.0f, 5.0f);
        g.setColour (juce::Colours::white.withAlpha (down ? 0.50f : over ? 0.40f : 0.24f));
        g.fillRoundedRectangle (thumb, 2.5f);
    }

    // ---------- tooltips and alerts ----------
    void drawTooltip (juce::Graphics& g, const juce::String& text, int w, int h) override
    {
        auto r = juce::Rectangle<float> (0.5f, 0.5f, (float) w - 1.0f, (float) h - 1.0f);
        g.setColour (juce::Colour (0xf0303034)); g.fillRoundedRectangle (r, 5.0f);
        g.setColour (Theme::hairline()); g.drawRoundedRectangle (r, 5.0f, 0.8f);
        g.setColour (Theme::text); g.setFont (Theme::label());
        g.drawFittedText (text, 8, 3, w - 16, h - 6, juce::Justification::centredLeft, 3);
    }
    juce::Rectangle<int> getTooltipBounds (const juce::String& tip, juce::Point<int> pos, juce::Rectangle<int> parent) override
    {
        const float tw = juce::GlyphArrangement::getStringWidth (Theme::label(), tip);
        const int w = juce::jmin (320, (int) std::ceil (tw) + 20);
        const int lines = 1 + (int) (tw / 300.0f);
        const int h = 8 + lines * 15;
        return juce::Rectangle<int> (pos.x > parent.getCentreX() ? pos.x - w - 6 : pos.x + 14, pos.y + 18, w, h).constrainedWithin (parent);
    }
    juce::Font getAlertWindowTitleFont() override { return Theme::font (14.0f, true); }
    juce::Font getAlertWindowMessageFont() override { return Theme::font (12.0f); }
    juce::Font getAlertWindowFont() override { return Theme::font (12.0f); }
    void drawAlertBox (juce::Graphics& g, juce::AlertWindow& a, const juce::Rectangle<int>& textArea, juce::TextLayout& layout) override
    {
        g.setColour (a.findColour (juce::AlertWindow::backgroundColourId)); g.fillAll();
        g.setColour (Theme::hairline()); g.drawRect (a.getLocalBounds(), 1);
        g.setColour (a.findColour (juce::AlertWindow::textColourId));
        layout.draw (g, textArea.toFloat());
    }
    int getAlertWindowButtonHeight() override { return 26; }
};

// ======================================================================================================================
/** A drawn transport/toolbar button: a quiet vector glyph that lights up when its function is on. */
#if JUCE_MAC
bool overdubRenderSymbol (const char* name, int px, float pointSize, float weight, const float* rgba, unsigned char* out);
#endif
namespace Theme
{
    /** An SF Symbol (macOS's own icon set) as an image, cached; an empty image if it is not available (other platforms, unknown name). */
    inline juce::Image symbol (const juce::String& name, int px, juce::Colour c, float weight = 0.23f)
    {
        static std::map<juce::String, juce::Image> cache;
        const juce::String key = name + "|" + juce::String (px) + "|" + juce::String::toHexString ((int) c.getARGB()) + "|" + juce::String (weight, 2);
        if (auto it = cache.find (key); it != cache.end()) return it->second;
        juce::Image img;
       #if JUCE_MAC
        juce::Image tmp (juce::Image::ARGB, px, px, true);
        juce::Image::BitmapData bd (tmp, juce::Image::BitmapData::writeOnly);
        const float rgba[4] = { c.getFloatRed(), c.getFloatGreen(), c.getFloatBlue(), c.getFloatAlpha() };
        std::vector<unsigned char> buf ((size_t) px * (size_t) px * 4, 0);
        if (overdubRenderSymbol (name.toRawUTF8(), px, (float) px * 0.62f, weight, rgba, buf.data()))
        {
            for (int y = 0; y < px; ++y) std::memcpy (bd.getLinePointer (y), buf.data() + (size_t) y * (size_t) px * 4, (size_t) px * 4);
            img = tmp;
        }
       #else
        juce::ignoreUnused (name, px, c, weight);
       #endif
        cache[key] = img;
        return img;
    }
    /** Draws a symbol centred in a rectangle, sized for the screen it is on. Returns false if there is no such symbol. */
    inline bool drawSymbol (juce::Graphics& g, const juce::String& name, juce::Rectangle<float> r, juce::Colour c, float weight = 0.23f)
    {
        const float scale = juce::jmax (1.0f, (float) g.getInternalContext().getPhysicalPixelScaleFactor());
        const int px = juce::jmax (8, (int) std::ceil (juce::jmin (r.getWidth(), r.getHeight()) * scale));
        auto img = symbol (name, px, c, weight);
        if (! img.isValid()) return false;
        g.setOpacity (1.0f);                                  // an image is drawn with the opacity of the current colour; the symbol already carries its own
        g.drawImage (img, r.withSizeKeepingCentre (juce::jmin (r.getWidth(), r.getHeight()), juce::jmin (r.getWidth(), r.getHeight())), juce::RectanglePlacement::centred);
        return true;
    }
}

class IconButton : public juce::Component, public juce::SettableTooltipClient
{
public:
    enum Kind { Play, Stop, Record, Home, Cycle, Metronome, Text, Pause, Undo, Redo, Screens, Fullscreen, Library, Inspector, Editor, Mixer, Plus, Automation, Help, Import, Smart, Capture, Replace, ClearBox, Tuner, SoloBox, ListEd, NotePad, Loops, Browsers, Flex };
    IconButton (Kind k, juce::String label = {}) : kind (k), text (std::move (label)) { Theme::noFocus (*this); }
    std::function<void()> onClick;
    juce::Colour onColour = Theme::accent;
    void setOn (bool b) { if (on != b) { on = b; repaint(); } }
    juce::Colour inkBase = Theme::text;     // glyph colour at rest (dark on the light control bar)
    bool barStyle = false;                 // on the light control bar: a toggled button is a dark rounded square with a white glyph
    bool glassBackground = false;          // draws the button as a capsule of its own (toolbar buttons that stand alone)
    void setEnabledLook (bool e) { if (enabledLook != e) { enabledLook = e; repaint(); } }
    bool isOn() const { return on; }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        if (barStyle)
        {
            const bool tog = kind != Play && kind != Stop && kind != Record && kind != Capture && kind != Replace && kind != Cycle && kind != Metronome && kind != Text;
            const bool purple = kind == Metronome || kind == Text;
            if (purple) { g.setColour (on ? juce::Colour (0xff7230b5) : juce::Colour (0xff7230b5).withAlpha (0.6f)); g.fillEllipse (r.withSizeKeepingCentre (juce::jmin (r.getWidth(), r.getHeight()) - 3.0f, juce::jmin (r.getWidth(), r.getHeight()) - 3.0f)); }
            else if (on && tog) { g.setColour (juce::Colour (0xff5b5b5b)); g.fillRoundedRectangle (r, 5.0f); }
            else if (on && kind == Cycle) { g.setColour (juce::Colour (0xff958128)); g.fillRoundedRectangle (r.reduced (3.0f, 0.0f), 9.0f); }
            else if (down) { g.setColour (juce::Colours::black.withAlpha (0.12f)); g.fillRoundedRectangle (r, 5.0f); }
            const float a = enabledLook ? 1.0f : 0.4f;
            juce::Colour ink = purple ? juce::Colours::white.withAlpha (a) : (on && (tog || kind == Cycle)) ? juce::Colours::white : inkBase.withAlpha (0.95f * a);
            const float side = juce::jmin (r.getWidth(), r.getHeight()) * 0.74f;
            auto box = r.withSizeKeepingCentre (side, side);
            if (kind == Text) { g.setColour (ink); g.setFont (Theme::font (12.0f)); g.drawText (text, r.toNearestInt(), juce::Justification::centred); return; }
            if (kind == Record) { g.setColour (juce::Colour (0xffc9382d).withAlpha (on ? 1.0f : 0.95f)); g.fillEllipse (r.withSizeKeepingCentre (side * 0.92f, side * 0.92f)); if (on) { g.setColour (juce::Colours::white.withAlpha (0.8f)); g.drawEllipse (r.withSizeKeepingCentre (side * 0.92f + 4.0f, side * 0.92f + 4.0f), 1.2f); } return; }
            if (kind == Capture)
            {
                auto c = r.withSizeKeepingCentre (side, side); g.setColour (juce::Colour (0xffc9382d));
                juce::Path ring; ring.addEllipse (c.reduced (1.0f)); juce::Path dashed; juce::PathStrokeType (1.6f).createDashedStroke (dashed, ring, std::array<float, 2> { 3.0f, 2.4f }.data(), 2); g.fillPath (dashed);
                g.fillEllipse (c.withSizeKeepingCentre (side * 0.38f, side * 0.38f)); return;
            }
            if (kind == Replace) { auto c = r.withSizeKeepingCentre (side, side); g.setColour (juce::Colour (0xffc9382d).withAlpha (0.35f)); g.fillRoundedRectangle (c, 3.0f); g.setColour (juce::Colour (0xffc9382d).withAlpha (0.7f)); g.fillEllipse (c.withSizeKeepingCentre (side * 0.34f, side * 0.34f)); return; }
            static const char* const bn[] = { "play.fill", "stop.fill", "circle.fill", "backward.end.fill", "repeat", "metronome", "", "pause.fill", "arrow.uturn.backward", "arrow.uturn.forward",
                                              "square.grid.2x2.fill", "arrow.up.left.and.arrow.down.right", "books.vertical", "info.circle", "pianokeys", "slider.vertical.3", "plus", "waveform.path.ecg",
                                              "questionmark.circle", "tray.and.arrow.down", "dial.medium", "", "", "xmark.square", "tuningfork", "s.square", "list.bullet", "note.text", "livephoto", "folder", "arrow.triangle.merge" };
            const char* sym = kind == Library ? "photo.on.rectangle.angled" : kind == Inspector ? "switch.2" : kind == Editor ? "pencil" : kind == Mixer ? "slider.vertical.3" : kind == Metronome ? "metronome" : bn[(int) kind];
            if (kind == Play || kind == Stop) { const float sd = side * 0.86f; if (Theme::drawSymbol (g, bn[(int) kind], r.withSizeKeepingCentre (sd, sd), ink, 0.3f)) return; }
            if (Theme::drawSymbol (g, sym, box, ink, 0.3f)) return;
        }
        if (glassBackground) { Theme::drawGlass (g, r, 7.0f, over); if (on) { g.setColour (Theme::accent.withAlpha (0.85f)); g.fillRoundedRectangle (r.reduced (1.0f), 6.0f); } }
        else if (on) { g.setColour (kind == Record ? Theme::rec.withAlpha (0.95f) : kind == Play ? Theme::play : kind == Cycle ? Theme::cycle.withAlpha (0.22f) : Theme::fillOn()); g.fillRoundedRectangle (r, 5.0f); }
        else if (down) { g.setColour (juce::Colours::white.withAlpha (0.16f)); g.fillRoundedRectangle (r, 5.0f); }
        else if (over && enabledLook) { g.setColour (Theme::fillSoft()); g.fillRoundedRectangle (r, 5.0f); }
        const float a = enabledLook ? 1.0f : 0.32f;
        juce::Colour ink = inkBase.withAlpha (0.82f * a);
        if (on) ink = (kind == Cycle) ? Theme::cycle : kind == Play ? juce::Colours::white : kind == Metronome ? Theme::accent : kind == Record ? juce::Colours::white : onColour == Theme::accent ? juce::Colours::white : onColour;
        else if (kind == Record) ink = Theme::rec.withAlpha (a);
        g.setColour (ink);
        if (kind != Text)
        {
            static const char* const names[] = { "play.fill", "stop.fill", "circle.fill", "backward.end.fill", "repeat", "metronome", "", "pause.fill", "arrow.uturn.backward", "arrow.uturn.forward",
                                                 "square.grid.2x2.fill", "arrow.up.left.and.arrow.down.right", "books.vertical", "info.circle", "pianokeys", "slider.vertical.3", "plus", "waveform.path.ecg",
                                                 "questionmark.circle", "tray.and.arrow.down", "dial.medium", "", "", "xmark.square", "tuningfork", "s.square", "list.bullet", "note.text", "livephoto", "folder" };
            const float side = juce::jmin (r.getWidth(), r.getHeight()) * (kind == Record ? 0.56f : kind == Play || kind == Stop || kind == Pause ? 0.58f : 0.66f);
            if (Theme::drawSymbol (g, names[(int) kind], r.withSizeKeepingCentre (side, side), ink, kind == Plus ? 0.4f : 0.3f)) return;
        }
        auto c = r.getCentre();
        const float s = juce::jmin (r.getWidth(), r.getHeight()) / 26.0f;       // glyphs are drawn for a 26-point button
        auto toLocal = [&] { g.saveState(); g.addTransform (juce::AffineTransform::scale (s).translated (c.x, c.y)); };
        juce::Path p;
        switch (kind)
        {
            case Play:   p.addTriangle (-4.0f, -6.0f, -4.0f, 6.0f, 6.5f, 0.0f); break;
            case Stop:   p.addRoundedRectangle (-5.0f, -5.0f, 10.0f, 10.0f, 1.6f); break;
            case Record: p.addEllipse (-5.5f, -5.5f, 11.0f, 11.0f); break;
            case Pause:  p.addRoundedRectangle (-5.0f, -5.5f, 3.4f, 11.0f, 1.0f); p.addRoundedRectangle (1.6f, -5.5f, 3.4f, 11.0f, 1.0f); break;
            case Home:   p.addRoundedRectangle (-6.5f, -5.5f, 2.2f, 11.0f, 1.0f); p.addTriangle (6.5f, -5.5f, 6.5f, 5.5f, -3.0f, 0.0f); break;
            case Cycle:
            {
                juce::Path loop; loop.addRoundedRectangle (-7.0f, -4.0f, 14.0f, 8.0f, 4.0f);
                toLocal(); g.strokePath (loop, juce::PathStrokeType (1.6f)); g.restoreState();
                p.addTriangle (0.5f, -7.0f, 0.5f, -1.0f, 4.5f, -4.0f);
                break;
            }
            case Metronome:
            {
                juce::Path body; body.startNewSubPath (-5.5f, 6.5f); body.lineTo (-2.2f, -6.0f); body.lineTo (2.2f, -6.0f); body.lineTo (5.5f, 6.5f); body.closeSubPath();
                toLocal(); g.strokePath (body, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved)); g.drawLine (0.0f, 4.0f, 4.0f, -4.0f, 1.5f); g.restoreState();
                break;
            }
            case Undo: case Redo:
            {
                const float d = kind == Undo ? 1.0f : -1.0f;
                juce::Path arc; arc.startNewSubPath (d * 5.5f, 3.5f); arc.cubicTo (d * 5.5f, -3.0f, d * -2.0f, -4.5f, d * -4.0f, -1.0f);
                juce::Path head; head.startNewSubPath (d * -1.0f, -4.5f); head.lineTo (d * -4.5f, -1.0f); head.lineTo (d * -0.5f, 1.6f);
                g.saveState(); g.addTransform (juce::AffineTransform::scale (s).translated (c.x, c.y + 1.0f));
                g.strokePath (arc, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); g.strokePath (head, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); g.restoreState();
                break;
            }
            case Screens:
                for (int i = 0; i < 2; ++i) for (int j = 0; j < 2; ++j) p.addRoundedRectangle (-6.5f + i * 7.2f, -6.5f + j * 7.2f, 5.8f, 5.8f, 1.3f);
                break;
            case Fullscreen:
            {
                juce::Path a1, a2; a1.startNewSubPath (-6.5f, -2.0f); a1.lineTo (-6.5f, -6.5f); a1.lineTo (-2.0f, -6.5f); a1.startNewSubPath (6.5f, 2.0f); a1.lineTo (6.5f, 6.5f); a1.lineTo (2.0f, 6.5f);
                a2.startNewSubPath (6.5f, -2.0f); a2.lineTo (6.5f, -6.5f); a2.lineTo (2.0f, -6.5f); a2.startNewSubPath (-6.5f, 2.0f); a2.lineTo (-6.5f, 6.5f); a2.lineTo (-2.0f, 6.5f);
                toLocal(); g.strokePath (a1, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); g.strokePath (a2, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); g.restoreState();
                break;
            }
            case Library:
            {
                juce::Path o; o.addRoundedRectangle (-7.5f, -6.0f, 15.0f, 12.0f, 2.2f); juce::Path l; l.startNewSubPath (-2.5f, -6.0f); l.lineTo (-2.5f, 6.0f);
                toLocal(); g.strokePath (o, juce::PathStrokeType (1.4f)); g.strokePath (l, juce::PathStrokeType (1.4f)); g.restoreState();
                p.addRectangle (-6.0f, -3.5f, 2.2f, 1.2f); p.addRectangle (-6.0f, -1.0f, 2.2f, 1.2f); p.addRectangle (-6.0f, 1.5f, 2.2f, 1.2f);
                break;
            }
            case Inspector:
            {
                juce::Path o; o.addRoundedRectangle (-7.5f, -6.0f, 15.0f, 12.0f, 2.2f); juce::Path l; l.startNewSubPath (-7.5f, -2.0f); l.lineTo (7.5f, -2.0f);
                toLocal(); g.strokePath (o, juce::PathStrokeType (1.4f)); g.strokePath (l, juce::PathStrokeType (1.4f)); g.restoreState();
                p.addRectangle (-5.0f, 0.5f, 6.0f, 1.3f); p.addRectangle (-5.0f, 3.0f, 9.0f, 1.3f);
                break;
            }
            case Editor:
            {
                juce::Path o; o.addRoundedRectangle (-7.5f, -6.0f, 15.0f, 12.0f, 2.2f);
                toLocal(); g.strokePath (o, juce::PathStrokeType (1.4f)); g.restoreState();
                p.addRoundedRectangle (-5.0f, -3.5f, 5.0f, 2.0f, 0.8f); p.addRoundedRectangle (-1.0f, -0.5f, 6.0f, 2.0f, 0.8f); p.addRoundedRectangle (-4.0f, 2.5f, 4.0f, 2.0f, 0.8f);
                break;
            }
            case Mixer:
                for (int i = 0; i < 3; ++i) { const float x = -5.5f + i * 5.5f; p.addRoundedRectangle (x - 0.7f, -6.5f, 1.4f, 13.0f, 0.7f); p.addRoundedRectangle (x - 2.2f, -3.0f + (i == 1 ? 3.5f : (i == 2 ? -1.5f : 0.0f)), 4.4f, 2.8f, 1.2f); }
                break;
            case Plus: p.addRectangle (-6.0f, -0.8f, 12.0f, 1.6f); p.addRectangle (-0.8f, -6.0f, 1.6f, 12.0f); break;
            case Automation:
            {
                juce::Path curve; curve.startNewSubPath (-6.5f, 4.0f); curve.cubicTo (-2.0f, 4.0f, -1.0f, -4.0f, 4.0f, -4.0f); curve.lineTo (6.5f, -4.0f);
                toLocal(); g.strokePath (curve, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); g.restoreState();
                p.addEllipse (-8.0f, 2.2f, 3.6f, 3.6f); p.addEllipse (2.2f, -5.8f, 3.6f, 3.6f);
                break;
            }
            case Text:
                g.setFont (Theme::font (10.5f, true));
                g.drawText (text, getLocalBounds(), juce::Justification::centred);
                break;
        }
        g.fillPath (p, juce::AffineTransform::scale (s).translated (c.x, c.y));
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

/** A glass capsule holding a row of menu names with chevrons (Edit, Functions, View ...). Clicking a name reports its index and its screen area. */
class MenuCapsule : public juce::Component
{
public:
    juce::StringArray labels;
    std::function<void (int, juce::Rectangle<int>)> onPick;
    int widthFor() const
    {
        int w = 0;
        for (auto& l : labels) w += (int) juce::GlyphArrangement::getStringWidth (Theme::font (13.0f), l) + 40;
        return w;
    }
    void paint (juce::Graphics& g) override
    {
        Theme::drawGlass (g, getLocalBounds().toFloat(), 7.0f);
        int x = 0;
        for (int i = 0; i < labels.size(); ++i)
        {
            const int w = (int) juce::GlyphArrangement::getStringWidth (Theme::font (13.0f), labels[i]) + 40;
            juce::Rectangle<int> c (x, 0, w, getHeight());
            if (i > 0) { g.setColour (juce::Colours::white.withAlpha (0.10f)); g.fillRect (x, 4, 1, getHeight() - 8); }
            if (hover == i) { g.setColour (Theme::fillSoft()); g.fillRoundedRectangle (c.toFloat().reduced (2.0f), 5.0f); }
            g.setColour (Theme::text); g.setFont (Theme::font (13.0f));
            g.drawText (labels[i], c.withTrimmedLeft (10).withTrimmedRight (20), juce::Justification::centredLeft);
            juce::Path p; const float cx = (float) c.getRight() - 12.0f, cy = (float) c.getCentreY();
            p.startNewSubPath (cx - 3.5f, cy - 1.5f); p.lineTo (cx, cy + 2.0f); p.lineTo (cx + 3.5f, cy - 1.5f);
            g.setColour (Theme::dim); g.strokePath (p, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            x += w;
        }
    }
    void mouseMove (const juce::MouseEvent& e) override { const int h = at (e.x); if (h != hover) { hover = h; repaint(); } }
    void mouseExit (const juce::MouseEvent&) override { hover = -1; repaint(); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const int i = at (e.x);
        if (i < 0 || ! onPick) return;
        int x = 0; for (int k = 0; k < i; ++k) x += (int) juce::GlyphArrangement::getStringWidth (Theme::font (13.0f), labels[k]) + 40;
        const int w = (int) juce::GlyphArrangement::getStringWidth (Theme::font (13.0f), labels[i]) + 40;
        onPick (i, localAreaToGlobal (juce::Rectangle<int> (x, 0, w, getHeight())));
    }
private:
    int hover = -1;
    int at (int px) const
    {
        int x = 0;
        for (int i = 0; i < labels.size(); ++i) { x += (int) juce::GlyphArrangement::getStringWidth (Theme::font (13.0f), labels[i]) + 40; if (px < x) return i; }
        return -1;
    }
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
        if (over || dragging) { g.setColour (Theme::accent.withAlpha (0.9f)); if (vertical) g.fillRect (getWidth() / 2 - 1, 0, 2, getHeight()); else g.fillRect (0, getHeight() / 2 - 1, getWidth(), 2); }
        else { g.setColour (Theme::line); if (vertical) g.fillRect (getWidth() / 2, 0, 1, getHeight()); else g.fillRect (0, getHeight() / 2, getWidth(), 1); }
    }
    void mouseEnter (const juce::MouseEvent&) override { over = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { over = false; repaint(); }
    void mouseDown (const juce::MouseEvent& e) override { dragging = true; last = vertical ? e.getScreenX() : e.getScreenY(); repaint(); }
    void mouseDrag (const juce::MouseEvent& e) override { const int now = vertical ? e.getScreenX() : e.getScreenY(); if (onDrag && now != last) onDrag (now - last); last = now; }
    void mouseUp (const juce::MouseEvent&) override { dragging = false; repaint(); if (onDone) onDone(); }
private:
    bool vertical, over = false, dragging = false; int last = 0;
};

/** The arrangement tools as a row of small vector icons in one rounded group (pointer, scissors, glue, eraser, mute, pencil, slip) plus a ripple switch. */
class ToolStrip : public juce::Component, public juce::SettableTooltipClient
{
public:
    static constexpr int numTools = 7;
    std::function<void (int)> onTool;
    std::function<void (bool)> onRipple;
    int tool = 0; bool ripple = false;
    void setTool (int t) { if (tool != t) { tool = t; repaint(); } }
    void setRipple (bool r) { if (ripple != r) { ripple = r; repaint(); } }
    static int widthFor() { return 90; }
    int altTool = 5;                                              // the tool under Command-click (shown in the second half); chosen from its own menu

    /** Logic's tool pair: two joined popups, the left-click tool and the command-click tool, each a glyph and a chevron. */
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        r = r.withSizeKeepingCentre (r.getWidth(), 23.0f);
        Theme::drawGlass (g, r, 5.0f);
        auto left = r.withWidth (r.getWidth() * 0.5f), right = r.withLeft (left.getRight());
        g.setColour (juce::Colours::black.withAlpha (0.4f)); g.fillRect (left.getRight() - 0.4f, r.getY() + 3.0f, 0.8f, r.getHeight() - 6.0f);
        static const char* const sym[] = { "cursorarrow", "scissors", "link", "eraser", "speaker.slash", "pencil", "arrow.left.and.right" };
        auto seg = [&] (juce::Rectangle<float> c, int t, bool h)
        {
            if (h) { g.setColour (juce::Colours::white.withAlpha (0.06f)); g.fillRoundedRectangle (c.reduced (1.0f), 4.0f); }
            const auto ink = Theme::text.withAlpha (0.9f);
            if (! Theme::drawSymbol (g, sym[juce::jlimit (0, 6, t)], juce::Rectangle<float> (c.getX() + 7.0f, c.getCentreY() - 8.0f, 16.0f, 16.0f), ink, 0.3f)) glyph (g, t, { c.getX() + 15.0f, c.getCentreY() }, ink);
            juce::Path chev; const float cx = c.getRight() - 9.0f, cy = c.getCentreY();
            chev.startNewSubPath (cx - 3.0f, cy - 1.5f); chev.lineTo (cx, cy + 1.5f); chev.lineTo (cx + 3.0f, cy - 1.5f);
            g.setColour (Theme::dim); g.strokePath (chev, juce::PathStrokeType (1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };
        seg (left, tool, hover == 0); seg (right, altTool, hover == 1);
    }
    void mouseMove (const juce::MouseEvent& e) override { const int h = cellAt (e.x); if (h != hover) { hover = h; setTooltip (h == 0 ? "Left-click tool" : h == 1 ? "Command-click tool" : juce::String()); repaint(); } }
    void mouseExit (const juce::MouseEvent&) override { hover = -1; repaint(); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const int c = cellAt (e.x); if (c < 0) return;
        static const char* const names[] = { "Pointer", "Scissors", "Glue", "Eraser", "Mute", "Pencil", "Slip" };
        juce::PopupMenu m;
        for (int i = 0; i < numTools; ++i) m.addItem (1 + i, names[i], true, i == (c == 0 ? tool : altTool));
        if (c == 0) { m.addSeparator(); m.addItem (20, "Ripple Edit", true, ripple); }
        NativeMenu::show (m, juce::PopupMenu::Options().withTargetComponent (this), [this, c] (int res)
        {
            if (res >= 1 && res <= numTools) { if (c == 0) { tool = res - 1; if (onTool) onTool (tool); } else altTool = res - 1; repaint(); }
            else if (res == 20) { ripple = ! ripple; repaint(); if (onRipple) onRipple (ripple); }
        });
    }
private:
    int hover = -1;
    int cellAt (int x) const { return x < 0 || x >= getWidth() ? -1 : (x < getWidth() / 2 ? 0 : 1); }
    static juce::String tip (int i)
    {
        static const char* t[] = { "Pointer: select, move and resize regions", "Scissors: click a region to cut it there", "Glue: click a MIDI region to join it to the next one", "Eraser: click a region to delete it",
                                   "Mute: click a region to mute or unmute it", "Pencil: click an empty place on a software instrument track to draw a region", "Slip: drag inside a region to move its contents without moving the region",
                                   "Ripple edit: deleting or shortening a region pulls the regions after it on the same track" };
        return t[juce::jlimit (0, 7, i)];
    }
    static void glyph (juce::Graphics& g, int i, juce::Point<float> c, juce::Colour ink)
    {
        g.setColour (ink);
        juce::Path p; auto st = [&] (float w = 1.3f) { g.strokePath (p, juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), juce::AffineTransform::translation (c.x, c.y)); };
        switch (i)
        {
            case 0: p.startNewSubPath (-3.5f, -6.0f); p.lineTo (-3.5f, 5.0f); p.lineTo (-0.8f, 2.4f); p.lineTo (1.3f, 6.8f); p.lineTo (3.2f, 5.9f); p.lineTo (1.2f, 1.6f); p.lineTo (4.8f, 1.6f); p.closeSubPath(); g.fillPath (p, juce::AffineTransform::translation (c.x, c.y)); break;
            case 1: p.startNewSubPath (-3.0f, 3.0f); p.lineTo (3.5f, -6.5f); p.startNewSubPath (3.0f, 3.0f); p.lineTo (-3.5f, -6.5f); p.addEllipse (-5.2f, 2.2f, 4.2f, 4.2f); p.addEllipse (1.0f, 2.2f, 4.2f, 4.2f); st(); break;
            case 2: p.addRoundedRectangle (-7.0f, -3.2f, 8.5f, 6.4f, 3.0f); p.addRoundedRectangle (-1.5f, -3.2f, 8.5f, 6.4f, 3.0f); st(); break;
            case 3: p.startNewSubPath (-6.0f, 2.5f); p.lineTo (-0.5f, -5.0f); p.lineTo (5.5f, -1.0f); p.lineTo (0.5f, 5.5f); p.closeSubPath(); p.startNewSubPath (-3.0f, -1.6f); p.lineTo (2.4f, 2.4f); st(); break;
            case 4: p.startNewSubPath (-6.0f, -2.0f); p.lineTo (-3.0f, -2.0f); p.lineTo (0.5f, -5.0f); p.lineTo (0.5f, 5.0f); p.lineTo (-3.0f, 2.0f); p.lineTo (-6.0f, 2.0f); p.closeSubPath(); p.startNewSubPath (3.0f, -3.0f); p.lineTo (7.0f, 3.0f); p.startNewSubPath (7.0f, -3.0f); p.lineTo (3.0f, 3.0f); st(); break;
            case 5: p.startNewSubPath (-5.5f, 6.0f); p.lineTo (-4.8f, 2.4f); p.lineTo (3.0f, -5.4f); p.lineTo (6.0f, -2.4f); p.lineTo (-1.8f, 5.4f); p.closeSubPath(); p.startNewSubPath (1.2f, -3.2f); p.lineTo (4.2f, -0.2f); st(); break;
            default: p.startNewSubPath (-7.0f, 0.0f); p.lineTo (7.0f, 0.0f); p.startNewSubPath (-4.0f, -3.0f); p.lineTo (-7.0f, 0.0f); p.lineTo (-4.0f, 3.0f); p.startNewSubPath (4.0f, -3.0f); p.lineTo (7.0f, 0.0f); p.lineTo (4.0f, 3.0f); p.addRoundedRectangle (-3.0f, -4.5f, 6.0f, 9.0f, 1.5f); st(); break;
        }
    }
};
