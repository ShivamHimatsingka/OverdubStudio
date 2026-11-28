#include "Extras.h"
#include "LowerEditors.h"
#include "Tests.h"

#if JUCE_MAC
void overdubSetWindowState (void* nsView, const char* title, bool edited);
#endif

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
        for (auto* c : std::initializer_list<juce::Component*> { &control, &tracks, &roll, &player, &comp, &mixer, &library, &inspector, &lowerTabs, &audioEd, &events, &smart, &divInspector, &divLibrary, &divLower }) addAndMakeVisible (c);
        divInspector.onDrag = [this] (int d) { app.uiInspectorW = juce::jlimit (170, 420, app.uiInspectorW + d); resized(); };
        divLibrary.onDrag = [this] (int d) { app.uiLibraryW = juce::jlimit (170, 420, app.uiLibraryW + d); resized(); };
        divLower.onDrag = [this] (int d) { app.uiLowerH = juce::jlimit (150, juce::jmax (160, getHeight() - 58 - 170), (app.uiLowerH > 0 ? app.uiLowerH : lowerHeightNow) - d); resized(); };
        for (auto* d : { &divInspector, &divLibrary, &divLower }) d->onDone = [this] { app.saveLayout(); };
        addAndMakeVisible (tooltip);
        tracks.onNewTrack = [this] { showNewTrack(); };
        tracks.onMenu = [this] (int index, juce::Rectangle<int> area) { showBarMenu (index, area); };
        app.addChangeListener (this);
        app.engine.known.addChangeListener (this);
        setSize (1440, 900);
        setWantsKeyboardFocus (true);
        syncAll();
        const auto args = juce::JUCEApplication::getCommandLineParameters();
        if (args.contains ("--test"))
        {
            SelfTest::Hooks h;
            h.showChooser = [this] { showChooser(); }; h.showNewTrack = [this] { showNewTrack(); }; h.showExport = [this] { showExport(); };
            h.closeOverlay = [this] { closeOverlay(); };
            h.clickHeader = [this] (juce::Point<int> p) { tracks.clickHeaderForTest (p); };
            h.clickRuler = [this] (juce::Point<int> p) { tracks.clickRulerForTest (p); };
            h.clickTimeline = [this] (juce::Point<int> p) { tracks.clickTimelineForTest (p); };
            h.dragTimeline = [this] (juce::Point<int> a, juce::Point<int> b) { tracks.dragTimelineForTest (a, b); };
            h.ppb = [this] { tracks.scrollToStartForTest(); return tracks.pixelsPerBeatForTest(); };
            h.key = [this] (int code, int modifiers) { return keyPressed (juce::KeyPress (code, juce::ModifierKeys (modifiers), 0), this); };
            tests = std::make_unique<SelfTest> (app, *this, h);
        }
        else if (args.contains ("--scanonly")) waitForScan();
        else if (args.contains ("--makeicon")) makeIcon();
        else if (args.contains ("--shot")) juce::MessageManager::callAsync ([this, args] { startShots (args); });
        else startUp();
        app.onA11yTick = [this] { control.syncAccessibility(); tracks.syncAccessibility(); roll.syncAccessibility(); };
    }

    ~MainComponent() override
    {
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
        control.setBounds (r.removeFromTop (ControlBar::titleH + ControlBar::barH + 5));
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
        audioEd.setVisible (bp == BottomPane::audio); events.setVisible (bp == BottomPane::events); smart.setVisible (bp == BottomPane::smart);
        lowerTabs.setVisible (any); divLower.setVisible (any);
        if (any)
        {
            const int wanted = app.uiLowerH > 0 ? app.uiLowerH : (showMix ? r.getHeight() * 66 / 100 : 380);
            const int h = juce::jlimit (150, juce::jmax (150, r.getHeight() - 170), juce::jmin (wanted, app.uiLowerH > 0 ? 100000 : r.getHeight() * (showMix ? 70 : 54) / 100));
            lowerHeightNow = h;
            auto b = r.removeFromBottom (h);
            divLower.setBounds (b.getX(), b.getY() - 3, b.getWidth(), 6);
            lowerTabs.setBounds (b.removeFromTop (37));
            for (juce::Component* c : std::initializer_list<juce::Component*> { &roll, &player, &comp, &mixer, &audioEd, &events, &smart }) c->setBounds (b);
        }
        tracks.setBounds (r);
        for (auto* d : { &divInspector, &divLibrary, &divLower }) if (d->isVisible()) d->toFront (false);
    }

    void paint (juce::Graphics& g) override { g.fillAll (Theme::line); }

    // ---------- menus ----------
    /** The in-window Edit, Functions and View buttons open the same menus as the menu bar. */
    void showBarMenu (int index, juce::Rectangle<int> area)
    {
        auto m = getMenuForIndex (index, getMenuBarNames()[index]);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (area), [this, index] (int id) { if (id != 0) menuItemSelected (id, index); });
    }

    juce::StringArray getMenuBarNames() override { return { "File", "Edit", "Track", "Region", "Navigate", "Mix", "View", "Window", "Help" }; }

    juce::PopupMenu getMenuForIndex (int index, const juce::String&) override
    {
        juce::PopupMenu m;
        if (index == 0)
        {
            m.addItem (1, "New Project...  (Cmd+N)"); m.addItem (2, "Open Project...  (Cmd+O)");
            juce::PopupMenu recent;
            for (int i = 0; i < app.recentFiles.size(); ++i) recent.addItem (500 + i, juce::File (app.recentFiles[i]).getFileName());
            m.addSubMenu ("Open Recent", recent, ! app.recentFiles.isEmpty());
            m.addItem (3, "Save  (Cmd+S)"); m.addItem (4, "Save As...  (Shift+Cmd+S)");
            m.addSeparator();
            m.addItem (8, "Import Session from Another DAW...");
            { juce::PopupMenu ex; ex.addItem (9060, "DAWproject (Bitwig, Studio One, Cubase 13+)..."); ex.addItem (9061, "REAPER Project..."); ex.addItem (9062, "OpenTimelineIO (audio clips)..."); ex.addItem (9063, "Package for Pro Tools, Logic, Cubase and others (stems + MIDI + notes)..."); m.addSubMenu ("Export Session for Another DAW", ex); }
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
            m.addItem (5, "Import MIDI File..."); m.addItem (6, "Export MIDI File...");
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
            m.addItem (9806, "Convert Melody to MIDI", audio); m.addItem (9807, "Find Chords", audio); m.addItem (9808, "Set Song Key from This Audio", audio);
            m.addItem (9809, "Split into Sustained and Percussive Parts", audio);
        }
        else if (index == 4)         // Navigate
        {
            m.addItem (9810, "Go to Beginning  (Return)"); m.addItem (9811, "Go to End of the Song");
            m.addItem (9812, "Next Bar  (.)"); m.addItem (9813, "Previous Bar  (,)");
            m.addItem (9814, "Next Marker"); m.addItem (9815, "Previous Marker");
            m.addSeparator();
            m.addItem (9816, "Next Track  (Down)"); m.addItem (9817, "Previous Track  (Up)");
            m.addItem (9701, "Next Region  (Ctrl+Right)"); m.addItem (9702, "Previous Region  (Ctrl+Left)");
            m.addItem (9703, "Next Note  (Ctrl+.)"); m.addItem (9704, "Previous Note  (Ctrl+,)");
            m.addSeparator();
            m.addItem (9818, "Go to Selected Region"); m.addItem (37, "Zoom to Fit the Song  (Z)");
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
            m.addItem (42, "Count-in Before Recording  (Shift+K)", true, app.song.countIn);
            m.addItem (43, "Metronome  (K)", true, app.song.metronome);
        }
        else if (index == 7)
        {
            m.addItem (60, "Mixer Window  (Cmd+2)", true, mixerWindow != nullptr);
            m.addItem (61, "Piano Roll Window  (Cmd+4)", true, rollWindow != nullptr);
            m.addItem (62, "Show or Hide Plug-in Windows  (V)");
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

    void menuItemSelected (int id, int) override
    {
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
        if (id == 9861) { app.uiInspectorW = 235; app.uiLibraryW = 226; app.uiLowerH = 0; app.uiHeaderW = 325; Layout::headerW = 325; app.saveLayout(); resized(); return; }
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
            if (code == 'S') { if (alt) app.addTrack (false); else menuItemSelected (shift ? 4 : 3, 0); return true; }
            if (code == 'O') { openProject(); return true; }
            if (code == 'N') { if (alt) showNewTrack(); else showChooser(); return true; }
            if (code == 'A') { if (alt) app.addTrackOfKind (Track::Audio); else menuItemSelected (44, 0); return true; }
            if (code == 'R') { if (shift) menuItemSelected (52, 0); else app.repeatRegion(); return true; }
            if (code == 'T') { app.splitRegion(); return true; }
            if (code == 'J') { app.joinRegions(); return true; }
            if (code == 'U') { menuItemSelected (48, 0); return true; }
            if (code == 'C') { menuItemSelected (17, 0); return true; }
            if (code == 'V') { menuItemSelected (18, 0); return true; }
            if (code == 'D') { menuItemSelected (19, 0); return true; }
            if (code == 'B') { showExport(); return true; }
            if (code == 'K') { menuItemSelected (38, 0); return true; }
            if (code == ',') { showSettingsWindow (app); return true; }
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
        if (ctrl && code >= '1' && code <= '9') { if (shift) app.saveScreenset ((int) (code - '1')); else app.recallScreenset ((int) (code - '1')); return true; }
        if (ctrl && code == 'M') { menuItemSelected (47, 0); return true; }
        switch (code)
        {
            case 'R': app.toggleRecord(); return true;
            case 'C': app.begin(); app.song.cycleOn = ! app.song.cycleOn; app.changed(); return true;
            case 'K': menuItemSelected (shift ? 42 : 43, 0); return true;
            case 'X': menuItemSelected (32, 0); return true;
            case 'P': app.bottom = BottomPane::editor; app.refresh(); return true;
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
        setOverlay (std::make_unique<Overlay> (std::move (c), 1020, 700));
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
        setOverlay (std::make_unique<Overlay> (std::move (c), 820, 520));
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
        setOverlay (std::make_unique<Overlay> (std::move (c), 600, 700));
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
    LowerTabs lowerTabs; AudioEditor audioEd; EventList events; SmartControls smart;
    ControlBar control; TracksView tracks; PianoRoll roll; PlayerEditor player; CompEditor comp; Mixer mixer; Library library; Inspector inspector;
    std::unique_ptr<Overlay> overlay;
    std::unique_ptr<FloatingWindow> mixerWindow, rollWindow;
    Mixer* floatMixer = nullptr; PianoRoll* floatRoll = nullptr;
    std::unique_ptr<SelfTest> tests;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<VideoWindow> videoWindow;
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
                { NewTrackDialog d; if (d.getWidth() < 10) d.setSize (820, 520); snap (d, "9-new-track"); }
                { SamplerInstrument s; std::unique_ptr<juce::AudioProcessorEditor> ed (s.createEditor()); snap (*ed, "10-sampler"); }
                {
                    auto* tabs = new juce::TabbedComponent (juce::TabbedButtonBar::TabsAtTop);
                    tabs->setTabBarDepth (32);
                    tabs->addTab ("General", Theme::panel, new GeneralSettings (app), true);
                    tabs->addTab ("Audio and MIDI", Theme::panel, new juce::AudioDeviceSelectorComponent (app.engine.deviceManager, 0, 8, 2, 2, true, false, true, false), true);
                    tabs->addTab ("Plug-ins", Theme::panel, new juce::PluginListComponent (app.engine.formats, app.engine.known, Engine::dataDir().getChildFile ("scan-crashed.txt"), nullptr, true), true);
                    tabs->setSize (720, 540);
                    std::unique_ptr<juce::TabbedComponent> own (tabs);
                    const char* names[3] = { "12-settings-general", "13-settings-audio", "14-settings-plugins" };
                    for (int k = 0; k < 3; ++k) { tabs->setCurrentTabIndex (k); snap (*tabs, names[k]); }
                }
                { ProjectChooser d (app); d.setSize (1020, 700); snap (d, "15-project-chooser"); }
                { RemapKeyPanel d (app); snap (d, "16-remap-key"); }
                {
                    KeyCommands::Panel p; juce::Viewport vp; vp.setViewedComponent (&p, false); vp.setScrollBarsShown (true, false); vp.setSize (576, 620); snap (vp, "17-key-commands");
                }
                for (const char* fxName : { "EQ", "Compressor" })
                {
                    const int id = app.song.tracks[1].id;
                    app.addBuiltinEffect (id, fxName);
                    if (auto* fl = app.fxList (id))
                        if (auto* bf = dynamic_cast<BuiltinFx*> (app.engine.effectProcessor (id, (int) fl->size() - 1)))
                        {
                            PluginFrame frame (bf->createEditor(), fxName, [] { return false; }, [] {});
                            snap (frame, juce::String ("18-plugin-") + fxName);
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
        chooser = std::make_unique<juce::FileChooser> ("Import a session from another DAW", juce::File(), "*.rpp;*.rpp-bak;*.dawproject;*.otio;*.als;*.logicx");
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
void overdubApplyNativeChrome (void* nsView);
void overdubSetWindowState (void* nsView, const char* title, bool edited);
#endif

class MainWindow : public juce::DocumentWindow
{
public:
    MainWindow() : DocumentWindow ("Overdub Studio", Theme::bg, DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar (true);
        auto* mc = new MainComponent();
        setContentOwned (mc, true);
        addKeyListener (mc);
       #if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu (mc);
       #else
        setMenuBar (mc);
       #endif
        setResizable (true, false);
        setResizeLimits (1280, 720, 10000, 10000);
        centreWithSize (getWidth(), getHeight());
        if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()) setBounds (d->userArea);
        setVisible (true);
       #if JUCE_MAC
        if (auto* p = getPeer()) overdubApplyNativeChrome (p->getNativeHandle());
       #endif
    }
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
