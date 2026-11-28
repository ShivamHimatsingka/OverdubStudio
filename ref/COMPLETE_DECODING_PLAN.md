# Complete session import: gap inventory, plan, and what is done

Rule used throughout: a field is "decoded" only when it was checked against ground truth (a value Logic or the other DAW shows, a documented format, or a change made on purpose in the DAW and seen in the saved file).
Reading a number from a file and guessing its meaning is not decoding, so such numbers are counted and reported, never applied.
Status codes: DONE = decoded and applied, READ = decoded but not applied, GAP = not decoded.

## What "completely open a project" needs, per area

| Area | What must be known | Ground truth that settles it |
|---|---|---|
| Tracks, order, names | record layout | the Tracks window (WindowImage.jpg) |
| Audio and MIDI regions | start, length, trim, fades, loop, mute, gain, transpose | the Tracks window, the audio files |
| Mixer | fader, pan, mute, solo, sends, inserts, output, input, groups, VCA, stacks | the Mixer window; one-change-at-a-time saves |
| Plug-in state | the plug-in's saved parameters | the plug-in's own display; moving one knob and saving |
| Automation | target id, value scale, curve shape | creating one lane at a time in the DAW |
| Tempo, meter, key, markers | maps and events | the transport display |
| Smart features (Flex, Smart Tempo, Drummer, Session Players, Live Loops, step sequencer) | their own data models | one-feature-at-a-time saves |

## Logic Pro (and GarageBand, same container)

| Feature | Status | Notes / what is still needed |
|---|---|---|
| Tempo and meter maps, markers | DONE | |
| Arrange rows, names, order | DONE | |
| MIDI notes, controllers, program, pressure | DONE | |
| Audio and MIDI region position and length, audio trim, fades | DONE | |
| Fader, pan, mute, solo | DONE | |
| Sends: target bus, level | DONE | |
| Insert list; third-party AU state (ClassInfo plist) | DONE | |
| Apple effect settings (Compressor, Channel EQ, Limiter, Noise Gate, Expander, Chorus, Flanger, Tremolo, Bitcrusher, Gain, Exciter, DeEsser 2, ChromaVerb) | DONE | real units in the "GAMETSPP" block |
| Apple effect settings, the other ~110 effects and instruments | READ (layout shared) | needs a per-effect id -> parameter table checked against that effect's ranges; only the plug-ins that appear in the 458 local files could be checked |
| Volume and pan automation | DONE | |
| MIDI controller, program, pressure automation | DONE | |
| Send level automation (lane id 0x1c + slot) | DONE | added now: slot taken from the send record (+18), value on the fader law |
| Solo (0x03), mute (0x09), bypass (0x38, 0x39 + n), send mute (0x48 + n) lanes | READ | the model has no mute/bypass automation; needs a model change (or translating a mute lane into volume steps) |
| Relative (+/-) lanes | READ | byte 1 bit 7 marks them; scale not measured |
| Plug-in parameter lanes | READ | ids are known for 128 plug-ins (src/LogicPluginParams.h); the value is a 0..127 position on a per-parameter curve; only Mix and the Channel EQ gains are known to be linear, the rest (ratio, attack, threshold, ...) need the curve measured parameter by parameter |
| Pitch-bend automation | READ | scale not measured |
| Lane ids 0x19, 0x1a, 0x101, 0x200, 0xc3, 0xc4 | GAP | not offered by audio or instrument strips; probably aux/output/VCA strip lanes; needs those strip types made in Logic |
| Output routing, input, groups, VCA, track stacks, hidden tracks, freeze, colours, icons | GAP | each needs a one-change-at-a-time experiment in Logic (the AuCO flags at +116/+120 and bytes +128..131 are candidates) |
| Region mute, loop, gain, transpose, quantise, Flex data | GAP | MSeq bytes +326/+332 toggle between backups; needs one experiment per setting |
| Time signature and key changes beyond the first | GAP | signature events not confirmed |
| Smart Tempo, tempo curves | GAP | |
| Drummer / Session Player regions, Live Loops cells, step sequencer, chord track, score, video | GAP | each is its own record type |
| Smart Controls (the saved mapping lives in a bplist, NSKeyedArchiver) | GAP | |
| Instrument plug-in settings (ES2, Alchemy, Retro Synth, ...) | GAP | blob layout not decoded per instrument |

