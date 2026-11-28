#pragma once
#include "MacLook.h"
#include "Dialogs.h"
#include "Stems.h"
#include "Tune.h"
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
        { "X", "Mixer" }, { "B", "Smart Controls" }, { "N", "Score" }, { "D", "Event List" }, { "O", "Loop Browser" }, { "1 ... 9", "Screensets" }, { "Cmd+Up   Cmd+Down", "Taller or shorter tracks" }, { "Cmd+W", "Close the window in front (plug-ins, keyboard...)" }, { "P", "Piano roll" }, { "E", "Editor pane" }, { "I", "Inspector" }, { "Y", "Library" }, { "A", "Automation" },
        { "Cmd+2", "Mixer in its own window" }, { "Cmd+4", "Piano roll in its own window" }, { "V", "Show or hide all plug-in windows" },
        { "Z", "Zoom to fit the song" }, { "Cmd+Left   Cmd+Right", "Zoom out or in" }, { "Cmd+K", "Musical typing (play notes from the keyboard)" },
        { "Option+K", "Show this list" }, { "Cmd+,", "Settings" },
        { "", "TRACKS" },
        { "Option+Cmd+N", "New track..." }, { "Option+Cmd+S", "New software instrument track" }, { "Option+Cmd+A", "New audio track" },
        { "Cmd+D", "Duplicate the selected track" }, { "Cmd+Delete", "Delete the selected track" },
        { "M", "Mute the selected track" }, { "S", "Solo the selected track" }, { "Up   Down", "Select the track above or below" },
        { "", "REGIONS" },
        { "Cmd+T", "Split at the playhead" }, { "Cmd+R", "Repeat" }, { "Cmd+J", "Join with the next region" }, { "L", "Loop on or off" },
        { "Ctrl+M", "Mute on or off" }, { "Cmd+X   Cmd+C   Cmd+V", "Cut, copy, paste at the playhead" }, { "Ctrl+B", "Bounce in Place" }, { "Shift+R", "Capture the last played notes as a recording" }, { "Option+Left   Option+Right", "Nudge by the snap value" },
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
        loaded = false; movieFile = f;
        video.loadAsync (juce::URL (f), [this, done] (const juce::URL&, juce::Result r)
        {
            loaded = r.wasOk();
            if (loaded) { video.setAudioVolume (0.0f); setVisible (true); }
            if (done) done (loaded);
        });
    }
    bool isLoaded() const { return loaded; }
    juce::File movieFile;
    double durationSec() const { return video.getVideoDuration(); }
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
        setLookAndFeel (&mac);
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
        tail.setColour (juce::Slider::trackColourId, juce::Colour (0xff2f6fcf));
        tail.onValueChange = [this] { repaint(); };
        bounce.setColour (juce::TextButton::buttonColourId, MacUI::blue());
        cancel.onClick = [this] { if (onCancel) onCancel(); };
        bounce.onClick = [this] { confirm(); };
        setSize (790, 520);
    }
    ~ExportDialog() override { setLookAndFeel (nullptr); }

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

    // Logic's Bounce window, in two columns on a pale window: the file settings on the right, the range and level options on the left
    void resized() override
    {
        const int W = getWidth(), H = getHeight();
        auto cell = [] (int x, int y, int w, int h) { return juce::Rectangle<int> (x, y, w, h); };
        const int lx = 192, rx = 552, fw = 196, y0 = 70, dy = 40;
        range.setBounds (cell (lx, y0, fw, 28));
        tail.setBounds (cell (lx, y0 + dy, 90, 26));
        normalise.setBounds (cell (lx, y0 + 2 * dy + 4, fw + 30, 22));
        stems.setBounds (cell (lx, y0 + 3 * dy, fw + 30, 22));
        stemName.setBounds (cell (lx, y0 + 4 * dy - 4, fw, 26));
        format.setBounds (cell (rx, y0, fw, 28)); bits.setBounds (cell (rx, y0 + dy, fw, 28)); rate.setBounds (cell (rx, y0 + 2 * dy, fw, 28)); loud.setBounds (cell (rx, y0 + 3 * dy, fw, 28));
        dither.setBounds (cell (rx, y0 + 4 * dy + 6, fw + 40, 22)); bwfBox.setBounds (cell (rx, y0 + 5 * dy + 2, fw + 40, 22)); admBox.setBounds (cell (rx, y0 + 6 * dy - 2, fw + 40, 22));
        bounce.setBounds (cell (W - 86, H - 50, 66, 28)); cancel.setBounds (cell (W - 86 - 8 - 74, H - 50, 74, 28));
        infoRect = cell (24, H - 118, W - 48, 50);
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (juce::Colour (0xfff0f1f3)); g.fillRoundedRectangle (getLocalBounds().toFloat(), 12.0f);
        g.setColour (juce::Colour (0xffe2e2e5)); g.fillRect (0, 38, getWidth(), 1);
        g.setColour (MacUI::text()); g.setFont (Theme::font (14.0f, true));
        g.drawText ("Bounce \"Output 1-2\"", 0, 0, getWidth(), 38, juce::Justification::centred);
        g.setFont (Theme::font (13.5f)); g.setColour (MacUI::text());
        auto lab = [&g] (const char* t, int x, int y) { g.drawText (t, x - 150, y, 144, 28, juce::Justification::centredRight); };
        const int lx = 192, rx = 552, y0 = 70, dy = 40;
        lab ("Range:", lx, y0); lab ("Tail:", lx, y0 + dy - 1); lab ("Level:", lx, y0 + 2 * dy + 1); lab ("Tracks:", lx, y0 + 3 * dy - 3); lab ("Stem names:", lx, y0 + 4 * dy - 5);
        lab ("File Type:", rx, y0); lab ("Bit Depth:", rx, y0 + dy); lab ("Sample Rate:", rx, y0 + 2 * dy); lab ("Loudness:", rx, y0 + 3 * dy);
        lab ("Dithering:", rx, y0 + 4 * dy + 3); lab ("Broadcast:", rx, y0 + 5 * dy - 1); lab ("ADM:", rx, y0 + 6 * dy - 5);
        double from = 0, to = 0;
        app.bounceRange (from, to, range.getSelectedId() == 1);
        const double seconds = (to - from) * 60.0 / app.song.tempo + tail.getValue();
        g.setColour (MacUI::text()); g.setFont (Theme::font (13.5f));
        g.drawFittedText ("Time " + juce::String ((int) seconds / 60) + ":" + juce::String ((int) seconds % 60).paddedLeft ('0', 2)
                          + "  -  rendered faster than real time, with every track, bus and effect, through the main output's effects and fader.",
                          infoRect, juce::Justification::bottomLeft, 3);
    }

