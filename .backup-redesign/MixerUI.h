#pragma once
#include "Accessible.h"
#include "EditorsUI.h"

// ============================================================================
// Mixer: channel strips laid out in labelled rows
// ============================================================================
namespace Mix
{
    constexpr int fxSlots = 4, sendSlots = 2, slotH = 19, stripW = 100, labelW = 84;

    struct Rows
    {
        juce::Rectangle<int> setting, eq, gr, midi, input, fx, sends, output, automation, icon, pan, db, fader, ms, ri, name, num;
        static Rows of (juce::Rectangle<int> b, bool compact)
        {
            Rows r;
            b = b.reduced (5, 5);
            r.name = b.removeFromBottom (20); b.removeFromBottom (4);
            r.ms = b.removeFromBottom (20); b.removeFromBottom (4);
            if (! compact) { r.setting = b.removeFromTop (20); b.removeFromTop (4); r.eq = b.removeFromTop (30); b.removeFromTop (2); r.gr = b.removeFromTop (6); b.removeFromTop (4); }
            r.input = b.removeFromTop (20); b.removeFromTop (4);
            r.fx = b.removeFromTop ((compact ? 3 : fxSlots) * slotH); b.removeFromTop (4);
            r.sends = b.removeFromTop ((compact ? 1 : sendSlots) * slotH); b.removeFromTop (4);
            r.output = b.removeFromTop (20); b.removeFromTop (3);
            r.automation = b.removeFromTop (18); b.removeFromTop (4);
            r.pan = b.removeFromTop (36); b.removeFromTop (2);
            r.db = b.removeFromTop (18); b.removeFromTop (4);
            r.fader = b;
            return r;
        }

        /** The strip as Logic lays it out (measured from the running app, in points): Setting, gain reduction, EQ, MIDI FX, input, a stack of 18 pt
            effect slots at a 26 pt pitch, sends, output, automation, track icon, pan, levels, the fader, R and I, mute and solo, then the name bar.
            `level` drops rows when the window is short (3 = all, 0 = fewest); `inspector` leaves out the icon, R/I and number bar. */
        static Rows ofLogic (juce::Rectangle<int> b, int level, bool inspector = false)
        {
            Rows r; const int pad = 6;
            b = b.withTrimmedTop (4);
            if (! inspector) { r.num = b.removeFromBottom (16); }
            r.name = b.removeFromBottom (24); b.removeFromBottom (5);
            auto body = b.reduced (pad, 0);
            r.ms = body.removeFromBottom (18); body.removeFromBottom (5);
            if (! inspector) { r.ri = body.removeFromBottom (16); body.removeFromBottom (2); }
            const bool iconOn = level >= 3 && ! inspector, eqOn = level >= 2, midiOn = level >= 1;
            r.setting = body.removeFromTop (18); body.removeFromTop (4);
            if (eqOn) { r.gr = body.removeFromTop (9); body.removeFromTop (4); r.eq = body.removeFromTop (29); body.removeFromTop (5); }
            if (midiOn) { r.midi = body.removeFromTop (18); body.removeFromTop (8); }
            r.input = body.removeFromTop (18); body.removeFromTop (8);
            const int sendsN = level >= 3 ? 2 : 1;
            const int fixed = sendsN * 26 + 23 + 24 + (iconOn ? 36 : 0) + 42 + 19;
            const int mid = body.getHeight() - fixed;
            const int nfx = inspector ? 2 : (mid >= 180 + 26 ? juce::jmax (1, (mid - 180) / 26) : 1);
            r.fx = body.removeFromTop (nfx * 26 - 8); body.removeFromTop (8);
            r.sends = body.removeFromTop (sendsN * 26 - 8); body.removeFromTop (8);
            r.output = body.removeFromTop (18); body.removeFromTop (5);
            r.automation = body.removeFromTop (18); body.removeFromTop (6);
            if (iconOn) { r.icon = body.removeFromTop (30); body.removeFromTop (6); }
            r.pan = body.removeFromTop (37); body.removeFromTop (5);
            r.db = body.removeFromTop (18); body.removeFromTop (1);
            r.fader = body;
            return r;
        }
        static int minHeight (int level, bool inspector = false)
        {
            for (int h = 260; h < 2400; ++h) { auto r = ofLogic ({ 0, 0, stripW, h }, level, inspector); if (r.fader.getHeight() >= 100 && r.fx.getHeight() >= 18) return h; }
            return 2400;
        }
        static int levelFor (int h, bool inspector = false) { for (int l = 3; l > 0; --l) if (minHeight (l, inspector) <= h) return l; return 0; }
    };
}

class ChannelStrip : public juce::Component
{
public:
    ChannelStrip (AppState& a, int id, bool compactLayout = false) : trackId (id), app (a), compact (compactLayout)
    {
        master = id == Engine::masterId;
        pan.setSliderStyle (juce::Slider::RotaryVerticalDrag); pan.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        pan.setRange (-1.0, 1.0); pan.setDoubleClickReturnValue (true, 0.0);
        pan.setColour (juce::Slider::thumbColourId, juce::Colour (0xffffd36b));
        fader.setSliderStyle (juce::Slider::LinearVertical); fader.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        fader.setRange (0.0, 1.0); fader.setDoubleClickReturnValue (true, Theme::gainToPos (1.0f));
        addAndMakeVisible (fader);
        fader.setTitle ("Volume"); fader.setDescription ("Channel fader"); pan.setTitle ("Pan"); pan.setDescription ("Channel pan");
        fader.onDragStart = [this] { app.begin(); if (! master) app.autoGesture (trackId, 0, true); };
        fader.onDragEnd = [this] { if (! master) app.autoGesture (trackId, 0, false); };
        fader.onValueChange = [this]
        {
            const float g = Theme::posToGain ((float) fader.getValue());
            if (master) app.song.master = g; else if (auto* t = app.song.track (trackId)) t->volume = g;
            app.changed();
        };
        if (! master)
        {
            addAndMakeVisible (pan);
            pan.onDragStart = [this] { app.begin(); app.autoGesture (trackId, 1, true); };
            pan.onDragEnd = [this] { app.autoGesture (trackId, 1, false); };
            pan.onValueChange = [this] { if (auto* t = app.song.track (trackId)) { t->pan = std::abs (pan.getValue()) < 0.03 ? 0.0f : (float) pan.getValue(); app.changed(); } };
        }
        Theme::noFocus (pan); Theme::noFocus (fader);
        update();
    }

    void update()
    {
        if (master) fader.setValue (Theme::gainToPos (app.song.master), juce::dontSendNotification);
        else if (auto* t = app.song.track (trackId))
        {
            fader.setValue (Theme::gainToPos (app.shownVolume (*t)), juce::dontSendNotification);
            pan.setValue (app.shownPan (*t), juce::dontSendNotification);
        }
        repaint();
    }

    void resized() override
    {
        if (logicMode())
        {
            rows = Mix::Rows::ofLogic (getLocalBounds(), density, inspectorStyle);
            pan.setBounds (rows.pan.withSizeKeepingCentre (36, 36));
            auto fm = rows.fader.withSizeKeepingCentre (66, rows.fader.getHeight());
            fader.setBounds (fm.removeFromLeft (30));
            fm.removeFromLeft (2);
            scaleRect = fm.removeFromLeft (18).reduced (0, 24);
            fm.removeFromLeft (3);
            meterRect = fm.removeFromLeft (13).reduced (0, 24);
            formatRect = rows.input.withWidth (24);
            return;
        }
        rows = Mix::Rows::of (getLocalBounds(), compact);
        pan.setBounds (rows.pan.withSizeKeepingCentre (36, 36));
        auto fm = rows.fader.withSizeKeepingCentre (70, rows.fader.getHeight());
        scaleRect = fm.removeFromLeft (16).reduced (0, 24);
        fader.setBounds (fm.removeFromLeft (30));
        fm.removeFromLeft (6);
        meterRect = fm.removeFromLeft (16).reduced (0, 24);
        formatRect = juce::Rectangle<int> (rows.pan.getX(), rows.pan.getCentreY() - 9, 24, 18);
    }

    void paint (juce::Graphics& g) override
    {
        if (logicMode()) { paintLogic (g); return; }
        auto full = getLocalBounds().toFloat().reduced (1.0f);
        auto* t = app.song.track (trackId);
        const bool sel = ! master && trackId == app.selTrack;
        g.setColour (master ? juce::Colour (0xff2a2926) : (sel ? Theme::panel2 : Theme::panel));
        g.fillRect (getLocalBounds());
        g.setColour (Theme::line); g.fillRect (getWidth() - 1, 0, 1, getHeight());
        if (sel) { g.setColour (Theme::accent); g.fillRect (0, 0, getWidth() - 1, 2); }
        auto* fx = app.fxList (trackId);
        if (fx == nullptr) return;

        // EQ thumbnail and gain-reduction meter
        if (! compact)
        {
            g.setColour (juce::Colour (0xff2f2f33)); g.fillRoundedRectangle (rows.setting.toFloat(), 5.0f);
            g.setColour (Theme::dim); g.setFont (Theme::font (11.0f)); g.drawText ("Setting", rows.setting, juce::Justification::centred);
            paintEq (g, fx);
        }

        // instrument / input
        if (! master && t != nullptr)
        {
            const bool inst = t->kind == Track::Instrument;
            slot (g, rows.input, inst ? TrackHeaders::soundName (*t) : (t->kind == Track::Audio ? (t->input < 0 ? juce::String ("In 1+2") : "In " + juce::String (t->input + 1)) : juce::String ("Bus")),
                  inst ? juce::Colour (0xff2f8a63) : juce::Colour (0xff3a3b40), true, Theme::text, true);
        }
        paintTail (g, t, fx);
    }

    /** The equaliser thumbnail and the gain-reduction meter. */
    template <class FxList> void paintEq (juce::Graphics& g, FxList* fx)
    {
        {
            g.setColour (juce::Colour (0xff0e0e11)); g.fillRoundedRectangle (rows.eq.toFloat(), 4.0f);
            g.setColour (Theme::fillSoft()); g.drawHorizontalLine (rows.eq.getCentreY(), (float) rows.eq.getX() + 4.0f, (float) rows.eq.getRight() - 4.0f);
            const int eqSlot = findBuiltin ("EQ");
            if (auto* eq = eqSlot >= 0 ? dynamic_cast<BuiltinFx*> (app.engine.effectProcessor (trackId, eqSlot)) : nullptr)
            {
                juce::Path p;
                auto r = rows.eq.toFloat().reduced (2.0f);
                for (int x = 0; x <= (int) r.getWidth(); x += 2)
                {
                    const double f = 20.0 * std::pow (1000.0, x / (double) r.getWidth());
                    const float y = r.getCentreY() - juce::jlimit (-18.0f, 18.0f, eq->curveDb (f)) / 18.0f * r.getHeight() * 0.5f;
                    if (x == 0) p.startNewSubPath (r.getX(), y); else p.lineTo (r.getX() + (float) x, y);
                }
                const auto eqCol = (*fx)[(size_t) eqSlot].bypass ? Theme::faint : juce::Colour (0xff6fb4ff);
                juce::Path area (p); area.lineTo (r.getRight(), r.getCentreY()); area.lineTo (r.getX(), r.getCentreY()); area.closeSubPath();
                g.setColour (eqCol.withAlpha (0.20f)); g.fillPath (area);
                g.setColour (eqCol);
                g.strokePath (p, juce::PathStrokeType (1.5f));
            }
            else
            {
                g.setColour (Theme::faint); g.setFont (Theme::font (9.5f));
                g.setFont (Theme::font (12.0f)); g.drawText ("EQ", rows.eq, juce::Justification::centred);
            }
            g.setColour (juce::Colour (0xff121318)); g.fillRoundedRectangle (rows.gr.toFloat(), 2.0f);
            float gr = 0;
            for (int i = 0; i < (int) fx->size(); ++i)
                if (auto* b = dynamic_cast<BuiltinFx*> (app.engine.effectProcessor (trackId, i))) gr = juce::jmin (gr, b->gainReductionDb.load());
            if (gr < -0.1f)
            {
                g.setColour (juce::Colour (0xffe6c14b));
                g.fillRoundedRectangle (rows.gr.toFloat().withWidth ((float) rows.gr.getWidth() * juce::jlimit (0.0f, 1.0f, -gr / 20.0f)), 2.0f);
            }
        }
    }

