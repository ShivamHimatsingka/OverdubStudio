# Moving the interface to SwiftUI

Decision: everything the person sees and touches is SwiftUI; everything that makes sound or holds the project stays C++ (the engine, the DSP and effects, the plug-in hosting, the project model, the importers and exporters). JUCE stays for audio I/O, plug-in hosting and, for now, the parts of the interface that have not been ported.

## How the two sides talk
- Swift code is in `src/swiftui/` and is built by CMake into `libOverdubUI.a` with `swiftc`; Objective-C++ glue is in `src/MacWindow.mm`; the C++ hosts (`SwiftDialog`, `OdAlert`, the control bar and toolbar hosts in `TracksUI.h`) put the SwiftUI views into JUCE windows with `juce::NSViewComponent`.
- C++ to Swift: a JSON description of what to show (for a dialog) or the current state (for the control bar and toolbar, about 30 times a second, only when it changed).
- Swift to C++: numeric action ids (control bar, toolbar) or named events with a JSON payload (dialogs), delivered on the main thread and mapped to the same handlers the drawn controls used.
- The self-test (`--test`) and `--juce-ui` run the old drawn interface, so the regression suite still covers the model and the engine without depending on SwiftUI.

## Rule used to decide
SwiftUI where it looks better and more polished than drawing by hand: text, forms, lists, pop-ups, buttons, dialogs. Custom drawn (JUCE/CoreGraphics) where the thing is an instrument or a drawing surface: the timeline, ruler, regions, piano roll and other editors, and the mixer's faders, knobs and meters. Track headers stay drawn because each row has to stay aligned with its timeline lane while scrolling and dragging.

## Done (SwiftUI)
Control bar and title strip, tracks toolbar, project chooser, Create New Track sheet, form panels (`FormPanel`), alerts and prompts (`OdAlert`, replacing `juce::AlertWindow` everywhere except the multi-line notes box), the icon tab strip of the Settings window, the Browser (sound library) and the Inspector sections (Quick Help, Region, Track, MIDI FX). The Inspector's JUCE widgets stay as its model: their values go out as JSON and the events set them and call their handlers, so the editing logic is unchanged.

## Still JUCE, in the order worth porting
1. Settings pages and the other floating windows (`FormPane` pages, loop browser, list editors): ordinary controls, same JSON skin approach as the Inspector.
2. The strip's button rows (Setting, inserts, sends, output, automation): ordinary buttons, but they live inside the drawn strip; only worth moving together with the strip.
3. Timeline, ruler, track headers, piano roll, audio editor, flex editor, score: custom drawing; stay drawn (or an embedded CoreGraphics/Metal view inside SwiftUI).
6. Widgets that exist only in JUCE and need a native replacement: `AudioDeviceSelectorComponent` (audio device and MIDI input choice, needs a small C++ bridge to `AudioDeviceManager`), `PluginListComponent` (plug-in list and scan), `FileChooser` (can become `NSOpenPanel`/`NSSavePanel`), and the popup menus (`NativeMenu` already uses `NSMenu`).
7. Remove the JUCE drawn versions once the SwiftUI ones are the only ones used, move the self-test to drive the bridge, and drop `Theme.h`/`MacLook.h` drawing.

## What cannot move
Hosted plug-in windows (third-party AU/VST3 views) are the plug-in's own; they are placed in a native window, not drawn by us.