private:
    MacLook mac;
    AppState& app;
    juce::ToggleButton admBox { "Add a stereo ADM description (axml + chna), WAV only" };
    juce::TextEditor stemName;
    juce::ToggleButton bwfBox { "Broadcast WAV (adds date, description and start time)" };
    OverdubCombo format, bits, rate, range, loud;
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
        if (ok) OdAlert::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Bounce finished",
                                                        "Saved " + file.getFullPathName() + (options.stems ? "\n\nThe stems are in the same folder." : ""));
        else if (! cancelled) AppState::showError ("Bounce failed", "The file could not be written.");
        delete this;
    }

private:
    AppState& app; juce::File file; ExportOptions options;
    double from = 0, to = 0; bool ok = false;
};

/** Splits an audio region into drums, bass, vocals and other with the bundled Demucs model, with a progress window; the four stems become new audio tracks. */
class StemJob : public juce::ThreadWithProgressWindow
{
public:
    StemJob (AppState& a, int regionId) : juce::ThreadWithProgressWindow ("Separating stems", true, true), app (a)
    {
        setStatusMessage ("Reading the audio");
        auto* r = app.song.region (regionId);
        if (r == nullptr || ! r->isAudio()) { error = "Select an audio region first."; return; }
        std::unique_ptr<juce::AudioFormatReader> rd (app.engine.audioFormats.createReaderFor (juce::File (r->file)));
        if (rd == nullptr) { error = "The audio could not be read."; return; }
        const auto start = (juce::int64) (r->offset * rd->sampleRate);
        const auto frames = (int) juce::jmin<juce::int64> (rd->lengthInSamples - start, (juce::int64) ((r->srcDur > 0 ? r->srcDur : r->durSec) * rd->sampleRate));
        if (frames < 4096) { error = "The audio is too short to separate."; return; }
        raw.setSize ((int) juce::jmax (1u, rd->numChannels), frames);
        rd->read (&raw, 0, frames, start, true, true);
        rate = rd->sampleRate; name = r->name; at = r->start;
        dir = app.projectFile.existsAsFile() ? app.projectFile.getSiblingFile (app.projectFile.getFileNameWithoutExtension() + " Audio") : Engine::dataDir().getChildFile ("Bounced");
    }
    bool start()
    {
        if (error.isNotEmpty()) { AppState::showError ("Could not separate", error); delete this; return false; }
        if (! StemModel::available()) { AppState::showError ("Stem separation is not available", "The separation model is missing from this copy of the app."); delete this; return false; }
        launchThread();
        return true;
    }
    void run() override
    {
        setStatusMessage ("Separating drums, bass, vocals and other (on this Mac, nothing is uploaded)");
        auto in = Stems::toModelRate (raw, rate);
        std::array<juce::AudioBuffer<float>, 4> out;
        if (! Stems::separate (in, out, [this] (float p) { setProgress (0.95 * p); return ! threadShouldExit(); }, error)) return;
        dir.createDirectory();
        for (int k = 0; k < 4; ++k)
        {
            auto st = Stems::fromModelRate (out[(size_t) k], rate, raw.getNumSamples());
            auto f = dir.getChildFile (juce::File::createLegalFileName (name + " " + Stems::names[k]) + ".wav");
            f.deleteFile();
            std::unique_ptr<juce::OutputStream> os (f.createOutputStream());
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> w (os != nullptr ? wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)) : nullptr);
            if (w == nullptr || ! w->writeFromAudioSampleBuffer (st, 0, st.getNumSamples())) { error = "A stem could not be written."; return; }
            w.reset();
            files.add (f);
            setProgress (0.95 + 0.0125 * (k + 1));
        }
        ok = true;
    }
    void threadComplete (bool cancelled) override
    {
        if (ok && ! cancelled)
        {
            app.begin();
            for (int k = 0; k < 4; ++k)
            {
                const int id = app.addTrackOfKind (Track::Audio, name + " " + Stems::names[k]);
                app.importAudio (files[k], id, at);
            }
            app.changed();
        }
        else if (! cancelled) AppState::showError ("Could not separate", error.isNotEmpty() ? error : "The stems could not be made.");
        delete this;
    }