Plan, in order of value and of what can be checked:
1. Finish what the data on hand allows (done this round: Apple effect settings, send automation).
2. Mute/bypass automation: add the model fields, then apply the READ lanes.
3. Curve measurement for plug-in lanes: for each parameter, set 5 real values in the plug-in, save, read the real value from the GAMETSPP block and the lane position; fit; apply. (Collecting a pair takes one save; the harness in the transcript does it, but it needs Logic in front and is slow.)
4. One-change-at-a-time experiments for the GAP rows above, in this order: output routing, groups, track stacks, VCA, region mute/loop/gain, then Smart Tempo and Flex.
5. Per-effect id tables for the remaining Apple effects, from real projects that contain them (Space Designer, Delay Designer, Echo, Stereo Delay, Phaser, Tape Delay, Enveloper, ... have no samples in the 458 local files).

## The other DAWs

Local real data: Ableton Live 12 template sets (27 .als), GarageBand templates (7 .band). There is no real Cubase, Nuendo, Cakewalk, Studio One, FL Studio, Pro Tools, Ardour 6+, Bitwig, LMMS or Audacity project on this machine (the .cpr/.flp/.ardour files under Application Support are the app's own test fixtures). A reader can be written from a public spec, but it cannot be called decoded until a real file from that DAW has been opened with it.

| DAW | Now | Gaps | What is needed |
|---|---|---|---|
| REAPER | tracks, audio, MIDI, tempo, markers, mixer, plug-in names F; automation, plug-in state, stock devices P | plug-in state of non-VST (JS, ReaEQ params), envelope shapes (square, fast start/end), automation items, take FX | a real project that uses each |
| Ableton Live | all F except automation P; stock devices F | clip envelopes (controller numbers unconfirmed), Max for Live, groove pools, warp details | a set with clip envelopes and one with a groove |
| DAWproject | everything F except stock devices P | stock device mapping | none (open spec) |
| Studio One | tracks F, audio P, mixer F, plug-ins P | clips unverified, automation, markers, sends, VST2 banks | a song with clips, automation and sends |
| FL Studio | most F; automation, plug-ins P/N | automation clips, channel envelopes, pattern controllers, mixer EQ, plug-in state | a project with automation clips and plug-ins |
| Pro Tools | tracks F, audio F, markers F, tempo P | mixer levels, plug-ins, meter changes | a session with a mixer state and plug-ins |
| Ardour | most F; version 6+ not checked | 6+ XML differences, automation P | an Ardour 6/7/8 session |
| Cubase / Nuendo | audio pool only | the whole arrangement (chunk file); DAWproject export is the full route | any .cpr/.npr with a few tracks |
| Cakewalk | audio file references only | the whole project | a .cwp |
| Audacity | tracks, clips, gain, pan, mute, solo F | envelopes, labels beyond markers | a project with envelopes |
| LMMS | tracks, patterns, mixer F | automation patterns, Beat+Bassline, instrument settings | a real .mmp |
| OTIO, MIDI | F | gain, pan, plug-ins are not part of those formats | |

Plan for these: none can be advanced further without a real file of that DAW, so each one is blocked on a sample. The procedure once a sample exists is the same as for Logic: open it with the reader, list every field the reader leaves unread, change one thing in the DAW, save, diff, add the field with a test.

## Done in this round
- Apple effect settings for 13 effects (real units, ids from Logic's own list, ranges checked against Overdub's effects with `--dump-effects`).
- Send level automation applied (lane ids 0x1c + send slot).
- Lane ids named for 128 plug-ins; relative lanes no longer read as absolute (byte 1 bit 7).
- This plan.
