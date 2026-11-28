#pragma once
#include "Dialogs.h"
#include <juce_video/juce_video.h>

// The bounce dialog and job, floating windows, preferences and the key command list.

namespace KeyCommands
{
    /** Set by the key command list: called with the shortcut of a row that was clicked, so it can be moved. */
    inline std::function<void (const juce::KeyPress&)> pickHandler;
    inline juce::KeyPress parseFirst (juce::String keys)
    {
        keys = keys.upToFirstOccurrenceOf ("   ", false, false).trim();
        keys = keys.replace ("Cmd+", "command + ").replace ("Ctrl+", "ctrl + ").replace ("Option+", "alt + ").replace ("Shift+", "shift + ");
        if (keys == "Space") keys = "spacebar"; else if (keys.endsWith ("Return")) keys = keys.replace ("Return", "return"); else if (keys.endsWith ("Delete")) keys = keys.replace ("Delete", "backspace");
        else if (keys.endsWith ("Left") || keys.endsWith ("Right") || keys.endsWith ("Up") || keys.endsWith ("Down")) keys = keys.replace ("Left", "cursor left").replace ("Right", "cursor right").replace ("Up", "cursor up").replace ("Down", "cursor down");
        return juce::KeyPress::createFromDescription (keys);
    }
    struct Entry { const char* keys; const char* what; };
    inline const Entry list[] = {
        { "", "TRANSPORT" },
        { "Space", "Play or stop" }, { "Return", "Go to the beginning" }, { "R", "Record on the selected track" },
        { "C", "Cycle on or off" }, { "K", "Metronome on or off" }, { "Shift+K", "Count-in on or off" },
        { ",   .", "Back or forward one bar" }, { "Shift+,   Shift+.", "Back or forward eight bars" }, { "Cmd+U", "Set the cycle to the selected region" },
        { "", "WINDOWS AND VIEWS" },
        { "X", "Mixer" }, { "P", "Piano roll" }, { "E", "Editor pane" }, { "I", "Inspector" }, { "Y", "Library" }, { "A", "Automation" },
        { "Cmd+2", "Mixer in its own window" }, { "Cmd+4", "Piano roll in its own window" }, { "V", "Show or hide all plug-in windows" },
        { "Z", "Zoom to fit the song" }, { "Cmd+Left   Cmd+Right", "Zoom out or in" }, { "Cmd+K", "Musical typing (play notes from the keyboard)" },
        { "Option+K", "Show this list" }, { "Cmd+,", "Settings" },
        { "", "TRACKS" },
        { "Option+Cmd+N", "New track..." }, { "Option+Cmd+S", "New software instrument track" }, { "Option+Cmd+A", "New audio track" },
        { "Cmd+D", "Duplicate the selected track" }, { "Cmd+Delete", "Delete the selected track" },
        { "M", "Mute the selected track" }, { "S", "Solo the selected track" }, { "Up   Down", "Select the track above or below" },
        { "", "REGIONS" },
        { "Cmd+T", "Split at the playhead" }, { "Cmd+R", "Repeat" }, { "Cmd+J", "Join with the next region" }, { "L", "Loop on or off" },
        { "Ctrl+M", "Mute on or off" }, { "Cmd+C   Cmd+V", "Copy, paste at the playhead" }, { "Option+Left   Option+Right", "Nudge by the snap value" },
        { "Delete", "Delete the selection" },
        { "", "PIANO ROLL" },
        { "Cmd+A", "Select all notes" }, { "Option+Up   Option+Down", "Transpose a semitone" }, { "Shift+Option+Up   Shift+Option+Down", "Transpose an octave" },
        { "Option+Left   Option+Right", "Nudge by the grid" }, { "Q", "Quantize" }, { "T", "Switch between pointer and pencil" },
        { "Cmd+C   Cmd+V", "Copy notes, paste at the playhead" }, { "Cmd-click   or   double-click", "Add a note" }, { "Option-drag", "Copy the dragged notes" },
        { "", "SCREEN READER AND KEYBOARD NAVIGATION" },
        { "Ctrl+Option+S", "Speak the status (position, tempo, key, selection)" }, { "Ctrl+Right   Ctrl+Left", "Next or previous region on the selected track" },
        { "Ctrl+.   Ctrl+,", "Next or previous note (read aloud)" },
        { "", "PROJECT" },
        { "Cmd+N   Cmd+O", "New project, open project" }, { "Cmd+S   Shift+Cmd+S", "Save, save as" }, { "Cmd+Z   Shift+Cmd+Z", "Undo, redo" },
        { "Cmd+B", "Bounce to an audio file" },
        { "", "MUSICAL TYPING (when switched on)" },
        { "A W S E D F T G Y H U J K O L P ;", "Play notes" }, { "Z   X", "Octave down or up" } };

