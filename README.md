# Overdub Studio

![Tracks and piano roll](docs/tracks-and-piano-roll.png)

| Mixer | Project chooser |
|---|---|
| ![Mixer](docs/mixer.png) | ![Project chooser](docs/project-chooser.png) |


A free digital audio workstation for macOS, written in C++ with JUCE. It hosts Audio Unit and VST3
plug-ins, records and edits audio and MIDI, and opens sessions from other DAWs.

The look is an original dark design. It follows the layout conventions musicians know from
other DAWs (control bar on top, inspector on the left, tracks in the middle, editors and mixer below)
without copying any other product's artwork.

## Open the app

    open "build/Overdub_artefacts/Release/Overdub Studio.app"

The first launch scans your plug-ins in the background. Each plug-in is scanned in a separate helper
process, so one that hangs or crashes is skipped after 20 seconds instead of taking the app down.
Some plug-ins ask macOS for permissions while they are scanned; those prompts come from the plug-in.

## What is in it

**Projects**
- Project chooser with templates (Empty, Songwriter, Beat Making, Band Recording, Demo Song), tempo, key and time signature.
- Save and open `.overdub` projects, recent projects, "save changes?" prompts, undo and redo.

**Tracks**
- Software instrument tracks: a built-in General MIDI sound module (128 sounds and a drum kit) or any AU/VST3 instrument.
- Audio tracks: import by menu or drag and drop (WAV, AIFF, MP3, FLAC, M4A, OGG, CAF), record from an input, input monitoring.
- Mono or stereo per channel, with single or paired meters to match.
- Buses: sends with their own level, and track outputs routed into a bus for group mixing.
- Auto-players: a drummer, a bass player and a keyboard player that write their own parts from the chord track.
- New Track dialog, track reordering by dragging, duplicate, rename, colours.

**Arranging**
- Regions: move, resize from either edge, Option-drag to copy, copy and paste, split, join, repeat, loop, mute, nudge.
- Per-region playback settings that leave the notes untouched: quantize, transpose, velocity (MIDI), gain (audio). Fades on audio.
- Chord track, time signatures, key signature, tempo (drag, menu or tap), cycle range, snap, zoom, zoom to fit.

**Piano roll (MIDI editor)**
- Pointer and pencil tools; select by click, Shift-click, rubber band or Cmd+A.
- Move, copy (Option-drag), and resize several notes at once from either end; notes dragged past the end grow the region.
- Velocity lane to draw velocities, velocity colours on the notes, a velocity control for the selection.
- Functions: quantize (100% or 50%), force legato, humanize, transpose, double or halve the timing, set velocity, delete duplicates.
- Copy and paste notes at the playhead; grids down to 1/64 and triplets; bar ruler; follows the playhead.
- Opens in the main window or in a window of its own.

