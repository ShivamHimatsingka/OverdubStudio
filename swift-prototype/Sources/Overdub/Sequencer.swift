import Foundation

/// Look-ahead scheduler: a fast timer sends each note to its track's instrument a few
/// milliseconds early, with a sample offset so it lands on time.
final class Sequencer {
    private let lock = NSLock()
    private var song: Song
    private unowned let audio: AudioEngine
    private let queue = DispatchQueue(label: "overdub.sequencer", qos: .userInteractive)
    private var timer: DispatchSourceTimer?

    private var playing = false
    private var anchorBeat = 0.0
    private var anchorTime = 0.0
    private var cursor = 0.0
    private var stoppedBeat = 0.0
    private var offs: [(time: Double, track: UUID?, pitch: UInt8)] = []   // track nil = metronome
    private let lookahead = 0.010

    init(audio: AudioEngine, song: Song) {
        self.audio = audio
        self.song = song
    }

    private func now() -> Double { ProcessInfo.processInfo.systemUptime }

    var isPlaying: Bool { lock.lock(); defer { lock.unlock() }; return playing }

    var currentBeat: Double {
        lock.lock(); defer { lock.unlock() }
        return beatLocked(at: now())
    }

    private func beatLocked(at t: Double) -> Double {
        guard playing else { return stoppedBeat }
        let bps = song.tempo / 60
        if t < anchorTime, song.cycleOn { return song.cycleEnd + (t - anchorTime) * bps }   // just before a cycle jump
        return anchorBeat + (t - anchorTime) * bps
    }

    func update(_ s: Song) {
        lock.lock()
        if playing, s.tempo != song.tempo {
            let t = now()
            let b = beatLocked(at: t)
            anchorBeat = b; anchorTime = t
        }
        song = s
        lock.unlock()
    }

    func play(from beat: Double) {
        lock.lock()
        playing = true
        anchorBeat = beat
        anchorTime = now() + 0.03
        cursor = beat
        lock.unlock()
        let t = DispatchSource.makeTimerSource(flags: .strict, queue: queue)
        t.schedule(deadline: .now(), repeating: .milliseconds(2), leeway: .microseconds(200))
        t.setEventHandler { [weak self] in self?.tick() }
        timer?.cancel()
        timer = t
        t.resume()
    }

    @discardableResult
    func stop() -> Double {
        timer?.cancel(); timer = nil
        lock.lock()
        let b = beatLocked(at: now())
        playing = false
        stoppedBeat = max(0, b)
        offs.removeAll()
        lock.unlock()
        audio.allNotesOff()
        return stoppedBeat
    }

    func locate(_ beat: Double) {
        lock.lock()
        stoppedBeat = beat
        let wasPlaying = playing
        if playing {
            anchorBeat = beat
            anchorTime = now() + 0.01
            cursor = beat
            offs.removeAll()
        }
        lock.unlock()
        if wasPlaying { audio.allNotesOff() }
    }

    private func frames(_ time: Double, _ t: Double) -> Int { max(0, Int((time - t) * audio.sampleRate)) }

    private func tick() {
        lock.lock(); defer { lock.unlock() }
        guard playing else { return }
        let t = now()
        let horizon = t + lookahead
        let s = song
        let bps = s.tempo / 60

        // Note-offs that are due
        var keep: [(time: Double, track: UUID?, pitch: UInt8)] = []
        for o in offs {
            if o.time <= horizon {
                if let id = o.track { audio.noteOff(id, pitch: o.pitch, offset: frames(o.time, t)) }
                else { audio.clickOff(downbeat: o.pitch == 1, offset: frames(o.time, t)) }
            } else { keep.append(o) }
        }
        offs = keep

        var endBeat = anchorBeat + (horizon - anchorTime) * bps
        var guardCount = 0
        while endBeat > cursor, guardCount < 8 {
            guardCount += 1
            var segEnd = endBeat
            var wrap = false
            if s.cycleOn, s.cycleEnd > s.cycleStart, cursor < s.cycleEnd, endBeat >= s.cycleEnd {
                segEnd = s.cycleEnd; wrap = true
            }
            schedule(from: cursor, to: segEnd, s, t, bps)
            if wrap {
                anchorTime += (s.cycleEnd - anchorBeat) / bps
                anchorBeat = s.cycleStart
                cursor = s.cycleStart
                endBeat = anchorBeat + (horizon - anchorTime) * bps
            } else {
                cursor = segEnd
                break
            }
        }
    }

    private func schedule(from a: Double, to b: Double, _ s: Song, _ t: Double, _ bps: Double) {
        guard b > a else { return }
        if s.metronome {
            var k = a.rounded(.up)
            while k < b {
                let time = anchorTime + (k - anchorBeat) / bps
                let down = Int(k) % 4 == 0
                audio.clickOn(downbeat: down, offset: frames(time, t))
                offs.append((time + 0.04, nil, down ? 1 : 0))
                k += 1
            }
        }
        for tr in s.tracks where s.audible(tr) {
            for r in tr.regions where r.start < b && r.start + r.length > a {
                for n in r.notes where n.start < r.length {
                    let abs = r.start + n.start
                    guard abs >= a, abs < b else { continue }
                    let time = anchorTime + (abs - anchorBeat) / bps
                    let pitch = UInt8(clamping: n.pitch)
                    audio.noteOn(tr.id, pitch: pitch, velocity: UInt8(clamping: max(1, min(127, n.velocity))), offset: frames(time, t))
                    let len = min(n.length, r.length - n.start)
                    offs.append((time + max(0.02, len / bps - 0.005), tr.id, pitch))
                }
            }
        }
    }
}
