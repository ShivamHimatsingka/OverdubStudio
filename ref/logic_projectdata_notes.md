# Logic / GarageBand `ProjectData` — what is known (reverse-engineered, not official)

Method: REA byte-entropy and byte inspection of real projects; ground truth taken from each project's `WindowImage.jpg` (a screenshot of the Tracks window, so region
positions can be read off it) and from the audio files in `Media/Audio Files`.

Container
- Not compressed or encrypted. Starts `23 47 c0 ab d0 09 ...`. The magic occurs only at the start; records are NOT separated by it.
- A record is: tag (4 bytes, ASCII reversed on disk: `gnoS` = Song), u16 version, u16 subtype, fields. There is no length field before the fields, so records are
  found by tag and bounded by the next tag.
- Tags seen in real projects (count per project varies): AuCO channel strip, AuCU plug-in slot, AuCn, Trak track, MSeq MIDI sequence (region), EvSq event sequence,
  TxSt text style, Styl, Envi environment, AuRg audio region object, AuFl audio file, InSt instrument, Layr, ScSt score set, Vide, SngO, CorM, Hypr, GenM, TxSq.

Decoded and used by the importer
- Channel strip name (printable run after `AuCO`), insert slots (`AuCU`), third-party AU name + reversed manufacturer/type/subtype codes + embedded ClassInfo XML plist,
  Apple effect names (length-prefixed strings). Verified on real projects.

MIDI notes (decoded, verified on a real project: 579, 618, 632 and 202 notes found in four regions whose lengths and density match the Tracks window)
- `EvSq` (`qSvE`) record: u16 version (1) at +4, u16 subtype at +6, u32 stream length at +28, stream starts at +36. The stream is 16-byte units.
- A unit whose byte 7 is 0x89, 0xa4, 0xa3, 0xa7 or 0xbb extends the previous event; any other unit starts a new event.
- Note on: byte 0 = 0x9n (n = channel); bytes 4..7 = position in ticks, 960 per quarter note; byte 11 = pitch; byte 12 = velocity. Its 0x89 unit has the length in ticks at bytes 12..15.
- CORRECTION (later work): positions are relative to the region start, with an origin of 38400 ticks (40 quarter notes): offset in region = (pos - 38400) / 960 beats. Many projects have first notes at exactly 38400.
- (superseded note) Event positions are NOT relative to the region start and not simply absolute bar 1 = 0: three regions that start at bar 1 in the Tracks window have their first note at 42240 ticks
  (bar 12 if read as absolute). The importer therefore places each region at the bar of its first note. The offset (probably the region's position in the track, stored in the MSeq
  record) is still unknown.
- 0xb0 events are controllers: bytes 1 and 12 differ between events (0x40/0x60), meaning not decoded.
- `MSeq` (`qeSM`): length-prefixed name (u16, length excludes NUL) at about +52; the EvSq with the notes follows the MSeq. Between three regions of the same name only the object id (offsets 10, 240, 272, 357),
  an unknown value at 44 and a u16 at 129 differ; the u16 at 129 (0x050a, 0x04ce, 0x050a) may be related to length or position.

Seen but not decoded
- `AuRg`: u32 at +8 steps by 262144 (4 x 65536) from record to record in one project; in a one-region project a u32 at +58 equals the audio file's length in sample frames
  (7,228,652 = 163.915 s at 44.1 kHz). The same offset did not match in a second project, so the layout varies with the record version.
- `MSeq`/`EvSq`: names are length-prefixed (u16 length incl. NUL); region start/length and note events were not located. Position units are unknown (candidates
  searched: 960, 3840, 65536 per beat). Next step: a project with one region at a known position and nothing else (create it in Logic, save, diff against a copy moved by 1 bar).
- Mixer levels, pan, automation: not located.

Region placement (decoded, checked against the Tracks window of a real project)
- In an `MSeq` record, with `e` = the byte after the name string (name length is the u16 at the string, excluding NUL): u32 at e+60 = region length in ticks (3840 per bar), u32 at e+224 = region start in ticks from bar 1.
  Found: lengths 86, 82, 86, 31 bars and starts 0, 0, 1, 50 bars for four regions, which matches the screenshot (the last region starts at bar 51 and runs to about bar 82).
