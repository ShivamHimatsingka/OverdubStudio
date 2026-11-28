#pragma once
// Logic Pro and GarageBand packages: the channel strips and the plug-ins on them.
// ProjectData is a proprietary container. What was worked out from real Logic and GarageBand projects (with the entropy and byte analysis tools of REA):
//   - it is not compressed or encrypted (entropy about 4 bits per byte);
//   - a channel strip is a record tagged "AuCO" (stored reversed as OCuA): after the tag come padding and the strip's name;
//   - the plug-in inserts of a strip are records tagged "AuCU" (UCuA) inside the strip's record;
//   - a third-party Audio Unit insert holds its name, then its manufacturer, type and subtype as reversed four-character codes, then its saved state as embedded XML
//     property lists (the Audio Unit's ClassInfo, which is exactly what this app's plug-in host loads);
//   - an Apple effect insert holds the effect's name as a length-prefixed string; its settings are an Apple binary state that is not readable, so those effects come
//     across with their default settings.
// Regions, MIDI and automation are in other record types that are not decoded yet.

#include "ImportLogicSpec.h"
#include "LogicPluginParams.h"   // id -> parameter name for the plug-in lanes (Logic's own control-surface lists)

namespace Foreign::Logic
{
    struct Insert { juce::String name; Foreign::ForeignPlugin plugin; juce::String appleEffect; juce::String settings; };   // settings: "id=value;" for the built-in effect (real units read from Logic's saved plug-in state)
    struct SendRef { size_t targetBegin = 0; int level = 0; int bus = 0; int slot = 0; };   // slot: send slot number 0..7 (the number the send automation lane ids 0x1c + slot refer to)
    struct Strip { juce::String name; std::vector<Insert> inserts; float volume = -1.0f, pan = 0.0f; bool hasMix = false, mute = false, solo = false; size_t begin = 0; std::vector<SendRef> sends; };

    /** Logic's channel fader value (0..127; checked against the dB readouts of a real project: dB = 40 * log10 (value / 90), so 90 is 0 dB and 127 is +6 dB) as the linear gain this app stores (its limit is 1.4). */
    inline float faderGain (int v) { return v <= 0 ? 0.0f : (float) juce::jmin (1.4, std::pow (v / 90.0, 2.0)); }

    inline juce::String reversed4 (const char* p) { char c[5] = { p[3], p[2], p[1], p[0], 0 }; return juce::String::fromUTF8 (c, 4); }
    inline bool printable (unsigned char c) { return c >= 0x20 && c < 0x7f; }

    /** The table of Apple effects by the start of the name Logic stores (it cuts long names), mapped to this app's effects of the same name. */
    inline juce::String appleEffectFor (const juce::String& s)
    {
        static const std::vector<std::pair<const char*, const char*>> table = {
            { "Channel EQ", "EQ" }, { "Compressor", "Compressor" }, { "Limiter", "Limiter" }, { "Adaptive Limiter", "Adaptive Limiter" }, { "Noise Gate", "Noise Gate" }, { "DeEsser", "DeEsser" }, { "Expander", "Expander" }, { "Enveloper", "Enveloper" }, { "Multipressor", "Multipressor" },
            { "ChromaVerb", "ChromaVerb" }, { "Space D", "Space Designer" }, { "PlatinumVerb", "PlatinumVerb" }, { "EnVerb", "EnVerb" }, { "Echo", "Echo" }, { "Stereo D", "Stereo Delay" }, { "Tape D", "Tape Delay" }, { "Delay D", "Delay Designer" },
            { "Chorus", "Chorus" }, { "Ensemble", "Ensemble" }, { "Flanger", "Flanger" }, { "Phaser", "Phaser" }, { "Microphaser", "Microphaser" }, { "Tremolo", "Tremolo" }, { "Rotor", "Rotor Cabinet" }, { "Scanner", "Scanner Vibrato" },
            { "Overdrive", "Overdrive" }, { "Distortion II", "Distortion II" }, { "Distortion", "Distortion" }, { "Clip D", "Clip Distortion" }, { "Bitcrusher", "Bitcrusher" }, { "AutoFilter", "AutoFilter" }, { "Fat EQ", "Fat EQ" }, { "Single Band", "Single Band EQ" }, { "Match EQ", "Match EQ" },
            { "Pitch S", "Pitch Shifter" }, { "Pitch C", "Pitch Correction" }, { "Vocal T", "Vocal Transformer" }, { "Amp Designer", "Amp Designer" }, { "Bass Amp", "Bass Amp Designer" }, { "Pedalboard", "Pedalboard" },
            { "Exciter", "Exciter" }, { "SubBass", "SubBass" }, { "Gain", "Gain" }, { "Direction", "Directional Mixer" }, { "Stereo S", "Stereo Spread" }, { "Binaural", "Binaural Panner" }, { "Spektral", "Spektral Gate" }, { "Denoiser", "Denoiser" }, { "Tuner", "Tuner" } };
        for (auto& e : table) if (s.startsWith (e.first)) return e.second;
        return {};
    }