**Mixing**
- Mixer with labelled rows: EQ display, gain reduction, instrument/input, effect slots, sends, output, automation mode, format, pan, level, fader with dB scale, peak-hold meters. Also opens in its own window.
- Effects on every channel and on the main output. Click the power symbol on a slot (or in a plug-in window's title bar) to bypass; reorder and remove from the slot menu.
- Eleven built-in effects, each with its own display: EQ (drag the bands on the curve, live spectrum analyser), Compressor and Noise Gate (input/output curve with a level dot, gain-reduction meter), Limiter (scrolling level and reduction), Reverb (tail picture), Delay (echo pattern), Chorus, Phaser and Tremolo (moving sweep), Overdrive (shaping curve and waveform), Gain (stereo meters and correlation).
- Automation of volume, pan and any plug-in parameter, drawn as points in the tracks area. Read can be switched off per track.
- Inspector with the selected region's and track's settings and two channel strips (the track and where it goes).

**Recording**
- MIDI recording from a hardware keyboard or the computer keyboard (musical typing, Cmd+K), with optional count-in and metronome.
- Audio recording to 24-bit WAV, shifted to make up for the audio device's latency.

**Files in and out**
- Import sessions from Reaper (`.rpp`) and DAWproject (`.dawproject`), with a report of what came across and what did not.
- Import and export standard MIDI files.
- Bounce dialog: WAV, AIFF or FLAC; 16, 24 or 32-bit float; project rate, 44.1, 48, 88.2 or 96 kHz; whole song or cycle range; tail length; normalize; stems (one file per track). Rendered faster than real time.

**Settings**
- Audio device, sample rate, buffer size, MIDI inputs; plug-in manager; processor load and dropout count. A load readout sits in the control bar.
- Multi-core audio: each track's instrument and effects are rendered on a pool of real-time threads (automatic, or a number you choose), then buses and the main output are mixed. Tracks are lined up again when plug-ins add latency. The system's General MIDI synth is the one exception: its copies cannot run at the same moment, so it is played from one thread while those tracks' effects still run in parallel.

## Keys

The single-letter commands follow Logic Pro's defaults. Because they are letters, playing notes from the computer
keyboard is a mode you switch on with Cmd+K ("TYPING" then shows in the display). The full list is in the app under Help > Key Commands (Option+K).

| Key | Does |
| --- | --- |
| Space, Return | Play or stop, go to the beginning |
| R, C, K, Shift+K | Record, cycle, metronome, count-in |
| , and . | Back or forward a bar (with Shift, eight bars) |
| X, P, E, I, Y, A | Mixer, piano roll, editor pane, inspector, library, automation |
| Cmd+2, Cmd+4 | Mixer window, piano roll window |
| V | Show or hide all plug-in windows |
| Z, Cmd+Left, Cmd+Right | Zoom to fit, zoom out, zoom in |
| M, S | Mute, solo the selected track |
| Option+Cmd+N, Option+Cmd+S, Option+Cmd+A | New track dialog, new instrument track, new audio track |
| Cmd+D, Cmd+Delete | Duplicate, delete the selected track |
| Cmd+T, Cmd+J, Cmd+R, L, Ctrl+M | Split, join, repeat, loop, mute the selected region |
| Cmd+U | Set the cycle to the selected region |
| Cmd+A, Q, T | Piano roll: select all, quantize, switch tool |
| Option+Up/Down (with Shift: octave) | Piano roll: transpose |
| Option+Left/Right | Nudge notes by the grid, or the region by the snap value |
| Cmd+C, Cmd+V, Delete | Copy, paste at the playhead, delete |
| Cmd+N, Cmd+O, Cmd+S, Shift+Cmd+S | New, open, save, save as |
| Cmd+Z, Shift+Cmd+Z | Undo, redo |
| Cmd+B, Cmd+, | Bounce, settings |
| Cmd+K | Musical typing on or off (A W S E D F T G Y H U J K O L P ; play notes, Z and X change octave) |

## Build

Needs Xcode's command line tools, CMake and Ninja. JUCE is in the `JUCE` folder.

    cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build

## Test

    "build/Overdub_artefacts/Release/Overdub Studio.app/Contents/MacOS/Overdub Studio" --test

This drives the app through its features, then writes a pass/fail report to
`~/Library/Application Support/OverdubStudio/test.txt` and pictures of each screen to the `test` folder beside it.

## Not in this version

- VST2 plug-ins. Hosting them needs Steinberg's VST2 SDK, which is no longer licensed to new developers.
- Logic Pro, Pro Tools, Cubase and Ableton Live project files. Their formats are proprietary; bring those
  sessions across as DAWproject, MIDI or exported audio. AAF import is not written yet.
- MIDI controller data (pitch bend, modulation, sustain) in the editor; notes and velocities only.
- Tempo changes within a song, time-stretching and pitch-shifting of audio, comping of takes, a score editor,
  a sampler, surround, video, control surfaces.
- Plug-in settings from imported Reaper and DAWproject sessions (the plug-ins are matched by name and open with default settings).
- Windows. The code uses JUCE throughout so that a Windows build is possible later.

## Source layout

| File | Holds |
| --- | --- |
| `src/Model.h` | The song: tracks, regions, notes, automation, chords; saving and loading |
| `src/Engine.h` | Transport, track sources, channel strip, plug-in windows |
| `src/EngineClass.h` | The multi-core engine: routing, worker threads, recording, bounce, plug-in hosting |
| `src/Effects.h` | Built-in effects and their editor |
| `src/Scanner.h` | Out-of-process plug-in scanning |
| `src/Players.h` | Chord helpers and the auto-players |
| `src/Import.h` | Reaper and DAWproject importers |
| `src/App.h` | Editing operations, undo, selection, project files |
| `src/TracksUI.h` | Control bar, track headers, ruler, chord track, timeline |
| `src/PianoRollUI.h` | Piano roll |
| `src/EditorsUI.h` | Plug-in menus and library |
| `src/MixerUI.h` | Channel strips, mixer, inspector, player editor |
| `src/Dialogs.h` | Project chooser and new-track dialog |
| `src/Extras.h` | Bounce dialog, settings, key command list, floating windows |
| `src/Tests.h` | The automated test |
| `src/Main.cpp` | Main window, menus, shortcuts |

## Getting the sources
```
git clone --recurse-submodules <this repository>
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build
```
JUCE, signalsmith-stretch and linear are submodules. The Core ML stem-separation models (`models/`, 200 MB) are not stored in git; without them the stem-separation features are unavailable. `build/`, `build-asan/`, `dist/` and the design-review screenshots are not stored either.

## Logic Pro 13 interface work
How the interface was matched to Logic Pro 13.0, what was measured and what was left out on purpose: `ref/REPLICA_REPORT.md`, `UI_FRAMEWORK.md` (sections 8 and 9), `ref/pixel_diff_report.md`, `scripts/pixel_diff.py`.

## SwiftUI
The control bar of the running app is SwiftUI (`src/swiftui/ControlBarView.swift`), compiled with `swiftc` into a static library by CMake and hosted in the JUCE window through `NSHostingView` (`src/MacWindow.mm`). The C++ side pushes its state in as JSON about 30 times a second and receives button presses as numeric ids. The rest of the interface is still JUCE. Building needs Xcode (the Swift toolchain). Start with `--juce-ui` to use the drawn control bar instead; the self-test (`--test`) always uses the drawn one.