- Some records are shifted by one byte: the value then reads as (true << 8); the importer shifts it back when it is above 2,000,000 and a multiple of 256.
- Other layouts (e.g. a region literally named "MIDI Region") give absurd values; the importer then falls back to the bar of the first note.

Channel strip fader and pan (decoded; compared with the track-header sliders of a real project)
- `AuCO` record: byte at +121 = fader position 0..127 (90 is 0 dB; 127 is +6 dB), byte at +125 = pan 0..127 (64 = centre). The same value is repeated at +155. Applies to records whose name starts at +97.
- Software-instrument strips are named "Inst 1", "Inst 2" ... in track order. Their volumes (71, 53, 127, 127, 83) matched the slider positions of the five instrument tracks.
- Still unknown: mute, solo, sends, output assignment, which strip belongs to which track by id, automation, audio region placement (the AuRg records looked like pool entries, not placements).

Mute and solo (decoded; checked on two projects against the M/S buttons of their Tracks windows)
- `AuCO` record, same layout as above: byte +126 bit 0 = muted; bit 1 = "dimmed because another track is soloed" (computed by Logic, not a setting); byte +124 = 1 means soloed.
  Brand New Start: Demo, and the 2nd and 3rd "Soft Cinematic" tracks, muted (Audio 1, Inst 3, Inst 4 have +126 = 1). JimiBluesesIt: Audio 2..7 soloed (+124 = 1), Audio 11 muted and dimmed (+126 = 3).
- Byte +116 looks like a flag set (0x80 volume automation on, 0x40 pan automation on in the two cases checked); not used yet.

Not found
- Sends: no send records inside a strip (tags inside the largest strips are only plug-in slots). Bytes +128..+131 differ between strips (aux strips 08..0b, instrument strips ff ff) and may be bus numbers.
- Audio region placement: `AuRg` is a pool entry (it holds the file's name and the "WAVE" format block, sample count and rate), not the placement. The track records named "Demo", "Vocals" (u16 length + text in a record
  starting about 140 bytes earlier) are the track objects; the placement of regions on them was not located.

More evidence (sends and audio placement still NOT decoded)
- Backup diffs (Logic keeps up to 10 copies of ProjectData per project) confirm the fader bytes: in one project the only changes between two backups in an AuCO record were +121 and +155 going 123 -> 127 (a fader move).
  Byte +120 changed 8 -> 0 in another pair (a flag, meaning unknown). In an MSeq record, bytes +326/+332 toggled 0 <-> 1 between two backups (a region setting, meaning unknown).
