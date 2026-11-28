# Moving the interface to SwiftUI

Decision: everything the person sees and touches is SwiftUI; everything that makes sound or holds the project stays C++ (the engine, the DSP and effects, the plug-in hosting, the project model, the importers and exporters). JUCE stays for audio I/O, plug-in hosting and, for now, the parts of the interface that have not been ported.

## How the two sides talk
- Swift code is in `src/swiftui/` and is built by CMake into `libOverdubUI.a` with `swiftc`; Objective-C++ glue is in `src/MacWindow.mm`; the C++ hosts (`SwiftDialog`, `OdAlert`, the control bar and toolbar hosts in `TracksUI.h`) put the SwiftUI views into JUCE windows with `juce::NSViewComponent`.
- C++ to Swift: a JSON description of what to show (for a dialog) or the current state (for the control bar and toolbar, about 30 times a second, only when it changed).
- Swift to C++: numeric action ids (control bar, toolbar) or named events with a JSON payload (dialogs), delivered on the main thread and mapped to the same handlers the drawn controls used.
- The self-test (`--test`) and `--juce-ui` run the old drawn interface, so the regression suite still covers the model and the engine without depending on SwiftUI.

## Done (SwiftUI)
Control bar and title strip, tracks toolbar, project chooser, Create New Track sheet, form panels (`FormPanel`), alerts and prompts (`OdAlert`, replacing `juce::AlertWindow` everywhere except the multi-line notes box), the icon tab strip of the Settings window.

## Still JUCE, in the order worth porting
1. Inspector (Region / Track / MIDI FX rows, Quick Help) and the channel strip: ordinary controls, the next easiest.
2. Mixer window (strips, faders, meters): SwiftUI views with drag gestures; meters need a timer-driven state feed.
3. Track headers and the Library/Browser list.
4. Settings pages and the other floating windows (`FormPane` pages, loop browser, list editors, step sequencer, score): ordinary controls.
5. Timeline, ruler, piano roll, audio editor, flex editor, score: custom drawing; port with `Canvas` plus hit testing, or keep a Metal/CoreGraphics view embedded in SwiftUI (`NSViewRepresentable`) because these are drawing surfaces, not controls.
6. Widgets that exist only in JUCE and need a native replacement: `AudioDeviceSelectorComponent` (audio device and MIDI input choice, needs a small C++ bridge to `AudioDeviceManager`), `PluginListComponent` (plug-in list and scan), `FileChooser` (can become `NSOpenPanel`/`NSSavePanel`), and the popup menus (`NativeMenu` already uses `NSMenu`).
7. Remove the JUCE drawn versions once the SwiftUI ones are the only ones used, move the self-test to drive the bridge, and drop `Theme.h`/`MacLook.h` drawing.

## What cannot move
Hosted plug-in windows (third-party AU/VST3 views) are the plug-in's own; they are placed in a native window, not drawn by us.
