#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <map>
#include <set>
#include "Model.h"
#include "Foreign.h"

// Reads sessions made in other DAWs into a Song.
//   - Reaper projects (.rpp): a text format.
//   - DAWproject (.dawproject): the open exchange format written by Bitwig Studio, Studio One, Cubase and others.
// Anything that cannot be carried over is listed in Result::notes so the user is told.

namespace SessionImport
{
struct Result
{
    bool ok = false;
    juce::String error;
    Song song;
    juce::StringArray notes;
};

inline float gainToFader (double g) { return (float) std::cbrt (juce::jlimit (0.0, 1.4, g) / 1.4); }

/** Looks for an installed plug-in with this name. */
inline bool findPlugin (const juce::KnownPluginList* known, const juce::StringArray& candidateNames, bool instrument,
                        const juce::String& formatHint, PluginSlot& out)
{
    if (known == nullptr) return false;
    int bestScore = 0;
    juce::PluginDescription best;
    for (auto& d : known->getTypes())
    {
        if (d.isInstrument != instrument) continue;
        for (auto& n : candidateNames)
            if (n.isNotEmpty() && d.name.equalsIgnoreCase (n))
            {
                const int score = 1 + (formatHint.isNotEmpty() && d.pluginFormatName.containsIgnoreCase (formatHint) ? 1 : 0);
                if (score > bestScore) { bestScore = score; best = d; }
            }
    }
    if (bestScore == 0) return false;
    out = { best.name, best.createXml()->toString(), {} };
    return true;
}

struct Summary
{
    int midiRegions = 0, audioRegions = 0, missingFiles = 0, stretched = 0, skippedItems = 0, pluginsFound = 0, sends = 0, sendsDropped = 0;
    std::set<juce::String> pluginsMissing;
    int pluginsWithState = 0;
    bool tempoChanges = false, oddMeter = false, groups = false, splitTracks = false, extraTakes = false;

    void write (Result& r, const juce::String& source) const
    {
        auto& s = r.song;
        int inst = 0, audio = 0, bus = 0, autoTracks = 0;
        for (auto& t : s.tracks)
        {
            inst += t.kind == Track::Instrument; audio += t.kind == Track::Audio; bus += t.kind == Track::Bus;
            autoTracks += ! t.volAuto.empty() || ! t.panAuto.empty();
        }
        r.notes.add ("Imported from " + source + ": " + juce::String ((int) s.tracks.size()) + " tracks (" + juce::String (inst) + " instrument, "
                     + juce::String (audio) + " audio, " + juce::String (bus) + " bus), " + juce::String (midiRegions) + " MIDI regions, "
                     + juce::String (audioRegions) + " audio regions, tempo " + juce::String (s.tempo, 1) + ".");
        if (sends > 0) r.notes.add (juce::String (sends) + " sends were recreated.");
        if (autoTracks > 0) r.notes.add ("Volume/pan automation was imported on " + juce::String (autoTracks) + " tracks.");
        if (pluginsWithState > 0) r.notes.add (juce::String (pluginsWithState) + " VST3 plug-ins carried their saved settings from the file.");
        if (pluginsFound > 0) r.notes.add (juce::String (pluginsFound) + " plug-ins were matched to ones installed here. Audio Units whose saved settings the file stores in a form this app can read keep them; the others open with default settings.");
        if (! pluginsMissing.empty())
        {
            juce::StringArray names;
            for (auto& n : pluginsMissing) names.add (n);
            r.notes.add ("Not found on this Mac, or built into the other DAW (left out): " + names.joinIntoString (", ") + ".");
        }
        if (missingFiles > 0) r.notes.add (juce::String (missingFiles) + " audio files could not be found; their regions are shown as \"File not found\".");
        if (stretched > 0) r.notes.add (juce::String (stretched) + " audio regions were time-stretched or pitch-shifted in the original; they play at their original speed here.");
        if (skippedItems > 0) r.notes.add (juce::String (skippedItems) + " items were skipped (muted, empty or an unsupported kind).");
        if (sendsDropped > 0) r.notes.add (juce::String (sendsDropped) + " sends could not be recreated (sends here must go to a bus).");
        if (tempoChanges) r.notes.add ("The session has tempo changes; they were imported as a tempo map (ramps and curves other than straight lines are approximated).");
        if (oddMeter) r.notes.add ("The session is not in 4/4; it is shown in 4/4 here.");
        if (groups) r.notes.add ("Folder/group tracks were flattened; the tracks inside them go straight to the main output.");
        if (splitTracks) r.notes.add ("Tracks holding both MIDI and audio were split into two tracks.");
        if (extraTakes) r.notes.add ("Items with several takes: only the first take was imported.");
    }
};

// ============================================================================
// Reaper
// ============================================================================
struct RppNode
{
    juce::StringArray head;
    std::vector<juce::StringArray> lines;
    std::vector<RppNode> kids;