- `AuRg` records come in pairs per audio file (a short one of about 261 bytes and a long one of about 927 bytes with the "WAVE" format block and the UTF-16 file path). Both are pool entries; the short one has
  a u32 at +58 (length in samples) and a u32 at +42 that differs between files, neither of which is a timeline position (all of a project's regions that start at bar 1 share no common value there).
- EvSq streams of subtype 0x17 with event heads 0x20/0x24/0x87/0x88/0x89/0x8a/0xbc hold object-reference lists (ids such as 0x25, 0x17, 0x18); not placements.
- EvSq with 619 events of head 0x50 (16 bytes each): tempo events. Position is the u32 at +4 (38400 origin as for notes). The value encoding was not worked out (bytes 8..10 grow steadily and look like an accumulated time).
- Where an audio region's start and length live is still unknown. Likely candidates: a record not yet associated with the track objects (the records named "Demo"/"Vocals", about 140 bytes before the name).

AUDIO REGION PLACEMENT (decoded; checked against the Tracks window of a real project)
- Audio regions are `MSeq` records named "RBA Sequence" (the name is the same for every audio region regardless of the file). They use exactly the MIDI region layout: u32 at e+224 = start in ticks from bar 1,
  u32 at e+60 = length in ticks (e = byte after the name string; 960 ticks per quarter note). JimiBluesesIt: records start/length 0/8.1 bars, 8/16, 6.7/17.3, 5.75/2.25 (bars from bar 1), which are the four regions
  seen in its Tracks window (bar 1, 9, 7.7 and 6.75); the long one (0/29.4 bars) is the first file.
- The record has an empty event stream (one 0xf1 end marker) and NO reference to the `AuRg` file object that was found by u16/u32 search (ids 12, 16, 20, 24, 28 are not present in the record). The importer therefore
  pairs each region with the unused file whose length best fits the region's length at the project tempo (ratio 0.5..1.15), and then pairs trimmed regions with the closest longer file, in record order.
  With several files of equal length (stem exports) the pairing is arbitrary but harmless: they share start and length.
- Not decoded: the region's offset into the file (trim), fades, gain, which track holds the region.
- `AuRg` = audio file pool entries (short ~261 byte and long ~927 byte pair per file; the long one holds the UTF-16 file path, the "WAVE" format block, sample rate and length in samples).
- `AuCn` = channel configuration records (one per strip family); not sends.
- Sends: still not found. Bytes +128..+131 of an AuCO record hold what look like bus numbers (aux strips 08..0b, instrument strips ff ff), the rest of the strip has no recognisable send slots.

FADER LAW (corrected; checked against the mixer screenshot of a real project)
- dB = 40 * log10 (value / 90) for the 0..127 byte at +121: 35 -> -16.2 dB, 55 -> -8.4, 69 -> -4.6, 95 -> +1.0, 113 -> +4.0, 127 -> +6.0. Linear gain = (value / 90)^2. (The earlier cubic law was wrong.)

SENDS (decoded; checked on the mixer screenshot of a real project: Bus 1 / Bus 2 / Bus 5)
- A send is a 112-byte "AuCU" record inside the sending strip with 0x48 at +36 (u32), the slot number (0..7) at +18, a flag at +52, the level at +53 (0..127, same law as the fader), the receiving bus number + 1 at +56,
  and the 16-byte UUID of the receiving channel strip at +96..+111. The same 16 bytes appear in the first 420 bytes of the receiving strip's own AuCO record (that is how the target is found).
- Bus numbers are not strip numbers: "Aux 19" received Bus 5 (+56 = 6); the screenshot shows "Bus 5" on the strip whose send goes there.
- Other 0x48 records with slot numbers like 23 and +56 = 67 are not sends (ignored by the slot < 8 test).
- Byte +42 of a send was 1 for the second send of one strip (maybe pre-fader); not used.
- The header of each strip has one 32-bit flag per send slot starting at +168 (1 = slot used).


=== SUPERSEDED BY THE PUBLISHED SPEC ===
The open LogicProFormatWriter project (jonkubis, MIT) documents the whole container. The importer now follows it (src/ImportLogicSpec.h):
- Records are a flat sequence with a 36-byte header; the size field at +0x1c gives the next record (the records tile the file exactly: used as the validity check).
- Note pitch is at event+0x0c and VELOCITY at +0x0b (earlier notes here had them swapped). Positions: regions 34560 + tick, tempo/marker/note events 38400 + tick, 960 per quarter.
- Tempo: u32 BPM*10000 at +0x10 of 32-byte events in the global role-3 stream. Signature: 48-byte 0x30 events (the first is the initial signature; 0x32 events are key signatures and are 32 bytes). Markers: 48-byte 0x12 events with RTF names in the TxSq records.
- Arrange rows: Trak records at idx 0x40000 with link2 == 0, ordered by link1; the row number (1-based) is the track number in placements. Each row's name comes from the Environment object whose idx>>16 equals the row's slot (u32 at +0x2c).
- Placements (arrange stream idx 0x40000): 80-byte events anchored by 0x89 at +0x17 and 0x8a at +0x37: status 0x24 audio (+0x28 region number k, +0x2c file index*4), 0x20 MIDI (+0x20 = content cluster*4). Audio region objects are AuRg with idx = file<<18 and k at header +0x0c; file names are in AuFl.
- Audio region: trim-in at pay+6, length in frames at pay+0x16, fades in the EDAF descriptor.
Verified on 40 real projects: tempo and signature match MetaData in every project; names, rows, regions and mixer match the Tracks window screenshots of the two projects used as ground truth.
Still not decoded anywhere: automation lanes (the lane-code meaning), region gain, sysex events.

AUTOMATION (decoded 2026-11-17 from a project made in Logic 12.3.1 with known fader/pan values, plus 168 automation sequences in 40+ projects)
- A strip's track automation is an `MSeq` record named "*Automation" (name at +0x36, u16 length at +0x34) whose u16 at +270 is the owning strip's slot (the arrange row's Trak +0x2c value, = Envi idx >> 16).
  All 168 sequences in the corpus point at an existing arrange row. The points are in the `EvSq` (role 0x17) with the same idx as that MSeq.
- Event, 16 bytes: byte 0 = 0x50 (volume/pan/controller class; 0x51..0x58 occur for instrument and plug-in targets, not decoded); bytes 1..3 = fraction of a tick (24 bit, /2^24), bytes 4..7 = whole ticks (origin 38400 = bar 1, 960 per quarter);
  bytes 8..11 = value as 8.24 fixed point on the 0..127 fader scale (90 = 0 dB, same as AuCO +121; 64 = pan centre; the made project had 38.84 for fader raw 70 and 32.0 for pan raw 32); byte 12 = target (7 volume, 10 pan, other values are MIDI controller numbers);
  byte 15 = curve flags (0x40 common). A 0xf1 event ends the stream.
- "Create 2 Automation Points each for Volume, Pan, Sends" puts the points at 38399.5 and 38400.5 (half a tick before/after bar 1), both with the strip's current value.
- Not decoded: heads 0x51..0x58 (instrument and plug-in parameter automation) and byte-15 curve flags; the lane code of plug-in parameters. Region gain and Smart Tempo: no experiment possible with the Logic automation tools available (no audio import, no Region Inspector access).

AUTOMATION TARGETS (decoded 2026-11-17 with a project made in Logic 12.3.1: one lane per target created with Mix > Create Track Automation, plus the stream of 168 sequences in 40+ real projects)
- Event head (byte 0): 0x50 = the channel strip itself ("Volume" and "Main > +/- Volume" both give id 7; "Pan" gives id 10); 0x51, 0x52, 0x53 ... = the plug-in in insert slot 1, 2, 3 ... as the popup numbers them
  ("1 Piano" = the instrument, "2 Channel EQ", "3 Compressor", "4 ChromaVerb"; the made project gave 0x51/0x52/0x53/0x54 respectively); 0xb0 = MIDI controller (number in +12: 0x40 sustain, 1 modulation, 0x0a pan, 0x0b expression),
  0xc0 = program change (+12 = 0x83), 0xd0 = channel pressure/aftertouch (+12 = 0x81), 0xe0 = pitch bend (+12 = 0, value stored 0 at the centre, so it is relative; scale not checked).
- +12 (u16) = the target's own parameter id. Channel EQ: 0x1d = High Cut Frequency (value 127 = fully up), 0x0a = Peak 1 Gain (+2.2 dB read 69.32); Compressor first parameter 2 (45); ChromaVerb first parameter 7; Piano instrument first parameter 0x185.
  These ids are the plug-in's own (Apple plug-ins: internal ids, third-party: Audio Unit parameter addresses), so they cannot be turned into a parameter index without the plug-in. The importer reads them and reports their count.
- +8 value 8.24 fixed point on a 0..127 scale (normalised value times 127) for all of them; +15 flags (0x40 usual).
- A MIDI region created by the SMF import stores its length at e+60 as ticks shifted left by 8 bits (0xf0000 for 1 bar, 0x2d0000 for 3 bars).
- Not decoded: the pitch-bend scale, sends and the other strip parameters in 0x50 (ids 0x19/0x1a/0x38..0x4a/0xc3/0xc4 seen in the corpus), Smart Controls, region gain, Smart Tempo.

STRIP LANES (head 0x50) - decoded by creating each lane in Logic 12.2 (Creator Studio) and reading the saved ProjectData
- id (u16 at +12) -> lane: 0x03 Solo, 0x07 Volume, 0x09 Mute, 0x0a Pan, 0x1c + n Send n level (n = 0..7, tested n = 0, 1), 0x38 Instrument Bypass, 0x39 + n bypass of effect insert n + 1 (tested n = 0), 0x48 + n Send n Mute (tested n = 0, 1).
  The corpus ids fit: 0x38/0x39/0x3a/0x3d are bypass lanes and 0x4a is Send Mute 3 (0/1 values). 0x19, 0x1a, 0x101, 0x200, 0xc3, 0xc4 were not produced by any lane an audio or instrument strip offers; they probably belong to aux/output/VCA strips (not tested).
- Relative lanes ("+/- Volume", "+/- Pan", "+/- Send n") use the SAME id with bit 7 of byte 1 set (50 80 ..) and value 64 = no change. Absolute lanes have byte 1 = 0. The importer must not read relative events as absolute.
- On/off lanes (solo, mute, bypass, send mute) store 0.0 / 1.0 (0 and 1 in the 8.24 value).
- The lane popup of an audio strip offers exactly: Volume (absolute, +/-), Pan (absolute, +/-), Solo, Mute, Send n (absolute, +/-), Send Mute n. An instrument strip adds Instrument Bypass, Insert n Bypass, the plug-in's parameters and the MIDI lanes (MIDI Channel, MIDI Volume, MIDI Pan, Modulation, Expression, Sustain, MIDI Control 0-63 / 64-127, Pitch Bend, Aftertouch, Program Change).
- Plug-in lanes: head 0x50 + insert number (instrument = 1, first effect = 2 ...), id = the plug-in's own parameter id, value 8.24 on 0..127.
  Parameter ids of Logic's own plug-ins (src/LogicPluginParams.h, 128 plug-ins, 3687 ids): Logic ships "Contents/Resources/Plug-In Settings/<plug-in>/CSParameterOrder*.plist" per plug-in, entries "<id> <name>". Every Compressor lane created in Logic matched that list (Threshold 0 ... Mix 24, plus Input Gain 26 and Output Gain 27 which the list omits), and so did Channel EQ (Peak 1 Gain 10, High Cut Frequency 29) and ChromaVerb (Attack 7).
  For plug-ins without such a list the lanes were created one at a time in Logic 12.2 (menu order -> id): ChromaGlow (11), Clip Distortion (10), DeEsser 2 (7), Expander (9), Beat Breaker (3: Bypass Below 103, Mix 100, Pattern 1), Remix FX (45: ids 49..59, 2000..2027, 2999..3008), Classic Wah (Pedal Position 1), Level Meter (Mode 0, Target Level 1), Gain (Gain 4, Phase Invert 5). Ids are the plug-in's own and are not unique across plug-ins.
  Not mapped: MIDI FX (Modifier, Modulator, Note Repeater, Randomizer, Scripter, Transposer, Velocity Processor), Loopback, Playback, the three Surround plug-ins (need a surround track), the Compressor "Side Chain Filter" submenu. Third-party plug-ins use their own ids.
  The value of a plug-in lane is the parameter's position on 0..127 (8.24 fixed point); the scaling to real units differs per parameter and was only checked for Compressor Attack (15 ms = 30.0).
- Prior art checked (jonkubis/LogicProFormatWriter PROJECTDATA_FORMAT.md, geoffmyers/logicx-analyzer): both decode the 0x50-0x57 events only structurally and state that the lane-code -> meaning map is not built.

PLUG-IN STATE OF LOGIC'S OWN EFFECTS (decoded; what settings the importer now carries)
- Inside each insert record, after the plug-in name, there is a block "GAMETSPP": 8 bytes tag, u32 byte length, 4 bytes, then little-endian float32 values IN REAL UNITS, one per parameter id (the ids of the automation lanes and of Logic's CSParameterOrder lists): value(id) = float at tag + 16 + 4 * id.
- Compressor: id 0 threshold dB, 1 ratio, 2 attack ms, 3 release ms, 4 make-up dB, 5 knee (0..1), 24 mix %, defaults -20 / 2.1 / 15 / 51 / 0 / 0.7 / 100. Checked by dragging the Compressor knobs in Logic 12.2 (the block followed every knob) and on 475 Compressor instances in 941 real project files: every threshold, ratio, attack, release and mix was inside its range.
- Channel EQ (32+1 floats): band on/off at 0, 4, 8, 12, 16, 20, 24, 28 (0 or 1), then freq / gain / Q (low cut: freq at 1, slope at 2, Q at 3; low shelf 5/6/7; peaks 9/10/11, 13/14/15, 17/18/19, 21/22/23; high shelf 25/26/27; high cut 29 freq, 30 slope, 31 Q), 32 master gain. Slopes are small numbers (2, 3, 4) that look like an enumeration and are not decoded. Checked on 171 real Channel EQ instances (all values in range).
- The importer (ImportLogic.h, logicBlockState) turns these into the settings of this app's Compressor and EQ (same parameter ids and units); other Apple effects still come across with default settings. The same block layout very likely holds for the other Logic plug-ins (the Instrument Bypass / lane ids are the same ids), but only these two were verified.
- Automation lane values are the parameter's position 0..127, NOT real units, and the position-to-value curve differs per parameter. Measured pairs (real units -> lane position): Mix 98.5 % -> 125.1 and 77.5 % -> 98.4 (linear, position = 1.27 * %); Channel EQ gain +2.2 dB -> 69.32 and 0 dB -> 63.5 (linear over +-24 dB); Compressor ratio 2.1 -> 18, 1.8 -> 15; attack 15 ms -> 30, 16 ms -> 32; threshold -20 dB -> 60 (all three non-linear, curves not yet known). Because the curves are known for only a few parameters, plug-in lanes are still read and counted but not applied.

APPLE EFFECT SETTINGS CARRIED BY THE IMPORTER (logicBlockState in ImportLogic.h)
- Same "GAMETSPP" block for every Logic effect checked: floats in real units from +16, one per id; only the first (size - 8) / 4 floats are parameters, anything after that is other data and must not be read (the Limiter's block has 7 meaningful floats, followed by garbage that looks like floats).
- Looked at 34 plug-in types in 458 saved project files (value ranges per id compared with Logic's own parameter names, and with this app's effects, whose ranges follow Logic's). Read and applied (Logic id -> this app's parameter):
  Compressor 0 threshold, 1 ratio, 2 attack, 3 release, 4 make-up, 24 mix. Channel EQ: see above (bands, freq, gain, Q, cuts).
  Limiter 0 gain, 1 lookahead, 3 release, 4 output level -> ceiling, 6 inter-sample peak -> true peak.   Noise Gate 0 threshold, 1 hysteresis, 2 reduction, 3 attack, 4 hold, 5 release, 6 key high cut, 7 key low cut, 8 lookahead.
  Expander 0 threshold, 1 ratio, 2 attack, 3 release, 4 gain, 7 auto gain.   Chorus 0 mix, 1 intensity, 2 rate.   Flanger 0 mix, 1 intensity, 2 rate, 3 feedback.   Tremolo 0 depth, 2 symmetry, 3 smoothing, 6 offset.
  Bitcrusher 0 drive, 1 clip level, 3 resolution, 4 downsampling, 5 mix.   Gain 2 balance, 4 gain, 5 invert phase.   Exciter 0 frequency.   DeEsser 2 0 max reduction, 1 threshold, 3 detector frequency.
  ChromaVerb 0 dry, 1 wet, 3 predelay, 5 decay time, 7 attack, 8 size, 9 density, 10 distance, 15 freeze.
- Left at the default on purpose (meaning or unit not the same as this app's, or too few samples): Tape Delay (Logic has coarse/fine delay and a note index), Enveloper, SubBass, Overdrive and Phaser (1-2 samples each), ChromaVerb room type and damping, Compressor knee (Logic 0..1), all enumerations (Channel EQ slopes, Tremolo rate when synced, Bitcrusher clip mode), and every effect with no sample in the 458 files (Space Designer, Delay Designer, Echo, Stereo Delay, ...).
- Developer tool: `Overdub Studio --dump-effects` writes every built-in effect with its parameter ids, ranges and defaults to /tmp/overdub-effects.txt (used to line these tables up).