    /** The settings of a Logic Compressor or Channel EQ as "id=value;" for this app's effect of the same name, read from the plug-in's saved state: a "GAMETSPP" block (g = its start) whose floats begin 16 bytes in, one per
        parameter id (the ids of Logic's own lists), in real units. Checked by moving the Compressor knobs in Logic (the block followed every knob) and on 475 Compressor and 171 Channel EQ instances in real projects
        (every value inside its range). Returns empty when the block is too short or a value is out of range. Channel EQ slopes are an enumeration that is not decoded, so they are left at the default. */
    inline juce::String logicBlockState (const juce::String& effect, const unsigned char* d, size_t g, size_t e, const juce::String& logicName = {})
    {
        auto f = [&] (int id) -> double { const size_t o = g + 16 + 4 * (size_t) id; float v = 0; if (o + 4 <= e) std::memcpy (&v, d + o, 4); return (double) v; };
        auto num = [] (double v) { return juce::String (v); };
        if (effect == "Compressor")
        {
            if (g + 16 + 4 * 25 > e) return {};
            const double thr = f (0), ratio = f (1), att = f (2), rel = f (3), gain = f (4), mix = f (24);
            if (! (thr >= -90 && thr <= 6 && ratio >= 1 && ratio <= 100 && att >= 0 && att <= 1000 && rel >= 0 && rel <= 10000 && mix >= 0 && mix <= 100)) return {};
            return "threshold=" + num (juce::jlimit (-60.0, 0.0, thr)) + ";ratio=" + num (juce::jlimit (1.0, 20.0, ratio)) + ";attack=" + num (juce::jlimit (0.1, 200.0, att)) + ";release=" + num (juce::jlimit (5.0, 2000.0, rel)) + ";makeup=" + num (juce::jlimit (0.0, 24.0, gain)) + ";mix=" + num (mix) + ";";
        }
        if (effect == "EQ")
        {
            if (g + 16 + 4 * 33 > e) return {};
            bool sane = true; for (int b : { 5, 9, 13, 17, 21, 25, 1, 29 }) sane = sane && f (b) >= 10 && f (b) <= 30000; for (int b : { 6, 10, 14, 18, 22, 26 }) sane = sane && std::abs (f (b)) <= 30; for (int b : { 11, 15, 19, 23 }) sane = sane && f (b) >= 0.05 && f (b) <= 100;
            for (int b : { 0, 4, 8, 12, 16, 20, 24, 28 }) sane = sane && (f (b) == 0.0 || f (b) == 1.0);
            if (! sane) return {};
            auto gain = [&] (int on, int id) { return f (on) > 0.5 ? juce::jlimit (-18.0, 18.0, f (id)) : 0.0; };   // a band that is off keeps its numbers, so it is neutral here
            juce::String r; r << "lowcut=" << num (f (0) > 0.5 ? juce::jlimit (20.0, 1000.0, f (1)) : 20.0) << ";highcut=" << num (f (28) > 0.5 ? juce::jlimit (1000.0, 20000.0, f (29)) : 20000.0) << ";";
            r << "lowfreq=" << num (juce::jlimit (40.0, 600.0, f (5))) << ";lowgain=" << num (gain (4, 6)) << ";highfreq=" << num (juce::jlimit (1500.0, 16000.0, f (25))) << ";highgain=" << num (gain (24, 26)) << ";";
            const double lo[4] = { 100, 200, 200, 200 }, hi[4] = { 8000, 16000, 16000, 16000 };
            for (int k = 0; k < 4; ++k) r << "m" << (k + 1) << "freq=" << num (juce::jlimit (lo[k], hi[k], f (9 + 4 * k))) << ";m" << (k + 1) << "gain=" << num (gain (8 + 4 * k, 10 + 4 * k)) << ";m" << (k + 1) << "q=" << num (juce::jlimit (0.3, 8.0, f (11 + 4 * k))) << ";";
            return r;
        }
        // the other Apple effects: Logic's parameter -> the parameter of this app's effect with the same name and unit (Overdub's ranges and units follow Logic's; the value is clamped to the range here).
        // Only parameters whose meaning and unit were checked against real projects are listed: the value ranges seen in the projects fit the Logic parameter named in the table.
        struct P { int id; const char* odId; double lo, hi; }; struct M { const char* effect; const char* nameStart; std::vector<P> p; };
        static const std::vector<M> maps = {
            { "Limiter", "Limiter", { { 0, "gain", -20, 20 }, { 1, "lookahead", 0, 10 }, { 3, "release", 2, 2000 }, { 4, "ceiling", -10, 1 }, { 6, "truepeak", 0, 1 } } },
            { "Noise Gate", "Noise Gate", { { 0, "threshold", -100, 0 }, { 1, "hysteresis", -20, 0 }, { 2, "reduction", -100, 0 }, { 3, "attack", 0, 100 }, { 4, "hold", 0, 1000 }, { 5, "release", 0, 10000 }, { 6, "highcut", 20, 20000 }, { 7, "lowcut", 20, 20000 }, { 8, "lookahead", 0, 20 } } },
            { "Expander", "Expander", { { 0, "threshold", -50, 0 }, { 1, "ratio", 0.5, 1 }, { 2, "attack", 0, 200 }, { 3, "release", 2, 2000 }, { 4, "gain", -50, 20 }, { 7, "autogain", 0, 1 } } },
            { "Chorus", "Chorus", { { 0, "mix", 0, 100 }, { 1, "intensity", 0, 100 }, { 2, "rate", 0, 20 } } },
            { "Flanger", "Flanger", { { 0, "mix", 0, 100 }, { 1, "intensity", 0, 100 }, { 2, "rate", 0.02, 10 }, { 3, "feedback", -95, 95 } } },
            { "Tremolo", "Tremolo", { { 0, "depth", 0, 100 }, { 2, "symmetry", 0, 100 }, { 3, "smoothing", 0, 100 }, { 6, "offset", 0, 360 } } },
            { "Bitcrusher", "Bitcrusher", { { 0, "drive", 0, 50 }, { 1, "clip", -20, 0 }, { 3, "resolution", 1, 24 }, { 4, "downsampling", 1, 40 }, { 5, "mix", 0, 100 } } },
            { "Gain", "Gain", { { 2, "balance", -100, 100 }, { 4, "gain", -36, 24 }, { 5, "invert", 0, 1 } } },
            { "Exciter", "Exciter", { { 0, "freq", 800, 12000 } } },
            { "DeEsser", "DeEsser 2", { { 0, "maxreduction", 0, 25 }, { 1, "threshold", -60, 0 }, { 3, "frequency", 1200, 12000 } } },
            { "ChromaVerb", "ChromaVerb", { { 0, "dry", 0, 100 }, { 1, "wet", 0, 100 }, { 3, "predelay", 0, 250 }, { 5, "decay", 0.3, 100 }, { 7, "attack", 0, 100 }, { 8, "size", 0, 100 }, { 9, "density", 0, 100 }, { 10, "distance", 0, 100 }, { 15, "freeze", 0, 1 } } } };
        for (auto& m : maps)
            if (effect == m.effect && logicName.startsWith (m.nameStart))
            {
                const size_t count = g + 16 > e ? 0 : (size_t) std::min<juce::uint32> ((juce::uint32) 4000, [&] { juce::uint32 nb = 0; if (g + 12 <= e) std::memcpy (&nb, d + g + 8, 4); return nb > 8 ? (nb - 8) / 4 : 0u; }());
                juce::String r;
                for (auto& q : m.p)
                {
                    if ((size_t) q.id >= count || g + 16 + 4 * (size_t) (q.id + 1) > e) continue;
                    const double v = f (q.id); if (! std::isfinite (v) || std::abs (v) > 1.0e6) continue;
                    r << q.odId << "=" << num (juce::jlimit (q.lo, q.hi, v)) << ";";
                }
                return r;
            }
        return {};
    }

