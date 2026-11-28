# Overdub Studio: Professional DAW Feature Audit

Audit only. No application source, configuration or project data was modified. This file is the only thing written.

## How to resume this audit

| Section | State |
| --- | --- |
| 0. Method, evidence, legend | DONE |
| 1. Parts 1-2 (project, tracks) | DONE |
| 2. Parts 3-4 (audio, MIDI) | DONE |
| 3. Parts 5-6 (instruments, effects) | DONE |
| 4. Parts 7-9 (mixer, automation, creative) | DONE |
| 5. Parts 10-12 (mastering, video, engine) | DONE |
| 6. Part 13 (compatibility) | DONE |
| 7. Parts 14-20 | DONE |
| 8. Summary, comparison, priorities, architecture, verdict, roadmap | DONE |

## 1. Overall assessment

**Method for the percentages.** Every feature row in Parts 1-19 was scored: FT = 1, IN = 0.6, PI = 0.3, UV = 0.15, UI and NI = 0, NA excluded; the scores were averaged per part by a script over this file. "Coverage" is that figure. "Readiness" is my judgement of how usable the area is for professional work today, which is lower because untested and single-path code is not production-ready. Part 11 (10 rows) and Part 18 (12 rows) score 0 and 2 %; Part 13 is scored by capability, not by the standards table.

| Area | Feature coverage | Professional readiness | Basis |
| --- | --- | --- | --- |
| **Overall** | **about 20 %** | **about 10 %** | 494 rows |
| Audio engine (Part 12) | 35 % | 20 % | solid core, no large-session evidence |
| Recording and editing (Part 3) | 15 % | 5 % | one stereo recording at a time, no takes, no audio processing |
| MIDI (Part 4) | 30 % | 15 % | notes only |
| Mixing (Parts 7-8) | 25 % | 15 % | sends, buses, inserts, one-way automation |
| Plug-in system (Part 6) | 26 % | 15 % | hosting works; no crash isolation, sidechain or presets |
| Mastering (Part 10) | 10 % | 2 % | no loudness metering, no dither |
| Project compatibility (Part 13) | 8 % | 1 % | two one-way, partial importers tested on fixtures |
| AI features (Part 17) | 0 % | 0 % | none |
| Stability and performance (Part 19) | 15 % | 5 % | mostly unverified |

**What is genuinely good** (evidence in Parts 1-20): a real multi-core engine with identical output across thread counts; a working out-of-process plug-in scanner; AU and VST3 effect hosting with parameter automation; routing to buses and sends; eleven built-in effects with their own displays; atomic project save; offline bounce with stems, FLAC and normalise; a 89-check automated test that runs against the real engine.
**What is not true yet:** any claim of professional completeness.


## 0. Method, evidence and legend

**Codebase inspected** (`~/Developer/OverdubStudio/src`, 11,063 lines, C++20, JUCE 9.0.5, macOS only):
`Model.h` (421), `Engine.h` (546), `EngineClass.h` (1110), `Effects.h` (1148), `App.h` (1440), `TracksUI.h` (1165), `MixerUI.h` (897), `PianoRollUI.h` (553), `Dialogs.h` (408), `Extras.h` (299), `Players.h` (374), `Import.h` (757), `Scanner.h` (123), `Theme.h` (290), `EditorsUI.h` (109), `Main.cpp` (710), `Tests.h` (713).

**Evidence sources**
- **E1. Automated self-test** (`Tests.h`, run with `--test`): 89 checks, 0 failures, three consecutive full runs in the previous session. It drives `AppState` and `Engine` functions directly, measures real audio levels from the engine's meters, and bounces real files. It does **not** simulate mouse events. Key presses are sent to `MainComponent::keyPressed` directly.
- **E2. Source inspection** (greps and reads, this audit). A feature counts as absent when no code for it exists.
- **E3. Screenshots** of the main window, mixer, dialogs, player editor and every built-in effect editor, taken by the self-test and viewed.
- **E4. Plug-in scan** on the user's Mac: 175 Audio Units (159 effects, 16 instruments) and 129 VST3 plug-ins (119 effects, 10 instruments).
- **E5. Threading measurement**: 6 tracks with 5 built-in effects each, 17.4 s of audio, 1.45 s on one thread and 0.75-0.87 s on 8 threads (1.7-1.9x), identical output.

**Not done in this audit** (and why): the app was not re-run, to leave the user's data folder untouched. No stress test, memory-leak run, sanitiser run, long soak test or real-hardware recording was performed. Anything depending on those is marked UNVERIFIED (UV).

**Status legend**

| Code | Meaning |
| --- | --- |
| FT | FULLY IMPLEMENTED AND TESTED (there is an automated check or measured evidence) |
| IN | IMPLEMENTED BUT NOT FULLY TESTED (code path exists, wired to the UI or engine, no check proves it) |
| PI | PARTIALLY IMPLEMENTED (works for a subset; the gap is stated) |
| UI | UI ONLY / PLACEHOLDER (a control or field exists, no working backend) |
| NI | NOT IMPLEMENTED (no code found) |
| NA | NOT APPLICABLE (not feasible or not permitted for this project) |
| UV | UNVERIFIED (could not be confirmed either way) |

Rows say what exists, what is missing and how to test it. For rows marked NI, the "test when built" is the one given in the part's closing line.

### Defects and mismatches found while auditing (all verified in source)

| # | Finding | Evidence |
| --- | --- | --- |
| D1 | The **R (record-arm) square** on track headers has no click handler. It only mirrors "this track is selected". `Track.arm` is saved and never read. | `TracksUI.h`: `recRect` used only in `paint`; `Model.h` writes/reads `arm`, nothing else uses it |
| D2 | **Per-track input choice is ignored when recording.** `Track.input` only affects live monitoring. Recording always writes device inputs 1 and 2. | `EngineClass.h` audio callback (`in[0]`, `in[1]`); `App.h` `startAudioRecording` |
| D3 | **Only one audio track can record at a time**, into one stereo file. | single `activeWriter` in `EngineClass.h` |
| D4 | `Track.icon` is saved and loaded but has no UI and no use. | `Model.h` only |
| D5 | The engine's recording level (`recPeak`) is computed but never shown. | `EngineClass.h` only |
| D6 | **Pan is a balance control**, not a pan law: it attenuates one side and never moves signal across. A hard-panned mono source in a stereo channel does not move to one speaker. | `Engine.h` `TrackStrip::processBlock` |
| D7 | **MIDI devices are listed once at start-up.** Plugging one in later is not noticed. | `App.h` constructor loop |
| D8 | **Whole audio files are decoded into RAM** when first used (up to 805 million samples per file). Long multitrack sessions can exhaust memory. | `EngineClass.h` `audioData` |
| D9 | **Audio is resampled by linear interpolation** when a file's rate differs from the device's. Audibly poor for large ratio changes. | `Engine.h` `AudioTrackSource::processBlock` |
| D10 | Plug-in parameter automation is applied **once per audio block**, at the block start, and ignores a cycle wrap inside the block. | `EngineClass.h` `applyParamAutomation` |
| D11 | The **"Read" button** in the mixer only toggles automation on/off; there are no Touch/Latch/Write modes. | `MixerUI.h`, `Track.autoRead` |
| D12 | `DOCUMENT_EXTENSIONS overdub` registers the file type with macOS, but no code handles "open this document" from Finder or the Dock. | grep for `anotherInstanceStarted`/`fileOpened`: none |
| D13 | `MoreThanOneInstanceAllowed` is true (needed by the scan helper), so double-clicking files may start a second full app. UV. | `Main.cpp` |
| D14 | The importers were tested only against **fixtures written by me**, never against a file saved by REAPER, Bitwig, Studio One or Cubase. Their coverage of real files is UV. | `Tests.h` `importReaper`, `importDawProject` |
| D15 | Undo stores a full copy of the `Song` for every step. Memory grows with project size. Plug-in settings and mixer-plug-in changes are not undoable. | `App.h` `begin()` |
| D16 | The worker pool **spin-waits** (`yield`) for the slowest track. With more threads than free cores this wastes CPU and can stall. UV under load. | `EngineClass.h` `Pool::render` |
| D17 | The plan-swap lock is a try-lock: if the message thread holds it when the audio thread asks, that block is **silent**. | `EngineClass.h` `renderBlock` |

---

## 2. Feature-by-feature matrix (Parts 1-20)

The parts below are the matrix. Each part ends with how to test missing items.

## Part 1. Project and session management

| # | Feature | Status | Evidence / what works | Missing / how to test |
| --- | --- | --- | --- | --- |
| 1 | New project creation | FT | `AppState::newProject`; E1 "Songwriter template makes 6 tracks" | Test: create, assert track list and engine tracks |
| 2 | Project templates | PI | 5 built-ins (Empty, Songwriter, Beat Making, Band Recording, Demo Song) in `newProject`; only Songwriter exercised in E1 | Beat Making, Band Recording, Empty not asserted |
| 3 | Custom templates | NI | none | Save-as-template, list in chooser |
| 4 | Open / save | FT | `AppState::save/open`, JSON `.overdub`; E1 "save and reopen a project", "tracks, regions and chords survive", "effects, sends, routing and automation survive" | Corrupt-file handling not tested |
| 5 | Save As | IN | `Main.cpp saveAs` file chooser; E1 calls `save(file)` directly, not the chooser | Test via UI automation |
| 6 | Autosave | NI | no timer, no file | Timed save to a recovery folder |
| 7 | Crash recovery | NI | no lock file, no recovery prompt | Kill app mid-edit, relaunch |
| 8 | Version history | NI | none | |
| 9 | Project backups | NI | none (the `.rpp-bak` mention is import only) | |
| 10 | Multiple project versions | NI | none | |
| 11 | Consolidation | NI | none | |
| 12 | Collect all and save | NI | none | |
| 13 | Archiving | NI | none (stem export is not an archive) | |
| 14 | Missing media detection | PI | timeline draws "File not found" (`TracksUI.h paintWave`); importers count missing files | No list on open, no dialog |
| 15 | Automatic relinking | NI | only the Reaper importer falls back to the project folder by file name | |
| 16 | External audio references | IN | regions store absolute paths (`Region.file`); recordings go to `<project> Audio/` beside a saved project (`App.h recordDir`) | Unsaved projects record into the app's data folder |
| 17 | Portability between computers | NI | absolute paths in the file; no relative paths; no media copy | Move project folder, reopen |
| 18 | Project sample rate | PI | project has **no** rate field; the engine follows the device; bounce can pick 44.1/48/88.2/96 | Add project rate, convert media |
| 19 | Bit depth management | PI | recording fixed at 24-bit; export 16/24/32f | No project setting |
| 20 | Tempo and time signature | PI | one tempo (`Song.tempo`), one signature (`sigNum/sigDen`); E1 "3/4 gives three-beat bars" | See 21-22 |
| 21 | Multiple tempo changes | NI | importers warn "only the first tempo is used" | |
| 22 | Multiple time-signature changes | NI | single value | |
| 23 | Markers / arrangement | NI | none (only the cycle range) | |
| 24 | Project notes / metadata | NI | none | |
| 25 | Project-wide search | NI | none | |

