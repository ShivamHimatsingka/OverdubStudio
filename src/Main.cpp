#include "Stems.h"
#include "Keyboard.h"
#include "Tuner.h"
#include "LoopBrowser.h"
#include "ScoreUI.h"
#include "SessionUI.h"
#include "FlexUI.h"
#include "AudioSuite.h"
#include "Ops.h"
#include "LogicOps.h"
#include "LogicIO.h"
#include "FloatWindows.h"
#include "Transcribe.h"
#include "Extras.h"
#include "ListWindows.h"
#include "LowerEditors.h"
#include "LogicMenus.h"
#include "FormWindow.h"
#include "Tests.h"

#if JUCE_MAC
void overdubSetWindowState (void* nsView, const char* title, bool edited);
#endif

// Command line: --stems <audio file> <output folder> splits the file into four stems and exits (used to check the model against Demucs).
static void runStemsCommand (const juce::StringArray& parts)
{
    std::thread ([parts]
    {
        int code = 2;
        if (parts.size() >= 2)
        {
            juce::AudioFormatManager fm; fm.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (juce::File (parts[0])));
            if (rd != nullptr)
            {
                juce::AudioBuffer<float> raw ((int) juce::jmax (1u, rd->numChannels), (int) rd->lengthInSamples);
                rd->read (&raw, 0, raw.getNumSamples(), 0, true, true);
                auto in = Stems::toModelRate (raw, rd->sampleRate);
                std::array<juce::AudioBuffer<float>, 4> out; juce::String err;
                const auto t0 = juce::Time::getMillisecondCounterHiRes();
                const bool ok = Stems::separate (in, out, [] (float p) { std::fprintf (stderr, "progress %.2f\n", p); return true; }, err);
                std::fprintf (stderr, "done ok=%d %.1fs %s\n", (int) ok, (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0, err.toRawUTF8());
                if (ok)
                {
                    juce::File dir (parts[1]); dir.createDirectory();
                    for (int s = 0; s < 4; ++s)
                    {
                        auto f = dir.getChildFile (juce::String (Stems::names[s]).toLowerCase() + ".wav"); f.deleteFile();
                        juce::WavAudioFormat wav;
                        if (auto w = std::unique_ptr<juce::AudioFormatWriter> (wav.createWriterFor (f.createOutputStream().release(), 44100.0, 2, 24, {}, 0))) w->writeFromAudioSampleBuffer (out[(size_t) s], 0, in.getNumSamples());
                    }
                    code = 0;
                }
            }
        }
        _exit (code);
    }).detach();
}

