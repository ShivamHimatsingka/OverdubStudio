#pragma once
#include "Extras.h"

// Logic's smaller windows: the Marker List, the Signature List, Project Audio, the Undo History and Go To Position.

/** A read-mostly table in Logic's list style: a grey header, zebra rows, a blue selection and a footer line. */
class LogicTable : public juce::Component, private juce::TableListBoxModel
{
public:
    std::vector<juce::String> columns; std::vector<int> widths;
    std::function<int()> rowCount; std::function<juce::String (int row, int col)> cell;
    std::function<void (int row)> onDouble;
    juce::String footer;
    LogicTable()
    {
        addAndMakeVisible (table); table.setModel (this); table.setRowHeight (24); table.setColour (juce::ListBox::backgroundColourId, juce::Colour (0xff343434));
    }
    void build()
    {
        auto& h = table.getHeader(); h.removeAllColumns();
        for (size_t i = 0; i < columns.size(); ++i) h.addColumn (columns[i], (int) i + 1, widths[i]);
        h.setStretchToFitActive (true);
        h.setColour (juce::TableHeaderComponent::backgroundColourId, juce::Colour (0xff474747)); h.setColour (juce::TableHeaderComponent::textColourId, juce::Colour (0xffd8d8d8)); h.setColour (juce::TableHeaderComponent::outlineColourId, juce::Colour (0xff2a2a2a));
        refresh();
    }
    void refresh() { table.updateContent(); table.repaint(); repaint(); }
    int selectedRow() const { return table.getSelectedRow(); }
    void resized() override { table.setBounds (getLocalBounds().withTrimmedBottom (28)); }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff343434));
        auto foot = getLocalBounds().removeFromBottom (28);
        g.setColour (juce::Colour (0xff474747)); g.fillRect (foot);
        g.setColour (Theme::dim); g.setFont (Theme::font (13.0f)); g.drawText (footer, foot.withTrimmedRight (12), juce::Justification::centredRight);
    }
private:
    juce::TableListBox table { "t", nullptr };
    int getNumRows() override { return rowCount ? rowCount() : 0; }
    void paintRowBackground (juce::Graphics& g, int row, int, int, bool sel) override { g.fillAll (sel ? juce::Colour (0xff3d6dc2) : (row % 2 ? juce::Colour (0xff3d3d3d) : juce::Colour (0xff343434))); }
    void paintCell (juce::Graphics& g, int row, int col, int w, int h, bool) override
    {
        g.setColour (juce::Colour (0xfff0f0f0)); g.setFont (Theme::font (13.5f));
        if (cell) g.drawText (cell (row, col - 1), 8, 0, w - 12, h, juce::Justification::centredLeft, true);
    }
    void cellDoubleClicked (int row, int, const juce::MouseEvent&) override { if (onDouble) onDouble (row); }
};

/** The window frame the lists live in: Logic's dark pane with a bar of buttons across the bottom. */
class ListFrame : public juce::Component
{
public:
    LogicTable list; std::vector<std::unique_ptr<juce::TextButton>> buttons;
    ListFrame (int w, int h) { addAndMakeVisible (list); setSize (w, h); }
    juce::TextButton& addButton (const juce::String& text, std::function<void()> fn)
    {
        auto b = std::make_unique<juce::TextButton> (text); b->onClick = std::move (fn); Theme::noFocus (*b); b->setColour (juce::TextButton::buttonColourId, Theme::raised.withAlpha (0.99f));
        addAndMakeVisible (*b); buttons.push_back (std::move (b)); resized(); return *buttons.back();
    }
    void resized() override
    {
        auto r = getLocalBounds(); auto bar = r.removeFromBottom (34);
        list.setBounds (r);
        int x = 8; for (auto& b : buttons) { const int w = juce::GlyphArrangement::getStringWidthInt (Theme::font (12.5f), b->getButtonText()) + 26; b->setBounds (x, bar.getY() + 4, w, 26); x += w + 6; }
    }
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff474747)); }
};