    template <class FxList> void paintTail (juce::Graphics& g, Track* t, FxList* fx)
    {
        // effect slots
        const int shown = numFx();
        const int hidden = hiddenEffects();
        for (int i = 0; i < shown; ++i)
        {
            auto r = fxRect (i);
            if (hidden > 0 && i == shown - 1) { slot (g, r, "+   " + juce::String (hidden) + " more", juce::Colour (0xff202023), true); continue; }
            if (i < (int) fx->size())
            {
                const bool off = (*fx)[(size_t) i].bypass;
                auto rf = r.toFloat().reduced (0.0f, 1.0f);
                g.setColour (off ? juce::Colour (0xff3a3a3e) : juce::Colour (0xff1066d8));
                g.fillRoundedRectangle (rf, 4.0f);
                // power symbol on the left: click it to bypass
                juce::Point<float> c (rf.getX() + 9.0f, rf.getCentreY());
                juce::Path pw; pw.addCentredArc (c.x, c.y + 0.5f, 3.6f, 3.6f, 0.0f, 0.75f, juce::MathConstants<float>::twoPi - 0.75f, true);
                g.setColour (off ? juce::Colour (0xff7a7d86) : juce::Colours::white.withAlpha (0.9f));
                g.strokePath (pw, juce::PathStrokeType (1.2f)); g.fillRect (c.x - 0.6f, c.y - 4.6f, 1.2f, 4.2f);
                g.setColour (off ? Theme::dim : juce::Colours::white); g.setFont (Theme::font (10.0f, ! off));
                g.drawText ((*fx)[(size_t) i].name, r.withTrimmedLeft (17).withTrimmedRight (17), juce::Justification::centred, true);
            }
            else if (i == (int) fx->size()) slot (g, r, inspectorStyle ? "Audio FX" : "+", juce::Colour (0xff202023), false);
            else { g.setColour (juce::Colour (0xff1d1d21)); g.fillRoundedRectangle (r.toFloat().reduced (0.0f, 1.0f), 4.0f); }
        }
        if (! master && t != nullptr)
        {
            // sends
            const int sendShown = numSends();
            for (int i = 0; i < sendShown; ++i)
            {
                auto r = sendRect (i);
                if (t->kind == Track::Bus) { g.setColour (juce::Colour (0xff1c1c1f)); g.fillRoundedRectangle (r.toFloat().reduced (0.0f, 1.0f), 3.0f); continue; }
                if (i < (int) t->sends.size())
                {
                    auto rf = r.toFloat().reduced (0.0f, 1.0f);
                    g.setColour (juce::Colour (0xff1d2a22)); g.fillRoundedRectangle (rf, 3.0f);
                    g.setColour (juce::Colour (0xff3d7a55));
                    g.fillRoundedRectangle (rf.withWidth (rf.getWidth() * Theme::gainToPos (t->sends[(size_t) i].level)), 3.0f);
                    g.setColour (Theme::text); g.setFont (Theme::font (10.0f, true));
                    auto* b = app.song.track (t->sends[(size_t) i].bus);
                    g.drawText (b != nullptr ? b->name : juce::String ("Bus"), r.reduced (4, 0), juce::Justification::centredLeft, true);
                }
                else if (i == (int) t->sends.size()) slot (g, r, inspectorStyle ? "Sends" : "+", juce::Colour (0xff202023), false);
                else { g.setColour (juce::Colour (0xff1c1c1f)); g.fillRoundedRectangle (r.toFloat().reduced (0.0f, 1.0f), 3.0f); }
            }
            auto* out = app.song.track (t->output);
            slot (g, rows.output, out != nullptr ? out->name : juce::String ("Stereo Out"), juce::Colour (0xff3a3b40), true, Theme::text, true);
            slot (g, rows.automation, AppState::autoModeName (t->autoMode), juce::Colour (0xff1a1a1d), true,
                  t->autoMode >= 2 ? juce::Colour (0xffff7a6b) : t->autoMode == 1 ? juce::Colour (0xff7be08f) : Theme::dim);
        }

        float gain = app.song.master; juce::String name = "Stereo Out"; juce::Colour col (0xffb04aa8);
        float pk = app.engine.masterPeakL.load(), pkR = app.engine.masterPeakR.load();
        bool stereo = true;
        if (t != nullptr)
        {
            gain = app.shownVolume (*t); name = t->name; col = Theme::track (t->colour); stereo = t->stereo;
            pk = pkR = 0; if (auto* st = app.engine.strip (trackId)) { pk = st->peak.load(); pkR = st->peakR.load(); }
        }
        holdL = juce::jmax (pk, holdL * 0.992f); holdR = juce::jmax (pkR, holdR * 0.992f);
        hold = juce::jmax (hold, pk, pkR);
        auto dbl = rows.db.withWidth (rows.db.getWidth() / 2 - 1), dbr = rows.db.withTrimmedLeft (rows.db.getWidth() / 2 + 1);
        g.setColour (Theme::lcd); g.fillRoundedRectangle (dbl.toFloat(), 3.0f); g.fillRoundedRectangle (dbr.toFloat(), 3.0f);
        g.setFont (Theme::mono (10.0f));
        g.setColour (Theme::lcdText); g.drawText (Theme::dbText (gain), dbl, juce::Justification::centred);
        if (hold > 1.0f) { g.setColour (juce::Colour (0xff7a1c1c)); g.fillRoundedRectangle (dbr.toFloat(), 3.0f); }
        g.setColour (hold > 1.0f ? juce::Colours::white : Theme::lcdDim.brighter (0.6f));
        g.drawText (hold > 0.001f ? Theme::dbText (hold) : juce::String ("-"), dbr, juce::Justification::centred);
        Theme::drawFaderScale (g, scaleRect.toFloat(), scaleRect.getHeight() > 90);
        Theme::drawChannelMeter (g, meterRect.toFloat(), pk, pkR, stereo, holdL, holdR);
        if (! master && t != nullptr)
        {
            // channel format: one ring for mono, two linked rings for stereo
            auto f = formatRect.toFloat();
            g.setColour (juce::Colour (0xff1a1a1d)); g.fillRoundedRectangle (f, 4.0f);
            g.setColour (juce::Colours::black.withAlpha (0.5f)); g.drawRoundedRectangle (f, 4.0f, 1.0f);
            g.setColour (Theme::text);
            if (t->stereo) { g.drawEllipse (f.getCentreX() - 8.0f, f.getCentreY() - 4.5f, 9.0f, 9.0f, 1.3f); g.drawEllipse (f.getCentreX() - 1.0f, f.getCentreY() - 4.5f, 9.0f, 9.0f, 1.3f); }
            else g.drawEllipse (f.getCentreX() - 4.5f, f.getCentreY() - 4.5f, 9.0f, 9.0f, 1.3f);
        }

        if (! master && t != nullptr)
        {
            square (g, muteRect(), "M", t->mute, juce::Colour (0xff4b86f0), juce::Colours::white);
            square (g, soloRect(), "S", t->solo, Theme::solo, juce::Colour (0xff1a1500));
            if (t->kind == Track::Audio) square (g, monRect(), "I", t->monitor, juce::Colour (0xffe59a3a), juce::Colour (0xff1a1500));
            if (t->kind != Track::Bus) square (g, recRect(), "R", t->arm, app.recording && t->arm ? Theme::rec : Theme::rec.darker (0.2f), juce::Colours::white);
        }
        if (inspectorStyle) { g.setColour (Theme::text); g.setFont (Theme::font (11.5f)); g.drawText (name, rows.name, juce::Justification::centred, true); return; }
        g.setColour (col); g.fillRoundedRectangle (rows.name.toFloat(), 5.0f);
        g.setColour (master ? juce::Colours::white : juce::Colour (0xff0d0e10)); g.setFont (Theme::font (10.5f, true));
        g.drawText (name, rows.name.reduced (3, 0), juce::Justification::centred, true);
    }

    static juce::Colour inkFor (juce::Colour c) { return c.getPerceivedBrightness() > 0.62f ? juce::Colour (0xff101012) : juce::Colours::white; }

