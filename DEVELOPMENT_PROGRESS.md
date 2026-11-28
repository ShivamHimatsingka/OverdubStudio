# Overdub Studio: development progress

Resume rule: read this file first, then `AUDIT_REPORT.md` (roadmap M0-M16). Build: `cmake --build build`. Test: run the app with `--test` (writes `~/Library/Application Support/OverdubStudio/test.txt` and `test/*.png`). Keep the test suite green before moving on.

## Status
| Milestone | State |
| --- | --- |
| M0 defects, test infrastructure | **mostly done** (see below) |
| M1 project integrity | **done** (relative media, autosave+recovery, backups/versions, missing media + relink, collect, archive, schema check) |
| M2 time model, tempo maps, stretch, streaming | **done** (see below) |
| M3 recording/takes/editing | **mostly done** (loop-recording takes, comp editor, punch/pre/post-roll, auto crossfade, strip silence, normalise, reverse; no sample editor, ripple/slip modes, multichannel recording) |
| M4 MIDI | done (see notes) |
| M5 Routing | mostly done: pre-fader sends, side-chain (built-in compressor + plug-ins with an aux bus), solo-safe, groups |

Tests: 446 checks pass in the normal run (451 with OVERDUB_SOAK=long); 2 UNVERIFIED (virtual MIDI port loopback; side-chain through a real third-party plug-in).

## M0 done
- D1 record-arm works (header R, `AppState::toggleArm`), D2 per-track input honoured, D3 simultaneous multitrack recording (`Engine::startRecording(vector<RecTarget>)`, mono or stereo files), D5 input/record meters on armed tracks.
- D6 pan law (mono channel -3 dB constant power; stereo = balance). D9 cubic (Catmull-Rom) resampling. D7 MIDI hot-plug (polls every 1.5 s). D12 Finder/document open (`anotherInstanceStarted`, command line).
- D10 audio thread no longer calls `setValueNotifyingHost` (uses `setValue`; message thread notifies). D16 pool waits on an event after a short spin. D17 plan hand-off is a lock-free atomic swap with epoch retirement (no silent blocks).
- D15 undo history capped by size (256 MB) and count (200); still full-song snapshots.
- Live MIDI goes to all armed instrument tracks (or the selected one).
## M0 remaining
- D4 track icons (unused field), D11 automation modes (M6), D13 multiple instances, D8 streaming (in M2), D14 real-file tests (no real foreign files available), UI-level mouse tests beyond the header R click, sanitiser builds, 200-track stress test (M16).

## M1 details
- `src/ProjectTools.h`: media list, missing detection, relink by name (unambiguous only), collect plan, archive zip, backups (`<name> Backups/`, keep 20), autosave (`dataDir/Autosave`, every 60 s while dirty, cleared on save/quit), listing for recovery.
- Format v2: `schema: 2`, media stored relative to the project file when inside its folder; v1 files still open; newer schema refused with a message. Recordings made before the first save are copied next to the project on save.
- UI (File menu): Project Info and Notes, Relink Missing Media, Collect Audio, Archive Project as Zip, Save a Backup Now, Revert to Earlier Version; recovery prompt at start-up; missing-media prompt after opening.