class MarkerListWindow : public FloatingWindow
{
public:
    MarkerListWindow (AppState& a, std::function<void()> closed) : FloatingWindow ("Marker List", new ListFrame (452, 560), 452, 560, std::move (closed)), app (a)
    {
        frame = dynamic_cast<ListFrame*> (getContentComponent());
        frame->list.columns = { "Position", "Name" }; frame->list.widths = { 150, 280 };
        frame->list.rowCount = [this] { return (int) app.song.markers.size(); };
        frame->list.cell = [this] (int row, int col)
        {
            if (row >= (int) app.song.markers.size()) return juce::String();
            auto& m = app.song.markers[(size_t) row];
            return col == 0 ? app.positionText (m.beat) : m.name;
        };
        frame->list.onDouble = [this] (int row) { if (row < (int) app.song.markers.size()) app.locate (app.song.markers[(size_t) row].beat); };
        frame->addButton ("Create Marker", [this] { app.begin(); Marker m; m.id = app.song.newId(); m.beat = app.position(); m.name = "Marker " + juce::String ((int) app.song.markers.size() + 1); app.song.markers.push_back (m);
                                                    std::sort (app.song.markers.begin(), app.song.markers.end(), [] (const Marker& x, const Marker& y) { return x.beat < y.beat; }); app.changed(); refresh(); });
        frame->addButton ("Delete", [this] { const int r = frame->list.selectedRow(); if (r >= 0 && r < (int) app.song.markers.size()) { app.begin(); app.song.markers.erase (app.song.markers.begin() + r); app.changed(); refresh(); } });
        frame->list.build(); refresh();
    }
    void refresh() { frame->list.footer = juce::String ((int) app.song.markers.size()) + (app.song.markers.size() == 1 ? " Marker" : " Markers"); frame->list.refresh(); }
private:
    AppState& app; ListFrame* frame = nullptr;
};

class SignatureListWindow : public FloatingWindow
{
public:
    SignatureListWindow (AppState& a, std::function<void()> closed) : FloatingWindow ("Signature List", new ListFrame (452, 460), 452, 460, std::move (closed)), app (a)
    {
        frame = dynamic_cast<ListFrame*> (getContentComponent());
        frame->list.columns = { "Position", "Signature" }; frame->list.widths = { 200, 230 };
        frame->list.rowCount = [this] { return 1 + (int) app.song.sigPoints.size(); };
        frame->list.cell = [this] (int row, int col)
        {
            const int bar = row == 0 ? 0 : app.song.sigPoints[(size_t) row - 1].bar;
            const int n = row == 0 ? app.song.sigNum : app.song.sigPoints[(size_t) row - 1].num, d = row == 0 ? app.song.sigDen : app.song.sigPoints[(size_t) row - 1].den;
            return col == 0 ? juce::String (bar + 1) + " 1 1 1" : juce::String (n) + "/" + juce::String (d);
        };
        frame->list.build(); frame->list.footer = "Time signature changes"; frame->list.refresh();
    }
private:
    AppState& app; ListFrame* frame = nullptr;
};

