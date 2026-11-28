#pragma once
#include "MixerUI.h"
#include "MacLook.h"
#include "SwiftDialog.h"

// Panels shown over the main window: the project chooser and the new-track dialog.

/** Dims the window behind a centred panel. Clicking outside the panel does nothing, so work is not lost by accident. */
class Overlay : public juce::Component
{
public:
    Overlay (std::unique_ptr<juce::Component> c, int w, int h) : content (std::move (c)), panelW (w), panelH (h)
    {
        addAndMakeVisible (*content);
        setWantsKeyboardFocus (true);
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black.withAlpha (0.30f));
        for (int i = 4; i >= 1; --i) { g.setColour (juce::Colours::black.withAlpha (0.07f)); g.fillRoundedRectangle (content->getBounds().toFloat().expanded ((float) i * 2.0f).translated (0.0f, (float) i), 14.0f); }
    }
    void resized() override
    {
        content->setBounds (getLocalBounds().withSizeKeepingCentre (juce::jmin (panelW, getWidth() - 20), juce::jmin (panelH, getHeight() - 20)));
    }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::escapeKey && onEscape) { onEscape(); return true; }
        if (k == juce::KeyPress::returnKey && onReturn) { onReturn(); return true; }
        return true;      // keys do not reach the project underneath
    }
    std::function<void()> onEscape, onReturn;
    std::unique_ptr<juce::Component> content;

private:
    int panelW, panelH;
};

// ============================================================================
class ProjectChooser : public juce::Component
{
public:
    std::function<void (NewProjectOptions)> onChoose;
    std::function<void (juce::File)> onOpenFile;
    std::function<void()> onBrowse, onCancel;

    explicit ProjectChooser (AppState& a) : app (a)
    {
        setLookAndFeel (&mac);
        for (auto* c : std::initializer_list<juce::Component*> { &tempo, &keyBox, &sigBox, &browse, &cancel, &choose, &tap, &grid, &flex }) { addAndMakeVisible (c); Theme::noFocus (*c); }
        tempo.setSliderStyle (juce::Slider::LinearBar); tempo.setRange (40, 240, 1); tempo.setValue (120);
        for (int k = 0; k < 12; ++k) keyBox.addItem (Chords::keyName (k, false), k + 1);
        for (int k = 0; k < 12; ++k) keyBox.addItem (Chords::keyName (k, true), k + 13);
        keyBox.setSelectedId (1);
        for (int i = 0; i < numSigs; ++i) sigBox.addItem (juce::String (sigs[i][0]) + "/" + juce::String (sigs[i][1]), i + 1);
        sigBox.setSelectedId (3);
        grid.setToggleState (true, juce::dontSendNotification);
        tap.onClick = [this] { app.tapTempo(); tempo.setValue (app.song.tempo, juce::dontSendNotification); };
        browse.onClick = [this] { if (onBrowse) onBrowse(); };
        cancel.onClick = [this] { if (onCancel) onCancel(); };
        choose.onClick = [this] { confirm(); };
        if (auto* dev = app.engine.deviceManager.getCurrentAudioDevice())
        {
            deviceText = dev->getName(); rateText = juce::String (dev->getCurrentSampleRate() / 1000.0, 1);
        }
        startSwift();
    }
    ~ProjectChooser() override { setLookAndFeel (nullptr); }

