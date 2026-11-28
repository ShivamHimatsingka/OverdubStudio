// Overdub Studio's control bar, written in SwiftUI to the measurements of Logic Pro 13.0's control bar
// (44 pt bar under a 32 pt title strip, pill capsules, a 264 x 48 display). It is hosted inside the JUCE main window
// (src/MacWindow.mm); the C++ side pushes the state in with setState and receives button presses through onAction.
import SwiftUI
import AppKit

// MARK: model

final class ControlBarModel: ObservableObject {
    @Published var s: [String: Any] = [:]
    var onAction: ((Int, Double) -> Void)?
    func b(_ k: String) -> Bool { (s[k] as? Bool) ?? false }
    func str(_ k: String) -> String { (s[k] as? String) ?? "" }
    func num(_ k: String) -> Double { (s[k] as? Double) ?? 0 }
    func int(_ k: String) -> Int { (s[k] as? Int) ?? 0 }
    func act(_ id: Int, _ v: Double = 0) { onAction?(id, v) }
}

// MARK: colours (sampled from Logic Pro 13.0)

extension Color {
    static let barBG = Color(red: 0x26 / 255, green: 0x29 / 255, blue: 0x2d / 255)
    static let lcdBG = Color(red: 0x10 / 255, green: 0x10 / 255, blue: 0x10 / 255)
    static let lcdInk = Color(red: 0xc9 / 255, green: 0xdc / 255, blue: 0xf0 / 255)
    static let lcdDim = Color(red: 0x3c / 255, green: 0x40 / 255, blue: 0x48 / 255)
    static let lcdLabel = Color(red: 0x5d / 255, green: 0x64 / 255, blue: 0x70 / 255)
    static let purple = Color(red: 0x72 / 255, green: 0x30 / 255, blue: 0xb5 / 255)
    static let cycleGold = Color(red: 0x95 / 255, green: 0x81 / 255, blue: 0x28 / 255)
    static let recRed = Color(red: 0xff / 255, green: 0x42 / 255, blue: 0x56 / 255)
    static let onGrey = Color(red: 0x5b / 255, green: 0x5b / 255, blue: 0x5b / 255)
    static let ink = Color(red: 0xe6 / 255, green: 0xe6 / 255, blue: 0xe6 / 255)
}

// MARK: pieces

struct Pill<Content: View>: View {
    let content: Content
    init(@ViewBuilder _ c: () -> Content) { content = c() }
    var body: some View {
        HStack(spacing: 0) { content }
            .padding(.horizontal, 2)
            .frame(height: 30)
            .background(Capsule().fill(Color.white.opacity(0.035)))
            .overlay(Capsule().stroke(Color.white.opacity(0.07), lineWidth: 1))
    }
}

struct BarButton: View {
    @ObservedObject var m: ControlBarModel
    let id: Int
    let symbol: String
    var on: Bool = false
    var width: CGFloat = 40
    var size: CGFloat = 17
    var tint: Color = .ink
    var body: some View {
        Button(action: { m.act(id) }) {
            ZStack {
                if on { RoundedRectangle(cornerRadius: 5).fill(Color.onGrey) }
                Image(systemName: symbol).font(.system(size: size, weight: .regular)).foregroundColor(on ? .white : tint)
            }
            .frame(width: width, height: 28)
            .contentShape(Rectangle())
        }
        .buttonStyle(PlainButtonStyle())
    }
}

struct RecordGlyph: View {
    var on: Bool
    var body: some View { Circle().fill(Color(red: 0.94, green: 0.25, blue: 0.22)).frame(width: 18, height: 18).overlay(Circle().stroke(Color.white.opacity(on ? 0.85 : 0), lineWidth: 1.5)) }
}

struct CaptureGlyph: View {
    var body: some View {
        ZStack {
            Circle().stroke(Color(red: 0.94, green: 0.25, blue: 0.22), style: StrokeStyle(lineWidth: 1.6, dash: [3, 2.4])).frame(width: 20, height: 20)
            Circle().fill(Color(red: 0.94, green: 0.25, blue: 0.22)).frame(width: 7, height: 7)
        }
    }
}

struct ReplaceGlyph: View {
    var body: some View {
        RoundedRectangle(cornerRadius: 3).fill(Color(red: 0.94, green: 0.25, blue: 0.22).opacity(0.35)).frame(width: 19, height: 19)
            .overlay(Circle().fill(Color(red: 0.94, green: 0.25, blue: 0.22).opacity(0.75)).frame(width: 7, height: 7))
    }
}

