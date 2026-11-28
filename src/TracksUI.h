#pragma once
#include "Accessible.h"
#include "App.h"
#include "Theme.h"

// ============================================================================
// Control bar: view toggles, transport, position display, cycle, metronome
// ============================================================================
#if JUCE_MAC
void overdubToggleFullScreen (void* nsView);
void* overdubControlBarCreate (void (*cb) (void*, int, double), void* ctx);
void* overdubControlBarView (void* handle);
void overdubControlBarSet (void* handle, const char* json);
void overdubControlBarDestroy (void* handle);
void* overdubToolbarCreate (void (*cb) (void*, int, double), void* ctx);
void* overdubToolbarView (void* handle);
void overdubToolbarSet (void* handle, const char* json);
void overdubToolbarDestroy (void* handle);
#endif

class ControlBar : public juce::Component, private juce::Timer
{
public:
    explicit ControlBar (AppState& a) : app (a)
    {
        for (auto* b : { &lib, &insp, &edit, &mix, &home, &stop, &pauseB, &play, &rec, &cycle, &metro, &count, &undoB, &redoB, &screensB, &fullB }) { addAndMakeVisible (b); b->inkBase = Theme::barInk; b->barStyle = true; }
        for (auto* b : { &helpB, &importB, &smartB, &capB, &replB, &clrB, &tunB, &solB, &listB, &noteB, &loopB, &brwB }) { addAndMakeVisible (b); b->inkBase = Theme::barInk; b->barStyle = true; }
        for (auto* b : { &clrB, &solB, &replB }) b->setEnabledLook (false);
        helpB.onClick = [this] { if (app.onMenuCommand) app.onMenuCommand (9994); }; importB.onClick = [this] { if (app.onMenuCommand) app.onMenuCommand (7); };
        smartB.onClick = [this] { app.bottom = app.bottom == BottomPane::smart ? BottomPane::none : BottomPane::smart; app.refresh(); };
        capB.onClick = [this] { if (app.onMenuCommand) app.onMenuCommand (52); }; tunB.onClick = [this] { if (app.onMenuCommand) app.onMenuCommand (9896); };
        listB.onClick = [this] { app.bottom = app.bottom == BottomPane::events ? BottomPane::none : BottomPane::events; app.refresh(); };
        loopB.onClick = [this] { if (app.onMenuCommand) app.onMenuCommand (9899); }; brwB.onClick = [this] { if (app.onMenuCommand) app.onMenuCommand (9899); }; noteB.onClick = [this] { if (app.onMenuCommand) app.onMenuCommand (9895); };
        pauseB.onClick = [this] { app.pausePlayback(); };
        undoB.onClick = [this] { app.undo(); }; redoB.onClick = [this] { app.redo(); };
        screensB.onClick = [this] { screensetMenu(); };
        fullB.onClick = [this] { toggleFullScreen(); };
        lib.setTooltip ("Show or hide the Library"); insp.setTooltip ("Show or hide the Inspector"); edit.setTooltip ("Editors: piano roll, audio editor, event list, Smart Controls"); mix.setTooltip ("Mixer");
        home.setTooltip ("Go to the beginning"); stop.setTooltip ("Stop (Space)"); pauseB.setTooltip ("Pause: stop without going back"); play.setTooltip ("Play (Space)"); rec.setTooltip ("Record (R)");
        cycle.setTooltip ("Cycle on or off (C)"); metro.setTooltip ("Metronome (K)"); count.setTooltip ("Count in (Shift+K)"); undoB.setTooltip ("Undo (Cmd+Z)"); redoB.setTooltip ("Redo (Shift+Cmd+Z)");
        screensB.setTooltip ("Screensets: recall or save the window layout"); fullB.setTooltip ("Full screen");
        play.onColour = Theme::play; rec.onColour = Theme::rec; cycle.onColour = Theme::cycle;
        metro.onColour = juce::Colour (0xff7a5bd6); count.onColour = juce::Colour (0xff7a5bd6);
        lib.onClick = [this] { app.showLibrary = ! app.showLibrary; app.refresh(); };
        insp.onClick = [this] { app.showInspector = ! app.showInspector; app.refresh(); };
        edit.onClick = [this] { app.bottom = (app.bottom != BottomPane::none && app.bottom != BottomPane::mixer) ? BottomPane::none : BottomPane::editor; app.refresh(); };
        mix.onClick = [this] { app.bottom = app.bottom == BottomPane::mixer ? BottomPane::none : BottomPane::mixer; app.refresh(); };
        home.onClick = [this] { app.locate (app.song.cycleOn && app.position() > app.song.cycleStart ? app.song.cycleStart : 0.0); };
        stop.onClick = [this] { app.stop(); };
        play.onClick = [this] { app.togglePlay(); };
        lib.setTitle ("Library"); insp.setTitle ("Inspector"); edit.setTitle ("Editor pane"); mix.setTitle ("Mixer"); home.setTitle ("Go to beginning"); stop.setTitle ("Stop"); play.setTitle ("Play"); rec.setTitle ("Record");
        cycle.setTitle ("Cycle"); metro.setTitle ("Metronome"); count.setTitle ("Count in");
        play.setDescription ("Starts or stops playback. Shortcut: Space"); rec.setDescription ("Records on the record-enabled tracks. Shortcut: R"); stop.setDescription ("Stops playback");
        addAndMakeVisible (statusProxy);
        rec.onClick = [this] { app.toggleRecord(); };
        cycle.onClick = [this] { app.begin(); app.song.cycleOn = ! app.song.cycleOn; app.changed(); };
        metro.onClick = [this] { app.song.metronome = ! app.song.metronome; app.changed(); };
        count.onClick = [this] { app.song.countIn = ! app.song.countIn; app.changed(); };

        master.setAlpha (0.0f); master.setSliderStyle (juce::Slider::LinearHorizontal);
        master.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        master.setRange (0.0, 1.0);
        master.onValueChange = [this] { app.song.master = Theme::posToGain ((float) master.getValue()); app.changed(); };
        Theme::noFocus (master);
        addAndMakeVisible (master);
        startTimerHz (30);
        startSwiftUI();
    }

   #if JUCE_MAC
    ~ControlBar() override { swiftView.setView (nullptr); if (swiftBar != nullptr) overdubControlBarDestroy (swiftBar); }
   #endif
    void sync()
    {
        lib.setOn (app.showLibrary); insp.setOn (app.showInspector);
        undoB.setEnabledLook (app.canUndo()); redoB.setEnabledLook (app.canRedo());
        edit.setOn (app.bottom != BottomPane::none && app.bottom != BottomPane::mixer); mix.setOn (app.bottom == BottomPane::mixer);
        stop.setVisible (app.isPlaying()); home.setVisible (! app.isPlaying());          // Logic Pro 13: the first transport button is Stop while playing and Go to Beginning while stopped
       #if JUCE_MAC
        if (swiftBar != nullptr) hideLegacy();
       #endif
        play.setOn (app.isPlaying()); rec.setOn (app.recording); cycle.setOn (app.song.cycleOn);
        metro.setOn (app.song.metronome); count.setOn (app.song.countIn);
        master.setValue (Theme::gainToPos (app.song.master), juce::dontSendNotification);
        repaint();
    }

    static constexpr int titleH = 32, barH = 44;

    void resized() override
    {
        // measured from Logic Pro 13.0's control bar (points): 44 pt bar, pill capsules 28 pt tall with 41-45 pt buttons, a 264 x 48 display centred in the window
        wideLcd = (bool) app.song.pget ("lcdWide", false);
        const int cy = titleH + barH / 2, W = getWidth(), gh = 30;
        caps.clear();
        auto group = [this, cy, gh] (int x, std::initializer_list<IconButton*> bs, int bw, bool surface = true) -> int
        {
            const int n = (int) bs.size();
            juce::Rectangle<int> cap (x, cy - gh / 2, n * bw + 4, gh);
            if (surface) caps.push_back (cap);
            int bx = cap.getX() + 2;
            for (auto* b : bs) { b->setBounds (bx, cap.getY() + 1, bw, gh - 2); bx += bw; }
            return cap.getRight();
        };
        for (auto* b : { &pauseB, &undoB, &redoB, &screensB, &fullB, &loopB }) b->setBounds (0, 0, 0, 0);
        int x = 8;
        x = group (x, { &lib, &insp, &helpB, &importB }, 40) + 10;
        x = group (x, { &smartB, &mix, &edit }, 40) + 10;
        const int lcdW = wideLcd ? 667 : 264, lcdX = juce::jmax (x + 6 * 44 + 14, (W - lcdW) / 2);
        // transport capsule ends 10 pt before the display
        { const int tw = 6 * 44; group (lcdX - 14 - tw, { &stop, &play, &rec, &capB, &replB, &cycle }, 44, false); home.setBounds (stop.getBounds()); }
        lcd = juce::Rectangle<int> (lcdX, titleH + (barH - 48) / 2, lcdW, 48);
        // right of the display: Clear / Tuner / Solo capsule, then the purple count-in and metronome pill
        { int rx = lcd.getRight() + 34; rx = group (rx, { &clrB, &tunB, &solB }, 40) + 10; count.setBounds (rx + 2, cy - 14, 32, 28); metro.setBounds (rx + 36, cy - 14, 32, 28); caps.push_back ({ rx, cy - gh / 2, 72, gh }); }
        // right cluster, anchored to the right edge
        int rx = W - 8;
        rx -= 3 * 40 + 4; { caps.push_back ({ rx, cy - gh / 2, 3 * 40 + 4, gh }); int bx = rx + 2; for (auto* b : { &listB, &noteB, &brwB }) { b->setBounds (bx, cy - gh / 2 + 1, 40, gh - 2); bx += 40; } }
        rx -= 12; pillRect = { rx - 122, cy - 9, 122, 18 };
        { const bool tr = (bool) app.song.pget ("cbTransport", true), md = (bool) app.song.pget ("cbModes", true); for (auto* b : { &stop, &play, &rec, &capB, &replB }) b->setVisible (tr); cycle.setVisible (md); count.setVisible (md); metro.setVisible (md); }
        statusRect = {}; lufsRect = {}; meterRect = pillRect; master.setBounds (pillRect);
       #if JUCE_MAC
        if (swiftBar != nullptr) { swiftView.setBounds (getLocalBounds()); hideLegacy(); }
       #endif
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::barBg);
        {
            const juce::String name = (app.projectFile.existsAsFile() ? app.projectFile.getFileNameWithoutExtension() : juce::String ("Untitled")) + " - Tracks";
            g.setColour (Theme::barInk.withAlpha (0.55f)); g.setFont (Theme::font (13.0f, true));
            g.drawText (name, juce::Rectangle<int> (100, 0, getWidth() - 200, titleH + 4), juce::Justification::centredLeft);
        }
        g.setColour (juce::Colours::black.withAlpha (0.35f)); g.fillRect (0, getHeight() - 1, getWidth(), 1);
        for (auto& c : caps) { auto cf = c.toFloat(); g.setColour (juce::Colours::white.withAlpha (0.035f)); g.fillRoundedRectangle (cf, cf.getHeight() / 2); g.setColour (juce::Colours::white.withAlpha (0.07f)); g.drawRoundedRectangle (cf.reduced (0.5f), cf.getHeight() / 2, 1.0f); }

        // the display: a dark navy well in two rows and six columns, as in Logic
        if (! (bool) app.song.pget ("cbLcd", true)) g.excludeClipRegion (lcd);          // Customize Control Bar and Display
        if (wideLcd) paintWide (g);
        else {
        auto r = lcd.toFloat();
        g.setColour (Theme::lcd); g.fillRoundedRectangle (r, 10.0f);
        g.setColour (juce::Colours::white.withAlpha (0.06f)); g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);
        auto& s = app.song;
        const auto tm = s.map();
        const double p = app.position();
        const int barIdx = tm.barAt (p);
        const double unit = tm.unitAt (p), inBar = p - tm.barStart (barIdx);
        const int bar = barIdx + 1, beat = (int) (inBar / unit + 1.0e-9) + 1;
        cpuShown += ((float) app.engine.cpuLoad() - cpuShown) * 0.2f;
        const auto ink = app.isCountingIn() ? Theme::rec : Theme::lcdText;
        const auto dimInk = Theme::lcdDim;
        const auto label = juce::Colour (0xff5d6470);
        const int x0 = lcd.getX(), y0 = lcd.getY(), H = lcd.getHeight();
        auto sans = [&g] (juce::Rectangle<int> c, const juce::String& t, float size, juce::Colour col, bool bold = false) { g.setColour (col); g.setFont (Theme::font (size, bold)); g.drawText (t, c, juce::Justification::centred, false); };
        auto small = [&] (juce::Rectangle<int> c, const juce::String& t, juce::Colour col) { g.setColour (col); g.setFont (Theme::font (9.5f, true)); g.drawText (t, c, juce::Justification::centred, false); };
        // columns: bar | beat | tempo | signature and key | chevron
        const juce::Rectangle<int> cBar (x0 + 6, y0, 74, H), cBeat (x0 + 66, y0, 50, H), cTempo (x0 + 122, y0, 60, H), cSig (x0 + 184, y0, 62, H);
        {
            const juce::String b3 = juce::String (bar).paddedLeft ('0', 3);
            const int lead = 3 - juce::String (bar).length();
            const auto f = Theme::font (30.0f); g.setFont (f);
            const int w1 = (int) juce::GlyphArrangement::getStringWidth (f, b3.substring (0, lead)), w2 = (int) juce::GlyphArrangement::getStringWidth (f, b3.substring (lead));
            int tx = cBar.getCentreX() - (w1 + w2) / 2;
            auto dig = juce::Rectangle<int> (0, y0 + 1, 0, 34);
            g.setColour (dimInk); g.drawText (b3.substring (0, lead), tx, dig.getY(), w1 + 4, dig.getHeight(), juce::Justification::centredLeft, false); tx += w1;
            g.setColour (ink);    g.drawText (b3.substring (lead), tx, dig.getY(), w2 + 4, dig.getHeight(), juce::Justification::centredLeft, false);
            sans (juce::Rectangle<int> (cBeat.getX(), y0 + 1, cBeat.getWidth(), 34), juce::String (beat), 30.0f, ink);
            small (cBar.withTrimmedTop (H - 14).withTrimmedBottom (2), "BAR", label); small (juce::Rectangle<int> (cBeat.getX(), y0 + H - 14, cBeat.getWidth(), 12), "BEAT", label);
        }
        auto divider = [&] (int x) { g.setColour (juce::Colours::white.withAlpha (0.10f)); g.fillRect (x, y0 + 7, 1, H - 14); };
        divider (x0 + 120); divider (x0 + 183); divider (x0 + 247);
        {
            tempoRect = cTempo;
            sans (cTempo.withTrimmedBottom (H - 18).withTrimmedTop (4), juce::String (tm.bpmAtBeat (p), tm.bpmAtBeat (p) == std::floor (tm.bpmAtBeat (p)) ? 0 : 2), 15.0f, ink, true);
            small (cTempo.withTrimmedBottom (H - 31).withTrimmedTop (19), "KEEP", ink); small (cTempo.withTrimmedTop (H - 14).withTrimmedBottom (2), "TEMPO", label);
        }
        {
            sigRect = cSig.withTrimmedBottom (H / 2); keyRect = cSig.withTrimmedTop (H / 2);
            sans (cSig.withTrimmedBottom (H / 2 - 2).withTrimmedTop (3), juce::String (tm.numAt (p)) + "/" + juce::String (tm.denAt (p)), 15.0f, ink, true);
            sans (cSig.withTrimmedTop (H / 2 - 2).withTrimmedBottom (4), juce::String (Chords::noteNames[s.key]) + (s.minor ? "min" : "maj"), 15.0f, ink, true);
        }
        {   // drop-down chevron for the display mode
            juce::Path chev; const float chx = (float) lcd.getRight() - 14.0f, chy = (float) lcd.getCentreY();
            chev.startNewSubPath (chx - 4.5f, chy - 2.0f); chev.lineTo (chx, chy + 2.5f); chev.lineTo (chx + 4.5f, chy - 2.0f);
            g.setColour (ink); g.strokePath (chev, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        }
        // the master volume pill
        {
            auto pr = pillRect.toFloat();
            g.setColour (juce::Colour (0xff3b3b3d)); g.fillRoundedRectangle (pr, 5.0f);
            const float f = Theme::gainToPos (app.song.master);
            juce::ignoreUnused (f);
            const float pk = juce::jlimit (0.0f, 1.0f, Theme::gainToPos (app.engine.masterPeak.load()));
            g.setColour (pk > 0.9f ? Theme::rec : juce::Colour (0xff62d250)); g.fillRoundedRectangle (pr.reduced (2.0f, 7.0f).withWidth (juce::jmax (0.0f, (pr.getWidth() - 4.0f) * pk)), 1.0f);
        }
    }