    inline std::vector<Strip> readStrips (const juce::File& projectData)
    {
        std::vector<Strip> out; juce::MemoryBlock all; if (! projectData.loadFileAsData (all) || all.getSize() < 64) return out;
        const auto* d = (const unsigned char*) all.getData(); const size_t n = all.getSize();
        if (! (d[0] == 0x23 && d[1] == 0x47 && d[2] == 0xc0 && d[3] == 0xab)) return out;                 // the container's magic
        auto find = [&] (const char* tag, size_t from, size_t to) { for (size_t i = from; i + 4 <= to; ++i) if (d[i] == (unsigned char) tag[0] && d[i + 1] == (unsigned char) tag[1] && d[i + 2] == (unsigned char) tag[2] && d[i + 3] == (unsigned char) tag[3]) return (long) i; return -1L; };
        std::vector<size_t> strips; for (size_t i = 0; i + 4 <= n; ++i) if (d[i] == 'O' && d[i + 1] == 'C' && d[i + 2] == 'u' && d[i + 3] == 'A') strips.push_back (i);
        for (size_t si = 0; si < strips.size(); ++si)
        {
            const size_t a = strips[si], b = si + 1 < strips.size() ? strips[si + 1] : n; Strip st; st.begin = a;
            // the name: the first printable run after the tag that is not itself a tag
            for (size_t i = a + 4; i < juce::jmin (b, a + 220); ++i)
                if (printable (d[i])) { size_t j = i; while (j < b && printable (d[j])) ++j; if (j - i >= 3 && ! (j - i == 4 && d[i] == 'U')) { st.name = juce::String::fromUTF8 ((const char*) d + i, (int) (j - i)).trim(); break; } i = j; }
            if (b - a > 160 && d[a + 96] == 0x20) { st.volume = faderGain (d[a + 121]); st.pan = juce::jlimit (-1.0f, 1.0f, ((int) d[a + 125] - 64) / 63.0f); st.hasMix = true; st.mute = (d[a + 126] & 1) != 0; st.solo = d[a + 124] == 1; }
            std::vector<size_t> ins; for (size_t i = a + 4; i + 4 <= b; ++i) if (d[i] == 'U' && d[i + 1] == 'C' && d[i + 2] == 'u' && d[i + 3] == 'A') ins.push_back (i);
            for (size_t k = 0; k < ins.size(); ++k)
            {
                const size_t u = ins[k], e = k + 1 < ins.size() ? ins[k + 1] : b; Insert in;
                // third-party AU: name, 00, three reversed codes, 00
                for (size_t p = u + 4; p + 20 < juce::jmin (e, u + 420); ++p)
                {
                    if (d[p] != 0 || ! (printable (d[p - 1]))) continue;
                    bool codes = true; for (int q = 1; q <= 12; ++q) if (! printable (d[p + q])) { codes = false; break; } if (! codes || d[p + 13] != 0) continue;
                    size_t s0 = p; while (s0 > u + 4 && printable (d[s0 - 1])) --s0; if (p - s0 < 3 || p - s0 > 60) continue;
                    in.name = juce::String::fromUTF8 ((const char*) d + s0, (int) (p - s0)).trim(); auto& fp = in.plugin; fp.format = "AU"; fp.name = in.name;
                    const auto mfr = reversed4 ((const char*) d + p + 1), type = reversed4 ((const char*) d + p + 5), sub = reversed4 ((const char*) d + p + 9); fp.au = type + "/" + sub + "/" + mfr; fp.instrument = type == "aumu"; break;
                }
                if (in.plugin.au.isNotEmpty())
                {
                    // the first embedded property list that is an Audio Unit ClassInfo (has "type" and "manufacturer") is the plug-in's saved state
                    for (size_t p = u; p + 6 < e; ++p)
                        if (d[p] == '<' && d[p + 1] == '?' && d[p + 2] == 'x' && d[p + 3] == 'm' && d[p + 4] == 'l')
                        {
                            const long end = find ("</plist>", p, e); if (end < 0) break;
                            const juce::String xmlText = juce::String::fromUTF8 ((const char*) d + p, (int) (end + 8 - (long) p));
                            if (xmlText.contains ("<key>manufacturer</key>") && xmlText.contains ("<key>subtype</key>")) { in.plugin.state.append (d + p, (size_t) (end + 8 - (long) p)); in.plugin.stateKind = Foreign::ForeignPlugin::AuClassInfo; break; }
                            p = (size_t) end;
                        }
                }
                else
                {
                    // an Apple effect: a printable run in the first part of the record that starts like one of its names
                    for (size_t p = u + 4; p + 4 < juce::jmin (e, u + 400) && in.appleEffect.isEmpty(); ++p)
                        if (printable (d[p])) { size_t j = p; while (j < e && printable (d[j])) ++j; if (j - p >= 4) { const auto s = juce::String::fromUTF8 ((const char*) d + p, (int) (j - p)); const auto eff = appleEffectFor (s); if (eff.isNotEmpty()) { in.appleEffect = eff; in.name = s; } } p = j; }
                }
                if (in.appleEffect.isNotEmpty() && (in.appleEffect != "EQ" || in.name.startsWith ("Channel EQ")))
                {
                    // Logic's own plug-ins save their state as a "GAMETSPP" block of 32-bit floats in real units, in parameter-id order (see logicBlockState)
                    long g = -1; for (size_t q = u; q + 8 <= e; ++q) if (std::memcmp (d + q, "GAMETSPP", 8) == 0) { g = (long) q; break; }
                    if (g >= 0) in.settings = logicBlockState (in.appleEffect, d, (size_t) g, e, in.name);
                }
                if (in.plugin.au.isNotEmpty() || in.appleEffect.isNotEmpty()) st.inserts.push_back (std::move (in));
            }
            // send slots: 112-byte "AuCU" records with 0x48 at +36 and a slot number below 8: +53 = level (0..127, same law as the fader), +56 = bus number + 1, +96..111 = the UUID of the receiving
            // channel strip, which also sits in the first 420 bytes of that strip's own record
            for (size_t u : ins)
                if (u + 112 <= b && d[u + 36] == 0x48 && d[u + 37] == 0 && d[u + 18] < 8 && d[u + 56] >= 2)
                {
                    size_t target = 0; for (size_t sj = 0; sj < strips.size() && target == 0; ++sj) { const size_t aj = strips[sj]; if (aj == a) continue; for (size_t q = aj; q + 16 <= juce::jmin (n, aj + 440); ++q) if (std::memcmp (d + q, d + u + 96, 16) == 0) { target = aj; break; } }
                    if (target != 0) st.sends.push_back ({ target, d[u + 53], (int) d[u + 56] - 1, (int) d[u + 18] });
                }
            if (! st.inserts.empty() || ! st.sends.empty() || (st.hasMix && b - a > 250 && ! st.name.startsWith ("Output") && (st.mute || st.solo || std::abs (st.volume - 1.0f) > 0.01f || std::abs (st.pan) > 0.01f) && st.volume > 0.001f && ! st.name.startsWith ("Input"))) out.push_back (std::move (st));
        }
        return out;
    }