struct PlainTransportButton<G: View>: View {
    @ObservedObject var m: ControlBarModel
    let id: Int
    var on: Bool = false
    var gold: Bool = false
    let glyph: G
    var body: some View {
        Button(action: { m.act(id) }) {
            ZStack {
                if gold && on { RoundedRectangle(cornerRadius: 9).fill(Color.cycleGold).frame(width: 38, height: 28) }
                glyph
            }
            .frame(width: 44, height: 28)
            .contentShape(Rectangle())
        }
        .buttonStyle(PlainButtonStyle())
    }
}

// MARK: display

struct DimmedDigits: View {
    let text: String            // e.g. "0001"
    let size: CGFloat
    let ink: Color
    var body: some View {
        let lead = text.prefix { $0 == "0" && text.count > 1 }
        let keep = lead.count == text.count ? String(text.suffix(1)) : String(text.dropFirst(lead.count))
        let dim = String(text.dropLast(keep.count))
        HStack(spacing: 0) {
            Text(dim).foregroundColor(.lcdDim)
            Text(keep).foregroundColor(ink)
        }.font(.system(size: size, weight: .light, design: .default).monospacedDigit())
    }
}

struct CompactDisplay: View {
    @ObservedObject var m: ControlBarModel
    var body: some View {
        let ink: Color = m.b("counting") ? .recRed : .lcdInk
        ZStack(alignment: .topLeading) {
            RoundedRectangle(cornerRadius: 10).fill(Color.lcdBG)
            RoundedRectangle(cornerRadius: 10).stroke(Color.white.opacity(0.06), lineWidth: 1)
            // BAR and BEAT
            DimmedDigits(text: m.str("bar3"), size: 30, ink: ink).frame(width: 74, height: 34).offset(x: 6, y: 1)
            Text(m.str("beat")).font(.system(size: 30, weight: .light).monospacedDigit()).foregroundColor(ink).frame(width: 50, height: 34).offset(x: 66, y: 1)
            Text("BAR").font(.system(size: 9.5, weight: .bold)).foregroundColor(.lcdLabel).frame(width: 74).offset(x: 6, y: 34)
            Text("BEAT").font(.system(size: 9.5, weight: .bold)).foregroundColor(.lcdLabel).frame(width: 50).offset(x: 66, y: 34)
            Rectangle().fill(Color.white.opacity(0.10)).frame(width: 1, height: 34).offset(x: 120, y: 7)
            // TEMPO
            VStack(spacing: 0) {
                Text(m.str("bpm")).font(.system(size: 15, weight: .bold)).foregroundColor(ink)
                Text("KEEP").font(.system(size: 9.5, weight: .bold)).foregroundColor(ink)
                Text("TEMPO").font(.system(size: 9.5, weight: .bold)).foregroundColor(.lcdLabel)
            }.frame(width: 60, height: 48).offset(x: 122, y: 0)
            Button(action: { m.act(22) }) { Color.clear }.buttonStyle(PlainButtonStyle()).frame(width: 60, height: 48).offset(x: 122, y: 0)
            Rectangle().fill(Color.white.opacity(0.10)).frame(width: 1, height: 34).offset(x: 183, y: 7)
            // signature and key
            VStack(spacing: 2) {
                Text(m.str("sig")).font(.system(size: 15, weight: .bold)).foregroundColor(ink)
                Text(m.str("key")).font(.system(size: 15, weight: .bold)).foregroundColor(ink)
            }.frame(width: 62, height: 48).offset(x: 184, y: 0)
            Rectangle().fill(Color.white.opacity(0.10)).frame(width: 1, height: 34).offset(x: 247, y: 7)
            Image(systemName: "chevron.down").font(.system(size: 11, weight: .semibold)).foregroundColor(ink).frame(width: 17, height: 48).offset(x: 247, y: 0)
            Button(action: { m.act(21) }) { Color.clear }.buttonStyle(PlainButtonStyle()).frame(width: 17, height: 48).offset(x: 247, y: 0)
        }.frame(width: 264, height: 48)
    }
}