    /** The wide display (Logic's "Custom" mode): time and bars on two rows, sample rate and buffer, tempo, signature, CPU and disk meters. */
    void paintWide (juce::Graphics& g)
    {
        auto r = lcd.toFloat();
        g.setColour (Theme::lcd); g.fillRoundedRectangle (r, 8.0f);
        auto& s = app.song;
        const auto tm = s.map();
        const double p = app.position();
        const int barIdx = tm.barAt (p);
        const double unit = tm.unitAt (p), inBar = p - tm.barStart (barIdx);
        const int bar = barIdx + 1, beat = (int) (inBar / unit + 1.0e-9) + 1;
        const double inBeat = inBar - (beat - 1) * unit;
        const int div = (int) (inBeat / 0.25 + 1.0e-9) + 1, tick = (int) (std::fmod (inBeat, 0.25) / 0.25 * 240.0) + 1;
        const double sec = juce::jmax (0.0, tm.secondsAtBeat (p));
        cpuShown += ((float) app.engine.cpuLoad() - cpuShown) * 0.2f;
        const auto ink = app.isCountingIn() ? Theme::rec : juce::Colour (0xfff4f6fb);
        const auto dimInk = juce::Colour (0xff6c7385);
        auto text = [&g] (juce::Rectangle<int> c, const juce::String& t, float size, juce::Colour col, bool bold = false) { g.setColour (col); g.setFont (Theme::mono (size, bold)); g.drawText (t, c, juce::Justification::centred, false); };
        auto sans = [&g] (juce::Rectangle<int> c, const juce::String& t, float size, juce::Colour col) { g.setColour (col); g.setFont (Theme::font (size)); g.drawText (t, c, juce::Justification::centred, false); };
        const int x0 = lcd.getX(), y0 = lcd.getY();
        const int cw[] = { 148, 118, 65, 101, 71, 62 };
        int cx = x0;
        auto col = [&] (int i) { juce::Rectangle<int> c (cx, y0, cw[i], lcd.getHeight()); cx += cw[i]; return c; };
        // 1: time in hours:minutes:seconds:frames, and the bar position with dimmed leading zeros
        {
            auto c = col (0);
            const int hh = (int) (sec / 3600), mm = (int) std::fmod (sec / 60, 60.0), ss = (int) std::fmod (sec, 60.0), ff = (int) (std::fmod (sec, 1.0) * 30.0), sf = (int) (std::fmod (sec * 30.0, 1.0) * 80.0);
            sans (c.withTrimmedBottom (24).withTrimmedTop (2), juce::String::formatted ("%02d:%02d:%02d:%02d.%02d", hh, mm, ss, ff, sf), 21.5f, ink);
            auto bot = c.withTrimmedTop (24);
            const juce::String b4 = juce::String (bar).paddedLeft ('0', 4), t3 = juce::String (tick).paddedLeft ('0', 3);
            const auto f = Theme::font (21.5f); g.setFont (f);
            const juce::String all = b4 + juce::String (beat) + juce::String (div) + t3;
            const int tw = (int) juce::GlyphArrangement::getStringWidth (f, all) + 27; int tx = bot.getCentreX() - tw / 2;
            auto put = [&] (const juce::String& t, juce::Colour cc) { const int w = (int) juce::GlyphArrangement::getStringWidth (f, t); g.setColour (cc); g.drawText (t, tx, bot.getY(), w + 4, bot.getHeight(), juce::Justification::centredLeft, false); tx += w; };
            const int lead4 = 4 - juce::String (bar).length(), lead3 = 3 - juce::String (tick).length();
            put (b4.substring (0, lead4), dimInk); put (b4.substring (lead4), ink); tx += 9; put (juce::String (beat), ink); tx += 9; put (juce::String (div), ink); tx += 9; put (t3.substring (0, lead3), dimInk); put (t3.substring (lead3), ink);
        }
        auto divider = [&] (int x) { g.setColour (juce::Colour (0xff3a3d49)); g.fillRect (x, y0 + 3, 1, lcd.getHeight() - 6); };
        divider (cx);
        {   // the cycle locators in their dim bar format, as Logic shows them next to the position
            auto c = col (1);
            auto fmt = [&] (double b) { const int bi = tm.barAt (b); const double u = tm.unitAt (b), ib = b - tm.barStart (bi); const int be = (int) (ib / u + 1.0e-9) + 1; const double inb = ib - (be - 1) * u;
                                       return juce::String (bi + 1).paddedLeft ('0', 4) + "  " + juce::String (be) + "  " + juce::String ((int) (inb / 0.25 + 1.0e-9) + 1) + "  " + juce::String ((int) (std::fmod (inb, 0.25) / 0.25 * 240.0) + 1).paddedLeft ('0', 3); };
            sans (c.withTrimmedBottom (24).withTrimmedTop (2), fmt (s.cycleStart), 17.0f, dimInk); sans (c.withTrimmedTop (24), fmt (s.cycleEnd), 17.0f, dimInk);
        }
        divider (cx);
        { auto c = col (2); sans (c.withTrimmedBottom (24).withTrimmedTop (2), "44.1", 19.0f, ink); sans (c.withTrimmedTop (24), "256", 17.0f, ink); }
        divider (cx);
        {
            auto c = col (3); tempoRect = c;
            sans (c.withTrimmedBottom (24).withTrimmedTop (2), juce::String (tm.bpmAtBeat (p), 4), 19.0f, ink); sans (c.withTrimmedTop (24), "Keep Tempo", 17.0f, ink);
        }
        divider (cx);
        {
            auto c = col (4); sigRect = c;
            sans (c.withTrimmedBottom (24).withTrimmedTop (2), juce::String (tm.numAt (p)) + "/" + juce::String (tm.denAt (p)), 19.0f, ink); sans (c.withTrimmedTop (24), "/16", 17.0f, ink);
        }
        divider (cx);
        {
            auto c = col (5); keyRect = c;
            sans (c.withTrimmedBottom (24).withTrimmedTop (2), juce::String (Chords::noteNames[s.key]) + (s.minor ? "min" : "maj"), 19.0f, ink); sans (c.withTrimmedTop (24), juce::String (s.bars), 17.0f, ink);
        }
        divider (cx);
        {   // CPU and disk meters and the drop-down chevron
            const int mx = cx + 10;
            g.setFont (Theme::font (8.0f)); g.setColour (dimInk);
            g.drawText ("CPU", mx, y0 + 7, 22, 10, juce::Justification::centredLeft); g.drawText ("HD", mx, y0 + 30, 22, 10, juce::Justification::centredLeft);
            auto bar1 = juce::Rectangle<float> ((float) mx + 24.0f, (float) y0 + 11.0f, 50.0f, 3.0f), bar2 = bar1.withY ((float) y0 + 34.0f);
            g.setColour (juce::Colour (0xff3b3e4a)); g.fillRoundedRectangle (bar1, 1.5f); g.fillRoundedRectangle (bar2, 1.5f);
            g.setColour (cpuShown > 0.85f ? Theme::rec : juce::Colour (0xff8a90a4)); g.fillRoundedRectangle (bar1.withWidth (juce::jmax (2.0f, 50.0f * juce::jlimit (0.0f, 1.0f, cpuShown))), 1.5f);
            juce::Path chev; const float chx = (float) lcd.getRight() - 14.0f, chy = (float) lcd.getCentreY();
            chev.startNewSubPath (chx - 4.5f, chy - 2.0f); chev.lineTo (chx, chy + 2.5f); chev.lineTo (chx + 4.5f, chy - 2.0f);
            g.setColour (ink); g.strokePath (chev, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }
    bool wideLcd = false;

    // ---- the SwiftUI control bar (src/swiftui/ControlBarView.swift), used by the real app; the self-test keeps the drawn one ----
   #if JUCE_MAC
    static bool useSwiftUI()
    {
        static const bool v = ! juce::JUCEApplication::getCommandLineParameters().contains ("--test") && ! juce::JUCEApplication::getCommandLineParameters().contains ("--juce-ui");
        return v;
    }
    void* swiftBar = nullptr; juce::NSViewComponent swiftView; juce::String lastSwiftState;
    static void swiftTrampoline (void* ctx, int id, double v)
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<ControlBar> ((ControlBar*) ctx), id, v] { if (safe != nullptr) safe->swiftAction (id, v); });
    }
    void startSwiftUI()
    {
        if (! useSwiftUI()) return;
        swiftBar = overdubControlBarCreate (&ControlBar::swiftTrampoline, this);
        swiftView.setView (overdubControlBarView (swiftBar));
        addAndMakeVisible (swiftView);
        hideLegacy();
    }
    void hideLegacy() { for (auto* b : { &lib, &insp, &edit, &mix, &home, &stop, &pauseB, &play, &rec, &cycle, &metro, &count, &undoB, &redoB, &screensB, &fullB, &helpB, &importB, &smartB, &capB, &replB, &clrB, &tunB, &solB, &listB, &noteB, &loopB, &brwB }) b->setVisible (false); master.setVisible (false); }
    void swiftAction (int id, double v)
    {
        IconButton* map[] = { &lib, &insp, &helpB, &importB, &smartB, &mix, &edit, app.isPlaying() ? &stop : &home, &play, &rec, &capB, &replB, &cycle, &clrB, &tunB, &solB, &count, &metro, &listB, &noteB, &brwB };
        if (id >= 0 && id < 21) { if (map[id]->onClick) map[id]->onClick(); return; }
        if (id == 21) { wideLcd = ! wideLcd; app.song.pset ("lcdWide", wideLcd); resized(); if (auto* p = getParentComponent()) p->resized(); return; }
        if (id == 22)       // the tempo: the same click the drawn display answers
        {
            auto src = juce::Desktop::getInstance().getMainMouseSource(); auto pt = tempoRect.getCentre().toFloat();
            juce::MouseEvent e (src, pt, juce::ModifierKeys(), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, this, this, juce::Time::getCurrentTime(), pt, juce::Time::getCurrentTime(), 1, false);
            mouseDown (e); mouseUp (e); return;
        }
        if (id == 30) master.setValue (v);
    }
    void pushSwiftState()
    {
        if (swiftBar == nullptr) return;
        auto& s = app.song; const auto tm = s.map(); const double p = app.position();
        const int barIdx = tm.barAt (p); const double unit = tm.unitAt (p), inBar = p - tm.barStart (barIdx);
        const int bar = barIdx + 1, beat = (int) (inBar / unit + 1.0e-9) + 1; const double inBeat = inBar - (beat - 1) * unit;
        const int div = (int) (inBeat / 0.25 + 1.0e-9) + 1, tick = (int) (std::fmod (inBeat, 0.25) / 0.25 * 240.0) + 1;
        const double sec = juce::jmax (0.0, tm.secondsAtBeat (p));
        auto fmt = [&] (double b) { const int bi = tm.barAt (b); const double u = tm.unitAt (b), ib = b - tm.barStart (bi); const int be = (int) (ib / u + 1.0e-9) + 1; const double inb = ib - (be - 1) * u;
                                   return juce::String (bi + 1).paddedLeft ('0', 4) + "  " + juce::String (be) + "  " + juce::String ((int) (inb / 0.25 + 1.0e-9) + 1) + "  " + juce::String ((int) (std::fmod (inb, 0.25) / 0.25 * 240.0) + 1).paddedLeft ('0', 3); };
        const double bpm = tm.bpmAtBeat (p);
        auto* o = new juce::DynamicObject(); juce::var v (o);
        auto setb = [&] (const char* k, bool b) { o->setProperty (k, b); };
        setb ("playing", app.isPlaying()); setb ("rec", app.recording); setb ("cycle", s.cycleOn); setb ("metro", s.metronome); setb ("count", s.countIn); setb ("counting", app.isCountingIn());
        setb ("lib", app.showLibrary); setb ("insp", app.showInspector); setb ("smart", app.bottom == BottomPane::smart); setb ("mixer", app.bottom == BottomPane::mixer);
        setb ("edit", app.bottom != BottomPane::none && app.bottom != BottomPane::mixer); setb ("wide", wideLcd);
        o->setProperty ("title", (app.projectFile.existsAsFile() ? app.projectFile.getFileNameWithoutExtension() : juce::String ("Untitled")) + " - Tracks");
        o->setProperty ("bar3", juce::String (bar).paddedLeft ('0', 3)); o->setProperty ("beat", juce::String (beat));
        o->setProperty ("bpm", juce::String (bpm, bpm == std::floor (bpm) ? 0 : 2)); o->setProperty ("bpmFull", juce::String (bpm, 4));
        o->setProperty ("sig", juce::String (tm.numAt (p)) + "/" + juce::String (tm.denAt (p))); o->setProperty ("den", "/" + juce::String (tm.denAt (p) * 4));
        o->setProperty ("key", juce::String (Chords::noteNames[s.key]) + (s.minor ? "min" : "maj")); o->setProperty ("bars", s.bars);
        o->setProperty ("time", juce::String::formatted ("%02d:%02d:%02d:%02d.%02d", (int) (sec / 3600), (int) std::fmod (sec / 60, 60.0), (int) std::fmod (sec, 60.0), (int) (std::fmod (sec, 1.0) * 30.0), (int) (std::fmod (sec * 30.0, 1.0) * 80.0)));
        o->setProperty ("barStr", juce::String (bar).paddedLeft ('0', 4) + "  " + juce::String (beat) + "  " + juce::String (div) + "  " + juce::String (tick).paddedLeft ('0', 3));
        o->setProperty ("loc1", fmt (s.cycleStart)); o->setProperty ("loc2", fmt (s.cycleEnd));
        o->setProperty ("cpu", (double) app.engine.cpuLoad()); o->setProperty ("peak", (double) juce::jlimit (0.0f, 1.0f, Theme::gainToPos (app.engine.masterPeak.load())));
        const auto json = juce::JSON::toString (v, true);
        if (json == lastSwiftState) return;
        lastSwiftState = json; overdubControlBarSet (swiftBar, json.toRawUTF8());
    }
   #else
    void startSwiftUI() {}
    void pushSwiftState() {}
    void hideLegacy() {}
   #endif
    juce::Rectangle<int> lufsRect, statusRect, pillRect;
    std::vector<juce::Rectangle<int>> caps;
    void toggleFullScreen()
    {
       #if JUCE_MAC
        if (auto* top = getTopLevelComponent()) if (auto* p = top->getPeer()) { overdubToggleFullScreen (p->getNativeHandle()); return; }
       #endif
        auto& d = juce::Desktop::getInstance();
        if (d.getKioskModeComponent() != nullptr) d.setKioskModeComponent (nullptr); else if (auto* top = getTopLevelComponent()) d.setKioskModeComponent (top, false);
    }
    void screensetMenu()
    {
        juce::PopupMenu m;
        for (int i = 0; i < 9; ++i) m.addItem (1 + i, "Go to Screenset " + juce::String (i + 1) + (app.screensets[i].set ? "" : "  (empty)"), app.screensets[i].set);
        m.addSeparator();
        for (int i = 0; i < 9; ++i) m.addItem (20 + i, "Save Layout as Screenset " + juce::String (i + 1));
        m.addSeparator(); m.addItem (40, "Reset Panel Sizes");
        NativeMenu::show (m, juce::PopupMenu::Options().withTargetComponent (&screensB), [this] (int r)
        {
            if (r >= 1 && r <= 9) app.recallScreenset (r - 1); else if (r >= 20 && r < 29) app.saveScreenset (r - 20);
            else if (r == 40) { app.uiInspectorW = 235; app.uiLibraryW = 226; app.uiLowerH = 0; app.uiHeaderW = 325; Layout::headerW = 325; app.saveLayout(); app.refresh(); if (auto* p = getParentComponent()) p->resized(); }
        });
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (lcd.contains (e.getPosition()) && e.x > lcd.getRight() - 28 && ! e.mods.isPopupMenu()) { wideLcd = ! wideLcd; app.song.pset ("lcdWide", wideLcd); resized(); if (auto* p = getParentComponent()) p->resized(); repaint(); return; }      // the chevron switches between the compact and the wide display
        if (lufsRect.contains (e.getPosition())) { app.engine.resetLoudness(); return; }
        dragTempo = false;
        if (tempoRect.contains (e.getPosition()))
        {
            if (e.mods.isPopupMenu())
            {
                juce::PopupMenu m;
                m.addItem (1, "Tap Tempo (choose repeatedly in time)");
                for (int t : { 60, 80, 90, 100, 110, 120, 128, 140, 160, 174 }) m.addItem (1000 + t, juce::String (t) + " bpm", true, (int) app.song.tempo == t);
                NativeMenu::show (m, juce::PopupMenu::Options().withMousePosition(), [this] (int r)
                {
                    if (r == 1) app.tapTempo();
                    else if (r >= 1000) { app.begin(); app.song.tempo = r - 1000; app.changed(); }
                });
                return;
            }
            dragTempo = true; app.begin(); startTempo = app.song.tempo;
        }
        else if (sigRect.contains (e.getPosition()))
        {
            juce::PopupMenu m;
            static const int sigs[][2] = { { 2, 4 }, { 3, 4 }, { 4, 4 }, { 5, 4 }, { 6, 4 }, { 7, 4 }, { 3, 8 }, { 5, 8 }, { 6, 8 }, { 7, 8 }, { 9, 8 }, { 12, 8 } };
            for (int i = 0; i < 12; ++i)
                m.addItem (i + 1, juce::String (sigs[i][0]) + "/" + juce::String (sigs[i][1]), true, app.song.sigNum == sigs[i][0] && app.song.sigDen == sigs[i][1]);
            NativeMenu::show (m, juce::PopupMenu::Options().withMousePosition(), [this] (int r)
            {
                if (r <= 0) return;
                app.begin();
                const double oldLen = app.song.lengthBeats();
                app.song.sigNum = sigs[r - 1][0]; app.song.sigDen = sigs[r - 1][1];
                app.song.bars = (int) std::ceil (oldLen / app.song.barBeats());
                app.changed();
            });
        }
        else if (keyRect.contains (e.getPosition()))
        {
            juce::PopupMenu m, maj, mn;
            for (int k = 0; k < 12; ++k)
            {
                maj.addItem (100 + k, Chords::keyName (k, false), true, app.song.key == k && ! app.song.minor);
                mn.addItem (200 + k, Chords::keyName (k, true), true, app.song.key == k && app.song.minor);
            }
            m.addSubMenu ("Major", maj); m.addSubMenu ("Minor", mn);
            NativeMenu::show (m, juce::PopupMenu::Options().withMousePosition(), [this] (int r)
            {
                if (r < 100) return;
                app.begin(); app.song.minor = r >= 200; app.song.key = r % 100; app.changed();
            });
        }
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragTempo) return;
        app.song.tempo = juce::jlimit (40.0, 240.0, std::round (startTempo - e.getDistanceFromDragStartY() * 0.25));
        app.changed();
    }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (! tempoRect.contains (e.getPosition()) || w.deltaY == 0) return;
        app.song.tempo = juce::jlimit (40.0, 240.0, app.song.tempo + (w.deltaY > 0 ? 1 : -1));
        app.changed();
    }

private:
    AppState& app;
    AccessibleProxy statusProxy;
public:
    /** Keeps the spoken names of the buttons and the status line current (about five times a second). */
    void syncAccessibility()
    {
        auto on = [] (const juce::String& n, bool v) { return n + (v ? ", on" : ", off"); };
        cycle.setTitle (on ("Cycle", app.song.cycleOn)); metro.setTitle (on ("Metronome", app.song.metronome)); count.setTitle (on ("Count in", app.song.countIn));
        play.setTitle (app.isPlaying() ? "Pause" : "Play"); rec.setTitle (app.recording ? "Stop recording" : "Record");
        AccessibleProxy::Spec s; s.title = "Status"; s.description = app.statusWords(); s.role = juce::AccessibilityRole::staticText;
        statusProxy.apply ({ 0, 0, 1, 1 }, std::move (s));
    }
private:
    IconButton lib { IconButton::Library }, insp { IconButton::Inspector }, edit { IconButton::Editor }, mix { IconButton::Mixer };
    IconButton helpB { IconButton::Help }, importB { IconButton::Import }, smartB { IconButton::Smart }, capB { IconButton::Capture }, replB { IconButton::Replace }, clrB { IconButton::ClearBox }, tunB { IconButton::Tuner },
               solB { IconButton::SoloBox }, listB { IconButton::ListEd }, noteB { IconButton::NotePad }, loopB { IconButton::Loops }, brwB { IconButton::Browsers };
    IconButton pauseB { IconButton::Pause }, undoB { IconButton::Undo }, redoB { IconButton::Redo }, screensB { IconButton::Screens }, fullB { IconButton::Fullscreen };
    IconButton home { IconButton::Home }, stop { IconButton::Stop }, play { IconButton::Play }, rec { IconButton::Record },
               cycle { IconButton::Cycle }, metro { IconButton::Metronome }, count { IconButton::Text, "1234" };
    juce::Slider master;
    juce::Rectangle<int> lcd, tempoRect, sigRect, keyRect, meterRect;
    bool dragTempo = false; double startTempo = 120;
    float cpuShown = 0;

    void timerCallback() override
    {
        play.setOn (app.isPlaying()); rec.setOn (app.recording);
        if (swiftBar != nullptr) { pushSwiftState(); return; }
        repaint (lcd); repaint (meterRect);
    }
};

// ============================================================================
// Tracks area
// ============================================================================

class SyncViewport : public juce::Viewport
{
public:
    std::function<void()> onScroll;
    void visibleAreaChanged (const juce::Rectangle<int>&) override { if (onScroll) onScroll(); }
};

/** Where a track's row starts (a track hidden inside a closed stack has no row) and which track a y position falls on. */
inline int rowYOf (const AppState& a, int trackIndex) { const int r = a.rowOfIndex (trackIndex); return r < 0 ? -100000 : r * Layout::trackH; }
inline int trackAtY (const AppState& a, int y) { return y < 0 ? -1 : a.indexOfRow (y / Layout::trackH); }

class TrackHeaders : public juce::Component
{
public:
    explicit TrackHeaders (AppState& a) : app (a) {}
    int scrollY = 0;
    struct RowProxies { AccessibleProxy row, mute, solo, arm, mon, vol; };
    std::vector<std::unique_ptr<RowProxies>> proxies;
    juce::String a11ySig;
    /** One accessible row per track, with its own mute, solo, record, input-monitor and volume controls. */
    void syncAccessibility()
    {
        juce::String sig; sig << scrollY << "|" << getWidth() << "|" << (int) app.song.tracks.size() << "|" << app.selTrack << "|";
        for (auto& t : app.song.tracks) sig << t.id << t.name << (int) t.mute << (int) t.solo << (int) t.arm << (int) t.monitor << (int) (t.volume * 1000) << (int) t.kind << ";";
        if (sig == a11ySig) return;
        a11ySig = sig;
        while (proxies.size() > app.song.tracks.size()) proxies.pop_back();
        while (proxies.size() < app.song.tracks.size())
        {
            auto p = std::make_unique<RowProxies>();
            addAndMakeVisible (p->row);
            for (auto* c : { &p->mute, &p->solo, &p->arm, &p->mon, &p->vol }) p->row.addAndMakeVisible (*c);
            proxies.push_back (std::move (p));
        }
        for (size_t i = 0; i < app.song.tracks.size(); ++i)
        {
            auto& t = app.song.tracks[i]; auto& p = *proxies[i];
            const int id = t.id;
            const auto r = rowRect ((int) i);
            AccessibleProxy::Spec rs; rs.title = trackWords (t, (int) i); rs.description = kindTag (t) + ", " + soundName (t) + (t.id == app.selTrack ? ", selected" : ""); rs.role = juce::AccessibilityRole::row;
            rs.press = [this, id] { app.selectTrack (id); app.announce (app.trackWords (*app.song.track (id))); };
            p.row.apply (r, std::move (rs));
            auto rel = [&r] (juce::Rectangle<int> q) { return q.translated (-r.getX(), -r.getY()); };
            auto toggle = [this, id, &t] (juce::String name, bool on, std::function<void()> fn)
            { AccessibleProxy::Spec s; s.title = name; s.role = juce::AccessibilityRole::toggleButton; s.toggleable = true; s.on = on; s.toggle = s.press = std::move (fn); juce::ignoreUnused (id, t); return s; };
            p.mute.apply (rel (muteRect (r)), toggle ("Mute", t.mute, [this, id] { if (auto* x = app.song.track (id)) { app.begin(); x->mute = ! x->mute; app.changed(); } }));
            p.solo.apply (rel (soloRect (r)), toggle ("Solo", t.solo, [this, id] { if (auto* x = app.song.track (id)) { app.begin(); x->solo = ! x->solo; app.changed(); } }));
            if (t.kind != Track::Bus) p.arm.apply (rel (recRect (r)), toggle ("Record enable", t.arm, [this, id] { app.toggleArm (id); })); else p.arm.apply ({}, {});
            if (t.kind == Track::Audio) p.mon.apply (rel (monRect (r)), toggle ("Input monitoring", t.monitor, [this, id] { if (auto* x = app.song.track (id)) { app.begin(); x->monitor = ! x->monitor; app.changed(); } })); else p.mon.apply ({}, {});
            AccessibleProxy::Spec vs; vs.title = "Volume"; vs.role = juce::AccessibilityRole::slider; vs.numeric = true; vs.step = 0.01;
            vs.get = [this, id] { auto* x = app.song.track (id); return x != nullptr ? (double) Theme::gainToPos (x->volume) : 0.0; };
            vs.set = [this, id] (double v) { if (auto* x = app.song.track (id)) { app.begin(); x->volume = Theme::posToGain ((float) v); app.changed(); } };
            vs.format = [this, id] (double v) { return AppState::dbWords (Theme::posToGain ((float) v)); };
            p.vol.apply (rel (volRectFor (t, r)), std::move (vs));
        }
    }
    juce::String trackWords (const Track& t, int i) const { return "Track " + juce::String (i + 1) + ", " + t.name + (t.mute ? ", muted" : "") + (t.solo ? ", soloed" : "") + (t.arm ? ", record enabled" : ""); }
    int indexOf (int id) const { for (size_t i = 0; i < app.song.tracks.size(); ++i) if (app.song.tracks[i].id == id) return (int) i; return 0; }

