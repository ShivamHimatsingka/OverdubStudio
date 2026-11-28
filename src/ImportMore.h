#pragma once
// Readers for Studio One, Audacity (.aup3 and legacy .aup), Pro Tools (.ptx), and the closed binary projects of Cubase, Nuendo and Cakewalk.
//
// HONESTY NOTE: none of these have been run on a real file yet. They are written from the published or reverse-engineered descriptions of each format
// (Studio One: zip of XML; Audacity: SQLite database holding a binary dictionary + document and the sample blocks; Pro Tools: XOR-scrambled block file, as
// documented by the open "ptformat" work; Cubase/Nuendo/Cakewalk: RIFF-style chunk files). Every reader says in its report what it did and did not find, and treats
// anything it cannot place as "not read" instead of guessing silently. Testing against real files for each DAW is the next step.

#include <sqlite3.h>

namespace Foreign
{
    // ------------------------------------------------------------------------------------------------ shared pieces
    /** Writes mono or multi-channel float samples to a WAV file the importer owns. */
    inline bool writeWav (const juce::File& f, const std::vector<std::vector<float>>& ch, double rate)
    {
        if (ch.empty() || ch[0].empty()) return false;
        f.getParentDirectory().createDirectory(); f.deleteFile();
        auto* out = new juce::FileOutputStream (f); if (! out->openedOk()) { delete out; return false; }
        juce::WavAudioFormat wav; std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (out, rate, (unsigned) ch.size(), 32, {}, 0));
        if (w == nullptr) { delete out; return false; }
        std::vector<const float*> p; for (auto& c : ch) p.push_back (c.data());
        return w->writeFromFloatArrays (p.data(), (int) ch.size(), (int) ch[0].size());
    }

    /** Printable text runs of a binary file: ASCII and UTF-16LE, at least `minLen` characters. */
    inline juce::StringArray textRuns (const unsigned char* d, size_t n, int minLen = 4)
    {
        juce::StringArray out; size_t i = 0;
        while (i < n)
        {
            size_t j = i; while (j < n && d[j] >= 0x20 && d[j] < 0x7f) ++j;
            if ((int) (j - i) >= minLen) out.add (juce::String::fromUTF8 ((const char*) d + i, (int) (j - i)));
            size_t k = i; juce::String w; while (k + 1 < n && d[k + 1] == 0 && d[k] >= 0x20 && d[k] < 0x7f) { w += (juce::juce_wchar) d[k]; k += 2; }
            if (w.length() >= minLen) out.add (w);
            i = juce::jmax (j, i) + 1; if (k > i) i = k;
        }
        return out;
    }

    inline bool isAudioName (const juce::String& s) { return s.endsWithIgnoreCase (".wav") || s.endsWithIgnoreCase (".aif") || s.endsWithIgnoreCase (".aiff") || s.endsWithIgnoreCase (".flac") || s.endsWithIgnoreCase (".mp3") || s.endsWithIgnoreCase (".caf") || s.endsWithIgnoreCase (".ogg") || s.endsWithIgnoreCase (".wv") || s.endsWithIgnoreCase (".w64") || s.endsWithIgnoreCase (".bwf"); }

    /** Finds a media file named in a project: as written, then beside the project, then in the usual media folders (searched one level down). */
    inline juce::File locateMedia (const juce::String& written, const juce::File& projectDir)
    {
        const auto unix = written.replaceCharacter ('\\', '/'); juce::File f (unix);
        if (juce::File::isAbsolutePath (unix) && f.existsAsFile()) return f;
        const auto leaf = unix.fromLastOccurrenceOf ("/", false, false);
        for (auto* sub : { "", "Audio", "Audio Files", "Media", "Samples", "Recorded", "Pool", "Imported" })
        {
            auto a = projectDir.getChildFile (sub).getChildFile (leaf); if (a.existsAsFile()) return a;
            auto b = projectDir.getChildFile (sub).getChildFile (unix); if (b.existsAsFile()) return b;
        }
        const auto hits = projectDir.findChildFiles (juce::File::findFiles, true, leaf);
        return hits.isEmpty() ? f : hits.getFirst();
    }

    inline double audioSeconds (const juce::File& f)
    {
        juce::AudioFormatManager m; m.registerBasicFormats();
        if (std::unique_ptr<juce::AudioFormatReader> r { m.createReaderFor (f) }) return r->sampleRate > 0 ? (double) r->lengthInSamples / r->sampleRate : 0.0;
        return 0.0;
    }

    /** Adds one audio region at `startSec` for a file, creating the track on demand. */
    inline Region audioRegion (Song& s, const juce::File& f, double startSec, double offsetSec = 0, double durSec = 0)
    {
        Region r; r.id = s.newId(); r.file = f.getFullPathName(); r.name = f.getFileNameWithoutExtension(); r.offset = offsetSec;
        const double dur = durSec > 0 ? durSec : juce::jmax (0.05, audioSeconds (f) - offsetSec);
        const auto m = s.map(); r.start = m.beatAtSeconds (startSec); r.length = juce::jmax (0.0625, m.beatAtSeconds (startSec + dur) - r.start); r.durSec = dur;
        return r;
    }

    // ================================================================================================ Audacity
    namespace Audacity
    {
        struct XNode { juce::String tag; std::map<juce::String, juce::String> attr; std::vector<XNode> kids; const XNode* find (const juce::String& t) const { for (auto& k : kids) if (k.tag == t) return &k; return nullptr; } };

        /** Decodes the project document of an .aup3: a name dictionary plus a stream of tags and typed attributes (layout read from a real Audacity 3.7 project).
            Codes: 0 char size, 1 start tag, 2 end tag, 3 string, 4 int, 5 bool, 6 long, 7 long long, 8 size_t, 9 float, 10 double, 11 data, 12 raw, 13 push, 14 pop, 15 name.
            Names have a u16 id and a u16 length in bytes; text is 4 bytes per character in the file seen (the char size is the byte after code 0). */
        inline bool decodeDoc (const juce::MemoryBlock& dict, const juce::MemoryBlock& doc, XNode& root)
        {
            enum { CharSize = 0, StartTag = 1, EndTag = 2, String = 3, Int = 4, Bool = 5, Long = 6, LongLong = 7, SizeT = 8, Float = 9, Double = 10, Data = 11, Raw = 12, Push = 13, Pop = 14, Name = 15 };
            std::map<int, juce::String> names; int cs = 2;
            auto rd = [] (const unsigned char* d, size_t n, size_t& p, int bytes) -> uint64_t { uint64_t v = 0; for (int i = 0; i < bytes && p < n; ++i) v |= (uint64_t) d[p++] << (8 * i); return v; };
            auto str = [&] (const unsigned char* d, size_t n, size_t& p, size_t lenBytes) { juce::String s; lenBytes = juce::jmin (lenBytes, n - p);
                if (cs == 4) { for (size_t i = 0; i + 3 < lenBytes; i += 4) s += (juce::juce_wchar) (d[p + i] | (d[p + i + 1] << 8) | (d[p + i + 2] << 16) | (d[p + i + 3] << 24)); }
                else if (cs == 2) { for (size_t i = 0; i + 1 < lenBytes; i += 2) s += (juce::juce_wchar) (d[p + i] | (d[p + i + 1] << 8)); }
                else s = juce::String::fromUTF8 ((const char*) d + p, (int) lenBytes);
                p += lenBytes; return s; };
            { const auto* d = (const unsigned char*) dict.getData(); const size_t n = dict.getSize(); size_t p = 0;
              while (p < n) { const int c = d[p++]; if (c == CharSize) cs = (int) rd (d, n, p, 1); else if (c == Name) { const int id = (int) rd (d, n, p, 2); const size_t len = (size_t) rd (d, n, p, 2); names[id] = str (d, n, p, len); } else break; } }
            const auto* d = (const unsigned char*) doc.getData(); const size_t n = doc.getSize(); size_t p = 0; if (n < 2) return false;
            std::vector<XNode*> stack; root = {}; stack.push_back (&root); int nodes = 0;
            auto nm = [&] (int id) { auto it = names.find (id); return it == names.end() ? juce::String ("?") : it->second; };
            while (p < n)
            {
                const int c = d[p++];
                switch (c)
                {
                    case CharSize: cs = (int) rd (d, n, p, 1); break;
                    case Name: { const int id = (int) rd (d, n, p, 2); const size_t len = (size_t) rd (d, n, p, 2); names[id] = str (d, n, p, len); break; }
                    case StartTag: { const int id = (int) rd (d, n, p, 2); stack.back()->kids.emplace_back(); stack.back()->kids.back().tag = nm (id); stack.push_back (&stack.back()->kids.back()); ++nodes; break; }
                    case EndTag: { rd (d, n, p, 2); if (stack.size() > 1) stack.pop_back(); break; }
                    case String: { const int id = (int) rd (d, n, p, 2); const size_t len = (size_t) rd (d, n, p, 4); stack.back()->attr[nm (id)] = str (d, n, p, len); break; }
                    case Int: { const int id = (int) rd (d, n, p, 2); stack.back()->attr[nm (id)] = juce::String ((int) (int32_t) rd (d, n, p, 4)); break; }
                    case Bool: { const int id = (int) rd (d, n, p, 2); stack.back()->attr[nm (id)] = rd (d, n, p, 1) ? "1" : "0"; break; }
                    case Long: { const int id = (int) rd (d, n, p, 2); stack.back()->attr[nm (id)] = juce::String ((int) (int32_t) rd (d, n, p, 4)); break; }
                    case LongLong: { const int id = (int) rd (d, n, p, 2); stack.back()->attr[nm (id)] = juce::String ((juce::int64) rd (d, n, p, 8)); break; }
                    case SizeT: { const int id = (int) rd (d, n, p, 2); stack.back()->attr[nm (id)] = juce::String ((juce::int64) rd (d, n, p, 4)); break; }
                    case Float: { const int id = (int) rd (d, n, p, 2); uint32_t u = (uint32_t) rd (d, n, p, 4); float v; std::memcpy (&v, &u, 4); rd (d, n, p, 4); stack.back()->attr[nm (id)] = juce::String (v, 9); break; }
                    case Double: { const int id = (int) rd (d, n, p, 2); uint64_t u = rd (d, n, p, 8); double v; std::memcpy (&v, &u, 8); rd (d, n, p, 4); stack.back()->attr[nm (id)] = juce::String (v, 15); break; }
                    case Data: case Raw: { const size_t len = (size_t) rd (d, n, p, 4); p += juce::jmin (len, n - p); break; }
                    case Push: case Pop: break;
                    default: return nodes > 0;
                }
            }
            return nodes > 0;
        }

        struct AliasBlock { juce::String file; juce::int64 start = 0; int channel = 0; juce::int64 len = 0; };
        inline std::vector<AliasBlock> aliasParams;       // alias blocks of the project being read (legacy .aup)
        struct Clip { double offsetSec = 0, trimL = 0, trimR = 0; std::vector<std::pair<juce::int64, juce::int64>> blocks; };       // block ids (or -1) with their length
        struct TrackInfo { juce::String name; double rate = 44100, gain = 1, pan = 0; bool mute = false, solo = false; int channel = 2; bool linked = false; std::vector<Clip> clips; };

        inline void collect (const XNode& n, std::vector<TrackInfo>& out, std::vector<std::pair<double, juce::String>>& labels, double& tempo, juce::StringArray& notes)
        {
            if (n.tag == "wavetrack")
            {
                TrackInfo t; auto g = [&] (const char* k, const char* d) { auto it = n.attr.find (k); return it == n.attr.end() ? juce::String (d) : it->second; };
                t.name = g ("name", "Audio"); t.rate = g ("rate", "44100").getDoubleValue(); t.gain = g ("gain", "1").getDoubleValue(); t.pan = g ("pan", "0").getDoubleValue(); t.mute = g ("mute", "0").getIntValue() != 0; t.solo = g ("solo", "0").getIntValue() != 0; t.channel = g ("channel", "2").getIntValue(); t.linked = g ("linked", "0").getIntValue() != 0;
                for (auto& c : n.kids)
                    if (c.tag == "waveclip")
                    {
                        Clip cl; auto it = c.attr.find ("offset"); if (it != c.attr.end()) cl.offsetSec = it->second.getDoubleValue(); it = c.attr.find ("trimLeft"); if (it != c.attr.end()) cl.trimL = it->second.getDoubleValue(); it = c.attr.find ("trimRight"); if (it != c.attr.end()) cl.trimR = it->second.getDoubleValue();
                        for (auto& sq : c.kids) if (sq.tag == "sequence") for (auto& wb : sq.kids) if (wb.tag == "waveblock")
                        {
                            juce::int64 id = -1, len = 0; auto a = wb.attr.find ("blockid");
                            if (a != wb.attr.end()) { id = a->second.getLargeIntValue(); if (id < 0) { len = -id; id = -1; } }        // a negative block id is silence as long as minus the id
                            else for (auto& b : wb.kids)
                            {
                                if (b.tag == "silentblockfile") { id = -1; auto l = b.attr.find ("len"); len = l != b.attr.end() ? l->second.getLargeIntValue() : 0; }
                                else if (b.tag == "pcmaliasblockfile") { id = -3; auto l = b.attr.find ("aliaslen"); len = l != b.attr.end() ? l->second.getLargeIntValue() : 0; aliasParams.push_back ({ b.attr.count ("aliasfile") ? b.attr.at ("aliasfile") : juce::String(), b.attr.count ("aliasstart") ? b.attr.at ("aliasstart").getLargeIntValue() : 0, b.attr.count ("aliaschannel") ? b.attr.at ("aliaschannel").getIntValue() : 0, len }); id = -3 - (juce::int64) (aliasParams.size() - 1); }
                                else { auto f = b.attr.find ("filename"); if (f != b.attr.end()) id = -2; auto l = b.attr.find ("len"); if (l != b.attr.end()) len = l->second.getLargeIntValue(); }
                            }
                            cl.blocks.push_back ({ id, len });
                        }
                        t.clips.push_back (std::move (cl));
                    }
                out.push_back (std::move (t)); return;
            }
            if (n.tag == "label") { auto t = n.attr.find ("t"); auto ti = n.attr.find ("title"); if (t != n.attr.end()) labels.push_back ({ t->second.getDoubleValue(), ti != n.attr.end() ? ti->second : juce::String() }); }
            if (n.tag == "project") { auto t = n.attr.find ("time_signature_tempo"); if (t == n.attr.end()) t = n.attr.find ("tempo"); if (t != n.attr.end() && t->second.getDoubleValue() > 1) tempo = t->second.getDoubleValue(); }
            for (auto& k : n.kids) collect (k, out, labels, tempo, notes);
        }

        inline SessionImport::Result build (std::vector<TrackInfo>& tracks, std::vector<std::pair<double, juce::String>>& labels, double tempo, const juce::File& outDir,
                                           std::function<bool (juce::int64 id, std::vector<float>& smp)> blockReader, const juce::String& source)
        {
            SessionImport::Result res; Song& s = res.song; s = Song(); s.cycleOn = false; s.tempo = juce::jlimit (20.0, 400.0, tempo);
            double maxEnd = 16; int clips = 0, bad = 0; outDir.createDirectory();
            for (size_t ti = 0; ti < tracks.size(); ++ti)
            {
                auto& t = tracks[ti]; const bool stereoPair = t.linked && ti + 1 < tracks.size();       // a linked wave track is the left channel; the next one is its right channel
                Track tr; tr.id = s.newId(); tr.kind = Track::Audio; tr.name = t.name; tr.colour = (int) s.tracks.size() % 8; tr.volume = (float) juce::jlimit (0.0, 1.4, t.gain); tr.pan = (float) juce::jlimit (-1.0, 1.0, t.pan); tr.mute = t.mute; tr.solo = t.solo; tr.stereo = stereoPair || t.channel == 2;
                int ci = 0;
                auto gather = [&] (const Clip& c) { std::vector<float> all; for (auto& b : c.blocks) { std::vector<float> smp; if (b.first == -1) smp.assign ((size_t) juce::jmax<juce::int64> (0, b.second), 0.0f); else if (! blockReader (b.first, smp)) { ++bad; smp.assign ((size_t) juce::jmax<juce::int64> (0, b.second), 0.0f); } all.insert (all.end(), smp.begin(), smp.end()); } return all; };
                for (size_t k = 0; k < t.clips.size(); ++k)
                {
                    auto& c = t.clips[k]; auto left = gather (c); if (left.empty()) continue;
                    std::vector<std::vector<float>> chans { left };
                    if (stereoPair && k < tracks[ti + 1].clips.size()) { auto right = gather (tracks[ti + 1].clips[k]); right.resize (left.size(), 0.0f); chans.push_back (std::move (right)); }
                    auto f = outDir.getChildFile (juce::File::createLegalFileName (t.name) + "_" + juce::String (++ci) + ".wav");
                    if (! writeWav (f, chans, t.rate)) { ++bad; continue; }
                    const double total = (double) left.size() / t.rate, visible = juce::jmax (0.01, total - c.trimL - c.trimR);
                    auto r = audioRegion (s, f, c.offsetSec + c.trimL, c.trimL, visible); maxEnd = juce::jmax (maxEnd, r.start + r.length); tr.regions.push_back (std::move (r)); ++clips;
                }
                if (stereoPair) ++ti;
                s.tracks.push_back (std::move (tr));
            }
            for (auto& l : labels) { Marker m; m.id = s.newId(); m.beat = s.map().beatAtSeconds (l.first); m.name = l.second; s.markers.push_back (m); }
            if (s.tracks.empty()) { res.error = "No audio tracks were found in that Audacity project."; return res; }
            s.bars = (int) std::ceil (maxEnd / 4.0) + 8; s.cycleEnd = 16;
            res.notes.add ("Imported from " + source + ": " + juce::String ((int) s.tracks.size()) + " tracks, " + juce::String (clips) + " clips (rewritten as WAV files in " + outDir.getFullPathName() + "), " + juce::String ((int) labels.size()) + " labels as markers; track gain, pan, mute and solo are kept.");
            if (bad > 0) res.notes.add (juce::String (bad) + " audio blocks could not be read and were replaced by silence.");
            res.notes.add ("Audacity stores no tempo or effect chains in the project that are carried here (applied effects are already in the audio). Checked against projects saved by Audacity 3.7 (a mono clip and a stereo pair) and legacy .aup test projects (block files, aliased files, missing files); label tracks are written from the format description.");
            res.ok = true; return res;
        }

        inline SessionImport::Result readAup3 (const juce::File& f, const juce::File& outDir)
        {
            SessionImport::Result err; sqlite3* db = nullptr;
            if (sqlite3_open_v2 (f.getFullPathName().toRawUTF8(), &db, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) { err.error = "That Audacity project could not be opened."; if (db) sqlite3_close (db); return err; }
            juce::MemoryBlock dict, doc; auto blob = [&] (const char* sql, int col, juce::MemoryBlock& out) { sqlite3_stmt* st = nullptr; if (sqlite3_prepare_v2 (db, sql, -1, &st, nullptr) != SQLITE_OK) return false; bool ok = false; if (sqlite3_step (st) == SQLITE_ROW) { out.replaceAll (sqlite3_column_blob (st, col), (size_t) sqlite3_column_bytes (st, col)); ok = out.getSize() > 0; } sqlite3_finalize (st); return ok; };
            bool ok = blob ("SELECT dict, doc FROM project LIMIT 1", 0, dict) && blob ("SELECT dict, doc FROM project LIMIT 1", 1, doc);
            if (! ok) ok = blob ("SELECT dict, doc FROM autosave LIMIT 1", 0, dict) && blob ("SELECT dict, doc FROM autosave LIMIT 1", 1, doc);
            XNode root; if (! ok || ! decodeDoc (dict, doc, root)) { sqlite3_close (db); err.error = "The Audacity project document could not be decoded."; return err; }
            std::vector<TrackInfo> tracks; std::vector<std::pair<double, juce::String>> labels; double tempo = 120; juce::StringArray notes; collect (root, tracks, labels, tempo, notes);
            auto reader = [&] (juce::int64 id, std::vector<float>& smp)
            {
                sqlite3_stmt* st = nullptr; if (sqlite3_prepare_v2 (db, "SELECT sampleformat, samples FROM sampleblocks WHERE blockid = ?", -1, &st, nullptr) != SQLITE_OK) return false;
                sqlite3_bind_int64 (st, 1, id); bool got = false;
                if (sqlite3_step (st) == SQLITE_ROW)
                {
                    const int fmt = sqlite3_column_int (st, 0); const auto* b = (const unsigned char*) sqlite3_column_blob (st, 1); const int n = sqlite3_column_bytes (st, 1);
                    if (fmt == 0x0004000F) { smp.resize ((size_t) n / 4); std::memcpy (smp.data(), b, smp.size() * 4); got = true; }
                    else if (fmt == 0x00020001) { smp.resize ((size_t) n / 2); for (size_t i = 0; i < smp.size(); ++i) smp[i] = (int16_t) (b[2 * i] | (b[2 * i + 1] << 8)) / 32768.0f; got = true; }
                    else if (fmt == 0x00040001) { smp.resize ((size_t) n / 3); for (size_t i = 0; i < smp.size(); ++i) { int v = b[3 * i] | (b[3 * i + 1] << 8) | (b[3 * i + 2] << 16); if (v & 0x800000) v |= ~0xffffff; smp[i] = v / 8388608.0f; } got = true; }
                }
                sqlite3_finalize (st); return got;
            };
            auto r = build (tracks, labels, tempo, outDir, reader, "an Audacity project (.aup3)"); sqlite3_close (db); return r;
        }

        /** Legacy .aup: an XML file with the audio in <name>_data/ as small .au block files. */
        inline SessionImport::Result readAup (const juce::File& f, const juce::File& outDir)
        {
            aliasParams.clear();
            SessionImport::Result err; auto xml = juce::parseXML (f);
            if (xml == nullptr) { err.error = "That Audacity project could not be parsed."; return err; }
            std::function<void (const juce::XmlElement&, XNode&)> conv = [&] (const juce::XmlElement& e, XNode& n) { n.tag = e.getTagName().fromLastOccurrenceOf (":", false, false); for (int i = 0; i < e.getNumAttributes(); ++i) n.attr[e.getAttributeName (i)] = e.getAttributeValue (i); for (auto* c : e.getChildIterator()) { n.kids.emplace_back(); conv (*c, n.kids.back()); } };
            XNode root; conv (*xml, root);
            std::vector<TrackInfo> tracks; std::vector<std::pair<double, juce::String>> labels; double tempo = 120; juce::StringArray notes; collect (root, tracks, labels, tempo, notes);
            // the blocks are named, not numbered: re-read the file names in the same order
            std::vector<juce::String> names; std::function<void (const juce::XmlElement&)> walk = [&] (const juce::XmlElement& e) { if (e.hasTagName ("simpleblockfile") || e.getTagName().endsWith (":simpleblockfile")) names.push_back (e.getStringAttribute ("filename")); for (auto* c : e.getChildIterator()) walk (*c); }; walk (*xml);
            const auto dataDir = f.getSiblingFile (f.getFileNameWithoutExtension() + "_data"); size_t next = 0;
            for (auto& t : tracks) for (auto& c : t.clips) for (auto& b : c.blocks) if (b.first == -2) b.first = (juce::int64) next++;
            juce::AudioFormatManager afm; afm.registerBasicFormats();
            auto reader = [&] (juce::int64 id, std::vector<float>& smp)
            {
                if (id <= -3)                                    // an alias block: samples of another audio file
                {
                    const size_t k = (size_t) (-3 - id); if (k >= aliasParams.size()) return false; auto& ab = aliasParams[k]; juce::File af = juce::File::isAbsolutePath (ab.file) ? juce::File (ab.file) : f.getParentDirectory().getChildFile (ab.file);
                    if (! af.existsAsFile()) af = f.getSiblingFile (f.getFileNameWithoutExtension() + "_data").getChildFile (ab.file); if (! af.existsAsFile()) return false;
                    std::unique_ptr<juce::AudioFormatReader> rd (afm.createReaderFor (af)); if (rd == nullptr) return false; const int n = (int) juce::jmin<juce::int64> (ab.len, rd->lengthInSamples - ab.start); if (n <= 0) return false;
                    juce::AudioBuffer<float> buf (juce::jmax (1, (int) rd->numChannels), n); rd->read (&buf, 0, n, ab.start, true, true); smp.assign (buf.getReadPointer (juce::jmin (ab.channel, buf.getNumChannels() - 1)), buf.getReadPointer (juce::jmin (ab.channel, buf.getNumChannels() - 1)) + n); return true;
                }
                if (id < 0 || (size_t) id >= names.size()) return false;
                const auto hits = dataDir.findChildFiles (juce::File::findFiles, true, names[(size_t) id]); if (hits.isEmpty()) return false;
                juce::MemoryBlock mb; if (! hits[0].loadFileAsData (mb) || mb.getSize() < 24) return false; const auto* d = (const unsigned char*) mb.getData();
                const bool le = std::memcmp (d, "dns.", 4) == 0;                  // Audacity writes the Sun/NeXT .au header in the machine's own byte order
                if (! le && std::memcmp (d, ".snd", 4) != 0) return false;
                auto rd32 = [&] (int o) -> juce::uint32 { return le ? (juce::uint32) d[o + 3] << 24 | (juce::uint32) d[o + 2] << 16 | (juce::uint32) d[o + 1] << 8 | d[o] : (juce::uint32) d[o] << 24 | (juce::uint32) d[o + 1] << 16 | (juce::uint32) d[o + 2] << 8 | d[o + 3]; };
                const juce::uint32 off = rd32 (4), enc = rd32 (12); if (off >= mb.getSize()) return false; const auto* b = d + off; const size_t n = mb.getSize() - off;
                if (enc == 3) { smp.resize (n / 2); for (size_t i = 0; i < smp.size(); ++i) smp[i] = (int16_t) (le ? (b[2 * i + 1] << 8 | b[2 * i]) : (b[2 * i] << 8 | b[2 * i + 1])) / 32768.0f; return true; }
                if (enc == 4) { smp.resize (n / 3); for (size_t i = 0; i < smp.size(); ++i) { int v = le ? (b[3 * i + 2] << 16 | b[3 * i + 1] << 8 | b[3 * i]) : (b[3 * i] << 16 | b[3 * i + 1] << 8 | b[3 * i + 2]); if (v & 0x800000) v |= ~0xffffff; smp[i] = v / 8388608.0f; } return true; }
                if (enc == 6) { smp.resize (n / 4); for (size_t i = 0; i < smp.size(); ++i) { juce::uint32 u = le ? (juce::uint32) b[4 * i + 3] << 24 | (juce::uint32) b[4 * i + 2] << 16 | (juce::uint32) b[4 * i + 1] << 8 | b[4 * i] : (juce::uint32) b[4 * i] << 24 | (juce::uint32) b[4 * i + 1] << 16 | (juce::uint32) b[4 * i + 2] << 8 | b[4 * i + 3]; std::memcpy (&smp[i], &u, 4); } return true; }
                return false;
            };
            return build (tracks, labels, tempo, outDir, reader, "a legacy Audacity project (.aup)");
        }
    }

    // ================================================================================================ Studio One
    // Layout read from a real Studio One 7 song (a zip of XML): Song/song.xml lists the tracks, Devices/audiomixer.xml, musictrackdevice.xml and audiosynthfolder.xml hold the
    // channels, inserts and instruments, and every channel is found by its UID.
    namespace StudioOne
    {
        inline std::unique_ptr<juce::XmlElement> readXml (juce::ZipFile& zip, const juce::String& name)
        {
            const int i = zip.getIndexOfFileName (name); if (i < 0) return nullptr;
            std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (i)); if (! in) return nullptr;
            auto text = in->readEntireStreamAsString(); if (text.startsWithChar ((juce::juce_wchar) 0xfeff)) text = text.substring (1);
            return juce::parseXML (text);
        }

        inline juce::String uidOf (const juce::XmlElement& e, const char* id)
        {
            for (auto* c : e.getChildWithTagNameIterator ("UID")) if (c->getStringAttribute ("x:id") == id) return c->getStringAttribute ("uid");
            return {};
        }

        inline int argb (const juce::String& hex) { return hex.length() >= 6 ? (hex.getHexValue32() & 0xffffff) : 0; }

        /** Reads a VST2 effect bank (.fxb) and returns its chunk, if it has one. */
        inline juce::MemoryBlock fxbChunk (const juce::MemoryBlock& mb)
        {
            const auto* d = (const unsigned char*) mb.getData(); const size_t n = mb.getSize();
            if (n < 60 || std::memcmp (d, "CcnK", 4) != 0 || std::memcmp (d + 8, "FBCh", 4) != 0) return {};
            const size_t sz = (size_t) ((juce::uint32) d[0x34] << 24 | (juce::uint32) d[0x35] << 16 | (juce::uint32) d[0x36] << 8 | d[0x37]);
            return 0x38 + sz <= n ? juce::MemoryBlock (d + 0x38, sz) : juce::MemoryBlock();
        }

        inline SessionImport::Result read (const juce::File& f, const juce::KnownPluginList* known, const juce::File& outDir)
        {
            SessionImport::Result res; juce::ZipFile zip (f); if (zip.getNumEntries() == 0) { res.error = "That Studio One song could not be opened as a zip archive."; return res; }
            auto songXml = readXml (zip, "Song/song.xml"); if (songXml == nullptr) { res.error = "That archive has no Song/song.xml: it is not a Studio One song."; return res; }
            auto mixer = readXml (zip, "Devices/audiomixer.xml"), music = readXml (zip, "Devices/musictrackdevice.xml"), synths = readXml (zip, "Devices/audiosynthfolder.xml"), meta = readXml (zip, "metainfo.xml");
            outDir.createDirectory(); Song& s = res.song; s = Song(); s.cycleOn = false; s.tempo = 120;
            if (meta != nullptr) for (auto* a : meta->getChildWithTagNameIterator ("Attribute"))
            {
                const auto id = a->getStringAttribute ("id"), v = a->getStringAttribute ("value");
                if (id == "Media:Tempo" && v.getDoubleValue() >= 20) s.tempo = v.getDoubleValue();
                else if (id == "Media:TimeSignatureNumerator" && v.getIntValue() > 0) s.sigNum = v.getIntValue();
                else if (id == "Media:TimeSignatureDenominator" && v.getIntValue() > 0) s.sigDen = v.getIntValue();
            }
            std::function<const juce::XmlElement* (const juce::XmlElement&, const char*)> findTag = [&] (const juce::XmlElement& e, const char* tag) -> const juce::XmlElement* { if (e.hasTagName (tag)) return &e; for (auto* c : e.getChildIterator()) if (auto* r = findTag (*c, tag)) return r; return nullptr; };
            if (auto* seg = findTag (*songXml, "TempoMapSegment")) { const double spb = seg->getDoubleAttribute ("tempo", 0.0); if (spb > 0.0) s.tempo = juce::jlimit (20.0, 400.0, 60.0 / spb); }
            if (auto* sg = findTag (*songXml, "TimeSignatureMapSegment")) { s.sigNum = juce::jmax (1, sg->getIntAttribute ("numerator", s.sigNum)); s.sigDen = juce::jmax (1, sg->getIntAttribute ("denominator", s.sigDen)); }
            // channels by UID: mixer groups (audio tracks, buses, synth outputs), music track channels, synth devices
            struct Chan { const juce::XmlElement* el = nullptr; juce::String kind; juce::String group; };
            std::map<juce::String, Chan> byUid; std::map<juce::String, juce::String> synthName;           // synth channel uid -> instrument name
            auto addChannels = [&] (const juce::XmlElement* root)
            { if (root == nullptr) return; std::function<void (const juce::XmlElement&, const juce::String&)> w = [&] (const juce::XmlElement& e, const juce::String& grp)
              { if (e.hasTagName ("ChannelGroup")) { for (auto* c : e.getChildIterator()) { const auto u = uidOf (*c, "uniqueID"); if (u.isNotEmpty()) byUid[u] = { c, c->getTagName(), e.getStringAttribute ("name") }; } return; } for (auto* c : e.getChildIterator()) w (*c, grp); }; w (*root, {}); };
            addChannels (mixer.get()); addChannels (music.get());
            if (synths != nullptr) for (auto* a : synths->getChildWithTagNameIterator ("Attributes"))
            {
                juce::String name; if (auto* dd = a->getChildByName ("Attributes")) (void) dd;
                for (auto* c : a->getChildWithTagNameIterator ("Attributes")) if (c->getStringAttribute ("x:id") == "deviceData") name = c->getStringAttribute ("name");
                if (auto* lst = a->getChildByName ("List")) for (auto* u : lst->getChildWithTagNameIterator ("UID")) synthName[u->getStringAttribute ("uid")] = name;
                synthName[uidOf (*a, "uniqueID")] = name;
                for (auto* c : a->getChildWithTagNameIterator ("Attributes")) if (c->getStringAttribute ("x:id") == "deviceData") synthName[uidOf (*c, "uniqueID")] = name;
            }
            Foreign::PluginMapper mapper (known); std::set<juce::String> missing; int plugs = 0, withState = 0, regions = 0, notesN = 0, audioRegions = 0;
            auto stockOf = [] (const juce::String& n) -> juce::String
            {
                static const std::vector<std::pair<const char*, const char*>> t = { { "Pro EQ", "EQ" }, { "Compressor", "Compressor" }, { "Limiter", "Limiter" }, { "Gate", "Noise Gate" }, { "Expander", "Expander" }, { "Room Reverb", "ChromaVerb" }, { "OpenAIR", "Space Designer" }, { "Analog Delay", "Echo" },
                    { "Chorus", "Chorus" }, { "Flanger", "Flanger" }, { "Phaser", "Phaser" }, { "Tremolo", "Tremolo" }, { "Bitcrusher", "Bitcrusher" }, { "Distortion", "Distortion" }, { "Fat Channel", "Compressor" }, { "Binaural Pan", "Binaural Panner" }, { "Auto Filter", "AutoFilter" }, { "De-Esser", "DeEsser" } };
                for (auto& e : t) if (n.startsWithIgnoreCase (e.first)) return e.second; return {};
            };
            auto inserts = [&] (const juce::XmlElement& chan, Track& t)
            {
                for (auto* a : chan.getChildWithTagNameIterator ("Attributes")) if (a->getStringAttribute ("x:id") == "Inserts")
                    for (auto* fx : a->getChildWithTagNameIterator ("Attributes"))
                    {
                        const auto nm = fx->getStringAttribute ("name"); if (! nm.startsWith ("FX")) continue;
                        juce::String name, sub, path; for (auto* c : fx->getChildIterator()) { if (c->getStringAttribute ("x:id") == "deviceData") name = c->getStringAttribute ("name"); if (c->getStringAttribute ("x:id") == "ghostData") for (auto* ci : c->getChildWithTagNameIterator ("Attributes")) if (ci->getStringAttribute ("x:id") == "classInfo") sub = ci->getStringAttribute ("subCategory"); if (c->getStringAttribute ("x:id") == "presetPath") path = c->getStringAttribute ("text"); }
                        if (name.isEmpty()) continue;
                        PluginSlot sl; const auto eff = stockOf (name);
                        if (eff.isNotEmpty() && ! sub.containsIgnoreCase ("VST")) { sl = Foreign::builtinSlot (eff, {}); t.fx.push_back (sl); ++plugs; continue; }
                        Foreign::ForeignPlugin fp; fp.name = name; fp.format = sub.containsIgnoreCase ("VST3") ? "VST3" : (sub.containsIgnoreCase ("AU") ? "AU" : "VST");
                        if (fp.format == "VST3" && path.isNotEmpty()) { const int zi = zip.getIndexOfFileName (path); if (zi >= 0) { std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (zi)); if (in) { juce::MemoryBlock mb; in->readIntoMemoryBlock (mb); Foreign::parseVst3Preset (mb, fp); } } }
                        auto m = mapper.map (fp); if (m.kind == Foreign::MapResult::Missing) { missing.insert (name); continue; } t.fx.push_back (m.slot); ++plugs; if (m.stateLoaded) ++withState;
                    }
            };
            std::map<juce::String, int> idOfUid; double maxEnd = 16; std::vector<std::pair<int, juce::String>> pendingOut;
            if (auto* list = findTag (*songXml, "List")) for (auto* tr : list->getChildWithTagNameIterator ("MediaTrack"))
            {
                const auto uid = uidOf (*tr, "channelID"); const bool isMusic = tr->getStringAttribute ("mediaType") == "Music";
                Track t; t.id = s.newId(); t.kind = isMusic ? Track::Instrument : Track::Audio; t.name = tr->getStringAttribute ("name", "Track"); t.colour = argb (tr->getStringAttribute ("color")) % 8;
                auto ci = byUid.find (uid);
                if (ci != byUid.end())
                {
                    auto& ch = *ci->second.el;
                    if (ch.hasAttribute ("gain")) t.volume = (float) juce::jlimit (0.0, 1.4, ch.getDoubleAttribute ("gain", 1.0));
                    if (ch.hasAttribute ("pan")) t.pan = (float) juce::jlimit (-1.0, 1.0, ch.getDoubleAttribute ("pan", 0.5) * 2.0 - 1.0);
                    t.mute = ch.getBoolAttribute ("mute"); t.solo = ch.getBoolAttribute ("solo");
                    for (auto* a : ch.getChildWithTagNameIterator ("Attributes")) if (a->getStringAttribute ("x:id") == "RecordUnit") for (auto* c : a->getChildWithTagNameIterator ("Connection")) for (auto* dd : c->getChildWithTagNameIterator ("Attributes")) { t.arm = dd->getBoolAttribute ("recordArmed"); t.monitor = dd->getBoolAttribute ("monitorActive"); }
                    if (isMusic) { t.midiTranspose = ch.getIntAttribute ("transpose", 0); for (auto* c : ch.getChildWithTagNameIterator ("Connection")) if (c->getStringAttribute ("x:id") == "instrumentOut")
                        { const auto target = c->getStringAttribute ("objectID").upToFirstOccurrenceOf ("/", false, false); auto sn = synthName.find (target); const auto nm = sn != synthName.end() ? sn->second : c->getStringAttribute ("friendlyName"); if (nm.isNotEmpty()) { Foreign::ForeignPlugin fp; fp.name = nm; fp.instrument = true; auto m = mapper.map (fp); if (m.kind != Foreign::MapResult::Missing) { t.hasInstrument = true; t.instrument = m.slot; ++plugs; } else missing.insert (nm); } } }
                    inserts (ch, t);
                    for (auto* c : ch.getChildWithTagNameIterator ("Connection")) if (c->getStringAttribute ("x:id") == "destination") pendingOut.push_back ({ t.id, c->getStringAttribute ("objectID").upToFirstOccurrenceOf ("/", false, false) });
                }
                // events: audio events and music parts, found by their element names (no clips were present in the sample song, so these names come from the format's usual naming)
                std::function<void (const juce::XmlElement&)> ev = [&] (const juce::XmlElement& e)
                {
                    const auto tg = e.getTagName();
                    if (tg == "AudioEvent" || tg == "MusicPart")
                    {
                        Region r; r.id = s.newId(); r.name = e.getStringAttribute ("name", t.name); const double spb = 60.0 / s.tempo;
                        r.start = e.getDoubleAttribute ("start", 0.0) / spb; r.length = juce::jmax (0.0625, e.getDoubleAttribute ("length", 2.0) / spb); r.mute = e.getBoolAttribute ("mute");
                        if (tg == "MusicPart")
                        { std::function<void (const juce::XmlElement&)> nt = [&] (const juce::XmlElement& n) { if (n.hasTagName ("MusicNote") || n.hasTagName ("NoteEvent")) { Note nn; nn.id = s.newId(); nn.pitch = juce::jlimit (0, 127, n.getIntAttribute ("pitch", 60)); nn.start = n.getDoubleAttribute ("start", 0.0) / spb; nn.length = juce::jmax (0.03, n.getDoubleAttribute ("length", 0.25) / spb); nn.velocity = juce::jlimit (1, 127, (int) std::lround (n.getDoubleAttribute ("velocity", 0.8) * 127.0)); r.notes.push_back (nn); ++notesN; } for (auto* c : n.getChildIterator()) nt (*c); }; nt (e); }
                        else r.durSec = r.length * spb;
                        maxEnd = juce::jmax (maxEnd, r.start + r.length); (tg == "MusicPart" ? t.regions : t.regions).push_back (std::move (r)); ++regions; if (tg == "AudioEvent") ++audioRegions; return;
                    }
                    for (auto* c : e.getChildIterator()) ev (*c);
                };
                for (auto* c : tr->getChildIterator()) ev (*c);
                idOfUid[uid] = t.id; s.tracks.push_back (std::move (t));
            }
            // buses: mixer channels that are neither inputs, outputs, tracks nor synth outputs
            for (auto& kv : byUid)
            {
                const auto& g = kv.second.group; if (g == "AudioInput" || g == "AudioOutput" || g == "AudioTrack" || g == "AudioSynth" || g == "MusicTrack" || idOfUid.count (kv.first)) continue;
                auto& ch = *kv.second.el; if (! ch.hasAttribute ("gain")) continue;
                Track t; t.id = s.newId(); t.kind = Track::Bus; t.name = ch.getStringAttribute ("label", ch.getStringAttribute ("name", "Bus")); t.volume = (float) juce::jlimit (0.0, 1.4, ch.getDoubleAttribute ("gain", 1.0)); t.mute = ch.getBoolAttribute ("mute"); t.solo = ch.getBoolAttribute ("solo"); inserts (ch, t); idOfUid[kv.first] = t.id; s.tracks.push_back (std::move (t));
            }
            for (auto& po : pendingOut) { auto it = idOfUid.find (po.second); if (it != idOfUid.end()) if (auto* t = s.track (po.first)) t->output = it->second; }
            if (s.tracks.empty()) { res.error = "No tracks were found in that Studio One song."; return res; }
            s.bars = (int) std::ceil (maxEnd / 4.0) + 8; s.cycleEnd = 16;
            res.notes.add ("Imported from Studio One (format version " + (meta != nullptr ? juce::String ("7/8") : juce::String ("?")) + "): " + juce::String ((int) s.tracks.size()) + " tracks with name, colour, level, pan, mute, solo, record arm, output routing and " + juce::String (plugs) + " inserts/instruments matched (" + juce::String (withState) + " with saved settings), tempo " + juce::String (s.tempo, 1) + ", " + juce::String (s.sigNum) + "/" + juce::String (s.sigDen) + ".");
            res.notes.add ("Checked against a real Studio One 7 song. That song contained no audio events or music parts, so reading them (" + juce::String (regions) + " found here) is based on the usual element names and is not verified. Not carried: automation envelopes, markers, sends, VST2 bank settings (this app hosts VST3 and Audio Units), Studio One's own effect settings.");
            if (! missing.empty()) { juce::StringArray a; for (auto& m : missing) a.add (m); res.notes.add ("Not found on this Mac: " + a.joinIntoString (", ") + "."); }
            juce::ignoreUnused (audioRegions);
            res.ok = true; return res;
        }
    }

    // ================================================================================================ Pro Tools .ptx / .ptf / .pts
    // Layout checked against real sessions (Pro Tools 5 to 12) from the open ptformat project's test files and their expected output.
    namespace ProToolsBinary
    {
        struct Blk { int type = 0; juce::uint32 size = 0, content = 0, offset = 0; std::vector<Blk> kids; };

        struct Doc
        {
            juce::MemoryBlock data; bool big = false; int version = 0; juce::uint32 rate = 0;
            const unsigned char* d() const { return (const unsigned char*) data.getData(); }
            juce::uint32 u16 (size_t o) const { return big ? (juce::uint32) d()[o] << 8 | d()[o + 1] : (juce::uint32) d()[o + 1] << 8 | d()[o]; }
            juce::uint32 u32 (size_t o) const { return big ? (juce::uint32) d()[o] << 24 | (juce::uint32) d()[o + 1] << 16 | (juce::uint32) d()[o + 2] << 8 | d()[o + 3] : (juce::uint32) d()[o + 3] << 24 | (juce::uint32) d()[o + 2] << 16 | (juce::uint32) d()[o + 1] << 8 | d()[o]; }
            juce::uint64 uN (size_t o, int bytes, bool bigEnd) const { juce::uint64 v = 0; for (int i = 0; i < bytes; ++i) v |= (juce::uint64) d()[o + (size_t) (bigEnd ? bytes - 1 - i : i)] << (8 * i); return v; }
            juce::String str (size_t o) const { const juce::uint32 l = u32 (o); if (o + 4 + l > data.getSize()) return {}; return juce::String::fromUTF8 ((const char*) d() + o + 4, (int) l); }
        };

        /** Pro Tools scrambles everything after the first 20 bytes with a byte-wise XOR; the key table comes from two header bytes. */
        inline bool unscramble (juce::MemoryBlock& mb)
        {
            auto* d = (unsigned char*) mb.getData(); const size_t n = mb.getSize(); if (n < 0x40) return false;
            const int type = d[0x12], value = d[0x13]; int mul = 0; bool neg = false;
            if (type == 0x01) { mul = 53; neg = false; } else if (type == 0x05) { mul = 11; neg = true; } else return false;
            int delta = 0; for (int i = 0; i < 256; ++i) if (((i * mul) & 0xff) == value) { delta = neg ? (-i) & 0xff : i; break; }
            unsigned char table[256]; for (int i = 0; i < 256; ++i) table[i] = (unsigned char) ((i * delta) & 0xff);
            for (size_t i = 0x14; i < n; ++i) d[i] ^= table[type == 0x01 ? (i & 0xff) : ((i >> 12) & 0xff)];
            return true;
        }

        inline bool parseBlock (const Doc& D, juce::uint32 pos, Blk& out, const Blk* parent)
        {
            const size_t len = D.data.getSize(); if (pos + 11 > len || D.d()[pos] != 0x5a) return false;
            const juce::uint32 maxEnd = parent != nullptr ? parent->size + parent->offset : (juce::uint32) len;
            Blk b; b.type = (int) D.u16 (pos + 1); b.size = D.u32 (pos + 3); b.content = D.u16 (pos + 7); b.offset = pos + 7;
            if ((juce::uint64) b.size + b.offset > maxEnd || (b.type & 0xff00) != 0) return false;
            juce::uint32 jump = 0;
            for (juce::uint32 i = 1; i < b.size && pos + i + jump < maxEnd; i += jump ? jump : 1)
            {
                Blk c; jump = 0;
                if (parseBlock (D, pos + i, c, &b)) { jump = c.size + 7; b.kids.push_back (std::move (c)); }
            }
            out = std::move (b); return true;
        }

        struct WavFile { juce::String name; juce::uint64 length = 0; };
        struct RegionDef { juce::String name; int wav = -1; double start = 0, offset = 0, length = 0; };
        struct Place { int track = 0; int region = -1; double start = -1; };

        /** Start, sample offset and length of a region, each stored with a variable number of bytes (the byte counts are in the high nibbles of four header bytes). */
        inline void threePoint (const Doc& D, size_t j, double& start, double& offset, double& length)
        {
            const auto* d = D.d(); int ob, lb, sb;
            if (D.big) { ob = (d[j + 4] & 0xf0) >> 4; lb = (d[j + 3] & 0xf0) >> 4; sb = (d[j + 2] & 0xf0) >> 4; } else { ob = (d[j + 1] & 0xf0) >> 4; lb = (d[j + 2] & 0xf0) >> 4; sb = (d[j + 3] & 0xf0) >> 4; }
            auto rdv = [&] (size_t at, int bytes) -> double { if (bytes < 1 || bytes > 5) return 0.0; return (double) D.uN (at, bytes, false); };
            offset = rdv (j + 5, ob); j += (size_t) ob; length = rdv (j + 5, lb); j += (size_t) lb; start = rdv (j + 5, sb);
        }

        inline void findAll (const Blk& b, juce::uint32 content, std::vector<const Blk*>& out) { if (b.content == content) out.push_back (&b); for (auto& k : b.kids) findAll (k, content, out); }

        inline SessionImport::Result read (const juce::File& f, const juce::KnownPluginList* known)
        {
            SessionImport::Result res; Doc D; if (! f.loadFileAsData (D.data) || ! unscramble (D.data)) { res.error = "That does not look like a Pro Tools session file (.ptx/.ptf/.pts), or its header was not recognised."; return res; }
            const auto* d = D.d(); const size_t n = D.data.getSize(); D.big = d[0x11] != 0;
            if (d[0] != 0x03 && juce::String::fromUTF8 ((const char*) d, 0x100).indexOf ("0010111100101011") != 1) { res.error = "That does not look like a Pro Tools session file."; return res; }
            { Blk first; if (parseBlock (D, 0x1f, first, nullptr)) { if (first.content == 0x2067) D.version = 2 + (int) D.u32 (first.offset + 20); else if (first.content == 0x0003) { const juce::uint32 skip = (juce::uint32) D.str (first.offset + 3).length() + 8; D.version = (int) D.u32 (first.offset + 3 + skip); } }
              else { D.version = d[0x40]; if (D.version == 0) D.version = d[0x3d]; if (D.version == 0) D.version = d[0x3a] + 2; } }
            std::vector<Blk> blocks;
            for (juce::uint32 i = 20; i < n;) { Blk b; if (parseBlock (D, i, b, nullptr)) { const juce::uint32 step = b.size ? b.size + 7 : 1; blocks.push_back (std::move (b)); i += step; } else ++i; }
            std::vector<const Blk*> hits;
            for (auto& b : blocks) { hits.clear(); findAll (b, 0x1028, hits); for (auto* h : hits) D.rate = D.u32 (h->offset + 4); }
            if (D.rate < 8000 || D.rate > 384000) { res.error = "No sample rate was found in that Pro Tools session."; return res; }
            // audio files
            std::vector<WavFile> wavs;
            for (auto& b : blocks) if (b.content == 0x1004)
            {
                const juce::uint32 nw = D.u32 (b.offset + 2); size_t lenIdx = 0;
                for (auto& c : b.kids)
                {
                    if (c.content == 0x103a)
                    {
                        size_t pos = c.offset + 11; juce::uint32 cnt = 0;
                        while (pos + 8 < (size_t) c.offset + c.size && cnt < nw)
                        {
                            const auto name = D.str (pos); pos += name.length() + 4; const juce::String type = juce::String::fromUTF8 ((const char*) d + pos, 4); pos += 9;
                            if (name.contains (".grp") || name.contains ("Audio Files") || name.contains ("Fade Files")) continue;
                            const bool typed = type.contains ("WAVE") || type.contains ("EVAW") || type.contains ("AIFF") || type.contains ("FFIA") || type.contains ("fFXM") || type.contains ("MXFf");
                            const bool named = name.containsIgnoreCase (".wav") || name.containsIgnoreCase (".aif") || name.containsIgnoreCase (".mxf");
                            if (D.version < 10 ? ! typed : (type[0] != 0 ? ! typed : ! named)) continue;
                            WavFile w; w.name = name; wavs.push_back (w); ++cnt;
                        }
                    }
                    if (c.content == 0x1003) for (auto& e : c.kids) if (e.content == 0x1001 && lenIdx < wavs.size()) wavs[lenIdx++].length = D.uN (e.offset + 8, 8, D.big);
                }
            }
            // region definitions
            std::vector<RegionDef> regions;
            for (auto& b : blocks) if (b.content == 0x100b || b.content == 0x262a)
                for (auto& c : b.kids) if ((c.content == 0x1008 || c.content == 0x2629) && ! c.kids.empty())
                {
                    RegionDef r; size_t j = c.offset + 11; r.name = D.str (j); j += r.name.length() + 4;
                    threePoint (D, j, r.start, r.offset, r.length); r.wav = (int) D.u32 (c.kids[0].offset + c.kids[0].size); regions.push_back (r);
                }
            // audio tracks: each channel of a track is an entry with the same name
            struct TrackEnt { juce::String name; int channel = 0; };
            std::vector<TrackEnt> audioTracks;
            for (auto& b : blocks) if (b.content == 0x1015) for (auto& c : b.kids) if (c.content == 0x1014)
            {
                size_t j = c.offset + 2; const auto name = D.str (j); j += name.length() + 5; const juce::uint32 nch = D.u32 (j); j += 4;
                for (juce::uint32 i = 0; i < nch && i < 8; ++i, j += 2) audioTracks.push_back ({ name, (int) D.u16 (j) });
            }
            // which regions sit on which track (and where)
            std::vector<Place> places;
            for (auto& b : blocks)
            {
                if (b.content == 0x1012) { int count = 0; for (auto& c : b.kids) if (c.content == 0x1011) { for (auto& dd : c.kids) if (dd.content == 0x100f) for (auto& e : dd.kids) if (e.content == 0x100e) places.push_back ({ count, (int) D.u32 (e.offset + 4), -1.0 }); ++count; } }
                else if (b.content == 0x1054) { int count = 0; for (auto& c : b.kids) if (c.content == 0x1052) { for (auto& dd : c.kids) if (dd.content == 0x1050 && d[dd.offset + 46] != 0x01) for (auto& e : dd.kids) if (e.content == 0x104f) places.push_back ({ count, (int) D.u32 (e.offset + 4), (double) D.u32 (e.offset + 9) }); ++count; } }
            }
            // MIDI
            struct MNote { double pos, len; int note, vel; };
            std::vector<std::vector<MNote>> chunks;
            for (auto& b : blocks) if (b.content == 0x2000)
            {
                size_t k = b.offset; const size_t endK = (size_t) b.offset + b.size;
                while (k + 35 < endK)
                {
                    bool found = false; for (; k + 5 < endK; ++k) if (std::memcmp (d + k, "MdNLB", 5) == 0) { found = true; break; } if (! found) break;
                    k += 11; const juce::uint32 cnt = D.u32 (k); k += 4; const juce::uint64 zero = D.uN (k, 5, D.big); std::vector<MNote> ch;
                    for (juce::uint32 i = 0; i < cnt && k + 35 < n; ++i, k += 35) { const juce::uint64 pos = D.uN (k, 5, D.big); MNote m; m.pos = (double) (pos >= zero ? pos - zero : 0); m.note = d[k + 8]; m.len = (double) D.uN (k + 9, 5, D.big); m.vel = d[k + 17]; ch.push_back (m); }
                    chunks.push_back (std::move (ch));
                }
            }
            struct MidiReg { juce::String name; int chunk = -1; }; std::vector<MidiReg> midiRegs;
            for (auto& b : blocks) if (b.content == 0x2002 || b.content == 0x2634) for (auto& c : b.kids) if (c.content == 0x2001 || c.content == 0x2633) for (auto& dd : c.kids) if (dd.content == 0x1007 || dd.content == 0x2628)
            { MidiReg r; r.name = D.str (dd.offset + 2); r.chunk = (int) D.u32 (dd.offset + dd.size); midiRegs.push_back (r); }
            std::vector<juce::String> midiTrackNames; for (auto& b : blocks) if (b.content == 0x2519) for (auto& c : b.kids) if (c.content == 0x251a) midiTrackNames.push_back (D.str (c.offset + 4));
            struct MPlace { int track; int region; double start; }; std::vector<MPlace> mplaces; const double zeroTicks = 1000000000000.0 * 0.0 + 1.0e12 * 0.0; (void) zeroTicks; const juce::uint64 ZERO = 0xe8d4a51000ULL;
            for (auto& b : blocks) if (b.content == 0x1058) { int count = 0; for (auto& c : b.kids) if (c.content == 0x1057) { for (auto& dd : c.kids) if (dd.content == 0x1056) for (auto& e : dd.kids) if (e.content == 0x104f) { const juce::uint64 st = D.uN (e.offset + 9, 5, D.big); const juce::int64 sv = (juce::int64) st - (juce::int64) ZERO; mplaces.push_back ({ count, (int) D.u32 (e.offset + 4), (double) (sv < 0 ? -sv : sv) }); } ++count; } }
            // plug-in names
            juce::StringArray pluginNames; for (auto& b : blocks) { hits.clear(); findAll (b, 0x1017, hits); for (auto* h : hits) for (size_t o = h->offset; o + 8 < (size_t) h->offset + h->size; ++o) { const juce::uint32 l = D.u32 (o); if (l >= 3 && l < 64 && o + 4 + l <= n) { bool ok = true; for (juce::uint32 q = 0; q < l; ++q) if (d[o + 4 + q] < 0x20 || d[o + 4 + q] > 0x7e) { ok = false; break; } if (ok) { const auto nm = juce::String::fromUTF8 ((const char*) d + o + 4, (int) l); if (! pluginNames.contains (nm) && ! nm.containsIgnoreCase ("Pro Tools") && nm.containsAnyOf (" abcdefghijklmnopqrstuvwxyz") && pluginNames.size() < 64) pluginNames.add (nm); break; } } } }
            // ---- build the song (positions are in samples of the session rate; 120 BPM is assumed because the tempo map is not decoded)
            Song& s = res.song; s = Song(); s.cycleOn = false; s.tempo = 120; const auto dir = f.getParentDirectory(); double maxEnd = 16; int placed = 0, missingFiles = 0, notesN = 0;
            // tempo map: block 0x2028, a list of "Const"/"TMS" entries (each 61 bytes: position in ticks from the session origin at +30, tempo as a double at +40), layout as decoded by
            // an independent tool and checked on the sample sessions (all at 120 BPM). Positions are 960000 ticks per quarter note.
            struct TP { double beat, sec, bpm; }; std::vector<TP> tmap;
            {
                const juce::uint64 ORIGIN = 0xe8d4a51000ULL; std::vector<const Blk*> tb; for (auto& b : blocks) findAll (b, 0x2028, tb);
                for (auto* b : tb)
                {
                    const size_t o = b->offset; if (o + 40 > n) continue; const juce::uint32 cnt = D.u32 (o + 2 + 5 + 2 + 4); if (cnt == 0 || cnt > 4000) continue;
                    size_t q = o + 2 + 5 + 2 + 4 + 4 + 4; std::vector<TP> v;
                    for (juce::uint32 i = 0; i < cnt && q + 61 <= n; ++i, q += 61)
                    {
                        if (std::memcmp (d + q, "Const", 5) != 0) break; const juce::uint64 pos = D.uN (q + 30, 8, D.big); juce::uint64 bits = D.uN (q + 40, 8, D.big); double bpm; std::memcpy (&bpm, &bits, 8);
                        if (! (bpm >= 10.0 && bpm <= 999.0)) continue; const double beat = pos >= ORIGIN ? (double) (pos - ORIGIN) / 960000.0 : 0.0; v.push_back ({ beat, 0.0, bpm });
                    }
                    if (! v.empty()) { tmap = v; break; }
                }
                if (tmap.empty()) tmap.push_back ({ 0.0, 0.0, 120.0 });
                std::sort (tmap.begin(), tmap.end(), [] (const TP& a, const TP& b) { return a.beat < b.beat; });
                for (size_t i = 1; i < tmap.size(); ++i) tmap[i].sec = tmap[i - 1].sec + (tmap[i].beat - tmap[i - 1].beat) * 60.0 / tmap[i - 1].bpm;
                s.tempo = juce::jlimit (20.0, 400.0, tmap.front().bpm); for (size_t i = 1; i < tmap.size(); ++i) if (std::abs (tmap[i].bpm - tmap[i - 1].bpm) > 0.005) s.tempoPoints.push_back ({ tmap[i].beat, juce::jlimit (20.0, 400.0, tmap[i].bpm), false });
            }
            const double bps = s.tempo / 60.0; juce::ignoreUnused (bps);
            auto beatsOf = [&] (double samples) { const double sec = samples / (double) D.rate; size_t i = 0; while (i + 1 < tmap.size() && tmap[i + 1].sec <= sec) ++i; return tmap[i].beat + (sec - tmap[i].sec) * tmap[i].bpm / 60.0; };
            std::vector<juce::String> trackOrder; for (auto& t : audioTracks) if (! trackOrder.empty() ? trackOrder.back() != t.name : true) { if (std::find (trackOrder.begin(), trackOrder.end(), t.name) == trackOrder.end()) trackOrder.push_back (t.name); }
            std::map<juce::String, int> idxOfName;
            for (auto& nm : trackOrder) { Track t; t.id = s.newId(); t.kind = Track::Audio; t.name = nm; t.colour = (int) s.tracks.size() % 8; for (auto& e : audioTracks) if (e.name == nm) { t.stereo = false; } idxOfName[nm] = (int) s.tracks.size(); s.tracks.push_back (std::move (t)); }
            int ch = 0; for (auto& e : audioTracks) { int c2 = 0; for (auto& x : audioTracks) c2 += x.name == e.name; if (c2 > 1) s.tracks[(size_t) idxOfName[e.name]].stereo = true; ++ch; }
            std::set<juce::String> seen;
            for (auto& pl : places)
            {
                // the track number counts channels of every audio track in order; map it back to a track name
                if (pl.track < 0 || pl.track >= (int) audioTracks.size() || pl.region < 0 || pl.region >= (int) regions.size()) continue;
                const auto& te = audioTracks[(size_t) pl.track]; const auto& rg = regions[(size_t) pl.region];
                const juce::String key = te.name + "|" + juce::String (pl.region) + "|" + juce::String (pl.start); if (seen.count (key)) continue; seen.insert (key);
                Region r; r.id = s.newId(); r.name = rg.name; const double startSamples = pl.start >= 0 ? pl.start : rg.start;
                r.start = beatsOf (startSamples); r.length = juce::jmax (0.0625, beatsOf (startSamples + rg.length) - r.start); r.durSec = rg.length / D.rate; r.offset = rg.offset / D.rate;
                if (rg.wav >= 0 && rg.wav < (int) wavs.size()) { const auto af = Foreign::locateMedia (wavs[(size_t) rg.wav].name, dir.getChildFile ("Audio Files")); r.file = af.getFullPathName(); if (! af.existsAsFile()) ++missingFiles; }
                else continue;
                maxEnd = juce::jmax (maxEnd, r.start + r.length); s.tracks[(size_t) idxOfName[te.name]].regions.push_back (std::move (r)); ++placed;
            }
            std::map<juce::String, int> midiIdx;
            for (auto& mp : mplaces)
            {
                if (mp.track < 0 || mp.track >= (int) midiTrackNames.size() || mp.region < 0 || mp.region >= (int) midiRegs.size() || midiRegs[(size_t) mp.region].chunk < 0 || midiRegs[(size_t) mp.region].chunk >= (int) chunks.size()) continue;
                const auto& tn = midiTrackNames[(size_t) mp.track]; auto it = midiIdx.find (tn);
                if (it == midiIdx.end()) { Track t; t.id = s.newId(); t.kind = Track::Instrument; t.name = tn; t.colour = (int) s.tracks.size() % 8; midiIdx[tn] = (int) s.tracks.size(); s.tracks.push_back (std::move (t)); it = midiIdx.find (tn); }
                Region r; r.id = s.newId(); r.name = midiRegs[(size_t) mp.region].name; r.start = mp.start / 960000.0; double endBeat = 0;
                for (auto& m : chunks[(size_t) midiRegs[(size_t) mp.region].chunk]) { Note nn; nn.id = s.newId(); nn.pitch = juce::jlimit (0, 127, m.note); nn.start = m.pos / 960000.0; nn.length = juce::jmax (0.03, m.len / 960000.0); nn.velocity = juce::jlimit (1, 127, m.vel); endBeat = juce::jmax (endBeat, nn.start + nn.length); r.notes.push_back (nn); ++notesN; }
                r.length = juce::jmax (1.0, std::ceil (endBeat)); maxEnd = juce::jmax (maxEnd, r.start + r.length); s.tracks[(size_t) it->second].regions.push_back (std::move (r));
            }
            juce::ignoreUnused (known);
            if (s.tracks.empty()) { res.error = "No tracks were found in that Pro Tools session."; return res; }
            s.bars = (int) std::ceil (maxEnd / 4.0) + 8; s.cycleEnd = 16;
            res.notes.add ("Pro Tools session (version " + juce::String (D.version) + ", " + juce::String ((int) D.rate) + " Hz): " + juce::String ((int) s.tracks.size()) + " tracks, " + juce::String (placed) + " audio regions placed (from " + juce::String ((int) wavs.size()) + " audio files), " + juce::String (notesN) + " MIDI notes.");
            res.notes.add ("Region positions and lengths come from the session's region records (checked against real sessions and their expected listings). The tempo map is read (block 0x2028; the sample sessions all use 120 BPM, so changes are unverified) and region positions follow it. Meter changes, mixer levels, pan, mute/solo, automation and plug-in settings are not decoded." + juce::String (pluginNames.isEmpty() ? juce::String() : " Plug-in names found in the session: " + pluginNames.joinIntoString (", ") + "."));
            if (missingFiles > 0) res.notes.add (juce::String (missingFiles) + " audio regions point at files that are not next to the session (look in its Audio Files folder).");
            res.ok = true; return res;
        }
    }

    // ================================================================================================ Cubase, Nuendo, Cakewalk
    namespace RiffProjects
    {
        /** The closed chunk files of Cubase (.cpr), Nuendo (.npr) and Cakewalk (.cwp): the chunk tree is walked, and what can be recognised as text is used: audio file paths
            (the pool), track names and plug-in names near known class names. The arrangement itself is in unpublished structures and is not decoded. */
        inline SessionImport::Result read (const juce::File& f, const juce::String& program)
        {
            SessionImport::Result res; juce::MemoryBlock mb; if (! f.loadFileAsData (mb) || mb.getSize() < 16) { res.error = "That project file could not be read."; return res; }
            const auto* d = (const unsigned char*) mb.getData(); const size_t n = mb.getSize();
            if (std::memcmp (d, "RIFF", 4) != 0 && std::memcmp (d, "NUND", 4) != 0 && std::memcmp (d, "RIFX", 4) != 0) { res.error = "This is not a " + program + " project (no chunk header)."; return res; }
            // Cubase's own container: after "RIFF" <len> "NUND" come ROOT/ARCH chunks (big-endian lengths); inside an ARCH chunk the nodes are 0xFFFFFFFE (container) or 0xFFFFFFFF (object)
            // followed by a length-prefixed name and a u16. The application's name and version are in the first object; the node names give the track and event classes present.
            juce::String createdBy; std::map<juce::String, int> nodeNames;
            if (std::memcmp (d, "RIFF", 4) == 0 && n > 16)
            {
                auto be32 = [&] (size_t o) { return (juce::uint32) d[o] << 24 | (juce::uint32) d[o + 1] << 16 | (juce::uint32) d[o + 2] << 8 | d[o + 3]; };
                for (size_t i = 12; i + 12 < n; ++i)
                    if (d[i] == 0xff && d[i + 1] == 0xff && d[i + 2] == 0xff && (d[i + 3] == 0xff || d[i + 3] == 0xfe))
                    {
                        const juce::uint32 l = be32 (i + 4); if (l < 3 || l > 80 || i + 8 + l > n) continue;
                        bool ok = true; for (juce::uint32 k = 0; k < l - (d[i + 7 + l] == 0 ? 1u : 0u); ++k) if (d[i + 8 + k] < 0x20 || d[i + 8 + k] > 0x7e) { ok = false; break; } if (! ok) continue;
                        const auto nm = juce::String::fromUTF8 ((const char*) d + i + 8, (int) l).trimCharactersAtEnd (juce::String::charToString (0)); ++nodeNames[nm];
                        if (nm == "Version" || nm == "PAppVersion") { const size_t q = i + 8 + l + 2 + 4; if (q + 8 < n) { const juce::uint32 a = be32 (q); if (a > 0 && a < 60 && q + 4 + a < n) { createdBy = juce::String::fromUTF8 ((const char*) d + q + 4, (int) a).trimCharactersAtEnd (juce::String::charToString (0)); const size_t q2 = q + 4 + a; const juce::uint32 b = be32 (q2); if (b > 0 && b < 40 && q2 + 4 + b < n) createdBy += " " + juce::String::fromUTF8 ((const char*) d + q2 + 4, (int) b).trimCharactersAtEnd (juce::String::charToString (0)); } } }
                    }
            }
            int trackNodes = 0; for (auto& kv : nodeNames) if (kv.first.contains ("TrackEvent") || kv.first == "MTrack") trackNodes += kv.second;
            const auto runs = textRuns (d, n, 4); juce::StringArray audio, plug, tracks;
            for (auto& r : runs)
            {
                if (isAudioName (r) && ! audio.contains (r)) audio.add (r);
                else if ((r.endsWithIgnoreCase (".vst3") || r.endsWithIgnoreCase (".dll")) && ! plug.contains (r)) plug.add (r.fromLastOccurrenceOf ("/", false, false).fromLastOccurrenceOf ("\\", false, false));
            }
            Song& s = res.song; s = Song(); s.cycleOn = false; s.tempo = 120; const auto dir = f.getParentDirectory(); double maxEnd = 16; int found = 0;
            for (auto& a : audio)
            {
                const auto af = locateMedia (a, dir); Track t; t.id = s.newId(); t.kind = Track::Audio; t.name = af.getFileNameWithoutExtension(); t.colour = (int) s.tracks.size() % 8;
                if (af.existsAsFile()) { auto r = audioRegion (s, af, 0.0); maxEnd = juce::jmax (maxEnd, r.start + r.length); t.regions.push_back (std::move (r)); ++found; }
                s.tracks.push_back (std::move (t));
            }
            if (s.tracks.empty()) { res.error = program + "'s project file is a closed format and no audio file references could be read from it. In " + program + " use File > Export > Project to DAWproject (version 13 and later), or export the tracks as audio and import those."; return res; }
            s.bars = (int) std::ceil (maxEnd / 4.0) + 8; s.cycleEnd = 16;
            res.notes.add (program + " project" + (createdBy.isNotEmpty() ? " (saved by " + createdBy + ")" : juce::String()) + ": " + juce::String ((int) nodeNames.size()) + " kinds of nodes in its container, " + juce::String (trackNodes) + " track-related nodes; " + juce::String (audio.size()) + " audio file references were found in the pool, " + juce::String (found) + " located next to the project; each is one track starting at bar 1.");
            res.notes.add ("The arrangement, MIDI, mixer, automation, tempo and plug-in settings live in unpublished structures and are NOT carried." + juce::String (plug.isEmpty() ? "" : " Plug-ins the project mentions: " + plug.joinIntoString (", ") + ".") + " For a faithful move use " + program + "'s DAWproject export (Cubase/Nuendo 13+) or export stems. Not yet checked on a real project.");
            res.ok = true; return res;
        }
    }
}
