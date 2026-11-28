#pragma once
#include "MixerUI.h"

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
        g.fillAll (juce::Colours::black.withAlpha (0.55f));
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.fillRoundedRectangle (content->getBounds().toFloat().expanded (1.5f), 11.0f);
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
        for (auto* c : std::initializer_list<juce::Component*> { &tempo, &keyBox, &sigBox, &browse, &cancel, &choose }) { addAndMakeVisible (c); }
        choose.setColour (juce::TextButton::buttonColourId, Theme::accent);
        tempo.setSliderStyle (juce::Slider::IncDecButtons); tempo.setRange (40, 240, 1); tempo.setValue (120);
        tempo.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 60, 22);
        for (int k = 0; k < 12; ++k) keyBox.addItem (Chords::keyName (k, false), k + 1);
        for (int k = 0; k < 12; ++k) keyBox.addItem (Chords::keyName (k, true), k + 13);
        keyBox.setSelectedId (1);
        for (int i = 0; i < numSigs; ++i) sigBox.addItem (juce::String (sigs[i][0]) + "/" + juce::String (sigs[i][1]), i + 1);
        sigBox.setSelectedId (3);
        choose.setColour (juce::TextButton::buttonColourId, Theme::accent);
        browse.onClick = [this] { if (onBrowse) onBrowse(); };
        cancel.onClick = [this] { if (onCancel) onCancel(); };
        choose.onClick = [this] { confirm(); };
        if (auto* dev = app.engine.deviceManager.getCurrentAudioDevice())
            deviceText = dev->getName() + "   |   " + juce::String (dev->getCurrentSampleRate() / 1000.0, 1) + " kHz";
    }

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

    void resized() override
    {
        auto r = getLocalBounds();
        r.removeFromTop (headH);
        auto side = r.removeFromLeft (sideW);
        browse.setBounds (side.removeFromBottom (58).reduced (16, 13));
        auto bottom = r.removeFromBottom (68).reduced (28, 18);
        choose.setBounds (bottom.removeFromRight (128)); bottom.removeFromRight (12);
        cancel.setBounds (bottom.removeFromRight (104));
        details = page == 0 ? r.removeFromBottom (190) : juce::Rectangle<int>();
        tiles = r;
        const bool isNew = page == 0;
        tempo.setVisible (isNew); keyBox.setVisible (isNew); sigBox.setVisible (isNew);
        if (isNew)
        {
            auto form = details.withTrimmedTop (28).withTrimmedBottom (30).withTrimmedLeft (details.getWidth() / 2 + 40).withTrimmedRight (36);
            auto row = [&form] () { auto x = form.removeFromTop (30); form.removeFromTop (8); return x.withTrimmedLeft (110); };
            tempo.setBounds (row().withWidth (150));
            keyBox.setBounds (row().withWidth (190));
            sigBox.setBounds (row().withWidth (120));
        }
    }

    void paint (juce::Graphics& g) override
    {
        auto all = getLocalBounds().toFloat();
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff232327), 0, 0, juce::Colour (0xff17171a), 0, all.getBottom(), false));
        g.fillRoundedRectangle (all, 20.0f);
        g.setColour (juce::Colours::white.withAlpha (0.09f)); g.drawRoundedRectangle (all.reduced (0.5f), 19.5f, 1.0f);
        // sidebar
        {
            juce::Path p; p.addRoundedRectangle ((float) 0, (float) 0, (float) sideW + 20.0f, all.getHeight(), 20.0f);
            g.saveState(); g.reduceClipRegion (0, 0, sideW, getHeight());
            g.setColour (juce::Colour (0xff121215)); g.fillPath (p);
            g.restoreState();
            g.setColour (Theme::line); g.fillRect (sideW - 1, 0, 1, getHeight());
        }
        g.setColour (Theme::text); g.setFont (Theme::font (15.0f, true));
        g.drawText ("Choose a Project", sideW, 0, getWidth() - sideW, headH, juce::Justification::centred);
        g.setColour (Theme::dim); g.setFont (Theme::font (12.0f, true));
        g.drawText ("OVERDUB STUDIO", 20, 18, sideW - 40, 18, juce::Justification::centredLeft);

        const char* const items[2] = { "New Project", "Recent" };
        for (int i = 0; i < 2; ++i)
        {
            auto r = sideRect (i);
            if (page == i) { g.setColour (juce::Colours::white.withAlpha (0.09f)); g.fillRoundedRectangle (r.toFloat(), 8.0f); }
            const auto c = r.toFloat().withWidth (34.0f).withX ((float) r.getX() + 6.0f);
            g.setColour (Theme::accent);
            if (i == 0)
            {
                auto doc = c.withSizeKeepingCentre (14.0f, 17.0f);
                g.drawRoundedRectangle (doc, 2.5f, 1.5f);
                g.drawLine (doc.getCentreX() - 3.0f, doc.getCentreY(), doc.getCentreX() + 3.0f, doc.getCentreY(), 1.5f);
                g.drawLine (doc.getCentreX(), doc.getCentreY() - 3.0f, doc.getCentreX(), doc.getCentreY() + 3.0f, 1.5f);
            }
            else
            {
                auto cl = c.withSizeKeepingCentre (16.0f, 16.0f);
                g.drawEllipse (cl, 1.5f);
                g.drawLine (cl.getCentreX(), cl.getCentreY(), cl.getCentreX(), cl.getY() + 3.5f, 1.5f);
                g.drawLine (cl.getCentreX(), cl.getCentreY(), cl.getCentreX() + 3.5f, cl.getCentreY() + 1.5f, 1.5f);
            }
            g.setColour (Theme::text); g.setFont (Theme::font (14.0f, page == i));
            g.drawText (items[i], r.withTrimmedLeft (44), juce::Justification::centredLeft);
        }

        if (page == 0)
        {
            const auto names = AppState::templateNames();
            for (int i = 0; i < names.size(); ++i)
            {
                auto t = tileRect (i).toFloat();
                const bool sel = i == selected;
                // card
                g.setColour (juce::Colour (0xff2a2a2f)); g.fillRoundedRectangle (t, 12.0f);
                // picture: a tinted stage with one bar per track
                auto pic = t.reduced (6.0f).withHeight (t.getHeight() - 56.0f);
                static const juce::uint32 tints[5] = { 0xff3a3a44, 0xff3c4a8a, 0xff7a3a8a, 0xff2f7a6a, 0xff8a5a2a };
                g.setGradientFill (juce::ColourGradient (juce::Colour (tints[i % 5]).brighter (0.1f), pic.getX(), pic.getY(), juce::Colour (tints[i % 5]).darker (0.6f), pic.getX(), pic.getBottom(), false));
                g.fillRoundedRectangle (pic, 8.0f);
                static const int rowsFor[5] = { 1, 6, 4, 8, 5 };
                const int rows = rowsFor[i % 5];
                auto inner = pic.reduced (18.0f, 14.0f);
                const float rh = juce::jmin (13.0f, inner.getHeight() / (float) rows);
                for (int k = 0; k < rows; ++k)
                {
                    const float w = inner.getWidth() * (0.4f + 0.55f * Players::rnd (i, k, 3));
                    const float x = inner.getX() + inner.getWidth() * 0.14f * Players::rnd (k, i, 9);
                    g.setColour (i == 0 ? juce::Colours::white.withAlpha (0.9f) : Theme::track (k + i).withAlpha (0.95f));
                    g.fillRoundedRectangle (x, inner.getY() + (float) k * rh, juce::jmin (w, inner.getRight() - x), rh - 3.5f, 2.5f);
                }
                g.setColour (juce::Colours::white.withAlpha (0.10f)); g.drawRoundedRectangle (pic.reduced (0.5f), 7.5f, 1.0f);
                // text
                g.setColour (Theme::text); g.setFont (Theme::font (14.0f, true));
                g.drawText (names[i], juce::Rectangle<float> (t.getX() + 14.0f, pic.getBottom() + 6.0f, t.getWidth() - 28.0f, 22.0f), juce::Justification::centredLeft);
                g.setColour (Theme::dim); g.setFont (Theme::font (12.0f));
                g.drawText (AppState::templateBlurb (i), juce::Rectangle<float> (t.getX() + 14.0f, pic.getBottom() + 26.0f, t.getWidth() - 28.0f, 18.0f), juce::Justification::centredLeft, true);
                if (sel) { g.setColour (Theme::accent); g.drawRoundedRectangle (t.reduced (1.0f), 11.0f, 2.5f); }
            }
            // details
            g.setColour (Theme::line); g.fillRect (details.getX(), details.getY(), details.getWidth(), 1);
            g.setColour (Theme::text); g.setFont (Theme::font (18.0f, true));
            g.drawText (names[juce::jlimit (0, names.size() - 1, selected)], details.getX() + 28, details.getY() + 22, details.getWidth() / 2 - 40, 26, juce::Justification::centredLeft);
            g.setColour (Theme::dim); g.setFont (Theme::font (13.0f));
            g.drawFittedText (AppState::templateBlurb (selected), details.getX() + 28, details.getY() + 54, details.getWidth() / 2 - 56, 60, juce::Justification::topLeft, 3);
            g.setColour (Theme::text); g.setFont (Theme::font (13.0f));
            const char* const labels[3] = { "Tempo", "Key", "Time Signature" };
            for (int i = 0; i < 3; ++i) g.drawText (labels[i], tempo.getX() - 112, tempo.getY() + i * 38, 104, 30, juce::Justification::centredRight);
            g.setColour (Theme::faint); g.setFont (Theme::font (11.5f));
            g.drawText ("Output: " + deviceText, details.getX() + 28, details.getBottom() - 30, details.getWidth() - 56, 18, juce::Justification::centredLeft, true);
        }
        else
        {
            if (app.recentFiles.isEmpty())
            {
                g.setColour (Theme::dim); g.setFont (Theme::font (14.0f));
                g.drawText ("Projects you save or open will be listed here.", tiles, juce::Justification::centred);
            }
            for (int i = 0; i < app.recentFiles.size(); ++i)
            {
                auto r = recentRect (i);
                if (r.getBottom() > tiles.getBottom()) break;
                juce::File f (app.recentFiles[i]);
                if (i == recent) { g.setColour (Theme::accent.withAlpha (0.9f)); g.fillRoundedRectangle (r.toFloat(), 10.0f); }
                else if (i % 2 == 0) { g.setColour (juce::Colours::white.withAlpha (0.035f)); g.fillRoundedRectangle (r.toFloat(), 10.0f); }
                auto ic = juce::Rectangle<float> ((float) r.getX() + 16.0f, (float) r.getCentreY() - 14.0f, 22.0f, 28.0f);
                g.setColour (i == recent ? juce::Colours::white : Theme::dim); g.drawRoundedRectangle (ic, 3.0f, 1.4f);
                g.drawLine (ic.getX() + 5.0f, ic.getY() + 10.0f, ic.getRight() - 5.0f, ic.getY() + 10.0f, 1.2f); g.drawLine (ic.getX() + 5.0f, ic.getY() + 16.0f, ic.getRight() - 5.0f, ic.getY() + 16.0f, 1.2f);
                g.setColour (Theme::text); g.setFont (Theme::font (14.0f, true));
                g.drawText (f.getFileNameWithoutExtension(), r.withTrimmedLeft (54).withTrimmedRight (160).withTrimmedBottom (22), juce::Justification::bottomLeft, true);
                g.setColour (i == recent ? juce::Colours::white.withAlpha (0.8f) : Theme::dim); g.setFont (Theme::font (12.0f));
                g.drawText (f.getParentDirectory().getFullPathName(), r.withTrimmedLeft (54).withTrimmedRight (160).withTrimmedTop (36), juce::Justification::topLeft, true);
                g.drawText (f.getLastModificationTime().formatted ("%d %b %Y"), r.withTrimmedRight (16), juce::Justification::centredRight);
            }
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        for (int i = 0; i < 2; ++i) if (sideRect (i).contains (e.getPosition())) { page = i; resized(); repaint(); return; }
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
    juce::Slider tempo;
    juce::ComboBox keyBox, sigBox;
    juce::TextButton browse { "Open an Existing Project..." }, cancel { "Cancel" }, choose { "Choose" };
    juce::Rectangle<int> tiles, details;
    juce::String deviceText;
    int page = 0, selected = 0, recent = 0;
    static constexpr int sideW = 220, headH = 56, numSigs = 9;
    static constexpr int sigs[numSigs][2] = { { 2, 4 }, { 3, 4 }, { 4, 4 }, { 5, 4 }, { 6, 4 }, { 6, 8 }, { 7, 8 }, { 9, 8 }, { 12, 8 } };

    juce::Rectangle<int> sideRect (int i) const { return { 12, 64 + i * 40, sideW - 24, 36 }; }
    juce::Rectangle<int> tileRect (int i) const
    {
        const int cols = 3, gap = 18, cw = (tiles.getWidth() - 2 * 28 - (cols - 1) * gap) / cols, ch = 176;
        return { tiles.getX() + 28 + (i % cols) * (cw + gap), tiles.getY() + 14 + (i / cols) * (ch + gap), cw, ch };
    }
    juce::Rectangle<int> recentRect (int i) const { return { tiles.getX() + 20, tiles.getY() + 10 + i * 58, tiles.getWidth() - 40, 54 }; }
};