    /** The track's icon, drawn as a vector glyph in Logic's pale blue: a keyboard, drum pads, a waveform, a bus fork or a player's head. */
    static void paintKindIcon (juce::Graphics& g, const Track& t, juce::Rectangle<float> r, juce::Colour ink = juce::Colour (0xff8cc4ff), bool frame = true)
    {
        g.setColour (ink);
        const auto c = r.getCentre();
        const auto tag = kindTag (t);
        {   // the system's own symbols in a tinted badge
            juce::String sym = t.frozenFrom != nullptr ? "snowflake" : t.isStack ? "square.stack.3d.up.fill" : t.kind == Track::Audio ? "waveform" : t.kind == Track::Bus ? "arrow.triangle.branch" : tag == "DR" ? "circle.hexagongrid.fill" : "pianokeys";
            if (tag == "AUTO") { int pl = 0; for (auto& rg : t.regions) if (rg.player != 0) { pl = rg.player; break; } sym = pl == 2 ? "music.note" : pl == 3 ? "circle.hexagongrid.fill" : "pianokeys"; }
            auto badge = r.withSizeKeepingCentre (30.0f, 30.0f);
            if (frame) { g.setColour (ink.withAlpha (0.12f)); g.fillRoundedRectangle (badge, 8.0f); g.setColour (ink.withAlpha (0.38f)); g.drawRoundedRectangle (badge.reduced (0.5f), 8.0f, 1.0f); }
            if (Theme::drawSymbol (g, sym, frame ? badge.reduced (5.0f) : r, frame ? ink.brighter (0.35f).withAlpha (1.0f) : ink, 0.42f)) return;
            g.setColour (ink);
        }
        if (t.kind == Track::Audio)
        {
            static const float h[] = { 0.25f, 0.55f, 0.9f, 0.6f, 1.0f, 0.5f, 0.7f, 0.3f, 0.45f };
            for (int i = 0; i < 9; ++i) { const float bh = h[i] * 18.0f; g.fillRoundedRectangle (c.x - 12.0f + i * 2.9f, c.y - bh * 0.5f, 1.8f, bh, 0.9f); }
        }
        else if (t.kind == Track::Bus)
        {
            juce::Path p; p.startNewSubPath (c.x - 10.0f, c.y - 6.0f); p.lineTo (c.x, c.y); p.lineTo (c.x - 10.0f, c.y + 6.0f); p.startNewSubPath (c.x - 3.0f, c.y); p.lineTo (c.x + 10.0f, c.y);
            g.strokePath (p, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        else if (tag == "DR")
        {
            for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) g.fillRoundedRectangle (c.x - 10.0f + i * 7.5f, c.y - 9.0f + j * 6.5f, 5.0f, 4.5f, 1.2f);
        }
        else if (tag == "AUTO")
        {
            g.drawEllipse (c.x - 6.0f, c.y - 10.0f, 12.0f, 12.0f, 1.6f);
            juce::Path p; p.addCentredArc (c.x, c.y + 11.0f, 9.0f, 7.0f, 0.0f, -1.57f, 1.57f, true); p.addCentredArc (c.x, c.y + 11.0f, 9.0f, 7.0f, 0.0f, 1.57f, 4.71f, true);
            g.strokePath (p, juce::PathStrokeType (1.6f));
        }
        else
        {
            auto kb = juce::Rectangle<float> (c.x - 12.0f, c.y - 7.0f, 24.0f, 14.0f);
            g.drawRoundedRectangle (kb, 2.0f, 1.5f);
            for (int i = 1; i < 6; ++i) g.fillRect (kb.getX() + i * 4.0f - 0.4f, kb.getY() + 7.0f, 0.9f, 7.0f);
            for (int i : { 1, 2, 4, 5 }) g.fillRect (kb.getX() + i * 4.0f - 1.3f, kb.getY() + 1.0f, 2.6f, 7.0f);
        }
    }
    static juce::String kindTag (const Track& t)
    {
        if (t.kind == Track::Audio) return "AUD";
        if (t.kind == Track::Bus) return "BUS";
        for (auto& r : t.regions) if (r.player != 0) return "AUTO";
        return t.drums ? "DR" : (t.hasInstrument ? "PLG" : "GM");
    }
    static juce::String soundName (const Track& t)
    {
        if (t.frozenFrom != nullptr) return "Frozen  -  " + (t.frozenFrom->hasInstrument ? t.frozenFrom->instrument.name : t.frozenFrom->drums ? juce::String ("Drum Kit") : juce::String (GM::names[juce::jlimit (0, 127, t.frozenFrom->program)]));
        if (t.isStack) return t.stackSumming ? "Summing Stack" : "Folder Stack";
        return t.kind == Track::Audio ? juce::String (t.input < 0 ? "Audio  -  Input 1+2" : "Audio  -  Input " + juce::String (t.input + 1))
             : t.kind == Track::Bus ? juce::String ("Bus")
             : t.hasInstrument ? t.instrument.name : (t.drums ? juce::String ("Drum Kit") : juce::String (GM::names[juce::jlimit (0, 127, t.program)]));
    }

    void paint (juce::Graphics& g) override
    {
        syncHeaderPrefs();
        g.fillAll (Theme::panel);
        int i = 0;
        for (auto& t : app.song.tracks)
        {
            auto r = rowRect (i);
            if (app.trackHidden (t)) { ++i; continue; }
            if (r.getBottom() >= 0 && r.getY() <= getHeight())
            {
                const bool sel = t.id == app.selTrack;
                g.setColour (sel ? juce::Colour (0xff404040) : Theme::panel); g.fillRect (r);
                if (t.isStack) { g.setColour (Theme::track (t.colour).withAlpha (0.14f)); g.fillRect (r); }
                g.setColour (juce::Colour (0xff404040)); g.fillRect (r.getX() + 26, r.getY(), 1, r.getHeight() - 1);                        // the track number column
                if (t.parent != 0)                                         // a member of a stack: a bar in the stack's colour runs down beside the number
                {
                    const auto* pt = app.trackC (t.parent);
                    g.setColour (Theme::track (pt != nullptr ? pt->colour : t.colour).withAlpha (0.9f));
                    g.fillRect (r.getX() + 24, r.getY(), 3, r.getHeight() - 1);
                }
                g.setColour (juce::Colour (0xfff0f0f0));
                g.setFont (Theme::font (14.0f));
                if (t.isStack)                                              // the disclosure triangle of a stack
                {
                    juce::Path tri; const float cx = (float) r.getX() + 14.0f, cy = (float) r.getCentreY();
                    if (t.stackOpen) { tri.addTriangle (cx - 5.0f, cy - 3.0f, cx + 5.0f, cy - 3.0f, cx, cy + 4.0f); }
                    else { tri.addTriangle (cx - 3.0f, cy - 5.0f, cx - 3.0f, cy + 5.0f, cx + 4.0f, cy); }
                    g.fillPath (tri);
                }
                else g.drawText (juce::String (i + 1), r.getX() + 2, r.getY(), 24, r.getHeight(), juce::Justification::centred);

                {   // the icon: a solid tile of the track colour, 29 x 21 pt, with a dark glyph
                    auto tile = iconRect (r).toFloat(); const auto tc = Theme::track (t.colour).brighter (0.05f);
                    paintKindIcon (g, t, tile.withSizeKeepingCentre (26.0f, 20.0f), tc, false);
                }

                g.setColour (juce::Colour (0xfff2f2f2));
                g.setFont (Theme::font (16.3f));
                g.drawText (t.name, nameRect (r), juce::Justification::centredLeft, true);
                if (app.showAutomation)
                {
                    auto ar = autoRect (r);
                    g.setColour (t.autoRead ? juce::Colour (0xff4a3f1c) : Theme::raised);
                    g.fillRoundedRectangle (ar.toFloat(), 3.0f);
                    g.setColour (t.autoRead ? juce::Colour (0xffffd24a) : Theme::dim);
                    g.setFont (Theme::font (10.0f, true));
                    g.drawText (app.autoName (t) + (t.autoRead ? "" : "  (off)"), ar.reduced (5, 0), juce::Justification::centredLeft, true);
                }

                paintPair (g, muteRect (r), soloRect (r), "M", "S", t.mute, t.solo, juce::Colour (0xff6d8fd6), Theme::solo, juce::Colour (0xfff0f0f0), juce::Colour (0xfff0f0f0), true);
                if (t.kind != Track::Bus) paintPair (g, recRect (r), monRect (r), "R", "I", t.arm, t.monitor, app.recording && t.arm ? Theme::rec : juce::Colour (0xffd2463a), juce::Colour (0xffe59a3a), juce::Colour (0xffd2463a), juce::Colour (0xffe59a3a), true);
                {
                    auto v = volRectFor (t, r).toFloat();
                    g.setColour (juce::Colour (0xff191819)); g.fillRoundedRectangle (v, v.getHeight() * 0.5f);
                    { float lvl = 0.0f; if (auto* st = app.engine.strip (t.id)) lvl = juce::jmax (st->peak.load(), st->peakR.load());       // the level of the track runs as a green line inside the pill
                      if (lvl > 0.0005f) { g.setColour (juce::Colour (0xff5ec85e)); g.fillRoundedRectangle (v.getX() + 7.0f, v.getCentreY() - 2.0f, juce::jmax (3.0f, (v.getWidth() - 14.0f) * Theme::gainToPos (lvl)), 4.0f, 2.0f); } }
                    const float f = Theme::gainToPos (app.shownVolume (t));
                    const float tx = v.getX() + 8.0f + (v.getWidth() - 16.0f) * f;
                    g.setColour (juce::Colour (0xff707071)); g.fillEllipse (tx - 8.0f, v.getCentreY() - 8.0f, 16.0f, 16.0f);
                    Theme::drawLogicPanKnob (g, panRect (r).toFloat(), (juce::jlimit (-1.0f, 1.0f, t.pan) + 1.0f) * 0.5f);
                }

                float pk = 0, pkR = 0;
                if (auto* st = app.engine.strip (t.id)) { pk = st->peak.load(); pkR = st->peakR.load(); }
                if (t.kind == Track::Audio && (t.arm || app.recording) && app.engine.numInputs() > 0)       // armed tracks show the level at their input
                {
                    const float rp = app.recording ? app.engine.recPeakFor (t.id) : 0.0f;
                    pk = t.input < 0 ? juce::jmax (rp, app.engine.inputPeak (0)) : juce::jmax (rp, app.engine.inputPeak (t.input));
                    pkR = t.input < 0 ? juce::jmax (rp, app.engine.inputPeak (1)) : pk;
                }
                juce::ignoreUnused (pk, pkR);          // Logic Pro 13 has no level meter in the track header (the level runs inside the volume slider)
                g.setColour (juce::Colours::white.withAlpha (0.055f));
                g.fillRect (r.getX(), r.getBottom() - 1, r.getWidth(), 1);
            }
            ++i;
        }
        g.setColour (Theme::line);
        g.fillRect (getWidth() - 1, 0, 1, getHeight());
    }

    /** For tests: delivers a real mouse-down and mouse-up to this component, like a click. */
    void simulateClick (juce::Point<int> p)
    {
        auto src = juce::Desktop::getInstance().getMainMouseSource();
        juce::MouseEvent e (src, p.toFloat(), juce::ModifierKeys(), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, this, this, juce::Time::getCurrentTime(), p.toFloat(), juce::Time::getCurrentTime(), 1, false);
        mouseDown (e); mouseUp (e);
    }
    void repaintMeters() { if (app.hasAutomation()) repaint(); else repaint (getWidth() - 20, 0, 16, getHeight()); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        syncHeaderPrefs();
        const int i = trackAtY (app, e.y + scrollY);
        dragVol = 0; dragTrack = 0; dragPan = 0;
        if (i < 0 || i >= (int) app.song.tracks.size()) return;
        auto& t = app.song.tracks[(size_t) i];
        auto r = rowRect (i);
        const int id = t.id;
        if (t.isStack && e.x < 24 && ! e.mods.isPopupMenu()) { app.setStackOpen (id, ! t.stackOpen); return; }
        if (e.mods.isPopupMenu())
        {
            juce::PopupMenu m, colours;
            static const char* const names[8] = { "Teal", "Violet", "Orange", "Pink", "Green", "Blue", "Lilac", "Yellow" };
            for (int c = 0; c < 8; ++c) colours.addItem (100 + c, names[c], true, t.colour == c);
            m.addItem (1, "Rename Track...");
            m.addItem (3, "Duplicate Track");
            m.addSubMenu ("Colour", colours);
            if (t.kind == Track::Audio)
            {
                juce::PopupMenu in;
                in.addItem (200, "Inputs 1+2 (stereo)", true, t.input < 0);
                for (int c = 0; c < 8; ++c) in.addItem (201 + c, "Input " + juce::String (c + 1) + " (mono)", true, t.input == c);
                m.addSubMenu ("Record From", in);
            }
            if (t.kind == Track::Instrument)
            {
                juce::PopupMenu out, chan;
                out.addItem (500, "None", true, t.midiOutDevice.isEmpty());
                auto devs = juce::MidiOutput::getAvailableDevices();
                for (int i = 0; i < devs.size(); ++i) out.addItem (501 + i, devs[i].name, true, t.midiOutDevice == devs[i].identifier);
                chan.addItem (600, "Track's own channel", true, t.midiOutChannel == 0);
                for (int c = 1; c <= 16; ++c) chan.addItem (600 + c, "Channel " + juce::String (c), true, t.midiOutChannel == c);
                m.addSubMenu ("MIDI Output", out); m.addSubMenu ("MIDI Output Channel", chan);
            }
            {
                juce::PopupMenu g;
                g.addItem (700, "None", true, t.group == 0);
                std::set<int> used; for (auto& o : app.song.tracks) if (o.group != 0) used.insert (o.group);
                for (int gi : used) g.addItem (700 + gi, "Group " + juce::String (gi), true, t.group == gi);
                g.addItem (799, "New Group");
                m.addSubMenu ("Group", g);
                m.addItem (701 + 100, "Solo Safe", true, t.soloSafe);
                if (t.kind == Track::Bus) m.addItem (3100, "Use as VCA Fader", true, t.isVca);
                else
                {
                    juce::PopupMenu vm; vm.addItem (3200, "None", true, t.vca == 0);
                    for (auto& o : app.song.tracks) if (o.isVca) vm.addItem (3201 + o.id, o.name, true, t.vca == o.id);
                    m.addSubMenu ("VCA", vm);
                }
            }
            m.addSeparator();
            { juce::PopupMenu ml; ml.addItem (3400, "Learn Volume"); ml.addItem (3401, "Learn Pan"); ml.addItem (3402, "Learn Mute"); ml.addItem (3403, "Learn Solo"); ml.addSeparator(); ml.addItem (3404, "Clear Mappings of This Track"); m.addSubMenu ("MIDI Learn (move a knob or fader on your controller)", ml); }
            if (t.group != 0) m.addItem (3500, "Create Summing Stack from This Group");
            if (t.isStack)
            {
                m.addItem (3511, t.stackOpen ? "Close Stack" : "Open Stack"); m.addItem (3510, "Dissolve Stack");
            }
            else
            {
                m.addItem (3503, "Create Folder Stack with This Track"); m.addItem (3504, "Create Summing Stack with This Track");
                juce::PopupMenu stacks; int any = 0;
                for (auto& o : app.song.tracks) if (o.isStack && o.id != t.id && o.id != t.parent) { stacks.addItem (200000 + (int) (&o - &app.song.tracks[0]), o.name); ++any; }
                if (any > 0) m.addSubMenu ("Add to Stack", stacks);
            }
            if (t.parent != 0) m.addItem (3505, "Remove from Stack");
            m.addItem (3300, "Listen After Fader (AFL)", true, app.listenId == t.id && app.engine.listenPreId.load() == 0);
            m.addItem (3301, "Listen Before Fader (PFL)", true, app.listenId == t.id && app.engine.listenPreId.load() != 0);
            if (t.frozenFrom != nullptr) m.addItem (3001, "Unfreeze Track");
            else if (t.kind != Track::Bus && ! t.regions.empty()) m.addItem (3002, "Freeze Track (Keep Effects, Save Processing)");
            if (t.kind != Track::Bus) m.addItem (3000, "Bounce in Place (Copy to a New Audio Track)");
            m.addItem (2, "Delete Track");
            NativeMenu::show (m, juce::PopupMenu::Options().withMousePosition(), [this, id] (int res)
            {
                if (res == 1) rename (id);
                else if (res == 2) app.deleteTrack (id);
                else if (res == 3) app.duplicateTrack (id);
                else if (res == 3500) { if (auto* tr = app.song.track (id)) app.createSummingStack (tr->group); }
                else if (res == 3503 || res == 3504) app.createStack ({ id }, res == 3504);
                else if (res == 3505) app.removeFromStack (id);
                else if (res == 3510) app.dissolveStack (id);
                else if (res == 3511) { if (auto* tr = app.song.track (id)) app.setStackOpen (id, ! tr->stackOpen); }
                else if (res >= 200000 && res < 201000) { const int k = res - 200000; if (k < (int) app.song.tracks.size()) app.addToStack (id, app.song.tracks[(size_t) k].id); }
                else if (res >= 3400 && res <= 3403) app.startLearn (id, res - 3400);
                else if (res == 3404) app.clearCcMaps (id);
                else if (res == 3300 || res == 3301) app.setListen (id, res == 3301);
                else if (res == 3100) { if (auto* tr = app.song.track (id)) app.setVca (id, ! tr->isVca); }
                else if (res >= 3200 && res < 3200 + 100000) app.assignVca (id, res == 3200 ? 0 : res - 3201);
                else if (res == 3000) { app.bounceInPlace (id); }
                else if (res == 3001) app.unfreezeTrack (id);
                else if (res == 3002) { juce::String err; if (! app.freezeTrack (id, err)) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Could not freeze", err); }
                else if (res == 801) { if (auto* tr = app.song.track (id)) app.setSoloSafe (id, ! tr->soloSafe); }
                else if (res >= 700 && res <= 799) app.setGroup (id, res == 799 ? app.newGroupId() : res - 700);
                else if (res >= 600 && res <= 616) { if (auto* tr = app.song.track (id)) { app.begin(); tr->midiOutChannel = res - 600; app.changed(); } }
                else if (res >= 500 && res < 600) { if (auto* tr = app.song.track (id)) { app.begin(); auto devs = juce::MidiOutput::getAvailableDevices(); tr->midiOutDevice = res == 500 ? juce::String() : (res - 501 < devs.size() ? devs[res - 501].identifier : juce::String()); app.changed(); } }
                else if (res >= 200) { if (auto* tr = app.song.track (id)) { app.begin(); tr->input = res - 201; app.changed(); } }
                else if (res >= 100) { if (auto* tr = app.song.track (id)) { app.begin(); tr->colour = res - 100; app.changed(); } }
            });
            return;
        }
        if (muteRect (r).contains (e.getPosition()))
        {
            app.begin(); t.mute = ! t.mute;
            if (t.isStack && ! t.stackSumming) for (int mid : app.stackMembers (id)) if (auto* mt = app.song.track (mid)) mt->mute = t.mute;       // a folder stack mutes what is inside it
            app.changed(); return;
        }
        if (soloRect (r).contains (e.getPosition()))
        {
            app.begin(); t.solo = ! t.solo;
            if (t.isStack && ! t.stackSumming) for (int mid : app.stackMembers (id)) if (auto* mt = app.song.track (mid)) mt->solo = t.solo;
            app.changed(); return;
        }
        if (t.kind != Track::Bus && recRect (r).contains (e.getPosition())) { app.toggleArm (id); return; }
        if (t.kind != Track::Bus && monRect (r).contains (e.getPosition()))
        {
            app.begin(); t.monitor = ! t.monitor;
            if (t.monitor) app.engine.enableInputs();
            app.changed(); return;
        }
        if (panRect (r).expanded (3).contains (e.getPosition()))
        {
            app.begin(); dragPan = t.id; panStart = t.pan;
            if (e.getNumberOfClicks() > 1) { t.pan = 0.0f; panStart = 0.0f; app.changed(); }
            return;
        }
        if (volRectFor (t, r).expanded (0, 6).contains (e.getPosition())) { app.begin(); dragVol = t.id; setVol (e); return; }
        if (app.showAutomation && autoRect (r).contains (e.getPosition())) { automationMenu (id); return; }
        dragTrack = id; dragRow = i;
        app.selectTrack (id);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragVol != 0) { setVol (e); return; }
        if (dragPan != 0)
        {
            if (auto* tk = app.song.track (dragPan)) { tk->pan = juce::jlimit (-1.0f, 1.0f, panStart + (float) (e.getDistanceFromDragStartX() - e.getDistanceFromDragStartY()) / 60.0f); app.changed(); }
            return;
        }
        if (dragTrack != 0)
        {
            const int vis = juce::jlimit (0, juce::jmax (0, app.visibleRowCount() - 1), (e.y + scrollY) / Layout::trackH);
            const int row = juce::jmax (0, app.indexOfRow (vis));
            if (row != dragRow && std::abs (e.getDistanceFromDragStartY()) > Layout::trackH / 2) { app.moveTrack (dragTrack, row); dragRow = row; }
        }
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const int i = trackAtY (app, e.y + scrollY);
        if (i >= 0 && i < (int) app.song.tracks.size() && e.x > 60 && e.y + scrollY - rowYOf (app, i) < 24) rename (app.song.tracks[(size_t) i].id);
    }

    /** Menu for choosing what a track's automation lane shows. */
    void automationMenu (int id)
    {
        auto* t = app.song.track (id);
        if (t == nullptr) return;
        juce::PopupMenu m;
        m.addItem (1, "Volume", true, t->autoView == 0);
        m.addItem (2, "Pan", true, t->autoView == 1);
        for (int k = 0; k < (int) t->paramAuto.size(); ++k) m.addItem (10 + k, t->paramAuto[(size_t) k].name, true, t->autoView == k + 2);
        m.addSeparator();
        auto addParams = [&] (int slot, const juce::String& title)
        {
            auto* proc = app.engine.slotProcessor (id, slot);
            if (proc == nullptr) return;
            juce::PopupMenu sub;
            const auto& params = proc->getParameters();
            for (int k = 0; k < juce::jmin (200, params.size()); ++k)
                if (params[k]->isAutomatable()) sub.addItem (10000 + (slot + 1) * 1000 + k, params[k]->getName (40));
            if (sub.getNumItems() > 0) m.addSubMenu (title, sub);
        };
        if (t->kind == Track::Instrument && t->hasInstrument) addParams (-1, t->instrument.name);
        for (int s = 0; s < juce::jmin (8, (int) t->fx.size()); ++s) addParams (s, t->fx[(size_t) s].name);
        m.addSeparator();
        { juce::PopupMenu modes; for (int k = 0; k < 6; ++k) modes.addItem (50 + k, AppState::autoModeName (k), true, t->autoMode == k); m.addSubMenu ("Automation Mode", modes); }
        m.addItem (4, "Clear This Lane", ! app.autoPoints (*t).empty());
        NativeMenu::show (m, juce::PopupMenu::Options().withMousePosition(), [this, id] (int res)
        {
            auto* tr = app.song.track (id);
            if (tr == nullptr || res <= 0) return;
            if (res == 1 || res == 2) { tr->autoView = res - 1; app.refresh(); }
            else if (res >= 50 && res <= 55) app.setAutoMode (id, res - 50);
            else if (res == 4) app.clearAutomation (id);
            else if (res >= 10000) app.showParamLane (id, (res - 10000) / 1000 - 1, (res - 10000) % 1000);
            else if (res >= 10) { tr->autoView = res - 10 + 2; app.refresh(); }
        });
    }

private:
    AppState& app;
    int dragVol = 0, dragTrack = 0, dragRow = 0, dragPan = 0; float panStart = 0.0f;

    juce::Rectangle<int> rowRect (int i) const { return { 0, rowYOf (app, i) - scrollY, getWidth(), Layout::trackH }; }
public:
    /** For tests: where the R square of the given row is. */
    static juce::Point<int> recClickPoint (int row) { return recRect ({ 0, row * Layout::trackH, Layout::headerW, Layout::trackH }).getCentre(); }
private:
    /** Where the 64 pt tall layout of a header starts (rows taller than that centre it). */
    static int y0Of (juce::Rectangle<int> r) { return r.getY(); }
    static int iconSize (juce::Rectangle<int>) { return 29; }
    static int textX (juce::Rectangle<int> r) { return r.getX() + 77; }
    static int topY (juce::Rectangle<int> r) { return y0Of (r) + 10; }
    static inline bool hideIcon = false, hideRec = false, hideVol = false, hidePan = false;       // Configure Track Header: parts the user turned off
    void syncHeaderPrefs() { hideIcon = ! (bool) app.song.pget ("thIcon", true); hideRec = ! (bool) app.song.pget ("thRec", true); hideVol = ! (bool) app.song.pget ("thVol", true); hidePan = ! (bool) app.song.pget ("thPan", true); }
    static juce::Rectangle<int> iconRect (juce::Rectangle<int> r) { if (hideIcon) return {}; return { r.getX() + 37, y0Of (r) + 19, 30, 24 }; }
    static juce::Rectangle<int> nameRect (juce::Rectangle<int> r) { return { r.getX() + 77, y0Of (r) + 7, r.getWidth() - 77 - 12, 22 }; }
    static juce::Rectangle<int> muteRect (juce::Rectangle<int> r) { return { r.getX() + 78, y0Of (r) + 32, 20, 18 }; }
    static juce::Rectangle<int> soloRect (juce::Rectangle<int> r) { return { r.getX() + 98, y0Of (r) + 32, 20, 18 }; }
    static juce::Rectangle<int> recRect (juce::Rectangle<int> r) { if (hideRec) return {}; return { r.getX() + 125, y0Of (r) + 32, 20, 18 }; }
    static juce::Rectangle<int> monRect (juce::Rectangle<int> r) { if (hideRec) return {}; return { r.getX() + 145, y0Of (r) + 32, 20, 18 }; }
    static juce::Rectangle<int> volRect (juce::Rectangle<int> r) { if (hideVol) return {}; return { r.getX() + 171, y0Of (r) + 31, juce::jmax (30, r.getWidth() - 171 - 43), 20 }; }
    static juce::Rectangle<int> volRectFor (const Track& t, juce::Rectangle<int> r) { auto v = volRect (r); if (t.kind == Track::Bus) v.setLeft (r.getX() + 125); return v; }
    static juce::Rectangle<int> panRect (juce::Rectangle<int> r) { if (hidePan) return {}; return { r.getRight() - 35, y0Of (r) + 29, 24, 24 }; }
    static juce::Rectangle<int> autoRect (juce::Rectangle<int> r) { return { r.getX() + 77, y0Of (r) + 7, r.getWidth() - 77 - 12, 18 }; }

    /** Two buttons joined into one raised bar, as Logic draws M|S and R|I in a track header: letters tinted while off, the half filled when on. */
    static void paintPair (juce::Graphics& g, juce::Rectangle<int> l, juce::Rectangle<int> rt, const char* ls, const char* rs, bool lon, bool ron, juce::Colour lcol, juce::Colour rcol, juce::Colour lInk, juce::Colour rInk, bool hasRight)
    {
        auto whole = (hasRight ? l.getUnion (rt) : l).toFloat();
        g.setColour (juce::Colour (0xff373737)); g.fillRoundedRectangle (whole, 5.0f);
        auto half = [&] (juce::Rectangle<int> q, const char* t, bool on, juce::Colour fill, juce::Colour ink, bool ls_, bool rs_)
        {
            if (on) { juce::Path p; auto f = q.toFloat().reduced (1.0f); p.addRoundedRectangle (f.getX(), f.getY(), f.getWidth(), f.getHeight(), 3.5f, 3.5f, ls_, rs_, ls_, rs_); g.setColour (fill); g.fillPath (p); }
            g.setColour (on ? juce::Colour (0xff15161a) : juce::Colour (0xfff0f0f0)); g.setFont (Theme::font (14.5f)); g.drawText (t, q, juce::Justification::centred);
        };
        half (l, ls, lon, lcol, lInk, true, ! hasRight);
        if (hasRight) { g.setColour (juce::Colour (0xff505051)); g.fillRect ((float) rt.getX() - 0.5f, (float) rt.getY() + 3.0f, 1.0f, (float) rt.getHeight() - 6.0f); half (rt, rs, ron, rcol, rInk, false, true); }
    }
    static void paintSquare (juce::Graphics& g, juce::Rectangle<int> r, const char* s, bool on, juce::Colour onCol, juce::Colour onText)
    {
        g.setColour (on ? onCol : juce::Colours::white.withAlpha (0.055f));
        g.fillRoundedRectangle (r.toFloat(), 5.0f);
        g.setColour (on ? onText : Theme::text.withAlpha (0.72f));
        g.setFont (Theme::font (11.5f, true));
        g.drawText (s, r, juce::Justification::centred);
    }

    void setVol (const juce::MouseEvent& e)
    {
        if (auto* t = app.song.track (dragVol))
        {
            auto v = volRectFor (*t, rowRect (0));
            t->volume = Theme::posToGain (juce::jlimit (0.0f, 1.0f, (float) (e.x - v.getX()) / (float) v.getWidth()));
            app.changed();
        }
    }

    void rename (int id)
    {
        auto* t = app.song.track (id);
        if (t == nullptr) return;
        auto* w = new juce::AlertWindow ("Rename Track", {}, juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", t->name);
        w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, id] (int res)
        {
            const auto name = w->getTextEditorContents ("name").trim();
            if (res == 1 && name.isNotEmpty())
                if (auto* tr = app.song.track (id)) { app.begin(); tr->name = name; app.changed(); }
        }), true);
    }
};

