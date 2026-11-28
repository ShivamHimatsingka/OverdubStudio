// Dialogs of Overdub Studio in SwiftUI: the project chooser, the Create New Track sheet, form panels (settings and the like) and alerts.
// Each dialog is described to Swift as JSON (the choices it shows) and reports back through onEvent(name, json).
import SwiftUI
import AppKit

// MARK: shared look (the dark dialog look of Logic Pro 13.0)

extension Color {
    static let dlgWindow = Color(red: 0x29 / 255, green: 0x2d / 255, blue: 0x30 / 255)
    static let dlgSide = Color(red: 0x1e / 255, green: 0x21 / 255, blue: 0x23 / 255)
    static let dlgControl = Color(red: 0x39 / 255, green: 0x3d / 255, blue: 0x40 / 255)
    static let dlgField = Color(red: 0x1f / 255, green: 0x22 / 255, blue: 0x24 / 255)
    static let dlgLine = Color(red: 0x3e / 255, green: 0x42 / 255, blue: 0x44 / 255)
    static let dlgDim = Color(red: 0xa4 / 255, green: 0xa8 / 255, blue: 0xac / 255)
    static let dlgAccent = Color(red: 0x34 / 255, green: 0x78 / 255, blue: 0xf6 / 255)
    static let dlgTile = Color(red: 0x87 / 255, green: 0x8a / 255, blue: 0x8d / 255)
}

final class DialogModel: ObservableObject {
    @Published var cfg: [String: Any] = [:]
    @Published var tempo: Double = 120
    var onEvent: ((String, String) -> Void)?
    func send(_ name: String, _ payload: [String: Any] = [:]) {
        let data = (try? JSONSerialization.data(withJSONObject: payload)) ?? Data("{}".utf8)
        onEvent?(name, String(data: data, encoding: .utf8) ?? "{}")
    }
    func strings(_ k: String) -> [String] { (cfg[k] as? [String]) ?? [] }
    func str(_ k: String) -> String { (cfg[k] as? String) ?? "" }
    func int(_ k: String) -> Int { (cfg[k] as? Int) ?? 0 }
}

struct DlgButton: View {
    let title: String
    var primary = false
    var enabled = true
    var width: CGFloat? = nil
    let action: () -> Void
    var body: some View {
        Button(action: action) {
            Text(title).font(.system(size: 14)).foregroundColor(enabled ? .white : Color.white.opacity(0.4))
                .padding(.horizontal, 14).frame(width: width, height: 28)
                .background(RoundedRectangle(cornerRadius: 6).fill(primary ? Color.dlgAccent : Color.dlgControl))
        }.buttonStyle(PlainButtonStyle()).disabled(!enabled).accessibilityLabel(Text(title))
    }
}

struct DlgCheck: View {
    let title: String
    @Binding var on: Bool
    var body: some View {
        Button(action: { on.toggle() }) {
            HStack(spacing: 8) {
                ZStack {
                    RoundedRectangle(cornerRadius: 4).fill(on ? Color.dlgAccent : Color.dlgControl).frame(width: 16, height: 16)
                    if on { Image(systemName: "checkmark").font(.system(size: 10, weight: .bold)).foregroundColor(.white) }
                }
                Text(title).font(.system(size: 14)).foregroundColor(.white)
            }
        }.buttonStyle(PlainButtonStyle())
    }
}

/// A pop-up drawn as a flat field with a blue stepper, opening a real menu.
struct DlgPopup: View {
    let items: [String]
    @Binding var selection: Int
    var width: CGFloat = 130
    var body: some View {
        PopupButton(items: items, checked: selection, onPick: { selection = $0 }) {
            HStack(spacing: 0) {
                Text(items.indices.contains(selection) ? items[selection] : "").font(.system(size: 14)).foregroundColor(.white).lineLimit(1).padding(.leading, 9)
                Spacer(minLength: 0)
                Image(systemName: "chevron.up.chevron.down").font(.system(size: 9, weight: .bold)).foregroundColor(.white)
                    .frame(width: 17, height: 20).background(RoundedRectangle(cornerRadius: 4).fill(Color.dlgAccent)).padding(.trailing, 3)
            }
            .frame(width: width, height: 26).background(RoundedRectangle(cornerRadius: 6).fill(Color.dlgControl))
        }
    }
}