    /** The strip as drawn in the mixer window: tinted with the track colour, with flat slots, as in Logic. */
    void paintLogic (juce::Graphics& g)
    {
        auto* t = app.song.track (trackId);
        auto* fx = app.fxList (trackId);
        if (fx == nullptr) return;
        const bool sel = ! master && trackId == app.selTrack;
        const juce::Colour tc = master ? juce::Colour (0xff8a8a92) : Theme::track (t != nullptr ? t->colour : 0);
        const bool insp = inspectorStyle;
        g.setColour (insp ? Theme::panel : juce::Colour (0xff17171a).interpolatedWith (tc, master ? 0.07f : 0.16f)); g.fillRect (getLocalBounds());
        if (sel && ! insp) { g.setColour (juce::Colours::white.withAlpha (0.08f)); g.fillRect (0, 0, getWidth(), rows.name.getY()); }
        g.setColour (insp ? Theme::line : juce::Colour (0xff0b0b0d)); g.fillRect (getWidth() - 1, 0, 1, getHeight());
        // the Setting button on top of every strip
        if (! rows.setting.isEmpty())
        {
            Theme::drawGlass (g, rows.setting.toFloat(), 5.0f);
            g.setColour (Theme::text); g.setFont (Theme::font (11.0f)); g.drawText ("Setting", rows.setting, juce::Justification::centred);
        }
        auto emptySlot = [&g, insp] (juce::Rectangle<int> r, const char* label = nullptr)
        {
            g.setColour (insp ? juce::Colours::white.withAlpha (0.05f) : juce::Colours::black.withAlpha (0.28f)); g.fillRoundedRectangle (r.toFloat(), 4.0f);
            if (insp && label != nullptr) { g.setColour (Theme::faint); g.setFont (Theme::font (10.5f)); g.drawText (label, r, juce::Justification::centred); }
        };

        if (! rows.eq.isEmpty()) paintEq (g, fx);

        if (! master && t != nullptr)
        {
            // MIDI FX
            if (! rows.midi.isEmpty())
            {
                const bool inst = t->kind == Track::Instrument;
                if (inst && (t->arpOn || t->chordOn))
                {
                    auto rf = rows.midi.toFloat();
                    g.setColour (juce::Colour (0xff1066d8)); g.fillRoundedRectangle (rf, 4.0f);
                    g.setColour (juce::Colours::white); g.setFont (Theme::font (10.0f, true));
                    g.drawText (t->arpOn ? "Arpeggiator" : "Chord Trigger", rows.midi, juce::Justification::centred, true);
                }
                else emptySlot (rows.midi, "MIDI FX");
            }
            // input: a ring (mono) or two linked rings (stereo) and the source
            {
                const bool inst = t->kind == Track::Instrument;
                auto rf = rows.input.toFloat();
                g.setColour (inst ? juce::Colour (0xff35a06a) : juce::Colour (0xff4a4a4f)); g.fillRoundedRectangle (rf, 4.0f);
                g.setColour (juce::Colours::black.withAlpha (0.18f)); g.fillRoundedRectangle (formatRect.toFloat().withWidth (24.0f), 4.0f);
                auto f = formatRect.toFloat(); g.setColour (Theme::text);
                if (t->stereo) { g.drawEllipse (f.getCentreX() - 7.5f, f.getCentreY() - 4.0f, 8.0f, 8.0f, 1.2f); g.drawEllipse (f.getCentreX() - 1.0f, f.getCentreY() - 4.0f, 8.0f, 8.0f, 1.2f); }
                else g.drawEllipse (f.getCentreX() - 4.0f, f.getCentreY() - 4.0f, 8.0f, 8.0f, 1.2f);
                g.setColour (Theme::text); g.setFont (Theme::font (10.5f));
                const juce::String src = inst ? TrackHeaders::soundName (*t) : (t->kind == Track::Audio ? (t->input < 0 ? juce::String ("Input 1+2") : "Input " + juce::String (t->input + 1)) : juce::String ("Bus"));
                g.drawText (src, rows.input.withTrimmedLeft (26).reduced (2, 0), juce::Justification::centred, true);
            }
        }

        // effect slots: flat blue, bypassed ones greyed
        const int shown = numFx();
        const int hidden = hiddenEffects();
        for (int i = 0; i < shown; ++i)
        {
            auto r = fxRect (i);
            if (hidden > 0 && i == shown - 1) { slot (g, r, "+   " + juce::String (hidden) + " more", juce::Colour (0xff202023), true); continue; }
            if (i < (int) fx->size())
            {
                const bool off = (*fx)[(size_t) i].bypass;
                g.setColour (off ? juce::Colour (0xff3c4a63) : juce::Colour (0xff1066d8)); g.fillRoundedRectangle (r.toFloat(), 4.0f);
                g.setColour (off ? Theme::dim : juce::Colours::white); g.setFont (Theme::font (10.5f));
                g.drawText ((*fx)[(size_t) i].name, r.reduced (4, 0), juce::Justification::centred, true);
            }
            else if (! insp || i == (int) fx->size()) emptySlot (r, i == (int) fx->size() ? "Audio FX" : nullptr);
        }

        if (! master && t != nullptr)
        {
            // sends: a slot with a small level knob; orange when the send is taken before the fader
            const int sendShown = numSends();
            for (int i = 0; i < sendShown; ++i)
            {
                auto r = sendRect (i);
                if (t->kind == Track::Bus || i >= (int) t->sends.size()) { emptySlot (r, i == (int) t->sends.size() && t->kind != Track::Bus ? "Sends" : nullptr); continue; }
                auto& sd = t->sends[(size_t) i];
                auto rf = r.toFloat();
                g.setColour (sd.pre ? juce::Colour (0xffe0791a) : juce::Colour (0xff4d4d52)); g.fillRoundedRectangle (rf, 4.0f);
                g.setColour (juce::Colours::black.withAlpha (0.28f)); g.fillRect (rf.getX() + 3.0f, rf.getBottom() - 2.5f, rf.getWidth() - 6.0f, 1.5f);
                g.setColour (juce::Colours::white.withAlpha (0.85f)); g.fillRect (rf.getX() + 3.0f, rf.getBottom() - 2.5f, (rf.getWidth() - 6.0f) * Theme::gainToPos (sd.level), 1.5f);
                auto* b = app.song.track (sd.bus);
                g.setColour (sd.pre ? juce::Colour (0xff101012) : juce::Colours::white); g.setFont (Theme::font (10.0f));
                g.drawText (b != nullptr ? b->name : juce::String ("Bus"), r.reduced (4, 0).withTrimmedRight (14), juce::Justification::centred, true);
                auto kn = juce::Rectangle<float> (rf.getRight() - 14.0f, rf.getCentreY() - 5.0f, 10.0f, 10.0f);
                g.setColour (juce::Colour (0xff9a9aa0)); g.fillEllipse (kn);
                juce::Path arc; arc.addCentredArc (kn.getCentreX(), kn.getCentreY(), 5.5f, 5.5f, 0.0f, -2.3f, -2.3f + 4.6f * Theme::gainToPos (sd.level), true);
                g.setColour (juce::Colour (0xff4ddc6a)); g.strokePath (arc, juce::PathStrokeType (1.6f));
            }
            // output: filled with the colour of where it goes
            {
                auto* out = app.song.track (t->output);
                const juce::Colour oc = out != nullptr ? Theme::track (out->colour) : juce::Colour (0xff5a5a60);
                auto rf = rows.output.toFloat();
                g.setColour (oc); g.fillRoundedRectangle (rf, 4.0f);
                g.setColour (inkFor (oc)); g.setFont (Theme::font (10.5f, true));
                g.drawText (out != nullptr ? out->name : juce::String ("Stereo Out"), rows.output.reduced (4, 0), juce::Justification::centred, true);
            }
            // automation mode
            {
                auto rf = rows.automation.toFloat();
                const int mode = t->autoMode;
                g.setColour (mode == 1 ? juce::Colour (0xff1f5a3a) : mode >= 2 ? juce::Colour (0xff5a2a24) : juce::Colours::black.withAlpha (0.28f)); g.fillRoundedRectangle (rf, 4.0f);
                g.setColour (mode == 1 ? juce::Colour (0xff6fe08f) : mode >= 2 ? juce::Colour (0xffff8a7a) : Theme::faint); g.setFont (Theme::font (10.5f));
                g.drawText (AppState::autoModeName (mode), rows.automation, juce::Justification::centred);
            }
            // icon
            if (! rows.icon.isEmpty())
                TrackHeaders::paintKindIcon (g, *t, rows.icon.toFloat().withSizeKeepingCentre (30.0f, 30.0f), tc.brighter (0.5f));
        }

        // levels, fader scale, meters
        float gain = app.song.master;
        float pk = app.engine.masterPeakL.load(), pkR = app.engine.masterPeakR.load();
        bool stereo = true;
        if (t != nullptr)
        {
            gain = app.shownVolume (*t); stereo = t->stereo;
            pk = pkR = 0; if (auto* st = app.engine.strip (trackId)) { pk = st->peak.load(); pkR = st->peakR.load(); }
        }
        holdL = juce::jmax (pk, holdL * 0.992f); holdR = juce::jmax (pkR, holdR * 0.992f);
        hold = juce::jmax (hold, pk, pkR);
        auto dbl = rows.db.withWidth (rows.db.getWidth() / 2 - 1), dbr = rows.db.withTrimmedLeft (rows.db.getWidth() / 2 + 1);
        g.setColour (juce::Colours::black.withAlpha (0.5f)); g.fillRoundedRectangle (dbl.toFloat(), 4.0f); g.fillRoundedRectangle (dbr.toFloat(), 4.0f);
        g.setFont (Theme::mono (10.5f));
        g.setColour (Theme::lcdText); g.drawText (Theme::dbText (gain), dbl, juce::Justification::centred);
        if (hold > 1.0f) { g.setColour (juce::Colour (0xff7a1c1c)); g.fillRoundedRectangle (dbr.toFloat(), 4.0f); }
        g.setColour (hold > 1.0f ? juce::Colours::white : Theme::lcdDim.brighter (0.6f));
        g.drawText (hold > 0.001f ? Theme::dbText (hold) : juce::String ("-"), dbr, juce::Justification::centred);
        Theme::drawFaderScale (g, scaleRect.toFloat(), true);
        Theme::drawChannelMeter (g, meterRect.toFloat(), pk, pkR, stereo, holdL, holdR);

        if (! master && t != nullptr)
        {
            if (t->kind != Track::Bus && ! rows.ri.isEmpty()) square (g, recRect(), "R", t->arm, app.recording && t->arm ? Theme::rec : Theme::rec.darker (0.2f), juce::Colours::white);
            if (t->kind == Track::Audio && ! rows.ri.isEmpty()) square (g, monRect(), "I", t->monitor, juce::Colour (0xffe59a3a), juce::Colour (0xff1a1500));
            square (g, muteRect(), "M", t->mute, juce::Colour (0xff3a86f0), juce::Colours::white);
            square (g, soloRect(), "S", t->solo, Theme::solo, juce::Colour (0xff1a1500));
        }
        else if (! rows.ri.isEmpty())
        {
            g.setColour (Theme::dim); g.setFont (Theme::font (10.0f)); g.drawText ("Main", rows.ri, juce::Justification::centred);
        }


        if (insp)
        {
            juce::String nm = master ? juce::String ("Stereo Out") : (t != nullptr ? t->name : juce::String());
            g.setColour (Theme::text); g.setFont (Theme::font (11.5f)); g.drawText (nm, rows.name, juce::Justification::centred, true);
            return;
        }
        // name and track number bars
        juce::String name = master ? juce::String ("Stereo Out") : (t != nullptr ? t->name : juce::String());
        const juce::Colour bar = master ? juce::Colour (0xff6a6a72) : tc;
        g.setColour (bar); g.fillRect (rows.name);
        g.setColour (inkFor (bar)); g.setFont (Theme::font (11.0f, true));
        g.drawText (name, rows.name.reduced (3, 0), juce::Justification::centred, true);
        g.setColour (bar.darker (0.35f)); g.fillRect (rows.num);
        g.setColour (inkFor (bar.darker (0.35f)).withAlpha (0.9f)); g.setFont (Theme::font (10.0f));
        if (! master) { int idx = 0; for (size_t i = 0; i < app.song.tracks.size(); ++i) if (app.song.tracks[i].id == trackId) idx = (int) i + 1; g.drawText (juce::String (idx), rows.num, juce::Justification::centred); }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        dragSend = -1;
        auto* t = app.song.track (trackId);
        auto* fx = app.fxList (trackId);
        if (fx == nullptr) return;
        const auto pos = e.getPosition();
        if (! master && app.selTrack != trackId) app.selectTrack (trackId);
        if (! compact && rows.setting.contains (pos)) { settingMenu(); return; }
        if (! compact && rows.eq.contains (pos))
        {
            const int s = findBuiltin ("EQ");
            if (s >= 0) app.openEffect (trackId, s); else app.addBuiltinEffect (trackId, "EQ");
            return;
        }
        const int shown = numFx();
        for (int i = 0; i < shown; ++i)
            if (fxRect (i).contains (pos))
            {
                if (hiddenEffects() > 0 && i == shown - 1) effectMenu();
                else if (i < (int) fx->size())
                {
                    if (e.mods.isAltDown() || pos.x < fxRect (i).getX() + 17) app.toggleBypass (trackId, i);
                    else if (e.mods.isPopupMenu()) slotMenu (i);
                    else app.openEffect (trackId, i);
                }
                else effectMenu();
                return;
            }
        if (master || t == nullptr) return;
        if (logicMode() && formatRect.contains (pos)) { app.begin(); t->stereo = ! t->stereo; app.changed(); return; }
        if (logicMode() && rows.midi.contains (pos) && t->kind == Track::Instrument) { app.showInspector = true; app.inspFxOpen = true; app.saveLayout(); app.refresh(); return; }
        if (rows.input.contains (pos)) { if (t->kind == Track::Instrument) instrumentMenu(); else if (t->kind == Track::Audio) inputMenu(); return; }
        const int sendShown = numSends();
        if (t->kind != Track::Bus)
            for (int i = 0; i < sendShown; ++i)
                if (sendRect (i).contains (pos))
                {
                    if (i < (int) t->sends.size())
                    {
                        if (e.mods.isPopupMenu()) { sendMenu(); return; }
                        app.begin(); dragSend = i; app.autoGesture (trackId, 100 + t->sends[(size_t) i].bus, true); setSend (e);
                    }
                    else sendMenu();
                    return;
                }
        if (rows.output.contains (pos)) { outputMenu(); return; }
        if (rows.automation.contains (pos)) { app.setAutoMode (trackId, (t->autoMode + 1) % 6); return; }
        if (muteRect().contains (pos)) { app.begin(); t->mute = ! t->mute; app.changed(); return; }
        if (soloRect().contains (pos)) { app.begin(); t->solo = ! t->solo; app.changed(); return; }
        if (t->kind == Track::Audio && monRect().contains (pos)) { app.begin(); t->monitor = ! t->monitor; app.changed(); return; }
        if (t->kind != Track::Bus && recRect().contains (pos)) { app.toggleArm (trackId); return; }
        if (formatRect.contains (pos)) { app.begin(); t->stereo = ! t->stereo; app.changed(); return; }
        if (rows.db.contains (pos)) hold = 0;
    }
    void mouseDrag (const juce::MouseEvent& e) override { if (dragSend >= 0) setSend (e); }
    void mouseUp (const juce::MouseEvent&) override { if (dragSend >= 0) { if (auto* t = app.song.track (trackId); t != nullptr && dragSend < (int) t->sends.size()) app.autoGesture (trackId, 100 + t->sends[(size_t) dragSend].bus, false); dragSend = -1; } }