/** Bar ruler with the cycle strip on top, then (optionally) the global tracks for markers, tempo and signature, and the chord track. */
class Ruler : public juce::Component
{
public:
    Ruler (AppState& a, double& pixelsPerBeat) : app (a), ppb (pixelsPerBeat) {}
    int scrollX = 0;
    bool showChords() const { return ! app.song.chords.empty(); }
    /** For tests: a real mouse click on the ruler. */
    void simulateClick (juce::Point<int> p)
    {
        auto src = juce::Desktop::getInstance().getMainMouseSource();
        juce::MouseEvent e (src, p.toFloat(), juce::ModifierKeys(), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, this, this, juce::Time::getCurrentTime(), p.toFloat(), juce::Time::getCurrentTime(), 1, false);
        mouseDown (e); mouseUp (e);
    }
    int globalTop() const { return Layout::rulerH; }
    int hM() const { return app.showGlobal && (bool) app.song.pget ("glMarkers", true) ? Layout::markerH : 0; }
    int hT() const { return app.showGlobal && (bool) app.song.pget ("glTempo", true) ? Layout::tempoH : 0; }
    int hS() const { return app.showGlobal && (bool) app.song.pget ("glSig", true) ? Layout::sigH : 0; }
    int globalHeight() const { return hM() + hT() + hS(); }
    int chordTop() const { return Layout::rulerH + globalHeight(); }
    bool chordLaneOn() const { return (bool) app.song.pget ("glChord", true); }
    int wantedHeight() const { return chordTop() + (showChords() && chordLaneOn() ? Layout::chordH : 0); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::panel2);
        auto& s = app.song;
        const auto tm = s.map();
        const double endBeat = s.lengthBeats();
        const int rh = Layout::rulerH;
        g.setColour (juce::Colour (0xff141414)); g.fillRect (0, 0, getWidth(), 19);                      // Logic's ruler: bar numbers on a lighter band, beat ticks on a darker one
        g.setColour (juce::Colour (0xff131414)); g.fillRect (0, 19, getWidth(), rh - 19);
        g.setFont (Theme::font (14.0f));
        const int firstBar = juce::jmax (0, tm.barAt (scrollX / ppb) - 1), lastBar = tm.barAt (juce::jmin (endBeat, (scrollX + getWidth()) / ppb)) + 1;
        for (int b = firstBar; b <= lastBar; ++b)
        {
            const double start = tm.barStart (b), len = tm.barLength (b), unit = tm.unitAt (start + 1.0e-6);
            const int x = (int) (start * ppb) - scrollX;
            const int step = len * ppb < 34 ? 4 : (len * ppb < 60 ? 2 : 1);
            if (b % step == 0)
            {
                g.setColour (juce::Colour (0xff3a3a3a)); g.fillRect (x, 0, 1, rh);
                g.setColour (juce::Colour (0xffe6e6e6)); g.drawText (juce::String (b + 1), x + 5, 1, 50, 18, juce::Justification::centredLeft);
            }
            if (unit * ppb >= 14)
                for (double q = unit; q < len - 1.0e-9; q += unit) { g.setColour (juce::Colour (0xff5a5a5a)); g.fillRect ((int) ((start + q) * ppb) - scrollX, rh - 9, 1, 8); }
        }
        {   // beyond the end of the project the bar-number row is hatched with diagonal stripes, as in Logic Pro 13
            const int hx = juce::jmax (0, (int) (endBeat * ppb) - scrollX);
            g.saveState(); g.reduceClipRegion (juce::Rectangle<int> (hx, 0, getWidth() - hx, 19));
            g.setColour (juce::Colour (0xff1e1e1f));
            for (int x = hx - 24; x < getWidth() + 24; x += 7) g.drawLine ((float) x, 20.0f, (float) x + 20.0f, 0.0f, 2.0f);
            g.restoreState();
        }
        juce::Rectangle<float> cb ((float) (s.cycleStart * ppb) - scrollX, 0.0f, (float) ((s.cycleEnd - s.cycleStart) * ppb), 19.0f);
        if (s.cycleOn) { g.setColour (juce::Colour (0xff958128)); g.fillRect (cb); g.setColour (juce::Colour (0xfff2f2f2)); g.drawText (juce::String (tm.barAt (s.cycleStart) + 1), (int) cb.getX() + 5, 1, 50, 18, juce::Justification::centredLeft); }
        else { g.setColour (juce::Colours::white.withAlpha (0.03f)); g.fillRect (cb); }
        if (s.punchOn)                                           // the punch range: where recording is allowed
        {
            g.setColour (Theme::rec); g.fillRect ((float) (s.punchIn * ppb) - scrollX, 0.0f, (float) ((s.punchOut - s.punchIn) * ppb), 3.0f);
            g.setColour (Theme::rec.withAlpha (0.12f)); g.fillRect ((float) (s.punchIn * ppb) - scrollX, 3.0f, (float) ((s.punchOut - s.punchIn) * ppb), (float) rh - 4.0f);
        }
        g.setColour (Theme::line); g.fillRect (0, rh - 1, getWidth(), 1);

        if (app.showGlobal) paintGlobal (g, tm);

        if (showChords())
        {
            const int ct = chordTop();
            g.setColour (Theme::bg); g.fillRect (0, ct, getWidth(), Layout::chordH - 1);
            g.setFont (Theme::font (11.0f, true));
            for (size_t k = 0; k < s.chords.size(); ++k)
            {
                const double end = k + 1 < s.chords.size() ? s.chords[k + 1].beat : s.lengthBeats();
                juce::Rectangle<int> cr ((int) (s.chords[k].beat * ppb) - scrollX + 1, ct + 2, juce::jmax (8, (int) ((end - s.chords[k].beat) * ppb) - 2), Layout::chordH - 5);
                if (cr.getRight() < 0 || cr.getX() > getWidth()) continue;
                g.setColour (juce::Colour (0xffa31fc9)); g.fillRoundedRectangle (cr.toFloat().withX (cr.toFloat().getX() - 1.0f).withWidth (cr.toFloat().getWidth() + 2.0f), 0.0f);
                g.setColour (juce::Colours::white);
                g.drawText (Chords::name (s.chords[k]), cr.reduced (5, 0), juce::Justification::centredLeft, true);
            }
            g.setColour (Theme::line); g.fillRect (0, getHeight() - 1, getWidth(), 1);
        }
        const float px = (float) (app.position() * ppb) - scrollX;
        juce::Path tri; tri.addTriangle (px - 6, 13, px + 6, 13, px, 22);
        g.setColour (juce::Colours::white); g.fillPath (tri);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        inCycle = false; moved = false; inChords = false; drag = DragNone;
        const double b = (e.x + scrollX) / ppb;
        if (e.y >= chordTop()) { inChords = true; chordMenu (b); return; }
        if (app.showGlobal && e.y >= globalTop()) { globalDown (e, b); return; }
        inCycle = e.y < 13;
        onBar = b >= app.song.cycleStart && b <= app.song.cycleEnd;
        s0 = app.song.cycleStart; e0 = app.song.cycleEnd; downBeat = b;
        if (! inCycle) app.locate (std::round (b * 4) / 4);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (drag != DragNone) { globalDrag (e); return; }
        if (inChords) return;
        const double b = (e.x + scrollX) / ppb;
        if (! inCycle) { app.locate (std::round (b * 4) / 4); return; }
        if (! moved) { if (std::abs (e.getDistanceFromDragStartX()) < 4) return; moved = true; app.begin(); }
        auto& s = app.song;
        const auto tm = s.map();
        if (onBar)
        {
            const double d = app.snapTo (s0 + (b - downBeat)) - s0, len = e0 - s0;
            s.cycleStart = juce::jlimit (0.0, juce::jmax (0.0, s.lengthBeats() - len), s0 + d); s.cycleEnd = s.cycleStart + len;
        }
        else
        {
            const double a = tm.barFloorBeat (downBeat), c = juce::jlimit (0.0, s.lengthBeats(), tm.barStart (tm.barAt (b + tm.barLengthAt (b) * 0.5)));
            s.cycleStart = juce::jmin (a, c); s.cycleEnd = juce::jmax (a, c) + (c > a ? 0 : tm.barLengthAt (a));
        }
        s.cycleOn = true;
        app.changed();
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (inCycle && ! moved) { app.begin(); app.song.cycleOn = ! app.song.cycleOn; app.changed(); }
        drag = DragNone;
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (! app.showGlobal || e.y < globalTop() || e.y >= chordTop()) return;
        const double b = (e.x + scrollX) / ppb;
        if (e.y < globalTop() + hM()) { if (int id = markerAt (e.x)) renameMarker (id); }
        else if (e.y < globalTop() + hM() + hT()) { if (tempoPointAt (e.getPosition()) >= -1) typeTempo (tempoPointAt (e.getPosition())); }
        else signatureMenu (b);
    }

    /** Menu for the chord at (or to be added at) a beat. */
    void chordMenu (double beat)
    {
        auto& s = app.song;
        const double half = s.barBeats() / 2.0;
        const double slot = std::floor (beat / half + 1.0e-9) * half;      // chords sit on half-bar positions
        const auto current = Chords::at (s, beat);
        const bool exact = std::abs (current.beat - slot) < 1.0e-6 && ! s.chords.empty();
        juce::PopupMenu m, roots, quals;
        for (int k = 0; k < 12; ++k) roots.addItem (100 + k, Chords::noteNames[k], true, current.root == k);
        for (int k = 0; k < Chords::numQualities; ++k)
            quals.addItem (200 + k, juce::String (Chords::noteNames[current.root]) + Chords::qualities[k].suffix + (k == 0 ? "  (major)" : ""), true, current.quality == k);
        m.addSectionHeader ("Chord at bar " + juce::String (slot / s.barBeats() + 1.0, 1));
        m.addSubMenu ("Root", roots);
        m.addSubMenu ("Type", quals);
        m.addSeparator();
        juce::PopupMenu inKey;
        for (int d = 0; d < 7; ++d) inKey.addItem (300 + d, Chords::name (Chords::onDegree (s, d, 0, false)));
        m.addSubMenu ("Chords in " + Chords::keyName (s.key, s.minor), inKey);
        m.addItem (1, "Remove This Chord", exact && s.chords.size() > 1);
        NativeMenu::show (m, juce::PopupMenu::Options().withMousePosition(), [this, slot, current] (int r)
        {
            if (r >= 300) { auto c = Chords::onDegree (app.song, r - 300, slot, false); app.setChord (slot, c.root, c.quality); }
            else if (r >= 200) app.setChord (slot, current.root, r - 200);
            else if (r >= 100) app.setChord (slot, r - 100, current.quality);
            else if (r == 1) app.removeChord (current.beat);
        });
    }

