import Foundation

/// All positions and lengths are in quarter-note beats. The time signature is 4/4 for now.

struct Note: Codable, Identifiable, Equatable {
    var id = UUID()
    var pitch: Int
    var start: Double      // relative to the region start
    var length: Double
    var velocity: Int = 100
}

struct Region: Codable, Identifiable, Equatable {
    var id = UUID()
    var name: String
    var start: Double
    var length: Double
    var notes: [Note] = []
}

/// A reference to an Audio Unit plus its saved state.
struct PluginRef: Codable, Identifiable, Equatable {
    var id = UUID()
    var type: UInt32
    var subType: UInt32
    var manufacturer: UInt32
    var name: String
    var state: Data? = nil
}

struct Track: Codable, Identifiable, Equatable {
    var id = UUID()
    var name: String
    var colorIndex: Int
    var volume: Double = 0.7     // linear gain 0...1
    var pan: Double = 0          // -1...1
    var mute = false
    var solo = false
    var program: Int = 0         // General MIDI program for the built-in sampler
    var isDrums = false
    var instrument: PluginRef? = nil   // nil = built-in sampler
    var effects: [PluginRef] = []
    var regions: [Region] = []
}

struct Song: Codable, Equatable {
    var tempo: Double = 104
    var bars: Int = 32
    var cycleOn = true
    var cycleStart: Double = 0
    var cycleEnd: Double = 32
    var metronome = false
    var master: Double = 0.8
    var tracks: [Track] = []

    var lengthBeats: Double { Double(bars) * 4 }

    func audible(_ t: Track) -> Bool {
        if t.mute { return false }
        if tracks.contains(where: { $0.solo }) { return t.solo }
        return true
    }

    static func demo() -> Song {
        func n(_ p: Int, _ s: Double, _ l: Double, _ v: Int = 100) -> Note { Note(pitch: p, start: s, length: l, velocity: v) }
        let roots = [45, 41, 48, 43, 45, 41, 48, 43]
        let chords = [[57, 60, 64], [57, 60, 65], [55, 60, 64], [55, 59, 62]]

        var drums = Track(name: "Drums", colorIndex: 2, volume: 0.8, isDrums: true)
        for half in 0..<2 {
            var notes: [Note] = []
            for b in 0..<4 {
                let o = Double(b) * 4
                for s in [0.0, 1.5, 2.5] { notes.append(n(36, o + s, 0.25, 118)) }
                for s in [1.0, 3.0] { notes.append(n(38, o + s, 0.25, 105)) }
                if half == 1 { for s in [1.0, 3.0] { notes.append(n(39, o + s, 0.25, 70)) } }
                for h in 0..<8 {
                    let s = Double(h) * 0.5
                    if s == 3.5 && b % 2 == 1 { notes.append(n(46, o + s, 0.5, 70)) }
                    else { notes.append(n(42, o + s, 0.25, h % 2 == 1 ? 55 : 85)) }
                }
            }
            if half == 1 { notes.append(n(49, 0, 1, 90)) }
            else { notes += [n(48, 15, 0.25, 90), n(48, 15.25, 0.25, 80), n(45, 15.5, 0.25, 95), n(45, 15.75, 0.25, 90)] }
            drums.regions.append(Region(name: half == 1 ? "Chorus Beat" : "Verse Beat", start: Double(half) * 16, length: 16, notes: notes))
        }

        var bass = Track(name: "Bass", colorIndex: 0, volume: 0.75, program: 33)
        var bn: [Note] = []
        for (b, r) in roots.enumerated() {
            let o = Double(b) * 4
            for (s, l, iv) in [(0.0, 0.5, 0), (0.75, 0.25, 0), (1.5, 0.5, 12), (2.0, 0.5, 0), (2.75, 0.25, 0), (3.5, 0.5, 7)] {
                bn.append(n(r + iv - 12, o + s, l, iv == 0 ? 112 : 90))
            }
        }
        bass.regions.append(Region(name: "Bass", start: 0, length: 32, notes: bn))

        var keys = Track(name: "Keys", colorIndex: 1, volume: 0.6, pan: -0.25, program: 4)
        var kn: [Note] = []
        for b in 0..<8 {
            for (s, l) in [(0.0, 1.5), (1.5, 0.5), (2.5, 1.5)] {
                for p in chords[b % 4] { kn.append(n(p, Double(b) * 4 + s, l, 82)) }
            }
        }
        keys.regions.append(Region(name: "Keys", start: 0, length: 32, notes: kn))

        var pad = Track(name: "Pad", colorIndex: 5, volume: 0.45, pan: 0.2, program: 89)
        var pn: [Note] = []
        for b in 0..<4 { for p in chords[b] { pn.append(n(p + 12, Double(b) * 4, 4, 70)) } }
        pad.regions.append(Region(name: "Pad", start: 16, length: 16, notes: pn))

        var lead = Track(name: "Lead", colorIndex: 3, volume: 0.5, pan: 0.15, program: 80)
        let mel: [(Int, Double, Double)] = [
            (76, 0, 1), (72, 1, 0.5), (74, 1.5, 0.5), (76, 2, 1.5),
            (77, 4, 1), (76, 5, 0.5), (72, 5.5, 0.5), (69, 6, 2),
            (67, 8, 0.5), (69, 8.5, 0.5), (72, 9, 1), (76, 10, 0.75), (74, 10.75, 0.25), (72, 11, 1),
            (71, 12, 1.5), (74, 13.5, 0.5), (79, 14, 2)
        ]
        lead.regions.append(Region(name: "Hook", start: 16, length: 16, notes: mel.map { n($0.0, $0.1, $0.2, 100) }))

        return Song(tracks: [drums, bass, keys, pad, lead])
    }
}

