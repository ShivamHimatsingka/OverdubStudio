#pragma once
#include "App.h"

/** A browser for loops and samples: every audio file in the system's Apple Loops folder, in a Loops folder in the user's Music folder and in any folder added with "Add Folder".
    Type to filter, click a loop to hear it, and double-click (or press Add) to put it on the selected audio track at the playhead, following the song's tempo. */
class LoopBrowser : public juce::DocumentWindow
{
public:
    /** What a loop's file name says about it: a tempo (\"Funk Beat 96\", \"Loop 120 bpm\") and a key (\"Bass Am\", \"Pad F#m\", \"Keys C major\"). Zero and -1 when it says nothing. */
    struct Info { int bpm = 0; int keyPc = -1; bool minor = false; };
    static Info parseInfo (const juce::String& name)
    {
        Info info; const auto toks = juce::StringArray::fromTokens (name.replaceCharacters ("_-.()[]", "       "), " ", "");
        for (int i = 0; i < toks.size(); ++i)
        {
            const auto t = toks[i].trim(); if (t.isEmpty()) continue;
            if (info.bpm == 0 && t.containsOnly ("0123456789") && t.length() >= 2 && t.length() <= 3 && t.getIntValue() >= 60 && t.getIntValue() <= 220)
            {
                const bool unitNext = i + 1 < toks.size() && toks[i + 1].equalsIgnoreCase ("bpm");
                if (unitNext || i > 0) info.bpm = t.getIntValue();                       // a bare number counts when it is not the first word ("808 Kick" is not a tempo)
            }
            else if (t.endsWithIgnoreCase ("bpm") && t.dropLastCharacters (3).containsOnly ("0123456789") && t.length() > 3) info.bpm = t.dropLastCharacters (3).getIntValue();
            if (info.keyPc < 0)
            {
                auto u = t; const auto c = u[0];
                if (c >= 'A' && c <= 'G')
                {
                    static const int base[7] = { 9, 11, 0, 2, 4, 5, 7 }; int pc = base[c - 'A']; int k = 1;
                    if (u[k] == '#') { ++pc; ++k; } else if (u[k] == 'b' && u.length() > 1) { --pc; ++k; }
                    const auto rest = u.substring (k).toLowerCase();
                    const bool nextMinor = i + 1 < toks.size() && (toks[i + 1].equalsIgnoreCase ("minor") || toks[i + 1].equalsIgnoreCase ("min")), nextMajor = i + 1 < toks.size() && (toks[i + 1].equalsIgnoreCase ("major") || toks[i + 1].equalsIgnoreCase ("maj"));
                    if (rest == "m" || rest == "min" || rest == "minor" || (rest.isEmpty() && nextMinor)) { info.keyPc = (pc % 12 + 12) % 12; info.minor = true; }
                    else if (rest == "maj" || rest == "major" || (rest.isEmpty() && nextMajor)) { info.keyPc = (pc % 12 + 12) % 12; info.minor = false; }
                    else if (rest.isEmpty() && k > 1 && i > 0) { info.keyPc = (pc % 12 + 12) % 12; info.minor = false; }                     // "Bass F#" after other words
                }
            }
        }
        return info;
    }
    /** Whether a loop fits: tempo within tolerance of wanted (0 = any; half and double speed count) and the key (-1 = any; the relative major or minor counts). */
    static bool fits (const Info& i, int wantBpm, double tolerance, int wantKey)
    {
        if (wantBpm > 0)
        {
            if (i.bpm == 0) return false;
            bool ok = false; for (double f : { 0.5, 1.0, 2.0 }) if (std::abs (i.bpm * f - wantBpm) <= wantBpm * tolerance) ok = true;
            if (! ok) return false;
        }
        if (wantKey >= 0)
        {
            if (i.keyPc < 0) return false;
            const int rel = i.minor ? (i.keyPc + 3) % 12 : i.keyPc;               // compare as major keys: A minor and C major share their notes
            const int wantRel = wantKey; if (rel != wantRel && i.keyPc != wantKey) return false;
        }
        return true;
    }
    LoopBrowser (AppState& a, std::function<void()> onClosed) : DocumentWindow ("Loops", Theme::bg, DocumentWindow::closeButton | DocumentWindow::minimiseButton), closed (std::move (onClosed))
    {
        setUsingNativeTitleBar (true);
        panel = new Panel (a); setContentOwned (panel, true);
        setResizable (true, false); setResizeLimits (420, 360, 1400, 1000);
        centreWithSize (560, 620); setVisible (true);
    }
    ~LoopBrowser() override { clearContentComponent(); }
    void closeButtonPressed() override { if (closed) closed(); }