class MainComponent : public juce::Component,
                      public juce::MenuBarModel,
                      public juce::KeyListener,
                      public juce::FileDragAndDropTarget,
                      private juce::ChangeListener
{
public:
    MainComponent() : control (app), tracks (app), roll (app), player (app), comp (app), mixer (app), library (app), inspector (app), lowerTabs (app), audioEd (app), events (app), smart (app)
    {
        Layout::headerW = juce::jlimit (190, 460, app.uiHeaderW); Layout::trackH = juce::jlimit (36, 150, app.uiTrackH);
        setLookAndFeel (&look);
        juce::LookAndFeel::setDefaultLookAndFeel (&look);
        for (auto* c : std::initializer_list<juce::Component*> { &control, &tracks, &roll, &player, &comp, &mixer, &library, &inspector, &lowerTabs, &audioEd, &events, &smart, &score, &session, &flex, &divInspector, &divLibrary, &divLower }) addAndMakeVisible (c);
        divInspector.onDrag = [this] (int d) { app.uiInspectorW = juce::jlimit (170, 420, app.uiInspectorW + d); resized(); };
        divLibrary.onDrag = [this] (int d) { app.uiLibraryW = juce::jlimit (170, 560, app.uiLibraryW + d); resized(); };
        divLower.onDrag = [this] (int d) { app.uiLowerH = juce::jlimit (150, juce::jmax (160, getHeight() - 58 - 170), (app.uiLowerH > 0 ? app.uiLowerH : lowerHeightNow) - d); resized(); };
        for (auto* d : { &divInspector, &divLibrary, &divLower }) d->onDone = [this] { app.saveLayout(); };
        addAndMakeVisible (tooltip);
        tracks.onNewTrack = [this] { showNewTrack(); };
        tracks.onMenu = [this] (int index, juce::Rectangle<int> area) { showBarMenu (index, area); };
        app.addChangeListener (this);
        PluginKeys::handler = [this] (const juce::KeyPress& k) { return keyPressed (k, nullptr); };
        app.onSplitStems = [this] (int id) { (new StemJob (app, id))->start(); };
        app.onMenuCommand = [this] (int id) { menuItemSelected (id, 0); };
        app.onTunePitch = [this] (int id, int mode) { Tune::Params p; if (mode == 1) { p.root = app.song.key; p.scale = app.song.minor ? 2 : 1; } p.strength = 1.0f; p.speedMs = 25.0f; (new TuneJob (app, id, p))->start(); };
        app.engine.known.addChangeListener (this);
        setSize (1440, 900);
        setWantsKeyboardFocus (true);
        syncAll();
        const auto args = juce::JUCEApplication::getCommandLineParameters();
        if (args.contains ("--dump-effects"))      // developer tool: write every built-in effect with its parameters (id, label, range, default) to /tmp/overdub-effects.txt, quit
        {
            juce::MessageManager::callAsync ([]
            {
                juce::String out; auto names = Builtin::names(); names.add ("Dynamic EQ");
                for (auto& n : names)
                    if (auto p = Builtin::create (n))
                    {
                        out << "## " << n << "\n";
                        for (auto* par : p->getParameters())
                            if (auto* f = dynamic_cast<juce::AudioParameterFloat*> (par)) out << f->paramID << "\t" << f->getName (40) << "\t" << f->range.start << "\t" << f->range.end << "\t" << f->get() << "\t" << f->getLabel() << "\n";
                    }
                juce::File ("/tmp/overdub-effects.txt").replaceWithText (out); juce::JUCEApplication::quit();
            });
        }
        else if (args.contains ("--import"))      // developer tool: open a session from another DAW, print what came across, quit
        {
            juce::MessageManager::callAsync ([this, args]
            {
                const auto path = args.fromFirstOccurrenceOf ("--import", false, false).trim().unquoted(); juce::String rep; const bool ok = app.importSession (juce::File (path), rep); juce::String out;
                out << "import " << path << " -> " << (ok ? "ok" : "FAILED") << "\n" << rep << "\n";
                if (ok) { out << "tempo " << app.song.tempo << "  " << app.song.sigNum << "/" << app.song.sigDen << "  tracks " << (int) app.song.tracks.size() << "\n";
                    for (auto& t : app.song.tracks) { int notes = 0, audio = 0; for (auto& r : t.regions) { notes += (int) r.notes.size(); audio += r.isAudio(); } out << "  [" << (t.kind == Track::Audio ? "audio" : t.kind == Track::Bus ? (t.isStack ? "stack" : "bus") : "inst") << "] " << t.name << "  cells " << (int) t.cells.size() << "  sends " << (int) t.sends.size() << "  regions " << (int) t.regions.size() << " (audio " << audio << ", notes " << notes << ")  fx " << (int) t.fx.size() << (t.hasInstrument ? "  inst:" + t.instrument.name : juce::String()) << "  [" << [&] { juce::String r; for (auto& g : t.regions) r << juce::String (g.start, 2) << "+" << juce::String (g.length, 2) << " "; return r; }() << "]  vol " << juce::String (t.volume, 2) << " pan " << juce::String (t.pan, 2) << (t.mute ? " M" : "") << (t.solo ? " S" : "") << "\n"; } }
                juce::File ("/tmp/overdub-import.txt").replaceWithText (out); juce::JUCEApplication::quit();
            });
        }
        else if (args.contains ("--test"))
        {
            SelfTest::Hooks h;
            h.showChooser = [this] { showChooser(); }; h.showNewTrack = [this] { showNewTrack(); }; h.showExport = [this] { showExport(); };
            h.closeOverlay = [this] { closeOverlay(); };
            h.clickHeader = [this] (juce::Point<int> p) { tracks.clickHeaderForTest (p); };
            h.clickRuler = [this] (juce::Point<int> p) { tracks.clickRulerForTest (p); };
            h.clickTimeline = [this] (juce::Point<int> p) { tracks.clickTimelineForTest (p); };
            h.dragTimeline = [this] (juce::Point<int> a, juce::Point<int> b) { tracks.dragTimelineForTest (a, b); };
            h.ppb = [this] { tracks.scrollToStartForTest(); return tracks.pixelsPerBeatForTest(); };
            h.menu = [this] (int id) { menuItemSelected (id, 0); }; h.menuNames = [this] { return getMenuBarNames(); }; h.menuFor = [this] (const juce::String& n) { return logicMenu (n); };
            h.key = [this] (int code, int modifiers) { return keyPressed (juce::KeyPress (code, juce::ModifierKeys (modifiers), 0), this); };
            tests = std::make_unique<SelfTest> (app, *this, h);
        }
        else if (args.contains ("--stems"))
        {
            const auto parts = juce::StringArray::fromTokens (args.fromFirstOccurrenceOf ("--stems", false, false).trim(), " ", "\"");
            juce::MessageManager::callAsync ([parts] { runStemsCommand (parts); });
        }
        else if (args.contains ("--scanonly")) waitForScan();
        else if (args.contains ("--makeicon")) makeIcon();
        else if (args.contains ("--shot")) juce::MessageManager::callAsync ([this, args] { startShots (args); });
        else if (args.contains ("--openproject"))      // developer tool: open a project or another DAW's session straight away (used to compare the real window with the same project in Logic Pro)
        {
            const auto path = args.fromFirstOccurrenceOf ("--openproject", false, false).trim().unquoted().upToFirstOccurrenceOf (" --", false, false).unquoted();
            const int pane = args.contains ("--pane") ? args.fromFirstOccurrenceOf ("--pane", false, false).trim().getIntValue() : -1;
            const int lowerH = args.contains ("--lower") ? args.fromFirstOccurrenceOf ("--lower", false, false).trim().getIntValue() : 0;
            const bool select = args.contains ("--select");
            juce::MessageManager::callAsync ([this, path, pane, lowerH, select, args]
            {
                juce::File f (path); juce::String rep;
                if (f.hasFileExtension ("overdub")) openFile (f); else app.importSession (f, rep);
                if (pane >= 0 && pane <= 8) app.bottom = (BottomPane) pane;
                if (lowerH > 0) app.uiLowerH = lowerH;
                if (args.contains ("--wide")) { app.song.pset ("lcdWide", true); control.resized(); control.repaint(); }
                if (select) for (size_t i = app.song.tracks.size(); i-- > 0;) if (! app.song.tracks[i].regions.empty() && ! app.song.tracks[i].regions[0].notes.empty()) { app.selTrack = app.song.tracks[i].id; app.selRegion = app.editRegion = app.song.tracks[i].regions[0].id; break; }
                app.refresh(); syncAll(); resized();
            });
        }
        else if (args.contains ("--template"))
        {
            // open straight into a new project from template N (used to look at the real window without clicking through the chooser)
            const int n = args.fromFirstOccurrenceOf ("--template", false, false).trim().getIntValue();
            const int pane = args.contains ("--pane") ? args.fromFirstOccurrenceOf ("--pane", false, false).trim().getIntValue() : -1;
            const bool select = args.contains ("--select");
            const auto demo = args.contains ("--demo") ? args.fromFirstOccurrenceOf ("--demo", false, false).trim().upToFirstOccurrenceOf (" ", false, false) : juce::String();
            juce::MessageManager::callAsync ([this, n, pane, select, demo]
            {
                NewProjectOptions o; o.templateIndex = juce::jlimit (0, 4, n); app.newProject (o);
                if (pane >= 0 && pane <= 8) app.bottom = (BottomPane) pane;
                if (select && app.song.tracks.size() > 1 && ! app.song.tracks[1].regions.empty()) { app.selTrack = app.song.tracks[1].id; app.selRegion = app.editRegion = app.song.tracks[1].regions[0].id; }
                app.showLibrary = true; app.refresh(); syncAll(); resized();
                // --demo stack | stackclosed | freeze: do what the track menu does, so the real window can be looked at (used for design review)
                if (demo.startsWith ("stack") && app.song.tracks.size() >= 4)
                {
                    const int st = app.createStack ({ app.song.tracks[2].id, app.song.tracks[3].id }, demo == "stacksum");
                    if (demo == "stackclosed") app.setStackOpen (st, false);
                    app.refresh(); syncAll(); resized();
                }
                else if (demo.startsWith ("plugin-") && app.song.tracks.size() >= 2)
                {
                    const auto want = demo.fromFirstOccurrenceOf ("plugin-", false, false);
                    for (auto& d : app.engine.known.getTypes())
                        if (d.name.equalsIgnoreCase (want) && ! d.isInstrument) { app.addEffectPlugin (app.song.tracks[1].id, d, true); break; }
                }
                else if (demo == "logicproj")
                {
                    // the same project as the one built in Logic for the comparison: an empty instrument, a Keyboard Player, an audio track and three MIDI parts, played back
                    app.song.tracks.clear(); app.engine.removeAllTracks(); app.song.tempo = 120; app.song.chords.clear();
                    auto seq = [this] (const juce::String& name, std::initializer_list<std::array<int, 4>> ns)
                    {
                        const int id = app.addTrackOfKind (Track::Instrument, name);
                        Region r; r.id = app.song.newId(); r.name = "MIDI Region"; r.start = 0; r.length = 16;
                        for (auto& n : ns) r.notes.push_back ({ app.song.newId(), n[0], n[1] / 500.0, n[2] / 500.0, n[3] });
                        app.song.track (id)->regions.push_back (r);
                    };
                    app.addTrackOfKind (Track::Instrument, "Inst 1");
                    app.addPlayerTrack (Players::Keyboard, 0);
                    app.addTrackOfKind (Track::Audio, "Audio 1");
                    seq ("Studio Grand", { { 48, 0, 450, 100 }, { 48, 500, 200, 90 }, { 55, 750, 200, 90 }, { 48, 1000, 450, 100 }, { 53, 1500, 200, 90 }, { 55, 1750, 200, 90 }, { 48, 2000, 450, 100 }, { 43, 3000, 450, 100 } });
                    seq ("Studio Grand", { { 60, 0, 950, 80 }, { 64, 0, 950, 80 }, { 67, 0, 950, 80 }, { 62, 1000, 950, 80 }, { 65, 1000, 950, 80 }, { 69, 1000, 950, 80 }, { 60, 2000, 950, 80 }, { 64, 2000, 950, 80 }, { 67, 2000, 950, 80 } });
                    seq ("Studio Grand", { { 72, 0, 200, 100 }, { 74, 250, 200, 100 }, { 76, 500, 450, 110 }, { 72, 1000, 200, 100 }, { 71, 1250, 200, 100 }, { 69, 1500, 450, 100 }, { 67, 2000, 200, 100 }, { 69, 2250, 200, 100 } });
                    app.song.chords.push_back ({ 0.0, 0, 0 });
                    app.selTrack = app.song.tracks[3].id; app.bottom = BottomPane::mixer; app.locate (0); app.play();
                    app.refresh(); syncAll(); resized();
                }
                else if (demo == "flex" && ! app.song.tracks.empty())
                {
                    const double sr = 44100.0; const int N = (int) (sr * 6.0); juce::AudioBuffer<float> b (1, N); b.clear();
                    const double notes[][3] = { { 220.0, 0.2, 1.2 }, { 246.94, 1.4, 2.4 }, { 261.63 * 1.02, 2.6, 3.8 }, { 329.63, 4.0, 5.6 } };
                    for (auto& nt : notes) for (int i = (int) (nt[1] * sr); i < (int) (nt[2] * sr); ++i) { const double t = i / sr, e = std::min (1.0, (t - nt[1]) * 30.0) * std::min (1.0, (nt[2] - t) * 30.0), ph = juce::MathConstants<double>::twoPi * nt[0] * t + 0.35 * std::sin (juce::MathConstants<double>::twoPi * 5.5 * t);
                        b.addSample (0, i, (float) (0.35 * e * (std::sin (ph) + 0.3 * std::sin (2.0 * ph)))); }
                    auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("flex-demo.wav"); f.deleteFile();
                    { juce::WavAudioFormat wav; std::unique_ptr<juce::OutputStream> os (f.createOutputStream()); std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.release(), sr, 1, 16, {}, 0)); w->writeFromAudioSampleBuffer (b, 0, N); }
                    app.importAudio (f, app.song.tracks[0].id, 0.0);
                    if (! app.song.tracks[0].regions.empty()) { app.selTrack = app.song.tracks[0].id; app.selRegion = app.song.tracks[0].regions.back().id; app.bottom = BottomPane::flex; }
                    app.refresh(); syncAll(); resized();
                }
                else if (demo == "scored" && app.song.tracks.size() >= 4 && ! app.song.tracks[2].regions.empty())
                {
                    app.song.key = 2; app.song.minor = false;
                    app.selTrack = app.song.tracks[2].id; app.selRegion = app.editRegion = app.song.tracks[2].regions[0].id; app.bottom = BottomPane::score; app.refresh(); syncAll(); resized();
                }
                else if (demo == "score" && app.song.tracks.size() >= 4 && ! app.song.tracks[2].regions.empty())
                {
                    app.selTrack = app.song.tracks[2].id; app.selRegion = app.editRegion = app.song.tracks[2].regions[0].id; app.bottom = BottomPane::score; app.refresh(); syncAll(); resized();
                }
                else if (demo == "session")
                {
                    for (int t = 0; t < 5 && t < (int) app.song.tracks.size(); ++t) { auto id = app.song.tracks[(size_t) t].id; auto& tk = app.song.tracks[(size_t) t]; if (tk.kind == Track::Instrument) { if (! tk.regions.empty()) app.setCell (id, 0, tk.regions[0]); app.newEmptyCell (id, 1, 2); } }
                    app.bottom = BottomPane::session; app.refresh(); syncAll(); resized();
                    if (app.song.tracks.size() > 3) app.launchCell (app.song.tracks[2].id, 0);
                }
                else if (demo == "tuner") menuItemSelected (9896, 0);
                else if (demo == "loops") menuItemSelected (9899, 0);
                else if (demo == "keyboard") { app.selTrack = app.song.tracks[2].id; menuItemSelected (9895, 0); }
                else if (demo == "browser") PluginBrowser::show (app, false, { 500, 300 }, [] (const PluginBrowser::Item&) {});
                else if (demo == "freeze" && app.song.tracks.size() >= 3)
                {
                    juce::String err; app.freezeTrack (app.song.tracks[2].id, err);
                    app.refresh(); syncAll(); resized();
                }
            });
        }
        else startUp();
        app.onA11yTick = [this] { control.syncAccessibility(); tracks.syncAccessibility(); roll.syncAccessibility(); };
    }

    ~MainComponent() override
    {
        PluginKeys::handler = nullptr;
        tests.reset();
        mixerWindow.reset(); rollWindow.reset();
        overlay.reset();
        app.engine.known.removeChangeListener (this);
        app.removeChangeListener (this);
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        setLookAndFeel (nullptr);
    }

    /** Offers to recover work from an automatic copy left by an unexpected quit, then shows the project chooser. */
    void startUp()
    {
        if (app.engine.crashedPlugin.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "A plug-in stopped the program",
                "Overdub Studio closed unexpectedly while \"" + app.engine.crashedPlugin + "\" was loading or playing. That plug-in has been switched off so the project can open safely. You can turn it back on from the Help menu.");
        auto found = app.recoverables();
        if (found.empty()) { showChooser(); return; }
        auto pick = found.front();
        for (auto& f : found) if (f.file.getLastModificationTime() > pick.file.getLastModificationTime()) pick = f;
        const auto what = pick.project != juce::File() ? "\"" + pick.project.getFileNameWithoutExtension() + "\"" : juce::String ("an unsaved project");
        juce::AlertWindow::showYesNoCancelBox (juce::MessageBoxIconType::NoIcon, "Recover your work?",
            "Overdub Studio did not close normally. It kept an automatic copy of " + what + " from " + pick.file.getLastModificationTime().toString (true, true) + ".",
            "Recover", "Discard", "Not Now", this,
            juce::ModalCallbackFunction::create ([this, found, pick] (int r)
            {
                if (r == 1 && app.recoverAutosave (pick)) { syncAll(); return; }
                if (r == 2) for (auto& f : found) f.file.deleteFile();
                showChooser();
            }));
    }

    /** Opens whatever the system hands over (a double-clicked project, a REAPER or DAWproject file, MIDI or audio). */
    void openDocument (const juce::File& f)
    {
        if (! f.existsAsFile()) return;
        if (f.hasFileExtension ("overdub")) openFile (f);
        else if (AppState::isSessionFile (f)) importSessionFile (f);
        else if (f.hasFileExtension ("mid;midi")) ifSafeToDiscard ([this, f] { if (! app.importMidi (f)) AppState::showError ("Could not import", "No notes were found in that MIDI file."); });
        else if (isAudioFile (f) && ! app.importAudio (f)) AppState::showError ("Could not import", f.getFileName() + " could not be read as audio.");
        closeOverlay();
    }

    /** Run with --makeicon: draws the app icon into the project folder and quits. */
    void makeIcon()
    {
        juce::Image img (juce::Image::ARGB, 1024, 1024, true);
        {
            juce::Graphics g (img);
            juce::Rectangle<float> r (100, 100, 824, 824);
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2b3350), 0, 100, juce::Colour (0xff12141c), 0, 924, false));
            g.fillRoundedRectangle (r, 185.0f);
            g.setColour (juce::Colours::white.withAlpha (0.08f));
            g.drawRoundedRectangle (r.reduced (4.0f), 181.0f, 8.0f);
            static const float a[9] = { 0.22f, 0.5f, 0.82f, 0.6f, 1.0f, 0.7f, 0.42f, 0.64f, 0.26f };
            for (int k = 0; k < 9; ++k)
            {
                const float x = 232.0f + k * 64.0f, h = a[k] * 430.0f;
                g.setColour (juce::Colour (0xff4f9dff));
                g.fillRoundedRectangle (x, 512.0f - h * 0.5f, 40.0f, h, 20.0f);
                const float h2 = a[8 - k] * 190.0f;
                g.setColour (juce::Colour (0xffffc94a));
                g.fillRoundedRectangle (x + 10.0f, 512.0f - h2 * 0.5f, 20.0f, h2, 10.0f);
            }
        }
        const auto arg = juce::JUCEApplication::getCommandLineParameters().fromFirstOccurrenceOf ("--makeicon", false, false).trim().unquoted();
        juce::File f (arg);
        f.deleteFile();
        juce::FileOutputStream os (f);
        juce::PNGImageFormat png;
        if (os.openedOk()) png.writeImageToStream (img, os);
        os.flush();
        juce::Timer::callAfterDelay (200, [] { juce::JUCEApplication::quit(); });
    }

    /** Run with --scanonly: finishes the plug-in scan, writes a summary and quits. */
    void waitForScan()
    {
        juce::Timer::callAfterDelay (2000, [this]
        {
            if (app.engine.isScanning() || ! Engine::scanDoneFile().existsAsFile()) { if (! app.engine.isScanning()) app.engine.startScan(); waitForScan(); return; }
            app.engine.savePluginList();
            std::map<juce::String, int> byFormat;
            for (auto& d : app.engine.known.getTypes()) ++byFormat[d.pluginFormatName + (d.isInstrument ? " instruments" : " effects")];
            juce::String out;
            for (auto& kv : byFormat) out << kv.first << ": " << kv.second << "\n";
            Engine::dataDir().getChildFile ("scan-summary.txt").replaceWithText (out);
            juce::JUCEApplication::quit();
        });
    }

    void resized() override
    {
        auto r = getLocalBounds();
        if (overlay != nullptr) overlay->setBounds (r);
        if (showControlBar) control.setBounds (r.removeFromTop (ControlBar::titleH + ControlBar::barH + 11));
        const int top = r.getY(), fullH = r.getHeight();
        library.setVisible (app.showLibrary); divLibrary.setVisible (app.showLibrary);
        if (app.showLibrary) { library.setBounds (r.removeFromLeft (app.uiLibraryW)); divLibrary.setBounds (r.getX() - 3, top, 6, fullH); r.removeFromLeft (2); }
        inspector.setVisible (app.showInspector);
        divInspector.setVisible (app.showInspector);
        if (app.showInspector) { inspector.setBounds (r.removeFromLeft (app.uiInspectorW)); divInspector.setBounds (r.getX() - 3, top, 6, fullH); r.removeFromLeft (2); }
        const auto bp = app.bottom;
        const bool showEditor = bp == BottomPane::editor, showMix = bp == BottomPane::mixer, any = bp != BottomPane::none;
        auto* reg = app.song.region (app.editRegion);
        const bool isPlayer = reg != nullptr && reg->player != 0;
        int ct = 0, cg = 0;
        const bool isComp = CompEditor::groupOf (app, ct, cg);
        roll.setVisible (showEditor && ! isPlayer && ! isComp); player.setVisible (showEditor && isPlayer && ! isComp); comp.setVisible (showEditor && isComp); mixer.setVisible (showMix);
        audioEd.setVisible (bp == BottomPane::audio); events.setVisible (bp == BottomPane::events); smart.setVisible (bp == BottomPane::smart); score.setVisible (bp == BottomPane::score); session.setVisible (bp == BottomPane::session); flex.setVisible (bp == BottomPane::flex);
        lowerTabs.setVisible (any && showTabBar); divLower.setVisible (any);
        if (any)
        {
            const int wanted = app.uiLowerH > 0 ? app.uiLowerH : (showMix ? r.getHeight() * 75 / 100 : 380);
            const int h = juce::jlimit (150, juce::jmax (150, r.getHeight() - 170), juce::jmin (wanted, app.uiLowerH > 0 ? 100000 : r.getHeight() * (showMix ? 78 : 54) / 100));
            lowerHeightNow = h;
            auto b = r.removeFromBottom (h);
            divLower.setBounds (b.getX(), b.getY() - 3, b.getWidth(), 6);
            lowerTabs.setBounds (b.removeFromTop (37));
            for (juce::Component* c : std::initializer_list<juce::Component*> { &roll, &player, &comp, &mixer, &audioEd, &events, &smart, &score, &session, &flex }) c->setBounds (b);
        }
        tracks.setBounds (r);
        for (auto* d : { &divInspector, &divLibrary, &divLower }) if (d->isVisible()) d->toFront (false);
    }

    void paint (juce::Graphics& g) override { juce::ignoreUnused (g); }          // the gaps between the panels are left clear: the window material shows through

    // ---------- menus ----------
    /** The in-window Edit, Functions and View buttons open the same menus as the menu bar. */
    void showBarMenu (int index, juce::Rectangle<int> area)
    {
        auto m = menuForOld (index);
        NativeMenu::show (m, juce::PopupMenu::Options().withTargetScreenArea (area), [this, index] (int id) { if (id != 0) menuItemSelected (id, index); });
    }

    juce::StringArray getMenuBarNames() override { return { "File", "Edit", "Track", "Navigate", "Record", "Mix", "View", "Window", "Help" }; }
    /** The menu bar follows Logic's order: a Record menu sits between Navigate and Mix; the other menus keep their old numbering inside menuForOld. */
    juce::PopupMenu getMenuForIndex (int index, const juce::String& name) override { juce::ignoreUnused (index); return logicMenu (name); }
    /** The menu bar is Logic's: its structure, names and order come from the captured menus (LogicMenus.h); a command the app has is live, the rest are shown greyed out. */
    juce::PopupMenu logicMenu (const juce::String& menuName)
    {
        std::vector<const LogicMenuRow*> rows;
        for (auto& r : logicMenuRows) if (menuName == r.menu) rows.push_back (&r);
        size_t i = 0;
        std::function<juce::PopupMenu (int)> build = [&] (int depth)
        {
            juce::PopupMenu m;
            while (i < rows.size() && rows[i]->depth >= depth)
            {
                const auto* r = rows[i];
                if (r->depth > depth) { build (r->depth); continue; }
                ++i;
                if (juce::String (r->name) == "---") { m.addSeparator(); continue; }
                if (i < rows.size() && rows[i]->depth > depth) { auto sub = build (depth + 1); bool any = false; for (juce::PopupMenu::MenuItemIterator it (sub); it.next();) if (it.getItem().isEnabled && it.getItem().itemID != 0) any = true; m.addSubMenu (r->name, sub, any); continue; }
                if (r->cmd == -2) { m.addSectionHeader (r->name); continue; }
                juce::String nm (r->name); if (nm.startsWith ("Untitled 5")) nm = projectTitle() + nm.fromFirstOccurrenceOf ("Untitled 5", false, false);
                juce::PopupMenu::Item it (nm); it.itemID = r->cmd; it.isEnabled = r->cmd != 0 && logicEnabled (r->cmd); it.isTicked = r->cmd != 0 && logicTicked (r->cmd);
                it.shortcutKeyDescription = r->shortcut; if (it.itemID == 0) it.itemID = -1;
                m.addItem (it);
            }
            return m;
        };
        return build (0);
    }
    bool logicEnabled (int id)
    {
        switch (id)
        {
            case 10: return app.canUndo(); case 11: return app.canRedo();
            case 22: case 10423: case 19: return app.selectedTrack() != nullptr;
            case 17: case 10422: case 12: return app.selectedRegion() != nullptr || app.selectedTrack() != nullptr;
            default: return true;
        }
    }
    bool logicTicked (int id)
    {
        switch (id)
        {
            case 34: return app.showInspector; case 30: return app.showLibrary; case 31: return app.bottom == BottomPane::editor; case 32: return app.bottom == BottomPane::mixer;
            case 10450: return app.bottom == BottomPane::smart; case 10451: return app.bottom == BottomPane::events; case 10452: return app.bottom == BottomPane::score; case 10453: return app.bottom == BottomPane::audio;
            case 51: return app.showGlobal; case 38: return false;
            case 10535: return app.playMode == 0; case 10536: return app.playMode == 1; case 10537: return app.playMode == 2; case 10538: return app.playMode == 3;
            case 10539: case 10540: case 10541: case 10542: case 10543: case 10544: case 10545: return app.stopMode == id - 10539;
            case 10700: case 10701: case 10702: case 10703: case 10704: case 10705: return (int) app.song.pget ("midRecOff", 2) == id - 10700;
            case 10706: case 10707: case 10708: case 10709: case 10710: case 10711: return (int) app.song.pget ("midRecOn", 0) == id - 10706;
            case 10712: case 10713: case 10714: case 10715: return (int) app.song.pget ("recReplace", 0) == id - 10712;
            case 10716: case 10717: case 10718: return (int) app.song.pget ("audRecOff", 2) == id - 10716;
            case 10719: return (int) app.song.pget ("audRecOn", 0) == 0; case 10720: return (int) app.song.pget ("audRecOn", 0) == 4; case 10721: return (int) app.song.pget ("audRecOn", 0) == 5;
            case 10740: case 10741: case 10742: return (int) app.song.pget ("moveAuto", 0) == id - 10740;
            case 10743: return app.automationQuickAccess; case 10744: return app.autoselectParam; case 10747: return app.groupsActive; case 10750: return app.preFaderMeters; case 10796: return app.showHiddenTracks;
            case 10833: return app.showToolbar; case 10830: return showTabBar; case 10870: return app.inspQuickOpen; case 10871: case 10872: case 10873: return app.quickHelpMode == id - 10871;
            case 10860: case 10861: case 10862: case 10863: case 10864: case 10865: case 10866: return floaters.count (id) > 0;
            case 10600: return showControlBar; case 10546: return app.autoLocators; case 10560: return app.musicalGrid; case 10561: return app.quickPunch; case 10562: return app.autoInputMonitoring; case 10563: return app.lowLatencyMonitoring;
            case 10564: case 10565: case 10566: return app.recordButtonMode == id - 10564;
            case 10441: return app.song.countIn; case 10440: return ! app.song.countIn;
            default: return false;
        }
    }

    // ---- more of Logic's menu commands (ids 10500-10599) ----
    juce::File templatesDir() { auto d = Engine::dataDir().getChildFile ("Templates"); d.createDirectory(); return d; }
    juce::Rectangle<int> windowArea()
    {
        auto* top = getTopLevelComponent(); auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (top->getBounds());
        return d != nullptr ? d->userArea : top->getBounds();
    }
    juce::Rectangle<int> previousBounds; bool showControlBar = true, showTabBar = true;
    void placeWindow (juce::Rectangle<int> r) { auto* top = getTopLevelComponent(); previousBounds = top->getBounds(); top->setBounds (r); }
    /** Window > Move & Resize: a fraction of the screen. */
    void tileWindow (int id)
    {
        auto a = windowArea(); const int hw = a.getWidth() / 2, hh = a.getHeight() / 2;
        switch (id)
        {
            case 10590: placeWindow (a.withWidth (hw)); break;                                  // Left
            case 10591: placeWindow (a.withTrimmedLeft (hw)); break;                            // Right
            case 10592: placeWindow (a.withHeight (hh)); break;                                 // Top
            case 10593: placeWindow (a.withTrimmedTop (hh)); break;                             // Bottom
            case 10594: placeWindow (a.withWidth (hw).withHeight (hh)); break;                  // Top Left
            case 10595: placeWindow (a.withTrimmedLeft (hw).withHeight (hh)); break;            // Top Right
            case 10596: placeWindow (a.withWidth (hw).withTrimmedTop (hh)); break;              // Bottom Left
            case 10597: placeWindow (a.withTrimmedLeft (hw).withTrimmedTop (hh)); break;        // Bottom Right
            default: break;
        }
    }
    bool logicCommand2 (int id)
    {
        auto* r = app.selectedRegion(); auto* t = app.selectedTrack();
        switch (id)
        {
            case 10600: showControlBar = ! showControlBar; control.setVisible (showControlBar); resized(); menuItemsChanged(); return true;
            case 10610: case 10611: case 10612: case 10613: case 10614: case 10615: case 10616: case 10617:   // Help: Apple's pages for Logic Pro
            {
                static const char* const urls[] = { "https://support.apple.com/guide/logicpro/welcome/mac", "https://support.apple.com/guide/logicpro-instruments/welcome/mac", "https://support.apple.com/guide/logicpro-effects/welcome/mac", "https://support.apple.com/guide/logicpro-control-surfaces/welcome/mac",
                                                    "https://support.apple.com/guide/logicpro/whats-new/mac", "https://support.apple.com/logic-pro", "https://www.apple.com/logic-pro/", "https://discussions.apple.com/community/logic_pro" };
                juce::URL (urls[id - 10610]).launchInDefaultBrowser(); return true;
            }
            case 10620: case 10621: case 10622: case 10623: case 10624:   // Share: bounce the project, then hand the file over
            {
                auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ((app.projectFile.existsAsFile() ? app.projectFile.getFileNameWithoutExtension() : juce::String ("Untitled")) + ".wav");
                ExportOptions eo; if (! app.bounceNow (tmp, eo)) { AppState::showError ("Share", "The project could not be bounced."); return true; }
                if (id == 10620) overdubShareFile (tmp.getFullPathName(), 0); else if (id == 10621) overdubShareFile (tmp.getFullPathName(), 1);
                else { const char* appName = id == 10622 ? "Music" : id == 10623 ? "Voice Memos" : "GarageBand"; juce::ChildProcess p; p.start (juce::StringArray { "/usr/bin/open", "-a", appName, tmp.getFullPathName() }); }
                return true;
            }
            case 10630:   // Create Group: the selected track and the one below it share a new group
            {
                if (t == nullptr) return true; int g = 1; for (auto& tr : app.song.tracks) g = juce::jmax (g, tr.group + 1);
                app.setGroup (t->id, g); const int i = app.indexOfTrack (t->id); if (i >= 0 && i + 1 < (int) app.song.tracks.size() && app.song.tracks[(size_t) i + 1].kind != Track::Bus) app.setGroup (app.song.tracks[(size_t) i + 1].id, g);
                return true;
            }
            case 10501:   // Save A Copy As...
            {
                auto ch = std::make_shared<juce::FileChooser> ("Save a copy of the project", app.projectFile.existsAsFile() ? app.projectFile.getSiblingFile (app.projectFile.getFileNameWithoutExtension() + " copy.overdub") : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Copy.overdub"), "*.overdub");
                ch->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [this, ch] (const juce::FileChooser& c)
                { auto f = c.getResult(); if (f == juce::File()) return; f = f.withFileExtension ("overdub"); const auto keep = app.projectFile; const bool dirty = app.dirty; app.save (f); app.projectFile = keep; app.dirty = dirty; app.refresh(); });
                return true;
            }
            case 10502:   // Save as Template...
            {
                auto* w = new juce::AlertWindow ("Save as Template", "Name for the template:", juce::MessageBoxIconType::NoIcon); w->addTextEditor ("n", app.projectFile.getFileNameWithoutExtension());
                w->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey)); w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
                w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w] (int res) { const auto n = juce::File::createLegalFileName (w->getTextEditorContents ("n").trim()); if (res == 1 && n.isNotEmpty()) { const auto keep = app.projectFile; const bool dirty = app.dirty; app.save (templatesDir().getChildFile (n + ".overdub")); app.projectFile = keep; app.dirty = dirty; app.refresh(); } }), true);
                return true;
            }
            case 10503:   // New from Template...
            {
                juce::PopupMenu m; auto files = templatesDir().findChildFiles (juce::File::findFiles, false, "*.overdub"); files.sort();
                if (files.isEmpty()) m.addItem (-1, "No templates yet (File > Save as Template...)", false);
                for (int i = 0; i < files.size(); ++i) m.addItem (1 + i, files[i].getFileNameWithoutExtension());
                NativeMenu::show (m, juce::PopupMenu::Options(), [this, files] (int res) { if (res > 0 && app.open (files[res - 1])) { app.projectFile = juce::File(); app.dirty = true; app.refresh(); } });
                return true;
            }
            case 10504:   // Project Management > Rename...
            {
                if (! app.projectFile.existsAsFile()) { AppState::showError ("Rename", "Save the project first."); return true; }
                auto* w = new juce::AlertWindow ("Rename Project", {}, juce::MessageBoxIconType::NoIcon); w->addTextEditor ("n", app.projectFile.getFileNameWithoutExtension());
                w->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey)); w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
                w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w] (int res) { const auto n = juce::File::createLegalFileName (w->getTextEditorContents ("n").trim()); if (res == 1 && n.isNotEmpty() && n != app.projectFile.getFileNameWithoutExtension()) { auto dst = app.projectFile.getSiblingFile (n + app.projectFile.getFileExtension()); if (! dst.exists() && app.projectFile.moveFileTo (dst)) { app.projectFile = dst; app.addRecent (dst); app.refresh(); } } }), true);
                return true;
            }
            case 10510:   // New Track For Selected Regions: the selected region moves to a new track of the same kind
            {
                if (r == nullptr || t == nullptr) return true;
                const int rid = r->id, from = t->id; Region copy = *r; const int kind = t->kind;
                const int nid = app.addTrackOfKind (kind == Track::Audio ? Track::Audio : Track::Instrument, t->name + " 2");
                if (auto* src = app.song.track (from)) { app.begin(); src->regions.erase (std::remove_if (src->regions.begin(), src->regions.end(), [rid] (const Region& x) { return x.id == rid; }), src->regions.end()); }
                if (auto* dst = app.song.track (nid)) dst->regions.push_back (copy);
                app.changed(); return true;
            }
            case 10511: { app.begin(); for (auto& tr : app.song.tracks) if (tr.id != app.selTrack && tr.kind != Track::Bus) tr.hidden = true; app.changed(); return true; }   // Hide/Show Unselected Tracks (hides them)
            case 10513: case 10514: case 10515:    // Sort Tracks by Output Channel, Instrument Name, Used / Unused
                app.begin(); std::stable_sort (app.song.tracks.begin(), app.song.tracks.end(), [id] (const Track& a, const Track& b)
                { if (id == 10513) return a.output < b.output; if (id == 10514) return (a.hasInstrument ? a.instrument.name : juce::String()).compareNatural (b.hasInstrument ? b.instrument.name : juce::String(), false) < 0; return a.regions.empty() < b.regions.empty() ? false : (a.regions.empty() != b.regions.empty() && ! a.regions.empty()); });
                app.changed(); return true;
            case 10516:   // Assign Track Color...
            {
                if (t == nullptr) return true; juce::PopupMenu m; static const char* const names[] = { "Red", "Orange", "Yellow", "Green", "Teal", "Blue", "Indigo", "Purple", "Pink", "Grey" };
                for (int i = 0; i < 10; ++i) m.addItem (1 + i, names[i], true, t->colour % 10 == i);
                const int tid = t->id; NativeMenu::show (m, juce::PopupMenu::Options(), [this, tid] (int res) { if (res > 0) if (auto* tr = app.song.track (tid)) { app.begin(); tr->colour = res - 1; app.changed(); } });
                return true;
            }
            case 10517: if (t != nullptr) app.createStack ({ t->id }, false); return true;                                   // Create Track Stack...
            case 10518: if (t != nullptr && t->isStack) app.dissolveStack (t->id); return true;                                // Flatten Stack
            case 10519: if (t != nullptr && t->isStack) { auto m = app.stackMembers (t->id); app.dissolveStack (t->id); app.createStack (m, true); } return true;
            case 10530: if (r != nullptr) app.locate (r->start); return true;
            case 10531: if (r != nullptr) app.locate (r->start + r->length); return true;
            case 10532:   // Go To Marker Number...
            {
                auto* w = new juce::AlertWindow ("Go To Marker", "Marker number:", juce::MessageBoxIconType::NoIcon); w->addTextEditor ("n", "1");
                w->addButton ("Go", 1, juce::KeyPress (juce::KeyPress::returnKey)); w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
                w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w] (int res) { const int n = w->getTextEditorContents ("n").getIntValue(); if (res == 1 && n >= 1 && n <= (int) app.song.markers.size()) app.locate (app.song.markers[(size_t) (n - 1)].beat); }), true);
                return true;
            }
            case 10533:   // Rename Marker (the one at the playhead)
            {
                for (auto& mk : app.song.markers) if (std::abs (mk.beat - app.position()) < 0.01)
                {
                    const int mid = mk.id; auto* w = new juce::AlertWindow ("Rename Marker", {}, juce::MessageBoxIconType::NoIcon); w->addTextEditor ("n", mk.name);
                    w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey)); w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
                    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, mid] (int res) { const auto n = w->getTextEditorContents ("n").trim(); if (res == 1 && n.isNotEmpty()) for (auto& m2 : app.song.markers) if (m2.id == mid) { app.begin(); m2.name = n; app.changed(); break; } }), true);
                    break;
                }
                return true;
            }
            case 10534:   // Set Rounded Locators by Selection and Enable Cycle: to whole bars
            {
                if (r == nullptr) return true; const double bar = app.song.barBeats(); app.begin();
                app.song.cycleStart = std::floor (r->start / bar + 1.0e-6) * bar; app.song.cycleEnd = juce::jmax (app.song.cycleStart + bar, std::ceil ((r->start + r->length) / bar - 1.0e-6) * bar); app.song.cycleOn = true; app.changed(); return true;
            }
            case 10535: case 10536: case 10537: case 10538: app.playMode = id == 10535 ? 0 : id == 10536 ? 1 : id == 10537 ? 2 : 3; menuItemsChanged(); return true;     // Play Button Options
            case 10539: case 10540: case 10541: case 10542: case 10543: case 10544: case 10545: app.stopMode = id - 10539; menuItemsChanged(); return true;           // Stop Button Options
            case 10546: app.autoLocators = ! app.autoLocators; if (app.autoLocators && r != nullptr) { app.song.cycleStart = r->start; app.song.cycleEnd = r->start + r->length; app.song.cycleOn = true; app.changed(); } menuItemsChanged(); return true;
            case 10551: if (r != nullptr) { app.begin(); Marker mk; mk.id = app.song.newId(); mk.beat = r->start; mk.name = r->name.isNotEmpty() ? r->name : "Marker " + juce::String ((int) app.song.markers.size() + 1); app.song.markers.push_back (mk); app.changed(); } return true;
            case 10560: app.musicalGrid = ! app.musicalGrid; menuItemsChanged(); return true;
            case 10561: app.quickPunch = ! app.quickPunch; menuItemsChanged(); return true;
            case 10562: app.autoInputMonitoring = ! app.autoInputMonitoring; menuItemsChanged(); return true;
            case 10563: app.lowLatencyMonitoring = ! app.lowLatencyMonitoring; menuItemsChanged(); return true;
            case 10564: case 10565: case 10566: app.recordButtonMode = id - 10564; menuItemsChanged(); return true;
            case 10570: case 10571:   // Create 1 / 2 Automation Points at Region Borders (the fader position at that moment)
            {
                if (r == nullptr || t == nullptr) return true; app.begin(); const float v = std::cbrt (juce::jlimit (0.0f, 1.4f, t->volume) / 1.4f);
                auto put = [&] (double b) { for (auto& p : t->volAuto) if (std::abs (p.beat - b) < 1.0e-6) { p.value = v; return; } t->volAuto.push_back ({ b, v }); };
                put (r->start); if (id == 10571) put (r->start + r->length);
                std::sort (t->volAuto.begin(), t->volAuto.end(), [] (const AutoPoint& a, const AutoPoint& b) { return a.beat < b.beat; }); app.changed(); return true;
            }
            case 10572: case 10573:   // Delete All / Visible Automation on Selected Tracks
                if (t != nullptr) { app.begin(); t->volAuto.clear(); t->panAuto.clear(); if (id == 10572) t->sendAuto.clear(); app.changed(); } return true;
            case 10574:   // Delete Redundant Automation Points: a point on the straight line between its neighbours changes nothing
                if (t != nullptr) { app.begin(); for (auto* pts : { &t->volAuto, &t->panAuto }) { std::vector<AutoPoint> keep; for (size_t i = 0; i < pts->size(); ++i) { if (i > 0 && i + 1 < pts->size()) { auto& a = (*pts)[i - 1]; auto& b = (*pts)[i]; auto& c = (*pts)[i + 1]; const double u = (b.beat - a.beat) / juce::jmax (1.0e-9, c.beat - a.beat); if (std::abs (a.value + (c.value - a.value) * u - b.value) < 1.0e-4) continue; } keep.push_back ((*pts)[i]); } *pts = keep; } app.changed(); } return true;
            case 10575: if (t != nullptr) { app.begin(); t->volAuto.clear(); t->panAuto.clear(); t->sendAuto.clear(); app.changed(); } return true;
            case 10580: if (auto* peer = getPeer()) peer->setMinimised (true); return true;                                   // Minimize
            case 10581: { for (int i = 0; i < app.engine.windowCount(); ++i) app.engine.windowAt (i)->setMinimised (true); if (auto* peer = getPeer()) peer->setMinimised (true); return true; }     // Minimize All
            case 10582: case 10583: { auto* top = getTopLevelComponent(); if (previousBounds.isEmpty() || top->getBounds() != windowArea()) placeWindow (windowArea()); else { top->setBounds (previousBounds); } return true; }                       // Zoom (and Zoom All)
            case 10584: placeWindow (windowArea()); return true;                                                                // Fill
            case 10585: { auto* top = getTopLevelComponent(); previousBounds = top->getBounds(); top->centreWithSize (top->getWidth(), top->getHeight()); return true; }          // Center
            case 10586: if (! previousBounds.isEmpty()) { auto* top = getTopLevelComponent(); auto now = top->getBounds(); top->setBounds (previousBounds); previousBounds = now; } return true;      // Return to Previous Size
            case 10587: { for (int i = 0; i < app.engine.windowCount(); ++i) app.engine.windowAt (i)->toFront (false); getTopLevelComponent()->toFront (true); return true; }       // Bring All to Front
            case 10588: { for (int i = 0; i < app.engine.windowCount(); ++i) { auto* w = app.engine.windowAt (i); w->setTopLeftPosition (80 + 28 * i, 80 + 28 * i); w->toFront (false); } return true; }   // Arrange in Front: cascade
            case 10589: { auto& d = juce::Desktop::getInstance(); const int n = d.getNumComponents(); for (int i = 0; i < n; ++i) if (auto* c = d.getComponent (i)) if (c != getTopLevelComponent() && c->isVisible() && c->getWidth() > 100) { c->toFront (true); return true; } return true; }   // Cycle Through Windows
            case 10590: case 10591: case 10592: case 10593: case 10594: case 10595: case 10596: case 10597: tileWindow (id); return true;
            case 10598: app.bottom = BottomPane::editor; app.stepView = true; app.refresh(); return true;                                              // Open Step Sequencer
            default: return false;
        }
    }


    // ---- the rest of Logic's menu commands (ids 10700-10899) ----
    juce::Array<juce::Component*> otherWindows()
    {
        juce::Array<juce::Component*> v; auto& d = juce::Desktop::getInstance();
        for (int i = 0; i < d.getNumComponents(); ++i) if (auto* c = d.getComponent (i)) if (c != getTopLevelComponent() && c->isVisible() && c->getWidth() > 150 && c->getHeight() > 100 && c->isOnDesktop()) v.add (c);
        return v;
    }
    /** Window > Move & Resize pairs: this window on one side, the most recent other window on the other (or in quarters). */
    void tilePair (int id)
    {
        auto a = windowArea(); const int hw = a.getWidth() / 2, hh = a.getHeight() / 2; auto others = otherWindows(); auto* top = getTopLevelComponent(); previousBounds = top->getBounds();
        juce::Rectangle<int> mine, theirs; juce::Array<juce::Rectangle<int>> quarters;
        switch (id)
        {
            case 10840: mine = a.withWidth (hw); theirs = a.withTrimmedLeft (hw); break;                                                       // Left & Right
            case 10841: mine = a.withWidth (hw); quarters = { a.withTrimmedLeft (hw).withHeight (hh), a.withTrimmedLeft (hw).withTrimmedTop (hh) }; break;     // Left & Quarters
            case 10842: mine = a.withTrimmedLeft (hw); theirs = a.withWidth (hw); break;                                                       // Right & Left
            case 10843: mine = a.withTrimmedLeft (hw); quarters = { a.withWidth (hw).withHeight (hh), a.withWidth (hw).withTrimmedTop (hh) }; break;          // Right & Quarters
            case 10844: mine = a.withHeight (hh); theirs = a.withTrimmedTop (hh); break;                                                       // Top & Bottom
            case 10845: mine = a.withHeight (hh); quarters = { a.withTrimmedTop (hh).withWidth (hw), a.withTrimmedTop (hh).withTrimmedLeft (hw) }; break;    // Top & Quarters
            case 10846: mine = a.withTrimmedTop (hh); theirs = a.withHeight (hh); break;                                                       // Bottom & Top
            default: mine = a.withTrimmedTop (hh); quarters = { a.withHeight (hh).withWidth (hw), a.withHeight (hh).withTrimmedLeft (hw) }; break;          // Bottom & Quarters
        }
        top->setBounds (mine);
        if (quarters.isEmpty()) { if (others.size() > 0) others[0]->setBounds (theirs); }
        else for (int i = 0; i < quarters.size() && i < others.size(); ++i) others[i]->setBounds (quarters[i]);
    }
    juce::String projectTitle() { return app.projectFile.existsAsFile() ? app.projectFile.getFileNameWithoutExtension() : juce::String ("Untitled"); }

    bool logicCommand3 (int id)
    {
        auto* r = app.selectedRegion(); auto* t = app.selectedTrack();
        auto setP = [this] (const char* k, int v) { app.song.pset (k, v); app.dirty = true; menuItemsChanged(); };
        switch (id)
        {
            // ---- Record > Overlapping Recordings (radio groups kept with the project)
            case 10700: case 10701: case 10702: case 10703: case 10704: case 10705: setP ("midRecOff", id - 10700); return true;
            case 10706: case 10707: case 10708: case 10709: case 10710: case 10711: setP ("midRecOn", id - 10706); return true;
            case 10712: case 10713: case 10714: case 10715: setP ("recReplace", id - 10712); return true;
            case 10716: case 10717: case 10718: setP ("audRecOff", id - 10716); return true;
            case 10719: setP ("audRecOn", 0); return true; case 10720: setP ("audRecOn", 4); return true; case 10721: setP ("audRecOn", 5); return true;
            // ---- Mix > automation
            case 10730: case 10731: case 10732: case 10733:
            {
                app.begin(); const bool toRegion = id == 10730 || id == 10732, all = id >= 10732;
                for (auto& tr : app.song.tracks) { if (! all && tr.id != app.selTrack) continue; if (toRegion) LogicOps::trackToRegionAuto (app, tr, ! all); else LogicOps::regionToTrackAuto (tr, ! all); }
                app.changed(); return true;
            }
            case 10734: case 10735: if (r != nullptr && t != nullptr) { app.begin(); LogicOps::pointsEachParameter (app, *t, *r, id == 10735); app.changed(); } return true;
            case 10736: case 10737:
                if (r != nullptr && t != nullptr)
                {
                    app.begin(); auto& pts = t->autoView == 1 ? t->panAuto : t->volAuto; const float v = t->autoView == 1 ? t->pan : std::cbrt (juce::jlimit (0.0f, 1.4f, t->volume) / 1.4f);
                    LogicOps::putPoint (pts, r->start, v); if (id == 10737) LogicOps::putPoint (pts, r->start + r->length, v); app.changed();
                }
                return true;
            case 10738: LogicOps::fadeOutMain (app, juce::jmax (4.0, app.song.barBeats())); return true;
            case 10739: if (t != nullptr) { app.begin(); LogicOps::deleteOrphaned (app, *t); app.changed(); } return true;
            case 10740: case 10741: case 10742: setP ("moveAuto", id - 10740); return true;
            case 10743: app.automationQuickAccess = ! app.automationQuickAccess; if (app.automationQuickAccess) { app.showAutomation = true; app.refresh(); } menuItemsChanged(); return true;
            case 10744: app.autoselectParam = ! app.autoselectParam; menuItemsChanged(); return true;
            case 10745:
                FormWindow::show ("Automation Settings", {
                    FormRow::heading ("Moving regions"), FormRow::choice ("Move track automation with regions", { "Never", "Always", "Ask (hold Option)" }, [this] { return (int) app.song.pget ("moveAuto", 0); }, [this] (int v) { app.song.pset ("moveAuto", v); app.dirty = true; }),
                    FormRow::heading ("Reading and writing"), FormRow::toggle ("Autoselect automation parameter in Read mode", [this] { return app.autoselectParam; }, [this] (bool b) { app.autoselectParam = b; }),
                    FormRow::toggle ("Enable Automation Quick Access", [this] { return app.automationQuickAccess; }, [this] (bool b) { app.automationQuickAccess = b; }),
                    FormRow::toggle ("Crossfade overlapping audio regions", [this] { return app.song.autoCrossfade; }, [this] (bool b) { app.song.autoCrossfade = b; app.changed(); }) });
                return true;
            case 10746:
            {
                std::vector<FormRow> rows; rows.push_back (FormRow::heading ("What the tracks of a group share"));
                for (const char* k : { "grpVolume", "grpMute", "grpSolo", "grpArm" })
                {
                    const juce::String key (k), label = key == "grpVolume" ? "Volume" : key == "grpMute" ? "Mute" : key == "grpSolo" ? "Solo" : "Record arm";
                    rows.push_back (FormRow::toggle (label, [this, key] { return (bool) app.song.pget (key, true); }, [this, key] (bool b) { app.song.pset (key, b); app.dirty = true; }));
                }
                rows.push_back (FormRow::info ("Set a track's group in the channel strip; tracks of one group move together for the settings that are on."));
                FormWindow::show ("Group Settings", std::move (rows)); return true;
            }
            case 10747: app.groupsActive = ! app.groupsActive; if (app.groupsActive) app.linkGroups(); menuItemsChanged(); return true;
            case 10748:   // I/O Labels
            {
                std::vector<FormRow> rows; rows.push_back (FormRow::heading ("Names shown for the outputs"));
                rows.push_back (FormRow::text ("Main output", [this] { return app.song.pget ("ioMain", "St Out").toString(); }, [this] (const juce::String& s) { app.song.pset ("ioMain", s.isEmpty() ? "St Out" : s); app.dirty = true; app.refresh(); }));
                for (auto& tr : app.song.tracks) if (tr.kind == Track::Bus && ! tr.isStack) { const int tid = tr.id; rows.push_back (FormRow::text ("Bus: " + tr.name, [this, tid] { auto* x = app.song.track (tid); return x != nullptr ? x->name : juce::String(); }, [this, tid] (const juce::String& s) { if (auto* x = app.song.track (tid)) if (s.isNotEmpty()) { x->name = s; app.dirty = true; app.refresh(); } })); }
                FormWindow::show ("I/O Labels", std::move (rows)); return true;
            }
            case 10749:   // I/O Assignments: which pair of the audio device the main output plays on
            {
                auto* dev = app.engine.deviceManager.getCurrentAudioDevice(); juce::StringArray pairs; juce::Array<int> first;
                if (dev != nullptr) { auto names = dev->getOutputChannelNames(); for (int i = 0; i + 1 < names.size(); i += 2) { pairs.add (names[i] + " + " + names[i + 1]); first.add (i); } }
                if (pairs.isEmpty()) { AppState::showError ("I/O Assignments", "No audio output device is open."); return true; }
                int cur = 0; { auto setup = app.engine.deviceManager.getAudioDeviceSetup(); const int f = setup.outputChannels.findNextSetBit (0); for (int i = 0; i < first.size(); ++i) if (first[i] == f) cur = i; }
                FormWindow::show ("I/O Assignments", { FormRow::heading ("Main output (stereo)"), FormRow::choice ("Plays on", pairs, [cur] { return cur; }, [this, first] (int i)
                    { auto setup = app.engine.deviceManager.getAudioDeviceSetup(); setup.useDefaultOutputChannels = false; setup.outputChannels.clear(); setup.outputChannels.setBit (first[i]); setup.outputChannels.setBit (first[i] + 1); app.engine.deviceManager.setAudioDeviceSetup (setup, true); }),
                    FormRow::info ("The audio interface's other outputs stay free for other uses.") });
                return true;
            }
            case 10750: app.preFaderMeters = ! app.preFaderMeters; app.refresh(); menuItemsChanged(); return true;
            case 10751:   // Dolby Atmos: the bed the project is mixed for, used by Project as Spatial Audio
                FormWindow::show ("Dolby Atmos", { FormRow::heading ("Speaker layout (bed)"), FormRow::choice ("Layout", { "Stereo", "5.1", "7.1", "7.1.2", "7.1.4" }, [this] { return (int) app.song.pget ("atmosLayout", 4); }, [this] (int v) { app.song.pset ("atmosLayout", v); app.dirty = true; }),
                    FormRow::heading ("Renderer"), FormRow::toggle ("Add a binaural monitoring mix to the export", [this] { return (bool) app.song.pget ("atmosBinaural", true); }, [this] (bool b) { app.song.pset ("atmosBinaural", b); app.dirty = true; }),
                    FormRow::info ("File > Export > Project as Spatial Audio... writes the project as a multichannel file in this layout; each track is placed by its pan.") });
                return true;
            case 10752:   // control surface settings (Mackie Control style)
            {
                auto outs = juce::MidiOutput::getAvailableDevices(); juce::StringArray names { "Off" }; for (auto& d : outs) names.add (d.name);
                int cur = 0; for (int i = 0; i < outs.size(); ++i) if (app.surfaceDevice == outs[i].identifier) cur = i + 1;
                FormWindow::show ("Control Surface Settings", { FormRow::heading ("Mackie Control compatible surface"), FormRow::choice ("MIDI port", names, [cur] { return cur; }, [this, outs] (int i) { menuItemSelected (i == 0 ? 9500 : 9501 + (i - 1), 0); }),
                    FormRow::info ("Faders, mute, solo, record arm, pan and transport follow the surface. EuControl itself (Avid) runs as its own application and is not needed.") });
                return true;
            }
            // ---- Track
            case 10790: { juce::PopupMenu m; m.addItem (27, "Drummer"); m.addItem (28, "Bass Player"); m.addItem (29, "Keyboard Player"); NativeMenu::show (m, juce::PopupMenu::Options(), [this] (int res) { if (res > 0) menuItemSelected (res, 0); }); return true; }
            case 10791:   // New External MIDI Track
            {
                auto outs = juce::MidiOutput::getAvailableDevices(); juce::StringArray names { "None" }; for (auto& d : outs) names.add (d.name); auto dev = std::make_shared<int> (0), ch = std::make_shared<int> (1);
                FormWindow::show ("New External MIDI Track", { FormRow::heading ("Where the notes go"), FormRow::choice ("MIDI device", names, [dev] { return *dev; }, [dev] (int v) { *dev = v; }), FormRow::number ("MIDI channel (1-16)", 1, 16, [ch] { return *ch; }, [ch] (int v) { *ch = v; }),
                    FormRow::button ("Create Track", [this, outs, dev, ch] { const int nid = app.addTrackOfKind (Track::Instrument, "External MIDI"); if (auto* tr = app.song.track (nid)) { tr->midiOutDevice = *dev > 0 ? outs[*dev - 1].identifier : juce::String(); tr->midiOutChannel = *ch; app.changed(); } }) });
                return true;
            }
            case 10792:   // New Track For Overlapped Regions: regions that lie on top of each other each get their own track
            {
                if (t == nullptr) return true; const int tid = t->id; std::vector<int> moved;
                for (auto& a : t->regions) for (auto& b : t->regions) if (a.id < b.id && a.start < b.start + b.length - 1.0e-9 && b.start < a.start + a.length - 1.0e-9 && std::find (moved.begin(), moved.end(), b.id) == moved.end()) moved.push_back (b.id);
                app.begin(); for (int rid : moved) LogicOps::toNewTrack (app, tid, rid, false); app.changed(); return true;
            }
            case 10793:   // Configure Global Tracks
                FormWindow::show ("Configure Global Tracks", { FormRow::heading ("Shown under the ruler"), FormRow::toggle ("Marker track", [this] { return (bool) app.song.pget ("glMarkers", true); }, [this] (bool b) { app.song.pset ("glMarkers", b); app.refresh(); }),
                    FormRow::toggle ("Tempo track", [this] { return (bool) app.song.pget ("glTempo", true); }, [this] (bool b) { app.song.pset ("glTempo", b); app.refresh(); }), FormRow::toggle ("Signature track", [this] { return (bool) app.song.pget ("glSig", true); }, [this] (bool b) { app.song.pset ("glSig", b); app.refresh(); }),
                    FormRow::toggle ("Chord track", [this] { return (bool) app.song.pget ("glChord", true); }, [this] (bool b) { app.song.pset ("glChord", b); app.refresh(); }), FormRow::toggle ("Show the global tracks", [this] { return app.showGlobal; }, [this] (bool b) { app.showGlobal = b; app.refresh(); }) });
                return true;
            case 10794:   // Show Single Global Track
            { juce::PopupMenu m; m.addItem (1, "Markers"); m.addItem (2, "Tempo"); m.addItem (3, "Signature"); m.addItem (4, "Chords");
              NativeMenu::show (m, juce::PopupMenu::Options(), [this] (int res) { if (res < 1) return; app.song.pset ("glMarkers", res == 1); app.song.pset ("glTempo", res == 2); app.song.pset ("glSig", res == 3); app.song.pset ("glChord", res == 4); app.showGlobal = true; app.refresh(); }); return true; }
            case 10795:   // Track Alternatives
            {
                if (t == nullptr) return true; const int tid = t->id; juce::PopupMenu m; m.addItem (1, "Create Alternative"); m.addItem (2, "Duplicate Alternative", ! t->altNames.empty() || true); m.addItem (3, "Delete Alternative", t->altNames.size() > 1);
                if (! t->altNames.empty()) { m.addSeparator(); for (int i = 0; i < (int) t->altNames.size(); ++i) m.addItem (10 + i, t->altNames[(size_t) i], true, i == t->altActive); }
                NativeMenu::show (m, juce::PopupMenu::Options(), [this, tid] (int res) { if (res == 1) LogicOps::createAlt (app, tid, false); else if (res == 2) LogicOps::createAlt (app, tid, true); else if (res == 3) LogicOps::deleteAlt (app, tid); else if (res >= 10) LogicOps::switchAlt (app, tid, res - 10); });
                return true;
            }
            case 10796: app.showHiddenTracks = ! app.showHiddenTracks; app.refresh(); menuItemsChanged(); return true;
            case 10797: case 10798:   // Sort Tracks by MIDI Channel / Audio Channel
                app.begin(); std::stable_sort (app.song.tracks.begin(), app.song.tracks.end(), [id] (const Track& a, const Track& b) { return id == 10797 ? a.midiOutChannel < b.midiOutChannel : a.input < b.input; }); app.changed(); return true;
            case 10799:   // Assign Track Icon...
            {
                if (t == nullptr) return true; const int tid = t->id; juce::PopupMenu m; static const char* const names[] = { "Keyboard", "Drum Kit", "Guitar", "Bass", "Microphone", "Strings", "Brass", "Synth", "Piano", "Speaker", "Waveform", "Note" };
                for (int i = 0; i < 12; ++i) m.addItem (1 + i, names[i], true, t->icon % 12 == i);
                NativeMenu::show (m, juce::PopupMenu::Options(), [this, tid] (int res) { if (res > 0) if (auto* tr = app.song.track (tid)) { app.begin(); tr->icon = res - 1; app.changed(); } }); return true;
            }
            case 10800:   // Configure Track Header
                FormWindow::show ("Configure Track Header", { FormRow::heading ("Shown in each track header"), FormRow::toggle ("Track number", [this] { return (bool) app.song.pget ("thNumber", true); }, [this] (bool b) { app.song.pset ("thNumber", b); app.refresh(); }),
                    FormRow::toggle ("Track icon", [this] { return (bool) app.song.pget ("thIcon", true); }, [this] (bool b) { app.song.pset ("thIcon", b); app.refresh(); }), FormRow::toggle ("Record enable and input monitoring", [this] { return (bool) app.song.pget ("thRec", true); }, [this] (bool b) { app.song.pset ("thRec", b); app.refresh(); }),
                    FormRow::toggle ("Volume slider", [this] { return (bool) app.song.pget ("thVol", true); }, [this] (bool b) { app.song.pset ("thVol", b); app.refresh(); }), FormRow::toggle ("Pan knob", [this] { return (bool) app.song.pget ("thPan", true); }, [this] (bool b) { app.song.pset ("thPan", b); app.refresh(); }) });
                return true;
            // ---- View
            case 10830: showTabBar = ! showTabBar; resized(); menuItemsChanged(); return true;                                             // Show Tab Bar
            case 10831:   // Show All Tabs
            { juce::PopupMenu m; const char* const nm[] = { "Editor", "Mixer", "Audio Track Editor", "Event List", "Smart Controls", "Score", "Step Sequencer", "Flex" }; const BottomPane ps[] = { BottomPane::editor, BottomPane::mixer, BottomPane::audio, BottomPane::events, BottomPane::smart, BottomPane::score, BottomPane::editor, BottomPane::flex };
              for (int i = 0; i < 8; ++i) m.addItem (1 + i, nm[i], true, app.bottom == ps[i]);
              NativeMenu::show (m, juce::PopupMenu::Options(), [this, ps] (int res) { if (res > 0) { app.bottom = ps[res - 1]; app.refresh(); } }); return true; }
            case 10832:   // Customize Control Bar and Display
                FormWindow::show ("Customize Control Bar and Display", { FormRow::heading ("Control bar"), FormRow::toggle ("Show the control bar", [this] { return showControlBar; }, [this] (bool b) { showControlBar = b; control.setVisible (b); resized(); }),
                    FormRow::toggle ("Show the time display (LCD)", [this] { return (bool) app.song.pget ("cbLcd", true); }, [this] (bool b) { app.song.pset ("cbLcd", b); app.refresh(); control.repaint(); }),
                    FormRow::toggle ("Show the transport buttons", [this] { return (bool) app.song.pget ("cbTransport", true); }, [this] (bool b) { app.song.pset ("cbTransport", b); app.refresh(); control.repaint(); }),
                    FormRow::toggle ("Show the cycle, metronome and count-in buttons", [this] { return (bool) app.song.pget ("cbModes", true); }, [this] (bool b) { app.song.pset ("cbModes", b); app.refresh(); control.repaint(); }) });
                return true;
            case 10833: app.showToolbar = ! app.showToolbar; tracks.resized(); app.refresh(); menuItemsChanged(); return true;
            case 10834:
                FormWindow::show ("Customize Toolbar", { FormRow::heading ("Tools in the tracks toolbar"), FormRow::toggle ("Show the toolbar", [this] { return app.showToolbar; }, [this] (bool b) { app.showToolbar = b; app.refresh(); }),
                    FormRow::toggle ("Snap and drag menus", [this] { return (bool) app.song.pget ("tbSnap", true); }, [this] (bool b) { app.song.pset ("tbSnap", b); app.refresh(); }), FormRow::toggle ("Flex button", [this] { return (bool) app.song.pget ("tbFlex", true); }, [this] (bool b) { app.song.pset ("tbFlex", b); app.refresh(); }) });
                return true;
            case 10835: if (videoWindow != nullptr) { videoWindow->setVisible (! videoWindow->isVisible()); if (videoWindow->isVisible()) videoWindow->toFront (true); } else menuItemSelected (9600, 0); return true;
            // ---- Window
            case 10840: case 10841: case 10842: case 10843: case 10844: case 10845: case 10846: case 10847: tilePair (id); return true;
            case 10848: if (auto* peer = getPeer()) peer->setFullScreen (! peer->isFullScreen()); return true;                                  // Full Screen Tile
            case 10849: if (! previousBounds.isEmpty()) getTopLevelComponent()->setBounds (previousBounds); return true;                        // Remove Window from Set
            case 10850: case 10851: { auto o = otherWindows(); if (o.isEmpty()) { getTopLevelComponent()->toFront (true); return true; } auto* w = id == 10850 ? o.getLast() : o.getFirst(); w->toFront (true); return true; }     // Show Previous / Next Tab
            case 10852: if (app.bottom == BottomPane::mixer) menuItemSelected (60, 0); else menuItemSelected (61, 0); return true;                 // Move Tab to New Window
            case 10853: { if (mixerWinOpen()) menuItemSelected (60, 0); if (rollWinOpen()) menuItemSelected (61, 0); return true; }               // Merge All Windows
            case 10854: getTopLevelComponent()->toFront (true); return true;
            // ---- Help
            case 10870: app.inspQuickOpen = ! app.inspQuickOpen; app.refresh(); menuItemsChanged(); return true;
            case 10871: case 10872: case 10873: app.quickHelpMode = id - 10871; tooltips.reset (); floaters.erase (10880); if (app.quickHelpMode == 2) tooltips = std::make_unique<juce::TooltipWindow> (this, 400); if (app.quickHelpMode == 1) openFloater (10880); menuItemsChanged(); return true;
            case 10874:   // Create Support Profile: a zip of the logs and the settings that matter for a bug report
            {
                auto zipF = juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile ("Overdub Support Profile.zip"); juce::ZipFile::Builder zb;
                auto info = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("overdub-system.txt"); juce::String txt;
                txt << "Overdub Studio support profile\n" << juce::SystemStats::getOperatingSystemName() << "\n" << juce::SystemStats::getCpuModel() << ", " << juce::SystemStats::getNumCpus() << " cores, " << juce::SystemStats::getMemorySizeInMegabytes() << " MB\n";
                if (auto* dev = app.engine.deviceManager.getCurrentAudioDevice()) txt << "Audio: " << dev->getName() << " " << dev->getCurrentSampleRate() << " Hz, buffer " << dev->getCurrentBufferSizeSamples() << "\n";
                txt << "Tracks: " << app.song.tracks.size() << "\n"; info.replaceWithText (txt); zb.addFile (info, 9, "system.txt");
                for (auto& f : Engine::dataDir().findChildFiles (juce::File::findFiles, false, "*.txt;*.log")) zb.addFile (f, 9, f.getFileName());
                { juce::FileOutputStream os (zipF); if (os.openedOk()) { os.setPosition (0); os.truncate(); zb.writeToStream (os, nullptr); } } zipF.revealToUser(); return true;
            }
            default: return false;
        }
    }
    bool mixerWinOpen() const { return mixerWindow != nullptr; } bool rollWinOpen() const { return rollWindow != nullptr; }
    std::unique_ptr<juce::TooltipWindow> tooltips;


    // ---- File, Navigate and bounce commands (ids 10760-10829) ----
    std::shared_ptr<juce::FileChooser> keepChooser;
    void pick (const juce::String& title, const juce::String& pattern, std::function<void (juce::File)> then, bool save = false, juce::String defName = {})
    {
        auto start = app.projectFile.existsAsFile() ? app.projectFile.getParentDirectory() : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
        keepChooser = std::make_shared<juce::FileChooser> (title, defName.isNotEmpty() ? start.getChildFile (defName) : start, pattern);
        keepChooser->launchAsync ((save ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting : juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles), [then, c = keepChooser] (const juce::FileChooser& fc) { auto f = fc.getResult(); if (f != juce::File()) then (f); });
    }
    void pickFolder (const juce::String& title, std::function<void (juce::File)> then)
    {
        keepChooser = std::make_shared<juce::FileChooser> (title, app.projectFile.existsAsFile() ? app.projectFile.getParentDirectory() : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory));
        keepChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [then, c = keepChooser] (const juce::FileChooser& fc) { auto f = fc.getResult(); if (f != juce::File()) then (f); });
    }
    juce::File movieSource() { return videoWindow != nullptr ? videoWindow->movieFile : juce::File(); }
    void sceneMarkers (bool create, int range)
    {
        const auto mv = movieSource(); auto* r = app.selectedRegion(); const auto m = app.song.map();
        double a = 0, b = 0;   // seconds
        const double movieLen = videoWindow != nullptr ? videoWindow->durationSec() : 0.0;
        auto regionSpan = [&] { if (r != nullptr) { a = m.secondsAtBeat (r->start); b = m.secondsAtBeat (r->start + r->length); return true; } return false; };
        auto cycleSpan = [&] { if (app.song.cycleOn) { a = m.secondsAtBeat (app.song.cycleStart); b = m.secondsAtBeat (app.song.cycleEnd); return true; } return false; };
        switch (range) { case 0: if (! regionSpan() && ! cycleSpan()) { a = 0; b = movieLen; } break; case 1: if (! regionSpan()) { a = 0; b = movieLen; } break; case 2: if (! cycleSpan()) { a = 0; b = movieLen; } break; case 3: if (! regionSpan()) return; break; default: a = 0; b = movieLen; break; }
        if (! create)
        {
            app.begin(); auto& v = app.song.markers; const double b0 = m.beatAtSeconds (a), b1 = m.beatAtSeconds (b);
            v.erase (std::remove_if (v.begin(), v.end(), [&] (const Marker& k) { return k.name.startsWith ("Scene ") && (range == 4 || (k.beat >= b0 - 1.0e-6 && k.beat <= b1 + 1.0e-6)); }), v.end()); app.changed(); return;
        }
        if (! mv.existsAsFile()) { AppState::showError ("Scene cut markers", "Open a movie first (File > Movie > Open Movie...)."); return; }
        const auto cuts = overdubDetectScenes (mv.getFullPathName(), a, b); app.begin(); int n = 0;
        for (double s : cuts) { Marker mk; mk.id = app.song.newId(); mk.beat = m.beatAtSeconds (s - (videoWindow != nullptr ? videoWindow->offsetSec : 0.0)); if (mk.beat < 0) continue; mk.name = "Scene " + juce::String (++n); app.song.markers.push_back (mk); }
        app.changed(); AppState::showError ("Scene cut markers", juce::String (n) + " scene cuts found.");
    }
    bool logicCommand4 (int id)
    {
        auto* r = app.selectedRegion(); auto* t = app.selectedTrack();
        switch (id)
        {
            case 10760:   // Import Project Settings...
                pick ("Take the settings of a project", "*.overdub", [this] (juce::File f)
                {
                    auto v = juce::JSON::parse (f); Song s; if (! v.isObject() || ! Song::fromVar (v, s, f.getParentDirectory())) { AppState::showError ("Import Project Settings", "The file is not an Overdub project."); return; }
                    app.begin(); app.song.tempo = s.tempo; app.song.sigNum = s.sigNum; app.song.sigDen = s.sigDen; app.song.key = s.key; app.song.minor = s.minor; app.song.transpose = s.transpose; app.song.tempoPoints = s.tempoPoints; app.song.sigPoints = s.sigPoints; app.song.prefs = s.prefs; app.changed();
                });
                return true;
            case 10761:   // Page Setup...
                FormWindow::show ("Page Setup", { FormRow::heading ("Printed and exported scores"), FormRow::choice ("Paper", { "A4", "US Letter", "A3" }, [this] { return (int) app.song.pget ("pgPaper", 0); }, [this] (int v) { app.song.pset ("pgPaper", v); app.dirty = true; }),
                    FormRow::toggle ("Landscape", [this] { return (bool) app.song.pget ("pgLandscape", false); }, [this] (bool b) { app.song.pset ("pgLandscape", b); app.dirty = true; }) });
                return true;
            case 10763: if (movieSource().existsAsFile()) movieSource().revealToUser(); return true;
            case 10764:   // Move Movie Files out of Project...
                pickFolder ("Move the movie to this folder", [this] (juce::File dir)
                {
                    const auto mv = movieSource(); if (! mv.existsAsFile()) { AppState::showError ("Movie", "No movie is open."); return; }
                    auto dst = dir.getChildFile (mv.getFileName()); if (mv.copyFileTo (dst) && videoWindow != nullptr) { if (app.projectFile.existsAsFile() && mv.isAChildOf (app.projectFile.getParentDirectory())) mv.deleteFile(); videoWindow->open (dst, nullptr); }
                });
                return true;
            case 10765:   // Import Audio from Movie
            {
                auto go = [this] (juce::File mv)
                {
                    juce::AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (mv)); if (rd == nullptr) { AppState::showError ("Import Audio from Movie", "The movie has no sound that could be read."); return; }
                    auto dir = Engine::dataDir().getChildFile ("Imported"); dir.createDirectory(); auto out = dir.getChildFile (mv.getFileNameWithoutExtension() + " (audio).wav"); juce::WavAudioFormat wav;
                    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (out.createOutputStream().release(), rd->sampleRate, rd->numChannels, 24, {}, 0)); if (w == nullptr) return;
                    w->writeFromAudioReader (*rd, 0, -1); w.reset(); const int tid = app.addTrackOfKind (Track::Audio, mv.getFileNameWithoutExtension()); app.importAudio (out, tid, 0.0); app.changed();
                };
                if (movieSource().existsAsFile()) go (movieSource()); else pick ("Choose a movie", "*.mov;*.mp4;*.m4v", go);
                return true;
            }
            case 10766:   // Export Audio to Movie...
            {
                const auto mv = movieSource(); if (! mv.existsAsFile()) { AppState::showError ("Export Audio to Movie", "Open a movie first."); return true; }
                pick ("Save the movie with the project's sound", "*.mov", [this, mv] (juce::File f)
                {
                    auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("overdub-movie-mix.wav"); ExportOptions eo; eo.wholeSong = true;
                    if (! app.bounceNow (tmp, eo)) { AppState::showError ("Export Audio to Movie", "The project could not be bounced."); return; }
                    if (! overdubMuxMovie (mv.getFullPathName(), tmp.getFullPathName(), f.withFileExtension ("mov").getFullPathName())) AppState::showError ("Export Audio to Movie", "The movie could not be written."); tmp.deleteFile();
                }, true, mv.getFileNameWithoutExtension() + " mixed.mov");
                return true;
            }
            case 10767:   // Import > Logic Projects...
                pick ("Choose a Logic Pro project", "*.logicx", [this] (juce::File f)
                {
                    auto res = Interchange::importLogicPackage (f); if (! res.ok) { AppState::showError ("Import", res.error); return; }
                    app.begin(); for (auto tr : res.song.tracks) { tr.id = app.song.newId(); for (auto& rg : tr.regions) rg.id = app.song.newId(); app.song.tracks.push_back (tr); } app.changed(); AppState::showError ("Logic project imported", res.notes.joinIntoString ("\n\n"));
                });
                return true;
            case 10768:   // Import > Live Loops Grid...
                pick ("Take the Live Loops grid of a project", "*.overdub", [this] (juce::File f)
                {
                    auto v = juce::JSON::parse (f); Song s; if (! v.isObject() || ! Song::fromVar (v, s, f.getParentDirectory())) { AppState::showError ("Import Live Loops Grid", "The file is not an Overdub project."); return; }
                    app.begin(); int n = 0; for (auto& src : s.tracks) { if (src.cells.empty()) continue; int tid = 0; for (auto& d : app.song.tracks) if (d.name == src.name && d.kind == src.kind) tid = d.id; if (tid == 0) tid = app.addTrackOfKind (src.kind, src.name);
                        if (auto* d = app.song.track (tid)) for (auto c : src.cells) { c.id = app.song.newId(); std::erase_if (d->cells, [&] (const Region& x) { return x.scene == c.scene; }); d->cells.push_back (c); ++n; } }
                    app.changed(); AppState::showError ("Live Loops", juce::String (n) + " cells imported.");
                });
                return true;
            case 10769: pick ("Import MusicXML", "*.musicxml;*.xml", [this] (juce::File f) { juce::String rep; LogicIO::importMusicXml (app, f, rep); AppState::showError ("MusicXML", rep); }); return true;
            case 10770: pick ("Import Final Cut Pro XML", "*.fcpxml;*.xml", [this] (juce::File f) { juce::String rep; LogicIO::importFcpXml (app, f, rep); AppState::showError ("Final Cut Pro XML", rep); }); return true;
            case 10771: pick ("Import AAF", "*.aaf", [this] (juce::File f) { juce::String rep; LogicIO::importAafMedia (app, f, rep); AppState::showError ("AAF", rep); }); return true;
            case 10772: pick ("Create Project from ADM BWF", "*.wav;*.bwf", [this] (juce::File f) { juce::String rep; LogicIO::importAdmBwf (app, f, rep); AppState::showError ("ADM BWF", rep); }); return true;
            case 10773:   // Export > Region/Cell to Loop Library...
            {
                if (r == nullptr) { AppState::showError ("Loop Library", "Select a region first."); return true; }
                auto dir = juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Overdub Loops"); dir.createDirectory(); const int rid = r->id;
                const auto out = dir.getChildFile (juce::File::createLegalFileName ((r->name.isNotEmpty() ? r->name : juce::String ("Loop")) + ".wav"));
                if (LogicOps::renderRegion (app, rid, out)) AppState::showError ("Loop Library", "Saved to " + out.getFullPathName() + ". It appears in the Loop Browser."); return true;
            }
            case 10774:   // Regions as Audio Files...
                pickFolder ("Write the regions into this folder", [this] (juce::File dir)
                {
                    int n = 0; for (auto& tr : app.song.tracks) { if (tr.id != app.selTrack && app.selRegion == 0) continue; for (auto& rg : std::vector<Region> (tr.regions)) { if (app.selRegion != 0 && rg.id != app.selRegion) continue; if (rg.isTake) continue; if (LogicOps::renderRegion (app, rg.id, dir.getChildFile (juce::File::createLegalFileName (tr.name + " - " + (rg.name.isNotEmpty() ? rg.name : "Region " + juce::String (rg.id)) + ".wav")))) ++n; } }
                    AppState::showError ("Regions as Audio Files", juce::String (n) + " files written.");
                });
                return true;
            case 10775:   // Audio Files As...: converts the selected audio region's file
            {
                if (r == nullptr || ! r->isAudio()) { AppState::showError ("Audio Files As", "Select an audio region."); return true; }
                const auto src = juce::File (r->file); juce::PopupMenu m; m.addItem (1, "WAV"); m.addItem (2, "AIFF"); m.addItem (3, "FLAC");
                NativeMenu::show (m, juce::PopupMenu::Options(), [this, src] (int fmt)
                {
                    if (fmt < 1) return; const char* ext = fmt == 1 ? "wav" : fmt == 2 ? "aif" : "flac";
                    pick ("Save the converted file", juce::String ("*.") + ext, [src, fmt] (juce::File dst)
                    {
                        juce::AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (src)); if (rd == nullptr) return;
                        std::unique_ptr<juce::AudioFormat> f2; if (fmt == 1) f2 = std::make_unique<juce::WavAudioFormat>(); else if (fmt == 2) f2 = std::make_unique<juce::AiffAudioFormat>(); else f2 = std::make_unique<juce::FlacAudioFormat>();
                        dst = dst.withFileExtension (fmt == 1 ? "wav" : fmt == 2 ? "aif" : "flac"); dst.deleteFile(); std::unique_ptr<juce::AudioFormatWriter> w (f2->createWriterFor (dst.createOutputStream().release(), rd->sampleRate, rd->numChannels, 24, {}, 0)); if (w != nullptr) w->writeFromAudioReader (*rd, 0, -1);
                    }, true, src.getFileNameWithoutExtension() + "." + ext);
                });
                return true;
            }
            case 10776:   // Selection as Audio File...
                if (r == nullptr) { AppState::showError ("Selection as Audio File", "Select a region first."); return true; }
                pick ("Save the selection as audio", "*.wav", [this, rid = r->id] (juce::File f) { if (! LogicOps::renderRegion (app, rid, f.withFileExtension ("wav"))) AppState::showError ("Selection as Audio File", "It could not be rendered."); }, true, (r->name.isNotEmpty() ? r->name : juce::String ("Selection")) + ".wav");
                return true;
            case 10778:   // Project as AAF File: the media goes out as one folder of files with an OpenTimelineIO / FCPXML description, which AAF-capable editors take
                pickFolder ("Write the AAF-ready folder here", [this] (juce::File dir)
                {
                    int n = 0; auto media = dir.getChildFile (projectTitle() + " AAF Media"); media.createDirectory();
                    for (auto& tr : app.song.tracks) { if (tr.kind == Track::Bus) continue; double end = 0; for (auto& rg : tr.regions) end = juce::jmax (end, rg.start + rg.length); if (end > 0 && LogicOps::renderTrack (app, tr.id, 0.0, end, media.getChildFile (juce::File::createLegalFileName (tr.name) + ".wav"), 0, 0.0)) ++n; }
                    auto rep = app.exportSession (dir.getChildFile (projectTitle() + ".fcpxml"), "fcpxml"); auto rep2 = app.exportSession (dir.getChildFile (projectTitle() + ".otio"), "otio");
                    AppState::showError ("Project export", juce::String (n) + " track files and the timeline (FCPXML and OpenTimelineIO) written. Avid's AAF container format needs Avid's toolkit; editors that import AAF can take the FCPXML or OTIO file with the media folder.");
                });
                return true;
            case 10779:   // Project as Spatial Audio: one channel per track in a multichannel ADM BWF
                pick ("Write the spatial audio file", "*.wav", [this] (juce::File f)
                {
                    std::vector<juce::File> parts; juce::StringArray names; auto tmpDir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("overdub-adm"); tmpDir.deleteRecursively(); tmpDir.createDirectory(); std::vector<float> pans;
                    for (auto& tr : app.song.tracks) { if (tr.kind == Track::Bus) continue; double end = 0; for (auto& rg : tr.regions) end = juce::jmax (end, rg.start + rg.length); if (end <= 0) continue; auto p = tmpDir.getChildFile ("t" + juce::String ((int) parts.size()) + ".wav"); if (LogicOps::renderTrack (app, tr.id, 0.0, end, p, 0, 1.0)) { parts.push_back (p); names.add (tr.name); pans.push_back (tr.pan); } }
                    if (parts.empty()) { AppState::showError ("Spatial Audio", "There is nothing to render."); return; }
                    juce::AudioFormatManager fm; fm.registerBasicFormats(); std::vector<std::unique_ptr<juce::AudioFormatReader>> rds; int len = 0; double sr = 48000;
                    for (auto& p : parts) { rds.emplace_back (fm.createReaderFor (p)); if (rds.back() != nullptr) { len = juce::jmax (len, (int) rds.back()->lengthInSamples); sr = rds.back()->sampleRate; } }
                    const int nch = juce::jmin (128, (int) rds.size()); juce::WavAudioFormat wav; f = f.withFileExtension ("wav"); f.deleteFile();
                    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (f.createOutputStream().release(), sr, (unsigned) nch, 24, {}, 0)); if (w == nullptr) return;
                    for (int pos = 0; pos < len; pos += 65536)
                    {
                        const int cnt = juce::jmin (65536, len - pos); juce::AudioBuffer<float> out (nch, cnt); out.clear(); juce::AudioBuffer<float> tmp (2, cnt);
                        for (int c = 0; c < nch; ++c) if (rds[(size_t) c] != nullptr) { tmp.clear(); rds[(size_t) c]->read (&tmp, 0, cnt, pos, true, true); out.copyFrom (c, 0, tmp, 0, 0, cnt); out.addFrom (c, 0, tmp, 1, 0, cnt); out.applyGain (c, 0, cnt, 0.5f); }
                        w->writeFromAudioSampleBuffer (out, 0, cnt);
                    }
                    w.reset();
                    // the ADM description: one audio object per track, its azimuth taken from the pan
                    juce::String axml = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><ebuCoreMain xmlns=\"urn:ebu:metadata-schema:ebuCore_2016\"><coreMetadata><format><audioFormatExtended>";
                    for (int c = 0; c < nch; ++c) axml << "<audioObject audioObjectID=\"AO_" << juce::String::formatted ("%04x", 0x1001 + c) << "\" audioObjectName=\"" << names[c].toRawUTF8() << "\"><audioPackFormatIDRef>AP_00031001</audioPackFormatIDRef></audioObject><audioBlockFormat azimuth=\"" << juce::String (-pans[(size_t) c] * 30.0f, 1) << "\" elevation=\"0\" distance=\"1\"/>";
                    axml << "</audioFormatExtended></format></coreMetadata></ebuCoreMain>";
                    double s2; bool rf; auto ch = LogicIO::riffChunks (f, s2, rf); if (! ch.empty())
                    {
                        juce::MemoryOutputStream o; o.write ("RIFF", 4); o.writeInt (0); o.write ("WAVE", 4);
                        for (auto& c : ch) { o.write (c.first.toRawUTF8(), 4); o.writeInt ((int) c.second.getSize()); o.write (c.second.getData(), c.second.getSize()); if (c.second.getSize() & 1) o.writeByte (0); }
                        o.write ("axml", 4); o.writeInt ((int) axml.getNumBytesAsUTF8()); o.write (axml.toRawUTF8(), axml.getNumBytesAsUTF8()); if (axml.getNumBytesAsUTF8() & 1) o.writeByte (0);
                        auto blk = o.getMemoryBlock(); const uint32_t sz = (uint32_t) blk.getSize() - 8; ::memcpy ((char*) blk.getData() + 4, &sz, 4); f.replaceWithData (blk.getData(), blk.getSize());
                    }
                    AppState::showError ("Spatial Audio", juce::String (nch) + " objects written, each with its position from the pan.");
                }, true, projectTitle() + " (spatial).wav");
                return true;
            case 10780: { app.begin(); std::vector<int> ids; for (auto& tr : app.song.tracks) if (tr.kind != Track::Bus) ids.push_back (tr.id); for (int tid : ids) LogicOps::bounceTrackInPlace (app, tid, true); app.changed(); return true; }       // Bounce > And Replace All Tracks...
            case 10781: if (t != nullptr) { app.begin(); LogicOps::bounceTrackInPlace (app, t->id, false); app.changed(); } return true;                                         // Bounce > Tracks in Place...
            case 10810: case 10811: case 10812:   // markers stored in a WAV file's cue chunk
            {
                if (r == nullptr || ! r->isAudio() || ! juce::File (r->file).hasFileExtension ("wav")) { AppState::showError ("Markers", "Select an audio region whose file is a WAV file."); return true; }
                const juce::File f (r->file); const auto m = app.song.map();
                if (id == 10810) { app.begin(); int n = 0; for (auto& c : LogicIO::readCues (f)) { Marker mk; mk.id = app.song.newId(); mk.beat = m.beatAtSeconds (m.secondsAtBeat (r->start) + c.sec - r->offset); mk.name = c.name; if (mk.beat >= 0) { app.song.markers.push_back (mk); ++n; } } app.changed(); AppState::showError ("Markers", juce::String (n) + " markers imported from the file."); }
                else if (id == 10811) { std::vector<LogicIO::Cue> cues; for (auto& mk : app.song.markers) if (mk.beat >= r->start - 1.0e-6 && mk.beat <= r->start + r->length + 1.0e-6) cues.push_back ({ m.secondsAtBeat (mk.beat) - m.secondsAtBeat (r->start) + r->offset, mk.name }); const bool ok = LogicIO::writeCues (f, cues); AppState::showError ("Markers", ok ? juce::String ((int) cues.size()) + " markers written into the file." : "The file could not be written."); }
                else { LogicIO::writeCues (f, {}); AppState::showError ("Markers", "The markers were removed from the file."); }
                return true;
            }
            case 10813: case 10814: case 10815: case 10816: case 10817: sceneMarkers (true, id - 10813); return true;
            case 10818: case 10819: case 10820: case 10821: case 10822: sceneMarkers (false, id - 10818); return true;
            case 10823:   // Auto Set Locators > By Marker/Chord Selection: the markers on either side of the playhead
            {
                double lo = 0, hi = app.song.lengthBeats(); for (auto& mk : app.song.markers) { if (mk.beat <= app.position() + 1.0e-6) lo = juce::jmax (lo, mk.beat); else hi = juce::jmin (hi, mk.beat); }
                app.begin(); app.song.cycleStart = lo; app.song.cycleEnd = hi; app.song.cycleOn = true; app.changed(); return true;
            }
            case 10824:   // By Note Selection
            {
                if (r == nullptr || app.selNotes.empty()) return true; double lo = 1.0e9, hi = 0; for (auto& n : r->notes) if (std::find (app.selNotes.begin(), app.selNotes.end(), n.id) != app.selNotes.end()) { lo = juce::jmin (lo, n.start); hi = juce::jmax (hi, n.start + n.length); }
                if (hi > lo) { app.begin(); app.song.cycleStart = r->start + lo; app.song.cycleEnd = r->start + hi; app.song.cycleOn = true; app.changed(); } return true;
            }
            default: return false;
        }
    }


    // ---- Window > the floating windows and editors (ids 10860-10866) ----
    std::map<int, std::unique_ptr<Floaters::Window>> floaters;
    bool openFloater (int id)
    {
        auto it = floaters.find (id); if (it != floaters.end()) { it->second->toFront (true); return true; }
        juce::Component* c = nullptr; juce::String title; bool onTop = false;
        switch (id)
        {
            case 10860: c = new Floaters::StepEditor (app); title = "Step Editor"; break;
            case 10861: c = new Floaters::AudioFileEditor (app); title = "Audio File Editor"; break;
            case 10862: c = new Floaters::SmartTempoEditor (app); title = "Smart Tempo Editor"; break;
            case 10863: c = new Floaters::MidiTransform (app); title = "MIDI Transform"; break;
            case 10864: c = new Floaters::TransportFloat (app); title = "Transport"; onTop = true; break;
            case 10865: c = new Floaters::EventFloat (app); title = "Event Float"; onTop = true; break;
            case 10866: c = new Floaters::RegionFloat (app); title = "Region Inspector Float"; onTop = true; break;
            case 10880: c = new Floaters::QuickHelpFloat(); title = "Quick Help"; onTop = true; break;
            default: return false;
        }
        floaters[id] = std::make_unique<Floaters::Window> (title, c, onTop, [this, id] { juce::MessageManager::callAsync ([this, id] { floaters.erase (id); menuItemsChanged(); }); }); menuItemsChanged(); return true;
    }

    /** Commands the Logic menus have that the older menus did not. Returns true when it handled the command. */
    bool logicCommand (int id)
    {
        auto pane = [this] (BottomPane p) { app.bottom = app.bottom == p ? BottomPane::none : p; app.refresh(); };
        switch (id)
        {
            case 10410: case 10411: case 10412: case 10413: case 10414: case 10415: case 10416: case 10417: case 10418: case 10419: showProjectSettings (app, id - 10410); return true;
            case 10420: if (app.projectFile.existsAsFile()) app.projectFile.revealToUser(); else Engine::dataDir().revealToUser(); return true;
            case 10421: app.clearUndo(); return true;
            case 10422: menuItemSelected (17, 0); menuItemSelected (12, 0); return true;
            case 10423:
                if (auto* t = app.selectedTrack())
                {
                    const int tid = t->id; auto* w = new juce::AlertWindow ("Rename Track", {}, juce::MessageBoxIconType::NoIcon); w->addTextEditor ("name", t->name);
                    w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey)); w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
                    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, tid] (int res) { const auto n = w->getTextEditorContents ("name").trim(); if (res == 1 && n.isNotEmpty()) if (auto* tr = app.song.track (tid)) { app.begin(); tr->name = n; app.changed(); } }), true);
                }
                return true;
            case 10424:   // tracks without any regions (buses and the master are left alone)
            {
                std::vector<int> unused; for (auto& t : app.song.tracks) if (t.regions.empty() && t.kind != Track::Bus && t.id != app.selTrack) unused.push_back (t.id);
                for (int tid : unused) app.deleteTrack (tid); return true;
            }
            case 10425:
            {
                auto* w = new juce::AlertWindow ("Search and Select Track", "Part of the track's name:", juce::MessageBoxIconType::NoIcon); w->addTextEditor ("q", {});
                w->addButton ("Select", 1, juce::KeyPress (juce::KeyPress::returnKey)); w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
                w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w] (int res) { const auto q = w->getTextEditorContents ("q").trim(); if (res == 1 && q.isNotEmpty()) for (auto& t : app.song.tracks) if (t.name.containsIgnoreCase (q)) { app.selTrack = t.id; app.refresh(); break; } }), true);
                return true;
            }
            case 10426: case 10429:
                app.begin(); std::stable_sort (app.song.tracks.begin(), app.song.tracks.end(), [id] (const Track& a, const Track& b) { return id == 10426 ? a.name.compareNatural (b.name, false) < 0 : a.id < b.id; }); app.changed(); return true;
            case 10430: app.locate (app.song.cycleStart); return true;
            case 10431: app.locate (app.song.cycleEnd); return true;
            case 10432: case 10433: { const double len = app.song.cycleEnd - app.song.cycleStart, d = id == 10432 ? len : -len; if (len > 0 && app.song.cycleStart + d >= 0) { app.begin(); app.song.cycleStart += d; app.song.cycleEnd += d; app.changed(); } return true; }
            case 10434: { app.begin(); Marker mk; mk.id = app.song.newId(); mk.beat = app.position(); mk.name = "Marker " + juce::String ((int) app.song.markers.size() + 1); app.song.markers.push_back (mk); app.changed(); return true; }
            case 10435: { app.begin(); auto& v = app.song.markers; v.erase (std::remove_if (v.begin(), v.end(), [this] (const Marker& m) { return std::abs (m.beat - app.position()) < 0.01; }), v.end()); app.changed(); return true; }
            case 10436: app.stop(); return true;
            case 10437: app.stop(); app.locate (app.song.cycleStart); return true;
            case 10440: app.song.countIn = false; app.changed(); return true;
            case 10441: app.song.countIn = true; app.changed(); return true;
            case 10450: pane (BottomPane::smart); return true;
            case 10451: pane (BottomPane::events); return true;
            case 10452: pane (BottomPane::score); return true;
            case 10453: pane (BottomPane::audio); return true;
            default: return false;
        }
    }

    juce::PopupMenu recordMenu()
    {
        juce::PopupMenu m;
        m.addItem (9990, "Record  (R)", true, app.recording);
        m.addItem (52, "Capture the Last Played Notes as a Recording  (Shift+Cmd+R)");
        m.addSeparator();
        m.addItem (42, "Count-in Before Recording  (Shift+K)", true, app.song.countIn);
        m.addItem (43, "Metronome  (K)", true, app.song.metronome);
        m.addItem (9991, "Metronome Settings...");
        m.addSeparator();
        m.addItem (9992, "Recording Settings...");
        return m;
    }

    juce::PopupMenu menuForOld (int index)
    {
        juce::PopupMenu m;
        if (index == 0)
        {
            m.addItem (1, "New Project...  (Cmd+N)"); m.addItem (2, "Open Project...  (Cmd+O)");
            juce::PopupMenu recent;
            for (int i = 0; i < app.recentFiles.size(); ++i) recent.addItem (500 + i, juce::File (app.recentFiles[i]).getFileName());
            m.addSubMenu ("Open Recent", recent, ! app.recentFiles.isEmpty());
            m.addItem (9993, "Close Window  (Cmd+W)"); m.addItem (10304, "Project Settings..."); m.addItem (3, "Save  (Cmd+S)"); m.addItem (4, "Save As...  (Shift+Cmd+S)");
            m.addSeparator();
            m.addItem (8, "Import Session from Another DAW...");
            { juce::PopupMenu ex; ex.addItem (9060, "DAWproject (Bitwig, Studio One, Cubase 13+)..."); ex.addItem (9061, "REAPER Project..."); ex.addItem (9062, "OpenTimelineIO (audio clips)..."); ex.addItem (10108, "Final Cut Pro 7 XML (Premiere, Resolve, Avid, audio post; the open stand-in for AAF)..."); ex.addItem (9063, "Package for Pro Tools, Logic, Cubase and others (stems + MIDI + notes)..."); m.addSubMenu ("Export Session for Another DAW", ex); }
            {
                juce::PopupMenu sync, devs;
                auto list = juce::MidiOutput::getAvailableDevices();
                devs.addItem (9100, "None", true, app.song.clockDevice.isEmpty());
                for (int i = 0; i < list.size(); ++i) devs.addItem (9101 + i, list[i].name, true, app.song.clockDevice == list[i].identifier);
                sync.addSubMenu ("Output Device", devs);
                sync.addItem (9090, "Send MIDI Clock and Start/Stop", true, app.song.clockOn);
                { juce::PopupMenu sf; auto ol = juce::MidiOutput::getAvailableDevices();
                  sf.addItem (9500, "Off", true, app.surfaceDevice.isEmpty());
                  for (int i = 0; i < ol.size(); ++i) sf.addItem (9501 + i, ol[i].name, true, app.surfaceDevice == ol[i].identifier);
                  sync.addSubMenu ("Control Surface (Mackie Control style)", sf); }
                sync.addItem (9092, "Follow External MIDI Clock (from any MIDI input)", true, app.followClock.load());
                sync.addItem (9091, "Send MIDI Time Code (30 fps)", true, app.song.mtcOn);
                m.addSubMenu ("MIDI Sync Output", sync);
            }
            m.addItem (7, "Import Audio File...");
            m.addItem (5, "Import MIDI File..."); m.addItem (6, "Export MIDI File..."); m.addItem (10104, "Export Score as MusicXML..."); m.addItem (10109, "Export the Score of the Selected MIDI Region as PDF...");
            m.addSeparator();
            m.addItem (9, "Bounce to Audio File...  (Cmd+B)");
            m.addSeparator();
            const bool saved = app.projectFile.existsAsFile();
            m.addItem (80, "Project Info and Notes...");
            m.addItem (81, "Relink Missing Media...", ! ProjectTools::missingMedia (app.song).empty());
            m.addItem (82, "Collect Audio into the Project Folder...", saved);
            m.addItem (83, "Archive Project as Zip...");
            m.addItem (84, "Save a Backup Now", saved);
            juce::PopupMenu versions;
            if (saved)
            {
                auto list = ProjectTools::listBackups (app.projectFile);
                for (int i = 0; i < (int) list.size() && i < 20; ++i) versions.addItem (600 + i, list[(size_t) i].getLastModificationTime().toString (true, true));
            }
            m.addSubMenu ("Revert to Earlier Version", versions, saved && versions.getNumItems() > 0);
            m.addSeparator();
            m.addItem (40, "Settings...  (Cmd+,)");
        }
        else if (index == 1)
        {
            m.addItem (10, "Undo  (Cmd+Z)", app.canUndo()); m.addItem (11, "Redo  (Shift+Cmd+Z)", app.canRedo());
            { juce::PopupMenu hist; const int depth = app.undoDepth(); for (int k = 1; k <= juce::jmin (depth, 19); ++k) hist.addItem (9910 + k, juce::String (k) + (k == 1 ? " step back" : " steps back")); m.addSubMenu ("Undo History", hist, depth > 0); }
            m.addSeparator();
            m.addItem (17, "Copy  (Cmd+C)"); m.addItem (18, "Paste at Playhead  (Cmd+V)");
            m.addItem (52, "Capture the Last Played Notes as a Recording  (Shift+Cmd+R)");
            m.addItem (12, "Delete  (Delete)"); m.addItem (44, "Select All Notes  (Cmd+A)");
            m.addSeparator();
            m.addItem (13, "Repeat Region  (Cmd+R)"); m.addItem (15, "Split Region at Playhead  (Cmd+T)"); m.addItem (45, "Join Region with the Next  (Cmd+J)");
            m.addItem (46, "Loop Region  (L)"); m.addItem (47, "Mute Region  (Ctrl+M)"); m.addItem (48, "Set Cycle to Region  (Cmd+U)");
            m.addSeparator();
            m.addItem (14, "Quantize Notes  (Q)"); m.addItem (49, "Force Legato"); m.addItem (50, "Humanize");
        }
        else if (index == 2)
        {
            m.addItem (26, "New Track...  (Option+Cmd+N)");
            m.addSeparator();
            m.addItem (20, "New Software Instrument Track  (Option+Cmd+S)"); m.addItem (21, "New Drum Track");
            m.addItem (23, "New Audio Track  (Option+Cmd+A)"); m.addItem (24, "New Bus");
            m.addItem (27, "New Drummer"); m.addItem (28, "New Bass Player"); m.addItem (29, "New Keyboard Player");
            m.addSeparator();
            juce::PopupMenu rec;
            rec.addItem (90, "Auto Punch", true, app.song.punchOn);
            rec.addItem (91, "Set Punch Range to the Cycle");
            rec.addItem (92, "Set Punch Range to the Selected Region", app.selectedRegion() != nullptr);
            rec.addSeparator();
            for (int b : { 0, 1, 2, 4 }) rec.addItem (100 + b, "Pre-roll: " + (b == 0 ? juce::String ("none") : juce::String (b) + (b == 1 ? " bar" : " bars")), true, std::abs (app.song.preRoll - b * app.song.barBeats()) < 1.0e-6);
            for (int b : { 0, 1, 2 }) rec.addItem (110 + b, "Post-roll: " + (b == 0 ? juce::String ("none") : juce::String (b) + (b == 1 ? " bar" : " bars")), true, std::abs (app.song.postRoll - b * app.song.barBeats()) < 1.0e-6);
            rec.addSeparator();
            rec.addItem (93, "Crossfade Overlapping Audio Regions", true, app.song.autoCrossfade);
            m.addSubMenu ("Recording", rec);
            m.addSeparator();
            m.addItem (19, "Duplicate Selected Track  (Cmd+D)", app.selectedTrack() != nullptr);
            m.addItem (22, "Delete Selected Track  (Cmd+Delete)", app.selectedTrack() != nullptr);
            m.addItem (25, "Clear Shown Automation on Selected Track", app.selectedTrack() != nullptr && ! app.autoPoints (*app.selectedTrack()).empty());
            m.addItem (10101, "Hide Selected Track", app.selectedTrack() != nullptr);
            { bool any = false; for (auto& t : app.song.tracks) if (t.hidden) any = true; m.addItem (10102, "Show All Hidden Tracks", any); }
        }
        else if (index == 3)         // Region
        {
            m.addItem (15, "Split at Playhead  (Cmd+T)"); m.addItem (45, "Join with the Next Region  (Cmd+J)"); m.addItem (13, "Repeat  (Cmd+R)");
            m.addItem (47, "Mute or Unmute  (Ctrl+M)", app.selectedRegion() != nullptr); m.addItem (12, "Delete  (Delete)");
            m.addSeparator();
            m.addItem (14, "Quantize Notes  (Q)"); m.addItem (49, "Force Legato"); m.addItem (50, "Humanize");
            m.addSeparator();
            const auto* r = app.selectedRegion(); const bool audio = r != nullptr && r->isAudio();
            m.addItem (9800, "Strip Silence", audio); m.addItem (9801, "Normalize to -1 dB", audio); m.addItem (9802, "Reverse", audio); m.addItem (9803, "Find Tempo of This Audio", audio);
            m.addItem (9804, "Open in the Audio Editor", audio); m.addItem (9805, "Open in the Piano Roll", r != nullptr && ! audio);
            m.addSeparator();
            m.addItem (9806, "Convert Melody to MIDI", audio); m.addItem (9892, "Convert Audio to MIDI (AI, Chords and Several Notes)", audio); m.addItem (9807, "Find Chords", audio); m.addItem (9808, "Set Song Key from This Audio", audio);
            m.addItem (9809, "Split into Sustained and Percussive Parts", audio);
            m.addItem (9890, "Separate Stems (AI: Drums, Bass, Vocals, Other)", audio);
            m.addItem (9900, "Correct Pitch to the Nearest Semitone (Auto-Tune)", audio);
            m.addItem (9901, "Correct Pitch to the Song Key (Auto-Tune)", audio);
            m.addItem (9897, "Smart Tempo: Set Song Tempo from This Audio", audio);
            m.addItem (9898, "Smart Tempo: Make All Audio Follow the Song Tempo");
            m.addItem (9930, "Drum Replacement: Find the Hits and Write Them as Drum Notes", audio);
            m.addItem (9931, "Convert to a Sampler Track", audio);
            {
                juce::PopupMenu fx; static const char* const gn[] = { "Quarter Notes", "Eighth Notes", "Sixteenth Notes" };
                for (int i = 0; i < 3; ++i) { fx.addItem (10160 + i, juce::String ("Quantize Audio to ") + gn[i] + "  (100%)", audio); fx.addItem (10163 + i, juce::String ("Quantize Audio to ") + gn[i] + "  (50%, Keep Some Feel)", audio); }
                fx.addSeparator(); fx.addItem (10167, "Show Flex Time Markers (Click to Add, Drag to Move, Double-Click to Remove)", audio, app.showFlexTime); fx.addItem (10166, "Clear Flex Time Markers", audio && app.selectedRegion() != nullptr && ! app.selectedRegion()->warps.empty());
                m.addSubMenu ("Flex Time", fx, audio);
                juce::PopupMenu cg; cg.addItem (10170, "Show Clip Gain Envelope (Click the Region to Add Points)", audio, app.showClipGain);
                cg.addSeparator(); cg.addItem (10180, "Fade Up", audio); cg.addItem (10181, "Fade Down", audio); cg.addItem (10182, "Swell", audio); cg.addItem (10183, "Duck the Middle (-12 dB)", audio);
                cg.addItem (10175, "Clear the Envelope", audio && app.selectedRegion() != nullptr && ! app.selectedRegion()->gainEnv.empty());
                m.addSubMenu ("Clip Gain", cg, audio);
            }
            m.addItem (10150, "Bounce in Place (Bake Stretch, Pitch, Reverse and Gain into New Audio)", audio);
            m.addItem (10151, "Add to Live Loops (Next Free Scene)", app.selectedRegion() != nullptr);
            m.addItem (10152, "Edit Notes in Flex Pitch", audio);
            { juce::PopupMenu suite; const auto names = Builtin::names(); for (int i = 0; i < names.size(); ++i) suite.addItem (11000 + i, names[i]); m.addSubMenu ("Process with Effect (Offline)", suite, audio); }
            m.addSeparator();
            {
                const bool region = app.selectedRegion() != nullptr, midi = region && ! audio && app.selectedRegion()->player == 0;
                juce::PopupMenu sec; sec.addItem (9940, "Cut Section (the Cycle Range, Closing the Gap)"); sec.addItem (9941, "Insert Silence (as Long as the Cycle Range)");
                sec.addItem (9942, "Repeat Section Once"); sec.addItem (9943, "Repeat Section 3 Times"); sec.addItem (9944, "Crop Outside the Cycle Range"); sec.addItem (9945, "Stretch the Selected MIDI Region to the Cycle Range", midi);
                m.addSubMenu ("Sections (Cycle Range)", sec);
                juce::PopupMenu xf;
                static const char* const names[] = { "Transpose Up an Octave", "Transpose Down an Octave", "Transpose Up a Semitone", "Transpose Down a Semitone", "Louder (+10)", "Softer (-10)", "Velocity x 1.25", "Velocity x 0.8",
                    "Randomize Velocity (+-12)", "Notes Twice as Long", "Notes Half as Long", "Shift Later a Sixteenth", "Shift Earlier a Sixteenth", "Reverse (Play Backwards)", "Invert the Pitches", "Thin Out (Remove Every Other Note)", "Add an Octave Above", "Fix Overlapping Notes" };
                for (int i = 0; i < 18; ++i) xf.addItem (9950 + i, names[i], midi);
                m.addSubMenu ("MIDI Transform", xf);
                juce::PopupMenu sw; sw.addItem (9970, "8th Notes, Light (58%)", midi); sw.addItem (9971, "8th Notes, Triplet Feel (67%)", midi); sw.addItem (9972, "16th Notes, Light (58%)", midi); sw.addItem (9973, "16th Notes, Heavy (67%)", midi); sw.addItem (9974, "Straight (50%)", midi);
                m.addSubMenu ("Swing", sw);
                juce::PopupMenu col; static const char* const cn[8] = { "Teal", "Violet", "Orange", "Pink", "Green", "Blue", "Lilac", "Yellow" };
                col.addItem (9980, "Same as the Track"); for (int i = 0; i < 8; ++i) col.addItem (9981 + i, cn[i]);
                m.addSubMenu ("Region Colour", col, region);
                m.addItem (9990, region && app.selectedRegion()->locked ? "Unlock Region" : "Lock Region", region);
                m.addItem (10105, "Move Region to the Playhead", region);
                juce::PopupMenu tr; for (int k = -12; k <= 12; ++k) tr.addItem (10122 + k, (k > 0 ? "+" : "") + juce::String (k) + (k == 0 ? "  (none)" : " semitones"), true, app.song.transpose == k);
                m.addSubMenu ("Song Transposition", tr);
                juce::PopupMenu tp; tp.addItem (9995, "Double the Tempo"); tp.addItem (9996, "Halve the Tempo"); tp.addItem (9997, "Remove All Tempo Changes", ! app.song.tempoPoints.empty()); tp.addItem (9998, "Make the Selected Audio Last a Number of Bars...", audio);
                m.addSubMenu ("Tempo Operations", tp);
                juce::PopupMenu alt; alt.addItem (10001, "Save the Project as an Alternative...");
                const auto alts = Ops::alternativeNames (app); if (alts.size() > 0) alt.addSeparator();
                for (int i = 0; i < alts.size() && i < 40; ++i) alt.addItem (10010 + i, "Switch to \"" + alts[i] + "\"");
                if (alts.size() > 0) { alt.addSeparator(); for (int i = 0; i < alts.size() && i < 40; ++i) alt.addItem (10060 + i, "Delete \"" + alts[i] + "\""); }
                m.addSubMenu ("Alternatives", alt);
            }
            m.addItem (9891, "Mastering Assistant (Listen and Set Main Output EQ and Limiter)");
        }
        else if (index == 4)         // Navigate
        {
            m.addItem (9810, "Go to Beginning  (Return)"); m.addItem (9811, "Go to End of the Song"); m.addItem (10103, "Go to Position...  (Cmd+/)");
            m.addItem (9812, "Next Bar  (.)"); m.addItem (9813, "Previous Bar  (,)");
            m.addItem (9814, "Next Marker"); m.addItem (9815, "Previous Marker");
            m.addSeparator();
            m.addItem (9816, "Next Track  (Down)"); m.addItem (9817, "Previous Track  (Up)");
            m.addItem (9701, "Next Region  (Ctrl+Right)"); m.addItem (9702, "Previous Region  (Ctrl+Left)");
            m.addItem (9703, "Next Note  (Ctrl+.)"); m.addItem (9704, "Previous Note  (Ctrl+,)");
            m.addSeparator();
            m.addItem (9818, "Go to Selected Region"); m.addItem (37, "Zoom to Fit the Song  (Z)");
            m.addSeparator(); m.addItem (10300, "Open Marker List", true, markerWin != nullptr);
        }
        else if (index == 5)         // Mix
        {
            m.addItem (9820, "Show the Mixer  (X)", true, app.bottom == BottomPane::mixer);
            m.addSeparator();
            m.addItem (9821, "New Auxiliary Bus"); m.addItem (9822, "New VCA Fader");
            m.addSeparator();
            m.addItem (9823, "Unmute All Tracks"); m.addItem (9824, "Turn Off All Solos"); m.addItem (9825, "Reset All Faders to 0 dB"); m.addItem (9826, "Reset All Pans to Center");
            m.addSeparator();
            m.addItem (9827, "Open the Main Output Effects"); 
        }
        else if (index == 6)
        {
            m.addItem (34, "Inspector  (I)", true, app.showInspector);
            m.addItem (30, "Library  (Y)", true, app.showLibrary);
            m.addItem (31, "Editor  (E)", true, app.bottom == BottomPane::editor);
            m.addItem (32, "Mixer  (X)", true, app.bottom == BottomPane::mixer);
            m.addItem (33, "Automation  (A)", true, app.showAutomation);
            m.addItem (51, "Global Tracks: Markers, Tempo, Signature  (G)", true, app.showGlobal);
            { juce::PopupMenu vm;
              vm.addItem (9600, "Open Movie..."); vm.addItem (9601, "Close Movie", videoWindow != nullptr);
              vm.addItem (9602, "Move Picture Earlier by 0.1 s", videoWindow != nullptr); vm.addItem (9603, "Move Picture Later by 0.1 s", videoWindow != nullptr);
              m.addSubMenu ("Video (follows the transport)", vm); }
            { juce::PopupMenu lw;
              for (int i = 0; i < 6; ++i) lw.addItem (9850 + i, LowerTabs::tabs()[(size_t) i].name, true, lowerTabs.selected (LowerTabs::tabs()[(size_t) i]) && app.bottom != BottomPane::none);
              lw.addItem (9860, "Hide the Lower Area", app.bottom != BottomPane::none);
              m.addSubMenu ("Lower Area", lw); }
            { juce::PopupMenu th;
              for (int h : { 44, 66, 96, 130 }) th.addItem (9870 + h, juce::String (h == 44 ? "Small" : h == 66 ? "Medium" : h == 96 ? "Large" : "Extra Large"), true, Layout::trackH == h);
              th.addItem (9869, "Make Tracks Taller  (Ctrl+Option+Up)"); th.addItem (9868, "Make Tracks Shorter  (Ctrl+Option+Down)");
              m.addSubMenu ("Track Height", th); }
            m.addItem (9861, "Reset Panel Sizes"); m.addItem (9862, "Enter or Leave Full Screen  (Ctrl+Cmd+F)");
            { juce::PopupMenu tl; for (int i = 0; i < 7; ++i) tl.addItem (9830 + i, juce::String (AppState::toolName (i)), true, app.arrTool == i); tl.addSeparator(); tl.addItem (9837, "Ripple Edit", true, app.rippleMode); m.addSubMenu ("Arrangement Tool", tl); }
            { juce::PopupMenu ac;
              ac.addItem (9700, "Speak Status  (Ctrl+Option+S)"); ac.addItem (9701, "Next Region  (Ctrl+Right)"); ac.addItem (9702, "Previous Region  (Ctrl+Left)");
              ac.addItem (9703, "Next Note  (Ctrl+.)"); ac.addItem (9704, "Previous Note  (Ctrl+,)");
              ac.addItem (9705, "Spoken Announcements of Changes", true, app.announcementsOn);
              m.addSubMenu ("Accessibility", ac); }
            { juce::PopupMenu cr;
              cr.addItem (9400, "Dim Monitor (-20 dB)", true, app.engine.monitorDim.load()); cr.addItem (9401, "Mono Monitor", true, app.engine.monitorMono.load());
              cr.addItem (9402, "Talkback (mix the first input in)", true, app.engine.talkback.load()); cr.addSeparator();
              for (int i = 0; i < 5; ++i) cr.addItem (9410 + i, "Monitor Level " + juce::String (-6 * i) + " dB", true, std::abs (app.engine.monitorLevel.load() - juce::Decibels::decibelsToGain ((float) (-6 * i))) < 0.01f);
              m.addSubMenu ("Control Room", cr); }
            { juce::PopupMenu ss; for (int i = 0; i < 9; ++i) { ss.addItem (9300 + i, "Go to Screenset " + juce::String (i + 1) + "  (Ctrl+" + juce::String (i + 1) + ")", app.screensets[i].set); }
              ss.addSeparator(); for (int i = 0; i < 9; ++i) ss.addItem (9310 + i, "Save Current Layout as Screenset " + juce::String (i + 1) + "  (Ctrl+Shift+" + juce::String (i + 1) + ")");
              m.addSubMenu ("Screensets", ss); }
            juce::PopupMenu markers;
            for (int i = 0; i < (int) app.song.markers.size() && i < 40; ++i) markers.addItem (700 + i, app.song.markers[(size_t) i].name);
            m.addSubMenu ("Go to Marker", markers, markers.getNumItems() > 0);
            m.addSeparator();
            m.addItem (35, "Zoom In  (Cmd+Right)"); m.addItem (36, "Zoom Out  (Cmd+Left)"); m.addItem (37, "Zoom to Fit  (Z)");
            m.addSeparator();
            m.addItem (38, "Musical Typing  (Cmd+K)", true, app.musicalTyping);
            m.addItem (9895, "Virtual Keyboard  (Cmd+Shift+K)", true, keyboardWindow != nullptr);
            m.addItem (9896, "Tuner  (Cmd+Shift+U)", true, tunerWindow != nullptr);
            m.addItem (9899, "Loop Browser  (Cmd+Shift+L)", true, loopWindow != nullptr);
            m.addItem (42, "Count-in Before Recording  (Shift+K)", true, app.song.countIn);
            m.addItem (43, "Metronome  (K)", true, app.song.metronome);
        }
        else if (index == 7)
        {
            m.addItem (60, "Mixer Window  (Cmd+2)", true, mixerWindow != nullptr);
            m.addItem (61, "Piano Roll Window  (Cmd+4)", true, rollWindow != nullptr);
            m.addItem (62, "Show or Hide Plug-in Windows  (V)");
            m.addSeparator();
            m.addItem (10300, "Open Marker List", true, markerWin != nullptr); m.addItem (10301, "Open Signature List", true, sigWin != nullptr);
            m.addItem (10302, "Open Project Audio", true, audioWin != nullptr); m.addItem (10303, "Undo History...", true, undoWin != nullptr);
        }
        else
        {
            m.addItem (70, "Key Commands  (Option+K)");
            m.addItem (71, "Change a Shortcut and Accent Colour...");
            m.addItem (72, "Re-enable Plug-ins That Were Switched Off After a Crash", ! app.engine.disabledPlugins.empty());
            m.addItem (73, "Run New Plug-ins in Their Own Process (a crash cannot take the project down)", true, app.engine.sandboxPlugins.load());
        }
        return m;
    }

    /** Region, section, transform, tempo and alternative commands (ids 9930 and up). */
    void handleOps (int id)
    {
        auto* r = app.selectedRegion();
        const double a = app.song.cycleStart, b = app.song.cycleEnd;
        auto transformNotes = [this] (Ops::Xf op, double amount)
        {
            auto* reg = app.selectedRegion(); if (reg == nullptr || reg->isAudio() || reg->player != 0) return;
            app.begin(); juce::Random rnd; Ops::transform (reg->notes, op, amount, {}, &rnd, 0); app.changed();
        };
        if (id == 10109)
        {
            if (app.song.region (app.editRegion) == nullptr || app.song.region (app.editRegion)->isAudio()) { AppState::showError ("Export the score", "Select a MIDI region first."); return; }
            chooser = std::make_unique<juce::FileChooser> ("Export the score as PDF", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Score.pdf"), "*.pdf");
            chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [this] (const juce::FileChooser& fc)
            { auto f = fc.getResult(); if (f != juce::File() && ! score.exportPdf (f.withFileExtension ("pdf"))) AppState::showError ("Could not export", "The PDF could not be written."); });
            return;
        }
        if (id == 10104)
        {
            chooser = std::make_unique<juce::FileChooser> ("Export the score as MusicXML", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ((app.projectFile.existsAsFile() ? app.projectFile.getFileNameWithoutExtension() : juce::String ("Score")) + ".musicxml"), "*.musicxml;*.xml");
            chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [this] (const juce::FileChooser& fc)
            {
                auto f = fc.getResult(); if (f == juce::File()) return;
                if (! f.withFileExtension ("musicxml").replaceWithText (Ops::musicXml (app.song, app.projectFile.existsAsFile() ? app.projectFile.getFileNameWithoutExtension() : juce::String ("Untitled")))) AppState::showError ("Could not export", "The file could not be written.");
            });
            return;
        }
        if (id == 10105) { if (r != nullptr) { app.begin(); r->start = juce::jmax (0.0, app.position()); app.song.fit (r->start + r->length, 2); app.changed(); } return; }
        if (id == 10106 || id == 10107) { app.begin(); app.song.transpose = id == 10106 ? 0 : app.song.transpose; app.changed(); return; }
        if (id >= 10110 && id <= 10134) { app.begin(); app.song.transpose = id - 10122; app.changed(); return; }
        if (id >= 10160 && id <= 10165) { if (r != nullptr) { static const double gr[3] = { 1.0, 0.5, 0.25 }; const int n = Ops::quantizeAudio (app, r->id, gr[(id - 10160) % 3], id >= 10163 ? 0.5 : 1.0); if (n == 0) AppState::showError ("Quantize Audio", "No clear transients were found in that audio."); } return; }
        if (id == 10166) { if (r != nullptr) { app.begin(); r->warps.clear(); app.changed(); } return; }
        if (id == 10167) { app.showFlexTime = ! app.showFlexTime; if (app.showFlexTime) app.showClipGain = false; app.refresh(); return; }
        if (id == 10170) { app.showClipGain = ! app.showClipGain; if (app.showClipGain) app.showFlexTime = false; app.refresh(); return; }
        if (id >= 10180 && id <= 10183)
        {
            if (r == nullptr) return;
            app.begin(); const double L = r->length;
            if (id == 10180) r->gainEnv = { { 0.0, 0.0f }, { L, 1.0f } };
            else if (id == 10181) r->gainEnv = { { 0.0, 1.0f }, { L, 0.0f } };
            else if (id == 10182) r->gainEnv = { { 0.0, 0.0f }, { L * 0.5, 1.0f }, { L, 0.0f } };
            else if (id == 10183) r->gainEnv = { { 0.0, 1.0f }, { L * 0.3, 1.0f }, { L * 0.35, 0.25f }, { L * 0.65, 0.25f }, { L * 0.7, 1.0f }, { L, 1.0f } };
            else r->gainEnv.clear();
            app.changed(); return;
        }
        if (id == 10150) { if (r != nullptr) { juce::String err; if (! Ops::bounceRegionInPlace (app, r->id, err)) AppState::showError ("Bounce in Place", err); } return; }
        if (id == 10151) { if (r != nullptr) { const int sc = app.addRegionToScenes (r->id); AppState::showError (sc >= 0 ? "Live Loops" : "No free scene", sc >= 0 ? "The region is now the clip in scene " + juce::String (sc + 1) + " of its track. Open the Live Loops tab to start it." : "All 8 scenes of that track already hold a clip."); } return; }
        if (id == 10152) { app.bottom = BottomPane::flex; app.refresh(); return; }
        if (id >= 11000 && id < 11100)
        {
            const auto names = Builtin::names();
            if (r != nullptr && id - 11000 < names.size() && r->isAudio())
            {
                suiteWindow = std::make_unique<AudioSuiteWindow> (app, r->id, names[id - 11000], [this] { juce::MessageManager::callAsync ([this] { suiteWindow.reset(); }); });
                if (! suiteWindow->ok()) suiteWindow.reset();
            }
            return;
        }
        if (id == 10101) { if (auto* t = app.selectedTrack()) { app.begin(); t->hidden = true; app.selTrack = 0; for (auto& o : app.song.tracks) if (! o.hidden) { app.selTrack = o.id; break; } app.changed(); } return; }
        if (id == 10102) { app.begin(); for (auto& t : app.song.tracks) t.hidden = false; app.changed(); return; }
        if (id == 10103)
        {
            auto* w = new juce::AlertWindow ("Go To Position", "A bar (5), a bar and beat (5.3), a bar, beat and sixteenth (5.3.2), or a time (1:30)", juce::MessageBoxIconType::NoIcon);
            w->setLookAndFeel (&macLook());
            w->addTextEditor ("pos", juce::String (app.song.map().barAt (app.position()) + 1)); w->addButton ("Go", 1, juce::KeyPress (juce::KeyPress::returnKey)); w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w] (int res) { if (res == 1) { const double b = Ops::parsePosition (app.song, w->getTextEditorContents ("pos")); if (b >= 0) app.locate (b); else AppState::showError ("Go to position", "That position could not be read."); } delete w; }), false);
            return;
        }
        if (id == 9930) { if (r != nullptr) { const int n = Ops::drumReplace (app, r->id); AppState::showError (n > 0 ? "Drum Replacement" : "No drum hits found", n > 0 ? juce::String (n) + " hits were written to a new drum track (kick, snare and hi-hat by how bright each hit is)." : "No clear hits were found in that audio."); } return; }
        if (id == 9931) { if (r != nullptr && Ops::convertToSampler (app, r->id) == 0) AppState::showError ("Could not convert", "The audio file could not be loaded as a sampler instrument."); return; }
        if (id == 9940) { if (! Ops::cutSection (app, a, b)) AppState::showError ("Sections", "Set the cycle range first."); return; }
        if (id == 9941) { Ops::insertSection (app, a, b - a); return; }
        if (id == 9942 || id == 9943) { Ops::repeatSection (app, a, b, id == 9942 ? 1 : 3); return; }
        if (id == 9944) { Ops::cropToRange (app, a, b); return; }
        if (id == 9945) { if (r != nullptr) Ops::stretchToRange (app, r->id, a, b); return; }
        if (id >= 9950 && id <= 9967)
        {
            static const struct { Ops::Xf op; double v; } t[18] = { { Ops::Xf::Transpose, 12 }, { Ops::Xf::Transpose, -12 }, { Ops::Xf::Transpose, 1 }, { Ops::Xf::Transpose, -1 }, { Ops::Xf::VelocityAdd, 10 }, { Ops::Xf::VelocityAdd, -10 },
                { Ops::Xf::VelocityScale, 1.25 }, { Ops::Xf::VelocityScale, 0.8 }, { Ops::Xf::VelocityRandom, 12 }, { Ops::Xf::LengthScale, 2.0 }, { Ops::Xf::LengthScale, 0.5 }, { Ops::Xf::Shift, 0.25 }, { Ops::Xf::Shift, -0.25 },
                { Ops::Xf::Reverse, 0 }, { Ops::Xf::Invert, 0 }, { Ops::Xf::Thin, 0 }, { Ops::Xf::DoubleOctave, 12 }, { Ops::Xf::FixOverlaps, 0 } };
            transformNotes (t[id - 9950].op, t[id - 9950].v); return;
        }
        if (id >= 9970 && id <= 9974)
        {
            static const double grid[5] = { 0.5, 0.5, 0.25, 0.25, 0.5 }, amt[5] = { 0.58, 0.667, 0.58, 0.667, 0.5 };
            if (auto* reg = app.selectedRegion(); reg != nullptr && ! reg->isAudio() && reg->player == 0) { app.begin(); Ops::swing (reg->notes, grid[id - 9970], amt[id - 9970]); app.changed(); }
            return;
        }
        if (id >= 9980 && id <= 9988) { if (r != nullptr) { app.begin(); r->colour = id == 9980 ? -1 : id - 9981; app.changed(); } return; }
        if (id == 9990) { if (r != nullptr) { app.begin(); r->locked = ! r->locked; app.changed(); } return; }
        if (id == 9995) { Ops::scaleTempo (app, 2.0); return; }
        if (id == 9996) { Ops::scaleTempo (app, 0.5); return; }
        if (id == 9997) { app.begin(); app.song.tempoPoints.clear(); app.changed(); return; }
        if (id == 9998)
        {
            if (r == nullptr) return;
            const int rid = r->id; auto* w = new juce::AlertWindow ("Fit the tempo to the audio", "How many bars should this audio last?", juce::MessageBoxIconType::NoIcon);
            w->addTextEditor ("bars", "4"); w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey)); w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, rid] (int res) { if (res == 1) if (! Ops::fitTempoToBars (app, rid, w->getTextEditorContents ("bars").getDoubleValue())) AppState::showError ("Could not set the tempo", "Enter a number of bars above zero."); delete w; }), false);
            return;
        }
        if (id == 10001)
        {
            auto* w = new juce::AlertWindow ("Save an alternative", "Name this version of the project", juce::MessageBoxIconType::NoIcon);
            w->addTextEditor ("name", "Alternative " + juce::String (Ops::alternativeNames (app).size() + 1)); w->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey)); w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w] (int res) { if (res == 1 && w->getTextEditorContents ("name").trim().isNotEmpty()) Ops::saveAlternative (app, w->getTextEditorContents ("name").trim()); delete w; }), false);
            return;
        }
        const auto alts = Ops::alternativeNames (app);
        if (id >= 10010 && id < 10050) { if (id - 10010 < alts.size()) Ops::loadAlternative (app, alts[id - 10010]); return; }
        if (id >= 10060 && id < 10100) { if (id - 10060 < alts.size()) Ops::deleteAlternative (app, alts[id - 10060]); return; }
    }

    void menuItemSelected (int id, int) override
    {
        if (id == -1) return;
        if (id >= 10410 && id <= 10453 && logicCommand (id)) return;
        if (id >= 10500 && id <= 10699 && logicCommand2 (id)) return;
        if (id >= 10700 && id <= 10899 && (logicCommand3 (id) || logicCommand4 (id))) return;
        if (id >= 10760 && id <= 10829 && logicCommand4 (id)) return;
        if ((id >= 10860 && id <= 10866) && openFloater (id)) return;
        if (id == 10890) { auto f = juce::File::getSpecialLocation (juce::File::currentApplicationFile).getChildFile ("Contents/Resources/THIRD_PARTY_NOTICES.md"); if (f.existsAsFile()) f.startAsProcess(); return; }
        if (id > 9910 && id <= 9930 && id != 9930) { app.undoSteps (id - 9910); return; }
        if (id >= 9930 && id < 10200 && id != 10108) { handleOps (id); return; }
        if (id >= 11000 && id < 11100) { handleOps (id); return; }
        if (id == 9600)
        {
            chooser = std::make_unique<juce::FileChooser> ("Choose a movie", juce::File(), "*.mov;*.mp4;*.m4v");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
            {
                auto f = fc.getResult(); if (! f.existsAsFile()) return;
                videoWindow = std::make_unique<VideoWindow> (app, [this] { videoWindow.reset(); menuItemsChanged(); });
                videoWindow->open (f, [this, f] (bool ok) { if (! ok) { videoWindow.reset(); AppState::showError ("Could not open the movie", f.getFullPathName()); } menuItemsChanged(); });
            });
            return;
        }
        if (id == 9601) { videoWindow.reset(); menuItemsChanged(); return; }
        if (id == 9602 || id == 9603) { if (videoWindow != nullptr) videoWindow->offsetSec += id == 9602 ? -0.1 : 0.1; return; }
        if (id >= 9800 && id < 9830) { moreMenuCommands (id); return; }
        if (id >= 9850 && id < 9860) { app.bottom = LowerTabs::tabs()[(size_t) (id - 9850)].pane; if (app.bottom == BottomPane::editor) app.stepView = LowerTabs::tabs()[(size_t) (id - 9850)].step; app.refresh(); return; }
        if (id == 9700) { app.speakStatus(); return; }
        if (id == 9701) { app.selectRelativeRegion (1); return; }
        if (id == 9702) { app.selectRelativeRegion (-1); return; }
        if (id == 9703) { app.selectRelativeNote (1); return; }
        if (id == 9704) { app.selectRelativeNote (-1); return; }
        if (id == 9705) { app.announcementsOn = ! app.announcementsOn; menuItemsChanged(); return; }
        if (id == 9400) { app.engine.monitorDim = ! app.engine.monitorDim.load(); menuItemsChanged(); return; }
        if (id == 9401) { app.engine.monitorMono = ! app.engine.monitorMono.load(); menuItemsChanged(); return; }
        if (id == 9402) { app.engine.talkback = ! app.engine.talkback.load(); menuItemsChanged(); return; }
        if (id >= 9410 && id < 9415) { app.engine.monitorLevel = juce::Decibels::decibelsToGain ((float) (-6 * (id - 9410))); menuItemsChanged(); return; }
        if (id >= 9500 && id < 9600) { auto ol = juce::MidiOutput::getAvailableDevices(); app.setSurfaceDevice (id == 9500 || id - 9501 >= ol.size() ? juce::String() : ol[id - 9501].identifier); return; }
        if (id == 9837) { app.rippleMode = ! app.rippleMode; tracks.syncTools(); return; }
        if (id >= 9830 && id < 9837) { app.arrTool = id - 9830; app.refresh(); tracks.syncTools(); return; }
        if (id == 9860) { app.bottom = BottomPane::none; app.refresh(); return; }
        if (id == 9861) { app.uiInspectorW = 235; app.uiLibraryW = 450; app.uiLowerH = 0; app.uiHeaderW = 325; Layout::headerW = 325; app.saveLayout(); resized(); return; }
        if (id == 9862) { control.toggleFullScreen(); return; }
        if (id == 9868 || id == 9869 || (id >= 9906 && id - 9870 <= 150)) { const int h = id == 9869 ? Layout::trackH + 12 : id == 9868 ? Layout::trackH - 12 : id - 9870; Layout::trackH = juce::jlimit (36, 150, h); app.uiTrackH = Layout::trackH; app.saveLayout(); tracks.resized(); tracks.repaint(); return; }
        if (id >= 9300 && id < 9309) { app.recallScreenset (id - 9300); return; }
        if (id >= 9310 && id < 9319) { app.saveScreenset (id - 9310); return; }
        if (id >= 9100 && id < 9200)
        {
            auto list = juce::MidiOutput::getAvailableDevices();
            app.begin(); app.song.clockDevice = id == 9100 || id - 9101 >= list.size() ? juce::String() : list[id - 9101].identifier; app.changed();
            return;
        }
        if (id >= 500 && id - 500 < app.recentFiles.size()) { openFile (juce::File (app.recentFiles[id - 500])); return; }
        if (id >= 700 && id < 760) { if (id - 700 < (int) app.song.markers.size()) app.locate (app.song.markers[(size_t) (id - 700)].beat); return; }
        if (id >= 600 && id < 700)
        {
            auto list = ProjectTools::listBackups (app.projectFile);
            if (id - 600 < (int) list.size()) { auto f = list[(size_t) (id - 600)]; ifSafeToDiscard ([this, f] { if (! app.revertToBackup (f)) AppState::showError ("Could not open that version", "The saved version could not be read."); }); }
            return;
        }
        switch (id)
        {
            case 1: showChooser(); break;
            case 2: openProject(); break;
            case 3: if (app.projectFile.existsAsFile()) { app.save (app.projectFile); syncAll(); } else saveAs(); break;
            case 4: saveAs(); break;
            case 5: importMidi(); break;
            case 6: exportMidi(); break;
            case 7: importAudio(); break;
            case 8: importSessionChooser(); break;
            case 9090: app.begin(); app.song.clockOn = ! app.song.clockOn; app.changed(); break;
            case 9092: app.followClock = ! app.followClock.load(); break;
            case 9091: app.begin(); app.song.mtcOn = ! app.song.mtcOn; app.changed(); break;
            case 9060: confirmExport ("DAWproject", "Carried: tempo map, first signature, names, colours, volume, pan, mute, solo, sends, clip positions, fades, notes, packed audio.\nNot carried: plug-ins and their settings, automation, signature changes after the first bar, stretched or reversed audio (written at its original speed).\nNot checked here against Bitwig, Studio One or Cubase.", [this] { exportSessionChooser ("dawproject", "dawproject"); }); break;
            case 9061: confirmExport ("REAPER project", "Carried: tempo map, names, volume, pan, mute, solo, sends, items with fades, volume automation, notes.\nNot carried: pan and plug-in automation, plug-ins and their settings. Audio stays where it is (use Collect Media first).\nNot checked in REAPER itself.", [this] { exportSessionChooser ("rpp", "rpp"); }); break;
            case 9062: confirmExport ("OpenTimelineIO", "Carried: audio clip positions, source offsets, names, markers.\nNot carried: MIDI, gain, pan, fades, plug-ins, tempo (OTIO has none).", [this] { exportSessionChooser ("otio", "otio"); }); break;
            case 10108: confirmExport ("Final Cut Pro 7 XML", "Carried: audio clip positions, source offsets, names, mute and volume, at 30 frames a second.\nNot carried: MIDI, plug-ins, automation, fades, tempo. AAF itself cannot be written without Avid's SDK; this is the open format that Premiere, Resolve, Avid and audio post tools read.", [this] { exportSessionChooser ("fcpxml", "xml"); }); break;
            case 9063: confirmExport ("Package for another DAW", "For Pro Tools, Logic, Cubase, Nuendo, Studio One, FL Studio, Ableton, Bitwig, Digital Performer and Reason, whose own session files cannot be written.\nThe folder gets: one stem per track from the same start point (the start position is stored in each file as Broadcast WAV time reference), the mix, a MIDI file with the tempo and signature map, a DAWproject and a REAPER project, and README.txt with the tempo map, markers and migration steps.\nPlug-ins, automation and mixer settings are not carried by the stems; bounce effects first if you need them.", [this] { exportPackageChooser(); }); break;
            case 9064:
            {
                chooser = std::make_unique<juce::FileChooser> ("Choose where to put the package folder", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*");
                chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this] (const juce::FileChooser& fc)
                {
                    auto d = fc.getResult(); if (d == juce::File()) return;
                    const auto err = app.exportPackage (d.getChildFile ((app.projectFile.existsAsFile() ? app.projectFile.getFileNameWithoutExtension() : juce::String ("Untitled")) + " Package"));
                    if (err.isEmpty()) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Package written", "Stems, mix, MIDI file, DAWproject, REAPER project and README.txt are in the folder.");
                    else AppState::showError ("Could not write the package", err);
                });
                break;
            }
            case 9: showExport(); break;
            case 80: showProjectInfo(); break;
            case 81: relinkMissing(); break;
            case 82: if (auto plan = app.collectPlan(); plan.empty()) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Nothing to collect", "All audio files are already in the project folder."); else (new CollectJob (app, plan))->launchThread(); break;
            case 83: archiveProject(); break;
            case 84: if (app.projectFile.existsAsFile()) ProjectTools::makeBackup (app.projectFile); break;
            case 10: app.undo(); break;
            case 11: app.redo(); break;
            case 12: app.deleteSelection(); break;
            case 13: app.repeatRegion(); break;
            case 14: app.quantizeNotes (1.0); break;
            case 15: app.splitRegion(); break;
            case 17: if (editingNotes()) app.copyNotes(); else app.copyRegion(); break;
            case 18: if (editingNotes()) app.pasteNotes(); else app.pasteRegion(); break;
            case 19: if (auto* t = app.selectedTrack()) app.duplicateTrack (t->id); break;
            case 20: app.addTrack (false); break;
            case 21: app.addTrack (true); break;
            case 22: if (auto* t = app.selectedTrack()) app.deleteTrack (t->id); break;
            case 23: app.addTrackOfKind (Track::Audio); break;
            case 24: app.addTrackOfKind (Track::Bus); break;
            case 25: if (auto* t = app.selectedTrack()) app.clearAutomation (t->id); break;
            case 26: showNewTrack(); break;
            case 27: app.addPlayerTrack (Players::Drums); break;
            case 28: app.addPlayerTrack (Players::Bass); break;
            case 29: app.addPlayerTrack (Players::Keyboard); break;
            case 30: app.showLibrary = ! app.showLibrary; app.refresh(); break;
            case 31: app.bottom = app.bottom == BottomPane::editor ? BottomPane::none : BottomPane::editor; app.refresh(); break;
            case 32: app.bottom = app.bottom == BottomPane::mixer ? BottomPane::none : BottomPane::mixer; app.refresh(); break;
            case 33: app.showAutomation = ! app.showAutomation; app.refresh(); break;
            case 34: app.showInspector = ! app.showInspector; app.refresh(); break;
            case 35: tracks.zoomBy (1.3); break;
            case 36: tracks.zoomBy (1.0 / 1.3); break;
            case 37: tracks.zoomToFit(); break;
            case 38: app.musicalTyping = ! app.musicalTyping; releaseTypedNotes(); app.refresh(); break;
            case 9899:
                if (loopWindow != nullptr) loopWindow.reset();
                else loopWindow = std::make_unique<LoopBrowser> (app, [this] { loopWindow.reset(); menuItemsChanged(); });
                menuItemsChanged(); break;
            case 9896:
                if (tunerWindow != nullptr) tunerWindow.reset();
                else tunerWindow = std::make_unique<TunerWindow> (app, [this] { tunerWindow.reset(); menuItemsChanged(); });
                menuItemsChanged(); break;
            case 9895:
                if (keyboardWindow != nullptr) { keyboardWindow.reset(); app.musicalTyping = false; releaseTypedNotes(); }
                else
                {
                    keyboardWindow = std::make_unique<VirtualKeyboard> (app, [this] { app.musicalTyping = false; releaseTypedNotes(); keyboardWindow.reset(); menuItemsChanged(); });
                    keyboardWindow->addKeyListener (this);               // the computer keys play the piano while its window has the focus
                    app.musicalTyping = true;
                }
                app.refresh();
                menuItemsChanged(); break;
            case 9990: app.toggleRecord(); break;
            case 10304: showProjectSettings (app, 0); break;
            case 9991: showProjectSettings (app, 2); break;
            case 9992: showProjectSettings (app, 1); break;
            case 9993: closeFrontWindow(); break;
            case 10300: if (markerWin != nullptr) markerWin.reset(); else markerWin = std::make_unique<MarkerListWindow> (app, [this] { markerWin.reset(); menuItemsChanged(); }); menuItemsChanged(); break;
            case 10301: if (sigWin != nullptr) sigWin.reset(); else sigWin = std::make_unique<SignatureListWindow> (app, [this] { sigWin.reset(); menuItemsChanged(); }); menuItemsChanged(); break;
            case 10302: if (audioWin != nullptr) audioWin.reset(); else audioWin = std::make_unique<ProjectAudioWindow> (app, [this] { audioWin.reset(); menuItemsChanged(); }); menuItemsChanged(); break;
            case 10303: if (undoWin != nullptr) undoWin.reset(); else undoWin = std::make_unique<UndoHistoryWindow> (app, [this] { undoWin.reset(); menuItemsChanged(); }); menuItemsChanged(); break;
            case 9994: showKeyCommands (app); break;
            case 40: showSettingsWindow (app); break;
            case 42: app.song.countIn = ! app.song.countIn; app.changed(); break;
            case 43: app.song.metronome = ! app.song.metronome; app.changed(); break;
            case 44: app.focusEditor = true; app.selectAllNotes(); break;
            case 45: app.joinRegions(); break;
            case 46: if (auto* r = app.selectedRegion()) { app.begin(); r->loop = ! r->loop; app.changed(); } break;
            case 47: if (auto* r = app.selectedRegion()) { app.begin(); r->mute = ! r->mute; app.changed(); } break;
            case 48: if (auto* r = app.selectedRegion()) { app.begin(); app.song.cycleStart = r->start; app.song.cycleEnd = r->start + r->length; app.song.cycleOn = true; app.changed(); } break;
            case 49: app.legatoNotes(); break;
            case 50: app.humanizeNotes(); break;
            case 51: app.showGlobal = ! app.showGlobal; app.refresh(); break;
            case 52: if (app.captureRecording() == 0) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Nothing to capture", "No notes were played on a software instrument track in the last minute (notes played while recording are already in the recording)."); break;
            case 90: app.begin(); app.song.punchOn = ! app.song.punchOn; if (app.song.punchOn && app.song.punchOut <= app.song.punchIn) { app.song.punchIn = app.song.cycleStart; app.song.punchOut = app.song.cycleEnd; } app.changed(); break;
            case 91: app.begin(); app.song.punchIn = app.song.cycleStart; app.song.punchOut = app.song.cycleEnd; app.changed(); break;
            case 92: if (auto* r = app.selectedRegion()) { app.begin(); app.song.punchIn = r->start; app.song.punchOut = r->start + r->length; app.changed(); } break;
            case 93: app.begin(); app.song.autoCrossfade = ! app.song.autoCrossfade; app.changed(); break;
            case 100: case 101: case 102: case 104: app.begin(); app.song.preRoll = (id - 100) * app.song.barBeats(); app.changed(); break;
            case 110: case 111: case 112: app.begin(); app.song.postRoll = (id - 110) * app.song.barBeats(); app.changed(); break;
            case 60: toggleMixerWindow(); break;
            case 61: toggleRollWindow(); break;
            case 62: app.engine.setWindowsVisible (! app.engine.anyWindowVisible()); break;
            case 70: showKeyCommands (app); break;
            case 71: showRemapKeys (app); break;
            case 72: app.engine.enableAllPlugins(); menuItemsChanged(); break;
            case 73: app.setSandboxPlugins (! app.engine.sandboxPlugins.load()); menuItemsChanged(); break;
            default: break;
        }
    }

    // ---------- keyboard ----------
    /** Cmd+W: closes the window in front, whichever it is (a plug-in, the keyboard, the floating mixer...), but never the project window. */
    bool closeFrontWindow()
    {
        auto* mine = getTopLevelComponent();
        for (int i = 0; i < juce::TopLevelWindow::getNumTopLevelWindows(); ++i)
            if (auto* w = juce::TopLevelWindow::getTopLevelWindow (i))
                if (w->isActiveWindow() && w != mine && w->isVisible())
                {
                    if (auto* dw = dynamic_cast<juce::DocumentWindow*> (w)) dw->closeButtonPressed(); else w->setVisible (false);
                    return true;
                }
        return false;
    }
    /** Cmd+Up / Cmd+Down: taller or shorter tracks, as Logic's vertical zoom. */
    void zoomVertical (int dir)
    {
        Layout::trackH = juce::jlimit (36, 150, Layout::trackH + dir * 12); app.uiTrackH = Layout::trackH;
        static_cast<juce::Component&> (tracks).resized(); tracks.repaint();
    }
    static bool typingInTextField() { return dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) != nullptr; }
    bool editingNotes() { return app.focusEditor && app.notesRegion() != nullptr && (app.bottom == BottomPane::editor || rollWindow != nullptr); }

    bool keyPressed (const juce::KeyPress& key, juce::Component*) override
    {
        if (overlay != nullptr || typingInTextField()) return false;
        const auto k = app.translateKey (key);
        if (k == juce::KeyPress()) return true;           // this key was moved to another shortcut
        const auto mods = k.getModifiers();
        const int code = k.getKeyCode();
        const bool shift = mods.isShiftDown(), alt = mods.isAltDown(), ctrl = mods.isCtrlDown();
        const bool notes = editingNotes();
        if (mods.isCommandDown())
        {
            if (code == 'Z') { if (shift) app.redo(); else app.undo(); return true; }
            if (code == 'W') { closeFrontWindow(); return true; }
            if (code == 'X') { if (editingNotes()) app.copyNotes(); else app.copyRegion(); app.deleteSelection(); return true; }
            if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey) { zoomVertical (code == juce::KeyPress::upKey ? 1 : -1); return true; }
            if (code == 'S') { if (alt) app.addTrack (false); else menuItemSelected (shift ? 4 : 3, 0); return true; }
            if (code == 'O') { openProject(); return true; }
            if (code == 'N') { if (alt) showNewTrack(); else showChooser(); return true; }
            if (code == 'A') { if (alt) app.addTrackOfKind (Track::Audio); else menuItemSelected (44, 0); return true; }
            if (code == 'R') { if (shift) menuItemSelected (52, 0); else app.repeatRegion(); return true; }
            if (code == 'T') { app.splitRegion(); return true; }
            if (code == 'J') { app.joinRegions(); return true; }
            if (code == 'U') { menuItemSelected (shift ? 9896 : 48, 0); return true; }
            if (code == 'C') { menuItemSelected (17, 0); return true; }
            if (code == 'V') { menuItemSelected (18, 0); return true; }
            if (code == 'D') { menuItemSelected (19, 0); return true; }
            if (code == 'B') { showExport(); return true; }
            if (code == 'K') { menuItemSelected (shift ? 9895 : 38, 0); return true; }
            if (code == 'L' && shift) { menuItemSelected (9899, 0); return true; }
            if (code == ',') { showSettingsWindow (app); return true; }
            if (code == '/') { menuItemSelected (10103, 0); return true; }
            if (code == '2') { toggleMixerWindow(); return true; }
            if (code == '4') { toggleRollWindow(); return true; }
            if (code == juce::KeyPress::backspaceKey || code == juce::KeyPress::deleteKey) { menuItemSelected (22, 0); return true; }
            if (code == juce::KeyPress::rightKey) { tracks.zoomBy (1.3); return true; }
            if (code == juce::KeyPress::leftKey) { tracks.zoomBy (1.0 / 1.3); return true; }
            return false;
        }
        if (code == juce::KeyPress::spaceKey) { app.togglePlay(); return true; }
        if (code == juce::KeyPress::returnKey) { app.locate (0); return true; }
        if (code == juce::KeyPress::backspaceKey || code == juce::KeyPress::deleteKey) { app.deleteSelection(); return true; }
        if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey)
        {
            const int dir = code == juce::KeyPress::upKey ? 1 : -1;
            if (alt) { if (notes) app.nudgeNotes (0, dir * (shift ? 12 : 1)); return true; }
            auto& ts = app.song.tracks;
            for (int i = 0; i < (int) ts.size(); ++i)
                if (ts[(size_t) i].id == app.selTrack) { app.selectTrack (ts[(size_t) juce::jlimit (0, (int) ts.size() - 1, i - dir)].id); break; }
            return true;
        }
        if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
        {
            const int dir = code == juce::KeyPress::rightKey ? 1 : -1;
            if (alt)
            {
                if (notes) app.nudgeNotes (dir * app.grid, 0);
                else if (auto* r = app.selectedRegion())
                {
                    app.begin();
                    r->start = juce::jmax (0.0, r->start + dir * (app.snapBeats() > 0 ? app.snapBeats() : 0.25));
                    app.song.fit (r->start + r->length, 2);
                    app.changed();
                }
            }
            else selectAdjacentRegion (dir);
            return true;
        }
        if (code == ',' || code == '<') { app.locate (juce::jmax (0.0, app.barFloor (app.position() - 0.01) - (shift ? 7 : 0) * app.song.barBeats())); return true; }
        if (code == '.' || code == '>') { app.locate (app.barFloor (app.position()) + (shift ? 8 : 1) * app.song.barBeats()); return true; }
        if (alt && code == 'K') { showKeyCommands (app); return true; }
        if (app.musicalTyping)
        {
            if (code == 'Z') { octave = juce::jmax (24, octave - 12); return true; }
            if (code == 'X') { octave = juce::jmin (96, octave + 12); return true; }
            return typingIndex (code) >= 0;
        }
        if (ctrl && alt && code == 'S') { app.speakStatus(); return true; }
        if (ctrl && code == juce::KeyPress::rightKey) { app.selectRelativeRegion (1); return true; }
        if (ctrl && code == juce::KeyPress::leftKey) { app.selectRelativeRegion (-1); return true; }
        if (ctrl && code == '.') { app.selectRelativeNote (1); return true; }
        if (ctrl && code == ',') { app.selectRelativeNote (-1); return true; }
        if (ctrl && code == 'B') { menuItemSelected (10150, 0); return true; }
        if (shift && code == 'R') { menuItemSelected (52, 0); return true; }
        if (! shift && ! alt && ! ctrl && code >= '1' && code <= '9') { app.recallScreenset ((int) (code - '1')); return true; }      // Logic: the number keys switch screensets
        if (ctrl && code >= '1' && code <= '9') { if (shift) app.saveScreenset ((int) (code - '1')); else app.recallScreenset ((int) (code - '1')); return true; }
        if (ctrl && code == 'M') { menuItemSelected (47, 0); return true; }
        switch (code)
        {
            case 'R': app.toggleRecord(); return true;
            case 'C': app.begin(); app.song.cycleOn = ! app.song.cycleOn; app.changed(); return true;
            case 'K': menuItemSelected (shift ? 42 : 43, 0); return true;
            case 'X': menuItemSelected (32, 0); return true;
            case 'P': app.bottom = BottomPane::editor; app.stepView = false; app.refresh(); return true;
            case 'B': app.bottom = app.bottom == BottomPane::smart ? BottomPane::none : BottomPane::smart; app.refresh(); return true;       // Smart Controls
            case 'N': app.bottom = app.bottom == BottomPane::score ? BottomPane::none : BottomPane::score; app.refresh(); return true;      // Score
            case 'D': app.bottom = app.bottom == BottomPane::events ? BottomPane::none : BottomPane::events; app.refresh(); return true;    // lists: Event List
            case 'O': menuItemSelected (9899, 0); return true;                                                                              // Loop Browser
            case 'E': menuItemSelected (31, 0); return true;
            case 'I': menuItemSelected (34, 0); return true;
            case 'Y': menuItemSelected (30, 0); return true;
            case 'A': menuItemSelected (33, 0); return true;
            case 'M': if (auto* t = app.selectedTrack()) { app.begin(); t->mute = ! t->mute; app.changed(); } return true;
            case 'S': if (auto* t = app.selectedTrack()) { app.begin(); t->solo = ! t->solo; app.changed(); } return true;
            case 'L': menuItemSelected (46, 0); return true;
            case 'Q': app.quantizeNotes (1.0); return true;
            case 'T': app.rollTool = app.rollTool == 0 ? 1 : 0; app.refresh(); return true;
            case 'V': menuItemSelected (62, 0); return true;
            case 'Z': tracks.zoomToFit(); return true;
            case 'G': menuItemSelected (51, 0); return true;
            default: break;
        }
        return false;
    }

    bool keyStateChanged (bool, juce::Component*) override
    {
        if (! app.musicalTyping || overlay != nullptr || typingInTextField() || juce::ModifierKeys::currentModifiers.isCommandDown()) return false;
        static const char keys[] = "AWSEDFTGYHUJKOLP;";
        bool any = false;
        for (int i = 0; keys[i] != 0; ++i)
        {
            const bool down = juce::KeyPress::isKeyCurrentlyDown (keys[i]);
            if (down && heldKeys[i] < 0)
            {
                auto* t = app.selectedTrack();
                static const int drumMap[] = { 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52 };
                heldKeys[i] = (t != nullptr && t->drums) ? drumMap[i] : octave + i;
                app.liveNoteOn (heldKeys[i], 100); any = true;
            }
            else if (! down && heldKeys[i] >= 0) { app.liveNoteOff (heldKeys[i]); heldKeys[i] = -1; any = true; }
        }
        return any;
    }

    // ---------- files dropped on the window ----------
    bool isInterestedInFileDrag (const juce::StringArray& files) override
    {
        for (auto& f : files) if (isAudioFile (juce::File (f)) || AppState::isSessionFile (juce::File (f)) || juce::File (f).hasFileExtension ("overdub;mid;midi")) return true;
        return false;
    }
    void filesDropped (const juce::StringArray& files, int, int) override
    {
        for (auto& f : files)
        {
            juce::File file (f);
            if (AppState::isSessionFile (file)) { importSessionFile (file); return; }
            if (file.hasFileExtension ("overdub")) { openFile (file); return; }
            if (file.hasFileExtension ("mid;midi")) { ifSafeToDiscard ([this, file] { if (! app.importMidi (file)) AppState::showError ("Could not import", "No notes were found in that MIDI file."); }); return; }
        }
        for (auto& f : files)
            if (isAudioFile (juce::File (f)) && ! app.importAudio (juce::File (f)))
                AppState::showError ("Could not import", juce::File (f).getFileName() + " could not be read as audio.");
    }
    static bool isAudioFile (const juce::File& f) { return f.hasFileExtension ("wav;aif;aiff;mp3;flac;ogg;m4a;caf;aac"); }

    // ---------- overlays ----------
    void closeOverlay() { overlay.reset(); grabKeyboardFocus(); }
    void discardAutosaveNow() { app.discardAutosave(); }

    void showChooser()
    {
        auto c = std::make_unique<ProjectChooser> (app);
        auto* raw = c.get();
        c->onCancel = [this] { closeOverlay(); };
        c->onChoose = [this] (NewProjectOptions o) { closeOverlay(); ifSafeToDiscard ([this, o] { app.newProject (o); }); };
        c->onOpenFile = [this] (juce::File f) { closeOverlay(); openFile (f); };
        c->onBrowse = [this] { closeOverlay(); openProject(); };
        setOverlay (std::make_unique<Overlay> (std::move (c), 1042, 800));
        overlay->onReturn = [raw] { raw->confirm(); };
    }

    void showNewTrack()
    {
        auto c = std::make_unique<NewTrackDialog>();
        auto* raw = c.get();
        c->onCancel = [this] { closeOverlay(); };
        c->onCreate = [this] (NewTrackChoice ch)
        {
            closeOverlay();
            for (int i = 0; i < juce::jlimit (1, 16, ch.count); ++i)
            {
                switch (ch.option)
                {
                    case NewTrackChoice::Instrument: app.addTrack (false); break;
                    case NewTrackChoice::DrumKit: app.addTrack (true); break;
                    case NewTrackChoice::Pattern: app.addTrack (true); app.stepView = true; app.bottom = BottomPane::editor; break;
                    case NewTrackChoice::Drummer: app.addPlayerTrack (Players::Drums, ch.style); break;
                    case NewTrackChoice::BassPlayer: app.addPlayerTrack (Players::Bass, ch.style); break;
                    case NewTrackChoice::KeyboardPlayer: app.addPlayerTrack (Players::Keyboard, ch.style); break;
                    case NewTrackChoice::Audio:
                    {
                        const int id = app.addTrackOfKind (Track::Audio);
                        if (auto* t = app.song.track (id)) { t->input = ch.input; t->monitor = ch.monitor; t->stereo = ch.input < 0; }
                        if (ch.monitor) app.engine.enableInputs();
                        app.changed();
                        break;
                    }
                    default: app.addTrackOfKind (Track::Bus); break;
                }
            }
            if (ch.option <= NewTrackChoice::DrumKit && ch.openLibrary) { app.showLibrary = true; app.refresh(); }
        };
        setOverlay (std::make_unique<Overlay> (std::move (c), 930, 633));
        overlay->onReturn = [raw] { raw->confirm(); };
    }

    void showExport()
    {
        auto c = std::make_unique<ExportDialog> (app);
        auto* raw = c.get();
        c->onCancel = [this] { closeOverlay(); };
        c->onBounce = [this] (ExportOptions o)
        {
            closeOverlay();
            const juce::String ext = ExportOptions::extension (o.format);
            const auto name = (app.projectFile.existsAsFile() ? app.projectFile.getFileNameWithoutExtension() : juce::String ("Untitled")) + "." + ext;
            chooser = std::make_unique<juce::FileChooser> ("Bounce to audio file", juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile (name), "*." + ext);
            chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                                  [this, o, ext] (const juce::FileChooser& fc)
            {
                auto f = fc.getResult();
                if (f != juce::File()) (new BounceJob (app, f.withFileExtension (ext), o))->launchThread();
            });
        };
        setOverlay (std::make_unique<Overlay> (std::move (c), 790, 520));
        overlay->onReturn = [raw] { raw->confirm(); };
    }

    // ---------- separate windows ----------
    void toggleMixerWindow()
    {
        if (mixerWindow != nullptr) { floatMixer = nullptr; mixerWindow.reset(); menuItemsChanged(); return; }
        floatMixer = new Mixer (app);
        juce::Component::SafePointer<MainComponent> safe (this);
        mixerWindow = std::make_unique<FloatingWindow> ("Mixer - Overdub Studio", floatMixer, 1180, 600,
            [safe] { juce::MessageManager::callAsync ([safe] { if (safe != nullptr && safe->mixerWindow != nullptr) safe->toggleMixerWindow(); }); });
        mixerWindow->addKeyListener (this);
        floatMixer->sync();
        menuItemsChanged();
    }
    void toggleRollWindow()
    {
        if (rollWindow != nullptr) { floatRoll = nullptr; rollWindow.reset(); menuItemsChanged(); return; }
        floatRoll = new PianoRoll (app);
        juce::Component::SafePointer<MainComponent> safe (this);
        rollWindow = std::make_unique<FloatingWindow> ("Piano Roll - Overdub Studio", floatRoll, 1180, 620,
            [safe] { juce::MessageManager::callAsync ([safe] { if (safe != nullptr && safe->rollWindow != nullptr) safe->toggleRollWindow(); }); });
        rollWindow->addKeyListener (this);
        floatRoll->sync();
        menuItemsChanged();
    }
    juce::Component* floatingMixer() { return floatMixer; }
    juce::Component* floatingRoll() { return floatRoll; }

    /** Runs `then` straight away if nothing is unsaved; otherwise asks whether to save first. */
    void ifSafeToDiscard (std::function<void()> then)
    {
        if (! app.dirty || tests != nullptr) { then(); return; }
        juce::AlertWindow::showYesNoCancelBox (juce::MessageBoxIconType::NoIcon, "Save changes?",
            "This project has changes that have not been saved.", "Save", "Don't Save", "Cancel", this,
            juce::ModalCallbackFunction::create ([this, then] (int r)
            {
                if (r == 2) { then(); return; }
                if (r != 1) return;
                if (app.projectFile.existsAsFile()) { if (app.save (app.projectFile)) then(); else AppState::showError ("Could not save project", "The file could not be written."); }
                else saveAs (then);
            }));
    }

