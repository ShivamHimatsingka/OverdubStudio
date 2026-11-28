// The tracks toolbar (Logic Pro 13.0: 40 pt high), written in SwiftUI and hosted in the JUCE tracks view.
// Menus that need the app's own menu code (Edit, Functions, View) are asked for through onAction with the x position of the item.
import SwiftUI
import AppKit

private extension Color {
    static let tbFill = Color(red: 0x37 / 255, green: 0x37 / 255, blue: 0x37 / 255)
    static let tbBack = Color(red: 0x26 / 255, green: 0x26 / 255, blue: 0x26 / 255)
    static let tbBlue = Color(red: 0x06 / 255, green: 0x65 / 255, blue: 0xaf / 255)
    static let tbInk = Color(red: 0xe6 / 255, green: 0xe6 / 255, blue: 0xe6 / 255)
    static let tbDim = Color(red: 0xb4 / 255, green: 0xb4 / 255, blue: 0xb4 / 255)
}


// A pop-up that opens a real NSMenu below its label (SwiftUI's own Menu only draws plain text labels on macOS).
final class MenuAnchor: ObservableObject { weak var view: NSView? }

struct AnchorView: NSViewRepresentable {
    let box: MenuAnchor
    func makeNSView(context: Context) -> NSView { let v = NSView(); box.view = v; return v }
    func updateNSView(_ nsView: NSView, context: Context) { box.view = nsView }
}

final class MenuTarget: NSObject {
    var onPick: (Int) -> Void = { _ in }
    @objc func picked(_ sender: NSMenuItem) { onPick(sender.tag) }
}