private:
    AppState& app; double& ppb;
    bool inCycle = false, moved = false, onBar = false, inChords = false;
    double s0 = 0, e0 = 0, downBeat = 0;
    enum Drag { DragNone, DragMarker, DragTempo } drag = DragNone;
    int dragId = 0;                 // marker id, or tempo point index (-1 = the first tempo)
    bool dragUndone = false;

    // ---------- the global tracks ----------
    int markerTop() const { return globalTop(); }
    int tempoTop() const { return globalTop() + hM(); }
    int sigTop() const { return globalTop() + hM() + hT(); }

    /** The tempo lane shows a range around what is used, so small changes are visible and still easy to drag. */
    void tempoRange (double& lo, double& hi) const
    {
        auto& s = app.song;
        lo = hi = s.tempo;
        for (auto& p : s.tempoPoints) { lo = juce::jmin (lo, p.bpm); hi = juce::jmax (hi, p.bpm); }
        lo = juce::jmax (10.0, lo - 25.0); hi = juce::jmin (400.0, hi + 25.0);
        if (hi - lo < 60.0) hi = lo + 60.0;
    }
    float bpmY (double bpm) const
    {
        double lo, hi; tempoRange (lo, hi);
        return (float) tempoTop() + 3.0f + (float) ((1.0 - (bpm - lo) / (hi - lo)) * (Layout::tempoH - 6));
    }
    double yToBpm (int y) const
    {
        double lo, hi; tempoRange (lo, hi);
        return juce::jlimit (10.0, 999.0, std::round ((lo + (1.0 - (double) (y - tempoTop() - 3) / (double) (Layout::tempoH - 6)) * (hi - lo)) * 10.0) / 10.0);
    }

    void paintGlobal (juce::Graphics& g, const TempoMap& tm)
    {
        auto& s = app.song;
        g.setColour (Theme::bg.darker (0.15f)); g.fillRect (0, globalTop(), getWidth(), globalHeight());
        g.setColour (Theme::line);
        g.fillRect (0, tempoTop() - 1, getWidth(), 1); g.fillRect (0, sigTop() - 1, getWidth(), 1); g.fillRect (0, chordTop() - 1, getWidth(), 1);
        // markers
        g.setFont (Theme::font (10.0f, true));
        if (hM() > 0) for (auto& k : s.markers)
        {
            const int x = (int) (k.beat * ppb) - scrollX;
            if (x < -120 || x > getWidth()) continue;
            const auto col = Theme::track (k.colour);
            g.setColour (col); g.fillRect (x, markerTop(), 2, Layout::markerH);
            juce::Path flag; flag.addRoundedRectangle ((float) x + 2.0f, (float) markerTop() + 2.0f, (float) juce::GlyphArrangement::getStringWidth (Theme::font (10.0f, true), k.name) + 12.0f, (float) Layout::markerH - 4.0f, 2.0f);
            g.setColour (col.withAlpha (0.28f)); g.fillPath (flag);
            g.setColour (Theme::text); g.drawText (k.name, x + 7, markerTop(), 160, Layout::markerH, juce::Justification::centredLeft);
        }
        // tempo
        juce::Path line;
        bool first = true;
        if (hT() > 0) for (int x = 0; x <= getWidth(); x += 2)
        {
            const float y = bpmY (tm.bpmAtBeat (juce::jmax (0.0, (x + scrollX) / ppb)));
            if (first) { line.startNewSubPath (0.0f, y); first = false; } else line.lineTo ((float) x, y);
        }
        if (hT() > 0) { g.setColour (juce::Colour (0xff62d6a2)); g.strokePath (line, juce::PathStrokeType (1.6f)); }
        g.setFont (Theme::font (9.5f, true));
        auto point = [&] (double beat, double bpm)
        {
            const float x = (float) (beat * ppb) - (float) scrollX, y = bpmY (bpm);
            if (x < -60 || x > getWidth() + 10) return;
            g.setColour (Theme::bg); g.fillEllipse (x - 4.5f, y - 4.5f, 9.0f, 9.0f);
            g.setColour (juce::Colour (0xff62d6a2)); g.fillEllipse (x - 3.5f, y - 3.5f, 7.0f, 7.0f);
            g.setColour (Theme::text); g.drawText (juce::String (bpm, 1), (int) x + 6, tempoTop(), 50, 12, juce::Justification::centredLeft);
        };
        if (hT() > 0) { point (0.0, s.tempo); for (auto& p : s.tempoPoints) point (p.beat, p.bpm); }
        // signatures
        g.setFont (Theme::font (10.5f, true));
        if (hS() > 0) for (auto& sg : tm.signatureList())
        {
            const int x = (int) (tm.barStart (sg.bar) * ppb) - scrollX;
            if (x < -60 || x > getWidth()) continue;
            g.setColour (juce::Colour (0xff3a3d55)); g.fillRoundedRectangle ((float) x + 1.0f, (float) sigTop() + 2.0f, 34.0f, (float) Layout::sigH - 4.0f, 3.0f);
            g.setColour (juce::Colour (0xffc9ccff)); g.drawText (juce::String (sg.num) + "/" + juce::String (sg.den), x + 1, sigTop(), 34, Layout::sigH, juce::Justification::centred);
        }
    }

    int markerAt (int x) const
    {
        for (auto& k : app.song.markers)
        {
            const int mx = (int) (k.beat * ppb) - scrollX;
            const int w = juce::GlyphArrangement::getStringWidth (Theme::font (10.0f, true), k.name) + 14;
            if (x >= mx - 3 && x <= mx + w) return k.id;
        }
        return 0;
    }
    /** -2 = nothing, -1 = the first tempo, otherwise an index into tempoPoints. */
    int tempoPointAt (juce::Point<int> p) const
    {
        auto near = [&] (double beat, double bpm) { return std::abs ((float) (beat * ppb) - (float) scrollX - (float) p.x) < 7.0f && std::abs (bpmY (bpm) - (float) p.y) < 8.0f; };
        if (near (0.0, app.song.tempo)) return -1;
        for (int i = 0; i < (int) app.song.tempoPoints.size(); ++i) if (near (app.song.tempoPoints[(size_t) i].beat, app.song.tempoPoints[(size_t) i].bpm)) return i;
        return -2;
    }
    Marker* markerById (int id) { for (auto& k : app.song.markers) if (k.id == id) return &k; return nullptr; }

    void globalDown (const juce::MouseEvent& e, double beat)
    {
        auto& s = app.song;
        dragUndone = false;
        if (e.y < tempoTop())                                   // ---- markers
        {
            const int id = markerAt (e.x);
            if (e.mods.isPopupMenu() && id != 0)
            {
                juce::PopupMenu m;
                m.addItem (1, "Rename..."); m.addItem (2, "Go to Marker"); m.addSeparator(); m.addItem (3, "Delete");
                NativeMenu::show (m, juce::PopupMenu::Options().withMousePosition(), [this, id] (int r)
                {
                    if (r == 1) renameMarker (id);
                    else if (r == 2) { if (auto* k = markerById (id)) app.locate (k->beat); }
                    else if (r == 3) { app.begin(); std::erase_if (app.song.markers, [id] (const Marker& k) { return k.id == id; }); app.changed(); }
                });
                return;
            }
            if (id != 0) { drag = DragMarker; dragId = id; return; }
            app.begin();
            Marker k; k.id = s.newId(); k.beat = juce::jmax (0.0, app.snapTo (beat)); k.name = "Marker " + juce::String ((int) s.markers.size() + 1); k.colour = (int) s.markers.size() % 8;
            s.markers.push_back (k);
            std::sort (s.markers.begin(), s.markers.end(), [] (const Marker& a, const Marker& b) { return a.beat < b.beat; });
            drag = DragMarker; dragId = k.id; dragUndone = true;
            app.changed();
            return;
        }
        if (e.y < sigTop())                                     // ---- tempo
        {
            const int idx = tempoPointAt (e.getPosition());
            if (e.mods.isPopupMenu()) { tempoMenu (idx, beat); return; }
            if (idx >= -1) { drag = DragTempo; dragId = idx; return; }
            app.begin();
            TempoPoint tp; tp.beat = juce::jmax (0.01, app.snapTo (beat)); tp.bpm = app.song.map().bpmAtBeat (tp.beat);
            s.tempoPoints.push_back (tp);
            std::sort (s.tempoPoints.begin(), s.tempoPoints.end(), [] (const TempoPoint& a, const TempoPoint& b) { return a.beat < b.beat; });
            for (int i = 0; i < (int) s.tempoPoints.size(); ++i) if (s.tempoPoints[(size_t) i].beat == tp.beat) dragId = i;
            drag = DragTempo; dragUndone = true;
            app.changed();
            return;
        }
        signatureMenu (beat);                                   // ---- signature
    }

    void globalDrag (const juce::MouseEvent& e)
    {
        auto& s = app.song;
        if (! dragUndone) { if (e.getDistanceFromDragStart() < 3) return; app.begin(); dragUndone = true; }
        const double beat = juce::jmax (0.0, app.snapTo ((e.x + scrollX) / ppb));
        if (drag == DragMarker)
        {
            if (auto* k = markerById (dragId)) { k->beat = beat; std::sort (s.markers.begin(), s.markers.end(), [] (const Marker& a, const Marker& b) { return a.beat < b.beat; }); app.changed(); }
        }
        else if (drag == DragTempo)
        {
            const double bpm = yToBpm (e.y);
            if (dragId == -1) s.tempo = bpm;
            else if (dragId >= 0 && dragId < (int) s.tempoPoints.size())
            {
                auto& p = s.tempoPoints[(size_t) dragId];
                const double lo = dragId > 0 ? s.tempoPoints[(size_t) dragId - 1].beat + 0.01 : 0.01;
                const double hi = dragId + 1 < (int) s.tempoPoints.size() ? s.tempoPoints[(size_t) dragId + 1].beat - 0.01 : 1.0e6;
                p.beat = juce::jlimit (lo, hi, beat); p.bpm = bpm;
            }
            app.changed();
        }
    }

    void renameMarker (int id)
    {
        auto* k = markerById (id);
        if (k == nullptr) return;
        auto* w = new juce::AlertWindow ("Rename Marker", {}, juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", k->name);
        w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, id] (int r)
        {
            const auto name = w->getTextEditorContents ("name").trim();
            if (r == 1 && name.isNotEmpty()) if (auto* mk = markerById (id)) { app.begin(); mk->name = name; app.changed(); }
        }), true);
    }

    void typeTempo (int idx)
    {
        auto& s = app.song;
        const double current = idx == -1 ? s.tempo : (idx >= 0 && idx < (int) s.tempoPoints.size() ? s.tempoPoints[(size_t) idx].bpm : s.tempo);
        auto* w = new juce::AlertWindow ("Tempo", "Beats per minute", juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("bpm", juce::String (current, 2));
        w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, idx] (int r)
        {
            const double bpm = w->getTextEditorContents ("bpm").getDoubleValue();
            if (r != 1 || bpm < 10.0 || bpm > 999.0) return;
            app.begin();
            if (idx == -1) app.song.tempo = bpm;
            else if (idx >= 0 && idx < (int) app.song.tempoPoints.size()) app.song.tempoPoints[(size_t) idx].bpm = bpm;
            app.changed();
        }), true);
    }

    void tempoMenu (int idx, double beat)
    {
        juce::PopupMenu m;
        auto& s = app.song;
        m.addItem (1, "Set Tempo...", idx >= -1);
        m.addItem (2, "Ramp to the Next Tempo", idx >= 0 && idx + 1 < (int) s.tempoPoints.size() || (idx == -1 && ! s.tempoPoints.empty()), idx >= 0 && s.tempoPoints[(size_t) idx].ramp);
        m.addItem (3, "Delete Tempo Change", idx >= 0);
        m.addSeparator();
        m.addItem (4, "Add Tempo Change Here");
        NativeMenu::show (m, juce::PopupMenu::Options().withMousePosition(), [this, idx, beat] (int r)
        {
            auto& sg = app.song;
            if (r == 1) typeTempo (idx);
            else if (r == 2)
            {
                app.begin();
                if (idx == -1) sg.baseRamp = ! sg.baseRamp; else sg.tempoPoints[(size_t) idx].ramp = ! sg.tempoPoints[(size_t) idx].ramp;
                app.changed();
            }
            else if (r == 3) { app.begin(); sg.tempoPoints.erase (sg.tempoPoints.begin() + idx); app.changed(); }
            else if (r == 4)
            {
                app.begin();
                TempoPoint tp; tp.beat = juce::jmax (0.01, app.snapTo (beat)); tp.bpm = sg.map().bpmAtBeat (tp.beat);
                sg.tempoPoints.push_back (tp);
                std::sort (sg.tempoPoints.begin(), sg.tempoPoints.end(), [] (const TempoPoint& a, const TempoPoint& b) { return a.beat < b.beat; });
                app.changed();
            }
        });
    }

    void signatureMenu (double beat)
    {
        auto& s = app.song;
        const auto tm = s.map();
        const int bar = tm.barAt (beat);
        juce::PopupMenu m;
        static const int sigs[][2] = { { 2, 4 }, { 3, 4 }, { 4, 4 }, { 5, 4 }, { 6, 4 }, { 7, 4 }, { 3, 8 }, { 5, 8 }, { 6, 8 }, { 7, 8 }, { 9, 8 }, { 12, 8 } };
        m.addSectionHeader ("Signature from bar " + juce::String (bar + 1));
        for (int i = 0; i < 12; ++i) m.addItem (i + 1, juce::String (sigs[i][0]) + "/" + juce::String (sigs[i][1]), true, tm.numAt (tm.barStart (bar) + 1.0e-6) == sigs[i][0] && tm.denAt (tm.barStart (bar) + 1.0e-6) == sigs[i][1]);
        bool exists = false;
        for (auto& sg : s.sigPoints) exists |= sg.bar == bar;
        m.addSeparator();
        m.addItem (100, "Remove This Signature Change", exists);
        NativeMenu::show (m, juce::PopupMenu::Options().withMousePosition(), [this, bar] (int r)
        {
            auto& sg = app.song;
            if (r <= 0) return;
            app.begin();
            if (r == 100) std::erase_if (sg.sigPoints, [bar] (const SigPoint& p) { return p.bar == bar; });
            else
            {
                const int n = sigs[r - 1][0], d = sigs[r - 1][1];
                if (bar == 0) { sg.sigNum = n; sg.sigDen = d; }
                else
                {
                    std::erase_if (sg.sigPoints, [bar] (const SigPoint& p) { return p.bar == bar; });
                    sg.sigPoints.push_back ({ bar, n, d });
                }
            }
            sg.fit (sg.lengthBeats(), 0);
            app.changed();
        });
    }
};

class Timeline : public juce::Component
{
public:
    ProxyList<AccessibleProxy> regionProxies;
    juce::String a11ySig;
    /** An accessible item for every region (up to 600), so that regions can be found and selected without the mouse. */
    void syncAccessibility()
    {
        juce::String sig; sig << (int) (ppb * 100) << "|" << app.selRegion << "|";
        int count = 0;
        for (auto& tr : app.song.tracks) for (auto& r : tr.regions) if (! r.isTake) { sig << r.id << r.name << (int) (r.start * 100) << (int) (r.length * 100) << (int) r.mute << ";"; ++count; }
        if (sig == a11ySig) return;
        a11ySig = sig;
        regionProxies.resize (*this, (size_t) juce::jmin (count, 600));
        size_t k = 0;
        for (size_t ti = 0; ti < app.song.tracks.size() && k < regionProxies.items.size(); ++ti)
            for (auto& r : app.song.tracks[ti].regions)
            {
                if (r.isTake || k >= regionProxies.items.size()) continue;
                const int id = r.id, tid = app.song.tracks[ti].id;
                AccessibleProxy::Spec s; s.title = app.regionWords (r, &app.song.tracks[ti]); s.description = id == app.selRegion ? "selected" : ""; s.role = juce::AccessibilityRole::row;
                s.press = [this, id, tid] { app.selTrack = tid; app.selRegion = app.editRegion = id; app.refresh(); };
                regionProxies.items[k++]->apply (regionRect ((int) ti, r), std::move (s));
            }
    }

    Timeline (AppState& a, double& pixelsPerBeat) : app (a), ppb (pixelsPerBeat) {}