    // ---- MIDI note streams. Decoded from real projects (see ref/logic_projectdata_notes.md):
    // an "EvSq" record is: tag, u16 version, u16 subtype, ..., u32 stream length at +28, then the stream from +36. The stream is made of 16-byte units.
    // A unit whose byte 7 is one of 0x89 0xa4 0xa3 0xa7 0xbb extends the event before it; any other unit starts a new event.
    // A note-on event starts with 0x9n (n = channel): bytes 4..7 = position in ticks (960 per quarter note), byte 11 = pitch, byte 12 = velocity;
    // its 0x89 extension holds the length in ticks at bytes 12..15.
    struct MidiStream { juce::String name; std::vector<Note> notes; double firstBeat = 0, lastBeat = 0, startBeat = 0, lengthBeats = 0; bool placed = false; };

    inline std::vector<MidiStream> readMidi (const juce::File& projectData)
    {
        std::vector<MidiStream> out; juce::MemoryBlock all; if (! projectData.loadFileAsData (all) || all.getSize() < 64) return out;
        const auto* d = (const unsigned char*) all.getData(); const size_t n = all.getSize();
        auto u32 = [&] (size_t o) { return (juce::uint32) d[o] | (juce::uint32) d[o + 1] << 8 | (juce::uint32) d[o + 2] << 16 | (juce::uint32) d[o + 3] << 24; };
        juce::String lastName; double lastStart = 0, lastLen = 0; bool lastPlaced = false;
        auto fld = [&] (size_t o) { if (o + 4 > n) return (juce::uint32) 0; juce::uint32 v = (juce::uint32) d[o] | (juce::uint32) d[o + 1] << 8 | (juce::uint32) d[o + 2] << 16 | (juce::uint32) d[o + 3] << 24; if (v > 2000000 && (v & 0xff) == 0) v >>= 8; return v; };
        for (size_t i = 0; i + 40 < n; ++i)
        {
            if (std::memcmp (d + i, "qeSM", 4) == 0)                      // a MIDI sequence: its name is the length-prefixed string after the header
            {
                for (size_t k = i + 40; k < juce::jmin (n, i + 120); ++k)
                    if (d[k + 1] == 0 && d[k] >= 2 && d[k] < 40 && d[k + 2] >= 0x20 && d[k + 2] < 0x7f) { lastName = juce::String::fromUTF8 ((const char*) d + k + 2, (int) d[k]).trim(); const size_t e = k + 2 + d[k]; const double st = fld (e + 224) / 960.0, ln = fld (e + 60) / 960.0; lastPlaced = ln >= 1.0 && ln < 8000.0 && st < 8000.0; lastStart = st; lastLen = ln; break; }
                continue;
            }
            if (std::memcmp (d + i, "qSvE", 4) != 0) continue;
            const juce::uint32 ver = d[i + 4] | (d[i + 5] << 8), len = u32 (i + 28); if (ver != 1 || len > 8000000 || i + 36 + (size_t) len > n) continue;
            MidiStream ms; ms.name = lastName; ms.startBeat = lastStart; ms.lengthBeats = lastLen; ms.placed = lastPlaced; size_t p = i + 36; const size_t end = p + len; bool havePrev = false; juce::int64 pos = 0; int pitch = 0, vel = 0; bool note = false;
            auto flush = [&] (juce::int64 lenTicks) { if (note && pos < 5000000) { Note nt; nt.pitch = juce::jlimit (0, 127, pitch); nt.velocity = juce::jlimit (1, 127, vel); nt.start = ((double) pos - 38400.0) / 960.0; nt.length = juce::jmax (0.03, (double) lenTicks / 960.0); ms.notes.push_back (nt); } note = false; };
            juce::int64 pendingLen = 0;
            while (p + 16 <= end)
            {
                const auto* u = d + p; p += 16; const int mk = u[7];
                if (havePrev && (mk == 0x89 || mk == 0xa4 || mk == 0xa3 || mk == 0xa7 || mk == 0xbb)) { if (mk == 0x89 && note) pendingLen = u32 ((size_t) (u - d) + 12); continue; }
                flush (pendingLen); pendingLen = 0; havePrev = true;
                if ((u[0] & 0xf0) == 0x90) { note = true; pos = u32 ((size_t) (u - d) + 4); pitch = u[11]; vel = u[12]; }
            }
            flush (pendingLen);
            if (! ms.notes.empty()) { std::sort (ms.notes.begin(), ms.notes.end(), [] (const Note& a, const Note& b) { return a.start < b.start; }); ms.firstBeat = ms.notes.front().start; for (auto& nt : ms.notes) ms.lastBeat = juce::jmax (ms.lastBeat, nt.start + nt.length); out.push_back (std::move (ms)); }
            i += 36 + len - 1;
        }
        return out;
    }