struct DlgField: View {
    @Binding var text: String
    var width: CGFloat = 80
    var onCommit: () -> Void = {}
    var body: some View {
        TextField("", text: $text, onCommit: onCommit).textFieldStyle(PlainTextFieldStyle()).font(.system(size: 14)).foregroundColor(.white)
            .padding(.horizontal, 8).frame(width: width, height: 26).background(RoundedRectangle(cornerRadius: 5).fill(Color.dlgField))
    }
}

// MARK: Choose a Project

struct ChooserView: View {
    @ObservedObject var m: DialogModel
    @State private var side = 0
    @State private var selected = 0
    @State private var recent = 0
    @State private var key = 0
    @State private var sig = 2
    @State private var grid = true
    @State private var flex = false
    @State private var tempoText = "120"
    @State private var detailsOpen = true
    var names: [String] { m.strings("names") }
    var recents: [[String: Any]] { (m.cfg["recent"] as? [[String: Any]]) ?? [] }

    func tile(_ i: Int) -> some View {
        let sel = i == selected
        return Button(action: { selected = i }) {
            VStack(spacing: 8) {
                ZStack(alignment: .bottomTrailing) {
                    RoundedRectangle(cornerRadius: 9).fill(Color.dlgTile)
                    VStack(alignment: .leading, spacing: 5) {
                        ForEach(0..<(3 + i % 3), id: \.self) { r in
                            RoundedRectangle(cornerRadius: 2.5).fill(Color.white).frame(width: CGFloat(50 + ((i * 7 + r * 13) % 50)), height: 9)
                        }
                    }.frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .center).padding(.leading, 28)
                    Circle().fill(Color(red: 0.42, green: 0.43, blue: 0.45)).frame(width: 28, height: 28)
                        .overlay(Image(systemName: "plus").font(.system(size: 13, weight: .bold)).foregroundColor(.white)).padding(8)
                }
                .frame(width: 146, height: 98)
                .overlay(RoundedRectangle(cornerRadius: 9).stroke(sel ? Color.dlgAccent : Color.clear, lineWidth: 2))
                Text(names[i]).font(.system(size: 14, weight: .semibold)).foregroundColor(.white)
                    .padding(.horizontal, 8).padding(.vertical, 2).background(RoundedRectangle(cornerRadius: 4).fill(sel ? Color.dlgAccent : Color.clear))
            }
        }.buttonStyle(PlainButtonStyle())
    }

    var body: some View {
        HStack(spacing: 0) {
            // sidebar
            VStack(alignment: .leading, spacing: 2) {
                Spacer().frame(height: 12)
                ForEach(0..<5, id: \.self) { i in
                    let titles = ["New Project", "Recent", "Live Loops Grids", "Project Templates", "My Templates"]
                    let syms = ["doc", "clock", "square.grid.3x3", "folder", "folder"]
                    Button(action: { side = i }) {
                        HStack(spacing: 9) {
                            Image(systemName: syms[i]).font(.system(size: 15)).foregroundColor(Color.dlgAccent).frame(width: 22)
                            Text(titles[i]).font(.system(size: 15.5)).foregroundColor(.white)
                            Spacer()
                        }.padding(.horizontal, 9).frame(height: 29)
                        .background(RoundedRectangle(cornerRadius: 7).fill(side == i ? Color(red: 0.21, green: 0.22, blue: 0.23) : Color.clear))
                    }.buttonStyle(PlainButtonStyle()).padding(.horizontal, 11)
                }
                Spacer()
            }.frame(width: 215).background(Color.dlgSide)
            // main
            VStack(spacing: 0) {
                Text("Choose a Project").font(.system(size: 14, weight: .semibold)).foregroundColor(Color.dlgDim).frame(maxWidth: .infinity).frame(height: 28)
                Rectangle().fill(Color.dlgLine).frame(height: 1)
                if side == 1 {
                    ScrollView {
                        VStack(spacing: 4) {
                            if recents.isEmpty { Text("Projects you save or open will be listed here.").font(.system(size: 15)).foregroundColor(.dlgDim).padding(.top, 40) }
                            ForEach(0..<recents.count, id: \.self) { i in
                                let r = recents[i]
                                HStack {
                                    VStack(alignment: .leading, spacing: 2) {
                                        Text((r["name"] as? String) ?? "").font(.system(size: 15, weight: .semibold)).foregroundColor(.white)
                                        Text((r["dir"] as? String) ?? "").font(.system(size: 12.5)).foregroundColor(i == recent ? Color.white.opacity(0.85) : .dlgDim).lineLimit(1)
                                    }
                                    Spacer()
                                    Text((r["date"] as? String) ?? "").font(.system(size: 12.5)).foregroundColor(i == recent ? Color.white.opacity(0.85) : .dlgDim)
                                }.padding(.horizontal, 16).frame(height: 54)
                                .background(RoundedRectangle(cornerRadius: 8).fill(i == recent ? Color.dlgAccent : (i % 2 == 0 ? Color(red: 0.18, green: 0.2, blue: 0.21) : Color.clear)))
                                .contentShape(Rectangle())
                                .onTapGesture(count: 2) { m.send("open", ["index": i]) }
                                .onTapGesture { recent = i }
                            }
                        }.padding(20)
                    }
                } else {
                    ScrollView {
                        LazyVGrid(columns: Array(repeating: GridItem(.fixed(150), spacing: 36), count: 4), spacing: 24) {
                            ForEach(0..<names.count, id: \.self) { i in tile(i) }
                        }.padding(.top, 14).padding(.horizontal, 36)
                    }
                    Rectangle().fill(Color.dlgLine).frame(height: 1)
                    VStack(alignment: .leading, spacing: 0) {
                        HStack {
                            Button(action: { detailsOpen.toggle() }) { Image(systemName: detailsOpen ? "chevron.down" : "chevron.right").foregroundColor(.dlgDim).frame(width: 30) }.buttonStyle(PlainButtonStyle())
                            Text("Details").font(.system(size: 15.5)).foregroundColor(.white)
                            Spacer()
                            Text(m.strings("blurbs").indices.contains(selected) ? m.strings("blurbs")[selected] : "").font(.system(size: 14)).foregroundColor(.dlgDim).padding(.trailing, 20)
                        }.frame(height: 38)
                        Rectangle().fill(Color.dlgLine).frame(height: 1)
                        if detailsOpen {
                            VStack(alignment: .leading, spacing: 11) {
                                HStack(spacing: 28) { Spacer().frame(width: 0); DlgCheck(title: "Use musical grid", on: $grid); DlgCheck(title: "Use Flex Time", on: $flex) }.padding(.leading, 212)
                                row("Tempo:") { HStack(spacing: 12) { DlgField(text: $tempoText, width: 82); DlgButton(title: "Tap Tempo", width: 104) { m.send("tap") } } }
                                row("Key Signature:") { DlgPopup(items: m.strings("keys"), selection: $key, width: 110) }
                                row("Time Signature:") { DlgPopup(items: m.strings("sigs"), selection: $sig, width: 90) }
                                row("Output Device:") { Text("(" + m.str("device") + ")").font(.system(size: 14.5)).foregroundColor(.white) }
                                row("Sample Rate:") { Text(m.str("rate") + " kHz").font(.system(size: 14.5)).foregroundColor(.white) }
                            }.padding(.vertical, 14)
                        }
                    }
                }
                Rectangle().fill(Color.dlgLine).frame(height: 1)
                HStack {
                    DlgButton(title: "Open an existing project...") { m.send("browse") }
                    Spacer()
                    DlgButton(title: "Cancel", width: 80) { m.send("cancel") }
                    DlgButton(title: "Choose", primary: true, width: 82) { choose() }
                }.padding(.horizontal, 18).frame(height: 54)
            }.background(Color.dlgWindow)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity).background(Color.dlgWindow)
        .onChange(of: m.tempo) { _ in tempoText = String(Int(m.tempo.rounded())) }
        .onAppear { sig = 2; tempoText = String(Int(m.tempo.rounded())) }
    }

    func row<C: View>(_ label: String, @ViewBuilder _ c: () -> C) -> some View {
        HStack(spacing: 12) { Text(label).font(.system(size: 15)).foregroundColor(.white).frame(width: 190, alignment: .trailing); c(); Spacer() }
    }

    func choose() {
        if side == 1 { m.send("open", ["index": recent]); return }
        m.send("choose", ["template": selected, "tempo": Double(tempoText) ?? m.tempo, "key": key, "sig": sig, "grid": grid, "flex": flex])
    }
}