    void paint (juce::Graphics& g) override
    {
        auto clip = g.getClipBounds();
        g.fillAll (Theme::bg);
        auto& s = app.song;
        int i = 0;
        for (auto& t : s.tracks)
        {
            if (app.trackHidden (t)) { ++i; continue; }
            const int y = rowYOf (app, i);
            if (t.id == app.selTrack) { g.setColour (juce::Colours::white.withAlpha (0.045f)); g.fillRect (clip.getX(), y, clip.getWidth(), Layout::trackH); }
            g.setColour (juce::Colours::white.withAlpha (0.05f)); g.fillRect (clip.getX(), y + Layout::trackH - 1, clip.getWidth(), 1);
            ++i;
        }
        const int rowsH = app.visibleRowCount() * Layout::trackH;
        const auto tm = s.map();
        const int bar0 = juce::jmax (0, tm.barAt (clip.getX() / ppb) - 1), bar1 = tm.barAt (juce::jmin (s.lengthBeats(), clip.getRight() / ppb)) + 1;
        for (int bar = bar0; bar <= bar1; ++bar)
        {
            const double start = tm.barStart (bar), len = tm.barLength (bar), unit = tm.unitAt (start + 1.0e-6);
            g.setColour (juce::Colours::white.withAlpha (0.07f));
            g.fillRect ((int) (start * ppb), 0, 1, juce::jmax (rowsH, getHeight()));
            if (unit * ppb >= 10)
            {
                g.setColour (juce::Colours::white.withAlpha (0.028f));
                for (double q = unit; q < len - 1.0e-9; q += unit) g.fillRect ((int) ((start + q) * ppb), 0, 1, juce::jmax (rowsH, getHeight()));
            }
        }
        i = 0;
        for (auto& t : s.tracks)
        {
            for (auto& r : t.regions)
            {
                if (r.isTake) continue;                                 // takes live in the comp editor; only what plays is shown here
                auto rr = regionRect (i, r);
                const auto col = r.mute ? juce::Colour (0xff6b6e76) : Theme::track (r.colour >= 0 ? r.colour : t.colour);
                if (r.loop && r.length > 0)
                {
                    const double end = app.loopEnd (t, r);
                    for (double b = r.start + r.length; b < end - 1.0e-6; b += r.length)
                    {
                        juce::Rectangle<int> lr ((int) (b * ppb), rr.getY(), juce::jmax (3, (int) (juce::jmin (r.length, end - b) * ppb) - 1), rr.getHeight());
                        if (! lr.intersects (clip)) continue;
                        g.setColour (col.interpolatedWith (Theme::bg, 0.86f));
                        g.fillRoundedRectangle (lr.toFloat(), 5.0f);
                        g.setColour (col.withAlpha (0.45f));
                        g.drawRoundedRectangle (lr.toFloat().reduced (0.5f), 5.0f, 1.0f);
                        g.saveState(); g.reduceClipRegion (lr);
                        if (! r.isAudio()) paintNotes (g, r, lr.withTrimmedTop (16).reduced (0, 2), col.withAlpha (0.5f));
                        g.restoreState();
                    }
                }
                if (! rr.intersects (clip)) continue;
                const bool sel = r.id == app.selRegion;
                auto rf = rr.toFloat();
                const auto body = r.mute ? col.interpolatedWith (juce::Colour (0xff1f1f22), 0.75f) : sel ? col.brighter (0.28f) : col;
                // Logic Pro 13: a flat, saturated region with one thin darker outline; the name sits on the body in white, no header band
                g.setColour (body); g.fillRoundedRectangle (rf, 5.0f);
                g.setColour (body.darker (0.35f)); g.drawRoundedRectangle (rf.reduced (0.5f), 5.0f, 1.0f);
                g.setColour (juce::Colours::white.withAlpha (r.mute ? 0.5f : 0.96f));
                g.setFont (Theme::font (14.0f));
                g.drawText (juce::String (r.locked ? "(locked) " : "") + (r.mute ? "(muted) " : "") + r.name + (r.loop ? "  (loop)" : "") + (r.takeGroup != 0 && r.isAudio() ? "  (comp)" : (r.takeGroup != 0 ? "  (takes)" : "")) + (r.reverse ? "  (reversed)" : "") + (r.flex ? "  (tempo sync)" : ""), rr.withHeight (15).reduced (5, 0), juce::Justification::centredLeft, true);
                if (r.isAudio()) paintWave (g, r, rr.withTrimmedTop (16).reduced (0, 2), sel ? juce::Colour (0xd0141518) : juce::Colours::white.withAlpha (0.85f));       // as in Logic: dark wave on the bright selected region, light on a dimmer one
                else if (t.kind == Track::Audio)
                {
                    g.setColour (Theme::rec.withAlpha (0.35f));
                    g.fillRect (rr.withTrimmedTop (16).reduced (1, 1));
                }
                else paintNotes (g, r, rr.withTrimmedTop (16).reduced (0, 2), sel ? juce::Colour (0xe0141518) : juce::Colours::white.withAlpha (0.88f));
                if (r.isAudio()) paintFades (g, r, rr, sel);
                if (app.showClipGain && sel && r.isAudio()) paintGainEnv (g, r, rr);
                if (app.showFlexTime && sel && r.isAudio()) paintWarps (g, r, rr);
                if (sel) { g.setColour (juce::Colours::white.withAlpha (0.95f)); g.drawRoundedRectangle (rf.reduced (0.5f), 4.0f, 1.6f); }
                
            }
            if (app.showAutomation) paintAutomation (g, t, i, clip);
            ++i;
        }
        if (s.tracks.empty())
        {
            g.setColour (Theme::dim); g.setFont (Theme::font (13.0f));
            g.drawText ("Add a track with the + Track button", getLocalBounds().withHeight (120), juce::Justification::centred);
        }
        g.setColour (juce::Colours::white);
        g.fillRect ((int) (app.position() * ppb), 0, 1, getHeight());
    }

    void simulateClick (juce::Point<int> p)
    {
        auto src = juce::Desktop::getInstance().getMainMouseSource();
        juce::MouseEvent e (src, p.toFloat(), juce::ModifierKeys(), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, this, this, juce::Time::getCurrentTime(), p.toFloat(), juce::Time::getCurrentTime(), 1, false);
        mouseDown (e); mouseUp (e);
    }
    void simulateDrag (juce::Point<int> from, juce::Point<int> to)
    {
        auto src = juce::Desktop::getInstance().getMainMouseSource();
        juce::MouseEvent down (src, from.toFloat(), juce::ModifierKeys(), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, this, this, juce::Time::getCurrentTime(), from.toFloat(), juce::Time::getCurrentTime(), 1, false);
        juce::MouseEvent move (src, to.toFloat(), juce::ModifierKeys(), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, this, this, juce::Time::getCurrentTime(), from.toFloat(), juce::Time::getCurrentTime(), 1, true);
        mouseDown (down); mouseDrag (move); mouseUp (move);
    }
    /** The scissors, glue, eraser, mute and pencil tools. Returns true if the click was used. */
    bool toolClick (const juce::MouseEvent& e, int ti)
    {
        auto& t = app.song.tracks[(size_t) ti];
        const double beat = app.snapTo (e.x / ppb);
        for (int k = (int) t.regions.size(); --k >= 0;)
        {
            auto& r = t.regions[(size_t) k];
            if (r.isTake || ! regionRect (ti, r).contains (e.getPosition())) continue;
            const int id = r.id;
            switch (app.arrTool)
            {
                case 1: app.selectRegion (id); app.locate (beat); app.splitRegion(); return true;
                case 2: app.selectRegion (id); app.joinRegions(); return true;
                case 3: app.selectRegion (id); app.deleteSelection(); return true;
                case 4: app.begin(); r.mute = ! r.mute; app.changed(); return true;
                case 6: app.selectRegion (id); mode = Slip; dragId = id; start0 = r.start; len0 = r.length; orig = r; return true;
                default: return false;
            }
        }
        if (app.arrTool == 5 && t.kind == Track::Instrument) { app.createRegion (t.id, beat); return true; }
        return false;
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        mode = None; moved = false; rippleStarts.clear();
        const int ti = trackAtY (app, e.y);
        if (ti < 0 || ti >= (int) app.song.tracks.size()) { app.selRegion = 0; app.refresh(); return; }
        auto& t = app.song.tracks[(size_t) ti];
        if (app.showAutomation) { automationDown (e, t, ti); return; }
        if (app.arrTool != 0 && ! e.mods.isPopupMenu() && toolClick (e, ti)) return;
        for (int k = (int) t.regions.size(); --k >= 0;)
        {
            auto& r = t.regions[(size_t) k];
            if (r.isTake) continue;
            auto rr = regionRect (ti, r);
            if (rr.contains (e.getPosition()))
            {
                if (e.mods.isPopupMenu()) { app.selectRegion (r.id); regionMenu (r.id); return; }
                if (app.showClipGain && r.isAudio() && r.id == app.selRegion && gainDown (e, r, rr)) return;
                if (app.showFlexTime && r.isAudio() && r.id == app.selRegion && flexDown (e, r, rr)) return;
                const bool band = r.isAudio() && e.y >= rr.getY() + 15 && e.y < rr.getY() + 29;
                if (band && std::abs (e.x - (rr.getX() + (int) (r.fadeIn * ppb))) < 8) mode = FadeIn;
                else if (band && std::abs (e.x - (rr.getRight() - (int) (r.fadeOut * ppb))) < 8) mode = FadeOut;
                else mode = e.x > rr.getRight() - 8 ? Resize : (e.x < rr.getX() + 7 && rr.getWidth() > 24 ? TrimLeft : Move);
                dragId = r.id; start0 = r.start; len0 = r.length; orig = r;
                copyOnDrag = mode == Move && e.mods.isAltDown();
                app.selectRegion (r.id);
                if (r.locked) mode = None;                              // a locked region can be selected but not moved, trimmed or faded
                return;
            }
        }
        app.selRegion = 0;
        app.selectTrack (t.id);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (mode == None) return;
        if (mode == GainDrag) { gainDrag (e); return; }
        if (mode == FlexDrag) { flexDrag (e); return; }
        if (mode == AutoDrag) { automationDrag (e); return; }
        if (! moved)
        {
            if (e.getDistanceFromDragStart() < 3) return;
            moved = true; app.begin();
            if (copyOnDrag)          // leave a copy behind and drag the original
            {
                Track* owner = nullptr;
                if (auto* r = app.song.region (dragId, &owner))
                {
                    Region c = *r;
                    c.id = app.song.newId();
                    for (auto& n : c.notes) if (n.id != 0) n.id = app.song.newId();
                    owner->regions.push_back (c);
                }
            }
        }
        Track* owner = nullptr;
        auto* r = app.song.region (dragId, &owner);
        if (r == nullptr) return;
        const double d = e.getDistanceFromDragStartX() / ppb;
        const double minLen = app.snapBeats() > 0 ? juce::jmin (app.snapBeats(), 1.0) : 0.25;
        if (mode == Slip)
        {
            const auto tm = app.song.map();
            if (orig.isAudio() && std::abs (orig.rate - 1.0) < 1.0e-6)
            {
                auto data = app.engine.audioData (orig.file);
                const double sec = tm.secondsAtBeat (start0 + d) - tm.secondsAtBeat (start0);
                const double maxOff = data != nullptr ? juce::jmax (0.0, data->seconds() - orig.durSec) : 1.0e9;
                r->offset = juce::jlimit (0.0, maxOff, orig.offset - sec);
            }
            else if (! orig.isAudio() && orig.player == 0)
            {
                r->notes = orig.notes;
                double shift = d; double lo = 1.0e9; for (auto& n : orig.notes) lo = juce::jmin (lo, n.start);
                if (! orig.notes.empty()) shift = juce::jmax (shift, -lo);
                for (auto& n : r->notes) n.start += shift;
            }
        }
        else if (mode == FadeIn)
            r->fadeIn = juce::jlimit (0.0, juce::jmax (0.0, r->length - r->fadeOut), orig.fadeIn + d);
        else if (mode == FadeOut)
            r->fadeOut = juce::jlimit (0.0, juce::jmax (0.0, r->length - r->fadeIn), orig.fadeOut - d);
        else if (mode == TrimLeft)
        {
            // move the left edge; what the region plays stays where it is on the timeline
            double delta = app.snapTo (start0 + d) - start0;
            delta = juce::jmin (delta, len0 - minLen);
            delta = juce::jmax (delta, -start0);
            const auto tm = app.song.map();
            // how much file time one second of the region covers (1 unless the audio is stretched)
            const double rateEff = orig.flex && orig.srcBpm > 0 ? 1.0 : ((orig.srcDur > 0 && orig.durSec > 0) ? orig.srcDur / orig.durSec : 1.0);
            const double perBeat = orig.flex && orig.srcBpm > 0 ? 60.0 / orig.srcBpm : 0.0;       // flex: file seconds per beat
            if (orig.isAudio())      // not before the start of the file
            {
                if (perBeat > 0) delta = juce::jmax (delta, -orig.offset / perBeat);
                else delta = juce::jmax (delta, tm.beatAtSeconds (tm.secondsAtBeat (start0) - orig.offset / rateEff) - start0);
            }
            r->start = start0 + delta; r->length = len0 - delta;
            if (orig.isAudio())
            {
                const double moved = tm.secondsAtBeat (r->start) - tm.secondsAtBeat (start0);
                const double fileMoved = perBeat > 0 ? delta * perBeat : moved * rateEff;
                r->offset = juce::jmax (0.0, orig.offset + fileMoved);
                r->durSec = juce::jmax (0.01, orig.durSec - moved);
                if (orig.srcDur > 0) r->srcDur = juce::jmax (0.01, orig.srcDur - fileMoved);
            }
            else if (orig.player == 0)
            {
                r->notes = orig.notes;
                for (auto& n : r->notes) n.start -= delta;
            }
        }
        else if (mode == Resize)
        {
            r->length = juce::jmax (minLen, app.snapTo (start0 + len0 + d) - start0);
            if (app.rippleMode)
            {
                if (rippleStarts.empty()) for (auto& o : owner->regions) if (o.id != dragId && o.start >= start0 + len0 - 1.0e-6) rippleStarts[o.id] = o.start;
                for (auto& o : owner->regions) { auto it = rippleStarts.find (o.id); if (it != rippleStarts.end()) o.start = juce::jmax (0.0, it->second + (r->length - len0)); }
            }
            if (r->isAudio()) app.audioLengthEdited (*r);
            app.song.fit (r->start + r->length, 2);
        }
        else
        {
            const double prevStart = r->start;
            r->start = juce::jmax (0.0, app.snapTo (start0 + d));
            if (std::abs (r->start - prevStart) > 1.0e-9 && ((int) app.song.pget ("moveAuto", 0) == 1 || ((int) app.song.pget ("moveAuto", 0) == 2 && e.mods.isAltDown())))       // Move Track Automation with Regions
                for (auto* pts : { &owner->volAuto, &owner->panAuto }) for (auto& p : *pts) if (p.beat >= prevStart - 1.0e-9 && p.beat <= prevStart + r->length + 1.0e-9) p.beat += r->start - prevStart;
            app.song.fit (r->start + r->length, 2);
            const int ti = trackAtY (app, e.y);
            if (ti >= 0 && ti < (int) app.song.tracks.size())
            {
                auto& dest = app.song.tracks[(size_t) ti];
                if (dest.id != owner->id && dest.kind == owner->kind)
                {
                    Region copy = *r;
                    const int id = copy.id;
                    owner->regions.erase (std::remove_if (owner->regions.begin(), owner->regions.end(), [id] (const Region& x) { return x.id == id; }), owner->regions.end());
                    dest.regions.push_back (copy);
                    app.selTrack = dest.id;
                }
            }
        }
        app.changed();
    }

    void mouseUp (const juce::MouseEvent&) override { if (mode == AutoDrag || mode == GainDrag || mode == FlexDrag) { mode = None; gainPoint = -1; warpPoint = -1; repaint(); } }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const int ti = trackAtY (app, e.y);
        if (ti < 0 || ti >= (int) app.song.tracks.size()) return;
        auto& t = app.song.tracks[(size_t) ti];
        if (app.showAutomation)
        {
            const int k = pointAt (t, ti, e.getPosition());
            if (k >= 0) { auto& pts = app.autoPoints (t); pts.erase (pts.begin() + k); app.changed(); }   // undo step was taken on the first click
            return;
        }
        for (auto& r : t.regions)
            if (! r.isTake && regionRect (ti, r).contains (e.getPosition())) { if (! r.isAudio() || r.takeGroup != 0) app.bottom = BottomPane::editor; app.selectRegion (r.id); return; }
        app.createRegion (t.id, app.barFloor (e.x / ppb));
    }