## M2 details
- `src/TempoMap.h`: beats<->seconds across tempo changes and linear ramps; signature map (bars); metronome click generator. `Song::map()`, `tempoPoints`, `baseRamp`, `sigPoints`, `markers` (saved in the project, MIDI import/export carries tempo and signature changes).
- Transport computes each audio block from the map (`BlockInfo::Seg` has `spb`, `sec0`); audio clips are **seconds-based** (`AudioClip`), regions keep `durSec`, lengths follow the map (`Song::syncAudioLengths`, called by `changed()`).
- Global tracks in the ruler: markers, tempo (click to add, drag, ramp, type), signature (menu). View > Global Tracks (G), Go to Marker.
- `src/AudioStream.h`: files over 64 MB decoded are streamed in 32k-frame blocks (loader thread, 768 MB budget, epoch-based eviction, synchronous loading during offline renders); peaks computed in background with a cache (`dataDir/Peaks`). `Engine::audioData` re-reads a file that changed on disk.
- `src/Stretch.h`: Signalsmith Stretch (MIT, `third_party/`) time-stretch, pitch-shift, formant option, follow-project-tempo (flex), and `Analysis::detectTempo` (spectral flux + autocorrelation). Regions: `rate`, `pitch`, `formant`, `flex`, `srcBpm`, `srcDur`; rendered ahead in the background (`Engine::stretched`), silent until ready; bounce waits for jobs. Inspector has Pitch, Speed, Tempo Sync, Detect Tempo, Keep Formants.

## M3 details
- Takes: `Region.takeGroup/isTake/takeIndex`. Loop recording (cycle on) writes one file and splits it per pass; MIDI loop passes become take regions. Newest take plays as the "Comp" piece. `AppState::activateTake`, `compSwipe` (trims comp around the swiped range, 12 ms overlap for crossfades), `deleteTakes`; `CompEditor` (bottom pane) shows comp lane and take lanes with waveforms. Takes are hidden on the timeline.
- Punch: `Song.punchOn/punchIn/punchOut/preRoll/postRoll`, sample-exact recording window (`Engine::recFromBeat/recToBeat`), auto-stop after post-roll. Track > Recording menu. Auto crossfade between overlapping audio regions (`Song.autoCrossfade`).
- Region tools: Strip Silence, Reverse (`Stretch::Request.reverse`), Normalize, Takes submenu.

## Known issues / unverified
- Real microphone/interface recording, MIDI hardware hot-plug, device-change recovery: UNVERIFIED (no hardware in the test).
- Foreign-DAW importers tested only on fixtures written here.
- Archive opens by unzipping; no direct "open zip".

## Next task
M4 done: controller events (CC/bend/aftertouch) in model/playback/recording/SMF + lane; arpeggiator/chord/transpose MIDI FX; scales, key detection, constrain; swing/groove; drum step sequencer; per-track MIDI output (device+channel, `MidiOutRouter` thread, lock-free queue) and MIDI clock/start/stop (Song.clockOn/clockDevice); retrospective capture (Track>Capture, Shift+Cmd+R). 
M4 unverified: external hardware MIDI devices, loopback reception of the virtual port (not visible as input in the test environment), arp/chord output has no dedicated test, no MIDI learn/transform window yet.
M5 done: pre-fader sends (Send.pre, muted channel sends nothing), side-chain via one-block-old pre-fader tap (so 1 block latency, documented), built-in Compressor uses it, plug-ins with a 2nd input bus get it on channels 3-4, solo-safe, track groups (volume balance/mute/solo/arm linked in AppState::linkGroups). M5 NOT done: VCA faders, AFL/PFL solo modes, control room/talkback, plug-in side-chain unverified with a real third-party plug-in.
M6 done (volume/pan): per-track automation mode Off/Read/Touch/Latch/Write (mixer button cycles; track header menu), fader/pan gestures, 30 Hz writer in AppState::tickAutomation, thinning + one undo step per pass. NOT done: Trim mode, plug-in parameter and send-level writing, copy/paste/scale of automation regions, CC automation lanes.
NEXT (was M6):  automation modes, M7 plugin hosting hardening ...