    class Panel : public juce::Component
    {
    public:
        void mouseDown (const juce::MouseEvent& e) override
        {
            const int row = (e.y - 10) / 21;
            if (row < 0 || row >= (int) (sizeof (list) / sizeof (list[0])) || list[row].keys[0] == 0 || ! pickHandler) return;
            const auto k = parseFirst (list[row].keys);
            if (k.isValid()) pickHandler (k);
        }
        Panel() { setSize (560, (int) (sizeof (list) / sizeof (list[0])) * 21 + 20); }
        void paint (juce::Graphics& g) override
        {
            g.fillAll (Theme::panel);
            int y = 10;
            for (auto& e : list)
            {
                if (e.keys[0] == 0)
                {
                    g.setColour (Theme::accent); g.setFont (Theme::font (10.5f, true));
                    g.drawText (e.what, 16, y + 4, getWidth() - 32, 17, juce::Justification::centredLeft);
                }
                else
                {
                    g.setColour (Theme::text); g.setFont (Theme::mono (11.5f, true));
                    g.drawText (e.keys, 16, y, 250, 21, juce::Justification::centredLeft);
                    g.setColour (Theme::dim); g.setFont (Theme::font (12.0f));
                    g.drawText (e.what, 270, y, getWidth() - 286, 21, juce::Justification::centredLeft);
                }
                y += 21;
            }
        }
    };
}

/** A picture window that follows the transport: it plays, stops and jumps with the song (the movie's own sound is switched off,
    because the mix is what is heard). The offset moves the picture earlier or later against the music. */
class VideoWindow : public juce::DocumentWindow, private juce::Timer
{
public:
    VideoWindow (AppState& a, std::function<void()> closed) : DocumentWindow ("Video", Theme::bg, DocumentWindow::allButtons), app (a), onClose (std::move (closed))
    {
        setUsingNativeTitleBar (true);
        setContentNonOwned (&video, false);
        video.setSize (640, 360);
        setResizable (true, true);
        centreWithSize (640, 360 + 28);
        startTimerHz (30);
    }
    ~VideoWindow() override { stopTimer(); video.stop(); }
    /** Starts loading; `done` is told whether it worked. */
    void open (const juce::File& f, std::function<void (bool)> done)
    {
        loaded = false;
        video.loadAsync (juce::URL (f), [this, done] (const juce::URL&, juce::Result r)
        {
            loaded = r.wasOk();
            if (loaded) { video.setAudioVolume (0.0f); setVisible (true); }
            if (done) done (loaded);
        });
    }
    bool isLoaded() const { return loaded; }
    double offsetSec = 0.0;
    double playPosition() const { return video.getPlayPosition(); }
    /** The movie position that goes with a song position in beats. */
    double secondsFor (double beat) const { return juce::jmax (0.0, app.song.map().secondsAtBeat (beat) + offsetSec); }
    void syncNow()
    {
        if (! loaded) return;
        const double want = secondsFor (app.position());
        if (app.isPlaying())
        {
            if (! video.isPlaying()) { video.setPlayPosition (want); video.play(); }
            else if (std::abs (video.getPlayPosition() - want) > 0.25) video.setPlayPosition (want);          // drift or a jump in the song
        }
        else
        {
            if (video.isPlaying()) video.stop();
            if (std::abs (video.getPlayPosition() - want) > 0.04) video.setPlayPosition (want);
        }
    }
    void closeButtonPressed() override { if (onClose) onClose(); }
private:
    AppState& app;
    juce::VideoComponent video { false };
    std::function<void()> onClose;
    bool loaded = false;
    void timerCallback() override { syncNow(); }
};