// ============================================================================
struct NewTrackChoice
{
    enum Option { Instrument, DrumKit, Drummer, BassPlayer, KeyboardPlayer, Audio, Bus };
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
        for (auto* c : std::initializer_list<juce::Component*> { &styleBox, &inputBox, &monitorBox, &libraryBox, &count, &cancel, &create }) addAndMakeVisible (c);
        create.setColour (juce::TextButton::buttonColourId, Theme::accent);
        count.setSliderStyle (juce::Slider::IncDecButtons); count.setRange (1, 16, 1); count.setValue (1);
        count.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 40, 22);
        inputBox.addItem ("Inputs 1+2 (stereo)", 1);
        for (int c = 0; c < 8; ++c) inputBox.addItem ("Input " + juce::String (c + 1) + " (mono)", c + 2);
        inputBox.setSelectedId (1);
        libraryBox.setToggleState (true, juce::dontSendNotification);
        create.setColour (juce::TextButton::buttonColourId, Theme::accent.darker (0.1f));
        cancel.onClick = [this] { if (onCancel) onCancel(); };
        create.onClick = [this] { confirm(); };
        select (NewTrackChoice::Instrument);
    }

    void confirm()
    {
        NewTrackChoice c;
        c.option = option; c.count = (int) count.getValue(); c.style = juce::jmax (0, styleBox.getSelectedId() - 1);
        c.input = inputBox.getSelectedId() - 2; c.monitor = monitorBox.getToggleState(); c.openLibrary = libraryBox.getToggleState();
        if (onCreate) onCreate (c);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (22, 0);
        r.removeFromTop (44);
        tilesArea = r.removeFromTop (230);
        auto bottom = r.removeFromBottom (58).reduced (0, 14);
        create.setBounds (bottom.removeFromRight (100)); bottom.removeFromRight (10);
        cancel.setBounds (bottom.removeFromRight (90));
        countLabel = bottom.withSizeKeepingCentre (300, 24).removeFromLeft (190);
        count.setBounds (countLabel.getRight() + 6, countLabel.getY(), 96, 24);
        details = r;
        auto d = details.withTrimmedTop (40);
        auto leftCol = d.removeFromLeft (d.getWidth() / 2 - 10);
        fieldLabel = leftCol.removeFromTop (18);
        styleBox.setBounds (leftCol.removeFromTop (26)); inputBox.setBounds (styleBox.getBounds());
        leftCol.removeFromTop (8);
        libraryBox.setBounds (leftCol.removeFromTop (22)); monitorBox.setBounds (libraryBox.getBounds());
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (juce::Colour (0xff1d1d21)); g.fillRoundedRectangle (getLocalBounds().toFloat(), 18.0f);
        g.setColour (Theme::text); g.setFont (Theme::font (13.5f, true));
        g.drawText ("Create New Track", 0, 0, getWidth(), 44, juce::Justification::centred);
        for (int t = 0; t < 4; ++t)
        {
            auto r = tileRect (t);
            const bool sel = groupOf (option) == t;
            const auto col = tileColour (t);
            g.setColour (juce::Colour (0xff1e1e21)); g.fillRoundedRectangle (r.toFloat(), 8.0f);
            g.setColour (sel ? col : juce::Colour (0xff131316)); g.drawRoundedRectangle (r.toFloat().reduced (1.0f), 8.0f, sel ? 2.0f : 1.0f);
            auto icon = juce::Rectangle<float> (0, 0, 46, 46).withCentre ({ (float) r.getCentreX(), (float) r.getY() + 40.0f });
            g.setColour (col); g.fillEllipse (icon);
            g.setColour (juce::Colours::white);
            drawIcon (g, t, icon.reduced (12.0f));
            g.setFont (Theme::font (14.0f, true));
            g.drawText (titles[t], r.getX(), r.getY() + 70, r.getWidth(), 22, juce::Justification::centred);
            for (int k = 0; k < 3; ++k)
            {
                const int opt = optionAt (t, k);
                if (opt < 0) continue;
                auto b = optionRect (t, k);
                const bool on = opt == option;
                g.setColour (on ? col : juce::Colour (0xff3d4049)); g.fillRoundedRectangle (b.toFloat(), 4.0f);
                g.setColour (on && t == 1 ? juce::Colour (0xff1a1500) : Theme::text); g.setFont (Theme::font (11.5f, on));
                g.drawText (optionNames[opt], b, juce::Justification::centred);
            }
        }
        g.setColour (juce::Colour (0xff18181c)); g.fillRect (details.expanded (22, 0));
        g.setColour (Theme::text); g.setFont (Theme::font (12.5f, true));
        g.drawText ("Details", details.getX(), details.getY() + 8, 100, 24, juce::Justification::centredLeft);
        g.setColour (Theme::dim); g.setFont (Theme::font (11.5f));
        g.drawFittedText (blurb(), details.getX() + details.getWidth() / 2 + 10, details.getY() + 40, details.getWidth() / 2 - 10, 90, juce::Justification::topLeft, 6);
        g.setColour (Theme::text); g.setFont (Theme::font (11.5f));
        if (styleBox.isVisible()) g.drawText ("Style:", fieldLabel, juce::Justification::centredLeft);
        if (inputBox.isVisible()) g.drawText ("Record from:", fieldLabel, juce::Justification::centredLeft);
        g.drawText ("Number of tracks to create:", countLabel, juce::Justification::centredRight);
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
    juce::ComboBox styleBox, inputBox;
    juce::ToggleButton monitorBox { "Monitor the input while recording" }, libraryBox { "Open Library" };
    juce::Slider count;
    juce::TextButton cancel { "Cancel" }, create { "Create" };
    juce::Rectangle<int> tilesArea, details, fieldLabel, countLabel;
    int option = 0;
    static constexpr const char* titles[4] = { "MIDI", "Auto Player", "Audio", "Bus" };
    static constexpr const char* optionNames[7] = { "Software Instrument", "Drum Kit", "Drummer", "Bass Player", "Keyboard Player", "Mic or Line", "Effects Bus" };

    static int groupOf (int opt) { return opt <= 1 ? 0 : (opt <= 4 ? 1 : (opt == 5 ? 2 : 3)); }
    static int optionAt (int tile, int k)
    {
        static const int table[4][3] = { { 0, 1, -1 }, { 2, 3, 4 }, { 5, -1, -1 }, { 6, -1, -1 } };
        return table[tile][k];
    }
    static juce::Colour tileColour (int t)
    {
        static const juce::uint32 c[4] = { 0xff2fae5a, 0xffd0a514, 0xff2f86e8, 0xff8a5be0 };
        return juce::Colour (c[t]);
    }
    juce::Rectangle<int> tileRect (int t) const
    {
        const int w = (tilesArea.getWidth() - 3 * 12) / 4;
        return { tilesArea.getX() + t * (w + 12), tilesArea.getY() + 6, w, tilesArea.getHeight() - 16 };
    }
    juce::Rectangle<int> optionRect (int t, int k) const { auto r = tileRect (t); return { r.getX() + 14, r.getY() + 102 + k * 32, r.getWidth() - 28, 26 }; }

    static void drawIcon (juce::Graphics& g, int t, juce::Rectangle<float> r)
    {
        if (t == 0)       // a note
        {
            g.fillEllipse (r.getX(), r.getBottom() - 8, 9, 7); g.fillRect (r.getX() + 7.5f, r.getY() + 2, 1.8f, r.getHeight() - 6);
            g.fillRect (r.getX() + 7.5f, r.getY() + 2, 10.0f, 3.5f);
        }
        else if (t == 1)  // keys
            for (int k = 0; k < 5; ++k) g.fillRect (r.getX() + k * (r.getWidth() / 5.0f), r.getY() + 3, r.getWidth() / 5.0f - 1.5f, r.getHeight() - 6);
        else if (t == 2)  // a waveform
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