struct WideDisplay: View {
    @ObservedObject var m: ControlBarModel
    var body: some View {
        let ink: Color = m.b("counting") ? .recRed : .lcdInk
        ZStack(alignment: .leading) {
            RoundedRectangle(cornerRadius: 10).fill(Color.lcdBG)
            HStack(spacing: 0) {
                col(m.str("time"), m.str("barStr"), 148, topSize: 21.5, botSize: 21.5)
                Rectangle().fill(Color.white.opacity(0.10)).frame(width: 1, height: 36)
                col(m.str("loc1"), m.str("loc2"), 118, topSize: 17, botSize: 17, dim: true)
                Rectangle().fill(Color.white.opacity(0.10)).frame(width: 1, height: 36)
                col("44.1", "256", 65)
                Rectangle().fill(Color.white.opacity(0.10)).frame(width: 1, height: 36)
                ZStack { col(m.str("bpmFull"), "Keep Tempo", 101); Button(action: { m.act(22) }) { Color.clear }.buttonStyle(PlainButtonStyle()) }
                Rectangle().fill(Color.white.opacity(0.10)).frame(width: 1, height: 36)
                col(m.str("sig"), m.str("den"), 71)
                Rectangle().fill(Color.white.opacity(0.10)).frame(width: 1, height: 36)
                col(m.str("key"), String(m.int("bars")), 62)
                Rectangle().fill(Color.white.opacity(0.10)).frame(width: 1, height: 36)
                VStack(alignment: .leading, spacing: 11) {
                    HStack(spacing: 4) { Text("CPU").font(.system(size: 8)).foregroundColor(.lcdLabel).frame(width: 22, alignment: .leading); meter(m.num("cpu")) }
                    HStack(spacing: 4) { Text("HD").font(.system(size: 8)).foregroundColor(.lcdLabel).frame(width: 22, alignment: .leading); meter(0.02) }
                }.padding(.leading, 10).frame(width: 90, height: 48, alignment: .leading)
            }
            Image(systemName: "chevron.down").font(.system(size: 11, weight: .semibold)).foregroundColor(ink).frame(width: 28, height: 48).offset(x: 639)
            Button(action: { m.act(21) }) { Color.clear }.buttonStyle(PlainButtonStyle()).frame(width: 28, height: 48).offset(x: 639)
        }.frame(width: 667, height: 48)
    }
    func col(_ top: String, _ bottom: String, _ w: CGFloat, topSize: CGFloat = 19, botSize: CGFloat = 17, dim: Bool = false) -> some View {
        let ink: Color = m.b("counting") ? .recRed : .lcdInk
        return VStack(spacing: 0) {
            Text(top).font(.system(size: topSize).monospacedDigit()).foregroundColor(dim ? .lcdDim : ink).frame(height: 24)
            Text(bottom).font(.system(size: botSize).monospacedDigit()).foregroundColor(dim ? .lcdDim : ink).frame(height: 24)
        }.frame(width: w, height: 48)
    }
    func meter(_ v: Double) -> some View {
        ZStack(alignment: .leading) {
            Capsule().fill(Color(red: 0.23, green: 0.24, blue: 0.29)).frame(width: 50, height: 3)
            Capsule().fill(v > 0.85 ? Color.recRed : Color(red: 0.54, green: 0.56, blue: 0.64)).frame(width: max(2, 50 * CGFloat(min(1, max(0, v)))), height: 3)
        }
    }
}

// MARK: the bar

struct MasterSlot: View {
    @ObservedObject var m: ControlBarModel
    var body: some View {
        GeometryReader { geo in
            ZStack(alignment: .leading) {
                RoundedRectangle(cornerRadius: 6).fill(Color(red: 0.06, green: 0.06, blue: 0.06))
                RoundedRectangle(cornerRadius: 1.5).fill(m.num("peak") > 0.9 ? Color.recRed : Color(red: 0.38, green: 0.82, blue: 0.31))
                    .frame(width: max(0, (geo.size.width - 8) * CGFloat(m.num("peak"))), height: 5).offset(x: 4)
            }
            .contentShape(Rectangle())
            .gesture(DragGesture(minimumDistance: 0).onChanged { g in m.act(30, Double(min(1, max(0, g.location.x / geo.size.width)))) })
        }
    }
}