/** A window that holds one of the panes (mixer, piano roll) on its own. */
class FloatingWindow : public juce::DocumentWindow
{
public:
    FloatingWindow (const juce::String& title, juce::Component* content, int w, int h, std::function<void()> closed)
        : DocumentWindow (title, Theme::bg, DocumentWindow::allButtons), onClose (std::move (closed))
    {
        setUsingNativeTitleBar (true);
        content->setSize (w, h);
        setContentOwned (content, true);
        setResizable (true, false);
        setResizeLimits (480, 300, 10000, 10000);
        centreWithSize (w, h);
        setVisible (true);
    }
    void closeButtonPressed() override { if (onClose) onClose(); }
private:
    std::function<void()> onClose;
};

// ============================================================================
class ExportDialog : public juce::Component
{
public:
    std::function<void (ExportOptions)> onBounce;
    std::function<void()> onCancel;

    explicit ExportDialog (AppState& a) : app (a)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &format, &bits, &rate, &range, &tail, &normalise, &stems, &loud, &dither, &bwfBox, &admBox, &stemName, &cancel, &bounce }) addAndMakeVisible (c);
        format.setTitle ("File format"); bits.setTitle ("Resolution"); rate.setTitle ("Sample rate"); range.setTitle ("Range"); tail.setTitle ("Tail after the end, in seconds"); normalise.setTitle ("Normalize");
        stems.setTitle ("Also write one file per track"); loud.setTitle ("Loudness target"); dither.setTitle ("Dither"); bwfBox.setTitle ("Broadcast WAV"); admBox.setTitle ("ADM description"); stemName.setTitle ("Stem file names");
        cancel.setTitle ("Cancel"); bounce.setTitle ("Bounce");
        format.addItem ("WAV", 1); format.addItem ("AIFF", 2); format.addItem ("FLAC (lossless, smaller)", 3);
       #if JUCE_MAC
        format.addItem ("AAC (.m4a, 256 kbps)", 4);
       #endif
        if (AppState::mp3Available()) format.addItem ("MP3 (256 kbps, uses LAME or ffmpeg)", 5);
        format.setSelectedId (1, juce::dontSendNotification);
        format.onChange = [this] { fillBits(); };
        fillBits();
        loud.addItem ("Off", 1); loud.addItem ("-14 LUFS (streaming)", 2); loud.addItem ("-16 LUFS (podcast)", 3); loud.addItem ("-23 LUFS (EBU R128 broadcast)", 4); loud.addItem ("-24 LUFS (ATSC A/85)", 5);
        loud.setSelectedId (1, juce::dontSendNotification);
        dither.setToggleState (true, juce::dontSendNotification);
        stemName.setText ("{project} - {track}"); stemName.setTooltip ("{project}, {track} and {index} are replaced");
        const double project = app.engine.getSampleRate();
        rate.addItem ("Project rate (" + juce::String (project / 1000.0, 1) + " kHz)", 1);
        rate.addItem ("44.1 kHz", 2); rate.addItem ("48 kHz", 3); rate.addItem ("88.2 kHz", 4); rate.addItem ("96 kHz", 5);
        rate.setSelectedId (1, juce::dontSendNotification);
        const bool cycle = app.song.cycleOn && app.song.cycleEnd > app.song.cycleStart;
        range.addItem ("Whole song", 1);
        range.addItem ("Cycle range (bars " + juce::String (app.song.cycleStart / app.song.barBeats() + 1.0, 0) + " to " + juce::String (app.song.cycleEnd / app.song.barBeats(), 0) + ")", 2);
        range.setItemEnabled (2, cycle);
        range.setSelectedId (cycle ? 2 : 1, juce::dontSendNotification);
        range.onChange = [this] { repaint(); };
        tail.setSliderStyle (juce::Slider::LinearBar); tail.setRange (0.0, 10.0, 0.5); tail.setValue (2.5); tail.setTextValueSuffix (" s");
        tail.setColour (juce::Slider::trackColourId, juce::Colour (0xff2f4f7d));
        tail.onValueChange = [this] { repaint(); };
        bounce.setColour (juce::TextButton::buttonColourId, Theme::accent.darker (0.1f));
        cancel.onClick = [this] { if (onCancel) onCancel(); };
        bounce.onClick = [this] { confirm(); };
    }

    ExportOptions options() const
    {
        ExportOptions o;
        o.format = format.getSelectedId() - 1;
        o.bits = bits.getSelectedId();
        static const double rates[5] = { 0, 44100, 48000, 88200, 96000 };
        o.rate = rates[juce::jlimit (0, 4, rate.getSelectedId() - 1)];
        o.wholeSong = range.getSelectedId() == 1;
        o.tail = tail.getValue();
        o.normalise = normalise.getToggleState(); o.stems = stems.getToggleState();
        static const double targets[5] = { 0, -14, -16, -23, -24 };
        o.useTarget = loud.getSelectedId() > 1; o.targetLufs = targets[juce::jlimit (0, 4, loud.getSelectedId() - 1)];
        o.ceilingDb = o.targetLufs <= -23 ? -1.0 : -1.0; o.dither = dither.getToggleState(); o.bwf = bwfBox.getToggleState(); o.adm = admBox.getToggleState(); if (stemName.getText().trim().isNotEmpty()) o.stemTemplate = stemName.getText().trim();
        return o;
    }
    void confirm() { if (onBounce) onBounce (options()); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (26, 0);
        r.removeFromTop (58);
        auto bottom = r.removeFromBottom (60).reduced (0, 14);
        bounce.setBounds (bottom.removeFromRight (110)); bottom.removeFromRight (10);
        cancel.setBounds (bottom.removeFromRight (96));
        auto row = [&r] () { auto x = r.removeFromTop (26); r.removeFromTop (10); return x.withTrimmedLeft (150); };
        format.setBounds (row()); bits.setBounds (row()); rate.setBounds (row()); range.setBounds (row()); tail.setBounds (row().withWidth (150));
        normalise.setBounds (row()); stems.setBounds (row()); loud.setBounds (row()); dither.setBounds (row()); bwfBox.setBounds (row()); admBox.setBounds (row()); stemName.setBounds (row());
        infoRect = r;
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (juce::Colour (0xff24262c)); g.fillRoundedRectangle (getLocalBounds().toFloat(), 10.0f);
        g.setColour (Theme::text); g.setFont (Theme::font (14.0f, true));
        g.drawText ("Bounce to Audio File", 0, 0, getWidth(), 50, juce::Justification::centred);
        g.setColour (Theme::line); g.fillRect (0, 49, getWidth(), 1);
        g.setFont (Theme::font (12.0f));
        const char* const labels[12] = { "File format:", "Resolution:", "Sample rate:", "Range:", "Tail after the end:", "Level:", "Tracks:", "Loudness target:", "Dither:", "Broadcast:", "ADM:", "Stem names:" };
        for (int i = 0; i < 12; ++i) { g.setColour (Theme::dim); g.drawText (labels[i], 26, 58 + i * 36, 140, 26, juce::Justification::centredRight); }
        double from = 0, to = 0;
        app.bounceRange (from, to, range.getSelectedId() == 1);
        const double seconds = (to - from) * 60.0 / app.song.tempo + tail.getValue();
        g.setColour (Theme::dim); g.setFont (Theme::font (11.5f));
        g.drawFittedText ("Length " + juce::String ((int) seconds / 60) + ":" + juce::String ((int) seconds % 60).paddedLeft ('0', 2)
                          + ".  The bounce is rendered faster than real time, with every track, bus and effect, through the main output's effects and fader.",
                          infoRect.reduced (0, 4), juce::Justification::centredLeft, 3);
    }