private:
    AppState& app; juce::AudioBuffer<float> raw; double rate = 44100.0, at = 0.0; juce::String name, error; juce::File dir; juce::Array<juce::File> files; bool ok = false;
};

/** Corrects the pitch of an audio region (see Tune.h) with a progress window, and puts the result in its place; undo brings the original back. */
class TuneJob : public juce::ThreadWithProgressWindow
{
public:
    TuneJob (AppState& a, int regionId, Tune::Params prm) : juce::ThreadWithProgressWindow ("Correcting pitch", true, true), app (a), id (regionId), params (prm)
    {
        auto* r = app.song.region (id);
        if (r == nullptr || ! r->isAudio()) { error = "Select an audio region first."; return; }
        std::unique_ptr<juce::AudioFormatReader> rd (app.engine.audioFormats.createReaderFor (juce::File (r->file)));
        if (rd == nullptr) { error = "The audio could not be read."; return; }
        const auto start = (juce::int64) (r->offset * rd->sampleRate);
        const auto frames = (int) juce::jmin<juce::int64> (rd->lengthInSamples - start, (juce::int64) ((r->srcDur > 0 ? r->srcDur : r->durSec) * rd->sampleRate));
        if (frames < 4096) { error = "The audio is too short."; return; }
        in.setSize ((int) juce::jmax (1u, rd->numChannels), frames); rd->read (&in, 0, frames, start, true, true);
        rate = rd->sampleRate; name = r->name;
        dir = app.projectFile.existsAsFile() ? app.projectFile.getSiblingFile (app.projectFile.getFileNameWithoutExtension() + " Audio") : Engine::dataDir().getChildFile ("Bounced");
    }
    bool start() { if (error.isNotEmpty()) { AppState::showError ("Could not correct the pitch", error); delete this; return false; } launchThread(); return true; }
    void run() override
    {
        setStatusMessage ("Following the pitch and moving it to the nearest note");
        auto fixed = Tune::correct (in, rate, params, [this] (float p) { setProgress (p); return ! threadShouldExit(); });
        if (fixed.getNumSamples() == 0) { error = "Cancelled."; return; }
        dir.createDirectory();
        file = dir.getChildFile (juce::File::createLegalFileName (name + " (tuned)") + ".wav"); file.deleteFile();
        std::unique_ptr<juce::OutputStream> os (file.createOutputStream()); juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (os != nullptr ? wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (1).withBitsPerSample (24)) : nullptr);
        if (w == nullptr || ! w->writeFromAudioSampleBuffer (fixed, 0, fixed.getNumSamples())) { error = "The corrected audio could not be written."; return; }
        w.reset(); ok = true;
    }
    void threadComplete (bool cancelled) override
    {
        if (ok && ! cancelled)
        {
            if (auto* r = app.song.region (id)) { app.begin(); r->file = file.getFullPathName(); r->offset = 0; r->srcDur = 0; r->durSec = (double) in.getNumSamples() / rate; app.changed(); }
        }
        else if (! cancelled) AppState::showError ("Could not correct the pitch", error);
        delete this;
    }