struct ControlBarView: View {
    @ObservedObject var m: ControlBarModel
    var body: some View {
        let wide = m.b("wide")
        let lcdW: CGFloat = wide ? 667 : 264
        VStack(spacing: 0) {
            // title strip: the window title, left-aligned next to the traffic lights
            HStack { Text(m.str("title")).font(.system(size: 13, weight: .semibold)).foregroundColor(Color.white.opacity(0.55)).padding(.leading, 100); Spacer() }.frame(height: 32)
            GeometryReader { geo in
                let W = geo.size.width
                let leftEnd: CGFloat = 8 + 164 + 10 + 124 + 10
                let lcdX = max(leftEnd + 6 * 44 + 14, (W - lcdW) / 2)
                let rightX = lcdX + lcdW + 34
                let listX = W - 8 - 124
                let masterX = listX - 12 - 122
                let countEnd = rightX + 124 + 10 + 72
                ZStack(alignment: .topLeading) {
                    HStack(spacing: 10) {
                        Pill {
                            BarButton(m: m, id: 0, symbol: "photo.on.rectangle.angled", on: m.b("lib"))
                            BarButton(m: m, id: 1, symbol: "switch.2", on: m.b("insp"))
                            BarButton(m: m, id: 2, symbol: "questionmark.circle")
                            BarButton(m: m, id: 3, symbol: "tray.and.arrow.down")
                        }
                        Pill {
                            BarButton(m: m, id: 4, symbol: "dial.medium", on: m.b("smart"))
                            BarButton(m: m, id: 5, symbol: "slider.vertical.3", on: m.b("mixer"))
                            BarButton(m: m, id: 6, symbol: "pencil", on: m.b("edit"))
                        }
                    }.offset(x: 8, y: 7)
                    HStack(spacing: 0) {
                        PlainTransportButton(m: m, id: 7, glyph: Image(systemName: m.b("playing") ? "stop.fill" : "backward.end.fill").font(.system(size: 17)).foregroundColor(.ink))
                        PlainTransportButton(m: m, id: 8, glyph: Image(systemName: "play.fill").font(.system(size: 17)).foregroundColor(.ink))
                        PlainTransportButton(m: m, id: 9, on: m.b("rec"), glyph: RecordGlyph(on: m.b("rec")))
                        PlainTransportButton(m: m, id: 10, glyph: CaptureGlyph())
                        PlainTransportButton(m: m, id: 11, glyph: ReplaceGlyph())
                        PlainTransportButton(m: m, id: 12, on: m.b("cycle"), gold: true, glyph: Image(systemName: "repeat").font(.system(size: 17)).foregroundColor(m.b("cycle") ? .white : .ink))
                    }.offset(x: lcdX - 14 - 264, y: 8)
                    Group { if wide { WideDisplay(m: m) } else { CompactDisplay(m: m) } }.offset(x: lcdX, y: -2)
                    HStack(spacing: 10) {
                        Pill {
                            BarButton(m: m, id: 13, symbol: "xmark.square")
                            BarButton(m: m, id: 14, symbol: "tuningfork")
                            BarButton(m: m, id: 15, symbol: "s.square")
                        }
                        Pill {
                            Button(action: { m.act(16) }) { Text("1234").font(.system(size: 12)).foregroundColor(.white).frame(width: 32, height: 28).background(Circle().fill(Color.purple.opacity(m.b("count") ? 1 : 0.6))) }.buttonStyle(PlainButtonStyle())
                            Button(action: { m.act(17) }) { Image(systemName: "metronome").font(.system(size: 14)).foregroundColor(.white).frame(width: 32, height: 28).background(Circle().fill(Color.purple.opacity(m.b("metro") ? 1 : 0.6))) }.buttonStyle(PlainButtonStyle())
                        }
                    }.offset(x: rightX, y: 7)
                    if masterX > countEnd + 10 { MasterSlot(m: m).frame(width: 122, height: 18).offset(x: masterX, y: 13) }
                    Pill {
                        BarButton(m: m, id: 18, symbol: "list.bullet")
                        BarButton(m: m, id: 19, symbol: "note.text")
                        BarButton(m: m, id: 20, symbol: "rectangle.on.rectangle")
                    }.offset(x: listX, y: 7)
                }
            }
            .frame(height: 44)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .top)
        .background(Color.barBG)
        .ignoresSafeArea()
    }
}

// MARK: AppKit entry points used from Objective-C++

final class DragHostingView<Content: View>: NSHostingView<Content> {
    override var mouseDownCanMoveWindow: Bool { true }
}

@objc public class ODControlBar: NSObject {
    let model = ControlBarModel()
    let host: DragHostingView<ControlBarView>
    @objc public var view: NSView { host }
    @objc public var onAction: ((Int, Double) -> Void)? { didSet { model.onAction = onAction } }
    @objc public override init() {
        host = DragHostingView(rootView: ControlBarView(m: model))
        super.init()
        host.wantsLayer = true
    }
    @objc public func setState(_ s: [String: Any]) { model.s = s }
}
