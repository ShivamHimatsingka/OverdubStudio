# Overdub Studio UI framework

How this document was made: the installed Logic Pro (version 12.2, bundle "Logic Pro Creator Studio") was inspected read-only with REA (bundle resources, compiled windows and dialogs, configuration windows), and the Logic Pro 13 screenshots supplied by the project owner were measured for the new look. Nothing was copied from the app (no images, icons, code or text assets): only the structure (what windows exist, which components can be switched on and off, how they are grouped) and the proportions seen in the screenshots.

Observed vs. not observed: the main arrangement window, mixer and editors are drawn in code, not in compiled windows, so their layout comes from the screenshots. The app was launched once; it stopped at a modal alert about the audio interface, so no project window was observed at runtime. The structure below is static evidence plus screenshots.

## 1. Framework from the installed app (static)

### Windows and dialogs (159 compiled dialogs, grouped)
- Preferences: General, Audio, MIDI, Display, Recording, Automation, Score, Movie, Advanced, Control Surfaces, My Info.
- Project settings: General, Recording, Audio, MIDI, Metronome, Synchronization, Tuning, Smart Tempo, Score, Movie, Assets, Notes.
- Export and share: Bounce, Bounce in Place, Export Region as Audio File, Export Song to Disk, Share (Music, Media Browser, Voice Memos, Sharing Service), AAF and XML export, Consolidate Project, Optimize Files.
- Editing tools and dialogs: Strip Silence, Normalize Gain, Time and Pitch Machine, Transform, Transformer, Repeat Objects, Change Length, Copy MIDI Events, Overlapping Notes, Tempo Operations, Tempo Interpreter, Detect Tempo, Drum Replace, Convert Regions to Sampler Track.
- Navigation: Go to Position, Go to Marker, Set Locator, Rename (project, comp, screenset), Copy Screenset, Undo History, Key Commands, Media Browser, Loop Author, Track Stack and Marker dialogs.
- Customisation windows (the important ones for the framework, see below): Transport Customization, Track Header Config, Global Track Config, Channel Strip Config, Action Bar Customization.

### Control bar: what can be shown (Transport Customization)
Left to right in the app: Browsers, Apple Loops, Note Pad, List Editors, Tuner, Performance Meter (CPU/HD), MIDI Activity, then transport (Rewind, Fast Forward, Stop, Play, Record, Pause, Cycle, Skip Cycle, Play from Selection, Play from Right Locator), Count In, Metronome Click, Flashback Capture, Solo, Move Locators by Cycle Length, set locators numerically or by the playhead, and the display: position, tempo with Keep Tempo, signature and key, with alternative readouts (Left/Length, Left/Right, Master Volume or Output Meter, Sync, Free Tempo Recording).

### Track header: what can be shown (Track Header Config)
Colour bars, track numbers, track icons, on/off, Mute, Solo, Record Enable, Input Monitoring, Freeze, Protect, Groove Track, Track Alternatives, control surface bars, a knob that can be Pan or Send 1 to 8, and a name line with four modes (patch or channel strip setting name, software instrument setting name, channel strip name, type and number).

### Global tracks (Global Track Config)
Arrangement, Marker, Movie, Tempo, Beat Mapping, Signature, Chord, Transposition.

### Channel strip components (Channel Strip Config, shared by mixer and inspector)
From the top: type and number label, setting menu, gain reduction meter, EQ thumbnail, MIDI effects, input or instrument, audio effects, sends, output, group, automation, track icon, pan knob, level readouts, fader and meter, record/monitor, mute/solo, track colour, track stack, track name, track number, notes. Instrument strips add instrument name, program, bank and five assign slots.

### Action bar (Action Bar Customization)
Bounce, Move to Track, Export, Move to Playhead, Import Audio, Nudge Value, Groups, Lock SMPTE, Repeat Section, Automation Quick Access, Cut/Insert Section, Learn, Articulation, Insert Silence, Track Zoom, Crossfade, Note Repeat, Shuffle, Spot Erase, Previous/Next Marker, Split by Playhead or Locators, Set Locators, Zoom, Crop, Colours, Stretch to Locators, Hide, Remove Silence, Snap Mode, Join, Drag Mode, Bounce Regions.

## 2. Look from the Logic Pro 13 screenshots