Test when built: create the scenario, save, quit, relaunch, assert state; for failure rows, kill the process at a random time.

## Part 2. Arrangement and track management

| # | Feature | Status | Evidence / what works | Missing / how to test |
| --- | --- | --- | --- | --- |
| 1 | Unlimited audio tracks | UV | no hard cap in `Song`; per-track memory about 0.4 MB (`Scratch`); largest tested session 11 tracks | Load 200 and 500 tracks |
| 2 | Unlimited MIDI tracks | UV | same; each GM track creates an Apple synth instance and is rendered serially (see Part 19) | Same |
| 3 | Instrument tracks | FT | `Track::Instrument`; E1 plays all demo tracks, auto-players audible | |
| 4 | Auxiliary tracks | PI | a bus plus sends is the aux model; E1 "reverb bus receives the send" | No aux-specific object, no sidechain |
| 5 | Bus tracks | FT | `Track::Bus`; E1 routed bus test | |
| 6 | Master track | FT | `Engine::masterId` channel with effects; E1 "limiter loads on the main output", "main output still carries sound" | No master metering beyond peak |
| 7 | Folder tracks | NI | importer flattens folders and says so | |
| 8 | Track grouping | NI | none | |
| 9 | Track colours | IN | 8 colours via track context menu (`TracksUI.h`) | not asserted |
| 10 | Track icons | UI | `Track.icon` field only (D4) | |
| 11 | Track naming | IN | rename dialog | not asserted |
| 12 | Track reordering | FT | `AppState::moveTrack`; E1 "reorder tracks" (function); drag UI untested | |
| 13 | Track duplication | FT | `duplicateTrack`; E1 "duplicate a track", "undo removes the duplicate" | Plug-in state copy untested |
| 14 | Track freezing | NI | none | |
| 15 | Track bouncing | PI | stems export per track (E1 "stems are written"); no bounce-in-place to a region | |
| 16 | Track disabling | NI | mute only | |
| 17 | Track hiding | NI | | |
| 18 | Track locking | NI | | |
| 19 | Selection groups | NI | | |
| 20 | Track stacks / nested folders | NI | | |
| 21 | Track presets | NI | | |
| 22 | Track templates | NI | (project templates only) | |
| 23 | Track import between projects | NI | | |
| 24 | Playlists | NI | | |
| 25 | Alternative takes | NI | each recording makes a new region | |
| 26 | Comping | NI | | |
| 27 | Lane recording | NI | | |
| 28 | Multiple playlists per track | NI | | |
| 29 | Visibility management | NI | | |
| 30 | Global arrangement overview | NI | | |

Test when built: create N tracks of each kind, round-trip through save/open, and assert audio plus routing.

## Part 3. Audio recording and editing

| # | Feature | Status | Evidence / what works | Missing / how to test |
| --- | --- | --- | --- | --- |
| 1 | Multitrack audio recording | PI | one track at a time (D3) | Record 8 tracks at once |
| 2 | Simultaneous multichannel recording | NI | file is always 2 channels from inputs 1+2 (D2) | |
| 3 | Input monitoring | IN | `AudioTrackSource::monitor`, mixes `Transport::inChans`; the self-test never opens inputs | Test with a loopback device |
| 4 | Automatic input selection | NI | manual per-track menu, ignored when recording (D2) | |
| 5 | Punch-in | NI | | |
| 6 | Punch-out | NI | | |
| 7 | Pre-roll / post-roll | PI | one-bar count-in only (`Song.countIn`); E1 "count-in starts one bar early" | no settable pre-roll, no post-roll |
| 8 | Loop recording | PI | MIDI: records into one cycle-length region; audio: cycle forced off while recording (`App.h`) | no takes |
| 9 | Multiple takes | NI | | |
| 10 | Take comping | NI | | |
| 11 | Destructive editing | NI | | |
| 12 | Non-destructive editing | IN | regions reference files with offset, length, fades, gain; originals never change | no undo of file-level operations because none exist |
| 13 | Clip-based editing | PI | move, resize, trim-left, copy, loop, mute (`Timeline` in `TracksUI.h`); mouse paths untested | |
| 14 | Split and trim | FT | `splitRegion`; E1 "split a region at the playhead"; trim-left by mouse untested | |
| 15 | Fade in / out | IN | `Region.fadeIn/fadeOut`, linear, applied in `AudioTrackSource`; E1 checks they survive import/save, not that they change the sound | Render and compare edge samples |
| 16 | Crossfades | NI | | |
| 17 | Automatic crossfades | NI | | |
| 18 | Slip editing | NI | | |
| 19 | Ripple editing | NI | | |
| 20 | Shuffle editing | NI | | |
| 21 | Spot editing | NI | | |
| 22 | Grid-based editing | PI | bar / beat / 1/16 / off (`AppState::snapMode`) | no 1/32, triplets, adaptive |
| 23 | Snap to grid | IN | `snapTo` used by region drag/resize/trim | not asserted |
| 24 | Transient detection | NI | | |
| 25 | Beat detection | NI | | |
| 26 | Tempo detection | NI | | |
| 27 | Audio quantisation | NI | | |
| 28 | Time stretching | NI | playback speed is fixed; region length = file length at the project tempo | |
| 29 | Pitch shifting | NI | | |
| 30 | Formant preservation | NI | | |
| 31 | Elastic audio | NI | | |
| 32 | Audio warping | NI | importers record "stretched" regions and drop the stretch | |
| 33 | Audio alignment | NI | | |
| 34 | Phase alignment | NI | | |
| 35 | Vocal alignment | NI | | |
| 36 | Silence detection | NI | | |
| 37 | Strip silence | NI | | |
| 38 | Clip gain | IN | `Region.gain` via inspector, applied in `AudioClip.gain` | not measured |
| 39 | Clip-based automation | NI | | |
| 40 | Fades and envelopes | PI | fades only | no gain envelope |
| 41 | Reverse audio | NI | | |
| 42 | Normalisation | PI | export-time normalise to -0.1 dB, E1 "normalising brings the peak to -0.1 dB"; not applicable to clips | |
| 43 | Sample-accurate editing | PI | audio placement is to the sample (`round((a - b0) * spb)`); editing positions are beat doubles snapped to 1/16 at best | no sample-level edit view |
| 44 | Batch audio processing | NI | | |
| 45 | Spectral editing | NI | | |
| 46 | Spectrogram | NI | (the EQ shows a live analyser only) | |
| 47 | Offline processing | PI | offline **render** of the mix works (E1); no offline process-a-file | |
| 48 | Real-time processing | FT | engine runs the graph live; E1 level checks | |

Test when built: render before/after, compare sample-by-sample against a reference generated by an independent tool.

## Part 4. MIDI and composition

Data model (`Model.h`): a note has pitch, start, length and velocity. **There is no controller, pitch-bend, aftertouch or program-change data.** Incoming hardware MIDI is reduced to note on/off (`App.h handleIncomingMidiMessage`).

| # | Feature | Status | Evidence / what works | Missing / how to test |
| --- | --- | --- | --- | --- |
| 1 | Fully functional MIDI editor | PI | notes only | |
| 2 | Piano roll | IN | `PianoRollUI.h`; E1 covers the operations, not the mouse | UI automation |
| 3 | Note drawing | IN | pencil tool, Cmd-click, double-click | |
| 4 | Note resizing | IN | both ends | |
| 5 | Note movement | IN | multi-note, Option-drag copy | |
| 6 | Multiple selection | IN | rubber band, Shift-click; E1 "Cmd+A selects every note" | |
| 7 | Velocity editing | IN | lane plus control; E1 "set velocity on all notes" | |
| 8 | Note length editing | IN | drag ends, legato, scale lengths; E1 "force legato" | |
| 9 | Note quantisation | FT | `quantizeNotes`; E1 "Q quantizes to the grid"; region quantize in `flatten`, E1 "transpose, quantize and velocity are applied on playback" | strength only 100/50 % |
| 10 | Groove quantisation | NI | | |
| 11 | Swing | PI | only inside the auto-players | no swing quantise |
| 12 | Humanisation | IN | `humanizeNotes` (random ±30 ms, ±8 velocity) | not asserted |
| 13 | MIDI recording | FT | E1 "a played note is recorded after the count-in" (virtual key path); hardware path shares `liveNoteOn` | real keyboard UV |
| 14 | MIDI overdubbing | PI | new region each pass, no merge | |
| 15 | MIDI loop recording | PI | see Part 3 row 8 | |
| 16 | MIDI take comping | NI | | |
| 17 | Editing during playback | IN | `changed()` swaps the sequence snapshot | stress it during playback |
| 18 | MIDI CC editing | NI | not in the model | |
| 19 | Pitch bend | NI | | |
| 20 | Modulation | NI | | |
| 21 | Aftertouch | NI | | |
| 22 | Polyphonic aftertouch | NI | | |
| 23 | Expression / articulation | NI | | |
| 24 | MIDI automation | NI | | |
| 25 | Transformation tools | PI | transpose, legato, humanise, scale length, set velocity, delete duplicates; E1 covers transpose/quantise/legato/copy/paste/delete | no transform window |
| 26 | Arpeggiator | PI | an "Arpeggio" style in the keyboard auto-player (generates notes) | no live MIDI-effect arpeggiator |
| 27 | Chord generator | PI | chord track + auto-players write parts | no chord-stamp tool |
| 28 | Chord track | FT | `Chords::apply`, `setChord`; E1 "template fills the chord track", "players follow chord changes" | |
| 29 | Scale detection | NI | | |
| 30 | Scale highlighting | NI | | |
| 31 | Key signature | PI | `Song.key/minor` drives chord generation and display | no key detection, no scale grid |
| 32 | Retrospective capture | NI | | |
| 33 | Groove extraction | NI | | |
| 34 | Humanisation (repeat) | see 12 | | |
| 35 | MIDI file import/export | IN | `importMidi`, `exportMidi` (`App.h`). **Not covered by E1.** Imports notes, names, programs, first tempo/signature only | Round-trip test needed |
| 36 | Multiple MIDI editors | PI | one inline plus one floating window, both edit the same region | |
| 37 | Drum grid / step sequencer | NI | drum tracks use the piano roll (no drum names) | |
| 38 | Pattern-based composition | PI | the three auto-players | no pattern clips |
| 39 | MPE | NI | | |
| 40 | MIDI 2.0 | NI | | |

