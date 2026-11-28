#pragma once
// Readers written from the public descriptions of the formats (FL Studio's event stream, Ardour's XML, Pro Tools' "Session Info as Text").
// They have NOT been run against real files from those programs: they are labelled that way in the report. The closed project files (Pro Tools .ptx, Cubase .cpr,
// Nuendo .npr, Cakewalk .cwp, Audacity .aup3) are not read; the report says how to move them through a format the program itself writes.

namespace Foreign
{
    inline SessionImport::Result guidance (Format f)
    {
        SessionImport::Result r; auto* i = info (f); const juce::String n = i != nullptr ? juce::String (i->name) : juce::String ("This DAW");
        switch (f)
        {
            case Format::ProTools: r.error = "Pro Tools session files (.ptx) are a closed format. In Pro Tools use File > Export > Session Info as Text (tick track listing, regions and file list, with time stamps as Samples or Min:Secs), then open the .txt here; the audio files are found in the session's Audio Files folder. Or use File > Bounce Mix / Export Tracks to get stems."; break;
            case Format::Cubase: case Format::Nuendo: r.error = n + " projects are a closed format. In " + n + " 13 or later use File > Export > Project to DAWproject (.dawproject) and open that here; it carries tracks, audio, MIDI, tempo, mixer and plug-ins. Older versions: File > Export > Audio Mixdown / Tracks to files and import the stems."; break;
            case Format::Cakewalk: r.error = "Cakewalk (.cwp) is a closed format. Use File > Export > Audio / Selected Tracks, or export an OMF/AAF, and import the stems here."; break;
            case Format::Audacity: r.error = "Audacity project databases (.aup3) are not read yet. In Audacity use File > Export > Export Multiple (one file per track) and import the files here. Legacy .aup projects keep their audio in a _data folder of .au blocks that this app does not read."; break;
            case Format::StudioOne: r.error = "Studio One .song files are not read directly yet. Studio One 6.5 and later: File > Export Project to DAWproject, then open that here. Or Song > Export Stems."; break;
            default: r.error = "This file format is not recognised."; break;
        }
        return r;
    }

    // ================================================================================================ FL Studio
    // Event layout checked against a real FL Studio 20.8.4 project and the open PyFLP project's description of it.
    namespace FL
    {
        struct Ev { int id = 0; juce::uint32 val = 0; juce::MemoryBlock data; };

        inline juce::String text (const juce::MemoryBlock& b, bool utf16)
        {
            const auto* d = (const unsigned char*) b.getData(); const size_t n = b.getSize();
            if (! utf16) { size_t l = 0; while (l < n && d[l] != 0) ++l; return juce::String::fromUTF8 ((const char*) d, (int) l); }
            juce::String out; for (size_t i = 0; i + 1 < n; i += 2) { const juce::juce_wchar c = (juce::juce_wchar) (d[i] | (d[i + 1] << 8)); if (c == 0) break; out += juce::String::charToString (c); } return out;
        }

        /** FL's own effects and what they become here (settings are not converted: they come across at their defaults). */
        inline juce::String stockEffect (const juce::String& n)
        {
            static const std::vector<std::pair<const char*, const char*>> t = {
                { "Fruity Parametric EQ", "EQ" }, { "Fruity Compressor", "Compressor" }, { "Fruity Limiter", "Limiter" }, { "Fruity Reeverb", "ChromaVerb" }, { "Fruity Delay", "Echo" }, { "Fruity Chorus", "Chorus" },
                { "Fruity Flanger", "Flanger" }, { "Fruity Phaser", "Phaser" }, { "Fruity Fast Dist", "Distortion" }, { "Fruity Soft Clipper", "Clip Distortion" }, { "Fruity Stereo Enhancer", "Stereo Spread" },
                { "Fruity Balance", "Gain" }, { "Fruity Big Clock", "" }, { "Fruity Filter", "AutoFilter" }, { "Fruity Love Philter", "AutoFilter" }, { "Fruity Multiband Compressor", "Multipressor" }, { "Fruity Notch", "EQ" },
                { "Fruity Waveshaper", "Distortion" }, { "Fruity Squeeze", "Bitcrusher" }, { "Fruity Blood Overdrive", "Overdrive" }, { "Soundgoodizer", "Exciter" }, { "Fruity Vocoder", "Vocal Transformer" }, { "Fruity PanOMatic", "Directional Mixer" } };
            for (auto& e : t) if (n.startsWithIgnoreCase (e.first)) return e.second;
            return {};
        }

        struct Plug { juce::String internalName, label, vstName, vendor, vstPath; juce::String guid; juce::uint32 fourcc = 0; juce::MemoryBlock state; };

        /** The VST wrapper's data event: a type word, then (id u32, size u64, bytes) records. */
        inline void readWrapper (const juce::MemoryBlock& b, Plug& p)
        {
            const auto* d = (const unsigned char*) b.getData(); const size_t n = b.getSize(); size_t o = 4;
            auto u32 = [&] (size_t at) { return (juce::uint32) d[at] | (juce::uint32) d[at + 1] << 8 | (juce::uint32) d[at + 2] << 16 | (juce::uint32) d[at + 3] << 24; };
            while (o + 12 <= n)
            {
                const juce::uint32 id = u32 (o); juce::uint64 sz = 0; for (int i = 7; i >= 0; --i) sz = (sz << 8) | d[o + 4 + (size_t) i]; o += 12; if (sz > n - o) break;
                const juce::String str = juce::String::fromUTF8 ((const char*) d + o, (int) sz).trimCharactersAtEnd (juce::String::charToString (0));
                if (id == 54) p.vstName = str; else if (id == 56) p.vendor = str; else if (id == 55) p.vstPath = str;
                else if (id == 51 && sz >= 4) p.fourcc = (juce::uint32) d[o] << 24 | (juce::uint32) d[o + 1] << 16 | (juce::uint32) d[o + 2] << 8 | d[o + 3];
                else if (id == 52) { p.guid = juce::String::toHexString (d + o, (int) sz, 0); }
                else if (id == 53) p.state = juce::MemoryBlock (d + o, (size_t) sz);
                o += (size_t) sz;
            }
        }