    /** Audio regions: "MSeq" records named "RBA Sequence"; same start/length fields as MIDI regions (see ref/logic_projectdata_notes.md). */
    inline std::vector<AudioPlacement> audioPlacements (const juce::File& projectData)
    {
        std::vector<AudioPlacement> out; juce::MemoryBlock all; if (! projectData.loadFileAsData (all) || all.getSize() < 64) return out;
        const auto* d = (const unsigned char*) all.getData(); const size_t n = all.getSize();
        auto fld = [&] (size_t o) { if (o + 4 > n) return (juce::uint32) 0; juce::uint32 v = (juce::uint32) d[o] | (juce::uint32) d[o + 1] << 8 | (juce::uint32) d[o + 2] << 16 | (juce::uint32) d[o + 3] << 24; if (v > 2000000 && (v & 0xff) == 0) v >>= 8; return v; };
        for (size_t i = 0; i + 130 < n; ++i)
        {
            if (std::memcmp (d + i, "qeSM", 4) != 0) continue;
            for (size_t k = i + 40; k < juce::jmin (n - 8, i + 120); ++k)
                if (d[k + 1] == 0 && d[k] == 12 && std::memcmp (d + k + 2, "RBA Sequence", 12) == 0)
                {
                    const size_t e = k + 2 + 12; const double st = fld (e + 224) / 960.0, ln = fld (e + 60) / 960.0;
                    if (ln >= 0.25 && ln < 8000.0 && st < 8000.0) out.push_back ({ st, ln });
                    break;
                }
        }
        return out;
    }