Colour and material
- Ultra-dark window: near-black canvas (about #0e0e10), panels one step lighter, hairlines darker than the panels (not lighter).
- Glass capsules: rounded groups with a vertical gradient (lighter at the top), a bright 1 px inner top edge and a faint outer border; selected buttons are lighter filled circles or pills.
- Accents: blue for selection and toggles (Snap, grid/list), green Play, red Record, yellow Cycle, purple count-in and metronome, magenta chord lane, bright flat track colours for regions.

Layout (top to bottom)
1. Title bar with traffic lights and the project name.
2. Control bar, about 70 pt: left capsule groups (library, smart controls, help, bounce) and (edit tools, flex, mixer); centre capsule transport (stop, green play, record, cycle), LCD with big position, tempo and signature/key, purple count-in and metronome capsule; right capsule (list editors, notepad, share).
3. Toolbar: back arrow, Edit / Functions / View menus in one capsule, grid and list toggle, tool pickers, then Snap with blue toggle and "Smart", Drag "No Overlap", zoom sliders.
4. Left column: inspector (rows "Region:" and "Track:" with right chevrons, then two channel strips) or library; track list with "+" and duplicate buttons.
5. Track rows about 116 pt at the reference scale: 20 pt colour strip with number, large icon, name, M S R, green volume slider, grey pan knob.
6. Timeline: ruler with bar numbers, global tracks (Chord, Arrangement) with "+" at the right, bright regions with the name in a header band.
7. Lower area: editors with the same toolbar style; floating windows and dialogs are rounded (about 18 pt) dark glass panels with a blue capsule default button.

## 3. Mapping to Overdub Studio

| Element | Overdub status |
| --- | --- |
| Control bar capsules, LCD, transport, count-in, metronome | Present (capsule layout). Library, Browsers, Note Pad, Tuner, Flashback and Apple Loops have no counterpart and are not shown. |
| Track header: colour bar, number, icon, name, M S R I, volume, pan knob | Present. Freeze, Protect, Groove Track, Track Alternatives, control surface bars: not in this app. |
| Global tracks | Marker, Tempo, Signature, Chord present; Arrangement, Movie, Beat Mapping, Transposition: not in this app. |
| Channel strip | EQ, MIDI FX, input, effects, sends, output, automation, icon, pan, levels, fader, R/I, M/S, name, number: present. Group and track stacks: not in this app. |
| Mixer bar | Edit, Options, View menus, Single/Tracks/All, kind filters present. Sends on Faders: not in this app. |
| Inspector | Collapsible Region, Track and MIDI FX rows with two strips: present. |
| Dialogs | New track, project chooser, bounce, settings, key commands: present with the dark glass style. |

## 4. Rules for the central design system
- One palette and one material (`Theme.h`): `Theme::drawGlass` draws every capsule, group and segment; controls never draw their own gradients.
- Colours come from `Theme::` tokens, not per-file literals.
- Icons are vector glyphs from `IconButton` and `paintKindIcon`.
- Components do not invent controls: an element appears only if the app has the function behind it.

## 5. Measured geometry of the running Logic Pro 12.2 (points, window 1710 x 1073)
Taken from the live accessibility tree of the installed app (`ref/logic-ax.txt`) and a window capture (`ref/logic-main.png`). Only positions and sizes were recorded; no artwork was extracted.
- Title strip 24 pt (document name centred, window buttons at the left); control bar 58 pt (buttons 33-37 x 30, display 550 x 48 centred); panels start 5 pt below the bar.
- Library 226 wide, Inspector 235 wide, 2 pt gaps, Tracks and Mixer to the right (1245 wide), 2 pt between them.
- Tracks and Mixer toolbars 37 pt; controls 23 pt high; menu group Edit / Functions / View 225 wide; track header 325 wide.
- Inspector rows: Region and Track rows 38 pt, parameter rows 20 pt (label column 118, value column 117); two channel strips 118 wide each, anchored to the bottom.
- Channel strip (narrow 67, wide 118): Setting 18, gain reduction 9, EQ 29, MIDI FX 18, input 18, effect slots 18 at a 26 pt pitch, sends 18, output 18, group 18, automation 18, pan 37, levels 18, fader 20 x 180 with a 22 x 46 cap, mute/solo 28-33 x 18, name 24.

## 6. Status (carbon-copy pass)
Implemented from these numbers: title strip, control bar geometry and two-row display, panel order and widths, toolbar with Edit/Functions/View menu capsule, legend row buttons, mixer bar and strip layout (narrow and wide), inspector rows and bottom-anchored strips, Library header, glass lower tab bar.
Not done or different: Logic's own artwork (icons, knobs, textures) is not reproduced; the app draws its own vector versions. Elements with no function behind them (Group, VCA, Live Loops, Flex, Catch Playhead, Drag mode, Sends on Faders, Smart Controls window, Browsers, Note Pads, Loop Browser, Tuner) are not shown.

## 7. How the interface is rendered (investigation) and what it changed
- Rendering: every pane is a JUCE component painted in code on the Mac's CoreGraphics renderer, so Retina scaling and text rasterisation are native; there are about 40 hand-written `paint` implementations and one shared look (`OverdubLook`, 23 overrides). Stock JUCE widgets (combo boxes, sliders, buttons, tabs, table headers, popup menus, alert windows, plug-in list) all go through that look.
- Native integration: the menu bar is a real macOS menu bar (`setMacMainMenu`) and file dialogs are native. Pop-up menus are drawn by JUCE, not NSMenu. The title bar is native but transparent; full screen used to be a borderless kiosk window.
- Root cause of the "old application" look: JUCE's default sans-serif on macOS is Lucida Grande, a font Apple retired. Every label, including stock widgets, was drawn in it. The interface now uses San Francisco (`.AppleSystemUIFont`, semibold for bold, `.AppleSystemUIFontMonospaced` for digits), and the default typeface of all stock widgets is set to it too. Sizes are lifted (below 11 pt gets +1.5, others +7 %).
- Layout: fixed point metrics (set from the measured Logic window) rather than a responsive grid. Retina scaling is correct; proportions only change when the window is resized, and the minimum width is 1280.
- Changed in the correction pass: San Francisco type, clearer tonal steps (canvas, panel, toolbar, raised controls), a redesigned project chooser, glass combo boxes and toolbar buttons, larger track-header controls with the shared knob, a richer piano roll (taller rows, real key shapes, gradient notes), native full screen, and the document title with the edited dot in the real window.

## 8. Logic Pro 13.0 pass (measured on the installed Logic Pro 13.0, window 1710 x 1073; AX tree in `ref/logic13-ax.txt`, capture `ref/logic13-main2.png`)
- Palette (sampled): control bar and title strip #26292d, toolbars and strips #262626, inspector #1c1c1c, track list header #2a2a2a, arrange rows #1b1a1b, canvas and ruler #141414, display #101010 with pale-blue digits, count-in and metronome purple #7230b5, Snap toggle blue #0665af, automation "Read" green #2db650. Now in `Theme.h` (bg, panel, panel2, raised, line, barBg, barInk, lcd).
- Control bar is 44 pt high under a 32 pt title strip (12.2: 58 and 24). Left capsules: 4 buttons (browser, inspector, help, import) and 3 (smart controls, mixer, editors), 41-45 pt per button; transport capsule (stop, play, record, capture, replace, cycle) ends just before the display; right of the display a 3-button capsule (clear, tuner, solo) and a purple pill with count-in and metronome; far right 3 buttons (lists, notepad, browser). Capsules are full pills.
- The display shrank from 549 x 48 (two rows, six columns) to 264 x 48: big BAR and BEAT digits with small labels underneath, a TEMPO column ("140", "KEEP", "TEMPO"), a signature and key column ("4/4", "Cmaj") and a chevron for the display mode. Implemented in `ControlBar::resized/paint`.
- Toolbar 40 pt (12.2: 37); Tracks header 325 wide, track row 65 high; inspector 235 wide; channel strip 118 wide with 22 pt rows (setting, EQ, input, effects, sends, output, group, automation), 20 x 180 fader; the master strip has a "mastering assistant" button (not in this app).
- New in 13 that this app does not have: Pattern tracks in the New Track dialog (Software Instrument / External MIDI), the Mastering Assistant button, Quick Start in the project chooser.
- Not done in this pass: strip row heights (22 pt) and toolbar height (40 pt) are still the 12.2 values; the window title is centred rather than left-aligned next to the document icon.

## 9. Second Logic Pro 13.0 pass (same sample project open in Logic 13 and in Overdub Studio, `--openproject <file> [--pane N]`)
Done and compared side by side:
- Track header (65 pt row): number column 26 pt with a 1 pt divider, icon 30 x 24 at +37, name at +77, M|S at +78 and R|I at +125 (20 x 18 each, joined flat capsule #373737 with a #505051 divider), volume pill #191819 20 pt high from +171, pan knob 24 pt at the right edge; row #262626, row bottom line #404040, top line #191919.
- Regions: flat colour, 5 pt corners, one darker outline, white 13 pt name, no header band; colours sampled from Logic (purple #513fa6, green #4ca143, blue #446ea6). Ruler #131414 with a gold (#958128) cycle band.
- Channel strip: flat #373737 buttons, #1e1e1e empty slots, flat translucent fader cap with one white line, 72 pt wide button column in the 118 pt inspector strip, name as plain text in the inspector and a solid track-colour block in the mixer window; narrow mixer strips are 72 pt wide. Mixer kind filters are blue when on.
- Control bar: transport without a capsule, gold cycle button, subtler pill borders, left-aligned title; toolbar shows "Snap:" and "Drag:" labels outside the pop-ups.
- Project chooser and all dialogs that use MacUI/MacLook (new track, settings): dark window #292d30, sidebar #1e2123, controls #393d40, accent #3478f6 (they were the pale Logic 12 look).
Not done:
- Plug-in windows: Logic draws its own plug-ins on photographic artwork (brushed metal knobs, VU meters). Only the generic header (power, preset menu, Compare/Copy/Paste, undo/redo, side chain, view, link) is reproducible without copying Apple's artwork; not changed.
- Snap power toggle and the "Smart" and "No Overlap" values, the Browser panel, Sends on Faders, Input/Output/MIDI mixer filters (no function behind them in this app), the wide custom display mode, track-icon artwork.