    /** All audio files below the folders, newest rules aside: sorted by name. Public so it can be tested. */
    static std::vector<juce::File> scan (const juce::Array<juce::File>& roots, const std::function<bool()>& cancel = nullptr)
    {
        std::vector<juce::File> out;
        for (auto& root : roots)
        {
            if (! root.isDirectory()) continue;
            for (auto& e : juce::RangedDirectoryIterator (root, true, "*.caf;*.wav;*.aif;*.aiff;*.mp3;*.m4a;*.flac", juce::File::findFiles))
            {
                if (cancel && cancel()) return out;
                out.push_back (e.getFile());
            }
        }
        std::sort (out.begin(), out.end(), [] (const juce::File& a, const juce::File& b) { return a.getFileName().compareNatural (b.getFileName()) < 0; });
        return out;
    }
    static juce::Array<juce::File> defaultRoots()
    {
        juce::Array<juce::File> r;
        r.add (juce::File ("/Library/Audio/Apple Loops"));
        r.add (juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Overdub Loops"));
        r.add (juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Audio Music Apps/Apple Loops"));
        return r;
    }
    /** Puts a loop on the selected audio track (or a new one) at the playhead and lets it follow the song's tempo. Returns the region's id, or 0. */
    static int addToProject (AppState& app, const juce::File& f)
    {
        int trackId = 0;
        if (auto* t = app.selectedTrack(); t != nullptr && t->kind == Track::Audio) trackId = t->id;
        if (trackId == 0) { const int keep = app.selTrack; trackId = app.addTrackOfKind (Track::Audio, f.getFileNameWithoutExtension().substring (0, 24)); (void) keep; }
        if (! app.importAudio (f, trackId, app.position())) return 0;
        auto* t = app.song.track (trackId);
        if (t == nullptr || t->regions.empty()) return 0;
        const int rid = t->regions.back().id;
        const double bpm = app.detectRegionTempo (rid);
        if (bpm >= 40.0 && bpm <= 240.0)
        {
            double b = bpm; while (b > app.song.tempo * 1.5) b *= 0.5; while (b < app.song.tempo / 1.5) b *= 2.0;
            app.setRegionFlex (rid, true, b);
        }
        return rid;
    }

private:
    struct Panel : juce::Component, private juce::ListBoxModel, private juce::TextEditor::Listener, private juce::Thread, private juce::AsyncUpdater, private juce::Timer
    {
        explicit Panel (AppState& a) : juce::Thread ("loop scan"), app (a)
        {
            roots = defaultRoots();
            for (auto& f : app.loopFolders) roots.add (juce::File (f));
            search.setTextToShowWhenEmpty ("Search loops and samples", Theme::faint); search.addListener (this);
            search.setFont (Theme::font (14.0f)); search.setColour (juce::TextEditor::backgroundColourId, juce::Colours::white.withAlpha (0.08f)); search.setColour (juce::TextEditor::textColourId, Theme::text);
            search.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack); search.setIndents (10, 6);
            addAndMakeVisible (search);
            for (auto* b : { &addFolder, &addBtn, &stopBtn }) { addAndMakeVisible (*b); b->setWantsKeyboardFocus (false); }
            addAndMakeVisible (tempoBox); addAndMakeVisible (keyBox);
            tempoBox.addItem ("Any Tempo", 1); tempoBox.addItem ("Match the Song Tempo (+-10%)", 2); tempoBox.setSelectedId (1, juce::dontSendNotification);
            keyBox.addItem ("Any Key", 1); { static const char* const nm[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" }; for (int k = 0; k < 12; ++k) keyBox.addItem ("Key of " + juce::String (nm[k]) + " major / " + juce::String (nm[(k + 9) % 12]) + " minor", k + 2); }
            keyBox.addItem ("Match the Song Key", 20); keyBox.setSelectedId (1, juce::dontSendNotification);
            tempoBox.onChange = [this] { refilter(); }; keyBox.onChange = [this] { refilter(); };
            Theme::noFocus (tempoBox); Theme::noFocus (keyBox);
            addFolder.onClick = [this] { chooseFolder(); };
            addBtn.onClick = [this] { addSelected(); };
            stopBtn.onClick = [this] { stopPreview(); };
            list.setModel (this); list.setRowHeight (28); list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack); addAndMakeVisible (list);
            formats.registerBasicFormats();
            deviceManager = &app.engine.deviceManager; player.setSource (&transport); deviceManager->addAudioCallback (&player);
            startThread (juce::Thread::Priority::low); startTimerHz (4);
            setSize (560, 620);
        }
        ~Panel() override { stopThread (3000); stopTimer(); stopPreview(); deviceManager->removeAudioCallback (&player); player.setSource (nullptr); }
        void paint (juce::Graphics& g) override { g.fillAll (Theme::bg); g.setColour (Theme::dim); g.setFont (Theme::font (11.0f)); g.drawText (status, getLocalBounds().removeFromBottom (22).reduced (12, 0), juce::Justification::centredLeft); }
        void resized() override
        {
            auto r = getLocalBounds().reduced (10); search.setBounds (r.removeFromTop (32)); r.removeFromTop (6);
            { auto row = r.removeFromTop (26); tempoBox.setBounds (row.removeFromLeft (row.getWidth() / 2 - 3)); row.removeFromLeft (6); keyBox.setBounds (row); } r.removeFromTop (6);
            auto bot = r.removeFromBottom (54); auto btns = bot.removeFromTop (30);
            addBtn.setBounds (btns.removeFromLeft (150)); btns.removeFromLeft (8); stopBtn.setBounds (btns.removeFromLeft (80)); addFolder.setBounds (btns.removeFromRight (120));
            list.setBounds (r);
        }
        void run() override
        {
            auto found = scan (roots, [this] { return threadShouldExit(); });
            std::vector<Info> infos; infos.reserve (found.size()); for (auto& f : found) infos.push_back (parseInfo (f.getFileNameWithoutExtension()));
            { const juce::ScopedLock sl (lock); all = std::move (found); allInfo = std::move (infos); scanned = true; }
            triggerAsyncUpdate();
        }
        void handleAsyncUpdate() override { refilter(); }
        void timerCallback() override { if (previewing && ! transport.isPlaying()) { previewing = false; repaint(); } }
        void textEditorTextChanged (juce::TextEditor&) override { refilter(); }
        int getNumRows() override { return (int) shown.size(); }
        void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
        {
            if (row < 0 || row >= (int) shown.size()) return;
            const auto& f = shown[(size_t) row];
            if (selected) { g.setColour (Theme::accent); g.fillRoundedRectangle (2.0f, 1.0f, (float) w - 4.0f, (float) h - 2.0f, 6.0f); }
            g.setColour (selected ? juce::Colours::white : Theme::text); g.setFont (Theme::font (13.5f, true));
            g.drawText (f.getFileNameWithoutExtension(), 10, 0, w - 160, h, juce::Justification::centredLeft, true);
            g.setColour (selected ? juce::Colours::white.withAlpha (0.8f) : Theme::dim); g.setFont (Theme::font (11.0f));
            { juce::String extra; { const juce::ScopedLock sl (lock); const size_t ix = (size_t) (std::find (all.begin(), all.end(), f) - all.begin()); if (ix < allInfo.size()) { auto& inf = allInfo[ix]; if (inf.bpm > 0) extra << inf.bpm << " bpm  "; if (inf.keyPc >= 0) { static const char* const nm[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" }; extra << nm[inf.keyPc] << (inf.minor ? "m  " : "  "); } } }
              g.drawText (extra + f.getParentDirectory().getFileName(), w - 260, 0, 250, h, juce::Justification::centredRight, true); }
        }
        void selectedRowsChanged (int row) override { if (row >= 0 && row < (int) shown.size()) preview (shown[(size_t) row]); }
        void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override { if (row >= 0 && row < (int) shown.size()) add (shown[(size_t) row]); }
        void returnKeyPressed (int row) override { if (row >= 0 && row < (int) shown.size()) add (shown[(size_t) row]); }
        void refilter()
        {
            const auto words = juce::StringArray::fromTokens (search.getText().toLowerCase().trim(), " ", "");
            std::vector<juce::File> snap; std::vector<Info> infos; { const juce::ScopedLock sl (lock); snap = all; infos = allInfo; }
            shown.clear();
            const int wantBpm = tempoBox.getSelectedId() == 2 ? juce::roundToInt (app.song.tempo) : 0;
            const int kid = keyBox.getSelectedId(); const int wantKey = kid == 20 ? (app.song.minor ? (app.song.key + 3) % 12 : app.song.key) : kid >= 2 ? kid - 2 : -1;
            for (size_t fi = 0; fi < snap.size(); ++fi)
            {
                auto& f = snap[fi]; if (fi < infos.size() && ! fits (infos[fi], wantBpm, 0.10, wantKey)) continue;
                const auto hay = (f.getFileName() + " " + f.getParentDirectory().getFileName() + " " + f.getParentDirectory().getParentDirectory().getFileName()).toLowerCase();
                bool ok = true; for (auto& w : words) if (! hay.contains (w)) { ok = false; break; }
                if (ok) shown.push_back (f);
            }
            status = scanned ? juce::String ((int) shown.size()) + " of " + juce::String ((int) snap.size()) + " loops" : "Looking for loops...";
            list.updateContent(); list.repaint(); repaint();
        }
        void preview (const juce::File& f)
        {
            stopPreview();
            if (auto* rd = formats.createReaderFor (f)) { reader.reset (new juce::AudioFormatReaderSource (rd, true)); transport.setSource (reader.get(), 0, nullptr, rd->sampleRate); transport.setGain (0.8f); transport.start(); previewing = true; }
        }
        void stopPreview() { transport.stop(); transport.setSource (nullptr); reader.reset(); previewing = false; }
        void addSelected() { const int r = list.getSelectedRow(); if (r >= 0 && r < (int) shown.size()) add (shown[(size_t) r]); }
        void add (const juce::File& f)
        {
            stopPreview();
            if (addToProject (app, f) == 0) AppState::showError ("Could not add the loop", f.getFullPathName());
        }
        void chooseFolder()
        {
            chooser = std::make_shared<juce::FileChooser> ("Choose a folder of loops", juce::File::getSpecialLocation (juce::File::userMusicDirectory));
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this] (const juce::FileChooser& c)
            {
                auto d = c.getResult(); if (! d.isDirectory()) return;
                roots.addIfNotAlreadyThere (d); app.addLoopFolder (d);
                stopThread (3000); startThread (juce::Thread::Priority::low);
            });
        }
        AppState& app; juce::Array<juce::File> roots; juce::TextEditor search; juce::ListBox list;
        juce::TextButton addFolder { "Add Folder..." }, addBtn { "Add to Project" }, stopBtn { "Stop" };
        std::vector<juce::File> all, shown; std::vector<Info> allInfo; OverdubCombo tempoBox, keyBox; juce::CriticalSection lock; bool scanned = false; juce::String status;
        juce::AudioFormatManager formats; juce::AudioDeviceManager* deviceManager = nullptr; juce::AudioSourcePlayer player; juce::AudioTransportSource transport;
        std::unique_ptr<juce::AudioFormatReaderSource> reader; bool previewing = false; std::shared_ptr<juce::FileChooser> chooser;
    };
    Panel* panel = nullptr; std::function<void()> closed;
};