// MARK: Create New Track

struct NewTrackView: View {
    @ObservedObject var m: DialogModel
    @State private var option = 0
    @State private var style = 0
    @State private var input = 0
    @State private var monitor = false
    @State private var library = true
    @State private var count = "1"
    static let titles = ["MIDI", "Pattern", "Session Player", "Audio", "Bus"]
    static let colors: [Color] = [Color(red: 0.17, green: 0.63, blue: 0.27), Color(red: 0.36, green: 0.31, blue: 0.82), Color(red: 0.69, green: 0.57, blue: 0.16), Color(red: 0.10, green: 0.44, blue: 0.84), Color(red: 0.48, green: 0.36, blue: 0.84)]
    static let symbols = ["music.note", "square.grid.3x3.fill", "pianokeys", "waveform", "arrow.triangle.merge"]
    static let optionNames = ["Software Instrument", "Drum Kit", "Drummer", "Bass Player", "Keyboard Player", "Mic or Line", "Effects Bus", "Software Instrument"]
    static let table: [[Int]] = [[0, 1], [7], [2, 3, 4], [5], [6]]
    static let blurbs = [
        "A track you play from a MIDI keyboard or the computer keyboard. It starts with the built-in sound module; pick another sound in the Library or load a plug-in instrument in the mixer.",
        "A software instrument track set up with the built-in drum kit.",
        "A drummer that plays by itself. Choose a style, then shape the part with intensity and fills.",
        "A bass player that follows the chord track.",
        "A keyboard player that follows the chord track, with separate choices for the left and right hand.",
        "A track for recording a microphone, guitar or line input, or for audio files you drag in.",
        "A bus collects sound sent from other tracks, for shared effects such as reverb, or for mixing a group of tracks together.",
        "A drum track programmed in the step sequencer: switch steps on and off in rows of drum sounds and the pattern loops."]
    func group(_ o: Int) -> Int { NewTrackView.table.firstIndex { $0.contains(o) } ?? 0 }
    var styles: [String] { option == 2 ? m.strings("drumStyles") : option == 3 ? m.strings("bassStyles") : m.strings("keyStyles") }

