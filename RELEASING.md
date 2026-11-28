# Releasing Overdub Studio

## What is verified (macOS, Apple Silicon)
- The self-test: 771 checks, 0 failures, also when the whole app is built with AddressSanitizer (no memory errors).
- `scripts/release.sh` builds, runs the self-test (stops on any failure), signs with the hardened runtime, makes `dist/OverdubStudio-<version>.dmg` and a SHA-256. With no `DEVELOPER_ID` it signs ad-hoc (works locally, Gatekeeper blocks it on other Macs).

## Before a public or paid release (not done)
1. **Licence of the framework.** JUCE is AGPLv3 or a commercial licence. A closed-source product needs a commercial JUCE licence (and the splash screen may only be hidden with one). See THIRD_PARTY_NOTICES.md.
2. **Names and look.** Menus, effect names (ChromaVerb, Space Designer, Rotor Cabinet, Alchemy-style, EVOC...) and layouts closely follow Apple's Logic Pro. Get legal advice; rename and restyle for commercial use.
3. **Model weights.** Confirm the licences of the Demucs and Basic Pitch weights in `models/`.
4. **Sign and notarise.** `DEVELOPER_ID="Developer ID Application: Name (TEAMID)" NOTARY_PROFILE=<keychain profile> scripts/release.sh`. Needs an Apple Developer account.
5. **Testing by people.** The self-test is written by the developer; it does not replace testing with real sessions, third-party plug-ins and a variety of audio hardware, or a beta programme.
6. **Windows** is not built or tested (AU hosting, AAC export and virtual MIDI ports are macOS-only).
7. Support, crash-report collection, an updater and a privacy policy are not in place.

## Opening projects from other DAWs

Readers live in `src/Foreign.h` (format detection, capability table, plug-in mapper) and `src/Import*.h`. Verified on real files: Ableton Live 12 (template sets), Logic Pro and GarageBand (channel strips and plug-in states inside ProjectData; regions, MIDI and mixer levels are not decoded). Written from public format descriptions and NOT yet run on real files: FL Studio `.flp`, Ardour, Pro Tools "Session Info as Text", Studio One. Closed formats (Pro Tools `.ptx`, Cubase `.cpr`, Nuendo `.npr`, Cakewalk, Audacity `.aup3`) are not read: the import dialog tells the user which export to use (DAWproject, session text, stems). Before release, test each of the unverified readers on real projects.

### Import status (code written, per-DAW testing still to do)

Readers now exist for every format in `Foreign::registry()`. All except Ableton, Logic/GarageBand plug-ins and the older Reaper/DAWproject paths are untested on real files. Known gaps: Logic regions, MIDI and mixer levels (record layout not decoded, see `ref/logic_projectdata_notes.md`); Pro Tools `.ptx` and Cubase/Nuendo/Cakewalk arrangements (only the audio pool is read); FL Studio mixer inserts, effects and plug-in state. Audacity import links the system `sqlite3` library (public domain).

### Import status (latest)
Checked against real files: Ableton Live 12 templates; Logic Pro and GarageBand packages (channel strips, plug-ins, fader/pan/mute/solo, sends, MIDI notes, MIDI and audio region start/length; see ref/logic_projectdata_notes.md);
Audacity 3.7 .aup3 (mono and stereo, produced by the installed Audacity). Written from format descriptions only, never run on a real file: Reaper (older real RPP knowledge), FL Studio, Ardour, Studio One, Pro Tools (.ptx scrambled-file reader and
Session Info as Text), Cubase/Nuendo/Cakewalk (audio pool only), legacy Audacity .aup, DAWproject VST3 presets. Logic: automation, controller events, trims/fades, original track names and the strip-to-track link are not decoded.

### Import status (after downloading real sample projects)
Verified on real files: Ableton Live 11 and 12, Logic Pro and GarageBand, Audacity 3.7 (.aup3), Reaper 5 and 7, FL Studio 20.8.4, Ardour version 3 sessions, Studio One 7, Pro Tools 5 to 12 session files and
Session Info as Text exports. Verified against the published schema only: DAWproject. Still never run on a real file: Cubase .cpr, Nuendo .npr, Cakewalk .cwp (audio-pool scan only), legacy Audacity .aup, Ardour 6+ sessions.
Sources of the sample files used (not redistributed here): the PyFLP, ptformat, Ardour, OwlPlug, swift-daw-file-tools and Perlence/rpp repositories on GitHub.

### Import status (final round)
Newly checked on real files: Ardour 5.12 sessions (tempo changes, markers, automation), legacy Audacity .aup with real little-endian .au blocks and aliased files, Pro Tools tempo-map layout (block 0x2028, as decoded by an independent tool; the samples only contain 120 BPM).
Studied but not decoded: Cubase .cpr (a real Cubase 10.5 template was downloaded: the container and class table are parsed for version reporting; the object payloads mix named fields with compact binary and are not decoded).
Not checked on any real file: Nuendo .npr, Cakewalk .cwp, Studio One clips (the one sample song has none), Ardour 6+, Pro Tools mixer levels and meter changes, Logic automation of plug-in parameters and sends (volume and pan lanes are decoded) and region gain.