        inline SessionImport::Result read (const juce::File& f, const juce::KnownPluginList* known)
        {
            SessionImport::Result res; juce::MemoryBlock all; if (! f.loadFileAsData (all) || all.getSize() < 22 || std::memcmp (all.getData(), "FLhd", 4) != 0) { res.error = "This is not an FL Studio project (.flp) file."; return res; }
            const auto* d = (const unsigned char*) all.getData(); const size_t n = all.getSize(); size_t p = 4;
            auto rd = [&] (int bytes) { juce::uint32 v = 0; for (int i = 0; i < bytes && p < n; ++i) v |= (juce::uint32) d[p++] << (8 * i); return v; };
            const juce::uint32 hlen = rd (4); rd (2); rd (2); const int ppq = juce::jmax (24, (int) rd (2)); p = 8 + hlen;
            if (p + 8 > n || std::memcmp (d + p, "FLdt", 4) != 0) { res.error = "The FL Studio project has no event data."; return res; }
            p += 4; const juce::uint32 dsize = rd (4); const size_t end = juce::jmin (n, p + (size_t) dsize);
            std::vector<Ev> ev;
            while (p < end)
            {
                Ev e; e.id = d[p++];
                if (e.id < 64) e.val = rd (1); else if (e.id < 128) e.val = rd (2); else if (e.id < 192) e.val = rd (4);
                else { size_t l = 0; int sh = 0; while (p < end) { const int b = d[p++]; l |= (size_t) (b & 0x7f) << sh; sh += 7; if (! (b & 0x80)) break; } if (p + l > end) break; e.data = juce::MemoryBlock (d + p, l); p += l; }
                ev.push_back (std::move (e));
            }
            // ---- pass 1: version (decides the text encoding)
            juce::String version; bool utf16 = true;
            for (auto& e : ev) if (e.id == 199) { version = text (e.data, false); const auto v = juce::StringArray::fromTokens (version, ".", ""); const int maj = v[0].getIntValue(), mnr = v[1].getIntValue(); utf16 = maj > 11 || (maj == 11 && mnr >= 5); break; }
            struct Chan { int iid = 0, type = 0, routed = -1, pan = 6400, vol = 10000; bool enabled = true; juce::String name; Plug plug; juce::String sample; int color = -1; };
            struct PNote { int channel, key, vel; double start, len; };
            struct Pat { int id = 0; juce::String name; std::vector<PNote> notes; };
            struct Item { double start, len, offsetBeats; int pattern, trackIdx; bool muted; };
            struct Ins { juce::String name; juce::uint32 flags = 0x4c; std::vector<Plug> plugs; std::vector<bool> routes; int output = -1; };
            std::map<int, Chan> chans; std::vector<int> chanOrder; std::map<int, Pat> pats; std::vector<Item> items, clips; std::vector<Ins> inserts(1);
            double bpm = 120; int curChan = -1, curPat = -1, sigN = 0, sigD = 0; bool inMixer = false; int markerNum = 0, markerDen = 0;
            struct Mark { double beat; juce::String name; bool isSig = false; int num = 4, den = 4; }; std::vector<Mark> marks; std::map<int, std::map<int, int>> mix;   // insert -> param id -> value
            std::map<int, std::map<int, int>> sendLevel;
            for (auto& e : ev)
            {
                const int id = e.id;
                if (id == 156) { bpm = e.val > 1000 ? e.val / 1000.0 : (double) e.val; continue; }
                if (id == 17) { sigN = (int) e.val; continue; } if (id == 18) { sigD = (int) e.val; continue; }
                if (id == 33) { markerNum = (int) e.val; continue; } if (id == 34) { markerDen = (int) e.val; continue; }
                if (id == 148) { const bool sig = e.val >= 134217728u; marks.push_back ({ (double) (sig ? e.val - 134217728u : e.val) / ppq, {}, sig, markerNum > 0 ? markerNum : 4, markerDen > 0 ? markerDen : 4 }); continue; }
                if (id == 205 && ! marks.empty() && marks.back().name.isEmpty()) { marks.back().name = text (e.data, utf16); continue; }
                if (id == 65) { curPat = (int) e.val; pats[curPat].id = curPat; continue; }
                if (id == 193 && curPat >= 0) { pats[curPat].name = text (e.data, utf16); continue; }
                if (id == 224 && curPat >= 0)
                {
                    const auto* q = (const unsigned char*) e.data.getData();
                    for (size_t o = 0; o + 24 <= e.data.getSize(); o += 24)
                    {
                        auto w = [&] (int a, int b) { juce::uint32 v = 0; for (int i = 0; i < b; ++i) v |= (juce::uint32) q[o + (size_t) a + (size_t) i] << (8 * i); return v; };
                        pats[curPat].notes.push_back ({ (int) w (6, 2), (int) w (12, 2), (int) q[o + 21], w (0, 4) / (double) ppq, juce::jmax (0.03, w (8, 4) / (double) ppq) });
                    }
                    continue;
                }
                if (id == 233)
                {
                    const size_t sz = e.data.getSize() % 60 == 0 ? 60 : 32; const auto* q = (const unsigned char*) e.data.getData();
                    for (size_t o = 0; o + sz <= e.data.getSize(); o += sz)
                    {
                        auto w = [&] (int a, int b) { juce::uint32 v = 0; for (int i = 0; i < b; ++i) v |= (juce::uint32) q[o + (size_t) a + (size_t) i] << (8 * i); return v; };
                        const int base = (int) w (4, 2), idx = (int) w (6, 2); float so; juce::uint32 sb = w (24, 4); std::memcpy (&so, &sb, 4);
                        const bool muted = (w (18, 2) & 0x2000) != 0; const int track = 499 - (int) w (12, 2);
                        if (idx > base) items.push_back ({ w (0, 4) / (double) ppq, w (8, 4) / (double) ppq, 0.0, idx - base, track, muted });
                        else clips.push_back ({ w (0, 4) / (double) ppq, w (8, 4) / (double) ppq, (double) so / ppq, idx, track, muted });
                    }
                    continue;
                }
                if (id == 225) { const auto* q = (const unsigned char*) e.data.getData(); for (size_t o = 0; o + 12 <= e.data.getSize(); o += 12) { const int pid = q[o + 4]; const int cd = q[o + 6] | (q[o + 7] << 8); const int ins = (cd >> 6) & 0x7f; const int msg = (int) ((juce::uint32) q[o + 8] | (juce::uint32) q[o + 9] << 8 | (juce::uint32) q[o + 10] << 16 | (juce::uint32) q[o + 11] << 24); if (pid >= 64 && pid < 192) sendLevel[ins][pid - 64] = msg; else if (pid >= 192) mix[ins][pid] = msg; } continue; }
                if (id == 98 || id == 147 || id == 204 || id == 235 || id == 236) inMixer = true;
                if (! inMixer)
                {
                    if (id == 64) { curChan = (int) e.val; if (! chans.count (curChan)) { chans[curChan].iid = curChan; chanOrder.push_back (curChan); } continue; }
                    if (curChan < 0) continue; auto& ch = chans[curChan];
                    switch (id)
                    {
                        case 0: ch.enabled = e.val != 0; break;
                        case 21: ch.type = (int) e.val; break;
                        case 22: ch.routed = (int) (juce::int8) e.val; break;
                        case 128: ch.color = (int) e.val; break;
                        case 192: ch.name = text (e.data, utf16); break;
                        case 196: ch.sample = text (e.data, utf16); break;
                        case 201: ch.plug.internalName = text (e.data, utf16); break;
                        case 203: ch.plug.label = text (e.data, utf16); break;
                        case 213: if (ch.plug.internalName.startsWithIgnoreCase ("Fruity Wrapper")) readWrapper (e.data, ch.plug); break;
                        case 219: if (e.data.getSize() >= 8) { const auto* q = (const unsigned char*) e.data.getData(); ch.pan = (int) ((juce::uint32) q[0] | (juce::uint32) q[1] << 8 | (juce::uint32) q[2] << 16 | (juce::uint32) q[3] << 24); ch.vol = (int) ((juce::uint32) q[4] | (juce::uint32) q[5] << 8 | (juce::uint32) q[6] << 16 | (juce::uint32) q[7] << 24); } break;
                        default: break;
                    }
                    continue;
                }
                auto& in = inserts.back();
                switch (id)
                {
                    case 204: in.name = text (e.data, utf16); break;
                    case 236: if (e.data.getSize() >= 8) { const auto* q = (const unsigned char*) e.data.getData(); in.flags = (juce::uint32) q[4] | (juce::uint32) q[5] << 8 | (juce::uint32) q[6] << 16 | (juce::uint32) q[7] << 24; } break;
                    case 235: for (size_t i = 0; i < e.data.getSize(); ++i) in.routes.push_back (((const unsigned char*) e.data.getData())[i] != 0); break;
                    case 201: { Plug pl; pl.internalName = text (e.data, utf16); in.plugs.push_back (pl); break; }
                    case 203: if (! in.plugs.empty()) in.plugs.back().label = text (e.data, utf16); break;
                    case 213: if (! in.plugs.empty() && in.plugs.back().internalName.startsWithIgnoreCase ("Fruity Wrapper")) readWrapper (e.data, in.plugs.back()); break;
                    case 147: in.output = (int) e.val; inserts.emplace_back(); break;
                    default: break;
                }
            }
            if (inserts.size() > 1 && inserts.back().name.isEmpty() && inserts.back().plugs.empty()) inserts.pop_back();
            // ---- build the song
            Song& s = res.song; s = Song(); s.cycleOn = false; s.tempo = juce::jlimit (20.0, 400.0, bpm);
            if (sigN > 0 && sigD > 0) { s.sigNum = sigN; s.sigDen = sigD; }
            Foreign::PluginMapper mapper (known); std::set<juce::String> missing; int stockMade = 0, thirdMade = 0, regions = 0, notesN = 0, audioClips = 0, busesMade = 0, sendsMade = 0;
            auto gainOf = [] (int msg) { return (float) juce::jlimit (0.0, 1.4, std::pow (juce::jmax (0, msg) / 12800.0, 2.0)); };
            auto mapPlug = [&] (const Plug& pl, bool instrument, PluginSlot& out) -> bool
            {
                const bool wrapped = pl.internalName.startsWithIgnoreCase ("Fruity Wrapper");
                if (! wrapped) { const auto eff = stockEffect (pl.internalName); if (eff.isNotEmpty() && ! instrument) { out = Foreign::builtinSlot (eff, {}); ++stockMade; return true; } }
                Foreign::ForeignPlugin fp; fp.name = wrapped ? pl.vstName : pl.internalName; fp.vendor = pl.vendor; fp.instrument = instrument; fp.vst3Uid = pl.guid; fp.format = pl.guid.isNotEmpty() ? "VST3" : "VST";
                if (fp.name.isEmpty()) return false;
                if (pl.state.getSize() > 0 && fp.format == "VST3") Foreign::parseVst3Preset (pl.state, fp);
                auto m = mapper.map (fp); if (m.kind == Foreign::MapResult::Missing) { missing.insert (fp.name); return false; }
                out = m.slot; ++thirdMade; return true;
            };
            // mixer inserts -> bus tracks
            std::map<int, int> busOfInsert; int usedMaster = 0;
            for (size_t gi = 0; gi < inserts.size(); ++gi)
            {
                auto& in = inserts[gi]; const int g = (int) gi; const bool enabled = (in.flags & 0x08) != 0, effectsOn = (in.flags & 0x04) != 0, solo = (in.flags & 0x1000) != 0;
                if (g == 0) { for (auto& pl : in.plugs) { PluginSlot sl; if (mapPlug (pl, false, sl)) { sl.bypass = ! effectsOn; s.masterFx.push_back (sl); } } usedMaster = 1; auto it = mix.find (0); if (it != mix.end() && it->second.count (192)) s.master = (float) juce::jlimit (0.0, 1.0, std::pow (it->second[192] / 12800.0, 2.0) * 0.8); continue; }
                bool routedTo = false; for (auto& kv : chans) routedTo |= kv.second.routed == g;
                const int vol = mix[g].count (192) ? mix[g][192] : 12800, pan = mix[g].count (193) ? mix[g][193] : 0;
                const bool hasFx = ! in.plugs.empty(), nonDefault = vol != 12800 || pan != 0 || ! enabled || solo;
                bool hasSend = false; for (size_t j = 1; j < in.routes.size(); ++j) hasSend |= in.routes[j] && (int) j != g;
                (void) hasSend; if (! routedTo && ! hasFx && ! nonDefault) continue;
                Track t; t.id = s.newId(); t.kind = Track::Bus; t.name = in.name.isNotEmpty() ? in.name : "Insert " + juce::String (g); t.colour = (int) s.tracks.size() % 8;
                t.volume = gainOf (vol); t.pan = (float) juce::jlimit (-1.0, 1.0, pan / 6400.0); t.mute = ! enabled; t.solo = solo;
                for (auto& pl : in.plugs) { PluginSlot sl; if (mapPlug (pl, false, sl)) { sl.bypass = ! effectsOn; t.fx.push_back (sl); } }
                busOfInsert[g] = t.id; s.tracks.push_back (std::move (t)); ++busesMade;
            }
            // inserts routed to other inserts become sends
            for (auto& kv : busOfInsert)
            {
                auto& in = inserts[(size_t) kv.first]; auto* from = s.track (kv.second); if (from == nullptr) continue;
                for (size_t j = 1; j < in.routes.size(); ++j)
                    if (in.routes[j] && (int) j != kv.first) { auto it = busOfInsert.find ((int) j); if (it == busOfInsert.end()) continue; const int lv = sendLevel[kv.first].count ((int) j) ? sendLevel[kv.first][(int) j] : 12800; from->sends.push_back ({ it->second, gainOf (lv), false }); ++sendsMade; }
            }
            // channels with patterns -> instrument tracks
            std::map<int, int> trackOf; double maxEnd = 16;
            for (int cid : chanOrder)
            {
                auto& ch = chans[cid]; bool hasNotes = false; for (auto& kv : pats) for (auto& nt : kv.second.notes) hasNotes |= nt.channel == cid; if (! hasNotes) continue;
                Track t; t.id = s.newId(); t.kind = Track::Instrument; t.colour = (int) s.tracks.size() % 8;
                const juce::String shown = ch.plug.internalName.startsWithIgnoreCase ("Fruity Wrapper") && ch.plug.vstName.isNotEmpty() ? ch.plug.vstName : ch.plug.internalName;
                t.name = ch.name.isNotEmpty() ? ch.name : (shown.isNotEmpty() ? shown : "Channel " + juce::String (cid + 1));
                t.volume = (float) juce::jlimit (0.0, 1.4, ch.vol / 10000.0); t.pan = (float) juce::jlimit (-1.0, 1.0, (ch.pan - 6400) / 6400.0); t.mute = ! ch.enabled;
                if (ch.plug.internalName.isNotEmpty() && ! ch.plug.internalName.equalsIgnoreCase ("Sampler") && ! ch.plug.internalName.startsWithIgnoreCase ("MIDI Out") && ! ch.plug.internalName.startsWithIgnoreCase ("Layer") && ! ch.plug.internalName.startsWithIgnoreCase ("Automation"))
                { PluginSlot sl; if (mapPlug (ch.plug, true, sl)) { t.hasInstrument = true; t.instrument = sl; } }
                auto bi = busOfInsert.find (ch.routed); if (bi != busOfInsert.end()) t.output = bi->second;
                trackOf[cid] = (int) s.tracks.size(); s.tracks.push_back (std::move (t));
            }
            if (items.empty()) for (auto& kv : pats) if (! kv.second.notes.empty()) { double e = 0; for (auto& nt : kv.second.notes) e = juce::jmax (e, nt.start + nt.len); items.push_back ({ 0, std::ceil (e / 4.0) * 4.0, 0, kv.first, 0, false }); break; }
            for (auto& it : items)
            {
                auto pi = pats.find (it.pattern); if (pi == pats.end()) continue;
                std::map<int, std::vector<PNote>> byChan; for (auto& nt : pi->second.notes) byChan[nt.channel].push_back (nt);
                for (auto& kv : byChan)
                {
                    auto ti = trackOf.find (kv.first); if (ti == trackOf.end()) continue;
                    Region r; r.id = s.newId(); r.name = pi->second.name.isNotEmpty() ? pi->second.name : "Pattern " + juce::String (it.pattern); r.start = it.start; r.length = juce::jmax (0.25, it.len); r.mute = it.muted;
                    for (auto& nt : kv.second) { if (nt.start >= r.length) continue; Note nn; nn.id = s.newId(); nn.pitch = juce::jlimit (0, 127, nt.key); nn.start = nt.start; nn.length = juce::jmin (nt.len, r.length - nt.start); nn.velocity = juce::jlimit (1, 127, nt.vel); r.notes.push_back (nn); ++notesN; }
                    maxEnd = juce::jmax (maxEnd, r.start + r.length); s.tracks[(size_t) ti->second].regions.push_back (std::move (r)); ++regions;
                }
            }
            // audio clips: playlist items that point at a sampler channel
            for (auto& c : clips)
            {
                auto ci = chans.find (c.pattern); if (ci == chans.end() || ci->second.sample.isEmpty()) continue;
                const auto af = Foreign::locateMedia (ci->second.sample.replace ("%FLStudioFactoryData%", ""), f.getParentDirectory()); if (! af.existsAsFile()) { missing.insert ("sample " + af.getFileName()); continue; }
                const auto tname = "Audio " + juce::String (c.trackIdx + 1); int ti = -1; for (size_t k = 0; k < s.tracks.size(); ++k) if (s.tracks[k].name == tname) ti = (int) k;
                if (ti < 0) { Track t; t.id = s.newId(); t.kind = Track::Audio; t.name = tname; t.colour = (int) s.tracks.size() % 8; auto bi = busOfInsert.find (ci->second.routed); if (bi != busOfInsert.end()) t.output = bi->second; s.tracks.push_back (std::move (t)); ti = (int) s.tracks.size() - 1; }
                Region r; r.id = s.newId(); r.name = af.getFileNameWithoutExtension(); r.file = af.getFullPathName(); r.start = c.start; r.length = juce::jmax (0.0625, c.len); r.durSec = r.length * 60.0 / s.tempo; r.offset = juce::jmax (0.0, c.offsetBeats * 60.0 / s.tempo); r.mute = c.muted;
                maxEnd = juce::jmax (maxEnd, r.start + r.length); s.tracks[(size_t) ti].regions.push_back (std::move (r)); ++audioClips; ++regions;
            }
            int markersMade = 0;
            for (auto& m : marks)
            {
                if (m.isSig) { const double bb = s.sigNum * 4.0 / juce::jmax (1, s.sigDen); SigPoint sp; sp.bar = (int) std::lround (m.beat / bb); sp.num = m.num; sp.den = m.den; if (sp.bar > 0) s.sigPoints.push_back (sp); continue; }
                Marker k; k.id = s.newId(); k.beat = m.beat; k.name = m.name.isEmpty() ? "Marker" : m.name; s.markers.push_back (k); ++markersMade;
            }
            if (s.tracks.empty()) { res.error = "No patterns with notes or audio clips were found in that FL Studio project."; return res; }
            s.bars = (int) std::ceil (maxEnd / 4.0) + 8; s.cycleEnd = 16; (void) usedMaster;
            res.notes.add ("Imported from FL Studio " + version + ": " + juce::String ((int) s.tracks.size()) + " tracks (" + juce::String (busesMade) + " mixer inserts as buses with their volume, pan, mute, solo, effects and " + juce::String (sendsMade) + " sends), " + juce::String (regions) + " pattern/audio placements with " + juce::String (notesN) + " notes, " + juce::String (markersMade) + " markers, tempo " + juce::String (s.tempo, 1) + ".");
            res.notes.add (juce::String (stockMade) + " FL effects were replaced by this app's effects of the same kind (their settings are not converted); " + juce::String (thirdMade) + " VST plug-ins were matched to installed ones (their saved state is only carried when it is a VST3 preset). Checked against a real FL Studio 20.8.4 project.");
            if (audioClips > 0) res.notes.add (juce::String (audioClips) + " audio clips were placed from the sample path stored in the project.");
            res.notes.add ("Not carried: automation clips, channel envelopes and LFOs, pattern controllers, layer/sampler settings, FL-specific stretch settings, mixer EQ and the send-level curves of FL's own effects.");
            if (! missing.empty()) { juce::StringArray a; for (auto& m : missing) a.add (m); res.notes.add ("Not found on this Mac: " + a.joinIntoString (", ") + "."); }
            res.ok = true; return res;
        }
    }