    // ---------- screen-reader support: the slots and buttons of the strip, which are drawn by hand ----------
    AccessibleProxy pMute, pSolo, pMon, pRec, pInput, pOutput, pAuto, pEq, pSet;
    ProxyList<AccessibleProxy> pFx, pSend;
    juce::String a11ySig;
    void syncAccessibility()
    {
        auto* t = app.song.track (trackId);
        auto* fx = app.fxList (trackId);
        if (fx == nullptr) return;
        juce::String sig; sig << getWidth() << "|" << getHeight() << "|" << (int) compact << "|";
        if (t != nullptr) { sig << t->name << (int) t->mute << (int) t->solo << (int) t->arm << (int) t->monitor << (int) (t->volume * 1000) << t->output << t->autoMode << (int) t->sends.size() << t->program << (int) t->hasInstrument << t->instrument.name; for (auto& s : t->sends) sig << s.bus << (int) (s.level * 100) << (int) s.pre; }
        for (auto& f : *fx) sig << f.name << (int) f.bypass << f.sidechain;
        if (sig == a11ySig) return;
        a11ySig = sig;
        const juce::String nm = master ? juce::String ("Main output") : (t != nullptr ? t->name : juce::String());
        setTitle ("Channel strip, " + nm); setDescription (master ? "Main output channel" : (t != nullptr ? app.trackWords (*t) : juce::String()));
        for (juce::Component* c : std::initializer_list<juce::Component*> { &pMute, &pSolo, &pMon, &pRec, &pInput, &pOutput, &pAuto, &pEq, &pSet }) if (c->getParentComponent() != this) addAndMakeVisible (c);
        const int id = trackId;
        auto button = [] (juce::String title, juce::String desc, std::function<void()> press, std::function<void()> menu = {})
        { AccessibleProxy::Spec s; s.title = std::move (title); s.description = std::move (desc); s.press = std::move (press); s.menu = std::move (menu); return s; };
        if (! master && t != nullptr)
        {
            auto tog = [] (juce::String n, bool on, std::function<void()> f) { AccessibleProxy::Spec s; s.title = n; s.role = juce::AccessibilityRole::toggleButton; s.toggleable = true; s.on = on; s.toggle = s.press = std::move (f); return s; };
            pMute.apply (muteRect(), tog ("Mute", t->mute, [this, id] { if (auto* x = app.song.track (id)) { app.begin(); x->mute = ! x->mute; app.changed(); } }));
            pSolo.apply (soloRect(), tog ("Solo", t->solo, [this, id] { if (auto* x = app.song.track (id)) { app.begin(); x->solo = ! x->solo; app.changed(); } }));
            if (t->kind == Track::Audio) pMon.apply (monRect(), tog ("Input monitoring", t->monitor, [this, id] { if (auto* x = app.song.track (id)) { app.begin(); x->monitor = ! x->monitor; app.changed(); } })); else pMon.apply ({}, {});
            if (t->kind != Track::Bus) pRec.apply (recRect(), tog ("Record enable", t->arm, [this, id] { app.toggleArm (id); })); else pRec.apply ({}, {});
            if (t->kind == Track::Instrument) pInput.apply (rows.input, button ("Instrument: " + (t->hasInstrument ? t->instrument.name : juce::String (t->drums ? "Drum kit" : "General MIDI sound module")), "Opens the instrument menu", [this] { instrumentMenu(); }, [this] { instrumentMenu(); }));
            else if (t->kind == Track::Audio) pInput.apply (rows.input, button ("Audio input", "Opens the input menu", [this] { inputMenu(); }, [this] { inputMenu(); }));
            else pInput.apply ({}, {});
            auto* out = app.song.track (t->output);
            pOutput.apply (rows.output, button ("Output: " + (out != nullptr ? out->name : juce::String ("Main output")), "Opens the output menu", [this] { outputMenu(); }, [this] { outputMenu(); }));
            pAuto.apply (rows.automation, button ("Automation mode: " + juce::String (AppState::autoModeName (t->autoMode)), "Changes to the next automation mode", [this, id] { if (auto* x = app.song.track (id)) app.setAutoMode (id, (x->autoMode + 1) % 6); }));
        }
        else { pMute.apply ({}, {}); pSolo.apply ({}, {}); pMon.apply ({}, {}); pRec.apply ({}, {}); pInput.apply ({}, {}); pOutput.apply ({}, {}); pAuto.apply ({}, {}); }
        if (! compact) pEq.apply (rows.eq, button ("Equaliser", "Opens the channel equaliser", [this] { auto s = findBuiltin ("EQ"); if (s >= 0) app.openEffect (trackId, s); else app.addBuiltinEffect (trackId, "EQ"); }));
        else pEq.apply ({}, {});
        if (! compact) pSet.apply (rows.setting, button ("Channel strip settings", "Opens a menu to reset the volume and pan or open the equaliser", [this] { settingMenu(); }, [this] { settingMenu(); })); else pSet.apply ({}, {});
        const int shown = numFx();
        pFx.resize (*this, (size_t) shown);
        for (int i = 0; i < shown; ++i)
        {
            AccessibleProxy::Spec s;
            if (i < (int) fx->size())
            {
                const auto& f = (*fx)[(size_t) i];
                s.title = "Plug-in slot " + juce::String (i + 1) + ": " + f.name + (f.bypass ? ", bypassed" : ""); s.description = "Press to open its window. Use the show menu action for more choices";
                s.press = [this, i] { app.openEffect (trackId, i); }; s.menu = [this, i] { slotMenu (i); };
            }
            else { s.title = "Plug-in slot " + juce::String (i + 1) + ": empty"; s.description = "Press to add an effect"; s.press = s.menu = [this] { effectMenu(); }; }
            pFx.items[(size_t) i]->apply (fxRect (i), std::move (s));
        }
        const int sendShown = master || t == nullptr || t->kind == Track::Bus ? 0 : numSends();
        pSend.resize (*this, (size_t) sendShown);
        for (int i = 0; i < sendShown; ++i)
        {
            AccessibleProxy::Spec s;
            if (i < (int) t->sends.size())
            {
                auto* b = app.song.track (t->sends[(size_t) i].bus); const int bus = t->sends[(size_t) i].bus;
                s.title = "Send to " + (b != nullptr ? b->name : juce::String ("bus")) + (t->sends[(size_t) i].pre ? ", pre fader" : ""); s.role = juce::AccessibilityRole::slider; s.numeric = true;
                s.get = [this, id, bus] { if (auto* x = app.song.track (id)) for (auto& sd : x->sends) if (sd.bus == bus) return (double) Theme::gainToPos (sd.level); return 0.0; };
                s.set = [this, id, bus] (double v) { if (auto* x = app.song.track (id)) for (auto& sd : x->sends) if (sd.bus == bus) { app.begin(); sd.level = Theme::posToGain ((float) v); app.changed(); } };
                s.format = [] (double v) { return AppState::dbWords (Theme::posToGain ((float) v)); };
                s.menu = [this] { sendMenu(); };
            }
            else { s.title = "Send slot " + juce::String (i + 1) + ": empty"; s.description = "Press to add a send"; s.press = s.menu = [this] { sendMenu(); }; }
            pSend.items[(size_t) i]->apply (sendRect (i), std::move (s));
        }
        fader.setTitle ("Volume"); fader.setDescription (nm + " fader"); pan.setTitle ("Pan"); pan.setDescription (nm + " pan");
    }

    void tick()
    {
        syncAccessibility();
        repaint (meterRect.expanded (3)); repaint (rows.db);
        if (! compact) { repaint (rows.gr); }
        if (auto* t = app.song.track (trackId))        // automated controls follow the playhead
        {
            if (t->autoRead && ! t->volAuto.empty() && ! fader.isMouseButtonDown())
                fader.setValue (Theme::gainToPos (app.shownVolume (*t)), juce::dontSendNotification);
            if (t->autoRead && ! t->panAuto.empty() && ! pan.isMouseButtonDown()) pan.setValue (app.shownPan (*t), juce::dontSendNotification);
        }
    }
    void refreshCurve() { if (! compact) repaint (rows.eq); }
    const int trackId;

private:
    AppState& app;
    bool master = false, compact = false, inspectorStyle = false;
    int density = 3; bool showIcon = true;
public:
    void setInspectorStyle (bool b) { inspectorStyle = b; resized(); repaint(); }
    bool logicMode() const { return ! compact; }
    void setDensity (int d, bool icons) { if (d != density || icons != showIcon) { density = d; showIcon = icons; a11ySig.clear(); resized(); repaint(); } }
    void setCompact (bool c) { if (c != compact) { compact = c; a11ySig.clear(); resized(); repaint(); } }
private:
    juce::Slider pan, fader;
    Mix::Rows rows;
    juce::Rectangle<int> meterRect, scaleRect, formatRect;
    int dragSend = -1;
    float hold = 0, holdL = 0, holdR = 0;

    int pitch() const { return logicMode() ? 26 : Mix::slotH; }
    int slotHt() const { return logicMode() ? 18 : Mix::slotH; }
    int numFx() const { return logicMode() ? (rows.fx.getHeight() + 8) / 26 : rows.fx.getHeight() / Mix::slotH; }
    int numSends() const { return logicMode() ? (rows.sends.getHeight() + 8) / 26 : rows.sends.getHeight() / Mix::slotH; }
    juce::Rectangle<int> fxRect (int i) const { return { rows.fx.getX(), rows.fx.getY() + i * pitch(), rows.fx.getWidth(), slotHt() }; }
    juce::Rectangle<int> sendRect (int i) const { return { rows.sends.getX(), rows.sends.getY() + i * pitch(), rows.sends.getWidth(), slotHt() }; }
    /** M, S, then I (audio tracks) and R (anything but a bus), laid out evenly across the strip. */
    juce::Rectangle<int> msCell (int idx, int n) const
    {
        auto b = rows.ms.withSizeKeepingCentre (rows.ms.getWidth(), 18);
        const int w = (b.getWidth() - (n - 1) * 3) / n;
        return { b.getX() + idx * (w + 3), b.getY(), w, b.getHeight() };
    }
    int numMs() const { auto* t = app.song.track (trackId); return t == nullptr ? 2 : t->kind == Track::Audio ? 4 : t->kind == Track::Bus ? 2 : 3; }
    juce::Rectangle<int> riCell (int idx) const
    {
        auto* t = app.song.track (trackId);
        const int n = t != nullptr && t->kind == Track::Audio ? 2 : 1;
        auto b = rows.ri.withSizeKeepingCentre (n * 24 + (n - 1) * 3, rows.ri.getHeight());
        return { b.getX() + idx * 27, b.getY(), 24, b.getHeight() };
    }
    juce::Rectangle<int> muteRect() const { if (logicMode()) { auto b = rows.ms; return b.removeFromLeft ((b.getWidth() - 4) / 2); } return msCell (0, numMs()); }
    juce::Rectangle<int> soloRect() const { if (logicMode()) { auto b = rows.ms; return b.removeFromRight ((b.getWidth() - 4) / 2); } return msCell (1, numMs()); }
    juce::Rectangle<int> monRect() const { return logicMode() ? (rows.ri.isEmpty() ? juce::Rectangle<int>() : riCell (1)) : msCell (2, numMs()); }
    juce::Rectangle<int> recRect() const { return logicMode() ? (rows.ri.isEmpty() ? juce::Rectangle<int>() : riCell (0)) : msCell (numMs() - 1, numMs()); }

    /** How many effects do not fit in the slots (the last slot then becomes a menu for them). */
    int hiddenEffects()
    {
        const int shown = numFx();
        auto* fx = app.fxList (trackId);
        return fx != nullptr && (int) fx->size() >= shown ? (int) fx->size() - (shown - 1) : 0;
    }

    int findBuiltin (const juce::String& name)
    {
        if (auto* fx = app.fxList (trackId))
            for (int i = 0; i < (int) fx->size(); ++i)
                if ((*fx)[(size_t) i].descXml == juce::String (Builtin::prefix) + name) return i;
        return -1;
    }

    static void slot (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& text, juce::Colour fill, bool bright, juce::Colour ink = Theme::text, bool chevron = false)
    {
        auto rf = r.toFloat().reduced (0.0f, 1.0f);
        g.setGradientFill (juce::ColourGradient (fill.brighter (0.14f), 0, rf.getY(), fill.darker (0.12f), 0, rf.getBottom(), false));
        g.fillRoundedRectangle (rf, 4.0f);
        g.setColour (juce::Colours::white.withAlpha (0.07f)); g.drawRoundedRectangle (rf.reduced (0.5f), 3.5f, 0.8f);
        g.setColour (bright ? ink : Theme::dim); g.setFont (Theme::font (10.0f, bright));
        g.drawText (text, r.reduced (4, 0).withTrimmedRight (chevron ? 12 : 0), juce::Justification::centred, true);
        if (chevron)
        {
            const float cx = rf.getRight() - 8.0f, cy = rf.getCentreY();
            juce::Path p; p.startNewSubPath (cx - 2.6f, cy - 1.0f); p.lineTo (cx, cy - 3.6f); p.lineTo (cx + 2.6f, cy - 1.0f);
            p.startNewSubPath (cx - 2.6f, cy + 1.0f); p.lineTo (cx, cy + 3.6f); p.lineTo (cx + 2.6f, cy + 1.0f);
            g.setColour (Theme::dim); g.strokePath (p, juce::PathStrokeType (1.1f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }
    static void square (juce::Graphics& g, juce::Rectangle<int> r, const char* s, bool on, juce::Colour onCol, juce::Colour onText)
    {
        g.setColour (on ? onCol : Theme::raised); g.fillRoundedRectangle (r.toFloat(), 4.0f);
        g.setColour (juce::Colours::black.withAlpha (0.5f)); g.drawRoundedRectangle (r.toFloat(), 4.0f, 1.0f);
        g.setColour (on ? onText : Theme::dim); g.setFont (Theme::font (10.0f, true));
        g.drawText (s, r, juce::Justification::centred);
    }

    void setSend (const juce::MouseEvent& e)
    {
        if (auto* t = app.song.track (trackId))
            if (dragSend >= 0 && dragSend < (int) t->sends.size())
            {
                auto r = sendRect (dragSend);
                t->sends[(size_t) dragSend].level = Theme::posToGain (juce::jlimit (0.0f, 1.0f, (float) (e.x - r.getX()) / (float) r.getWidth()));
                app.changed();
            }
    }

    void instrumentMenu()
    {
        juce::PopupMenu m;
        auto found = std::make_shared<std::vector<juce::PluginDescription>>();
        m.addItem (1, "Open Instrument Window");
        m.addSeparator();
        m.addItem (2, "Built-in Sound Module (General MIDI)");
        m.addItem (3, "Built-in Drum Kit");
        m.addItem (6, "Load SoundFont or DLS Bank into the Sound Module...");
        m.addItem (7, "Use the Default Sounds", true, false);
        m.addItem (4, "Sampler: Load Audio Files...");
        m.addItem (5, "Sampler: Load SFZ File...");
        m.addSeparator();
        addPluginItems (m, app.engine.known, true, 1000, *found);
        const int id = trackId; auto* state = &app;
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [state, id, found] (int res)
        {
            auto* t = state->song.track (id);
            if (t == nullptr || res <= 0) return;
            if (res == 1) state->engine.showEditor (state->engine.instrumentProcessor (id), t->name);
            else if (res == 2) state->setProgram (id, t->drums ? 0 : t->program, false);
            else if (res == 3) state->setProgram (id, 0, true);
            else if (res == 7) state->setSoundBank (id, juce::File());
            else if (res == 6)
            {
                auto fc = std::make_shared<juce::FileChooser> ("Choose a SoundFont or DLS bank", juce::File(), "*.sf2;*.dls");
                fc->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [state, id, fc] (const juce::FileChooser& c)
                { if (c.getResult().existsAsFile() && ! state->setSoundBank (id, c.getResult())) AppState::showError ("Could not load the sound bank", "The system's sound module did not accept that file."); });
            }
            else if (res == 4 || res == 5)
            {
                auto fc = std::make_shared<juce::FileChooser> (res == 4 ? "Choose the samples (one per note; a note name in the file name sets its key)" : "Choose an SFZ file", juce::File(), res == 4 ? Engine::audioFileWildcard() : juce::String ("*.sfz"));
                fc->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | (res == 4 ? juce::FileBrowserComponent::canSelectMultipleItems : 0),
                                 [state, id, fc] (const juce::FileChooser& c)
                { if (c.getResults().size() > 0 && state->loadSampler (id, c.getResults()) == 0) AppState::showError ("Could not load samples", "None of the files could be read."); });
            }
            else if (res >= 1000 && res - 1000 < (int) found->size()) state->setInstrumentPlugin (id, (*found)[(size_t) (res - 1000)]);
        });
    }