private:
    AppState& app;
    juce::ToggleButton admBox { "Add a stereo ADM description (axml + chna), WAV only" };
    juce::TextEditor stemName;
    juce::ToggleButton bwfBox { "Broadcast WAV (adds date, description and start time)" };
    juce::ComboBox format, bits, rate, range, loud;
    juce::ToggleButton dither { "TPDF dither when writing 16 or 24 bit" };
    juce::Slider tail;
    juce::ToggleButton normalise { "Normalize (raise the loudest peak to -0.1 dB)" }, stems { "Also write one file per track (stems)" };
    juce::TextButton cancel { "Cancel" }, bounce { "Bounce..." };
    juce::Rectangle<int> infoRect;

    void fillBits()
    {
        const int was = bits.getSelectedId();
        bits.clear (juce::dontSendNotification);
        bits.addItem ("16 bit", 16); bits.addItem ("24 bit", 24);
        if (format.getSelectedId() == 1) bits.addItem ("32 bit float", 32);
        bits.setSelectedId (was == 16 || was == 24 || (was == 32 && format.getSelectedId() == 1) ? was : 24, juce::dontSendNotification);
    }
};

/** Renders the song to a file on a background thread, with a progress window. */
class BounceJob : public juce::ThreadWithProgressWindow
{
public:
    BounceJob (AppState& a, juce::File f, ExportOptions o)
        : juce::ThreadWithProgressWindow ("Bouncing to " + f.getFileName(), true, true), app (a), file (std::move (f)), options (o)
    {
        app.beginBounce (options, from, to);
    }
    void run() override
    {
        ok = app.exportTo (file, options, from, to, [this] (double p) { setProgress (p); return ! threadShouldExit(); });
    }
    void threadComplete (bool cancelled) override
    {
        app.endBounce (from);
        if (ok) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Bounce finished",
                                                        "Saved " + file.getFullPathName() + (options.stems ? "\n\nThe stems are in the same folder." : ""));
        else if (! cancelled) AppState::showError ("Bounce failed", "The file could not be written.");
        delete this;
    }