    /** Adds the channel strips that carry plug-ins as tracks with their insert chains; returns how many plug-ins were carried over. */
    using SendLanes = std::map<int, std::map<int, std::vector<std::pair<double, double>>>>;   // track id -> send slot -> (beat, raw 0..127)
    inline int attach (Song& s, const juce::File& pkg, const juce::KnownPluginList* known, juce::StringArray& notes, const std::map<size_t, int>* preMatched, bool specMode, const SendLanes* sendLanes)
    {
        juce::File pd = pkg.getChildFile ("Alternatives").getChildFile ("000").getChildFile ("ProjectData"); if (! pd.existsAsFile()) pd = pkg.getChildFile ("Alternatives").getChildFile ("000").getChildFile ("projectData");
        int midiTracks = 0, midiNotes = 0; const size_t firstMidiTrack = s.tracks.size();
        if (! specMode) for (auto& ms : readMidi (pd))
        {
            if (ms.name.containsIgnoreCase ("Automation Root") || ms.notes.size() < 2) continue;
            Track t; t.id = s.newId(); t.kind = Track::Instrument; t.name = ms.name.isNotEmpty() ? ms.name : "MIDI"; t.colour = (int) s.tracks.size() % 8;
            Region r; r.id = s.newId(); r.name = t.name;
            if (ms.placed) { r.start = ms.startBeat; r.length = ms.lengthBeats; if (ms.lastBeat > r.length) r.length = std::ceil (ms.lastBeat / 4.0) * 4.0; }
            else { const double shift = std::floor (juce::jmax (0.0, ms.firstBeat) / 4.0) * 4.0; r.start = shift; r.length = juce::jmax (4.0, std::ceil ((ms.lastBeat - shift) / 4.0) * 4.0); }
            const double shiftNotes = ms.placed ? 0.0 : r.start;
            for (auto nt : ms.notes) { if (nt.start < -0.001) continue; nt.id = s.newId(); nt.start = juce::jmax (0.0, nt.start - shiftNotes); r.notes.push_back (nt); }
            midiNotes += (int) r.notes.size(); t.regions.push_back (std::move (r)); s.tracks.push_back (std::move (t)); ++midiTracks;
        }
        if (midiTracks > 0) notes.add (juce::String (midiNotes) + " MIDI notes in " + juce::String (midiTracks) + " MIDI regions were decoded (position, pitch, velocity, length). Region start and length were decoded from the region's record (checked against a project's Tracks window); where that record has an unfamiliar layout the region is placed at the bar of its first note instead. Controllers, pitch bend and the instrument assignment are not carried.");
        auto strips = readStrips (pd); if (strips.empty()) return midiTracks;
        Foreign::PluginMapper mapper (known); int carried = 0, withState = 0, apple = 0, appleSet = 0, merged = 0, mixApplied = 0, sendsMade = 0, sendLanesApplied = 0; std::map<size_t, int> idOfBegin; std::set<juce::String> missing;
        // Logic names its software-instrument channel strips "Inst 1", "Inst 2" ... in the order of the instrument tracks; when there are as many as MIDI tracks were decoded they are
        // taken to belong together (same order), and the strip's plug-ins, fader and pan go onto the MIDI track.
        std::vector<size_t> instStrips;
        for (int want = 1; want <= (int) (s.tracks.size() - firstMidiTrack); ++want)          // "Inst 1" .. "Inst M" for the M decoded MIDI tracks
            for (size_t i = 0; i < strips.size(); ++i) if (strips[i].name == "Inst " + juce::String (want)) { instStrips.push_back (i); break; }
        std::vector<size_t> midiIdx; for (size_t i = firstMidiTrack; i < s.tracks.size(); ++i) midiIdx.push_back (i);
        const bool mergeInst = ! instStrips.empty() && instStrips.size() == midiIdx.size();
        for (size_t si = 0; si < strips.size(); ++si)
        {
            auto& st = strips[si]; Track made; Track* tp = &made;
            if (st.name.startsWith ("Output") && ! st.inserts.empty()) { Track mt; mt.id = -1; for (auto& in : st.inserts) { if (in.appleEffect.isNotEmpty()) { s.masterFx.push_back ({ in.appleEffect, juce::String (Builtin::prefix) + in.appleEffect, in.settings }); ++carried; ++apple; } else { auto m = mapper.map (in.plugin); if (m.kind == Foreign::MapResult::Installed) { s.masterFx.push_back (m.slot); ++carried; if (m.stateLoaded) ++withState; } else missing.insert (in.name); } } continue; }
            const auto it = std::find (instStrips.begin(), instStrips.end(), si);
            const auto pm = preMatched != nullptr ? preMatched->find (st.begin) : std::map<size_t, int>::const_iterator();
            const bool pre = preMatched != nullptr && pm != preMatched->end() && s.track (pm->second) != nullptr;
            const bool toMidi = pre || (mergeInst && it != instStrips.end());
            if (pre) { tp = s.track (pm->second); ++merged; }
            else if (toMidi) { tp = &s.tracks[midiIdx[(size_t) (it - instStrips.begin())]]; ++merged; }
            else { made.id = s.newId(); made.kind = st.name.startsWith ("Aux ") ? Track::Bus : Track::Audio; made.name = st.name.isNotEmpty() ? st.name : "Channel"; made.colour = (int) s.tracks.size() % 8; }
            Track& t = *tp; idOfBegin[st.begin] = t.id;
            if (st.hasMix) { t.volume = st.volume; t.pan = st.pan; t.mute = st.mute; t.solo = st.solo; ++mixApplied; }
            for (auto& in : st.inserts)
            {
                if (in.appleEffect.isNotEmpty()) { t.fx.push_back ({ in.appleEffect, juce::String (Builtin::prefix) + in.appleEffect, in.settings }); ++carried; ++apple; if (in.settings.isNotEmpty()) ++appleSet; continue; }
                auto m = mapper.map (in.plugin);
                if (m.kind == Foreign::MapResult::Installed) { if (in.plugin.instrument && ! t.hasInstrument) { t.kind = toMidi ? t.kind : Track::Instrument; t.hasInstrument = true; t.instrument = m.slot; } else t.fx.push_back (m.slot); ++carried; if (m.stateLoaded) ++withState; }
                else missing.insert (in.name);
            }
            if (! toMidi && (! t.fx.empty() || t.hasInstrument || st.hasMix || ! st.sends.empty())) s.tracks.push_back (std::move (made)); else if (! toMidi) idOfBegin.erase (st.begin);
        }
        for (auto& st : strips)                                          // sends: each one to the bus track that stands for the receiving Aux strip
        {
            if (st.sends.empty() || ! idOfBegin.count (st.begin)) continue; auto* from = s.track (idOfBegin[st.begin]); if (from == nullptr) continue;
            for (auto& sr : st.sends) { auto it = idOfBegin.find (sr.targetBegin); if (it == idOfBegin.end()) continue; auto* to = s.track (it->second); if (to == nullptr || to->kind != Track::Bus) continue; from->sends.push_back ({ it->second, faderGain (sr.level) > 1.4f ? 1.4f : faderGain (sr.level), false }); ++sendsMade;
                // send level automation: lane id 0x1c + slot, value on the same 0..127 law as the fader (a send level of 0 stores 0.0; checked by creating the lane for send 1 and 2 in Logic)
                if (sendLanes != nullptr) if (auto lt = sendLanes->find (from->id); lt != sendLanes->end()) if (auto ls = lt->second.find (sr.slot); ls != lt->second.end() && ! ls->second.empty())
                {
                    SendAuto sa; sa.bus = it->second; for (auto& pt : ls->second) sa.pts.push_back ({ juce::jmax (0.0, pt.first), SessionImport::gainToFader (std::min (1.4, (pt.second / 90.0) * (pt.second / 90.0))) });
                    std::stable_sort (sa.pts.begin(), sa.pts.end(), [] (const AutoPoint& x, const AutoPoint& y) { return x.beat < y.beat; }); from->sendAuto.push_back (std::move (sa)); ++sendLanesApplied;
                } }
        }
        notes.add (juce::String ((int) strips.size()) + " channel strips with plug-ins were read from the project: " + juce::String (carried) + " plug-ins carried over (" + juce::String (apple) + " Apple effects (" + juce::String (appleSet) + " with their saved settings read; the others with default settings), " + juce::String (withState) + " third-party Audio Units with their saved settings). They sit on tracks named after their channel strips" + juce::String (merged > 0 ? "; " + juce::String (merged) + " instrument strips were matched to the MIDI tracks in order (Logic's own track names are not decoded), with their fader, pan, mute and solo." : ".") + (sendsMade > 0 ? " " + juce::String (sendsMade) + " sends were recreated (target bus and level)." : juce::String()));
        if (sendLanesApplied > 0) notes.add (juce::String (sendLanesApplied) + " send level automation lanes were carried (lane ids 0x1c + send slot).");
        if (! missing.empty()) { juce::StringArray a; for (auto& m : missing) a.add (m); notes.add ("Not installed here: " + a.joinIntoString (", ") + "."); }
        return carried;
    }