enum GM {
    static let families = ["Piano", "Chromatic Percussion", "Organ", "Guitar", "Bass", "Strings", "Ensemble", "Brass",
                           "Reed", "Pipe", "Synth Lead", "Synth Pad", "Synth Effects", "World", "Percussive", "Sound Effects"]
    static let names = [
        "Acoustic Grand Piano", "Bright Acoustic Piano", "Electric Grand Piano", "Honky-tonk Piano", "Electric Piano 1", "Electric Piano 2", "Harpsichord", "Clavinet",
        "Celesta", "Glockenspiel", "Music Box", "Vibraphone", "Marimba", "Xylophone", "Tubular Bells", "Dulcimer",
        "Drawbar Organ", "Percussive Organ", "Rock Organ", "Church Organ", "Reed Organ", "Accordion", "Harmonica", "Tango Accordion",
        "Nylon Guitar", "Steel Guitar", "Jazz Guitar", "Clean Guitar", "Muted Guitar", "Overdriven Guitar", "Distortion Guitar", "Guitar Harmonics",
        "Acoustic Bass", "Finger Bass", "Pick Bass", "Fretless Bass", "Slap Bass 1", "Slap Bass 2", "Synth Bass 1", "Synth Bass 2",
        "Violin", "Viola", "Cello", "Contrabass", "Tremolo Strings", "Pizzicato Strings", "Orchestral Harp", "Timpani",
        "String Ensemble 1", "String Ensemble 2", "Synth Strings 1", "Synth Strings 2", "Choir Aahs", "Voice Oohs", "Synth Voice", "Orchestra Hit",
        "Trumpet", "Trombone", "Tuba", "Muted Trumpet", "French Horn", "Brass Section", "Synth Brass 1", "Synth Brass 2",
        "Soprano Sax", "Alto Sax", "Tenor Sax", "Baritone Sax", "Oboe", "English Horn", "Bassoon", "Clarinet",
        "Piccolo", "Flute", "Recorder", "Pan Flute", "Blown Bottle", "Shakuhachi", "Whistle", "Ocarina",
        "Square Lead", "Sawtooth Lead", "Calliope Lead", "Chiff Lead", "Charang Lead", "Voice Lead", "Fifths Lead", "Bass + Lead",
        "New Age Pad", "Warm Pad", "Polysynth Pad", "Choir Pad", "Bowed Pad", "Metallic Pad", "Halo Pad", "Sweep Pad",
        "Rain", "Soundtrack", "Crystal", "Atmosphere", "Brightness", "Goblins", "Echoes", "Sci-Fi",
        "Sitar", "Banjo", "Shamisen", "Koto", "Kalimba", "Bagpipe", "Fiddle", "Shanai",
        "Tinkle Bell", "Agogo", "Steel Drums", "Woodblock", "Taiko Drum", "Melodic Tom", "Synth Drum", "Reverse Cymbal",
        "Guitar Fret Noise", "Breath Noise", "Seashore", "Bird Tweet", "Telephone Ring", "Helicopter", "Applause", "Gunshot"
    ]
}