private:
    AppState& app; juce::File file; ExportOptions options;
    double from = 0, to = 0; bool ok = false;
};

/** Copies the project's audio into its own folder, with a progress window. */
class CollectJob : public juce::ThreadWithProgressWindow
{
public:
    CollectJob (AppState& a, std::vector<std::pair<juce::File, juce::File>> p)
        : juce::ThreadWithProgressWindow ("Collecting audio files", true, true), app (a), plan (std::move (p)) {}
    void run() override { copied = ProjectTools::copyPlan (plan, [this] (double p) { setProgress (p); return ! threadShouldExit(); }); }
    void threadComplete (bool) override
    {
        std::vector<std::pair<juce::File, juce::File>> done;
        for (auto& p : plan) if (p.second.existsAsFile()) done.push_back (p);
        if (! done.empty()) app.finishCollect (done);
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Media collected", juce::String (copied) + " audio files are now inside the project folder.");
        delete this;
    }
private:
    AppState& app; std::vector<std::pair<juce::File, juce::File>> plan; int copied = 0;
};

/** Writes the project and all its audio into one zip file. */
class ArchiveJob : public juce::ThreadWithProgressWindow
{
public:
    ArchiveJob (Song s, juce::String n, juce::File z) : juce::ThreadWithProgressWindow ("Archiving project", true, true), song (std::move (s)), name (std::move (n)), zip (std::move (z)) {}
    void run() override { ok = ProjectTools::writeArchive (song, name, zip, [this] (double p) { setProgress (p); return ! threadShouldExit(); }); }
    void threadComplete (bool cancelled) override
    {
        if (ok) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Archive saved", zip.getFullPathName());
        else if (! cancelled) AppState::showError ("Archive failed", "The archive could not be written.");
        delete this;
    }
private:
    Song song; juce::String name; juce::File zip; bool ok = false;
};