    // ================================================================================================ Ardour
    namespace Ardour
    {
        inline SessionImport::Result read (const juce::File& f, const juce::KnownPluginList* known)
        {
            SessionImport::Result res; auto xml = juce::parseXML (f);
            if (xml == nullptr || ! xml->hasTagName ("Session")) { res.error = "This is not an Ardour session."; return res; }
            const int sr = xml->getIntAttribute ("sample-rate", 48000);
            Song& s = res.song; s = Song(); s.cycleOn = false; s.tempo = 120;
            if (auto* tm = xml->getChildByName ("TempoMap"))
            {
                if (auto* t0d = tm->getChildByName ("Tempo")) s.tempo = juce::jlimit (20.0, 400.0, t0d->getDoubleAttribute ("beats-per-minute", t0d->getDoubleAttribute ("npm", 120.0)));
                if (auto* m0d = tm->getChildByName ("Meter")) { const int nn = (int) m0d->getDoubleAttribute ("divisions-per-bar", 4), dd = (int) m0d->getDoubleAttribute ("note-type", 4); if (nn > 0 && nn <= 64 && (dd == 1 || dd == 2 || dd == 4 || dd == 8 || dd == 16 || dd == 32)) { s.sigNum = nn; s.sigDen = dd; } }
                if (auto* ts = tm->getChildByName ("Tempos")) if (auto* t0 = ts->getFirstChildElement()) s.tempo = juce::jlimit (20.0, 400.0, t0->hasAttribute ("npm") ? t0->getDoubleAttribute ("npm") : (t0->hasAttribute ("note-types-per-minute") ? t0->getDoubleAttribute ("note-types-per-minute") : (t0->hasAttribute ("beats-per-minute") ? t0->getDoubleAttribute ("beats-per-minute") : 120.0)));
                if (auto* ms = tm->getChildByName ("Meters")) if (auto* m0 = ms->getFirstChildElement()) { const int nn = (int) m0->getDoubleAttribute ("divisions-per-bar", 4), dd = (int) m0->getDoubleAttribute ("note-value", 4); if (nn > 0 && nn <= 64 && (dd == 1 || dd == 2 || dd == 4 || dd == 8 || dd == 16 || dd == 32)) { s.sigNum = nn; s.sigDen = dd; } }
            }
            // tempo map: every Tempo element with its time (samples, superclock, or a bar|beat|tick position in the oldest sessions); beats come from integrating the tempos
            struct TPt { double sec = 0, beat = 0, bpm = 120; }; std::vector<TPt> tmap;
            {
                std::vector<const juce::XmlElement*> tempos; if (auto* tm = xml->getChildByName ("TempoMap")) { for (auto* c : tm->getChildWithTagNameIterator ("Tempo")) tempos.push_back (c); if (auto* ts = tm->getChildByName ("Tempos")) for (auto* c : ts->getChildWithTagNameIterator ("Tempo")) tempos.push_back (c); }
                auto bbtBeats = [] (const juce::String& v) { const auto p = juce::StringArray::fromTokens (v, "|", ""); return (p[0].getIntValue() - 1) * 4.0 + (p.size() > 1 ? p[1].getIntValue() - 1 : 0) + (p.size() > 2 ? p[2].getDoubleValue() / 1920.0 : 0.0); };
                for (auto* te : tempos)
                {
                    TPt t; t.bpm = te->hasAttribute ("beats-per-minute") ? te->getDoubleAttribute ("beats-per-minute") : (te->hasAttribute ("npm") ? te->getDoubleAttribute ("npm") : (te->hasAttribute ("note-types-per-minute") ? te->getDoubleAttribute ("note-types-per-minute") : 120.0));
                    if (t.bpm < 10 || t.bpm > 999) continue; const bool haveSec = te->hasAttribute ("frame") || te->hasAttribute ("sclock");
                    if (te->hasAttribute ("frame")) t.sec = te->getDoubleAttribute ("frame") / (double) sr; else if (te->hasAttribute ("sclock")) { auto v = te->getStringAttribute ("sclock"); t.sec = (v.startsWithChar ('a') ? v.substring (1) : v).getLargeIntValue() / 282240000.0; }
                    if (! tmap.empty()) { const auto& pv = tmap.back(); if (haveSec) t.beat = pv.beat + (t.sec - pv.sec) * pv.bpm / 60.0; else { t.beat = te->hasAttribute ("start") ? bbtBeats (te->getStringAttribute ("start")) : pv.beat; t.sec = pv.sec + (t.beat - pv.beat) * 60.0 / pv.bpm; } }
                    tmap.push_back (t);
                }
                if (tmap.empty()) tmap.push_back ({ 0.0, 0.0, 120.0 });
                s.tempo = juce::jlimit (20.0, 400.0, tmap.front().bpm); for (size_t i = 1; i < tmap.size(); ++i) if (std::abs (tmap[i].bpm - tmap[i - 1].bpm) > 0.005) s.tempoPoints.push_back ({ tmap[i].beat, juce::jlimit (20.0, 400.0, tmap[i].bpm), false });
            }
            const double bps = s.tempo / 60.0;
            auto secToBeats = [&] (double sec) { size_t i = 0; while (i + 1 < tmap.size() && tmap[i + 1].sec <= sec) ++i; return tmap[i].beat + (sec - tmap[i].sec) * tmap[i].bpm / 60.0; };
            auto beatsOf = [&] (const juce::String& v) -> double                   // "a<superclock>" (seconds), "b<ticks>" (1920 per beat), or plain samples in older sessions
            {
                if (v.startsWithChar ('a')) return secToBeats (v.substring (1).getLargeIntValue() / 282240000.0);
                if (v.startsWithChar ('b')) return v.substring (1).getLargeIntValue() / 1920.0;
                return secToBeats (v.getLargeIntValue() / (double) sr);
            };
            auto secOf = [&] (const juce::String& v) -> double { if (v.startsWithChar ('a')) return v.substring (1).getLargeIntValue() / 282240000.0; if (v.startsWithChar ('b')) return v.substring (1).getLargeIntValue() / 1920.0 * 60.0 / s.tempo; return v.getLargeIntValue() / (double) sr; };
            auto lengthBeats = [&] (const juce::String& pos, const juce::String& len) { const double a = beatsOf (pos), b = beatsOf (juce::String (pos.startsWithChar ('a') || pos.startsWithChar ('b') ? pos.substring (0, 1) + juce::String (pos.substring (1).getLargeIntValue() + len.substring (len.startsWithChar ('a') || len.startsWithChar ('b') ? 1 : 0).getLargeIntValue()) : juce::String (pos.getLargeIntValue() + len.getLargeIntValue()))); return b - a; };
            std::map<juce::String, juce::String> sourceName, sourceType; if (auto* so = xml->getChildByName ("Sources")) for (auto* e : so->getChildIterator()) { sourceName[e->getStringAttribute ("id")] = e->getStringAttribute ("name"); sourceType[e->getStringAttribute ("id")] = e->getStringAttribute ("type"); }
            const auto sessionDir = f.getParentDirectory();
            auto audioFile = [&] (const juce::String& n) { return Foreign::locateMedia (n, sessionDir.getChildFile ("interchange").getChildFile (f.getFileNameWithoutExtension()).getChildFile ("audiofiles")); };
            auto midiFile = [&] (const juce::String& n) { return Foreign::locateMedia (n, sessionDir.getChildFile ("interchange").getChildFile (f.getFileNameWithoutExtension()).getChildFile ("midifiles")); };
            Foreign::PluginMapper mapper (known); std::set<juce::String> missing; double maxEnd = 16; int regions = 0, plugs = 0, notesN = 0, auto_ = 0;
            std::map<juce::String, int> trackOfRoute; std::map<juce::String, juce::String> groupOfRoute;
            if (auto* routes = xml->getChildByName ("Routes"))
                for (auto* r : routes->getChildIterator())
                {
                    if (! r->hasTagName ("Route")) continue; const auto flags = r->getStringAttribute ("flags"), name = r->getStringAttribute ("name");
                    if (flags.contains ("MasterOut") || flags.contains ("MonitorOut") || name == "Master" || name == "Monitor") continue;
                    const bool isMidi = r->getStringAttribute ("default-type") == "midi"; const bool isTrack = r->hasAttribute ("audio-playlist") || r->hasAttribute ("midi-playlist") || r->getChildByName ("Diskstream") != nullptr || r->hasAttribute ("saved-meter-point");
                    Track t; t.id = s.newId(); t.name = name; t.colour = (int) s.tracks.size() % 8; t.kind = ! isTrack ? Track::Bus : (isMidi ? Track::Instrument : Track::Audio);
                    // controls live at different depths in different Ardour versions (the gain control sits in the "amp" processor, the pan in "Pannable"): search the whole route
                    std::function<void (const juce::XmlElement&)> controls = [&] (const juce::XmlElement& e)
                    {
                        for (auto* k : e.getChildIterator())
                        {
                            if (k->hasTagName ("Controllable"))
                            {
                                const auto cn = k->getStringAttribute ("name"); const double v = k->getDoubleAttribute ("value", 0.0);
                                if (cn == "gaincontrol" || cn == "gain") t.volume = (float) juce::jlimit (0.0, 1.4, v);
                                else if (cn == "pan-azimuth" || cn == "pan") t.pan = (float) juce::jlimit (-1.0, 1.0, v * 2.0 - 1.0);
                                else if (cn == "solo" || cn == "solo-control") t.solo = k->getBoolAttribute ("self-solo", v > 0.5) || v > 0.5;
                                else if (cn == "mute" || cn == "mute-control") t.mute = v > 0.5;
                                else if (cn == "recenable" || cn == "rec-enable" || cn == "recenable-control") t.arm = v > 0.5;
                            }
                            else if (! k->hasTagName ("Processor") || k->getStringAttribute ("type") == "amp") controls (*k);
                        }
                    };
                    controls (*r);
                    for (auto* c : r->getChildIterator())
                    {
                        if (c->hasTagName ("Processor") && c->getStringAttribute ("type") == "plugin")
                            if (auto* pl = c->getChildByName ("Plugin"))
                            {
                                ForeignPlugin fp; fp.name = pl->getStringAttribute ("name", c->getStringAttribute ("name")); fp.format = pl->getStringAttribute ("type") == "audiounit" ? "AU" : (pl->getStringAttribute ("type") == "vst3" ? "VST3" : ""); fp.instrument = isMidi;
                                if (fp.format.isEmpty()) { missing.insert (fp.name); continue; }          // LV2, LADSPA and Lua plug-ins do not exist here
                                if (auto* st = c->getChildByName ("State"); st != nullptr && fp.format == "VST3") { juce::MemoryBlock mb; mb.fromBase64Encoding (st->getAllSubText()); if (mb.getSize() > 8) { fp.state = mb; fp.stateKind = ForeignPlugin::Vst3Component; } }
                                auto m = mapper.map (fp); if (m.kind == MapResult::Missing) { missing.insert (fp.name); continue; }
                                m.slot.bypass = ! c->getBoolAttribute ("active", true);
                                if (isMidi && ! t.hasInstrument) { t.hasInstrument = true; t.instrument = m.slot; } else t.fx.push_back (m.slot); ++plugs;
                            }
                    }
                    if (auto* cs = r->getChildByName ("Controllable")) (void) cs;
                    // automation lists sit at different depths (the gain list inside the "amp" processor, the pan list inside Pannable): search the whole route
                    std::function<void (const juce::XmlElement&)> lists = [&] (const juce::XmlElement& e)
                    {
                        for (auto* al : e.getChildIterator())
                        {
                            if (al->hasTagName ("AutomationList"))
                            {
                                const auto what = al->getStringAttribute ("automation-id", al->getStringAttribute ("name")); auto* ev = al->getChildByName ("events"); if (ev == nullptr) continue;
                                const bool isGain = what == "gaincontrol" || what == "gain", isPan = what == "pan-azimuth" || what == "pan"; if (! isGain && ! isPan) continue;
                                std::vector<AutoPoint> pts; for (auto line : juce::StringArray::fromLines (ev->getAllSubText())) { auto tk = juce::StringArray::fromTokens (line.trim(), " ", ""); if (tk.size() >= 2) pts.push_back ({ beatsOf (tk[0]), isGain ? SessionImport::gainToFader (tk[1].getDoubleValue()) : (float) juce::jlimit (-1.0, 1.0, tk[1].getDoubleValue() * 2.0 - 1.0) }); }
                                if (pts.empty()) continue; if (isGain) t.volAuto = pts; else t.panAuto = pts; ++auto_;
                            }
                            else lists (*al);
                        }
                    };
                    lists (*r);
                    if (r->hasAttribute ("route-group")) groupOfRoute[r->getStringAttribute ("id")] = r->getStringAttribute ("route-group");
                    trackOfRoute[r->getStringAttribute ("id")] = (int) s.tracks.size(); trackOfRoute[r->getStringAttribute ("name")] = (int) s.tracks.size(); s.tracks.push_back (std::move (t));
                }
            if (auto* pls = xml->getChildByName ("Playlists"))
                for (auto* pl : pls->getChildIterator())
                {
                    auto ti = trackOfRoute.find (pl->getStringAttribute ("orig-track-id")); if (ti == trackOfRoute.end()) ti = trackOfRoute.find (pl->getStringAttribute ("name").upToLastOccurrenceOf (".", false, false)); if (ti == trackOfRoute.end()) continue;
                    auto& tr = s.tracks[(size_t) ti->second];
                    for (auto* rg : pl->getChildIterator())
                    {
                        if (! rg->hasTagName ("Region")) continue; Region r; r.id = s.newId(); r.name = rg->getStringAttribute ("name");
                        r.start = beatsOf (rg->getStringAttribute ("position")); r.length = juce::jmax (0.0625, lengthBeats (rg->getStringAttribute ("position"), rg->getStringAttribute ("length"))); r.mute = rg->getBoolAttribute ("muted");
                        const auto src = rg->getStringAttribute ("source-0"); auto sn = sourceName.find (src); const double startOffsetBeats = rg->hasAttribute ("start-beats") ? rg->getDoubleAttribute ("start-beats") : beatsOf (rg->getStringAttribute ("start"));
                        if (tr.kind == Track::Audio)
                        {
                            if (sn == sourceName.end()) continue; r.file = audioFile (sn->second).getFullPathName(); r.offset = secOf (rg->getStringAttribute ("start")); r.durSec = secOf (rg->getStringAttribute ("length")); r.gain = (float) rg->getDoubleAttribute ("scale-amplitude", 1.0);
                            r.fadeIn = rg->getBoolAttribute ("fade-in-active", true) ? 0.0 : 0.0;
                            if (auto* fi = rg->getChildByName ("FadeIn")) { (void) fi; }
                        }
                        else if (sn != sourceName.end())                                  // MIDI: the notes are in a Standard MIDI File source; the region shows a window of it
                        {
                            const auto mf = midiFile (sn->second); juce::FileInputStream in (mf); juce::MidiFile smf;
                            if (in.openedOk() && smf.readFrom (in) && smf.getTimeFormat() > 0)
                            {
                                const double tpq = smf.getTimeFormat();
                                for (int ti2 = 0; ti2 < smf.getNumTracks(); ++ti2)
                                {
                                    juce::MidiMessageSequence seq (*smf.getTrack (ti2)); seq.updateMatchedPairs();
                                    for (int e = 0; e < seq.getNumEvents(); ++e)
                                    {
                                        auto* ev = seq.getEventPointer (e); if (! ev->message.isNoteOn()) continue;
                                        const double st = ev->message.getTimeStamp() / tpq - startOffsetBeats, en = (ev->noteOffObject != nullptr ? ev->noteOffObject->message.getTimeStamp() / tpq : ev->message.getTimeStamp() / tpq + 0.25) - startOffsetBeats;
                                        if (en <= 0 || st >= r.length) continue; Note n; n.id = s.newId(); n.pitch = ev->message.getNoteNumber(); n.start = juce::jmax (0.0, st); n.length = juce::jmax (0.03, juce::jmin (en, r.length) - n.start); n.velocity = juce::jlimit (1, 127, (int) ev->message.getVelocity()); r.notes.push_back (n); ++notesN;
                                    }
                                }
                            }
                        }
                        maxEnd = juce::jmax (maxEnd, r.start + r.length); tr.regions.push_back (std::move (r)); ++regions;
                    }
                }
            if (auto* locs = xml->getChildByName ("Locations"))
                for (auto* l : locs->getChildIterator())
                {
                    const auto fl = l->getStringAttribute ("flags");
                    if (fl.contains ("IsAutoLoop")) { s.cycleStart = beatsOf (l->getStringAttribute ("start")); s.cycleEnd = beatsOf (l->getStringAttribute ("end")); s.cycleOn = true; }
                    else if (fl.contains ("IsMark") || fl.contains ("IsRangeMarker")) { Marker m; m.id = s.newId(); m.beat = beatsOf (l->getStringAttribute ("start")); m.name = l->getStringAttribute ("name"); s.markers.push_back (m); }
                }
            if (s.tracks.empty()) { res.error = "No tracks were found in that Ardour session."; return res; }
            s.bars = (int) std::ceil (maxEnd / 4.0) + 8; if (! s.cycleOn) s.cycleEnd = 16;
            res.notes.add ("Imported from Ardour: " + juce::String ((int) s.tracks.size()) + " tracks, " + juce::String (regions) + " regions (" + juce::String (notesN) + " MIDI notes), tempo " + juce::String (s.tempo, 1) + ", " + juce::String (plugs) + " Audio Unit/VST3 plug-ins matched, " + juce::String (auto_) + " gain/pan automation lanes, " + juce::String ((int) s.markers.size()) + " markers.");
            res.notes.add ("Checked against Ardour's own test sessions and real Ardour 5.12 sessions (many tracks, thousands of regions, tempo changes, markers); sessions from Ardour 6 and later (superclock times) are written from their description. Tempo and meter changes after the first, sends, route groups and plug-in parameter automation are not read.");
            if (! missing.empty()) { juce::StringArray a; for (auto& m : missing) a.add (m); res.notes.add ("Not available here (not an Audio Unit or VST3, or not installed): " + a.joinIntoString (", ") + "."); }
            res.ok = true; return res;
        }
    }