private:
    AppState app;
    OverdubLook look;
    juce::TooltipWindow tooltip { this, 600 };
    Divider divInspector { true }, divLibrary { true }, divLower { false };
    int lowerHeightNow = 380;
    LowerTabs lowerTabs; AudioEditor audioEd; EventList events; SmartControls smart; ScoreEditor score { app }; SessionView session { app }; FlexEditor flex { app };
    ControlBar control; TracksView tracks; PianoRoll roll; PlayerEditor player; CompEditor comp; Mixer mixer; Library library; Inspector inspector;
    std::unique_ptr<Overlay> overlay;
    std::unique_ptr<FloatingWindow> mixerWindow, rollWindow;
    Mixer* floatMixer = nullptr; PianoRoll* floatRoll = nullptr;
    std::unique_ptr<SelfTest> tests;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<VideoWindow> videoWindow;
    std::unique_ptr<VirtualKeyboard> keyboardWindow;
    std::unique_ptr<MarkerListWindow> markerWin; std::unique_ptr<SignatureListWindow> sigWin; std::unique_ptr<ProjectAudioWindow> audioWin; std::unique_ptr<UndoHistoryWindow> undoWin;
    std::unique_ptr<TunerWindow> tunerWindow;
    std::unique_ptr<LoopBrowser> loopWindow;
    std::unique_ptr<AudioSuiteWindow> suiteWindow;
    int octave = 60;
    int heldKeys[17] = { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };
    juce::String lastLayout;

    void releaseTypedNotes() { for (auto& h : heldKeys) if (h >= 0) { app.liveNoteOff (h); h = -1; } }

    void selectAdjacentRegion (int dir)
    {
        auto* t = app.selectedTrack();
        if (t == nullptr || t->regions.empty()) return;
        auto* cur = app.selectedRegion();
        const Region* best = nullptr;
        for (auto& r : t->regions)
        {
            if (cur == nullptr) { if (best == nullptr || r.start < best->start) best = &r; continue; }
            if (dir > 0 && r.start > cur->start && (best == nullptr || r.start < best->start)) best = &r;
            if (dir < 0 && r.start < cur->start && (best == nullptr || r.start > best->start)) best = &r;
        }
        if (best != nullptr) app.selectRegion (best->id);
    }

    void setOverlay (std::unique_ptr<Overlay> o)
    {
        overlay = std::move (o);
        overlay->onEscape = [this] { closeOverlay(); };
        addAndMakeVisible (*overlay);
        overlay->setBounds (getLocalBounds());
        overlay->toFront (true);
        overlay->grabKeyboardFocus();
    }

    static int typingIndex (int code)
    {
        static const char keys[] = "AWSEDFTGYHUJKOLP;";
        for (int i = 0; keys[i] != 0; ++i) if (code == keys[i]) return i;
        return -1;
    }

    void changeListenerCallback (juce::ChangeBroadcaster* src) override
    {
        if (src == &app.engine.known) app.engine.savePluginList();
        syncAll();
    }

    void syncAll()
    {
       #if JUCE_MAC
        if (auto* top = getTopLevelComponent())
            if (auto* p = top->getPeer())
                overdubSetWindowState (p->getNativeHandle(), ((app.projectFile.existsAsFile() ? app.projectFile.getFileNameWithoutExtension() : juce::String ("Untitled")) + " - Tracks").toRawUTF8(), app.dirty);
       #endif
        auto* reg = app.song.region (app.editRegion);
        int ct = 0, cg = 0;
        const juce::String layout = juce::String ((int) app.bottom) + (app.showLibrary ? "L" : "") + (app.showInspector ? "I" : "") + (reg != nullptr && reg->player != 0 ? "P" : "") + (CompEditor::groupOf (app, ct, cg) ? "C" : "");
        if (layout != lastLayout) { lastLayout = layout; resized(); }
        control.sync(); tracks.sync(); library.sync();
        if (app.showInspector) inspector.sync();
        if (roll.isVisible()) roll.sync();
        if (score.isVisible()) score.sync();
        if (session.isVisible()) session.repaint();
        if (player.isVisible()) player.sync();
        if (comp.isVisible()) comp.sync();
        if (app.bottom == BottomPane::mixer) mixer.sync();
        if (floatMixer != nullptr) floatMixer->sync();
        if (floatRoll != nullptr) floatRoll->sync();
        menuItemsChanged();
        if (auto* w = dynamic_cast<juce::DocumentWindow*> (getTopLevelComponent()))
            w->setName ((app.projectFile.existsAsFile() ? app.projectFile.getFileNameWithoutExtension() : juce::String ("Untitled")) + (app.dirty ? " (edited)" : "") + " - Overdub Studio");
    }

    void openFile (const juce::File& f)
    {
        if (! f.existsAsFile()) { AppState::showError ("Could not open project", f.getFullPathName() + " no longer exists."); return; }
        ifSafeToDiscard ([this, f]
        {
            if (! app.open (f)) { AppState::showError ("Could not open project", app.lastOpenError); return; }
            reportMissingMedia();
        });
    }

    void reportMissingMedia()
    {
        const auto& m = app.lastMedia;
        if (m.stillMissing.empty()) return;
        juce::String list;
        for (size_t i = 0; i < m.stillMissing.size() && i < 8; ++i) list << "\n  " << juce::File (m.stillMissing[i]).getFileName();
        if (m.stillMissing.size() > 8) list << "\n  and " << juce::String ((int) m.stillMissing.size() - 8) << " more";
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::NoIcon, juce::String ((int) m.stillMissing.size()) + " audio files are missing",
            "These files could not be found where the project expects them:" + list + "\n\nChoose a folder to search for them.", "Search a Folder...", "Later", this,
            juce::ModalCallbackFunction::create ([this] (int r) { if (r == 1) relinkMissing(); }));
    }

    void relinkMissing()
    {
        chooser = std::make_unique<juce::FileChooser> ("Choose the folder that holds the missing audio files", app.projectFile.existsAsFile() ? app.projectFile.getParentDirectory() : juce::File());
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this] (const juce::FileChooser& fc)
        {
            auto folder = fc.getResult();
            if (! folder.isDirectory()) return;
            const int n = app.relinkFrom (folder);
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Relink finished",
                juce::String (n) + " files were found." + (app.lastMedia.stillMissing.empty() ? juce::String() : "\n" + juce::String ((int) app.lastMedia.stillMissing.size()) + " are still missing."));
        });
    }

    void showProjectInfo()
    {
        auto* w = new juce::AlertWindow ("Project Info and Notes", "Notes are saved with the project.", juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("notes", app.song.notes, "Notes:", false);
        if (auto* te = w->getTextEditor ("notes")) { te->setMultiLine (true, true); te->setReturnKeyStartsNewLine (true); te->setSize (420, 160); }
        w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey, juce::ModifierKeys::commandModifier, 0));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w] (int r)
        {
            if (r == 1) { app.begin(); app.song.notes = w->getTextEditorContents ("notes"); app.changed(); }
        }), true);
    }

    void archiveProject()
    {
        const auto name = app.projectFile.existsAsFile() ? app.projectFile.getFileNameWithoutExtension() : juce::String ("Untitled");
        chooser = std::make_unique<juce::FileChooser> ("Archive project", juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile (name + ".zip"), "*.zip");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [this, name] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f == juce::File()) return;
            app.captureStates();
            (new ArchiveJob (app.song, name, f.withFileExtension ("zip")))->launchThread();
        });
    }
    void openProject()
    {
        chooser = std::make_unique<juce::FileChooser> ("Open project", juce::File(), "*.overdub");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f.existsAsFile()) openFile (f);
        });
    }
    void saveAs (std::function<void()> then = nullptr)
    {
        chooser = std::make_unique<juce::FileChooser> ("Save project", juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Untitled.overdub"), "*.overdub");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this, then] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f == juce::File()) return;
            if (! app.save (f.withFileExtension ("overdub"))) { AppState::showError ("Could not save project", "The file could not be written."); return; }
            syncAll();
            if (then) then();
        });
    }
    void importMidi()
    {
        chooser = std::make_unique<juce::FileChooser> ("Import MIDI file", juce::File(), "*.mid;*.midi");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f.existsAsFile())
                ifSafeToDiscard ([this, f] { if (! app.importMidi (f)) AppState::showError ("Could not import", "No notes were found in that MIDI file."); });
        });
    }
    void importSessionFile (const juce::File& f)
    {
        ifSafeToDiscard ([this, f]
        {
            juce::String report;
            if (app.importSession (f, report))
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Imported " + f.getFileName(), report);
            else AppState::showError ("Could not import " + f.getFileName(), report);
        });
    }
    // ---------- screenshots of the real interface (for design review): --shot <folder> [--scale 2] [--size 1440x900] ----------
    void startShots (const juce::String& args)
    {
        auto after = [&args] (const juce::String& key, const juce::String& def) { const int i = args.indexOf (key + " "); return i < 0 ? def : args.substring (i + key.length() + 1).upToFirstOccurrenceOf (" ", false, false).unquoted(); };
        const juce::File out (after ("--shot", ""));
        const float scale = after ("--scale", "2").getFloatValue();
        const auto size = juce::StringArray::fromTokens (after ("--size", "1440x900"), "x", "");
        out.createDirectory();
        if (auto* top = getTopLevelComponent()) top->setSize (size[0].getIntValue(), size[1].getIntValue());
        auto tone = out.getChildFile ("shot-tone.wav");
        {
            juce::AudioBuffer<float> b (1, 44100 * 6); juce::Random r (4);
            for (int i = 0; i < b.getNumSamples(); ++i) { const float env = 0.5f + 0.5f * std::sin (i * 0.00013f); b.setSample (0, i, env * (0.5f * (float) std::sin (i * 0.06) + 0.25f * (r.nextFloat() - 0.5f)) * (1.0f + std::sin (i * 0.0009f) * 0.5f)); }
            std::unique_ptr<juce::OutputStream> os (tone.createOutputStream()); juce::WavAudioFormat wav;
            if (os != nullptr) if (auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (16))) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }
        const int au = app.addTrackOfKind (Track::Audio, "Vocals"); app.importAudio (tone, au, 4.0);
        const int audioRegion = app.song.track (au)->regions[0].id;
        app.selTrack = app.song.tracks.front().id; app.selRegion = app.editRegion = 0;
        for (auto& r : app.song.tracks[1].regions) { app.selRegion = app.editRegion = r.id; app.selTrack = app.song.tracks[1].id; break; }
        struct Scene { const char* name; std::function<void()> setup; };
        auto scenes = std::make_shared<std::vector<Scene>> (std::vector<Scene> {
            { "1-arrangement-piano-roll", [this] { app.bottom = BottomPane::editor; app.stepView = false; app.showInspector = true; app.showLibrary = true; } },
            { "2-mixer", [this] { app.bottom = BottomPane::mixer; } },
            { "3-audio-editor", [this, audioRegion, au] { app.selTrack = au; app.selRegion = app.editRegion = audioRegion; app.bottom = BottomPane::audio; } },
            { "4-event-list", [this] { app.selTrack = app.song.tracks[1].id; app.selRegion = app.editRegion = app.song.tracks[1].regions[0].id; app.bottom = BottomPane::events; } },
            { "5-smart-controls", [this] { app.bottom = BottomPane::smart; } },
            { "6-arrangement-only", [this] { app.bottom = BottomPane::none; } },
            { "11-comp-editor", [this, audioRegion, au]
              {
                  auto* t = app.song.track (au); if (t == nullptr) return;
                  if (true)
                  {
                      bool have = false; for (auto& r : t->regions) if (r.takeGroup != 0) have = true;
                      if (! have)
                      {
                          Region base = t->regions[0]; const int group = app.song.newId(); int last = 0;
                          t->regions.clear();
                          for (int k = 0; k < 3; ++k) { Region tk = base; tk.id = app.song.newId(); tk.name = "Vocals Take " + juce::String (k + 1); tk.offset = base.offset + k * 0.4; tk.takeGroup = group; tk.takeIndex = k + 1; tk.isTake = true; t->regions.push_back (tk); last = tk.id; }
                          Region comp = *app.song.region (last); comp.id = app.song.newId(); comp.isTake = false; comp.name = "Vocals Comp"; t->regions.push_back (comp);
                          app.selTrack = au; app.selRegion = comp.id; app.editRegion = 0;
                      }
                  }
                  app.bottom = BottomPane::editor; app.stepView = false;
              } },
            { "7-step-sequencer", [this] { app.selTrack = app.song.tracks.front().id; if (! app.song.tracks.front().regions.empty()) app.selRegion = app.editRegion = app.song.tracks.front().regions[0].id; app.bottom = BottomPane::editor; app.stepView = true; } } });
        auto step = std::make_shared<std::function<void (int)>> ();
        *step = [this, scenes, step, out, scale] (int i)
        {
            if (i >= (int) scenes->size())
            {
                auto snap = [out, scale] (juce::Component& c, const juce::String& name)
                {
                    juce::Image img (juce::Image::ARGB, (int) (c.getWidth() * scale), (int) (c.getHeight() * scale), true);
                    { juce::Graphics g (img); g.addTransform (juce::AffineTransform::scale (scale)); g.fillAll (Theme::bg); c.paintEntireComponent (g, false); }
                    juce::FileOutputStream os (out.getChildFile (name + ".png")); os.setPosition (0); os.truncate();
                    juce::PNGImageFormat png; if (os.openedOk()) png.writeImageToStream (img, os);
                };
                { ExportDialog d (app); d.setSize (d.getWidth() > 0 ? d.getWidth() : 520, d.getHeight() > 0 ? d.getHeight() : 560); snap (d, "8-export"); }
                { NewTrackDialog d; if (d.getWidth() < 10) d.setSize (930, 633); snap (d, "9-new-track"); }
                { SamplerInstrument s; std::unique_ptr<juce::AudioProcessorEditor> ed (s.createEditor()); snap (*ed, "10-sampler"); }
                {
                    const char* names[3] = { "12-settings-general", "13-settings-audio", "14-settings-plugins" };
                    for (int k = 0; k < 3; ++k) { SettingsPane pane (app, k); snap (pane, names[k]); }
                }
                { ProjectChooser d (app); d.setSize (1042, 800); snap (d, "15-project-chooser"); }
                { RemapKeyPanel d (app); snap (d, "16-remap-key"); }
                {
                    KeyCommands::Panel p; juce::Viewport vp; vp.setViewedComponent (&p, false); vp.setScrollBarsShown (true, false); vp.setSize (576, 620); snap (vp, "17-key-commands");
                }
                for (const auto& fxNameS : Builtin::names())
                {
                    const char* fxName = fxNameS.toRawUTF8();
                    const int id = app.song.tracks[1].id;
                    app.addBuiltinEffect (id, fxName);
                    if (auto* fl = app.fxList (id))
                        if (auto* bf = dynamic_cast<BuiltinFx*> (app.engine.effectProcessor (id, (int) fl->size() - 1)))
                        {
                            PluginFrame frame (*bf, bf->createEditor(), fxName, [] { return false; }, [] {});
                            snap (frame, juce::String ("18-plugin-") + fxNameS.replaceCharacter (' ', '_'));
                        }
                }
                juce::JUCEApplication::quit(); return;
            }
            (*scenes)[(size_t) i].setup(); app.refresh(); resized();
            juce::Timer::callAfterDelay (1100, [this, scenes, step, out, scale, i]
            {
                auto img = createComponentSnapshot (getLocalBounds(), true, scale);
                juce::FileOutputStream os (out.getChildFile (juce::String ((*scenes)[(size_t) i].name) + ".png")); os.setPosition (0); os.truncate();
                juce::PNGImageFormat png; if (os.openedOk()) png.writeImageToStream (img, os);
                (*step) (i + 1);
            });
        };
        juce::Timer::callAfterDelay (1500, [step] { (*step) (0); });
    }

    void moreMenuCommands (int id)
    {
        auto* r = app.selectedRegion();
        switch (id)
        {
            case 9800: if (r != nullptr) app.stripSilence (r->id, -50.0, 150.0, 20.0); break;
            case 9801: if (r != nullptr) app.normalizeRegion (r->id); break;
            case 9802: if (r != nullptr) app.reverseRegion (r->id); break;
            case 9803: if (r != nullptr) { const double b = app.detectRegionTempo (r->id); AppState::showError (b > 0 ? "Tempo found" : "Tempo not found", b > 0 ? juce::String (b, 1) + " bpm" : "No steady pulse was found."); } break;
            case 9804: app.bottom = BottomPane::audio; app.refresh(); break;
            case 9805: app.bottom = BottomPane::editor; app.stepView = false; app.refresh(); break;
            case 9806: if (r != nullptr) app.audioToMidi (r->id); break;
            case 9807: if (r != nullptr) app.detectChordsFromRegion (r->id); break;
            case 9808: if (r != nullptr) app.setKeyFromRegion (r->id); break;
            case 9809: if (r != nullptr) app.separateRegion (r->id, 0); break;
            case 9891: { juce::String rep; const bool ok = app.masterAssist (-14.0, rep); juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, ok ? "Mastering Assistant" : "Mastering Assistant", rep); break; }
            case 9892: if (r != nullptr) { juce::String err; const int n = app.polyToMidi (r->id, err); juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, n >= 0 ? "Audio to MIDI" : "Could not convert", n >= 0 ? juce::String (n) + " notes were written to a new instrument track (\"" + r->name + " (MIDI)\"). They are an estimate: check them against the audio." : err); } break;
            case 9900: case 9901: if (r != nullptr && app.onTunePitch) app.onTunePitch (r->id, id == 9901 ? 1 : 0); break;
            case 9897: if (r != nullptr) { const double b = app.smartTempoFromRegion (r->id); AppState::showError (b > 0 ? "Smart Tempo" : "Tempo not found", b > 0 ? "The song tempo is now " + juce::String (b, 1) + " bpm, and this audio follows it." : "No steady pulse was found in that audio."); } break;
            case 9898: { const int n = app.flexAllToSongTempo(); AppState::showError ("Smart Tempo", juce::String (n) + (n == 1 ? " audio region now follows" : " audio regions now follow") + " the song tempo."); break; }
            case 9890: if (r != nullptr && app.onSplitStems) app.onSplitStems (r->id); break;
            case 9810: app.locate (0); break;
            case 9811: app.locate (app.song.lengthBeats()); break;
            case 9812: app.locate (app.barFloor (app.position()) + app.song.map().barLengthAt (app.position() + 1.0e-6)); break;
            case 9813: app.locate (juce::jmax (0.0, app.barFloor (app.position() - 0.01))); break;
            case 9814: { for (auto& mk : app.song.markers) if (mk.beat > app.position() + 1.0e-6) { app.locate (mk.beat); break; } break; }
            case 9815: { double best = -1; for (auto& mk : app.song.markers) if (mk.beat < app.position() - 1.0e-6) best = juce::jmax (best, mk.beat); if (best >= 0) app.locate (best); break; }
            case 9816: case 9817:
            {
                const int n = (int) app.song.tracks.size(); int cur = 0;
                for (int i = 0; i < n; ++i) if (app.song.tracks[(size_t) i].id == app.selTrack) cur = i;
                if (n > 0) app.selectTrack (app.song.tracks[(size_t) juce::jlimit (0, n - 1, cur + (id == 9816 ? 1 : -1))].id);
                break;
            }
            case 9818: if (r != nullptr) app.locate (r->start); break;
            case 9820: app.bottom = app.bottom == BottomPane::mixer ? BottomPane::none : BottomPane::mixer; app.refresh(); break;
            case 9821: app.addTrackOfKind (Track::Bus); break;
            case 9822: { const int id2 = app.addTrackOfKind (Track::Bus, "VCA " + juce::String (app.countKindForMenu (Track::Bus) + 1)); app.setVca (id2, true); break; }
            case 9823: app.begin(); for (auto& t : app.song.tracks) t.mute = false; app.changed(); break;
            case 9824: app.begin(); for (auto& t : app.song.tracks) t.solo = false; app.changed(); break;
            case 9825: app.begin(); for (auto& t : app.song.tracks) if (t.kind != Track::Bus || ! t.isVca) t.volume = 1.0f; app.changed(); break;
            case 9826: app.begin(); for (auto& t : app.song.tracks) t.pan = 0.0f; app.changed(); break;
            case 9827: app.bottom = BottomPane::mixer; app.refresh(); break;
            default: break;
        }
    }
    void confirmExport (const juce::String& what, const juce::String& limits, std::function<void()> go)
    {
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::NoIcon, "Export as " + what, limits + "\n\nContinue?", "Continue", "Cancel", this,
                                            juce::ModalCallbackFunction::create ([go] (int r) { if (r == 1 && go) go(); }));
    }
    void exportPackageChooser() { menuItemSelected (9064, 0); }
    void exportSessionChooser (const juce::String& format, const juce::String& ext)
    {
        chooser = std::make_unique<juce::FileChooser> ("Export session", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Session." + ext), "*." + ext);
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [this, format, ext] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f == juce::File()) return;
            f = f.withFileExtension (ext);
            const auto rep = app.exportSession (f, format);
            if (rep.ok) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Exported " + f.getFileName(), rep.text());
            else AppState::showError ("Could not export", rep.error);
        });
    }
    void importSessionChooser()
    {
        chooser = std::make_unique<juce::FileChooser> ("Import a session from another DAW", juce::File(), "*.rpp;*.rpp-bak;*.dawproject;*.otio;*.als;*.logicx;*.band;*.mmp;*.mmpz;*.flp;*.ardour;*.txt;*.ptx;*.cpr;*.npr;*.song;*.aup3;*.cwp");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f.exists()) importSessionFile (f);
        });
    }
    void importAudio()
    {
        chooser = std::make_unique<juce::FileChooser> ("Import audio file", juce::File(), Engine::audioFileWildcard());
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f.existsAsFile() && ! app.importAudio (f)) AppState::showError ("Could not import", "That file could not be read as audio.");
        });
    }
    void exportMidi()
    {
        chooser = std::make_unique<juce::FileChooser> ("Export MIDI file", juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Song.mid"), "*.mid");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f != juce::File() && ! app.exportMidi (f.withFileExtension ("mid"))) AppState::showError ("Could not export", "The file could not be written.");
        });
    }
};