    /** The whole project from the record model: tempo and meter maps, markers, the arrange rows in order with their names, audio and MIDI regions placed on their rows, mixer settings, sends and inserts. */
    inline bool importSpec (Song& s, const juce::File& pkg, const juce::KnownPluginList* known, juce::StringArray& notes, double projectRate)
    {
        juce::File pd = pkg.getChildFile ("Alternatives").getChildFile ("000").getChildFile ("ProjectData"); if (! pd.existsAsFile()) return false;
        auto m = Spec::parse (pd); { int nonMaster = 0; for (auto& rw : m.rows) nonMaster += rw.master ? 0 : 1; if (! m.ok || (m.audioPlaces.empty() && m.midiPlaces.empty() && nonMaster == 0)) return false; }
        const double ppq = 960.0; s.tempo = juce::jlimit (20.0, 400.0, m.bpm); s.sigNum = m.sigNum; s.sigDen = m.sigDen;
        for (size_t i = 1; i < m.tempos.size(); ++i) s.tempoPoints.push_back ({ m.tempos[i].first / ppq, juce::jlimit (20.0, 400.0, m.tempos[i].second), false });
        { double prevTick = 0, barTicks = ppq * 4.0 * m.sigNum / m.sigDen; int prevBar = 0;
          for (auto& c : m.sigs) { const int bar = prevBar + (int) std::lround ((c.tick - prevTick) / barTicks); if (bar > 0) { SigPoint sp; sp.bar = bar; sp.num = c.num; sp.den = c.den; s.sigPoints.push_back (sp); } prevBar = bar; prevTick = c.tick; barTicks = ppq * 4.0 * c.num / c.den; } }
        for (auto& mk : m.markers) { Marker k; k.id = s.newId(); k.beat = mk.first / ppq; k.name = mk.second; s.markers.push_back (k); }
        const double bps = s.tempo / 60.0; double maxEnd = 16; int audioN = 0, midiN = 0, notesN = 0, ctrlN = 0, missingFiles = 0;
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        // rows -> tracks
        std::map<int, int> trackOfRow;                                      // placement track number (1-based) -> index in s.tracks
        std::vector<int> instRows, audioRows;
        for (auto& row : m.rows)
        {
            if (row.master) continue; const int tn = row.index + 1; bool hasA = false, hasM = false;
            for (auto& a : m.audioPlaces) hasA |= a.track == tn; for (auto& mp : m.midiPlaces) hasM |= mp.track == tn;
            Track t; t.id = s.newId(); t.name = row.name.isNotEmpty() ? row.name : "Track " + juce::String (tn); t.colour = (int) s.tracks.size() % 8;
            t.kind = hasM ? Track::Instrument : (hasA ? Track::Audio : (row.name.startsWith ("Inst") ? Track::Instrument : (row.name.startsWith ("Aux") ? Track::Bus : Track::Audio)));
            trackOfRow[tn] = (int) s.tracks.size(); (t.kind == Track::Instrument ? instRows : audioRows).push_back (tn); s.tracks.push_back (std::move (t));
        }
        for (auto& pl : m.audioPlaces)
        {
            auto ti = trackOfRow.find (pl.track); auto ri = m.audioRegs.find (pl.file * 1000 + pl.k); if (ri == m.audioRegs.end()) ri = m.audioRegs.find (pl.file * 1000); if (ti == trackOfRow.end() || ri == m.audioRegs.end()) continue; auto& ar = ri->second;
            Region r; r.id = s.newId(); r.name = ar.name.isNotEmpty() ? ar.name : "Audio"; r.start = pl.tick / ppq;
            double rate = ar.rate > 0 ? ar.rate : projectRate;
            if (ar.file.isNotEmpty()) { const auto f = Foreign::locateMedia (ar.file, pkg.getChildFile ("Media")); r.file = f.getFullPathName(); if (! f.existsAsFile()) ++missingFiles; else if (std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (f)); rd != nullptr && rd->sampleRate > 0) rate = rd->sampleRate; }
            else continue;
            const double sec = ar.frames / juce::jmax (1.0, rate); r.durSec = sec; r.length = juce::jmax (0.0625, sec * bps); r.offset = ar.trimIn / juce::jmax (1.0, rate);
            r.fadeIn = juce::jlimit (0.0, r.length, ar.fadeIn / juce::jmax (1.0, rate) * bps); r.fadeOut = juce::jlimit (0.0, r.length - r.fadeIn, ar.fadeOut / juce::jmax (1.0, rate) * bps);
            maxEnd = juce::jmax (maxEnd, r.start + r.length); s.tracks[(size_t) ti->second].regions.push_back (std::move (r)); ++audioN;
        }
        for (auto& pl : m.midiPlaces)
        {
            auto ti = trackOfRow.find (pl.track); auto ri = m.midiRegs.find (pl.cluster); if (ti == trackOfRow.end() || ri == m.midiRegs.end()) continue; auto& mr = ri->second; if (mr.notes.empty() && mr.ctrl.empty() && mr.lengthTicks <= 0) continue;
            Region r; r.id = s.newId(); r.name = mr.name.isNotEmpty() ? mr.name : "MIDI"; r.start = pl.tick / ppq; double last = 0;
            for (auto nt : mr.notes) { if (nt.start < -0.001) continue; nt.id = s.newId(); nt.start = juce::jmax (0.0, nt.start); last = juce::jmax (last, nt.start + nt.length); r.notes.push_back (nt); ++notesN; }
            for (auto c : mr.ctrl) { if (c.beat < -0.001) continue; c.beat = juce::jmax (0.0, c.beat); r.ctrl.push_back (c); ++ctrlN; }
            r.length = mr.lengthTicks > 0 ? juce::jmax (mr.lengthTicks / ppq, 0.25) : juce::jmax (1.0, std::ceil (last)); if (last > r.length) r.length = std::ceil (last / 4.0) * 4.0;
            maxEnd = juce::jmax (maxEnd, r.start + r.length); s.tracks[(size_t) ti->second].regions.push_back (std::move (r)); ++midiN;
        }
        // track automation (volume and pan lanes read from the strip's own automation sequence)
        int autoLanes = 0;
        for (auto& row : m.rows)
        {
            if (row.master) continue; auto ti = trackOfRow.find (row.index + 1); if (ti == trackOfRow.end()) continue; auto& t = s.tracks[(size_t) ti->second];
            if (auto v = m.autoVol.find (row.slot); v != m.autoVol.end()) { for (auto& pt : v->second) t.volAuto.push_back ({ juce::jmax (0.0, pt.first), SessionImport::gainToFader (std::min (1.4, (pt.second / 90.0) * (pt.second / 90.0))) }); ++autoLanes; }
            if (auto v = m.autoPan.find (row.slot); v != m.autoPan.end()) { for (auto& pt : v->second) t.panAuto.push_back ({ juce::jmax (0.0, pt.first), (float) juce::jlimit (-1.0, 1.0, (pt.second - 64.0) / 64.0) }); ++autoLanes; }
            for (auto* ap : { &t.volAuto, &t.panAuto }) std::stable_sort (ap->begin(), ap->end(), [] (const AutoPoint& x, const AutoPoint& y) { return x.beat < y.beat; });
        }
        // MIDI controller / program / pressure automation: one region per automated instrument row holding the events
        int ctrlLanes = 0, pluginLanes = 0, pluginPoints = 0;
        for (auto& row : m.rows)
        {
            if (row.master) continue; auto ti = trackOfRow.find (row.index + 1); if (ti == trackOfRow.end()) continue; auto& t = s.tracks[(size_t) ti->second];
            if (auto c = m.autoCtrl.find (row.slot); c != m.autoCtrl.end() && ! c->second.empty() && t.kind == Track::Instrument)
            {
                auto ev = c->second; std::stable_sort (ev.begin(), ev.end(), [] (const CtrlEvent& x, const CtrlEvent& y) { return x.beat < y.beat; });
                Region r; r.id = s.newId(); r.name = "Automation"; r.start = std::max (0.0, ev.front().beat); r.length = std::max (1.0, std::ceil (ev.back().beat - r.start + 0.25));
                for (auto e : ev) { e.beat = std::max (0.0, e.beat - r.start); r.ctrl.push_back (e); } ++ctrlLanes; t.regions.push_back (std::move (r));
            }
            if (auto pa = m.pluginAuto.find (row.slot); pa != m.pluginAuto.end()) for (auto& lane : pa->second) { ++pluginLanes; pluginPoints += (int) lane.second.size(); }
        }
        if (autoLanes > 0) notes.add (juce::String (autoLanes) + " volume/pan automation lanes read from the project file.");
        if (ctrlLanes > 0) notes.add (juce::String (ctrlLanes) + " MIDI controller automation lanes were turned into controller events in an \"Automation\" region.");
        if (pluginLanes > 0) notes.add (juce::String (pluginLanes) + " plug-in and instrument parameter automation lanes (" + juce::String (pluginPoints) + " points) were read but not applied: Logic stores them under the plug-in's own parameter id, which cannot be matched to a parameter without that plug-in.");
        if (m.bendAutomation > 0) notes.add (juce::String (m.bendAutomation) + " pitch-bend automation points are not carried (value scale not verified).");
        { int lanesRead = 0; for (auto& r : m.autoSend) lanesRead += (int) r.second.size(); if (lanesRead > 0) notes.add (juce::String (lanesRead) + " send level automation lanes were read (they are carried for sends that were recreated)."); }
        if (m.switchAutomation > 0) notes.add (juce::String (m.switchAutomation) + " mute, solo, bypass and send-mute automation points are not carried (on/off lanes).");
        if (m.relativeAutomation > 0) notes.add (juce::String (m.relativeAutomation) + " relative (+/-) automation points are not carried (their scale is not verified).");
        if (m.otherAutomation > 0) notes.add (juce::String (m.otherAutomation) + " automation events for other strip parameters (ids not yet identified) are not carried.");
        // rows -> channel strips: audio rows by the strip number the Environment object records (or by name), instrument rows by order of the instrument rows
        auto strips = readStrips (pd); std::map<size_t, int> matched; auto stripByName = [&] (const juce::String& n) -> const Strip* { for (auto& st : strips) if (st.name == n) return &st; return nullptr; };
        for (auto& row : m.rows)
        {
            if (row.master) continue; auto ti = trackOfRow.find (row.index + 1); if (ti == trackOfRow.end()) continue; auto& t = s.tracks[(size_t) ti->second]; const Strip* st = nullptr;
            if (t.kind == Track::Instrument) { const int k = (int) (std::find (instRows.begin(), instRows.end(), row.index + 1) - instRows.begin()); st = stripByName ("Inst " + juce::String (k + 1)); }
            else { if (row.ordinal > 0) st = stripByName ("Audio " + juce::String (row.ordinal)); if (st == nullptr) st = stripByName (row.name); }
            if (st != nullptr && matched.find (st->begin) == matched.end()) matched[st->begin] = t.id;
        }
        notes.add ("Read from Logic's project file: tempo " + juce::String (s.tempo, 2) + " BPM" + (m.tempos.size() > 1 ? " with " + juce::String ((int) m.tempos.size() - 1) + " tempo changes" : juce::String()) + ", " + juce::String (s.sigNum) + "/" + juce::String (s.sigDen) + (m.sigs.empty() ? juce::String() : " with " + juce::String ((int) m.sigs.size()) + " meter changes") + ", " + juce::String ((int) m.markers.size()) + " markers, " + juce::String ((int) s.tracks.size()) + " tracks in arrange order with their names, " + juce::String (audioN) + " audio regions (position, trim, length, fades), " + juce::String (midiN) + " MIDI regions with " + juce::String (notesN) + " notes and " + juce::String (ctrlN) + " controller events.");
        if (missingFiles > 0) notes.add (juce::String (missingFiles) + " audio regions point at files that are not in the project's Media folder.");
        SendLanes sendLanes;                                                    // send level lanes by track id: the row's slot (the lane owner) -> the track that row became
        for (auto& row : m.rows) { if (row.master) continue; auto ti = trackOfRow.find (row.index + 1); auto al = m.autoSend.find (row.slot); if (ti == trackOfRow.end() || al == m.autoSend.end()) continue; sendLanes[s.tracks[(size_t) ti->second].id] = al->second; }
        s.fit (maxEnd); attach (s, pkg, known, notes, &matched, true, &sendLanes);
        return true;
    }
}
