#pragma once
// Logic Pro / GarageBand ProjectData read the way the format is laid out: a flat sequence of records with a 36-byte header and a size field, a typed event model for
// tempo, signature, markers, placements and notes, and the arrange rows with their Environment objects. The layout follows the open reverse-engineering notes of the
// LogicProFormatWriter project and was checked against real projects from Logic 10 and 11 and GarageBand templates (tempo, rows, names, placements, notes).

namespace Foreign::Logic::Spec
{
    inline juce::uint32 u32 (const unsigned char* d, size_t o) { return (juce::uint32) d[o] | (juce::uint32) d[o + 1] << 8 | (juce::uint32) d[o + 2] << 16 | (juce::uint32) d[o + 3] << 24; }
    inline juce::uint32 u16 (const unsigned char* d, size_t o) { return (juce::uint32) d[o] | (juce::uint32) d[o + 1] << 8; }

    struct Rec { char tag[5] = { 0, 0, 0, 0, 0 }; size_t pos = 0, total = 0; };
    struct Row { int index = 0, type = 1; juce::uint32 slot = 0; juce::String name; int ordinal = -1; bool master = false; };
    struct AudioPlace { int track = 0; double tick = 0; int file = 0, k = 0; };
    struct MidiPlace { int track = 0; double tick = 0; juce::uint32 cluster = 0; };
    struct AudioReg { double trimIn = 0, frames = 0, fadeIn = 0, fadeOut = 0, rate = 0; juce::String name, file; };
    struct MidiReg { juce::String name; double lengthTicks = 0; std::vector<Note> notes; std::vector<CtrlEvent> ctrl; };
    struct SigChange { double tick = 0; int num = 4, den = 4; };

    struct Model
    {
        bool ok = false; double bpm = 120; int sigNum = 4, sigDen = 4;
        std::vector<std::pair<double, double>> tempos;            // tick, bpm
        std::vector<SigChange> sigs; std::vector<std::pair<double, juce::String>> markers;
        std::vector<Row> rows; std::vector<AudioPlace> audioPlaces; std::vector<MidiPlace> midiPlaces;
        std::map<int, AudioReg> audioRegs; std::map<juce::uint32, MidiReg> midiRegs;
        std::map<juce::uint32, std::vector<std::pair<double, double>>> autoVol, autoPan;   // by arrange-row slot: beat, raw 0..127 (volume 90 = 0 dB, pan 64 = centre)
        std::map<juce::uint32, std::vector<CtrlEvent>> autoCtrl;                           // by arrange-row slot: MIDI controller, program and pressure automation (beat in the project)
        std::map<juce::uint32, std::map<std::pair<int, int>, std::vector<std::pair<double, double>>>> pluginAuto;   // by row slot: (insert slot, parameter id) -> beat, raw 0..127
        std::map<juce::uint32, std::map<int, std::vector<std::pair<double, double>>>> autoSend;   // by row slot: send slot 0..7 -> beat, raw 0..127 (strip parameter ids 0x1c + slot)
        int otherAutomation = 0, bendAutomation = 0, relativeAutomation = 0, switchAutomation = 0;   // relative (+/-) lanes, mute/solo/bypass/send-mute switch lanes
    };

    inline bool printableRun (const unsigned char* d, size_t o, size_t n) { for (size_t i = 0; i < n; ++i) if (d[o + i] < 0x20 || d[o + i] > 0x7e) return false; return true; }

    /** The name an Environment object carries: a u16 length and that many characters somewhere in its first 0xe0 bytes. */
    inline bool envName (const unsigned char* d, const Rec& r, juce::String& name, int& ordinal)
    {
        for (size_t off = 0xb0; off <= 0xd4 && off + 4 < r.total; off += 2)
        {
            const size_t len = u16 (d, r.pos + off);
            if (len >= 1 && len <= 48 && off + 2 + len + 2 <= r.total && printableRun (d, r.pos + off + 2, len) && d[r.pos + off + 2] > 0x20)
            { name = juce::String::fromUTF8 ((const char*) d + r.pos + off + 2, (int) len); const size_t after = off + 2 + ((len + 1) & ~(size_t) 1); ordinal = after < r.total ? d[r.pos + after] : -1; return true; }
        }
        return false;
    }