private:
    AppState& app; double& ppb;
    enum Mode { None, Move, Resize, TrimLeft, FadeIn, FadeOut, AutoDrag, Slip, GainDrag, FlexDrag } mode = None;
    int gainPoint = -1, warpPoint = -1;
    std::map<int, double> rippleStarts;
    bool moved = false, copyOnDrag = false; int dragId = 0; double start0 = 0, len0 = 0;
    Region orig;
    int autoTrack = 0, autoIndex = -1, autoTrackIndex = 0;

    juce::Rectangle<int> regionRect (int trackIndex, const Region& r) const
    {
        return { (int) (r.start * ppb), rowYOf (app, trackIndex) + 3, juce::jmax (4, (int) (r.length * ppb) - 1), Layout::trackH - 7 };
    }

    void regionMenu (int id)
    {
        auto* r = app.song.region (id);
        if (r == nullptr) return;
        juce::PopupMenu m;
        m.addItem (1, "Mute", true, r->mute);
        m.addItem (2, "Loop", true, r->loop);
        m.addSeparator();
        m.addItem (3, "Split at Playhead");
        m.addItem (4, "Repeat");
        m.addItem (5, "Copy");
        m.addItem (6, "Rename...");
        if (r->player != 0) m.addItem (7, "Convert to MIDI Region");
        if (r->isAudio())
        {
            m.addSeparator();
            m.addItem (9, "Strip Silence...");
            m.addItem (10, "Reverse", true, r->reverse);
            if (r->isAudio()) { m.addItem (11, "Set Song Key from This Audio"); m.addItem (12, "Find Chords (Fill the Chord Track)"); m.addItem (13, "Convert Melody to MIDI (One Note at a Time)"); m.addItem (14, "Split into Sustained and Percussive Parts"); m.addItem (15, "Split into Centre and Side Parts"); m.addItem (16, "Separate Stems (AI: Drums, Bass, Vocals, Other)"); m.addItem (17, "Convert Audio to MIDI (AI, Chords and Several Notes)"); m.addItem (18, "Correct Pitch to the Nearest Semitone (Auto-Tune)"); m.addItem (19, "Correct Pitch to the Song Key (Auto-Tune)"); }
            m.addItem (11, "Normalize");
        }
        if (r->takeGroup != 0)
        {
            m.addSeparator();
            juce::PopupMenu takes;
            const int g = r->takeGroup;
            Track* owner = nullptr;
            app.song.region (id, &owner);
            if (owner != nullptr) for (auto& x : owner->regions) if (x.takeGroup == g && x.isTake) takes.addItem (300 + x.takeIndex, "Play " + x.name);
            if (r->isAudio()) takes.addItem (400, "Open the Comp Editor");
            takes.addItem (401, "Delete the Other Takes");
            m.addSubMenu ("Takes", takes);
        }
        m.addSeparator();
        {
            juce::PopupMenu more; const bool aud = r->isAudio();
            more.addItem (9990, r->locked ? "Unlock Region" : "Lock Region");
            juce::PopupMenu col; static const char* const cn[8] = { "Teal", "Violet", "Orange", "Pink", "Green", "Blue", "Lilac", "Yellow" };
            col.addItem (9980, "Same as the Track", true, r->colour < 0); for (int i = 0; i < 8; ++i) col.addItem (9981 + i, cn[i], true, r->colour == i);
            more.addSubMenu ("Colour", col);
            more.addItem (10105, "Move to the Playhead"); more.addItem (10151, "Add to Live Loops (Next Free Scene)");
            if (aud)
            {
                more.addSeparator();
                more.addItem (10150, "Bounce in Place (Bake Stretch, Pitch, Reverse and Gain)"); more.addItem (10152, "Edit Notes in Flex Pitch");
                more.addItem (9900, "Correct Pitch to the Nearest Semitone"); more.addItem (9901, "Correct Pitch to the Song Key");
                more.addItem (9890, "Separate Stems (Drums, Bass, Vocals, Other)"); more.addItem (9892, "Convert Audio to MIDI (Chords and Several Notes)");
                more.addItem (9930, "Drum Replacement"); more.addItem (9931, "Convert to a Sampler Track"); more.addItem (9897, "Smart Tempo: Set Song Tempo from This Audio");
                juce::PopupMenu suite; const auto names = Builtin::names(); for (int i = 0; i < names.size(); ++i) suite.addItem (11000 + i, names[i]); more.addSubMenu ("Process with Effect (Offline)", suite);
            }
            else if (r->player == 0)
            {
                more.addSeparator();
                juce::PopupMenu xf; static const char* const names[] = { "Transpose Up an Octave", "Transpose Down an Octave", "Louder (+10)", "Softer (-10)", "Notes Twice as Long", "Notes Half as Long", "Reverse", "Thin Out" };
                static const int ids[] = { 9950, 9951, 9954, 9955, 9959, 9960, 9963, 9965 };
                for (int i = 0; i < 8; ++i) xf.addItem (ids[i], names[i]);
                more.addSubMenu ("MIDI Transform", xf);
                more.addItem (9970, "Swing 8ths Light"); more.addItem (9971, "Swing 8ths Triplet Feel");
            }
            m.addSubMenu ("More", more);
        }
        m.addItem (8, "Delete");
        NativeMenu::show (m, juce::PopupMenu::Options().withMousePosition(), [this, id] (int res)
        {
            auto* rg = app.song.region (id);
            if (rg == nullptr || res <= 0) return;
            app.selRegion = id;
            if (res >= 9000) { if (app.onMenuCommand) app.onMenuCommand (res); return; }
            if (res == 1) { app.begin(); rg->mute = ! rg->mute; app.changed(); }
            else if (res == 2) { app.begin(); rg->loop = ! rg->loop; app.changed(); }
            else if (res == 3) app.splitRegion();
            else if (res == 4) app.repeatRegion();
            else if (res == 5) app.copyRegion();
            else if (res == 6) rename (id);
            else if (res == 7) app.convertPlayerRegion (id);
            else if (res == 9) stripSilenceDialog (id);
            else if (res == 10) app.reverseRegion (id);
            else if (res == 18 || res == 19) { if (app.onTunePitch) app.onTunePitch (id, res - 18); }
            else if (res == 17) { juce::String err; const int n = app.polyToMidi (id, err); if (n >= 0) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Audio to MIDI", juce::String (n) + " notes were written to a new instrument track. They are an estimate: check them against the audio."); else juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Could not convert", err); }
            else if (res == 16) { if (app.onSplitStems) app.onSplitStems (id); }
            else if (res == 14 || res == 15) { if (! app.separateRegion (id, res - 14)) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Could not split", "The audio could not be read or is too short."); }
            else if (res == 12) { if (app.detectChordsFromRegion (id) == 0) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "No chords found", "No clear chords were found (this works on sustained harmonic audio at least one bar long)."); }
            else if (res == 13) { if (app.audioToMidi (id) == 0) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "No melody found", "No single-voice melody was found (this works on one instrument or voice at a time)."); }
            else if (res == 11) { if (! app.setKeyFromRegion (id)) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Key not found", "This audio has no clear pitched content."); }
            else if (res == 11) { if (app.normalizeRegion (id) == 0.0) AppState::showError ("Could not normalize", "The loudness of this audio is not known yet (the waveform may still be loading) or it is silent."); }
            else if (res >= 300 && res < 400) { Track* ow = nullptr; app.song.region (id, &ow); if (ow != nullptr) app.activateTake (ow->id, rg->takeGroup, res - 300); }
            else if (res == 400) { app.bottom = BottomPane::editor; app.refresh(); }
            else if (res == 401) { Track* ow = nullptr; app.song.region (id, &ow); if (ow != nullptr) app.deleteTakes (ow->id, rg->takeGroup); }
            else if (res == 8) { app.selNote = 0; app.deleteSelection(); }
        });
    }

    void stripSilenceDialog (int id)
    {
        auto* w = new juce::AlertWindow ("Strip Silence", "Cut this region wherever it is quieter than the threshold.", juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("thr", "-45", "Threshold (dB):");
        w->addTextEditor ("gap", "200", "Silence must last at least (ms):");
        w->addTextEditor ("pad", "20", "Keep around each part (ms):");
        w->addButton ("Strip", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, id] (int res)
        {
            if (res != 1) return;
            const int n = app.stripSilence (id, w->getTextEditorContents ("thr").getDoubleValue(), w->getTextEditorContents ("gap").getDoubleValue(), w->getTextEditorContents ("pad").getDoubleValue());
            if (n == 0) AppState::showError ("Nothing to strip", "No silent stretch of that length was found, or this audio is stretched or reversed (render it first).");
        }), true);
    }

    void rename (int id)
    {
        auto* r = app.song.region (id);
        if (r == nullptr) return;
        auto* w = new juce::AlertWindow ("Rename Region", {}, juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", r->name);
        w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, id] (int res)
        {
            const auto name = w->getTextEditorContents ("name").trim();
            if (res == 1 && name.isNotEmpty())
                if (auto* rg = app.song.region (id)) { app.begin(); rg->name = name; app.changed(); }
        }), true);
    }

    void paintWave (juce::Graphics& g, const Region& r, juce::Rectangle<int> area, juce::Colour col)
    {
        auto data = app.engine.audioData (r.file);
        if (data == nullptr)
        {
            g.setColour (Theme::text); g.setFont (Theme::font (10.0f));
            g.drawText ("File not found", area.reduced (5, 0), juce::Justification::centredLeft, true);
            return;
        }
        const auto clip = g.getClipBounds();
        const int x0 = juce::jmax (area.getX(), clip.getX()), x1 = juce::jmin (area.getRight(), clip.getRight());
        const auto tm = app.song.map();
        const double startSec = tm.secondsAtBeat (r.start);
        const float mid = (float) area.getCentreY(), half = (float) area.getHeight() * 0.5f;
        const int count = data->peaksReady.load (std::memory_order_acquire) ? (int) data->peaks.size() : 0;
        if (count == 0)
        {
            g.setColour (Theme::dim); g.setFont (Theme::font (10.0f));
            g.drawText ("Reading waveform...", area.reduced (5, 0), juce::Justification::centredLeft, true);
            return;
        }
        g.setColour (col.brighter (0.35f));
        for (int x = x0; x < x1; ++x)
        {
            const double t0 = r.offset + tm.secondsAtBeat (r.start + (x - area.getX()) / ppb) - startSec;
            const double t1 = r.offset + tm.secondsAtBeat (r.start + (x + 1 - area.getX()) / ppb) - startSec;
            const int a = (int) (t0 * data->sr / AudioData::peakStep), b = juce::jmax (a + 1, (int) (t1 * data->sr / AudioData::peakStep));
            if (a >= count) break;
            float pk = 0;
            for (int i = juce::jmax (0, a); i < juce::jmin (count, b); ++i) pk = juce::jmax (pk, data->peaks[(size_t) i]);
            const float h = juce::jmax (0.5f, juce::jmin (1.0f, pk * r.gain) * half);
            g.fillRect ((float) x, mid - h, 1.0f, h * 2.0f);
        }
    }

    void paintNotes (juce::Graphics& g, const Region& r, juce::Rectangle<int> area, juce::Colour col)
    {
        if (r.notes.empty() || area.getHeight() < 4) return;
        int lo = 127, hi = 0;
        for (auto& n : r.notes) { lo = juce::jmin (lo, n.pitch); hi = juce::jmax (hi, n.pitch); }
        if (hi - lo < 12) { const int m = (hi + lo) / 2; lo = m - 6; hi = m + 6; }
        const float span = (float) (hi - lo + 1), h = (float) area.getHeight();
        const float nh = juce::jlimit (1.5f, 4.0f, h / span);
        for (auto& n : r.notes)
        {
            if (n.start >= r.length || n.start < 0) continue;
            const float x = (float) area.getX() + (float) (n.start * ppb);
            const float w = juce::jmax (1.5f, (float) (juce::jmin (n.length, r.length - n.start) * ppb) - 1.0f);
            const float y = (float) area.getY() + (float) (hi - n.pitch) / span * (h - nh);
            g.setColour (col.brighter (0.25f).withMultipliedAlpha (0.5f + 0.5f * (float) n.velocity / 127.0f));
            g.fillRect (x, y, w, nh);
        }
    }

    // ---------- fades ----------
    // ---------- clip gain envelope: a line over the region that raises and lowers its level; the range is -24 dB to +12 dB ----------
    static float gainToY (float gain, juce::Rectangle<float> body) { const float db = juce::jlimit (-24.0f, 12.0f, juce::Decibels::gainToDecibels (gain, -60.0f)); return body.getBottom() - (db + 24.0f) / 36.0f * body.getHeight(); }
    static float yToGain (float y, juce::Rectangle<float> body) { const float db = -24.0f + (body.getBottom() - y) / juce::jmax (1.0f, body.getHeight()) * 36.0f; return db <= -23.5f ? 0.0f : juce::Decibels::decibelsToGain (juce::jlimit (-24.0f, 12.0f, db)); }
    juce::Rectangle<float> gainBody (juce::Rectangle<int> rr) const { return rr.withTrimmedTop (16).reduced (0, 3).toFloat(); }
    void paintGainEnv (juce::Graphics& g, const Region& r, juce::Rectangle<int> rr)
    {
        auto body = gainBody (rr);
        g.setColour (juce::Colours::white.withAlpha (0.28f)); const float y0 = gainToY (1.0f, body); g.drawHorizontalLine ((int) y0, body.getX(), body.getRight());      // 0 dB
        std::vector<GainPt> pts = r.gainEnv; std::sort (pts.begin(), pts.end(), [] (auto& a, auto& b) { return a.beat < b.beat; });
        juce::Path p; bool first = true;
        auto add = [&] (float x, float y) { if (first) { p.startNewSubPath (x, y); first = false; } else p.lineTo (x, y); };
        if (pts.empty()) { add (body.getX(), y0); add (body.getRight(), y0); }
        else { add (body.getX(), gainToY (pts.front().gain, body)); for (auto& q : pts) add (body.getX() + (float) (q.beat * ppb), gainToY (q.gain, body)); add (body.getRight(), gainToY (pts.back().gain, body)); }
        g.setColour (juce::Colour (0xffffd24a)); g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        for (auto& q : pts) { const float x = body.getX() + (float) (q.beat * ppb), y = gainToY (q.gain, body); g.setColour (juce::Colour (0xff1a1500)); g.fillEllipse (x - 4.5f, y - 4.5f, 9.0f, 9.0f); g.setColour (juce::Colour (0xffffd24a)); g.fillEllipse (x - 3.0f, y - 3.0f, 6.0f, 6.0f); }
    }
    /** A click on the selected region while the envelope is shown: grab a point, or make one; returns true if it was used. */
    bool gainDown (const juce::MouseEvent& e, Region& r, juce::Rectangle<int> rr)
    {
        auto body = gainBody (rr);
        if (! body.expanded (0.0f, 4.0f).contains (e.position)) return false;
        for (size_t i = 0; i < r.gainEnv.size(); ++i)
        {
            const float x = body.getX() + (float) (r.gainEnv[i].beat * ppb), y = gainToY (r.gainEnv[i].gain, body);
            if (std::hypot (e.position.x - x, e.position.y - y) < 8.0f)
            {
                app.begin();
                if (e.getNumberOfClicks() > 1) { r.gainEnv.erase (r.gainEnv.begin() + (long) i); app.changed(); mode = None; return true; }
                mode = GainDrag; gainPoint = (int) i; dragId = r.id; return true;
            }
        }
        app.begin();
        if (r.gainEnv.empty()) { r.gainEnv.push_back ({ 0.0, 1.0f }); r.gainEnv.push_back ({ r.length, 1.0f }); }       // a flat line to start from
        GainPt np { juce::jlimit (0.0, r.length, (double) (e.position.x - body.getX()) / ppb), yToGain (e.position.y, body) };
        r.gainEnv.push_back (np); std::sort (r.gainEnv.begin(), r.gainEnv.end(), [] (auto& a, auto& b) { return a.beat < b.beat; });
        for (size_t i = 0; i < r.gainEnv.size(); ++i) if (r.gainEnv[i].beat == np.beat && r.gainEnv[i].gain == np.gain) gainPoint = (int) i;
        mode = GainDrag; dragId = r.id; app.changed(); return true;
    }
    void gainDrag (const juce::MouseEvent& e)
    {
        Track* owner = nullptr; auto* r = app.song.region (dragId, &owner); if (r == nullptr || gainPoint < 0 || gainPoint >= (int) r->gainEnv.size()) return;
        const int ti = app.indexOfTrack (owner->id); auto body = gainBody (regionRect (ti, *r));
        auto& pt = r->gainEnv[(size_t) gainPoint];
        const double lo = gainPoint > 0 ? r->gainEnv[(size_t) gainPoint - 1].beat + 0.01 : 0.0, hi = gainPoint + 1 < (int) r->gainEnv.size() ? r->gainEnv[(size_t) gainPoint + 1].beat - 0.01 : r->length;
        pt.beat = juce::jlimit (lo, hi, (double) (e.position.x - body.getX()) / ppb); pt.gain = yToGain (e.position.y, body);
        app.changed();
    }
    // ---------- Flex Time markers: a marker pins a moment of the recording to a place in the song; dragging it stretches the audio on either side ----------
    void paintWarps (juce::Graphics& g, const Region& r, juce::Rectangle<int> rr)
    {
        if (! (r.flex && r.srcBpm > 0)) { g.setColour (juce::Colours::white.withAlpha (0.8f)); g.setFont (Theme::font (10.5f, true)); g.drawText ("Click to add a marker (the region will follow the song tempo)", rr.reduced (8, 0).withTrimmedTop (16), juce::Justification::centredLeft); return; }
        const float top = (float) rr.getY() + 14.0f, bottom = (float) rr.getBottom() - 2.0f;
        for (size_t i = 0; i < r.warps.size(); ++i)
        {
            const float x = (float) rr.getX() + (float) (r.warps[i].beat * ppb);
            g.setColour (juce::Colour (0xff6cc7ff)); g.fillRect (x - 0.75f, top, 1.5f, bottom - top);
            juce::Path tri; tri.addTriangle (x - 5.0f, top, x + 5.0f, top, x, top + 8.0f); g.fillPath (tri);
        }
    }
    bool flexDown (const juce::MouseEvent& e, Region& r, juce::Rectangle<int> rr)
    {
        if (e.y < rr.getY() + 14) return false;
        if (! (r.flex && r.srcBpm > 0)) { const double b = app.detectRegionTempo (r.id); app.setRegionFlex (r.id, true, b >= 60 && b <= 200 ? b : app.song.tempo); }
        auto* rg = app.song.region (r.id); if (rg == nullptr) return true;
        for (size_t i = 0; i < rg->warps.size(); ++i)
        {
            const float x = (float) rr.getX() + (float) (rg->warps[i].beat * ppb);
            if (std::abs (e.position.x - x) < 7.0f)
            {
                app.begin();
                if (e.getNumberOfClicks() > 1) { rg->warps.erase (rg->warps.begin() + (long) i); app.changed(); mode = None; return true; }
                mode = FlexDrag; warpPoint = (int) i; dragId = rg->id; return true;
            }
        }
        app.begin();
        const double beat = juce::jlimit (0.0, rg->length, (double) (e.position.x - (float) rr.getX()) / ppb);
        rg->warps.push_back ({ warpSrcAt (rg->warps, beat, rg->srcBpm), beat });                    // the marker pins what is playing here: nothing moves until it is dragged
        std::sort (rg->warps.begin(), rg->warps.end(), [] (const WarpPt& a, const WarpPt& b) { return a.beat < b.beat; });
        for (size_t i = 0; i < rg->warps.size(); ++i) if (rg->warps[i].beat == beat) warpPoint = (int) i;
        mode = FlexDrag; dragId = rg->id; app.changed(); return true;
    }
    void flexDrag (const juce::MouseEvent& e)
    {
        Track* owner = nullptr; auto* r = app.song.region (dragId, &owner); if (r == nullptr || warpPoint < 0 || warpPoint >= (int) r->warps.size()) return;
        const int ti = app.indexOfTrack (owner->id); const auto rr = regionRect (ti, *r);
        const double lo = warpPoint > 0 ? r->warps[(size_t) warpPoint - 1].beat + 0.02 : 0.0, hi = warpPoint + 1 < (int) r->warps.size() ? r->warps[(size_t) warpPoint + 1].beat - 0.02 : r->length;
        r->warps[(size_t) warpPoint].beat = juce::jlimit (lo, hi, (double) (e.position.x - (float) rr.getX()) / ppb);
        app.changed();
    }
    void paintFades (juce::Graphics& g, const Region& r, juce::Rectangle<int> rr, bool sel)
    {
        auto body = rr.withTrimmedTop (16).toFloat();
        const float fi = (float) (r.fadeIn * ppb), fo = (float) (r.fadeOut * ppb);
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        if (fi > 1.0f) { juce::Path p; p.addTriangle (body.getX(), body.getY(), body.getX() + fi, body.getY(), body.getX(), body.getBottom()); g.fillPath (p); }
        if (fo > 1.0f) { juce::Path p; p.addTriangle (body.getRight(), body.getY(), body.getRight() - fo, body.getY(), body.getRight(), body.getBottom()); g.fillPath (p); }
        if (sel && rr.getWidth() > 30)
        {
            g.setColour (juce::Colours::white);
            g.fillRect (body.getX() + fi - 3.0f, body.getY() + 2.0f, 6.0f, 6.0f);
            g.fillRect (body.getRight() - fo - 3.0f, body.getY() + 2.0f, 6.0f, 6.0f);
        }
    }

    // ---------- automation ----------
    juce::Rectangle<int> laneRect (int trackIndex) const { return { 0, rowYOf (app, trackIndex) + 7, getWidth(), Layout::trackH - 15 }; }
    float toNorm (const Track& t, float v) const { return juce::jlimit (0.0f, 1.0f, app.autoKind (t) == 1 ? (v + 1.0f) * 0.5f : v); }
    float fromNorm (const Track& t, float n) const { return app.autoKind (t) == 1 ? n * 2.0f - 1.0f : n; }
    float valueY (const Track& t, int trackIndex, float v) const { auto l = laneRect (trackIndex); return (float) l.getY() + (1.0f - toNorm (t, v)) * (float) l.getHeight(); }
    float staticValue (const Track& t) const
    {
        const int kind = app.autoKind (t);
        if (kind == 0) return Theme::gainToPos (t.volume);
        if (kind == 1) return t.pan;
        return app.paramValue (t, t.paramAuto[(size_t) t.autoView - 2]);
    }

    juce::String valueText (const Track& t, float v) const
    {
        const int kind = app.autoKind (t);
        if (kind == 0) return Theme::dbText (Theme::posToGain (v)) + " dB";
        if (kind == 2)
        {
            auto& pa = t.paramAuto[(size_t) t.autoView - 2];
            if (auto* proc = app.engine.slotProcessor (t.id, pa.slot))
                if (pa.index < proc->getParameters().size()) return proc->getParameters()[pa.index]->getText (v, 24);
            return juce::String ((int) std::round (v * 100.0f)) + "%";
        }
        const int pc = (int) std::round (std::abs (v) * 100.0f);
        return pc == 0 ? juce::String ("Centre") : (v < 0 ? "L" : "R") + juce::String (pc);
    }

    int pointAt (Track& t, int trackIndex, juce::Point<int> pos)
    {
        auto& pts = app.autoPoints (t);
        for (int k = 0; k < (int) pts.size(); ++k)
            if (std::abs ((float) (pts[(size_t) k].beat * ppb) - (float) pos.x) < 7.0f && std::abs (valueY (t, trackIndex, pts[(size_t) k].value) - (float) pos.y) < 7.0f) return k;
        return -1;
    }

    void paintAutomation (juce::Graphics& g, Track& t, int trackIndex, juce::Rectangle<int> clip)
    {
        if (app.trackHidden (t)) return;
        const int y = rowYOf (app, trackIndex);
        g.setColour (Theme::bg.withAlpha (0.55f));
        g.fillRect (clip.getX(), y, clip.getWidth(), Layout::trackH - 1);
        auto& pts = app.autoPoints (t);
        const int kind = app.autoKind (t);
        auto col = kind == 0 ? juce::Colour (0xffffd24a) : (kind == 1 ? juce::Colour (0xff62d6a2) : juce::Colour (0xff6fb4ff));
        if (! t.autoRead) col = col.withSaturation (0.1f).withAlpha (0.6f);
        if (pts.empty())
        {
            const float ly = valueY (t, trackIndex, staticValue (t));
            g.setColour (col.withAlpha (0.45f));
            g.fillRect ((float) clip.getX(), ly - 0.5f, (float) clip.getWidth(), 1.0f);
            return;
        }
        juce::Path path;
        path.startNewSubPath (0.0f, valueY (t, trackIndex, pts.front().value));
        for (auto& pt : pts) path.lineTo ((float) (pt.beat * ppb), valueY (t, trackIndex, pt.value));
        path.lineTo ((float) getWidth(), valueY (t, trackIndex, pts.back().value));
        g.setColour (col);
        g.strokePath (path, juce::PathStrokeType (1.6f));
        for (int k = 0; k < (int) pts.size(); ++k)
        {
            const float px = (float) (pts[(size_t) k].beat * ppb), py = valueY (t, trackIndex, pts[(size_t) k].value);
            if (px < clip.getX() - 80 || px > clip.getRight() + 80) continue;
            const bool active = mode == AutoDrag && autoTrack == t.id && autoIndex == k;
            g.setColour (Theme::bg); g.fillEllipse (px - 4.5f, py - 4.5f, 9.0f, 9.0f);
            g.setColour (active ? juce::Colours::white : col); g.fillEllipse (px - 3.5f, py - 3.5f, 7.0f, 7.0f);
            if (active)
            {
                g.setFont (Theme::font (10.5f, true));
                g.drawText (valueText (t, pts[(size_t) k].value), (int) px + 8, juce::jlimit (y + 2, y + Layout::trackH - 16, (int) py - 7), 120, 14, juce::Justification::centredLeft);
            }
        }
    }

    void automationDown (const juce::MouseEvent& e, Track& t, int trackIndex)
    {
        if (app.selTrack != t.id) { app.selTrack = t.id; app.selRegion = 0; }
        auto& pts = app.autoPoints (t);
        int k = pointAt (t, trackIndex, e.getPosition());
        if (e.mods.isPopupMenu())
        {
            if (k >= 0) { app.begin(); pts.erase (pts.begin() + k); app.changed(); }
            return;
        }
        app.begin();
        if (k < 0)
        {
            auto l = laneRect (trackIndex);
            AutoPoint np;
            np.beat = juce::jmax (0.0, std::round (e.x / ppb * 4.0) / 4.0);
            np.value = fromNorm (t, juce::jlimit (0.0f, 1.0f, 1.0f - (float) (e.y - l.getY()) / (float) l.getHeight()));
            if (pts.empty() && np.beat > 0)       // first point: keep the level the track had before it
                pts.push_back ({ 0.0, staticValue (t) });
            auto it = std::upper_bound (pts.begin(), pts.end(), np.beat, [] (double b, const AutoPoint& x) { return b < x.beat; });
            k = (int) (it - pts.begin());
            pts.insert (it, np);
        }
        mode = AutoDrag; autoTrack = t.id; autoIndex = k; autoTrackIndex = trackIndex;
        app.changed();
    }

    void automationDrag (const juce::MouseEvent& e)
    {
        auto* t = app.song.track (autoTrack);
        if (t == nullptr) return;
        auto& pts = app.autoPoints (*t);
        if (autoIndex < 0 || autoIndex >= (int) pts.size()) return;
        auto l = laneRect (autoTrackIndex);
        const double lo = autoIndex > 0 ? pts[(size_t) autoIndex - 1].beat : 0.0;
        const double hi = autoIndex + 1 < (int) pts.size() ? pts[(size_t) autoIndex + 1].beat : app.song.lengthBeats();
        auto& pt = pts[(size_t) autoIndex];
        pt.beat = juce::jlimit (lo, juce::jmax (lo, hi), std::round (e.x / ppb * 4.0) / 4.0);
        float v = fromNorm (*t, juce::jlimit (0.0f, 1.0f, 1.0f - (float) (e.y - l.getY()) / (float) l.getHeight()));
        if (app.autoKind (*t) == 1 && std::abs (v) < 0.04f) v = 0;
        pt.value = v;
        app.changed();
    }
};