    var body: some View {
        VStack(spacing: 0) {
            Text("Create New Track").font(.system(size: 15, weight: .semibold)).foregroundColor(.white).frame(height: 40)
            HStack(spacing: 10) {
                ForEach(0..<5, id: \.self) { t in
                    let sel = group(option) == t
                    VStack(spacing: 8) {
                        Circle().fill(NewTrackView.colors[t]).frame(width: 56, height: 56).overlay(Image(systemName: NewTrackView.symbols[t]).font(.system(size: 22)).foregroundColor(.white))
                        Text(NewTrackView.titles[t]).font(.system(size: 17.5, weight: .semibold)).foregroundColor(.white)
                        ForEach(NewTrackView.table[t], id: \.self) { o in
                            Button(action: { option = o; style = 0 }) {
                                Text(NewTrackView.optionNames[o]).font(.system(size: 14.5)).foregroundColor(.white).frame(maxWidth: .infinity).frame(height: 28)
                                    .background(RoundedRectangle(cornerRadius: 4).fill(o == option ? NewTrackView.colors[t] : Color.dlgControl))
                            }.buttonStyle(PlainButtonStyle())
                        }
                        Spacer(minLength: 0)
                    }
                    .padding(16).frame(height: 228)
                    .background(RoundedRectangle(cornerRadius: 11).fill(Color(red: 0.17, green: 0.19, blue: 0.2)))
                    .overlay(RoundedRectangle(cornerRadius: 11).stroke(sel ? NewTrackView.colors[t] : Color.dlgLine, lineWidth: sel ? 2 : 1))
                    .contentShape(Rectangle()).onTapGesture { if group(option) != t { option = NewTrackView.table[t][0]; style = 0 } }
                }
            }.padding(.horizontal, 20).padding(.top, 6)
            Spacer(minLength: 14)
            VStack(alignment: .leading, spacing: 0) {
                HStack { Image(systemName: "chevron.down").foregroundColor(.dlgDim).frame(width: 30); Text("Details").font(.system(size: 14)).foregroundColor(.white); Spacer() }.frame(height: 30)
                HStack(alignment: .top, spacing: 30) {
                    VStack(alignment: .leading, spacing: 10) {
                        if option >= 2 && option <= 4 { Text("Style:").font(.system(size: 13.5)).foregroundColor(.white); DlgPopup(items: styles, selection: $style, width: 300) }
                        if option == 5 { Text("Input:").font(.system(size: 13.5)).foregroundColor(.white); DlgPopup(items: m.strings("inputs"), selection: $input, width: 300) }
                        if option == 5 { DlgCheck(title: "Input Monitoring", on: $monitor) }
                        if option == 0 || option == 1 { DlgCheck(title: "Open Library", on: $library) }
                    }.frame(width: 440, alignment: .leading)
                    Text(NewTrackView.blurbs[option]).font(.system(size: 13)).foregroundColor(.dlgDim).frame(maxWidth: 400, alignment: .leading)
                    Spacer()
                }.padding(22).frame(height: 190, alignment: .top).background(Color.dlgField)
            }
            HStack {
                Spacer()
                Text("Number of tracks to create:").font(.system(size: 14)).foregroundColor(.white)
                DlgField(text: $count, width: 46)
                Spacer().frame(width: 200)
                DlgButton(title: "Cancel", width: 74) { m.send("cancel") }
                DlgButton(title: "Create", primary: true, width: 72) { m.send("create", ["option": option, "count": Int(count) ?? 1, "style": style, "input": input - 1, "monitor": monitor, "library": library]) }
            }.padding(.horizontal, 20).frame(height: 54)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity).background(Color.dlgWindow)
        .onAppear { input = 0 }
    }
}