   #if JUCE_MAC
    std::unique_ptr<SwiftDialog> sw;
    /** The SwiftUI project chooser (src/swiftui/Dialogs.swift); the JUCE one below stays for the self-test and --juce-ui. */
    void startSwift()
    {
        if (! SwiftDialog::enabled()) return;
        auto* o = new juce::DynamicObject(); juce::var cfg (o);
        juce::Array<juce::var> names, blurbs, keys, sigNames, rec;
        const auto tn = AppState::templateNames(); for (int i = 0; i < tn.size(); ++i) { names.add (tn[i]); blurbs.add (AppState::templateBlurb (i)); }
        for (int k = 0; k < 12; ++k) keys.add (Chords::keyName (k, false)); for (int k = 0; k < 12; ++k) keys.add (Chords::keyName (k, true));
        for (int i = 0; i < numSigs; ++i) sigNames.add (juce::String (sigs[i][0]) + "/" + juce::String (sigs[i][1]));
        for (auto& path : app.recentFiles) { juce::File f (path); auto* r = new juce::DynamicObject(); r->setProperty ("name", f.getFileNameWithoutExtension()); r->setProperty ("dir", f.getParentDirectory().getFullPathName()); r->setProperty ("date", f.getLastModificationTime().formatted ("%d %b %Y")); rec.add (juce::var (r)); }
        o->setProperty ("names", names); o->setProperty ("blurbs", blurbs); o->setProperty ("keys", keys); o->setProperty ("sigs", sigNames); o->setProperty ("recent", rec);
        o->setProperty ("device", deviceText); o->setProperty ("rate", rateText); o->setProperty ("tempo", 120.0);
        sw = std::make_unique<SwiftDialog> ("chooser", cfg);
        addAndMakeVisible (*sw);
        sw->onEvent = [this] (const juce::String& name, const juce::var& v)
        {
            if (name == "cancel") { if (onCancel) onCancel(); }
            else if (name == "browse") { if (onBrowse) onBrowse(); }
            else if (name == "tap") { app.tapTempo(); auto* u = new juce::DynamicObject(); u->setProperty ("tempo", (double) app.song.tempo); sw->update (juce::var (u)); }
            else if (name == "open") { const int i = (int) v["index"]; if (i >= 0 && i < app.recentFiles.size() && onOpenFile) onOpenFile (juce::File (app.recentFiles[i])); }
            else if (name == "choose")
            {
                NewProjectOptions op; op.templateIndex = (int) v["template"]; op.tempo = juce::jlimit (40.0, 240.0, (double) v["tempo"]);
                const int k = (int) v["key"]; op.key = k % 12; op.minor = k >= 12;
                const int s = juce::jlimit (0, numSigs - 1, (int) v["sig"]); op.sigNum = sigs[s][0]; op.sigDen = sigs[s][1];
                if (onChoose) onChoose (op);
            }
        };
    }
   #else
    void startSwift() {}
   #endif


    void confirm()
    {
        if (page == 1)
        {
            if (recent >= 0 && recent < app.recentFiles.size() && onOpenFile) onOpenFile (juce::File (app.recentFiles[recent]));
            return;
        }
        NewProjectOptions o;
        o.templateIndex = selected; o.tempo = tempo.getValue();
        o.key = (keyBox.getSelectedId() - 1) % 12; o.minor = keyBox.getSelectedId() > 12;
        const int s = juce::jlimit (0, numSigs - 1, sigBox.getSelectedId() - 1);
        o.sigNum = sigs[s][0]; o.sigDen = sigs[s][1];
        if (onChoose) onChoose (o);
    }

    // Logic's "Choose a Project" window (1042 x 932 pt): a pale sidebar, a title bar over the template grid, a Details section and a button row
    void resized() override
    {
        auto r = getLocalBounds();
        auto side = r.removeFromLeft (sideW);
        juce::ignoreUnused (side);
        r.removeFromTop (28);
        auto foot = r.removeFromBottom (54);
        browse.setBounds (foot.getX() + 18, foot.getY() + 12, 184, 28);
        choose.setBounds (foot.getRight() - 18 - 82, foot.getY() + 12, 82, 28); cancel.setBounds (choose.getX() - 10 - 80, foot.getY() + 12, 80, 28);
        details = r.removeFromBottom (page == 0 ? 340 : 0);
        tiles = r;
        const bool isNew = page == 0;
        for (auto* c : std::initializer_list<juce::Component*> { &tempo, &keyBox, &sigBox, &tap, &grid, &flex }) c->setVisible (isNew);
       #if JUCE_MAC
        if (sw != nullptr) { for (auto* c : getChildren()) c->setVisible (c == sw.get()); sw->setBounds (getLocalBounds()); return; }
       #endif
        if (isNew)
        {
            const int x = details.getX() + 205;
            grid.setBounds (x + 8, details.getY() + 52, 150, 22); flex.setBounds (x + 170, details.getY() + 52, 130, 22);
            tempo.setBounds (x, details.getY() + 90, 82, 26); tap.setBounds (x + 96, details.getY() + 90, 86, 26);
            keyBox.setBounds (x, details.getY() + 127, 86, 26); sigBox.setBounds (x, details.getY() + 164, 82, 26);
        }
    }