class ProjectAudioWindow : public FloatingWindow
{
public:
    ProjectAudioWindow (AppState& a, std::function<void()> closed) : FloatingWindow ("Project Audio", new ListFrame (800, 560), 800, 560, std::move (closed)), app (a)
    {
        frame = dynamic_cast<ListFrame*> (getContentComponent());
        collect();
        frame->list.columns = { "Name", "Length", "Used", "Path" }; frame->list.widths = { 240, 80, 60, 400 };
        frame->list.rowCount = [this] { return (int) files.size(); };
        frame->list.cell = [this] (int row, int col)
        {
            if (row >= (int) files.size()) return juce::String();
            auto& f = files[(size_t) row]; juce::File fl (f.path);
            auto data = app.engine.audioData (f.path); const double sec = data != nullptr ? data->seconds() : 0.0;
            return col == 0 ? fl.getFileName() : col == 1 ? juce::String ((int) sec / 60) + ":" + juce::String (std::fmod (sec, 60.0), 1).paddedLeft ('0', 4) : col == 2 ? juce::String (f.uses) : f.path;
        };
        frame->list.build(); frame->list.footer = juce::String ((int) files.size()) + (files.size() == 1 ? " Audio File" : " Audio Files"); frame->list.refresh();
    }
private:
    struct F { juce::String path; int uses = 0; };
    std::vector<F> files; AppState& app; ListFrame* frame = nullptr;
    void collect()
    {
        for (auto& t : app.song.tracks) for (auto& r : t.regions) if (r.isAudio())
        {
            bool found = false; for (auto& f : files) if (f.path == r.file) { ++f.uses; found = true; }
            if (! found) files.push_back ({ r.file, 1 });
        }
    }
};

class UndoHistoryWindow : public FloatingWindow
{
public:
    UndoHistoryWindow (AppState& a, std::function<void()> closed) : FloatingWindow ("Undo History", new ListFrame (597, 433), 597, 433, std::move (closed)), app (a)
    {
        frame = dynamic_cast<ListFrame*> (getContentComponent());
        frame->list.columns = { "Step" }; frame->list.widths = { 560 };
        frame->list.rowCount = [this] { return app.undoDepth(); };
        frame->list.cell = [] (int row, int) { return row == 0 ? juce::String ("Last change") : juce::String (row + 1) + " changes ago"; };
        frame->list.onDouble = [this] (int row) { app.undoSteps (row + 1); refresh(); };
        frame->addButton ("Delete Undo History", [this] { app.clearUndo(); refresh(); });
        frame->list.build(); refresh();
    }
    void refresh() { frame->list.footer = "Double-click a step to go back to it"; frame->list.refresh(); }
private:
    AppState& app; ListFrame* frame = nullptr;
};