    inline Model parse (const juce::File& file)
    {
        Model m; juce::MemoryBlock mb; if (! file.loadFileAsData (mb) || mb.getSize() < 0x60) return m;
        const auto* d = (const unsigned char*) mb.getData(); const size_t n = mb.getSize();
        if (! (d[0] == 0x23 && d[1] == 0x47 && d[2] == 0xc0 && d[3] == 0xab)) return m;
        std::vector<Rec> recs; size_t p = 0x18;
        while (p + 0x24 <= n) { Rec r; r.pos = p; r.total = 0x24 + (size_t) u32 (d, p + 0x1c); if (p + r.total > n) break; r.tag[0] = (char) d[p + 3]; r.tag[1] = (char) d[p + 2]; r.tag[2] = (char) d[p + 1]; r.tag[3] = (char) d[p]; recs.push_back (r); p += r.total; }
        if (p != n || recs.empty() || std::strcmp (recs[0].tag, "Song") != 0) return m;       // the records must tile the file exactly
        auto is = [] (const Rec& r, const char* t) { return std::strcmp (r.tag, t) == 0; };
        const double posOriginMidi = 34560.0, posOriginTempo = 38400.0;
        // ---- tempo, signature, markers
        std::map<int, juce::String> markerNames; std::vector<std::pair<int, double>> markerEvents;
        for (auto& r : recs)
        {
            if (is (r, "TxSq"))                                                  // marker names: RTF text keyed by the link id
            {
                const int link = (int) u16 (d, r.pos + 0x0a); juce::String text = juce::String::fromUTF8 ((const char*) d + r.pos + 0x24, (int) std::min<size_t> (r.total - 0x24, 4000));
                const int c = text.indexOf ("\\cf2 "); if (c >= 0) { auto t = text.substring (c + 5); t = t.upToLastOccurrenceOf ("}", false, false); t = t.upToFirstOccurrenceOf ("\\", false, false).trim(); if (t.isNotEmpty()) markerNames[link] = t; }
            }
            if (! is (r, "EvSq")) continue;
            const int role = (int) u16 (d, r.pos + 6); const size_t pay = r.pos + 0x24, end = r.pos + r.total - 16; const bool global = u32 (d, r.pos + 8) == 0;      // the project's own tempo and signature tracks
            if (role == 3 && global && pay + 4 <= end && u32 (d, pay) == 0x60)
                for (size_t o = pay; o + 32 <= end && u32 (d, o) == 0x60; o += 32) { const double tick = (double) u32 (d, o + 4) - posOriginTempo; const double bpm = u32 (d, o + 0x10) / 10000.0; if (bpm >= 10 && bpm <= 999 && (m.tempos.empty() || std::abs (m.tempos.back().second - bpm) > 0.005)) m.tempos.push_back ({ juce::jmax (0.0, tick), bpm }); }
            else if (role == 1 && global && pay + 48 <= r.pos + r.total)
            {
                // 48-byte events: 0x30 = time signature (the first one is the initial signature, later ones are changes), 0x32 = key signature
                bool first = true;
                for (size_t o = pay; o + 32 <= end;)
                {
                    const juce::uint32 type = u32 (d, o); if (type != 0x30 && type != 0x32) break;
                    const size_t step = type == 0x30 ? 48 : 32; const size_t at = o; o += step;
                    if (type != 0x30 || at + 48 > end + 16) continue; const int exp = d[at + 0x0b], num = d[at + 0x0c]; if (exp > 5 || num < 1 || num > 64) continue;
                    if (first) { m.sigNum = num; m.sigDen = 1 << exp; first = false; continue; }
                    SigChange c; c.tick = (double) u32 (d, at + 4) - posOriginTempo; if (c.tick < 0) continue; c.den = 1 << exp; c.num = num; m.sigs.push_back (c);
                }
            }
            else if (role == 0x16 && pay + 48 <= end + 16 && u32 (d, pay) == 0x12)
                for (size_t o = pay; o + 48 <= end && u32 (d, o) == 0x12; o += 48) markerEvents.push_back ({ (int) u32 (d, o + 0x10), (double) u32 (d, o + 4) - posOriginTempo });
        }
        if (! m.tempos.empty()) m.bpm = m.tempos.front().second;
        for (auto& e : markerEvents) m.markers.push_back ({ juce::jmax (0.0, e.second), markerNames.count (e.first) ? markerNames[e.first] : juce::String ("Marker") });
        // ---- arrange rows and their Environment objects
        std::map<juce::uint32, juce::String> envByslot; std::map<juce::uint32, int> envOrd;
        for (auto& r : recs) if (is (r, "Envi")) { juce::String nm; int ord = -1; if (envName (d, r, nm, ord)) { envByslot[u32 (d, r.pos + 8) >> 16] = nm; envOrd[u32 (d, r.pos + 8) >> 16] = ord; } }
        struct RawRow { int link1; Row row; }; std::vector<RawRow> raw;
        for (auto& r : recs) if (is (r, "Trak") && u32 (d, r.pos + 8) == 0x40000 && u16 (d, r.pos + 0x14) == 0 && r.total >= 0x30)
        { RawRow rr; rr.link1 = (int) u16 (d, r.pos + 0x12); rr.row.type = d[r.pos + 0x24]; rr.row.slot = u32 (d, r.pos + 0x2c); rr.row.master = rr.row.type == 3; auto it = envByslot.find (rr.row.slot); if (it != envByslot.end()) { rr.row.name = it->second; rr.row.ordinal = envOrd[rr.row.slot]; } raw.push_back (rr); }
        std::sort (raw.begin(), raw.end(), [] (const RawRow& a, const RawRow& b) { return a.link1 < b.link1; });
        int idx = 0; for (auto& rr : raw) { rr.row.index = idx++; m.rows.push_back (rr.row); }
        // ---- placements (audio 0x24, MIDI 0x20) in the arrange event streams
        for (auto& r : recs)
        {
            if (! is (r, "EvSq") || u16 (d, r.pos + 6) != 0x17 || u32 (d, r.pos + 8) != 0x40000) continue;          // the arrange list
            const size_t pay = r.pos + 0x24, end = r.pos + r.total;
            for (size_t o = pay; o + 80 <= end; o += 16)
            {
                const int st = d[o]; if ((st != 0x20 && st != 0x24) || d[o + 0x17] != 0x89 || d[o + 0x37] != 0x8a) continue;
                const int track = (int) u16 (d, o + 0x14); if (track < 1) continue; const double tick = (double) u32 (d, o + 4) - posOriginMidi;
                if (st == 0x24) m.audioPlaces.push_back ({ track, tick, (int) (u32 (d, o + 0x2c) / 4), (int) u32 (d, o + 0x28) });
                else { juce::uint32 cl = u32 (d, o + 0x20); if (cl == 0) cl = u32 (d, o + 8); m.midiPlaces.push_back ({ track, tick, cl }); }
                o += 64;
            }
        }
        // ---- track automation: EvSq streams of the strip's own object id (slot), each event 16 bytes: head 0x50, +1..+3 and +4 the position (24-bit fraction of a tick, then whole ticks from 38400),
        //      +8 the value as 8.24 fixed point (0..127), +12 the controller number (7 volume, 10 pan), +15 curve flags
        {
            // the automation sequence is an MSeq named "*Automation" whose u16 at +270 is the owning strip's slot (checked on 168 sequences: every one names an arrange row)
            std::set<juce::uint32> rowSlots; for (auto& rw : m.rows) rowSlots.insert (rw.slot);
            std::map<juce::uint32, juce::uint32> ownerOf;
            for (auto& r : recs) if (is (r, "MSeq") && u16 (d, r.pos + 6) == 23 && r.total >= 0x120 && u16 (d, r.pos + 0x34) >= 2 && d[r.pos + 0x36] == '*' && d[r.pos + 0x37] == 'A') ownerOf[u32 (d, r.pos + 8)] = u16 (d, r.pos + 270);
            for (auto& r : recs)
            {
                if (! is (r, "EvSq") || u16 (d, r.pos + 6) != 0x17 || r.total <= 0x24 + 16) continue; auto ow = ownerOf.find (u32 (d, r.pos + 8)); if (ow == ownerOf.end() || ! rowSlots.count (ow->second) || (d[r.pos + 0x24] & 0xf0) != 0x50) continue; const juce::uint32 slot = ow->second;
                for (size_t o = r.pos + 0x24; o + 16 <= r.pos + r.total; o += 16)
                {
                    if ((d[o] & 0xf0) != 0x50 && d[o] != 0xb0 && d[o] != 0xc0 && d[o] != 0xd0 && d[o] != 0xe0) continue;
                    const double tick = ((double) u32 (d, o + 4) - posOriginTempo) + (double) ((d[o + 1] & 0x7f) | d[o + 2] << 8 | d[o + 3] << 16) / 16777216.0, val = (double) u32 (d, o + 8) / 16777216.0;
                    const int head = d[o], pid = (int) u16 (d, o + 12);
                    if (head == 0xb0 || head == 0xc0 || head == 0xd0 || head == 0xe0)
                    {
                        // MIDI-class lane: b0 controller (number in +12), c0 program change, d0 channel pressure, e0 pitch bend (stored relative to the centre, scale not verified, so not carried)
                        if (head == 0xe0) { ++m.bendAutomation; continue; }
                        CtrlEvent c; c.beat = tick / 960.0; c.value = juce::jlimit (0, 127, (int) std::lround (val)); c.number = pid & 0x7f; c.type = head == 0xb0 ? CtrlEvent::CC : (head == 0xc0 ? CtrlEvent::Program : CtrlEvent::ChannelPressure);
                        m.autoCtrl[slot].push_back (c); continue;
                    }
                    // bit 7 of byte 1 marks a relative (+/-) lane: same parameter id, value 64 = no change, scale not verified, so those are counted and not applied (checked with "+/- Volume", "+/- Pan", "+/- Send 1")
                    const bool relative = (d[o + 1] & 0x80) != 0;
                    if (head == 0x50 && relative) ++m.relativeAutomation;
                    else if (head == 0x50 && pid == 7) m.autoVol[slot].push_back ({ tick / 960.0, val });
                    else if (head == 0x50 && pid == 10) m.autoPan[slot].push_back ({ tick / 960.0, val });
                    /* strip parameter ids, each verified by creating that lane in Logic 12.2: 3 solo, 7 volume, 9 mute, 10 pan, 0x1c + n send n level (n = 0..7), 0x38 instrument bypass, 0x39 + n bypass of insert n + 1, 0x48 + n send n mute */
                    else if (head == 0x50 && pid >= 0x1c && pid < 0x24) m.autoSend[slot][pid - 0x1c].push_back ({ tick / 960.0, val });
                    else if (head == 0x50 && (pid == 3 || pid == 9 || (pid >= 0x38 && pid < 0x48) || (pid >= 0x48 && pid < 0x50))) ++m.switchAutomation;
                    else if (head > 0x50 && head <= 0x5f) m.pluginAuto[slot][{ head & 0x0f, pid }].push_back ({ tick / 960.0, val });
                    else ++m.otherAutomation;
                }
            }
        }
        // ---- audio region objects and file references (per-track records; the 0x240000 pool copies are not the placed ones)
        std::map<int, juce::String> fileNames; std::map<int, double> fileRates;
        for (auto& r : recs)
        {
            const juce::uint32 idxv = u32 (d, r.pos + 8);
            if (is (r, "AuFl") && idxv != 0x240000)
            {
                // the file name is UTF-16 text in the payload
                for (size_t o = r.pos + 0x24; o + 8 < r.pos + r.total; o += 2)
                { size_t k = o; juce::String s; while (k + 1 < r.pos + r.total && d[k + 1] == 0 && d[k] >= 0x20 && d[k] < 0x7f) { s += (juce::juce_wchar) d[k]; k += 2; } if (s.length() >= 5 && s.containsChar ('.')) { if ((int) s[0] == s.length() - 1) s = s.substring (1); fileNames[(int) (idxv >> 18)] = s; break; } if (k > o) o = k - 2; }
                for (size_t o = r.pos + 0x24; o + 0x20 < r.pos + r.total; ++o) if (std::memcmp (d + o, "EVAW", 4) == 0) { fileRates[(int) (idxv >> 18)] = (double) u32 (d, o + 0x14); break; }
            }
            if (is (r, "AuRg") && idxv != 0x240000)
            {
                const size_t pay = r.pos + 0x24; AudioReg a; a.trimIn = u32 (d, pay + 6); a.frames = u32 (d, pay + 0x16);
                const size_t nl = u16 (d, pay + 0x4a); if (nl < 200 && pay + 0x4c + nl <= r.pos + r.total) a.name = juce::String::fromUTF8 ((const char*) d + pay + 0x4c, (int) nl);
                for (size_t o = pay + 0x4c + nl; o + 0x20 < r.pos + r.total; ++o) if (std::memcmp (d + o, "EDAF", 4) == 0) { a.fadeIn = u32 (d, o + 0x10); a.fadeOut = u32 (d, o + 0x14); break; }
                if (a.frames > 0) m.audioRegs[(int) (idxv >> 18) * 1000 + (int) (u32 (d, r.pos + 0x0c) >> 16)] = a;
            }
        }
        for (auto& kv : m.audioRegs) { const int fi = kv.first / 1000; if (fileNames.count (fi)) kv.second.file = fileNames[fi]; if (fileRates.count (fi)) kv.second.rate = fileRates[fi]; }
        // ---- MIDI regions: the sequence record carries name and length, its paired event stream the notes and controllers
        std::set<juce::uint32> wanted; for (auto& mp : m.midiPlaces) wanted.insert (mp.cluster << 16);
        for (auto& r : recs)
        {
            const juce::uint32 idxv = u32 (d, r.pos + 8); if (! wanted.count (idxv)) continue;
            if (is (r, "MSeq") && u16 (d, r.pos + 6) == 23)
            {
                auto& reg = m.midiRegs[idxv >> 16]; const size_t nl = u16 (d, r.pos + 0x34);
                if (nl >= 1 && nl < 64 && printableRun (d, r.pos + 0x36, nl)) { reg.name = juce::String::fromUTF8 ((const char*) d + r.pos + 0x36, (int) nl); size_t e = r.pos + 0x36 + nl; juce::uint32 v = u32 (d, e + 60); if ((v > 2000000 && (v & 0xff) == 0) || (v >= 0x10000 && (v & 0xffff) == 0)) v >>= 8; /* length stored shifted left by 8 bits: checked on regions of 1 and 3 bars */ if (v >= 240 && v < 8000000) reg.lengthTicks = v; }
            }
            if (is (r, "EvSq") && u16 (d, r.pos + 6) == 0x17)
            {
                auto& reg = m.midiRegs[idxv >> 16]; const size_t pay = r.pos + 0x24, end = r.pos + r.total - 16; size_t o = pay;
                auto isMarker = [] (int b) { return b == 0x89 || b == 0xa4 || b == 0xa3 || b == 0xa7 || b == 0xbb; };
                while (o + 16 <= end)
                {
                    const size_t head = o; o += 16; size_t unit1 = 0;
                    while (o + 16 <= end && isMarker (d[o + 7])) { if (unit1 == 0 && d[o + 7] == 0x89) unit1 = o; o += 16; }
                    const int st = d[head] & 0xf0; const double pos = (double) u32 (d, head + 4); if (pos >= 5000000 || pos < posOriginTempo - 1) continue;
                    const double beat = (pos - posOriginTempo) / 960.0;
                    if (st == 0x90) { Note nt; nt.pitch = juce::jlimit (0, 127, (int) d[head + 12]); nt.velocity = juce::jlimit (1, 127, (int) d[head + 11]); nt.start = beat; nt.length = juce::jmax (0.03, (unit1 ? (double) u32 (d, unit1 + 12) : 240.0) / 960.0); reg.notes.push_back (nt); }
                    else if (st == 0xb0) { CtrlEvent c; c.type = CtrlEvent::CC; c.number = d[head + 12] & 0x7f; c.value = d[head + 11] & 0x7f; c.beat = beat; reg.ctrl.push_back (c); }
                    else if (st == 0xe0) { CtrlEvent c; c.type = CtrlEvent::PitchBend; c.beat = beat; c.value = ((d[head + 12] & 0x7f) << 7) | (d[head + 11] & 0x7f); reg.ctrl.push_back (c); }
                    else if (st == 0xd0) { CtrlEvent c; c.type = CtrlEvent::ChannelPressure; c.beat = beat; c.value = d[head + 11] & 0x7f; reg.ctrl.push_back (c); }
                }
            }
        }
        m.ok = ! m.rows.empty(); return m;
    }
}