    void paint (juce::Graphics& g) override
    {
        auto all = getLocalBounds().toFloat();
        g.setColour (juce::Colour (0xff292d30)); g.fillRoundedRectangle (all, 14.0f);
        // sidebar
        {
            g.saveState(); g.reduceClipRegion (0, 0, sideW, getHeight());
            g.setColour (juce::Colour (0xff1e2123)); g.fillRoundedRectangle (all, 12.0f); g.fillRect (sideW - 14, 0, 14, getHeight());
            g.restoreState();
            g.setColour (juce::Colour (0xff3a3e41)); g.fillRect (sideW - 1, 0, 1, getHeight());
        }
        for (int i = 0; i < 3; ++i) { g.setColour (juce::Colour (0xff5b5f63)); g.fillEllipse (14.0f + (float) i * 19.0f, 8.0f, 12.0f, 12.0f); }
        // title bar over the main area
        g.setColour (juce::Colour (0xff1e2123)); g.fillRect (sideW, 0, getWidth() - sideW, 28);
        g.setColour (juce::Colour (0xff3a3e41)); g.fillRect (sideW, 27, getWidth() - sideW, 1);
        g.setColour (juce::Colour (0xffa4a8ac)); g.setFont (Theme::font (14.0f, true)); g.drawText ("Choose a Project", sideW, 0, getWidth() - sideW, 28, juce::Justification::centred);

        const char* const items[5] = { "New Project", "Recent", "Live Loops Grids", "Project Templates", "My Templates" };
        const char* const syms[5] = { "doc", "clock", "square.grid.3x3", "folder", "folder" };
        for (int i = 0; i < 5; ++i)
        {
            auto r = sideRect (i);
            if (sideSel == i) { g.setColour (juce::Colour (0xff35393c)); g.fillRoundedRectangle (r.toFloat(), 7.0f); }
            Theme::drawSymbol (g, syms[i], juce::Rectangle<float> ((float) r.getX() + 8.0f, (float) r.getCentreY() - 10.0f, 20.0f, 20.0f), juce::Colour (0xff3478f6), 0.25f);
            g.setColour (juce::Colour (0xfff2f2f2)); g.setFont (Theme::font (16.0f));
            g.drawText (items[i], r.withTrimmedLeft (38), juce::Justification::centredLeft);
        }
        auto gm = juce::Rectangle<float> (34.0f, (float) getHeight() - 42.0f, 148.0f, 24.0f);
        g.setColour (juce::Colour (0xff393d40)); g.fillRoundedRectangle (gm, 5.0f);
        g.setColour (juce::Colour (0xfff2f2f2)); g.setFont (Theme::font (14.0f)); g.drawText ("Get More Sounds", gm.toNearestInt().withTrimmedLeft (18), juce::Justification::centred);

        if (page == 0)
        {
            const auto names = AppState::templateNames();
            for (int i = 0; i < names.size(); ++i)
            {
                auto t = tileRect (i).toFloat();
                const bool sel = i == selected;
                auto pic = t.withHeight (t.getHeight() - 30.0f);
                g.setColour (juce::Colour (0xff878a8d)); g.fillRoundedRectangle (pic, 7.0f);
                if (sel) { g.setColour (juce::Colour (0xff3478f6)); g.drawRoundedRectangle (pic.reduced (1.0f), 7.0f, 2.0f); }
                // the picture: white bars like regions on tracks, and a round plus at the corner
                auto inner = pic.reduced (28.0f, 20.0f);
                static const int rowsFor[5] = { 3, 5, 4, 5, 4 };
                const int rows = rowsFor[i % 5]; const float rh = inner.getHeight() / (float) rows;
                for (int k = 0; k < rows; ++k)
                {
                    const float w = inner.getWidth() * (0.35f + 0.6f * Players::rnd (i, k, 3));
                    g.setColour (juce::Colours::white); g.fillRoundedRectangle (inner.getX() + inner.getWidth() * 0.12f * Players::rnd (k, i, 9), inner.getY() + (float) k * rh, juce::jmin (w, inner.getWidth() * 0.8f), rh - 5.0f, 2.5f);
                }
                auto plus = juce::Rectangle<float> (pic.getRight() - 40.0f, pic.getBottom() - 40.0f, 30.0f, 30.0f);
                g.setColour (juce::Colour (0xff6b6e72)); g.fillEllipse (plus); g.setColour (juce::Colours::white); g.fillRect (plus.getCentreX() - 6.0f, plus.getCentreY() - 1.0f, 12.0f, 2.0f); g.fillRect (plus.getCentreX() - 1.0f, plus.getCentreY() - 6.0f, 2.0f, 12.0f);
                auto lab = juce::Rectangle<float> (t.getX(), pic.getBottom() + 6.0f, t.getWidth(), 20.0f);
                g.setFont (Theme::font (14.5f, true));
                if (sel) { const float w = (float) juce::GlyphArrangement::getStringWidth (Theme::font (14.5f, true), names[i]) + 16.0f; g.setColour (juce::Colour (0xff3478f6)); g.fillRoundedRectangle (lab.withSizeKeepingCentre (w, 20.0f), 4.0f); g.setColour (juce::Colours::white); }
                else g.setColour (juce::Colours::white);
                g.drawText (names[i], lab.toNearestInt(), juce::Justification::centred);
            }
            // details
            g.setColour (juce::Colour (0xff3e4244)); g.fillRect (details.getX(), details.getY(), details.getWidth(), 1); g.fillRect (details.getX(), details.getY() + 38, details.getWidth(), 1);
            { juce::Path cv; const float cx = (float) details.getX() + 23.0f, cy = (float) details.getY() + 19.0f; cv.startNewSubPath (cx - 5.0f, cy - 2.5f); cv.lineTo (cx, cy + 2.5f); cv.lineTo (cx + 5.0f, cy - 2.5f); g.setColour (juce::Colour (0xffa4a8ac)); g.strokePath (cv, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }
            g.setColour (juce::Colour (0xfff2f2f2)); g.setFont (Theme::font (16.0f)); g.drawText ("Details", details.getX() + 50, details.getY(), 120, 38, juce::Justification::centredLeft);
            g.setColour (juce::Colour (0xffa4a8ac)); g.drawText (AppState::templateBlurb (selected), details.getX() + 200, details.getY(), details.getWidth() - 220, 38, juce::Justification::centred, true);
            g.setColour (juce::Colour (0xfff2f2f2)); g.setFont (Theme::font (16.0f));
            auto lab = [&g, this] (const char* t, int y) { g.drawText (t, details.getX() + 10, details.getY() + y, 185, 26, juce::Justification::centredRight); };
            lab ("Tempo:", 90); lab ("Key Signature:", 127); lab ("Time Signature:", 164); lab ("Output Device:", 211); lab ("Sample Rate:", 256);
            g.drawText ("(" + deviceText + ")", details.getX() + 205, details.getY() + 211, 420, 26, juce::Justification::centredLeft);
            g.drawText (rateText + " kHz", details.getX() + 205, details.getY() + 256, 200, 26, juce::Justification::centredLeft);
        }
        else
        {
            if (app.recentFiles.isEmpty())
            {
                g.setColour (juce::Colour (0xffa4a8ac)); g.setFont (Theme::font (15.0f));
                g.drawText ("Projects you save or open will be listed here.", tiles, juce::Justification::centred);
            }
            for (int i = 0; i < app.recentFiles.size(); ++i)
            {
                auto r = recentRect (i);
                if (r.getBottom() > tiles.getBottom()) break;
                juce::File f (app.recentFiles[i]);
                if (i == recent) { g.setColour (juce::Colour (0xff3478f6)); g.fillRoundedRectangle (r.toFloat(), 8.0f); }
                else if (i % 2 == 0) { g.setColour (juce::Colour (0xff2f3336)); g.fillRoundedRectangle (r.toFloat(), 8.0f); }
                g.setColour (i == recent ? juce::Colours::white : juce::Colour (0xfff2f2f2)); g.setFont (Theme::font (15.0f, true));
                g.drawText (f.getFileNameWithoutExtension(), r.withTrimmedLeft (18).withTrimmedRight (160).withTrimmedBottom (22), juce::Justification::bottomLeft, true);
                g.setColour (i == recent ? juce::Colours::white.withAlpha (0.85f) : juce::Colour (0xffa4a8ac)); g.setFont (Theme::font (12.5f));
                g.drawText (f.getParentDirectory().getFullPathName(), r.withTrimmedLeft (18).withTrimmedRight (160).withTrimmedTop (36), juce::Justification::topLeft, true);
                g.drawText (f.getLastModificationTime().formatted ("%d %b %Y"), r.withTrimmedRight (16), juce::Justification::centredRight);
            }
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        for (int i = 0; i < 5; ++i) if (sideRect (i).contains (e.getPosition())) { sideSel = i; page = i == 1 ? 1 : 0; resized(); repaint(); return; }
        if (page == 0)
        {
            for (int i = 0; i < AppState::templateNames().size(); ++i)
                if (tileRect (i).contains (e.getPosition())) { selected = i; repaint(); if (e.getNumberOfClicks() > 1) confirm(); return; }
        }
        else
            for (int i = 0; i < app.recentFiles.size(); ++i)
                if (recentRect (i).contains (e.getPosition())) { recent = i; repaint(); if (e.getNumberOfClicks() > 1) confirm(); return; }
    }

private:
    AppState& app;
    MacLook mac;
    juce::Slider tempo;
    OverdubCombo keyBox, sigBox;
    juce::ToggleButton grid { "Use musical grid" }, flex { "Use Flex Time" };
    juce::TextButton browse { "Open an existing project..." }, cancel { "Cancel" }, choose { "Choose" }, tap { "Tap Tempo" };
    juce::Rectangle<int> tiles, details;
    juce::String deviceText, rateText = "44.1";
    int page = 0, selected = 0, recent = 0, sideSel = 0;
    static constexpr int sideW = 215, headH = 56, numSigs = 9;
    static constexpr int sigs[numSigs][2] = { { 2, 4 }, { 3, 4 }, { 4, 4 }, { 5, 4 }, { 6, 4 }, { 6, 8 }, { 7, 8 }, { 9, 8 }, { 12, 8 } };

    juce::Rectangle<int> sideRect (int i) const { return { 11, 38 + i * 29, sideW - 22, 29 }; }
    juce::Rectangle<int> tileRect (int i) const
    {
        const int cols = 4, cw = 146, ch = 128, gx = 36;
        return { tiles.getX() + 52 + (i % cols) * (cw + gx), tiles.getY() + 14 + (i / cols) * (ch + 24), cw, ch };
    }
    juce::Rectangle<int> recentRect (int i) const { return { tiles.getX() + 20, tiles.getY() + 10 + i * 58, tiles.getWidth() - 40, 54 }; }
};

// ============================================================================
struct NewTrackChoice
{
    enum Option { Instrument, DrumKit, Drummer, BassPlayer, KeyboardPlayer, Audio, Bus, Pattern };
    int option = Instrument;
    int count = 1;
    int style = 0;
    int input = -1;
    bool monitor = false, openLibrary = true;
};

class NewTrackDialog : public juce::Component
{
public:
    std::function<void (NewTrackChoice)> onCreate;
    std::function<void()> onCancel;

    NewTrackDialog()
    {
        setLookAndFeel (&mac);
        for (auto* c : std::initializer_list<juce::Component*> { &styleBox, &inputBox, &monitorBox, &libraryBox, &countEd, &cancel, &create }) addAndMakeVisible (c);
        create.setColour (juce::TextButton::buttonColourId, MacUI::blue());
        countEd.setText ("1", false); countEd.setInputRestrictions (2, "0123456789"); countEd.setJustification (juce::Justification::centredLeft); countEd.setFont (juce::Font (juce::FontOptions (14.0f)));
        inputBox.addItem ("Inputs 1+2 (stereo)", 1);
        for (int c = 0; c < 8; ++c) inputBox.addItem ("Input " + juce::String (c + 1) + " (mono)", c + 2);
        inputBox.setSelectedId (1);
        libraryBox.setToggleState (true, juce::dontSendNotification);
        cancel.onClick = [this] { if (onCancel) onCancel(); };
        create.onClick = [this] { confirm(); };
        select (NewTrackChoice::Instrument);
        startSwift();
    }
    ~NewTrackDialog() override { setLookAndFeel (nullptr); }

   #if JUCE_MAC
    std::unique_ptr<SwiftDialog> sw;
    /** The SwiftUI Create New Track sheet (src/swiftui/Dialogs.swift). */
    void startSwift()
    {
        if (! SwiftDialog::enabled()) return;
        auto* o = new juce::DynamicObject(); juce::var cfg (o);
        auto arr = [] (const juce::StringArray& a) { juce::Array<juce::var> v; for (auto& s : a) v.add (s); return v; };
        o->setProperty ("drumStyles", arr (Players::styles (Players::Drums))); o->setProperty ("bassStyles", arr (Players::styles (Players::Bass))); o->setProperty ("keyStyles", arr (Players::styles (Players::Keyboard)));
        juce::StringArray ins; ins.add ("Inputs 1+2 (stereo)"); for (int c = 0; c < 8; ++c) ins.add ("Input " + juce::String (c + 1) + " (mono)");
        o->setProperty ("inputs", arr (ins));
        sw = std::make_unique<SwiftDialog> ("newTrack", cfg);
        addAndMakeVisible (*sw);
        sw->onEvent = [this] (const juce::String& name, const juce::var& v)
        {
            if (name == "cancel") { if (onCancel) onCancel(); }
            else if (name == "create")
            {
                NewTrackChoice c; c.option = (int) v["option"]; c.count = juce::jlimit (1, 16, (int) v["count"]); c.style = juce::jmax (0, (int) v["style"]);
                c.input = (int) v["input"]; c.monitor = (bool) v["monitor"]; c.openLibrary = (bool) v["library"];
                if (onCreate) onCreate (c);
            }
        };
    }
   #else
    void startSwift() {}
   #endif


    void confirm()
    {
        NewTrackChoice c;
        c.option = option; c.count = juce::jlimit (1, 16, countEd.getText().getIntValue()); c.style = juce::jmax (0, styleBox.getSelectedId() - 1);
        c.input = inputBox.getSelectedId() - 2; c.monitor = monitorBox.getToggleState(); c.openLibrary = libraryBox.getToggleState();
        if (onCreate) onCreate (c);
    }

    // Logic's "Create New Track" sheet, measured in points on a 930 x 633 sheet: four cards, a Details well, and a bottom bar
    void resized() override
    {
       #if JUCE_MAC
        if (sw != nullptr) { for (auto* c : getChildren()) c->setVisible (c == sw.get()); sw->setBounds (getLocalBounds()); return; }
       #endif
        const float sx = (float) getWidth() / 930.0f, sy = (float) getHeight() / 633.0f;
        auto R = [sx, sy] (int x, int y, int w, int h) { return juce::Rectangle<int> ((int) (x * sx), (int) (y * sy), (int) (w * sx), (int) (h * sy)); };
        tilesArea = R (20, 50, 890, 228);
        details = R (0, 297, 930, 276);
        styleBox.setBounds (R (20, 361, 430, 28)); inputBox.setBounds (styleBox.getBounds());
        fieldLabel = R (22, 333, 300, 20);
        libraryBox.setBounds (R (22, 398, 300, 22)); monitorBox.setBounds (libraryBox.getBounds());
        countLabel = R (230, 598, 250, 22);
        countEd.setBounds (R (486, 593, 46, 26));
        cancel.setBounds (R (754, 592, 74, 28)); create.setBounds (R (838, 592, 72, 28));
    }

    void paint (juce::Graphics& g) override
    {
        const float sx = (float) getWidth() / 930.0f, sy = (float) getHeight() / 633.0f;
        g.setColour (MacUI::sheet()); g.fillRoundedRectangle (getLocalBounds().toFloat(), 12.0f);
        g.setColour (MacUI::text()); g.setFont (Theme::font (15.0f, true));
        g.drawText ("Create New Track", 0, 0, getWidth(), (int) (40 * sy), juce::Justification::centred);
        for (int t = 0; t < 5; ++t)
        {
            auto r = tileRect (t).toFloat();
            const bool sel = groupOf (option) == t;
            const auto col = tileColour (t);
            g.setColour (juce::Colours::white); g.fillRoundedRectangle (r, 11.0f);
            g.setColour (sel ? col.darker (0.15f) : juce::Colour (0xffcdcdd1)); g.drawRoundedRectangle (r.reduced (sel ? 1.0f : 0.5f), 11.0f, sel ? 2.0f : 1.0f);
            auto icon = juce::Rectangle<float> (0, 0, 56, 56).withCentre ({ r.getCentreX(), r.getY() + 44.0f });
            g.setColour (col); g.fillEllipse (icon);
            g.setColour (juce::Colours::white);
            drawIcon (g, t, icon.reduced (14.0f));
            g.setColour (juce::Colours::black); g.setFont (Theme::font (17.5f, true));
            g.drawText (titles[t], (int) r.getX(), (int) r.getY() + 74, (int) r.getWidth(), 26, juce::Justification::centred);
            for (int k = 0; k < 3; ++k)
            {
                const int opt = optionAt (t, k);
                if (opt < 0) continue;
                auto b = optionRect (t, k).toFloat();
                const bool on = opt == option;
                g.setColour (on ? col.darker (0.1f) : (k == 0 ? juce::Colour (0xfff0f0f2) : juce::Colours::white)); g.fillRoundedRectangle (b, 4.0f);
                if (! on && k != 0) { g.setColour (juce::Colour (0xffe6e6e9)); g.drawRoundedRectangle (b.reduced (0.5f), 4.0f, 1.0f); }
                g.setColour (on ? juce::Colours::white : juce::Colours::black); g.setFont (Theme::font (14.5f));
                g.drawText (optionNames[opt], b.toNearestInt(), juce::Justification::centred);
            }
        }
        g.setColour (MacUI::text()); g.setFont (Theme::font (14.0f));
        g.drawText ("Details", (int) (50 * sx), (int) (297 * sy), 120, 30, juce::Justification::centredLeft);
        juce::Path chev; const float cx = 24.0f * sx, cy = 312.0f * sy; chev.startNewSubPath (cx - 4.0f, cy - 2.0f); chev.lineTo (cx, cy + 2.5f); chev.lineTo (cx + 4.0f, cy - 2.0f);
        g.setColour (MacUI::dim()); g.strokePath (chev, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (MacUI::well()); g.fillRect (details.withTrimmedTop ((int) (26 * sy)));
        g.setColour (MacUI::text()); g.setFont (Theme::font (13.5f));
        if (styleBox.isVisible()) g.drawText ("Style:", fieldLabel, juce::Justification::centredLeft);
        if (inputBox.isVisible()) g.drawText ("Input:", fieldLabel, juce::Justification::centredLeft);
        g.setColour (MacUI::dim()); g.setFont (Theme::font (13.0f));
        g.drawFittedText (blurb(), (int) (480 * sx), (int) (340 * sy), (int) (430 * sx), 100, juce::Justification::topLeft, 6);
        g.setColour (MacUI::text()); g.setFont (Theme::font (14.0f));
        g.drawText ("Number of tracks to create:", countLabel, juce::Justification::centredRight);
        // the round help button at the bottom left
        auto hb = juce::Rectangle<float> (22.0f * sx, 595.0f * sy, 22.0f, 22.0f);
        g.setColour (juce::Colours::white); g.fillEllipse (hb); g.setColour (MacUI::border()); g.drawEllipse (hb.reduced (0.5f), 1.0f);
        g.setColour (MacUI::text()); g.setFont (Theme::font (13.5f, true)); g.drawText ("?", hb.toNearestInt(), juce::Justification::centred);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        for (int t = 0; t < 4; ++t)
        {
            for (int k = 0; k < 3; ++k)
                if (optionAt (t, k) >= 0 && optionRect (t, k).contains (e.getPosition())) { select (optionAt (t, k)); if (e.getNumberOfClicks() > 1) confirm(); return; }
            if (tileRect (t).contains (e.getPosition())) { if (groupOf (option) != t) select (optionAt (t, 0)); return; }
        }
    }

private:
    MacLook mac;
    OverdubCombo styleBox, inputBox;
    juce::ToggleButton monitorBox { "Monitor the input while recording" }, libraryBox { "Open Library" };
    juce::TextEditor countEd;
    juce::TextButton cancel { "Cancel" }, create { "Create" };
    juce::Rectangle<int> tilesArea, details, fieldLabel, countLabel;
    int option = 0;
    static constexpr const char* titles[5] = { "MIDI", "Pattern", "Session Player", "Audio", "Bus" };
    static constexpr const char* optionNames[8] = { "Software Instrument", "Drum Kit", "Drummer", "Bass Player", "Keyboard Player", "Mic or Line", "Effects Bus", "Software Instrument" };

    static int groupOf (int opt) { return opt == 7 ? 1 : opt <= 1 ? 0 : (opt <= 4 ? 2 : (opt == 5 ? 3 : 4)); }
    static int optionAt (int tile, int k)
    {
        static const int table[5][3] = { { 0, 1, -1 }, { 7, -1, -1 }, { 2, 3, 4 }, { 5, -1, -1 }, { 6, -1, -1 } };
        return table[tile][k];
    }
    static juce::Colour tileColour (int t)
    {
        static const juce::uint32 c[5] = { 0xff2ba045, 0xff5b4fd0, 0xffb0912a, 0xff1a6fd6, 0xff7a5bd6 };
        return juce::Colour (c[t]);
    }
    juce::Rectangle<int> tileRect (int t) const
    {
        const int w = (tilesArea.getWidth() - 4 * 10) / 5;
        return { tilesArea.getX() + t * (w + 10), tilesArea.getY(), w, tilesArea.getHeight() };
    }
    juce::Rectangle<int> optionRect (int t, int k) const { auto r = tileRect (t); return { r.getX() + 16, r.getY() + 111 + k * 34, r.getWidth() - 32, 28 }; }

    static void drawIcon (juce::Graphics& g, int t, juce::Rectangle<float> r)
    {
        if (t == 0)       // a note
        {
            g.fillEllipse (r.getX(), r.getBottom() - 8, 9, 7); g.fillRect (r.getX() + 7.5f, r.getY() + 2, 1.8f, r.getHeight() - 6);
            g.fillRect (r.getX() + 7.5f, r.getY() + 2, 10.0f, 3.5f);
        }
        else if (t == 1)  // a step grid
            for (int row = 0; row < 3; ++row) for (int col = 0; col < 4; ++col) g.fillRect (r.getX() + col * (r.getWidth() / 4.0f) + 1.0f, r.getY() + 3.0f + row * (r.getHeight() - 6.0f) / 3.0f, r.getWidth() / 4.0f - 3.0f, (r.getHeight() - 6.0f) / 3.0f - 3.0f);
        else if (t == 2)  // keys
            for (int k = 0; k < 5; ++k) g.fillRect (r.getX() + k * (r.getWidth() / 5.0f), r.getY() + 3, r.getWidth() / 5.0f - 1.5f, r.getHeight() - 6);
        else if (t == 3)  // a waveform
        {
            static const float h[7] = { 0.3f, 0.7f, 1.0f, 0.5f, 0.85f, 0.4f, 0.2f };
            for (int k = 0; k < 7; ++k)
                g.fillRoundedRectangle (r.getX() + k * (r.getWidth() / 7.0f), r.getCentreY() - h[k] * r.getHeight() * 0.5f, 2.0f, h[k] * r.getHeight(), 1.0f);
        }
        else              // arrows merging
        {
            juce::Path p;
            p.startNewSubPath (r.getX(), r.getY() + 3); p.lineTo (r.getCentreX(), r.getCentreY()); p.lineTo (r.getX(), r.getBottom() - 3);
            p.startNewSubPath (r.getCentreX(), r.getCentreY()); p.lineTo (r.getRight(), r.getCentreY());
            g.strokePath (p, juce::PathStrokeType (2.0f));
        }
    }

    juce::String blurb() const
    {
        switch (option)
        {
            case NewTrackChoice::Instrument: return "A track you play from a MIDI keyboard or the computer keyboard. It starts with the built-in sound module; pick another sound in the Library or load a plug-in instrument in the mixer.";
            case NewTrackChoice::Pattern: return "A drum track programmed in the step sequencer: switch steps on and off in rows of drum sounds and the pattern loops.";
            case NewTrackChoice::DrumKit: return "A software instrument track set up with the built-in drum kit.";
            case NewTrackChoice::Drummer: return "A drummer that plays by itself. Choose a style, then shape the part with intensity and fills.";
            case NewTrackChoice::BassPlayer: return "A bass player that follows the chord track.";
            case NewTrackChoice::KeyboardPlayer: return "A keyboard player that follows the chord track, with separate choices for the left and right hand.";
            case NewTrackChoice::Audio: return "A track for recording a microphone, guitar or line input, or for audio files you drag in.";
            default: return "A bus collects sound sent from other tracks, for shared effects such as reverb, or for mixing a group of tracks together.";
        }
    }

    void select (int opt)
    {
        option = opt;
        const int player = opt == NewTrackChoice::Drummer ? Players::Drums : opt == NewTrackChoice::BassPlayer ? Players::Bass
                         : opt == NewTrackChoice::KeyboardPlayer ? Players::Keyboard : 0;
        styleBox.setVisible (player != 0);
        if (player != 0)
        {
            styleBox.clear (juce::dontSendNotification);
            const auto st = Players::styles (player);
            for (int i = 0; i < st.size(); ++i) styleBox.addItem (st[i], i + 1);
            styleBox.setSelectedId (1, juce::dontSendNotification);
        }
        inputBox.setVisible (opt == NewTrackChoice::Audio); monitorBox.setVisible (opt == NewTrackChoice::Audio);
        libraryBox.setVisible (opt == NewTrackChoice::Instrument || opt == NewTrackChoice::DrumKit);
        repaint();
    }
};