## M11 (partial) – interchange, honest status
Files: `src/Interchange.h` (writers + OTIO reader), `src/Import.h` (REAPER/DAWproject readers, now tempo-map aware), File > Export Session for Another DAW.
| Format | Read | Write | Notes |
|---|---|---|---|
| REAPER .rpp | yes (tracks, MIDI/audio items, vol/pan/mute/solo, sends, vol/pan automation, tempo map) | yes (same, no pan/plug-in automation) | plug-ins not carried; round trip tested only against own reader, not real REAPER |
| DAWproject | yes | yes (tempo map, sends, clips, fades, notes; media packed) | not verified in Bitwig/Studio One/Cubase |
| OpenTimelineIO | yes (audio clips, markers) | yes | no tempo/MIDI/gain in OTIO |
| Standard MIDI file | yes | yes (tempo/signature maps, controllers) | |
| Logic, Pro Tools, Ableton, FL, Cubase/Nuendo, Studio One, Bitwig native, DP, Reason | NO | NO | proprietary: use DAWproject, MIDI files or stems. Never claim otherwise. |
| AAF, OMF, AES31, ADM BWF, Broadcast WAV | NO | NO | not implemented |
NEXT: Ableton .als reader (gz XML, unverified without real files), BWF bext chunk on export, import of plug-in state, M7 plug-in hosting hardening, M8 instruments, M9 metering, M10 export formats, M12-M16.