private:
    AppState& app; int id; Tune::Params params; juce::AudioBuffer<float> in; double rate = 44100.0; juce::String name, error; juce::File dir, file; bool ok = false;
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
        OdAlert::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Media collected", juce::String (copied) + " audio files are now inside the project folder.");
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
        if (ok) OdAlert::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Archive saved", zip.getFullPathName());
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
        g.fillAll (MacUI::window());
        juce::String info;
        if (auto* dev = app.engine.deviceManager.getCurrentAudioDevice())
        {
            const double sr = dev->getCurrentSampleRate(); const int bs = dev->getCurrentBufferSizeSamples();
            info << "Audio device: " << dev->getName() << "\n"
                 << "Sample rate " << juce::String (sr / 1000.0, 1) << " kHz,  buffer " << bs << " samples (" << juce::String (bs * 1000.0 / sr, 1) << " ms)\n"
                 << "Output latency " << juce::String (dev->getOutputLatencyInSamples() * 1000.0 / sr, 1) << " ms,  input latency " << juce::String (dev->getInputLatencyInSamples() * 1000.0 / sr, 1) << " ms\n"
                 << "Processor load " << (int) std::round (app.engine.cpuLoad() * 100.0) << "%,  dropouts so far: " << juce::jmax (0, app.engine.xruns()) << "\n\n";
        }
        g.setColour (MacUI::text()); g.setFont (Theme::font (13.5f));
        g.drawText ("Processing threads:", threadsLabel, juce::Justification::centredLeft);
        info << "This computer has " << juce::SystemStats::getNumCpus() << " processor cores; " << app.engine.threadsInUse() << " threads are rendering audio. "
             << "Each track's instrument and effects run on whichever thread is free; buses and the main output are mixed afterwards. "
             << "A larger buffer on the Audio tab also lowers the load when a project gets heavy.\n\n"
             << app.engine.known.getNumTypes() << " plug-ins are in the list.";
        g.setColour (MacUI::dim()); g.setFont (Theme::font (12.5f));
        g.drawFittedText (info, infoRect, juce::Justification::topLeft, 14);
    }