/** Logic Pro 13's Snap power button: a small rounded square that is blue while snapping is on. */
class SnapPower : public juce::Button
{
public:
    SnapPower() : juce::Button ("Snap on or off") { setClickingTogglesState (false); Theme::noFocus (*this); setTooltip ("Snap on or off"); }
    bool on = true;
    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (on ? juce::Colour (0xff0665af) : juce::Colour (0xff373737).brighter (over ? 0.08f : 0.0f)); g.fillRoundedRectangle (r, 5.0f);
        const auto c = r.getCentre(); const float rad = 6.0f;
        juce::Path p; p.addCentredArc (c.x, c.y + 0.5f, rad, rad, 0.0f, 0.55f, juce::MathConstants<float>::twoPi - 0.55f, true);
        p.startNewSubPath (c.x, c.y - rad - 0.5f); p.lineTo (c.x, c.y - 1.0f);
        g.setColour (juce::Colours::white); g.strokePath (p, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
};

class TracksView : public juce::Component, private juce::Timer
{
public:
    std::function<void()> onNewTrack;
    std::function<void (int, juce::Rectangle<int>)> onMenu;        // 1 = Edit, 3 = Region (Functions), 6 = View of the main menu

    void syncAccessibility() { headers.syncAccessibility(); timeline.syncAccessibility(); }
    void syncTools() { tools.setTool (app.arrTool); tools.setRipple (app.rippleMode); }

    explicit TracksView (AppState& a) : app (a), headers (a), ruler (a, ppb), timeline (a, ppb)
    {
        addAndMakeVisible (headers); addAndMakeVisible (ruler); addAndMakeVisible (viewport);
        viewport.setViewedComponent (&timeline, false);
        viewport.setScrollBarsShown (true, true);
        viewport.onScroll = [this] { headers.scrollY = viewport.getViewPositionY(); ruler.scrollX = viewport.getViewPositionX(); headers.repaint(); ruler.repaint(); };

        for (auto* c : std::initializer_list<juce::Component*> { &addBtn, &autoBtn, &flexBtn, &chordBtn, &snapBox, &dragBox, &zoom, &heightSlider, &menus }) { addAndMakeVisible (c); Theme::noFocus (*c); }
        addBtn.glassBackground = true; autoBtn.glassBackground = true; flexBtn.glassBackground = true; flexBtn.setTooltip ("Show Flex Time markers on the selected audio region");
        flexBtn.onClick = [this] { app.showFlexTime = ! app.showFlexTime; if (app.showFlexTime) app.showClipGain = false; app.refresh(); };
        menus.labels = { "Edit", "Functions", "View" };
        menus.onPick = [this] (int i, juce::Rectangle<int> area) { if (onMenu) onMenu (i == 0 ? 1 : i == 1 ? 3 : 6, area); };
        addAndMakeVisible (tools);
        tools.onTool = [this] (int i) { app.arrTool = i; app.refresh(); };
        tools.onRipple = [this] (bool r) { app.rippleMode = r; };
        heightSlider.setSliderStyle (juce::Slider::LinearHorizontal); heightSlider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        heightSlider.setRange (36.0, 150.0, 1.0); heightSlider.setValue (Layout::trackH, juce::dontSendNotification); heightSlider.setTooltip ("Track height");
        heightSlider.onValueChange = [this] { Layout::trackH = (int) heightSlider.getValue(); app.uiTrackH = Layout::trackH; resized(); headers.repaint(); timeline.repaint(); };
        heightSlider.onDragEnd = [this] { app.saveLayout(); };
        addAndMakeVisible (headerDiv);
        headerDiv.onDrag = [this] (int d) { Layout::headerW = juce::jlimit (190, 460, Layout::headerW + d); app.uiHeaderW = Layout::headerW; resized(); };
        headerDiv.onDone = [this] { app.saveLayout(); };
        snapBox.setTooltip ("Grid for moving and resizing regions"); zoom.setTooltip ("Zoom the timeline"); addBtn.setTooltip ("Add a track"); autoBtn.setTooltip ("Show automation lanes"); chordBtn.setTooltip ("Edit the chord track");
        addAndMakeVisible (status);
        addBtn.onClick = [this] { if (onNewTrack) onNewTrack(); };
        autoBtn.onClick = [this] { app.showAutomation = ! app.showAutomation; app.refresh(); };
        chordBtn.onClick = [this] { chordsMenu(); };
        snapBox.addItem ("Bar", 1); snapBox.addItem ("Beat", 2); snapBox.addItem ("1/16", 3); snapBox.addItem ("Off", 4);
        dragBox.addItem ("X-Fade", 1); dragBox.addItem ("Overlap", 2); dragBox.setSelectedId (app.song.autoCrossfade ? 1 : 2, juce::dontSendNotification);
        dragBox.setTooltip ("What happens where regions overlap: X-Fade blends them, Overlap leaves the one on top playing");
        dragBox.onChange = [this] { app.begin(); app.song.autoCrossfade = dragBox.getSelectedId() == 1; app.changed(); };
        snapBox.setSelectedId (1, juce::dontSendNotification);
        snapBox.onChange = [this] { app.snapMode = snapBox.getSelectedId() - 1; };
        addAndMakeVisible (snapPower); snapPower.on = app.snapMode != 3;
        snapPower.onClick = [this] { if (app.snapMode == 3) app.snapMode = lastSnap; else { lastSnap = app.snapMode; app.snapMode = 3; } snapBox.setSelectedId (app.snapMode + 1, juce::dontSendNotification); snapPower.on = app.snapMode != 3; snapPower.repaint(); };
        zoom.setSliderStyle (juce::Slider::LinearHorizontal); zoom.getProperties().set ("zoomSlider", true); heightSlider.getProperties().set ("zoomSlider", true);
        zoom.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        zoom.setRange (4.0, 120.0); zoom.setSkewFactorFromMidPoint (30.0); zoom.setValue (ppb, juce::dontSendNotification);
        zoom.onValueChange = [this]
        {
            const double centre = (viewport.getViewPositionX() + viewport.getViewWidth() / 2.0) / ppb;
            ppb = zoom.getValue(); sync();
            viewport.setViewPosition ((int) (centre * ppb - viewport.getViewWidth() / 2.0), viewport.getViewPositionY());
        };
        status.setFont (Theme::font (11.0f)); status.setColour (juce::Label::textColourId, Theme::dim);
        startTimerHz (30);
        startSwiftToolbar();
    }

    void sync()
    {
        if (ruler.wantedHeight() != ruler.getHeight()) { resized(); return; }
        const int w = (int) (app.song.lengthBeats() * ppb) + 200;
        const int h = juce::jmax (app.visibleRowCount() * Layout::trackH + 80, viewport.getHeight() - viewport.getScrollBarThickness());
        timeline.setSize (w, h);
        autoBtn.setOn (app.showAutomation); flexBtn.setOn (app.showFlexTime);
        snapBox.setSelectedId (app.snapMode + 1, juce::dontSendNotification); snapPower.on = app.snapMode != 3; snapPower.repaint();
        dragBox.setSelectedId (app.song.autoCrossfade ? 1 : 2, juce::dontSendNotification);
        headers.repaint(); ruler.repaint(); timeline.repaint(); repaint();
    }

    void clickHeaderForTest (juce::Point<int> p) { headers.simulateClick (p); }
    void clickRulerForTest (juce::Point<int> p) { ruler.simulateClick (p); }
    void clickTimelineForTest (juce::Point<int> p) { timeline.simulateClick (p); }
    void dragTimelineForTest (juce::Point<int> a, juce::Point<int> b) { timeline.simulateDrag (a, b); }
    double pixelsPerBeatForTest() const { return ppb; }
    void scrollToStartForTest() { viewport.setViewPosition (0, 0); }
    void zoomBy (double factor) { zoom.setValue (juce::jlimit (4.0, 120.0, ppb * factor)); }
    /** Fits everything that has been recorded or drawn into the width of the view. */
    void zoomToFit()
    {
        double end = app.song.barBeats() * 4;
        for (auto& t : app.song.tracks) for (auto& r : t.regions) end = juce::jmax (end, r.start + r.length);
        zoom.setValue (juce::jlimit (4.0, 120.0, (viewport.getViewWidth() - 40) / end));
        viewport.setViewPosition (0, viewport.getViewPositionY());
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto bar = r.removeFromTop (40);
        const int by = 8, bh = 24;
        menus.setBounds (9, by, menus.widthFor(), bh);
        int x = 9 + menus.getWidth() + 12;
        autoBtn.setBounds (x, by, 35, bh); x += 41; flexBtn.setBounds (x, by, 35, bh); x += 47;
        bar = bar.withTrimmedLeft (x).withTrimmedRight (9);
        zoom.setBounds (bar.removeFromRight (96).withY (by).withHeight (bh)); bar.removeFromRight (10);
        heightSlider.setBounds (bar.removeFromRight (72).withY (by).withHeight (bh)); bar.removeFromRight (14);
        dragBox.setBounds (bar.removeFromRight (109).withY (by).withHeight (bh)); dragLabel = bar.removeFromRight (40).withY (by).withHeight (bh); bar.removeFromRight (6);
        snapBox.setBounds (bar.removeFromRight (134).withY (by).withHeight (bh)); bar.removeFromRight (4); snapPower.setBounds (bar.removeFromRight (31).withY (by).withHeight (bh)); bar.removeFromRight (4); snapLabel = bar.removeFromRight (40).withY (by).withHeight (bh); bar.removeFromRight (10);
        tools.setBounds (bar.removeFromRight (ToolStrip::widthFor()).withY (by - 2).withHeight (bh + 4)); bar.removeFromRight (10);
        tools.setVisible (app.showToolbar); dragBox.setVisible (app.showToolbar && (bool) app.song.pget ("tbSnap", true)); snapBox.setVisible (app.showToolbar && (bool) app.song.pget ("tbSnap", true)); snapPower.setVisible (snapBox.isVisible()); flexBtn.setVisible (app.showToolbar && (bool) app.song.pget ("tbFlex", true));
        status.setBounds (bar);
       #if JUCE_MAC
        if (swiftTb != nullptr) { swiftTbView.setBounds (0, 0, getWidth(), 40); swiftTbView.setVisible (app.showToolbar); hideLegacyToolbar(); }
       #endif
        auto top = r.removeFromTop (ruler.wantedHeight());
        corner = top.removeFromLeft (Layout::headerW);
        ruler.setBounds (top);
        addBtn.setBounds (corner.getX() + 9, corner.getY() + 3, 35, 24);
        chordBtn.setBounds (corner.getX() + 52, corner.getY() + 3, 74, 24);
        headers.setBounds (r.removeFromLeft (Layout::headerW));
        viewport.setBounds (r);
        headerDiv.setBounds (Layout::headerW - 3, ruler.getY(), 6, getHeight() - ruler.getY());
        headerDiv.toFront (false);
        const int w = (int) (app.song.lengthBeats() * ppb) + 200;
        const int h = juce::jmax (app.visibleRowCount() * Layout::trackH + 80, viewport.getHeight() - viewport.getScrollBarThickness());
        timeline.setSize (w, h);
        headers.repaint(); ruler.repaint(); timeline.repaint();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::panel2.darker (0.1f));
        if (app.showToolbar && (bool) app.song.pget ("tbSnap", true)) { g.setColour (Theme::dim); g.setFont (Theme::font (13.5f)); g.drawText ("Snap:", snapLabel, juce::Justification::centredRight); g.drawText ("Drag:", dragLabel, juce::Justification::centredRight); }
        g.setColour (Theme::line);
        g.fillRect (0, 36, getWidth(), 1);
        g.fillRect (corner.getRight() - 1, corner.getY(), 1, corner.getHeight());
        g.fillRect (corner.getX(), corner.getBottom() - 1, corner.getWidth(), 1);
        g.setColour (Theme::dim); g.setFont (Theme::font (11.0f));
        g.setFont (Theme::font (11.5f));
        g.setColour (Theme::dim);
        int ly = corner.getY() + Layout::rulerH;
        if (app.showGlobal)
        {
            const char* const names[3] = { "Marker", "Tempo", "Signature" };
            auto lane = [this] (const char* k, int hh) { return (bool) app.song.pget (k, true) ? hh : 0; };
            const int hs[3] = { lane ("glMarkers", Layout::markerH), lane ("glTempo", Layout::tempoH), lane ("glSig", Layout::sigH) };
            for (int i = 0; i < 3; ++i) { if (hs[i] > 0) g.drawText (names[i], corner.getX() + 10, ly, corner.getWidth() - 20, hs[i], juce::Justification::centredLeft); ly += hs[i]; }
        }
        if (! app.song.chords.empty() && (bool) app.song.pget ("glChord", true)) g.drawText ("Chord", corner.getX() + 10, ly, corner.getWidth() - 20, Layout::chordH, juce::Justification::centredLeft);
    }

private:
    AppState& app;
    double ppb = 26;
    TrackHeaders headers; Ruler ruler; Timeline timeline; SyncViewport viewport;
    IconButton addBtn { IconButton::Plus }, autoBtn { IconButton::Automation }, flexBtn { IconButton::Flex };
    juce::TextButton chordBtn { "Chords" };
    MenuCapsule menus;
    ToolStrip tools;
    juce::Slider heightSlider;
    Divider headerDiv { true };
    juce::Rectangle<int> snapLabel, dragLabel; SnapPower snapPower; int lastSnap = 0;

   #if JUCE_MAC
    // ---- the SwiftUI toolbar (src/swiftui/ToolbarView.swift), used by the real app ----
    void* swiftTb = nullptr; juce::NSViewComponent swiftTbView; juce::String lastTbState;
    static void tbTrampoline (void* ctx, int id, double v)
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<TracksView> ((TracksView*) ctx), id, v] { if (safe != nullptr) safe->tbAction (id, v); });
    }
    void startSwiftToolbar()
    {
        if (! ControlBar::useSwiftUI()) return;
        swiftTb = overdubToolbarCreate (&TracksView::tbTrampoline, this);
        swiftTbView.setView (overdubToolbarView (swiftTb));
        addAndMakeVisible (swiftTbView);
        hideLegacyToolbar();
    }
    void hideLegacyToolbar() { for (auto* c : std::initializer_list<juce::Component*> { &autoBtn, &flexBtn, &tools, &snapPower, &snapBox, &dragBox, &zoom, &heightSlider, &menus }) c->setVisible (false); }
    void tbAction (int id, double v)
    {
        if (id >= 100 && id <= 102)
        {
            static const int xs[3] = { 52, 110, 204 }, ws[3] = { 57, 93, 63 };
            if (onMenu) onMenu (id == 100 ? 1 : id == 101 ? 3 : 6, localAreaToGlobal (juce::Rectangle<int> (xs[id - 100], 8, ws[id - 100], 24)));
        }
        else if (id == 110) { if (autoBtn.onClick) autoBtn.onClick(); }
        else if (id == 111) { if (flexBtn.onClick) flexBtn.onClick(); }
        else if (id >= 120 && id <= 126) { tools.setTool (id - 120); if (tools.onTool) tools.onTool (id - 120); }
        else if (id >= 140 && id <= 146) tools.altTool = id - 140;
        else if (id == 150) { app.rippleMode = ! app.rippleMode; tools.setRipple (app.rippleMode); }
        else if (id == 160) { if (snapPower.onClick) snapPower.onClick(); }
        else if (id >= 161 && id <= 164) { app.snapMode = id - 161; snapBox.setSelectedId (app.snapMode + 1, juce::dontSendNotification); snapPower.on = app.snapMode != 3; }
        else if (id == 170 || id == 171) { app.begin(); app.song.autoCrossfade = id == 170; app.changed(); dragBox.setSelectedId (app.song.autoCrossfade ? 1 : 2, juce::dontSendNotification); }
        else if (id == 180) zoom.setValue (zoom.proportionOfLengthToValue (v));
        else if (id == 181) heightSlider.setValue (heightSlider.proportionOfLengthToValue (v));
    }
    void pushSwiftToolbar()
    {
        if (swiftTb == nullptr) return;
        auto* o = new juce::DynamicObject(); juce::var v (o);
        o->setProperty ("tool", app.arrTool); o->setProperty ("alt", tools.altTool); o->setProperty ("ripple", app.rippleMode);
        o->setProperty ("snap", app.snapMode); o->setProperty ("snapOn", app.snapMode != 3); o->setProperty ("drag", app.song.autoCrossfade ? 0 : 1);
        o->setProperty ("zoom", zoom.valueToProportionOfLength (zoom.getValue())); o->setProperty ("height", heightSlider.valueToProportionOfLength (heightSlider.getValue()));
        o->setProperty ("auto", app.showAutomation); o->setProperty ("flex", app.showFlexTime);
        const auto json = juce::JSON::toString (v, true);
        if (json == lastTbState) return;
        lastTbState = json; overdubToolbarSet (swiftTb, json.toRawUTF8());
    }
  public:
    ~TracksView() override { swiftTbView.setView (nullptr); if (swiftTb != nullptr) overdubToolbarDestroy (swiftTb); }
  private:
   #else
    void startSwiftToolbar() {}
    void pushSwiftToolbar() {}
    void hideLegacyToolbar() {}
   #endif
    OverdubCombo snapBox, dragBox; juce::Slider zoom; juce::Label status;
    juce::Rectangle<int> corner;
    int lastX = -1;
    bool sevenths = false;

    void chordsMenu()
    {
        juce::PopupMenu m;
        m.addSectionHeader ("Fill the chord track in " + Chords::keyName (app.song.key, app.song.minor));
        for (int k = 0; k < Chords::numProgressions; ++k) m.addItem (100 + k, Chords::progressions[k].name);
        m.addSeparator();
        m.addItem (1, "Use Seventh Chords", true, sevenths);
        m.addItem (2, "Add Chord at Playhead...");
        m.addItem (3, "Clear Chord Track", ! app.song.chords.empty());
        NativeMenu::show (m, juce::PopupMenu::Options().withTargetComponent (chordBtn), [this] (int r)
        {
            if (r >= 100) app.applyProgression (r - 100, sevenths);
            else if (r == 1) sevenths = ! sevenths;
            else if (r == 2)
            {
                const double half = app.song.barBeats() / 2.0;
                const auto c = Chords::at (app.song, app.position());
                app.setChord (std::floor (juce::jmax (0.0, app.position()) / half + 1.0e-9) * half, c.root, c.quality);
            }
            else if (r == 3) { app.begin(); app.song.chords.clear(); app.changed(); }
        });
    }

    void timerCallback() override
    {
        headers.repaintMeters();
        pushSwiftToolbar();
        const int x = (int) (app.position() * ppb);
        if (x != lastX)
        {
            timeline.repaint (lastX - 2, 0, 5, timeline.getHeight());
            timeline.repaint (x - 2, 0, 5, timeline.getHeight());
            ruler.repaint();
            lastX = x;
            if (app.recording) timeline.repaint();
            if (app.isPlaying())
            {
                const int vx = viewport.getViewPositionX(), vw = viewport.getViewWidth();
                if (x >= 0 && (x < vx || x > vx + vw - 40)) viewport.setViewPosition (juce::jmax (0, x - 40), viewport.getViewPositionY());
            }
        }
        const auto st = app.engine.scanStatus();
        if (st != status.getText()) status.setText (st, juce::dontSendNotification);
    }
};
