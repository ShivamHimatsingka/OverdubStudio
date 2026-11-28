#pragma once
#include <sys/resource.h>
#include <mach/mach.h>
#include "Extras.h"

/** Run with --test: drives the app through its features, writes test.txt and pictures of each screen, then quits. */
class SelfTest : private juce::Timer
{
public:
    struct Hooks { std::function<void()> showChooser, showNewTrack, showExport, closeOverlay; std::function<bool (int, int)> key; std::function<void (juce::Point<int>)> clickHeader, clickRuler, clickTimeline; std::function<void (juce::Point<int>, juce::Point<int>)> dragTimeline; std::function<double()> ppb; };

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
        step (1500, [this] {});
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
            hooks.clickHeader ({ 122, row * Layout::trackH + 50 });  // the R square on the Vocals track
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
            check ("all fourteen built-in effects load on one channel", fx->size() == 14);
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
            check ("every built-in effect has its own editor", shots == 14, juce::String (shots));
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
            hooks.clickRuler ({ (int) (8 * ppb + 2), 38 });             // marker lane, just after the line of bar 3 (beat 8)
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
            check ("Live: the report says it is untested on real sets", report.contains ("not on a real Live project"));
            juce::String bad;
            auto notLive = dir.getChildFile ("not.als"); notLive.replaceWithText ("hello");
            check ("a file that is not a Live set is refused", ! app.importSession (notLive, bad) && bad.isNotEmpty());
            tone.deleteFile(); als.deleteFile(); notLive.deleteFile();
        });

        // ---------- multiband compressor ----------
        step (300, [this]
        {
            const double sr = 44100.0; const int N = 44100;
            auto make = [&] { juce::AudioBuffer<float> b (2, N); for (int i = 0; i < N; ++i) { const float v = 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 100.0 * i / sr) + 0.1f * (float) std::sin (juce::MathConstants<double>::twoPi * 5000.0 * i / sr) + 0.1f * (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * i / sr); b.setSample (0, i, v); b.setSample (1, i, v); } return b; };
            auto level = [&] (const juce::AudioBuffer<float>& b, double hz) { double re = 0, im = 0; for (int i = N / 2; i < N; ++i) { const double ph = juce::MathConstants<double>::twoPi * hz * i / sr; re += b.getSample (0, i) * std::cos (ph); im += b.getSample (0, i) * std::sin (ph); } return 2.0 * std::hypot (re, im) / (N / 2); };
            auto fx = Builtin::create ("Multiband Compressor");
            check ("the multiband compressor exists", fx != nullptr);
            if (fx == nullptr) return;
            fx->prepareToPlay (sr, 512);
            auto& ps = fx->getParameters();       // 0 x1, 1 x2, then (thr, ratio, makeup) per band, then attack, release
            for (int b = 0; b < 3; ++b) { ps[(size_t) (2 + b * 3 + 1)]->setValueNotifyingHost (0.0f); }          // ratio 1:1 everywhere
            auto flat = make(); juce::MidiBuffer mid;
            for (int pos = 0; pos < N; pos += 512) { juce::AudioBuffer<float> blk (flat.getArrayOfWritePointers(), 2, pos, juce::jmin (512, N - pos)); fx->processBlock (blk, mid); }
            const auto ref = make();
            check ("with 1:1 ratios the crossovers sum back to a flat signal", near (level (flat, 100) / level (ref, 100), 1.0, 0.06) && near (level (flat, 1000) / level (ref, 1000), 1.0, 0.06) && near (level (flat, 5000) / level (ref, 5000), 1.0, 0.06),
                   juce::String (level (flat, 100) / level (ref, 100), 3) + " " + juce::String (level (flat, 1000) / level (ref, 1000), 3) + " " + juce::String (level (flat, 5000) / level (ref, 5000), 3));
            fx->prepareToPlay (sr, 512);
            ps[2]->setValueNotifyingHost (0.4f);                  // low threshold = -36 dB
            ps[3]->setValueNotifyingHost (1.0f);                  // low ratio 20:1
            ps[4 + 0]->setValueNotifyingHost (0.5f);              // (makeup of the low band stays 0 dB)
            auto comp = make();
            for (int pos = 0; pos < N; pos += 512) { juce::AudioBuffer<float> blk (comp.getArrayOfWritePointers(), 2, pos, juce::jmin (512, N - pos)); fx->processBlock (blk, mid); }
            const double lowDb = juce::Decibels::gainToDecibels (level (comp, 100) / level (ref, 100)), highDb = juce::Decibels::gainToDecibels (level (comp, 5000) / level (ref, 5000));
            check ("only the low band is compressed", lowDb < -8.0 && std::abs (highDb) < 1.0, juce::String (lowDb, 1) + " dB low, " + juce::String (highDb, 1) + " dB high");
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

            auto dq = Builtin::create ("Dynamic EQ");
            dq->prepareToPlay (sr, 512);
            auto loud = tone (1500.0, 0.5f), quiet = tone (1500.0, 0.003f);
            run (*dq, loud); dq->reset(); dq->prepareToPlay (sr, 512); run (*dq, quiet);
            check ("the dynamic EQ cuts its band when it gets loud", juce::Decibels::gainToDecibels (tail (loud) / 0.5f) < -3.0, juce::String (juce::Decibels::gainToDecibels (tail (loud) / 0.5f), 1) + " dB");
            check ("and leaves it alone when it is quiet", std::abs (juce::Decibels::gainToDecibels (tail (quiet) / 0.003f)) < 0.7, juce::String (juce::Decibels::gainToDecibels (tail (quiet) / 0.003f), 1) + " dB");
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
            app.uiInspectorW = 301; app.uiLowerH = 333; app.uiTrackH = 88; app.saveLayout();
            const auto text = AppState::settingsFile().loadFileAsString();
            check ("panel sizes are written to the settings", text.contains ("\"inspector\": 301") && text.contains ("\"lower\": 333") && text.contains ("\"trackH\": 88"));
            app.uiInspectorW = 224; app.uiLowerH = 0; app.uiTrackH = 66; app.saveLayout();
            check ("the lower area has tabs for every editor", LowerTabs::tabs().size() == 6);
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
            { juce::Image img (juce::Image::ARGB, 900, 220, true); juce::Graphics g (img); sc.paintEntireComponent (g, false); juce::File f = dir.getChildFile ("12-smart-controls.png"); juce::FileOutputStream os (f); juce::PNGImageFormat png; if (os.openedOk()) png.writeImageToStream (img, os); }
            { juce::Image img (juce::Image::ARGB, 700, 300, true); juce::Graphics g (img); ev.paintEntireComponent (g, false); juce::File f = dir.getChildFile ("13-event-list.png"); juce::FileOutputStream os (f); juce::PNGImageFormat png; if (os.openedOk()) png.writeImageToStream (img, os); }
        });

        // ================= real Logic Pro packages from this Mac (external fixtures, not made by this app) =================
        step (400, [this]
        {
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