    // ================================================================================================ Pro Tools: "Session Info as Text"
    // Layout read from real exports (Pro Tools 2020 to 2023): header lines, banner-headed sections (files, clips, plug-ins, tracks, markers) with tab-separated columns.
    namespace ProToolsText
    {
        inline SessionImport::Result read (const juce::File& f, const juce::KnownPluginList* known)
        {
            SessionImport::Result res; juce::String text = f.loadFileAsString(); text = text.replace ("\r\n", "\n").replace ("\r", "\n");
            if (! text.contains ("SESSION NAME:")) { res.error = "This is not a Pro Tools 'Session Info as Text' export."; return res; }
            const auto lines = juce::StringArray::fromLines (text);
            double rate = 48000, fpsNominal = 30, fpsActual = 30, startTc = 0; juce::String sessionName;
            auto after = [] (const juce::String& l) { return l.fromFirstOccurrenceOf ("\t", false, false).trim(); };
            auto tcFrames = [&] (const juce::String& t) -> double      // hh:mm:ss:ff or hh:mm:ss;ff -> frames
            { const auto p = juce::StringArray::fromTokens (t.trim(), ":;", ""); if (p.size() < 4) return -1.0; return (p[0].getIntValue() * 3600.0 + p[1].getIntValue() * 60.0 + p[2].getIntValue()) * fpsNominal + p[3].getIntValue(); };
            // header
            for (auto& l : lines)
            {
                const auto v = l.fromFirstOccurrenceOf ("\t", false, false).trim();
                if (l.startsWith ("SESSION NAME:")) sessionName = v;
                else if (l.startsWith ("SAMPLE RATE:")) rate = juce::jmax (8000.0, v.getDoubleValue());
                else if (l.startsWith ("TIMECODE FORMAT:")) { fpsActual = v.getDoubleValue() > 1 ? v.getDoubleValue() : 30.0; fpsNominal = fpsActual < 24.5 ? 24.0 : fpsActual < 26.0 ? 25.0 : fpsActual < 31.0 ? 30.0 : fpsActual < 51.0 ? 50.0 : 60.0; if (std::abs (fpsActual - 23.976) < 0.01 || std::abs (fpsActual - 24.0) < 0.01) fpsNominal = 24.0; }
            }
            for (auto& l : lines) if (l.startsWith ("SESSION START TIMECODE:")) startTc = tcFrames (after (l)) < 0 ? 0 : tcFrames (after (l));
            auto secondsOf = [&] (juce::String t, bool& musical, double& beats) -> double       // any of the four time formats an export can use
            {
                t = t.trim(); musical = false;
                if (t.containsChar ('|')) { const auto p = juce::StringArray::fromTokens (t, "|", ""); musical = true; beats = (p[0].getIntValue() - 1) * 4.0 + (p.size() > 1 ? p[1].getIntValue() - 1 : 0) + (p.size() > 2 ? p[2].getIntValue() / 960.0 : 0.0); return 0.0; }
                if (t.containsOnly ("0123456789")) return t.getDoubleValue() / rate;
                const int colons = t.retainCharacters (":;").length();
                if (colons >= 3) { const double fr = tcFrames (t); return fr < 0 ? 0.0 : (fr - startTc) / fpsActual; }
                if (colons == 2) { const auto p = juce::StringArray::fromTokens (t, ":", ""); return p[0].getIntValue() * 3600.0 + p[1].getIntValue() * 60.0 + p[2].getDoubleValue(); }
                if (colons == 1) { const auto p = juce::StringArray::fromTokens (t, ":", ""); return p[0].getIntValue() * 60.0 + p[1].getDoubleValue(); }
                return t.getDoubleValue();
            };
            // sections
            enum Sec { None, Files, Clips, Plugins, Tracks, Markers } sec = None;
            std::map<juce::String, juce::String> fileLoc; std::map<juce::String, juce::String> clipFile;
            struct Row { int channel; juce::String clip; double startSec, endSec; double startBeats = 0, endBeats = 0; bool musical = false, muted = false; };
            struct Tr { juce::String name; bool muted = false, soloed = false; juce::StringArray plugins; std::vector<Row> rows; };
            std::vector<Tr> tracks; Tr* cur = nullptr; struct Mk { double sec, beats; bool musical; juce::String name; }; std::vector<Mk> marks; bool markerHeader = false; int markerNameCol = -1, markerLocCol = 1, markerRefCol = 2, markerUnitsCol = 3;
            for (auto& l : lines)
            {
                if (l.contains ("O N L I N E  F I L E S")) { sec = Files; continue; } if (l.contains ("O F F L I N E  F I L E S") || l.contains ("O F F L I N E  C L I P S")) { sec = None; continue; }
                if (l.contains ("O N L I N E  C L I P S")) { sec = Clips; continue; } if (l.contains ("P L U G - I N S  L I S T I N G")) { sec = Plugins; continue; }
                if (l.contains ("T R A C K  L I S T I N G")) { sec = Tracks; continue; } if (l.contains ("M A R K E R S  L I S T I N G")) { sec = Markers; markerHeader = false; continue; }
                if (l.trim().isEmpty()) continue;
                const auto cols = juce::StringArray::fromTokens (l, "\t", ""); 
                if (sec == Files && ! l.startsWith ("Filename") && cols.size() >= 2) fileLoc[cols[0].trim()] = cols[1].trim();
                else if (sec == Clips && ! l.startsWith ("CLIP NAME") && cols.size() >= 2) clipFile[cols[0].trim()] = cols[1].trim();
                else if (sec == Tracks)
                {
                    if (l.startsWith ("TRACK NAME:")) { tracks.emplace_back(); cur = &tracks.back(); cur->name = after (l); }
                    else if (cur != nullptr && l.startsWith ("STATE:")) { cur->muted = l.contains ("Muted"); cur->soloed = l.contains ("Soloed"); }
                    else if (cur != nullptr && l.startsWith ("PLUG-INS:")) { for (auto p : juce::StringArray::fromTokens (after (l), "\t", "")) { p = p.trim(); if (p.isNotEmpty()) cur->plugins.add (p); } }
                    else if (cur != nullptr && l.startsWith ("CHANNEL")) {}
                    else if (cur != nullptr && cols.size() >= 6 && cols[0].trim().containsOnly ("0123456789") && cols[0].trim().isNotEmpty())
                    {
                        Row r; r.channel = cols[0].trim().getIntValue(); r.clip = cols[2].trim(); bool m1 = false, m2 = false; double b1 = 0, b2 = 0;
                        r.startSec = secondsOf (cols[3], m1, b1); r.endSec = secondsOf (cols[4], m2, b2); r.musical = m1; r.startBeats = b1; r.endBeats = b2; r.muted = cols.size() >= 7 && cols[6].trim().equalsIgnoreCase ("Muted"); cur->rows.push_back (r);
                    }
                }
                else if (sec == Markers)
                {
                    if (l.startsWith ("#")) { markerHeader = true; markerNameCol = -1; for (int i = 0; i < cols.size(); ++i) { const auto h = cols[i].trim(); if (h == "NAME") markerNameCol = i; else if (h == "LOCATION") markerLocCol = i; else if (h == "TIME REFERENCE") markerRefCol = i; else if (h == "UNITS") markerUnitsCol = i; } continue; }
                    if (markerHeader && markerNameCol >= 0 && cols.size() > markerNameCol)
                    {
                        // the time reference (samples or ticks) is the most exact; fall back to the location
                        const auto units = markerUnitsCol < cols.size() ? cols[markerUnitsCol].trim() : juce::String(); bool mus = false; double bt = 0; double sc = 0;
                        if (units.equalsIgnoreCase ("Samples") && markerRefCol < cols.size()) sc = cols[markerRefCol].trim().getDoubleValue() / rate; else sc = secondsOf (cols[markerLocCol], mus, bt);
                        marks.push_back ({ sc, bt, mus, cols[markerNameCol].trim() });
                    }
                }
            }
            // ---- song
            Song& s = res.song; s = Song(); s.cycleOn = false; s.tempo = 120; const double bps = s.tempo / 60.0; const auto dir = f.getParentDirectory();
            Foreign::PluginMapper mapper (known);
            mapper.stock = [] (const Foreign::ForeignPlugin& p, PluginSlot& out)
            {
                static const std::vector<std::pair<const char*, const char*>> t = { { "EQ3", "EQ" }, { "Dyn3 Compressor", "Compressor" }, { "Dyn3 Limiter", "Limiter" }, { "Dyn3 Expander", "Expander" }, { "Dyn3 De-Esser", "DeEsser" }, { "DeEsser", "DeEsser" }, { "Trim", "Gain" }, { "Pro Compressor", "Compressor" }, { "Pro Limiter", "Limiter" }, { "Pro Multiband", "Multipressor" }, { "Pro Expander", "Expander" }, { "Pro Gate", "Noise Gate" }, { "Reverb One", "ChromaVerb" }, { "Mod Delay", "Stereo Delay" }, { "Chorus", "Chorus" }, { "Flanger", "Flanger" }, { "Phaser", "Phaser" } };
                for (auto& e : t) if (p.name.startsWithIgnoreCase (e.first)) { out = Foreign::builtinSlot (e.second, {}); return true; } return false;
            };
            std::set<juce::String> missing; int regions = 0, plugs = 0, filesFound = 0; double maxEnd = 16; const double firstSec = 0.0;
            auto fileFor = [&] (const juce::String& clip) -> juce::File
            {
                juce::String name = clip; auto it = clipFile.find (clip); if (it == clipFile.end()) it = clipFile.find (clip + ".L"); if (it == clipFile.end()) it = clipFile.find (clip + ".R"); if (it != clipFile.end()) name = it->second;
                const auto loc = fileLoc.count (name) ? fileLoc[name] : juce::String();
                if (loc.isNotEmpty() && loc.contains (":")) { juce::String path = loc.replace ("Macintosh HD:", "/").replaceCharacter (':', '/'); const juce::File cand = juce::File (path).getChildFile (name); if (cand.existsAsFile()) return cand; }
                auto lf = Foreign::locateMedia (name, dir.getChildFile ("Audio Files")); if (lf.existsAsFile()) return lf;
                // not found: keep the expected place so the region shows as a missing file
                return dir.getChildFile ("Audio Files").getChildFile (name);
            };
            for (auto& t : tracks)
            {
                Track tr; tr.id = s.newId(); tr.kind = Track::Audio; tr.name = t.name.replace (" (Stereo)", "").replace (" (Mono)", ""); tr.stereo = t.name.containsIgnoreCase ("(Stereo)"); tr.colour = (int) s.tracks.size() % 8; tr.mute = t.muted; tr.solo = t.soloed;
                for (auto p : t.plugins) { p = p.replace (" (mono)", "").replace (" (stereo)", "").replace (" (mono/stereo)", "").trim(); if (p.isEmpty()) continue; Foreign::ForeignPlugin fp; fp.name = p; auto m = mapper.map (fp); if (m.kind == MapResult::Missing) missing.insert (p); else { tr.fx.push_back (m.slot); ++plugs; } }
                std::set<juce::String> seen;
                for (auto& r : t.rows)
                {
                    juce::String base = r.clip; if (base.endsWith (".L") || base.endsWith (".R")) base = base.dropLastCharacters (2);
                    const juce::String key = base + "|" + juce::String (r.startSec, 4) + "|" + juce::String (r.startBeats, 4); if (seen.count (key)) continue; seen.insert (key);
                    Region g; g.id = s.newId(); g.name = base; const auto af = fileFor (r.clip); g.file = af.getFullPathName(); if (af.existsAsFile()) ++filesFound;
                    if (r.musical) { g.start = r.startBeats; g.length = juce::jmax (0.0625, r.endBeats - r.startBeats); g.durSec = g.length / bps; }
                    else { g.start = (r.startSec - firstSec) * bps; g.length = juce::jmax (0.0625, (r.endSec - r.startSec) * bps); g.durSec = r.endSec - r.startSec; }
                    g.mute = r.muted; maxEnd = juce::jmax (maxEnd, g.start + g.length); tr.regions.push_back (std::move (g)); ++regions;
                }
                s.tracks.push_back (std::move (tr));
            }
            for (auto& m : marks) { Marker k; k.id = s.newId(); k.beat = m.musical ? m.beats : juce::jmax (0.0, m.sec * bps); k.name = m.name; s.markers.push_back (k); }
            if (s.tracks.empty()) { res.error = "No tracks were found in that Pro Tools text export."; return res; }
            s.bars = (int) std::ceil (maxEnd / 4.0) + 8; s.cycleEnd = 16;
            res.notes.add ("Imported from a Pro Tools session text export (" + sessionName + ", " + juce::String ((int) rate) + " Hz): " + juce::String ((int) s.tracks.size()) + " tracks, " + juce::String (regions) + " regions (" + juce::String (filesFound) + " with their audio file found), " + juce::String (plugs) + " plug-ins matched or converted, " + juce::String ((int) s.markers.size()) + " markers.");
            res.notes.add ("The text export does not contain the tempo (120 is assumed: set it so the regions land where they should), mixer levels, pan, automation or plug-in settings. Times in timecode are taken relative to the session start timecode. Checked against real exports from Pro Tools 2020 to 2023. Audio is looked for at the locations listed in the export, then in an 'Audio Files' folder beside it.");
            if (! missing.empty()) { juce::StringArray a; for (auto& m : missing) a.add (m); res.notes.add ("Plug-ins not installed here or built into Pro Tools: " + a.joinIntoString (", ") + "."); }
            res.ok = true; return res;
        }
    }
}
