#pragma once
#include "PluginBrowser.h"
#include "Accessible.h"
#include "EditorsUI.h"

// ============================================================================
// Mixer: channel strips laid out in labelled rows
// ============================================================================
namespace Mix
{
    constexpr int fxSlots = 4, sendSlots = 2, slotH = 19, stripW = 72, labelW = 90;

    struct Rows
    {
        juce::Rectangle<int> setting, eq, gr, midi, input, fx, sends, output, group, automation, icon, pan, db, fader, ms, ri, name, num, trim;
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
        static Rows ofLogic (juce::Rectangle<int> b, int level, bool inspector = false, int sendRows = 1, int fxCount = 0)
        {
            // every height and gap below was measured from Logic Pro's mixer (points): Setting 17, gain reduction 9, EQ 29, MIDI FX 17, input 17, effect slots 17 at a 19 pitch,
            // sends 17, output 17, group 18, automation 17, icon 22, pan 36, level boxes 18, then the fader; at the bottom R|I 16, M|S 17 and the 24 pt name bar
            Rows r; const int pad = b.getWidth() >= 100 ? (b.getWidth() - 72) / 2 : 5;
            auto body = b.reduced (pad, 0);
            const bool iconOn = level >= 3 && ! inspector, eqOn = level >= 2, midiOn = level >= 1;
            int y = b.getY() + (inspector ? 6 : 39);
            if (! inspector) r.trim = { body.getX(), y - 23, body.getWidth(), 17 };
            auto row = [&] (int h) { return juce::Rectangle<int> (body.getX(), y, body.getWidth(), h); };
            r.setting = row (17); y += 21;
            if (eqOn) { r.gr = row (9); y += 13; r.eq = row (29); y += 34; }
            if (midiOn) { r.midi = row (17); y += 26; }
            r.input = row (17); y += 26;
            // the bottom of the strip, worked out first, tells how many effect slots there is room for
            int by = b.getBottom();
            if (! inspector) { r.num = { b.getX(), by - 12, b.getWidth(), 12 }; by -= 12; }
            r.name = { b.getX(), by - 24, b.getWidth(), 24 }; by -= 24 + 5;
            r.ms = { body.getX(), by - 17, body.getWidth(), 17 }; by -= 17 + 6;
            if (! inspector) { r.ri = { body.getX(), by - 16, body.getWidth(), 16 }; by -= 16 + 6; }
            const int sendsN = juce::jlimit (1, 3, sendRows);
            const int lower = (sendsN * 19 + 7) + 22 + 24 + 24 + (iconOn ? 35 : 6) + 41 + 18 + 22;       // from the sends down to the top of the fader
            const int spare = by - (y + 6 + lower + 100);                                                    // room beyond a 100 pt fader
            const int nfx = juce::jmax (fxCount + 1, inspector ? 2 : juce::jmax (2, 2 + juce::jmax (0, spare - 90) / 17));          // every effect gets its own slot, one below the other, plus an empty one
            r.fx = { body.getX(), y, body.getWidth(), nfx * 17 }; y += nfx * 17 + 8;
            r.sends = { body.getX(), y, body.getWidth(), sendsN * 19 - 2 }; y += sendsN * 19 + 7;
            r.output = row (17); y += 22;
            r.group = row (18); y += 24;
            r.automation = row (17); y += 24;
            if (iconOn) { r.icon = row (22); y += 35; } else y += 6;
            r.pan = { body.getX(), y, body.getWidth(), 36 }; y += 41;
            r.db = row (18); y += 18 + 22;
            r.fader = { b.getX(), y, b.getWidth(), juce::jmax (40, by - y) };
            return r;
        }
        static int minHeight (int level, bool inspector = false, int fxCount = 0)
        {
            for (int h = 260; h < 2400; ++h) { auto r = ofLogic ({ 0, 0, stripW, h }, level, inspector, 1, fxCount); if (r.fader.getHeight() >= 90) return h; }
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
        fader.getProperties().set ("logicFader", true); pan.getProperties().set ("logicKnob", true); fader.setTitle ("Volume"); fader.setDescription ("Channel fader"); pan.setTitle ("Pan"); pan.setDescription ("Channel pan");
        fader.onDragStart = [this] { app.begin(); if (! master) app.autoGesture (trackId, 0, true); };
        fader.onDragEnd = [this] { if (! master) app.autoGesture (trackId, 0, false); };
        fader.onValueChange = [this]
        {
            if (app.sendsOnFaders != 0 && ! master)          // Sends on Faders: the fader is the level of the send to the chosen bus
            {
                if (auto* t = app.song.track (trackId); t != nullptr && t->kind != Track::Bus && trackId != app.sendsOnFaders)
                {
                    Send* sd = nullptr; for (auto& x : t->sends) if (x.bus == app.sendsOnFaders) sd = &x;
                    if (sd == nullptr) { t->sends.push_back ({ app.sendsOnFaders, 0.0f }); sd = &t->sends.back(); }
                    sd->level = (float) fader.getValue(); app.changed();
                }
                return;
            }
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
            if (app.sendsOnFaders != 0) { float lv = 0.0f; for (auto& x : t->sends) if (x.bus == app.sendsOnFaders) lv = x.level; fader.setValue (lv, juce::dontSendNotification); }
            else
            fader.setValue (Theme::gainToPos (app.shownVolume (*t)), juce::dontSendNotification);
            pan.setValue (app.shownPan (*t), juce::dontSendNotification);
        }
        repaint();
    }

    void resized() override
    {
        if (logicMode())
        {
            rows = Mix::Rows::ofLogic (getLocalBounds(), density, inspectorStyle, wantedSendRows(), wantedFx());
            pan.setBounds (rows.pan.withSizeKeepingCentre (36, 36));
            const int gx = getWidth() >= 80 ? getWidth() / 2 - 17 : 17;           // the groove sits 17 pt from the strip's left edge (centred when the strip is wider)
            const float cx = (float) gx; groove = juce::Rectangle<float> (cx - 1.0f, (float) rows.fader.getY() + 1.0f, 2.0f, (float) rows.fader.getHeight() - 2.0f);
            fader.setBounds ((int) cx - 17, rows.fader.getY() - 17, 34, rows.fader.getHeight() + 34);        // the slider's travel (its thumb radius is 18) equals the groove
            scaleRect = juce::Rectangle<int> (gx + 23, rows.fader.getY(), 36, rows.fader.getHeight());
            meterRect = juce::Rectangle<int> (gx + 28, rows.fader.getY() - 1, 12, rows.fader.getHeight() + 2);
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
            Theme::drawRecessedSlot (g, rows.eq.toFloat(), 3.0f);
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
                if (inspectorStyle) { g.setColour (juce::Colour (0xffc4c4c4)); g.setFont (Theme::font (11.5f)); g.drawText ("EQ", rows.eq, juce::Justification::centred); }
            }
            Theme::drawRecessedSlot (g, rows.gr.toFloat(), 1.5f);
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
            pk = pkR = 0; if (auto* st = app.engine.strip (trackId)) { pk = st->peak.load(); pkR = st->peakR.load(); if (app.preFaderMeters) { const float gg = juce::jmax (0.02f, st->gain * (st->muted ? 0.0f : 1.0f) + (st->muted ? 0.02f : 0.0f)); pk = juce::jmin (1.5f, pk / gg); pkR = juce::jmin (1.5f, pkR / gg); } }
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
        if (inspectorStyle) { g.setColour (Theme::text); g.setFont (Theme::font (13.0f)); g.drawText (name, rows.name, juce::Justification::centred, true); return; }
        
        g.setColour (Theme::text); g.setFont (Theme::font (12.5f));
        g.drawText (name, rows.name.reduced (3, 0), juce::Justification::centred, true);
    }

    static juce::Colour inkFor (juce::Colour c) { return c.getPerceivedBrightness() > 0.62f ? juce::Colour (0xff101012) : juce::Colours::white; }