#if JUCE_MAC
void overdubApplyNativeChrome (void* nsView, bool glass);
void overdubSetWindowState (void* nsView, const char* title, bool edited);
#endif

class MainWindow : public juce::DocumentWindow
{
public:
    MainWindow() : DocumentWindow ("Overdub Studio", Theme::bg, DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar (true);
        if (glass()) { setOpaque (false); setBackgroundColour (juce::Colours::transparentBlack); }
        auto* mc = new MainComponent();
        setContentOwned (mc, true);
        addKeyListener (mc);
       #if JUCE_MAC
        {   // the application menu (named after the app; macOS builds it) gets the settings and key-command items Logic keeps in its own "Logic Pro" menu
            static juce::PopupMenu appExtras; appExtras.addItem (40, "Settings...  "); appExtras.addItem (70, "Key Commands..."); appExtras.addItem (71, "Change a Shortcut and Accent Colour...");
            appExtras.addSeparator(); appExtras.addItem (72, "Re-enable Plug-ins That Were Switched Off After a Crash"); appExtras.addItem (73, "Run New Plug-ins in Their Own Process");
            appExtras.addSeparator(); appExtras.addItem (10890, "Acknowledgements..."); appExtras.addItem (9700, "Speak Status"); appExtras.addItem (9705, "Spoken Announcements of Changes");
            juce::MenuBarModel::setMacMainMenu (mc, &appExtras);
        }
       #else
        setMenuBar (mc);
       #endif
        setResizable (true, false);
        setResizeLimits (1280, 720, 10000, 10000);
        centreWithSize (getWidth(), getHeight());
        if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()) setBounds (d->userArea);
        setVisible (true);
       #if JUCE_MAC
        if (auto* p = getPeer()) overdubApplyNativeChrome (p->getNativeHandle(), glass());
       #endif
    }
    /** The translucent window material can be switched off with OVERDUB_PLAIN_WINDOW=1 (used to tell whether a problem comes from it). */
    static bool glass() { return juce::SystemStats::getEnvironmentVariable ("OVERDUB_GLASS", {}).isNotEmpty(); }       // Logic's window is opaque grey; the translucent material is opt-in
    int getDesktopWindowStyleFlags() const override { return DocumentWindow::getDesktopWindowStyleFlags() | (glass() ? juce::ComponentPeer::windowIsSemiTransparent : 0); }
    ~MainWindow() override
    {
       #if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu (nullptr);
       #else
        setMenuBar (nullptr);
       #endif
    }
    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
    MainComponent* main() { return dynamic_cast<MainComponent*> (getContentComponent()); }
};

class OverdubApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "Overdub Studio"; }
    const juce::String getApplicationVersion() override { return "0.3.0"; }
    bool moreThanOneInstanceAllowed() override { return true; }   // the plug-in scan helper is a second instance
    void initialise (const juce::String& commandLine) override
    {
        Engine::autoScan = ! commandLine.contains ("--test") && ! commandLine.contains ("--makeicon");
        if (! commandLine.contains ("--test") && ! commandLine.contains ("--makeicon") && ! commandLine.contains ("--scanonly")) juce::SystemStats::setApplicationCrashHandler (CrashGuard::handler);
        {
            auto hw = std::make_unique<HostIPC::Worker>();
            if (hw->initialiseFromCommandLine (commandLine, HostIPC::uid))
            {
                juce::Process::setDockIconVisible (false);
                hostWorker = std::move (hw);
                return;
            }
        }
        auto w = std::make_unique<ScanWorker>();
        if (w->initialiseFromCommandLine (commandLine, ScanIPC::uid))
        {
            juce::Process::setDockIconVisible (false);
            worker = std::move (w);
            return;
        }
        if (! commandLine.contains ("--test")) Theme::setAccent ((int) juce::JSON::parse (AppState::settingsFile()).getProperty ("accent", 0));
        window = std::make_unique<MainWindow>();
        // a document passed on the command line (double-clicked in Finder while the app was not running)
        auto path = commandLine.trim().unquoted();
        if (path.isNotEmpty() && ! path.startsWith ("-") && juce::File::isAbsolutePath (path) && window->main() != nullptr)
            juce::MessageManager::callAsync ([this, path] { if (window != nullptr && window->main() != nullptr) window->main()->openDocument (juce::File (path)); });
    }
    void shutdown() override { window.reset(); worker.reset(); }
    void anotherInstanceStarted (const juce::String& commandLine) override
    {
        // the system hands over a document that was double-clicked while the app is already running
        auto path = commandLine.trim().unquoted();
        if (window != nullptr && window->main() != nullptr && juce::File::isAbsolutePath (path)) window->main()->openDocument (juce::File (path));
    }
    void systemRequestedQuit() override
    {
        if (window != nullptr && window->main() != nullptr) window->main()->ifSafeToDiscard ([this] { window->main()->discardAutosaveNow(); juce::JUCEApplication::quit(); });
        else quit();
    }

private:
    std::unique_ptr<MainWindow> window;
    std::unique_ptr<ScanWorker> worker;
    std::unique_ptr<HostIPC::Worker> hostWorker;
};

START_JUCE_APPLICATION (OverdubApplication)