Test when built: write events, play through a recording instrument, capture audio, and compare against the expected sequence timing within one sample.

## Part 5. Virtual instruments and sound design

The only instrument that is **tested** is Apple's General MIDI synth (`DLSMusicDevice`), created per instrument track in `EngineClass.h makeDefaultInstrument`. A tiny fallback synth (`BasicSynth` in `Engine.h`, one saw oscillator, a low-pass and an envelope) is used only if the Apple one fails to load, and has no UI.

| # | Feature | Status | Evidence / what works | Missing / how to test |
| --- | --- | --- | --- | --- |
| 1 | VST3 instruments | UV | same hosting path as VST3 effects (E1 loads one); 10 VST3 instruments were scanned (E4); none was loaded in E1 | Load Kontakt/Serum, play a note, assert audio |
| 2 | AU instruments | FT | Apple DLS plays all demo tracks (E1 peaks) | third-party AU instrument not loaded |
| 3 | Built-in synthesiser | PI | `BasicSynth` fallback only | no UI, no presets |
| 4 | Subtractive synthesis | NI | | |
| 5 | Wavetable | NI | | |
| 6 | FM | NI | | |
| 7 | Granular | NI | | |
| 8 | Sampler | NI | | |
| 9 | Multisampler | NI | | |
| 10 | Drum sampler | NI | | |
| 11 | Drum machine | NI | GM drum kit via Apple DLS and the auto-drummer, not a machine | |
| 12-15 | Piano, orchestral, guitar, bass instruments | PI | only as General MIDI sounds (128 programs) | no dedicated instruments |
| 16 | Physical modelling | NI | | |
| 17 | SoundFont | NI | not wired | |
| 18 | SFZ | NI | | |
| 19 | Kontakt compatibility | UV | Kontakt 8 VST3 is in the scanned list; never loaded in a test | |
| 20 | Instrument preset management | PI | plug-in state saved in the project; GM patch list in the Library; no preset browser | |
| 21 | Sound library management | NI | | |
| 22 | Sample browser | NI | | |
| 23 | Sample preview | PI | Library click auditions a GM patch | |
| 24 | Drag-and-drop sample loading | PI | audio dropped on the window becomes an audio region (`filesDropped`) | not into a sampler |
| 25 | Layering | NI | | |
| 26 | Splitting | NI | | |
| 27 | Multitimbral | NI | one MIDI channel per track (channel 10 for drums) | |
| 28 | Multiple MIDI outputs | NI | | |
| 29 | MIDI routing between instruments | NI | | |
| 30 | Macros | NI | | |
| 31 | Modulation matrix | NI | | |
| 32 | LFOs / envelopes | NI | (fixed inside effects) | |
| 33 | Instrument parameter automation | UV | `ParamAuto.slot == -1` targets the instrument; E1 tests an **effect** lane only | Automate a VST3 synth cutoff, assert audio |

## Part 6. Audio effects and plug-in system

| # | Feature | Status | Evidence / what works | Missing / how to test |
| --- | --- | --- | --- | --- |
| 1 | VST3 effects | FT | E1 "a VST3 plug-in loads: Denoiser", "sound passes through the third-party plug-ins" (one plug-in) | breadth UV |
| 2 | AU effects | FT | E1 "an Audio Unit plug-in loads: AULowpass" | |
| 3 | AAX | NA | requires Avid's SDK and a licence agreement | |
| 4 | Native hosting | FT | `Engine::addEffect/useInstrument` via JUCE `AudioPluginFormatManager` | |
| 5 | Scanning | FT | out-of-process helper (`Scanner.h`) with a 20 s timeout; E4 found 304 plug-ins | |
| 6 | Validation | PI | the helper loads each plug-in's description; no audio-processing validation, no known-bad list beyond JUCE's crash file | |
| 7 | Crash isolation | PI | **scanning only**. A plug-in that crashes while *processing* takes down the whole app (in-process) | host-process isolation |
| 8 | Sandboxing | NI | | |
| 9 | Preset management | NI | no preset menu or file | |
| 10 | Plug-in search | NI | menus are grouped by manufacturer; the Plug-in Manager has its own list | |
| 11 | Favourites | NI | | |
| 12 | Categorisation | PI | by manufacturer and instrument/effect flag | no category tags |
| 13 | Drag-and-drop insertion | NI | | |
| 14 | Reordering | IN | `moveEffect`, slot menu; not in E1 | |
| 15 | Bypass | FT | E1 "bypassing the EQ restores the level"; power symbol on slots and in plug-in window title bars | |
| 16 | Latency compensation | IN | `rebuildPlan` reads `getLatencySamples()` and adds delay lines per track | no test with a latent plug-in; bus effects not compensated; latency changes while playing not noticed |
| 17 | Delay reporting | NI | no display of plug-in latency | |
| 18 | Sidechain inputs | NI | graph is fixed stereo in/out per channel | |
| 19 | Oversampling | NI | Overdrive and others run at base rate (aliasing) | |
| 20 | Parameter automation | FT | E1 "automated plug-in parameter changes the sound" (peak 0.0055 from 0.35) | D10 block-rate stepping |
| 21 | Parameter linking | NI | | |
| 22 | Control mapping | NI | no MIDI learn | |
| 23 | Window management | PI | one window per plug-in, V shows/hides all; positions not saved | |
| 24 | State preservation | PI | built-in state saved and restored (E1 "effect settings are restored"); third-party state saved as base64, round trip untested | |
| 25 | Preset saving | NI | | |
| 26 | Offline plug-in rendering | PI | graph set non-realtime during bounce; E1 bounces with built-ins and Apple DLS; third-party plug-ins untested offline | |
| 27 | Hardware inserts | NI | | |
| 28 | Version compatibility | NI | | |

### Built-in processing categories

| Category | Status | Notes |
| --- | --- | --- |
| Parametric EQ | IN | `EqFx`: HP, low shelf, two peaks, high shelf, LP; draggable bands, live analyser; E1 low-cut test passes |
| Dynamic EQ | NI | |
| Linear-phase EQ | NI | all filters are minimum-phase IIR |
| Graphic EQ | NI | |
| Compressor | IN | `CompressorFx`, soft knee, make-up, mix; loaded in E1; reduction amounts not asserted |
| Multiband compressor | NI | |
| Limiter | IN | wraps `juce::dsp::Limiter`; no true-peak or look-ahead control |
| Clipper | NI | |
| Gate | IN | `GateFx` with hold |
| Expander | NI | |
| De-esser | NI | |
| Transient shaper | NI | |
| Saturation / distortion | PI | one `Overdrive` (tanh) |
| Tape / console emulation | NI | |
| Exciter | NI | |
| Stereo imager / mid-side | PI | width, balance, mono, invert in `GainFx` |
| Reverb / algorithmic | PI | `juce::Reverb` (Freeverb-class) |
| Convolution reverb | NI | |
| Delay | IN | `DelayFx` (ping-pong, tone) |
| Multitap delay | NI | |
| Chorus / Phaser / Tremolo | IN | JUCE DSP wrappers and a simple LFO |
| Flanger | NI | |
| Auto-pan | PI | a parameter of Tremolo |
| Pitch correction | NI | |
| Vocal processing | NI | |
| Noise reduction / restoration / spectral | NI | the Gate is the only related tool |
| Loudness / true-peak metering | NI | no LUFS, no true peak |
| Spectrum analysis | PI | only inside the EQ editor |
| Phase correlation / stereo analysis | PI | only inside the Gain editor |

Test when built: null tests against a reference implementation, impulse and sweep responses, and latency measurement by loopback.

## Part 7. Mixing console and routing

Engine routing (`EngineClass.h rebuildPlan/renderBlock`): every track renders its chain (instrument, effects, fader/pan) separately, then sums into the bus it is routed to, then buses are mixed in depth order into the main output. Channels are fixed **stereo**; plug-ins with other layouts are adapted in `Engine::run`.