private:
    AppState& app;
    juce::ToggleButton countIn { "Count in for one bar before recording" }, metronome { "Metronome while playing and recording" },
                       typing { "Musical typing: letter keys play notes instead of running commands" };
    juce::TextButton rescan { "Scan for New Plug-ins" };
    OverdubCombo threads;
    juce::Rectangle<int> infoRect, threadsLabel;
};

/** Logic's Settings window: a row of icon tabs across the top (icon over label, the chosen one on a pale rounded plate and in blue) above the pane. */
class SettingsPane : public juce::Component
{
public:
    explicit SettingsPane (AppState& a, int tab) : current (tab)
    {
        setLookAndFeel (&mac);
        add ("General", "gearshape", new GeneralSettings (a));
        add ("Audio", "waveform", new juce::AudioDeviceSelectorComponent (a.engine.deviceManager, 0, 8, 2, 2, true, false, true, false));
        add ("Recording", "record.circle", recordingPage (a));
        add ("MIDI", "pianokeys", midiPage (a));
        add ("Score", "music.note", scorePage (a));
        add ("Movie", "film", moviePage (a));
        add ("Automation", "point.topleft.down.curvedto.point.bottomright.up", automationPage (a));
        add ("Control Surfaces", "slider.vertical.3", surfacePage (a));
        add ("View", "eye", viewPage (a));
        add ("My Info", "person.crop.circle", infoPage (a));
        add ("Plug-ins", "puzzlepiece.extension", new juce::PluginListComponent (a.engine.formats, a.engine.known, Engine::dataDir().getChildFile ("scan-crashed.txt"), nullptr, true));
        current = juce::jlimit (0, (int) pages.size() - 1, current);
        show();
        setSize (1000, 540);
       #if JUCE_MAC
        if (SwiftDialog::enabled())          // the icon tab strip is SwiftUI
        {
            auto* o = new juce::DynamicObject(); juce::var cfg (o); juce::Array<juce::var> n, y; for (auto& t : names) n.add (t); for (auto& t : symbols) y.add (t);
            o->setProperty ("names", n); o->setProperty ("symbols", y); o->setProperty ("current", current);
            tabs = std::make_unique<SwiftDialog> ("tabs", cfg); addAndMakeVisible (*tabs); tabs->setBounds (0, 0, getWidth(), barH);
            tabs->onEvent = [this] (const juce::String& name, const juce::var& v) { if (name == "tab") { current = juce::jlimit (0, (int) pages.size() - 1, (int) v["i"]); show(); } };
        }
       #endif
    }
    ~SettingsPane() override { setLookAndFeel (nullptr); }
    void resized() override { for (auto* p : pages) p->setBounds (getLocalBounds().withTrimmedTop (barH)); if (tabs != nullptr) tabs->setBounds (0, 0, getWidth(), barH); }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (MacUI::window());
        g.setColour (juce::Colour (0xfff7f7f8)); g.fillRect (0, 0, getWidth(), barH);
        g.setColour (juce::Colour (0xffd4d4d8)); g.fillRect (0, barH - 1, getWidth(), 1);
        for (size_t i = 0; i < pages.size(); ++i)
        {
            auto r = tabRect ((int) i).toFloat();
            const bool on = (int) i == current;
            if (on) { g.setColour (juce::Colour (0xffe6e6e9)); g.fillRoundedRectangle (r, 8.0f); }
            const auto ink = on ? MacUI::blue() : juce::Colour (0xff5d5d62);
            Theme::drawSymbol (g, symbols[i], juce::Rectangle<float> (r.getCentreX() - 14.0f, r.getY() + 8.0f, 28.0f, 28.0f), ink, 0.3f);
            g.setColour (ink); g.setFont (Theme::font (13.0f));
            g.drawText (names[i], r.toNearestInt().withTrimmedTop (42), juce::Justification::centred);
        }
    }
    void showTabForTest (int i) { current = juce::jlimit (0, (int) pages.size() - 1, i); show(); }
    void mouseDown (const juce::MouseEvent& e) override { for (size_t i = 0; i < pages.size(); ++i) if (tabRect ((int) i).contains (e.getPosition())) { current = (int) i; show(); repaint(); } }