    /** The short names Logic prints in a slot (Comp, Chan EQ, Chroma ...). */
    static juce::String shortFxName (const juce::String& n)
    {
        static const char* const m[][2] = { { "Compressor", "Comp" }, { "Channel EQ", "Chan EQ" }, { "ChromaVerb", "Chroma" }, { "Linear Phase EQ", "Linear EQ" }, { "Noise Gate", "Gate" }, { "Space Designer", "Space" }, { "Adaptive Limiter", "Adapt Lim" }, { "Bass Amp Designer", "Bass Amp" }, { "EVOC 20 TrackOscillator", "EVOC Track" }, { "EVOC 20 Filterbank", "EVOC Bank" }, { "Modulation Delay", "Mod Delay" } };
        for (auto& e : m) if (n == e[0]) return e[1];
        return n;
    }
    /** Position (0 = top of the meter, 1 = bottom) of a level in dB below full scale, using the marks Logic prints beside its meter. */
    static float logicMeterFrac (float dbBelow)
    {
        static const float db[] = { 0, 3, 6, 9, 12, 15, 18, 21, 24, 30, 35, 40, 45, 50, 60 }, fr[] = { 0.018f, 0.082f, 0.147f, 0.212f, 0.274f, 0.338f, 0.4f, 0.469f, 0.534f, 0.620f, 0.692f, 0.76f, 0.832f, 0.904f, 0.982f };
        if (dbBelow <= 0.0f) return 0.0f;
        for (int i = 1; i < 15; ++i) if (dbBelow <= db[i]) return fr[i - 1] + (fr[i] - fr[i - 1]) * (dbBelow - db[i - 1]) / (db[i] - db[i - 1]);
        return 1.0f;
    }

