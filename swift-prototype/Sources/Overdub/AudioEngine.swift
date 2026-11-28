import AVFoundation
import AudioToolbox
import Accelerate

/// One channel strip: instrument -> effects -> mixer -> main mixer.
final class TrackChain {
    var instrument: AVAudioUnit
    var effects: [AVAudioUnit] = []
    let mixer = AVAudioMixerNode()
    var peak: Float = 0
    init(instrument: AVAudioUnit) { self.instrument = instrument }
}

final class AudioEngine {
    let engine = AVAudioEngine()
    let format: AVAudioFormat
    let sampleRate: Double
    private var chains: [UUID: TrackChain] = [:]
    private let lock = NSLock()
    private let click = AVAudioUnitSampler()
    private(set) var masterPeak: Float = 0
    private(set) var startError: String?

    static let soundBank = URL(fileURLWithPath: "/System/Library/Components/CoreAudio.component/Contents/Resources/gs_instruments.dls")

    init() {
        let sr = engine.outputNode.outputFormat(forBus: 0).sampleRate
        sampleRate = sr > 0 ? sr : 48000
        format = AVAudioFormat(standardFormatWithSampleRate: sampleRate, channels: 2)!
        // A small I/O buffer keeps note timing and live playing tight.
        if let au = engine.outputNode.audioUnit {
            var frames: UInt32 = 256
            AudioUnitSetProperty(au, kAudioDevicePropertyBufferFrameSize, kAudioUnitScope_Global, 0, &frames, UInt32(MemoryLayout<UInt32>.size))
        }
        engine.attach(click)
        engine.connect(click, to: engine.mainMixerNode, format: format)
        click.volume = 0.6
        engine.mainMixerNode.installTap(onBus: 0, bufferSize: 1024, format: nil) { [weak self] buf, _ in
            guard let self else { return }
            self.masterPeak = max(Self.peak(of: buf), self.masterPeak * 0.85)
        }
        engine.prepare()
        do { try engine.start() } catch { startError = error.localizedDescription }
    }

    private static func peak(of buf: AVAudioPCMBuffer) -> Float {
        guard let d = buf.floatChannelData else { return 0 }
        var pk: Float = 0
        let n = vDSP_Length(buf.frameLength)
        for ch in 0..<Int(buf.format.channelCount) {
            var m: Float = 0
            vDSP_maxmgv(d[ch], 1, &m, n)
            pk = max(pk, m)
        }
        return pk
    }

    // MARK: Chains

    private func chain(_ id: UUID) -> TrackChain? {
        lock.lock(); defer { lock.unlock() }
        return chains[id]
    }

    private func makeSampler() -> AVAudioUnitSampler { AVAudioUnitSampler() }

    private func loadPatch(_ s: AVAudioUnitSampler, program: Int, drums: Bool) {
        try? s.loadSoundBankInstrument(at: Self.soundBank, program: UInt8(clamping: program),
                                       bankMSB: UInt8(drums ? kAUSampler_DefaultPercussionBankMSB : kAUSampler_DefaultMelodicBankMSB),
                                       bankLSB: UInt8(kAUSampler_DefaultBankLSB))
    }

    private func wire(_ c: TrackChain) {
        engine.disconnectNodeOutput(c.instrument)
        for e in c.effects { engine.disconnectNodeOutput(e) }
        var prev: AVAudioNode = c.instrument
        for e in c.effects { engine.connect(prev, to: e, format: format); prev = e }
        engine.connect(prev, to: c.mixer, format: format)
    }

    /// Builds the channel for a track, including any Audio Units saved with it.
    func build(_ t: Track) {
        let sampler = makeSampler()
        let c = TrackChain(instrument: sampler)
        engine.attach(sampler)
        engine.attach(c.mixer)
        engine.connect(c.mixer, to: engine.mainMixerNode, format: format)
        wire(c)
        loadPatch(sampler, program: t.program, drums: t.isDrums)
        c.mixer.installTap(onBus: 0, bufferSize: 1024, format: nil) { [weak c] buf, _ in
            guard let c else { return }
            c.peak = max(Self.peak(of: buf), c.peak * 0.85)
        }
        lock.lock(); chains[t.id] = c; lock.unlock()

        if let ref = t.instrument {
            instantiate(ref) { [weak self] au in
                guard let self, let au, self.chain(t.id) === c else { return }
                self.swapInstrument(c, au)
            }
        }
        if !t.effects.isEmpty {
            var loaded = [AVAudioUnit?](repeating: nil, count: t.effects.count)
            let group = DispatchGroup()
            for (i, ref) in t.effects.enumerated() {
                group.enter()
                instantiate(ref) { au in loaded[i] = au; group.leave() }
            }
            group.notify(queue: .main) { [weak self] in
                guard let self, self.chain(t.id) === c else { return }
                for au in loaded.compactMap({ $0 }) where self.accepts(au) {
                    self.engine.attach(au); c.effects.append(au)
                }
                self.wire(c)
            }
        }
    }

    func remove(_ id: UUID) {
        lock.lock(); let c = chains.removeValue(forKey: id); lock.unlock()
        guard let c else { return }
        c.mixer.removeTap(onBus: 0)
        engine.detach(c.instrument)
        for e in c.effects { engine.detach(e) }
        engine.detach(c.mixer)
    }

    func removeAll() {
        lock.lock(); let ids = Array(chains.keys); lock.unlock()
        ids.forEach(remove)
    }