## M7–M16 batch (this stretch)
- **M9/M10:** `src/Loudness.h` (BS.1770-4 K-weighting, momentary/short-term/integrated with gating, LRA, 4x true peak); export dialog: loudness target (-14/-16/-23/-24 LUFS) with -1 dBTP ceiling that wins over the target, TPDF dither, AAC (.m4a via macOS `afconvert`; not on Windows). Tested against a -20 dBFS sine (-20 LUFS), inter-sample peaks, gating. NOT done: MP3 (no encoder), live loudness meter in the UI, multi-file batch queue, stem naming templates, linear-phase/dynamic EQ, multiband.
- **M8:** `src/Sampler.h` built-in Sampler (audio files mapped by note-name in file name; SFZ subset: sample, key/lokey/hikey, pitch_keycenter, tune; no velocity layers, loops, filters). Mixer instrument menu loads it; zones saved in project. NOT done: SoundFont (.sf2), sampler editor window, velocity layers.
- **M7:** plug-in presets (`.odpreset`, per-plug-in, refuses a preset for another plug-in); side-chain routing already in M5. NOT done: out-of-process plug-in hosting (a crashing plug-in still takes the app down), plug-in delay-compensation UI, third-party preset browsers.
- **M12:** key remapping (Help > Change a Shortcut..., persisted in settings, old key stops working) and accent colour (applies after restart). NOT done: full per-command shortcut editor, workspaces/screensets, track stacks, accessibility pass.
- **M13:** MIDI Time Code output (30 fps quarter frames, tested for correct timecode and rate) and MIDI clock on one chosen output (File > MIDI Sync Output). NOT done: chase/follow external clock/MTC, video import/sync, hardware control surfaces, full-frame SysEx.
- **M14:** audio key detection (chromagram -> Krumhansl) on audio regions ("Set Song Key from This Audio"), plus existing tempo detection. NOT done: audio-to-MIDI, chord recognition from audio, stem separation, any ML feature.
- **M15:** CMake guards the AU flag by platform; `.github/workflows/build.yml` (macOS + Windows, Windows never run); `RELEASING.md` lists signing/notarisation steps as not done. 
- **M16:** 200-track session test (160 audio, 40 MIDI) bounces at ~3.8x real time, saves in ~0.01 s and reopens in ~0.04 s. Sanitizer build (ASan+UBSan, `build-asan/`, configure with -fsanitize=address,undefined) ran the whole suite: 0 AddressSanitizer errors, 1 UBSan finding (signed overflow in the drummer's hash, `Players.h`) — fixed. Leak detection and ThreadSanitizer were not run. NOT done: multi-hour soak, real-device glitch tests, memory profiling of 10 GB projects.
- **M12 (more):** Bounce in Place / freeze (track header menu): renders one track with effects and sends to a new audio track, mutes the original. Tested.
- Still open overall: VCA faders, AFL/PFL, Trim automation, out-of-process plug-in hosting, live loudness meter UI, MP3, sf2, chase sync, video, hardware control surfaces, AAF/OMF/ADM, Ableton/Logic/Pro Tools session reading, Windows build, signing/notarisation, long soak.


## Gap-filling pass (after the M7–M16 batch)
Added and tested: **VCA faders** (bus flagged as VCA; scales assigned tracks and mutes them; saved), **Trim automation** (relative raise/lower of existing volume/pan points while the control is held), **live loudness readout** in the control bar (LUFS-S and dBTP, click to reset), **Broadcast WAV** export (bext description/originator/date/time reference), **external MIDI clock follow** (tempo from pulses, start/continue/stop, song position; File > MIDI Sync Output), **audio chord finding** (one chord per bar into the chord track), **audio-to-MIDI** (monophonic melody, YIN), **Ableton Live .als reader** (fixture built here, NOT a real Live set), **screensets** (Ctrl+1..9 recall, Ctrl+Shift+1..9 save), **multiband compressor** (12th built-in effect), **SoundFont/DLS bank loading** into the built-in sound module (verified with Apple's DLS bank; a real .sf2 goes through the same system call but was not tried), **soak test** (15 minutes, 36 tracks, rendered in ~58 s with no silent stretch; run with `OVERDUB_SOAK=1`).

## Final completion pass
Added and tested: AFL/PFL listening and a control room (dim, mono, talkback, monitor level); send-level automation (read and write); plug-in parameter automation recording (touch/latch/write while a knob is held); sampler velocity layers, loops, SFZ lovel/hivel/loop/offset/volume and a sampler editor window; Linear Phase EQ (2048-tap, 1024-sample compensated delay) and Dynamic EQ (14 built-in effects now); harmonic/percussive and centre/side splitting of audio regions; export package for any other DAW (stems with Broadcast WAV start positions, mix, MIDI file, DAWproject, REAPER project, README); minimal stereo ADM BWF export (axml+chna); MP3 export through LAME or ffmpeg when installed; stem name templates; MIDI learn (CC to volume/pan/mute/solo); MIDI transforms (humanize, legato, reverse, invert); Mackie Control style surface (faders, mute/solo/arm, transport, banks, light/fader feedback); video window that follows the transport, with offset; crash protection (a plug-in that crashed while loading or playing is switched off at the next start, and an automatic copy of the project is written from the crash handler); audio device recovery; plug-in programs menu and delay display; summing stacks; click-a-row-to-move-a-shortcut in the key list; window size kept in screensets.

## Out-of-process plug-in hosting (done) and accessibility (done)
**Plug-ins in their own process** (`src/PluginHost.h`, Help > Run New Plug-ins in Their Own Process, on by default): each plug-in loads in a helper (this same executable). Audio goes through shared memory with a semaphore wake-up and a spin wait with a deadline; parameters, MIDI and play-head info are mirrored; the plug-in's own window is shown by the helper. If the helper dies the sound passes through, a new helper is started and loaded with the last saved state; a plug-in that dies three times in a minute is left off. A helper whose audio side stalls is killed after ~250 late blocks and restarted. Tested: output identical to in-process for a built-in effect and a real Apple Audio Unit, MIDI instrument, state round-trip, crash and restart (also while the song plays), repeated crashes, stalled plug-in, offline bounce through a proxy. Limits: no side-chain input for plug-ins in their own process; plug-in MIDI output is not returned; state restored after a crash is from the last save/state request; each plug-in costs one process (memory); VST3/AU editors in the helper were checked only for the built-in effects here.
**Accessibility** (`src/Accessible.h`): invisible accessible proxies over the hand-drawn UI: every track row (select, mute, solo, record, input monitoring, volume with value interface), every region, every note (400 max), mixer slots (plug-ins, sends with a level, input/output/automation buttons, EQ), spoken names for transport buttons and the export dialog controls, a status line; plus spoken announcements of changes (track selection, mute/solo/arm, playback, cycle, metronome, tempo, region and note selection), a Speak Status command (Ctrl+Option+S), next/previous region (Ctrl+Right/Left) and note (Ctrl+. / Ctrl+,) navigation, and View > Accessibility. Tested through JUCE's accessibility handlers (roles, titles, actions, values, checked state). NOT tested with VoiceOver itself (no screen-reader session here), and dialogs other than export have only JUCE's default names.

## UI redesign and engineering pass (current)
**Interface** (all in the working app, `src/LowerEditors.h` new, plus `Theme.h`, `TracksUI.h`, `Main.cpp`, `PianoRollUI.h`):
- Resizable layout: draggable dividers for the inspector, library, track-list width and the lower area; sizes are saved (`settings.json` > `ui`), reset from View or the screenset button; global track height (slider, View menu, 4 presets); full-screen button; screensets now also keep window size.
- Control bar: pause, undo/redo (dimmed when unavailable), screenset menu, full-screen, record/play/stop status with device summary (rate, buffer, device, dropouts); tooltips on every transport and toolbar control.
- Lower area with tabs: Mixer, Piano Roll, Step Sequencer, **Audio Editor** (waveform down to single samples, selection, fade handles, transient markers, silence/fade/gain/invert/normalise on a selection written to a new file, trim to selection, reverse, strip silence, tempo), **Smart Controls** (channel volume/pan/sends or up to 16 parameters of any plug-in), **Event List** (notes and controller events as an editable table: position as bar.beat.tick, pitch, velocity, length, controller number/value; add and delete).
- Arrangement tools: pointer, scissors, glue, eraser, mute, pencil, **slip** (moves contents of a region), and a **ripple** toggle (delete or lengthen a region pulls the later regions of that track).
- Piano roll: a second independent controller lane (velocity, CC, pitch bend, aftertouch).
- Menus: File, Edit, Track, **Region**, **Navigate**, **Mix**, View (lower area, track height, tool, full screen, reset), Window, Help.
- Export dialogs now state what each format does and does not carry before anything is written.
**Engineering**
- Hosted plug-ins: side-chain input (proxy exposes an aux bus; helper enables it; verified only up to the bus plumbing because no installed plug-in here exposes a working side-chain), MIDI output back to the app (verified with a test processor), plug-in latency changes re-run delay compensation (verified), plus everything from before.
- Real external fixtures: the Logic Pro projects in ~/Music/Logic (user's own). Importer reads MetaData.plist (tempo, signature, key) and the audio listed in the package; tested on two real projects (175 bpm / 19 files, 86 bpm). The arrangement itself (ProjectData) is proprietary and NOT read. No real REAPER/Ableton/DAWproject files exist on this machine, so those readers remain validated only on fixtures built here.
- Multichannel: files with more than two channels are split into mono tracks on import (tested with a 4-channel file). The engine itself still plays stereo and mono channels only.
- Bug found by flaky test and fixed: the side-chain tap buffers were not cleared (uninitialised memory could pull a compressor down).
- ThreadSanitizer found three real data races (MIDI clock/MTC settings read by the audio thread; EQ analyser FIFO); all fixed with atomics.
- Sanitizers: ASan+UBSan whole suite (446 checks): 0 errors. ThreadSanitizer: first run reported 85 warnings (3 distinct races, fixed); the re-run reports 0 warnings (5 timing checks fail under TSan only because it is 10x slower and starts helper processes slowly).
- Long soak result (last run): 2675 s of music (3600 beats) rendered in 196 s, no silent stretch, no invalid samples, resident memory fell 720 -> 407 MB (no growth); live playback 180.1 s of song in 180.1 s, 0 dropouts, CPU 9.7 %.
- Long soak (`OVERDUB_SOAK=long`): 3600 beats with 30 tempo changes, 24 audio tracks with 400 automation points each, 8 MIDI tracks, one plug-in in its own process, rendered offline; then 3 minutes of live playback checked for timing and dropouts.

### What cannot be done from here (not hidden, not faked)
- **Proprietary sessions** (Logic, Pro Tools, Cubase/Nuendo, Studio One, FL Studio, Bitwig native, Digital Performer, Reason): no public specification and no sample files. The supported route is the export package (stems + MIDI + DAWproject + REAPER project). The Ableton Live reader exists but was only tested on a file built here.
- **AAF, OMF, AES31**: need the AAF SDK / a full specification; not implemented. (Broadcast WAV and a minimal ADM are.)
- **Windows build, signing, notarisation**: need a Windows machine and an Apple Developer ID. The CI workflow and RELEASING.md describe the steps; nothing has been run on Windows.
- **Hardware-dependent checks** (real audio interfaces, MIDI controllers, Mackie surfaces, device unplugging): the logic is tested against simulated messages and virtual ports only.
- **Trained-model audio features** (vocal/instrument stem separation): not included; the classical splits above are what is offered.
- Accessibility has not been tried with VoiceOver itself.

A copy of every source file as it was just before the final pass is in `.backup/` (safe to delete).

## Build and test commands
```
cd ~/Developer/OverdubStudio
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
"build/Overdub_artefacts/Release/Overdub Studio.app/Contents/MacOS/Overdub Studio" --test      # ~2.5 min; report: ~/Library/Application Support/OverdubStudio/test.txt
OVERDUB_SOAK=1    "build/.../Overdub Studio" --test                                              # + 15-minute offline render
OVERDUB_SOAK=long "build/.../Overdub Studio" --test                                              # + 45-minute offline render and 3 minutes live playback (~9 min)
# sanitizers (separate build dirs, ~10 min each to build)
cmake -S . -B build-asan -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined" && cmake --build build-asan
cmake -S . -B build-tsan -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_CXX_FLAGS="-fsanitize=thread -fno-omit-frame-pointer" -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=thread" && cmake --build build-tsan
```
Under TSan a few timing-based checks (200-track speed, plug-in crash timing) fail because of the slowdown; races are what is counted.

## Native macOS UI rebuild (Logic Pro 13 look)

References: six Logic Pro 13 screenshots supplied by the project owner (arrangement, keyboard, stem splitter, browser, step sequencer, drum machine designer). They show a near-black window, rounded capsule groups in the control bar, a pill LCD, coloured track-number strips with large icons, bright flat regions, a magenta chord lane, step cells that are dark tints of the row colour, and rounded dark dialogs with blue capsule default buttons.

Done, checked in offscreen screenshots (`--shot`, 1440x900 @2x, 2560x1440 @1x) and by the self-test suite (446 pass, 0 fail):
- Palette back to Logic 13's near-black (`Theme.h`); play green, record red, cycle yellow, blue accent.
- Control bar: capsule groups (view toggles, undo/redo, transport, count-in/metronome, screensets/full screen) around a rounded LCD.
- Track headers: 20 px coloured number strip, large vector icon, name, M/S/R/I, green volume slider, pan knob (drag, double-click to centre), taller default rows (92) and wider header (300).
- Regions: bright flat fill, lighter header band, white note/waveform content, square corners. Chord lane is magenta; global-track labels are title case.
- Step sequencer: row colours by drum family, off steps as dark tints, on steps bright.
- Dialogs: 18 px corners, blue capsule default buttons (Choose, Create, Bounce).
- Native window chrome (`src/MacWindow.mm`): unified title bar, traffic lights inside the control bar.

NOT verified: the last real-window capture failed because the Mac was locked (the capture showed the lock screen, which was deleted). The native title bar and traffic-light placement were last verified in the earlier grey-theme build, not after the capsule control bar.

Known differences from Logic 13: no Edit/Functions/View menu buttons in the second toolbar, no browser/list-editor/note-pad panels, no Session Player, Drummer, Stem Splitter, Drum Machine Designer, Quick Sampler or onscreen keyboard windows, inspector and library are flush panels rather than floating rounded ones, the LCD shows more cells than Logic's, mixer has no top filter tabs, and plug-in list rows are JUCE's own. Functionality is this app's own, not a copy of Logic's.

Screenshot tool: `"Overdub Studio" --shot <dir> --scale 2 [--size WxH]` writes scenes 1-18.

### Faders, mixer and Inspector pass (Logic 13 references)
- Fader: tall light-grey cap with ridges and a dark centre line in a deep groove; segmented green/yellow/red meters with peak hold (`Theme.h`).
- Mixer strips: Setting button (reset volume and pan, open equaliser), filled EQ curve, grey input/output slots with chevrons, flat blue effect slots (4), M/S/R (and I for audio) buttons, rounded coloured name bar.
- Inspector: collapsible rows (Region, Track, MIDI FX) with right chevrons, state saved in settings (`ui.inspRegion/inspTrack/inspFx`); right-aligned field labels; two full channel strips below with placeholder slot labels and a plain name.
- Default layout: track height 92, header width 300, inspector 250 (existing saved layouts keep their values until Reset Layout).
- Self-test: 446 pass, 0 fail. The test run leaves the app process running after it finishes; quit it manually if needed.
- Not done: the Region "More" disclosure, a Group slot, and a real-window capture (the Mac was locked earlier).

### Logic mixer, REA analysis and ultra-dark glass pass
- Mixer rebuilt after the Logic reference: tinted strips, label column, top bar (Edit/Options/View, Single/Tracks/All, Audio/Inst/Bus/Master filters), rows adapt to the window height, output slot coloured by destination, orange pre-fader sends, track icon, name and number bars. The mixer pane is taller by default.
- `UI_FRAMEWORK.md`: structure of the installed Logic Pro 12.2 (read-only REA analysis of its bundle: dialogs, control bar items, track header items, global tracks, channel strip components) combined with the Logic 13 screenshots.
- Ultra-dark palette and one glass material (`Theme::drawGlass`) used by control bar capsules, tool strip, mixer bar and buttons.
- Self-test: 446 pass, 0 fail (the test process stays alive after finishing; it was stopped by hand).
- Not verified: the installed Logic was launched once and stopped at a modal audio-interface alert, so no project window was observed at runtime; no real-window capture of Overdub Studio after the glass pass.

### Carbon-copy layout pass (measured from the running Logic)
- Logic Pro 12.2 was driven read-only through the accessibility tree and window capture to measure real geometry (see UI_FRAMEWORK.md section 5, `ref/`). REA's static tools were used for the bundle, plists and compiled windows; its native-UI tool needs a decompiler target and was not used.
- Layout now follows those numbers: title strip, 58 pt control bar with a two-row display, Library | Inspector | Tracks + Mixer with 2 pt gaps, 37 pt toolbars, Edit/Functions/View menu capsule (opens the main menus), mixer bar with Single/Tracks/All, kind filters and narrow/wide strips, strip rows at Logic's pitches, bottom-anchored inspector strips.
- Window opens at the full usable screen size; minimum width 1280.
- Self-test: 446 pass, 0 fail.
- Not verified: no capture of the real Overdub window (only in-app snapshots at 1710 x 1073); Logic's editors (piano roll, step sequencer, audio editor, event list, smart controls) keep their earlier styling, not re-measured.

### Visual correction pass (typography, hierarchy, chooser)
- Cause found: the default Mac font in JUCE is Lucida Grande; replaced by San Francisco everywhere (see UI_FRAMEWORK.md section 7).
- Project chooser rebuilt as a template browser (sidebar, 3-column cards with illustrated previews, details panel, recent list with dates).
- Toolbar and header controls: glass combo boxes and buttons, 26 x 22 M/S/R, 30 pt pan knob, thicker volume slider; piano roll rows 18 pt with gradient notes and real key shapes; native full screen and window title/edited dot.
- Self-test: 446 pass, 0 fail. Inspected in-app snapshots at 1710 x 1073 (@2x); the real window was not captured.