private:
    static constexpr int barH = 80;
    MacLook mac; int current = 0; std::unique_ptr<SwiftDialog> tabs;
    juce::OwnedArray<juce::Component> pages; juce::StringArray names, symbols;
    void add (const juce::String& n, const juce::String& sym, juce::Component* c) { names.add (n); symbols.add (sym); pages.add (c); addChildComponent (c); }
    void show() { for (int i = 0; i < pages.size(); ++i) pages[i]->setVisible (i == current); resized(); }
    juce::Rectangle<int> tabRect (int i) const { const int w = 90; const int total = (int) pages.size() * w; return { (getWidth() - total) / 2 + i * w, 8, w, 64 }; }

    static juce::ToggleButton* toggle (const juce::String& t, bool on, std::function<void (bool)> fn)
    {
        auto* b = new juce::ToggleButton (t); b->setToggleState (on, juce::dontSendNotification); b->onClick = [b, fn] { fn (b->getToggleState()); }; Theme::noFocus (*b); return b;
    }
    static FormPane* recordingPage (AppState& a)
    {
        auto* f = new FormPane();
        f->add ("Audio inputs:", toggle ("Open the inputs when a track is record-enabled", a.openInputsForRecording, [&a] (bool v) { a.openInputsForRecording = v; }), 420, 22);
        f->add ("Count-in:", toggle ("Count in for one bar before recording", a.song.countIn, [&a] (bool v) { a.song.countIn = v; a.changed(); }), 420, 22);
        f->add ("Metronome:", toggle ("Click while playing and recording", a.song.metronome, [&a] (bool v) { a.song.metronome = v; a.changed(); }), 420, 22);
        f->add ("Overlapping recordings:", toggle ("Crossfade overlapping audio regions", a.song.autoCrossfade, [&a] (bool v) { a.begin(); a.song.autoCrossfade = v; a.changed(); }), 420, 22);
        f->note ("Cycle recording keeps every pass as a take; choose the take to play in the take folder.");
        return f;
    }
    static FormPane* midiPage (AppState& a)
    {
        auto* f = new FormPane();
        f->add ("MIDI clock:", toggle ("Send MIDI clock, start and stop", a.song.clockOn, [&a] (bool v) { a.song.clockOn = v; a.changed(); }), 420, 22);
        f->add ("MIDI time code:", toggle ("Send MTC", a.song.mtcOn, [&a] (bool v) { a.song.mtcOn = v; a.changed(); }), 420, 22);
        auto* dev = new OverdubCombo(); auto list = juce::MidiOutput::getAvailableDevices(); dev->addItem ("None", 1);
        for (int i = 0; i < list.size(); ++i) { dev->addItem (list[i].name, i + 2); if (list[i].identifier == a.song.clockDevice) dev->setSelectedId (i + 2, juce::dontSendNotification); }
        if (dev->getSelectedId() == 0) dev->setSelectedId (1, juce::dontSendNotification);
        dev->onChange = [&a, dev, list] { const int id = dev->getSelectedId(); a.song.clockDevice = id <= 1 ? juce::String() : list[id - 2].identifier; a.changed(); };
        f->add ("Send to:", dev, 260, 28);
        f->note ("MIDI keyboards are chosen on the Audio tab; each track picks its own MIDI output in its right-click menu.");
        return f;
    }
    static FormPane* scorePage (AppState& a)
    {
        auto* f = new FormPane();
        auto* key = new OverdubCombo(); for (int k = 0; k < 12; ++k) key->addItem (Chords::noteNames[k], k + 1); key->setSelectedId (a.song.key + 1, juce::dontSendNotification);
        key->onChange = [&a, key] { a.begin(); a.song.key = key->getSelectedId() - 1; a.changed(); }; f->add ("Key:", key, 110, 28);
        f->add ("", toggle ("Minor", a.song.minor, [&a] (bool v) { a.begin(); a.song.minor = v; a.changed(); }), 120, 22);
        auto* tr = new juce::Slider (juce::Slider::LinearBar, juce::Slider::NoTextBox); tr->setRange (-12, 12, 1); tr->setValue (a.song.transpose, juce::dontSendNotification); tr->setTextValueSuffix (" semitones");
        tr->onValueChange = [&a, tr] { a.begin(); a.song.transpose = (int) tr->getValue(); a.changed(); }; f->add ("Transpose:", tr, 140, 26);
        f->note ("The score shows the key signature above and spells notes with sharps or flats to match.");
        return f;
    }
    static FormPane* moviePage (AppState& a)
    {
        auto* f = new FormPane();
        auto* b = new juce::TextButton ("Open Movie..."); b->onClick = [&a] { if (a.onMenuCommand) a.onMenuCommand (9600); }; f->add ("Picture:", b, 140, 28);
        f->note ("The movie follows the transport; use the View menu to nudge it earlier or later.");
        return f;
    }
    static FormPane* automationPage (AppState& a)
    {
        auto* f = new FormPane();
        f->add ("Lanes:", toggle ("Show automation lanes in the tracks area", a.showAutomation, [&a] (bool v) { a.showAutomation = v; a.refresh(); }), 420, 22);
        f->note ("Automation modes (Read, Touch, Latch, Write) are set per track in the mixer strip.");
        return f;
    }
    static FormPane* surfacePage (AppState& a)
    {
        auto* f = new FormPane();
        auto* dev = new OverdubCombo(); auto list = juce::MidiOutput::getAvailableDevices(); dev->addItem ("None", 1);
        for (int i = 0; i < list.size(); ++i) { dev->addItem (list[i].name, i + 2); if (list[i].identifier == a.surfaceDevice) dev->setSelectedId (i + 2, juce::dontSendNotification); }
        if (dev->getSelectedId() == 0) dev->setSelectedId (1, juce::dontSendNotification);
        dev->onChange = [&a, dev, list] { const int id = dev->getSelectedId(); a.setSurfaceDevice (id <= 1 ? juce::String() : list[id - 2].identifier); };
        f->add ("Control surface:", dev, 260, 28);
        f->note ("Motorised faders and displays on a Mackie Control-style surface follow the selected track.");
        return f;
    }
    static FormPane* viewPage (AppState& a)
    {
        auto* f = new FormPane();
        f->add ("Panes:", toggle ("Show the Library", a.showLibrary, [&a] (bool v) { a.showLibrary = v; a.refresh(); }), 420, 22);
        f->add ("", toggle ("Show the Inspector", a.showInspector, [&a] (bool v) { a.showInspector = v; a.refresh(); }), 420, 22);
        f->add ("", toggle ("Show the global tracks (markers, tempo, signature)", a.showGlobal, [&a] (bool v) { a.showGlobal = v; a.refresh(); }), 420, 22);
        auto* acc = new OverdubCombo(); for (int i = 0; i < 5; ++i) acc->addItem (Theme::accentNames[i], i + 1); acc->setSelectedId (a.accentIdx + 1, juce::dontSendNotification);
        acc->onChange = [&a, acc] { a.setAccentIndex (acc->getSelectedId() - 1); }; f->add ("Highlight colour:", acc, 160, 28);
        f->note ("The highlight colour applies the next time the app starts.");
        return f;
    }
    static FormPane* infoPage (AppState& a)
    {
        auto* f = new FormPane();
        auto* n = new juce::TextEditor(); n->setText (a.getMyName(), false); auto* e = new juce::TextEditor(); e->setText (a.getMyEmail(), false);
        n->onTextChange = [&a, n, e] { a.setMyInfo (n->getText(), e->getText()); }; e->onTextChange = [&a, n, e] { a.setMyInfo (n->getText(), e->getText()); };
        f->add ("Name:", n, 260, 26); f->add ("Email:", e, 260, 26);
        f->note ("Saved with the app settings; used as the author when a project is exported.");
        return f;
    }
};

inline void showSettingsWindow (AppState& app, int tab = 0)
{
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new SettingsPane (app, tab));
    o.dialogTitle = "Settings";
    o.dialogBackgroundColour = MacUI::window();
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
    OverdubCombo theme;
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