    private func swapInstrument(_ c: TrackChain, _ node: AVAudioUnit) {
        engine.disconnectNodeOutput(c.instrument)
        engine.detach(c.instrument)
        engine.attach(node)
        c.instrument = node
        wire(c)
    }

    // MARK: Instruments and effects

    func instantiate(_ ref: PluginRef, _ done: @escaping (AVAudioUnit?) -> Void) {
        let d = AudioComponentDescription(componentType: ref.type, componentSubType: ref.subType,
                                          componentManufacturer: ref.manufacturer, componentFlags: 0, componentFlagsMask: 0)
        AVAudioUnit.instantiate(with: d, options: []) { au, _ in
            DispatchQueue.main.async {
                if let au, let st = ref.state,
                   let pl = (try? PropertyListSerialization.propertyList(from: st, format: nil)) as? [String: Any] {
                    au.auAudioUnit.fullState = pl
                }
                done(au)
            }
        }
    }

    /// Checks that a plug-in can run at the engine's stereo format before it is connected.
    private func accepts(_ au: AVAudioUnit) -> Bool {
        let u = au.auAudioUnit
        do {
            if u.inputBusses.count > 0 { try u.inputBusses[0].setFormat(format) }
            if u.outputBusses.count > 0 { try u.outputBusses[0].setFormat(format) }
            return true
        } catch { return false }
    }

    func useBuiltIn(_ id: UUID, program: Int, drums: Bool) {
        guard let c = chain(id) else { return }
        if let s = c.instrument as? AVAudioUnitSampler { loadPatch(s, program: program, drums: drums); return }
        let s = makeSampler()
        swapInstrument(c, s)
        loadPatch(s, program: program, drums: drums)
    }

    func useInstrument(_ id: UUID, ref: PluginRef, done: @escaping (Bool) -> Void) {
        instantiate(ref) { [weak self] au in
            guard let self, let au, let c = self.chain(id), self.accepts(au) else { done(false); return }
            self.swapInstrument(c, au)
            done(true)
        }
    }

    func addEffect(_ id: UUID, ref: PluginRef, done: @escaping (Bool) -> Void) {
        instantiate(ref) { [weak self] au in
            guard let self, let au, let c = self.chain(id), self.accepts(au) else { done(false); return }
            self.engine.attach(au)
            c.effects.append(au)
            self.wire(c)
            done(true)
        }
    }

    func removeEffect(_ id: UUID, at index: Int) {
        guard let c = chain(id), c.effects.indices.contains(index) else { return }
        let e = c.effects.remove(at: index)
        engine.disconnectNodeOutput(e)
        engine.detach(e)
        wire(c)
    }

    func instrumentUnit(_ id: UUID) -> AVAudioUnit? { chain(id)?.instrument }
    func effectUnit(_ id: UUID, _ index: Int) -> AVAudioUnit? {
        guard let c = chain(id), c.effects.indices.contains(index) else { return nil }
        return c.effects[index]
    }

    static func stateData(_ au: AVAudioUnit?) -> Data? {
        guard let st = au?.auAudioUnit.fullState else { return nil }
        return try? PropertyListSerialization.data(fromPropertyList: st, format: .binary, options: 0)
    }

    static func components(ofType type: OSType) -> [AVAudioUnitComponent] {
        var d = AudioComponentDescription()
        d.componentType = type
        return AVAudioUnitComponentManager.shared().components(matching: d)
            .sorted { $0.name.localizedCaseInsensitiveCompare($1.name) == .orderedAscending }
    }

    // MARK: Mix

    func applyMix(_ song: Song) {
        engine.mainMixerNode.outputVolume = Float(song.master)
        for t in song.tracks {
            guard let c = chain(t.id) else { continue }
            c.mixer.outputVolume = song.audible(t) ? Float(t.volume) : 0
            c.mixer.pan = Float(t.pan)
        }
    }

    func peak(_ id: UUID) -> Float { chain(id)?.peak ?? 0 }

    // MARK: MIDI

    private func send(_ node: AVAudioUnit, _ st: UInt8, _ d1: UInt8, _ d2: UInt8, _ offset: Int) {
        if let blk = node.auAudioUnit.scheduleMIDIEventBlock {
            let bytes: [UInt8] = [st, d1, d2]
            bytes.withUnsafeBufferPointer { p in
                blk(AUEventSampleTimeImmediate + AUEventSampleTime(max(0, offset)), 0, 3, p.baseAddress!)
            }
        } else if let mi = node as? AVAudioUnitMIDIInstrument {
            mi.sendMIDIEvent(st, data1: d1, data2: d2)
        }
    }

    func noteOn(_ id: UUID, pitch: UInt8, velocity: UInt8, offset: Int = 0) {
        guard let c = chain(id) else { return }
        send(c.instrument, 0x90, pitch, velocity, offset)
    }

    func noteOff(_ id: UUID, pitch: UInt8, offset: Int = 0) {
        guard let c = chain(id) else { return }
        send(c.instrument, 0x80, pitch, 0, offset)
    }

    func allNotesOff() {
        lock.lock(); let all = Array(chains.values); lock.unlock()
        for c in all {
            send(c.instrument, 0xB0, 123, 0, 0)
            send(c.instrument, 0xB0, 120, 0, 0)
        }
    }

    func clickOn(downbeat: Bool, offset: Int) { send(click, 0x90, downbeat ? 96 : 89, downbeat ? 120 : 90, offset) }
    func clickOff(downbeat: Bool, offset: Int) { send(click, 0x80, downbeat ? 96 : 89, 0, offset) }
}