| # | Feature | Status | Evidence / what works | Missing / how to test |
| --- | --- | --- | --- | --- |
| 1 | Professional console | PI | `MixerUI.h` strips with labelled rows; E3 screenshots | no mouse-driven test |
| 2 | Channel strips | IN | fader with dB scale, pan, mute, solo, peak-hold meters, format button | |
| 3 | Multiple mixer views | NI | one view (also available as a floating window) | |
| 4 | Channel inserts | FT | E1 effect chains on tracks, buses, master | |
| 5 | Pre/post-fader inserts | PI | inserts are always pre-fader | no post-fader slot |
| 6 | Auxiliary sends | FT | E1 "reverb bus receives the send" | |
| 7 | Pre-fader sends | NI | sends tap after the fader and mute | |
| 8 | Post-fader sends | FT | same test | |
| 9 | Bus routing | FT | E1 "track routed to a bus is heard on that bus" | |
| 10 | Nested buses | IN | depth ordering and loop prevention in `setOutput`; only one level in E1 | |
| 11 | Flexible routing | PI | outputs: a bus or the main output only | no hardware outputs, no inputs matrix |
| 12 | Sidechain | NI | | |
| 13 | Parallel processing | PI | possible with sends | |
| 14 | VCA faders | NI | | |
| 15 | Group buses | PI | a bus | |
| 16 | Track linking | NI | | |
| 17 | Stereo/mono channels | IN | `TrackStrip::mono` sums to mono before pan; E1 "a mono channel still plays through the whole chain" (no sum assertion) | |
| 18 | Multichannel channels | NI | fixed stereo | |
| 19 | Channel EQ | PI | EQ plug-in with a thumbnail in the strip; not a built-in strip stage | |
| 20 | Channel dynamics | PI | compressor as an insert | |
| 21 | Pan controls | PI | balance behaviour (D6) | add a pan law |
| 22 | Stereo width | PI | Gain effect only | |
| 23 | Phase inversion | PI | Gain effect only | |
| 24 | Input/output metering | PI | output peak L/R per channel; no input meters (D5) | |
| 25 | Peak and RMS | PI | peak with hold; no RMS | |
| 26 | Gain staging | NI | no trim | |
| 27 | Automation modes | PI | Read / Off only (D11) | |
| 28 | Solo and mute | IN | `Song::audible`: soloing leaves buses open; E1 sets solo through a key, not by listening | |
| 29 | AFL/PFL | NI | | |
| 30 | Listen buses | NI | | |
| 31 | Control room | NI | | |
| 32 | Reference playback | NI | | |
| 33 | Multiple monitor outputs | NI | stereo output only | |
| 34 | Headphone mixes | NI | | |
| 35 | Talkback | NI | | |
| 36 | External hardware routing | NI | | |
| 37 | Mixer snapshots | NI | | |
| 38 | Mixer presets | NI | | |
| 39 | Routing presets | NI | | |

## Part 8. Automation

Model: `Track.volAuto`, `panAuto`, `paramAuto` (point lists, linear interpolation). Engine: `TrackStrip::setAutomation`, `Engine::setParamAutomation`.

| # | Feature | Status | Evidence / what works | Missing / how to test |
| --- | --- | --- | --- | --- |
| 1 | Volume automation | FT | E1 earlier run: automated gain matched expected value (0.0875 and 0.0437 on the bus) | |
| 2 | Pan automation | IN | applied in `TrackStrip`; imported pan envelopes; never measured | |
| 3 | Send automation | NI | | |
| 4 | Plug-in parameter automation | FT | E1 "automated plug-in parameter changes the sound" | D10 |
| 5 | Instrument parameter automation | UV | see Part 5 row 33 | |
| 6 | MIDI CC automation | NI | | |
| 7 | Clip automation | NI | | |
| 8 | Curves | PI | linear segments only | |
| 9 | Breakpoints | IN | add/drag/delete points (`Timeline` automation code) | mouse untested |
| 10 | Freehand drawing | NI | | |
| 11 | Automation recording | NI | | |
| 12 | Touch | NI | | |
| 13 | Latch | NI | | |
| 14 | Write | NI | | |
| 15 | Read | PI | on/off per track | |
| 16 | Trim | NI | | |
| 17 | Smoothing | PI | volume ramps within a block; parameters step per block (D10) | |
| 18 | Interpolation | PI | linear | |
| 19 | Copy and paste | NI | | |
| 20 | Grouping | NI | | |
| 21 | Lanes | PI | one lane per track shown at a time, drawn over the regions | no stacked lanes |
| 22 | Editing during playback | IN | `changed()` rebuilds curves | |
| 23 | Snapshots | NI | | |

## Part 9. Arrangement, composition and creative tools

| # | Feature | Status | Evidence / what works | Missing |
| --- | --- | --- | --- | --- |
| 1 | Arrangement markers | NI | | |
| 2 | Section-based arrangement | NI | | |
| 3 | Song sections | NI | | |
| 4 | Arrangement alternatives | NI | | |
| 5 | Chord progression tools | PI | `Chords::progressions` (7), key-aware; E1 chord track tests | no voicing editor |
| 6 | Scale-aware composition | PI | chords in the song key only | no scale constraint in the editor |
| 7 | Drum programming | PI | piano roll plus the auto-drummer (E1 "drummer is heard") | no drum grid, no drum names |
| 8 | Step sequencing | NI | | |
| 9 | Pattern sequencing | NI | | |
| 10 | Groove extraction | NI | | |
| 11 | Groove templates | NI | | |
| 12 | Tempo mapping | NI | | |
| 13 | Tempo detection | NI | | |
| 14 | Conductor track | NI | | |
| 15 | Tempo ramps | NI | | |
| 16 | Time-signature changes | NI | | |
| 17 | Clip launching | NI | | |
| 18 | Session performance mode | NI | | |
| 19 | Linear arrangement | FT | the timeline is the whole product | |
| 20 | Switching workflows | NI | | |
| 21 | Live looping | NI | | |
| 22 | MIDI effects | NI | | |
| 23 | Audio effect chains | FT | | |
| 24 | Generative MIDI | PI | `Players.h` is rule-based and deterministic (a seeded pseudo-random), not machine-learned | |
| 25 | Macro controls | NI | | |
| 26 | Modulation routing | NI | | |
| 27 | Probability sequencing | NI | | |

Test when built (Parts 7-9): render signal paths with a known test tone and measure the level at each bus and output; for automation compare the rendered envelope with the curve at sample resolution.

## Part 10. Mastering

There is **no mastering environment**. The relevant pieces that exist are the built-in Limiter and Gain (width) effects, effects on the main output, and the Bounce dialog.

| # | Feature | Status | Notes |
| --- | --- | --- | --- |
| 1 | Mastering chain | PI | main-output effect chain exists (E1 limiter on master) |
| 2 | Reference track comparison | NI | |
| 3-9 | Loudness, LUFS, true peak, integrated / short-term / momentary, dynamic range | NI | no BS.1770 code anywhere |
| 10 | Stereo analysis | PI | correlation and L/R meters inside the Gain editor |
| 11 | Frequency analysis | PI | analyser inside the EQ editor |
| 12 | Phase analysis | PI | correlation meter |
| 13 | Limiting | PI | `LimiterFx` |
| 14 | Clipping | NI | |
| 15 | Multiband dynamics | NI | |
| 16 | Mid-side processing | PI | width only |
| 17 | Dithering | NI | 16-bit export clips and truncates through the file writer |
| 18 | Sample-rate conversion | PI | bounce renders natively at the chosen rate (E1 FLAC at 44.1 kHz); playback of mismatched files uses linear interpolation (D9); no quality SRC |
| 19 | Bit-depth conversion | PI | `convertAudio`, no dither |
| 20 | Metadata editing | NI | |
| 21 | Multiple mastering versions | NI | |
| 22 | A/B comparison | NI | |
| 23 | Loudness matching | NI | |
| 24 | Exporting different masters | PI | one setting per bounce |
| 25 | Batch mastering | NI | |

## Part 11. Video and media synchronisation

All ten items are **NI**: video import, playback, timeline, frame rates, SMPTE timecode (the display shows minutes:seconds.milliseconds), audio-to-video sync, video markers, soundtrack editing, multiple audio tracks for video, and synchronised delivery. No video code or JUCE video module is linked.

## Part 12. Advanced audio engine

| # | Feature | Status | Evidence | Missing / test |
| --- | --- | --- | --- | --- |
| 1 | Low-latency engine | PI | device buffer clamped to 256 at start-up (`Engine` ctor); latency shown in Settings; never measured by loopback | loopback round-trip test |
| 2 | Core Audio | FT | all E1 audio runs on it | |
| 3 | ASIO | NA | macOS-only build; ASIO needs Steinberg's SDK | |
| 4 | WASAPI | NI | no Windows build exists | |
| 5 | Multiple audio devices | NI | one device at a time | |
| 6 | Aggregate devices | UV | user-made aggregates should appear as normal devices; not tried | |
| 7 | Independent in/out devices | PI | the Audio tab (JUCE selector) offers it; Core Audio limits apply | |
| 8 | Buffer-size configuration | IN | Settings > Audio and MIDI | |
| 9 | Sample-rate configuration | IN | same | |
| 10 | Multicore processing | FT | E1 "the mix sounds the same on one thread and on many", "rendering is faster with several threads", E5 1.7-1.9x | GM synth serialised (see below) |
| 11 | Real-time DSP | FT | | |
| 12 | Offline rendering | FT | E1 bounce checks | |
| 13 | Automatic delay compensation | IN | see Part 6 row 16 | |
| 14 | Variable latency | NI | latency read only when the plan is rebuilt | |
| 15 | Multithreaded processing | FT | | |
| 16 | Dropout detection | PI | device XRun count shown in Settings | no on-screen warning; reliability UV |
| 17 | CPU monitoring | FT | `AudioDeviceManager::getCpuUsage()` in the control bar; E1 shows 1-3 % | |
| 18 | Memory monitoring | NI | | |
| 19 | Disk streaming | NI | whole files in RAM (D8) | |
| 20 | Large sample libraries | NI | the app has no sampler; plug-ins stream for themselves | |
| 21 | High-resolution audio | UV | nothing prevents it; 88.2/96 kHz only exercised as bounce rates | |
| 22 | 32-bit float processing | FT | all buffers are `float` | |
| 23 | 64-bit internal | NI | | |
| 24 | 64-bit file support | PI | 32-bit float WAV yes; RF64/WAV over 4 GB no | |
| 25 | 44.1 to 192 kHz | UV | only 44.1/48 exercised | |
| 26 | Multiple output configurations | NI | stereo | |
| 27 | Surround | NI | | |
| 28 | Immersive / Atmos | NI | architecture assumes stereo buffers (`Scratch.buf` is 2 channels); not extensible without a rewrite of buffers and routing | |
| 29 | Multichannel audio | NI | inputs up to 8 are read for monitoring; the graph is stereo | |
| 30 | Recovery after device changes | UV | `audioDeviceAboutToStart` re-prepares everything; never exercised | unplug the device mid-playback |