// MARK: form panels (settings and the like)

struct FormView: View {
    @ObservedObject var m: DialogModel
    @State private var bools: [Int: Bool] = [:]
    @State private var ints: [Int: Int] = [:]
    @State private var texts: [Int: String] = [:]
    var rows: [[String: Any]] { (m.cfg["rows"] as? [[String: Any]]) ?? [] }
    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 8) {
                ForEach(0..<rows.count, id: \.self) { i in
                    let r = rows[i]; let kind = (r["kind"] as? String) ?? "info"; let label = (r["label"] as? String) ?? ""
                    switch kind {
                    case "heading": Text(label).font(.system(size: 13, weight: .semibold)).foregroundColor(.dlgDim).padding(.top, 6)
                    case "info": Text(label).font(.system(size: 13)).foregroundColor(.dlgDim).fixedSize(horizontal: false, vertical: true)
                    case "toggle":
                        DlgCheck(title: label, on: Binding(get: { bools[i] ?? ((r["b"] as? Bool) ?? false) }, set: { bools[i] = $0; m.send("setB", ["i": i, "v": $0]) }))
                    case "choice":
                        HStack(spacing: 12) {
                            Text(label).font(.system(size: 14)).foregroundColor(.white).frame(width: 190, alignment: .trailing)
                            DlgPopup(items: (r["options"] as? [String]) ?? [], selection: Binding(get: { ints[i] ?? ((r["i"] as? Int) ?? 0) }, set: { ints[i] = $0; m.send("setI", ["i": i, "v": $0]) }), width: 230)
                        }
                    case "text":
                        HStack(spacing: 12) {
                            Text(label).font(.system(size: 14)).foregroundColor(.white).frame(width: 190, alignment: .trailing)
                            DlgField(text: Binding(get: { texts[i] ?? ((r["s"] as? String) ?? "") }, set: { texts[i] = $0; m.send("setS", ["i": i, "v": $0]) }), width: 230)
                        }
                    case "number":
                        HStack(spacing: 12) {
                            Text(label).font(.system(size: 14)).foregroundColor(.white).frame(width: 190, alignment: .trailing)
                            DlgField(text: Binding(get: { texts[i] ?? String((r["i"] as? Int) ?? 0) }, set: { texts[i] = $0; if let v = Int($0) { m.send("setI", ["i": i, "v": v]) } }), width: 90)
                        }
                    case "button": DlgButton(title: label) { m.send("action", ["i": i]) }
                    default: EmptyView()
                    }
                }
            }.padding(20).frame(maxWidth: .infinity, alignment: .leading)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity).background(Color.dlgWindow)
    }
}