    /** The strip as Logic draws it: mid-grey, with raised bevel buttons, flat recessed slots, the ridged fader cap, a dark meter and a solid colour name bar. */
    void paintLogic (juce::Graphics& g)
    {
        auto* t = app.song.track (trackId);
        auto* fx = app.fxList (trackId);
        if (fx == nullptr) return;
        const bool sel = ! master && trackId == app.selTrack;
        const juce::Colour tc = master ? juce::Colour (0xff6a3fb0) : Theme::track (t != nullptr ? t->colour : 0);
        const bool insp = inspectorStyle;
        const juce::Colour ink = juce::Colour (0xffe9e9e9), dimInk = juce::Colour (0xff9a9a9a);
        g.setColour (sel && ! insp ? juce::Colour (0xff6f6f6f) : Theme::panel); g.fillRect (getLocalBounds());
        g.setColour (juce::Colour (0xff464646)); g.fillRect (getWidth() - 1, 0, 1, getHeight());                      // the 1 pt separator between strips

        auto bevel = [&] (juce::Rectangle<int> r, const juce::String& text, juce::Colour body, juce::Colour textCol, float fs = 12.5f)
        {
            Theme::drawBevelButton (g, r.toFloat(), body);
            g.setColour (textCol); g.setFont (Theme::font (fs)); g.drawText (text, r.reduced (3, 0), juce::Justification::centred, true);
        };
        auto emptySlot = [&] (juce::Rectangle<int> r, const char* label = nullptr)
        {
            Theme::drawRecessedSlot (g, r.toFloat());
            if (insp && label != nullptr) { g.setColour (dimInk); g.setFont (Theme::font (10.5f)); g.drawText (label, r, juce::Justification::centred); }
        };

        // input gain field above the Setting button (audio tracks)
        if (! insp && sel && t != nullptr && t->kind == Track::Audio && ! rows.trim.isEmpty())
        {
            auto f = rows.trim.toFloat(); auto num = f.withTrimmedRight (21.0f);
            g.setColour (juce::Colour (0xff363636)); g.fillRoundedRectangle (num, 1.5f);
            g.setColour (juce::Colours::white); g.setFont (Theme::font (11.0f)); g.drawText ("0", num.toNearestInt(), juce::Justification::centred);
            auto k = juce::Rectangle<float> (f.getRight() - 17.0f, f.getY(), 17.0f, 17.0f).reduced (1.0f);
            g.setColour (juce::Colour (0xff6fa0e8)); g.drawEllipse (k, 1.6f); g.setColour (juce::Colour (0xff8a8a8a)); g.fillEllipse (k.reduced (2.2f));
        }
        bevel (rows.setting, "Setting", juce::Colour (0xff676767), ink);

        if (! rows.eq.isEmpty()) paintEq (g, fx);

        if (! master && t != nullptr)
        {
            if (! rows.midi.isEmpty())
            {
                const bool inst = t->kind == Track::Instrument;
                if (inst && (t->arpOn || t->chordOn)) bevel (rows.midi, t->arpOn ? "Arpeggiator" : "Chord Trigger", juce::Colour (0xff3b74d0), juce::Colours::white, 10.0f);
                else if (inst) emptySlot (rows.midi, "MIDI FX");
            }
            // input: the instrument in green, or the audio source with one ring (mono) or two linked rings (stereo)
            {
                const bool inst = t->kind == Track::Instrument;
                const juce::String src = inst ? TrackHeaders::soundName (*t) : (t->kind == Track::Audio ? (t->input < 0 ? juce::String ("In 1+2") : "In " + juce::String (t->input + 1)) : juce::String ("Bus"));
                if (inst) bevel (rows.input, src, juce::Colour (0xff478945), juce::Colours::white);
                else
                {
                    Theme::drawBevelButton (g, rows.input.toFloat(), juce::Colour (0xff676767));
                    auto f = formatRect.toFloat().withHeight ((float) rows.input.getHeight()); f.setY ((float) rows.input.getY());
                    g.setColour (ink);
                    if (t->stereo && t->kind != Track::Audio) { g.drawEllipse (rows.input.getCentreX() - 7.5f, rows.input.getCentreY() - 4.0f, 8.0f, 8.0f, 1.1f); g.drawEllipse (rows.input.getCentreX() - 1.0f, rows.input.getCentreY() - 4.0f, 8.0f, 8.0f, 1.1f); }
                    else
                    {
                        g.drawEllipse (f.getX() + 6.0f, f.getCentreY() - 3.5f, 7.0f, 7.0f, 1.1f);
                        g.setColour (juce::Colours::black.withAlpha (0.35f)); g.fillRect (f.getX() + 18.0f, f.getY() + 2.0f, 0.8f, f.getHeight() - 4.0f);
                        g.setColour (ink); g.setFont (Theme::font (11.0f)); g.drawText (src, rows.input.withTrimmedLeft (20).reduced (1, 0), juce::Justification::centred, true);
                    }
                }
            }
        }

        // effect slots
        const int shown = numFx(), hidden = hiddenEffects();
        for (int i = 0; i < shown; ++i)
        {
            auto r = fxRect (i);
            if (hidden > 0 && i == shown - 1) { bevel (r, "+   " + juce::String (hidden) + " more", juce::Colour (0xff5b5b5b), ink, 10.5f); continue; }
            if (i < (int) fx->size())
            {
                const bool off = (*fx)[(size_t) i].bypass;
                bevel (r, shortFxName ((*fx)[(size_t) i].name), off ? juce::Colour (0xff2c2c2c) : juce::Colour (0xff3a3a3a), off ? dimInk : juce::Colours::white, 12.5f);
            }
            else if (i == (int) fx->size() || (insp && i == (int) fx->size())) emptySlot (r, i == (int) fx->size() ? "Audio FX" : nullptr);
        }

        if (! master && t != nullptr)
        {
            // sends: a slot with a small level circle
            const int sendShown = numSends();
            for (int i = 0; i < sendShown; ++i)
            {
                auto r = sendRect (i);
                auto slotR = r.withTrimmedRight (22); auto circ = juce::Rectangle<int> (r.getRight() - 16, r.getY() + 1, 15, 15);
                if (t->kind == Track::Bus || i >= (int) t->sends.size())
                {
                    if (i == (int) t->sends.size() && t->kind != Track::Bus) { emptySlot (slotR, "Sends"); Theme::drawRecessedSlot (g, circ.toFloat(), 7.5f); }
                    continue;
                }
                auto& sd = t->sends[(size_t) i];
                bevel (slotR, [&] { auto* b = app.song.track (sd.bus); return b != nullptr ? b->name : juce::String ("Bus"); }(), sd.pre ? juce::Colour (0xffc7782a) : juce::Colour (0xff676767), ink, 10.5f);
                Theme::drawRecessedSlot (g, circ.toFloat(), 7.5f);
                juce::Path arc; arc.addCentredArc ((float) circ.getCentreX(), (float) circ.getCentreY(), 5.5f, 5.5f, 0.0f, -2.3f, -2.3f + 4.6f * Theme::gainToPos (sd.level), true);
                g.setColour (juce::Colour (0xff62d250)); g.strokePath (arc, juce::PathStrokeType (1.6f));
            }
            // output
            {
                auto* out = app.song.track (t->output);
                bevel (rows.output, out != nullptr ? out->name : app.song.pget ("ioMain", "").toString().isNotEmpty() ? app.song.pget ("ioMain", "").toString() : (t->kind == Track::Bus || master ? juce::String ("Stereo Out") : juce::String ("Stereo Out")), juce::Colour (0xff676767), ink);
            }
            emptySlot (rows.group, "Group");
            if (t->group > 0) { g.setColour (ink); g.setFont (Theme::font (10.5f)); g.drawText ("Group " + juce::String (t->group), rows.group, juce::Justification::centred); }
            // automation mode
            {
                const int mode = t->autoMode;
                bevel (rows.automation, AppState::autoModeName (mode), juce::Colour (0xff676767), mode == 1 ? juce::Colour (0xff86e08a) : mode >= 2 ? juce::Colour (0xffff9a8a) : ink);
            }
            // icon: a solid rounded tile in the track colour with the glyph in dark grey
            if (! rows.icon.isEmpty())
            {
                auto ic = rows.icon.withSizeKeepingCentre (29, 21).toFloat();          // Logic Pro 13: the picture in the track colour, no tile
                TrackHeaders::paintKindIcon (g, *t, ic.withSizeKeepingCentre (26.0f, 20.0f), tc.brighter (0.15f), false);
            }
        }
        else if (master)
        {
            emptySlot (rows.group);
            bevel (rows.automation, AppState::autoModeName (1), juce::Colour (0xff676767), juce::Colour (0xff86e08a));
            if (! rows.icon.isEmpty()) { auto ic = rows.icon.withSizeKeepingCentre (29, 21).toFloat(); g.setColour (juce::Colour (0xff9a6af0)); g.fillRoundedRectangle (ic.withSizeKeepingCentre (20.0f, 20.0f), 5.0f); }
        }

        // level boxes
        float gain = app.song.master;
        float pk = app.engine.masterPeakL.load(), pkR = app.engine.masterPeakR.load();
        bool stereo = true;
        if (t != nullptr)
        {
            gain = app.shownVolume (*t); stereo = t->stereo;
            pk = pkR = 0; if (auto* st = app.engine.strip (trackId)) { pk = st->peak.load(); pkR = st->peakR.load(); if (app.preFaderMeters) { const float gg = juce::jmax (0.02f, st->gain * (st->muted ? 0.0f : 1.0f) + (st->muted ? 0.02f : 0.0f)); pk = juce::jmin (1.5f, pk / gg); pkR = juce::jmin (1.5f, pkR / gg); } }
        }
        holdL = juce::jmax (pk, holdL * 0.992f); holdR = juce::jmax (pkR, holdR * 0.992f);
        hold = juce::jmax (hold, pk, pkR);
        {
            auto dbl = rows.db.withWidth (27), dbr = rows.db.withTrimmedLeft (rows.db.getWidth() - 27);
            if (master || (t != nullptr && t->kind == Track::Bus && false)) { dbl = rows.db; }
            g.setColour (juce::Colour (0xff363636)); g.fillRoundedRectangle (dbl.toFloat(), 1.5f);
            g.setColour (juce::Colours::white); g.setFont (Theme::font (11.5f)); g.drawText (Theme::dbText (gain), dbl, juce::Justification::centred);
            if (! master)
            {
                g.setColour (hold > 1.0f ? juce::Colour (0xff7a1c1c) : juce::Colour (0xff363636)); g.fillRoundedRectangle (dbr.toFloat(), 1.5f);
                if (hold > 0.001f) { g.setColour (hold > 1.0f ? juce::Colours::white : juce::Colour (0xff6fe07a)); g.drawText (Theme::dbText (hold), dbr, juce::Justification::centred); }
            }
        }

        // fader: scale ticks, groove, cap
        {
            const float gt = groove.getY(), gb = groove.getBottom(), gh = gb - gt, cx = groove.getCentreX();
            auto yOf = [&] (float db) { return gb - Theme::gainToPos (std::pow (10.0f, db / 20.0f)) * gh; };
            g.setColour (juce::Colour (0xff9a9a9a));
            static const float majors[] = { 3.0f, 0.0f, -3.0f, -6.0f, -10.0f, -15.0f, -20.0f, -30.0f, -40.0f };
            for (float db = 2.0f; db >= -10.0f; db -= 1.0f) { const bool maj = std::fmod (std::abs (db), 3.0f) < 0.01f || db == -10.0f; const float y = yOf (db); if (y < gt - 1.0f) continue; g.fillRect (cx - 15.0f + (maj ? 0.0f : 7.0f), y - 0.35f, maj ? 11.0f : 4.0f, 0.7f); }
            for (float db : { -15.0f, -20.0f, -30.0f, -40.0f }) g.fillRect (cx - 15.0f, yOf (db) - 0.35f, 11.0f, 0.7f);
            for (float db : { -12.0f, -13.0f, -14.0f, -16.0f, -17.0f, -18.0f, -19.0f, -22.0f, -25.0f, -35.0f }) g.fillRect (cx - 8.0f, yOf (db) - 0.35f, 4.0f, 0.7f);
            for (float db = -11.0f; db >= -40.0f; db -= 1.0f) g.fillRect (cx - 8.0f, yOf (db) - 0.3f, 4.0f, 0.6f);          // the dense minor ticks of the lower scale
            g.fillRect (cx - 15.0f, gb - 0.7f, 11.0f, 0.7f);
            (void) majors;
            g.setColour (juce::Colour (0xff393939)); g.fillRoundedRectangle (groove.withX (cx - 1.0f).withWidth (2.0f), 1.0f);
            const float fy = gb - (float) fader.getValue() * gh;
            g.setColour (juce::Colours::white); g.fillRect (cx - 15.0f, yOf (0.0f) - 0.4f, 6.5f, 0.8f);                // the 0 dB tick is white where the cap passes it
            Theme::drawLogicFaderCap (g, cx, fy);
        }
        // level scale and meter
        {
            auto mr = meterRect.toFloat();
            g.setColour (juce::Colour (0xff383838)); g.fillRoundedRectangle (mr, 1.5f);
            auto inner = mr.reduced (0.0f, 2.0f);
            auto fill = [&] (juce::Rectangle<float> col, float lvl)
            {
                const float db = juce::Decibels::gainToDecibels (lvl, -80.0f);
                const float f = 1.0f - logicMeterFrac (-db) ;
                const float h = juce::jmax (0.0f, inner.getHeight() * (lvl > 0.0001f ? juce::jlimit (0.0f, 1.0f, 1.0f - logicMeterFrac (-juce::jmin (0.0f, db))) : 0.0f));
                juce::ignoreUnused (f);
                g.setColour (db > -3.0f ? juce::Colour (0xffe8482f) : db > -9.0f ? juce::Colour (0xfff0c83a) : juce::Colour (0xff62d250));
                g.fillRect (col.getX(), inner.getBottom() - h, col.getWidth(), h);
            };
            if (stereo) { fill (inner.withWidth (mr.getWidth() * 0.5f - 0.5f), pk); fill (inner.withTrimmedLeft (mr.getWidth() * 0.5f + 0.5f), pkR); } else fill (inner.withSizeKeepingCentre (5.0f, inner.getHeight()), juce::jmax (pk, pkR));
            if (hold > 0.0005f) { const float hh = juce::Decibels::gainToDecibels (hold, -80.0f); const float y = inner.getY() + inner.getHeight() * logicMeterFrac (-juce::jmin (0.0f, hh)); g.setColour (hh >= 0.0f ? juce::Colour (0xffe8482f) : juce::Colours::white.withAlpha (0.85f)); g.fillRect (mr.getX(), y, mr.getWidth(), 1.0f); }
            g.setColour (juce::Colour (0xff8a8a8a));
            for (int d = 1; d < 60; ++d) g.fillRect (mr.getX() - 1.6f, mr.getY() + 2.0f + (mr.getHeight() - 4.0f) * logicMeterFrac ((float) d) - 0.3f, 1.0f, 0.6f);
            static const int labels[] = { 0, 3, 6, 9, 12, 15, 18, 21, 24, 30, 35, 40, 45, 50, 60 };
            g.setFont (Theme::font (7.5f));
            for (int lb : labels)
            {
                const float y = inner.getY() + inner.getHeight() * logicMeterFrac ((float) lb) ;
                const float yy = mr.getY() + 2.0f + (mr.getHeight() - 4.0f) * (lb == 0 ? 0.0f : logicMeterFrac ((float) lb)) ;
                juce::ignoreUnused (y);
                g.setColour (juce::Colour (0xff9a9a9a));
                g.drawText (juce::String (lb), juce::Rectangle<float> (mr.getX() - 24.0f, yy - 5.5f, 21.0f, 11.0f), juce::Justification::centredRight);
                g.fillRect (mr.getX() - 2.6f, yy - 0.35f, 2.6f, 0.7f);
            }
        }

        if (! master && t != nullptr)
        {
            if (t->kind == Track::Audio && ! rows.ri.isEmpty())
            {
                auto whole = juce::Rectangle<int> (recRect().getX(), recRect().getY(), 26, rows.ri.getHeight());
                Theme::drawBevelButton (g, whole.toFloat(), juce::Colour (0xff676767));
                if (t->arm) { g.setColour (app.recording ? Theme::rec : Theme::rec.darker (0.2f)); g.fillRoundedRectangle (recRect().toFloat().reduced (1.0f), 3.0f); }
                if (t->monitor) { g.setColour (juce::Colour (0xffe59a3a)); g.fillRoundedRectangle (monRect().toFloat().reduced (1.0f), 3.0f); }
                g.setColour (juce::Colours::black.withAlpha (0.4f)); g.fillRect ((float) monRect().getX() - 0.4f, (float) whole.getY() + 2.5f, 0.8f, (float) whole.getHeight() - 5.0f);
                g.setFont (Theme::font (11.0f)); g.setColour (ink); g.drawText ("R", recRect(), juce::Justification::centred); g.drawText ("I", monRect(), juce::Justification::centred);
            }
            else if (t->kind == Track::Bus && ! rows.ri.isEmpty()) { auto b2 = rows.ri.withLeft (rows.ri.getRight() - 26); bevel (b2, "Bnc", juce::Colour (0xff676767), ink, 10.5f); }
            bevel (muteRect(), "M", t->mute ? juce::Colour (0xff5e86d6) : juce::Colour (0xff676767), t->mute ? juce::Colour (0xff101012) : ink, 12.0f);
            if (t->kind != Track::Bus || true) bevel (soloRect(), "S", t->solo ? Theme::solo.darker (0.1f) : juce::Colour (0xff676767), t->solo ? juce::Colour (0xff1a1500) : ink, 12.0f);
        }
        else if (master)
        {
            bevel (muteRect(), "M", juce::Colour (0xff676767), ink, 12.0f);
            bevel (soloRect(), "D", juce::Colour (0xff676767), ink, 12.0f);
        }

        // name bar: a solid block of the track colour
        const juce::String name = master ? juce::String ("Master") : (t != nullptr ? t->name : juce::String());
        g.setColour (juce::Colour (0xff464646)); g.fillRect (rows.name.getX(), rows.name.getY() - 2, rows.name.getWidth(), 2);
        if (! insp) { g.setColour (tc); g.fillRect (rows.name.withTrimmedRight (1)); }      // Logic Pro 13: a solid block of the track colour in the mixer, plain text in the inspector
        g.setColour (juce::Colours::white); g.setFont (Theme::font (13.0f)); g.drawText (Theme::fitMiddle (Theme::font (13.0f), name, rows.name.getWidth() - 8), rows.name.reduced (3, 0), juce::Justification::centred, false);
        if (! rows.num.isEmpty() && ! master) { int idx = 0; for (size_t i = 0; i < app.song.tracks.size(); ++i) if (app.song.tracks[i].id == trackId) idx = (int) i + 1; g.setColour (dimInk); g.setFont (Theme::font (9.5f)); g.drawText (juce::String (idx), rows.num, juce::Justification::centred); }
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
    int sendRowsShared = 1;                      // every strip of the mixer shows the same number of send rows, so the rows line up with the labels
    void setSendRows (int n) { if (n != sendRowsShared) { sendRowsShared = n; resized(); repaint(); } }
    void setInspectorStyle (bool b) { inspectorStyle = b; resized(); repaint(); }
    bool logicMode() const { return ! compact; }
    void setDensity (int d, bool icons) { if (d != density || icons != showIcon) { density = d; showIcon = icons; a11ySig.clear(); resized(); repaint(); } }
    void setCompact (bool c) { if (c != compact) { compact = c; a11ySig.clear(); resized(); repaint(); } }
private:
    juce::Slider pan, fader;
    Mix::Rows rows;
    juce::Rectangle<int> meterRect, scaleRect, formatRect; juce::Rectangle<float> groove;
    int dragSend = -1;
    float hold = 0, holdL = 0, holdR = 0;

    int wantedSendRows() const { return sendRowsShared; }
public:
    void setFxRows (int n) { if (n != fxRowsShared) { fxRowsShared = n; resized(); repaint(); } }
private:
    int wantedFx() { if (inspectorStyle) { auto* fx = app.fxList (trackId); return fx != nullptr ? (int) fx->size() : 0; } return fxRowsShared; }
    int fxRowsShared = 0;
    int lastSendRows = 1;
    int pitch() const { return logicMode() ? 19 : Mix::slotH; }
    int slotHt() const { return logicMode() ? 17 : Mix::slotH; }
    int numFx() const { return logicMode() ? rows.fx.getHeight() / 17 : rows.fx.getHeight() / Mix::slotH; }
    int numSends() const { return logicMode() ? (rows.sends.getHeight() + 2) / 19 : rows.sends.getHeight() / Mix::slotH; }
    juce::Rectangle<int> fxRect (int i) const { return logicMode() ? juce::Rectangle<int> (rows.fx.getX(), rows.fx.getY() + i * 17, rows.fx.getWidth(), 16) : juce::Rectangle<int> (rows.fx.getX(), rows.fx.getY() + i * pitch(), rows.fx.getWidth(), slotHt()); }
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
        juce::ignoreUnused (t);
        return { rows.ri.getRight() - 26 + idx * 13, rows.ri.getY(), 13, rows.ri.getHeight() };
    }
    juce::Rectangle<int> muteRect() const { if (logicMode()) { auto b = rows.ms; return b.removeFromLeft (26); } return msCell (0, numMs()); }
    juce::Rectangle<int> soloRect() const { if (logicMode()) { auto b = rows.ms; return b.removeFromRight (26); } return msCell (1, numMs()); }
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
    /** Two buttons joined into one rounded bar (Logic's M|S and R|I): letters tinted while off, the half filled when on. */
    static void pairBar (juce::Graphics& g, juce::Rectangle<int> l, juce::Rectangle<int> rt, const char* ls, const char* rs, bool lon, bool ron, juce::Colour lcol, juce::Colour rcol, juce::Colour lInk, juce::Colour rInk)
    {
        const bool two = ! rt.isEmpty(); auto whole = (two ? l.getUnion (rt) : l).toFloat();
        g.setColour (juce::Colours::white.withAlpha (0.085f)); g.fillRoundedRectangle (whole, 5.0f);
        g.setColour (juce::Colours::black.withAlpha (0.35f)); g.drawRoundedRectangle (whole.reduced (0.5f), 5.0f, 1.0f);
        auto half = [&] (juce::Rectangle<int> q, const char* t, bool on, juce::Colour fill, juce::Colour ink, bool ls_, bool rs_)
        {
            if (on) { juce::Path p; auto f = q.toFloat().reduced (1.0f); p.addRoundedRectangle (f.getX(), f.getY(), f.getWidth(), f.getHeight(), 4.0f, 4.0f, ls_, rs_, ls_, rs_); g.setColour (fill); g.fillPath (p); }
            g.setColour (on ? juce::Colour (0xff15161a) : ink); g.setFont (Theme::font (11.5f, true)); g.drawText (t, q, juce::Justification::centred);
        };
        half (l, ls, lon, lcol, lInk, true, ! two);
        if (two) { g.setColour (juce::Colours::black.withAlpha (0.4f)); g.fillRect ((float) rt.getX() - 2.5f, (float) rt.getY() + 3.0f, 1.0f, (float) rt.getHeight() - 6.0f); half (rt, rs, ron, rcol, rInk, false, true); }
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
        m.addItem (9999, "Search Instruments...");
        m.addSeparator();
        m.addItem (2, "Built-in Sound Module (General MIDI)");
        m.addItem (3, "Built-in Drum Kit");
        m.addItem (6, "Load SoundFont or DLS Bank into the Sound Module...");
        m.addItem (7, "Use the Default Sounds", true, false);
        m.addItem (4, "Sampler: Load Audio Files...");
        m.addItem (5, "Sampler: Load SFZ File...");
        m.addItem (8, "Drum Rack: Load Samples as Pads (C1 and Up)...");
        m.addSeparator();
        addPluginItems (m, app.engine.known, true, 1000, *found);
        const int id = trackId; auto* state = &app;
        NativeMenu::show (m, juce::PopupMenu::Options().withMousePosition(), [this, state, id, found] (int res)
        {
            auto* t = state->song.track (id);
            if (t == nullptr || res <= 0) return;
            if (res == 9999) { browseInstruments(); return; }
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
            else if (res == 8)
            {
                auto fc = std::make_shared<juce::FileChooser> ("Choose up to 16 drum samples (the first becomes the pad on C1)", juce::File(), Engine::audioFileWildcard());
                fc->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems, [state, id, fc] (const juce::FileChooser& c)
                { if (c.getResults().size() > 0 && state->loadDrumRack (id, c.getResults()) == 0) AppState::showError ("Could not make the drum rack", "None of the files could be read."); });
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
        NativeMenu::show (m, juce::PopupMenu::Options().withMousePosition(), [state, id] (int res)
        {
            auto* tr = state->song.track (id);
            if (tr == nullptr || res <= 0) return;
            state->begin();
            if (res == 50) { tr->monitor = ! tr->monitor; if (tr->monitor) state->engine.enableInputs(); }
            else tr->input = res - 2;
            state->changed();
        });
    }

    /** Opens the searchable plug-in browser for a new effect (or instrument) on this channel. */
    void browseEffects()
    {
        const int id = trackId; auto* state = &app;
        PluginBrowser::show (app, false, juce::Desktop::getMousePosition(), [state, id] (const PluginBrowser::Item& it)
        {
            if (it.builtin) state->addBuiltinEffect (id, it.name); else state->addEffectPlugin (id, it.desc);
        });
    }
    void browseInstruments()
    {
        const int id = trackId; auto* state = &app;
        PluginBrowser::show (app, true, juce::Desktop::getMousePosition(), [state, id] (const PluginBrowser::Item& it) { if (it.builtin) state->setBuiltinInstrument (id, it.name); else state->setInstrumentPlugin (id, it.desc); });
    }

    void effectMenu()
    {
        if (hiddenEffects() == 0) { browseEffects(); return; }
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
        NativeMenu::show (m, juce::PopupMenu::Options().withMousePosition(), [state, id, found, names] (int res)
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
        m.addItem (9998, "Replace with Another Effect...");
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
        NativeMenu::show (m, juce::PopupMenu::Options().withMousePosition(), [state, id, index] (int res)
        {
            if (res == 9998)
            {
                PluginBrowser::show (*state, false, juce::Desktop::getMousePosition(), [state, id, index] (const PluginBrowser::Item& it)
                {
                    if (it.builtin) { const int n = state->addBuiltinEffect (id, it.name, false); state->removeEffect (id, index); if (n > index) state->moveEffect (id, n - 1, index); }
                    else { state->addEffectPlugin (id, it.desc, true); state->removeEffect (id, index); }
                });
                return;
            }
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
        NativeMenu::show (m, juce::PopupMenu::Options().withMousePosition(), [state, id] (int res)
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
        NativeMenu::show (m, juce::PopupMenu::Options().withMousePosition(), [this, state, id, isMaster] (int res)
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
        NativeMenu::show (m, juce::PopupMenu::Options().withMousePosition(), [state, id] (int res)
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
    int level = 3, stripH = 300, sendRows = 1, fxRows = 0;
    void paint (juce::Graphics& g) override
    {
        auto rows = Mix::Rows::ofLogic ({ 0, 0, Mix::stripW, stripH }, level, false, sendRows, fxRows);
        g.fillAll (Theme::panel);
        g.setColour (juce::Colours::black); g.fillRect (getWidth() - 2, 0, 2, getHeight());            // Logic draws a solid black edge where the labels end and the strips begin
        g.setColour (juce::Colour (0xffb4b4b4)); g.setFont (Theme::font (12.0f));
        auto label = [&g, this] (juce::Rectangle<int> r, const char* text)
        {
            if (! r.isEmpty()) g.drawText (text, 0, r.getY(), getWidth() - 14, r.getHeight(), juce::Justification::centredRight);
        };
        label (rows.setting, "Setting"); label (rows.gr, "Gain Reduction"); label (rows.eq, "EQ"); label (rows.midi, "MIDI FX"); label (rows.input, "Input"); label (rows.fx.withHeight (17), "Audio FX");
        label (rows.sends.withHeight (17), "Sends"); label (rows.output, "Output"); label (rows.group, "Group"); label (rows.automation, "Automation"); label (rows.icon, "Track Icon"); label (rows.pan, "Pan"); label (rows.db, "dB"); label (rows.ms, "Mute / Solo"); label (rows.name, "Name");
        // the dB scale of the first strip continues out into the label column
        const float gt = (float) rows.fader.getY() + 1.0f, gb = (float) rows.fader.getBottom() - 1.0f, gh = gb - gt;
        g.setFont (Theme::font (7.5f));
        struct Mark { float db; const char* txt; };
        static const Mark marks[] = { { 3.0f, "3" }, { 0.0f, "0" }, { -3.0f, "-3" }, { -6.0f, "-6" }, { -10.0f, "-10" }, { -15.0f, "-15" }, { -20.0f, "-20" }, { -30.0f, "-30" }, { -40.0f, "-40" } };
        for (auto& m : marks)
        {
            const float y = gb - Theme::gainToPos (std::pow (10.0f, m.db / 20.0f)) * gh;
            g.setColour (m.db == 0.0f ? juce::Colours::white : juce::Colour (0xff9a9a9a));
            g.drawText (m.txt, juce::Rectangle<float> (0.0f, y - 5.5f, (float) getWidth() - 24.0f, 11.0f), juce::Justification::centredRight);
            g.fillRect ((float) getWidth() - 20.0f, y - 0.35f, 18.0f, 0.7f);
        }
        g.setColour (juce::Colour (0xff9a9a9a)); g.drawText (juce::String::fromUTF8 ("\xe2\x88\x9e"), juce::Rectangle<float> (0.0f, gb - 5.5f, (float) getWidth() - 24.0f, 11.0f), juce::Justification::centredRight);
        g.fillRect ((float) getWidth() - 20.0f, gb - 0.35f, 18.0f, 0.7f);
    }
};

/** The bar above the mixer strips: menus, which strips to show (Single, Tracks, All), a filter by kind of track and narrow or wide strips. */
class MixerBar : public juce::Component
{
public:
    explicit MixerBar (AppState& a) : app (a)
    {
        addAndMakeVisible (menus); addAndMakeVisible (sendsBox); syncSends();
        sendsBox.onChange = [this] { const int id = sendsBox.getSelectedId(); app.sendsOnFaders = id >= 100 ? id - 100 : 0; if (onChange) onChange(); repaint(); };
        menus.labels = { "Edit", "Options", "View" };
        menus.onPick = [this] (int i, juce::Rectangle<int> area) { menu (i, area); };
    }
    std::function<void()> onChange;
    OverdubCombo sendsBox;                          // "Sends on Faders:" Off or one of the buses
    void syncSends()
    {
        sendsBox.clear (juce::dontSendNotification); sendsBox.addItem ("Off", 1); int sel = 1;
        for (auto& t : app.song.tracks) if (t.kind == Track::Bus && ! t.isVca) { sendsBox.addItem (t.name, 100 + t.id); if (t.id == app.sendsOnFaders) sel = 100 + t.id; }
        sendsBox.setSelectedId (sel, juce::dontSendNotification);
    }
    juce::Rectangle<int> sendsLabel;
    int view = 1;                                   // 0 = Single, 1 = Tracks, 2 = All
    bool fAudio = true, fInst = true, fBus = true, fMaster = true, showLabels = true, wide = false;
    int filterBits() const { return (fAudio ? 1 : 0) | (fInst ? 2 : 0) | (fBus ? 4 : 0) | (fMaster ? 8 : 0) | (showLabels ? 16 : 0) | (wide ? 32 : 0); }

    void resized() override
    {
        menus.setBounds (9, 7, menus.widthFor(), 23);
        sendsLabel = juce::Rectangle<int> (menus.getRight() + 16, 7, 112, 23); sendsBox.setBounds (sendsLabel.getRight() + 4, 7, 130, 23);
        const int sw = 66;
        seg = juce::Rectangle<int> (getWidth() / 2 - (3 * sw) / 2, 7, 3 * sw, 23);
        int fx = getWidth() - 9;
        for (int i = 1; i >= 0; --i) { fx -= 34; wideR[i] = { fx, 7, 34, 23 }; }
        fx -= 14;
        for (int i = 3; i >= 0; --i) { const int w = i == 3 ? 66 : 56; fx -= w; filt[i] = { fx, 7, w, 23 }; fx -= 4; }
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::panel2.darker (0.1f));
        g.setColour (Theme::line); g.fillRect (0, getHeight() - 1, getWidth(), 1);
        g.setColour (Theme::dim); g.setFont (Theme::font (13.5f)); g.drawText ("Sends on Faders:", sendsLabel, juce::Justification::centredRight);
        const char* vn[3] = { "Single", "Tracks", "All" };
        for (int i = 0; i < 3; ++i)
        {
            auto c = juce::Rectangle<int> (seg.getX() + i * seg.getWidth() / 3, seg.getY(), seg.getWidth() / 3, seg.getHeight());
            if (view == i) { g.setColour (juce::Colour (0xff454545)); g.fillRoundedRectangle (c.toFloat().reduced (2.0f), 6.0f); }
            g.setColour (view == i ? juce::Colours::white : Theme::dim); g.setFont (Theme::font (13.0f)); g.drawText (vn[i], c, juce::Justification::centred);
        }
        const char* fn[4] = { "Audio", "Inst", "Bus", "Master" };
        const bool on[4] = { fAudio, fInst, fBus, fMaster };
        const bool dimmed = view == 2;
        for (int i = 0; i < 4; ++i)
        {
            g.setColour (on[i] ? juce::Colour (0xff0a5fb5) : juce::Colour (0xff373737)); g.fillRoundedRectangle (filt[i].toFloat(), 5.0f);
            g.setColour ((on[i] ? juce::Colours::white : Theme::faint).withMultipliedAlpha (dimmed ? 0.5f : 1.0f)); g.setFont (Theme::font (13.0f));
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
        NativeMenu::show (m, juce::PopupMenu::Options().withTargetScreenArea (area), [this, state] (int r)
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
        viewport.setScrollBarsShown (true, true);
        bar.onChange = [this] { sync(); resized(); };
        startTimerHz (30);
    }

    void sync()
    {
        { juce::String bs; for (auto& t : app.song.tracks) if (t.kind == Track::Bus) bs << t.id << t.name << ";"; if (bs != busSig) { busSig = bs; bar.syncSends(); } }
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
        bar.setBounds (r.removeFromTop (40));
        labels.setVisible (bar.showLabels);
        if (bar.showLabels) labels.setBounds (r.removeFromLeft (Mix::labelW));
        viewport.setBounds (r);
        layout();
    }
    void paint (juce::Graphics& g) override { g.fillAll (Theme::panel); }

private:
    juce::String busSig;
    AppState& app;
    MixerBar bar;
    MixerLabels labels;
    juce::Viewport viewport; juce::Component content;
    juce::OwnedArray<ChannelStrip> strips;
    juce::String signature;
    int frame = 0, lastFxRows = -1;

    void layout()
    {
        const int h = juce::jmax (200, viewport.getHeight() - viewport.getScrollBarThickness() - 2);
        int fxRows = 0; for (auto& t : app.song.tracks) fxRows = juce::jmax (fxRows, (int) t.fx.size()); fxRows = juce::jmax (fxRows, (int) app.song.masterFx.size());
        const int level = Mix::Rows::levelFor (h), stripH = juce::jmax (h, fxRows > 0 ? Mix::Rows::minHeight (level, false, fxRows) : 0);            // a strip with many effects gets taller (the mixer scrolls) so none are hidden
        int sendRows = 1; for (auto& t : app.song.tracks) if (t.kind != Track::Bus) sendRows = juce::jmax (sendRows, juce::jmin (3, (int) t.sends.size() + 1));
        labels.level = level; labels.stripH = stripH; labels.sendRows = sendRows; labels.fxRows = fxRows; labels.repaint();
        int x = 0;
        const int sw = bar.wide ? 96 : Mix::stripW;
        for (auto* s : strips)
        {
            if (s->trackId == Engine::masterId) x += 8;
            s->setSendRows (sendRows); s->setFxRows (fxRows); s->setDensity (level, true);
            s->setBounds (x, 0, sw, stripH);
            x += sw;
        }
        content.setSize (x + 8, stripH);
    }
    void timerCallback() override
    {
        if (! isShowing()) return;
        { int fr = 0; for (auto& t : app.song.tracks) fr = juce::jmax (fr, (int) t.fx.size()); fr = juce::jmax (fr, (int) app.song.masterFx.size()); if (fr != lastFxRows) { lastFxRows = fr; layout(); } }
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
        for (auto* c : std::initializer_list<juce::Component*> { &groupBox, &outBox, &freezeBtn, &hideBtn, &dupBtn }) addChildComponent (*c);
        for (auto* c : { &groupBox, &outBox }) { c->getProperties().set ("plain", true); Theme::noFocus (*c); }
        for (auto* c : { &freezeBtn, &hideBtn, &dupBtn }) Theme::noFocus (*c);
        groupBox.onChange = [this] { if (updating) return; if (auto* t = app.selectedTrack()) app.setGroup (t->id, groupBox.getSelectedId() - 1); };
        outBox.onChange = [this] { if (updating) return; if (auto* t = app.selectedTrack()) app.setOutput (t->id, outBox.getSelectedId() == 1 ? 0 : outBox.getSelectedId() - 1000); };
        freezeBtn.onClick = [this] { if (auto* t = app.selectedTrack()) { const int id = t->id; if (t->frozenFrom != nullptr) app.unfreezeTrack (id); else { juce::String err; if (! app.freezeTrack (id, err)) AppState::showError ("Could not freeze", err); } } };
        hideBtn.onClick = [this] { if (auto* t = app.selectedTrack()) { app.begin(); t->hidden = true; app.selTrack = 0; for (auto& o : app.song.tracks) if (! o.hidden) { app.selTrack = o.id; break; } app.changed(); } };
        dupBtn.onClick = [this] { if (auto* t = app.selectedTrack()) app.duplicateTrack (t->id); };
        for (auto* c : { &quantBox, &patBox, &rateBox, &chordTypeBox }) c->getProperties().set ("plain", true);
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
            if (bpm <= 0) { OdAlert::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Tempo not found", "No steady pulse was found in this audio (it needs a few seconds of rhythmic material)."); return; }
            edit ([bpm] (Region& r) { r.srcBpm = std::round (bpm * 10.0) / 10.0; });
        };
        trackName.setColour (juce::Label::textColourId, Theme::text);
        trackName.setFont (Theme::font (13.5f, true));
        trackName.setEditable (false, true);
        trackName.onTextChange = [this] { if (auto* t = app.selectedTrack()) if (trackName.getText().trim().isNotEmpty()) { app.begin(); t->name = trackName.getText().trim(); app.changed(); } };
        startTimerHz (30);
        startSwift();
    }

   #if JUCE_MAC
    std::unique_ptr<SwiftDialog> sw; juce::String lastJson;
    /** The Inspector's sections in SwiftUI (src/swiftui/Dialogs.swift, kind "inspector"). The JUCE widgets below stay as the model: their values go out as JSON, the events set them and call their handlers. */
    void startSwift()
    {
        if (! SwiftDialog::enabled()) return;
        sw = std::make_unique<SwiftDialog> ("inspector", juce::var (new juce::DynamicObject())); addAndMakeVisible (*sw);
        sw->onEvent = [this] (const juce::String& name, const juce::var& v)
        {
            if (name == "section") { const int i = (int) v["i"]; if (i == 0) app.inspQuickOpen = ! app.inspQuickOpen; else if (i == 1) app.inspRegionOpen = ! app.inspRegionOpen; else if (i == 2) app.inspTrackOpen = ! app.inspTrackOpen; else app.inspFxOpen = ! app.inspFxOpen; app.saveLayout(); sync(); resized(); return; }
            if (name == "colour") { if (auto* t = app.selectedTrack()) { app.begin(); t->colour = (int) v["c"]; app.changed(); } return; }
            auto* c = widget (v["k"].toString()); if (c == nullptr) return;
            if (name == "toggle") { if (auto* b = dynamic_cast<juce::ToggleButton*> (c)) { b->setToggleState ((bool) v["v"], juce::dontSendNotification); if (b->onClick) b->onClick(); } }
            else if (name == "popup") { if (auto* cb = dynamic_cast<juce::ComboBox*> (c)) cb->setSelectedItemIndex ((int) v["i"], juce::sendNotificationSync); }
            else if (name == "begin") { if (auto* s = dynamic_cast<juce::Slider*> (c)) if (s->onDragStart) s->onDragStart(); }
            else if (name == "value") { if (auto* s = dynamic_cast<juce::Slider*> (c)) s->setValue ((double) v["v"], juce::sendNotificationSync); }
            else if (name == "press") { if (auto* b = dynamic_cast<juce::Button*> (c)) if (b->onClick) b->onClick(); }
            sync();
        };
    }
    juce::Component* widget (const juce::String& k)
    {
        struct E { const char* n; juce::Component* c; };
        const E all[] = { { "muteBox", &muteBox }, { "loopBox", &loopBox }, { "quantBox", &quantBox }, { "transpose", &transpose }, { "velocity", &velocity }, { "gain", &gain }, { "pitchBar", &pitchBar }, { "speedBar", &speedBar },
                          { "flexBox", &flexBox }, { "detectBtn", &detectBtn }, { "bpmBar", &bpmBar }, { "formantBox", &formantBox }, { "groupBox", &groupBox }, { "outBox", &outBox }, { "freezeBtn", &freezeBtn }, { "hideBtn", &hideBtn }, { "dupBtn", &dupBtn },
                          { "arpBox", &arpBox }, { "patBox", &patBox }, { "rateBox", &rateBox }, { "octBar", &octBar }, { "gateBar", &gateBar }, { "chordBox", &chordBox }, { "chordTypeBox", &chordTypeBox }, { "trBar", &trBar } };
        for (auto& e : all) if (k == e.n) return e.c;
        return nullptr;
    }
    void pushSwift()
    {
        if (sw == nullptr) return;
        auto* o = new juce::DynamicObject(); juce::var v (o); auto* ws = new juce::DynamicObject();
        static const char* const keys[] = { "muteBox", "loopBox", "quantBox", "transpose", "velocity", "gain", "pitchBar", "speedBar", "flexBox", "detectBtn", "bpmBar", "formantBox", "groupBox", "outBox", "freezeBtn", "hideBtn", "dupBtn", "arpBox", "patBox", "rateBox", "octBar", "gateBar", "chordBox", "chordTypeBox", "trBar" };
        for (auto* k : keys)
        {
            auto* c = widget (k); auto* d = new juce::DynamicObject(); d->setProperty ("vis", c->isVisible()); d->setProperty ("en", c->isEnabled());
            if (auto* b = dynamic_cast<juce::ToggleButton*> (c)) d->setProperty ("v", b->getToggleState());
            else if (auto* cb = dynamic_cast<juce::ComboBox*> (c)) { juce::Array<juce::var> items; for (int i = 0; i < cb->getNumItems(); ++i) items.add (cb->getItemText (i)); d->setProperty ("items", items); d->setProperty ("i", cb->getSelectedItemIndex()); }
            else if (auto* s = dynamic_cast<juce::Slider*> (c)) { d->setProperty ("v", s->getValue()); d->setProperty ("lo", s->getMinimum()); d->setProperty ("hi", s->getMaximum()); d->setProperty ("step", s->getInterval()); d->setProperty ("suffix", s->getTextValueSuffix()); }
            else if (auto* b = dynamic_cast<juce::Button*> (c)) d->setProperty ("text", b->getButtonText());
            ws->setProperty (k, juce::var (d));
        }
        o->setProperty ("w", juce::var (ws));
        Track* owner = nullptr; auto* r = app.song.region (app.selRegion, &owner); auto* t = app.selectedTrack();
        o->setProperty ("quickOpen", app.inspQuickOpen); o->setProperty ("regionOpen", app.inspRegionOpen); o->setProperty ("trackOpen", app.inspTrackOpen); o->setProperty ("fxOpen", app.inspFxOpen); o->setProperty ("fxShown", fxShown);
        o->setProperty ("audio", audioShown); o->setProperty ("hasTrack", t != nullptr); o->setProperty ("helpTitle", helpTitle); o->setProperty ("helpBody", helpBody);
        o->setProperty ("regionName", r != nullptr ? r->name : juce::String ("none selected")); o->setProperty ("trackName", t != nullptr ? t->name : juce::String ("none selected"));
        o->setProperty ("soundName", t != nullptr ? TrackHeaders::soundName (*t) : juce::String());
        juce::Array<juce::var> sw8; for (int c = 0; c < 8; ++c) sw8.add ("#" + Theme::track (c).toDisplayString (false)); o->setProperty ("swatches", sw8);
        o->setProperty ("colour", t != nullptr ? t->colour : 0); o->setProperty ("colourHex", "#" + Theme::track (t != nullptr ? t->colour : 0).toDisplayString (false));
        const auto json = juce::JSON::toString (v, true); if (json == lastJson) return; lastJson = json; sw->update (v);
    }
    void layoutSwift() { if (sw == nullptr) return; const int top = juce::jmax (yStrips(), getHeight() - 580); sw->setBounds (0, 0, getWidth() - 1, juce::jmax (0, top)); for (auto* c : getChildren()) if (c != sw.get() && c != left.get() && c != right.get()) c->setVisible (false); }
   #else
    void startSwift() {}
    void pushSwift() {}
    void layoutSwift() {}
   #endif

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
        {
            const bool show = app.inspTrackOpen && t != nullptr;
            for (auto* c : std::initializer_list<juce::Component*> { &groupBox, &outBox, &freezeBtn, &hideBtn, &dupBtn }) c->setVisible (show);
            if (show)
            {
                groupBox.clear (juce::dontSendNotification); groupBox.addItem ("No Group", 1); for (int g = 1; g <= 8; ++g) groupBox.addItem ("Group " + juce::String (g), g + 1);
                groupBox.setSelectedId (juce::jlimit (0, 8, t->group) + 1, juce::dontSendNotification);
                outBox.clear (juce::dontSendNotification); outBox.addItem ("Stereo Out", 1);
                for (auto& o : app.song.tracks) if (o.kind == Track::Bus && o.id != t->id) outBox.addItem (o.name, 1000 + o.id);
                outBox.setSelectedId (t->output == 0 || app.song.track (t->output) == nullptr ? 1 : 1000 + t->output, juce::dontSendNotification);
                outBox.setEnabled (t->kind != Track::Bus || true);
                freezeBtn.setButtonText (t->frozenFrom != nullptr ? "Unfreeze" : "Freeze"); freezeBtn.setEnabled (t->kind != Track::Bus && (t->frozenFrom != nullptr || ! t->regions.empty()));
            }
        }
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
        pushSwift();
        layoutSwift();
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
        {
            const int y0 = yTrack() + HH;
            groupBox.setBounds (90, y0 + 70, getWidth() - 102, 22); outBox.setBounds (90, y0 + 96, getWidth() - 102, 22);
            const int bw = (getWidth() - 24 - 12) / 3;
            freezeBtn.setBounds (12, y0 + 128, bw, 24); hideBtn.setBounds (12 + bw + 6, y0 + 128, bw, 24); dupBtn.setBounds (12 + 2 * (bw + 6), y0 + 128, bw, 24);
        }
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
        layoutSwift();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        auto hit = [&e] (int y) { return e.y >= y && e.y < y + HH; };
        if (app.inspTrackOpen && e.y > yTrack() + HH && e.y < yTrack() + HH + 66)
        {
            if (auto* t = app.selectedTrack()) for (int c = 0; c < 8; ++c) if (swatch (c).expanded (4.0f).contains (e.position)) { app.begin(); t->colour = c; app.changed(); return; }
        }
        if (hit (0)) app.inspQuickOpen = ! app.inspQuickOpen;
        else if (hit (yRegion())) app.inspRegionOpen = ! app.inspRegionOpen;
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
            g.setColour (juce::Colours::white.withAlpha (0.045f)); g.fillRect (0, y, getWidth() - 1, HH - 1);          // the section bar, a step lighter as in Logic
            g.setColour (Theme::line); g.fillRect (0, y + HH - 1, getWidth() - 1, 1); g.fillRect (0, y, getWidth() - 1, 1);
            g.setColour (Theme::text); g.setFont (Theme::font (15.0f, true));
            const juce::String nice = title == "Quick Help" ? title : title + ":";
            const int tw = (int) juce::GlyphArrangement::getStringWidth (Theme::font (15.0f, true), nice);
            g.drawText (nice, 12, y, tw + 4, HH - 1, juce::Justification::centredLeft);
            g.setColour (Theme::dim); g.setFont (Theme::font (15.0f));
            g.drawText (value, 12 + tw + 8, y, getWidth() - 12 - tw - 8 - 34, HH - 1, juce::Justification::centredLeft, true);
            juce::Path p; const float cx = (float) getWidth() - 24.0f, cy = (float) y + (float) (HH - 1) * 0.5f;
            if (open) { p.startNewSubPath (cx - 4.5f, cy - 2.5f); p.lineTo (cx, cy + 2.5f); p.lineTo (cx + 4.5f, cy - 2.5f); }
            else { p.startNewSubPath (cx - 2.5f, cy - 4.5f); p.lineTo (cx + 2.5f, cy); p.lineTo (cx - 2.5f, cy + 4.5f); }
            g.setColour (Theme::dim); g.strokePath (p, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };
        header (0, "Quick Help", {}, app.inspQuickOpen);
        if (app.inspQuickOpen)
        {
            auto box = juce::Rectangle<int> (12, HH + 8, getWidth() - 26, 136);
            g.setColour (juce::Colour (0xfff2f2f2)); g.setFont (Theme::font (13.0f, true)); g.drawText (helpTitle, box.removeFromTop (20), juce::Justification::centredLeft, true);
            g.setColour (juce::Colour (0xffe0e0e0)); g.setFont (Theme::font (13.0f)); g.drawFittedText (helpBody, box, juce::Justification::topLeft, 7);
        }
        header (yRegion(), "Region", r != nullptr ? r->name : juce::String ("none selected"), app.inspRegionOpen);
        if (app.inspRegionOpen)
        {
            g.setColour (Theme::dim); g.setFont (Theme::font (11.5f));
            const bool audio = r != nullptr && r->isAudio();
            const char* labels[7] = { "Playback", audio ? "Gain" : "Quantize", audio ? "Pitch" : "Transpose", audio ? "Speed" : "Velocity", audio ? "Tempo Sync" : "", audio ? "Source Tempo" : "", audio ? "Voice" : "" };
            for (int i = 0; i < 7; ++i) if (labels[i][0] != 0)
            {
                if (i % 2 == 1) { g.setColour (juce::Colours::white.withAlpha (0.03f)); g.fillRect (0, yRegion() + HH + 4 + i * 25, getWidth() - 1, 25); }       // banded rows
                g.setColour (Theme::dim); g.drawText (juce::String (labels[i]) + ":", 0, yRegion() + HH + 6 + i * 25, 80, 22, juce::Justification::centredRight);
            }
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
            { auto tile = juce::Rectangle<float> (10.0f, (float) yTrack() + HH + 5.0f, 34.0f, 34.0f); const auto tc = Theme::track (t->colour).brighter (0.25f);
              g.setGradientFill (juce::ColourGradient (tc.brighter (0.15f), tile.getX(), tile.getY(), tc.darker (0.25f), tile.getX(), tile.getBottom(), false)); g.fillRoundedRectangle (tile, 8.0f);
              g.setColour (juce::Colours::white.withAlpha (0.25f)); g.drawRoundedRectangle (tile.reduced (0.5f), 8.0f, 1.0f);
              TrackHeaders::paintKindIcon (g, *t, tile.reduced (5.0f), juce::Colour (0xe0141518)); }
            g.setColour (Theme::dim); g.setFont (Theme::font (10.5f));
            g.drawText (TrackHeaders::soundName (*t), 52, yTrack() + HH + 28, getWidth() - 62, 16, juce::Justification::centredLeft, true);
            const int y0 = yTrack() + HH;
            g.setFont (Theme::font (11.5f));
            g.drawText ("Colour:", 0, y0 + 42, 80, 22, juce::Justification::centredRight);
            for (int c = 0; c < 8; ++c)
            {
                auto sw = swatch (c); g.setColour (Theme::track (c)); g.fillEllipse (sw);
                if (t->colour == c) { g.setColour (juce::Colours::white); g.drawEllipse (sw.expanded (2.5f), 1.6f); }
            }
            g.setColour (Theme::dim); g.drawText ("Group:", 0, y0 + 70, 80, 22, juce::Justification::centredRight); g.drawText ("Output:", 0, y0 + 96, 80, 22, juce::Justification::centredRight);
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
    OverdubCombo quantBox;
    juce::Slider transpose, velocity, gain, pitchBar, speedBar, bpmBar;
    juce::ToggleButton flexBox { "Follow Project Tempo" }, formantBox { "Keep Formants" };
    juce::TextButton detectBtn { "Detect Tempo" };
    juce::Label trackName;
    OverdubCombo groupBox, outBox; juce::TextButton freezeBtn { "Freeze" }, hideBtn { "Hide" }, dupBtn { "Duplicate" };
    std::unique_ptr<ChannelStrip> left, right;
    juce::String signature;
    bool updating = false;
    static constexpr int HH = 40;
    int bodyRegion() const { return audioShown ? 206 : 126; }
    int bodyTrack() const { return 164; }
    juce::Rectangle<float> swatch (int c) const { return { 90.0f + (float) c * ((float) (getWidth() - 110) / 8.0f), (float) (yTrack() + HH + 46), 14.0f, 14.0f }; }
    int bodyFx() const { return 134; }
    int hQuick() const { return HH + (app.inspQuickOpen ? 150 : 0); }
    int yRegion() const { return hQuick(); }
    int hRegion() const { return HH + (app.inspRegionOpen ? bodyRegion() : 0); }
    int yTrack() const { return yRegion() + hRegion(); }
    int hTrack() const { return HH + (app.inspTrackOpen ? bodyTrack() : 0); }
    int yFx() const { return yTrack() + hTrack(); }
    int hFx() const { return fxShown ? HH + (app.inspFxOpen ? bodyFx() : 0) : 0; }
    int yStrips() const { return yFx() + hFx(); }
    bool audioShown = false, fxShown = false;
    juce::String helpTitle { "Welcome to Quick Help" }, helpBody { "Move the pointer over an item to show its name and function. To hide or show Quick Help, click its title bar." };
    /** Quick Help: the name and tooltip of whatever the pointer is over. */
    void updateHelp()
    {
        auto* c = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse();
        juce::String tip, title;
        for (auto* p = c; p != nullptr && tip.isEmpty(); p = p->getParentComponent()) { if (auto* tc = dynamic_cast<juce::TooltipClient*> (p)) tip = tc->getTooltip(); if (title.isEmpty()) title = p->getTitle(); }
        const juce::String t = tip.isNotEmpty() ? (title.isNotEmpty() ? title : tip.upToFirstOccurrenceOf (":", false, false).upToFirstOccurrenceOf (".", false, false)) : juce::String ("Welcome to Quick Help");
        const juce::String b = tip.isNotEmpty() ? tip : juce::String ("Move the pointer over an item to show its name and function. To hide or show Quick Help, click its title bar.");
        if (t != helpTitle || b != helpBody) { helpTitle = t; helpBody = b; repaint(); }
    }
    juce::ToggleButton arpBox { "Arpeggiator" }, chordBox { "Chord Trigger" };
    OverdubCombo patBox, rateBox, chordTypeBox;
    juce::Slider octBar, gateBar, trBar;

    void setupMidiFx()
    {
        Theme::noFocus (arpBox); Theme::noFocus (chordBox); Theme::noFocus (patBox); Theme::noFocus (rateBox); Theme::noFocus (chordTypeBox);
        patBox.addItem ("Up", 1); patBox.addItem ("Down", 2); patBox.addItem ("Up and Down", 3); patBox.addItem ("Random", 4); patBox.addItem ("As Played", 5); patBox.addItem ("Note Repeat (all held notes)", 6);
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
        s.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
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
        if (app.inspQuickOpen) updateHelp();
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
            NativeMenu::show (m, juce::PopupMenu::Options().withTargetComponent (progression), [state] (int r) { if (r >= 100) state->applyProgression (r - 100, false); });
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
    OverdubCombo style, leftBox, rightBox;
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