    void inputMenu()
    {
        auto* t = app.song.track (trackId);
        if (t == nullptr) return;
        juce::PopupMenu m;
        m.addItem (1, "Inputs 1+2 (stereo)", true, t->input < 0);
        for (int c = 0; c < 8; ++c) m.addItem (2 + c, "Input " + juce::String (c + 1) + " (mono)", true, t->input == c);
        m.addSeparator();
        m.addItem (50, "Monitor Input", true, t->monitor);
        const int id = trackId; auto* state = &app;
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [state, id] (int res)
        {
            auto* tr = state->song.track (id);
            if (tr == nullptr || res <= 0) return;
            state->begin();
            if (res == 50) { tr->monitor = ! tr->monitor; if (tr->monitor) state->engine.enableInputs(); }
            else tr->input = res - 2;
            state->changed();
        });
    }

    void effectMenu()
    {
        juce::PopupMenu m, builtin;
        auto found = std::make_shared<std::vector<juce::PluginDescription>>();
        const auto names = Builtin::names();
        if (const int hidden = hiddenEffects(); hidden > 0)
        {
            auto* fx = app.fxList (trackId);
            m.addSectionHeader ("More effects on this channel");
            for (int i = (int) fx->size() - hidden; i < (int) fx->size(); ++i)
            {
                juce::PopupMenu sub;
                sub.addItem (20000 + i * 4, "Open"); sub.addItem (20001 + i * 4, "Bypass", true, (*fx)[(size_t) i].bypass);
                sub.addItem (20002 + i * 4, "Move Up"); sub.addItem (20003 + i * 4, "Remove");
                m.addSubMenu (juce::String (i + 1) + ".  " + (*fx)[(size_t) i].name, sub);
            }
            m.addSectionHeader ("Add an effect");
        }
        for (int i = 0; i < names.size(); ++i) builtin.addItem (100 + i, names[i]);
        m.addSubMenu ("Overdub Effects", builtin);
        m.addSeparator();
        addPluginItems (m, app.engine.known, false, 1000, *found);
        const int id = trackId; auto* state = &app;
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [state, id, found, names] (int res)
        {
            if (res >= 20000)
            {
                const int slotIndex = (res - 20000) / 4, what = (res - 20000) % 4;
                if (what == 0) state->openEffect (id, slotIndex);
                else if (what == 1) state->toggleBypass (id, slotIndex);
                else if (what == 2) state->moveEffect (id, slotIndex, slotIndex - 1);
                else state->removeEffect (id, slotIndex);
            }
            else if (res >= 1000 && res - 1000 < (int) found->size()) state->addEffectPlugin (id, (*found)[(size_t) (res - 1000)]);
            else if (res >= 100 && res - 100 < names.size()) state->addBuiltinEffect (id, names[res - 100]);
        });
    }

    void slotMenu (int index)
    {
        auto* fx = app.fxList (trackId);
        if (fx == nullptr || index >= (int) fx->size()) return;
        juce::PopupMenu m;
        m.addItem (1, "Open");
        {
            const int lat = app.engine.slotLatency (trackId, index);
            m.addItem (9000, "Delay: " + juce::String (lat) + " samples (" + juce::String (lat * 1000.0 / juce::jmax (1.0, app.engine.getSampleRate()), 1) + " ms), compensated", false);
            const int np = app.engine.numPrograms (trackId, index);
            if (np > 1)
            {
                juce::PopupMenu pm;
                for (int i = 0; i < juce::jmin (np, 200); ++i) pm.addItem (8000 + i, juce::String (i + 1) + ".  " + app.engine.programName (trackId, index, i));
                m.addSubMenu ("Programs", pm);
            }
        }
        m.addItem (2, "Bypass", true, (*fx)[(size_t) index].bypass);
        m.addItem (3, "Move Up", index > 0);
        m.addItem (4, "Move Down", index + 1 < (int) fx->size());
        m.addSeparator();
        m.addItem (5, "Remove");
        m.addSeparator(); m.addItem (7, "Save Preset..."); m.addItem (8, "Load Preset...");
        if (app.engine.supportsSidechain (trackId, index))
        {
            juce::PopupMenu sc;
            sc.addItem (6000, "None", true, (*fx)[(size_t) index].sidechain == 0);
            for (auto& o : app.song.tracks) if (o.id != trackId) sc.addItem (6001 + o.id, o.name, true, (*fx)[(size_t) index].sidechain == o.id);
            m.addSeparator(); m.addSubMenu ("Side Chain", sc);
        }
        const int id = trackId; auto* state = &app;
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [state, id, index] (int res)
        {
            if (res >= 8000 && res < 8200) state->selectPluginProgram (id, index, res - 8000);
            else if (res >= 6000) state->setSidechain (id, index, res == 6000 ? 0 : res - 6001);
            else if (res == 7 || res == 8)
            {
                auto fc = std::make_shared<juce::FileChooser> (res == 7 ? "Save preset" : "Load preset", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.odpreset");
                fc->launchAsync ((res == 7 ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting : juce::FileBrowserComponent::openMode) | juce::FileBrowserComponent::canSelectFiles,
                                 [state, id, index, res, fc] (const juce::FileChooser& c)
                {
                    auto f = c.getResult();
                    if (f == juce::File()) return;
                    if (res == 7) { if (! state->savePreset (id, index, f.withFileExtension ("odpreset"))) AppState::showError ("Could not save the preset", f.getFullPathName()); }
                    else { const auto err = state->loadPreset (id, index, f); if (err.isNotEmpty()) AppState::showError ("Could not load the preset", err); }
                });
            }
            else if (res == 1) state->openEffect (id, index);
            else if (res == 2) state->toggleBypass (id, index);
            else if (res == 3) state->moveEffect (id, index, index - 1);
            else if (res == 4) state->moveEffect (id, index, index + 1);
            else if (res == 5) state->removeEffect (id, index);
        });
    }

    void sendMenu()
    {
        auto* t = app.song.track (trackId);
        if (t == nullptr) return;
        juce::PopupMenu m;
        for (auto& b : app.song.tracks)
        {
            if (b.kind != Track::Bus) continue;
            const bool used = std::any_of (t->sends.begin(), t->sends.end(), [&b] (const Send& x) { return x.bus == b.id; });
            if (! used) m.addItem (1000 + b.id, "Send to " + b.name);
        }
        m.addItem (1, "Send to New Bus");
        if (! t->sends.empty()) m.addSeparator();
        for (auto& sd : t->sends)
            if (auto* b = app.song.track (sd.bus)) m.addItem (200000 + sd.bus, "Pre-Fader: Send to " + b->name, true, sd.pre);
        for (auto& sd : t->sends)
            if (auto* b = app.song.track (sd.bus)) m.addItem (100000 + sd.bus, "Remove Send to " + b->name);
        const int id = trackId; auto* state = &app;
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [state, id] (int res)
        {
            if (res == 1) state->addSendToNewBus (id);
            else if (res >= 200000) { if (auto* tr = state->song.track (id)) for (auto& sd : tr->sends) if (sd.bus == res - 200000) state->setSendPre (id, sd.bus, ! sd.pre); }
            else if (res >= 100000) state->removeSend (id, res - 100000);
            else if (res >= 1000) state->addSend (id, res - 1000);
        });
    }

    void settingMenu()
    {
        juce::PopupMenu m;
        m.addItem (1, "Reset Volume and Pan");
        m.addItem (2, "Open Equaliser");
        auto* state = &app; const int id = trackId; const bool isMaster = master;
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this, state, id, isMaster] (int res)
        {
            if (res == 1)
            {
                state->begin();
                if (isMaster) state->song.master = 1.0f; else if (auto* t = state->song.track (id)) { t->volume = 1.0f; t->pan = 0.0f; }
                state->changed();
            }
            else if (res == 2) { const int s = findBuiltin ("EQ"); if (s >= 0) state->openEffect (id, s); else state->addBuiltinEffect (id, "EQ"); }
        });
    }

    void outputMenu()
    {
        auto* t = app.song.track (trackId);
        if (t == nullptr) return;
        juce::PopupMenu m;
        m.addItem (1, "Stereo Out", true, t->output == 0);
        for (auto& b : app.song.tracks)
            if (b.kind == Track::Bus && b.id != trackId) m.addItem (1000 + b.id, b.name, true, t->output == b.id);
        const int id = trackId; auto* state = &app;
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [state, id] (int res)
        {
            if (res == 1) state->setOutput (id, 0);
            else if (res >= 1000) state->setOutput (id, res - 1000);
        });
    }
};

/** The column of row names down the left of the mixer. */
class MixerLabels : public juce::Component
{
public:
    int level = 3, stripH = 300;
    void paint (juce::Graphics& g) override
    {
        auto rows = Mix::Rows::ofLogic ({ 0, 6, getWidth(), stripH }, level);
        g.fillAll (juce::Colour (0xff131316));
        g.setColour (Theme::line); g.fillRect (getWidth() - 1, 0, 1, getHeight());
        g.setColour (Theme::dim); g.setFont (Theme::font (10.5f));
        auto label = [&g, this] (juce::Rectangle<int> r, const char* text)
        {
            if (! r.isEmpty()) g.drawText (text, 0, r.getY(), getWidth() - 10, r.getHeight(), juce::Justification::centredRight);
        };
        label (rows.eq, "EQ"); label (rows.midi, "MIDI FX"); label (rows.input, "Input"); label (rows.fx.withHeight (18), "Audio FX"); label (rows.sends.withHeight (18), "Sends");
        label (rows.output, "Output"); label (rows.automation, "Automation"); label (rows.icon, "Track Icon"); label (rows.pan, "Pan"); label (rows.db, "dB");
        label (rows.ms, "Mute / Solo"); label (rows.name, "Name"); label (rows.num, "Track Number");
    }
};

/** The bar above the mixer strips: menus, which strips to show (Single, Tracks, All), a filter by kind of track and narrow or wide strips. */
class MixerBar : public juce::Component
{
public:
    explicit MixerBar (AppState& a) : app (a)
    {
        addAndMakeVisible (menus);
        menus.labels = { "Edit", "Options", "View" };
        menus.onPick = [this] (int i, juce::Rectangle<int> area) { menu (i, area); };
    }
    std::function<void()> onChange;
    int view = 1;                                   // 0 = Single, 1 = Tracks, 2 = All
    bool fAudio = true, fInst = true, fBus = true, fMaster = true, showLabels = true, wide = false;
    int filterBits() const { return (fAudio ? 1 : 0) | (fInst ? 2 : 0) | (fBus ? 4 : 0) | (fMaster ? 8 : 0) | (showLabels ? 16 : 0) | (wide ? 32 : 0); }