struct PopupButton<Label: View>: View {
    let items: [String]
    var checked: Int = -1
    var extra: [(String, Int, Bool)] = []       // extra items after a separator: title, tag, ticked
    let onPick: (Int) -> Void
    @ViewBuilder let label: () -> Label
    @StateObject private var box = MenuAnchor()
    @State private var target = MenuTarget()
    var body: some View {
        Button(action: show) { label() }
            .buttonStyle(PlainButtonStyle())
            .background(AnchorView(box: box))
    }
    func show() {
        guard let v = box.view else { return }
        target.onPick = onPick
        let menu = NSMenu()
        for (i, t) in items.enumerated() {
            let it = NSMenuItem(title: t, action: #selector(MenuTarget.picked(_:)), keyEquivalent: ""); it.target = target; it.tag = i
            it.state = i == checked ? .on : .off; menu.addItem(it)
        }
        if !extra.isEmpty {
            menu.addItem(NSMenuItem.separator())
            for (t, tag, on) in extra {
                let it = NSMenuItem(title: t, action: #selector(MenuTarget.picked(_:)), keyEquivalent: ""); it.target = target; it.tag = tag
                it.state = on ? .on : .off; menu.addItem(it)
            }
        }
        menu.popUp(positioning: nil, at: NSPoint(x: 0, y: v.isFlipped ? v.bounds.height : 0), in: v)
    }
}

struct FlatSlider: View {
    var value: Double
    var onChange: (Double) -> Void
    var body: some View {
        GeometryReader { geo in
            ZStack(alignment: .leading) {
                Capsule().fill(Color(red: 0.24, green: 0.24, blue: 0.24)).frame(height: 3)
                Circle().fill(Color(red: 0.9, green: 0.9, blue: 0.9)).frame(width: 14, height: 14)
                    .offset(x: CGFloat(value) * (geo.size.width - 14))
            }
            .frame(height: geo.size.height)
            .contentShape(Rectangle())
            .gesture(DragGesture(minimumDistance: 0).onChanged { g in onChange(Double(min(1, max(0, (g.location.x - 7) / (geo.size.width - 14))))) })
        }
    }
}

struct FlatTile: View {
    let symbol: String
    var on = false
    var width: CGFloat = 31
    let action: () -> Void
    var body: some View {
        Button(action: action) {
            Image(systemName: symbol).font(.system(size: 14)).foregroundColor(.tbInk)
                .frame(width: width, height: 24)
                .background(RoundedRectangle(cornerRadius: 5).fill(on ? Color(red: 0.31, green: 0.31, blue: 0.31) : Color.tbFill))
        }.buttonStyle(PlainButtonStyle())
    }
}

struct PopupLabel: View {
    let text: String
    let width: CGFloat
    var body: some View {
        HStack(spacing: 0) {
            Text(text).font(.system(size: 15.5)).foregroundColor(.tbInk).lineLimit(1).padding(.leading, 10)
            Spacer(minLength: 0)
            Image(systemName: "chevron.up.chevron.down").font(.system(size: 9, weight: .semibold)).foregroundColor(.tbDim).padding(.trailing, 8)
        }
        .frame(width: width, height: 24)
        .background(RoundedRectangle(cornerRadius: 5).fill(Color.tbFill))
    }
}

struct ToolbarView: View {
    @ObservedObject var m: ControlBarModel
    static let toolNames = ["Pointer", "Scissors", "Glue", "Eraser", "Mute", "Pencil", "Slip"]
    static let toolSymbols = ["cursorarrow", "scissors", "link", "eraser", "speaker.slash", "pencil", "arrow.left.and.right"]
    static let snapNames = ["Bar", "Beat", "1/16", "Off"]

    func menuItem(_ title: String, _ i: Int, width: CGFloat) -> some View {
        Button(action: { m.act(100 + i, 0) }) {
            HStack(spacing: 8) {
                Text(title).font(.system(size: 15.5)).foregroundColor(.tbInk)
                Image(systemName: "chevron.down").font(.system(size: 9, weight: .semibold)).foregroundColor(.tbDim)
            }.frame(width: width, height: 24)
        }.buttonStyle(PlainButtonStyle())
    }

    var body: some View {
        HStack(spacing: 0) {
            // left: back arrow, the Edit / Functions / View menus, the automation and flex toggles
            HStack(spacing: 6) {
                Image(systemName: "arrow.up.backward").font(.system(size: 14)).foregroundColor(Color.tbDim.opacity(0.4)).frame(width: 37, height: 26)
                    .background(RoundedRectangle(cornerRadius: 6).fill(Color.tbFill.opacity(0.5)))
                HStack(spacing: 0) {
                    menuItem("Edit", 0, width: 57); Rectangle().fill(Color.white.opacity(0.10)).frame(width: 1, height: 14)
                    menuItem("Functions", 1, width: 93); Rectangle().fill(Color.white.opacity(0.10)).frame(width: 1, height: 14)
                    menuItem("View", 2, width: 63)
                }.background(RoundedRectangle(cornerRadius: 7).fill(Color.tbFill)).frame(height: 26)
                FlatTile(symbol: "waveform.path.ecg", on: m.b("auto"), width: 35) { m.act(110) }
                FlatTile(symbol: "waveform", on: m.b("flex"), width: 35) { m.act(111) }
            }.padding(.leading, 9)
            Spacer(minLength: 8)
            // right: tools, Snap, Drag, the two zoom sliders
            HStack(spacing: 6) {
                HStack(spacing: 0) {
                    PopupButton(items: ToolbarView.toolNames, checked: m.int("tool"), extra: [("Ripple Edit", 100, m.b("ripple"))], onPick: { $0 == 100 ? m.act(150) : m.act(120 + $0) }) { toolCell(m.int("tool")) }
                    Rectangle().fill(Color.white.opacity(0.10)).frame(width: 1, height: 14)
                    PopupButton(items: ToolbarView.toolNames, checked: m.int("alt"), onPick: { m.act(140 + $0) }) { toolCell(m.int("alt")) }
                }.background(RoundedRectangle(cornerRadius: 5).fill(Color.tbFill)).frame(height: 24).fixedSize()
                Text("Snap:").font(.system(size: 14.5)).foregroundColor(.tbDim).lineLimit(1).fixedSize().padding(.leading, 14)
                Button(action: { m.act(160) }) {
                    Image(systemName: "power").font(.system(size: 13, weight: .semibold)).foregroundColor(.white).frame(width: 31, height: 24)
                        .background(RoundedRectangle(cornerRadius: 5).fill(m.b("snapOn") ? Color.tbBlue : Color.tbFill))
                }.buttonStyle(PlainButtonStyle())
                PopupButton(items: ToolbarView.snapNames, checked: m.int("snap"), onPick: { m.act(161 + $0) }) { PopupLabel(text: ToolbarView.snapNames[min(3, max(0, m.int("snap")))], width: 134) }
                Text("Drag:").font(.system(size: 14.5)).foregroundColor(.tbDim).lineLimit(1).fixedSize().padding(.leading, 6)
                PopupButton(items: ["X-Fade", "Overlap"], checked: m.int("drag"), onPick: { m.act(170 + $0) }) { PopupLabel(text: m.int("drag") == 0 ? "X-Fade" : "Overlap", width: 109) }
                Image(systemName: "arrow.up.and.down").font(.system(size: 11, weight: .semibold)).foregroundColor(.tbInk).padding(.leading, 12)
                FlatSlider(value: m.num("height")) { m.act(181, $0) }.frame(width: 50, height: 26)
                Image(systemName: "arrow.left.and.right").font(.system(size: 11, weight: .semibold)).foregroundColor(.tbInk).padding(.leading, 6)
                FlatSlider(value: m.num("zoom")) { m.act(180, $0) }.frame(width: 51, height: 26)
            }.padding(.trailing, 14)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background(Color.tbBack)
        .ignoresSafeArea()
    }

    func toolCell(_ t: Int) -> some View {
        HStack(spacing: 5) {
            Image(systemName: ToolbarView.toolSymbols[min(6, max(0, t))]).font(.system(size: 13)).foregroundColor(.tbInk)
            Image(systemName: "chevron.down").font(.system(size: 8, weight: .semibold)).foregroundColor(.tbDim)
        }.frame(width: 43, height: 24).contentShape(Rectangle())
    }
}

@objc public class ODToolbar: NSObject {
    let model = ControlBarModel()
    let host: DragHostingView<ToolbarView>
    @objc public var view: NSView { host }
    @objc public var onAction: ((Int, Double) -> Void)? { didSet { model.onAction = onAction } }
    @objc public override init() {
        host = DragHostingView(rootView: ToolbarView(m: model))
        super.init()
        host.wantsLayer = true
    }
    @objc public func setState(_ s: [String: Any]) { model.s = s }
}
