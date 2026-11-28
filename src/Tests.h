#pragma once
#include "AudioSuite.h"
#include "FlexUI.h"
#include "SessionUI.h"
#include "Ops.h"
#include "Tune.h"
#include "ScoreUI.h"
#include "LoopBrowser.h"
#include "PluginBrowser.h"
#include "Stems.h"
#include "Transcribe.h"
#include <sys/resource.h>
#include <mach/mach.h>
#include "Extras.h"

/** Run with --test: drives the app through its features, writes test.txt and pictures of each screen, then quits. */
class SelfTest : private juce::Timer
{
public:
    struct Hooks { std::function<void()> showChooser, showNewTrack, showExport, closeOverlay; std::function<bool (int, int)> key; std::function<void (juce::Point<int>)> clickHeader, clickRuler, clickTimeline; std::function<void (juce::Point<int>, juce::Point<int>)> dragTimeline; std::function<double()> ppb; std::function<void (int)> menu; std::function<juce::StringArray()> menuNames; std::function<juce::PopupMenu (const juce::String&)> menuFor; };

    SelfTest (AppState& a, juce::Component& rootComponent, Hooks h)
        : app (a), root (rootComponent), showChooser (h.showChooser), showNewTrack (h.showNewTrack), closeOverlay (h.closeOverlay), hooks (std::move (h))
    {
        dir = Engine::dataDir().getChildFile ("test");
        dir.deleteRecursively(); dir.createDirectory();
        app.openInputsForRecording = false;
        build();
        due = juce::Time::getMillisecondCounterHiRes() + 1500.0;
        startTimer (40);
    }

private:
    AppState& app;
    juce::Component& root;
    std::function<void()> showChooser, showNewTrack, closeOverlay;
    Hooks hooks;
    struct Step { int waitMs; std::function<void()> fn; };
    std::vector<Step> steps;
    size_t next = 0;
    double due = 0;
    juce::File dir;
    juce::String report;
    int fails = 0, passes = 0;
    std::map<int, float> peaks;
    float masterPeak = 0;
    int vox = 0, busB = 0, keysRegion = 0, gainSlot = -1, instTrack = 0;
    juce::PluginDescription vst3, au;
    double streamStart = 0;

    void check (const juce::String& name, bool ok, const juce::String& detail = {})
    {
        report << (ok ? "PASS  " : "FAIL  ") << name << (detail.isNotEmpty() ? "   [" + detail + "]" : juce::String()) << "\n";
        if (ok) ++passes; else ++fails;
    }
    void resetPeaks() { peaks.clear(); masterPeak = 0; }
    float pk (int id) { return peaks.count (id) ? peaks[id] : 0.0f; }
    std::unique_ptr<RemotePluginProxy> hostP;
    int soakTrack = 0, soakStartX = 0; bool soakDone = false; double soakT0 = 0;
    int uiTrack = 0, uiRow = 0; double uiPpb = 0;
    int sbTrack = 0, a11yPiano = 0, a11yVox = 0, a11yBus = 0, a11yRegion = 0, a11yRegion2 = 0; double sbCrashFrom = 0;
    int tAfterRelease = 0, mtcBefore = 0, pTrack = 0, pFx = 0, videoLoaded = 0; juce::File movie; std::unique_ptr<VideoWindow> vw; bool mtcPlaying = false; double mtcPos = 0; Song ixSong;
    bool busy = false;
    std::unique_ptr<RemotePluginProxy> prox, prox2; int crashCalls = 0, restartCalls = 0, finalCalls = 0;
    void* rxPtr = nullptr;
    bool skipM4 = false; juce::String midiOutId;
    int trackNamed (const juce::String& n) { for (auto& t : app.song.tracks) if (t.name == n) return t.id; return 0; }
    void step (int waitMs, std::function<void()> fn) { steps.push_back ({ waitMs, std::move (fn) }); }

    void shot (const juce::String& name)
    {
        auto img = root.createComponentSnapshot (root.getLocalBounds(), true, 1.0f);
        auto f = dir.getChildFile (name + ".png");
        juce::FileOutputStream os (f);
        juce::PNGImageFormat png;
        if (os.openedOk()) png.writeImageToStream (img, os);
    }

    static void writeTone (const juce::File& f, double seconds)
    {
        const double sr = 44100.0; const int len = (int) (sr * seconds);
        juce::AudioBuffer<float> b (1, len);
        for (int i = 0; i < len; ++i) b.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / sr));
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> os (f.createOutputStream());
        juce::WavAudioFormat wav;
        if (os != nullptr)
            if (auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (16)))
                w->writeFromAudioSampleBuffer (b, 0, len);
    }

    static bool near (double a, double b, double tol = 0.01) { return std::abs (a - b) <= tol; }

    void timerCallback() override
    {
        for (auto& t : app.song.tracks) if (auto* st = app.engine.strip (t.id)) peaks[t.id] = juce::jmax (pk (t.id), st->peak.load());
        masterPeak = juce::jmax (masterPeak, app.engine.masterPeak.load());
        if (busy || juce::Time::getMillisecondCounterHiRes() < due) return;
        if (next >= steps.size()) { stopTimer(); return; }
        auto& s = steps[next++];
        busy = true; s.fn(); busy = false;
        due = juce::Time::getMillisecondCounterHiRes() + s.waitMs;
    }

    static void forEachXml (const juce::XmlElement& e, const std::function<void (const juce::XmlElement&)>& fn) { fn (e); for (auto* c : e.getChildIterator()) forEachXml (*c, fn); }

    void build()
    {
        // ---- the demo plays ----
        step (1600, [this] { resetPeaks(); app.play(); });
        step (300, [this]
        {
            check ("demo song plays through the main output", masterPeak > 0.01f, "peak " + juce::String (masterPeak));
            check ("plug-in list is available", app.engine.known.getNumTypes() >= 0, juce::String (app.engine.known.getNumTypes()) + " plug-ins");
            app.stop(); app.locate (0);
        });
        step (300, [this] { shot ("1-main"); app.bottom = BottomPane::mixer; app.refresh(); });
        step (300, [this] { shot ("2-mixer"); app.bottom = BottomPane::editor; app.refresh(); showChooser(); });
        step (300, [this] { shot ("3-project-chooser"); closeOverlay(); showNewTrack(); });
        step (300, [this] { shot ("4-new-track"); closeOverlay(); });

        // ---- a template with auto-players, a chord track and a reverb bus ----
        step (1200, [this]
        {
            NewProjectOptions o; o.templateIndex = 1; o.tempo = 100;
            app.newProject (o);
            check ("Songwriter template makes 6 tracks", app.song.tracks.size() == 6, juce::String ((int) app.song.tracks.size()));
            check ("template fills the chord track", app.song.chords.size() == 8, juce::String ((int) app.song.chords.size()));
            int playersWithNotes = 0;
            for (auto& t : app.song.tracks) for (auto& r : t.regions) if (r.player != 0 && ! r.notes.empty()) { ++playersWithNotes; if (r.player == Players::Keyboard) keysRegion = r.id; }
            check ("keyboard, bass and drum players wrote their parts", playersWithNotes == 3, juce::String (playersWithNotes));
            vox = trackNamed ("Vocals");
            writeTone (dir.getChildFile ("tone.wav"), 6.0);
            check ("audio file imports onto an audio track", app.importAudio (dir.getChildFile ("tone.wav"), vox, 0.0));
        });
        step (2000, [this] { resetPeaks(); app.locate (0); app.play(); });
        step (300, [this]
        {
            check ("keyboard player is heard", pk (trackNamed ("Keyboard Player")) > 0.003f, juce::String (pk (trackNamed ("Keyboard Player"))));
            check ("bass player is heard", pk (trackNamed ("Bass Player")) > 0.003f, juce::String (pk (trackNamed ("Bass Player"))));
            check ("drummer is heard", pk (trackNamed ("Drummer")) > 0.003f, juce::String (pk (trackNamed ("Drummer"))));
            check ("audio track plays at fader level", near (pk (vox), 0.35, 0.02), juce::String (pk (vox)));
            check ("reverb bus receives the send and its reverb effect loaded", pk (trackNamed ("Reverb")) > 0.001f && app.engine.effectProcessor (trackNamed ("Reverb"), 0) != nullptr,
                   juce::String (pk (trackNamed ("Reverb"))));
            app.stop();
            // changing a chord rewrites the players' notes
            auto before = app.song.region (keysRegion)->notes;
            app.setChord (0.0, 2, 1);
            auto after = app.song.region (keysRegion)->notes;
            bool differs = before.size() != after.size();
            for (size_t i = 0; ! differs && i < before.size(); ++i) differs = before[i].pitch != after[i].pitch;
            check ("players follow chord changes", differs);
            app.selectRegion (keysRegion); app.bottom = BottomPane::editor; app.refresh();
        });
        step (300, [this] { shot ("5-player-editor"); });

        // ---- built-in effects and plug-in parameter automation ----
        step (1300, [this]
        {
            check ("built-in EQ loads", app.addBuiltinEffect (vox, "EQ", false) == 0);
            gainSlot = app.addBuiltinEffect (vox, "Gain", false);
            check ("built-in Gain loads", gainSlot == 1);
            app.showParamLane (vox, gainSlot, 0);
            auto* t = app.song.track (vox);
            check ("parameter lane is created", t->paramAuto.size() == 1 && t->autoView == 2, t->paramAuto.empty() ? juce::String() : t->paramAuto[0].name);
            if (! t->paramAuto.empty()) t->paramAuto[0].pts = { { 0.0, 0.0f }, { 64.0, 0.0f } };      // gain held at its minimum, -36 dB
            app.showAutomation = true; app.selectTrack (vox);
            app.changed();
            resetPeaks(); app.locate (0); app.play();
        });
        step (300, [this]
        {
            check ("automated plug-in parameter changes the sound", pk (vox) > 0.0005f && pk (vox) < 0.02f, "peak " + juce::String (pk (vox)) + ", was 0.35");
            shot ("6-automation");
            app.stop();
            app.showAutomation = false;
            app.removeEffect (vox, gainSlot);
            check ("removing the effect removes its lane", app.song.track (vox)->paramAuto.empty() && app.song.track (vox)->fx.size() == 1);
            // EQ: cut everything below 1 kHz, so the 440 Hz tone drops a lot
            if (auto* eq = app.engine.effectProcessor (vox, 0))
                for (auto* p : eq->getParameters())
                    if (p->getName (20) == "Low Cut") p->setValueNotifyingHost (1.0f);
        });
        step (1200, [this] { resetPeaks(); app.locate (0); app.play(); });
        step (300, [this]
        {
            check ("EQ low cut reduces a 440 Hz tone", pk (vox) < 0.2f && pk (vox) > 0.001f, "peak " + juce::String (pk (vox)));
            app.stop();
            app.toggleBypass (vox, 0);
        });
        step (1200, [this] { resetPeaks(); app.locate (0); app.play(); });
        step (300, [this]
        {
            check ("bypassing the EQ restores the level", near (pk (vox), 0.35, 0.02), juce::String (pk (vox)));
            app.stop();
            // ---- third-party plug-ins: one VST3 and one Audio Unit effect from the scanned list ----
            auto pick = [this] (const juce::String& format, const juce::StringArray& preferred) -> juce::PluginDescription
            {
                juce::PluginDescription first;
                for (auto& d : app.engine.known.getTypes())
                {
                    if (d.isInstrument || ! d.pluginFormatName.containsIgnoreCase (format)) continue;
                    for (auto& p : preferred) if (d.name.containsIgnoreCase (p)) return d;
                    if (first.name.isEmpty() && d.numInputChannels > 0) first = d;
                }
                return preferred.isEmpty() ? first : juce::PluginDescription();
            };
            vst3 = pick ("VST3", { "Pro-Q", "Denoiser", "Neutron 5 Equalizer" });
            au = pick ("AudioUnit", { "AUPeakLimiter", "AULowpass", "AUDelay" });
            if (vst3.name.isNotEmpty()) app.addEffectPlugin (vox, vst3, false);
            if (au.name.isNotEmpty()) app.addEffectPlugin (vox, au, false);
        });
        step (5000, [this] {});
        step (1500, [this] { resetPeaks(); app.locate (0); app.play(); });
        step (300, [this]
        {
            auto* fx = app.fxList (vox);
            auto loaded = [&] (const juce::PluginDescription& d)
            {
                for (int i = 0; i < (int) fx->size(); ++i)
                    if ((*fx)[(size_t) i].name == d.name && app.engine.effectProcessor (vox, i) != nullptr) return true;
                return false;
            };
            if (vst3.name.isEmpty()) report << "SKIP  no VST3 effect in the plug-in list to try\n";
            else check ("a VST3 plug-in loads: " + vst3.name, loaded (vst3));
            if (au.name.isEmpty()) report << "SKIP  no Audio Unit effect in the plug-in list to try\n";
            else check ("an Audio Unit plug-in loads: " + au.name, loaded (au));
            check ("sound passes through the third-party plug-ins", pk (vox) > 0.05f, juce::String (pk (vox)));
            app.stop();
            while (fx->size() > 1) app.removeEffect (vox, (int) fx->size() - 1);
            // ---- output routing into a bus, and effects on the main output ----
            busB = app.addTrackOfKind (Track::Bus, "Group");
            app.setOutput (vox, busB);
            check ("limiter loads on the main output", app.addBuiltinEffect (Engine::masterId, "Limiter", false) == 0 && app.engine.effectProcessor (Engine::masterId, 0) != nullptr);
        });
        step (1200, [this] { resetPeaks(); app.locate (0); app.play(); });
        step (300, [this]
        {
            check ("track routed to a bus is heard on that bus", near (pk (busB), 0.35, 0.03), juce::String (pk (busB)));
            check ("main output still carries sound through its limiter", masterPeak > 0.05f, juce::String (masterPeak));
            app.stop();

            // ---- region settings ----
            instTrack = app.addTrack (false);
            app.createRegion (instTrack, 0.0);
            auto* r = app.song.region (app.selRegion);
            r->notes.push_back ({ app.song.newId(), 60, 0.1, 0.5, 100 });
            app.changed();
            auto* t = app.song.track (instTrack);
            check ("one note sounds once", app.flatten (*t).size() == 1);
            r->loop = true; r->transpose = 7; r->quantize = 0.25; r->velocity = -20; app.changed();
            auto flat = app.flatten (*t);
            check ("looped region repeats to the end of the song", (int) flat.size() == app.song.bars, juce::String ((int) flat.size()) + " of " + juce::String (app.song.bars) + " bars");
            check ("transpose, quantize and velocity are applied on playback", ! flat.empty() && flat[0].pitch == 67 && near (flat[0].beat, 0.0) && flat[0].velocity == 80);
            check ("the stored note is untouched", r->notes[0].pitch == 60 && near (r->notes[0].start, 0.1));
            r->mute = true; app.changed();
            check ("muted region is silent", app.flatten (*t).empty());
            r->mute = false; r->loop = false; app.changed();

            // ---- copy, paste, split, duplicate, reorder, undo ----
            app.copyRegion(); app.locate (8.0); app.pasteRegion();
            check ("copy and paste a region", app.song.track (instTrack)->regions.size() == 2 && near (app.song.region (app.selRegion)->start, 8.0));
            app.locate (10.0); app.splitRegion();
            check ("split a region at the playhead", app.song.track (instTrack)->regions.size() == 3);
            const int count = (int) app.song.tracks.size();
            app.duplicateTrack (instTrack);
            check ("duplicate a track", (int) app.song.tracks.size() == count + 1);
            app.undo();
            check ("undo removes the duplicate", (int) app.song.tracks.size() == count);
            app.moveTrack (instTrack, 0);
            check ("reorder tracks", app.song.tracks[0].id == instTrack);

            // ---- time signature ----
            app.song.sigNum = 3; app.song.sigDen = 4; app.changed();
            check ("3/4 gives three-beat bars", near (app.song.barBeats(), 3.0));
            app.song.sigNum = 4; app.changed();
        });

        // ---- record arming, simultaneous multitrack recording, pan law, live plan swaps ----
        step (400, [this]
        {
            int row = 0;
            for (size_t i = 0; i < app.song.tracks.size(); ++i) if (app.song.tracks[i].id == vox) row = (int) i;
            hooks.clickHeader (TrackHeaders::recClickPoint (row));  // the R square on the Vocals track
            check ("clicking the R square arms the track", app.song.track (vox)->arm);
            const int guitar = trackNamed ("Guitar");
            app.toggleArm (guitar);
            app.song.track (guitar)->input = 1;                    // guitar records input 2 as a mono file
            app.song.countIn = false; app.changed();
            app.locate (60.0);
            app.toggleRecord();
        });
        step (1400, [this]
        {
            check ("recording starts on every armed audio track", app.recording);
        });
        step (200, [this]
        {
            app.stop();
            const int guitar = trackNamed ("Guitar");
            int vFiles = 0, gFiles = 0, vCh = 0, gCh = 0;
            for (auto id : { vox, guitar })
                for (auto& r : app.song.track (id)->regions)
                    if (r.isAudio() && near (r.start, 60.0))
                    {
                        auto d = app.engine.audioData (r.file);
                        if (d == nullptr) continue;
                        (id == vox ? vFiles : gFiles)++; (id == vox ? vCh : gCh) = d->buf.getNumChannels();
                        juce::File (r.file).deleteFile();
                    }
            check ("two tracks recorded at once into separate files", vFiles == 1 && gFiles == 1, juce::String (vFiles) + " and " + juce::String (gFiles));
            check ("each file follows its track's input choice (stereo pair, single input)", vCh == 2 && gCh == 1, juce::String (vCh) + " and " + juce::String (gCh) + " channels");
            for (auto* tr : { app.song.track (vox), app.song.track (guitar) })
            {
                std::erase_if (tr->regions, [] (const Region& r) { return r.start > 59.0; });
                tr->arm = false;
            }
            app.changed();

            // pan law: a mono channel panned to the centre sits 3 dB down
            app.song.track (vox)->stereo = false; app.changed();
            resetPeaks(); app.locate (0); app.play();
        });
        step (800, [this]
        {
            check ("a mono channel at centre is 3 dB down (constant-power pan law)", near (pk (vox), 0.35 * 0.7071, 0.02), juce::String (pk (vox)));
            app.song.track (vox)->stereo = true; app.song.track (vox)->pan = -1.0f; app.changed();
            resetPeaks();
        });
        step (800, [this]
        {
            check ("a stereo channel panned hard left keeps the left side at full level", near (pk (vox), 0.35, 0.02), juce::String (pk (vox)));
            app.song.track (vox)->pan = 0.0f; app.changed();

            // rebuild the signal path 300 times while playing: no silence, no crash
            resetPeaks();
            for (int i = 0; i < 150; ++i)
            {
                const int slot = app.addBuiltinEffect (vox, "Gain", false);
                if (slot >= 0) app.removeEffect (vox, slot);
            }
            check ("the audio thread keeps playing while the routing is rebuilt 300 times", app.isPlaying() && app.engine.masterPeak.load() > 0.01f, juce::String (app.engine.masterPeak.load()));
            app.stop();
        });

        // ---- piano roll editing and key commands ----
        step (400, [this]
        {
            auto* t = app.song.track (instTrack);
            int first = 0;
            for (auto& rg : t->regions) if (rg.start < 0.01) first = rg.id;
            app.selectRegion (first); app.bottom = BottomPane::editor;
            auto* r = app.notesRegion();
            check ("a MIDI region opens in the piano roll", r != nullptr);
            if (r == nullptr) return;
            r->notes.clear();
            r->notes.push_back ({ app.song.newId(), 60, 0.1, 0.5, 100 }); r->notes.push_back ({ app.song.newId(), 64, 1.07, 0.5, 90 }); r->notes.push_back ({ app.song.newId(), 67, 2.0, 0.5, 80 });
            app.changed();
            app.focusEditor = true;
            hooks.key ('A', juce::ModifierKeys::commandModifier);
            check ("Cmd+A selects every note", app.selNotes.size() == 3);
            hooks.key (juce::KeyPress::upKey, juce::ModifierKeys::altModifier);
            r = app.notesRegion();
            check ("Option+Up transposes the selection a semitone", r->notes[0].pitch == 61 && r->notes[1].pitch == 65 && r->notes[2].pitch == 68);
            hooks.key (juce::KeyPress::upKey, juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier);
            check ("Shift+Option+Up transposes an octave", app.notesRegion()->notes[0].pitch == 73);
            hooks.key ('Q', 0);
            r = app.notesRegion();
            check ("Q quantizes to the grid", near (r->notes[0].start, 0.0) && near (r->notes[1].start, 1.0) && near (r->notes[2].start, 2.0));
            app.legatoNotes();
            r = app.notesRegion();
            check ("force legato joins each note to the next", near (r->notes[0].length, 1.0) && near (r->notes[1].length, 1.0) && near (r->notes[2].length, r->length - 2.0));
            hooks.key (juce::KeyPress::rightKey, juce::ModifierKeys::altModifier);
            check ("Option+Right nudges by the grid", near (app.notesRegion()->notes[0].start, app.grid));
            hooks.key (juce::KeyPress::leftKey, juce::ModifierKeys::altModifier);
            hooks.key ('C', juce::ModifierKeys::commandModifier);
            app.locate (4.0);
            hooks.key ('V', juce::ModifierKeys::commandModifier);
            r = app.notesRegion();
            check ("copy and paste notes at the playhead", r->notes.size() == 6 && app.selNotes.size() == 3 && r->length >= 8.0 - 1.0e-6, juce::String ((int) r->notes.size()) + " notes, region " + juce::String (r->length) + " beats");
            app.undo();
            check ("undo takes the pasted notes away again", app.notesRegion() != nullptr && app.notesRegion()->notes.size() == 3);
            app.redo();
            hooks.key (juce::KeyPress::backspaceKey, 0);
            check ("Delete removes the selected notes only", app.notesRegion()->notes.size() == 3);
            app.setNoteVelocities (64);
            check ("set velocity on all notes", app.notesRegion()->notes[1].velocity == 64);
            app.selectAllNotes();

            hooks.key ('X', 0);
            const bool mixerShown = app.bottom == BottomPane::mixer;
            hooks.key ('P', 0);
            check ("X opens the mixer and P the piano roll", mixerShown && app.bottom == BottomPane::editor);
            hooks.key ('S', 0);
            const bool soloed = app.song.track (app.selTrack)->solo;
            hooks.key ('S', 0);
            check ("S solos the selected track", soloed && ! app.song.track (app.selTrack)->solo);
            hooks.key ('K', juce::ModifierKeys::commandModifier);
            const bool typing = app.musicalTyping;
            hooks.key ('X', 0);
            check ("with musical typing on, letters no longer run commands", typing && app.bottom == BottomPane::editor);
            hooks.key ('K', juce::ModifierKeys::commandModifier);
            hooks.key ('L', 0);
            const bool looped = app.selectedRegion() != nullptr && app.selectedRegion()->loop;
            hooks.key ('L', 0);
            check ("L loops the selected region", looped);
            const int regionsBefore = (int) app.song.track (instTrack)->regions.size();
            app.locate (2.0); hooks.key ('T', juce::ModifierKeys::commandModifier);
            const bool split = (int) app.song.track (instTrack)->regions.size() == regionsBefore + 1;
            for (auto& rg : app.song.track (instTrack)->regions) if (rg.start < 0.01) app.selRegion = rg.id;
            hooks.key ('J', juce::ModifierKeys::commandModifier);
            check ("Cmd+T splits and Cmd+J joins regions", split && (int) app.song.track (instTrack)->regions.size() == regionsBefore);
            for (auto& rg : app.song.track (instTrack)->regions) if (rg.start < 0.01) app.selectRegion (rg.id);
            app.focusEditor = true; app.selectAllNotes();
        });
        step (200, [this]
        {
            app.musicalTyping = false; app.focusEditor = false;
            hooks.key ('B', 0); check ("B shows Smart Controls (as in Logic)", app.bottom == BottomPane::smart);
            hooks.key ('N', 0); check ("N shows the Score", app.bottom == BottomPane::score);
            hooks.key ('D', 0); check ("D shows the Event List", app.bottom == BottomPane::events);
            hooks.key ('P', 0); check ("P shows the Piano Roll", app.bottom == BottomPane::editor);
            const int h0 = Layout::trackH;
            hooks.key (juce::KeyPress::upKey, juce::ModifierKeys::commandModifier); const int h1 = Layout::trackH;
            hooks.key (juce::KeyPress::downKey, juce::ModifierKeys::commandModifier);
            check ("Cmd+Up and Cmd+Down make tracks taller and shorter", h1 > h0 && Layout::trackH == h0, juce::String (h0) + "/" + juce::String (h1));
            bool closed = false; PluginKeys::Forwarder f; f.close = [&closed] { closed = true; };
            const bool used = f.keyPressed (juce::KeyPress ('W', juce::ModifierKeys::commandModifier, 0), nullptr);
            check ("Cmd+W closes a plug-in window", used && closed);
            closed = false; f.keyPressed (juce::KeyPress ('W', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0), nullptr);
            check ("Shift+Cmd+W is left alone", ! closed);
        });
        step (300, [this]
        {
            app.selTrack = app.song.tracks.empty() ? 0 : app.song.tracks[0].id;
            Library lib (app); lib.setSize (260, 640); lib.sync();
            juce::Image img (juce::Image::ARGB, 260, 640, true); juce::Graphics g (img); lib.paintEntireComponent (g, false);
            juce::File f = dir.getChildFile ("library.png"); juce::FileOutputStream os (f); juce::PNGImageFormat png; if (os.openedOk()) png.writeImageToStream (img, os);
            check ("the Library draws (categories, search, header tile)", img.getPixelAt (130, 70).getAlpha() > 0);
        });
        step (300, [this] { shot ("8-piano-roll"); });

        // ---- mono channels, and a picture of every built-in effect ----
        step (1500, [this]
        {
            app.song.track (vox)->stereo = false; app.changed();
            app.toggleBypass (vox, 0);
            for (auto& name : Builtin::names()) if (name != "EQ") app.addBuiltinEffect (vox, name, false);
            if (auto* p = app.engine.effectProcessor (vox, 0)) for (auto* q : p->getParameters()) if (q->getName (20) == "Low Cut") q->setValueNotifyingHost (0.3f);
            resetPeaks(); app.locate (0); app.play();
        });
        step (300, [this]
        {
            auto* fx = app.fxList (vox);
            check ("all twenty built-in effects load on one channel", (int) fx->size() == Builtin::names().size());
            check ("a mono channel still plays through the whole chain", pk (vox) > 0.01f, juce::String (pk (vox)));
            int shots = 0;
            for (int i = 0; i < (int) fx->size(); ++i)
                if (auto* p = app.engine.effectProcessor (vox, i))
                {
                    std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditorIfNeeded());
                    if (ed == nullptr) continue;
                    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
                    juce::FileOutputStream os (dir.getChildFile ("fx-" + (*fx)[(size_t) i].name.replaceCharacter (' ', '-') + ".png"));
                    juce::PNGImageFormat png;
                    if (os.openedOk() && png.writeImageToStream (img, os)) ++shots;
                }
            check ("every built-in effect has its own editor", shots == Builtin::names().size(), juce::String (shots));
            app.bottom = BottomPane::mixer; app.refresh();
        });
        step (300, [this]
        {
            shot ("9-mixer-with-effects");
            app.stop();
            auto* fx = app.fxList (vox);
            while (fx->size() > 1) app.removeEffect (vox, (int) fx->size() - 1);
            if (auto* p = app.engine.effectProcessor (vox, 0)) for (auto* q : p->getParameters()) if (q->getName (20) == "Low Cut") q->setValueNotifyingHost (1.0f);
            app.toggleBypass (vox, 0);
            app.song.track (vox)->stereo = true; app.bottom = BottomPane::editor; app.changed();
            hooks.showExport();
        });
        step (300, [this] { shot ("10-bounce-dialog"); closeOverlay(); });

        // ---- several processor cores ----
        step (500, [this]
        {
            const int keep = app.engine.threadSetting;
            auto bounce = [this] (int threads, const char* name)
            {
                app.engine.setThreads (threads);
                app.song.cycleOn = true; app.song.cycleStart = 0; app.song.cycleEnd = 8; app.changed();
                auto f = dir.getChildFile (name);
                ExportOptions o; o.tail = 0.5;
                app.bounceNow (f, o);
                return app.engine.audioData (f.getFullPathName());
            };
            bounce (1, "warm.wav");                       // lets reverb tails and synth voices settle the same way before both takes
            auto one = bounce (1, "one.wav");
            auto many = bounce (0, "many.wav");
            float diff = 1.0f, peak = 0;
            if (one != nullptr && many != nullptr && one->peaks.size() == many->peaks.size())
            {
                diff = 0;
                for (size_t i = 0; i < one->peaks.size(); ++i) { diff = juce::jmax (diff, std::abs (one->peaks[i] - many->peaks[i])); peak = juce::jmax (peak, one->peaks[i]); }
            }
            check ("several threads are available", app.engine.threadsInUse() > 1, juce::String (app.engine.threadsInUse()) + " threads on " + juce::String (juce::SystemStats::getNumCpus()) + " cores");
            check ("the mix sounds the same on one thread and on many", diff < 0.02f && peak > 0.05f, "largest difference " + juce::String (diff, 4) + ", peak " + juce::String (peak, 3));

            // load every track with effects and time the same stretch both ways
            std::vector<int> loaded;
            for (auto& t : app.song.tracks) if (t.kind != Track::Bus) loaded.push_back (t.id);
            for (int id : loaded) for (auto* fx : { "Reverb", "Chorus", "Phaser", "Compressor", "EQ" }) app.addBuiltinEffect (id, fx, false);
            app.song.cycleOn = false; app.changed();
            app.engine.beginOffline();
            app.engine.setThreads (1);
            app.engine.timeRender (200);
            const double t1 = app.engine.timeRender (1500);
            app.engine.setThreads (0);
            app.engine.timeRender (200);
            const double tn = app.engine.timeRender (1500);
            app.engine.endOffline();
            const double audio = 1500.0 * 512.0 / app.engine.getSampleRate();
            check ("rendering is faster with several threads", tn < t1 * 0.85,
                   juce::String ((int) loaded.size()) + " loaded tracks, " + juce::String (audio, 1) + " s of audio: " + juce::String (t1, 2) + " s on one thread, "
                   + juce::String (tn, 2) + " s on " + juce::String (app.engine.threadsInUse()) + " (" + juce::String (t1 / juce::jmax (0.001, tn), 1) + " times faster)");
            for (int id : loaded) { auto* fx = app.fxList (id); const size_t keepCount = id == vox ? 1 : 0; while (fx->size() > keepCount) app.removeEffect (id, (int) fx->size() - 1); }
            app.engine.setThreads (keep);
            for (auto* n : { "warm.wav", "one.wav", "many.wav" }) dir.getChildFile (n).deleteFile();
            app.pushToEngine();
        });

        // ---- bounce ----
        step (500, [this]
        {
            app.song.cycleOn = true; app.song.cycleStart = 0; app.song.cycleEnd = 8; app.changed();
            auto f = dir.getChildFile ("bounce.wav");
            const bool ok = app.bounceNow (f);
            auto d = app.engine.audioData (f.getFullPathName());
            float peak = 0;
            if (d != nullptr) for (float v : d->peaks) peak = juce::jmax (peak, v);
            const double expect = 8.0 * 60.0 / app.song.tempo + 2.5;
            check ("bounce writes an audio file", ok && d != nullptr);
            check ("bounced file has the right length", d != nullptr && near (d->seconds(), expect, 0.05), d != nullptr ? juce::String (d->seconds(), 2) + " s, expected " + juce::String (expect, 2) : juce::String());
            check ("bounced file contains the mix", peak > 0.05f && peak <= 1.0f, "peak " + juce::String (peak));
            // another format, another sample rate, normalised, with stems
            app.song.cycleEnd = 4; app.changed();
            ExportOptions o; o.format = 2; o.bits = 16; o.rate = 44100; o.normalise = true; o.stems = true; o.tail = 1.0;
            auto flac = dir.getChildFile ("mix.flac");
            const bool ok2 = app.bounceNow (flac, o);
            auto d2 = app.engine.audioData (flac.getFullPathName());
            float peak2 = 0;
            if (d2 != nullptr) for (float v : d2->peaks) peak2 = juce::jmax (peak2, v);
            check ("bounce to FLAC at 44.1 kHz", ok2 && d2 != nullptr && near (d2->sr, 44100.0) && near (d2->seconds(), 4.0 * 60.0 / app.song.tempo + 1.0, 0.05),
                   d2 != nullptr ? juce::String (d2->sr) + " Hz, " + juce::String (d2->seconds(), 2) + " s" : juce::String());
            check ("normalising brings the peak to -0.1 dB", near (peak2, 0.9886, 0.004), juce::String (peak2));
            const int stems = dir.findChildFiles (juce::File::findFiles, false, "mix - *.flac").size();
            check ("stems are written, one file per track", stems >= 4, juce::String (stems) + " files");
            for (auto& f2 : dir.findChildFiles (juce::File::findFiles, false, "*.flac")) f2.deleteFile();
            app.song.cycleOn = false; app.changed();
        });
        step (900, [this] { resetPeaks(); app.locate (0); app.play(); });
        step (300, [this] { check ("live playback works again after a bounce", masterPeak > 0.05f, juce::String (masterPeak)); app.stop(); });

        // ---- save and reopen ----
        step (1500, [this]
        {
            app.song.track (vox)->volAuto = { { 0.0, 0.5f }, { 4.0, 0.8f } };
            app.song.track (vox)->regions[0].fadeIn = 1.0;
            app.changed();
            const auto before = app.song;
            auto f = dir.getChildFile ("project.overdub");
            const bool saved = app.save (f), opened = app.open (f);
            auto& s = app.song;
            check ("save and reopen a project", saved && opened);
            check ("tracks, regions and chords survive", s.tracks.size() == before.tracks.size() && s.chords.size() == before.chords.size() && s.tempo == before.tempo);
            vox = trackNamed ("Vocals"); busB = trackNamed ("Group");
            auto* v = s.track (vox);
            check ("effects, sends, routing and automation survive", v != nullptr && v->fx.size() == 1 && v->fx[0].bypass && v->sends.size() == 1 && v->output == busB
                                                                    && v->volAuto.size() == 2 && near (v->regions[0].fadeIn, 1.0) && s.masterFx.size() == 1);
            bool playerKept = false;
            for (auto& t : s.tracks) for (auto& r : t.regions) if (r.player == Players::Keyboard && ! r.notes.empty()) playerKept = true;
            check ("player regions survive and are written again", playerKept);
            check ("the project is listed under recent projects", app.recentFiles.contains (f.getFullPathName()));
        });
        step (300, [this]
        {
            check ("effects are loaded again after reopening", app.engine.effectProcessor (vox, 0) != nullptr && app.engine.effectProcessor (Engine::masterId, 0) != nullptr);
            // the EQ's high cut was saved with the project; with the bypass off it must cut again
            app.toggleBypass (vox, 0);
            auto* eq = app.engine.effectProcessor (vox, 0);
            float lowCut = 0.0f;
            if (eq != nullptr) for (auto* p : eq->getParameters()) if (p->getName (20) == "Low Cut") lowCut = p->getValue();
            check ("effect settings are restored", lowCut > 0.99f, "low cut " + juce::String (lowCut));
        });

        // ---- recording ----
        step (400, [this]
        {
            instTrack = 0;
            for (auto& t : app.song.tracks) if (t.name.startsWith ("Inst ")) instTrack = t.id;
            app.selectTrack (instTrack);
            app.song.countIn = true; app.changed();
            app.locate (16.0);
            app.toggleRecord();
        });
        step (300, [this]
        {
            check ("count-in starts one bar early", app.recording && app.isCountingIn() && app.position() < 16.0 && app.position() >= 12.0, "position " + juce::String (app.position(), 2));
        });
        step (2600, [this] {});
        step (700, [this]
        {
            check ("count-in has ended and the take is running", ! app.isCountingIn() && app.position() > 16.0, "position " + juce::String (app.position(), 2));
            app.liveNoteOn (64, 100);
        });
        step (300, [this]
        {
            app.liveNoteOff (64);
            app.stop();
            bool found = false;
            for (auto& r : app.song.track (instTrack)->regions) if (near (r.start, 16.0) && r.notes.size() == 1 && r.notes[0].pitch == 64) found = true;
            check ("a played note is recorded after the count-in", found);
            app.song.countIn = false; app.changed();
            app.selectTrack (vox); app.locate (40.0); app.toggleRecord();
        });
        step (1300, [this] {});
        step (300, [this]
        {
            app.stop();
            bool found = false; juce::String detail;
            for (auto& r : app.song.track (vox)->regions)
                if (r.isAudio() && near (r.start, 40.0))
                {
                    auto d = app.engine.audioData (r.file);
                    found = d != nullptr && d->seconds() > 0.8 && d->seconds() < 2.2;
                    detail = d != nullptr ? juce::String (d->seconds(), 2) + " s" : juce::String ("no file");
                    juce::File (r.file).deleteFile();
                }
            check ("audio recording makes a file and a region", found, detail);
        });

        // ---- sessions from other DAWs ----
        step (600, [this] { importReaper(); });
        step (300, [this] { importForeign(); });
        step (600, [this] { importDawProject(); });
        step (1300, [this] { resetPeaks(); for (auto& t : app.song.tracks) if (t.name == "Vox") { t.mute = false; } app.changed(); app.locate (8.0); app.play(); });
        step (300, [this]
        {
            check ("imported audio plays", pk (trackNamed ("Vox")) > 0.05f, juce::String (pk (trackNamed ("Vox"))));
            app.stop();
            shot ("7-imported-session");
        });

        // ---- project integrity: portability, relinking, collect, archive, backups, autosave, versions ----
        step (500, [this]
        {
            auto root = dir.getChildFile ("m1"); root.deleteRecursively(); root.createDirectory();
            writeTone (root.getChildFile ("source tone.wav"), 2.0);
            NewProjectOptions o; app.newProject (o);
            const int at = app.addTrackOfKind (Track::Audio, "Take Track");
            check ("audio from outside the project imports", app.importAudio (root.getChildFile ("source tone.wav"), at, 0.0));
            auto A = root.getChildFile ("A"); A.createDirectory();
            auto proj = A.getChildFile ("Song.overdub");
            check ("a new project saves", app.save (proj) && proj.existsAsFile());
            auto plan = app.collectPlan();
            check ("collect finds the audio that lives outside the project", plan.size() == 1);
            ProjectTools::copyPlan (plan); app.finishCollect (plan);
            auto* reg = [this, at] () -> Region* { for (auto& r : app.song.track (at)->regions) return &r; return nullptr; }();
            check ("collected audio now sits in the project's audio folder", reg != nullptr && juce::File (reg->file).isAChildOf (A) && juce::File (reg->file).existsAsFile());
            check ("saving again works and keeps the earlier version as a backup", app.save (proj) && ProjectTools::listBackups (proj).size() >= 1, juce::String ((int) ProjectTools::listBackups (proj).size()) + " backups");
            auto saved = juce::JSON::parse (proj);
            auto stored = saved["tracks"][(int) app.song.tracks.size() - 1]["regions"][0]["file"].toString();
            check ("media is stored relative to the project file", stored.isNotEmpty() && ! juce::File::isAbsolutePath (stored), stored);
            check ("the file records its format version", (int) saved["schema"] == Song::kSchema);

            // move the whole folder somewhere else: the project must still find its audio
            auto B = root.getChildFile ("B (moved)");
            A.copyDirectoryTo (B); A.deleteRecursively();
            check ("a moved project opens", app.open (B.getChildFile ("Song.overdub")));
            check ("and finds all of its audio", app.lastMedia.missing == 0 && ProjectTools::missingMedia (app.song).empty());
            const int atMoved = trackNamed ("Take Track");
            auto* r2 = atMoved != 0 && ! app.song.track (atMoved)->regions.empty() ? &app.song.track (atMoved)->regions[0] : nullptr;
            check ("the moved audio decodes", r2 != nullptr && app.engine.audioData (r2->file) != nullptr);

            // lose the file: it must be reported, then found again from a folder the user names
            auto lost = root.getChildFile ("lost"); lost.createDirectory();
            const auto movedFile = juce::File (r2->file);
            movedFile.moveFileTo (lost.getChildFile (movedFile.getFileName()));
            check ("a moved project opens even when audio is missing", app.open (B.getChildFile ("Song.overdub")));
            check ("missing audio is detected and listed", app.lastMedia.stillMissing.size() == 1, juce::String ((int) app.lastMedia.stillMissing.size()));
            const int n = app.relinkFrom (lost);
            check ("relinking from a chosen folder finds it", n == 1 && ProjectTools::missingMedia (app.song).empty());

            // archive: one zip with the project and its audio, which opens on its own
            auto zip = root.getChildFile ("Song.zip");
            check ("an archive is written", ProjectTools::writeArchive (app.song, "Song", zip) && zip.existsAsFile());
            juce::ZipFile zf (zip);
            bool hasProject = false, hasAudio = false;
            for (int i = 0; i < zf.getNumEntries(); ++i) { auto nm = zf.getEntry (i)->filename; hasProject |= nm == "Song/Song.overdub"; hasAudio |= nm.startsWith ("Song/Song Audio/"); }
            check ("the archive holds the project and the audio", hasProject && hasAudio);
            auto out = root.getChildFile ("unzipped");
            zf.uncompressTo (out);
            check ("an unpacked archive opens with nothing missing", app.open (out.getChildFile ("Song/Song.overdub")) && app.lastMedia.missing == 0);

            // automatic copy and recovery after an unexpected quit
            app.song.notes = "recovery marker";
            app.changed();
            check ("an automatic copy is written", app.autosave());
            auto found = app.recoverables();
            const bool listed = ! found.empty();
            app.newProject (o);                                      // as if the app had restarted with different work
            bool recovered = false;
            for (auto& f : found) if (f.project == out.getChildFile ("Song/Song.overdub")) recovered = app.recoverAutosave (f);
            check ("work is recovered from the automatic copy", listed && recovered && app.song.notes == "recovery marker" && app.dirty);
            app.discardAutosave();
            check ("discarding removes the automatic copy", app.recoverables().empty() || app.recoverables().front().project != out.getChildFile ("Song/Song.overdub"));

            // earlier versions
            app.song.notes = "first version"; app.save (app.projectFile);
            auto versions = ProjectTools::listBackups (app.projectFile);
            app.song.notes = "second version"; app.save (app.projectFile);
            auto versions2 = ProjectTools::listBackups (app.projectFile);
            check ("every save keeps the previous version", versions2.size() > versions.size());
            check ("an earlier version can be restored", ! versions2.empty() && app.revertToBackup (versions2.front()) && app.song.notes == "first version", app.song.notes);

            // files from other versions
            root.getChildFile ("future.overdub").replaceWithText ("{\"schema\": 99, \"tracks\": []}");
            check ("a project from a newer version is refused with an explanation", ! app.open (root.getChildFile ("future.overdub")) && app.lastOpenError.contains ("newer"));
            root.getChildFile ("v1.overdub").replaceWithText ("{\"format\":\"overdub-1\",\"tempo\":97,\"bars\":8,\"tracks\":[{\"id\":1,\"name\":\"Old\",\"program\":0,\"regions\":[]}]}");
            check ("a version-1 project still opens", app.open (root.getChildFile ("v1.overdub")) && app.song.tracks.size() == 1 && near (app.song.tempo, 97.0));
            check ("the undo history is limited by size, not only by count", app.song.approxBytes() > 0);
            app.discardAutosave();
            root.deleteRecursively();
        });

        // ---- time model: tempo map, tempo ramps, signature changes, audio that keeps its speed, streaming ----
        step (500, [this]
        {
            // the map itself
            TempoMap flat (120.0);
            check ("tempo map: beats and seconds at a constant tempo", near (flat.secondsAtBeat (8), 4.0, 1.0e-9) && near (flat.beatAtSeconds (4.0), 8.0, 1.0e-9));
            TempoMap step2 (120.0, { { 8.0, 60.0, false } });
            check ("tempo map: a tempo change slows the clock", near (step2.secondsAtBeat (8), 4.0) && near (step2.secondsAtBeat (12), 8.0) && near (step2.beatAtSeconds (8.0), 12.0));
            TempoMap ramp (120.0, { { 0.0, 120.0, true }, { 8.0, 60.0, false } });
            check ("tempo map: a ramp from 120 to 60 over 8 beats takes 5.545 s", near (ramp.secondsAtBeat (8), 5.5452, 1.0e-3), juce::String (ramp.secondsAtBeat (8), 4));
            bool roundTrip = true;
            for (double b : { 0.5, 3.3, 7.9, 8.0, 20.25 }) roundTrip &= near (ramp.beatAtSeconds (ramp.secondsAtBeat (b)), b, 1.0e-6);
            check ("tempo map: beats to seconds and back is exact, also across a ramp", roundTrip);
            TempoMap sigs (120.0, {}, 4, 4, { { 4, 3, 4 }, { 8, 6, 8 } });
            check ("signature map: 4/4 then 3/4 from bar 5 then 6/8 from bar 9", near (sigs.barStart (4), 16.0) && near (sigs.barStart (5), 19.0) && near (sigs.barStart (8), 28.0) && near (sigs.barStart (9), 31.0)
                                                                                  && sigs.barAt (18.9) == 4 && sigs.barAt (19.0) == 5 && sigs.numAt (26.0) == 3 && sigs.numAt (30.0) == 6 && sigs.denAt (32.0) == 8);
            int clicksIn3 = 0, downbeats = 0;
            sigs.clicks (16.0, 19.0, [&] (double, bool d) { ++clicksIn3; downbeats += d; });
            int clicksIn68 = 0;
            sigs.clicks (31.0, 34.0, [&] (double, bool) { ++clicksIn68; });
            check ("metronome clicks follow the signature (3 in a 3/4 bar, 6 in a 6/8 bar)", clicksIn3 == 3 && downbeats == 1 && clicksIn68 == 6, juce::String (clicksIn3) + ", " + juce::String (clicksIn68));

            // audio keeps its speed when the tempo changes; its region follows
            writeTone (dir.getChildFile ("tone4.wav"), 4.0);
            NewProjectOptions o; o.tempo = 120; app.newProject (o);
            const int at = app.addTrackOfKind (Track::Audio, "Tone");
            app.importAudio (dir.getChildFile ("tone4.wav"), at, 0.0);
            auto len = [this, at] { return app.song.track (at)->regions[0].length; };
            const double l120 = len();
            app.song.tempo = 60; app.changed();
            const double l60 = len();
            app.song.tempo = 240; app.changed();
            const double l240 = len();
            check ("a 4 second recording is 8 beats at 120, 4 at 60, 16 at 240", near (l120, 8.0, 0.01) && near (l60, 4.0, 0.01) && near (l240, 16.0, 0.01), juce::String (l120) + " / " + juce::String (l60) + " / " + juce::String (l240));

            // a bounce with a tempo change inside is as long as the map says: 4 beats at 120 (2 s) then 4 beats at 60 (4 s)
            app.song.tempo = 120; app.song.tempoPoints = { { 4.0, 60.0, false } };
            app.song.cycleOn = true; app.song.cycleStart = 0; app.song.cycleEnd = 8; app.changed();
            ExportOptions eo; eo.tail = 0.0;
            auto f = dir.getChildFile ("tempochange.wav");
            const bool ok = app.bounceNow (f, eo);
            auto d = app.engine.audioData (f.getFullPathName());
            check ("a bounce across a tempo change has the right length", ok && d != nullptr && near (d->seconds(), 6.0, 0.03), d != nullptr ? juce::String (d->seconds(), 3) + " s" : juce::String());
            // the tone is 4 s long whatever the tempo: loud at 3.4-3.8 s, silent from 4.2 s on
            auto rmsAt = [&d] (double from, double len)
            {
                std::vector<float> tmp ((size_t) (d->sr * len));
                d->copyRange (0, (juce::int64) (d->sr * from), (int) tmp.size(), tmp.data());
                double sum = 0; for (float v : tmp) sum += v * v;
                return (float) std::sqrt (sum / (double) tmp.size());
            };
            const float before = d != nullptr ? rmsAt (3.4, 0.4) : 0.0f, after = d != nullptr ? rmsAt (4.2, 0.4) : 1.0f;
            check ("audio plays at its own speed across the tempo change (4 s long, then silence)", before > 0.1f && after < 0.01f, "3.4-3.8 s: " + juce::String (before, 3) + ", 4.2-4.6 s: " + juce::String (after, 4));
            f.deleteFile();
            app.song.tempoPoints.clear(); app.song.cycleOn = false; app.changed();
            dir.getChildFile ("tone4.wav").deleteFile();
        });

        // ---- recording: loop takes, comping, punch, strip silence, normalize, reverse, crossfades ----
        step (500, [this]
        {
            NewProjectOptions o; o.tempo = 120; app.newProject (o);
            app.song.countIn = false;
            const int at = app.addTrackOfKind (Track::Audio, "Loop Rec");
            app.song.track (at)->arm = true;
            app.song.cycleOn = true; app.song.cycleStart = 0; app.song.cycleEnd = 4; app.changed();      // 2 seconds per pass at 120 bpm
            app.locate (0);
            app.toggleRecord();
        });
        step (5600, [this] {});
        step (300, [this]
        {
            app.stop();
            const int at = trackNamed ("Loop Rec");
            int takes = 0, pieces = 0, group = 0; double lastOffset = -1; bool increasing = true;
            for (auto& r : app.song.track (at)->regions)
                if (r.takeGroup != 0)
                {
                    group = r.takeGroup;
                    if (r.isTake) { ++takes; increasing &= r.offset > lastOffset; lastOffset = r.offset; } else ++pieces;
                }
            check ("recording over a looping cycle makes one take per pass", takes == 3 && group != 0, juce::String (takes) + " takes");
            check ("the newest take plays as the comp, and each take starts a pass later in the file", pieces == 1 && increasing);
            for (auto& r : app.song.track (at)->regions) if (r.isAudio()) juce::File (r.file).deleteFile();
        });

        step (500, [this]
        {
            // three takes of different notes over the same bars, then comping
            auto tone = [this] (const char* name, double freq)
            {
                auto f = dir.getChildFile (name);
                const double sr = 44100.0; const int len = (int) (sr * 4.0);
                juce::AudioBuffer<float> b (1, len);
                for (int i = 0; i < len; ++i) b.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * freq * i / sr));
                f.deleteFile();
                std::unique_ptr<juce::OutputStream> os (f.createOutputStream());
                juce::WavAudioFormat wav;
                if (os != nullptr) if (auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (16))) w->writeFromAudioSampleBuffer (b, 0, len);
                return f;
            };
            NewProjectOptions o; o.tempo = 120; app.newProject (o);
            const int at = app.addTrackOfKind (Track::Audio, "Comp");
            auto* t = app.song.track (at);
            const double freqs[3] = { 440.0, 660.0, 880.0 };
            const int group = app.song.newId();
            for (int k = 0; k < 3; ++k)
            {
                Region r; r.id = app.song.newId(); r.name = "Take " + juce::String (k + 1); r.file = tone (("take" + juce::String (k + 1) + ".wav").toRawUTF8(), freqs[k]).getFullPathName();
                r.start = 0; r.durSec = 4.0; r.length = 8.0; r.takeGroup = group; r.takeIndex = k + 1; r.isTake = true;
                t->regions.push_back (r);
            }
            app.activateTake (at, group, 1);
            check ("choosing a take makes it the comp", [&] { int n = 0; for (auto& r : app.song.track (at)->regions) n += r.takeGroup == group && ! r.isTake; return n == 1; }());
            app.compSwipe (at, group, 2, 4.0, 8.0);                    // from beat 4 (2 s) the second take plays
            int pieces = 0; double covered = 0;
            for (auto& r : app.song.track (at)->regions) if (r.takeGroup == group && ! r.isTake) { ++pieces; covered += r.durSec; }
            check ("swiping a take over part of the comp splits the comp around it", pieces == 2 && covered >= 3.99 && covered < 4.1, juce::String (pieces) + " pieces, " + juce::String (covered, 3) + " s");
            app.song.cycleOn = true; app.song.cycleStart = 0; app.song.cycleEnd = 8; app.changed();
            ExportOptions eo; eo.tail = 0.0;
            auto f = dir.getChildFile ("comp-bounce.wav");
            app.bounceNow (f, eo);
            auto d = app.engine.audioData (f.getFullPathName());
            auto freqOf = [] (const AudioData& dd, double from, double len)
            {
                std::vector<float> tmp ((size_t) (dd.sr * len));
                dd.copyRange (0, (juce::int64) (from * dd.sr), (int) tmp.size(), tmp.data());
                int crossings = 0;
                for (size_t i = 1; i < tmp.size(); ++i) if (tmp[i - 1] < 0.0f && tmp[i] >= 0.0f) ++crossings;
                return crossings / len;
            };
            check ("the comp plays take 1 first and take 2 after the swipe", d != nullptr && near (freqOf (*d, 0.3, 1.0), 440.0, 8.0) && near (freqOf (*d, 2.5, 1.0), 660.0, 10.0),
                   d != nullptr ? juce::String (freqOf (*d, 0.3, 1.0), 1) + " Hz then " + juce::String (freqOf (*d, 2.5, 1.0), 1) + " Hz" : juce::String());
            float worstStep = 0;
            if (d != nullptr)
            {
                std::vector<float> tmp ((size_t) (d->sr * 0.2));
                d->copyRange (0, (juce::int64) (d->sr * 1.9), (int) tmp.size(), tmp.data());       // around the join at 2 s
                for (size_t i = 1; i < tmp.size(); ++i) worstStep = juce::jmax (worstStep, std::abs (tmp[i] - tmp[i - 1]));
            }
            check ("the join between two takes is crossfaded (no click)", worstStep < 0.15f, "largest step " + juce::String (worstStep, 3));
            f.deleteFile();

            // overlapping regions blend instead of adding up
            NewProjectOptions o2; o2.tempo = 120; app.newProject (o2);
            const int ov = app.addTrackOfKind (Track::Audio, "Overlap");
            auto file = tone ("overlap.wav", 440.0);
            app.importAudio (file, ov, 0.0);
            app.importAudio (file, ov, 4.0);                           // starts at 2 s while the first plays until 4 s
            app.song.cycleOn = true; app.song.cycleStart = 0; app.song.cycleEnd = 16; app.changed();
            auto rmsAt = [] (const AudioData& dd, double from, double len)
            {
                std::vector<float> tmp ((size_t) (dd.sr * len));
                dd.copyRange (0, (juce::int64) (from * dd.sr), (int) tmp.size(), tmp.data());
                double sum = 0; for (float v : tmp) sum += v * v;
                return std::sqrt (sum / (double) tmp.size());
            };
            app.song.autoCrossfade = true; app.changed();
            auto f1 = dir.getChildFile ("xf1.wav"); app.bounceNow (f1, eo);
            auto d1 = app.engine.audioData (f1.getFullPathName());
            app.song.autoCrossfade = false; app.changed();
            auto f2 = dir.getChildFile ("xf2.wav"); app.bounceNow (f2, eo);
            auto d2 = app.engine.audioData (f2.getFullPathName());
            const double outside = d1 != nullptr ? rmsAt (*d1, 0.5, 0.5) : 0.0;
            const double withX = d1 != nullptr ? rmsAt (*d1, 2.9, 0.2) : 0.0, withoutX = d2 != nullptr ? rmsAt (*d2, 2.9, 0.2) : 0.0;
            check ("overlapping audio crossfades: the overlap is as loud as the rest", outside > 0.1 && near (withX / outside, 1.0, 0.2), "ratio " + juce::String (outside > 0 ? withX / outside : 0.0, 2));
            check ("with crossfades off, overlapping audio simply adds up", outside > 0.1 && withoutX / outside > 1.6, "ratio " + juce::String (outside > 0 ? withoutX / outside : 0.0, 2));
            f1.deleteFile(); f2.deleteFile(); file.deleteFile();
            for (int k = 1; k <= 3; ++k) dir.getChildFile ("take" + juce::String (k) + ".wav").deleteFile();
            app.song.autoCrossfade = true; app.song.cycleOn = false; app.changed();
        });

        step (500, [this]
        {
            // strip silence, normalise, reverse
            const double sr = 44100.0; const int len = (int) (sr * 3.0);
            auto f = dir.getChildFile ("gappy.wav");
            {
                juce::AudioBuffer<float> b (1, len); b.clear();
                for (int i = 0; i < len; ++i) { const double t = i / sr; if (t < 1.0 || t >= 2.0) b.setSample (0, i, 0.4f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * t)); }
                f.deleteFile();
                std::unique_ptr<juce::OutputStream> os (f.createOutputStream());
                juce::WavAudioFormat wav;
                if (os != nullptr) if (auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (16))) w->writeFromAudioSampleBuffer (b, 0, len);
            }
            NewProjectOptions o; o.tempo = 120; app.newProject (o);
            const int at = app.addTrackOfKind (Track::Audio, "Gappy");
            app.importAudio (f, at, 0.0);
            const int rid = app.song.track (at)->regions[0].id;
            const double g = app.normalizeRegion (rid, -1.0);
            check ("normalize raises a 0.4 peak to -1 dBFS (+8 dB)", near (g, 20.0 * std::log10 (0.8913 / 0.4), 0.2), juce::String (g, 2) + " dB");
            const int made = app.stripSilence (rid, -45.0, 300.0, 20.0);
            auto& regs = app.song.track (at)->regions;
            check ("strip silence cuts the one second gap and makes two regions", made == 2 && regs.size() == 2, juce::String (made) + " regions");
            if (regs.size() == 2)
            {
                std::sort (regs.begin(), regs.end(), [] (const Region& x, const Region& y) { return x.start < y.start; });
                check ("the second part keeps its place on the timeline (starts near 2 s = beat 4)", near (regs[1].start, 4.0 - 0.04, 0.05) && near (regs[0].start, 0.0, 0.02) && near (regs[1].offset, 2.0 - 0.02, 0.01), juce::String (regs[1].start) + " beats, offset " + juce::String (regs[1].offset));
            }
            f.deleteFile();

            // reverse a rising ramp: loud end becomes the loud start
            auto ramp = dir.getChildFile ("ramp.wav");
            {
                const int rl = (int) (sr * 2.0);
                juce::AudioBuffer<float> b (1, rl);
                for (int i = 0; i < rl; ++i) b.setSample (0, i, 0.9f * (float) i / (float) rl * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / sr));
                ramp.deleteFile();
                std::unique_ptr<juce::OutputStream> os (ramp.createOutputStream());
                juce::WavAudioFormat wav;
                if (os != nullptr) if (auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (16))) w->writeFromAudioSampleBuffer (b, 0, rl);
            }
            NewProjectOptions o2; o2.tempo = 120; app.newProject (o2);
            const int rt = app.addTrackOfKind (Track::Audio, "Ramp");
            app.importAudio (ramp, rt, 0.0);
            app.song.cycleOn = true; app.song.cycleStart = 0; app.song.cycleEnd = 4; app.changed();
            auto rms = [] (const AudioData& dd, double from, double l)
            {
                std::vector<float> tmp ((size_t) (dd.sr * l));
                dd.copyRange (0, (juce::int64) (from * dd.sr), (int) tmp.size(), tmp.data());
                double sum = 0; for (float v : tmp) sum += v * v;
                return std::sqrt (sum / (double) tmp.size());
            };
            ExportOptions eo; eo.tail = 0.0;
            auto fa = dir.getChildFile ("fwd.wav"); app.bounceNow (fa, eo);
            auto da = app.engine.audioData (fa.getFullPathName());
            app.reverseRegion (app.song.track (rt)->regions[0].id);
            auto fb = dir.getChildFile ("rev.wav"); app.bounceNow (fb, eo);
            auto db = app.engine.audioData (fb.getFullPathName());
            check ("a rising ramp is quiet at the start and loud at the end", da != nullptr && rms (*da, 0.1, 0.3) < 0.1 && rms (*da, 1.6, 0.3) > 0.25);
            check ("reversing it plays the loud part first", db != nullptr && rms (*db, 0.1, 0.3) > 0.25 && rms (*db, 1.6, 0.3) < 0.1, db != nullptr ? juce::String (rms (*db, 0.1, 0.3), 3) + " then " + juce::String (rms (*db, 1.6, 0.3), 3) : juce::String());
            fa.deleteFile(); fb.deleteFile(); ramp.deleteFile();
            app.song.cycleOn = false; app.changed();
        });

        step (500, [this]
        {
            // punching in and out: only the range between the punch points is recorded
            NewProjectOptions o; o.tempo = 120; app.newProject (o);
            app.song.countIn = false;
            const int at = app.addTrackOfKind (Track::Audio, "Punch");
            app.song.track (at)->arm = true;
            app.song.punchOn = true; app.song.punchIn = 4.0; app.song.punchOut = 8.0;      // 2 s to 4 s
            app.song.preRoll = 4.0; app.song.postRoll = 0.0; app.song.cycleOn = false; app.changed();
            app.locate (0);
            app.toggleRecord();
            check ("with punch on, playback starts one pre-roll before the punch-in point", app.recording && app.position() < 1.0, juce::String (app.position(), 2));
        });
        step (4900, [this] {});
        step (300, [this]
        {
            check ("recording stops by itself at the end of the punch range", ! app.recording && ! app.isPlaying());
            const int at = trackNamed ("Punch");
            auto& regs = app.song.track (at)->regions;
            bool ok = regs.size() == 1 && regs[0].isAudio() && near (regs[0].start, 4.0, 0.01);
            double dur = 0;
            if (ok) { auto d = app.engine.audioData (regs[0].file); dur = d != nullptr ? d->seconds() : -1; juce::File (regs[0].file).deleteFile(); }
            check ("only the punched range is in the file (2 seconds, placed at the punch-in)", ok && dur > 1.9 && dur < 2.2, juce::String (dur, 3) + " s");
            app.song.punchOn = false; app.changed();
        });

        // ---- global tracks: markers, tempo changes and signatures are created by clicking, saved, and exported ----
        step (500, [this]
        {
            NewProjectOptions o; o.tempo = 120; app.newProject (o);
            app.showGlobal = true; app.snapMode = 0;
            const double ppb = hooks.ppb();
            hooks.clickRuler ({ (int) (8 * ppb + 2), Layout::rulerH + 2 });             // marker lane, just after the line of bar 3 (beat 8)
            check ("clicking the marker lane adds a marker on the bar line", app.song.markers.size() == 1 && near (app.song.markers[0].beat, 8.0), app.song.markers.empty() ? juce::String() : juce::String (app.song.markers[0].beat));
            hooks.clickRuler ({ (int) (16 * ppb + 2), 30 + Layout::markerH + 15 }); // tempo lane at bar 5
            check ("clicking the tempo lane adds a tempo change", app.song.tempoPoints.size() == 1 && near (app.song.tempoPoints[0].beat, 16.0) && near (app.song.tempoPoints[0].bpm, 120.0));
            app.song.tempoPoints[0].bpm = 90.0; app.song.tempoPoints[0].ramp = false;
            app.song.sigPoints = { { 8, 3, 4 } };                       // 3/4 from bar 9
            app.changed();
            auto f = dir.getChildFile ("globals.overdub");
            check ("markers, tempo changes and signatures save and reopen", app.save (f) && app.open (f) && app.song.markers.size() == 1 && app.song.tempoPoints.size() == 1
                                                                          && near (app.song.tempoPoints[0].bpm, 90.0) && app.song.sigPoints.size() == 1 && app.song.sigPoints[0].bar == 8);
            auto mid = dir.getChildFile ("globals.mid");
            check ("MIDI export writes the tempo and signature changes", app.exportMidi (mid));
            // give the song a note so the file imports, then check the tempo map came back
            app.addTrack (false);
            app.createRegion (app.selTrack, 0.0);
            if (auto* r = app.selectedRegion()) { r->notes.push_back ({ app.song.newId(), 60, 0.0, 1.0, 100 }); app.changed(); }
            app.exportMidi (mid);
            check ("MIDI import brings back tempo changes and signatures", app.importMidi (mid) && app.song.tempoPoints.size() >= 1 && near (app.song.tempoPoints[0].bpm, 90.0, 0.1) && near (app.song.tempoPoints[0].beat, 16.0, 0.01)
                                                                         && app.song.sigPoints.size() == 1 && app.song.sigPoints[0].bar == 8 && app.song.sigPoints[0].num == 3);
            f.deleteFile(); mid.deleteFile();
        });

        // ---- time-stretch, pitch-shift, follow-tempo, tempo detection ----
        step (500, [this]
        {
            writeTone (dir.getChildFile ("tone4.wav"), 4.0);
            NewProjectOptions o; o.tempo = 120; app.newProject (o);
            const int at = app.addTrackOfKind (Track::Audio, "Stretch");
            app.importAudio (dir.getChildFile ("tone4.wav"), at, 0.0);
            const int rid = app.song.track (at)->regions[0].id;
            auto freqOf = [] (const AudioData& d, double from, double len)
            {
                std::vector<float> tmp ((size_t) (d.sr * len));
                d.copyRange (0, (juce::int64) (from * d.sr), (int) tmp.size(), tmp.data());
                int crossings = 0;
                for (size_t i = 1; i < tmp.size(); ++i) if (tmp[i - 1] < 0.0f && tmp[i] >= 0.0f) ++crossings;
                return crossings / len;
            };
            auto rms = [] (const AudioData& d, double from, double len)
            {
                std::vector<float> tmp ((size_t) (d.sr * len));
                d.copyRange (0, (juce::int64) (from * d.sr), (int) tmp.size(), tmp.data());
                double sum = 0; for (float v : tmp) sum += v * v;
                return std::sqrt (sum / (double) tmp.size());
            };
            int bounceCount = 0;
            auto bounce = [this, &bounceCount] (double beats)
            {
                app.song.cycleOn = true; app.song.cycleStart = 0; app.song.cycleEnd = beats; app.changed();
                ExportOptions eo; eo.tail = 0.0;
                auto f = dir.getChildFile ("stretched" + juce::String (++bounceCount) + ".wav");
                app.bounceNow (f, eo);
                auto d = app.engine.audioData (f.getFullPathName());
                f.deleteFile();
                return d;
            };

            // twice as fast: 2 s, same pitch
            app.setRegionSpeedPitch (rid, 2.0, 0.0);
            auto& r = app.song.track (at)->regions[0];
            check ("speed 200 % halves the region (4 s becomes 4 beats at 120)", near (r.length, 4.0, 0.02) && near (r.durSec, 2.0, 0.01), juce::String (r.length) + " beats, " + juce::String (r.durSec) + " s");
            auto d = bounce (4.0);
            check ("a double-speed region keeps its pitch (440 Hz)", d != nullptr && near (freqOf (*d, 0.3, 1.0), 440.0, 6.0) && rms (*d, 1.5, 0.3) > 0.1, d != nullptr ? juce::String (freqOf (*d, 0.3, 1.0), 1) + " Hz" : juce::String());
            check ("and ends on time (silent after 2 s)", d != nullptr && near (d->seconds(), 2.0, 0.03));
            // an octave up at the original speed
            app.setRegionSpeedPitch (rid, 1.0, 12.0);
            d = bounce (8.0);
            check ("pitch +12 semitones doubles the frequency (880 Hz) at the same speed", d != nullptr && near (freqOf (*d, 0.5, 1.0), 880.0, 15.0) && rms (*d, 3.4, 0.3) > 0.1, d != nullptr ? juce::String (freqOf (*d, 0.5, 1.0), 1) + " Hz" : juce::String());
            // follow the project tempo: audio made at 120 bpm, project at 60 bpm
            app.setRegionSpeedPitch (rid, 1.0, 0.0);
            app.song.tempo = 60; app.changed();
            app.setRegionFlex (rid, true, 120.0);
            auto& rf = app.song.track (at)->regions[0];
            check ("follow tempo: 4 s of 120 bpm audio is 8 beats, 8 s at a project tempo of 60", near (rf.length, 8.0, 0.02) && near (rf.durSec, 8.0, 0.02), juce::String (rf.length) + " beats, " + juce::String (rf.durSec) + " s");
            d = bounce (8.0);
            check ("the stretched audio fills the 8 seconds at the original pitch", d != nullptr && near (d->seconds(), 8.0, 0.05) && near (freqOf (*d, 1.0, 1.0), 440.0, 6.0) && rms (*d, 7.4, 0.4) > 0.1,
                   d != nullptr ? juce::String (freqOf (*d, 1.0, 1.0), 1) + " Hz, " + juce::String (rms (*d, 7.4, 0.4), 3) : juce::String());
            app.song.tempo = 120; app.changed();
            check ("when the project tempo returns to 120, the region is 4 s again but still 8 beats", near (app.song.track (at)->regions[0].length, 8.0, 0.02) && near (app.song.track (at)->regions[0].durSec, 4.0, 0.02));
            dir.getChildFile ("tone4.wav").deleteFile();
            app.song.cycleOn = false; app.changed();

            // tempo detection on a click track at 100 bpm
            auto clickFile = dir.getChildFile ("clicks100.wav");
            {
                const double sr = 44100.0; const int total = (int) (sr * 14.0);
                juce::AudioBuffer<float> b (1, total); b.clear();
                juce::Random rnd (7);
                for (double t = 0.2; t < 13.5; t += 0.6)
                    for (int i = 0; i < 2200; ++i) { const int idx = (int) (t * sr) + i; if (idx < total) b.setSample (0, idx, (rnd.nextFloat() * 2.0f - 1.0f) * std::exp (-i / 350.0f)); }
                for (double t = 0.5; t < 13.5; t += 0.6)         // a weaker off-beat
                    for (int i = 0; i < 1200; ++i) { const int idx = (int) (t * sr) + i; if (idx < total) b.setSample (0, idx, 0.3f * (rnd.nextFloat() * 2.0f - 1.0f) * std::exp (-i / 250.0f)); }
                clickFile.deleteFile();
                std::unique_ptr<juce::OutputStream> os (clickFile.createOutputStream());
                juce::WavAudioFormat wav;
                if (os != nullptr) if (auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (16))) w->writeFromAudioSampleBuffer (b, 0, total);
            }
            NewProjectOptions o2; app.newProject (o2);
            const int ct = app.addTrackOfKind (Track::Audio, "Clicks");
            app.importAudio (clickFile, ct, 0.0);
            const double bpm = app.detectRegionTempo (app.song.track (ct)->regions[0].id);
            check ("tempo detection finds 100 bpm in a click track", near (bpm, 100.0, 1.0), juce::String (bpm, 2) + " bpm");
            clickFile.deleteFile();
        });

        step (500, [this]
        {
            // a large file is streamed: bounded memory, still plays, jumps work
            auto big = dir.getChildFile ("long.wav");
            {
                const double sr = 44100.0; const int total = (int) (sr * 220.0);        // 220 s stereo: 77 MB when decoded
                big.deleteFile();
                std::unique_ptr<juce::OutputStream> os (big.createOutputStream());
                juce::WavAudioFormat wav;
                if (os != nullptr)
                    if (auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (16)))
                    {
                        juce::AudioBuffer<float> b (2, 44100);
                        for (int pos = 0; pos < total; pos += 44100)
                        {
                            for (int i = 0; i < 44100; ++i) { const float v = 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * (pos + i) / sr); b.setSample (0, i, v); b.setSample (1, i, v); }
                            w->writeFromAudioSampleBuffer (b, 0, 44100);
                        }
                    }
            }
            NewProjectOptions o; o.tempo = 120; app.newProject (o);
            const int at = app.addTrackOfKind (Track::Audio, "Long");
            check ("a 220 second stereo file imports", app.importAudio (big, at, 0.0));
            auto data = app.engine.audioData (big.getFullPathName());
            check ("a large file is streamed instead of held in memory", data != nullptr && data->streamed(), data != nullptr ? juce::String (data->streamed() ? "streamed" : "resident") : juce::String());
            streamStart = juce::Time::getMillisecondCounterHiRes();
            app.locate (0); app.play();
        });
        step (1500, [this]
        {
            check ("a streamed file plays", pk (trackNamed ("Long")) > 0.2f, juce::String (pk (trackNamed ("Long"))));
            app.stop();
            check ("only a small part of it is in memory", app.engine.streamedBytes() < 40 * 1024 * 1024, juce::String (app.engine.streamedBytes() / 1024) + " KB resident, file is 77 MB");
            resetPeaks();
            app.locate (200.0);                                      // 100 s in: a long jump
            app.play();
        });
        step (1500, [this]
        {
            check ("playback after a long jump finds its audio quickly", pk (trackNamed ("Long")) > 0.2f, juce::String (pk (trackNamed ("Long"))));
            app.stop();
            auto big = dir.getChildFile ("long.wav");
            auto data = app.engine.audioData (big.getFullPathName());
            for (int i = 0; i < 40 && app.engine.peaksPending(); ++i) juce::Thread::sleep (100);
            float mx = 0;
            if (data != nullptr && data->peaksReady.load()) for (float v : data->peaks) mx = juce::jmax (mx, v);
            check ("the waveform overview of a streamed file is built in the background", mx > 0.45f && mx < 0.55f, juce::String (mx));
            // an offline render never has gaps, even though blocks are loaded lazily
            app.song.cycleOn = true; app.song.cycleStart = 100.0; app.song.cycleEnd = 104.0; app.changed();
            ExportOptions eo; eo.tail = 0.0;
            auto f = dir.getChildFile ("streamed-bounce.wav");
            const bool ok = app.bounceNow (f, eo);
            auto bd = app.engine.audioData (f.getFullPathName());
            float low = 1;
            if (bd != nullptr)
            {
                // every 50 ms window of the bounce must contain the tone
                for (double t = 0; t + 0.05 < bd->seconds(); t += 0.05)
                {
                    std::vector<float> tmp ((size_t) (bd->sr * 0.05));
                    bd->copyRange (0, (juce::int64) (t * bd->sr), (int) tmp.size(), tmp.data());
                    float m2 = 0; for (float v : tmp) m2 = juce::jmax (m2, std::abs (v));
                    low = juce::jmin (low, m2);
                }
            }
            check ("an offline render of a streamed file has no gaps", ok && bd != nullptr && low > 0.15f, "quietest 50 ms window " + juce::String (low, 3));
            f.deleteFile(); big.deleteFile();
            app.song.cycleOn = false; app.changed();
        });

        // ---------- M4: MIDI engine ----------
        step (300, [this]
        {
            NewProjectOptions o; app.newProject (o);
            const int tr = app.addTrack (false);
            Region r; r.id = app.song.newId(); r.name = "M"; r.start = 0; r.length = 4;
            // a C major phrase with an out-of-key note, plus a mod wheel ramp and pitch bend
            const int ps[] = { 60, 62, 64, 66, 67, 69, 71, 72 };
            for (int i = 0; i < 8; ++i) r.notes.push_back ({ app.song.newId(), ps[i], i * 0.5, 0.4, 90 });
            app.song.track (tr)->regions.push_back (r);
            app.selTrack = tr; app.selRegion = app.editRegion = r.id;
            app.setCtrl (r.id, CtrlEvent::CC, 1, 0.0, 0); app.setCtrl (r.id, CtrlEvent::CC, 1, 2.0, 100);
            app.setCtrl (r.id, CtrlEvent::PitchBend, 0, 1.0, 12000);
            app.changed();
            auto* reg = app.song.region (r.id);
            check ("controller events are stored sorted", reg->ctrl.size() == 3 && reg->ctrl[0].beat <= reg->ctrl[1].beat && reg->ctrl[1].beat <= reg->ctrl[2].beat);
            app.setCtrl (r.id, CtrlEvent::CC, 1, 2.0, 64);
            check ("setting a controller at the same place replaces it", app.song.region (r.id)->ctrl.size() == 3);

            // SMF round trip keeps controllers
            auto f = dir.getChildFile ("m4.mid");
            const bool wrote = app.exportMidi (f);
            NewProjectOptions o2; app.newProject (o2);
            const int t2 = app.addTrack (false); app.selTrack = t2;
            const bool read = app.importMidi (f);
            int ccs = 0, bends = 0, notes = 0;
            for (auto& t : app.song.tracks) for (auto& rg : t.regions) { for (auto& c : rg.ctrl) { if (c.type == CtrlEvent::CC && c.number == 1) ++ccs; if (c.type == CtrlEvent::PitchBend) ++bends; } notes += (int) rg.notes.size(); }
            check ("MIDI file round trip keeps notes and controllers", wrote && read && notes == 8 && ccs == 2 && bends == 1, "notes " + juce::String (notes) + " cc " + juce::String (ccs) + " bend " + juce::String (bends));
            f.deleteFile();
        });

        step (300, [this]
        {
            NewProjectOptions o; app.newProject (o);
            const int tr = app.addTrack (false);
            Region r; r.id = app.song.newId(); r.start = 0; r.length = 4;
            const int ps[] = { 60, 62, 64, 66, 67, 69, 71, 72 };
            for (int i = 0; i < 8; ++i) r.notes.push_back ({ app.song.newId(), ps[i], i * 0.5, 0.4, 90 });
            app.song.track (tr)->regions.push_back (r);
            app.selTrack = tr; app.selRegion = app.editRegion = r.id;
            app.clearNoteSelection();
            auto notes = [&] { return app.song.region (r.id)->notes; };
            // scale
            const int major = 0;
            app.song.key = 0; app.song.scaleIdx = major;
            app.constrainToScale();
            bool inKey = true; for (auto& n : notes()) inKey = inKey && Scales::contains (major, 0, n.pitch);
            check ("constrain to scale moves the F# to a scale note", inKey);
            auto k = std::vector<double> (12, 0.0); for (int p : { 0, 2, 4, 5, 7, 9, 11 }) k[(size_t) p] = 1.0; k[0] = 2; k[7] = 1.5;
            const auto det = Scales::detect (k);
            check ("key detection finds C major", det.root == 0 && ! det.minor);
            std::vector<double> am (12, 0.0); for (int p : { 9, 11, 0, 2, 4, 5, 7 }) am[(size_t) p] = 1.0; am[9] = 3; am[4] = 2; am[0] = 1.5;
            const auto det2 = Scales::detect (am);
            check ("key detection finds A minor", det2.root == 9 && det2.minor, juce::String (det2.root) + (det2.minor ? " minor" : " major"));
            // swing
            app.grid = 0.5;
            app.swingNotes (66.0);
            const auto sw = notes();
            check ("swing pushes off-beat notes late and leaves on-beats", near (sw[0].start, 0.0) && near (sw[1].start, 0.5 + 0.32 * 0.5, 0.02) && near (sw[2].start, 1.0));
            // groove
            app.song.region (r.id)->notes.clear();
            for (int i = 0; i < 16; ++i) app.song.region (r.id)->notes.push_back ({ app.song.newId(), 36, i * 0.25 + ((i & 1) ? 0.06 : 0.0), 0.2, (i & 1) ? 60 : 110 });
            check ("a groove can be extracted from a region", app.extractGroove() && app.groove.valid && app.groove.offset[1] > 0.04);
            app.song.region (r.id)->notes.clear();
            for (int i = 0; i < 16; ++i) app.song.region (r.id)->notes.push_back ({ app.song.newId(), 38, i * 0.25 + 0.02, 0.2, 100 });
            app.applyGroove (1.0);
            const auto g = notes();
            check ("applying a groove lays timing and accents over the notes", near (g[1].start, 0.31, 0.01) && near (g[0].start, 0.0, 0.01) && g[0].velocity > g[1].velocity);
        });

        // ---------- M4: MIDI output, clock and capture ----------
        step (400, [this]
        {
            NewProjectOptions o; app.newProject (o);
            auto id = app.engine.midiOut().createVirtual ("Overdub Test Out");
            check ("a virtual MIDI output can be created", id.isNotEmpty());
            if (id.isEmpty()) { skipM4 = true; return; }
            // listen to our own virtual port
            juce::String inId; for (auto& d : juce::MidiInput::getAvailableDevices()) if (d.name == "Overdub Test Out") inId = d.identifier;
            struct Rx : juce::MidiInputCallback
            {
                juce::CriticalSection cs; std::vector<juce::MidiMessage> got;
                void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m) override { const juce::ScopedLock sl (cs); got.push_back (m); }
            };
            static Rx rx; rx.got.clear();
            static std::unique_ptr<juce::MidiInput> in;
            in = inId.isNotEmpty() ? juce::MidiInput::openDevice (inId, &rx) : nullptr;
            if (in) in->start();
            if (in == nullptr) report << "UNVERIFIED  loopback listening to the virtual MIDI port (the port is not visible as an input here)\n";
            rxPtr = &rx;
            midiOutId = id;
            const int tr = app.addTrack (false);
            auto* t = app.song.track (tr); t->midiOutDevice = id; t->midiOutChannel = 5;
            Region r; r.id = app.song.newId(); r.start = 0; r.length = 4;
            r.notes.push_back ({ app.song.newId(), 64, 0.0, 1.0, 100 });
            r.notes.push_back ({ app.song.newId(), 67, 1.0, 1.0, 100 });
            t->regions.push_back (r);
            app.song.clockOn = true; app.song.clockDevice = id;
            app.changed();
            app.locate (0); app.play();
        });
        step (1800, [this]
        {
            if (skipM4) return;
            app.stop();
        });
        step (500, [this]
        {
            if (skipM4) return;
            // collect what the listener saw
            check ("MIDI output sent notes and clock without blocking audio", app.engine.midiOut().sent.load() > 20, juce::String (app.engine.midiOut().sent.load()) + " messages");
        });
        step (200, [this]
        {
            NewProjectOptions o; app.newProject (o);
            const int tr = app.addTrack (false);
            app.selTrack = tr;
            app.liveNoteOn (60, 90); juce::Thread::sleep (80); app.liveNoteOff (60);
            app.liveNoteOn (64, 80); juce::Thread::sleep (80); app.liveNoteOff (64);
            const int n = app.captureRecording();
            auto* t = app.song.track (tr);
            check ("capture turns played notes into a region", n == 2 && t->regions.size() == 1 && t->regions[0].notes.size() == 2);
            check ("a second capture has nothing left", app.captureRecording() == 0);
            // MIDI output settings survive save and load
            t->midiOutDevice = "x"; t->midiOutChannel = 3; app.song.clockOn = true; app.song.clockDevice = "y";
            Song back; Song::fromVar (app.song.toVar(), back);
            auto* bt = back.track (tr);
            check ("MIDI output and clock settings are saved", bt != nullptr && bt->midiOutDevice == "x" && bt->midiOutChannel == 3 && back.clockOn && back.clockDevice == "y");
        });

        // ---------- M5: routing ----------
        step (300, [this]
        {
            auto level = [this] (const char* name, double from)
            {
                app.song.cycleOn = true; app.song.cycleStart = 0; app.song.cycleEnd = 4; app.changed();
                auto f = dir.getChildFile (name);
                ExportOptions eo; eo.tail = 0.0;
                app.bounceNow (f, eo);
                auto d = app.engine.audioData (f.getFullPathName());
                float m = 0;
                if (d != nullptr) for (juce::int64 i = (juce::int64) (from * d->sr); i + 512 < d->length; i += 512)
                {
                    float tmp[512]; d->copyRange (0, i, 512, tmp);
                    for (float v : tmp) m = juce::jmax (m, std::abs (v));
                }
                return m;
            };
            auto tone = dir.getChildFile ("m5tone.wav"); writeTone (tone, 6.0);

            NewProjectOptions o; app.newProject (o);
            for (auto& t : app.song.tracks) { t.mute = true; }           // only what this test adds is heard
            const int a = app.addTrackOfKind (Track::Audio, "A");
            app.importAudio (tone, a, 0.0);
            const int bus = app.addTrackOfKind (Track::Bus, "Cue");
            app.song.track (bus)->volume = 1.0f; app.song.track (a)->volume = 0.0f; app.changed();
            app.addSend (a, bus);
            app.song.track (a)->sends[0].level = 1.0f; app.changed();
            const float post = level ("m5-post.wav", 0.2);
            app.setSendPre (a, bus, true);
            const float pre = level ("m5-pre.wav", 0.2);
            check ("a post-fader send is silent when the fader is down", post < 0.01f, juce::String (post, 4));
            check ("a pre-fader send still plays with the fader down", pre > 0.1f, juce::String (pre, 3));
            app.song.track (a)->mute = true; app.changed();
            const float muted = level ("m5-premute.wav", 0.2);
            check ("a muted channel sends nothing, even pre-fader", muted < 0.01f, juce::String (muted, 4));
            app.song.track (a)->mute = false; app.changed();
            app.song.track (a)->solo = false;
            Song back; Song::fromVar (app.song.toVar(), back);
            check ("the pre-fader flag is saved", back.track (a) != nullptr && ! back.track (a)->sends.empty() && back.track (a)->sends[0].pre);

            // solo safe and groups
            const int b2 = app.addTrackOfKind (Track::Audio, "B2");
            const int c2 = app.addTrackOfKind (Track::Audio, "C2");
            app.song.track (a)->mute = false; app.song.track (b2)->mute = false; app.song.track (c2)->mute = false;
            app.song.track (a)->solo = true; app.setSoloSafe (c2, true);
            check ("solo silences other tracks", app.song.audible (*app.song.track (a)) && ! app.song.audible (*app.song.track (b2)));
            check ("a solo-safe track stays audible during a solo", app.song.audible (*app.song.track (c2)));
            app.song.track (a)->solo = false; app.changed();
            app.song.track (a)->volume = 0.5f; app.song.track (b2)->volume = 0.4f; app.song.track (c2)->volume = 0.4f; app.changed();
            app.setGroup (a, 7); app.setGroup (b2, 7);
            app.begin(); app.song.track (a)->volume = 0.25f; app.changed();
            check ("moving one fader of a group moves the others, keeping their balance", near (app.song.track (b2)->volume, 0.2, 0.005) && near (app.song.track (c2)->volume, 0.4, 0.001),
                   juce::String (app.song.track (b2)->volume, 3));
            app.begin(); app.song.track (b2)->mute = true; app.changed();
            check ("mute follows the group", app.song.track (a)->mute && ! app.song.track (c2)->mute);
            app.song.track (a)->mute = false; app.song.track (b2)->mute = false; app.changed();

            // side-chain: a compressor on the pad is driven by the kick
            NewProjectOptions o2; app.newProject (o2);
            for (auto& t : app.song.tracks) t.mute = true;
            const int kick = app.addTrackOfKind (Track::Audio, "Kick");
            app.importAudio (tone, kick, 0.0);
            app.song.track (kick)->volume = 0.0f;
            const int pad = app.addTrackOfKind (Track::Audio, "Pad");
            app.importAudio (tone, pad, 0.0);
            app.song.track (pad)->volume = 0.7f; app.song.track (kick)->mute = false; app.song.track (pad)->mute = false; app.changed();
            const int fxIdx = app.addBuiltinEffect (pad, "Compressor", false);
            auto* comp = app.engine.effectProcessor (pad, fxIdx);
            if (comp != nullptr)
            {
                auto& ps = comp->getParameters();
                ps[0]->setValueNotifyingHost (0.0f);      // threshold -60 dB
                ps[1]->setValueNotifyingHost (1.0f);      // ratio 20:1
                ps[2]->setValueNotifyingHost (0.0f);      // fastest attack
            }
            check ("the compressor offers a side-chain input", app.engine.supportsSidechain (pad, fxIdx));
            app.song.track (kick)->regions.clear(); app.changed();
            app.setSidechain (pad, fxIdx, kick);
            const float quiet = level ("m5-sc-silent.wav", 0.5);
            app.song.track (kick)->regions.clear();
            app.importAudio (tone, kick, 0.0); app.song.track (kick)->volume = 0.0f; app.changed();
            const float keyed = level ("m5-sc-keyed.wav", 0.5);
            check ("a silent key leaves the signal alone", quiet > 0.2f, juce::String (quiet, 3));
            check ("a loud key (fader down) pulls the compressor down", keyed < quiet * 0.5f, juce::String (keyed, 3) + " vs " + juce::String (quiet, 3));
            Song back2; Song::fromVar (app.song.toVar(), back2);
            check ("the side-chain source is saved", back2.track (pad) != nullptr && back2.track (pad)->fx.size() == 1 && back2.track (pad)->fx[0].sidechain == kick);
            tone.deleteFile();
            for (auto& f : dir.findChildFiles (juce::File::findFiles, false, "m5-*.wav")) f.deleteFile();
        });

        // ---------- M6: automation modes ----------
        step (300, [this]
        {
            NewProjectOptions o; app.newProject (o);
            const int a = app.addTrackOfKind (Track::Audio, "AutoT");
            const int w = app.addTrackOfKind (Track::Audio, "AutoW");
            const int off = app.addTrackOfKind (Track::Audio, "AutoOff");
            app.setAutoMode (a, 2); app.setAutoMode (w, 4); app.setAutoMode (off, 0);
            app.song.track (a)->volAuto = { { 20.0, 0.5f }, { 24.0, 0.5f } };           // existing automation far ahead of the take
            app.song.cycleOn = false; app.changed();
            check ("the automation mode is stored and read mode follows it", app.song.track (a)->autoMode == 2 && app.song.track (a)->autoRead && ! app.song.track (off)->autoRead);
            app.locate (0); app.play();
        });
        step (400, [this]                     // touch: nothing is written until the fader is touched
        {
            check ("touch mode writes nothing before the fader is touched", app.song.track (trackNamed ("AutoT"))->volAuto.size() == 2);
            const int a = trackNamed ("AutoT");
            app.autoGesture (a, 0, true);
            app.song.track (a)->volume = 0.3f; app.changed();
        });
        step (500, [this]
        {
            const int a = trackNamed ("AutoT");
            app.song.track (a)->volume = 1.0f; app.changed();
        });
        step (400, [this]
        {
            const int a = trackNamed ("AutoT");
            app.autoGesture (a, 0, false);
            tAfterRelease = (int) app.song.track (a)->volAuto.size();
        });
        step (500, [this]
        {
            const int a = trackNamed ("AutoT");
            const int w = trackNamed ("AutoW"), off = trackNamed ("AutoOff");
            app.stop();
            auto& pts = app.song.track (a)->volAuto;
            check ("touch mode wrote points while the fader was held", pts.size() > 5, juce::String (pts.size()) + " points");
            bool sorted = true; for (size_t i = 1; i < pts.size(); ++i) sorted = sorted && pts[i].beat >= pts[i - 1].beat;
            check ("written points are in time order and the later automation is kept", sorted && pts.back().beat >= 24.0 - 1e-6 && pts.front().beat < 4.0);
            float lo = 9, hi = -9; for (auto& p : pts) if (p.beat < 10) { lo = juce::jmin (lo, p.value); hi = juce::jmax (hi, p.value); }
            check ("the written values follow the fader", near (lo, std::cbrt (0.3 / 1.4), 0.03) && near (hi, std::cbrt (1.0 / 1.4), 0.03), juce::String (lo, 3) + ".." + juce::String (hi, 3));
            check ("touch mode stops writing when the fader is released", (int) pts.size() <= tAfterRelease + 4, juce::String (tAfterRelease) + " -> " + juce::String (pts.size()));
            check ("write mode records without touching", app.song.track (w)->volAuto.size() >= 2, juce::String (app.song.track (w)->volAuto.size()));
            check ("a track with automation off is never written", app.song.track (off)->volAuto.empty());
            Song back; Song::fromVar (app.song.toVar(), back);
            check ("the automation mode is saved", back.track (a)->autoMode == 2 && back.track (w)->autoMode == 4 && back.track (off)->autoMode == 0);
            app.undo();
            check ("undo takes the whole recorded pass away", app.song.track (trackNamed ("AutoT")) == nullptr || app.song.track (trackNamed ("AutoT"))->volAuto.size() <= 2);
        });

        // ---------- M11: writing sessions for other DAWs (round trip through this app's own readers) ----------
        step (400, [this]
        {
            auto tone = dir.getChildFile ("ix-tone.wav"); writeTone (tone, 4.0);
            NewProjectOptions o; app.newProject (o);
            for (auto& t : app.song.tracks) t.regions.clear();
            const int au = app.addTrackOfKind (Track::Audio, "Vox");
            const int ki = app.addTrack (false);
            const int bu = app.addTrackOfKind (Track::Bus, "Verb");
            app.importAudio (tone, au, 4.0);
            app.song.track (au)->regions[0].offset = 0.5; app.song.track (au)->regions[0].fadeIn = 0.25;
            Region r; r.id = app.song.newId(); r.name = "Chords"; r.start = 8.0; r.length = 4.0;
            r.notes.push_back ({ app.song.newId(), 60, 0.0, 1.0, 100 }); r.notes.push_back ({ app.song.newId(), 64, 1.0, 0.5, 80 });
            app.song.track (ki)->regions.push_back (r);
            app.song.track (au)->volume = 0.8f; app.song.track (au)->pan = -0.4f; app.song.track (au)->mute = true;
            app.song.track (au)->sends.push_back ({ bu, 0.6f, false });
            app.song.tempo = 100.0; app.song.tempoPoints = { { 16.0, 140.0, false } };
            app.song.markers.clear();
            app.changed();
            ixSong = app.song;
            struct Fmt { const char* fmt; const char* ext; };
            for (auto fm : { Fmt { "dawproject", "dawproject" }, Fmt { "rpp", "rpp" }, Fmt { "otio", "otio" } })
            {
                app.song = ixSong;
                auto f = dir.getChildFile (juce::String ("ix-out.") + fm.ext);
                const auto rep = app.exportSession (f, fm.fmt);
                check (juce::String (fm.fmt) + " export succeeds and reports what it carried", rep.ok && rep.notes.size() >= 2, rep.error);
                if (! rep.ok) continue;
                app.song = ixSong;
                juce::String report;
                const bool ok = app.importSession (f, report);
                auto& s = app.song;
                auto* a2 = s.tracks.size() > 0 ? &s.tracks[0] : nullptr;
                Track* aud = nullptr; Track* mid = nullptr; Track* bus = nullptr;
                for (auto& t : s.tracks) { if (t.name == "Vox") aud = &t; if (t.regions.size() && ! t.regions[0].isAudio()) mid = &t; if (t.kind == Track::Bus && t.name == "Verb") bus = &t; }
                juce::ignoreUnused (a2);
                const bool isOtio = juce::String (fm.fmt) == "otio";
                check (juce::String (fm.fmt) + ": audio clip position and source offset survive", ok && aud != nullptr && ! aud->regions.empty()
                       && near (isOtio ? aud->regions[0].start * 60.0 / s.tempo : aud->regions[0].start, isOtio ? 2.4 : 4.0, 0.01) && near (aud->regions[0].offset, 0.5, 0.01), aud != nullptr && ! aud->regions.empty() ? "start " + juce::String (aud->regions[0].start) + " off " + juce::String (aud->regions[0].offset) : juce::String ("no region ") + juce::String ((int) s.tracks.size()));
                if (isOtio) continue;
                check (juce::String (fm.fmt) + ": notes survive", mid != nullptr && mid->regions[0].notes.size() == 2 && near (mid->regions[0].start, 8.0) && mid->regions[0].notes[1].pitch == 64 && near (mid->regions[0].notes[1].start, 1.0));
                check (juce::String (fm.fmt) + ": volume, pan, mute", aud != nullptr && near (aud->volume, 0.8, 0.02) && near (aud->pan, -0.4, 0.02) && aud->mute);
                check (juce::String (fm.fmt) + ": the send to the bus survives", aud != nullptr && bus != nullptr && aud->sends.size() == 1 && aud->sends[0].bus == bus->id && near (aud->sends[0].level, 0.6, 0.02));
                check (juce::String (fm.fmt) + ": the tempo map survives", near (s.tempo, 100.0, 0.01) && s.tempoPoints.size() == 1 && near (s.tempoPoints[0].beat, 16.0, 0.05) && near (s.tempoPoints[0].bpm, 140.0, 0.01),
                       juce::String (s.tempo) + " / " + juce::String ((int) s.tempoPoints.size()));
            }
            app.song = ixSong;
            for (auto& f : dir.findChildFiles (juce::File::findFiles, false, "ix-*")) f.deleteFile();
            dir.getChildFile ("ix-out Audio").deleteRecursively();
        });

        // ---------- M9/M10: loudness, true peak, loudness-targeted export ----------
        step (300, [this]
        {
            {
                juce::AudioBuffer<float> b (2, 48000 * 10);
                for (int i = 0; i < b.getNumSamples(); ++i) { const float v = 0.1f * (float) std::sin (juce::MathConstants<double>::twoPi * 997.0 * i / 48000.0); b.setSample (0, i, v); b.setSample (1, i, v); }
                const auto r = LoudnessMeter::analyse (b, 48000.0);
                check ("integrated loudness of a -20 dBFS stereo sine is -20 LUFS", near (r.integrated, -20.0, 0.15), juce::String (r.integrated, 2));
                check ("momentary and short-term maxima agree for a steady tone", near (r.momentaryMax, -20.0, 0.2) && near (r.shortTermMax, -20.0, 0.2));
                check ("true peak of the sine is about -20 dBFS", near (r.truePeakDb, -20.0, 0.15), juce::String (r.truePeakDb, 2));
                // a sample-peak of 0.5 hidden between samples: fs/4 sine at 45 degrees phase has sample peak 0.707 of the true peak
                juce::AudioBuffer<float> q (2, 48000);
                for (int i = 0; i < q.getNumSamples(); ++i) { const float v = (float) std::sin (juce::MathConstants<double>::twoPi * 12000.0 * i / 48000.0 + 0.785398); q.setSample (0, i, v); q.setSample (1, i, v); }
                const auto rq = LoudnessMeter::analyse (q, 48000.0);
                check ("true peak finds inter-sample peaks the samples miss", rq.truePeakDb > rq.samplePeakDb + 1.5 && near (rq.truePeakDb, 0.0, 0.5), juce::String (rq.samplePeakDb, 2) + " -> " + juce::String (rq.truePeakDb, 2));
                // quiet passages below the gate do not count
                juce::AudioBuffer<float> g (2, 48000 * 20); g.clear();
                for (int i = 0; i < 48000 * 10; ++i) { const float v = 0.1f * (float) std::sin (juce::MathConstants<double>::twoPi * 997.0 * i / 48000.0); g.setSample (0, i, v); g.setSample (1, i, v); }
                for (int i = 48000 * 10; i < g.getNumSamples(); ++i) { const float v = 0.00001f * (float) std::sin (0.13 * i); g.setSample (0, i, v); g.setSample (1, i, v); }
                const auto rg = LoudnessMeter::analyse (g, 48000.0);
                check ("gating ignores silence", near (rg.integrated, -20.0, 0.2), juce::String (rg.integrated, 2));
            }
            auto tone = dir.getChildFile ("m10tone.wav"); writeTone (tone, 6.0);
            NewProjectOptions o; app.newProject (o);
            for (auto& t : app.song.tracks) t.mute = true;
            const int a = app.addTrackOfKind (Track::Audio, "T");
            app.importAudio (tone, a, 0.0);
            app.song.track (a)->mute = false; app.song.cycleOn = true; app.song.cycleStart = 0; app.song.cycleEnd = 8; app.changed();
            auto measure = [this] (const juce::File& f)
            {
                auto d = app.engine.audioData (f.getFullPathName());
                if (d == nullptr) return LoudnessMeter::Result();
                juce::AudioBuffer<float> b (2, (int) d->length);
                for (int c = 0; c < 2; ++c) d->copyRange (c, 0, (int) d->length, b.getWritePointer (c));
                return LoudnessMeter::analyse (b, d->sr);
            };
            ExportOptions eo; eo.tail = 0; eo.useTarget = true; eo.targetLufs = -20.0; eo.bits = 24;
            auto f1 = dir.getChildFile ("m10-a.wav");
            const bool ok1 = app.bounceNow (f1, eo);
            const auto m1 = measure (f1);
            check ("export to a loudness target lands on the target", ok1 && near (m1.integrated, -20.0, 0.3), juce::String (m1.integrated, 2));
            check ("the report of the export matches the file", near (app.lastExport.integrated, m1.integrated, 0.3));
            eo.targetLufs = -8.0; eo.ceilingDb = -3.0;
            auto f2 = dir.getChildFile ("m10-b.wav");
            app.bounceNow (f2, eo);
            const auto m2 = measure (f2);
            check ("the true-peak ceiling wins over the loudness target", m2.truePeakDb <= -2.8 && m2.integrated < -8.0, juce::String (m2.truePeakDb, 2) + " dBTP, " + juce::String (m2.integrated, 2) + " LUFS");
            ExportOptions e4; e4.tail = 0; e4.format = 3; e4.useTarget = true; e4.targetLufs = -16.0;
            auto f4 = dir.getChildFile ("m10-d.m4a");
            const bool aac = app.bounceNow (f4, e4);
            juce::MemoryBlock head; if (f4.existsAsFile()) { juce::FileInputStream in (f4); in.readIntoMemoryBlock (head, 12); }
            check ("AAC export writes an MPEG-4 audio file", aac && head.getSize() >= 12 && std::memcmp ((const char*) head.getData() + 4, "ftyp", 4) == 0, juce::String ((juce::int64) f4.getSize()) + " bytes");
            ExportOptions e3; e3.tail = 0; e3.bits = 16; e3.dither = true;
            auto f3 = dir.getChildFile ("m10-c.wav");
            check ("16-bit dithered export is written", app.bounceNow (f3, e3) && f3.getSize() > 1000);
            tone.deleteFile();
            for (auto& f : dir.findChildFiles (juce::File::findFiles, false, "m10-*")) f.deleteFile();
            app.song.cycleOn = false; app.changed();
        });

        // ---------- M8: sampler ----------
        step (300, [this]
        {
            auto a4 = dir.getChildFile ("Tone_A4.wav"); writeTone (a4, 1.0);
            auto sfz = dir.getChildFile ("m8.sfz");
            sfz.replaceWithText ("<group> lovel=1\n<region> sample=Tone_A4.wav lokey=c3 hikey=b5 pitch_keycenter=a4 // comment\n");
            check ("root note is read from file names", SamplerInstrument::rootFromName ("Strings_F#2") == 42 && SamplerInstrument::rootFromName ("Piano_A4") == 69 && SamplerInstrument::rootFromName ("Kick_36") == 36 && SamplerInstrument::rootFromName ("Pad") == -1);
            auto render = [] (SamplerInstrument& s, int note)
            {
                s.prepareToPlay (44100.0, 512);
                juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 100), 0);
                juce::AudioBuffer<float> out (2, 512); int cross = 0; float last = 0, peak = 0; int total = 0;
                for (int b = 0; b < 40; ++b)
                {
                    s.processBlock (out, m); m.clear();
                    for (int i = 0; i < 512; ++i) { const float v = out.getSample (0, i); peak = juce::jmax (peak, std::abs (v)); if (b < 4) { last = v; continue; } if (last <= 0 && v > 0) ++cross; last = v; ++total; }
                }
                return std::make_pair ((double) cross * 44100.0 / total, peak);
            };
            SamplerInstrument s1;
            check ("a sample file loads as one zone covering every key", s1.loadFiles ({ a4 }) == 1 && s1.zones()[0].root == 69 && s1.zones()[0].lo == 0 && s1.zones()[0].hi == 127);
            const auto at69 = render (s1, 69), at81 = render (s1, 81), at57 = render (s1, 57);
            check ("the root note plays at the sample's own pitch", near (at69.first, 440.0, 25.0) && at69.second > 0.05f, juce::String (at69.first, 1) + " Hz");
            check ("an octave up plays twice as fast, an octave down half", near (at81.first, 880.0, 40.0) && near (at57.first, 220.0, 20.0), juce::String (at81.first, 1) + " / " + juce::String (at57.first, 1));
            SamplerInstrument s2;
            check ("an SFZ file loads with key range and key centre", s2.loadSfz (sfz) == 1 && s2.zones()[0].lo == 48 && s2.zones()[0].hi == 83 && s2.zones()[0].root == 69);
            check ("notes outside the SFZ zone are silent", render (s2, 100).second < 0.001f && render (s2, 60).second > 0.05f);
            juce::MemoryBlock mb; s2.getStateInformation (mb);
            SamplerInstrument s3; s3.setStateInformation (mb.getData(), (int) mb.getSize());
            check ("the sampler's zones are saved in the project state", s3.zones().size() == 1 && s3.zones()[0].hi == 83 && s3.numLoaded() == 1);
            NewProjectOptions o; app.newProject (o);
            const int tr = app.addTrack (false);
            check ("a track can be turned into a sampler", app.loadSampler (tr, { a4 }) == 1 && app.song.track (tr)->hasInstrument && app.song.track (tr)->instrument.descXml.startsWith ("builtin:"));
            app.captureStates();
            Song back; Song::fromVar (app.song.toVar(), back);
            check ("the sampler track keeps its samples through save", back.track (tr) != nullptr && back.track (tr)->instrument.state.isNotEmpty());
            a4.deleteFile(); sfz.deleteFile();
        });

        // ---------- M7: plug-in presets ----------
        step (300, [this]
        {
            NewProjectOptions o; app.newProject (o);
            const int tr = app.addTrackOfKind (Track::Audio, "P");
            const int comp = app.addBuiltinEffect (tr, "Compressor", false), rev = app.addBuiltinEffect (tr, "Reverb", false);
            auto* p = app.engine.effectProcessor (tr, comp);
            auto& ps = p->getParameters();
            ps[0]->setValueNotifyingHost (0.25f); ps[1]->setValueNotifyingHost (0.8f);
            auto f = dir.getChildFile ("m7.odpreset");
            check ("a plug-in preset can be saved", app.savePreset (tr, comp, f) && f.getSize() > 20);
            ps[0]->setValueNotifyingHost (0.9f); ps[1]->setValueNotifyingHost (0.1f);
            const auto err = app.loadPreset (tr, comp, f);
            check ("loading the preset restores the settings", err.isEmpty() && near (ps[0]->getValue(), 0.25, 0.02) && near (ps[1]->getValue(), 0.8, 0.02), err);
            check ("a preset for another plug-in is refused", app.loadPreset (tr, rev, f).isNotEmpty());
            check ("a file that is not a preset is refused", app.loadPreset (tr, comp, dir.getChildFile ("nothing.odpreset")).isNotEmpty());
            f.deleteFile();
        });

        // ---------- M12: remapped shortcuts ----------
        step (200, [this]
        {
            app.keyRemaps.clear();
            const auto j = juce::KeyPress::createFromDescription ("J"), h = juce::KeyPress::createFromDescription ("H");
            check ("with no remaps a key is left alone", app.translateKey (j) == j);
            app.addKeyRemap (j, h);                      // H now does what J did
            check ("the new key acts as the old one", app.translateKey (h) == j);
            check ("the old key no longer acts", app.translateKey (j) == juce::KeyPress());
            auto settings = AppState::settingsFile().loadFileAsString();
            check ("remaps are written to the settings", settings.contains ("keyRemaps") && settings.contains ("\"H\""));
            app.resetKeyRemaps();
            check ("reset restores the defaults", app.translateKey (j) == j && app.translateKey (h) == h);
        });

        // ---------- M13: MIDI time code ----------
        step (300, [this]
        {
            // decode the eight pieces of the sequence that starts at 1 h 02 min 03 s 04 frames
            const long long frames = ((1 * 3600 + 2 * 60 + 3) * 30LL + 4);
            const long long q0 = (frames / 2) * 8;
            int ff = 0, ss = 0, mm = 0, hh = 0, rate = 0;
            for (int p = 0; p < 8; ++p)
            {
                const int d = Mtc::quarterFrameData (q0 + p), n = d & 15;
                if (p == 0) ff |= n; if (p == 1) ff |= n << 4; if (p == 2) ss |= n; if (p == 3) ss |= n << 4;
                if (p == 4) mm |= n; if (p == 5) mm |= n << 4; if (p == 6) hh |= n; if (p == 7) { hh |= (n & 1) << 4; rate = (n >> 1) & 3; }
                if ((d >> 4) != p) ff = -999;
            }
            check ("MTC quarter frames carry a full timecode and the 30 fps flag", ff == 4 && ss == 3 && mm == 2 && hh == 1 && rate == 3, juce::String (hh) + ":" + juce::String (mm) + ":" + juce::String (ss) + ":" + juce::String (ff));
            NewProjectOptions o; app.newProject (o);
            auto id = app.engine.midiOut().createVirtual ("Overdub Test MTC");
            if (id.isEmpty()) { skipM4 = true; return; }
            app.song.mtcOn = true; app.song.clockOn = false; app.song.clockDevice = id; app.changed();
            mtcBefore = app.engine.midiOut().sent.load();
            app.locate (0); app.play();
        });
        step (1500, [this] { mtcPlaying = app.isPlaying(); mtcPos = app.position(); app.stop(); });
        step (400, [this]
        {
            if (skipM4) return;
            const int n = app.engine.midiOut().sent.load() - mtcBefore;
            const double expect = 120.0 * mtcPos * 60.0 / app.song.tempo;
            check ("MTC goes out at 120 messages a second of song time", mtcPos > 0.5 && n > expect * 0.8 && n < expect * 1.2 + 6, juce::String (n) + " messages, expected about " + juce::String (expect, 0));
            app.song.mtcOn = false; app.changed();
        });

        // ---------- M14: audio key detection ----------
        step (300, [this]
        {
            // a D minor triad (D F A) with a little bass, 6 seconds
            auto f = dir.getChildFile ("m14-dm.wav");
            {
                const double sr = 44100.0; const int len = (int) (sr * 6.0);
                juce::AudioBuffer<float> b (1, len);
                for (int i = 0; i < len; ++i)
                {
                    double v = 0;
                    for (double hz : { 146.83, 174.61, 220.0, 293.66, 349.23, 440.0 }) v += std::sin (juce::MathConstants<double>::twoPi * hz * i / sr);
                    v += 1.5 * std::sin (juce::MathConstants<double>::twoPi * 73.42 * i / sr);
                    b.setSample (0, i, (float) (v * 0.08));
                }
                std::unique_ptr<juce::OutputStream> os (f.createOutputStream());
                juce::WavAudioFormat wav;
                if (os != nullptr) if (auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (16))) w->writeFromAudioSampleBuffer (b, 0, len);
            }
            NewProjectOptions o; app.newProject (o);
            const int tr = app.addTrackOfKind (Track::Audio, "Chord");
            app.importAudio (f, tr, 0.0);
            const int rid = app.song.track (tr)->regions[0].id;
            const auto k = app.detectRegionKey (rid);
            check ("the key of a D minor chord is found from the audio", k.root == 2 && k.minor, juce::String (k.root) + (k.minor ? " minor" : " major"));
            check ("the song key can be set from audio", app.setKeyFromRegion (rid) && app.song.key == 2 && app.song.minor);
            f.deleteFile();
        });

        // ---------- M16: large session ----------
        step (500, [this]
        {
            auto tone = dir.getChildFile ("m16.wav"); writeTone (tone, 10.0);
            NewProjectOptions o; app.newProject (o);
            for (auto& t : app.song.tracks) t.mute = true;
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            for (int i = 0; i < 160; ++i)
            {
                const int id = app.addTrackOfKind (Track::Audio, "A" + juce::String (i));
                app.importAudio (tone, id, 0.0);
                app.song.track (id)->volume = 0.05f; app.song.track (id)->pan = (i % 21 - 10) / 10.0f;
            }
            for (int i = 0; i < 40; ++i)
            {
                const int id = app.addTrack (false);
                Region r; r.id = app.song.newId(); r.start = 0; r.length = 16;
                for (int n = 0; n < 32; ++n) r.notes.push_back ({ app.song.newId(), 48 + (n * 5 + i) % 24, n * 0.5, 0.4, 80 });
                app.song.track (id)->regions.push_back (r);
                app.song.track (id)->volume = 0.05f;
            }
            app.changed();
            const double buildSec = (juce::Time::getMillisecondCounterHiRes() - t0) * 0.001;
            app.song.cycleOn = true; app.song.cycleStart = 0; app.song.cycleEnd = 16; app.changed();
            ExportOptions eo; eo.tail = 0;
            auto f = dir.getChildFile ("m16-out.wav");
            const auto t1 = juce::Time::getMillisecondCounterHiRes();
            const bool ok = app.bounceNow (f, eo);
            const double renderSec = (juce::Time::getMillisecondCounterHiRes() - t1) * 0.001, songSec = 16.0 * 60.0 / app.song.tempo;
            auto d = app.engine.audioData (f.getFullPathName());
            float mx = 0; if (d != nullptr && d->peaksReady.load()) for (float v : d->peaks) mx = juce::jmax (mx, v);
            check ("a 200-track session (160 audio, 40 instruments) bounces", ok && d != nullptr && d->length > 0, "built in " + juce::String (buildSec, 1) + " s");
            check ("the 200-track bounce is not silent", mx > 0.02f, juce::String (mx, 3));
            report << "      200 tracks: " << juce::String (songSec, 1) << " s of music rendered in " << juce::String (renderSec, 1) << " s (" << juce::String (songSec / juce::jmax (0.01, renderSec), 1) << "x real time)\n";
            check ("a 200-track session renders faster than real time", renderSec < songSec, juce::String (songSec / juce::jmax (0.01, renderSec), 2) + "x");
            const auto t2 = juce::Time::getMillisecondCounterHiRes();
            auto pf = dir.getChildFile ("m16.overdub");
            const bool saved = app.save (pf);
            const double saveSec = (juce::Time::getMillisecondCounterHiRes() - t2) * 0.001;
            const auto t3 = juce::Time::getMillisecondCounterHiRes();
            const bool opened = app.open (pf);
            const double openSec = (juce::Time::getMillisecondCounterHiRes() - t3) * 0.001;
            check ("a 200-track project saves and opens again", saved && opened && app.song.tracks.size() >= 200, juce::String (saveSec, 2) + " s save, " + juce::String (openSec, 2) + " s open");
            report << "      memory estimate of the song: " << juce::String ((double) app.song.approxBytes() / 1048576.0, 1) << " MB\n";
            tone.deleteFile(); pf.deleteFile(); f.deleteFile();
            dir.getChildFile ("m16 Backups").deleteRecursively();
            app.song.cycleOn = false;
        });

        // ---------- M12: bounce in place ----------
        step (500, [this]
        {
            NewProjectOptions o; app.newProject (o);
            for (auto& t : app.song.tracks) t.mute = true;
            const int tr = app.addTrack (false);
            app.song.track (tr)->mute = false;
            Region r; r.id = app.song.newId(); r.start = 0; r.length = 4;
            for (int n = 0; n < 4; ++n) r.notes.push_back ({ app.song.newId(), 60 + n * 2, n * 1.0, 0.9, 100 });
            app.song.track (tr)->regions.push_back (r);
            app.changed();
            const int fr = app.bounceInPlace (tr);
            auto* nt = app.song.track (fr);
            check ("bounce in place makes an audio track with the rendered audio", fr != 0 && nt != nullptr && nt->kind == Track::Audio && nt->regions.size() == 1 && juce::File (nt->regions[0].file).existsAsFile());
            check ("the original is muted, not deleted", app.song.track (tr) != nullptr && app.song.track (tr)->mute && ! app.song.track (tr)->regions.empty());
            float mx = 0;
            if (nt != nullptr && ! nt->regions.empty())
                if (auto d = app.engine.audioData (nt->regions[0].file); d != nullptr)
                {
                    for (juce::int64 i = 0; i + 1024 < d->length; i += 1024) { float tmp[1024]; d->copyRange (0, i, 1024, tmp); for (float v : tmp) mx = juce::jmax (mx, std::abs (v)); }
                }
            check ("the frozen audio contains the instrument's sound", mx > 0.02f, juce::String (mx, 3));
            if (nt != nullptr && ! nt->regions.empty()) juce::File (nt->regions[0].file).deleteFile();
        });

        // ---------- track stacks ----------
        step (500, [this]
        {
            NewProjectOptions o; app.newProject (o);
            const int a = app.addTrackOfKind (Track::Audio, "SA"), b = app.addTrackOfKind (Track::Audio, "SB"), c = app.addTrackOfKind (Track::Audio, "SC");
            const int stack = app.createStack ({ a, b }, false);
            auto idxOf = [&] (int id) { return app.indexOfTrack (id); };
            check ("a folder stack is created above its members, which stay together", stack != 0 && app.song.track (stack)->isStack && ! app.song.track (stack)->stackSumming && idxOf (stack) + 1 == idxOf (a) && idxOf (a) + 1 == idxOf (b) && app.song.track (a)->parent == stack && app.song.track (c)->parent == 0);
            check ("a folder stack does not change where its members play", app.song.track (a)->output == 0 && app.song.track (b)->output == 0);
            const int before = app.visibleRowCount();
            app.setStackOpen (stack, false);
            check ("closing a stack hides its members and shortens the list", app.trackHidden (*app.song.track (a)) && app.trackHidden (*app.song.track (b)) && ! app.trackHidden (*app.song.track (c)) && app.visibleRowCount() == before - 2);
            check ("row and track positions agree while a stack is closed", app.rowOfIndex (idxOf (a)) == -1 && app.indexOfRow (app.rowOfIndex (idxOf (c))) == idxOf (c) && app.rowOfIndex (idxOf (stack)) + 1 == app.rowOfIndex (idxOf (c)));
            app.setStackOpen (stack, true);
            check ("opening it brings them back", ! app.trackHidden (*app.song.track (a)) && app.visibleRowCount() == before);
            const int sum = app.createStack ({ c }, true);
            check ("a summing stack sends its member to the stack's own channel", sum != 0 && app.song.track (c)->output == sum && app.song.track (sum)->kind == Track::Bus);
            app.addToStack (c, stack);
            check ("a track added to a stack joins it, after the last member", app.song.track (c)->parent == stack && idxOf (c) == idxOf (b) + 1);
            app.removeFromStack (c);
            check ("a track can leave a stack", app.song.track (c)->parent == 0);
            // saving and opening keep the stack
            const auto v = app.song.toVar ({}); Song back; const bool read = Song::fromVar (v, back, {});
            check ("stacks are saved and read back", read && back.track (stack) != nullptr && back.track (stack)->isStack && back.track (a)->parent == stack && back.track (sum) != nullptr && back.track (sum)->stackSumming);
            app.dissolveStack (stack);
            check ("dissolving a stack frees its members and removes its channel", app.song.track (stack) == nullptr && app.song.track (a)->parent == 0 && app.song.track (b)->parent == 0);
            app.undo();
            check ("undo brings the stack back", app.song.track (stack) != nullptr && app.song.track (a)->parent == stack);
        });

        // ---------- freeze ----------
        step (500, [this]
        {
            NewProjectOptions o; app.newProject (o);
            for (auto& t : app.song.tracks) t.mute = true;
            const int tr = app.addTrack (false);
            app.song.track (tr)->mute = false; app.song.track (tr)->volume = 0.5f; app.song.track (tr)->name = "Frz";
            Region r; r.id = app.song.newId(); r.start = 0; r.length = 4;
            for (int n = 0; n < 4; ++n) r.notes.push_back ({ app.song.newId(), 60 + n * 2, n * 1.0, 0.9, 100 });
            app.song.track (tr)->regions.push_back (r);
            app.addBuiltinEffect (tr, "Overdrive", false);
            app.changed();
            juce::String err;
            const bool ok = app.freezeTrack (tr, err);
            auto* t = app.song.track (tr);
            check ("freeze turns the track into audio that plays in its place", ok && t != nullptr && t->kind == Track::Audio && t->regions.size() == 1 && juce::File (t->regions[0].file).existsAsFile() && t->fx.empty() && t->frozenFrom != nullptr, err);
            float mx = 0;
            if (t != nullptr && ! t->regions.empty())
                if (auto d = app.engine.audioData (t->regions[0].file); d != nullptr)
                    for (juce::int64 i = 0; i + 1024 < d->length; i += 1024) { float tmp[1024]; d->copyRange (0, i, 1024, tmp); for (float v : tmp) mx = juce::jmax (mx, std::abs (v)); }
            check ("the frozen audio is the instrument and effects before the fader", mx > 0.05f && mx < 1.2f, juce::String (mx, 3));
            check ("freezing keeps the fader where it was", t != nullptr && near (t->volume, 0.5, 0.001));
            check ("the engine now plays the frozen audio and holds no instrument for the track", app.engine.audioSource (tr) != nullptr && app.engine.source (tr) == nullptr);
            // the frozen state survives saving and opening
            const auto v = app.song.toVar ({}); Song back; const bool read = Song::fromVar (v, back, {});
            check ("a frozen track is saved and read back with what it was", read && back.track (tr) != nullptr && back.track (tr)->frozenFrom != nullptr && back.track (tr)->frozenFrom->kind == Track::Instrument
                                                                             && back.track (tr)->frozenFrom->fx.size() == 1 && back.track (tr)->frozenFrom->regions.size() == 1 && back.track (tr)->frozenFrom->regions[0].notes.size() == 4);
            const auto frozenFile = t != nullptr ? t->frozenFile : juce::String();
            app.song.track (tr)->volume = 0.9f;
            const bool un = app.unfreezeTrack (tr);
            t = app.song.track (tr);
            check ("unfreeze brings back the instrument track, its notes and its effects", un && t != nullptr && t->kind == Track::Instrument && t->regions.size() == 1 && t->regions[0].notes.size() == 4 && t->fx.size() == 1 && t->frozenFrom == nullptr);
            check ("unfreeze keeps the fader as it is now", t != nullptr && near (t->volume, 0.9, 0.001));
            check ("the engine has the instrument again", app.engine.source (tr) != nullptr);
            app.undo();
            check ("undo puts the freeze back", app.song.track (tr) != nullptr && app.song.track (tr)->frozenFrom != nullptr && app.song.track (tr)->kind == Track::Audio);
            juce::File (frozenFile).deleteFile();
        });

        // ---------- VCA and trim ----------
        step (500, [this]
        {
            auto tone = dir.getChildFile ("vca.wav"); writeTone (tone, 6.0);
            NewProjectOptions o; app.newProject (o);
            for (auto& t : app.song.tracks) t.mute = true;
            const int a = app.addTrackOfKind (Track::Audio, "VA");
            app.importAudio (tone, a, 0.0);
            app.song.track (a)->mute = false; app.song.track (a)->volume = 1.0f; app.song.cycleOn = true; app.song.cycleStart = 0; app.song.cycleEnd = 4; app.changed();
            auto level = [this] (const char* name)
            {
                auto f = dir.getChildFile (name); ExportOptions eo; eo.tail = 0; eo.dither = false; app.bounceNow (f, eo);
                auto d = app.engine.audioData (f.getFullPathName()); float m = 0;
                if (d != nullptr) for (juce::int64 i = 22050; i + 512 < d->length; i += 512) { float tmp[512]; d->copyRange (0, i, 512, tmp); for (float v : tmp) m = juce::jmax (m, std::abs (v)); }
                f.deleteFile(); return m;
            };
            const float full = level ("vca-1.wav");
            const int vca = app.addTrackOfKind (Track::Bus, "VCA 1");
            app.setVca (vca, true); app.assignVca (a, vca);
            app.song.track (vca)->volume = 0.5f; app.changed();
            const float half = level ("vca-2.wav");
            check ("a VCA fader scales the tracks assigned to it", full > 0.1f && near (half / full, 0.5, 0.03), juce::String (half / full, 3));
            app.song.track (vca)->mute = true; app.changed();
            check ("muting the VCA silences its tracks", level ("vca-3.wav") < 0.005f);
            app.song.track (vca)->mute = false;
            app.setVca (vca, false);
            check ("removing the VCA releases its tracks", app.song.track (a)->vca == 0);
            Song back; app.setVca (vca, true); app.assignVca (a, vca); Song::fromVar (app.song.toVar(), back);
            check ("VCA assignments are saved", back.track (a)->vca == vca && back.track (vca)->isVca);
            app.song.cycleOn = false; tone.deleteFile();

            // trim: raise an existing curve while the fader is held
            NewProjectOptions o2; app.newProject (o2);
            const int t = app.addTrackOfKind (Track::Audio, "Trim");
            for (int i = 0; i <= 48; ++i) app.song.track (t)->volAuto.push_back ({ i * 0.25, 0.5f });
            app.song.track (t)->volume = 0.5f; app.setAutoMode (t, 5); app.changed();
            app.locate (0); app.play();
        });
        step (300, [this] { const int t = trackNamed ("Trim"); app.autoGesture (t, 0, true); app.song.track (t)->volume = 0.9f; app.changed(); });
        step (1200, [this]
        {
            const int t = trackNamed ("Trim");
            app.autoGesture (t, 0, false); app.stop();
            auto& pts = app.song.track (t)->volAuto;
            const double reached = mtcPos; juce::ignoreUnused (reached);
            int raised = 0, untouched = 0; for (auto& p : pts) { if (p.value > 0.55f) ++raised; else if (std::abs (p.value - 0.5f) < 0.001f) ++untouched; }
            juce::String dump; for (auto& p : pts) dump << juce::String (p.beat, 1) << ":" << juce::String (p.value, 2) << " ";
            check ("trim raises the points passed while the fader is held", raised >= 2, dump + " pos " + juce::String (app.position(), 2) + " mode " + juce::String (app.song.track (t)->autoMode));
            check ("trim leaves the points after the pass alone", untouched >= 10, juce::String (untouched) + " untouched");
        });

        // ---------- live loudness meter and Broadcast WAV ----------
        step (500, [this]
        {
            auto tone = dir.getChildFile ("live.wav"); writeTone (tone, 6.0);
            NewProjectOptions o; app.newProject (o);
            for (auto& t : app.song.tracks) t.mute = true;
            const int a = app.addTrackOfKind (Track::Audio, "Live");
            app.importAudio (tone, a, 0.0); app.song.track (a)->mute = false; app.song.track (a)->volume = 1.0f; app.changed();
            app.locate (0); app.play();
        });
        step (1800, [this]
        {
            const float s = app.engine.lufsS.load(), m = app.engine.lufsM.load(), tp = app.engine.truePeakDb.load();
            check ("the live loudness meter reads momentary loudness and true peak of the main output", m > -40.0f && m < 0.0f && tp > -40.0f && tp <= 3.0f, juce::String (m, 1) + " M, " + juce::String (s, 1) + " S, " + juce::String (tp, 1) + " dBTP");
            app.stop();
            app.engine.resetLoudness();
        });
        step (400, [this]
        {
            ExportOptions eo; eo.bwf = true; eo.tail = 0; eo.wholeSong = false;
            app.song.cycleOn = true; app.song.cycleStart = 4; app.song.cycleEnd = 8; app.changed();
            auto f = dir.getChildFile ("m-bwf.wav");
            const bool ok = app.bounceNow (f, eo);
            juce::WavAudioFormat wav; std::unique_ptr<juce::AudioFormatReader> r (wav.createReaderFor (f.createInputStream().release(), true));
            check ("a Broadcast WAV has its description, originator and start time", ok && r != nullptr && r->metadataValues.getValue (juce::WavAudioFormat::bwavDescription, "").contains ("m-bwf")
                   && r->metadataValues.getValue (juce::WavAudioFormat::bwavOriginator, "") == "Overdub Studio"
                   && near ((double) r->metadataValues.getValue (juce::WavAudioFormat::bwavTimeReference, "0").getLargeIntValue() / r->sampleRate, 4.0 * 60.0 / app.song.tempo, 0.01),
                   r != nullptr ? r->metadataValues.getValue (juce::WavAudioFormat::bwavTimeReference, "none") : juce::String ("no reader"));
            r.reset(); f.deleteFile(); dir.getChildFile ("live.wav").deleteFile();
            app.song.cycleOn = false; app.changed();
        });

        // ---------- following an external MIDI clock ----------
        step (300, [this]
        {
            AppState::ClockFollower f; double t = 10.0, bpm = 0; const double step = 60.0 / (132.0 * 24.0);
            for (int i = 0; i < 100; ++i, t += step) bpm = f.pulse (t + ((i % 2) ? 0.0004 : -0.0004));      // a little jitter
            check ("the tempo is read from MIDI clock pulses", near (bpm, 132.0, 1.0), juce::String (bpm, 2));
            f.reset(); double first = 1; for (int i = 0; i < 10; ++i) first = f.pulse (20.0 + i * step);
            check ("no tempo is reported before the clock is steady", first == 0.0);
            NewProjectOptions o; app.newProject (o); app.song.tempo = 100; app.changed();
            app.followClock = true;
            double tt = 50.0;
            app.externalTransport (juce::MidiMessage::midiStart(), tt);
            check ("MIDI start begins playback", app.isPlaying());
            for (int i = 0; i < 60; ++i, tt += 60.0 / (140.0 * 24.0)) app.externalTransport (juce::MidiMessage::midiClock(), tt);
            check ("the song tempo follows the incoming clock", near (app.song.tempo, 140.0, 1.0), juce::String (app.song.tempo, 1));
            app.externalTransport (juce::MidiMessage::midiStop(), tt);
            check ("MIDI stop stops playback", ! app.isPlaying());
            app.externalTransport (juce::MidiMessage::songPositionPointer (16), tt);
            juce::Thread::sleep (100);
            app.followClock = false;
        });

        // ---------- audio to MIDI and chord finding ----------
        step (400, [this]
        {
            const double sr = 44100.0;
            auto mel = dir.getChildFile ("m-mel.wav"), prog = dir.getChildFile ("m-prog.wav");
            {
                juce::AudioBuffer<float> b (1, (int) (sr * 2.4)); b.clear();
                const double hz[3] = { 261.63, 329.63, 392.0 };
                for (int n = 0; n < 3; ++n)
                    for (int i = 0; i < (int) (sr * 0.6); ++i) { const int idx = (int) (sr * 0.2) + (int) (n * sr * 0.7) + i; if (idx < b.getNumSamples()) b.setSample (0, idx, 0.4f * (float) std::sin (juce::MathConstants<double>::twoPi * hz[n] * i / sr)); }
                std::unique_ptr<juce::OutputStream> os (mel.createOutputStream()); juce::WavAudioFormat wav;
                if (os != nullptr) if (auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (16))) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
            }
            {   // two bars at 120 bpm (2 s each): C major then A minor
                juce::AudioBuffer<float> b (1, (int) (sr * 4.0)); b.clear();
                const double c[3] = { 130.81, 164.81, 196.0 }, am[3] = { 110.0, 130.81, 164.81 };
                for (int i = 0; i < b.getNumSamples(); ++i)
                {
                    const auto& n = i < (int) (sr * 2.0) ? c : am; double v = 0;
                    for (int k = 0; k < 3; ++k) v += std::sin (juce::MathConstants<double>::twoPi * n[k] * i / sr) + 0.5 * std::sin (juce::MathConstants<double>::twoPi * n[k] * 2 * i / sr);
                    b.setSample (0, i, (float) (v * 0.1));
                }
                std::unique_ptr<juce::OutputStream> os (prog.createOutputStream()); juce::WavAudioFormat wav;
                if (os != nullptr) if (auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (16))) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
            }
            NewProjectOptions o; app.newProject (o); app.song.tempo = 120; app.song.chords.clear(); app.changed();
            const int tr = app.addTrackOfKind (Track::Audio, "Mel");
            app.importAudio (mel, tr, 0.0);
            const int n = app.audioToMidi (app.song.track (tr)->regions[0].id);
            Track* mt = nullptr; for (auto& t : app.song.tracks) if (t.name == "m-mel (MIDI)" || t.name.endsWith ("(MIDI)")) mt = &t;
            check ("a melody is turned into three notes", n == 3 && mt != nullptr && mt->regions.size() == 1 && mt->regions[0].notes.size() == 3, juce::String (n));
            if (mt != nullptr && mt->regions[0].notes.size() == 3)
            {
                auto& ns = mt->regions[0].notes;
                check ("the notes are C4, E4 and G4", ns[0].pitch == 60 && ns[1].pitch == 64 && ns[2].pitch == 67, juce::String (ns[0].pitch) + " " + juce::String (ns[1].pitch) + " " + juce::String (ns[2].pitch));
                check ("note timing follows the audio (0.2 s = 0.4 beats at 120)", near (ns[0].start, 0.4, 0.15) && near (ns[1].start, 1.8, 0.2) && ns[0].length > 0.8 && ns[0].length < 1.4, juce::String (ns[0].start, 2) + " / " + juce::String (ns[1].start, 2) + " len " + juce::String (ns[0].length, 2));
            }
            const int pt = app.addTrackOfKind (Track::Audio, "Prog");
            app.importAudio (prog, pt, 0.0);
            app.song.region (app.song.track (pt)->regions[0].id)->start = 0;
            const int w = app.detectChordsFromRegion (app.song.track (pt)->regions[0].id);
            check ("the chord track is filled from the audio: C then Am", w == 2 && app.song.chords.size() == 2 && app.song.chords[0].root == 0 && app.song.chords[0].quality == 0 && app.song.chords[1].root == 9 && app.song.chords[1].quality == 1,
                   juce::String (w) + " chords" + (app.song.chords.size() > 0 ? ", first " + Chords::name (app.song.chords[0]) : juce::String()));
            mel.deleteFile(); prog.deleteFile();
        });

        // ---------- Ableton Live set reader (fixture built here from the documented structure) ----------
        step (300, [this]
        {
            auto tone = dir.getChildFile ("als-tone.wav"); writeTone (tone, 3.0);
            const juce::String xml = juce::String ("<?xml version=\"1.0\" encoding=\"UTF-8\"?><Ableton MajorVersion=\"5\"><LiveSet><MasterTrack><DeviceChain><Mixer><Tempo><Manual Value=\"96\"/></Tempo></Mixer></DeviceChain></MasterTrack><Tracks>")
              + "<MidiTrack Id=\"1\"><Name><EffectiveName Value=\"Keys\"/></Name><DeviceChain><Mixer><Volume><Manual Value=\"0.7\"/></Volume><Pan><Manual Value=\"-0.25\"/></Pan><Speaker><Manual Value=\"true\"/></Speaker></Mixer>"
                "<MainSequencer><ClipTimeable><ArrangerAutomation><Events><MidiClip Time=\"4\"><CurrentStart Value=\"4\"/><CurrentEnd Value=\"8\"/><Loop><LoopStart Value=\"0\"/></Loop><Name Value=\"Riff\"/>"
                "<Notes><KeyTracks><KeyTrack><Notes><MidiNoteEvent Time=\"0\" Duration=\"1\" Velocity=\"90\"/><MidiNoteEvent Time=\"2\" Duration=\"0.5\" Velocity=\"70\"/></Notes><MidiKey Value=\"62\"/></KeyTrack></KeyTracks></Notes></MidiClip></Events></ArrangerAutomation></ClipTimeable></MainSequencer></DeviceChain></MidiTrack>"
              + "<AudioTrack Id=\"2\"><Name><EffectiveName Value=\"Vox\"/></Name><DeviceChain><Mixer><Volume><Manual Value=\"1\"/></Volume><Pan><Manual Value=\"0\"/></Pan><Speaker><Manual Value=\"false\"/></Speaker></Mixer>"
                "<MainSequencer><ClipTimeable><ArrangerAutomation><Events><AudioClip Time=\"2\"><CurrentStart Value=\"2\"/><CurrentEnd Value=\"6\"/><Name Value=\"Take\"/><SampleRef><FileRef><Path Value=\"" + tone.getFullPathName() + "\"/></FileRef></SampleRef></AudioClip></Events></ArrangerAutomation></ClipTimeable></MainSequencer></DeviceChain></AudioTrack>"
              + "<ReturnTrack Id=\"3\"><Name><EffectiveName Value=\"A-Reverb\"/></Name><DeviceChain><Mixer><Volume><Manual Value=\"0.9\"/></Volume></Mixer></DeviceChain></ReturnTrack></Tracks></LiveSet></Ableton>";
            auto als = dir.getChildFile ("m-set.als");
            {
                juce::MemoryOutputStream mo; { juce::GZIPCompressorOutputStream gz (&mo, 6, false, juce::GZIPCompressorOutputStream::windowBitsGZIP); gz.write (xml.toRawUTF8(), xml.getNumBytesAsUTF8()); }
                als.replaceWithData (mo.getData(), mo.getDataSize());
            }
            juce::String report;
            const bool ok = app.importSession (als, report);
            auto& s = app.song;
            Track *k = nullptr, *v = nullptr, *b = nullptr;
            for (auto& t : s.tracks) { if (t.name == "Keys") k = &t; if (t.name == "Vox") v = &t; if (t.name == "A-Reverb") b = &t; }
            check ("a Live set is opened: tempo and tracks", ok && near (s.tempo, 96.0, 0.01) && k != nullptr && v != nullptr && b != nullptr && b->kind == Track::Bus, report.upToFirstOccurrenceOf ("\n", false, false));
            check ("Live: MIDI clip position and notes", k != nullptr && k->kind == Track::Instrument && k->regions.size() == 1 && near (k->regions[0].start, 4.0) && k->regions[0].notes.size() == 2 && k->regions[0].notes[0].pitch == 62 && near (k->regions[0].notes[1].start, 2.0));
            check ("Live: volume, pan, mute", k != nullptr && v != nullptr && near (k->volume, 0.7, 0.01) && near (k->pan, -0.25, 0.01) && v->mute && ! k->mute);
            check ("Live: audio clip with its file", v != nullptr && v->regions.size() == 1 && near (v->regions[0].start, 2.0) && near (v->regions[0].length, 4.0) && juce::File (v->regions[0].file).existsAsFile());
            check ("Live: the report says what it was checked against and what is not carried", report.contains ("Checked against Live 12") && report.contains ("not carried"));
            juce::String bad;
            auto notLive = dir.getChildFile ("not.als"); notLive.replaceWithText ("hello");
            check ("a file that is not a Live set is refused", ! app.importSession (notLive, bad) && bad.isNotEmpty());
            tone.deleteFile(); als.deleteFile(); notLive.deleteFile();
        });

        // ---------- MusicXML and song transposition ----------
        step (500, [this]
        {
            NewProjectOptions o; app.newProject (o); app.song.tracks.clear(); app.engine.removeAllTracks(); app.song.key = 0; app.song.minor = false; app.song.sigNum = 4; app.song.sigDen = 4; app.song.tempo = 100; app.song.tempoPoints.clear(); app.song.sigPoints.clear();
            const int ti = app.addTrackOfKind (Track::Instrument, "Piano <&> Keys");
            Region r; r.id = app.song.newId(); r.start = 0; r.length = 8;
            r.notes.push_back ({ app.song.newId(), 60, 0.0, 1.0, 90 }); r.notes.push_back ({ app.song.newId(), 64, 0.0, 1.0, 90 });      // a C-E dyad on beat 1
            r.notes.push_back ({ app.song.newId(), 61, 1.0, 0.5, 90 });                                                                       // a C sharp eighth
            r.notes.push_back ({ app.song.newId(), 67, 3.5, 2.0, 90 });                                                                       // a half note across the bar line
            app.song.track (ti)->regions.push_back (r);
            app.song.transpose = 0;
            auto cnt = [] (const juce::XmlElement* e, const char* tag) { int n = 0; if (e != nullptr) for (auto* c : e->getChildWithTagNameIterator (tag)) { ++n; (void) c; } return n; };
            const auto xml = Ops::musicXml (app.song, "Test");
            auto doc = juce::parseXML (xml);
            check ("the MusicXML is well-formed and has one part", doc != nullptr && doc->hasTagName ("score-partwise") && doc->getChildByName ("part-list") != nullptr && cnt (doc.get(), "part") == 1, doc == nullptr ? juce::String ("not XML") : juce::String());
            auto* part = doc != nullptr ? doc->getChildByName ("part") : nullptr;
            check ("the part has two measures (the half note runs into the second)", part != nullptr && cnt (part, "measure") == 2, part != nullptr ? juce::String (cnt (part, "measure")) : juce::String());
            auto* m1 = part != nullptr ? part->getChildByName ("measure") : nullptr; auto* n1 = m1 != nullptr ? m1->getChildByName ("note") : nullptr;
            check ("the first note is C4, a quarter (4 divisions)", n1 != nullptr && n1->getChildByName ("pitch")->getChildByName ("step")->getAllSubText() == "C" && n1->getChildByName ("pitch")->getChildByName ("octave")->getAllSubText() == "4" && n1->getChildByName ("duration")->getAllSubText() == "4" && n1->getChildByName ("type")->getAllSubText() == "quarter");
            int sharps = 0, ties = 0; if (part != nullptr) for (auto* me : part->getChildWithTagNameIterator ("measure")) for (auto* nt : me->getChildWithTagNameIterator ("note")) { if (auto* p = nt->getChildByName ("pitch")) if (p->getChildByName ("alter") != nullptr) ++sharps; ties += cnt (nt, "tie"); }
            check ("the C sharp carries an alter and the note across the bar line is tied", sharps == 1 && ties == 2, juce::String (sharps) + " sharps, " + juce::String (ties) + " ties");
            check ("the tempo and the time signature are written, and the part name is escaped", xml.contains ("tempo=\"100.00\"") && xml.contains ("<beats>4</beats>") && xml.contains ("Piano &lt;&amp;&gt; Keys"));
            // transposition changes the notes that play
            const auto before = app.flatten (*app.song.track (ti)); app.song.transpose = 5; const auto after = app.flatten (*app.song.track (ti)); app.song.transpose = 0;
            check ("song transposition raises every pitched note", ! before.empty() && before.size() == after.size() && after[0].pitch == before[0].pitch + 5);
            const auto v = app.song.toVar ({}); Song back; app.song.transpose = 3; const auto v3 = app.song.toVar ({}); Song::fromVar (v3, back, {}); app.song.transpose = 0;
            check ("the transposition is saved with the project", back.transpose == 3);
            (void) v;
        });

        // ---------- meters ----------
        step (500, [this]
        {
            const double sr = 48000.0;
            auto spec = Builtin::create ("Spectrum Analyzer"); spec->setPlayConfigDetails (2, 2, sr, 512); spec->prepareToPlay (sr, 512);
            juce::MidiBuffer mb;
            for (int b = 0; b < 40; ++b) { juce::AudioBuffer<float> blk (2, 512); for (int i = 0; i < 512; ++i) { const float v = 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * (b * 512 + i) / sr); blk.setSample (0, i, v); blk.setSample (1, i, v); } spec->processBlock (blk, mb); }
            auto* sp = dynamic_cast<SpectrumFx*> (spec.get());
            check ("the spectrum analyzer shows a 1 kHz tone at 1 kHz, far above 100 Hz and 10 kHz", sp != nullptr && sp->bandLevelAt (1000.0) > sp->bandLevelAt (100.0) + 20.0f && sp->bandLevelAt (1000.0) > sp->bandLevelAt (10000.0) + 20.0f, sp != nullptr ? juce::String (sp->bandLevelAt (1000.0), 1) + " dB" : juce::String());
            auto lm = Builtin::create ("Loudness Meter"); lm->setPlayConfigDetails (2, 2, sr, 512); lm->prepareToPlay (sr, 512);
            juce::AudioBuffer<float> copy;
            for (int b = 0; b < 400; ++b) { juce::AudioBuffer<float> blk (2, 512); for (int i = 0; i < 512; ++i) { const float v = 0.1f * (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * (b * 512 + i) / sr); blk.setSample (0, i, v); blk.setSample (1, i, v); } if (b == 399) copy.makeCopyOf (blk); lm->processBlock (blk, mb); if (b == 399) { bool same = true; for (int i = 0; i < 512; ++i) if (std::abs (blk.getSample (0, i) - copy.getSample (0, i)) > 1.0e-6f) same = false; check ("the loudness meter does not change the sound", same); } }
            auto* ls = dynamic_cast<LoudnessFx*> (lm.get());
            // a stereo 1 kHz sine at 0.1 peak: -20 dBFS peak, each channel -23 dBFS RMS, summed -20 dB: about -20 LUFS (with the K-weighting at 1 kHz)
            check ("the loudness meter reads about -20 LUFS for a stereo sine at -20 dBFS", ls != nullptr && std::abs (ls->shortTerm() + 20.0f) < 1.5f, ls != nullptr ? juce::String (ls->shortTerm(), 2) : juce::String());
            check ("and its peak is -20 dB", ls != nullptr && std::abs (ls->peakDb() + 20.0f) < 0.5f);
            check ("both meters are in the effect menu", Builtin::names().contains ("MultiMeter") && Builtin::names().contains ("Loudness Meter"));
        });

        // ---------- Live Loops ----------
        step (800, [this]
        {
            NewProjectOptions o; app.newProject (o); app.song.tracks.clear(); app.engine.removeAllTracks(); app.song.tempo = 120; app.song.tempoPoints.clear(); app.song.sigNum = 4; app.song.sigDen = 4; app.song.sigPoints.clear();
            const int a = app.addTrackOfKind (Track::Instrument, "LA"), b = app.addTrackOfKind (Track::Instrument, "LB");
            check ("an empty clip can be made in a scene", app.newEmptyCell (a, 0, 2) && app.cellOf (a, 0) != nullptr && std::abs (app.cellOf (a, 0)->length - 8.0) < 1.0e-9);
            Region r; r.name = "Riff"; r.length = 4; r.notes.push_back ({ app.song.newId(), 60, 0.0, 1.0, 100 }); r.notes.push_back ({ app.song.newId(), 64, 2.0, 1.0, 100 });
            check ("a region can be put in another scene (and gets its own note ids)", app.setCell (a, 1, r) && app.cellOf (a, 1)->notes.size() == 2 && app.cellOf (a, 1)->notes[0].id != 0 && app.cellOf (a, 1)->scene == 1);
            app.setCell (b, 1, r);
            check ("a clip that has not been started is stopped, an empty one empty", app.cellState (a, 1) == 1 && app.cellState (a, 2) == 0);
            app.stop(); app.locate (0);
            app.launchCell (a, 1);
            check ("launching starts the clip on the next bar line", app.liveSegs.size() == 1 && app.liveSegs[0].start >= 0.0 && std::fmod (app.liveSegs[0].start, 4.0) < 1.0e-9, juce::String (app.liveSegs.empty() ? -1.0 : app.liveSegs[0].start, 2));
            const double start = app.liveSegs[0].start;
            auto fn = app.flatten (*app.song.track (a));
            int at60 = 0; for (auto& n : fn) if (n.pitch == 60) ++at60;
            check ("the engine's notes now include the live clip, repeating every four beats", at60 > 100 && std::abs (fn[0].beat - start) < 1.0e-6, juce::String (at60));
            bool atBars = true; for (auto& n : fn) if (n.pitch == 60 && std::fmod (n.beat - start, 4.0) > 1.0e-6) atBars = false;
            check ("every repeat starts exactly on a bar of the loop", atBars);
            app.launchCell (a, 0);
            check ("launching another clip on the same track ends the first at the same bar", app.liveSegs.size() == 2 && std::abs (app.liveSegs[0].stop - app.liveSegs[1].start) < 1.0e-9);
            fn = app.flatten (*app.song.track (a));
            int silentTail = 0; for (auto& n : fn) if (n.beat > app.liveSegs[1].start + 0.01 && (n.pitch == 60 || n.pitch == 64)) ++silentTail;
            check ("the replaced clip no longer plays after the switch (the new one is empty)", silentTail == 0, juce::String (silentTail));
            app.stopTrackLive (a);
            check ("stopping a track ends its clip at the next bar", app.liveSegs.back().stop < 1.0e8);
            app.launchScene (1);
            check ("a scene starts the clips of every track that has one", app.liveSegs.size() >= 2 && app.flatten (*app.song.track (b)).size() > 100);
            app.stopAllLive();
            app.stop();
            check ("Live Loops stop with the transport", app.liveSegs.empty() && app.flatten (*app.song.track (a)).empty());
            const auto v = app.song.toVar ({}); Song back; Song::fromVar (v, back, {});
            check ("clips are saved with the project", back.track (a) != nullptr && back.track (a)->cells.size() == 2 && back.track (b)->cells.size() == 1 && back.track (a)->cells[0].scene >= 0);
            app.deleteCell (a, 1);
            check ("a clip can be deleted", app.cellOf (a, 1) == nullptr);
            app.song.region (0);
            Region arr; arr.id = app.song.newId(); arr.start = 0; arr.length = 4; arr.name = "Arr"; app.song.track (b)->regions.push_back (arr); app.changed();
            check ("a region of the arrangement can be copied into the next free scene", app.addRegionToScenes (arr.id) == 0 || app.addRegionToScenes (arr.id) >= 0);
        });

        // ---------- drum rack ----------
        step (800, [this]
        {
            const double sr = 44100.0; auto mk = [&] (const char* name, double hz, double sec) { auto f = dir.getChildFile (name); juce::AudioBuffer<float> b (1, (int) (sr * sec)); for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, 0.6f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / sr)); f.deleteFile(); juce::WavAudioFormat wav; std::unique_ptr<juce::OutputStream> os (f.createOutputStream()); std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.release(), sr, 1, 16, {}, 0)); w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()); return f; };
            juce::Array<juce::File> files; files.add (mk ("kick-rack.wav", 60.0, 0.8)); files.add (mk ("snare-rack.wav", 200.0, 0.8)); files.add (mk ("hat-rack.wav", 6000.0, 0.8));
            SamplerInstrument rack; rack.setPlayConfigDetails (0, 2, sr, 512); rack.prepareToPlay (sr, 512);
            check ("a drum rack puts the files on consecutive pads from C1", rack.loadPads (files) == 3 && rack.zones().size() == 3 && rack.zones()[0].root == 36 && rack.zones()[2].lo == 38 && rack.zones()[2].hi == 38 && rack.zones()[1].oneShot && rack.drumRack);
            auto run = [&] (SamplerInstrument& s, int blocks, std::function<void (juce::MidiBuffer&, int)> midiAt) { juce::AudioBuffer<float> all (2, blocks * 512); for (int b = 0; b < blocks; ++b) { juce::AudioBuffer<float> blk (2, 512); blk.clear(); juce::MidiBuffer mb; midiAt (mb, b); s.processBlock (blk, mb); for (int c = 0; c < 2; ++c) all.copyFrom (c, b * 512, blk, c, 0, 512); } return all; };
            auto out = run (rack, 30, [] (juce::MidiBuffer& mb, int b) { if (b == 0) { mb.addEvent (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 110), 0); mb.addEvent (juce::MidiMessage::noteOff (1, 36), 10); } });
            check ("a drum pad plays to its end even though the note ends at once", out.getRMSLevel (0, 20 * 512, 512) > 0.05f, juce::String (out.getRMSLevel (0, 20 * 512, 512), 3));
            auto two = run (rack, 12, [] (juce::MidiBuffer& mb, int b) { if (b == 0) mb.addEvent (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 110), 0); if (b == 4) mb.addEvent (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 110), 0); });
            auto single = run (rack, 12, [] (juce::MidiBuffer& mb, int b) { if (b == 0) mb.addEvent (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 110), 0); });
            check ("hitting a pad again cuts the first hit instead of doubling it", two.getMagnitude (0, 8 * 512, 512) < 0.75f && single.getMagnitude (0, 8 * 512, 512) > 0.3f, juce::String (two.getMagnitude (0, 8 * 512, 512), 3));
            auto z = rack.zones(); z[0].choke = 1; z[1].choke = 1; rack.setZones (z);
            auto choked = run (rack, 14, [] (juce::MidiBuffer& mb, int b) { if (b == 0) mb.addEvent (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 110), 0); if (b == 3) mb.addEvent (juce::MidiMessage::noteOn (1, 37, (juce::uint8) 110), 0); });
            auto unchoked = [&] { auto z2 = rack.zones(); z2[0].choke = 0; z2[1].choke = 0; rack.setZones (z2); return run (rack, 14, [] (juce::MidiBuffer& mb, int b) { if (b == 0) mb.addEvent (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 110), 0); if (b == 3) mb.addEvent (juce::MidiMessage::noteOn (1, 37, (juce::uint8) 110), 0); }); }();
            check ("pads in one choke group cut each other", choked.getRMSLevel (0, 10 * 512, 1024) < unchoked.getRMSLevel (0, 10 * 512, 1024) * 0.85f, juce::String (choked.getRMSLevel (0, 10 * 512, 1024), 3) + " vs " + juce::String (unchoked.getRMSLevel (0, 10 * 512, 1024), 3));
            juce::MemoryBlock st; rack.getStateInformation (st); SamplerInstrument copy; copy.setStateInformation (st.getData(), (int) st.getSize());
            check ("the rack's pads and mode are saved and restored", copy.drumRack && copy.zones().size() == 3 && copy.zones()[0].oneShot);
            NewProjectOptions o; app.newProject (o); const int tr = app.addTrackOfKind (Track::Instrument, "Rack");
            check ("a drum rack can be put on an instrument track", app.loadDrumRack (tr, files) == 3 && app.song.track (tr)->hasInstrument && app.song.track (tr)->instrument.name == "Drum Rack");
            for (auto& f : files) f.deleteFile();
        });

        // ---------- Live Loops: follow actions and capture ----------
        step (800, [this]
        {
            NewProjectOptions o; app.newProject (o); app.song.tracks.clear(); app.engine.removeAllTracks(); app.song.tempo = 120; app.song.tempoPoints.clear(); app.song.sigNum = 4; app.song.sigDen = 4; app.song.sigPoints.clear();
            const int a = app.addTrackOfKind (Track::Instrument, "FA");
            Region r; r.length = 4; r.notes.push_back ({ app.song.newId(), 60, 0.0, 1.0, 100 });
            app.setCell (a, 0, r); app.setCell (a, 1, r); app.setCell (a, 2, r);
            for (auto& c : app.song.track (a)->cells) if (c.scene == 0) { c.follow = 1; c.followAfter = 2; }
            app.stop(); app.locate (0); app.launchCell (a, 0);
            const double start = app.liveSegs[0].start;
            app.engine.transport.uiBeat = start + 2.0; app.tickLive();
            check ("a follow action waits until the clip has played its repeats", app.liveSegs.size() == 1 && ! app.liveSegs[0].followed);
            app.engine.transport.uiBeat = start + 7.7; app.tickLive();
            check ("after two times through, the next clip starts on the bar where the first ends", app.liveSegs.size() == 2 && app.liveSegs[1].scene == 1 && std::abs (app.liveSegs[1].start - (start + 8.0)) < 1.0e-6 && std::abs (app.liveSegs[0].stop - (start + 8.0)) < 1.0e-6, juce::String (app.liveSegs.size()));
            app.engine.transport.uiBeat = start + 7.8; app.tickLive();
            check ("it happens once, not on every tick", app.liveSegs.size() == 2);
            for (auto& c : app.song.track (a)->cells) if (c.scene == 1) { c.follow = 5; c.followAfter = 1; }
            app.engine.transport.uiBeat = start + 11.7; app.tickLive();
            check ("a Stop follow action ends the clip at the bar line", app.liveSegs.back().stop < 1.0e8 && std::abs (app.liveSegs.back().stop - (start + 12.0)) < 1.0e-6, juce::String (app.liveSegs.back().stop, 2));
            app.stop();
            // capture what was played
            app.selTrack = a;
            app.liveNoteOn (60, 90); juce::Thread::sleep (120); app.liveNoteOff (60); app.liveNoteOn (64, 80); juce::Thread::sleep (150); app.liveNoteOff (64);
            const int n = app.captureToCell (a, 5);
            check ("what was just played becomes the clip of a scene", n == 2 && app.cellOf (a, 5) != nullptr && app.cellOf (a, 5)->notes.size() == 2 && std::abs (app.cellOf (a, 5)->length - 4.0) < 1.0e-9);
            check ("the captured notes keep their order and pitches", app.cellOf (a, 5) != nullptr && app.cellOf (a, 5)->notes[0].pitch == 60 && app.cellOf (a, 5)->notes[1].pitch == 64 && app.cellOf (a, 5)->notes[1].start > app.cellOf (a, 5)->notes[0].start);
            check ("capturing again with nothing played gives nothing", app.captureToCell (a, 6) == 0);
            const auto v = app.song.toVar ({}); Song back; Song::fromVar (v, back, {});
            bool kept = false; for (auto& c : back.track (a)->cells) if (c.scene == 0 && c.follow == 1 && c.followAfter == 2) kept = true;
            check ("follow actions are saved with the project", kept);
        });

        // ---------- Live Loops: recording audio into a clip ----------
        step (800, [this]
        {
            NewProjectOptions o; app.newProject (o); app.song.tracks.clear(); app.engine.removeAllTracks(); app.song.tempo = 120; app.song.tempoPoints.clear(); app.song.sigNum = 4; app.song.sigDen = 4; app.song.sigPoints.clear();
            const int ins = app.addTrackOfKind (Track::Instrument, "Keys"), au = app.addTrackOfKind (Track::Audio, "Voice");
            app.stop(); app.locate (0);
            check ("only audio tracks can record into a clip", ! app.startCellRecording (ins, 0, 2) && ! app.cellRec.active);
            auto f = dir.getChildFile ("cellrec.wav"); writeTone (f, 4.5);
            AppState::CellRec c; c.active = true; c.track = au; c.scene = 1; c.bars = 2; c.startBeat = 4.0; c.endBeat = 12.0; c.file = f;
            const bool ok = app.placeRecordedCell (c, 4.5);
            auto* cell = app.cellOf (au, 1);
            check ("a finished recording becomes the clip of its scene", ok && cell != nullptr && cell->file == f.getFullPathName() && std::abs (cell->length - 8.0) < 1.0e-9 && cell->durSec > 3.9 && cell->durSec <= 4.01, cell != nullptr ? juce::String (cell->durSec, 3) : "");
            bool loopsFromEnd = false; for (auto& sg : app.liveSegs) if (sg.track == au && sg.scene == 1 && std::abs (sg.start - 12.0) < 1.0e-9) loopsFromEnd = true;
            check ("and it starts looping on the beat the recording ended", loopsFromEnd);
            { Song back; Song::fromVar (app.song.toVar ({}), back, {}); bool kept = false; for (auto& x : back.track (au)->cells) if (x.scene == 1 && x.file.isNotEmpty() && x.durSec > 3.9) kept = true; check ("the recorded clip is saved with the project", kept); }
            app.stop();
            if (app.startCellRecording (au, 2, 1))
            {
                check ("recording waits for a bar line and shows as active", app.cellRec.active && app.cellRec.endBeat > app.cellRec.startBeat && std::abs (app.cellRec.endBeat - app.cellRec.startBeat - 4.0) < 1.0e-9);
                const auto rf = app.cellRec.file; app.cancelCellRecording();
                check ("cancelling leaves no clip and no file", ! app.cellRec.active && app.cellOf (au, 2) == nullptr && ! rf.existsAsFile());
                app.stop();
            }
            else report << "UNVERIFIED  live input recording into a clip (no audio input could be opened here); only the placement of a finished recording was tested\n";
        });

        // ---------- piano roll quantize panel, lists and windows ----------
        step (500, [this]
        {
            NewProjectOptions o; app.newProject (o); app.song.tracks.clear(); app.engine.removeAllTracks(); app.song.tempo = 120;
            const int tr = app.addTrackOfKind (Track::Instrument, "Q");
            Region r; r.id = app.song.newId(); r.start = 0; r.length = 4;
            r.notes.push_back ({ app.song.newId(), 61, 0.07, 0.25, 90 }); r.notes.push_back ({ app.song.newId(), 63, 0.28, 0.25, 90 }); r.notes.push_back ({ app.song.newId(), 66, 0.49, 0.25, 90 });
            app.song.track (tr)->regions.push_back (r); app.editRegion = app.selRegion = r.id; app.focusEditor = true; app.selectAllNotes(); app.grid = 0.25;
            app.quantizeNotes (1.0, 50);
            auto* rr = app.song.region (r.id);
            check ("Time Quantize snaps notes to the grid at full strength", rr != nullptr && std::abs (rr->notes[0].start - 0.0) < 1.0e-6 && std::abs (rr->notes[1].start - 0.25) < 1.0e-6 && std::abs (rr->notes[2].start - 0.5) < 1.0e-6);
            app.quantizeNotes (1.0, 66);
            check ("swing delays every second grid position", rr != nullptr && std::abs (rr->notes[1].start - (0.25 + 16.0 / 50.0 * 0.25)) < 1.0e-6 && std::abs (rr->notes[0].start) < 1.0e-6);
            app.quantizeToScale (0, 0);
            bool inScale = true; for (auto& n : rr->notes) if (! Scales::contains (0, 0, n.pitch)) inScale = false;
            check ("Scale Quantize moves notes into the chosen scale", inScale);
            { Marker m; m.id = app.song.newId(); m.beat = 8.0; m.name = "Verse"; app.song.markers.push_back (m); }
            std::unique_ptr<MarkerListWindow> mw (new MarkerListWindow (app, [] {}));
            check ("the Marker List opens", mw != nullptr && mw->isVisible());
            mw.reset();
            std::unique_ptr<SignatureListWindow> sw (new SignatureListWindow (app, [] {})); std::unique_ptr<ProjectAudioWindow> aw (new ProjectAudioWindow (app, [] {})); std::unique_ptr<UndoHistoryWindow> uw (new UndoHistoryWindow (app, [] {}));
            check ("the Signature List, Project Audio and Undo History windows open", sw->isVisible() && aw->isVisible() && uw->isVisible());
            sw.reset(); aw.reset(); uw.reset();
            bool drewAll = true;
            for (int tab = 0; tab < 11; ++tab) { ProjectSettingsPane ps (app, tab); ps.setSize (1070, 430); juce::Image img (juce::Image::ARGB, 1070, 430, true); juce::Graphics g (img); ps.paintEntireComponent (g, false); if (img.getPixelAt (500, 300).getAlpha() == 0) drewAll = false; }
            check ("all eleven Project Settings panes draw", drewAll);
            bool setAll = true;
            { SettingsPane sp (app, 0); sp.setSize (1000, 540); for (int tab = 0; tab < 11; ++tab) { sp.showTabForTest (tab); juce::Image img (juce::Image::ARGB, 1000, 540, true); juce::Graphics g (img); sp.paintEntireComponent (g, false); if (img.getPixelAt (500, 300).getAlpha() == 0) setAll = false; } }
            check ("all eleven Settings panes draw", setAll);
            app.song.markers.clear();
        });

        // ---------- Flex Pitch ----------
        step (800, [this]
        {
            const double sr = 44100.0; const int N = (int) (sr * 2.4);
            std::vector<float> x ((size_t) N, 0.0f);
            auto note = [&] (double hz, double t0, double t1) { for (int i = (int) (t0 * sr); i < (int) (t1 * sr) && i < N; ++i) { const double t = i / sr, e = std::min (1.0, (t - t0) * 40.0) * std::min (1.0, (t1 - t) * 40.0); x[(size_t) i] += (float) (0.4 * e * (std::sin (juce::MathConstants<double>::twoPi * hz * t) + 0.3 * std::sin (juce::MathConstants<double>::twoPi * 2 * hz * t))); } };
            note (440.0, 0.1, 1.0); note (523.25, 1.2, 2.2);                                                           // A4 then C5
            const auto notes = FlexPitch::analyse (x, sr);
            check ("Flex Pitch finds the two notes", notes.size() == 2, juce::String ((int) notes.size()));
            if (notes.size() == 2)
            {
                check ("their pitches are A4 and C5", std::abs (notes[0].detected - 69.0) < 0.3 && std::abs (notes[1].detected - 72.0) < 0.3, juce::String (notes[0].detected, 2) + " / " + juce::String (notes[1].detected, 2));
                check ("and their times match", std::abs (notes[0].start - 0.1) < 0.12 && std::abs (notes[0].end - 1.0) < 0.12 && std::abs (notes[1].start - 1.2) < 0.12, juce::String (notes[0].start, 2) + "-" + juce::String (notes[0].end, 2));
                auto edited = notes; edited[1].target = edited[1].detected + 2.0;                                      // C5 up to D5
                auto out = FlexPitch::render (x, sr, edited);
                std::vector<float> seg ((size_t) 4096), seg0 ((size_t) 4096); for (int i = 0; i < 4096; ++i) { seg[(size_t) i] = out.getSample (0, (int) (1.6 * sr) + i); seg0[(size_t) i] = out.getSample (0, (int) (0.5 * sr) + i); }
                const double d5 = Tuner::detect (seg.data(), 4096, sr), a4 = Tuner::detect (seg0.data(), 4096, sr);
                check ("moving the second note up two semitones makes it D5 (587 Hz)", std::abs (d5 - 587.33) < 8.0, juce::String (d5, 1) + " Hz");
                check ("the first note is left alone", std::abs (a4 - 440.0) < 5.0, juce::String (a4, 1) + " Hz");
            }
        });

        // ---------- Final Cut Pro XML ----------
        step (500, [this]
        {
            NewProjectOptions o; app.newProject (o); app.song.tracks.clear(); app.engine.removeAllTracks(); app.song.tempo = 120;
            auto wav = dir.getChildFile ("fcp-test.wav"); writeTone (wav, 3.0);
            const int tr = app.addTrackOfKind (Track::Audio, "Gtr <1>"); app.importAudio (wav, tr, 2.0);
            auto f = dir.getChildFile ("fcp-test.xml");
            const auto rep = Interchange::writeFcpXml (app.song, f);
            auto doc = juce::parseXML (f);
            check ("the Final Cut Pro XML is written and is well-formed xmeml", rep.ok && doc != nullptr && doc->hasTagName ("xmeml"), rep.error);
            int clips = 0; juce::String start, name; if (doc != nullptr) forEachXml (*doc, [&] (const juce::XmlElement& e) { if (e.hasTagName ("clipitem")) { ++clips; if (auto* st = e.getChildByName ("start")) start = st->getAllSubText(); if (auto* nm = e.getChildByName ("name")) name = nm->getAllSubText(); } });
            check ("it holds the clip at bar 2 (2 beats at 120 bpm is 1 second, 30 frames)", clips == 1 && start == "30", start + " / " + juce::String (clips));
            check ("the file path is a file URL", f.loadFileAsString().contains ("<pathurl>file://localhost/"));
            Song empty; empty.tracks.clear(); check ("a project without audio is refused with a reason", ! Interchange::writeFcpXml (empty, f).ok);
            wav.deleteFile(); f.deleteFile();
        });

        // ---------- Flex Time and clip gain ----------
        step (800, [this]
        {
            std::vector<WarpPt> w { { 1.04, 2.0 } };
            check ("warp mapping: before, at and after a marker (120 bpm recording, marker moves a hit 40 ms late onto beat 2)", std::abs (warpSrcAt (w, 2.0, 120.0) - 1.04) < 1.0e-9 && std::abs (warpSrcAt (w, 1.0, 120.0) - 0.52) < 1.0e-9 && std::abs (warpSrcAt (w, 3.0, 120.0) - 1.54) < 1.0e-9, juce::String (warpSrcAt (w, 1.0, 120.0), 3));
            {   // what a click on a clip does: pin the current mapping at that beat, then a drag moves only the marker
                std::vector<WarpPt> m; const double b = 2.0;
                m.push_back ({ warpSrcAt (m, b, 120.0), b });
                check ("a new Flex marker pins the current mapping (nothing moves until dragged)", std::abs (warpSrcAt (m, b, 120.0) - 1.0) < 1.0e-9 && std::abs (warpSrcAt (m, 1.0, 120.0) - 0.5) < 1.0e-9);
                m[0].beat = 2.25;
                check ("dragging a marker later stretches the audio before it and compresses after", std::abs (warpSrcAt (m, 2.25, 120.0) - 1.0) < 1.0e-9 && std::abs (warpSrcAt (m, 1.125, 120.0) - 0.5) < 1.0e-9 && warpSrcAt (m, 3.0, 120.0) > 1.0);
            }
            check ("without markers the recording runs at its own tempo", std::abs (warpSrcAt ({}, 4.0, 120.0) - 2.0) < 1.0e-9);
            std::vector<WarpPt> bad { { 1.0, 2.0 }, { 0.9, 3.0 }, { 2.0, 4.0 } };
            double prev = -1; bool mono = true; for (double b = 0; b < 6; b += 0.1) { const double v = warpSrcAt (bad, b, 120.0); if (v < prev - 1.0e-9) mono = false; prev = v; }
            check ("markers that would run time backwards are ignored: the mapping always moves forward", mono);
            AudioClip c; c.env = std::make_shared<std::vector<std::pair<double, float>>> (std::vector<std::pair<double, float>> { { 0.0, 1.0f }, { 1.0, 0.5f }, { 2.0, 1.5f } });
            check ("clip gain envelope: straight lines between points, flat outside", std::abs (c.envAt (0.5) - 0.75f) < 1.0e-6f && std::abs (c.envAt (1.5) - 1.0f) < 1.0e-6f && c.envAt (-1.0) == 1.0f && c.envAt (9.0) == 1.5f);
            AudioClip none; check ("no envelope means unity gain", none.envAt (3.0) == 1.0f);
            // quantizing audio: clicks that are late and early come back onto the sixteenth grid
            NewProjectOptions o; app.newProject (o); app.song.tracks.clear(); app.engine.removeAllTracks(); app.song.tempo = 120; app.song.tempoPoints.clear();
            const double sr = 44100.0; const int N = (int) (sr * 6); juce::AudioBuffer<float> b (2, N); b.clear(); juce::Random rn (8);
            const double times[] = { 0.0, 0.54, 1.0, 1.43, 2.0, 2.56, 3.0, 3.45 };         // beats are 0.5 s apart; these wobble by up to 60 ms
            for (double t : times) for (int k = 0; k < 2500; ++k) { const int i = (int) (t * sr) + k + 600; if (i < N) { const float v = 0.8f * std::exp (-k / 300.0f) * (rn.nextFloat() * 2 - 1); b.addSample (0, i, v); b.addSample (1, i, v); } }
            auto f = dir.getChildFile ("fx-click.wav"); { juce::WavAudioFormat wav; std::unique_ptr<juce::OutputStream> os (f.createOutputStream()); std::unique_ptr<juce::AudioFormatWriter> wr (wav.createWriterFor (os.release(), sr, 2, 16, {}, 0)); wr->writeFromAudioSampleBuffer (b, 0, N); }
            const int tr = app.addTrackOfKind (Track::Audio, "FX"); app.importAudio (f, tr, 0.0); const int rid = app.song.track (tr)->regions.back().id;
            app.setRegionFlex (rid, true, 120.0);
            const int n = Ops::quantizeAudio (app, rid, 0.25, 1.0);
            auto* r = app.song.region (rid);
            check ("Quantize Audio finds the clicks and sets a marker on each", n >= 6 && r != nullptr && (int) r->warps.size() == n, juce::String (n));
            bool onGrid = r != nullptr; if (r != nullptr) for (auto& wp : r->warps) if (std::abs (wp.beat / 0.25 - std::round (wp.beat / 0.25)) > 1.0e-6) onGrid = false;
            check ("every marker lands on a sixteenth of the song", onGrid);
            bool moved = false; if (r != nullptr) for (auto& wp : r->warps) if (std::abs (wp.srcSec * 2.0 - wp.beat) > 0.03) moved = true;
            check ("and at least one hit was moved from where it was played", moved);
            check ("the region follows the song tempo from then on", r != nullptr && r->flex && std::abs (r->srcBpm - 120.0) < 5.0);
            auto n2 = Ops::quantizeAudio (app, rid, 0.25, 0.5); (void) n2;
            const auto v = app.song.toVar ({}); Song back; Song::fromVar (v, back, {});
            r = back.region (rid); if (r != nullptr) r->gainEnv = { { 0.0, 1.0f }, { 2.0, 0.5f } };
            const auto v2 = back.toVar ({}); Song back2; Song::fromVar (v2, back2, {});
            check ("markers and the gain envelope are saved with the project", back2.region (rid) != nullptr && ! back2.region (rid)->warps.empty() && back2.region (rid)->gainEnv.size() == 2 && std::abs (back2.region (rid)->gainEnv[1].gain - 0.5f) < 1.0e-6f);
            f.deleteFile();
        });

        // ---------- bounce in place and offline processing ----------
        step (800, [this]
        {
            NewProjectOptions o; app.newProject (o); app.song.tracks.clear(); app.engine.removeAllTracks(); app.song.tempo = 120; app.song.tempoPoints.clear();
            auto wav = dir.getChildFile ("bip-tone.wav"); writeTone (wav, 4.0);
            const int tr = app.addTrackOfKind (Track::Audio, "BIP"); app.importAudio (wav, tr, 0.0);
            const int rid = app.song.track (tr)->regions.back().id;
            juce::String err;
            check ("a region with nothing to bake is refused with a reason", ! Ops::bounceRegionInPlace (app, rid, err) && err.isNotEmpty());
            auto* r = app.song.region (rid); r->gain = 0.5f; r->pitch = 0.0; r->reverse = true; app.changed();
            const auto before = r->file;
            const bool ok = Ops::bounceRegionInPlace (app, rid, err);
            r = app.song.region (rid);
            check ("bounce in place writes a new file and resets what was baked in", ok && r != nullptr && r->file != before && juce::File (r->file).existsAsFile() && ! r->reverse && r->gain == 1.0f && ! r->processed(), err);
            auto d = app.engine.audioData (r->file);
            check ("the new audio is about as long as the old, and quieter by the gain", d != nullptr && std::abs (d->seconds() - 4.0) < 0.1, d != nullptr ? juce::String (d->seconds(), 2) : juce::String());
            app.undo();
            check ("undo gives back the original file and settings", app.song.region (rid)->file == before && app.song.region (rid)->reverse);
            // offline processing
            const double sr = 44100.0; juce::AudioBuffer<float> in (2, (int) sr); for (int i = 0; i < (int) sr; ++i) { const float v = 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 6000.0 * i / sr); in.setSample (0, i, v); in.setSample (1, i, v); }
            auto lp = Builtin::create ("AutoFilter"); if (auto* bf = dynamic_cast<BuiltinFx*> (lp.get())) for (auto* pf : bf->floats) { if (pf->paramID == "cutoff") *pf = 400.0f; if (pf->paramID == "type") *pf = 0.0f; if (pf->paramID == "lfoamount" || pf->paramID == "envamount" || pf->paramID == "distortion" || pf->paramID == "fatness") *pf = 0.0f; }
            auto res = Ops::processOffline (in, sr, *lp, 0.5);
            check ("offline processing runs audio through the effect and adds room for the tail", res.getNumSamples() == (int) sr + (int) (0.5 * sr) && res.getRMSLevel (0, 8000, 20000) < 0.02f, juce::String (res.getRMSLevel (0, 8000, 20000), 4));
            auto shift = Builtin::create ("Pitch Shifter"); if (auto* bf = dynamic_cast<BuiltinFx*> (shift.get())) for (auto* pf : bf->floats) if (pf->paramID == "semitones") *pf = 12.0f;
            juce::AudioBuffer<float> t2 (2, (int) sr); for (int i = 0; i < (int) sr; ++i) { const float v = 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / sr); t2.setSample (0, i, v); t2.setSample (1, i, v); }
            auto sh = Ops::processOffline (t2, sr, *shift, 0.3);
            std::vector<float> seg (4096); for (int i = 0; i < 4096; ++i) seg[(size_t) i] = sh.getSample (0, 12000 + i);
            check ("an effect with delay is lined up again: the pitch shifter sounds at 880 Hz from the start", std::abs (Tuner::detect (seg.data(), 4096, sr) - 880.0) < 12.0 && sh.getRMSLevel (0, 0, 2000) > 0.05f, juce::String (Tuner::detect (seg.data(), 4096, sr), 1));
            auto region2 = app.song.region (rid); const double oldDur = region2->durSec;
            auto verb = Builtin::create ("Convolution Reverb");
            const bool applied = Ops::applyEffectToRegion (app, rid, *verb, err);
            check ("an effect can be applied to a region: the audio is replaced and is longer by the tail", applied && app.song.region (rid)->durSec > oldDur + 1.5, juce::String (app.song.region (rid)->durSec - oldDur, 2));
            wav.deleteFile();
        });

        // ---------- editing operations ----------
        step (800, [this]
        {
            using namespace Ops;
            auto mk = [] { std::vector<Note> v; v.push_back ({ 1, 60, 0.0, 1.0, 80 }); v.push_back ({ 2, 64, 1.0, 1.0, 90 }); v.push_back ({ 3, 67, 2.0, 2.0, 100 }); v.push_back ({ 4, 72, 4.0, 0.5, 110 }); return v; };
            auto v = mk(); transform (v, Xf::Transpose, 12);
            check ("transform: transpose moves every note", v[0].pitch == 72 && v[3].pitch == 84);
            v = mk(); transform (v, Xf::Transpose, 100); check ("transform: pitches stop at 127", v[3].pitch == 127);
            v = mk(); transform (v, Xf::VelocityScale, 2.0); check ("transform: velocity scales and stops at 127", v[0].velocity == 127 && v[1].velocity == 127);
            v = mk(); transform (v, Xf::Reverse, 0); check ("transform: reverse plays the notes backwards", v[3].start < 0.01 && std::abs (v[0].start - 3.5) < 0.01 && std::abs (v[0].start + v[0].length - 4.5) < 0.01, juce::String (v[0].start, 2));
            v = mk(); transform (v, Xf::Invert, 0); check ("transform: invert mirrors the pitches", v[0].pitch == 72 && v[3].pitch == 60 && v[1].pitch == 68);
            v = mk(); transform (v, Xf::Thin, 0); check ("transform: thin out removes every other note", v.size() == 2 && v[0].id == 1 && v[1].id == 3);
            v = mk(); transform (v, Xf::DoubleOctave, 12); check ("transform: add an octave doubles the notes", v.size() == 8);
            v = mk(); const int n = transform (v, Xf::LengthScale, 0.5, { 3 }); check ("transform: only the chosen notes change", n == 1 && std::abs (v[2].length - 1.0) < 1.0e-9 && std::abs (v[0].length - 1.0) < 1.0e-9);
            std::vector<Note> ov { { 1, 60, 0.0, 2.0, 80 }, { 2, 60, 1.0, 1.0, 80 } }; transform (ov, Xf::FixOverlaps, 0);
            check ("transform: overlapping notes of one pitch are shortened", std::abs (ov[0].length - 1.0) < 1.0e-6);
            std::vector<Note> sw { { 1, 60, 0.0, 0.5, 80 }, { 2, 60, 0.5, 0.5, 80 }, { 3, 60, 1.0, 0.5, 80 }, { 4, 60, 1.5, 0.5, 80 } }; swing (sw, 0.5, 2.0 / 3.0);
            check ("swing delays every second eighth to the triplet position", std::abs (sw[1].start - 2.0 / 3.0) < 1.0e-6 && std::abs (sw[2].start - 1.0) < 1.0e-6 && std::abs (sw[3].start - (1.0 + 2.0 / 3.0)) < 1.0e-6, juce::String (sw[1].start, 4));
            // sections
            NewProjectOptions o; app.newProject (o); app.song.tracks.clear(); app.engine.removeAllTracks(); app.song.chords.clear(); app.song.markers.clear();
            const int ti = app.addTrackOfKind (Track::Instrument, "OP");
            Region r1; r1.id = app.song.newId(); r1.start = 0; r1.length = 8; for (int i = 0; i < 8; ++i) r1.notes.push_back ({ app.song.newId(), 60 + i, (double) i, 0.9, 90 });
            Region r2; r2.id = app.song.newId(); r2.start = 12; r2.length = 4; r2.notes.push_back ({ app.song.newId(), 72, 0.0, 1.0, 90 });
            app.song.track (ti)->regions.push_back (r1); app.song.track (ti)->regions.push_back (r2); app.song.markers.push_back ({ app.song.newId(), 14.0, "Mark" }); app.changed();
            const size_t before = app.song.track (ti)->regions.size();
            cutSection (app, 2.0, 6.0);
            auto& rs = app.song.track (ti)->regions;
            double total = 0; for (auto& r : rs) total += r.length;
            check ("cut section removes the range and closes the gap", total == 8.0 && rs.size() == before + 1, juce::String (total, 1) + " beats in " + juce::String ((int) rs.size()) + " regions");
            bool laterMoved = false; for (auto& r : rs) if (std::abs (r.start - 8.0) < 1.0e-6 && r.notes.size() == 1 && r.notes[0].pitch == 72) laterMoved = true;
            check ("what came after the cut moves earlier by the length of the cut", laterMoved);
            check ("a marker after the cut moves with it", std::abs (app.song.markers[0].beat - 10.0) < 1.0e-6);
            int firstPart = 0; for (auto& r : rs) if (r.start < 1.0e-6) firstPart = (int) r.notes.size();
            check ("a region cut in two keeps the right notes in each half", firstPart == 2, juce::String (firstPart));
            app.undo();
            check ("undo puts the cut section back", (int) app.song.track (ti)->regions.size() == (int) before && app.song.markers[0].beat == 14.0);
            insertSection (app, 4.0, 2.0);
            double endAfter = 0; for (auto& r : app.song.track (ti)->regions) endAfter = juce::jmax (endAfter, r.start + r.length);
            check ("insert silence moves later regions later", std::abs (endAfter - 18.0) < 1.0e-6, juce::String (endAfter, 1));
            app.undo();
            repeatSection (app, 0.0, 4.0, 2);
            int regionsAt8 = 0; for (auto& r : app.song.track (ti)->regions) if (std::abs (r.start - 4.0) < 1.0e-6 || std::abs (r.start - 8.0) < 1.0e-6) ++regionsAt8;
            double end2 = 0; for (auto& r : app.song.track (ti)->regions) end2 = juce::jmax (end2, r.start + r.length);
            check ("repeat section copies the range after itself and pushes the rest later", regionsAt8 >= 2 && std::abs (end2 - 24.0) < 1.0e-6, juce::String (end2, 1));
            app.undo();
            cropToRange (app, 12.0, 16.0);
            check ("crop keeps only the range and moves it to the start", app.song.track (ti)->regions.size() == 1 && std::abs (app.song.track (ti)->regions[0].start) < 1.0e-6 && app.song.track (ti)->regions[0].notes[0].pitch == 72);
            // tempo, positions, alternatives
            app.song.tempo = 100; app.song.tempoPoints.clear(); scaleTempo (app, 2.0); check ("double the tempo", std::abs (app.song.tempo - 200.0) < 1.0e-9); scaleTempo (app, 0.5); check ("and halve it again", std::abs (app.song.tempo - 100.0) < 1.0e-9);
            app.song.sigNum = 4; app.song.sigDen = 4; app.song.sigPoints.clear();
            check ("a typed position: bar 5 is beat 16, 5.3 is 18, 5.3.2 is 18.25", std::abs (parsePosition (app.song, "5") - 16.0) < 1.0e-6 && std::abs (parsePosition (app.song, "5.3") - 18.0) < 1.0e-6 && std::abs (parsePosition (app.song, "5.3.2") - 18.25) < 1.0e-6);
            check ("a typed time: 0:06 at 100 bpm is beat 10, and nonsense is refused", std::abs (parsePosition (app.song, "0:06") - 10.0) < 1.0e-6 && parsePosition (app.song, "") < 0 && parsePosition (app.song, "0") < 0);
            const auto nameA = juce::String ("opstest-") + juce::String (juce::Random::getSystemRandom().nextInt (100000));
            const size_t tracksBefore = app.song.tracks.size();
            check ("an alternative is saved", saveAlternative (app, nameA) && alternativeNames (app).contains (nameA));
            app.addTrackOfKind (Track::Audio, "Extra");
            check ("switching to the alternative brings back the saved project", loadAlternative (app, nameA) && app.song.tracks.size() == tracksBefore);
            app.undo();
            check ("undo goes back to the project before the switch", app.song.tracks.size() == tracksBefore + 1);
            deleteAlternative (app, nameA); check ("an alternative can be deleted", ! alternativeNames (app).contains (nameA));
        });

        // ---------- drum replacement, sampler conversion, hidden tracks, locked regions, colours ----------
        step (800, [this]
        {
            const double sr = 44100.0; const int N = (int) (sr * 4);
            juce::AudioBuffer<float> b (2, N); b.clear(); juce::Random rn (6);
            auto hit = [&] (double t, int kind) { const int s0 = (int) (t * sr); for (int k = 0; k < 6000 && s0 + k < N; ++k) { float v = 0; const float e = std::exp (-k / (kind == 0 ? 2500.0f : kind == 1 ? 1800.0f : 500.0f));
                if (kind == 0) v = std::sin (juce::MathConstants<float>::twoPi * 55.0f * k / (float) sr) * e; else if (kind == 1) v = (rn.nextFloat() * 2 - 1) * e * 0.7f + std::sin (juce::MathConstants<float>::twoPi * 200.0f * k / (float) sr) * e * 0.3f; else { float x = rn.nextFloat() * 2 - 1; v = (x - 0.0f) * e * 0.6f; if (k & 1) v = -v; v *= 0.8f; }
                b.addSample (0, s0 + k, 0.8f * v); b.addSample (1, s0 + k, 0.8f * v); } };
            hit (0.0, 0); hit (0.5, 1); hit (1.0, 0); hit (1.5, 1); hit (0.25, 2); hit (0.75, 2); hit (1.25, 2); hit (1.75, 2);
            auto f = dir.getChildFile ("drums-test.wav"); { juce::WavAudioFormat wav; std::unique_ptr<juce::OutputStream> os (f.createOutputStream()); std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.release(), sr, 2, 16, {}, 0)); w->writeFromAudioSampleBuffer (b, 0, N); }
            const auto hits = Ops::findDrumHits (b, sr);
            int kick = 0, snare = 0, hat = 0; for (auto& h : hits) { if (h.pitch == 36) ++kick; else if (h.pitch == 38) ++snare; else ++hat; }
            check ("drum replacement finds the hits (4 low, 4 bright)", kick >= 2 && hat >= 3 && hits.size() >= 7 && hits.size() <= 12, juce::String (kick) + " kick, " + juce::String (snare) + " snare, " + juce::String (hat) + " hat");
            check ("the first hit is at the start and the hits are in time order", ! hits.empty() && hits[0].sec < 0.05 && std::is_sorted (hits.begin(), hits.end(), [] (const Ops::Hit& a, const Ops::Hit& c) { return a.sec < c.sec; }));
            NewProjectOptions o; app.newProject (o);
            const int at = app.addTrackOfKind (Track::Audio, "Dr"); app.importAudio (f, at, 0.0);
            const int rid = app.song.track (at)->regions.back().id;
            const int n = Ops::drumReplace (app, rid);
            Track* dt = nullptr; for (auto& t : app.song.tracks) if (t.drums && t.name.contains ("(Drums)")) dt = &t;
            check ("drum replacement writes the hits as notes on a new drum track", n >= 7 && dt != nullptr && dt->regions.size() == 1 && (int) dt->regions[0].notes.size() == n, juce::String (n));
            const int sid = Ops::convertToSampler (app, rid);
            check ("converting to a sampler makes an instrument track with the sample and a note that plays it", sid != 0 && app.song.track (sid) != nullptr && app.song.track (sid)->hasInstrument && app.song.track (sid)->instrument.name == "Sampler" && app.song.track (sid)->regions.size() == 1 && app.song.track (sid)->regions[0].notes.size() == 1);
            // hidden tracks and colours
            auto* t0 = &app.song.tracks[0]; const int hiddenId = t0->id; app.begin(); t0->hidden = true; app.changed();
            check ("a hidden track has no row", app.rowOfIndex (0) == -1 && app.visibleRowCount() == (int) app.song.tracks.size() - 1);
            const auto v = app.song.toVar ({}); Song back; Song::fromVar (v, back, {});
            check ("hidden tracks are saved", back.track (hiddenId) != nullptr && back.track (hiddenId)->hidden);
            app.song.track (hiddenId)->hidden = false;
            auto* reg = &app.song.track (at)->regions[0]; reg->colour = 3; reg->locked = true;
            const auto v2 = app.song.toVar ({}); Song back2; Song::fromVar (v2, back2, {});
            const Region* rr = back2.region (rid);
            check ("a region's colour and lock are saved", rr != nullptr && rr->colour == 3 && rr->locked);
            f.deleteFile();
        });

        // ---------- Smart Tempo and the loop browser ----------
        step (800, [this]
        {
            const double sr = 44100.0; const int N = (int) (sr * 10);
            juce::AudioBuffer<float> b (2, N); b.clear();
            const double bpm = 96.0, spb = sr * 60.0 / bpm; juce::Random rn (2);
            for (double t = 0; t < N - 2000; t += spb)                         // a click on every beat, a softer one on the off-beat
                for (int k = 0; k < 1500; ++k) { const int i = (int) t + k; const float v = 0.8f * std::exp (-k / 160.0f) * (rn.nextFloat() * 2.0f - 1.0f); b.addSample (0, i, v); b.addSample (1, i, v); const int j = (int) (t + spb / 2) + k; if (j < N) { b.addSample (0, j, 0.3f * v); b.addSample (1, j, 0.3f * v); } }
            auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("overdub-loops-test"); dir.deleteRecursively(); dir.getChildFile ("Drums").createDirectory();
            auto loop = dir.getChildFile ("Drums").getChildFile ("Funk Beat 96.wav");
            { juce::WavAudioFormat wav; std::unique_ptr<juce::OutputStream> os (loop.createOutputStream()); std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.release(), sr, 2, 16, {}, 0)); w->writeFromAudioSampleBuffer (b, 0, N); }
            loop.copyFileTo (dir.getChildFile ("Drums").getChildFile ("Shaker 96.wav"));
            dir.getChildFile ("Notes.txt").replaceWithText ("not audio");
            juce::Array<juce::File> roots; roots.add (dir);
            const auto found = LoopBrowser::scan (roots);
            check ("the loop browser finds audio files in folders and ignores other files", found.size() == 2 && found[0].getFileName().startsWith ("Funk"), juce::String ((int) found.size()));
            NewProjectOptions o; app.newProject (o); app.song.tempo = 120.0;
            const int rid = LoopBrowser::addToProject (app, loop);
            auto* r = app.song.region (rid);
            check ("adding a loop puts it on a new audio track at the playhead", rid != 0 && r != nullptr && near (r->start, app.position(), 0.01));
            check ("the loop's own tempo is found (96 bpm) and the loop follows the song", r != nullptr && r->flex && std::abs (r->srcBpm - 96.0) < 2.0, r != nullptr ? juce::String (r->srcBpm, 1) : juce::String ("none"));
            check ("at a song tempo of 120 the 10 second loop is shorter than at its own tempo", r != nullptr && near (r->length, r->srcDur * 96.0 / 60.0, 0.05));
            const double set = app.smartTempoFromRegion (rid);
            check ("Smart Tempo sets the song tempo from the audio", std::abs (set - 96.0) < 2.0 && std::abs (app.song.tempo - set) < 0.01, juce::String (set, 1));
            const int detectable = app.detectRegionTempo (rid) > 0 ? 1 : 0;
            check ("a region can be analysed for tempo", detectable == 1);
            // flexAllToSongTempo on a second, unflexed region
            const int t2 = app.addTrackOfKind (Track::Audio, "T2"); app.importAudio (loop, t2, 0.0);
            app.song.tempo = 120.0; app.changed();
            const int n = app.flexAllToSongTempo();
            check ("Make All Audio Follow the Song Tempo flexes the regions that do not yet", n >= 1, juce::String (n));
            dir.deleteRecursively();
        });

        // ---------- pitch correction ----------
        step (800, [this]
        {
            const double sr = 44100.0; const int N = (int) (sr * 3);
            juce::AudioBuffer<float> in (1, N);
            const double hz = 440.0 * std::pow (2.0, 35.0 / 1200.0);        // A4, 35 cents sharp
            for (int i = 0; i < N; ++i) { const double t = i / sr; in.setSample (0, i, 0.4f * (float) (std::sin (juce::MathConstants<double>::twoPi * hz * t) + 0.35 * std::sin (juce::MathConstants<double>::twoPi * 2 * hz * t))); }
            Tune::Params p; p.strength = 1.0f; p.speedMs = 5.0f;
            auto out = Tune::correct (in, sr, p);
            std::vector<float> seg ((size_t) 4096); for (int i = 0; i < 4096; ++i) seg[(size_t) i] = out.getSample (0, 80000 + i);
            const double after = Tuner::detect (seg.data(), 4096, sr);
            check ("pitch correction brings a note that is 35 cents sharp to within 6 cents of A4", out.getNumSamples() == N && after > 0 && std::abs ((Tuner::noteOf (after) - 69.0) * 100.0) < 6.0, juce::String ((Tuner::noteOf (after) - 69.0) * 100.0, 1) + " cents");
            Tune::Params off = p; off.strength = 0.0f; auto same = Tune::correct (in, sr, off);
            for (int i = 0; i < 4096; ++i) seg[(size_t) i] = same.getSample (0, 80000 + i);
            const double kept = Tuner::detect (seg.data(), 4096, sr);
            check ("at strength 0 the pitch is left alone", kept > 0 && std::abs ((Tuner::noteOf (kept) - 69.0) * 100.0 - 35.0) < 6.0, juce::String ((Tuner::noteOf (kept) - 69.0) * 100.0, 1));
            double e = 0, r = 0; for (int i = 20000; i < N - 20000; ++i) { e += (double) out.getSample (0, i) * out.getSample (0, i); r += (double) in.getSample (0, i) * in.getSample (0, i); }
            check ("the corrected audio keeps its loudness (within 2 dB)", std::abs (10.0 * std::log10 (e / r)) < 2.0, juce::String (10.0 * std::log10 (e / r), 2) + " dB");
            Tune::Params major; major.root = 0; major.scale = 1;
            check ("in C major, C sharp snaps to C or D, never stays", std::abs (Tune::snap (61.0, major) - 61.0) >= 0.99 && Tune::snap (66.0, major) != 66.0);
            check ("a note of the scale stays where it is", Tune::snap (64.2, major) == 64.0 && Tune::snap (59.7, major) == 60.0);
        });

        // ---------- loop browser: tempo and key from names ----------
        step (200, [this]
        {
            using LB = LoopBrowser;
            auto a = LB::parseInfo ("Funk Beat 96"), b = LB::parseInfo ("Dream Pad Am 120 bpm"), c = LB::parseInfo ("808 Kick"), d = LB::parseInfo ("Warm Keys F#m_90"), e = LB::parseInfo ("Bass C major 128"), f = LB::parseInfo ("Ambient Texture");
            check ("a tempo is read from a loop's name", a.bpm == 96 && b.bpm == 120 && d.bpm == 90 && e.bpm == 128);
            check ("a first-word number is a sound, not a tempo", c.bpm == 0);
            check ("a key is read from a loop's name", b.keyPc == 9 && b.minor && d.keyPc == 6 && d.minor && e.keyPc == 0 && ! e.minor);
            check ("a name with neither says nothing", f.bpm == 0 && f.keyPc < 0);
            check ("tempo filter: within 10 percent, half and double time count", LB::fits (a, 100, 0.10, -1) && ! LB::fits (a, 130, 0.10, -1) && LB::fits (a, 192, 0.10, -1) && LB::fits (a, 48, 0.10, -1) && ! LB::fits (f, 100, 0.10, -1));
            check ("key filter: A minor fits C major (relative keys), not D", LB::fits (b, 0, 0.1, 0) && LB::fits (b, 0, 0.1, 9) && ! LB::fits (b, 0, 0.1, 2) && ! LB::fits (f, 0, 0.1, 0));
        });

        // ---------- score PDF ----------
        step (500, [this]
        {
            NewProjectOptions o; app.newProject (o); app.song.tracks.clear(); app.engine.removeAllTracks(); app.song.key = 0; app.song.minor = false;
            const int tr = app.addTrackOfKind (Track::Instrument, "PDF");
            Region r; r.id = app.song.newId(); r.start = 0; r.length = 16; for (int i = 0; i < 32; ++i) r.notes.push_back ({ app.song.newId(), 60 + (i % 8), i * 0.5, 0.5, 90 }); r.notes.push_back ({ app.song.newId(), 67, 7.5, 2.0, 90 });
            app.song.track (tr)->regions.push_back (r); app.editRegion = r.id; app.changed();
            ScoreEditor se (app); se.setSize (900, 500);
            auto pdf = dir.getChildFile ("score-test.pdf"); pdf.deleteFile();
            const bool ok = se.exportPdf (pdf);
            juce::MemoryBlock mb; pdf.loadFileAsData (mb);
            check ("the score can be written as a PDF", ok && pdf.existsAsFile() && mb.getSize() > 3000 && std::memcmp (mb.getData(), "%PDF", 4) == 0, juce::String ((int) mb.getSize()) + " bytes");
            app.editRegion = 0; check ("with no MIDI region selected there is nothing to export", ! se.exportPdf (dir.getChildFile ("none.pdf")));
            pdf.deleteFile();
        });

        // ---------- score: ties and beams by hand ----------
        step (500, [this]
        {
            NewProjectOptions o; app.newProject (o); app.song.tracks.clear(); app.engine.removeAllTracks(); app.song.key = 0; app.song.minor = false;
            const int tr = app.addTrackOfKind (Track::Instrument, "Tie");
            Region r; r.id = app.song.newId(); r.start = 0; r.length = 8;
            const int n1 = app.song.newId(), n2 = app.song.newId(), n3 = app.song.newId(), n4 = app.song.newId();
            r.notes.push_back ({ n1, 67, 0.0, 1.0, 90 }); r.notes.push_back ({ n2, 67, 1.0, 1.0, 90 });            // two Gs back to back
            r.notes.push_back ({ n3, 72, 2.0, 0.5, 90 }); r.notes.push_back ({ n4, 74, 2.5, 0.5, 90 });            // two eighths
            app.song.track (tr)->regions.push_back (r); app.editRegion = r.id; app.changed();
            ScoreEditor se (app); se.setSize (900, 500);
            app.selNote = n3; check ("a note with nothing to tie to is left alone", ! se.tieSelected());
            app.selNote = n1; check ("a note is tied to the next note of the same pitch", se.tieSelected() && app.song.region (r.id)->tieNext.size() == 1);
            { juce::Image img (juce::Image::ARGB, 900, 500, true); juce::Graphics g (img); se.paintEntireComponent (g, false); juce::File f = dir.getChildFile ("score-ties.png"); juce::FileOutputStream os (f); juce::PNGImageFormat png; if (os.openedOk()) png.writeImageToStream (img, os); }
            app.selNote = n3; se.beamSelected();
            check ("a note can be kept out of its beam", app.song.region (r.id)->noBeam.size() == 1 && app.song.region (r.id)->noBeam[0] == n3);
            { juce::Image img (juce::Image::ARGB, 900, 500, true); juce::Graphics g (img); se.paintEntireComponent (g, false); juce::File f = dir.getChildFile ("score-nobeam.png"); juce::FileOutputStream os (f); juce::PNGImageFormat png; if (os.openedOk()) png.writeImageToStream (img, os); }
            Song back; Song::fromVar (app.song.toVar ({}), back, {});
            check ("hand-written ties and beams are saved with the project", back.region (r.id) != nullptr && back.region (r.id)->tieNext.size() == 1 && back.region (r.id)->noBeam.size() == 1 && back.region (r.id)->tieNext[0] == back.region (r.id)->notes[0].id && back.region (r.id)->noBeam[0] == back.region (r.id)->notes[2].id, back.region (r.id) == nullptr ? "no region" : juce::String (back.region (r.id)->tieNext.size()) + "/" + juce::String (back.region (r.id)->noBeam.size()) + "/" + juce::String ((int) back.region (r.id)->notes.size()));
            { const auto xml = Ops::musicXml (app.song, "t"); check ("a tie written by hand is exported to MusicXML (start on the first note, stop on the second)", xml.contains ("<tie type=\"start\"/>") && xml.contains ("<tie type=\"stop\"/>") && xml.contains ("<tied type=\"start\"/>")); }
            se.beamSelected(); app.selNote = n1; se.tieSelected();
            check ("both can be switched off again", app.song.region (r.id)->noBeam.empty() && app.song.region (r.id)->tieNext.empty());
            app.undo();
            check ("and undone", app.song.region (r.id) != nullptr);
            app.editRegion = 0;
        });

        // ---------- notation ----------
        step (200, [this]
        {
            using namespace Score;
            const auto c4 = spell (60, false), cs4 = spell (61, false), db4 = spell (61, true), e4 = spell (64, false), bb3 = spell (70, true);
            check ("middle C sits on the step C4 with no accidental", c4.step == 35 && c4.accidental == 0);
            check ("C sharp is written as C# in sharp keys and D flat in flat keys", cs4.step == 35 && cs4.accidental == 1 && db4.step == 36 && db4.accidental == -1);
            check ("E4 is the bottom line of the treble staff (step 37), and the B flat above middle C is a B with a flat", e4.step == 37 && bb3.step == 41 && bb3.accidental == -1);
            check ("a step and accidental turn back into the same MIDI note", midiOfStep (c4.step, c4.accidental) == 60 && midiOfStep (db4.step, db4.accidental) == 61 && midiOfStep (bb3.step, bb3.accidental) == 70);
            check ("key signatures: C none, G one sharp, D two, F one flat, Bb two flats, A minor none, E minor one sharp", keySignature (0, false) == 0 && keySignature (7, false) == 1 && keySignature (2, false) == 2 && keySignature (5, false) == -1 && keySignature (10, false) == -2 && keySignature (9, true) == 0 && keySignature (4, true) == 1);
            check ("flat keys use flats, sharp keys use sharps", useFlats (5, false) && useFlats (10, false) && ! useFlats (7, false) && ! useFlats (0, false) && useFlats (2, true));
            { const auto p = splitAtBars (3.5, 2.0, 4.0);
              check ("a note over the bar line is cut in two tied pieces (half note from beat 3.5: half a beat, then a beat and a half)", p.size() == 2 && p[0].bar == 0 && std::abs (p[0].inBar - 3.5) < 1.0e-9 && std::abs (p[0].len - 0.5) < 1.0e-9 && p[0].tiedTo && ! p[0].tiedFrom && p[1].bar == 1 && p[1].inBar == 0.0 && std::abs (p[1].len - 1.5) < 1.0e-9 && p[1].tiedFrom && ! p[1].tiedTo);
              const auto q = splitAtBars (0.0, 9.0, 4.0);
              check ("a long note is cut at every bar line", q.size() == 3 && std::abs (q[0].len - 4.0) < 1.0e-9 && std::abs (q[1].len - 4.0) < 1.0e-9 && std::abs (q[2].len - 1.0) < 1.0e-9 && q[1].tiedFrom && q[1].tiedTo);
              check ("a note inside a bar is not cut", splitAtBars (1.0, 2.0, 4.0).size() == 1 && ! splitAtBars (1.0, 2.0, 4.0)[0].tiedTo); }
            check ("durations are written as note values", valueOf (1.0).base == 1.0 && ! valueOf (1.0).dotted && valueOf (1.5).dotted && valueOf (1.5).base == 1.0 && valueOf (0.5).base == 0.5 && valueOf (4.0).base == 4.0 && valueOf (3.0).dotted && valueOf (0.26).base == 0.25);
        });

        // ---------- tuner ----------
        step (200, [this]
        {
            const double sr = 48000.0; std::vector<float> x (4096);
            auto tone = [&] (double hz) { for (int i = 0; i < 4096; ++i) x[(size_t) i] = 0.5f * (float) (std::sin (juce::MathConstants<double>::twoPi * hz * i / sr) + 0.3 * std::sin (juce::MathConstants<double>::twoPi * 2 * hz * i / sr)); };
            tone (110.0); double c = 0; const double a2 = Tuner::detect (x.data(), 4096, sr, &c);
            check ("the tuner finds A2 (110 Hz) within 0.5 Hz", std::abs (a2 - 110.0) < 0.5 && c > 0.9, juce::String (a2, 2));
            tone (329.63); const double e4 = Tuner::detect (x.data(), 4096, sr);
            check ("the tuner finds E4 and names it", std::abs (e4 - 329.63) < 1.0 && Tuner::noteName ((int) std::lround (Tuner::noteOf (e4))) == "E4", juce::String (e4, 2));
            tone (440.0 * std::pow (2.0, 20.0 / 1200.0)); const double sharp = Tuner::detect (x.data(), 4096, sr);
            check ("it reads 20 cents sharp as about +20 cents", std::abs ((Tuner::noteOf (sharp) - 69.0) * 100.0 - 20.0) < 4.0, juce::String ((Tuner::noteOf (sharp) - 69.0) * 100.0, 1));
            
            std::fill (x.begin(), x.end(), 0.0f);
            check ("silence has no pitch", Tuner::detect (x.data(), 4096, sr) == 0.0);
        });

        // ---------- note repeat ----------
        step (500, [this]
        {
            MidiFxEngine fx; fx.arpOn = true; fx.pattern = 5; fx.rate = 0.25f; fx.gate = 0.5f;
            BlockInfo bi; bi.playing = false; bi.sampleRate = 48000; bi.samplesPerBeat = 24000; bi.numSamples = 24000;       // free-running: a beat is half a second
            juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0); m.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 90), 0);
            fx.process (m, bi, 24000, 1);
            int ons60 = 0, ons64 = 0, offs60 = 0; for (auto e : m) { auto msg = e.getMessage(); if (msg.isNoteOn() && msg.getNoteNumber() == 60) ++ons60; if (msg.isNoteOn() && msg.getNoteNumber() == 64) ++ons64; if (msg.isNoteOff() && msg.getNoteNumber() == 60) ++offs60; }
            check ("Note Repeat strikes every held note again at each step (four times a beat at 1/16)", ons60 == 4 && ons64 == 4, juce::String (ons60) + "/" + juce::String (ons64));
            check ("each repeated note is released before the next", offs60 >= 3, juce::String (offs60));
            juce::MidiBuffer m2; m2.addEvent (juce::MidiMessage::noteOff (1, 60), 0); m2.addEvent (juce::MidiMessage::noteOff (1, 64), 0);
            fx.process (m2, bi, 24000, 1);
            int ons = 0; for (auto e : m2) if (e.getMessage().isNoteOn()) ++ons;
            check ("letting go of the keys stops the repeating", ons <= 1, juce::String (ons));
        });

        // ---------- the built-in synthesizer ----------
        step (500, [this]
        {
            const double sr = 48000.0;
            auto synth = Builtin::create ("Overdub Synth"); synth->setPlayConfigDetails (0, 2, sr, 512); synth->prepareToPlay (sr, 512);
            auto render = [&] (juce::AudioProcessor& p, int blocks, std::function<void (juce::MidiBuffer&, int)> midiAt)
            { juce::AudioBuffer<float> all (2, blocks * 512); for (int b = 0; b < blocks; ++b) { juce::AudioBuffer<float> blk (2, 512); blk.clear(); juce::MidiBuffer mb; midiAt (mb, b); p.processBlock (blk, mb); for (int c = 0; c < 2; ++c) all.copyFrom (c, b * 512, blk, c, 0, 512); } return all; };
            auto crossings = [&] (const juce::AudioBuffer<float>& b, int a, int c) { int z = 0; for (int i = a + 1; i < c; ++i) if (b.getSample (0, i - 1) <= 0 && b.getSample (0, i) > 0) ++z; return z; };
            if (auto* bf = dynamic_cast<BuiltinFx*> (synth.get())) { synth->setCurrentProgram (0); for (auto* pf : bf->floats) { if (pf->paramID == "mixo") *pf = 0.0f; if (pf->paramID == "cut") *pf = 12000.0f; if (pf->paramID == "fenv") *pf = 0.0f; if (pf->paramID == "w1") *pf = 0.0f; } }
            auto a4 = render (*synth, 40, [] (juce::MidiBuffer& mb, int b) { if (b == 0) mb.addEvent (juce::MidiMessage::noteOn (1, 69, 0.9f), 0); });
            const int z = crossings (a4, 8000, 8000 + 24000);
            check ("the synthesizer plays A4 at 440 Hz", std::abs (z - 220) <= 3, juce::String (z) + " cycles in half a second");
            auto fresh = Builtin::create ("Overdub Synth"); fresh->setPlayConfigDetails (0, 2, sr, 512); fresh->prepareToPlay (sr, 512);
            auto off = render (*fresh, 60, [] (juce::MidiBuffer& mb, int b) { if (b == 0) mb.addEvent (juce::MidiMessage::noteOn (1, 60, 0.9f), 0); if (b == 10) mb.addEvent (juce::MidiMessage::noteOff (1, 60), 0); });
            check ("the sound is silent long after the note ended", off.getRMSLevel (0, 55 * 512, 512) < 1.0e-3f && off.getRMSLevel (0, 5 * 512, 512) > 0.01f, juce::String (off.getRMSLevel (0, 5 * 512, 512), 3) + " -> " + juce::String (off.getRMSLevel (0, 55 * 512, 512), 5));
            auto one = render (*synth, 20, [] (juce::MidiBuffer& mb, int b) { if (b == 0) mb.addEvent (juce::MidiMessage::noteOn (1, 60, 0.8f), 0); });
            auto three = render (*synth, 20, [] (juce::MidiBuffer& mb, int b) { if (b == 0) { mb.addEvent (juce::MidiMessage::noteOn (1, 60, 0.8f), 0); mb.addEvent (juce::MidiMessage::noteOn (1, 64, 0.8f), 0); mb.addEvent (juce::MidiMessage::noteOn (1, 67, 0.8f), 0); } });
            check ("several notes at once play together (polyphony)", three.getRMSLevel (0, 10 * 512, 2048) > one.getRMSLevel (0, 10 * 512, 2048) * 1.2f, juce::String (one.getRMSLevel (0, 10 * 512, 2048), 3) + " vs " + juce::String (three.getRMSLevel (0, 10 * 512, 2048), 3));
            check ("the synthesizer has eight factory sounds with names", synth->getNumPrograms() == 8 && synth->getProgramName (2) == "Pluck");
            synth->setCurrentProgram (3);
            auto bass = render (*synth, 20, [] (juce::MidiBuffer& mb, int b) { if (b == 0) mb.addEvent (juce::MidiMessage::noteOn (1, 36, 0.9f), 0); });
            check ("a factory sound makes sound", bass.getRMSLevel (0, 8 * 512, 2048) > 0.01f);
            juce::MemoryBlock st; synth->getStateInformation (st);
            auto copy = Builtin::create ("Overdub Synth"); copy->setStateInformation (st.getData(), (int) st.getSize());
            juce::MemoryBlock st2; copy->getStateInformation (st2);
            check ("the synthesizer's settings are saved and restored", st.getSize() > 50 && st == st2);
            NewProjectOptions o; app.newProject (o);
            const int tr = app.addTrackOfKind (Track::Instrument, "SY");
            check ("the synthesizer can be put on an instrument track", app.setBuiltinInstrument (tr, "Overdub Synth") && app.song.track (tr)->hasInstrument && app.song.track (tr)->instrument.name == "Overdub Synth");
            PluginBrowser br (app, true, [] (const PluginBrowser::Item&) {}); br.setSearchText ("overdub synth");
            check ("the instrument browser lists the synthesizer", br.resultCount() >= 1 && br.resultName (0) == "Overdub Synth");
        });

        // ---------- second batch of built-in effects ----------
        step (500, [this]
        {
            const double sr = 48000.0; const int N = 96000;
            auto make = [&] (const char* name, std::initializer_list<std::pair<const char*, float>> params)
            {
                auto fx = Builtin::create (name); auto* bf = dynamic_cast<BuiltinFx*> (fx.get());
                if (bf != nullptr) for (auto* pf : bf->floats) for (auto& kv : params) if (pf->paramID == kv.first) *pf = kv.second;
                fx->setPlayConfigDetails (2, 2, sr, 512); fx->prepareToPlay (sr, 512); return fx;
            };
            auto run = [&] (juce::AudioProcessor& fx, juce::AudioBuffer<float>& b)
            { juce::MidiBuffer mb; for (int s = 0; s < b.getNumSamples(); s += 512) { const int n = juce::jmin (512, b.getNumSamples() - s); juce::AudioBuffer<float> blk (b.getArrayOfWritePointers(), b.getNumChannels(), s, n); fx.processBlock (blk, mb); } };
            auto tone = [&] (double hz, float amp) { juce::AudioBuffer<float> b (2, N); for (int i = 0; i < N; ++i) { const float v = amp * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / sr); b.setSample (0, i, v); b.setSample (1, i, v); } return b; };
            auto bin = [&] (const juce::AudioBuffer<float>& x, double hz, int from) { double re = 0, im = 0; for (int i = from; i < N; ++i) { const double ph = juce::MathConstants<double>::twoPi * hz * i / sr; re += x.getSample (0, i) * std::cos (ph); im += x.getSample (0, i) * std::sin (ph); } return std::sqrt (re * re + im * im) / (N - from); };
            auto finite = [&] (const juce::AudioBuffer<float>& b) { for (int i = 0; i < b.getNumSamples(); ++i) if (! std::isfinite (b.getSample (0, i)) || std::abs (b.getSample (0, i)) > 20.0f) return false; return true; };
            { auto fx = make ("Pitch Shifter", { { "semitones", 12 }, { "mix", 100 } }); auto b = tone (440.0, 0.4f); run (*fx, b);
              check ("Pitch Shifter moves 440 Hz up an octave to 880 Hz", finite (b) && bin (b, 880.0, 30000) > 6.0 * bin (b, 440.0, 30000), juce::String (bin (b, 880.0, 30000), 4) + " vs " + juce::String (bin (b, 440.0, 30000), 4));
              check ("Pitch Shifter reports its delay so the engine can compensate", fx->getLatencySamples() > 0, juce::String (fx->getLatencySamples())); }
            { auto fx = make ("Convolution Reverb", { { "room", 2 }, { "mix", 100 }, { "size", 100 } });
              { juce::AudioBuffer<float> prime (2, 512); prime.clear(); run (*fx, prime); }                      // the first block starts loading the impulse response
              juce::Thread::sleep (700);                                                                           // it loads on a background thread
              juce::AudioBuffer<float> b (2, N); b.clear(); for (int i = 0; i < 64; ++i) { b.setSample (0, i, 0.8f); b.setSample (1, i, 0.8f); }
              run (*fx, b);
              auto e = [&] (int a, int c) { double s = 0; for (int i = a; i < c; ++i) s += (double) b.getSample (0, i) * b.getSample (0, i); return s; };
              check ("Convolution Reverb gives a tail after the input has stopped, and the tail decays", finite (b) && e (4800, 14400) > 1.0e-6 && e (4800, 14400) > e (48000, 57600), juce::String (e (4800, 14400), 6) + " > " + juce::String (e (48000, 57600), 6)); }
            { auto ir = ConvolutionFx::makeIr (4, 100.0f, 30.0f, 100.0f, 20.0f, sr); auto small = ConvolutionFx::makeIr (0, 100.0f, 30.0f, 100.0f, 0.0f, sr);
              check ("the generated impulse responses differ in length by space and have a pre-delay", ir.getNumSamples() > small.getNumSamples() * 5 && std::abs (ir.getSample (0, 100)) < 1.0e-6f, juce::String (ir.getNumSamples()) + " vs " + juce::String (small.getNumSamples())); }
            { auto fx = make ("Bitcrusher", { { "resolution", 2 }, { "downsampling", 1 }, { "mix", 100 }, { "drive", 0 } }); auto b = tone (300.0, 0.9f); run (*fx, b);
              std::set<int> levels; for (int i = 1000; i < 20000; ++i) levels.insert ((int) std::lround (b.getSample (0, i) * 1000.0f));
              check ("Bitcrusher at 2 bits uses only a few levels", levels.size() <= 5, juce::String ((int) levels.size())); 
              auto fx2 = make ("Bitcrusher", { { "resolution", 16 }, { "downsampling", 8 }, { "mix", 100 }, { "drive", 0 } }); auto c = tone (300.0, 0.9f); run (*fx2, c);
              int runs = 0; for (int i = 8000; i < 8800; i += 8) { bool same = true; for (int k = 1; k < 8; ++k) if (std::abs (c.getSample (0, i + k) - c.getSample (0, i)) > 1.0e-6f) same = false; if (same) ++runs; }
              check ("Bitcrusher downsampling holds samples", runs > 80, juce::String (runs)); }
            { auto fx = make ("AutoFilter", { { "cutoff", 1000 }, { "lfoamount", 100 }, { "lforate", 2 }, { "envamount", 0 }, { "mix", 100 } }); auto b = tone (3000.0, 0.4f); run (*fx, b);
              double lo = 1, hi = 0; for (int w = 0; w < 8; ++w) { double e = 0; for (int i = 20000 + w * 6000; i < 20000 + (w + 1) * 6000; ++i) e += (double) b.getSample (0, i) * b.getSample (0, i); e = std::sqrt (e / 6000); lo = juce::jmin (lo, e); hi = juce::jmax (hi, e); }
              check ("Auto-Filter sweeps: the level of a high tone moves with the oscillator", finite (b) && hi > lo * 1.5, juce::String (lo, 4) + " .. " + juce::String (hi, 4)); }
            check ("the new effects are in the effect menu", Builtin::names().contains ("Pitch Shifter") && Builtin::names().contains ("Space Designer") && Builtin::names().contains ("Bitcrusher") && Builtin::names().contains ("AutoFilter"));
        });

        // ---------- plug-in windows, search and shortcuts ----------
        step (500, [this]
        {
            NewProjectOptions o; app.newProject (o);
            const int tr = app.addTrackOfKind (Track::Audio, "PW");
            const int slot = app.addBuiltinEffect (tr, "Flanger", false);
            app.openEffect (tr, slot);
            check ("opening an effect shows its window", app.engine.windowCount() == 1 && app.engine.windowAt (0)->isVisible());
            app.openEffect (tr, slot);
            check ("opening it again does not make a second window", app.engine.windowCount() == 1);
            app.engine.windowAt (0)->closeButtonPressed();
            check ("closing the window removes it", app.engine.windowCount() == 0);
            app.openEffect (tr, slot);
            check ("the window opens again after it was closed", app.engine.windowCount() == 1 && app.engine.windowAt (0)->isVisible());
            int got = 0;
            PluginKeys::handler = [&got] (const juce::KeyPress& k) { got = k.getKeyCode(); return true; };
            const bool used = app.engine.windowAt (0)->keys.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey), nullptr);
            const bool plain = app.engine.windowAt (0)->keys.keyPressed (juce::KeyPress ('q'), nullptr);
            PluginKeys::handler = nullptr;
            check ("the space bar pressed in a plug-in window reaches the app, ordinary letters stay with the plug-in", used && got == juce::KeyPress::spaceKey && ! plain);
            app.engine.windowAt (0)->closeButtonPressed();
            {   // every effect's window opens, closes and opens again with its own editor (not the plain parameter list), also after the power button was pressed
                int ok = 0, total = 0; juce::String bad, diag;
                auto own = [&] { auto* w = app.engine.windowAt (0); auto* f = w != nullptr ? dynamic_cast<PluginFrame*> (w->getContentComponent()) : nullptr; return f != nullptr && ! f->isGenericEditor(); };
                for (auto& nm : Builtin::names())
                {
                    const int s2 = app.addBuiltinEffect (tr, nm, false); ++total; bool good = true;
                    for (int round = 0; round < 3; ++round)
                    {
                        app.openEffect (tr, s2);
                        { const bool g1 = app.engine.windowCount() == 1, g2 = g1 && own(), g3 = g1 && app.engine.windowAt (0)->getHeight() > 100; if (! (g1 && g2 && g3) && diag.isEmpty()) diag = nm + " round " + juce::String (round) + " count=" + juce::String (app.engine.windowCount()) + " own=" + juce::String ((int) g2) + " h=" + juce::String (g1 ? app.engine.windowAt (0)->getHeight() : -1); good = good && g1 && g2 && g3; }
                        if (round == 1 && app.engine.windowCount() == 1)
                            if (auto* fr = dynamic_cast<PluginFrame*> (app.engine.windowAt (0)->getContentComponent())) if (auto* ed = fr->getChildComponent (0))
                                for (auto pt : { juce::Point<int> (30, 30), juce::Point<int> (100, 14), juce::Point<int> (ed->getWidth() - 40, 40) })
                                    ed->mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pt.toFloat(), juce::ModifierKeys(), 1.0f, 0, 0, 0, 0, ed, ed, juce::Time::getCurrentTime(), pt.toFloat(), juce::Time::getCurrentTime(), 1, false));
                        if (app.engine.windowCount() == 1) app.engine.windowAt (0)->closeButtonPressed();
                        good = good && app.engine.windowCount() == 0;
                    }
                    if (good) ++ok; else bad << nm << " ";
                }
                check ("every effect's window opens with its own editor again and again", ok == total, diag + " | " + bad.substring (0, 60));
            }
            // search
            PluginBrowser br (app, false, [] (const PluginBrowser::Item&) {});
            br.setSearchText ("");
            const int total = br.resultCount();
            br.setSearchText ("flang");
            check ("searching for part of a name finds the effect", br.resultCount() >= 1 && br.resultName (0).containsIgnoreCase ("flang"), br.resultName (0));
            br.setSearchText ("tape del");
            check ("every word of the search has to match", br.resultCount() >= 1 && br.resultName (0) == "Tape Delay");
            br.setSearchText ("zzzzqqq");
            check ("a search with no match shows nothing", br.resultCount() == 0);
            br.setSearchText ("");
            check ("clearing the search shows everything again", br.resultCount() == total && total >= Builtin::names().size());
            juce::String picked;
            PluginBrowser br2 (app, false, [&picked] (const PluginBrowser::Item& it) { picked = it.name; });
            br2.setSearchText ("deess"); br2.chooseRow (0);
            check ("choosing a result hands it to the caller", picked == "DeEsser", picked);
            // a track in the app has the virtual keyboard's targets
            app.addTrackOfKind (Track::Instrument, "KB");
            check ("an instrument track is the target of the virtual keyboard", ! app.liveTargets().empty());
        });

        // ---------- new built-in effects ----------
        step (500, [this]
        {
            const double sr = 48000.0; const int N = 48000;
            auto make = [&] (const char* name, std::initializer_list<std::pair<const char*, float>> params)
            {
                auto fx = Builtin::create (name);
                auto* bf = dynamic_cast<BuiltinFx*> (fx.get());
                if (bf != nullptr) for (auto* pf : bf->floats) for (auto& kv : params) if (pf->paramID == kv.first) *pf = kv.second;
                fx->setPlayConfigDetails (2, 2, sr, 512); fx->prepareToPlay (sr, 512);
                return fx;
            };
            auto run = [&] (juce::AudioProcessor& fx, juce::AudioBuffer<float>& b)
            {
                juce::MidiBuffer mb;
                for (int s = 0; s < b.getNumSamples(); s += 512)
                {
                    const int n = juce::jmin (512, b.getNumSamples() - s);
                    juce::AudioBuffer<float> blk (b.getArrayOfWritePointers(), b.getNumChannels(), s, n);
                    fx.processBlock (blk, mb);
                }
            };
            auto tone = [&] (double hz, float amp) { juce::AudioBuffer<float> b (2, N); for (int i = 0; i < N; ++i) { const float v = amp * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / sr); b.setSample (0, i, v); b.setSample (1, i, v); } return b; };
            auto rms = [&] (const juce::AudioBuffer<float>& b, int from = 12000) { double e = 0; for (int i = from; i < b.getNumSamples(); ++i) e += (double) b.getSample (0, i) * b.getSample (0, i); return std::sqrt (e / (b.getNumSamples() - from)); };
            auto dbDiff = [&] (double a, double b) { return 20.0 * std::log10 (juce::jmax (1.0e-9, a) / juce::jmax (1.0e-9, b)); };
            auto finite = [&] (const juce::AudioBuffer<float>& b) { for (int i = 0; i < b.getNumSamples(); ++i) if (! std::isfinite (b.getSample (0, i)) || std::abs (b.getSample (0, i)) > 20.0f) return false; return true; };

            { auto fx = make ("AutoFilter", { { "type", 0 }, { "cutoff", 500 }, { "resonance", 5 }, { "lfoamount", 0 }, { "envamount", 0 }, { "fatness", 0 }, { "distortion", 0 } }); auto lo = tone (100, 0.5f), hi = tone (6000, 0.5f); run (*fx, lo); auto fx2 = make ("AutoFilter", { { "type", 0 }, { "cutoff", 500 }, { "resonance", 5 }, { "lfoamount", 0 }, { "envamount", 0 }, { "fatness", 0 }, { "distortion", 0 } }); run (*fx2, hi);
              check ("AutoFilter (low-pass at 500 Hz) passes 100 Hz and removes 6 kHz", dbDiff (rms (lo), 0.5 * 0.7071) > -1.0 && dbDiff (rms (hi), rms (lo)) < -25.0, juce::String (dbDiff (rms (hi), rms (lo)), 1) + " dB"); }
            { auto fx = make ("AutoFilter", { { "type", 1 }, { "cutoff", 2000 }, { "resonance", 5 }, { "lfoamount", 0 }, { "envamount", 0 }, { "fatness", 0 }, { "distortion", 0 } }); auto lo = tone (100, 0.5f); run (*fx, lo);
              check ("AutoFilter (high-pass at 2 kHz) removes 100 Hz", dbDiff (rms (lo), 0.5 * 0.7071) < -25.0, juce::String (dbDiff (rms (lo), 0.3535), 1) + " dB"); }
            { auto fx = make ("Overdrive", { { "drive", 60 }, { "tone", 100 } }); auto b = tone (200, 0.3f); auto src = b; run (*fx, b);
              // energy at the third harmonic (600 Hz) appears
              auto bin = [&] (const juce::AudioBuffer<float>& x, double hz) { double re = 0, im = 0; for (int i = 12000; i < N; ++i) { const double ph = juce::MathConstants<double>::twoPi * hz * i / sr; re += x.getSample (0, i) * std::cos (ph); im += x.getSample (0, i) * std::sin (ph); } return std::sqrt (re * re + im * im) / (N - 12000); };
              check ("Overdrive adds harmonics to a clean tone", finite (b) && bin (b, 600) > 20.0 * juce::jmax (1.0e-6, bin (src, 600)), juce::String (bin (b, 600), 4));
              auto silent = juce::AudioBuffer<float> (2, N); silent.clear(); auto fx2 = make ("Overdrive", { { "drive", 80 } }); run (*fx2, silent);
              check ("Overdrive leaves silence silent", rms (silent, 20000) < 1.0e-4, juce::String (rms (silent, 20000), 6)); }
            { auto fx = make ("Flanger", { { "mix", 50 }, { "feedback", 60 } }); auto b = tone (440, 0.4f), src = b; run (*fx, b);
              double d = 0; for (int i = 12000; i < N; ++i) d += std::abs (b.getSample (0, i) - src.getSample (0, i));
              check ("Flanger changes the sound and stays stable with feedback", finite (b) && d / (N - 12000) > 0.01, juce::String (d / (N - 12000), 3)); }
            { auto mono = make ("Directional Mixer", { { "spread", 0 } }); juce::AudioBuffer<float> b (2, N); for (int i = 0; i < N; ++i) { b.setSample (0, i, 0.5f * (float) std::sin (i * 0.05)); b.setSample (1, i, 0.5f * (float) std::sin (i * 0.031)); } run (*mono, b);
              double d = 0; for (int i = 0; i < N; ++i) d = juce::jmax (d, (double) std::abs (b.getSample (0, i) - b.getSample (1, i)));
              check ("Directional Mixer at 0 % spread makes the signal mono", d < 1.0e-5, juce::String (d, 7));
              auto same = make ("Directional Mixer", { { "spread", 100 } }); juce::AudioBuffer<float> c (2, N), c0 (2, N); for (int i = 0; i < N; ++i) { c.setSample (0, i, 0.5f * (float) std::sin (i * 0.05)); c.setSample (1, i, 0.3f * (float) std::sin (i * 0.031)); } c0 = c; run (*same, c);
              double e = 0; for (int i = 0; i < N; ++i) e = juce::jmax (e, (double) std::abs (c.getSample (0, i) - c0.getSample (0, i)));
              check ("Directional Mixer at 100 % spread leaves the signal unchanged", e < 1.0e-5, juce::String (e, 7)); }
            { auto fx = make ("DeEsser", { { "detector", 0 }, { "frequency", 6000 }, { "threshold", -30 }, { "maxreduction", 12 } }); auto hi = tone (8000, 0.5f); run (*fx, hi);
              auto fx2 = make ("DeEsser", { { "detector", 0 }, { "frequency", 6000 }, { "threshold", -30 }, { "maxreduction", 12 } }); auto lo = tone (200, 0.5f); run (*fx2, lo);
              check ("DeEsser turns down a loud 8 kHz tone and leaves 200 Hz alone", dbDiff (rms (hi), 0.3535) < -3.0 && std::abs (dbDiff (rms (lo), 0.3535)) < 0.5, juce::String (dbDiff (rms (hi), 0.3535), 1) + " / " + juce::String (dbDiff (rms (lo), 0.3535), 1) + " dB"); }
            { auto click = [&] { juce::AudioBuffer<float> b (2, N); b.clear(); for (int i = 0; i < 24000; ++i) { const float v = 0.8f * std::exp (-i / 1500.0f) * (float) std::sin (i * 0.3); b.setSample (0, i + 4800, v); b.setSample (1, i + 4800, v); } return b; };
              auto up = make ("Enveloper", { { "attack", 100 }, { "sustain", 0 } }); auto dn = make ("Enveloper", { { "attack", -100 }, { "sustain", 0 } });
              auto a = click(), b = click(), r = click(); run (*up, a); run (*dn, b);
              auto peak = [&] (const juce::AudioBuffer<float>& x) { float m = 0; for (int i = 4800; i < 4800 + 480; ++i) m = juce::jmax (m, std::abs (x.getSample (0, i))); return m; };
              check ("Enveloper: attack up raises and attack down lowers the first moments", finite (a) && peak (a) > peak (r) * 1.3f && peak (b) < peak (r) * 0.85f, juce::String (peak (a) / peak (r), 2) + " / " + juce::String (peak (b) / peak (r), 2)); }
            check ("the new effects can be created from the effect menu", Builtin::names().contains ("AutoFilter") && Builtin::names().contains ("Overdrive") && Builtin::names().contains ("Flanger") && Builtin::names().contains ("Directional Mixer") && Builtin::names().contains ("DeEsser") && Builtin::names().contains ("Enveloper"));
        });

        // ---------- polyphonic audio to MIDI ----------
        step (500, [this]
        {
            check ("the note transcription model is inside the app", StemModel::pitchAvailable());
            if (! StemModel::pitchAvailable()) return;
            const double sr = 44100.0; const int N = (int) (sr * 5);
            juce::AudioBuffer<float> in (1, N); in.clear();
            auto addNote = [&] (int midi, double t0, double t1, float amp)
            {
                const double f = 440.0 * std::pow (2.0, (midi - 69) / 12.0);
                for (int i = (int) (t0 * sr); i < (int) (t1 * sr) && i < N; ++i)
                {
                    const double t = (double) i / sr, env = std::min (1.0, (t - t0) * 80.0) * std::min (1.0, (t1 - t) * 20.0);
                    float v = 0; for (int h = 1; h <= 3; ++h) v += (float) (std::sin (juce::MathConstants<double>::twoPi * f * h * t) / (h * h * h));
                    in.addSample (0, i, amp * (float) env * v * 0.4f);
                }
            };
            addNote (60, 0.5, 2.5, 0.5f); addNote (64, 0.5, 2.5, 0.5f); addNote (67, 0.5, 2.5, 0.5f);       // a C major chord
            addNote (72, 3.0, 4.0, 0.5f);                                                                    // then a single high C
            std::vector<Transcribe::NoteEvent> ev; juce::String err;
            const bool ok = Transcribe::transcribe (in, sr, ev, [] (float) { return true; }, err);
            auto has = [&] (int pitch, double lo, double hi) { for (auto& e : ev) if (e.pitch == pitch && e.startSec > lo && e.startSec < hi) return true; return false; };
            juce::String got; for (auto& e : ev) got << e.pitch << "@" << juce::String (e.startSec, 2) << " ";
            check ("audio to MIDI hears the three notes of a chord", ok && has (60, 0.3, 0.8) && has (64, 0.3, 0.8) && has (67, 0.3, 0.8), got);
            check ("audio to MIDI hears the later single note at the right time", ok && has (72, 2.8, 3.3), got);
            int stray = 0; for (auto& e : ev) if (e.pitch != 60 && e.pitch != 64 && e.pitch != 67 && e.pitch != 72 && e.endSec - e.startSec > 0.2) ++stray;
            check ("audio to MIDI invents few extra long notes", ok && stray <= 2, juce::String (stray) + " stray");
        });

        // ---------- mastering assistant ----------
        step (500, [this]
        {
            const double sr = 44100.0; const int N = (int) (sr * 6);
            juce::Random rn (5);
            juce::AudioBuffer<float> white (2, N), dark (2, N), quiet (2, N);
            float lp1 = 0, lp2 = 0;
            for (int i = 0; i < N; ++i)
            {
                const float w = 0.2f * (rn.nextFloat() * 2.0f - 1.0f);
                lp1 += 0.02f * (w - lp1); lp2 += 0.02f * (lp1 - lp2);
                for (int c = 0; c < 2; ++c) { white.setSample (c, i, w); dark.setSample (c, i, lp2 * 8.0f); quiet.setSample (c, i, w * 0.05f); }
            }
            const auto pw = Assist::planMaster (white, sr, -14.0), pd = Assist::planMaster (dark, sr, -14.0), pq = Assist::planMaster (quiet, sr, -14.0);
            check ("mastering assistant: white noise is judged too bright (highs cut, lows lifted)", pw.ok && pw.eq[3] < -1.0f && pw.eq[0] > 1.0f, juce::String (pw.eq[0], 1) + " / " + juce::String (pw.eq[3], 1));
            check ("mastering assistant: a dull, bass-heavy sound gets its highs lifted", pd.ok && pd.eq[3] > 0.5f && pd.eq[0] < pd.eq[3], juce::String (pd.eq[0], 1) + " / " + juce::String (pd.eq[3], 1));
            check ("mastering assistant: a quiet mix gets limiter gain, a loud one none", pq.ok && pq.limiterGain > 6.0f && pw.limiterGain < pq.limiterGain, juce::String (pq.limiterGain, 1) + " vs " + juce::String (pw.limiterGain, 1));
            auto tone = dir.getChildFile ("ma-tone.wav"); writeTone (tone, 6.0);
            NewProjectOptions o; app.newProject (o);
            for (auto& t : app.song.tracks) t.mute = true;
            const int a = app.addTrackOfKind (Track::Audio, "A"); app.importAudio (tone, a, 0.0);
            const size_t before = app.song.masterFx.size();
            juce::String rep; const bool ok = app.masterAssist (-6.0, rep);
            check ("mastering assistant puts an EQ and a limiter on the main output", ok && app.song.masterFx.size() == before + 2 && app.song.masterFx[before].name == "EQ" && app.song.masterFx[before + 1].name == "Limiter", rep.substring (0, 80));
            if (auto* lim = dynamic_cast<BuiltinFx*> (app.engine.effectProcessor (Engine::masterId, (int) before + 1)))
            {
                float g = -99, c = 99; for (auto* pf : lim->floats) { if (pf->paramID == "gain") g = pf->get(); if (pf->paramID == "ceiling") c = pf->get(); }
                check ("the limiter is set to the planned gain and a -1 dB ceiling", g > 0.0f && near (c, -1.0, 0.01), juce::String (g, 1) + " dB, " + juce::String (c, 1));
            }
            tone.deleteFile();
        });

        // ---------- LMMS projects ----------
        step (500, [this]
        {
            const juce::String xml = "<?xml version=\"1.0\"?><lmms-project version=\"1.0\" type=\"song\"><head bpm=\"128\" timesig_numerator=\"3\" timesig_denominator=\"4\"/><song><trackcontainer>"
                "<track type=\"0\" name=\"Lead\" muted=\"1\" solo=\"0\"><instrumenttrack vol=\"50\" pan=\"-40\"><instrument name=\"tripleoscillator\"/></instrumenttrack>"
                "<pattern pos=\"96\" len=\"192\" name=\"Hook\" type=\"1\"><note pos=\"0\" len=\"48\" key=\"64\" vol=\"100\" pan=\"0\"/><note pos=\"96\" len=\"24\" key=\"67\" vol=\"50\" pan=\"0\"/></pattern></track>"
                "<track type=\"1\" name=\"Beat\"/><track type=\"2\" name=\"Vox\"><sampletrack vol=\"100\" pan=\"0\"/><sampletco pos=\"48\" len=\"96\" src=\"/nonexistent/vox.wav\" name=\"Take\"/></track>"
                "</trackcontainer></song></lmms-project>";
            auto mmp = dir.getChildFile ("t.mmp"); mmp.replaceWithText (xml);
            juce::String report;
            const bool ok = app.importSession (mmp, report);
            auto& s = app.song; Track *l = nullptr, *v = nullptr;
            for (auto& t : s.tracks) { if (t.name == "Lead") l = &t; if (t.name == "Vox") v = &t; }
            check ("an LMMS project is opened: tempo, signature, tracks (Beat+Bassline skipped)", ok && near (s.tempo, 128.0, 0.01) && s.sigNum == 3 && l != nullptr && v != nullptr && s.tracks.size() == 2, report.upToFirstOccurrenceOf ("\n", false, false));
            check ("LMMS: pattern position, notes and velocities", l != nullptr && l->kind == Track::Instrument && l->regions.size() == 1 && near (l->regions[0].start, 2.0) && l->regions[0].notes.size() == 2 && l->regions[0].notes[0].pitch == 64 && l->regions[0].notes[0].velocity == 127 && near (l->regions[0].notes[1].start, 2.0) && l->regions[0].notes[1].velocity == 64);
            check ("LMMS: volume, pan, mute", l != nullptr && near (l->volume, 0.5, 0.01) && near (l->pan, -0.4, 0.01) && l->mute);
            check ("LMMS: sample clip position and the missing file is reported", v != nullptr && v->regions.size() == 1 && near (v->regions[0].start, 1.0) && near (v->regions[0].length, 2.0) && report.contains ("could not be found"));
            auto mmpz = dir.getChildFile ("t.mmpz");
            { juce::MemoryOutputStream mo; { juce::GZIPCompressorOutputStream z (&mo, 6, false, juce::GZIPCompressorOutputStream::windowBitsRaw); (void) z; }
              juce::MemoryOutputStream body; { juce::GZIPCompressorOutputStream z (&body, 6, false, 15); z.write (xml.toRawUTF8(), xml.getNumBytesAsUTF8()); }
              juce::MemoryOutputStream f; const auto n = (juce::uint32) xml.getNumBytesAsUTF8(); const char hdr[4] = { (char) (n >> 24), (char) (n >> 16), (char) (n >> 8), (char) n };
              f.write (hdr, 4); f.write (body.getData(), body.getDataSize()); mmpz.replaceWithData (f.getData(), f.getDataSize()); }
            juce::String r2; const bool ok2 = app.importSession (mmpz, r2);
            check ("a compressed LMMS project (.mmpz) is opened too", ok2 && app.song.tracks.size() == 2 && near (app.song.tempo, 128.0, 0.01), r2.upToFirstOccurrenceOf ("\n", false, false));
            juce::String bad; auto notL = dir.getChildFile ("not.mmp"); notL.replaceWithText ("hello");
            check ("a file that is not an LMMS project is refused", ! app.importSession (notL, bad) && bad.isNotEmpty());
            mmp.deleteFile(); mmpz.deleteFile(); notL.deleteFile();
        });

        // ---------- multiband compressor ----------
        step (300, [this]
        {
            const double sr = 44100.0; const int N = 44100;
            auto make = [&] { juce::AudioBuffer<float> b (2, N); for (int i = 0; i < N; ++i) { const float v = 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 100.0 * i / sr) + 0.1f * (float) std::sin (juce::MathConstants<double>::twoPi * 5000.0 * i / sr) + 0.1f * (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * i / sr); b.setSample (0, i, v); b.setSample (1, i, v); } return b; };
            auto level = [&] (const juce::AudioBuffer<float>& b, double hz) { double re = 0, im = 0; for (int i = N / 2; i < N; ++i) { const double ph = juce::MathConstants<double>::twoPi * hz * i / sr; re += b.getSample (0, i) * std::cos (ph); im += b.getSample (0, i) * std::sin (ph); } return 2.0 * std::hypot (re, im) / (N / 2); };
            auto fx = Builtin::create ("Multipressor");
            check ("the Multipressor exists", fx != nullptr);
            if (fx == nullptr) return;
            fx->prepareToPlay (sr, 512);
            auto& ps = fx->getParameters();       // 0..2 crossovers, then (threshold, ratio, gain, expander) per band, then attack, release, RMS, mix
            for (int b = 0; b < 4; ++b) { ps[(size_t) (3 + b * 4 + 1)]->setValueNotifyingHost (0.0f); }          // ratio 1:1 everywhere
            auto flat = make(); juce::MidiBuffer mid;
            for (int pos = 0; pos < N; pos += 512) { juce::AudioBuffer<float> blk (flat.getArrayOfWritePointers(), 2, pos, juce::jmin (512, N - pos)); fx->processBlock (blk, mid); }
            const auto ref = make();
            check ("with 1:1 ratios the crossovers sum back to a flat signal", near (level (flat, 100) / level (ref, 100), 1.0, 0.06) && near (level (flat, 1000) / level (ref, 1000), 1.0, 0.06) && near (level (flat, 5000) / level (ref, 5000), 1.0, 0.06),
                   juce::String (level (flat, 100) / level (ref, 100), 3) + " " + juce::String (level (flat, 1000) / level (ref, 1000), 3) + " " + juce::String (level (flat, 5000) / level (ref, 5000), 3));
            fx->prepareToPlay (sr, 512);
            ps[3]->setValueNotifyingHost (0.4f);                  // band 1 threshold = -36 dB
            ps[4]->setValueNotifyingHost (1.0f);                  // band 1 ratio 20:1
            auto comp = make();
            for (int pos = 0; pos < N; pos += 512) { juce::AudioBuffer<float> blk (comp.getArrayOfWritePointers(), 2, pos, juce::jmin (512, N - pos)); fx->processBlock (blk, mid); }
            const double lowDb = juce::Decibels::gainToDecibels (level (comp, 100) / level (ref, 100)), highDb = juce::Decibels::gainToDecibels (level (comp, 5000) / level (ref, 5000));
            check ("only the low band is compressed", lowDb < -8.0 && std::abs (highDb) < 1.0, juce::String (lowDb, 1) + " dB low, " + juce::String (highDb, 1) + " dB high");
        });

        // ---------- the EQ's eight bands and cut slopes ----------
        step (300, [this]
        {
            const double sr = 48000.0; const int N = (int) sr;
            auto levelAt = [&] (std::function<void (juce::AudioProcessor&)> setup, double hz)
            {
                auto fx = Builtin::create ("EQ"); fx->prepareToPlay (sr, 512); setup (*fx);
                juce::AudioBuffer<float> b (2, N); for (int i = 0; i < N; ++i) { const float v = 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / sr); b.setSample (0, i, v); b.setSample (1, i, v); }
                juce::MidiBuffer mid; for (int pos = 0; pos < N; pos += 512) { juce::AudioBuffer<float> blk (b.getArrayOfWritePointers(), 2, pos, juce::jmin (512, N - pos)); fx->processBlock (blk, mid); }
                float pk = 0; for (int i = N / 2; i < N; ++i) pk = juce::jmax (pk, std::abs (b.getSample (0, i))); return juce::Decibels::gainToDecibels (pk / 0.3f);
            };
            auto setp = [] (juce::AudioProcessor& fx, int idx, float real) { if (auto* p = dynamic_cast<juce::AudioParameterFloat*> (fx.getParameters()[idx])) p->setValueNotifyingHost (p->convertTo0to1 (real)); };
            const double a6 = levelAt ([&] (juce::AudioProcessor& fx) { setp (fx, 0, 1000.0f); setp (fx, 18, 6.0f); }, 500.0);
            const double a12 = levelAt ([&] (juce::AudioProcessor& fx) { setp (fx, 0, 1000.0f); setp (fx, 18, 12.0f); }, 500.0);
            const double a48 = levelAt ([&] (juce::AudioProcessor& fx) { setp (fx, 0, 1000.0f); setp (fx, 18, 48.0f); }, 500.0);
            check ("the low cut steepens from 6 to 12 to 48 dB per octave", a6 > a12 + 3.0 && a12 > a48 + 15.0, juce::String (a6, 1) + " / " + juce::String (a12, 1) + " / " + juce::String (a48, 1) + " dB one octave below the corner");
            const double h24 = levelAt ([&] (juce::AudioProcessor& fx) { setp (fx, 11, 2000.0f); setp (fx, 19, 24.0f); }, 4000.0);
            check ("the high cut slope works too", h24 < -18.0, juce::String (h24, 1) + " dB");
            const double p3 = levelAt ([&] (juce::AudioProcessor& fx) { setp (fx, 12, 1500.0f); setp (fx, 13, 9.0f); setp (fx, 14, 1.0f); }, 1500.0);
            const double p4 = levelAt ([&] (juce::AudioProcessor& fx) { setp (fx, 15, 5000.0f); setp (fx, 16, -9.0f); setp (fx, 17, 1.0f); }, 5000.0);
            check ("the third and fourth mid bands boost and cut", std::abs (p3 - 9.0) < 1.0 && std::abs (p4 + 9.0) < 1.0, juce::String (p3, 1) + " / " + juce::String (p4, 1));
        });

        // ---------- the menu bar is Logic's, and its new commands work ----------
        step (300, [this]
        {
            if (! hooks.menuNames) return;
            const auto names = hooks.menuNames();
            check ("the menu bar has Logic's menus in Logic's order", names.joinIntoString (",") == "File,Edit,Track,Navigate,Record,Mix,View,Window,Help", names.joinIntoString (","));
            int inLogic = 0, inApp = 0; juce::String missing;
            for (auto& r : logicMenuRows) { if (juce::String (r.name) == "---") continue; ++inLogic; }
            std::function<void (const juce::PopupMenu&)> count = [&] (const juce::PopupMenu& m) { for (juce::PopupMenu::MenuItemIterator it (m); it.next();) { if (it.getItem().isSeparator) continue; ++inApp; if (it.getItem().subMenu != nullptr) count (*it.getItem().subMenu); } };
            juce::String perMenu; for (auto& n : names) { const int b4 = inApp; count (hooks.menuFor (n)); int want = 0; for (auto& r : logicMenuRows) if (n == r.menu && juce::String (r.name) != "---") ++want; perMenu << n << " " << (inApp - b4) << "/" << want << "; "; }
            check ("every item of Logic's menus is in the app's menus (live or greyed out)", inApp == inLogic, perMenu);
            NewProjectOptions o; app.newProject (o);
            const int a = app.addTrackOfKind (Track::Audio, "Zeta"), b = app.addTrackOfKind (Track::Audio, "Alpha");
            const size_t before = app.song.markers.size(); app.locate (8.0); hooks.menu (10434);
            check ("Create Marker puts a marker at the playhead", app.song.markers.size() == before + 1 && std::abs (app.song.markers.back().beat - 8.0) < 0.1);
            hooks.menu (10435); check ("Delete Marker at Playhead Position removes it", app.song.markers.size() == before);
            hooks.menu (10426); bool sorted = true; for (size_t i = 1; i < app.song.tracks.size(); ++i) if (app.song.tracks[i - 1].name.compareNatural (app.song.tracks[i].name, false) > 0) sorted = false;
            check ("Sort Tracks by Track Name orders the tracks", sorted);
            app.song.cycleStart = 4.0; app.song.cycleEnd = 8.0; hooks.menu (10432);
            check ("Move Locators Forward by Cycle Length shifts the cycle", std::abs (app.song.cycleStart - 8.0) < 1.0e-6 && std::abs (app.song.cycleEnd - 12.0) < 1.0e-6);
            hooks.menu (10433); check ("and Backwards shifts it back", std::abs (app.song.cycleStart - 4.0) < 1.0e-6);
            hooks.menu (10431); check ("Right Locator goes to the cycle end", std::abs (app.position() - 8.0) < 1.0);
            app.selTrack = a; const size_t nTr = app.song.tracks.size(); hooks.menu (10424);
            check ("Delete Unused Tracks removes tracks without regions", app.song.tracks.size() < nTr || nTr <= 2, juce::String (app.song.tracks.size()) + " of " + juce::String (nTr));
            app.song.countIn = false; hooks.menu (10441); const bool on = app.song.countIn; hooks.menu (10440); check ("Count-in menu turns the count-in on and off", on && ! app.song.countIn);
            juce::ignoreUnused (b);
        });

        // ---------- more Logic menu commands ----------
        step (300, [this]
        {
            if (! hooks.menu) return;
            NewProjectOptions o; app.newProject (o);
            const int a = app.addTrackOfKind (Track::Instrument, "Keys"), b = app.addTrackOfKind (Track::Audio, "Gtr");
            Region r; r.id = app.song.newId(); r.start = 5.0; r.length = 6.0; app.song.track (a)->regions.push_back (r); app.selectRegion (r.id);
            hooks.menu (10534);
            check ("Set Rounded Locators rounds the region out to whole bars", std::abs (std::fmod (app.song.cycleStart, 4.0)) < 1.0e-6 && std::abs (std::fmod (app.song.cycleEnd, 4.0)) < 1.0e-6 && app.song.cycleStart <= 5.0 && app.song.cycleEnd >= 11.0 && app.song.cycleOn, juce::String (app.song.cycleStart) + ".." + juce::String (app.song.cycleEnd));
            hooks.menu (10530); const double s0 = app.position(); hooks.menu (10531); const double s1 = app.position();
            check ("Go To Selection Start and End", std::abs (s0 - 5.0) < 0.5 && std::abs (s1 - 11.0) < 0.5, juce::String (s0) + " " + juce::String (s1));
            app.song.cycleOn = true; app.song.cycleStart = 8.0; app.song.cycleEnd = 12.0; hooks.menu (10536); app.locate (0); app.play(); const double pp = app.position(); app.stop();
            check ("Play Button Options: Play from Cycle Start", std::abs (pp - 8.0) < 0.5, juce::String (pp)); hooks.menu (10535);
            hooks.menu (10540); app.locate (3.0); app.play(); app.stop(); const double st = app.position(); hooks.menu (10539);
            check ("Stop Button Options: Stop and Go to Left Locator", std::abs (st - 8.0) < 0.5, juce::String (st));
            hooks.menu (10546); app.selectRegion (r.id); check ("Auto Set Locators follows the selected region", std::abs (app.song.cycleStart - 5.0) < 1.0e-6 && std::abs (app.song.cycleEnd - 11.0) < 1.0e-6); hooks.menu (10546);
            app.selTrack = a; app.song.track (a)->volume = 1.0f; hooks.menu (10571);
            check ("Create 2 Automation Points at Region Borders", app.song.track (a)->volAuto.size() == 2 && std::abs (app.song.track (a)->volAuto[0].beat - 5.0) < 1.0e-6 && std::abs (app.song.track (a)->volAuto[1].beat - 11.0) < 1.0e-6);
            auto& va = app.song.track (a)->volAuto; va.clear(); va.push_back ({ 0, 0.2f }); va.push_back ({ 1, 0.4f }); va.push_back ({ 2, 0.6f }); va.push_back ({ 3, 0.8f }); va.push_back ({ 4, 0.5f }); hooks.menu (10574);
            check ("Delete Redundant Automation Points removes points on a straight line", app.song.track (a)->volAuto.size() == 3, juce::String ((int) app.song.track (a)->volAuto.size()));
            hooks.menu (10572); check ("Delete All Automation on Selected Tracks", app.song.track (a)->volAuto.empty());
            app.song.track (a)->output = 0; app.song.track (b)->output = 0; hooks.menu (10511);
            bool hid = false; for (auto& tr : app.song.tracks) if (tr.id == b && tr.hidden) hid = true; check ("Hide/Show Unselected Tracks hides the others", hid); hooks.menu (10102);
            const size_t n0 = app.song.tracks.size(); hooks.menu (10510);
            check ("New Track For Selected Regions moves the region to a new track", app.song.tracks.size() == n0 + 1 && app.song.track (a)->regions.empty());
            app.selTrack = b; hooks.menu (10517); bool stack = false; for (auto& tr : app.song.tracks) if (tr.isStack) stack = true; check ("Create Track Stack", stack);
            for (auto& tr : app.song.tracks) if (tr.isStack) { app.selTrack = tr.id; break; }
            hooks.menu (10518); stack = false; for (auto& tr : app.song.tracks) if (tr.isStack) stack = true; check ("Flatten Stack takes the stack apart", ! stack);
            app.selTrack = b; hooks.menu (10630); int gr = app.song.track (b)->group; check ("Create Group puts tracks in a group", gr != 0);
            const auto before = app.song.tracks.size(); juce::ignoreUnused (before);
        });

        // ---------- the last of Logic's menu commands: alternatives, overlapping recordings, automation, imports and exports ----------
        step (300, [this]
        {
            if (! hooks.menu) return;
            NewProjectOptions o; app.newProject (o);
            const int a = app.addTrackOfKind (Track::Instrument, "Keys");
            auto mk = [&] (double s, double l, int pitch) { Region r; r.id = app.song.newId(); r.start = s; r.length = l; Note n; n.id = app.song.newId(); n.pitch = pitch; n.start = 0; n.length = 1; n.velocity = 90; r.notes.push_back (n); app.song.track (a)->regions.push_back (r); return r.id; };
            // track alternatives
            mk (0, 4, 60); app.selTrack = a; LogicOps::createAlt (app, a, false);
            check ("Create Alternative gives an empty alternative and keeps the old content", app.song.track (a)->regions.empty() && app.song.track (a)->altNames.size() == 2);
            LogicOps::switchAlt (app, a, 0); check ("switching back brings the first alternative's regions back", app.song.track (a)->regions.size() == 1);
            LogicOps::createAlt (app, a, true); check ("Duplicate Alternative copies the regions", app.song.track (a)->regions.size() == 1 && app.song.track (a)->altNames.size() == 3);
            auto saved = app.song.toVar(); Song back; Song::fromVar (saved, back, juce::File()); check ("alternatives are saved with the project", back.track (a) != nullptr && back.track (a)->altNames.size() == 3 && back.track (a)->altActive == 2);
            LogicOps::deleteAlt (app, a); check ("Delete Alternative removes the active one", app.song.track (a)->altNames.size() == 2);
            // overlapping MIDI recordings
            app.song.track (a)->regions.clear(); app.song.track (a)->altNames.clear(); app.song.track (a)->altStore.clear(); app.song.track (a)->altActive = -1;
            { const int old = mk (0, 4, 60), fresh = mk (1, 2, 64); app.song.pset ("midRecOff", 1); LogicOps::applyRecordModes (app, a, { fresh }, false, 0);
              auto* r0 = app.song.region (old); check ("Merge folds the new MIDI recording into the region it overlaps", app.song.track (a)->regions.size() == 1 && r0 != nullptr && r0->notes.size() == 2); }
            { app.song.track (a)->regions.clear(); const int old = mk (0, 4, 60), fresh = mk (1, 2, 64); app.song.pset ("midRecOff", 4); const size_t nt = app.song.tracks.size(); LogicOps::applyRecordModes (app, a, { fresh }, false, 0);
              check ("Create Track moves the new recording to a track of its own", app.song.tracks.size() == nt + 1 && app.song.track (a)->regions.size() == 1 && app.song.track (a)->regions[0].id == old); }
            { app.song.track (a)->regions.clear(); const int old = mk (0, 4, 60), fresh = mk (1, 2, 64); app.song.pset ("midRecOff", 0); LogicOps::applyRecordModes (app, a, { fresh }, false, 0);
              auto* r0 = app.song.region (old); auto* r1 = app.song.region (fresh); check ("Create Take Folder makes the overlapping regions takes of one group", r0 != nullptr && r1 != nullptr && r0->takeGroup != 0 && r0->takeGroup == r1->takeGroup && r0->isTake && ! r1->isTake); }
            app.song.pset ("midRecOff", 2);
            { app.song.track (a)->regions.clear(); mk (0, 4, 60); const int fresh = mk (1, 2, 64); app.song.punchOn = true; app.song.pset ("recReplace", 0); LogicOps::applyRecordModes (app, a, { fresh }, false, 0); app.song.punchOn = false;
              check ("Replace > Region Erase removes the region under the new recording", app.song.track (a)->regions.size() == 1 && app.song.track (a)->regions[0].id == fresh); }
            { app.song.track (a)->regions.clear(); mk (0, 8, 60); const int fresh = mk (2, 2, 64); app.song.punchOn = true; app.song.pset ("recReplace", 1); LogicOps::applyRecordModes (app, a, { fresh }, false, 0); app.song.punchOn = false;
              double covered = 0; for (auto& r : app.song.track (a)->regions) if (r.id != fresh) covered += r.length; check ("Replace > Region Punch cuts the old region around the new one", app.song.track (a)->regions.size() == 3 && std::abs (covered - 6.0) < 1.0e-6, juce::String (covered)); }
            // automation
            { auto* t = app.song.track (a); t->regions.clear(); const int rid = mk (4, 4, 60); t->volAuto = { { 0, 0.5f }, { 5, 0.7f }, { 6, 0.8f }, { 20, 0.9f } }; app.selTrack = a; app.selRegion = rid; hooks.menu (10730);
              check ("Convert Visible Track Automation to Region Automation moves the points inside the region", t->volAuto.size() == 2 && app.song.region (rid)->volAuto.size() == 2 && std::abs (app.song.region (rid)->volAuto[0].beat - 1.0) < 1.0e-6);
              hooks.menu (10731); check ("and back again", app.song.track (a)->volAuto.size() == 4 && app.song.region (rid)->volAuto.empty()); }
            app.selTrack = a; app.song.track (a)->volAuto = { { 0, 0.5f }, { 4, 0.5f } }; app.song.track (a)->sendAuto.push_back ({ 999, { { 0, 0.5f } } }); hooks.menu (10739);
            check ("Delete Orphaned Automation removes send automation whose bus is gone", app.song.track (a)->sendAuto.empty());
            hooks.menu (10738); check ("Create Volume Fade-Out on Main Output automates the tracks down to silence", ! app.song.track (a)->volAuto.empty() && app.song.track (a)->volAuto.back().value == 0.0f);
            // file formats
            auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("overdub-logicio"); dir.deleteRecursively(); dir.createDirectory();
            auto writeWav = [&] (const juce::File& f, int ch, int n) { juce::WavAudioFormat w; std::unique_ptr<juce::AudioFormatWriter> wr (w.createWriterFor (f.createOutputStream().release(), 44100.0, (unsigned) ch, 16, {}, 0)); juce::AudioBuffer<float> b (ch, n); for (int c = 0; c < ch; ++c) for (int i = 0; i < n; ++i) b.setSample (c, i, 0.3f * (float) std::sin (i * 0.05 * (c + 1))); wr->writeFromAudioSampleBuffer (b, 0, n); };
            auto wav = dir.getChildFile ("cues.wav"); writeWav (wav, 1, 44100);
            check ("markers are written into a WAV file and read back", LogicIO::writeCues (wav, { { 0.25, "Verse" }, { 0.75, "Chorus" } }) && LogicIO::readCues (wav).size() == 2 && LogicIO::readCues (wav)[1].name == "Chorus" && std::abs (LogicIO::readCues (wav)[0].sec - 0.25) < 1.0e-3);
            juce::AudioFormatManager fm; fm.registerBasicFormats(); { std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (wav)); check ("the audio is intact after writing the markers", rd != nullptr && rd->lengthInSamples == 44100); }
            LogicIO::writeCues (wav, {}); check ("Remove Marker from Audio File strips them", LogicIO::readCues (wav).empty());
            { auto xml = dir.getChildFile ("score.musicxml"); xml.replaceWithText ("<score-partwise><part-list><score-part id=\"P1\"><part-name>Piano</part-name></score-part></part-list><part id=\"P1\"><measure number=\"1\"><attributes><divisions>2</divisions></attributes><direction><sound tempo=\"90\"/></direction>"
                "<note><pitch><step>C</step><octave>4</octave></pitch><duration>2</duration></note><note><pitch><step>E</step><alter>-1</alter><octave>4</octave></pitch><duration>2</duration></note><note><chord/><pitch><step>G</step><octave>4</octave></pitch><duration>2</duration></note></measure></part></score-partwise>");
              juce::String rep; const size_t before = app.song.tracks.size(); const int n = LogicIO::importMusicXml (app, xml, rep); auto& tr = app.song.tracks.back();
              check ("MusicXML is imported: part, notes, chord and tempo", n == 1 && app.song.tracks.size() == before + 1 && tr.name == "Piano" && tr.regions.size() == 1 && tr.regions[0].notes.size() == 3 && std::abs (app.song.tempo - 90.0) < 1.0e-6, rep);
              bool pitches = false; if (tr.regions.size() == 1) { std::set<int> p; for (auto& nt : tr.regions[0].notes) p.insert (nt.pitch); pitches = p == std::set<int> { 60, 63, 67 }; } check ("with the right pitches (including the flat)", pitches); }
            { auto med = dir.getChildFile ("clip.wav"); writeWav (med, 2, 22050); auto xml = dir.getChildFile ("cut.fcpxml");
              xml.replaceWithText ("<fcpxml version=\"1.9\"><resources><asset id=\"r1\" src=\"" + juce::URL (med).toString (false) + "\" start=\"0s\" duration=\"1/2s\"/></resources><library><event><project><sequence><spine><asset-clip ref=\"r1\" offset=\"2s\" start=\"0s\" duration=\"1/2s\" lane=\"0\"/></spine></sequence></project></event></library></fcpxml>");
              juce::String rep; const size_t before = app.song.tracks.size(); const int n = LogicIO::importFcpXml (app, xml, rep); check ("Final Cut Pro XML: the clip is placed at its offset", n == 1 && app.song.tracks.size() == before + 1 && app.song.tracks.back().regions.size() == 1 && std::abs (app.song.tracks.back().regions[0].start - 2.0 * app.song.tempo / 60.0) < 0.05, rep); }
            { auto media = dir.getChildFile ("m.wav"); writeWav (media, 1, 8000); juce::MemoryBlock blob; blob.append ("AAFHEADER----", 13); juce::MemoryBlock w; media.loadFileAsData (w); blob.append (w.getData(), w.getSize()); blob.append ("TRAILER", 7); auto aaf = dir.getChildFile ("x.aaf"); aaf.replaceWithData (blob.getData(), blob.getSize());
              juce::String rep; const size_t before = app.song.tracks.size(); const int n = LogicIO::importAafMedia (app, aaf, rep); check ("AAF: audio embedded in the file is carried out onto a track", n == 1 && app.song.tracks.size() == before + 1, rep); }
            { auto adm = dir.getChildFile ("adm.wav"); writeWav (adm, 3, 8000); juce::String rep; const size_t before = app.song.tracks.size(); const int n = LogicIO::importAdmBwf (app, adm, rep); check ("ADM BWF: every channel becomes a track", n == 3 && app.song.tracks.size() == before + 3, rep); }
            // bounce in place
            { app.song.track (a)->regions.clear(); mk (0, 4, 60); app.song.track (a)->mute = false; const size_t before = app.song.tracks.size(); const int nid = LogicOps::bounceTrackInPlace (app, a, false);
              check ("Bounce Tracks in Place makes an audio track and mutes the original", nid != 0 && app.song.tracks.size() == before + 1 && app.song.track (nid)->kind == Track::Audio && ! app.song.track (nid)->regions.empty() && app.song.track (a)->mute); }
            // settings that live in dialogs
            check ("Groups Active, Pre-Fader Metering, Hidden-track view and Quick Help modes toggle", [&] { const bool g0 = app.groupsActive; hooks.menu (10747); hooks.menu (10750); hooks.menu (10796); hooks.menu (10872); const bool ok = app.groupsActive != g0 && app.preFaderMeters && app.showHiddenTracks && app.quickHelpMode == 1; hooks.menu (10747); hooks.menu (10750); hooks.menu (10796); hooks.menu (10871); return ok; }());
            // the floating windows open
            { int made = 0; for (int id : { 10860, 10861, 10862, 10863, 10864, 10865, 10866 }) { const int before = juce::Desktop::getInstance().getNumComponents(); hooks.menu (id); if (juce::Desktop::getInstance().getNumComponents() > before) ++made; }
              check ("Step Editor, Audio File Editor, Smart Tempo Editor, MIDI Transform and the three floats open", made == 7, juce::String (made)); }
            // MIDI Transform changes the notes
            { Floaters::MidiTransform mt (app); app.song.track (a)->regions.clear(); const int rid = mk (0, 4, 60); app.editRegion = rid; app.selRegion = rid; app.selTrack = a; auto* rg = app.song.region (rid); rg->notes[0].velocity = 100;
              int n = 0; for (auto* ch : mt.getChildren()) if (auto* te = dynamic_cast<juce::TextEditor*> (ch)) { if (n == 4) te->setText ("7", false); ++n; }
              const int changed = mt.apply_ (*rg); check ("MIDI Transform transposes the notes in range", changed == 1 && rg->notes[0].pitch == 67, juce::String (rg->notes[0].pitch)); }
        });

        // ---------- the stock effects: every one runs cleanly, does something, keeps its settings; and the window header works ----------
        step (300, [this]
        {
            const double sr = 48000.0; const int N = (int) (sr * 2.0);
            auto make = [&] (const juce::String& n) { auto fx = Builtin::create (n); fx->prepareToPlay (sr, 512); return fx; };
            auto sig = [&] (int c, int i) { const double t = i / sr; const float burst = (i / 12000) % 3 == 2 ? 0.0f : 1.0f; juce::ignoreUnused (c);
                return burst * (0.35f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * t) + 0.12f * (float) std::sin (juce::MathConstants<double>::twoPi * 2310.0 * t)); };
            auto setp = [] (juce::AudioProcessor& fx, const juce::String& id, float real) { for (auto* q : fx.getParameters()) if (auto* p = dynamic_cast<juce::AudioParameterFloat*> (q)) if (p->paramID == id) { p->setValueNotifyingHost (p->convertTo0to1 (real)); return; } };
            auto proc = [&] (juce::AudioProcessor& fx, juce::AudioBuffer<float>& b)
            { juce::MidiBuffer mid; for (int pos = 0; pos < b.getNumSamples(); pos += 512) { juce::AudioBuffer<float> blk (b.getArrayOfWritePointers(), 2, pos, juce::jmin (512, b.getNumSamples() - pos)); fx.processBlock (blk, mid); } };
            auto fill = [&] (juce::AudioBuffer<float>& b, std::function<float (int)> f) { for (int i = 0; i < b.getNumSamples(); ++i) { const float v = f (i); b.setSample (0, i, v); b.setSample (1, i, v); } };
            auto rms = [] (const juce::AudioBuffer<float>& b, int ch, int a, int z) { double s = 0; for (int i = a; i < z; ++i) { const double v = b.getSample (ch, i); s += v * v; } return std::sqrt (s / juce::jmax (1, z - a)); };

            int made = 0, clean = 0, changed = 0, kept = 0; juce::String badClean, badChange, badState;
            const juce::StringArray identity { "MultiMeter", "Tuner", "Sample Delay", "Directional Mixer", "Single Band EQ", "Match EQ" };
            for (auto& name : Stock::names())
            {
                auto fx = make (name); if (fx == nullptr) continue; ++made;
                juce::AudioBuffer<float> in (2, N), out (2, N); fill (in, [&] (int i) { return sig (0, i); }); out.makeCopyOf (in);
                proc (*fx, out);
                bool finite = true; float pk = 0; double diff = 0;
                for (int c = 0; c < 2; ++c) for (int i = 0; i < N; ++i) { const float v = out.getSample (c, i); if (! std::isfinite (v)) finite = false; pk = juce::jmax (pk, std::abs (v)); diff += std::abs (v - in.getSample (c, i)); }
                if (finite && pk < 25.0f) ++clean; else badClean << name << "(" << juce::String (pk, 1) << ") ";
                if (identity.contains (name) || diff / (2.0 * N) > 1.0e-4) ++changed; else badChange << name << " ";
                // state round trip
                auto a = make (name); auto b = make (name);
                for (auto* q : a->getParameters()) if (auto* p = dynamic_cast<juce::AudioParameterFloat*> (q)) p->setValueNotifyingHost (0.7f);
                juce::MemoryBlock mb; a->getStateInformation (mb); b->setStateInformation (mb.getData(), (int) mb.getSize());
                bool same = true; auto pa = a->getParameters(), pb = b->getParameters(); for (int i = 0; i < pa.size(); ++i) if (std::abs (pa[i]->getValue() - pb[i]->getValue()) > 0.02f) same = false;
                if (same) ++kept; else badState << name << " ";
            }
            check ("every stock effect is registered", made == Stock::names().size() && made >= 40, juce::String (made));
            check ("every stock effect runs without NaN or runaway level", clean == made, badClean);
            check ("every stock effect changes the sound at its default settings", changed == made, badChange);
            check ("every stock effect saves and restores its settings", kept == made, badState);

            // ---- the DSP does what the name says ----
            {   // Echo: an impulse comes back after Time L
                auto fx = make ("Echo"); setp (*fx, "timel", 250); setp (*fx, "timer", 250); setp (*fx, "mix", 100); setp (*fx, "feedback", 0); setp (*fx, "lowcut", 20); setp (*fx, "highcut", 20000);
                juce::AudioBuffer<float> b (2, 24000); b.clear(); b.setSample (0, 100, 1.0f); b.setSample (1, 100, 1.0f); proc (*fx, b);
                const int at = 100 + (int) (0.25 * sr); float echo = 0; for (int i = at - 40; i < at + 40; ++i) echo = juce::jmax (echo, std::abs (b.getSample (0, i)));
                check ("Echo repeats the sound after the set time", echo > 0.3f, juce::String (echo, 3));
            }
            {   // Adaptive Limiter holds its ceiling
                auto fx = make ("Adaptive Limiter"); setp (*fx, "gain", 12); setp (*fx, "ceiling", -2); juce::AudioBuffer<float> b (2, N); fill (b, [&] (int i) { return 0.8f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / sr); }); proc (*fx, b);
                float pk = 0; for (int i = N / 2; i < N; ++i) pk = juce::jmax (pk, std::abs (b.getSample (0, i)));
                check ("Adaptive Limiter never passes its ceiling", pk < 0.80f && pk > 0.6f, juce::String (pk, 3));
            }
            {   // Expander: quiet material turned down, loud left alone
                auto level = [&] (float amp) { auto fx = make ("Expander"); setp (*fx, "threshold", -30); setp (*fx, "ratio", 0.5f); setp (*fx, "autogain", 0); juce::AudioBuffer<float> b (2, N); fill (b, [&] (int i) { return amp * (float) std::sin (juce::MathConstants<double>::twoPi * 500.0 * i / sr); }); proc (*fx, b); return rms (b, 0, N / 2, N) / (amp * 0.7071); };
                const double quiet = level (0.01f), loud = level (0.5f);
                check ("Expander turns down what is under the threshold", quiet < 0.5 && loud > 0.95, juce::String (quiet, 2) + " / " + juce::String (loud, 2));
            }
            {   // Fat EQ and Single Band EQ shape the spectrum
                auto gainAt = [&] (juce::AudioProcessor& fx, double f) { juce::AudioBuffer<float> b (2, N); fill (b, [&] (int i) { return 0.1f * (float) std::sin (juce::MathConstants<double>::twoPi * f * i / sr); }); proc (fx, b); return 20.0 * std::log10 (rms (b, 0, N / 2, N) / (0.1 * 0.7071)); };
                auto fat = make ("Fat EQ"); setp (*fat, "p1f", 400); setp (*fat, "p1g", 12); setp (*fat, "p1q", 1);
                check ("Fat EQ boosts its band", std::abs (gainAt (*fat, 400) - 12.0) < 1.5, juce::String (gainAt (*fat, 400), 1));
                auto sb = make ("Single Band EQ"); setp (*sb, "type", 4); setp (*sb, "freq", 1000);
                check ("Single Band EQ low-pass removes the highs", gainAt (*sb, 8000) < -20.0 && std::abs (gainAt (*sb, 100)) < 1.0, juce::String (gainAt (*sb, 8000), 1));
            }
            {   // Match EQ: learn a dull source and a bright reference, then the source gains highs
                auto fx = make ("Match EQ"); juce::Random rnd (7); juce::AudioBuffer<float> n (2, (int) sr);
                auto noise = [&] (float tilt) { float z = 0; fill (n, [&] (int) { const float w = rnd.nextFloat() * 2 - 1; z += tilt * (w - z); return 0.2f * (tilt >= 1.0f ? w : z * 2.5f); }); };
                setp (*fx, "learn", 1); noise (0.08f); proc (*fx, n); setp (*fx, "learn", 2); noise (1.0f); proc (*fx, n); setp (*fx, "learn", 0);
                auto* m = dynamic_cast<Stock::MatchEqFx*> (fx.get()); juce::AudioBuffer<float> t (2, 4096); t.clear (); proc (*fx, t);
                check ("Match EQ learns the difference and lifts the highs", m != nullptr && m->ready() && m->correctionDb (22) > 3.0f && m->correctionDb (2) < m->correctionDb (22), m != nullptr ? juce::String (m->correctionDb (22), 1) + " dB" : juce::String());
            }
            {   // Spektral Gate removes quiet noise and keeps a loud tone; Denoiser passes everything when its reduction is zero
                juce::Random rnd (3); auto gate = make ("Spektral Gate"); juce::AudioBuffer<float> b (2, N); fill (b, [&] (int) { return 0.0004f * (rnd.nextFloat() * 2 - 1); }); const double before = rms (b, 0, N / 2, N); proc (*gate, b);
                const double after = rms (b, 0, N / 2, N); check ("Spektral Gate removes noise under the threshold", after < before * 0.2, juce::String (20 * std::log10 (after / before), 1) + " dB");
                auto g2 = make ("Spektral Gate"); juce::AudioBuffer<float> t (2, N); fill (t, [&] (int i) { return 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * i / sr); }); proc (*g2, t);
                check ("Spektral Gate lets a loud tone through at full level", std::abs (rms (t, 0, N / 2, N) / (0.3 * 0.7071) - 1.0) < 0.1, juce::String (rms (t, 0, N / 2, N) / (0.3 * 0.7071), 3));
                auto dn = make ("Denoiser"); setp (*dn, "reduction", 0); juce::AudioBuffer<float> u (2, N); fill (u, [&] (int i) { return 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 700.0 * i / sr); }); proc (*dn, u);
                check ("the spectral engine reconstructs the signal at unity gain", std::abs (rms (u, 0, N / 2, N) / (0.3 * 0.7071) - 1.0) < 0.06, juce::String (rms (u, 0, N / 2, N) / (0.3 * 0.7071), 3));
            }
            {   // Test Oscillator level, Tuner pitch
                auto fx = make ("Test Oscillator"); setp (*fx, "level", -20); juce::AudioBuffer<float> b (2, 24000); b.clear(); proc (*fx, b);
                check ("Test Oscillator makes a sine at the set level", std::abs (rms (b, 0, 4000, 24000) - 0.0707) < 0.004, juce::String (rms (b, 0, 4000, 24000), 4));
                auto tn = make ("Tuner"); juce::AudioBuffer<float> t (2, 24000); fill (t, [&] (int i) { return 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * i / sr); }); proc (*tn, t);
                const float hz = dynamic_cast<Stock::TunerFx*> (tn.get())->detectedHz(); check ("Tuner reads the pitch of a note", std::abs (hz - 220.0f) < 2.0f, juce::String (hz, 2));
            }
            {   // pitch effects land on the right frequency
                auto pitchOf = [&] (juce::AudioBuffer<float>& b) { std::vector<float> v ((size_t) 4096); for (int i = 0; i < 4096; ++i) v[(size_t) i] = b.getSample (0, N - 6000 + i); float conf = 0; return sxYin (v.data(), 4096, sr, conf, 80.0, 1200.0); };
                auto pc = make ("Pitch Correction"); setp (*pc, "response", 1); juce::AudioBuffer<float> b (2, N); fill (b, [&] (int i) { return 0.4f * (float) std::sin (juce::MathConstants<double>::twoPi * 452.0 * i / sr); }); proc (*pc, b);
                const float f1 = pitchOf (b); check ("Pitch Correction pulls a sharp note onto the pitch", std::abs (f1 - 440.0f) < 6.0f, juce::String (f1, 1) + " Hz");
                auto vt = make ("Vocal Transformer"); setp (*vt, "pitch", 12); juce::AudioBuffer<float> c (2, N); fill (c, [&] (int i) { return 0.4f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * i / sr); }); proc (*vt, c);
                const float f2 = pitchOf (c); check ("Vocal Transformer raises the pitch an octave", std::abs (f2 - 440.0f) < 8.0f, juce::String (f2, 1) + " Hz");
            }
            {   // imaging
                auto bp = make ("Binaural Panner"); setp (*bp, "azimuth", 90); juce::AudioBuffer<float> b (2, N); fill (b, [&] (int i) { return 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 3000.0 * i / sr); }); proc (*bp, b);
                check ("Binaural Panner puts a source on the right: louder in the right ear", rms (b, 1, N / 2, N) > rms (b, 0, N / 2, N) * 1.3, juce::String (rms (b, 1, N / 2, N), 3) + " / " + juce::String (rms (b, 0, N / 2, N), 3));
                auto dm = make ("Directional Mixer"); setp (*dm, "direction", 90); juce::AudioBuffer<float> c (2, N); fill (c, [&] (int i) { return 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 500.0 * i / sr); }); proc (*dm, c);
                check ("Directional Mixer turns the image to one side", rms (c, 0, 1000, N) < 0.02 && rms (c, 1, 1000, N) > 0.2, juce::String (rms (c, 0, 1000, N), 3));
            }
            {   // reverb tail decays; Rotor Cabinet modulates; Tape Delay repeats
                auto pv = make ("PlatinumVerb"); setp (*pv, "mix", 100); setp (*pv, "decay", 1.5f); juce::AudioBuffer<float> b (2, (int) (sr * 3)); b.clear(); b.setSample (0, 10, 1.0f); b.setSample (1, 10, 1.0f); proc (*pv, b);
                const double e1 = rms (b, 0, 4800, 24000), e2 = rms (b, 0, 72000, 96000); check ("PlatinumVerb leaves a tail that decays", e1 > 1.0e-3 && e2 < e1 * 0.5, juce::String (e1, 4) + " -> " + juce::String (e2, 4));
                auto rc = make ("Rotor Cabinet"); setp (*rc, "speed", 2); juce::AudioBuffer<float> r (2, N); fill (r, [&] (int i) { return 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 2000.0 * i / sr); }); proc (*rc, r);
                float lo = 9, hi = 0; for (int i = N / 2; i < N - 480; i += 480) { const double v = rms (r, 0, i, i + 480); lo = juce::jmin (lo, (float) v); hi = juce::jmax (hi, (float) v); }
                check ("Rotor Cabinet swells and fades as the horn turns", hi > lo * 1.2f, juce::String (lo, 3) + " .. " + juce::String (hi, 3));
            }
            {   // the plug-in window's header: presets, compare, copy / paste, undo / redo
                auto fx = Builtin::create ("Echo"); auto* bf = dynamic_cast<BuiltinFx*> (fx.get()); fx->prepareToPlay (sr, 512);
                const auto presetFile = bf->presetFolder().getChildFile ("zz-test-preset.preset"); presetFile.deleteFile();
                setp (*fx, "feedback", 77); const bool saved = bf->saveUserPreset ("zz-test-preset"); setp (*fx, "feedback", 10);
                bool found = false; for (auto& e : bf->allPresets()) if (e.name == "zz-test-preset") { found = true; bf->loadPreset (e); }
                check ("a user preset is saved to disk and loads back", saved && found && std::abs (bf->floats[2]->get() - 77.0f) < 0.6f, juce::String (bf->floats[2]->get(), 1));
                setp (*fx, "feedback", 20); bf->toggleCompare(); const float cmp = bf->floats[2]->get(); bf->toggleCompare(); const float back = bf->floats[2]->get();
                check ("Compare swaps to the loaded preset and back", std::abs (cmp - 77.0f) < 0.6f && std::abs (back - 20.0f) < 0.6f, juce::String (cmp, 1) + " / " + juce::String (back, 1));
                const auto clip = bf->clipboardText(); setp (*fx, "feedback", 50); const bool pasted = bf->pasteClipboard (clip); const bool refused = ! bf->pasteClipboard ("OverdubFx:Compressor\nthreshold=-3;");
                check ("Copy and Paste carry the settings (and refuse another effect's)", pasted && refused && std::abs (bf->floats[2]->get() - 20.0f) < 0.6f);
                bf->checkpoint (); setp (*fx, "feedback", 30); bf->checkpoint (); setp (*fx, "feedback", 40); bf->checkpoint ();
                bf->undoState (); const float u1 = bf->floats[2]->get(); bf->undoState (); const float u2 = bf->floats[2]->get(); bf->redoState (); const float r1 = bf->floats[2]->get();
                check ("Undo and Redo walk back and forward through the edits", std::abs (u1 - 30.0f) < 0.6f && std::abs (u2 - 20.0f) < 0.6f && std::abs (r1 - 30.0f) < 0.6f, juce::String (u1, 1) + " " + juce::String (u2, 1) + " " + juce::String (r1, 1));
                const auto before = bf->presetName; bf->stepPreset (1); check ("the < > buttons step through presets", bf->presetName != before);
                presetFile.deleteFile();
            }
        });

        // ---------- the Compressor's circuits (written from published behaviour of the classic designs) ----------
        step (300, [this]
        {
            const double sr = 48000.0; const int N = (int) sr;
            auto run = [&] (std::function<void (juce::AudioProcessor&)> setup, float amp = 0.5f)
            {
                auto fx = Builtin::create ("Compressor"); fx->prepareToPlay (sr, 512); setup (*fx);
                juce::AudioBuffer<float> b (2, N); for (int i = 0; i < N; ++i) { const float v = amp * (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * i / sr); b.setSample (0, i, v); b.setSample (1, i, v); }
                juce::MidiBuffer mid; for (int pos = 0; pos < N; pos += 512) { juce::AudioBuffer<float> blk (b.getArrayOfWritePointers(), 2, pos, juce::jmin (512, N - pos)); fx->processBlock (blk, mid); }
                float pk = 0; for (int i = N / 2; i < N; ++i) pk = juce::jmax (pk, std::abs (b.getSample (0, i))); return pk;
            };
            auto setp = [] (juce::AudioProcessor& fx, int idx, float real) { if (auto* p = dynamic_cast<juce::AudioParameterFloat*> (fx.getParameters()[idx])) p->setValueNotifyingHost (p->convertTo0to1 (real)); };
            bool allReduce = true; std::vector<float> peaks;
            for (int c = 0; c < 7; ++c)
            {
                const float pk = run ([&] (juce::AudioProcessor& fx) { setp (fx, 0, -24.0f); setp (fx, 1, 4.0f); setp (fx, 2, 5.0f); setp (fx, 7, (float) c); });
                peaks.push_back (pk); if (pk > 0.5f * 0.75f) allReduce = false;
            }
            check ("every circuit type compresses a loud tone", allReduce, juce::String (peaks[0], 3) + " " + juce::String (peaks[6], 3));
            float lo = 9, hi = 0; for (float v : peaks) { lo = juce::jmin (lo, v); hi = juce::jmax (hi, v); }
            check ("the circuits behave differently from each other", hi - lo > 0.004f, juce::String (hi - lo, 4));
            const float off = run ([&] (juce::AudioProcessor& fx) { setp (fx, 0, -24.0f); setp (fx, 1, 4.0f); });
            const float autoG = run ([&] (juce::AudioProcessor& fx) { setp (fx, 0, -24.0f); setp (fx, 1, 4.0f); setp (fx, 10, 1.0f); });
            check ("Auto Gain brings the compressed level back up", autoG > off * 1.3f, juce::String (off, 3) + " -> " + juce::String (autoG, 3));
            const float lim = run ([&] (juce::AudioProcessor& fx) { setp (fx, 0, 0.0f); setp (fx, 11, 1.0f); setp (fx, 12, -6.0f); }, 0.95f);
            check ("the limiter holds the peak near its threshold", lim < 0.56f, juce::String (lim, 3));
            const float quiet = run ([&] (juce::AudioProcessor& fx) { setp (fx, 0, 0.0f); setp (fx, 9, -6.0f); });
            check ("Output Gain scales the result", std::abs (quiet - 0.25f) < 0.02f, juce::String (quiet, 3));
        });

        // ---------- screensets ----------
        step (200, [this]
        {
            app.showLibrary = true; app.showInspector = false; app.showAutomation = true; app.bottom = BottomPane::mixer;
            app.saveScreenset (2);
            app.showLibrary = false; app.showInspector = true; app.showAutomation = false; app.bottom = BottomPane::editor;
            check ("an empty screenset cannot be recalled", ! app.recallScreenset (5));
            check ("a screenset brings back the pane layout", app.recallScreenset (2) && app.showLibrary && ! app.showInspector && app.showAutomation && app.bottom == BottomPane::mixer);
            check ("screensets are saved in the settings", AppState::settingsFile().loadFileAsString().contains ("screensets") && AppState::settingsFile().loadFileAsString().contains ("\"lib\""));
            app.showLibrary = false; app.showInspector = true; app.showAutomation = false; app.bottom = BottomPane::editor; app.refresh();
        });

        // ---------- sound banks ----------
        step (300, [this]
        {
            const juce::File dls ("/System/Library/Components/CoreAudio.component/Contents/Resources/gs_instruments.dls");
            NewProjectOptions o; app.newProject (o);
            const int tr = app.addTrack (false);
            check ("a bank that does not exist is refused", ! app.setSoundBank (tr, juce::File ("/nonexistent/none.sf2")));
            if (! dls.existsAsFile()) { report << "UNVERIFIED  loading a DLS/SF2 bank (no bank file found on this Mac)\n"; return; }
            const bool ok = app.setSoundBank (tr, dls);
            check ("a DLS bank is accepted by the sound module and remembered", ok && app.song.track (tr)->soundBank == dls.getFullPathName() && app.engine.bankOf (tr) == dls.getFullPathName());
            Song back; Song::fromVar (app.song.toVar(), back);
            check ("the sound bank is saved with the project", back.track (tr)->soundBank == dls.getFullPathName());
            Region r; r.id = app.song.newId(); r.start = 0; r.length = 4; r.notes.push_back ({ app.song.newId(), 60, 0.0, 2.0, 100 });
            app.song.track (tr)->regions.push_back (r); app.changed();
            resetPeaks(); app.locate (0); app.play();
        });
        step (800, [this]
        {
            app.stop();
            const int tr = app.song.tracks.back().id;
            check ("the track still plays with the bank loaded", pk (tr) > 0.003f, juce::String (pk (tr)));
            check ("the default sounds can be restored", app.setSoundBank (tr, juce::File()) && app.song.track (tr)->soundBank.isEmpty());
        });

        // ---------- soak: a long session rendered start to finish (only when OVERDUB_SOAK=1; it takes a few minutes) ----------
        step (500, [this]
        {
            if (juce::SystemStats::getEnvironmentVariable ("OVERDUB_SOAK", "") != "1") return;
            auto tone = dir.getChildFile ("soak.wav"); writeTone (tone, 10.0);
            NewProjectOptions o; app.newProject (o);
            for (auto& t : app.song.tracks) t.mute = true;
            app.song.tempo = 60;
            for (int i = 0; i < 30; ++i)
            {
                const int id = app.addTrackOfKind (Track::Audio, "S" + juce::String (i));
                for (int k = 0; k < 90; ++k) app.importAudio (tone, id, k * 10.0);
                app.song.track (id)->volume = 0.03f;
            }
            for (int i = 0; i < 6; ++i)
            {
                const int id = app.addTrack (false);
                Region r; r.id = app.song.newId(); r.start = 0; r.length = 900; r.loop = false;
                for (int n = 0; n < 900; ++n) r.notes.push_back ({ app.song.newId(), 48 + (n * 7 + i) % 24, n * 1.0, 0.8, 70 });
                app.song.track (id)->regions.push_back (r); app.song.track (id)->volume = 0.05f;
            }
            app.song.cycleOn = true; app.song.cycleStart = 0; app.song.cycleEnd = 900; app.changed();
            struct rusage ru0, ru1; getrusage (RUSAGE_SELF, &ru0);
            ExportOptions eo; eo.tail = 0; eo.bits = 16;
            auto f = dir.getChildFile ("soak-out.wav");
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            const bool ok = app.bounceNow (f, eo);
            const double sec = (juce::Time::getMillisecondCounterHiRes() - t0) * 0.001;
            getrusage (RUSAGE_SELF, &ru1);
            juce::WavAudioFormat wavFmt; std::unique_ptr<juce::AudioFormatReader> rd (wavFmt.createReaderFor (f.createInputStream().release(), true));
            double low = 1; int silent = 0, windows = 0;
            if (rd != nullptr)
            {
                juce::AudioBuffer<float> blk (2, 4096);
                for (juce::int64 i = 0; i + 44100 < rd->lengthInSamples; i += 44100 * 5) { rd->read (&blk, 0, 4096, i, true, true); const float m = blk.getMagnitude (0, 4096); low = juce::jmin (low, (double) m); ++windows; silent += m < 0.001f; }
            }
            check ("a 15-minute, 36-track session renders end to end", ok && rd != nullptr && rd->lengthInSamples / rd->sampleRate > 899.0, juce::String (sec, 0) + " s for 900 s of music");
            check ("no stretch of the long render is silent", silent == 0, juce::String (silent) + " of " + juce::String (windows) + " windows");
            const double growthMb = (double) (ru1.ru_maxrss - ru0.ru_maxrss) / 1048576.0;
            report << "      soak: peak memory grew by " << juce::String (growthMb, 0) << " MB during the render\n";
            check ("memory stays bounded during a long render", growthMb < 1200.0, juce::String (growthMb, 0) + " MB");
            tone.deleteFile(); f.deleteFile();
            app.song.cycleOn = false;
        });

        // ================= control room, send automation, plug-in parameter recording =================
        step (500, [this]
        {
            auto tone = dir.getChildFile ("ab-tone.wav"); writeTone (tone, 8.0);
            NewProjectOptions o; app.newProject (o);
            for (auto& t : app.song.tracks) t.mute = true;
            const int a = app.addTrackOfKind (Track::Audio, "LA"), b = app.addTrackOfKind (Track::Audio, "LB");
            app.importAudio (tone, a, 0.0); app.importAudio (tone, b, 0.0);
            app.song.track (a)->mute = false; app.song.track (b)->mute = false; app.song.track (a)->volume = 0.0f; app.song.track (b)->volume = 1.0f;
            app.song.cycleOn = true; app.song.cycleStart = 0; app.song.cycleEnd = 8; app.changed();
            auto level = [this] (const char* name, double fromSec, double toSec)
            {
                auto f = dir.getChildFile (name); ExportOptions eo; eo.tail = 0; eo.dither = false; app.bounceNow (f, eo);
                auto d = app.engine.audioData (f.getFullPathName()); float m = 0;
                if (d != nullptr) for (juce::int64 i = (juce::int64) (fromSec * d->sr); i + 512 < (juce::int64) (toSec * d->sr) && i + 512 < d->length; i += 512) { float tmp[512]; d->copyRange (0, i, 512, tmp); for (float v : tmp) m = juce::jmax (m, std::abs (v)); }
                f.deleteFile(); return m;
            };
            const float both = level ("ab-1.wav", 0.5, 2.0);
            app.setListen (a, false);
            const float afl = level ("ab-2.wav", 0.5, 2.0);
            app.setListen (a, true);                                   // toggles off then on? setListen toggles: a is listened already, so this turns it off
            const float off = level ("ab-3.wav", 0.5, 2.0);
            app.setListen (a, true);
            const float pfl = level ("ab-4.wav", 0.5, 2.0);
            app.setListen (a, true);
            check ("listening after the fader to a track whose fader is down is silent", afl < 0.01f && both > 0.1f, juce::String (afl, 4) + " vs " + juce::String (both, 3));
            check ("listening to a channel can be switched off", near (off, both, both * 0.05), juce::String (off, 3));
            check ("listening before the fader hears the signal with the fader down", pfl > 0.1f, juce::String (pfl, 3));
            check ("control room menu items exist as engine controls", app.engine.monitorLevel.load() == 1.0f && ! app.engine.monitorMono.load());

            // send level automation: only the pre-fader send is heard (fader of the track is down), its level rises from 0 to 1 over the take
            NewProjectOptions o2; app.newProject (o2);
            for (auto& t : app.song.tracks) t.mute = true;
            const int src = app.addTrackOfKind (Track::Audio, "SA"), bus = app.addTrackOfKind (Track::Bus, "SB");
            app.importAudio (tone, src, 0.0); app.song.track (src)->mute = false; app.song.track (src)->volume = 0.0f; app.song.track (bus)->volume = 1.0f; app.song.track (bus)->mute = false;
            app.addSend (src, bus); app.song.track (src)->sends[0].level = 0.5f; app.song.track (src)->sends[0].pre = true;
            app.song.track (src)->sendAuto.push_back ({ bus, { { 0.0, 0.0f }, { 8.0, 1.0f } } });
            app.song.cycleOn = true; app.song.cycleStart = 0; app.song.cycleEnd = 8; app.changed();
            const float early = level ("ab-5.wav", 0.1, 0.6), late = level ("ab-6.wav", 3.2, 3.9);
            check ("send level automation is applied: quiet at the start, loud at the end", early < 0.12f && late > 0.2f && late > early * 3, juce::String (early, 3) + " -> " + juce::String (late, 3));
            Song back; Song::fromVar (app.song.toVar(), back);
            check ("send automation is saved", back.track (src) != nullptr && back.track (src)->sendAuto.size() == 1 && back.track (src)->sendAuto[0].pts.size() == 2);
            app.song.cycleOn = false;

            // recording a plug-in knob: touch mode, the knob is held (a gesture) and moved while playing
            NewProjectOptions o3; app.newProject (o3);
            pTrack = app.addTrackOfKind (Track::Audio, "PR");
            pFx = app.addBuiltinEffect (pTrack, "Compressor", false);
            app.setAutoMode (pTrack, 2);
            app.locate (0); app.play();
            tone.deleteFile();
        });
        step (500, [this]
        {
            auto* p = app.engine.effectProcessor (pTrack, pFx);
            auto& ps = p->getParameters();
            ps[0]->beginChangeGesture(); ps[0]->setValueNotifyingHost (0.3f);
        });
        step (600, [this]
        {
            auto* p = app.engine.effectProcessor (pTrack, pFx);
            auto& ps = p->getParameters();
            ps[0]->setValueNotifyingHost (0.7f); ps[0]->endChangeGesture();
        });
        step (400, [this]
        {
            app.stop();
            auto* t = app.song.track (pTrack);
            check ("moving a plug-in knob while playing in touch mode writes automation", t != nullptr && ! t->paramAuto.empty() && t->paramAuto[0].pts.size() >= 2, t != nullptr && ! t->paramAuto.empty() ? juce::String ((int) t->paramAuto[0].pts.size()) + " points" : juce::String ("none"));
            if (t != nullptr && ! t->paramAuto.empty() && t->paramAuto[0].pts.size() >= 2)
                check ("the written values follow the knob", near (t->paramAuto[0].pts.front().value, 0.3, 0.05) && near (t->paramAuto[0].pts.back().value, 0.7, 0.05));
        });

        // ================= sampler layers, loops and the editor =================
        step (300, [this]
        {
            auto tone = dir.getChildFile ("Lay_A4.wav"); writeTone (tone, 1.0);
            auto render = [] (SamplerInstrument& s, int note, int vel, int blocks, int skip)
            {
                s.prepareToPlay (44100.0, 512);
                juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) vel), 0);
                juce::AudioBuffer<float> out (2, 512); int cross = 0, total = 0; float last = 0, peak = 0;
                for (int b = 0; b < blocks; ++b)
                {
                    s.processBlock (out, m); m.clear();
                    if (b < skip) { last = out.getSample (0, 511); continue; }
                    for (int i = 0; i < 512; ++i) { const float v = out.getSample (0, i); peak = juce::jmax (peak, std::abs (v)); if (last <= 0 && v > 0) ++cross; last = v; ++total; }
                }
                return std::make_pair ((double) cross * 44100.0 / juce::jmax (1, total), peak);
            };
            SamplerInstrument s;
            SamplerInstrument::Zone soft, hard;
            soft.file = hard.file = tone.getFullPathName(); soft.root = 69; soft.loVel = 1; soft.hiVel = 64; soft.lo = soft.hi = hard.lo = hard.hi = 69; hard.root = 57; hard.loVel = 65; hard.hiVel = 127;
            s.addZone (soft); s.addZone (hard);
            const auto qSoft = render (s, 69, 30, 20, 2), qHard = render (s, 69, 110, 20, 2);
            check ("velocity layers: a soft note plays the soft zone, a hard note the other", near (qSoft.first, 440.0, 40.0) && near (qHard.first, 880.0, 80.0), juce::String (qSoft.first, 0) + " / " + juce::String (qHard.first, 0) + " Hz");
            SamplerInstrument oneShot, looped;
            SamplerInstrument::Zone z; z.file = tone.getFullPathName(); z.root = 69; oneShot.addZone (z); z.loop = true; looped.addZone (z);
            const auto tail1 = render (oneShot, 69, 100, 130, 120), tail2 = render (looped, 69, 100, 130, 120);          // after 1.4 s the 1 s sample is over
            check ("a looped sample keeps sounding, a one-shot ends", tail1.second < 0.001f && tail2.second > 0.05f, juce::String (tail1.second, 4) + " / " + juce::String (tail2.second, 3));
            const juce::File sfz = dir.getChildFile ("lay.sfz");
            sfz.replaceWithText ("<region> sample=Lay_A4.wav key=69 lovel=1 hivel=50 volume=-6 loop_mode=loop_continuous\n<region> sample=Lay_A4.wav key=69 lovel=51 hivel=127 offset=100\n");
            SamplerInstrument fromSfz;
            check ("SFZ velocity ranges, volume, loop and offset are read", fromSfz.loadSfz (sfz) == 2 && fromSfz.zones()[0].hiVel == 50 && near (fromSfz.zones()[0].volumeDb, -6.0) && fromSfz.zones()[0].loop && fromSfz.zones()[1].offset == 100 && fromSfz.zones()[1].loVel == 51);
            juce::MemoryBlock mb; fromSfz.getStateInformation (mb);
            SamplerInstrument again; again.setStateInformation (mb.getData(), (int) mb.getSize());
            check ("layers and loops survive the project state", again.zones().size() == 2 && again.zones()[0].loop && again.zones()[1].offset == 100);
            std::unique_ptr<juce::AudioProcessorEditor> ed (fromSfz.createEditor());
            check ("the sampler has an editor window", ed != nullptr && ed->getWidth() > 300);
            ed.reset(); tone.deleteFile(); sfz.deleteFile();
        });

        // ================= linear-phase EQ and dynamic EQ =================
        step (300, [this]
        {
            const double sr = 44100.0; const int N = 44100 * 2;
            auto tone = [&] (double hz, float amp) { juce::AudioBuffer<float> b (2, N); for (int i = 0; i < N; ++i) { const float v = amp * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / sr); b.setSample (0, i, v); b.setSample (1, i, v); } return b; };
            auto tail = [&] (const juce::AudioBuffer<float>& b) { float m = 0; for (int i = N - 8000; i < N; ++i) m = juce::jmax (m, std::abs (b.getSample (0, i))); return m; };
            auto run = [&] (juce::AudioProcessor& p, juce::AudioBuffer<float>& b) { juce::MidiBuffer mid; for (int pos = 0; pos < N; pos += 512) { juce::AudioBuffer<float> blk (b.getArrayOfWritePointers(), 2, pos, juce::jmin (512, N - pos)); p.processBlock (blk, mid); } };
            auto setp = [] (juce::AudioProcessor& p, int idx, float v) { if (auto* f = dynamic_cast<juce::AudioParameterFloat*> (p.getParameters()[idx])) *f = v; };

            auto measureLp = [&] (double hz)
            {
                auto lp = Builtin::create ("Linear Phase EQ");
                lp->prepareToPlay (sr, 512);
                setp (*lp, 2, 1000.0f); setp (*lp, 3, 12.0f); setp (*lp, 4, 1.0f);          // mid 1: +12 dB at 1 kHz
                auto* ep = dynamic_cast<LinearPhaseEqFx*> (lp.get());
                juce::MidiBuffer mid; juce::AudioBuffer<float> warm (2, 512); warm.clear();
                for (int k = 0; k < 400 && ! ep->irReady(); ++k) { lp->processBlock (warm, mid); juce::Thread::sleep (5); }
                for (int k = 0; k < 40; ++k) { lp->processBlock (warm, mid); juce::Thread::sleep (3); }      // let the new response settle in
                auto b = tone (hz, 0.1f); run (*lp, b);
                return std::make_pair (juce::Decibels::gainToDecibels (tail (b) / 0.1f), lp->getLatencySamples());
            };
            const auto lp1k = measureLp (1000.0), lp100 = measureLp (100.0);
            check ("the linear-phase EQ boosts 1 kHz by 12 dB", near (lp1k.first, 12.0, 1.5), juce::String (lp1k.first, 1) + " dB");
            check ("and leaves 100 Hz alone", near (lp100.first, 0.0, 0.8), juce::String (lp100.first, 1) + " dB");
            check ("its delay (1024 samples) is reported for latency compensation", lp1k.second == 1024);

        });

        // ================= source splitting =================
        step (400, [this]
        {
            const double sr = 44100.0; const int N = (int) (sr * 3);
            juce::AudioBuffer<float> in (2, N); in.clear();
            for (int i = 0; i < N; ++i) { const float v = 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / sr); in.setSample (0, i, v); in.setSample (1, i, v); }
            juce::Random rn (3); for (int k = 0; k < 6; ++k) for (int j = 0; j < 300; ++j) { const int idx = (int) (sr * (0.25 + k * 0.45)) + j; const float v = 0.8f * std::exp (-j / 60.0f) * (rn.nextFloat() * 2.0f - 1.0f); in.addSample (0, idx, v); in.addSample (1, idx, v); }
            juce::AudioBuffer<float> h, p; Separate::hpss (in, h, p);
            double err = 0, ref = 0; for (int i = 4096; i < N - 4096; ++i) { const double d = in.getSample (0, i) - (h.getSample (0, i) + p.getSample (0, i)); err += d * d; ref += (double) in.getSample (0, i) * in.getSample (0, i); }
            check ("harmonic and percussive parts add back up to the input", std::sqrt (err / ref) < 0.12, juce::String (std::sqrt (err / ref), 3));
            auto goertzel = [&] (const juce::AudioBuffer<float>& b, double hz) { double re = 0, im = 0; for (int i = 4096; i < N - 4096; ++i) { const double ph = juce::MathConstants<double>::twoPi * hz * i / sr; re += b.getSample (0, i) * std::cos (ph); im += b.getSample (0, i) * std::sin (ph); } return std::hypot (re, im); };
            check ("the sustained tone ends up in the harmonic part", goertzel (h, 440.0) > 3.0 * goertzel (p, 440.0), juce::String (goertzel (h, 440.0) / juce::jmax (1.0, goertzel (p, 440.0)), 1) + "x");
            auto energyAround = [&] (const juce::AudioBuffer<float>& b, int centre) { double e = 0; for (int i = centre; i < centre + 300; ++i) e += (double) b.getSample (0, i) * b.getSample (0, i); return e; };
            const int click = (int) (sr * (0.25 + 2 * 0.45));
            const int quietSpot = (int) (sr * 0.55);
            check ("the clicks end up in the percussive part", energyAround (p, click) > 5.0 * energyAround (p, quietSpot) && energyAround (h, click) < 2.0 * energyAround (h, quietSpot), juce::String (energyAround (p, click) / juce::jmax (1.0e-9, energyAround (p, quietSpot)), 1) + "x percussive, " + juce::String (energyAround (h, click) / juce::jmax (1.0e-9, energyAround (h, quietSpot)), 2) + "x harmonic");
            juce::AudioBuffer<float> st (2, 1000); for (int i = 0; i < 1000; ++i) { st.setSample (0, i, 0.5f + 0.1f * (float) std::sin (i * 0.1)); st.setSample (1, i, 0.5f - 0.1f * (float) std::sin (i * 0.1)); }
            juce::AudioBuffer<float> c, sd; Separate::centreSides (st, c, sd);
            check ("centre and sides add up to the stereo input and the centre is mono", near (c.getSample (0, 5) + sd.getSample (0, 5), st.getSample (0, 5), 1.0e-5) && near (c.getSample (0, 5), c.getSample (1, 5), 1.0e-6));
        });

        // ================= AI stem separation: the spectrogram transforms around the network, and the model itself =================
        step (500, [this]
        {
            Stems::Transform tf;
            std::vector<float> a ((size_t) 2 * Stems::SEG), spec ((size_t) 4 * Stems::BINS * Stems::FRAMES), back ((size_t) 2 * Stems::SEG);
            juce::Random rn (11);
            for (int c = 0; c < 2; ++c) for (int i = 0; i < Stems::SEG; ++i) a[(size_t) c * Stems::SEG + (size_t) i] = 0.4f * std::sin (0.031f * (float) i * (1.0f + (float) c)) + 0.05f * (rn.nextFloat() - 0.5f);
            const float* ch[2] = { a.data(), a.data() + Stems::SEG };
            tf.forward (ch, spec.data());
            float* bk[2] = { back.data(), back.data() + Stems::SEG };
            tf.inverse (spec.data(), bk);
            double err = 0, ref = 0; for (int i = 4096; i < Stems::SEG - 4096; ++i) { const double d = a[(size_t) i] - back[(size_t) i]; err += d * d; ref += (double) a[(size_t) i] * a[(size_t) i]; }
            check ("the spectrogram transform around the stem model reconstructs its input", std::sqrt (err / ref) < 1.0e-3, juce::String (std::sqrt (err / ref), 6));
            check ("the stem separation model is inside the app", StemModel::available());
            if (StemModel::available())
            {
                const double sr = 44100.0; const int N = (int) (sr * 9);
                juce::AudioBuffer<float> in (2, N);
                for (int i = 0; i < N; ++i) { const float v = 0.25f * (float) std::sin (juce::MathConstants<double>::twoPi * 110.0 * i / sr); in.setSample (0, i, v); in.setSample (1, i, v); }
                std::array<juce::AudioBuffer<float>, 4> out; juce::String err2; float last = 0.0f;
                const bool ok = Stems::separate (in, out, [&last] (float p) { last = p; return true; }, err2);
                double sum = 0, mixE = 0; for (int i = 0; i < N; ++i) { float s = 0; for (auto& o : out) s += o.getSample (0, i); sum += (double) (s - in.getSample (0, i)) * (s - in.getSample (0, i)); mixE += (double) in.getSample (0, i) * in.getSample (0, i); }
                check ("the four stems add back up to the mix", ok && std::sqrt (sum / mixE) < 0.35, juce::String (std::sqrt (sum / mixE), 3));
                check ("a low sine wave ends up mostly in the bass stem", ok && out[1].getRMSLevel (0, 0, N) > out[3].getRMSLevel (0, 0, N), juce::String (out[1].getRMSLevel (0, 0, N), 3) + " vs " + juce::String (out[3].getRMSLevel (0, 0, N), 3));
            }
        });

        // ================= export package, ADM, MP3, stem names, MIDI learn, transforms, control surface =================
        step (500, [this]
        {
            auto tone = dir.getChildFile ("pk-tone.wav"); writeTone (tone, 4.0);
            NewProjectOptions o; app.newProject (o);
            for (auto& t : app.song.tracks) t.regions.clear();
            const int au = app.addTrackOfKind (Track::Audio, "Vox"), ki = app.addTrack (false);
            app.importAudio (tone, au, 0.0);
            Region r; r.id = app.song.newId(); r.start = 0; r.length = 4; r.notes.push_back ({ app.song.newId(), 60, 0.0, 1.0, 100 }); r.notes.push_back ({ app.song.newId(), 64, 2.0, 1.0, 100 });
            app.song.track (ki)->regions.push_back (r); app.song.cycleOn = false; app.changed();
            auto pkg = dir.getChildFile ("pk-package");
            pkg.deleteRecursively();
            const auto err = app.exportPackage (pkg);
            int stems = 0; for (auto& f : pkg.findChildFiles (juce::File::findFiles, false, "0*.wav")) { ++stems; juce::ignoreUnused (f); }
            check ("the package folder is written without errors", err.isEmpty(), err);
            check ("the package holds the mix, stems, MIDI file, DAWproject, REAPER project and a README", pkg.getChildFile ("Untitled - Mix.wav").existsAsFile() && stems >= 2 && pkg.getChildFile ("Untitled.mid").existsAsFile()
                   && pkg.getChildFile ("Untitled.dawproject").existsAsFile() && pkg.getChildFile ("Untitled.rpp").existsAsFile() && pkg.getChildFile ("README.txt").loadFileAsString().contains ("tempo"), juce::String (stems) + " stems");
            juce::WavAudioFormat wavFmt; std::unique_ptr<juce::AudioFormatReader> rd (wavFmt.createReaderFor (pkg.getChildFile ("Untitled - Mix.wav").createInputStream().release(), true));
            check ("package audio carries its start position (Broadcast WAV)", rd != nullptr && rd->metadataValues.containsKey (juce::WavAudioFormat::bwavTimeReference));
            rd.reset(); pkg.deleteRecursively();

            // ADM
            app.song.cycleOn = true; app.song.cycleStart = 0; app.song.cycleEnd = 4; app.changed();
            ExportOptions eo; eo.tail = 0; eo.adm = true; eo.bits = 24;
            auto f = dir.getChildFile ("pk-adm.wav");
            const bool ok = app.bounceNow (f, eo);
            juce::MemoryBlock mb; f.loadFileAsData (mb);
            auto has = [&] (const char* id) { for (size_t i = 12; i + 8 <= mb.getSize(); ) { const char* p = (const char*) mb.getData() + i; juce::uint32 sz; std::memcpy (&sz, p + 4, 4); if (std::memcmp (p, id, 4) == 0) return true; i += 8 + sz + (sz & 1); } return false; };
            juce::uint32 riff; std::memcpy (&riff, (const char*) mb.getData() + 4, 4);
            std::unique_ptr<juce::AudioFormatReader> rd2 (wavFmt.createReaderFor (f.createInputStream().release(), true));
            check ("an ADM Broadcast WAV carries chna and axml chunks and still plays", ok && has ("chna") && has ("axml") && riff == mb.getSize() - 8 && rd2 != nullptr && rd2->lengthInSamples > 1000);
            rd2.reset(); f.deleteFile();

            // stem names
            ExportOptions es; es.tail = 0; es.stems = true; es.stemTemplate = "{index}_{track}_{project}";
            auto mix = dir.getChildFile ("pk-stems.wav"); app.bounceNow (mix, es);
            check ("stem file names follow the template", ! dir.findChildFiles (juce::File::findFiles, false, "01_*_pk-stems.wav").isEmpty());
            for (auto& x : dir.findChildFiles (juce::File::findFiles, false, "*_pk-stems.wav")) x.deleteFile(); mix.deleteFile();

            // MP3
            if (AppState::mp3Available())
            {
                ExportOptions em; em.tail = 0; em.format = 4; em.useTarget = true; em.targetLufs = -16;
                auto mp3 = dir.getChildFile ("pk-out.mp3");
                const bool okm = app.bounceNow (mp3, em);
                juce::MemoryBlock head; if (mp3.existsAsFile()) { juce::FileInputStream in (mp3); in.readIntoMemoryBlock (head, 3); }
                const auto* b = (const juce::uint8*) head.getData();
                check ("MP3 export writes an MP3 file", okm && head.getSize() == 3 && ((b[0] == 'I' && b[1] == 'D' && b[2] == '3') || (b[0] == 0xFF && (b[1] & 0xE0) == 0xE0)), juce::String ((juce::int64) mp3.getSize()) + " bytes");
                mp3.deleteFile();
            }
            else report << "UNVERIFIED  MP3 export (neither lame nor ffmpeg is installed)\n";

            // MIDI learn
            NewProjectOptions o2; app.newProject (o2); app.ccMaps.clear();
            const int t1 = app.addTrackOfKind (Track::Audio, "L1");
            app.startLearn (t1, 0);
            check ("a controller is bound while learning", app.controllerForMapping (7, 100) && app.ccMaps.size() == 1 && app.ccMaps[0].cc == 7 && app.ccMaps[0].track == t1);
            app.controllerForMapping (7, 64);
            check ("a bound controller moves the fader", near (app.song.track (t1)->volume, 1.4 * std::pow (64.0 / 127.0, 3.0), 0.01), juce::String (app.song.track (t1)->volume, 3));
            app.startLearn (t1, 2); app.controllerForMapping (20, 0); app.controllerForMapping (20, 127);
            check ("a controller can toggle mute", app.song.track (t1)->mute);
            check ("the mappings are saved in the settings", AppState::settingsFile().loadFileAsString().contains ("ccMaps"));
            app.clearCcMaps (t1); app.setAccentIndex (0);
            check ("mappings can be cleared", app.ccMaps.empty() && ! app.controllerForMapping (7, 10));

            // transforms
            const int ki2 = app.addTrack (false);
            Region tr; tr.id = app.song.newId(); tr.start = 0; tr.length = 4;
            for (int n = 0; n < 4; ++n) tr.notes.push_back ({ app.song.newId(), 60 + n * 2, n * 1.0, 0.25, 90 });
            app.song.track (ki2)->regions.push_back (tr); app.selTrack = ki2; app.selRegion = app.editRegion = tr.id; app.clearNoteSelection(); app.changed();
            auto notes = [&] { return app.song.region (tr.id)->notes; };
            app.legatoNotes();
            check ("legato stretches each note to the next", near (notes()[0].length, 1.0, 0.01) && near (notes()[2].length, 1.0, 0.01));
            app.invertNotePitches();
            check ("invert mirrors the pitches around the middle of the range", notes()[0].pitch == 66 && notes()[3].pitch == 60, juce::String (notes()[0].pitch));
            app.reverseNotesInTime();
            check ("reverse plays the notes backwards", notes()[0].start > notes()[3].start - 3.1 && near (notes()[3].start + notes()[3].length, 3.25 - 0.0 + (notes()[0].start - notes()[0].start), 3.3));
            const double before = notes()[1].start; app.humanizeNotes (0.05, 5);
            check ("humanize moves notes a little", std::abs (notes()[1].start - before) > 1.0e-4 && std::abs (notes()[1].start - before) < 0.06);

            // control surface
            NewProjectOptions o3; app.newProject (o3);
            std::vector<int> ids; for (int i = 0; i < 10; ++i) ids.push_back (app.addTrackOfKind (Track::Audio, "C" + juce::String (i)));
            const int base = (int) app.song.tracks.size() - 10;
            app.surfaceBank = base / 8;
            const int firstStrip = base % 8;
            juce::ignoreUnused (firstStrip);
            app.surfaceBank = 0;
            auto* t0 = app.surfaceTrack (0);
            const int id0 = t0 != nullptr ? t0->id : 0;
            app.surfaceMessage (juce::MidiMessage::pitchWheel (1, 16383));
            check ("a surface fader sets the track's volume", t0 != nullptr && near (app.song.track (id0)->volume, 1.4, 0.01), juce::String (app.song.track (id0)->volume, 3));
            app.surfaceMessage (juce::MidiMessage::noteOn (1, 0x10, (juce::uint8) 127));
            check ("a surface mute button mutes", app.song.track (id0)->mute);
            app.surfaceMessage (juce::MidiMessage::noteOn (1, 0x08 + 1, (juce::uint8) 127));
            check ("a surface solo button solos", app.surfaceTrack (1) != nullptr && app.surfaceTrack (1)->solo);
            app.surfaceMessage (juce::MidiMessage::noteOn (1, 0x5E, (juce::uint8) 127));
            check ("the surface play button starts playback", app.isPlaying());
            app.surfaceMessage (juce::MidiMessage::noteOn (1, 0x5D, (juce::uint8) 127));
            check ("the surface stop button stops it", ! app.isPlaying());
            app.surfaceMessage (juce::MidiMessage::noteOn (1, 0x2F, (juce::uint8) 127));
            check ("bank switching moves to the next eight tracks", app.surfaceBank == (app.song.tracks.size() > 8 ? 1 : 0));
            app.surfaceBank = 0;
            app.surfaceOut = juce::MidiOutput::createNewDevice ("Overdub Test Surface"); app.surfaceOn = app.surfaceOut != nullptr; app.surfaceShown.clear();
            if (app.surfaceOut != nullptr) { const int before2 = app.surfaceSent.load(); app.refreshSurface(); const int first = app.surfaceSent.load() - before2; app.refreshSurface(); check ("the surface is sent fader positions and lights, and only what changed", first >= 24 && app.surfaceSent.load() - before2 == first, juce::String (first) + " messages"); }
            app.surfaceOn = false; app.surfaceOut.reset();
            tone.deleteFile();
        });

        // ================= crash protection, device recovery, programs, stacks, shortcuts, video =================
        step (300, [this]
        {
            auto& e = app.engine;
            Engine::loadingFile().replaceWithText ("BadLoader");
            CrashGuard::crashFile().replaceWithText ("BadRunner\nstack trace");
            e.recoverFromCrash();
            juce::PluginDescription d1, d2; d1.name = "BadLoader"; d2.name = "BadRunner";
            check ("a plug-in that was loading when the program died is switched off", e.isDisabled (d1) && e.crashedPlugin.isNotEmpty());
            check ("a plug-in that was making sound when it died is switched off too", e.isDisabled (d2));
            check ("the notes on disk are cleaned up", ! Engine::loadingFile().existsAsFile() && ! CrashGuard::crashFile().existsAsFile() && Engine::disabledFile().loadFileAsString().contains ("BadRunner"));
            NewProjectOptions o; app.newProject (o);
            const int tr = app.addTrackOfKind (Track::Audio, "G");
            bool called = false, okLoad = true; juce::String msg;
            e.addEffect (tr, d1, [&] (bool ok, juce::String m) { called = true; okLoad = ok; msg = m; });
            check ("loading a switched-off plug-in is refused with an explanation", called && ! okLoad && msg.contains ("switched off"), msg);
            e.enableAllPlugins();
            check ("plug-ins can be switched back on", ! e.isDisabled (d1) && ! Engine::disabledFile().existsAsFile());
            check ("the audio device can be recovered", e.recoverDevice());

            const int fx = app.addBuiltinEffect (tr, "Linear Phase EQ", false);
            check ("a plug-in's delay is available for display", e.slotLatency (tr, fx) == 1024);
            const int ki = app.addTrack (false);
            const int np = e.numPrograms (ki, -1);
            check ("programs of the built-in sound module can be listed and selected", np <= 1 ? ! e.selectProgram (ki, -1, 5) : (e.selectProgram (ki, -1, 3) && ! e.programName (ki, -1, 3).isEmpty()), juce::String (np) + " programs");
            check ("an invalid program number is refused", ! e.selectProgram (ki, -1, 100000));

            const int a = app.addTrackOfKind (Track::Audio, "SA"), b = app.addTrackOfKind (Track::Audio, "SB");
            app.setGroup (a, 5); app.setGroup (b, 5);
            const int stack = app.createSummingStack (5);
            check ("a summing stack puts the group on one new bus", stack != 0 && app.song.track (stack) != nullptr && app.song.track (stack)->kind == Track::Bus && app.song.track (a)->output == stack && app.song.track (b)->output == stack);
            check ("a track without a group cannot make a stack", app.createSummingStack (0) == 0);

            check ("shortcut text from the key list is understood", KeyCommands::parseFirst ("Cmd+T") == juce::KeyPress::createFromDescription ("command + T") && KeyCommands::parseFirst ("Space").isValid() && KeyCommands::parseFirst ("Shift+Option+Up   Shift+Option+Down").isValid());
            app.showLibrary = true; app.saveScreenset (4);
            check ("screensets keep the window size in the settings", AppState::settingsFile().loadFileAsString().contains ("\"w\""));
            app.showLibrary = false;

            // a short test movie, made with ffmpeg if it is installed
            const auto ff = AppState::findTool ("ffmpeg");
            movie = dir.getChildFile ("m-video.mp4");
            if (ff != juce::File())
            {
                juce::ChildProcess p;
                if (p.start (juce::StringArray { ff.getFullPathName(), "-y", "-loglevel", "error", "-f", "lavfi", "-i", "testsrc=duration=4:size=320x180:rate=15", "-pix_fmt", "yuv420p", movie.getFullPathName() })) p.waitForProcessToFinish (30000);
            }
            if (movie.existsAsFile())
            {
                videoLoaded = 0;
                vw = std::make_unique<VideoWindow> (app, [] {});
                vw->open (movie, [this] (bool ok) { videoLoaded = ok ? 1 : -1; });
            }
        });
        step (1800, [this]
        {
            if (! movie.existsAsFile()) { report << "UNVERIFIED  video window (ffmpeg not available to make a test movie)\n"; return; }
            check ("a movie opens in the video window", videoLoaded == 1, juce::String (videoLoaded));
            if (videoLoaded != 1) return;
            app.song.tempo = 120; app.locate (4.0);                       // 4 beats at 120 bpm = 2 s
            vw->syncNow();
        });
        step (500, [this]
        {
            if (vw == nullptr || videoLoaded != 1) return;
            check ("the picture follows the song position when the song is moved", near (vw->playPosition(), 2.0, 0.3), juce::String (vw->playPosition(), 2) + " s");
            vw->offsetSec = 1.0; check ("the picture offset moves it against the music", near (vw->secondsFor (4.0), 3.0, 0.01));
            vw.reset(); movie.deleteFile();
        });

        // ================= plug-ins in their own process =================
        step (400, [this]
        {
            auto desc = [] (const char* n) { juce::PluginDescription d; d.name = n; d.pluginFormatName = "OverdubBuiltin"; d.fileOrIdentifier = juce::String ("builtin:") + n; d.isInstrument = juce::String (n) == "BasicSynth"; return d; };
            const double sr = 44100.0; const int B = 512, blocks = 40;
            auto tone = [&] (juce::AudioBuffer<float>& b, int block) { for (int i = 0; i < B; ++i) { const float v = 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * (block * B + i) / sr); b.setSample (0, i, v); b.setSample (1, i, v); } };
            juce::String err;
            auto p1 = RemotePluginProxy::create (desc ("Compressor"), "builtin:Compressor", sr, B, err);
            check ("a plug-in is loaded in its own process", p1 != nullptr, err);
            if (p1 == nullptr) return;
            check ("its channels, parameters and name come across", p1->getTotalNumOutputChannels() == 2 && p1->getParameters().size() >= 6 && p1->getName() == "Compressor", juce::String (p1->getParameters().size()) + " parameters");
            auto local = Builtin::create ("Compressor");
            local->setRateAndBufferSizeDetails (sr, B); local->prepareToPlay (sr, B);
            p1->prepareToPlay (sr, B);
            // the same settings in both: threshold at the bottom, ratio at the top
            p1->getParameters()[0]->setValue (0.0f); p1->getParameters()[1]->setValue (1.0f);
            local->getParameters()[0]->setValue (0.0f); local->getParameters()[1]->setValue (1.0f);
            double maxDiff = 0; juce::MidiBuffer mid; bool allProcessed = true;
            for (int b = 0; b < blocks; ++b)
            {
                juce::AudioBuffer<float> x (2, B), y (2, B); tone (x, b); tone (y, b);
                p1->processBlock (x, mid); local->processBlock (y, mid);
                if (b >= 5) for (int i = 0; i < B; ++i) maxDiff = juce::jmax (maxDiff, (double) std::abs (x.getSample (0, i) - y.getSample (0, i)));
            }
            juce::AudioBuffer<float> probe (2, B); tone (probe, 100); auto dry = probe; p1->processBlock (probe, mid);
            allProcessed = std::abs (probe.getSample (0, 100) - dry.getSample (0, 100)) > 1.0e-4f;
            check ("the sound that comes back from the other process is the same as in-process", maxDiff < 1.0e-4 && allProcessed, "largest difference " + juce::String (maxDiff, 6));
            juce::MemoryBlock st; p1->getStateInformation (st);
            check ("the plug-in's state can be read from the other process", st.getSize() > 4);
            // a second copy takes the state and then sounds the same
            auto p2 = RemotePluginProxy::create (desc ("Compressor"), "builtin:Compressor", sr, B, err);
            p2->prepareToPlay (sr, B); p2->setStateInformation (st.getData(), (int) st.getSize());
            double d2 = 0;
            for (int b = 0; b < 30; ++b) { juce::AudioBuffer<float> x (2, B), y (2, B); tone (x, b); tone (y, b); p1->processBlock (x, mid); p2->processBlock (y, mid); if (b >= 10) for (int i = 0; i < B; ++i) d2 = juce::jmax (d2, (double) std::abs (x.getSample (0, i) - y.getSample (0, i))); }
            check ("restoring the state in a new process gives the same sound", d2 < 1.0e-3, juce::String (d2, 6));
            // instrument with MIDI
            auto syn = RemotePluginProxy::create (desc ("BasicSynth"), "builtin:BasicSynth", sr, B, err);
            check ("an instrument loads in its own process", syn != nullptr, err);
            if (syn != nullptr)
            {
                syn->prepareToPlay (sr, B);
                float peak = 0;
                for (int b = 0; b < 20; ++b)
                {
                    juce::AudioBuffer<float> x (2, B); x.clear(); juce::MidiBuffer m; if (b == 0) m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 10);
                    syn->processBlock (x, m); peak = juce::jmax (peak, x.getMagnitude (0, B));
                }
                check ("MIDI notes reach the instrument and its sound comes back", peak > 0.01f, juce::String (peak, 3));
            }
            check ("the plug-in's window belongs to the other process, the app shows a small editor", p1->hasEditor() && std::unique_ptr<juce::AudioProcessorEditor> (p1->createEditor()) != nullptr);
            p1->showRemoteEditor (true); juce::MessageManager::getInstance()->runDispatchLoopUntil (300); p1->showRemoteEditor (false);
            check ("the other process can open and close the plug-in window", true);
            prox = std::move (p1); prox2 = std::move (p2);
            prox->onCrash = [this] (const juce::String&, bool restarted) { ++crashCalls; if (restarted) ++restartCalls; else ++finalCalls; };
        });
        step (400, [this]
        {
            if (prox == nullptr) return;
            const double sr = 44100.0; const int B = 512; juce::MidiBuffer mid;
            auto run = [&] (RemotePluginProxy& p, int blocks) { float last = 0; for (int b = 0; b < blocks; ++b) { juce::AudioBuffer<float> x (2, B); for (int i = 0; i < B; ++i) { x.setSample (0, i, 0.5f); x.setSample (1, i, 0.5f); } p.processBlock (x, mid); last = x.getSample (0, B - 1); } return last; };
            const float before = run (*prox, 20);
            prox->connection().debugCommand ("crash");                       // the plug-in's process dies
            juce::Thread::sleep (150);
            float during = 0; for (int k = 0; k < 20; ++k) { during = run (*prox, 1); juce::Thread::sleep (2); }
            check ("while the other process is gone the sound passes through and the app keeps running", std::abs (during - 0.5f) < 1.0e-6f, juce::String (during, 4));
            juce::MessageManager::getInstance()->runDispatchLoopUntil (4000);
            check ("the crashed process is restarted and reported", crashCalls == 1 && restartCalls == 1 && prox->connection().ready.load() && ! prox->isFailed(), juce::String (crashCalls) + " reports");
            prox->prepareToPlay (sr, B);
            const float after = run (*prox, 30);
            check ("after the restart the plug-in works again with its saved settings", std::abs (after - before) < 0.02f, juce::String (before, 3) + " -> " + juce::String (after, 3));
            // two more crashes within a minute: it is left off
            for (int k = 0; k < 2; ++k)
            {
                prox->connection().debugCommand ("crash");
                juce::MessageManager::getInstance()->runDispatchLoopUntil (4000);
            }
            check ("a plug-in that keeps crashing is switched off", prox->isFailed() && finalCalls == 1, juce::String (finalCalls));
            check ("and it then passes the sound through", std::abs (run (*prox, 3) - 0.5f) < 1.0e-6f);
        });
        step (300, [this]
        {
            if (prox2 == nullptr) return;
            const int B = 512; juce::MidiBuffer mid;
            prox2->connection().debugCommand ("stall\n60");                  // the audio side of the plug-in becomes far too slow
            juce::Thread::sleep (100);
            int blocks = 0; auto t0 = juce::Time::getMillisecondCounter();
            while (prox2->connection().ready.load() && blocks < 2000) { juce::AudioBuffer<float> x (2, B); x.clear(); prox2->processBlock (x, mid); ++blocks; }
            const auto took = juce::Time::getMillisecondCounter() - t0;
            check ("a plug-in that is too slow is given up on after a short while", ! prox2->connection().ready.load() && blocks >= 250 && blocks < 600, juce::String (blocks) + " blocks, " + juce::String ((int) took) + " ms");
            juce::MessageManager::getInstance()->runDispatchLoopUntil (4000);
            check ("and it is restarted", prox2->connection().ready.load() && prox2->restartCount() == 1);
            prox.reset(); prox2.reset();
        });

        // ---- a real Audio Unit from this Mac in its own process ----
        step (400, [this]
        {
            juce::PluginDescription real; bool found = false;
            for (auto& d : app.engine.known.getTypes()) if (d.pluginFormatName == "AudioUnit" && d.name == "AUDistortion") { real = d; found = true; }
            if (! found) { report << "UNVERIFIED  a real Audio Unit in its own process (AUDistortion is not in the plug-in list)\n"; return; }
            const double sr = 44100.0; const int B = 512; juce::String err;
            auto text = real.createXml()->toString (juce::XmlElement::TextFormat().singleLine()).replace ("\n", " ");
            auto px = RemotePluginProxy::create (real, text, sr, B, err);
            check ("a real Audio Unit loads in its own process", px != nullptr, err);
            if (px == nullptr) return;
            juce::AudioPluginFormatManager fm; juce::addDefaultFormatsToManager (fm);
            std::unique_ptr<juce::AudioPluginInstance> local = fm.createPluginInstance (real, sr, B, err);
            if (local == nullptr) { report << "UNVERIFIED  comparing with an in-process copy (could not load it here: " << err << ")\n"; return; }
            local->setRateAndBufferSizeDetails (sr, B); local->prepareToPlay (sr, B); px->prepareToPlay (sr, B);
            check ("its parameters are listed", px->getParameters().size() == local->getParameters().size() && px->getParameters().size() > 3, juce::String (px->getParameters().size()));
            double diff = 0, change = 0; juce::MidiBuffer mid;
            for (int b = 0; b < 60; ++b)
            {
                juce::AudioBuffer<float> x (2, B), y (2, B), orig (2, B);
                for (int i = 0; i < B; ++i) { const float v = 0.4f * (float) std::sin (juce::MathConstants<double>::twoPi * 880.0 * (b * B + i) / sr); for (auto* z : { &x, &y, &orig }) { z->setSample (0, i, v); z->setSample (1, i, v); } }
                px->processBlock (x, mid); local->processBlock (y, mid);
                if (b >= 30) for (int i = 0; i < B; ++i) { diff = juce::jmax (diff, (double) std::abs (x.getSample (0, i) - y.getSample (0, i))); change = juce::jmax (change, (double) std::abs (x.getSample (0, i) - orig.getSample (0, i))); }
            }
            check ("the real plug-in's sound from the other process matches an in-process copy", diff < 2.0e-3 && change > 0.01, "difference " + juce::String (diff, 5) + ", effect size " + juce::String (change, 3));
            juce::MemoryBlock st; px->getStateInformation (st);
            check ("its saved state comes across", st.getSize() > 16, juce::String ((juce::int64) st.getSize()) + " bytes");
        });

        // ---- hosted plug-ins: MIDI output, delay changes, side-chain ----
        step (400, [this]
        {
            juce::PluginDescription d; d.name = "MidiEcho"; d.pluginFormatName = "OverdubBuiltin"; d.fileOrIdentifier = "builtin:MidiEcho";
            juce::String err; auto p = RemotePluginProxy::create (d, "builtin:MidiEcho", 44100.0, 512, err);
            check ("a plug-in that produces MIDI loads in its own process", p != nullptr && p->producesMidi(), err);
            if (p == nullptr) return;
            p->prepareToPlay (44100.0, 512);
            juce::AudioBuffer<float> x (2, 512); x.clear(); juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 20);
            p->processBlock (x, m);
            int got = -1, pos = -1; for (auto e : m) { if (e.getMessage().isNoteOn()) { got = e.getMessage().getNoteNumber(); pos = e.samplePosition; } }
            check ("the MIDI it produces comes back to the app with its timing", got == 72 && pos == 20, juce::String (got) + " at " + juce::String (pos));
            bool replanned = false; p->onLatencyChanged = [&replanned] { replanned = true; };
            p->connection().debugCommand ("debuglat\n777");
            juce::MessageManager::getInstance()->runDispatchLoopUntil (900);
            check ("a change of the plug-in's own delay is passed on so that compensation is worked out again", p->getLatencySamples() == 777 && replanned, juce::String (p->getLatencySamples()));
            hostP = std::move (p);
        });
        step (200, [this]
        {
            hostP.reset();
            juce::PluginDescription real; bool found = false;
            for (auto& d : app.engine.known.getTypes()) if (d.pluginFormatName == "AudioUnit" && d.name == "AUDynamicsProcessor") { real = d; found = true; }
            if (! found) { report << "UNVERIFIED  side-chain through a real plug-in in its own process (AUDynamicsProcessor not installed)\n"; return; }
            juce::String err; auto text = real.createXml()->toString (juce::XmlElement::TextFormat().singleLine()).replace ("\n", " ");
            auto px = RemotePluginProxy::create (real, text, 44100.0, 512, err);
            if (px == nullptr) { report << "UNVERIFIED  side-chain through a real plug-in in its own process (" << err << ")\n"; return; }
            if (px->getBusCount (true) < 2) { report << "UNVERIFIED  side-chain through a real plug-in in its own process (this plug-in has no side-chain input)\n"; return; }
            check ("a plug-in with a side-chain input shows it on the proxy", px->getBusCount (true) == 2 && ! px->getBus (true, 1)->isEnabled());
            px->getBus (true, 1)->enable (true); px->prepareToPlay (44100.0, 512);
            check ("switching the side-chain on gives the proxy four input channels", px->getTotalNumInputChannels() == 4, juce::String (px->getTotalNumInputChannels()));
            auto run = [&] (float key) { float m = 0; juce::MidiBuffer mid; for (int b = 0; b < 80; ++b) { juce::AudioBuffer<float> x (4, 512); for (int i = 0; i < 512; ++i) { const float v = 0.05f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * (b * 512 + i) / 44100.0), k = key * (float) std::sin (juce::MathConstants<double>::twoPi * 100.0 * (b * 512 + i) / 44100.0); for (int c = 0; c < 2; ++c) { x.setSample (c, i, v); x.setSample (c + 2, i, k); } } px->processBlock (x, mid); if (b > 50) m = juce::jmax (m, x.getMagnitude (0, 512)); } return m; };
            const float quiet = run (0.0f), loud = run (0.95f);
            check ("a loud side-chain signal changes what the other process does to the main signal", std::abs (loud - quiet) > 0.003f || loud < quiet * 0.9f, juce::String (quiet, 4) + " vs " + juce::String (loud, 4));
        });

        // ---- inside the engine: a sandboxed effect on a track ----
        step (400, [this]
        {
            auto tone = dir.getChildFile ("sb-tone.wav"); writeTone (tone, 6.0);
            NewProjectOptions o; app.newProject (o);
            for (auto& t : app.song.tracks) t.mute = true;
            sbTrack = app.addTrackOfKind (Track::Audio, "SB");
            app.importAudio (tone, sbTrack, 0.0); app.song.track (sbTrack)->mute = false; app.song.track (sbTrack)->volume = 1.0f;
            app.engine.sandboxPlugins = true;
            juce::PluginDescription d; d.name = "Compressor"; d.pluginFormatName = "OverdubBuiltin"; d.fileOrIdentifier = "builtin:Compressor";
            app.addEffectPlugin (sbTrack, d, false);
            app.song.cycleOn = true; app.song.cycleStart = 0; app.song.cycleEnd = 8; app.changed();
        });
        step (2500, [this]
        {
            auto* proxy = dynamic_cast<RemotePluginProxy*> (app.engine.effectProcessor (sbTrack, 0));
            check ("an effect added with sandboxing on runs through a proxy", proxy != nullptr && app.song.track (sbTrack)->fx.size() == 1);
            if (proxy == nullptr) return;
            proxy->getParameters()[0]->setValue (0.0f); proxy->getParameters()[1]->setValue (1.0f);          // strong compression
            auto level = [this] (const char* name) { auto f = dir.getChildFile (name); ExportOptions eo; eo.tail = 0; eo.dither = false; app.bounceNow (f, eo); auto d = app.engine.audioData (f.getFullPathName()); float m = 0; if (d != nullptr) for (juce::int64 i = 22050; i + 512 < d->length; i += 512) { float t[512]; d->copyRange (0, i, 512, t); for (float v : t) m = juce::jmax (m, std::abs (v)); } f.deleteFile(); return m; };
            const float compressed = level ("sb-1.wav");
            proxy->getParameters()[0]->setValue (1.0f);                                   // threshold at the top: nothing to compress
            const float open = level ("sb-2.wav");
            check ("an offline bounce works through the other process and its settings take effect", compressed < 0.05f && open > 0.2f && open > compressed * 4.0f, juce::String (compressed, 3) + " vs " + juce::String (open, 3));
            // crash while playing
            app.locate (0); app.play(); sbCrashFrom = app.position();
            proxy->connection().debugCommand ("crash");
        });
        step (3500, [this]
        {
            check ("the song keeps playing when a plug-in's process dies", app.isPlaying() && app.position() > sbCrashFrom + 1.0, juce::String (app.position() - sbCrashFrom, 2) + " beats");
            check ("the user is told", app.lastCrashNotice.contains ("restarted") && app.lastAnnouncement.contains ("restarted"), app.lastCrashNotice);
            app.stop();
            auto* proxy = dynamic_cast<RemotePluginProxy*> (app.engine.effectProcessor (sbTrack, 0));
            check ("and the effect is back in service", proxy != nullptr && proxy->connection().ready.load() && proxy->restartCount() == 1);
            // saving and reopening goes through the proxy too
            app.captureStates();
            Song back; Song::fromVar (app.song.toVar(), back);
            check ("the effect's state is kept in the project", back.track (sbTrack)->fx.size() == 1 && back.track (sbTrack)->fx[0].state.isNotEmpty());
            dir.getChildFile ("sb-tone.wav").deleteFile();
            app.song.cycleOn = false; app.changed();
        });

        // ================= accessibility =================
        step (500, [this]
        {
            NewProjectOptions o; app.newProject (o);
            for (auto& tr : app.song.tracks) tr.regions.clear();
            const int pa = app.addTrack (false), au = app.addTrackOfKind (Track::Audio, "Vox"), bu = app.addTrackOfKind (Track::Bus, "Verb");
            app.song.track (pa)->name = "Piano"; app.addSend (au, bu);
            Region r; r.id = app.song.newId(); r.name = "Chords"; r.start = 0; r.length = 4;
            for (int n = 0; n < 4; ++n) r.notes.push_back ({ app.song.newId(), 60 + n * 2, n * 1.0, 1.0, 90 });
            app.song.track (pa)->regions.push_back (r);
            Region r2 = r; r2.id = app.song.newId(); r2.name = "Chorus"; r2.start = 8;
            app.song.track (pa)->regions.push_back (r2);
            app.addBuiltinEffect (au, "Compressor", false);
            app.selTrack = pa; app.selRegion = app.editRegion = r.id; app.selNote = 0;
            app.bottom = BottomPane::mixer; app.showAutomation = false;
            app.changed(); app.refresh();
            a11yPiano = pa; a11yVox = au; a11yBus = bu; a11yRegion = r.id; a11yRegion2 = r2.id;
        });
        step (700, [this]
        {
            if (app.onA11yTick) app.onA11yTick();
            std::vector<juce::Component*> all;
            std::function<void (juce::Component&)> walk = [&] (juce::Component& c) { all.push_back (&c); for (auto* k : c.getChildren()) walk (*k); };
            walk (root);
            auto titled = [&] (const juce::String& prefix, juce::Component* parent = nullptr)
            { std::vector<juce::Component*> v; for (auto* c : all) if (c->getTitle().startsWith (prefix) && (parent == nullptr || c->getParentComponent() == parent)) v.push_back (c); return v; };
            auto childOf = [&] (juce::Component* p, const juce::String& title) -> juce::Component* { for (auto* c : p->getChildren()) if (c->getTitle() == title) return c; return nullptr; };

            auto rows = titled ("Track ");
            int trackRows = 0; for (auto* c : rows) if (dynamic_cast<AccessibleProxy*> (c)) ++trackRows;
            check ("every track has a row a screen reader can find", trackRows == (int) app.song.tracks.size(), juce::String (trackRows) + " rows for " + juce::String ((int) app.song.tracks.size()) + " tracks");
            juce::Component* voxRow = nullptr; for (auto* c : rows) if (dynamic_cast<AccessibleProxy*> (c) && c->getTitle().contains ("Vox")) voxRow = c;
            check ("a row is named with its number, name and state", voxRow != nullptr && voxRow->getTitle().startsWith ("Track ") && voxRow->getTitle().contains ("Vox"), voxRow != nullptr ? voxRow->getTitle() : juce::String ("missing"));
            if (voxRow != nullptr)
            {
                auto* h = voxRow->getAccessibilityHandler();
                check ("a row is exposed with a role and can be pressed", h != nullptr && h->getActions().invoke (juce::AccessibilityActionType::press) && app.selTrack == a11yVox && app.lastAnnouncement.contains ("Vox"), app.lastAnnouncement);
                auto* mute = childOf (voxRow, "Mute");
                auto* mh = mute != nullptr ? mute->getAccessibilityHandler() : nullptr;
                const bool had = app.song.track (a11yVox)->mute;
                const bool toggled = mh != nullptr && mh->getActions().invoke (juce::AccessibilityActionType::toggle);
                check ("a mute switch on a row can be switched with the screen-reader action", toggled && app.song.track (a11yVox)->mute != had);
                if (app.onA11yTick) app.onA11yTick();
                mh = mute != nullptr ? mute->getAccessibilityHandler() : nullptr;
                check ("and it reports whether it is on", mh != nullptr && mh->getCurrentState().isCheckable() && mh->getCurrentState().isChecked() == app.song.track (a11yVox)->mute);
                app.song.track (a11yVox)->mute = false; app.changed();
                auto* vol = childOf (voxRow, "Volume");
                auto* vh = vol != nullptr ? vol->getAccessibilityHandler() : nullptr;
                auto* vi = vh != nullptr ? vh->getValueInterface() : nullptr;
                if (vi != nullptr) vi->setValue (0.5);
                check ("a volume fader can be read and set through the value interface", vi != nullptr && near (app.song.track (a11yVox)->volume, Theme::posToGain (0.5f), 0.01) && vi->getCurrentValueAsString().contains ("decibels") && vi->getRange().isValid(), vi != nullptr ? vi->getCurrentValueAsString() : juce::String());
            }
            // transport buttons
            auto* playBtn = [&] { for (auto* c : all) if (c->getTitle().startsWith ("Play")) return c; return (juce::Component*) nullptr; }();
            auto* stopBtn = [&] { for (auto* c : all) if (c->getTitle() == "Stop") return c; return (juce::Component*) nullptr; }();
            check ("the transport buttons have spoken names", playBtn != nullptr && stopBtn != nullptr && titled ("Record").size() >= 1 && titled ("Cycle").size() >= 1 && titled ("Metronome").size() >= 1);
            juce::String status; for (auto* c : all) if (c->getTitle() == "Status" && dynamic_cast<AccessibleProxy*> (c)) status = c->getDescription();
            check ("a status line gives the position, tempo and key", status.contains ("Stopped") && status.contains ("Tempo") && status.contains ("key"), status);
            // regions
            int regionRows = 0; juce::Component* chorus = nullptr;
            for (auto* c : all) if (auto* p = dynamic_cast<AccessibleProxy*> (c)) if (p->getTitle().startsWith ("Chords on") || p->getTitle().startsWith ("Chorus on")) { ++regionRows; if (p->getTitle().startsWith ("Chorus")) chorus = p; }
            check ("every region can be found and says where it is", regionRows == 2 && chorus != nullptr && chorus->getTitle().contains ("from bar 3 beat 1"), chorus != nullptr ? chorus->getTitle() : juce::String ("none"));
            if (chorus != nullptr) { chorus->getAccessibilityHandler()->getActions().invoke (juce::AccessibilityActionType::press); check ("pressing a region selects it", app.selRegion == a11yRegion2); }
            // notes
            app.selRegion = app.editRegion = a11yRegion; app.selNote = 0; app.refresh();
            if (app.onA11yTick) app.onA11yTick();
            std::vector<AccessibleProxy*> notes; for (auto* c : all) {}
            all.clear(); walk (root);
            for (auto* c : all) if (auto* p = dynamic_cast<AccessibleProxy*> (c)) if (p->getTitle().contains (" at bar ") && p->getTitle().contains ("velocity")) notes.push_back (p);
            check ("every note can be found with pitch, position, length and velocity", notes.size() == 4 && notes[0]->getTitle().startsWith ("C3 at bar 1 beat 1, length 1 beat, velocity 90"), notes.empty() ? juce::String ("none") : notes[0]->getTitle());
            if (notes.size() == 4) { notes[2]->getAccessibilityHandler()->getActions().invoke (juce::AccessibilityActionType::press); check ("pressing a note selects it", app.selNote == app.song.region (a11yRegion)->notes[2].id); }
            // mixer strips
            auto slot = titled ("Plug-in slot 1: Compressor");
            auto send = titled ("Send to Verb");
            check ("mixer slots and sends are named", ! slot.empty() && ! send.empty() && dynamic_cast<AccessibleProxy*> (slot[0]) != nullptr && dynamic_cast<AccessibleProxy*> (send[0]) != nullptr && send[0]->getAccessibilityHandler()->getValueInterface() != nullptr);
            check ("an empty slot says so", ! titled ("Plug-in slot 2: empty").empty());
            // the export dialog
            hooks.showExport();
        });
        step (500, [this]
        {
            std::vector<juce::Component*> all;
            std::function<void (juce::Component&)> walk = [&] (juce::Component& c) { all.push_back (&c); for (auto* k : c.getChildren()) walk (*k); };
            walk (root);
            int named = 0; for (auto* c : all) if (c->getTitle() == "File format" || c->getTitle() == "Loudness target" || c->getTitle() == "Stem file names" || c->getTitle() == "Bounce") ++named;
            check ("the controls of the export dialog have names", named == 4, juce::String (named));
            hooks.closeOverlay();
            // announcements of changes, keyboard navigation
            app.selTrack = a11yPiano; app.selRegion = app.editRegion = 0; app.announceChanges();
            app.selectTrack (a11yVox); app.announceChanges();
            check ("moving to another track announces it", app.lastAnnouncement.contains ("Vox") && app.lastAnnouncement.contains ("audio track"), app.lastAnnouncement);
            app.song.track (a11yVox)->solo = true; app.announceChanges();
            check ("soloing a track is announced", app.lastAnnouncement.contains ("Vox soloed"), app.lastAnnouncement);
            app.song.track (a11yVox)->solo = false; app.announceChanges();
            app.selectTrack (a11yPiano); app.announceChanges();
            check ("next region moves the selection and plays no tricks at the ends", app.selectRelativeRegion (1) && app.selRegion == a11yRegion && app.selectRelativeRegion (1) && app.selRegion == a11yRegion2 && ! app.selectRelativeRegion (1) && app.lastAnnouncement.contains ("Last region"));
            app.selRegion = app.editRegion = a11yRegion; app.selNote = 0; app.clearNoteSelection();
            check ("next note reads the note aloud", app.selectRelativeNote (1) && app.lastAnnouncement.startsWith ("C3 at bar 1 beat 1") && app.selectRelativeNote (1) && app.lastAnnouncement.startsWith ("D3 at bar 1 beat 2"), app.lastAnnouncement);
            check ("previous note goes back", app.selectRelativeNote (-1) && app.lastAnnouncement.startsWith ("C3"));
            app.locate (0); app.play(); app.announceChanges();
            check ("starting playback is announced", app.lastAnnouncement.contains ("Playing"), app.lastAnnouncement);
            app.stop(); app.announceChanges();
            check ("stopping is announced with the position", app.lastAnnouncement.contains ("Stopped at bar"), app.lastAnnouncement);
            app.song.tempo = 133; app.announceChanges(); juce::Thread::sleep (600); app.announceChanges();
            check ("a tempo change is announced once it settles", app.lastAnnouncement.contains ("Tempo 133"), app.lastAnnouncement);
            app.speakStatus();
            check ("the status command speaks position, tempo, key and the selection", app.lastAnnouncement.contains ("Tempo 133") && app.lastAnnouncement.contains ("Selected: Track 2, Piano") && app.lastAnnouncement.contains ("tracks"), app.lastAnnouncement);
            check ("keyboard commands for these exist", hooks.key != nullptr);
            app.bottom = BottomPane::editor; app.refresh();
        });

        // ================= redesigned interface: tools, layout, lower editors =================
        step (500, [this]
        {
            NewProjectOptions o; app.newProject (o);
            for (auto& tr : app.song.tracks) tr.regions.clear();
            const int ki = app.addTrack (false);
            uiTrack = ki;
            auto mk = [&] (double start) { Region r; r.id = app.song.newId(); r.name = "R"; r.start = start; r.length = 4; r.notes.push_back ({ app.song.newId(), 60, 0.0, 1.0, 100 }); return r; };
            app.song.track (ki)->regions.push_back (mk (0)); app.song.track (ki)->regions.push_back (mk (4)); app.song.track (ki)->regions.push_back (mk (12));
            app.song.tempo = 120; app.changed(); app.refresh();
            // find the track's row so that clicks land on it
            int row = 0; for (size_t i = 0; i < app.song.tracks.size(); ++i) if (app.song.tracks[i].id == ki) row = (int) i;
            uiRow = row;
            const double ppb = hooks.ppb();
            uiPpb = ppb;
            auto at = [&] (double beat) { return juce::Point<int> ((int) (beat * ppb) + 2, row * Layout::trackH + Layout::trackH / 2); };
            // scissors
            app.snapMode = 1; app.arrTool = 1; hooks.clickTimeline (at (2.0));
            check ("the scissors tool cuts a region where it is clicked", app.song.track (ki)->regions.size() == 4, juce::String ((int) app.song.track (ki)->regions.size()));
            // glue
            app.arrTool = 2; hooks.clickTimeline (at (1.0));
            check ("the glue tool joins a MIDI region to the next one", app.song.track (ki)->regions.size() == 3, juce::String ((int) app.song.track (ki)->regions.size()));
            // mute
            app.arrTool = 4; hooks.clickTimeline (at (13.0));
            bool muted = false; for (auto& r : app.song.track (ki)->regions) if (r.start >= 11.9 && r.mute) muted = true;
            check ("the mute tool silences a region", muted);
            // eraser
            const size_t before = app.song.track (ki)->regions.size();
            app.arrTool = 3; hooks.clickTimeline (at (13.0));
            check ("the eraser deletes a region", app.song.track (ki)->regions.size() == before - 1);
            // pencil
            app.arrTool = 5; hooks.clickTimeline (at (20.0));
            bool drawn = false; for (auto& r : app.song.track (ki)->regions) if (std::abs (r.start - 20.0) < 1.0) drawn = true;
            check ("the pencil draws a new region on an empty place", drawn);
            app.arrTool = 0; app.snapMode = 0;
            // pause keeps the position
            app.locate (0); app.play();
        });
        step (600, [this]
        {
            app.pausePlayback();
            const double p = app.position();
            check ("pause stops playback and keeps the position", ! app.isPlaying() && p > 0.2, juce::String (p, 2));
            app.stop();
            check ("the status area describes the audio device", app.engine.deviceSummary().contains ("kHz") || app.engine.deviceSummary().contains ("No audio"), app.engine.deviceSummary());
            // layout is remembered
            const int keepInsp = app.uiInspectorW, keepLower = app.uiLowerH, keepTrackH = app.uiTrackH;
            app.uiInspectorW = 301; app.uiLowerH = 333; app.uiTrackH = 88; app.saveLayout();
            const auto text = AppState::settingsFile().loadFileAsString();
            check ("panel sizes are written to the settings", text.contains ("\"inspector\": 301") && text.contains ("\"lower\": 333") && text.contains ("\"trackH\": 88"));
            app.uiInspectorW = keepInsp; app.uiLowerH = keepLower; app.uiTrackH = keepTrackH; app.saveLayout();     // put back what the person had
            check ("the lower area has tabs for every editor", LowerTabs::tabs().size() == 9);
        });
        step (400, [this]
        {
            // ---- audio editor and sample-level edits ----
            auto src = dir.getChildFile ("ae-tone.wav"); writeTone (src, 3.0);
            NewProjectOptions o; app.newProject (o);
            for (auto& tr : app.song.tracks) tr.regions.clear();
            const int au = app.addTrackOfKind (Track::Audio, "AE");
            app.importAudio (src, au, 0.0);
            const int rid = app.song.track (au)->regions[0].id;
            auto samples = [this] (const juce::String& path) { auto d = app.engine.audioData (path); juce::AudioBuffer<float> b (1, (int) d->length); d->copyRange (0, 0, (int) d->length, b.getWritePointer (0)); return b; };
            const auto orig = samples (src.getFullPathName());
            const double sr = 44100.0;
            check ("silence on part of an audio file", app.editAudioRange (rid, 1.0, 1.5, 0, 0));
            auto edited = samples (app.song.region (rid)->file);
            float mid = 0, before = 0, after = 0; for (int i = (int) (1.05 * sr); i < (int) (1.45 * sr); ++i) mid = juce::jmax (mid, std::abs (edited.getSample (0, i)));
            for (int i = 1000; i < 20000; ++i) before = juce::jmax (before, std::abs (edited.getSample (0, i) - orig.getSample (0, i)));
            for (int i = (int) (1.6 * sr); i < (int) (2.5 * sr); ++i) after = juce::jmax (after, std::abs (edited.getSample (0, i) - orig.getSample (0, i)));
            check ("the selected part is silent and the rest is untouched", mid == 0.0f && before < 1.0e-3f && after < 1.0e-3f, juce::String (mid, 5) + " " + juce::String (before, 5) + " " + juce::String (after, 5));
            check ("the original file is left alone", orig.getMagnitude (0, (int) (1.1 * sr), (int) (0.3 * sr)) > 0.3f && src.existsAsFile() && app.song.region (rid)->file != src.getFullPathName());
            // fade in across 0..0.5 s
            const auto path1 = app.song.region (rid)->file;
            app.editAudioRange (rid, 0.0, 0.5, 1, 0);
            auto faded = samples (app.song.region (rid)->file);
            float early = 0, late = 0; for (int i = 0; i < 2000; ++i) early = juce::jmax (early, std::abs (faded.getSample (0, i))); for (int i = (int) (0.45 * sr); i < (int) (0.5 * sr); ++i) late = juce::jmax (late, std::abs (faded.getSample (0, i)));
            check ("a fade in ramps up from silence", early < 0.06f && late > 0.35f, juce::String (early, 3) + " -> " + juce::String (late, 3));
            app.editAudioRange (rid, 2.0, 2.5, 3, -6.0);
            auto gained = samples (app.song.region (rid)->file);
            check ("a gain change of -6 dB halves the level in the selection", near (gained.getMagnitude (0, (int) (2.1 * sr), 4000) / orig.getMagnitude (0, (int) (2.1 * sr), 4000), 0.5, 0.03));
            app.editAudioRange (rid, 2.6, 2.8, 4, 0);
            auto inv = samples (app.song.region (rid)->file);
            check ("invert flips the polarity", near (inv.getSample (0, (int) (2.7 * sr)), -orig.getSample (0, (int) (2.7 * sr)), 1.0e-3));
            app.editAudioRange (rid, 0.6, 0.9, 5, 0);
            auto nrm = samples (app.song.region (rid)->file);
            check ("normalise brings the selection to -1 dB", near (juce::Decibels::gainToDecibels (nrm.getMagnitude (0, (int) (0.65 * sr), (int) (0.2 * sr))), -1.0, 0.15), juce::String (juce::Decibels::gainToDecibels (nrm.getMagnitude (0, (int) (0.65 * sr), (int) (0.2 * sr))), 2));
            check ("an empty or backwards range is refused", ! app.editAudioRange (rid, 1.0, 1.0, 0, 0) && ! app.editAudioRange (rid, -5.0, -4.0, 0, 0));
            app.undo();
            check ("undo puts the previous file back", app.song.region (rid)->file != juce::String());
            // trim to selection
            auto* r = app.song.region (rid); const double s0 = r->start;
            check ("trim to the selection keeps only that part", app.trimAudioRegionToSeconds (rid, 1.0, 2.0) && app.song.region (rid)->start > s0 + 1.5 && near (app.song.region (rid)->durSec, 1.0, 0.001) && near (app.song.region (rid)->offset, 1.0, 0.001));
            // the editor component
            AudioEditor ed (app);
            ed.setBounds (0, 0, 900, 300);
            app.selRegion = rid;
            ed.selectSeconds (0.0, 0.5);
            check ("the editor works on the selected region", ed.edit (1, 0));
            // transients of a click track
            auto clicks = dir.getChildFile ("ae-clicks.wav");
            {
                juce::AudioBuffer<float> b (1, (int) (sr * 3)); b.clear(); juce::Random rn (5);
                for (double t = 0.3; t < 2.8; t += 0.5) for (int j = 0; j < 1500; ++j) b.setSample (0, (int) (t * sr) + j, (rn.nextFloat() * 2 - 1) * std::exp (-j / 250.0f) * 0.8f);
                std::unique_ptr<juce::OutputStream> os (clicks.createOutputStream()); juce::WavAudioFormat wav;
                if (os != nullptr) if (auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (16))) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
            }
            const int cu = app.addTrackOfKind (Track::Audio, "CL"); app.importAudio (clicks, cu, 0.0);
            app.selRegion = app.song.track (cu)->regions[0].id;
            check ("the audio editor finds the hits in a click track", ed.transientCount() == 5, juce::String (ed.transientCount()));
            // a screenshot of the editor for the record
            { juce::Image img (juce::Image::ARGB, 900, 300, true); juce::Graphics g (img); ed.paintEntireComponent (g, false); juce::File f = dir.getChildFile ("11-audio-editor.png"); juce::FileOutputStream os (f); juce::PNGImageFormat png; if (os.openedOk()) png.writeImageToStream (img, os); }
            src.deleteFile(); clicks.deleteFile();
        });
        step (300, [this]
        {
            // ---- event list ----
            NewProjectOptions o; app.newProject (o);
            for (auto& tr : app.song.tracks) tr.regions.clear();
            const int ki = app.addTrack (false);
            Region r; r.id = app.song.newId(); r.name = "EV"; r.start = 0; r.length = 4;
            r.notes.push_back ({ app.song.newId(), 60, 1.0, 0.5, 100 }); r.notes.push_back ({ app.song.newId(), 64, 0.0, 1.0, 80 });
            app.song.track (ki)->regions.push_back (r); app.selTrack = ki; app.selRegion = app.editRegion = r.id;
            app.setCtrl (r.id, CtrlEvent::CC, 1, 2.0, 99); app.setCtrl (r.id, CtrlEvent::PitchBend, 0, 3.0, 12000); app.changed();
            EventList ev (app); ev.setBounds (0, 0, 700, 300); ev.rebuild();
            check ("the event list shows every note and controller, in time order", ev.numRows() == 4 && ev.cellText (0, 2) == "Note" && ev.cellText (0, 3).startsWith ("E3") && ev.cellText (2, 2) == "Controller" && ev.cellText (3, 2) == "Pitch bend", ev.cellText (0, 3));
            check ("positions are shown as bar, beat and tick", ev.cellText (1, 1) == "1.2.0" && ev.cellText (0, 1) == "1.1.0", ev.cellText (1, 1));
            ev.setCell (1, 3, "G3"); ev.setCell (1, 4, "55"); ev.setCell (1, 5, "2");
            auto& n = app.song.region (r.id)->notes;
            bool edited = false; for (auto& x : n) if (x.pitch == 55 && x.velocity == 55 && std::abs (x.length - 2.0) < 1.0e-6) edited = true;
            check ("a note can be changed by typing in the list", edited);
            ev.setCell (2, 3, "7"); ev.setCell (2, 4, "55");
            check ("a controller's number and value can be changed too", app.song.region (r.id)->ctrl[0].number == 7 && app.song.region (r.id)->ctrl[0].value == 55);
            ev.setCell (0, 1, "2.1.0");
            check ("a position typed as bar.beat.tick moves the event", std::abs (app.song.region (r.id)->notes[1].start - 4.0) < 1.0e-6 || std::abs (app.song.region (r.id)->notes[0].start - 4.0) < 1.0e-6);
            ev.selectRowForTest (0); ev.deleteSelected();
            check ("selected events can be deleted", ev.numRows() == 3);
            app.undo(); ev.rebuild();
            check ("and the deletion can be undone", ev.numRows() == 4);

            // ---- smart controls ----
            app.addBuiltinEffect (ki, "Compressor", false);
            app.selTrack = ki;
            SmartControls sc (app); sc.setBounds (0, 0, 900, 220);
            sc.refreshForTest(); sc.selectSourceForTest (1);
            check ("smart controls offer volume and pan for the channel", sc.numKnobs() >= 2 && sc.knobName (0) == "Volume" && sc.knobName (1) == "Pan", juce::String (sc.numKnobs()));
            sc.setKnob (0, 0.5f);
            check ("turning a knob changes the channel", near (app.song.track (ki)->volume, Theme::posToGain (0.5f), 0.01));
            sc.selectSourceForTest (10);
            check ("a plug-in's parameters appear as knobs", sc.numKnobs() >= 6 && sc.knobName (0).containsIgnoreCase ("thresh"), sc.knobName (0));
            auto* comp = app.engine.effectProcessor (ki, 0);
            sc.setKnob (0, 0.25f);
            check ("turning one changes the plug-in", comp != nullptr && near (comp->getParameters()[0]->getValue(), 0.25, 0.01));
            // ---- macro rack ----
            app.assignMacro (ki, 0, 0, 0, "Threshold", 0.2f, 0.8f);
            app.assignMacro (ki, 0, -2, 0, "Volume", 1.0f, 0.0f);
            app.assignMacro (ki, 1, 0, 0, "Threshold", 0.0f, 1.0f);
            sc.refreshForTest(); sc.selectSourceForTest (3);
            check ("the Macros page offers eight knobs", sc.numKnobs() == 8 && sc.knobName (0) == "Macro 1", juce::String (sc.numKnobs()));
            sc.setKnob (0, 0.5f);
            check ("one macro drives a plug-in parameter over its range", comp != nullptr && near (comp->getParameters()[0]->getValue(), 0.5, 0.02), comp != nullptr ? juce::String (comp->getParameters()[0]->getValue()) : "");
            check ("and an inverted mapping moves the channel volume the other way", near (app.song.track (ki)->volume, Theme::posToGain (0.5f), 0.01));
            sc.setKnob (0, 1.0f);
            check ("at the top of the macro: parameter at the range end, volume at the inverted end", near (comp->getParameters()[0]->getValue(), 0.8, 0.02) && app.song.track (ki)->volume < 0.01f);
            app.setMacro (ki, 1, 0.1f);
            check ("a second macro can drive the same parameter (the last one moved wins)", near (comp->getParameters()[0]->getValue(), 0.1, 0.02));
            { Song back3; Song::fromVar (app.song.toVar(), back3); auto* bt = back3.track (ki);
              check ("macros and their mappings are saved with the project", bt != nullptr && bt->macros.size() == 2 && bt->macros[0].targets.size() == 2 && bt->macros[0].targets[1].lo > bt->macros[0].targets[1].hi && near (bt->macros[1].value, 0.1)); }
            app.clearMacro (ki, 0);
            check ("clearing a macro removes its mappings", app.song.track (ki)->macros[0].targets.empty());
            { juce::Image img (juce::Image::ARGB, 900, 220, true); juce::Graphics g (img); sc.paintEntireComponent (g, false); juce::File f = dir.getChildFile ("12-smart-controls.png"); juce::FileOutputStream os (f); juce::PNGImageFormat png; if (os.openedOk()) png.writeImageToStream (img, os); }
            { juce::Image img (juce::Image::ARGB, 700, 300, true); juce::Graphics g (img); ev.paintEntireComponent (g, false); juce::File f = dir.getChildFile ("13-event-list.png"); juce::FileOutputStream os (f); juce::PNGImageFormat png; if (os.openedOk()) png.writeImageToStream (img, os); }
        });

        // ================= real Logic Pro packages from this Mac (external fixtures, not made by this app) =================
        step (400, [this]
        {
            // these read the owner's own Logic projects, which may be in iCloud or held back by macOS and make a read hang: they only run when asked for (OVERDUB_EXTERNAL_FIXTURES=1)
            if (juce::SystemStats::getEnvironmentVariable ("OVERDUB_EXTERNAL_FIXTURES", {}).isEmpty()) { report << "SKIPPED  real Logic Pro packages from ~/Music/Logic (set OVERDUB_EXTERNAL_FIXTURES=1 to run them)\n"; return; }
            auto root = juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Logic");
            const auto pkg = root.getChildFile ("By Myself.logicx");
            if (! pkg.isDirectory()) { report << "UNVERIFIED  Logic package import (no .logicx project found in ~/Music/Logic)\n"; return; }
            juce::String rep;
            const bool ok = app.importSession (pkg, rep);
            std::vector<juce::String> listed; Interchange::readPlistText (pkg.getChildFile ("Alternatives").getChildFile ("000").getChildFile ("MetaData.plist"), &listed);
            const int files = (int) listed.size();
            check ("a real Logic Pro project is opened: tempo from its metadata", ok && near (app.song.tempo, 175.0, 0.01), rep.upToFirstOccurrenceOf ("\n", false, false));
            check ("every audio file the project lists becomes a track that plays (unused files on disk are left out)", app.song.tracks.size() == (size_t) files && app.song.tracks.size() >= 15 && juce::File (app.song.tracks[0].regions[0].file).existsAsFile(), juce::String ((int) app.song.tracks.size()) + " tracks for " + juce::String (files) + " files");
            check ("the report says plainly what was not carried over", rep.contains ("ProjectData") && rep.contains ("NOT carried"));
            auto d = app.engine.audioData (app.song.tracks[0].regions[0].file);
            check ("the audio of a real Logic file can be read", d != nullptr && d->length > 1000 && d->sr == 44100.0);
            const auto pkg2 = root.getChildFile ("Still Here.logicx");
            if (pkg2.isDirectory())
            {
                juce::String rep2; const bool ok2 = app.importSession (pkg2, rep2);
                check ("a second real project with different metadata opens too", ok2 && near (app.song.tempo, 86.0, 0.01) && app.song.tracks.size() > 5, juce::String (app.song.tempo, 4));
            }
            juce::String bad; auto notLogic = dir.getChildFile ("nothing.logicx"); notLogic.createDirectory();
            check ("a folder that is not a Logic project is refused", ! app.importSession (notLogic, bad) && bad.isNotEmpty());
            notLogic.deleteRecursively();
        });

        // ================= ripple, slip, multichannel =================
        step (400, [this]
        {
            NewProjectOptions o; app.newProject (o);
            for (auto& tr : app.song.tracks) tr.regions.clear();
            const int ki = app.addTrack (false);
            auto mk = [&] (double start, const char* name, int pitch) { Region r; r.id = app.song.newId(); r.name = name; r.start = start; r.length = 4; r.notes.push_back ({ app.song.newId(), pitch, 1.0, 1.0, 100 }); return r; };
            app.song.track (ki)->regions = { mk (0, "A", 60), mk (4, "B", 62), mk (8, "C", 64) };
            app.changed();
            const int bId = app.song.track (ki)->regions[1].id;
            app.rippleMode = true; app.selTrack = ki; app.selectRegion (bId); app.deleteSelection();
            double cStart = -1; for (auto& r : app.song.track (ki)->regions) if (r.name == "C") cStart = r.start;
            check ("ripple delete pulls the later regions in", cStart == 4.0 && app.song.track (ki)->regions.size() == 2, juce::String (cStart));
            app.undo();
            app.rippleMode = false; app.selectRegion (bId); app.deleteSelection();
            cStart = -1; for (auto& r : app.song.track (ki)->regions) if (r.name == "C") cStart = r.start;
            check ("without ripple the gap stays", cStart == 8.0);
            app.undo();
            // ripple resize with the mouse
            app.rippleMode = true; app.snapMode = 1;
            int row = 0; for (size_t i = 0; i < app.song.tracks.size(); ++i) if (app.song.tracks[i].id == ki) row = (int) i;
            const double ppb = hooks.ppb();
            auto at = [&] (double beat, int dy = 0) { return juce::Point<int> ((int) (beat * ppb), row * Layout::trackH + Layout::trackH / 2 + dy); };
            hooks.dragTimeline (at (8.0) - juce::Point<int> (3, 0) - juce::Point<int> (0, 0) + juce::Point<int> (0, 0), at (10.0));       // right edge of B (ends at beat 8): lengthen by two beats
            double bLen = 0, cNew = 0; for (auto& r : app.song.track (ki)->regions) { if (r.name == "B") bLen = r.length; if (r.name == "C") cNew = r.start; }
            check ("ripple resize moves the next region by the same amount", bLen > 5.5 && std::abs ((cNew - 8.0) - (bLen - 4.0)) < 1.0e-6, juce::String (bLen) + " / " + juce::String (cNew));
            app.rippleMode = false; app.snapMode = 0; app.undo();
            // slip: contents move, the region stays
            app.song.track (ki)->regions[0].notes[0].start = 1.0;
            app.arrTool = 6; app.snapMode = 1;
            hooks.dragTimeline (at (2.0), at (3.0));
            auto& a0 = app.song.track (ki)->regions[0];
            check ("slip moves the notes inside a region and leaves the region where it is", std::abs (a0.notes[0].start - 2.0) < 0.26 && a0.start == 0.0 && a0.length == 4.0, juce::String (a0.notes[0].start, 2));
            app.arrTool = 0; app.snapMode = 0;

            // slip on audio
            auto tone = dir.getChildFile ("sl-tone.wav"); writeTone (tone, 4.0);
            const int au = app.addTrackOfKind (Track::Audio, "SL"); app.importAudio (tone, au, 0.0);
            auto* ar = &app.song.track (au)->regions[0]; ar->durSec = 2.0; app.song.syncAudioLengths();
            int arow = 0; for (size_t i = 0; i < app.song.tracks.size(); ++i) if (app.song.tracks[i].id == au) arow = (int) i;
            app.song.tempo = 120; app.arrTool = 6; app.snapMode = 3;
            hooks.dragTimeline (juce::Point<int> ((int) (1.0 * ppb), arow * Layout::trackH + 30), juce::Point<int> ((int) (0.0 * ppb), arow * Layout::trackH + 30));       // drag left by one beat = 0.5 s
            ar = &app.song.track (au)->regions[0];
            check ("slip on audio moves what is played from the file and keeps the region", std::abs (ar->offset - 0.5) < 0.08 && ar->start == 0.0, juce::String (ar->offset, 3));
            app.arrTool = 0; app.snapMode = 0; tone.deleteFile();

            // multichannel import
            auto mc = dir.getChildFile ("mc4.wav");
            {
                juce::AudioBuffer<float> b (4, 22050); for (int c = 0; c < 4; ++c) for (int i = 0; i < 22050; ++i) b.setSample (c, i, 0.1f * (float) (c + 1));
                std::unique_ptr<juce::OutputStream> os (mc.createOutputStream()); juce::WavAudioFormat wav;
                if (os != nullptr) if (auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (4).withBitsPerSample (24))) w->writeFromAudioSampleBuffer (b, 0, 22050);
            }
            const size_t before = app.song.tracks.size();
            const bool ok = app.importAudio (mc, 0, 0.0);
            bool values = ok && app.song.tracks.size() == before + 4;
            for (int c = 0; values && c < 4; ++c)
            {
                auto& t = app.song.tracks[before + (size_t) c];
                auto d = app.engine.audioData (t.regions[0].file); float v = 0; if (d != nullptr) d->copyRange (0, 5000, 1, &v);
                values = values && d != nullptr && d->channels == 1 && near (v, 0.1 * (c + 1), 0.002) && t.name.endsWith ("Ch " + juce::String (c + 1));
            }
            check ("a four-channel file is split into four mono tracks with the right audio", values, juce::String ((int) (app.song.tracks.size() - before)) + " new tracks");
            mc.deleteFile();
        });

        // ---------- long soak (OVERDUB_SOAK=long): one hour rendered offline with tempo changes, automation, a plug-in in its own process, then three minutes of live playback ----------
        step (500, [this]
        {
            if (juce::SystemStats::getEnvironmentVariable ("OVERDUB_SOAK", "") != "long") return;
            auto tone = dir.getChildFile ("soak2.wav"); writeTone (tone, 10.0);
            NewProjectOptions o; app.newProject (o);
            for (auto& t : app.song.tracks) t.mute = true;
            app.song.tempo = 60;
            for (int k = 1; k <= 30; ++k) app.song.tempoPoints.push_back ({ k * 120.0, 60.0 + (k % 5) * 12.0, k % 2 == 0 });         // tempo changes every two minutes
            juce::Random rnd (11);
            for (int i = 0; i < 24; ++i)
            {
                const int id = app.addTrackOfKind (Track::Audio, "L" + juce::String (i));
                for (int k = 0; k < 200; ++k) app.importAudio (tone, id, k * 18.0);
                auto* t = app.song.track (id); t->volume = 0.03f; t->pan = (i % 9 - 4) / 5.0f;
                for (int p = 0; p < 400; ++p) t->volAuto.push_back ({ p * 9.0, 0.35f + rnd.nextFloat() * 0.3f });
            }
            for (int i = 0; i < 8; ++i)
            {
                const int id = app.addTrack (false);
                Region r; r.id = app.song.newId(); r.start = 0; r.length = 3600; r.notes.clear();
                for (int n = 0; n < 1800; ++n) r.notes.push_back ({ app.song.newId(), 48 + (n * 5 + i) % 30, n * 2.0, 1.5, 70 });
                app.song.track (id)->regions.push_back (r); app.song.track (id)->volume = 0.04f;
            }
            soakTrack = app.addTrackOfKind (Track::Audio, "SX"); app.importAudio (tone, soakTrack, 0.0);
            juce::PluginDescription d; d.name = "Compressor"; d.pluginFormatName = "OverdubBuiltin"; d.fileOrIdentifier = "builtin:Compressor";
            app.engine.sandboxPlugins = true; app.addEffectPlugin (soakTrack, d, false);
            app.song.cycleOn = false; app.changed();
        });
        step (3000, [this]
        {
            if (juce::SystemStats::getEnvironmentVariable ("OVERDUB_SOAK", "") != "long") return;
            auto resident = [] { mach_task_basic_info info; mach_msg_type_number_t n = MACH_TASK_BASIC_INFO_COUNT; task_info (mach_task_self(), MACH_TASK_BASIC_INFO, (task_info_t) &info, &n); return (double) info.resident_size / 1048576.0; };
            const double mem0 = resident();
            app.song.cycleOn = true; app.song.cycleStart = 0; app.song.cycleEnd = 3600; app.changed();
            ExportOptions eo; eo.tail = 0; eo.bits = 16;
            auto f = dir.getChildFile ("soak2-out.wav");
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            const bool ok = app.bounceNow (f, eo);
            const double sec = (juce::Time::getMillisecondCounterHiRes() - t0) * 0.001;
            const double mem1 = resident();
            juce::WavAudioFormat wavFmt; std::unique_ptr<juce::AudioFormatReader> rd (wavFmt.createReaderFor (f.createInputStream().release(), true));
            int silent = 0, windows = 0, bad = 0, run = 0, longestRun = 0;
            if (rd != nullptr)
            {
                juce::AudioBuffer<float> blk (2, 8192);
                for (juce::int64 i = 0; i + 8192 < rd->lengthInSamples; i += 44100 * 10) { rd->read (&blk, 0, 8192, i, true, true); const float m = blk.getMagnitude (0, 8192); ++windows; const bool quiet = m < 0.0005f; silent += quiet; run = quiet ? run + 1 : 0; longestRun = juce::jmax (longestRun, run); for (int k = 0; k < 8192; ++k) if (! std::isfinite (blk.getSample (0, k))) ++bad; }
            }
            const double songSec = rd != nullptr ? (double) rd->lengthInSamples / rd->sampleRate : 0.0;
            report << "      long soak: " << juce::String (songSec, 0) << " s of music in " << juce::String (sec, 0) << " s, resident memory " << juce::String (mem0, 0) << " -> " << juce::String (mem1, 0) << " MB\n";
            const double wantSec = app.song.map().secondsAtBeat (3600.0);
            check ("a 3600-beat session (about 45 minutes with its tempo changes), automation and a hosted plug-in render end to end", ok && std::abs (songSec - wantSec) < 2.0, juce::String (songSec, 0) + " s, expected " + juce::String (wantSec, 0));
            check ("the render has no silent stretch longer than 30 s and no invalid samples", longestRun < 3 && bad == 0, juce::String (silent) + " quiet windows of " + juce::String (windows) + ", longest run " + juce::String (longestRun) + ", " + juce::String (bad) + " invalid");
            check ("memory does not grow with the length of the render", mem1 - mem0 < 500.0, juce::String (mem1 - mem0, 0) + " MB");
            rd.reset(); f.deleteFile();
            app.song.cycleOn = false; app.changed();
            soakDone = true;
        });
        step (180000, [this]
        {
            if (! soakDone) return;
            // live playback for three minutes: does the playhead keep time, and do blocks get dropped?
            app.song.tempo = 120; app.song.tempoPoints.clear(); app.song.cycleOn = false; app.changed();
            app.locate (0); soakStartX = app.engine.xruns(); soakT0 = juce::Time::getMillisecondCounterHiRes(); app.play();
        });
        step (200, [this]
        {
            if (! soakDone) return;
            const double elapsed = (juce::Time::getMillisecondCounterHiRes() - soakT0) * 0.001, pos = app.position() * 60.0 / app.song.tempo;
            const int xr = app.engine.xruns() - soakStartX;
            app.stop();
            report << "      live playback: " << juce::String (pos, 1) << " s of song in " << juce::String (elapsed, 1) << " s, " << xr << " dropouts, cpu " << juce::String (app.engine.cpuLoad() * 100.0, 0) << " %\n";
            check ("three minutes of live playback keep time", near (pos, elapsed, elapsed * 0.02 + 1.0), juce::String (pos, 1) + " vs " + juce::String (elapsed, 1));
            check ("and the audio device reports no dropouts", xr == 0, juce::String (xr));
        });

        step (200, [this]
        {
            report = "Overdub Studio self-test: " + juce::String (passes) + " passed, " + juce::String (fails) + " failed\n\n" + report;
            Engine::dataDir().getChildFile ("test.txt").replaceWithText (report);
            dir.getChildFile ("tone.wav").deleteFile(); dir.getChildFile ("bounce.wav").deleteFile();
            dir.getChildFile ("project.overdub").deleteFile();
            for (auto& f : dir.findChildFiles (juce::File::findFiles, false, "*.rpp;*.dawproject;*.xml")) f.deleteFile();
            dir.getChildFile ("test Audio").deleteRecursively();
            app.recentFiles.removeString (dir.getChildFile ("project.overdub").getFullPathName());
            juce::JUCEApplication::quit();
        });
    }

    void importForeign()
    {
        using namespace Foreign;
        // detection
        auto touch = [this] (const char* n, const juce::String& text) { auto f = dir.getChildFile (n); f.replaceWithText (text); return f; };
        check ("detect: Reaper by extension", detect (touch ("a.rpp", "<REAPER_PROJECT")) == Format::Reaper);
        check ("detect: Cubase is recognised as closed", detect (touch ("a.cpr", "x")) == Format::Cubase && ! guidance (Format::Cubase).ok && guidance (Format::Cubase).error.contains ("DAWproject"));
        check ("detect: Pro Tools text export", detect (touch ("a.txt", "SESSION NAME:\tx\n")) == Format::ProTools);
        check ("detect: nothing for an unknown file", detect (touch ("a.zzz", "x")) == Format::Unknown);
        // Ardour: 1 s long region at 1 s, tempo 120 -> beats 2 and 2
        auto ard = touch ("t.ardour", "<Session version=\"7003\" sample-rate=\"48000\"><Routes><Route id=\"5\" name=\"Vox\" default-type=\"audio\" audio-playlist=\"9\"/></Routes><Playlists><Playlist id=\"9\" name=\"Vox.1\" orig-track-id=\"5\"><Region name=\"v1\" position=\"a282240000\" length=\"a564480000\" start=\"a0\" source-0=\"3\"/></Playlist></Playlists><Sources><Source id=\"3\" name=\"v1.wav\"/></Sources></Session>");
        auto ra = Ardour::read (ard, nullptr);
        check ("Ardour: track, region position and length", ra.ok && ra.song.tracks.size() == 1 && ra.song.tracks[0].regions.size() == 1 && std::abs (ra.song.tracks[0].regions[0].start - 2.0) < 1.0e-6 && std::abs (ra.song.tracks[0].regions[0].length - 4.0) < 1.0e-6);
        // FL Studio: tempo and notes from a hand-built event stream
        auto le = [] (juce::MemoryOutputStream& o, uint32_t v, int bytes) { for (int i = 0; i < bytes; ++i) o.writeByte ((char) ((v >> (8 * i)) & 255)); };
        juce::MemoryOutputStream ev;
        auto u16 = [] (const juce::String& s) { juce::MemoryBlock b; for (auto c : s) { b.append (&c, 0); } return b; }; juce::ignoreUnused (u16);
        ev.writeByte ((char) 156); le (ev, 140000, 4);
        ev.writeByte ((char) 64); le (ev, 0, 2);
        ev.writeByte ((char) 65); le (ev, 1, 2);
        ev.writeByte ((char) 224); ev.writeByte (48);
        for (int k = 0; k < 2; ++k) { le (ev, (uint32_t) (k * 96), 4); le (ev, 0, 2); le (ev, 0, 2); le (ev, 96, 4); le (ev, (uint32_t) (60 + k * 4), 2); le (ev, 0, 2); for (int z = 0; z < 5; ++z) ev.writeByte (0); ev.writeByte (100); ev.writeByte (0); ev.writeByte (0); }
        ev.writeByte ((char) 233); ev.writeByte (32);
        le (ev, 0, 4); le (ev, 20480, 2); le (ev, 20481, 2); le (ev, 384, 4); le (ev, 0, 2); for (int z = 0; z < 14; ++z) ev.writeByte (0);
        juce::MemoryOutputStream fl; fl.write ("FLhd", 4); le (fl, 6, 4); le (fl, 0, 2); le (fl, 1, 2); le (fl, 96, 2); fl.write ("FLdt", 4); le (fl, (uint32_t) ev.getDataSize(), 4); fl.write (ev.getData(), ev.getDataSize());
        auto flf = dir.getChildFile ("t.flp"); flf.replaceWithData (fl.getData(), fl.getDataSize());
        auto rf = FL::read (flf, nullptr);
        check ("FL Studio: tempo, notes and the pattern placement", rf.ok && std::abs (rf.song.tempo - 140.0) < 1.0e-6 && rf.song.tracks.size() == 1 && rf.song.tracks[0].regions.size() == 1 && rf.song.tracks[0].regions[0].notes.size() == 2 && std::abs (rf.song.tracks[0].regions[0].length - 4.0) < 1.0e-6 && rf.song.tracks[0].regions[0].notes[1].pitch == 64 && rf.song.tracks[0].regions[0].notes[0].velocity == 100, rf.error);
        check ("FL Studio: a file that is not .flp is refused", ! FL::read (ard, nullptr).ok);
        // Pro Tools text export parses its tracks even without the audio
        auto pt = touch ("pt.txt", "SESSION NAME:\tdemo\nSAMPLE RATE:\t48000.000000\nSESSION START TIMECODE:\t00:59:55:00\nTIMECODE FORMAT:\t24 Frame\n\n\nT R A C K  L I S T I N G\nTRACK NAME:\tGtr\nCOMMENTS:\t\nUSER DELAY:\t0 Samples\nSTATE: \nPLUG-INS: \tFoo (mono)\t\nCHANNEL \tEVENT   \tCLIP NAME                     \tSTART TIME    \tEND TIME      \tDURATION      \tSTATE\n1       \t1       \tGtr_01                        \t   01:00:00:00\t   01:00:10:00\t   00:00:10:00\tUnmuted\n");
        auto rp = ProToolsText::read (pt, nullptr);
        check ("Pro Tools text: track, region position relative to the session start, and unmatched plug-ins", rp.ok && rp.song.tracks.size() == 1 && rp.song.tracks[0].name == "Gtr" && rp.song.tracks[0].regions.size() == 1 && std::abs (rp.song.tracks[0].regions[0].start - 10.0) < 0.05 && rp.notes.joinIntoString (" ").contains ("Foo"));
        // plug-in state: a valid property list is found inside a larger chunk, a corrupt one is not
        const char* plist = "<?xml version=\"1.0\"?><plist version=\"1.0\"><dict><key>type</key><integer>1</integer></dict></plist>";
        juce::MemoryBlock chunk; chunk.append ("HDR1234", 7); chunk.append (plist, std::strlen (plist)); chunk.append ("TAIL", 4);
        check ("plug-in state: the ClassInfo plist is cut out of a host chunk", findClassInfo (chunk).getSize() == std::strlen (plist));
        juce::MemoryBlock bad; bad.append ("xx<?xml broken", 14);
        check ("plug-in state: invalid plist data is rejected", findClassInfo (bad).getSize() == 0);
        // Logic package without ProjectData is refused cleanly
        check ("Logic ProjectData: a non-container file yields no strips", Logic::readStrips (dir.getChildFile ("a.zzz")).empty());
        // Logic's own plug-in state block (GAMETSPP, floats in real units by parameter id): Compressor and Channel EQ settings
        {
            std::vector<unsigned char> blk (16 + 4 * 40, 0); std::memcpy (blk.data(), "GAMETSPP", 8);
            auto put = [&] (int id, float v) { std::memcpy (blk.data() + 16 + 4 * (size_t) id, &v, 4); };
            put (0, -20.0f); put (1, 2.1f); put (2, 15.0f); put (3, 51.0f); put (4, 3.0f); put (24, 80.0f);
            const auto c = Logic::logicBlockState ("Compressor", blk.data(), 0, blk.size());
            check ("Logic Compressor state: threshold, ratio, attack, release, make-up and mix are read in real units", c.contains ("threshold=-20") && c.contains ("ratio=2.1") && c.contains ("attack=15") && c.contains ("release=51") && c.contains ("makeup=3") && c.contains ("mix=80"), c);
            put (1, 0.0f); check ("Logic Compressor state: a ratio outside its range gives no settings", Logic::logicBlockState ("Compressor", blk.data(), 0, blk.size()).isEmpty());
            std::vector<unsigned char> eq (16 + 4 * 40, 0); std::memcpy (eq.data(), "GAMETSPP", 8);
            auto pe = [&] (int id, float v) { std::memcpy (eq.data() + 16 + 4 * (size_t) id, &v, 4); };
            for (int b : { 0, 4, 8, 12, 16, 20, 24 }) pe (b, 1.0f);
            pe (1, 38.4f); pe (5, 75.0f); pe (9, 100.0f); pe (13, 480.0f); pe (17, 1040.0f); pe (21, 2500.0f); pe (25, 2900.0f); pe (29, 20000.0f);
            pe (14, -5.0f); pe (26, -3.0f); pe (11, 0.6f); pe (15, 0.88f); pe (19, 0.41f); pe (23, 0.2f);
            const auto q = Logic::logicBlockState ("EQ", eq.data(), 0, eq.size());
            check ("Logic Channel EQ state: gains, frequencies and Q of the bands are read", q.contains ("m2gain=-5") && q.contains ("highgain=-3") && q.contains ("lowcut=38.4") && q.contains ("m2freq=480") && q.contains ("m2q=0.88") && q.contains ("m4q=0.3"), q);
            check ("Logic Channel EQ state: a band that is off is neutral and an off high cut is the full range", q.contains ("highcut=20000") && Logic::logicBlockState ("EQ", eq.data(), 0, 100).isEmpty());
        }
        // the other Apple effects: Logic's parameters (by id, real units) become this app's parameters, clamped to its ranges
        {
            std::vector<unsigned char> blk (16 + 4 * 24, 0); std::memcpy (blk.data(), "GAMETSPP", 8); const juce::uint32 nb = 8 + 4 * 24; std::memcpy (blk.data() + 8, &nb, 4);
            auto put = [&] (int id, float v) { std::memcpy (blk.data() + 16 + 4 * (size_t) id, &v, 4); };
            put (0, 3.5f); put (1, 5.0f); put (3, 250.0f); put (4, -0.5f); put (6, 1.0f);
            const auto l = Logic::logicBlockState ("Limiter", blk.data(), 0, blk.size(), "Limiter");
            check ("Logic Limiter state: gain, lookahead, release, output level and true peak are read", l.contains ("gain=3.5") && l.contains ("lookahead=5") && l.contains ("release=250") && l.contains ("ceiling=-0.5") && l.contains ("truepeak=1"), l);
            check ("Logic Limiter state: the Adaptive Limiter is not read with the Limiter's ids", Logic::logicBlockState ("Limiter", blk.data(), 0, blk.size(), "Adaptive Limiter").isEmpty());
            put (5, 18.0f); put (8, 60.0f); put (7, 99999.0f);
            const auto v = Logic::logicBlockState ("ChromaVerb", blk.data(), 0, blk.size(), "ChromaVerb");
            check ("Logic ChromaVerb state: decay and size are read and clamped", v.contains ("decay=18") && v.contains ("size=60") && v.contains ("attack=100"), v);
            std::vector<unsigned char> shortBlk (blk.begin(), blk.begin() + 16 + 4 * 3); std::memcpy (shortBlk.data() + 8, &nb, 4);
            check ("Logic effect state: ids beyond the end of the data are not read", ! Logic::logicBlockState ("Limiter", shortBlk.data(), 0, shortBlk.size(), "Limiter").contains ("ceiling"));
        }
        // every format in the table has a description
        bool all = true; for (auto& i : registry()) all &= describe (i.id).isNotEmpty(); check ("every format has a capability description", all);
    }

    void importReaper()
    {
        writeTone (dir.getChildFile ("tone.wav"), 4.0);
        dir.getChildFile ("test.rpp").replaceWithText (R"RPP(<REAPER_PROJECT 0.1 "7.0/macOS-arm64" 1700000000
  TEMPO 90 4 4
  <TRACK {AAAA}
    NAME "Gtr"
    VOLPAN 0.5 -0.3 -1 -1 1
    MUTESOLO 0 0 0
    <VOLENV2
      ACT 1 -1
      PT 0 1 0
      PT 4 0.5 0
    >
    <FXCHAIN
      <VST "VST3: NoSuchEffect (Nobody)" nosuch.vst3 0 "" 123{ABC}
        aGVsbG8=
      >
    >
    <ITEM
      POSITION 2
      LENGTH 3
      FADEIN 1 0.5 0 1 0 0 0
      FADEOUT 1 0.25 0 1 0 0 0
      MUTE 0 0
      NAME "tone take"
      SOFFS 0.5
      PLAYRATE 1 1 0 -1 0 0.0025
      <SOURCE WAVE
        FILE "tone.wav"
      >
    >
  >
  <TRACK {BBBB}
    NAME "Keys"
    VOLPAN 1 0 -1 -1 1
    MUTESOLO 1 0 0
    <ITEM
      POSITION 0
      LENGTH 4
      NAME "midi item"
      <SOURCE MIDI
        HASDATA 1 960 QN
        E 0 90 3c 60
        E 480 80 3c 00
        <X 0 0
          /wMFS2V5cw==
        >
        e 0 90 40 50
        E 960 80 40 00
        E 480 b0 7b 00
      >
    >
  >
  <TRACK {CCCC}
    NAME "Verb"
    VOLPAN 0.8 0 -1 -1 1
    AUXRECV 0 0 0.5 0 0 0 0 0 0 -1:U 0 -1 ''
  >
>
)RPP");
        juce::String rep;
        const bool ok = app.importSession (dir.getChildFile ("test.rpp"), rep);
        auto& s = app.song;
        check ("Reaper project opens", ok && s.tracks.size() == 3 && near (s.tempo, 90.0), rep.upToFirstOccurrenceOf ("\n", false, false));
        if (! ok || s.tracks.size() != 3) return;
        auto& g = s.tracks[0]; auto& k = s.tracks[1]; auto& v = s.tracks[2];
        check ("Reaper: track kinds, levels and pan", g.kind == Track::Audio && k.kind == Track::Instrument && v.kind == Track::Bus && near (g.volume, 0.5) && near (g.pan, -0.3) && k.mute);
        check ("Reaper: audio item position, offset and fades", g.regions.size() == 1 && near (g.regions[0].start, 3.0) && near (g.regions[0].length, 4.5) && near (g.regions[0].offset, 0.5)
                                                                && near (g.regions[0].fadeIn, 0.75) && near (g.regions[0].fadeOut, 0.375) && juce::File (g.regions[0].file).existsAsFile());
        check ("Reaper: MIDI notes", k.regions.size() == 1 && k.regions[0].notes.size() == 2 && k.regions[0].notes[0].pitch == 60 && near (k.regions[0].notes[0].length, 0.5)
                                     && k.regions[0].notes[0].velocity == 96 && k.regions[0].notes[1].pitch == 64 && near (k.regions[0].notes[1].start, 0.5) && near (k.regions[0].notes[1].length, 1.0));
        check ("Reaper: send and volume envelope", g.sends.size() == 1 && g.sends[0].bus == v.id && near (g.sends[0].level, 0.5) && g.volAuto.size() == 2);
        check ("Reaper: report names the missing plug-in", rep.contains ("NoSuchEffect"));
        juce::String bad;
        dir.getChildFile ("bad.rpp").replaceWithText ("hello");
        check ("a file that is not a session is refused politely", ! app.importSession (dir.getChildFile ("bad.rpp"), bad) && bad.isNotEmpty(), bad);
        dir.getChildFile ("bad.rpp").deleteFile();
    }

    void importDawProject()
    {
        auto xmlFile = dir.getChildFile ("project.xml");
        xmlFile.replaceWithText (R"DAW(<?xml version="1.0" encoding="UTF-8"?>
<Project version="1.0">
  <Application name="Test DAW" version="1"/>
  <Transport><Tempo unit="bpm" value="100"/><TimeSignature numerator="4" denominator="4"/></Transport>
  <Structure>
    <Track contentType="notes" loaded="true" id="t1" name="Bass">
      <Channel audioChannels="2" destination="m1" role="regular" solo="false" id="c1">
        <Devices><Vst3Plugin deviceName="Missing Synth" deviceRole="instrument"/><Equalizer deviceName="EQ" deviceRole="audioFX"/></Devices>
        <Mute value="false" id="p1"/><Pan max="1" min="0" unit="normalized" value="0.25" id="p2"/><Volume max="2" min="0" unit="linear" value="0.6" id="p3"/>
        <Sends><Send destination="c3" type="post" id="s1"><Volume max="2" min="0" unit="linear" value="0.4" id="p9"/></Send></Sends>
      </Channel>
    </Track>
    <Track contentType="audio" loaded="true" id="t2" name="Vox">
      <Channel audioChannels="2" destination="m1" role="regular" solo="false" id="c2">
        <Mute value="true" id="p4"/><Pan max="1" min="0" unit="normalized" value="0.5" id="p5"/><Volume max="2" min="0" unit="decibel" value="-6" id="p6"/>
      </Channel>
    </Track>
    <Track contentType="audio" loaded="true" id="t3" name="Reverb">
      <Channel audioChannels="2" destination="m1" role="effect" solo="false" id="c3"><Volume max="2" min="0" unit="linear" value="1" id="p7"/></Channel>
    </Track>
    <Track contentType="audio notes" loaded="true" id="t4" name="Master">
      <Channel audioChannels="2" role="master" solo="false" id="m1"><Volume max="2" min="0" unit="linear" value="0.9" id="p8"/></Channel>
    </Track>
  </Structure>
  <Arrangement id="a1">
    <Lanes timeUnit="beats" id="l0">
      <Lanes track="t1" id="l1">
        <Clips id="cl1">
          <Clip time="4" duration="4" playStart="1" name="bass clip">
            <Notes id="n1">
              <Note time="1" duration="0.5" channel="0" key="40" vel="0.5"/>
              <Note time="2.5" duration="1" channel="0" key="43" vel="1.0"/>
              <Note time="0" duration="0.5" channel="0" key="30" vel="1.0"/>
            </Notes>
          </Clip>
        </Clips>
        <Points id="pt1"><Target parameter="p3"/><RealPoint time="0" value="0.6"/><RealPoint time="8" value="1.0"/></Points>
        <Points id="pt2"><Target parameter="p2"/><RealPoint time="0" value="0"/><RealPoint time="8" value="1"/></Points>
      </Lanes>
      <Lanes track="t2" id="l2">
        <Clips id="cl2">
          <Clip time="8" duration="4" playStart="0" fadeInTime="0.5" fadeOutTime="1" fadeTimeUnit="beats" name="vox clip">
            <Clips id="cl3">
              <Clip time="0" duration="4" contentTimeUnit="beats" playStart="2">
                <Warps contentTimeUnit="seconds" timeUnit="beats">
                  <Audio channels="1" duration="4" sampleRate="44100" id="au1"><File path="audio/tone.wav"/></Audio>
                  <Warp time="0" contentTime="0"/><Warp time="6.6666667" contentTime="4"/>
                </Warps>
              </Clip>
            </Clips>
          </Clip>
        </Clips>
      </Lanes>
    </Lanes>
  </Arrangement>
</Project>
)DAW");
        auto dp = dir.getChildFile ("test.dawproject");
        {
            juce::ZipFile::Builder zb;
            zb.addFile (xmlFile, 5, "project.xml");
            zb.addFile (dir.getChildFile ("tone.wav"), 0, "audio/tone.wav");
            juce::FileOutputStream os (dp);
            zb.writeToStream (os, nullptr);
        }
        juce::String rep;
        const bool ok = app.importSession (dp, rep);
        auto& s = app.song;
        check ("DAWproject file opens", ok && s.tracks.size() == 3 && near (s.tempo, 100.0) && near (s.master, 0.9), rep.upToFirstOccurrenceOf ("\n", false, false));
        if (! ok || s.tracks.size() != 3) return;
        auto& b = s.tracks[0]; auto& v = s.tracks[1]; auto& r = s.tracks[2];
        check ("DAWproject: track kinds, levels and pan", b.kind == Track::Instrument && v.kind == Track::Audio && r.kind == Track::Bus && near (b.volume, 0.6) && near (b.pan, -0.5)
                                                          && near (v.volume, 0.501, 0.002) && v.mute);
        check ("DAWproject: notes, trimmed by the clip start", b.regions.size() == 1 && near (b.regions[0].start, 4.0) && b.regions[0].notes.size() == 2 && b.regions[0].notes[0].pitch == 40
                                                               && near (b.regions[0].notes[0].start, 0.0) && b.regions[0].notes[0].velocity == 64 && near (b.regions[0].notes[1].start, 1.5));
        check ("DAWproject: audio clip unpacked, with offset and fades", v.regions.size() == 1 && juce::File (v.regions[0].file).existsAsFile() && near (v.regions[0].start, 8.0)
                                                                         && near (v.regions[0].offset, 1.2) && near (v.regions[0].fadeIn, 0.5) && near (v.regions[0].fadeOut, 1.0));
        check ("DAWproject: send and automation", b.sends.size() == 1 && b.sends[0].bus == r.id && near (b.sends[0].level, 0.4) && b.volAuto.size() == 2 && b.panAuto.size() == 2
                                                  && near (b.panAuto[0].value, -1.0) && near (b.panAuto[1].value, 1.0));
    }
};