// ============================================================================
/** Settings window: audio and MIDI devices, plug-ins, and general choices. */
class GeneralSettings : public juce::Component
{
public:
    explicit GeneralSettings (AppState& a) : app (a)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &countIn, &metronome, &typing, &rescan, &threads }) addAndMakeVisible (c);
        const int cores = juce::SystemStats::getNumCpus();
        threads.addItem ("Automatic", 100);
        for (int n : { 1, 2, 3, 4, 6, 8, 12, 16 }) if (n <= cores) threads.addItem (n == 1 ? juce::String ("1 (no extra threads)") : juce::String (n), n);
        threads.setSelectedId (app.engine.threadSetting <= 0 ? 100 : app.engine.threadSetting, juce::dontSendNotification);
        threads.onChange = [this] { app.setThreads (threads.getSelectedId() == 100 ? 0 : threads.getSelectedId()); repaint(); };
        countIn.setToggleState (app.song.countIn, juce::dontSendNotification);
        metronome.setToggleState (app.song.metronome, juce::dontSendNotification);
        typing.setToggleState (app.musicalTyping, juce::dontSendNotification);
        countIn.onClick = [this] { app.song.countIn = countIn.getToggleState(); app.changed(); };
        metronome.onClick = [this] { app.song.metronome = metronome.getToggleState(); app.changed(); };
        typing.onClick = [this] { app.musicalTyping = typing.getToggleState(); app.refresh(); };
        rescan.onClick = [this] { Engine::scanDoneFile().deleteFile(); app.engine.startScan(); };
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (24, 20);
        for (auto* c : { &countIn, &metronome, &typing }) { c->setBounds (r.removeFromTop (26)); r.removeFromTop (6); }
        r.removeFromTop (8);
        threadsLabel = r.removeFromTop (26);
        threads.setBounds (threadsLabel.removeFromRight (threadsLabel.getWidth() - 170).withWidth (190));
        r.removeFromTop (14);
        rescan.setBounds (r.removeFromTop (28).withWidth (220));
        infoRect = r.withTrimmedTop (16);
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::panel);
        juce::String info;
        if (auto* dev = app.engine.deviceManager.getCurrentAudioDevice())
        {
            const double sr = dev->getCurrentSampleRate(); const int bs = dev->getCurrentBufferSizeSamples();
            info << "Audio device: " << dev->getName() << "\n"
                 << "Sample rate " << juce::String (sr / 1000.0, 1) << " kHz,  buffer " << bs << " samples (" << juce::String (bs * 1000.0 / sr, 1) << " ms)\n"
                 << "Output latency " << juce::String (dev->getOutputLatencyInSamples() * 1000.0 / sr, 1) << " ms,  input latency " << juce::String (dev->getInputLatencyInSamples() * 1000.0 / sr, 1) << " ms\n"
                 << "Processor load " << (int) std::round (app.engine.cpuLoad() * 100.0) << "%,  dropouts so far: " << juce::jmax (0, app.engine.xruns()) << "\n\n";
        }
        g.setColour (Theme::text); g.setFont (Theme::font (12.5f));
        g.drawText ("Processing threads:", threadsLabel, juce::Justification::centredLeft);
        info << "This computer has " << juce::SystemStats::getNumCpus() << " processor cores; " << app.engine.threadsInUse() << " threads are rendering audio. "
             << "Each track's instrument and effects run on whichever thread is free; buses and the main output are mixed afterwards. "
             << "A larger buffer on the Audio tab also lowers the load when a project gets heavy.\n\n"
             << app.engine.known.getNumTypes() << " plug-ins are in the list.";
        g.setColour (Theme::dim); g.setFont (Theme::font (12.0f));
        g.drawFittedText (info, infoRect, juce::Justification::topLeft, 14);
    }
private:
    AppState& app;
    juce::ToggleButton countIn { "Count in for one bar before recording" }, metronome { "Metronome while playing and recording" },
                       typing { "Musical typing: letter keys play notes instead of running commands" };
    juce::TextButton rescan { "Scan for New Plug-ins" };
    juce::ComboBox threads;
    juce::Rectangle<int> infoRect, threadsLabel;
};