    void resized() override
    {
        menus.setBounds (9, 7, menus.widthFor(), 23);
        const int sw = 66;
        seg = juce::Rectangle<int> (getWidth() / 2 - (3 * sw) / 2, 7, 3 * sw, 23);
        int fx = getWidth() - 9;
        for (int i = 1; i >= 0; --i) { fx -= 34; wideR[i] = { fx, 7, 34, 23 }; }
        fx -= 14;
        for (int i = 3; i >= 0; --i) { const int w = i == 3 ? 66 : 56; fx -= w; filt[i] = { fx, 7, w, 23 }; fx -= 4; }
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::panel2);
        g.setColour (Theme::line); g.fillRect (0, getHeight() - 1, getWidth(), 1);
        Theme::drawGlass (g, seg.toFloat(), 8.0f);
        const char* vn[3] = { "Single", "Tracks", "All" };
        for (int i = 0; i < 3; ++i)
        {
            auto c = juce::Rectangle<int> (seg.getX() + i * seg.getWidth() / 3, seg.getY(), seg.getWidth() / 3, seg.getHeight());
            if (view == i) { g.setColour (Theme::accent); g.fillRoundedRectangle (c.toFloat().reduced (2.0f), 6.0f); }
            g.setColour (view == i ? juce::Colours::white : Theme::dim); g.setFont (Theme::font (13.0f)); g.drawText (vn[i], c, juce::Justification::centred);
        }
        const char* fn[4] = { "Audio", "Inst", "Bus", "Master" };
        const bool on[4] = { fAudio, fInst, fBus, fMaster };
        const bool dimmed = view == 2;
        for (int i = 0; i < 4; ++i)
        {
            Theme::drawGlass (g, filt[i].toFloat(), 7.0f, on[i]);
            g.setColour ((on[i] ? Theme::text : Theme::faint).withMultipliedAlpha (dimmed ? 0.5f : 1.0f)); g.setFont (Theme::font (13.0f));
            g.drawText (fn[i], filt[i], juce::Justification::centred);
        }
        for (int i = 0; i < 2; ++i)
        {
            const bool sel = (i == 1) == wide;
            Theme::drawGlass (g, wideR[i].toFloat(), 7.0f, sel);
            if (sel) { g.setColour (Theme::accent.withAlpha (0.9f)); g.fillRoundedRectangle (wideR[i].toFloat().reduced (1.5f), 6.0f); }
            g.setColour (sel ? juce::Colours::white : Theme::dim);
            auto ic = wideR[i].toFloat().withSizeKeepingCentre (i == 0 ? 11.0f : 15.0f, 11.0f);
            g.drawRoundedRectangle (ic, 2.0f, 1.3f);
            if (i == 1) g.drawLine (ic.getCentreX(), ic.getY(), ic.getCentreX(), ic.getBottom(), 1.3f);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto p = e.getPosition();
        if (seg.contains (p)) { view = juce::jlimit (0, 2, (p.x - seg.getX()) * 3 / seg.getWidth()); repaint(); if (onChange) onChange(); return; }
        bool* flags[4] = { &fAudio, &fInst, &fBus, &fMaster };
        for (int i = 0; i < 4; ++i) if (filt[i].contains (p)) { *flags[i] = ! *flags[i]; repaint(); if (onChange) onChange(); return; }
        for (int i = 0; i < 2; ++i) if (wideR[i].contains (p)) { wide = i == 1; repaint(); if (onChange) onChange(); return; }
    }

private:
    AppState& app;
    MenuCapsule menus;
    juce::Rectangle<int> seg, filt[4], wideR[2];

    void menu (int i, juce::Rectangle<int> area)
    {
        juce::PopupMenu m;
        if (i == 0) { m.addItem (1, "Undo", app.canUndo()); m.addItem (2, "Redo", app.canRedo()); }
        else if (i == 1) m.addItem (3, "Reset All Volumes and Pans");
        else m.addItem (4, "Show Label Column", true, showLabels);
        auto* state = &app;
        m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (area), [this, state] (int r)
        {
            if (r == 1) state->undo();
            else if (r == 2) state->redo();
            else if (r == 3)
            {
                state->begin();
                for (auto& t : state->song.tracks) { t.volume = 1.0f; t.pan = 0.0f; }
                state->song.master = 1.0f;
                state->changed();
            }
            else if (r == 4) { showLabels = ! showLabels; if (onChange) onChange(); repaint(); }
        });
    }
};

class Mixer : public juce::Component, private juce::Timer
{
public:
    explicit Mixer (AppState& a) : app (a), bar (a)
    {
        addAndMakeVisible (bar);
        addAndMakeVisible (labels);
        addAndMakeVisible (viewport);
        viewport.setViewedComponent (&content, false);
        viewport.setScrollBarsShown (false, true);
        bar.onChange = [this] { sync(); resized(); };
        startTimerHz (30);
    }

    void sync()
    {
        juce::String sig;
        sig << bar.view << "|" << (bar.filterBits() & 31) << "|" << (bar.view == 0 ? app.selTrack : 0) << "|";
        for (auto& t : app.song.tracks) sig << t.id << ":" << t.kind << ":" << t.output << ";";
        if (sig != signature)
        {
            signature = sig;
            strips.clear();
            auto wanted = [this] (const Track& t)
            {
                if (bar.view == 2) return true;
                if (bar.view == 0)
                {
                    if (t.id == app.selTrack) return true;
                    auto* sel = app.song.track (app.selTrack);
                    return sel != nullptr && sel->output == t.id;
                }
                return t.kind == Track::Audio ? bar.fAudio : t.kind == Track::Instrument ? bar.fInst : bar.fBus;
            };
            for (auto& t : app.song.tracks) if (wanted (t)) content.addAndMakeVisible (strips.add (new ChannelStrip (app, t.id)));
            if (bar.view != 1 || bar.fMaster) content.addAndMakeVisible (strips.add (new ChannelStrip (app, Engine::masterId)));
            layout();
        }
        for (auto* s : strips) s->update();
    }

    void resized() override
    {
        auto r = getLocalBounds();
        bar.setBounds (r.removeFromTop (37));
        labels.setVisible (bar.showLabels);
        if (bar.showLabels) labels.setBounds (r.removeFromLeft (Mix::labelW));
        viewport.setBounds (r);
        layout();
    }
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff131316)); }

private:
    AppState& app;
    MixerBar bar;
    MixerLabels labels;
    juce::Viewport viewport; juce::Component content;
    juce::OwnedArray<ChannelStrip> strips;
    juce::String signature;
    int frame = 0;

    void layout()
    {
        const int h = juce::jmax (200, viewport.getHeight() - viewport.getScrollBarThickness() - 2);
        const int stripH = h - 8, level = Mix::Rows::levelFor (stripH);
        labels.level = level; labels.stripH = stripH; labels.repaint();
        int x = 0;
        const int sw = bar.wide ? 118 : 88;
        for (auto* s : strips)
        {
            if (s->trackId == Engine::masterId) x += 8;
            s->setDensity (level, true);
            s->setBounds (x, 6, sw, stripH);
            x += sw;
        }
        content.setSize (x + 8, h);
    }
    void timerCallback() override
    {
        if (! isShowing()) return;
        const bool curves = ++frame % 8 == 0;
        for (auto* s : strips) { s->tick(); if (curves) s->refreshCurve(); }
    }
};