// MARK: alerts

struct AlertView: View {
    @ObservedObject var m: DialogModel
    @State private var text = ""
    var buttons: [String] { m.strings("buttons") }
    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            HStack(alignment: .top, spacing: 14) {
                Image(nsImage: NSApp.applicationIconImage).resizable().frame(width: 54, height: 54)
                VStack(alignment: .leading, spacing: 8) {
                    Text(m.str("title")).font(.system(size: 14, weight: .bold)).foregroundColor(.white).fixedSize(horizontal: false, vertical: true)
                    if !m.str("message").isEmpty { Text(m.str("message")).font(.system(size: 13)).foregroundColor(.white).fixedSize(horizontal: false, vertical: true) }
                    if m.cfg["field"] != nil { DlgField(text: $text, width: 260).onAppear { text = m.str("field") } }
                }
            }
            Spacer(minLength: 4)
            HStack { Spacer(); ForEach(0..<buttons.count, id: \.self) { i in
                    if i == 0 {
                        DlgButton(title: buttons[i], primary: true, width: 90) { m.send("button", ["i": i, "text": text]) }.keyboardShortcut(.defaultAction)
                    } else if buttons[i] == "Cancel" {
                        DlgButton(title: buttons[i], width: 90) { m.send("button", ["i": i, "text": text]) }.keyboardShortcut(.cancelAction)
                    } else {
                        DlgButton(title: buttons[i], width: 90) { m.send("button", ["i": i, "text": text]) }
                    }
                } }
        }
        .padding(20).frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading).background(Color.dlgWindow)
    }
}


// MARK: the icon tab strip of the Settings window

struct TabStripView: View {
    @ObservedObject var m: DialogModel
    @State private var current = 0
    var body: some View {
        let names = m.strings("names"), symbols = m.strings("symbols")
        HStack(spacing: 0) {
            Spacer(minLength: 0)
            ForEach(0..<names.count, id: \.self) { i in
                Button(action: { current = i; m.send("tab", ["i": i]) }) {
                    VStack(spacing: 4) {
                        Image(systemName: symbols[i]).font(.system(size: 22)).frame(height: 28)
                        Text(names[i]).font(.system(size: 13)).lineLimit(1)
                    }
                    .foregroundColor(i == current ? Color.dlgAccent : Color(red: 0.78, green: 0.8, blue: 0.82))
                    .frame(width: 90, height: 64)
                    .background(RoundedRectangle(cornerRadius: 8).fill(i == current ? Color(red: 0.23, green: 0.25, blue: 0.27) : Color.clear))
                }.buttonStyle(PlainButtonStyle()).accessibilityLabel(Text(names[i]))
            }
            Spacer(minLength: 0)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity).background(Color.dlgSide)
        .onAppear { current = m.int("current") }
    }
}

// MARK: entry

struct DialogRoot: View {
    @ObservedObject var m: DialogModel
    let kind: String
    var body: some View {
        Group {
            if kind == "chooser" { ChooserView(m: m) }
            else if kind == "newTrack" { NewTrackView(m: m) }
            else if kind == "form" { FormView(m: m) }
            else if kind == "tabs" { TabStripView(m: m) }
            else { AlertView(m: m) }
        }.colorScheme(.dark).ignoresSafeArea()
    }
}

@objc public class ODDialog: NSObject {
    let model = DialogModel()
    let host: NSHostingView<DialogRoot>
    @objc public var view: NSView { host }
    @objc public var onEvent: ((String, String) -> Void)? { didSet { model.onEvent = onEvent } }
    @objc public init(kind: String, config: [String: Any]) {
        model.cfg = config
        if let t = config["tempo"] as? Double { model.tempo = t }
        host = NSHostingView(rootView: DialogRoot(m: model, kind: kind))
        super.init()
    }
    @objc public func update(_ config: [String: Any]) {
        for (k, v) in config { model.cfg[k] = v }
        if let t = config["tempo"] as? Double { model.tempo = t }
    }
}