    const juce::StringArray* line (const char* key) const
    {
        for (auto& l : lines) if (l.size() > 0 && l[0] == key) return &l;
        return nullptr;
    }
    double num (const char* key, int index, double def = 0) const
    {
        if (auto* l = line (key)) if (index < l->size()) return (*l)[index].getDoubleValue();
        return def;
    }
    juce::String str (const char* key, int index) const
    {
        if (auto* l = line (key)) if (index < l->size()) return (*l)[index];
        return {};
    }
    const RppNode* kid (const char* name) const
    {
        for (auto& k : kids) if (k.head.size() > 0 && k.head[0] == name) return &k;
        return nullptr;
    }
};

inline juce::StringArray rppTokens (const juce::String& line)
{
    juce::StringArray out;
    auto p = line.getCharPointer();
    for (;;)
    {
        p = p.findEndOfWhitespace();
        if (p.isEmpty()) break;
        const auto c = *p;
        if (c == '"' || c == '\'' || c == '`')
        {
            ++p;
            auto start = p;
            while (! p.isEmpty() && *p != c) ++p;
            out.add (juce::String (start, p));
            if (! p.isEmpty()) ++p;
        }
        else
        {
            auto start = p;
            while (! p.isEmpty() && ! p.isWhitespace()) ++p;
            out.add (juce::String (start, p));
        }
    }
    return out;
}

inline void rppParse (const juce::StringArray& lines, int& i, RppNode& node)
{
    while (i < lines.size())
    {
        const auto l = lines[i++].trim();
        if (l.isEmpty()) continue;
        if (l[0] == '<')
        {
            RppNode k;
            k.head = rppTokens (l.substring (1));
            rppParse (lines, i, k);
            // extended MIDI events are blocks; keep their place among the event lines so timing stays right
            if (k.head.size() > 0 && k.head[0].equalsIgnoreCase ("X")) node.lines.push_back (k.head);
            node.kids.push_back (std::move (k));
        }
        else if (l == ">") return;
        else node.lines.push_back (rppTokens (l));
    }
}

inline juce::File rppResolve (const juce::String& path, const juce::File& projectDir, const juce::String& recordPath)
{
    if (juce::File::isAbsolutePath (path))
    {
        juce::File f (path);
        if (f.existsAsFile()) return f;
        auto local = projectDir.getChildFile (f.getFileName());           // session moved from another machine
        if (local.existsAsFile()) return local;
        if (recordPath.isNotEmpty() && projectDir.getChildFile (recordPath).getChildFile (f.getFileName()).existsAsFile())
            return projectDir.getChildFile (recordPath).getChildFile (f.getFileName());
        return f;
    }
    const auto unix = path.replaceCharacter ('\\', '/');
    auto a = projectDir.getChildFile (unix);
    if (a.existsAsFile() || recordPath.isEmpty()) return a;
    auto b = projectDir.getChildFile (recordPath).getChildFile (unix);
    return b.existsAsFile() ? b : a;
}

/** Reads the notes of a Reaper MIDI source. Times come out in beats from the start of the source. */
inline void rppMidiNotes (const RppNode& src, const juce::File& projectDir, const juce::String& recordPath,
                          std::vector<Note>& notes, int& program, int& drumNotes)
{
    const double ticks = juce::jmax (1.0, src.num ("HASDATA", 2, 960.0));
    struct Open { double tick; int vel; bool on = false; };
    std::map<int, Open> open;     // channel * 128 + pitch
    double t = 0;
    bool any = false;
    for (auto& l : src.lines)
    {
        if (l.size() < 2) continue;
        const auto key = l[0].toLowerCase();
        if (key == "x") { t += l[1].getDoubleValue(); continue; }
        if (key != "e" && key != "em") continue;
        t += l[1].getDoubleValue();
        any = true;
        if (key == "em" || l.size() < 5) continue;
        const int status = l[2].getHexValue32(), d1 = l[3].getHexValue32() & 127, d2 = l[4].getHexValue32() & 127;
        const int type = status & 0xf0, ch = status & 0x0f;
        if (type == 0xc0 && program < 0) program = d1;
        const int k = ch * 128 + d1;
        if (type == 0x90 && d2 > 0) open[k] = { t, d2, true };
        else if (type == 0x80 || type == 0x90)
        {
            auto it = open.find (k);
            if (it != open.end() && it->second.on)
            {
                notes.push_back ({ 0, d1, it->second.tick / ticks, juce::jmax (0.03, (t - it->second.tick) / ticks), it->second.vel });
                if (ch == 9) ++drumNotes;
                it->second.on = false;
            }
        }
    }
    if (any) return;
    const auto path = src.str ("FILE", 1);          // the notes live in a separate .mid file
    if (path.isEmpty()) return;
    juce::FileInputStream in (rppResolve (path, projectDir, recordPath));
    juce::MidiFile mf;
    if (! in.openedOk() || ! mf.readFrom (in) || mf.getTimeFormat() <= 0) return;
    const double tpq = mf.getTimeFormat();
    for (int i = 0; i < mf.getNumTracks(); ++i)
    {
        juce::MidiMessageSequence seq (*mf.getTrack (i));
        seq.updateMatchedPairs();
        for (int e = 0; e < seq.getNumEvents(); ++e)
        {
            auto* ev = seq.getEventPointer (e);
            if (! ev->message.isNoteOn()) continue;
            const double st = ev->message.getTimeStamp() / tpq;
            const double en = ev->noteOffObject != nullptr ? ev->noteOffObject->message.getTimeStamp() / tpq : st + 0.25;
            notes.push_back ({ 0, ev->message.getNoteNumber(), st, juce::jmax (0.03, en - st), (int) ev->message.getVelocity() });
            if (ev->message.getChannel() == 10) ++drumNotes;
        }
    }
}

inline Result importReaper (const juce::File& file, const juce::KnownPluginList* known)
{
    Result res;
    RppNode root;
    {
        const auto lines = juce::StringArray::fromLines (file.loadFileAsString());
        int i = 0;
        rppParse (lines, i, root);
    }
    if (root.kids.empty() || root.kids[0].head.size() == 0 || root.kids[0].head[0] != "REAPER_PROJECT")
    {
        res.error = "This is not a Reaper project file.";
        return res;
    }
    const auto& proj = root.kids[0];
    const auto projectDir = file.getParentDirectory();
    const auto recordPath = proj.str ("RECORD_PATH", 1);
    Summary sum;
    Song& s = res.song;
    s = Song(); s.cycleOn = false;
    s.tempo = juce::jlimit (20.0, 400.0, proj.num ("TEMPO", 1, 120.0));
    { const int sn = (int) proj.num ("TEMPO", 2, 4), sd = (int) proj.num ("TEMPO", 3, 4); if (sn > 0 && sn <= 64 && (sd == 1 || sd == 2 || sd == 4 || sd == 8 || sd == 16 || sd == 32)) { s.sigNum = sn; s.sigDen = sd; } else sum.oddMeter = true; }
    if (auto* te = proj.kid ("TEMPOENVEX"))
    {
        bool first = true;
        for (auto& l : te->lines)
        {
            if (l[0] != "PT" || l.size() < 3) continue;
            const double sec = l[1].getDoubleValue(), bpm = juce::jlimit (20.0, 400.0, l[2].getDoubleValue());
            const bool ramp = l.size() < 4 || l[3].getIntValue() == 0;          // shape 0 = linear
            if (first && sec < 1.0e-6) { s.tempo = bpm; first = false; if (ramp && te->lines.size() > 1) { /* ramp from the start */ } s.baseRamp = ramp && l.size() >= 4; continue; }
            first = false;
            const double beat = TempoMap (s.tempo, s.tempoPoints).beatAtSeconds (sec);
            s.tempoPoints.push_back ({ beat, bpm, l.size() >= 4 && ramp });
        }
    }
    const TempoMap tmap = s.map();
    const double bps = s.tempo / 60.0;      // beats per second at the start
    double maxEnd = 16;
    for (auto& l : proj.lines)                                  // markers and regions
        if (l.size() >= 3 && l[0] == "MARKER") { Marker m; m.id = s.newId(); m.beat = tmap.beatAtSeconds (l[2].getDoubleValue()); m.name = l.size() > 3 ? l[3] : juce::String(); if (m.name.isEmpty()) m.name = "Marker " + l[1]; s.markers.push_back (m); }
    if (auto* mv = proj.line ("MASTER_VOLUME")) if (mv->size() > 1) s.master = (float) juce::jlimit (0.0, 1.0, (*mv)[1].getDoubleValue() * 0.8);

    std::vector<const RppNode*> rt; std::vector<int> stackIds;

    for (auto& k : proj.kids) if (k.head.size() > 0 && k.head[0] == "TRACK") rt.push_back (&k);

    struct Made { int midiId = 0, audioId = 0, busId = 0; };
    std::vector<Made> made (rt.size());

    for (size_t ti = 0; ti < rt.size(); ++ti)
    {
        const auto& tn = *rt[ti];
        std::vector<Region> midi, audio;
        int program = -1, drumNotes = 0, allNotes = 0;

        for (auto& item : tn.kids)
        {
            if (item.head.size() == 0 || item.head[0] != "ITEM") continue;
            if (item.num ("MUTE", 1, 0) != 0) { ++sum.skippedItems; continue; }
            int sources = 0;
            for (auto& k : item.kids) sources += k.head.size() > 0 && k.head[0] == "SOURCE";
            if (sources > 1) sum.extraTakes = true;
            const RppNode* src = item.kid ("SOURCE");
            double soffs = item.num ("SOFFS", 1, 0);
            while (src != nullptr && src->kid ("SOURCE") != nullptr)       // SECTION and similar wrappers
            {
                soffs += src->num ("STARTPOS", 1, 0);
                src = src->kid ("SOURCE");
            }
            if (src == nullptr || src->head.size() < 2) { ++sum.skippedItems; continue; }
            Region r;
            r.name = item.str ("NAME", 1);
            const double posSec = item.num ("POSITION", 1, 0);
            r.start = tmap.beatAtSeconds (posSec);
            r.length = juce::jmax (0.0625, tmap.beatAtSeconds (posSec + item.num ("LENGTH", 1, 1)) - r.start);
            const double bpsHere = tmap.bpmAtBeat (r.start) / 60.0;
            const auto type = src->head[1].toUpperCase();
            if (type.startsWith ("MIDI"))
            {
                std::vector<Note> notes;
                rppMidiNotes (*src, projectDir, recordPath, notes, program, drumNotes);
                const double shift = soffs * bpsHere;
                for (auto& n : notes)
                {
                    n.start -= shift;
                    if (n.start + n.length <= 0 || n.start >= r.length) continue;
                    if (n.start < 0) { n.length += n.start; n.start = 0; }
                    r.notes.push_back (n);
                }
                allNotes += (int) r.notes.size();
                if (r.name.isEmpty()) r.name = tn.str ("NAME", 1);
                midi.push_back (std::move (r));
                ++sum.midiRegions;
            }
            else if (src->str ("FILE", 1).isNotEmpty())
            {
                const auto f = rppResolve (src->str ("FILE", 1), projectDir, recordPath);
                if (! f.existsAsFile()) ++sum.missingFiles;
                r.file = f.getFullPathName();
                r.offset = juce::jmax (0.0, soffs);
                r.fadeIn = juce::jlimit (0.0, r.length, item.num ("FADEIN", 2, 0) * bpsHere);
                r.fadeOut = juce::jlimit (0.0, r.length - r.fadeIn, item.num ("FADEOUT", 2, 0) * bpsHere);
                {
                    const double rate = juce::jlimit (0.05, 20.0, item.num ("PLAYRATE", 1, 1.0)), semis = item.num ("PLAYRATE", 3, 0.0); const bool keepPitch = (int) item.num ("PLAYRATE", 2, 1) != 0;
                    const double lenSec = item.num ("LENGTH", 1, 1);
                    if (std::abs (rate - 1.0) > 0.001) { r.rate = rate; r.srcDur = lenSec * rate; r.durSec = lenSec; if (! keepPitch) r.pitch += 12.0 * std::log2 (rate); }
                    if (std::abs (semis) > 0.001) r.pitch += semis;
                    r.reverse = item.line ("REVERSE") != nullptr;
                }
                if (r.name.isEmpty()) r.name = f.getFileNameWithoutExtension();
                audio.push_back (std::move (r));
                ++sum.audioRegions;
            }
            else { ++sum.skippedItems; continue; }
        }

        const bool receives = tn.line ("AUXRECV") != nullptr;
        const bool folderParent = (int) tn.num ("ISBUS", 1, 0) == 1 && (int) tn.num ("ISBUS", 2, 0) == 1;
        const int closeLevels = (int) tn.num ("ISBUS", 1, 0) == 2 ? (int) -tn.num ("ISBUS", 2, 0) : 0;          // this track is the last child of that many folders
        const int parentOfThis = stackIds.empty() ? 0 : stackIds.back(); int stackMade = 0;
        if (folderParent && ! receives)
        {
            Track st; st.id = s.newId(); st.kind = Track::Bus; st.isStack = true; st.stackOpen = true; st.name = tn.str ("NAME", 1).isNotEmpty() ? tn.str ("NAME", 1) : "Folder"; st.colour = 6; st.parent = parentOfThis;
            st.volume = (float) juce::jlimit (0.0, 1.4, tn.num ("VOLPAN", 1, 1.0)); st.pan = (float) juce::jlimit (-1.0, 1.0, tn.num ("VOLPAN", 2, 0.0)); st.mute = tn.num ("MUTESOLO", 1, 0) != 0; st.solo = tn.num ("MUTESOLO", 2, 0) != 0;
            stackMade = st.id; stackIds.push_back (st.id); s.tracks.push_back (std::move (st)); sum.groups = true;
            if (midi.empty() && audio.empty()) continue;
        }
        struct PopGuard { std::vector<int>& v; int n; ~PopGuard() { for (int i = 0; i < n && ! v.empty(); ++i) v.pop_back(); } } popGuard { stackIds, closeLevels };

        Track base;
        base.name = tn.str ("NAME", 1);
        if (base.name.isEmpty()) base.name = "Track " + juce::String ((int) ti + 1);
        base.colour = (int) s.tracks.size() % 8; base.parent = stackMade != 0 ? stackMade : parentOfThis; base.arm = tn.num ("REC", 1, 0) != 0;
        const double vol = tn.num ("VOLPAN", 1, 1.0);
        base.volume = (float) juce::jlimit (0.0, 1.4, vol);
        base.pan = (float) juce::jlimit (-1.0, 1.0, tn.num ("VOLPAN", 2, 0.0));
        base.mute = tn.num ("MUTESOLO", 1, 0) != 0;
        base.solo = tn.num ("MUTESOLO", 2, 0) != 0;
        if (auto* env = tn.kid ("VOLENV2"); env != nullptr && env->num ("ACT", 1, 1) != 0)
            for (auto& l : env->lines)
                if (l[0] == "PT" && l.size() >= 3) base.volAuto.push_back ({ tmap.beatAtSeconds (l[1].getDoubleValue()), gainToFader (l[2].getDoubleValue() * vol) });
        if (auto* env = tn.kid ("PANENV2"); env != nullptr && env->num ("ACT", 1, 1) != 0)
            for (auto& l : env->lines)       // Reaper stores pan envelopes with left as positive
                if (l[0] == "PT" && l.size() >= 3) base.panAuto.push_back ({ tmap.beatAtSeconds (l[1].getDoubleValue()), (float) juce::jlimit (-1.0, 1.0, -l[2].getDoubleValue()) });
        auto byBeat = [] (const AutoPoint& a, const AutoPoint& b) { return a.beat < b.beat; };
        std::stable_sort (base.volAuto.begin(), base.volAuto.end(), byBeat);
        std::stable_sort (base.panAuto.begin(), base.panAuto.end(), byBeat);

        const int kind = ! midi.empty() ? Track::Instrument : (! audio.empty() ? Track::Audio : (receives ? Track::Bus : Track::Audio));

        // plug-ins: Reaper writes the saved state of each one as base64 lines below its header
        bool haveInstrument = false;
        Foreign::PluginMapper mapper (known);
        mapper.stock = [] (const Foreign::ForeignPlugin& p, PluginSlot& out)
        {
            static const std::vector<std::pair<const char*, const char*>> table = {
                { "ReaEQ", "EQ" }, { "ReaComp", "Compressor" }, { "ReaXcomp", "Multipressor" }, { "ReaGate", "Noise Gate" }, { "ReaLimit", "Limiter" }, { "ReaVerb", "ChromaVerb" }, { "ReaVerbate", "ChromaVerb" },
                { "ReaDelay", "Echo" }, { "ReaPitch", "Pitch Shifter" }, { "ReaTune", "Pitch Correction" }, { "ReaFIR", "Denoiser" }, { "ReaSurround", "Directional Mixer" },
                { "ReaStream", "" } };
            for (auto& e : table) if (p.name.startsWithIgnoreCase (e.first) && *e.second) { out = Foreign::builtinSlot (e.second, {}); return true; }
            return false;
        };
        if (auto* chain = tn.kid ("FXCHAIN"))
        {
            std::vector<bool> bypassed; for (auto& l : chain->lines) if (l.size() > 1 && l[0] == "BYPASS") bypassed.push_back (l[1].getIntValue() != 0);
            int ordinal = -1;
            for (auto& fx : chain->kids)
            {
                if (fx.head.size() < 2) continue;
                const auto tag = fx.head[0];
                if (tag != "VST" && tag != "AU" && tag != "CLAP" && tag != "JS" && tag != "DX" && tag != "LV2") continue;
                ++ordinal;
                const auto desc = fx.head[1];
                const auto prefix = desc.upToFirstOccurrenceOf (":", false, false).trim();
                auto name = desc.containsChar (':') ? desc.fromFirstOccurrenceOf (":", false, false).trim() : desc;
                const bool isInst = prefix.endsWithIgnoreCase ("i");
                juce::StringArray candidates { name };
                auto stripped = name;
                for (int n = 0; n < 2 && stripped.endsWithChar (')') && stripped.contains (" ("); ++n)
                {
                    stripped = stripped.upToLastOccurrenceOf (" (", false, false).trim();
                    candidates.add (stripped);
                }
                if (stripped.contains (": ")) candidates.add (stripped.fromLastOccurrenceOf (": ", false, false).trim());
                const juce::String hint = prefix.startsWithIgnoreCase ("VST3") ? "VST3" : (prefix.startsWithIgnoreCase ("AU") ? "AudioUnit" : "");
                PluginSlot slot; bool found = false;
                if (tag == "JS") { sum.pluginsMissing.insert (stripped.isNotEmpty() ? stripped : name); continue; }
                Foreign::ForeignPlugin fp; fp.name = stripped; fp.instrument = isInst; fp.format = tag == "AU" ? "AU" : (prefix.startsWithIgnoreCase ("VST3") ? "VST3" : tag);
                if (tag == "AU")                                  // the base64 chunk may hold the Audio Unit's ClassInfo
                {
                    juce::String b64; for (auto& l : fx.lines) if (l.size() == 1) b64 += l[0];
                    juce::MemoryOutputStream mo; if (juce::Base64::convertFromBase64 (mo, b64)) { auto ci = Foreign::findClassInfo (mo.getMemoryBlock()); if (ci.getSize() > 0) { fp.state = ci; fp.stateKind = Foreign::ForeignPlugin::AuClassInfo; } }
                }
                auto m = mapper.map (fp);
                if (m.kind == Foreign::MapResult::Missing) found = findPlugin (known, candidates, isInst, hint, slot);       // the older name match, with its looser candidates
                else { slot = m.slot; found = true; }
                if (found)
                {
                    if (isInst)
                    {
                        if (kind == Track::Instrument && ! haveInstrument) { base.hasInstrument = true; base.instrument = slot; haveInstrument = true; ++sum.pluginsFound; }
                    }
                    else
                    {
                        slot.bypass = ordinal < (int) bypassed.size() && bypassed[(size_t) ordinal];
                        base.fx.push_back (slot); ++sum.pluginsFound;
                        for (auto& pe : fx.kids)                          // automation of this plug-in's parameters
                        {
                            if (pe.head.size() < 2 || pe.head[0] != "PARMENV") continue;
                            ParamAuto pa; pa.slot = (int) base.fx.size() - 1; pa.index = pe.head[1].getIntValue(); pa.name = pe.head[1].fromFirstOccurrenceOf (":", false, false);
                            const double lo = pe.head.size() > 2 ? pe.head[2].getDoubleValue() : 0.0, hi = pe.head.size() > 3 ? pe.head[3].getDoubleValue() : 1.0;
                            for (auto& l : pe.lines) if (l.size() >= 3 && l[0] == "PT") pa.pts.push_back ({ tmap.beatAtSeconds (l[1].getDoubleValue()), (float) juce::jlimit (0.0, 1.0, (l[2].getDoubleValue() - lo) / (hi > lo ? hi - lo : 1.0)) });
                            if (! pa.pts.empty()) { std::stable_sort (pa.pts.begin(), pa.pts.end(), [] (const AutoPoint& a, const AutoPoint& b) { return a.beat < b.beat; }); base.paramAuto.push_back (std::move (pa)); }
                        }
                    }
                }
                else sum.pluginsMissing.insert (stripped.isNotEmpty() ? stripped : name);
            }
        }

        auto finish = [&] (std::vector<Region>& regions)
        {
            for (auto& r : regions)
            {
                r.id = s.newId();
                for (auto& n : r.notes) n.id = s.newId();
                maxEnd = juce::jmax (maxEnd, r.start + r.length);
            }
        };
        if (kind == Track::Instrument)
        {
            Track t = base;
            t.id = s.newId(); t.kind = Track::Instrument;
            t.drums = allNotes > 0 && drumNotes * 2 > allNotes;
            t.program = juce::jlimit (0, 127, juce::jmax (0, program));
            finish (midi);
            t.regions = std::move (midi);
            made[ti].midiId = t.id;
            s.tracks.push_back (std::move (t));
            if (! audio.empty())
            {
                Track a = base;
                a.id = s.newId(); a.kind = Track::Audio; a.name = base.name + " (audio)";
                a.hasInstrument = false; a.instrument = {}; a.fx.clear();
                finish (audio);
                a.regions = std::move (audio);
                made[ti].audioId = a.id;
                s.tracks.push_back (std::move (a));
                sum.splitTracks = true;
            }
        }
        else
        {
            Track t = base;
            t.id = s.newId(); t.kind = kind;
            t.hasInstrument = false; t.instrument = {};
            finish (audio);
            t.regions = std::move (audio);
            if (kind == Track::Bus) { t.colour = 6; made[ti].busId = t.id; } else made[ti].audioId = t.id;
            s.tracks.push_back (std::move (t));
        }
    }

    // sends: Reaper lists them on the receiving track
    for (size_t ti = 0; ti < rt.size(); ++ti)
        for (auto& l : rt[ti]->lines)
        {
            if (l[0] != "AUXRECV" || l.size() < 4) continue;
            const int from = l[1].getIntValue();
            const float level = (float) juce::jlimit (0.0, 1.4, l[3].getDoubleValue());
            if (made[ti].busId == 0 || from < 0 || from >= (int) made.size()) { ++sum.sendsDropped; continue; }
            bool any = false;
            for (int id : { made[(size_t) from].midiId, made[(size_t) from].audioId })
                if (auto* t = s.track (id)) { t->sends.push_back ({ made[ti].busId, level }); any = true; }
            if (any) ++sum.sends; else ++sum.sendsDropped;
        }

    if (s.tracks.empty()) { res.error = "No tracks were found in that Reaper project."; return res; }
    s.bars = (int) std::ceil (maxEnd / 4.0) + 8;
    s.cycleEnd = 16;
    sum.write (res, "Reaper");
    res.ok = true;
    return res;
}

// ============================================================================
// DAWproject
// ============================================================================
inline const juce::XmlElement* findDeep (const juce::XmlElement& el, const char* tag)
{
    for (auto* c : el.getChildIterator())
    {
        if (c->hasTagName (tag)) return c;
        if (auto* f = findDeep (*c, tag)) return f;
    }
    return nullptr;
}

inline Result importDawProject (const juce::File& file, const juce::KnownPluginList* known, const juce::File& extractDir)
{
    Result res;
    juce::ZipFile zip (file);
    const int projIndex = zip.getIndexOfFileName ("project.xml");
    std::unique_ptr<juce::XmlElement> xml;
    if (projIndex >= 0)
        if (std::unique_ptr<juce::InputStream> in { zip.createStreamForEntry (projIndex) })
            xml = juce::parseXML (in->readEntireStreamAsString());
    if (xml == nullptr || ! xml->hasTagName ("Project")) { res.error = "This is not a DAWproject file."; return res; }

    Summary sum;
    Song& s = res.song;
    s = Song(); s.cycleOn = false; s.tempo = 120;
    if (auto* tr = xml->getChildByName ("Transport"))
    {
        if (auto* te = tr->getChildByName ("Tempo")) s.tempo = juce::jlimit (20.0, 400.0, te->getDoubleAttribute ("value", 120.0));
        if (auto* ts = tr->getChildByName ("TimeSignature"))
            sum.oddMeter = ts->getIntAttribute ("numerator", 4) != 4 || ts->getIntAttribute ("denominator", 4) != 4;
    }
    const double tempo = s.tempo;
    auto toBeats = [tempo] (double v, const juce::String& unit) { return unit == "seconds" ? v * tempo / 60.0 : v; };

    struct Target { int track; int which; double mn, mx; bool db; };
    std::map<juce::String, int> byTrackId, byChannelId;
    std::map<juce::String, Target> targets;
    std::map<int, int> twin;
    struct PendingSend { int from; juce::String dest; float level; };
    std::vector<PendingSend> pending;

    auto paramValue = [] (const juce::XmlElement* p, double def)
    {
        if (p == nullptr) return def;
        const double v = p->getDoubleAttribute ("value", def);
        return p->getStringAttribute ("unit") == "decibel" ? (double) juce::Decibels::decibelsToGain (v) : v;
    };

    std::function<void (const juce::XmlElement&, bool)> walkStructure = [&] (const juce::XmlElement& parent, bool top)
    {
        for (auto* el : parent.getChildIterator())
        {
            if (! el->hasTagName ("Track")) continue;
            auto* ch = el->getChildByName ("Channel");
            const auto role = ch != nullptr ? ch->getStringAttribute ("role", "regular") : juce::String ("regular");
            const auto content = el->getStringAttribute ("contentType");
            const bool hasKids = el->getChildByName ("Track") != nullptr;
            if (hasKids || content == "tracks") { sum.groups = true; walkStructure (*el, false); continue; }
            const double vol = paramValue (ch != nullptr ? ch->getChildByName ("Volume") : nullptr, 1.0);
            if (role == "master" && top) { s.master = (float) juce::jlimit (0.0, 1.4, vol); continue; }

            Track t;
            t.id = s.newId();
            t.name = el->getStringAttribute ("name", "Track " + juce::String ((int) s.tracks.size() + 1));
            t.colour = (int) s.tracks.size() % 8;
            t.kind = (role == "effect" || role == "submix" || role == "master") ? Track::Bus : (content.contains ("notes") ? Track::Instrument : Track::Audio);
            if (t.kind == Track::Bus) t.colour = 6;
            t.volume = (float) juce::jlimit (0.0, 1.4, vol);
            if (ch != nullptr)
            {
                t.solo = ch->getBoolAttribute ("solo", false);
                if (auto* m = ch->getChildByName ("Mute")) t.mute = m->getBoolAttribute ("value", false);
                if (auto* v = ch->getChildByName ("Volume"))
                    targets[v->getStringAttribute ("id")] = { t.id, 0, 0, 1, v->getStringAttribute ("unit") == "decibel" };
                if (auto* p = ch->getChildByName ("Pan"))
                {
                    const double mn = p->getDoubleAttribute ("min", 0.0), mx = p->getDoubleAttribute ("max", 1.0);
                    const double v = p->getDoubleAttribute ("value", (mn + mx) * 0.5);
                    if (mx > mn) t.pan = (float) juce::jlimit (-1.0, 1.0, (v - mn) / (mx - mn) * 2.0 - 1.0);
                    targets[p->getStringAttribute ("id")] = { t.id, 1, mn, mx, false };
                }
                if (auto* devs = ch->getChildByName ("Devices"))
                    for (auto* d : devs->getChildIterator())
                    {
                        const auto tag = d->getTagName();
                        const auto name = d->getStringAttribute ("deviceName", d->getStringAttribute ("name", tag));
                        const bool isInst = d->getStringAttribute ("deviceRole") == "instrument";
                        const juce::String hint = tag.startsWith ("Vst3") ? "VST3" : (tag.startsWith ("Au") ? "AudioUnit" : (tag.startsWith ("Vst2") ? "VST" : ""));
                        PluginSlot slot;
                        if (tag.endsWith ("Plugin") && findPlugin (known, { name }, isInst, hint, slot))
                        {
                            if (hint == "VST3")                                   // the saved state travels as a .vstpreset file in the archive
                                if (auto* st = d->getChildByName ("State"))
                                {
                                    const auto rel = st->getStringAttribute ("path"); Foreign::ForeignPlugin fp; juce::MemoryBlock pre;
                                    if (rel.isNotEmpty()) { const int zi = zip.getIndexOfFileName (rel); if (zi >= 0) if (std::unique_ptr<juce::InputStream> zin { zip.createStreamForEntry (zi) }) zin->readIntoMemoryBlock (pre); }
                                    if (Foreign::parseVst3Preset (pre, fp)) { slot.state = Foreign::hostState (fp); ++sum.pluginsWithState; }
                                }
                            if (auto* en = d->getChildByName ("Enabled")) slot.bypass = ! en->getBoolAttribute ("value", true);
                            if (isInst) { if (t.kind == Track::Instrument && ! t.hasInstrument) { t.hasInstrument = true; t.instrument = slot; ++sum.pluginsFound; } }
                            else { t.fx.push_back (slot); ++sum.pluginsFound; }
                        }
                        else sum.pluginsMissing.insert (name);
                    }
                if (auto* sends = ch->getChildByName ("Sends"))
                    for (auto* sd : sends->getChildIterator())
                    {
                        const double level = sd->getChildByName ("Volume") != nullptr ? paramValue (sd->getChildByName ("Volume"), 1.0)
                                                                                       : sd->getDoubleAttribute ("volume", 1.0);
                        pending.push_back ({ t.id, sd->getStringAttribute ("destination"), (float) juce::jlimit (0.0, 1.4, level) });
                    }
                byChannelId[ch->getStringAttribute ("id")] = t.id;
            }
            byTrackId[el->getStringAttribute ("id")] = t.id;
            s.tracks.push_back (std::move (t));
        }
    };
    if (auto* st = xml->getChildByName ("Structure")) walkStructure (*st, true);
    if (s.tracks.empty()) { res.error = "No tracks were found in that DAWproject file."; return res; }

    // a track that turns out to hold the other kind of clip gets a partner track
    auto trackFor = [&] (int id, int wantKind) -> int
    {
        auto* t = s.track (id);
        if (t == nullptr || t->kind == Track::Bus) return 0;
        if (t->kind == wantKind) return id;
        if (t->regions.empty() && twin.count (id) == 0 && ! t->hasInstrument) { t->kind = wantKind; return id; }
        if (twin.count (id)) return twin[id];
        Track n;
        n.id = s.newId(); n.kind = wantKind; n.colour = t->colour; n.volume = t->volume; n.pan = t->pan; n.mute = t->mute; n.solo = t->solo;
        n.name = t->name + (wantKind == Track::Audio ? " (audio)" : " (notes)");
        twin[id] = n.id;
        const int made = n.id;
        s.tracks.push_back (std::move (n));
        sum.splitTracks = true;
        return made;
    };

    auto audioFile = [&] (const juce::XmlElement& fileEl) -> juce::File
    {
        const auto path = fileEl.getStringAttribute ("path");
        if (fileEl.getBoolAttribute ("external", false))
            return juce::File::isAbsolutePath (path) ? juce::File (path) : file.getParentDirectory().getChildFile (path);
        const int idx = zip.getIndexOfFileName (path);
        auto out = extractDir.getChildFile (juce::File::createLegalFileName (path.fromLastOccurrenceOf ("/", false, false)));
        if (idx < 0) return out;
        if (out.existsAsFile() && out.getSize() == zip.getEntry (idx)->uncompressedSize) return out;
        extractDir.createDirectory();
        if (std::unique_ptr<juce::InputStream> in { zip.createStreamForEntry (idx) })
        {
            out.deleteFile();
            juce::FileOutputStream os (out);
            if (os.openedOk()) os.writeFromInputStream (*in, -1);
        }
        return out;
    };

    double maxEnd = 16;
    auto readClips = [&] (const juce::XmlElement& clips, int trackId, const juce::String& unit)
    {
        for (auto* c : clips.getChildWithTagNameIterator ("Clip"))
        {
            Region r;
            r.name = c->getStringAttribute ("name");
            r.start = toBeats (c->getDoubleAttribute ("time", 0.0), unit);
            r.length = juce::jmax (0.0625, toBeats (c->getDoubleAttribute ("duration", 4.0), unit));
            r.mute = ! c->getBoolAttribute ("enable", true);
            if (c->hasAttribute ("loopStart") && c->hasAttribute ("loopEnd")) r.loop = (c->getDoubleAttribute ("loopEnd") - c->getDoubleAttribute ("loopStart")) < r.length - 1.0e-6;
            double offBeats = 0, offSec = 0;
            auto addOffset = [&] (const juce::XmlElement& clip, const juce::String& defUnit)
            {
                const double ps = clip.getDoubleAttribute ("playStart", 0.0);
                if (clip.getStringAttribute ("contentTimeUnit", defUnit) == "seconds") offSec += ps; else offBeats += ps;
            };
            addOffset (*c, unit);
            if (auto* notes = findDeep (*c, "Notes"))
            {
                const int dest = trackFor (trackId, Track::Instrument);
                auto* t = s.track (dest);
                if (t == nullptr) { ++sum.skippedItems; continue; }
                const double shift = offBeats + offSec * tempo / 60.0;
                int drumNotes = 0;
                for (auto* n : notes->getChildWithTagNameIterator ("Note"))
                {
                    Note note;
                    note.id = s.newId();
                    note.pitch = juce::jlimit (0, 127, n->getIntAttribute ("key", 60));
                    note.start = n->getDoubleAttribute ("time", 0.0) - shift;
                    note.length = juce::jmax (0.03, n->getDoubleAttribute ("duration", 0.25));
                    note.velocity = juce::jlimit (1, 127, (int) std::round (n->getDoubleAttribute ("vel", 0.8) * 127.0));
                    if (note.start + note.length <= 0 || note.start >= r.length) continue;
                    if (note.start < 0) { note.length += note.start; note.start = 0; }
                    drumNotes += n->getIntAttribute ("channel", 0) == 9;
                    r.notes.push_back (note);
                }
                if (! r.notes.empty() && drumNotes * 2 > (int) r.notes.size()) t->drums = true;
                if (r.name.isEmpty()) r.name = t->name;
                r.id = s.newId();
                maxEnd = juce::jmax (maxEnd, r.start + r.length);
                t->regions.push_back (std::move (r));
                ++sum.midiRegions;
            }
            else if (auto* audio = findDeep (*c, "Audio"))
            {
                auto* fileEl = audio->getChildByName ("File");
                const int dest = trackFor (trackId, Track::Audio);
                auto* t = s.track (dest);
                if (fileEl == nullptr || t == nullptr) { ++sum.skippedItems; continue; }
                if (auto* innerClips = c->getChildByName ("Clips"))
                    if (auto* inner = innerClips->getChildByName ("Clip")) addOffset (*inner, "beats");
                // warp markers map beats in the clip to seconds in the file
                std::vector<std::pair<double, double>> warps;
                if (auto* w = findDeep (*c, "Warps"))
                    for (auto* p : w->getChildWithTagNameIterator ("Warp"))
                        warps.push_back ({ p->getDoubleAttribute ("time", 0.0), p->getDoubleAttribute ("contentTime", 0.0) });
                double seconds = offBeats * 60.0 / tempo;
                if (warps.size() >= 2)
                {
                    size_t k = 1;
                    while (k + 1 < warps.size() && warps[k].first < offBeats) ++k;
                    const double span = warps[k].first - warps[k - 1].first;
                    const double rate = span > 0 ? (warps[k].second - warps[k - 1].second) / span : 60.0 / tempo;
                    seconds = warps[k - 1].second + (offBeats - warps[k - 1].first) * rate;
                    bool stretched = false;
                    for (size_t i = 1; i < warps.size(); ++i)
                    {
                        const double sp = warps[i].first - warps[i - 1].first;
                        if (sp > 0 && std::abs ((warps[i].second - warps[i - 1].second) / sp - 60.0 / tempo) > 0.01 * 60.0 / tempo) stretched = true;
                    }
                    if (stretched) ++sum.stretched;
                }
                const auto f = audioFile (*fileEl);
                if (! f.existsAsFile()) ++sum.missingFiles;
                r.file = f.getFullPathName();
                r.offset = juce::jmax (0.0, offSec + seconds);
                const auto fadeUnit = c->getStringAttribute ("fadeTimeUnit", "beats");
                r.fadeIn = juce::jlimit (0.0, r.length, toBeats (c->getDoubleAttribute ("fadeInTime", 0.0), fadeUnit));
                r.fadeOut = juce::jlimit (0.0, r.length - r.fadeIn, toBeats (c->getDoubleAttribute ("fadeOutTime", 0.0), fadeUnit));
                if (r.name.isEmpty()) r.name = f.getFileNameWithoutExtension();
                r.id = s.newId();
                maxEnd = juce::jmax (maxEnd, r.start + r.length);
                t->regions.push_back (std::move (r));
                ++sum.audioRegions;
            }
            else ++sum.skippedItems;
        }
    };

    auto readPoints = [&] (const juce::XmlElement& points, const juce::String& unit)
    {
        auto* target = points.getChildByName ("Target");
        if (target == nullptr) return;
        auto it = targets.find (target->getStringAttribute ("parameter"));
        if (it == targets.end()) return;
        auto* t = s.track (it->second.track);
        if (t == nullptr) return;
        const bool db = points.getStringAttribute ("unit") == "decibel" || it->second.db;
        for (auto* p : points.getChildWithTagNameIterator ("RealPoint"))
        {
            const double beat = toBeats (p->getDoubleAttribute ("time", 0.0), unit), v = p->getDoubleAttribute ("value", 0.0);
            if (it->second.which == 0) t->volAuto.push_back ({ beat, gainToFader (db ? (double) juce::Decibels::decibelsToGain (v) : v) });
            else if (it->second.mx > it->second.mn)
                t->panAuto.push_back ({ beat, (float) juce::jlimit (-1.0, 1.0, (v - it->second.mn) / (it->second.mx - it->second.mn) * 2.0 - 1.0) });
        }
    };

    std::function<void (const juce::XmlElement&, juce::String, juce::String)> walkLanes =
        [&] (const juce::XmlElement& el, juce::String trackId, juce::String unit)
    {
        trackId = el.getStringAttribute ("track", trackId);
        unit = el.getStringAttribute ("timeUnit", unit);
        if (el.hasTagName ("Clips")) { if (byTrackId.count (trackId)) readClips (el, byTrackId[trackId], unit); return; }
        if (el.hasTagName ("Points")) { readPoints (el, unit); return; }
        if (el.hasTagName ("Markers"))                                    // arrangement markers (named positions)
        {
            for (auto* mk : el.getChildWithTagNameIterator ("Marker")) { Marker m; m.id = s.newId(); m.beat = toBeats (mk->getDoubleAttribute ("time", 0.0), unit); m.name = mk->getStringAttribute ("name", "Marker"); s.markers.push_back (m); }
            return;
        }
        if (el.hasTagName ("Lanes") || el.hasTagName ("Arrangement"))
            for (auto* c : el.getChildIterator()) walkLanes (*c, trackId, unit);
    };
    if (auto* arr = xml->getChildByName ("Arrangement"))
    {
        walkLanes (*arr, {}, "beats");
        if (auto* ta = arr->getChildByName ("TempoAutomation"))
        {
            std::vector<TempoPoint> pts;
            for (auto* p : ta->getChildWithTagNameIterator ("RealPoint"))
                pts.push_back ({ p->getDoubleAttribute ("time", 0.0), juce::jlimit (20.0, 400.0, p->getDoubleAttribute ("value", 120.0)), p->getStringAttribute ("interpolation") == "linear" });
            std::stable_sort (pts.begin(), pts.end(), [] (const TempoPoint& a, const TempoPoint& b) { return a.beat < b.beat; });
            for (auto& p : pts) { if (p.beat < 1.0e-6) { s.tempo = p.bpm; continue; } s.tempoPoints.push_back (p); }
            sum.tempoChanges = ! s.tempoPoints.empty();
        }
    }

    auto byBeat = [] (const AutoPoint& a, const AutoPoint& b) { return a.beat < b.beat; };
    for (auto& t : s.tracks)
    {
        std::stable_sort (t.volAuto.begin(), t.volAuto.end(), byBeat);
        std::stable_sort (t.panAuto.begin(), t.panAuto.end(), byBeat);
    }
    for (auto& p : pending)
    {
        auto dest = byChannelId.find (p.dest);
        auto* from = s.track (p.from);
        auto* bus = dest != byChannelId.end() ? s.track (dest->second) : nullptr;
        if (from == nullptr || bus == nullptr || bus->kind != Track::Bus || from->kind == Track::Bus) { ++sum.sendsDropped; continue; }
        from->sends.push_back ({ bus->id, p.level });
        if (twin.count (from->id)) if (auto* tw = s.track (twin[from->id])) tw->sends.push_back ({ bus->id, p.level });
        ++sum.sends;
    }

    s.bars = (int) std::ceil (maxEnd / 4.0) + 8;
    s.cycleEnd = 16;
    juce::String app = "DAWproject";
    if (auto* a = xml->getChildByName ("Application")) app << " (" << a->getStringAttribute ("name") << ")";
    sum.write (res, app);
    res.ok = true;
    return res;
}
}