// ============================================================================
// Inspector: settings of the selected region and track, with two channel strips
// ============================================================================
class Inspector : public juce::Component, private juce::Timer
{
public:
    explicit Inspector (AppState& a) : app (a)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &muteBox, &loopBox, &quantBox, &transpose, &velocity, &gain, &trackName, &pitchBar, &speedBar, &flexBox, &detectBtn, &bpmBar, &formantBox,
                                                                  &arpBox, &patBox, &rateBox, &octBar, &gateBar, &chordBox, &chordTypeBox, &trBar }) { addAndMakeVisible (c); }
        setupMidiFx();
        Theme::noFocus (flexBox); Theme::noFocus (formantBox); Theme::noFocus (detectBtn);
        Theme::noFocus (muteBox); Theme::noFocus (loopBox); Theme::noFocus (quantBox);
        muteBox.onClick = [this] { edit ([this] (Region& r) { r.mute = muteBox.getToggleState(); }); };
        loopBox.onClick = [this] { edit ([this] (Region& r) { r.loop = loopBox.getToggleState(); }); };
        quantBox.addItem ("Off", 1); quantBox.addItem ("1/4 note", 2); quantBox.addItem ("1/8 note", 3); quantBox.addItem ("1/8 triplet", 4);
        quantBox.addItem ("1/16 note", 5); quantBox.addItem ("1/16 triplet", 6); quantBox.addItem ("1/32 note", 7);
        quantBox.onChange = [this] { edit ([this] (Region& r) { r.quantize = grids[juce::jlimit (0, 6, quantBox.getSelectedId() - 1)]; }); };
        setupBar (transpose, -24, 24, 1, " st");
        setupBar (velocity, -64, 64, 1, "");
        setupBar (gain, -24, 12, 0.1, " dB");
        transpose.onValueChange = [this] { edit ([this] (Region& r) { r.transpose = (int) transpose.getValue(); }, false); };
        velocity.onValueChange = [this] { edit ([this] (Region& r) { r.velocity = (int) velocity.getValue(); }, false); };
        gain.onValueChange = [this] { edit ([this] (Region& r) { r.gain = juce::Decibels::decibelsToGain ((float) gain.getValue()); }, false); };
        for (auto* s : { &transpose, &velocity, &gain, &pitchBar, &speedBar, &bpmBar }) s->onDragStart = [this] { app.begin(); };
        // time-stretching and pitch-shifting of audio regions
        setupBar (pitchBar, -24, 24, 0.1, " st");
        setupBar (speedBar, 25, 400, 1, " %");
        speedBar.setDoubleClickReturnValue (true, 100.0);
        setupBar (bpmBar, 30, 300, 0.1, " bpm");
        bpmBar.setDoubleClickReturnValue (true, 120.0);
        pitchBar.onValueChange = [this] { if (! updating) app.setRegionSpeedPitch (app.selRegion, speedBar.getValue() / 100.0, pitchBar.getValue()); };
        speedBar.onValueChange = [this] { if (! updating) app.setRegionSpeedPitch (app.selRegion, speedBar.getValue() / 100.0, pitchBar.getValue()); };
        bpmBar.onValueChange = [this]
        {
            if (updating) return;
            edit ([this] (Region& r) { r.srcBpm = bpmBar.getValue(); if (r.flex && r.srcBpm > 0) r.length = juce::jmax (0.0625, (r.srcDur > 0 ? r.srcDur : r.durSec) * r.srcBpm / 60.0); }, false);
        };
        flexBox.onClick = [this] { if (! updating) app.setRegionFlex (app.selRegion, flexBox.getToggleState(), bpmBar.getValue() > 0 ? bpmBar.getValue() : 0.0); };
        formantBox.onClick = [this] { edit ([this] (Region& r) { r.formant = formantBox.getToggleState(); }); };
        detectBtn.onClick = [this]
        {
            const double bpm = app.detectRegionTempo (app.selRegion);
            if (bpm <= 0) { juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Tempo not found", "No steady pulse was found in this audio (it needs a few seconds of rhythmic material)."); return; }
            edit ([bpm] (Region& r) { r.srcBpm = std::round (bpm * 10.0) / 10.0; });
        };
        trackName.setColour (juce::Label::textColourId, Theme::text);
        trackName.setFont (Theme::font (13.5f, true));
        trackName.setEditable (false, true);
        trackName.onTextChange = [this] { if (auto* t = app.selectedTrack()) if (trackName.getText().trim().isNotEmpty()) { app.begin(); t->name = trackName.getText().trim(); app.changed(); } };
        startTimerHz (30);
    }

    void sync()
    {
        updating = true;
        Track* owner = nullptr;
        auto* r = app.song.region (app.selRegion, &owner);
        const bool has = r != nullptr, audio = has && r->isAudio(), midi = has && ! audio;
        const bool ro = app.inspRegionOpen;
        for (auto* c : std::initializer_list<juce::Component*> { &muteBox, &loopBox }) { c->setEnabled (has); c->setVisible (ro); }
        trackName.setVisible (app.inspTrackOpen);
        quantBox.setEnabled (midi && r->player == 0); transpose.setEnabled (midi && ! owner->drums); velocity.setEnabled (midi);
        gain.setVisible (audio && ro); quantBox.setVisible (! audio && ro); transpose.setVisible (! audio && ro); velocity.setVisible (! audio && ro);
        for (auto* c : std::initializer_list<juce::Component*> { &pitchBar, &speedBar, &flexBox, &detectBtn, &bpmBar, &formantBox }) c->setVisible (audio && ro);
        if (audio != audioShown) { audioShown = audio; resized(); }
        if (has)
        {
            muteBox.setToggleState (r->mute, juce::dontSendNotification);
            loopBox.setToggleState (r->loop, juce::dontSendNotification);
            int q = 0;
            for (int i = 0; i < 7; ++i) if (std::abs (grids[i] - r->quantize) < 1.0e-4) q = i;
            quantBox.setSelectedId (q + 1, juce::dontSendNotification);
            transpose.setValue (r->transpose, juce::dontSendNotification);
            velocity.setValue (r->velocity, juce::dontSendNotification);
            gain.setValue (juce::Decibels::gainToDecibels (r->gain, -24.0f), juce::dontSendNotification);
            pitchBar.setValue (r->pitch, juce::dontSendNotification);
            speedBar.setValue (r->rate * 100.0, juce::dontSendNotification);
            bpmBar.setValue (r->srcBpm > 0 ? r->srcBpm : 120.0, juce::dontSendNotification);
            flexBox.setToggleState (r->flex, juce::dontSendNotification);
            formantBox.setToggleState (r->formant, juce::dontSendNotification);
            speedBar.setEnabled (! r->flex);
        }
        auto* t = app.selectedTrack();
        trackName.setText (t != nullptr ? t->name : juce::String ("No track selected"), juce::dontSendNotification);
        const int outId = t != nullptr && app.song.track (t->output) != nullptr ? t->output : Engine::masterId;
        const juce::String sig = juce::String (t != nullptr ? t->id : 0) + ":" + juce::String (outId) + ":" + juce::String (t != nullptr ? t->kind : 0);
        if (sig != signature)
        {
            signature = sig;
            left.reset(); right.reset();
            if (t != nullptr) { left = std::make_unique<ChannelStrip> (app, t->id); left->setInspectorStyle (true); addAndMakeVisible (*left); }
            updateMidiFxState();
            right = std::make_unique<ChannelStrip> (app, outId); right->setInspectorStyle (true); addAndMakeVisible (*right);
            resized();
        }
        if (left != nullptr) left->update();
        if (right != nullptr) right->update();
        updateMidiFxState();
        updating = false;
        repaint();
    }

    void resized() override
    {
        auto r = getLocalBounds().withTrimmedRight (1);
        const int bw = getWidth() - 21;
        if (app.inspRegionOpen)
        {
            juce::Rectangle<int> box (10, yRegion() + HH + 6, bw, bodyRegion() - 6);
            auto row = [&box] () { auto x = box.removeFromTop (22); box.removeFromTop (3); return x.withTrimmedLeft (86); };
            auto a = row(); muteBox.setBounds (a.removeFromLeft (60)); loopBox.setBounds (a);
            auto q = row(); quantBox.setBounds (q); gain.setBounds (q);
            auto p3 = row(); transpose.setBounds (p3); pitchBar.setBounds (p3);
            auto p4 = row(); velocity.setBounds (p4); speedBar.setBounds (p4);
            auto p5 = row(); flexBox.setBounds (p5.removeFromLeft (p5.getWidth() / 2 - 2)); detectBtn.setBounds (p5.withTrimmedLeft (4));
            bpmBar.setBounds (row());
            formantBox.setBounds (row());
        }
        trackName.setBounds (52, yTrack() + HH + 4, getWidth() - 64, 22);
        if (fxShown && app.inspFxOpen)
        {
            juce::Rectangle<int> fb (10, yFx() + HH + 6, bw, bodyFx() - 6);
            auto row = [&fb] () { auto x = fb.removeFromTop (22); fb.removeFromTop (3); return x.withTrimmedLeft (86); };
            auto a1 = row(); arpBox.setBounds (a1.removeFromLeft (a1.getWidth() / 2 - 2)); patBox.setBounds (a1.withTrimmedLeft (4));
            auto a2 = row(); rateBox.setBounds (a2.removeFromLeft (a2.getWidth() / 2 - 2)); octBar.setBounds (a2.withTrimmedLeft (4));
            gateBar.setBounds (row());
            auto c1 = row(); chordBox.setBounds (c1.removeFromLeft (c1.getWidth() / 2 - 2)); chordTypeBox.setBounds (c1.withTrimmedLeft (4));
            trBar.setBounds (row());
        }
        auto strips = r.withTrimmedTop (yStrips());
        strips = strips.removeFromBottom (juce::jmin (strips.getHeight(), 580));
        const int level = Mix::Rows::levelFor (strips.getHeight(), true);
        if (left != nullptr) left->setDensity (level, false);
        if (right != nullptr) right->setDensity (level, false);
        const int w = strips.getWidth() / 2;
        if (left != nullptr) left->setBounds (strips.removeFromLeft (w));
        if (right != nullptr) right->setBounds (strips);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        auto hit = [&e] (int y) { return e.y >= y && e.y < y + HH; };
        if (hit (yRegion())) app.inspRegionOpen = ! app.inspRegionOpen;
        else if (hit (yTrack())) app.inspTrackOpen = ! app.inspTrackOpen;
        else if (fxShown && hit (yFx())) app.inspFxOpen = ! app.inspFxOpen;
        else return;
        app.saveLayout();
        sync(); resized(); repaint();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::panel);
        g.setColour (Theme::line); g.fillRect (getWidth() - 1, 0, 1, getHeight());
        Track* owner = nullptr;
        auto* r = app.song.region (app.selRegion, &owner);
        auto header = [&g, this] (int y, const juce::String& title, const juce::String& value, bool open)
        {
            g.setColour (Theme::line); g.fillRect (0, y + HH - 1, getWidth() - 1, 1);
            g.setColour (Theme::text); g.setFont (Theme::font (15.0f, true));
            const juce::String nice = title + ":";
            const int tw = (int) juce::GlyphArrangement::getStringWidth (Theme::font (15.0f, true), nice);
            g.drawText (nice, 12, y, tw + 4, HH - 1, juce::Justification::centredLeft);
            g.setColour (Theme::dim); g.setFont (Theme::font (15.0f));
            g.drawText (value, 12 + tw + 8, y, getWidth() - 12 - tw - 8 - 34, HH - 1, juce::Justification::centredLeft, true);
            juce::Path p; const float cx = (float) getWidth() - 24.0f, cy = (float) y + (float) (HH - 1) * 0.5f;
            if (open) { p.startNewSubPath (cx - 4.5f, cy - 2.5f); p.lineTo (cx, cy + 2.5f); p.lineTo (cx + 4.5f, cy - 2.5f); }
            else { p.startNewSubPath (cx - 2.5f, cy - 4.5f); p.lineTo (cx + 2.5f, cy); p.lineTo (cx - 2.5f, cy + 4.5f); }
            g.setColour (Theme::dim); g.strokePath (p, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };
        header (yRegion(), "Region", r != nullptr ? r->name : juce::String ("none selected"), app.inspRegionOpen);
        if (app.inspRegionOpen)
        {
            g.setColour (Theme::dim); g.setFont (Theme::font (11.5f));
            const bool audio = r != nullptr && r->isAudio();
            const char* labels[7] = { "Playback", audio ? "Gain" : "Quantize", audio ? "Pitch" : "Transpose", audio ? "Speed" : "Velocity", audio ? "Tempo Sync" : "", audio ? "Source Tempo" : "", audio ? "Voice" : "" };
            for (int i = 0; i < 7; ++i) if (labels[i][0] != 0) g.drawText (juce::String (labels[i]) + ":", 0, yRegion() + HH + 6 + i * 25, 80, 22, juce::Justification::centredRight);
            if (r != nullptr)
            {
                g.setFont (Theme::font (10.0f));
                const double bar = app.song.barBeats();
                juce::String info = "Bar " + juce::String (r->start / bar + 1.0, 2) + ",  " + juce::String (r->length / bar, 2) + " bars";
                if (r->player != 0) info << "   " << Players::kindName (r->player);
                g.drawText (info, 10, yRegion() + HH + bodyRegion() - 20, getWidth() - 20, 16, juce::Justification::centredLeft, true);
            }
        }
        auto* t = app.selectedTrack();
        header (yTrack(), "Track", t != nullptr ? t->name : juce::String(), app.inspTrackOpen);
        if (app.inspTrackOpen && t != nullptr)
        {
            TrackHeaders::paintKindIcon (g, *t, juce::Rectangle<float> (12.0f, (float) yTrack() + HH + 6.0f, 30.0f, 30.0f));
            g.setColour (Theme::dim); g.setFont (Theme::font (10.5f));
            g.drawText (TrackHeaders::soundName (*t), 52, yTrack() + HH + 28, getWidth() - 62, 16, juce::Justification::centredLeft, true);
        }
        if (fxShown)
        {
            header (yFx(), "MIDI FX", {}, app.inspFxOpen);
            if (app.inspFxOpen)
            {
                g.setColour (Theme::dim); g.setFont (Theme::font (11.5f));
                const char* names[5] = { "Arpeggio", "Rate", "Gate", "Chord", "Transpose" };
                for (int i = 0; i < 5; ++i) g.drawText (juce::String (names[i]) + ":", 0, yFx() + HH + 6 + i * 25, 80, 22, juce::Justification::centredRight);
            }
        }
    }

private:
    AppState& app;
    juce::ToggleButton muteBox { "Mute" }, loopBox { "Loop" };
    juce::ComboBox quantBox;
    juce::Slider transpose, velocity, gain, pitchBar, speedBar, bpmBar;
    juce::ToggleButton flexBox { "Follow Project Tempo" }, formantBox { "Keep Formants" };
    juce::TextButton detectBtn { "Detect Tempo" };
    juce::Label trackName;
    std::unique_ptr<ChannelStrip> left, right;
    juce::String signature;
    bool updating = false;
    static constexpr int HH = 40;
    int bodyRegion() const { return audioShown ? 206 : 126; }
    int bodyTrack() const { return 50; }
    int bodyFx() const { return 134; }
    int yRegion() const { return 0; }
    int hRegion() const { return HH + (app.inspRegionOpen ? bodyRegion() : 0); }
    int yTrack() const { return hRegion(); }
    int hTrack() const { return HH + (app.inspTrackOpen ? bodyTrack() : 0); }
    int yFx() const { return yTrack() + hTrack(); }
    int hFx() const { return fxShown ? HH + (app.inspFxOpen ? bodyFx() : 0) : 0; }
    int yStrips() const { return yFx() + hFx(); }
    bool audioShown = false, fxShown = false;
    juce::ToggleButton arpBox { "Arpeggiator" }, chordBox { "Chord Trigger" };
    juce::ComboBox patBox, rateBox, chordTypeBox;
    juce::Slider octBar, gateBar, trBar;

    void setupMidiFx()
    {
        Theme::noFocus (arpBox); Theme::noFocus (chordBox); Theme::noFocus (patBox); Theme::noFocus (rateBox); Theme::noFocus (chordTypeBox);
        patBox.addItem ("Up", 1); patBox.addItem ("Down", 2); patBox.addItem ("Up and Down", 3); patBox.addItem ("Random", 4); patBox.addItem ("As Played", 5);
        rateBox.addItem ("1/4", 1); rateBox.addItem ("1/8", 2); rateBox.addItem ("1/8 triplet", 3); rateBox.addItem ("1/16", 4); rateBox.addItem ("1/16 triplet", 5); rateBox.addItem ("1/32", 6);
        const auto chords = MidiFxEngine::chordNames();
        for (int i = 0; i < chords.size(); ++i) chordTypeBox.addItem (chords[i], i + 1);
        setupBar (octBar, 1, 4, 1, " oct"); setupBar (gateBar, 10, 100, 1, " % gate"); setupBar (trBar, -24, 24, 1, " st");
        octBar.setDoubleClickReturnValue (true, 1); gateBar.setDoubleClickReturnValue (true, 80);
        for (auto* s : { &octBar, &gateBar, &trBar }) s->onDragStart = [this] { app.begin(); };
        auto tr = [this] (std::function<void (Track&)> fn, bool undoStep = true) { if (updating) return; if (auto* t = app.selectedTrack()) { if (undoStep) app.begin(); fn (*t); app.changed(); } };
        arpBox.onClick = [this, tr] { tr ([this] (Track& t) { t.arpOn = arpBox.getToggleState(); }); };
        chordBox.onClick = [this, tr] { tr ([this] (Track& t) { t.chordOn = chordBox.getToggleState(); }); };
        patBox.onChange = [this, tr] { tr ([this] (Track& t) { t.arpPattern = patBox.getSelectedId() - 1; }); };
        chordTypeBox.onChange = [this, tr] { tr ([this] (Track& t) { t.chordType = chordTypeBox.getSelectedId() - 1; }); };
        rateBox.onChange = [this, tr] { tr ([this] (Track& t) { static const double r[6] = { 1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 }; t.arpRate = r[juce::jlimit (0, 5, rateBox.getSelectedId() - 1)]; }); };
        octBar.onValueChange = [this, tr] { tr ([this] (Track& t) { t.arpOctaves = (int) octBar.getValue(); }, false); };
        gateBar.onValueChange = [this, tr] { tr ([this] (Track& t) { t.arpGate = (float) gateBar.getValue() / 100.0f; }, false); };
        trBar.onValueChange = [this, tr] { tr ([this] (Track& t) { t.midiTranspose = (int) trBar.getValue(); }, false); };
    }
    void updateMidiFxState()
    {
        auto* t = app.selectedTrack();
        const bool inst = t != nullptr && t->kind == Track::Instrument;
        if (inst != fxShown) { fxShown = inst; resized(); }
        for (auto* c : std::initializer_list<juce::Component*> { &arpBox, &patBox, &rateBox, &octBar, &gateBar, &chordBox, &chordTypeBox, &trBar }) c->setVisible (inst && app.inspFxOpen);
        if (! inst) return;
        arpBox.setToggleState (t->arpOn, juce::dontSendNotification); chordBox.setToggleState (t->chordOn, juce::dontSendNotification);
        patBox.setSelectedId (t->arpPattern + 1, juce::dontSendNotification); chordTypeBox.setSelectedId (t->chordType + 1, juce::dontSendNotification);
        int ri = 3; static const double rv[6] = { 1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 };
        for (int i = 0; i < 6; ++i) if (std::abs (rv[i] - t->arpRate) < 1.0e-4) ri = i;
        rateBox.setSelectedId (ri + 1, juce::dontSendNotification);
        octBar.setValue (t->arpOctaves, juce::dontSendNotification); gateBar.setValue (t->arpGate * 100.0, juce::dontSendNotification); trBar.setValue (t->midiTranspose, juce::dontSendNotification);
    }
    static constexpr double grids[7] = { 0.0, 1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 };

    static void setupBar (juce::Slider& s, double mn, double mx, double step, const char* suffix)
    {
        s.setSliderStyle (juce::Slider::LinearBar);
        s.setRange (mn, mx, step);
        s.setTextValueSuffix (suffix);
        s.setColour (juce::Slider::trackColourId, juce::Colours::transparentBlack);
        s.setDoubleClickReturnValue (true, 0.0);
        Theme::noFocus (s);
    }

    void edit (std::function<void (Region&)> fn, bool undoStep = true)
    {
        if (updating) return;
        if (auto* r = app.song.region (app.selRegion)) { if (undoStep) app.begin(); fn (*r); app.changed(); }
    }

    void timerCallback() override
    {
        if (! isShowing()) return;
        if (left != nullptr) left->tick();
        if (right != nullptr) right->tick();
    }
};