inline void showSettingsWindow (AppState& app, int tab = 0)
{
    auto* tabs = new juce::TabbedComponent (juce::TabbedButtonBar::TabsAtTop);
    tabs->setTabBarDepth (32);
    tabs->addTab ("General", Theme::panel, new GeneralSettings (app), true);
    auto* audio = new juce::AudioDeviceSelectorComponent (app.engine.deviceManager, 0, 8, 2, 2, true, false, true, false);
    tabs->addTab ("Audio and MIDI", Theme::panel, audio, true);
    tabs->addTab ("Plug-ins", Theme::panel, new juce::PluginListComponent (app.engine.formats, app.engine.known, Engine::dataDir().getChildFile ("scan-crashed.txt"), nullptr, true), true);
    tabs->setCurrentTabIndex (tab);
    tabs->setSize (720, 540);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (tabs);
    o.dialogTitle = "Settings";
    o.dialogBackgroundColour = Theme::panel;
    o.useNativeTitleBar = true; o.resizable = true;
    o.launchAsync();
}

/** Move a shortcut: press the one you want to change, then the one that should do its job instead. */
class RemapKeyPanel : public juce::Component
{
public:
    explicit RemapKeyPanel (AppState& a, juce::KeyPress preset = {}) : app (a)
    {
        if (preset.isValid()) { from = preset; stage = 1; }
        setWantsKeyboardFocus (true);
        reset.onClick = [this] { app.resetKeyRemaps(); stage = 0; repaint(); };
        theme.addItem ("Blue", 1); theme.addItem ("Green", 2); theme.addItem ("Orange", 3); theme.addItem ("Violet", 4); theme.addItem ("Pink", 5);
        theme.setSelectedId (app.accentIdx + 1, juce::dontSendNotification);
        theme.onChange = [this] { app.setAccentIndex (theme.getSelectedId() - 1); };
        theme.setWantsKeyboardFocus (false); reset.setWantsKeyboardFocus (false);
        addAndMakeVisible (reset); addAndMakeVisible (theme);
        setSize (460, 330);
    }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::escapeKey) { stage = 0; repaint(); return true; }
        if (stage == 0) { from = k; stage = 1; }
        else { app.addKeyRemap (from, k); stage = 0; }
        repaint(); return true;
    }
    void resized() override { reset.setBounds (getWidth() - 150, getHeight() - 40, 134, 26); theme.setBounds (16, getHeight() - 40, 130, 26); }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::panel);
        g.setColour (Theme::text); g.setFont (Theme::font (13.0f, true));
        g.drawText (stage == 0 ? "Press the shortcut you want to move" : "Now press the key that should do \"" + from.getTextDescription() + "\"", 16, 12, getWidth() - 32, 22, juce::Justification::centredLeft);
        g.setColour (Theme::dim); g.setFont (Theme::font (11.5f));
        g.drawText ("Escape cancels. The old shortcut stops working. Accent colour (below left) applies after a restart.", 16, 34, getWidth() - 32, 18, juce::Justification::centredLeft);
        int y = 64;
        g.setFont (Theme::mono (11.5f, true));
        if (app.keyRemaps.empty()) { g.setColour (Theme::faint); g.drawText ("No shortcuts have been changed.", 16, y, getWidth() - 32, 20, juce::Justification::centredLeft); }
        for (auto& r : app.keyRemaps) { g.setColour (Theme::text); g.drawText (r.second + "   now does what   " + r.first + "   did", 16, y, getWidth() - 32, 20, juce::Justification::centredLeft); y += 22; }
    }
private:
    AppState& app;
    int stage = 0; juce::KeyPress from;
    juce::TextButton reset { "Reset All" };
    juce::ComboBox theme;
};
inline void showRemapKeys (AppState& app, juce::KeyPress preset = {})
{
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new RemapKeyPanel (app, preset));
    o.dialogTitle = "Change a Shortcut";
    o.dialogBackgroundColour = Theme::panel;
    o.useNativeTitleBar = true; o.resizable = false;
    o.launchAsync();
}

inline void showKeyCommands (AppState& app)
{
    KeyCommands::pickHandler = [&app] (const juce::KeyPress& k) { showRemapKeys (app, k); };
    auto* view = new juce::Viewport();
    view->setViewedComponent (new KeyCommands::Panel(), true);
    view->setScrollBarsShown (true, false);
    view->setSize (576, 620);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (view);
    o.dialogTitle = "Key Commands";
    o.dialogBackgroundColour = Theme::panel;
    o.useNativeTitleBar = true; o.resizable = false;
    o.launchAsync();
}