**Large-session stability (the prompt's emphasis).** The largest session tested has 11 tracks with at most 5 built-in effects each. Single-thread render speed for that stress case was 12x real time (1.45 s for 17.4 s), so there is headroom for light effects, but:
- Every instrument track that uses the Apple GM synth owns its own instance, and those instances are rendered **one after another on the audio thread** (they crash if run concurrently; found during development). Real GM-heavy sessions will therefore scale like a single-thread engine.
- No test used third-party plug-ins in volume, large audio files, or more than a few minutes of playback.
- Result: stability under realistic large sessions is **UNVERIFIED**.

## Part 13. Project file compatibility (critical)

### 13.1 Summary: what is real

| Format | A. Native compat. | B. Partial parsing | C. Audio/MIDI interchange | D. Stems | E. Read-only inspect | F. Editable conversion | G. Round trip |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Pro Tools `.ptx` | no | no | via exported AAF/OMF only, **not implemented** | manual | no | no | no |
| Logic Pro `.logicx` | no | no | via exported audio/MIDI by hand | manual | no | no | no |
| Ableton Live `.als` | no | no | manual | manual | no | no | no |
| FL Studio `.flp` | no | no | manual | manual | no | no | no |
| Cubase `.cpr` | no | no | via DAWproject export (if the user's Cubase offers it) | manual | no | no | no |
| Nuendo `.npr` | no | no | same | manual | no | no | no |
| Studio One `.song` | no | no | via DAWproject export | manual | no | no | no |
| **REAPER `.rpp`** | no | **yes** (text parser, `Import.h importReaper`) | yes | n/a | no, imports into the native model | **partial, one-way** | **no** (no `.rpp` writer) |
| Bitwig `.bwproject` | no | no | via DAWproject export | manual | no | no | no |
| Digital Performer | no | no | manual | manual | no | no | no |
| Reason | no | no | manual | manual | no | no | no |
| **DAWproject `.dawproject`** (open format) | n/a | **yes** (`importDawProject`) | yes | n/a | no | **partial, one-way** | **no** (no exporter) |

**Bottom line:** the app does not open or edit any DAW's *native* project file except by converting a **REAPER `.rpp`** or an open **DAWproject** file into its own model, and it cannot write anything back to any foreign format. "Supports Logic projects" would be false; the correct statement is "imports the structure of REAPER and DAWproject files, one-way, with losses".

### 13.2 Capability matrix for the two formats that exist

Y = implemented and exercised on a fixture I wrote (D14: no real exported file has been tried), P = partial, N = none. Every other format is N on every row.

| Capability | REAPER `.rpp` | DAWproject |
| --- | --- | --- |
| Detect and open | Y (header `REAPER_PROJECT`, File > Import Session, drag and drop) | Y (zip with `project.xml`) |
| Parse internal structure | P | P |
| Track names / types / ordering | Y (audio, instrument if MIDI items, bus if it only receives) | Y (notes/audio/effect roles) |
| Audio clips | Y (position, length, offset, fades; stretch dropped and reported) | Y (position, duration, offset, fades; warp markers reduced to an offset) |
| MIDI clips and notes | Y for inline events and `.mid` sources; CC, bend, program changes except the first program ignored | Y notes (key, time, duration, velocity, channel for drums) |
| Tempo map | P: first tempo only | P: first tempo only |
| Time signatures | P: first only, odd meters flagged | P: first only |
| Markers | N | N |
| Automation | P: track volume and pan envelopes | P: volume and pan points |
| Mixer settings | P: volume, pan, mute, solo | P: same plus master volume |
| Routing / buses | P: aux receives become sends to bus tracks; no other routing, no folder routing | P: sends and effect-role tracks |
| Plug-in information | P: names matched against the installed list | P: names (device names) matched |
| Plug-in parameters and state | N (stored as opaque text and discarded) | N |
| Instrument settings | N | N |
| Media references / missing media | Y: resolves absolute, relative, project folder fallback, flags missing | Y: unpacks embedded audio next to the file, flags missing |
| Reconstruct arrangement | P | P |
| Reconstruct mixer | P | P |
| Preserve original timeline | P (single tempo, beats converted) | P |
| Allow editing | Y, **after conversion** to the native model | same |
| Add / delete tracks, move clips, edit MIDI, change automation, change routing | Y, **native model only** | same |
| Save the edited project | Y as `.overdub` only | same |
| Export back to the original format | N | N |

**Not read from either** (silently dropped, listed in the on-screen import report where the code detects it): folder/group structure (flattened), takes (only the first), item and track colours, tempo envelopes, markers/regions, per-item volume and pitch, plug-in parameter values, send automation, MIDI controllers, clip-launcher scenes.

### 13.3 Per-format assessment (technical limits)

*Statements about other products' formats below are general knowledge, not verified in this audit; check current vendor documentation before building.*

- **Pro Tools `.ptx`.** Proprietary binary; community reverse-engineering projects exist that read track and region names and some timing, none that write safely. Writing a `.ptx` that Pro Tools accepts is not realistic. The supported exchange route is AAF (plus OMF for older sessions) exported from Pro Tools, which this app **cannot read** (Part 13.5). Dependencies: Pro Tools to export; licensing: AAF specification is public, the `.ptx` structure is not.
- **Logic Pro `.logicx`.** A package. Audio files inside the package can be copied out by hand. The arrangement lives in a binary, undocumented `ProjectData`. No known safe reader/writer. Practical route: exported audio, MIDI, and the interchange Logic offers (verify AAF/OMF/MusicXML availability in the current version). Plug-in states inside are Apple/plug-in specific.
- **Ableton Live `.als`.** Gzip-compressed XML, readable and, with care, writable. There is no official schema and it changes per Live version; plug-in state is an opaque blob. This is the **best next candidate** for a real reader after DAWproject. Round trip would require version-specific writers.
- **FL Studio `.flp`.** Binary event stream, reverse-engineered by third parties. Playlist, patterns and mixer routing are readable; plug-in states are blobs; the format changes between versions. Writing is possible but fragile.
- **Cubase `.cpr` / Nuendo `.npr`.** Proprietary chunked binary with no public specification. Not editable. The realistic route is DAWproject export where the user's version offers it (see 13.4) and AAF/OMF.
- **Studio One `.song`.** A zip of XML-like files; partially understood by third parties; plug-in state blobs. Studio One has **DAWproject export**, which this app can already read.
- **REAPER `.rpp`.** Plain text and fully documented by example. A **writer is feasible** (the format is forgiving), which would make REAPER the only format with a realistic **round trip**. Not built.
- **Bitwig `.bwproject`.** Proprietary binary; Bitwig is a co-author of DAWproject, which is the intended exchange route.
- **Digital Performer, Reason.** Proprietary; no public specification; no practical route except audio/MIDI/AAF-class interchange.

### 13.4 Interchange standards

| Standard | Status | Notes |
| --- | --- | --- |
| Standard MIDI files | IN | import/export in `App.h`; notes, names, programs, first tempo/signature; not covered by E1; CC/bend not preserved |
| WAV / Broadcast WAV | PI | reads and writes WAV; BWF time-stamp and metadata chunks are ignored; no RF64 |
| AIFF / FLAC | IN / FT | export (E1 FLAC); AIFF writer untested |
| AAF | NI | needs an AAF SDK or a new parser; core Pro Tools/Logic/Media Composer exchange route |
| OMF | NI | legacy |
| ADM BWF | NI | immersive; the engine is stereo only |
| AES31 | NI | |
| OpenTimelineIO | NI | useful as a model for clip/track structure, weak for mixers |
| DAWproject | PI | import only (13.2); **no exporter**; the exporter is what would give Bitwig/Studio One/Cubase round trips |
| MusicXML | NI | |
| Ableton Link | NI | Part 15 |

### 13.5 A universal internal representation

The native `Song` (`Model.h`) is already a workable seed: tracks (instrument/audio/bus), regions with notes or file references, sends, routing, effect chains with state blobs, volume/pan/parameter automation, a chord track, one tempo and one signature. To serve as a common editable structure it is **missing**:

| Needed for a faithful IR | Today |
| --- | --- |
| Tempo map and time-signature map | single values |
| Markers, ranges, sections | none |
| Folder / group hierarchy | none (flattened on import) |
| Take lanes, comps, playlists | none |
| Per-clip stretch, warp markers, pitch, formant | none |
| Clip gain envelopes, per-clip automation | gain only |
| MIDI controllers, pitch bend, aftertouch, program changes inside clips | none |
| Foreign plug-in identity and opaque state (kept so a round trip can restore it) | name match, state dropped |
| Multichannel tracks and I/O assignment | stereo only |
| Media identity (hash, original path, relative path, embedded) | absolute path only |
| Source-format provenance and a lossless "unknown" bag for fields it does not understand | none |

**Where information is lost today** (at import): everything in the left column above that the source format has, plus plug-in settings and time-stretch. The report shown after import lists some of this but not all.

Recommendation: add a `SessionIR` layer (a superset of `Song`) with explicit "unmapped" payloads, write importers and exporters against it, and make `Song` a view of it. Details are in the roadmap.

Test when built: round-trip each format through the IR and compare (a) the event lists and (b) a null test of a rendered mix in the original DAW against the converted one; keep a corpus of real files per DAW version.

## Part 14. Export and rendering

Code: `ExportOptions`, `AppState::exportTo/bounceNow`, `Engine::renderOffline/convertAudio`, `ExportDialog` and `BounceJob` (`Extras.h`). The mix is always rendered first to a 32-bit float temporary WAV and then converted.

| # | Feature | Status | Evidence | Missing |
| --- | --- | --- | --- | --- |
| 1 | WAV | FT | E1 "bounce writes an audio file", length correct to 0.05 s, peak plausible | |
| 2 | AIFF | IN | `convertAudio(format=1)`; untested | |
| 3 | FLAC | FT | E1 "bounce to FLAC at 44.1 kHz" | |
| 4 | MP3 | NI | no encoder | |
| 5 | AAC | NI | not wired | |
| 6 | MIDI | IN | `exportMidi`, untested | |
| 7 | Multitrack stems | FT | E1 "stems are written, one file per track" | stems skip buses |
| 8 | Individual tracks | PI | via the stems option only | |
| 9 | Bus export | NI | | |
| 10 | Region export | NI | | |
| 11 | Time-selection export | PI | cycle range or whole song only | arbitrary selections |
| 12 | Batch | NI | | |
| 13-15 | Multiple formats / bit depths / rates in one run | NI | one set per bounce | |
| 16 | Dithering | NI | | |
| 17 | Normalisation | FT | E1 peak -0.1 dB | |
| 18 | Loudness-target export | NI | | |
| 19 | Metadata and tagging | NI | | |
| 20 | Render queue | NI | | |
| 21 | Offline rendering | FT | E1 | |
| 22 | Real-time rendering | NI | | |
| 23 | Export presets | NI | | |
| 24 | Automatic file naming | PI | `<name> - <track>` for stems | |
| 25 | Project archives | NI | | |

Test when built: export every format and re-read with an independent decoder (ffmpeg, sox), compare length, sample rate, bit depth, checksums of lossless audio against the engine's float render.

## Part 15. Hardware and external integration

| # | Feature | Status | Notes |
| --- | --- | --- | --- |
| 1 | MIDI controller support | PI | all enabled inputs deliver **note on/off** to the selected track (`handleIncomingMidiMessage`); sustain, bend, mod and CC are dropped |
| 2 | MIDI learn | NI | |
| 3 | Controller mapping | NI | |
| 4 | Control surfaces | NI | |
| 5 | Mackie Control | NI | |
| 6 | HUI | NI | |
| 7 | OSC | NI | |
| 8 | External synths | NI | there is no MIDI **output** at all |
| 9 | External MIDI hardware | NI | |
| 10 | External audio hardware | PI | any Core Audio interface as the device |
| 11 | Hardware inserts | NI | |
| 12 | Sync with external devices | NI | |
| 13 | MIDI clock | NI | |
| 14 | MIDI Time Code | NI | |
| 15 | Ableton Link | NI | |
| 16 | ReWire alternatives | NA | ReWire is discontinued; plug-ins and DAWproject are the replacements |
| 17 | Footswitch | NI | |
| 18 | Expression pedal | NI | |
| 19 | Multiple MIDI devices | PI | merged, no per-device routing |
| 20 | Hot-plugging and recovery | NI | D7 |

## Part 16. Workflow and interface

| # | Feature | Status | Notes |
| --- | --- | --- | --- |
| 1 | Customisable interface | NI | panes toggle on and off only |
| 2 | Dockable windows | PI | mixer and piano roll can float (`FloatingWindow` in `Extras.h`) |
| 3 | Multiple workspace layouts | NI | |
| 4 | Keyboard shortcuts | IN | about 50 commands in `MainComponent::keyPressed`; E1 sends ~15 of them |
| 5 | Custom shortcut mapping | NI | |
| 6 | Command search | NI | |
| 7 | Context menus | PI | track header and region menus; none on the empty timeline or ruler (chord menu on the chord strip) |
| 8 | Drag-and-drop | PI | files onto the window, track reordering, no plug-in or region drag between apps |
| 9 | Undo/redo | FT | E1 duplicate/paste/undo/redo |
| 10 | Comprehensive undo history | PI | D15; no history list |
| 11 | Custom toolbars | NI | |
| 12 | Multiple monitors | UV | floating windows should work |
| 13 | Scalable interface | NI | fixed pixel metrics |
| 14 | High-resolution displays | UV | JUCE scaling; not examined |
| 15 | Dark and light themes | NI | dark only (`Theme.h`) |
| 16 | Custom colours | PI | 8 track colours |
| 17 | Mixer/arrangement integration | PI | selection is shared; mixer/inspector reflect the selected track |
| 18 | Floating plug-in windows | IN | `PluginWindow` with a bypass bar; E1 builds all editors as images, not as windows |
| 19 | Persistent layouts | NI | view flags are not saved |
| 20 | Workflow profiles | NI | |
| 21 | Accessibility | NI | custom-painted components expose no accessibility information |
| 22 | Screen readers | NI | |

## Part 17. AI-powered features

**None is implemented.** The "players" (drummer, bass, keyboard) in `Players.h` are rule-based generators with seeded randomness; they must not be counted as AI.

| # | Feature | Status |
| --- | --- | --- |
| 1-2 | AI mixing, mastering | NI (idea only) |
| 3-5 | Track classification, instrument detection, genre detection | NI |
| 6-8 | Tempo, key, chord detection | NI |
| 9 | Vocal detection | NI |
| 10-16 | Gain staging, EQ/compression suggestions, vocal and drum processing, reference analysis, mix balancing | NI |
| 17 | Audio-to-MIDI | NI |
| 18 | Stem separation | NI |
| 19-20 | Noise removal, restoration | NI |
| 21 | Arrangement analysis | NI |
| 22-23 | Natural-language project and plug-in control | NI |
| 24 | AI agent operating the DAW | NI (the app has no scripting/command API either, which any agent would need) |
| 25 | Genre-aware workflows | NI |

Feasibility notes: offline analysis (tempo, key, chords, loudness) can be built natively with classical DSP; separation, transcription and restoration need bundled ML models and an inference runtime. A command layer (every UI action as a named, serialisable command) is the prerequisite for any agent and does not exist yet.

## Part 18. Collaboration and professional workflow

All twelve are **NI** except session interchange: multiple versions, sharing, portability (absolute paths), consolidated packages, collaboration, session notes, track comments, change tracking (a dirty flag only), cloud backup, remote collaboration, asset management. Session interchange is **PI** (Part 13).

## Part 19. Stability, performance and security

No stress, soak or sanitiser testing was done. Ratings are from code inspection plus E1/E5.

| # | Item | Status | Observations |
| --- | --- | --- | --- |
| 1 | Large project loading | UV | JSON parse via `juce::var`; per-note arrays; not timed |
| 2 | Large project saving | UV | whole song serialised to one string, then written |
| 3 | Large sample libraries | NI | |
| 4 | High track counts | UV | 11 tested; memory per track about 0.4 MB plus a GM synth instance each |
| 5 | High plug-in counts | UV | |
| 6 | Long recording | UV | writer is threaded (`ThreadedWriter`), 24-bit files; file size limit 4 GB WAV |
| 7 | Long playback | UV | |
| 8 | CPU overload handling | NI | no degrade or warn policy |
| 9 | Memory-leak detection | NI | no ASan/leak run |
| 10 | Audio-thread safety | PI | see 19.1 |
| 11 | Crash recovery | NI | |
| 12 | Plug-in crash handling | PI | scanning only |
| 13 | File corruption prevention | PI | atomic replace (below); no checksums, no redundancy |
| 14 | Atomic project saving | IN | `File::replaceWithText` writes a hidden temporary file and swaps it in (verified in JUCE source `juce_File.cpp`); no failure injection test |
| 15 | Background processing | PI | scan, bounce and recording writer are off the UI thread |
| 16 | Resource management | NI | |
| 17 | Multicore scaling | PI | E5; GM synth serialised; pool spin-waits (D16) |
| 18 | Cross-version project compatibility | PI | JSON with a `format: overdub-1` tag and defaults for missing fields; no migrations; unknown fields dropped on re-save |
| 19 | Undo/redo reliability | PI | D15; engine resynced after undo (E1) |
| 20 | Data integrity after crashes | PI | the saved file is safe; unsaved work is lost |

### 19.1 Audio-thread review (read from source)

Safe by design: transport state is atomics; the audio thread works on a plan it holds by `shared_ptr`; old plans and plug-ins are released on the message thread (`rebuildPlan`); MIDI/audio sequences are swapped as immutable snapshots.
Risks: D16 (spin-wait), D17 (silent block when the plan lock is contended), D10 (parameter calls from the audio thread run plug-in listeners), an unsynchronised float FIFO between the audio thread and the EQ display (benign but formally a data race), `MidiBuffer` growth if a plug-in emits more than its reserved size, and the GM synth serialisation. No thread-sanitiser run was made.

## Part 20. Functional test matrix

**What the automated test (E1) really proves:** 89 checks. They call engine and app methods directly, read real meters, and write and decode real files. They never click, drag or type into the UI, never use a real audio input or MIDI keyboard, and use no foreign-DAW file written by that DAW.

| Scenario | Result | Evidence |
| --- | --- | --- |
| Create a project | FT | template tests |
| Record audio | PI | file, region and latency offset are created from **silence** (inputs deliberately not opened); signal capture UV |
| Record MIDI | FT | note recorded after count-in |
| Edit audio | PI | split, import, fades stored; no audio-content edits exist |
| Edit MIDI | FT (functions) / UV (mouse) | |
| Create a mixer bus | FT | |
| Route tracks | FT | send and output routing |
| Insert plug-ins | FT | built-in, VST3 and AU effects |
| Automate plug-ins | FT | |
| Freeze tracks | NI | |
| Bounce tracks | FT | bounce plus stems |
| Save and reopen | FT | |
| Import external projects | PI | fixtures only (D14) |
| Edit imported projects | PI | possible after conversion, one-way |
| Export audio | FT | WAV, FLAC |
| Recover from simulated failures | NI | no failure-injection test exists |

**Engine produces audio and MIDI reaches the instruments:** yes, measured (demo, auto-players, imported audio, third-party effect chain).

**Implemented but not connected to the UI:** `Engine::numInputs`, the engine record peak (`recPeak`), `Track.arm`, `Track.icon`.
**UI controls without a working backend:** the **R** square on track headers (D1); the per-track **input** choice for recording (D2); the "Read" automation button offers only on/off (D11).

## 3. Comparison with major DAWs

Judgement from this audit's evidence against general knowledge of each product; "weaker" means measurably less than that product does today.

| Area | Industry standard (what leaders have) | This app | Verdict |
| --- | --- | --- | --- |
| Audio engine | multi-core, PDC everywhere, 64-bit options, large-session proven | multi-core, PDC on tracks, float only, unproven at scale | **weaker**, core design sound |
| Recording / comping | multitrack, punch, lanes, comping (Pro Tools, Logic, Cubase, Studio One, Reaper) | single stereo take | **absent** in practice |
| Audio editing | stretch, warp, elastic audio, strip silence, spectral (Logic, Live, Cubase, Pro Tools) | split, trim, fades | **weaker** |
| MIDI | CC, MPE, expression maps, logical editor, step seq (Cubase, Logic, Bitwig) | notes and velocity | **weaker** |
| Instruments | big stock libraries, samplers, synths (Logic, Reason, Live, FL, Bitwig) | Apple GM only plus hosted plug-ins | **absent** |
| Stock effects | 50-100 processors | 11, with live displays | **weaker** (display quality is on par with stock effects of mainstream DAWs) |
| Mixer / routing | sidechain, VCA, groups, control room, surround | stereo buses and sends | **weaker** |
| Automation | all modes, clip automation, recording | read-only curves | **weaker** |
| Session / clip launch | Live, Bitwig, FL, Logic Live Loops | none | **absent** |
| Interchange | AAF, DAWproject, OMF (Pro Tools, Studio One, Bitwig, Cubase) | REAPER and DAWproject import | **weaker** |
| Hardware / sync | MCU/HUI, MIDI clock, MTC, Link, OSC | none | **absent** |
| Video | Pro Tools, Cubase, Logic, Reaper | none | **absent** |
| Customisation | Reaper (scripting, layouts), Cubase (key commands, workspaces) | fixed layout, fixed keys | **absent** |
| Stability | decades of field testing | one developer's automated test | **unproven** |

At professional standard: nothing verified end to end. Better than the competition: nothing verified. The built-in auto-players resemble Logic's session players in idea only; they are rule-based and unproven musically.

## 4. External project compatibility report

See **Part 13** above. Summary: REAPER `.rpp` and open DAWproject files are converted one-way, partially, tested only on fixtures. Pro Tools, Logic, Ableton, FL Studio, Cubase, Nuendo, Studio One, Bitwig, Digital Performer and Reason native files cannot be opened, parsed, edited or written. No AAF, OMF, ADM, AES31 or OTIO support exists.

## 5. Critical missing features (prioritised)

**P0. Essential for the DAW to function reliably**
1. Autosave, crash recovery, backups and versioning.
2. Portable project format: relative media paths, a project package or folder, relinking, consolidate/collect.
3. Plug-in crash isolation (out-of-process hosting or at least a watchdog) and per-plug-in failure handling at load time.
4. Fix D1-D4: working record-arm, honour per-track input, multitrack simultaneous recording, record meters.
5. Time model: audio that stays in sync when the tempo changes (time-stretch or seconds-based clips), tempo and time-signature maps.
6. Large-session qualification: disk streaming instead of whole-file RAM (D8), memory monitoring, a 200-track stress test, soak tests, sanitiser runs.
7. Audio-thread hazards D16, D17 and parameter changes from the audio thread (D10).
8. MIDI hot-plug and complete MIDI input (CC, bend, sustain) and MIDI output.

**P1. Essential for professional production**
1. Takes, lanes, comping, punch, pre/post-roll, loop recording for audio and MIDI.
2. Crossfades, ripple/slip modes, clip gain envelopes, strip silence, reverse, sample-level view, peak cache.
3. MIDI controller data model and editors, groove quantise, scale tools, drum editor, MIDI effects, capture.
4. Pan law, mono/stereo/multichannel channels, pre-fader sends and post-fader inserts, sidechain, VCA and groups, control-room monitoring, solo modes.
5. Automation modes (touch, latch, write, trim) and recording; send and clip automation.
6. Metering: RMS, LUFS, true peak, spectrum and phase scopes; dither; MP3/AAC export; metadata.
7. Instruments: a sampler/multisampler, drum machine, SoundFont/SFZ, verified VST3 instrument hosting.
8. Interchange: DAWproject export, REAPER writer, AAF.
9. Plug-in preset manager, favourites, search, delay display, oversampling.

**P2. Advanced professional features**
Time stretch/pitch/elastic audio and warping; beat, tempo and key detection; dynamic, linear-phase and multiband processing, de-esser, transient shaper, tape/console models, convolution; mastering suite with reference and loudness matching; Ableton `.als` and FL Studio readers; surround/immersive; control surfaces (MCU/HUI/OSC/MIDI learn); MIDI clock/MTC/Link; track freeze; arrangement markers and sections; project search; cloud backup.

**P3. Convenience, workflow and experimental**
Custom shortcuts and command search, workspaces, themes and UI scaling, accessibility, track icons/stacks/hiding/locking; video; clip launching; generative/probabilistic tools; collaboration and notes; AI features.

## 6. Architecture problems

1. **Project file.** One JSON document of the whole `Song`, absolute paths, no version migration, no media management, no recovery. This blocks portability, crash safety and exchange. Needs a package format, relative references and a versioned schema.
2. **Time model.** Everything is in beats (doubles) with a single tempo; audio regions are sized in beats at import time, so changing the tempo later leaves audio at its original speed but changes the region's length. A real tempo map, seconds-based media clips and a stretch engine are prerequisites for audio editing, warping and interchange.
3. **Fixed stereo.** Channel buffers (`Scratch.buf`) are two channels; plug-ins with other layouts are adapted. Surround, immersive audio, multichannel recording, sidechain and arbitrary I/O require a channel-layout-aware graph. This is a rewrite of `EngineClass.h` buffers, not an extension.
4. **Instruments.** The default instrument is Apple's GM synth, one instance per track, rendered serially because concurrent copies crash. This caps scaling, ties the sound to macOS and limits quality. A native sampler or hosting policy for it is needed.
5. **Plug-in hosting.** In-process only, so a bad plug-in kills the session. Out-of-process hosting (with shared audio buffers) is the professional approach and affects the engine's per-track chain design.
6. **MIDI engine.** Events are `{beat, length, pitch, velocity}` (`TrackSeq`). Controllers, bend, aftertouch, MPE, program changes, MIDI output, clock and per-event channels need a new event model that the piano roll, import/export and recording all share.
7. **Automation.** Point lists with linear segments, evaluated once per block (D10); no recording, no modes. Needs a sample-accurate event path and a recording layer.
8. **Memory and disk.** Whole-file decode (D8), no peak files, full-`Song` copies for undo (D15), JSON serialisation of everything. Fine for demos, not for large sessions.
9. **Real-time safety.** Spin-wait pool (D16), silent block on lock contention (D17), cross-thread UI reads without synchronisation, allocations possible in `MidiBuffer`. Needs a lock-free plan handoff and a RT-safety audit with tooling.
10. **Command layer.** Actions are scattered across UI classes and `keyPressed`. There is no command registry, which blocks custom shortcuts, command search, scripting, macros and any AI agent.
11. **UI.** Custom-painted components with fixed pixel metrics: no accessibility information, no scaling, no themes. Retrofitting is possible but is cheaper before more UI exists.
12. **Cross-platform and licensing.** The code is JUCE throughout, which helps a Windows port, but the default instrument and AU hosting are macOS-specific. JUCE is dual-licensed (AGPLv3 or commercial) and the project's distribution plan must pick one; this audit did not review that. VST2 is excluded (Steinberg licensing).
13. **Code organisation.** Everything is in headers included into one translation unit, with the tests inside the app. Rebuilds are slow and units cannot be tested in isolation. Move toward a core library plus separate test binary.

## 7. Final verdict

1. **Is this currently a fully featured professional DAW?** No. It is an early but working DAW core with a convincing interface. About one fifth of the specified feature set exists, and much of that is lightly tested.
2. **Can it replace Logic Pro or Pro Tools for professional production?** No. It cannot record multiple tracks at once, comp takes, stretch audio, handle tempo maps, or protect a session from a plug-in crash or an app crash.
3. **Can it genuinely open and edit projects from other DAWs?** Not in any native sense. It can convert REAPER and DAWproject files into its own project one-way, with losses, and has only been tried on test files I wrote. Pro Tools, Logic, Ableton, FL Studio, Cubase, Nuendo, Studio One, Bitwig, Digital Performer and Reason projects cannot be opened.
4. **Are all features actually functional?** No. See D1-D17: the record-arm button does nothing, input selection is ignored when recording, MIDI devices are not hot-plugged, and so on. Many working features are verified only through code paths, not user interaction.
5. **Ten biggest missing capabilities:** (1) multitrack recording with takes and comping, (2) tempo and time-signature maps with time-stretch, (3) MIDI controller data, MIDI output and sync, (4) real project interchange (AAF, DAWproject export, round-trip writers), (5) autosave, recovery and a portable project package, (6) plug-in crash isolation, (7) sampler and instrument library, (8) sidechain, VCA, multichannel and control-room routing, (9) loudness metering, dither and a mastering workflow, (10) automation recording modes plus custom commands and hardware control.
6. **What is preventing it from becoming world-class:** missing depth in core workflows; no evidence at scale; a time model, buffer layout and project format that were chosen for speed of development and will need to change; and an unproven ability to read real files from other DAWs.

## 8. Development roadmap

Ordering follows dependencies. Do not start a later milestone's features on top of an earlier milestone's known defects.

### M0. Truth and safety net
- **Features:** fix D1-D17; UI-level test automation (synthesised mouse and key events); stress project generator (200 tracks, long audio); sanitiser (address, thread, undefined) builds; CI-style script.
- **Depends on:** nothing. **Files:** `TracksUI.h` (R button), `EngineClass.h`, `App.h`, `Tests.h` (split into a test target).
- **New modules:** `tests/` target, `tools/stress`.
- **Approach:** wire `Track.arm`; use `Track.input` in the recorder; make the pool wait on a condition with a bounded spin; replace plan try-lock with an atomic pointer exchange.
- **Acceptance:** zero sanitiser findings on the full test and a 30-minute soak; D1-D17 closed.
- **Automated tests:** per defect; soak with random edits during playback. **Manual:** record with a real interface.

### M1. Project integrity and portability
- **Features:** package format, relative media, autosave, crash recovery, backups, versions, missing-media report and relink, consolidate, collect and save, archive, migration framework, metadata and notes.
- **Depends on:** M0. **Files:** `Model.h`, `App.h` (`save`, `open`, `recordDir`), `Main.cpp`.
- **New modules:** `ProjectPackage`, `Recovery`, `MediaManager`.
- **Approach:** folder package with `project.json`, `Media/`, `Backups/`; journal of edits for recovery; schema version with upgrade functions.
- **Acceptance:** kill the app 100 times at random moments, recover to within one edit; move a project to another machine path and it opens without missing media.
- **Automated:** crash injection; relink matrix. **Manual:** copy via USB and cloud drives.

### M2. Time model and audio engine for editing
- **Features:** tempo map, time-signature map, markers, conductor track; clips anchored in time or in beats; stretch engine (evaluate Signalsmith Stretch, Rubber Band and zplane for licence and quality); beat and tempo detection; sample-rate conversion with good quality; peak files and disk streaming.
- **Depends on:** M0, M1 schema. **Files:** `Model.h`, `Engine.h` (`Transport`, `AudioTrackSource`), `TracksUI.h` (ruler).
- **New modules:** `TempoMap`, `Stretch`, `MediaCache`.
- **Approach:** `TempoMap` converts beats to samples and back; clips reference media in seconds with an optional stretch ratio; stream via read-ahead threads.
- **Acceptance:** tempo changes keep audio in sync; 8 hours of audio across 100 tracks plays with bounded memory; sample-exact null tests.
- **Automated:** tempo-map conversions, null tests, memory ceiling. **Manual:** audition stretched vocals and drums.

### M3. Recording, takes and audio editing
- **Features:** multitrack and multichannel recording, input routing, punch, pre/post-roll, loop recording, lanes, takes, comping, crossfades (automatic), ripple/slip/shuffle modes, clip gain envelopes, strip silence, reverse, normalise, sample editor, offline processing.
- **Depends on:** M1, M2. **Files:** `EngineClass.h` (recording), `App.h`, `TracksUI.h`.
- **New modules:** `Recorder`, `Comping`, `SampleEditor`.
- **Acceptance:** record 16 tracks for an hour without a dropout; comp from 8 takes and bounce matches the comp in the timeline.
- **Automated:** loopback recording, take selection logic. **Manual:** punch workflow.

### M4. MIDI depth
- **Features:** unified event model (notes, CC, bend, aftertouch, poly AT, program, sysex), controller lanes, expression maps, MPE, groove quantise, scale and key tools, drum editor and step sequencer, transform tools, MIDI effects (arpeggiator, chord, echo), capture, MIDI import/export fidelity, MIDI out and external instruments, clock, MTC, device hot-plug.
- **Depends on:** M0. **Files:** `Model.h` (`Note`, `TrackSeq`), `PianoRollUI.h`, `App.h` input.
- **New modules:** `MidiModel`, `MidiFx`, `DrumEditor`, `MidiIO`.
- **Acceptance:** standard MIDI file round trip is lossless for all channel messages; a keyboard with a pedal and bend works live.
- **Automated:** event round trip, sample-accurate timing. **Manual:** play and record with real controllers.

### M5. Mixer, routing and monitoring
- **Features:** pan law and modes, mono/stereo/multichannel channels and buses, pre/post-fader inserts and sends, sidechain, VCA, groups, linked tracks, solo modes (AFL/PFL), control room, headphone mixes, talkback, reference track, hardware I/O routing, snapshots, presets, channel-strip component, RMS meters.
- **Depends on:** M0; the channel-layout change in `EngineClass.h`.
- **Acceptance:** surround-capable bus; sidechain compressor ducking verified by measurement.
- **Automated:** signal-path level tests. **Manual:** headphone and talkback with an interface.

### M6. Automation
- **Features:** touch/latch/write/trim, recording from UI and controllers, curve shapes, freehand, copy/paste, stacked lanes, send, CC, clip automation, snapshots, sample-accurate parameter events.
- **Depends on:** M4, M5. **Files:** `Model.h`, `EngineClass.h applyParamAutomation`, `TracksUI.h`.
- **Acceptance:** automation recorded from a fader replays exactly; no zipper noise at 128-sample buffers.
- **Automated:** record/replay comparison. **Manual:** ride a vocal fader.

### M7. Plug-in system hardening
- **Features:** out-of-process hosting with shared memory, crash recovery per plug-in, validation, preset manager, favourites, search, tags, drag-and-drop, delay display, oversampling, parameter linking, MIDI learn, instrument automation, VST3 instrument verification suite against the user's real plug-ins.
- **Depends on:** M5. **Files:** `Scanner.h`, `EngineClass.h`.
- **New modules:** `PluginHost` process.
- **Acceptance:** a deliberately crashing plug-in never takes down the session; latency of every plug-in measured and compensated.
- **Automated:** crash fixtures, latency probes. **Manual:** top 30 commercial plug-ins.

### M8. Instruments and content
- **Features:** sampler and multisampler, drum machine, SoundFont and SFZ, a native synth set (subtractive, wavetable, FM), instrument preset browser, sound library manager, sample browser with preview.
- **Depends on:** M2 (streaming), M4. **New modules:** `Sampler`, `Synth`, `Library`.
- **Acceptance:** load a multi-GB SFZ with bounded RAM; polyphony and timing tests.

### M9. Built-in processing and metering
- **Features:** dynamic EQ, linear-phase EQ, graphic EQ, multiband compressor, expander, de-esser, transient shaper, clipper, tape and console saturation with oversampling, exciter, stereo imager, convolution reverb, flanger, multitap delay, pitch correction, loudness (EBU R128 and ITU BS.1770), true peak, spectrum and phase scopes.
- **Depends on:** M5 for sidechain and multichannel. **Files:** `Effects.h` (split per effect).
- **Acceptance:** null tests against reference implementations; loudness meter within 0.1 LU of a reference on the EBU test set.

### M10. Export and mastering
- **Features:** MP3, AAC, dithering, loudness-target export, metadata, render queue, batch, multi-format export, presets, bus and region export, project archive, mastering view with A/B, reference matching, version management.
- **Depends on:** M9. **Files:** `Extras.h`, `App.h` export.
- **Acceptance:** exported files verified by independent decoders; loudness target hit within 0.1 LU.

### M11. Interchange
- **Features:** `SessionIR`, DAWproject exporter, REAPER writer, AAF reader and writer, Ableton `.als` reader and writer, FL Studio and Studio One readers (as research tasks), OTIO, ADM; per-format loss reports.
- **Depends on:** M1, M2, M4. **Files:** `Import.h` becomes `interchange/`.
- **Acceptance:** a corpus of **real** files from each DAW; for each, event-list equality and a rendered null test within tolerance, with documented losses.
- **Automated:** corpus regression. **Manual:** open converted sessions in the original DAW.

### M12. Workflow and interface
- **Features:** command registry, custom shortcuts, command search, workspaces, dockable windows, themes, UI scaling, accessibility labels, persistent layout, track stacks/folders/hide/lock/freeze, icons, markers and sections, project search.
- **Depends on:** M0. **Files:** `Main.cpp`, `TracksUI.h`.
- **Acceptance:** every command callable by name; VoiceOver can operate transport and track selection.

### M13. Sync, hardware, video
- **Features:** Mackie Control and HUI, OSC, Ableton Link, MIDI learn, footswitch and expression pedal, video track with frame-accurate sync and timecode, video export of audio.
- **Depends on:** M4, M12.

### M14. AI features
- **Features:** classical analysis first (tempo, key, chords, loudness, instrument/vocal classification), then model-based (stem separation, audio-to-MIDI, restoration, mix suggestions), then a natural-language agent built on the command layer.
- **Depends on:** M9, M12. **Approach:** bundle local models, run off the audio thread, report confidence.
- **Acceptance:** measured against labelled datasets; each feature labelled as prototype or release.

### M15. Platforms and release
- **Features:** Windows port (WASAPI, ASIO under Steinberg's terms), installers, code signing and notarisation, crash reporting, update mechanism, licence review (JUCE, SDKs, codecs).
- **Depends on:** M7 (plug-in host on Windows) and the large-session work in M2.

### M16. Qualification
- **Features:** large-session benchmarks, 24-hour soak, memory-leak runs, device-change recovery, real-world project corpus, beta programme.
- **Acceptance:** published pass criteria for load time, dropout rate and crash rate.

## Progress log (working notes)

- Part 1 and Part 2 written.
- Part 3 and Part 4 written.
- Part 5 and Part 6 written.
- Parts 7, 8 and 9 written.
- Parts 10, 11 and 12 written.
- Part 13 written.
- Parts 14 to 20 written.
- Overall assessment, comparison, priorities, architecture, verdict and roadmap written. Audit complete.