// ============================================================================
// Player editor: shown instead of the piano roll for regions written by an auto-player
// ============================================================================
class PlayerEditor : public juce::Component
{
public:
    explicit PlayerEditor (AppState& a) : app (a)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &style, &leftBox, &rightBox, &intensity, &swing, &length, &convert, &progression })
        { addAndMakeVisible (c); Theme::noFocus (*c); }
        intensity.setSliderStyle (juce::Slider::LinearVertical); intensity.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        intensity.setRange (0.0, 1.0);
        intensity.setColour (juce::Slider::trackColourId, juce::Colour (0xffe6c14b));
        for (auto* k : { &swing, &length })
        {
            k->setSliderStyle (juce::Slider::RotaryVerticalDrag); k->setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
            k->setColour (juce::Slider::thumbColourId, juce::Colour (0xffe6c14b));
        }
        swing.setRange (0.0, 1.0); length.setRange (0.2, 1.0);
        for (auto* s : { &intensity, &swing, &length }) s->onDragStart = [this] { app.begin(); };
        intensity.onValueChange = [this] { edit ([this] (Region& r) { r.intensity = (float) intensity.getValue(); }, false); };
        swing.onValueChange = [this] { edit ([this] (Region& r) { r.swing = (float) swing.getValue(); }, false); };
        length.onValueChange = [this] { edit ([this] (Region& r) { r.noteLength = (float) length.getValue(); }, false); };
        style.onChange = [this] { edit ([this] (Region& r)
        {
            r.style = style.getSelectedId() - 1;
            r.name = juce::String (Players::kindName (r.player)) + " - " + style.getText();
        }); };
        leftBox.onChange = [this] { edit ([this] (Region& r) { r.leftHand = leftBox.getSelectedId() - 1; }); };
        rightBox.onChange = [this] { edit ([this] (Region& r) { r.rightHand = rightBox.getSelectedId() - 1; }); };
        convert.onClick = [this] { app.convertPlayerRegion (app.editRegion); };
        progression.onClick = [this]
        {
            juce::PopupMenu m;
            m.addSectionHeader ("Chord progression in " + Chords::keyName (app.song.key, app.song.minor));
            for (int k = 0; k < Chords::numProgressions; ++k) m.addItem (100 + k, Chords::progressions[k].name);
            auto* state = &app;
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (progression), [state] (int r) { if (r >= 100) state->applyProgression (r - 100, false); });
        };
    }

    void sync()
    {
        updating = true;
        if (auto* r = app.song.region (app.editRegion); r != nullptr && r->player != 0)
        {
            if (r->player != shownKind)
            {
                shownKind = r->player;
                fill (style, Players::styles (shownKind)); fill (leftBox, Players::leftHandChoices (shownKind)); fill (rightBox, Players::rightHandChoices (shownKind));
            }
            style.setSelectedId (r->style + 1, juce::dontSendNotification);
            leftBox.setSelectedId (r->leftHand + 1, juce::dontSendNotification);
            rightBox.setSelectedId (r->rightHand + 1, juce::dontSendNotification);
            intensity.setValue (r->intensity, juce::dontSendNotification);
            swing.setValue (r->swing, juce::dontSendNotification);
            length.setValue (r->noteLength, juce::dontSendNotification);
            length.setEnabled (r->player != Players::Drums);
        }
        updating = false;
        repaint();
    }

    void resized() override
    {
        auto r = getLocalBounds().withTrimmedTop (30 + previewH + 8).reduced (20, 8);
        auto col1 = r.removeFromLeft (200);
        nameRect = col1.removeFromTop (40);
        col1.removeFromTop (18);
        style.setBounds (col1.removeFromTop (26)); col1.removeFromTop (10);
        progression.setBounds (col1.removeFromTop (24)); col1.removeFromTop (6);
        convert.setBounds (col1.removeFromTop (24));
        r.removeFromLeft (30);
        auto col2 = r.removeFromLeft (70);
        intensityLabel = col2.removeFromTop (18);
        intensity.setBounds (col2.withSizeKeepingCentre (30, juce::jmin (col2.getHeight(), 150)).withY (col2.getY()));
        r.removeFromLeft (30);
        panel = r.removeFromLeft (juce::jmin (r.getWidth(), 520)).withHeight (juce::jmin (r.getHeight(), 170));
        auto p = panel.reduced (18, 14);
        auto hands = p.removeFromLeft (p.getWidth() - 190);
        auto l = hands.removeFromLeft (hands.getWidth() / 2 - 8); hands.removeFromLeft (16);
        leftLabel = l.removeFromTop (20); l.removeFromTop (6); leftBox.setBounds (l.removeFromTop (26));
        rightLabel = hands.removeFromTop (20); hands.removeFromTop (6); rightBox.setBounds (hands.removeFromTop (26));
        p.removeFromLeft (24);
        auto k1 = p.removeFromLeft (76), k2 = p.removeFromLeft (76);
        swingLabel = k1.removeFromTop (18); swing.setBounds (k1.removeFromTop (60).withSizeKeepingCentre (56, 56));
        lengthLabel = k2.removeFromTop (18); length.setBounds (k2.removeFromTop (60).withSizeKeepingCentre (56, 56));
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::panel);
        g.setColour (Theme::panel2); g.fillRect (0, 0, getWidth(), 30);
        g.setColour (Theme::line); g.fillRect (0, 29, getWidth(), 1);
        Track* owner = nullptr;
        auto* r = app.song.region (app.editRegion, &owner);
        if (r == nullptr || r->player == 0) return;
        const auto col = juce::Colour (0xffe6c14b);
        g.setColour (Theme::text); g.setFont (Theme::font (12.0f, true));
        g.drawText (juce::String (Players::kindName (r->player)) + "   |   " + owner->name + "   |   follows the chord track", 12, 0, getWidth() - 24, 30, juce::Justification::centredLeft, true);

        // preview of what the player will play
        juce::Rectangle<int> pv (12, 36, getWidth() - 24, previewH);
        g.setColour (juce::Colour (0xff2b2610)); g.fillRoundedRectangle (pv.toFloat(), 5.0f);
        const double ppb = pv.getWidth() / juce::jmax (1.0, r->length), bar = app.song.barBeats();
        g.setFont (Theme::font (10.0f, true));
        for (double b = 0; b < r->length - 1.0e-6; b += bar)
        {
            const int x = pv.getX() + (int) (b * ppb);
            g.setColour (col.withAlpha (0.25f)); g.fillRect (x, pv.getY(), 1, pv.getHeight());
            g.setColour (col.withAlpha (0.9f));
            g.drawText (Chords::name (Chords::at (app.song, r->start + b)), x + 4, pv.getY() + 1, 60, 13, juce::Justification::centredLeft);
        }
        if (! r->notes.empty())
        {
            int lo = 127, hi = 0;
            for (auto& n : r->notes) { lo = juce::jmin (lo, n.pitch); hi = juce::jmax (hi, n.pitch); }
            const float span = (float) juce::jmax (12, hi - lo + 1), h = (float) pv.getHeight() - 20.0f;
            for (auto& n : r->notes)
            {
                g.setColour (col.withAlpha (0.45f + 0.5f * (float) n.velocity / 127.0f));
                g.fillRect ((float) pv.getX() + (float) (n.start * ppb), (float) pv.getY() + 16.0f + (float) (hi - n.pitch) / span * (h - 3.0f),
                            juce::jmax (2.0f, (float) (n.length * ppb) - 1.0f), 3.0f);
            }
        }
        g.setColour (Theme::dim); g.setFont (Theme::font (11.0f));
        g.drawText (Players::kindName (r->player), nameRect.withHeight (18), juce::Justification::centredLeft);
        g.setColour (col); g.setFont (Theme::font (14.0f, true));
        g.drawText (style.getText(), nameRect.withTrimmedTop (18), juce::Justification::centredLeft);
        g.setColour (Theme::dim); g.setFont (Theme::font (11.0f));
        g.drawText ("Style", nameRect.getX(), nameRect.getBottom() + 2, 100, 16, juce::Justification::centredLeft);
        g.drawText ("Intensity", intensityLabel, juce::Justification::centred);
        g.setColour (juce::Colour (0xff191a1f)); g.fillRoundedRectangle (panel.toFloat(), 8.0f);
        g.setColour (Theme::text); g.setFont (Theme::font (11.5f, true));
        g.drawText (Players::leftLabel (r->player), leftLabel, juce::Justification::centredLeft);
        g.drawText (Players::rightLabel (r->player), rightLabel, juce::Justification::centredLeft);
        g.setColour (Theme::dim); g.setFont (Theme::font (11.0f));
        g.drawText ("Swing", swingLabel, juce::Justification::centred);
        g.drawText ("Note Length", lengthLabel, juce::Justification::centred);
    }

private:
    AppState& app;
    juce::ComboBox style, leftBox, rightBox;
    juce::Slider intensity, swing, length;
    juce::TextButton convert { "Convert to MIDI Region" }, progression { "Chord Progression..." };
    juce::Rectangle<int> nameRect, intensityLabel, panel, leftLabel, rightLabel, swingLabel, lengthLabel;
    int shownKind = 0;
    bool updating = false;
    static constexpr int previewH = 74;

    static void fill (juce::ComboBox& box, const juce::StringArray& items)
    {
        box.clear (juce::dontSendNotification);
        for (int i = 0; i < items.size(); ++i) box.addItem (items[i], i + 1);
    }
    void edit (std::function<void (Region&)> fn, bool undoStep = true)
    {
        if (updating) return;
        if (auto* r = app.song.region (app.editRegion)) { if (undoStep) app.begin(); fn (*r); app.changed(); }
    }
};