// ---------------------------------------------------------------------------------------------------------------------
/** Logic's Project Settings: icon tabs (General, Recording, Metronome, Score) over a pale pane of labelled controls. */
class ProjectSettingsPane : public juce::Component
{
public:
    ProjectSettingsPane (AppState& a, int tab) : app (a), current (tab)
    {
        setLookAndFeel (&mac);
        addPage ("General", "gearshape"); addPage ("Audio", "waveform"); addPage ("Recording", "record.circle"); addPage ("Smart Tempo", "metronome"); addPage ("MIDI", "pianokeys"); addPage ("Score", "music.note"); addPage ("Movie", "film"); addPage ("Synchronization", "arrow.triangle.2.circlepath"); addPage ("Metronome", "metronome.fill"); addPage ("Tuning", "tuningfork"); addPage ("Assets", "folder");
        // General: tempo, signature, key, length
        tempo.setRange (20, 300, 0.1); tempo.setValue (app.song.tempo, juce::dontSendNotification); tempo.setSliderStyle (juce::Slider::LinearBar); tempo.setTextValueSuffix (" bpm");
        tempo.onValueChange = [this] { app.begin(); app.song.tempo = tempo.getValue(); app.changed(); };
        bars.setRange (4, 512, 1); bars.setValue (app.song.bars, juce::dontSendNotification); bars.setSliderStyle (juce::Slider::LinearBar); bars.setTextValueSuffix (" bars");
        bars.onValueChange = [this] { app.begin(); app.song.bars = (int) bars.getValue(); app.changed(); };
        for (int k = 0; k < 12; ++k) { keyBox.addItem (Chords::noteNames[k], k + 1); }
        keyBox.setSelectedId (app.song.key + 1, juce::dontSendNotification); keyBox.onChange = [this] { app.begin(); app.song.key = keyBox.getSelectedId() - 1; app.changed(); };
        minorBox.setToggleState (app.song.minor, juce::dontSendNotification); minorBox.onClick = [this] { app.begin(); app.song.minor = minorBox.getToggleState(); app.changed(); };
        // Recording
        crossBox.setToggleState (app.song.autoCrossfade, juce::dontSendNotification); crossBox.onClick = [this] { app.begin(); app.song.autoCrossfade = crossBox.getToggleState(); app.changed(); };
        punchBox.setToggleState (app.song.punchOn, juce::dontSendNotification); punchBox.onClick = [this] { app.begin(); app.song.punchOn = punchBox.getToggleState(); app.changed(); };
        preRoll.setRange (0, 8, 0.5); preRoll.setValue (app.song.preRoll, juce::dontSendNotification); preRoll.setSliderStyle (juce::Slider::LinearBar); preRoll.setTextValueSuffix (" beats");
        preRoll.onValueChange = [this] { app.begin(); app.song.preRoll = preRoll.getValue(); app.changed(); };
        postRoll.setRange (0, 8, 0.5); postRoll.setValue (app.song.postRoll, juce::dontSendNotification); postRoll.setSliderStyle (juce::Slider::LinearBar); postRoll.setTextValueSuffix (" beats");
        postRoll.onValueChange = [this] { app.begin(); app.song.postRoll = postRoll.getValue(); app.changed(); };
        // Metronome
        clickBox.setToggleState (app.song.metronome, juce::dontSendNotification); clickBox.onClick = [this] { app.song.metronome = clickBox.getToggleState(); app.changed(); };
        countBox.setToggleState (app.song.countIn, juce::dontSendNotification); countBox.onClick = [this] { app.song.countIn = countBox.getToggleState(); app.changed(); };
        for (auto* c : std::initializer_list<juce::Component*> { &tempo, &bars, &keyBox, &minorBox, &crossBox, &punchBox, &preRoll, &postRoll, &clickBox, &countBox }) { addChildComponent (c); Theme::noFocus (*c); }
        buildExtras (); show(); setSize (1070, 430);
    }
    ~ProjectSettingsPane() override { setLookAndFeel (nullptr); }
    void resized() override
    {
        const int x = 250, w = 260;
        tempo.setBounds (x, 100, 120, 26); bars.setBounds (x, 140, 120, 26); keyBox.setBounds (x, 180, 100, 28); minorBox.setBounds (x + 110, 182, 100, 24);
        crossBox.setBounds (x, 100, 320, 22); punchBox.setBounds (x, 134, 320, 22); preRoll.setBounds (x, 170, 120, 26); postRoll.setBounds (x, 210, 120, 26);
        clickBox.setBounds (x, 100, 320, 22); countBox.setBounds (x, 134, 320, 22); juce::ignoreUnused (w);
        for (auto* e : extras) e->setBounds (getLocalBounds().withTrimmedTop (76));
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (MacUI::window());
        g.setColour (juce::Colour (0xfff7f7f8)); g.fillRect (0, 0, getWidth(), 76); g.setColour (juce::Colour (0xffd4d4d8)); g.fillRect (0, 75, getWidth(), 1);
        for (int i = 0; i < names.size(); ++i)
        {
            auto r = tabRect (i).toFloat(); const bool on = i == current;
            if (on) { g.setColour (juce::Colour (0xffe6e6e9)); g.fillRoundedRectangle (r, 8.0f); }
            const auto ink = on ? MacUI::blue() : juce::Colour (0xff5d5d62);
            Theme::drawSymbol (g, symbols[i], juce::Rectangle<float> (r.getCentreX() - 13.0f, r.getY() + 6.0f, 26.0f, 26.0f), ink, 0.3f);
            g.setColour (ink); g.setFont (Theme::font (12.5f)); g.drawText (names[i], r.toNearestInt().withTrimmedTop (38), juce::Justification::centred);
        }
        g.setColour (MacUI::text()); g.setFont (Theme::font (13.5f));
        auto lab = [&g] (const char* t, int y) { g.drawText (t, 40, y, 195, 26, juce::Justification::centredRight); };
        if (current == 0) { lab ("Tempo:", 100); lab ("Length:", 140); lab ("Key:", 181); lab ("Time signature:", 221); g.setColour (MacUI::dim()); g.drawText (juce::String (app.song.sigNum) + "/" + juce::String (app.song.sigDen) + "  (change it in the control bar)", 250, 221, 400, 26, juce::Justification::centredLeft); }
        else if (current == 2) { lab ("Overlapping audio:", 100); lab ("Pre-roll:", 170); lab ("Post-roll:", 210); }
        else if (current == 8) { lab ("Click:", 100); lab ("Count-in:", 134); }
    }
    void mouseDown (const juce::MouseEvent& e) override { for (int i = 0; i < names.size(); ++i) if (tabRect (i).contains (e.getPosition())) { current = i; show(); repaint(); } }
private:
    MacLook mac; AppState& app; int current = 0; juce::StringArray names, symbols;
    juce::Slider tempo, bars, preRoll, postRoll; OverdubCombo keyBox;
    juce::ToggleButton minorBox { "Minor" }, crossBox { "Crossfade overlapping regions automatically" }, punchBox { "Record only between the punch locators" }, clickBox { "Metronome on while playing and recording" }, countBox { "Count in one bar before recording" };
    void addPage (const juce::String& n, const juce::String& s) { names.add (n); symbols.add (s); }
    juce::OwnedArray<FormPane> extras; std::vector<int> extraIndex;
    void extra (int idx, FormPane* f) { extras.add (f); extraIndex.push_back (idx); addChildComponent (f); }
    void buildExtras()
    {
        auto tog = [] (const juce::String& t, bool on, std::function<void (bool)> fn) { auto* b = new juce::ToggleButton (t); b->setToggleState (on, juce::dontSendNotification); b->onClick = [b, fn] { fn (b->getToggleState()); }; Theme::noFocus (*b); return b; };
        auto note = [] (FormPane* f, const juce::String& t) { f->note (t); return f; };
        // Audio: what the project plays through
        { auto* f = new FormPane(); juce::String dev = "No audio device", info; if (auto* d = app.engine.deviceManager.getCurrentAudioDevice()) { dev = d->getName(); info = juce::String (d->getCurrentSampleRate() / 1000.0, 1) + " kHz, buffer " + juce::String (d->getCurrentBufferSizeSamples()) + " samples"; }
          auto* l1 = new juce::Label ({}, dev); auto* l2 = new juce::Label ({}, info); f->add ("Output device:", l1, 400, 24); f->add ("Sample rate and buffer:", l2, 400, 24); note (f, "Change the device or buffer size in Settings, Audio."); extra (1, f); }
        // Smart Tempo
        { auto* f = new FormPane(); auto* b = new juce::TextButton ("Find Tempo of Selected Region"); b->onClick = [this] { if (auto* r = app.selectedRegion()) if (r->isAudio()) { const double t = app.detectRegionTempo (r->id); if (t > 0) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Smart Tempo", "The region runs at about " + juce::String (t, 1) + " bpm."); } };
          f->add ("Analysis:", b, 230, 28); note (f, "The tempo of a loop or recording is found from its beats and folded into the 80 to 160 bpm range."); extra (3, f); }
        // MIDI
        { auto* f = new FormPane(); f->add ("Overlapping recordings:", tog ("Keep every cycle pass as a take", true, [] (bool) {}), 360, 22); note (f, "MIDI notes recorded over a cycle are kept as takes you can comp in the take folder."); extra (4, f); }
        // Score
        { auto* f = new FormPane(); auto* key = new OverdubCombo(); for (int k = 0; k < 12; ++k) key->addItem (Chords::noteNames[k], k + 1); key->setSelectedId (app.song.key + 1, juce::dontSendNotification);
          key->onChange = [this, key] { app.begin(); app.song.key = key->getSelectedId() - 1; app.changed(); }; f->add ("Key:", key, 110, 28); f->add ("", tog ("Minor", app.song.minor, [this] (bool v) { app.begin(); app.song.minor = v; app.changed(); }), 120, 22);
          note (f, "Key signature and clef are taken from the project key and the pitch range of each part."); extra (5, f); }
        // Movie
        { auto* f = new FormPane(); auto* b = new juce::TextButton ("Open Movie..."); b->onClick = [this] { if (app.onMenuCommand) app.onMenuCommand (9600); }; f->add ("Picture:", b, 140, 28); note (f, "The picture follows the transport; the View menu nudges it earlier or later."); extra (6, f); }
        // Synchronization
        { auto* f = new FormPane(); f->add ("MIDI clock:", tog ("Send MIDI clock, start and stop", app.song.clockOn, [this] (bool v) { app.song.clockOn = v; app.changed(); }), 380, 22);
          f->add ("MIDI time code:", tog ("Send MTC", app.song.mtcOn, [this] (bool v) { app.song.mtcOn = v; app.changed(); }), 380, 22);
          auto* dev = new OverdubCombo(); auto list = juce::MidiOutput::getAvailableDevices(); dev->addItem ("None", 1); for (int i = 0; i < list.size(); ++i) { dev->addItem (list[i].name, i + 2); if (list[i].identifier == app.song.clockDevice) dev->setSelectedId (i + 2, juce::dontSendNotification); }
          if (dev->getSelectedId() == 0) dev->setSelectedId (1, juce::dontSendNotification); dev->onChange = [this, dev, list] { const int id = dev->getSelectedId(); app.song.clockDevice = id <= 1 ? juce::String() : list[id - 2].identifier; app.changed(); }; f->add ("Send to:", dev, 260, 28); extra (7, f); }
        // Tuning
        { auto* f = new FormPane(); auto* l = new juce::Label ({}, "A = 440 Hz, equal temperament"); f->add ("Tuning:", l, 300, 24); note (f, "Instruments play in equal temperament at concert pitch; the Tuner window checks a live input against it."); extra (9, f); }
        // Assets
        { auto* f = new FormPane(); auto* l = new juce::Label ({}, app.projectFile.existsAsFile() ? app.projectFile.getParentDirectory().getFullPathName() : "Not saved yet"); f->add ("Project folder:", l, 560, 24);
          int n = 0; for (auto& t : app.song.tracks) for (auto& r : t.regions) if (r.isAudio()) ++n; auto* c = new juce::Label ({}, juce::String (n) + " audio regions"); f->add ("Audio in use:", c, 300, 24); note (f, "Recordings are kept in the app's Recordings folder until the project is saved."); extra (10, f); }
    }
    juce::Rectangle<int> tabRect (int i) const { const int w = 96; const int total = names.size() * w; return { (getWidth() - total) / 2 + i * w, 6, w, 64 }; }
    void show()
    {
        tempo.setVisible (current == 0); bars.setVisible (current == 0); keyBox.setVisible (current == 0); minorBox.setVisible (current == 0);
        crossBox.setVisible (current == 2); punchBox.setVisible (current == 2); preRoll.setVisible (current == 2); postRoll.setVisible (current == 2);
        clickBox.setVisible (current == 8); countBox.setVisible (current == 8);
        for (int i = 0; i < extras.size(); ++i) extras[i]->setVisible (extraIndex[i] == current);
    }
};

inline void showProjectSettings (AppState& app, int tab = 0)
{
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new ProjectSettingsPane (app, tab));
    o.dialogTitle = "Project Settings"; o.dialogBackgroundColour = MacUI::window(); o.useNativeTitleBar = true; o.resizable = false;
    o.launchAsync();
}
