#pragma once
#include "Model.h"
#include "Import.h"

// Writing sessions for other DAWs. Each writer says plainly what it carries and what it leaves out.
// Every format here is a real, documented one. None of them is a copy of a proprietary session file
// (Logic, Pro Tools, Cubase, Ableton, FL Studio, Studio One, Bitwig native, Digital Performer, Reason): those cannot be
// written faithfully, so for them the honest route is DAWproject, MIDI files, stems or OpenTimelineIO.

namespace Interchange
{
    struct Report
    {
        bool ok = false;
        juce::String error;
        juce::StringArray notes;
        juce::String text() const { return ok ? notes.joinIntoString ("\n") : error; }
    };

    inline juce::String xmlEscape (const juce::String& s) { return s.replace ("&", "&amp;").replace ("<", "&lt;").replace (">", "&gt;").replace ("\"", "&quot;"); }
    inline juce::String num (double v) { return juce::String (v, 6); }
    inline juce::String colourHex (int idx)
    {
        static const char* c[] = { "#E5675C", "#E8A33D", "#E8D34A", "#6BCB77", "#4DB6AC", "#5B9BEA", "#9B7BEA", "#E27DBD" };
        return c[juce::jlimit (0, 7, idx)];
    }

    struct Counts { int audio = 0, midi = 0, stretched = 0, missing = 0, plugins = 0, auto_ = 0; bool tempoMap = false; };
    inline Counts count (const Song& s)
    {
        Counts c;
        for (auto& t : s.tracks)
        {
            c.plugins += (int) t.fx.size() + (t.hasInstrument ? 1 : 0);
            c.auto_ += ! t.volAuto.empty() || ! t.panAuto.empty() || ! t.paramAuto.empty();
            for (auto& r : t.regions)
            {
                if (r.isTake) continue;
                if (r.isAudio()) { ++c.audio; c.stretched += (std::abs (r.rate - 1.0) > 1.0e-6 || r.pitch != 0 || r.reverse) ? 1 : 0; c.missing += ! juce::File (r.file).existsAsFile(); }
                else ++c.midi;
            }
        }
        c.tempoMap = ! s.tempoPoints.empty();
        return c;
    }
    inline void commonNotes (const Song& s, Report& rep, bool carriesAutomation)
    {
        const auto c = count (s);
        if (c.stretched > 0) rep.notes.add (juce::String (c.stretched) + " audio regions are stretched, pitch-shifted or reversed here; they are written at their original speed (bounce them first to keep the processing).");
        if (c.plugins > 0) rep.notes.add ("Plug-ins and their settings are not written (" + juce::String (c.plugins) + " on this session). Instruments and effects have to be set up again.");
        if (c.auto_ > 0 && ! carriesAutomation) rep.notes.add ("Automation is not written to this format.");
        if (c.missing > 0) rep.notes.add (juce::String (c.missing) + " audio files are missing and are referenced by their old path.");
        for (auto& t : s.tracks) if (t.kind == Track::Instrument && t.drums) { rep.notes.add ("Drummer tracks are written as their generated notes."); break; }
    }

    /** Notes of every region in a track as absolute positions inside one region (already flattened by the model). */
    inline std::vector<Note> regionNotes (const Region& r) { return r.notes; }

    // ======================================================================================
    // DAWproject (an open exchange format: Bitwig, Studio One, Cubase 13+, and others read and write it)
    // ======================================================================================
    inline Report writeDawProject (const Song& s, const juce::File& out)
    {
        Report rep;
        juce::XmlElement proj ("Project");
        proj.setAttribute ("version", "1.0");
        { auto* a = proj.createNewChildElement ("Application"); a->setAttribute ("name", "Overdub Studio"); a->setAttribute ("version", "1.0"); }
        int idc = 0;
        auto newId = [&idc] { return "id" + juce::String (++idc); };
        {
            auto* tr = proj.createNewChildElement ("Transport");
            auto* te = tr->createNewChildElement ("Tempo"); te->setAttribute ("value", num (s.tempo)); te->setAttribute ("unit", "bpm"); te->setAttribute ("id", newId());
            auto* ts = tr->createNewChildElement ("TimeSignature"); ts->setAttribute ("numerator", s.sigNum); ts->setAttribute ("denominator", s.sigDen); ts->setAttribute ("id", newId());
        }
        std::map<int, juce::String> trackIds, channelIds;
        auto* st = proj.createNewChildElement ("Structure");
        std::vector<std::pair<juce::String, juce::File>> media;          // zip path, source
        std::map<juce::String, juce::String> mediaPath;                  // absolute file -> zip path

        for (auto& t : s.tracks)
        {
            auto* te = st->createNewChildElement ("Track");
            const auto tid = newId(), cid = newId();
            trackIds[t.id] = tid; channelIds[t.id] = cid;
            te->setAttribute ("id", tid); te->setAttribute ("name", t.name); te->setAttribute ("color", colourHex (t.colour)); te->setAttribute ("loaded", "true");
            te->setAttribute ("contentType", t.kind == Track::Instrument ? "notes" : t.kind == Track::Audio ? "audio" : "audio");
            auto* ch = te->createNewChildElement ("Channel");
            ch->setAttribute ("id", cid); ch->setAttribute ("role", t.kind == Track::Bus ? "effect" : "regular");
            ch->setAttribute ("audioChannels", t.stereo ? 2 : 1); ch->setAttribute ("solo", t.solo ? "true" : "false");
            auto* v = ch->createNewChildElement ("Volume"); v->setAttribute ("id", newId()); v->setAttribute ("value", num (t.volume)); v->setAttribute ("min", "0"); v->setAttribute ("max", "2"); v->setAttribute ("unit", "linear");
            auto* p = ch->createNewChildElement ("Pan"); p->setAttribute ("id", newId()); p->setAttribute ("value", num ((t.pan + 1.0) * 0.5)); p->setAttribute ("min", "0"); p->setAttribute ("max", "1"); p->setAttribute ("unit", "normalized");
            auto* m = ch->createNewChildElement ("Mute"); m->setAttribute ("id", newId()); m->setAttribute ("value", t.mute ? "true" : "false");
        }
        // sends go in a second pass, once every channel has an id
        {
            size_t i = 0;
            for (auto* te : st->getChildWithTagNameIterator ("Track"))
            {
                auto& t = s.tracks[i++];
                if (t.sends.empty()) continue;
                auto* sends = te->getChildByName ("Channel")->createNewChildElement ("Sends");
                for (auto& sd : t.sends)
                {
                    if (! channelIds.count (sd.bus)) continue;
                    auto* e = sends->createNewChildElement ("Send");
                    e->setAttribute ("destination", channelIds[sd.bus]); e->setAttribute ("type", sd.pre ? "pre" : "post"); e->setAttribute ("id", newId());
                    auto* vol = e->createNewChildElement ("Volume"); vol->setAttribute ("id", newId()); vol->setAttribute ("value", num (sd.level)); vol->setAttribute ("min", "0"); vol->setAttribute ("max", "2"); vol->setAttribute ("unit", "linear");
                }
            }
        }

        auto* arr = proj.createNewChildElement ("Arrangement"); arr->setAttribute ("id", newId());
        if (! s.tempoPoints.empty())
        {
            auto* ta = arr->createNewChildElement ("TempoAutomation"); ta->setAttribute ("id", newId()); ta->setAttribute ("unit", "bpm");
            auto* tg = ta->createNewChildElement ("Target"); tg->setAttribute ("parameter", "tempo");
            auto point = [&] (double beat, double bpm, bool ramp)
            { auto* pt = ta->createNewChildElement ("RealPoint"); pt->setAttribute ("time", num (beat)); pt->setAttribute ("value", num (bpm)); pt->setAttribute ("interpolation", ramp ? "linear" : "hold"); };
            point (0.0, s.tempo, false);
            for (auto& tp : s.tempoPoints) point (tp.beat, tp.bpm, tp.ramp);
        }
        auto* lanes = arr->createNewChildElement ("Lanes"); lanes->setAttribute ("timeUnit", "beats"); lanes->setAttribute ("id", newId());
        for (auto& t : s.tracks)
        {
            if (t.regions.empty()) continue;
            auto* tl = lanes->createNewChildElement ("Lanes"); tl->setAttribute ("track", trackIds[t.id]); tl->setAttribute ("id", newId());
            auto* clips = tl->createNewChildElement ("Clips"); clips->setAttribute ("id", newId());
            for (auto& r : t.regions)
            {
                if (r.isTake) continue;
                auto* c = clips->createNewChildElement ("Clip");
                c->setAttribute ("time", num (r.start)); c->setAttribute ("duration", num (r.length)); c->setAttribute ("name", r.name);
                if (r.isAudio())
                {
                    c->setAttribute ("contentTimeUnit", "beats"); c->setAttribute ("playStart", "0");
                    c->setAttribute ("fadeTimeUnit", "beats"); c->setAttribute ("fadeInTime", num (r.fadeIn)); c->setAttribute ("fadeOutTime", num (r.fadeOut));
                    auto it = mediaPath.find (r.file);
                    if (it == mediaPath.end())
                    {
                        juce::File src (r.file);
                        auto name = "audio/" + src.getFileName();
                        for (int n = 2; std::any_of (media.begin(), media.end(), [&] (auto& m) { return m.first == name; }); ++n) name = "audio/" + src.getFileNameWithoutExtension() + " " + juce::String (n) + src.getFileExtension();
                        if (src.existsAsFile()) media.push_back ({ name, src });
                        it = mediaPath.emplace (r.file, name).first;
                    }
                    auto* inner = c->createNewChildElement ("Clips")->createNewChildElement ("Clip");
                    inner->setAttribute ("time", "0"); inner->setAttribute ("duration", num (r.length)); inner->setAttribute ("contentTimeUnit", "seconds"); inner->setAttribute ("playStart", num (r.offset));
                    auto* a = inner->createNewChildElement ("Audio"); a->setAttribute ("id", newId());
                    a->setAttribute ("channels", 2); a->setAttribute ("sampleRate", 44100); a->setAttribute ("duration", num (r.durSec > 0 ? r.durSec : r.length * 60.0 / s.tempo));
                    auto* f = a->createNewChildElement ("File"); f->setAttribute ("path", it->second);
                }
                else
                {
                    c->setAttribute ("contentTimeUnit", "beats"); c->setAttribute ("playStart", "0");
                    auto* notes = c->createNewChildElement ("Notes"); notes->setAttribute ("id", newId());
                    for (auto& n : r.notes)
                    {
                        auto* ne = notes->createNewChildElement ("Note");
                        ne->setAttribute ("time", num (n.start)); ne->setAttribute ("duration", num (n.length)); ne->setAttribute ("key", n.pitch);
                        ne->setAttribute ("vel", num (n.velocity / 127.0)); ne->setAttribute ("channel", t.drums ? 9 : 0);
                    }
                }
            }
        }

        juce::String xml = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n" + proj.toString (juce::XmlElement::TextFormat().withoutHeader());
        out.deleteFile();
        juce::FileOutputStream os (out);
        if (! os.openedOk()) { rep.error = "Could not write " + out.getFullPathName(); return rep; }
        {
            juce::ZipFile::Builder b;
            auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("overdub-dp-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()));
            tmp.createDirectory();
            auto px = tmp.getChildFile ("project.xml"); px.replaceWithText (xml);
            auto mx = tmp.getChildFile ("metadata.xml"); mx.replaceWithText ("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<MetaData><Title>" + xmlEscape (out.getFileNameWithoutExtension()) + "</Title></MetaData>");
            b.addFile (px, 5, "project.xml"); b.addFile (mx, 5, "metadata.xml");
            for (auto& m : media) b.addFile (m.second, 0, m.first);
            const bool wrote = b.writeToStream (os, nullptr);
            tmp.deleteRecursively();
            if (! wrote) { rep.error = "Writing the archive failed."; return rep; }
        }
        rep.ok = true;
        const auto c = count (s);
        rep.notes.add ("DAWproject written: " + juce::String ((int) s.tracks.size()) + " tracks, " + juce::String (c.midi) + " MIDI clips, " + juce::String (c.audio) + " audio clips (" + juce::String ((int) media.size()) + " audio files packed inside).");
        rep.notes.add ("Carried: tempo" + juce::String (c.tempoMap ? " map" : "") + ", signature (at the start), names, colours, volume, pan, mute, solo, sends, clip positions, fades, note data.");
        commonNotes (s, rep, false);
        if (! s.sigPoints.empty()) rep.notes.add ("Signature changes after the first bar are not written.");
        rep.notes.add ("Not verified against Bitwig, Studio One or Cubase here: this was checked only by reading the file back with this app's own DAWproject reader.");
        return rep;
    }

    // ======================================================================================
    // REAPER project (.rpp, a text format)
    // ======================================================================================
    inline juce::String rppQuote (const juce::String& s) { return "\"" + s.replace ("\"", "'") + "\""; }

    inline Report writeReaper (const Song& s, const juce::File& out)
    {
        Report rep;
        const auto tm = s.map();
        juce::String o;
        o << "<REAPER_PROJECT 0.1 \"7.0/overdub\" 0\n";
        o << "  RIPPLE 0\n  TEMPO " << num (s.tempo) << " " << s.sigNum << " " << s.sigDen << "\n";
        if (! s.tempoPoints.empty())
        {
            o << "  <TEMPOENVEX\n    ACT 1 -1\n    VIS 1 0 1\n    LANEHEIGHT 0 0\n    ARM 0\n    DEFSHAPE 1 -1 -1\n";
            o << "    PT 0 " << num (s.tempo) << " " << (s.tempoPoints[0].ramp ? 0 : 1) << "\n";
            for (size_t i = 0; i < s.tempoPoints.size(); ++i)
            {
                auto& tp = s.tempoPoints[i];
                o << "    PT " << num (tm.secondsAtBeat (tp.beat)) << " " << num (tp.bpm) << " " << (tp.ramp ? 0 : 1) << "\n";
            }
            o << "  >\n";
        }
        auto indexOf = [&s] (int id) { for (size_t i = 0; i < s.tracks.size(); ++i) if (s.tracks[i].id == id) return (int) i; return -1; };
        int total = 0;
        for (size_t ti = 0; ti < s.tracks.size(); ++ti)
        {
            auto& t = s.tracks[ti];
            o << "  <TRACK\n    NAME " << rppQuote (t.name) << "\n    VOLPAN " << num (t.volume) << " " << num (t.pan) << " -1 -1 1\n";
            o << "    MUTESOLO " << (t.mute ? 1 : 0) << " " << (t.solo ? 1 : 0) << " 0\n    ISBUS 0 0\n    NCHAN 2\n";
            for (auto& other : s.tracks)                      // a bus receives from every track that sends to it
                if (t.kind == Track::Bus) for (auto& sd : other.sends) if (sd.bus == t.id)
                    o << "    AUXRECV " << indexOf (other.id) << " " << (sd.pre ? 1 : 0) << " " << num (sd.level) << " 0 0 0 0 0 0 -1:0 ''\n";
            for (auto& r : t.regions)
            {
                if (r.isTake) continue;
                const double pos = tm.secondsAtBeat (r.start), len = tm.secondsAtBeat (r.start + r.length) - pos;
                o << "    <ITEM\n      POSITION " << num (pos) << "\n      LENGTH " << num (len) << "\n      NAME " << rppQuote (r.name) << "\n";
                o << "      FADEIN 1 " << num (r.fadeIn * 60.0 / tm.bpmAtBeat (r.start)) << " 0 1 0 0\n      FADEOUT 1 " << num (r.fadeOut * 60.0 / tm.bpmAtBeat (r.start)) << " 0 1 0 0\n";
                if (r.isAudio())
                {
                    o << "      SOFFS " << num (r.offset) << "\n      <SOURCE WAVE\n        FILE " << rppQuote (r.file) << "\n      >\n";
                }
                else
                {
                    struct Ev { double tick; int status, d1, d2; };
                    std::vector<Ev> ev;
                    const int ch = t.drums ? 9 : 0;
                    for (auto& n : r.notes)
                    {
                        ev.push_back ({ n.start * 960.0, 0x90 | ch, n.pitch, n.velocity });
                        ev.push_back ({ (n.start + n.length) * 960.0, 0x80 | ch, n.pitch, 0 });
                    }
                    std::stable_sort (ev.begin(), ev.end(), [] (const Ev& a, const Ev& b) { return a.tick < b.tick || (a.tick == b.tick && a.status < b.status); });
                    o << "      <SOURCE MIDI\n        HASDATA 1 960 QN\n";
                    double last = 0;
                    for (auto& e : ev)
                    {
                        const long long delta = std::llround (e.tick - last); last += (double) delta;
                        o << "        E " << delta << " " << juce::String::toHexString (e.status) << " " << juce::String::toHexString (e.d1) << " " << juce::String::toHexString (e.d2) << "\n";
                    }
                    o << "      >\n";
                }
                o << "    >\n";
            }
            if (! t.volAuto.empty())
            {
                o << "    <VOLENV2\n      ACT 1 -1\n      VIS 1 1 1\n      ARM 0\n      DEFSHAPE 0 -1 -1\n";
                for (auto& p : t.volAuto) o << "      PT " << num (tm.secondsAtBeat (p.beat)) << " " << num (1.4 * p.value * p.value * p.value) << " 0\n";
                o << "    >\n";
            }
            o << "  >\n";
            ++total;
        }
        o << ">\n";
        if (! out.replaceWithText (o)) { rep.error = "Could not write " + out.getFullPathName(); return rep; }
        rep.ok = true;
        const auto c = count (s);
        rep.notes.add ("REAPER project written: " + juce::String (total) + " tracks, " + juce::String (c.midi) + " MIDI items, " + juce::String (c.audio) + " audio items (audio files are referenced where they are now, not copied: use File > Collect Media first to keep them together).");
        rep.notes.add ("Carried: tempo" + juce::String (c.tempoMap ? " map" : "") + ", names, volume, pan, mute, solo, sends, item positions and fades, volume automation, note data.");
        commonNotes (s, rep, false);
        rep.notes.add ("Pan automation and plug-in automation are not written. Not verified in REAPER itself: this was checked only by reading the file back with this app's own REAPER reader.");
        return rep;
    }

    // ======================================================================================
    // OpenTimelineIO (.otio, JSON): audio clips on tracks, with markers. Interchange for editorial / post tools.
    // ======================================================================================
    inline juce::var rationalTime (double seconds, double rate = 48000.0)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("OTIO_SCHEMA", "RationalTime.1"); o->setProperty ("rate", rate); o->setProperty ("value", std::round (seconds * rate));
        return juce::var (o);
    }
    inline juce::var timeRange (double start, double duration)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("OTIO_SCHEMA", "TimeRange.1"); o->setProperty ("start_time", rationalTime (start)); o->setProperty ("duration", rationalTime (duration));
        return juce::var (o);
    }

    inline Report writeOtio (const Song& s, const juce::File& out)
    {
        Report rep;
        const auto tm = s.map();
        auto* tl = new juce::DynamicObject();
        tl->setProperty ("OTIO_SCHEMA", "Timeline.1"); tl->setProperty ("name", out.getFileNameWithoutExtension());
        auto* stack = new juce::DynamicObject();
        stack->setProperty ("OTIO_SCHEMA", "Stack.1"); stack->setProperty ("name", "tracks");
        juce::Array<juce::var> tracks;
        int clips = 0, skipped = 0;
        for (auto& t : s.tracks)
        {
            std::vector<const Region*> rs;
            for (auto& r : t.regions) if (! r.isTake && r.isAudio()) rs.push_back (&r); else if (! r.isTake) ++skipped;
            if (rs.empty()) continue;
            std::sort (rs.begin(), rs.end(), [] (const Region* a, const Region* b) { return a->start < b->start; });
            auto* tr = new juce::DynamicObject();
            tr->setProperty ("OTIO_SCHEMA", "Track.1"); tr->setProperty ("name", t.name); tr->setProperty ("kind", "Audio");
            juce::Array<juce::var> kids;
            double cursor = 0;
            for (auto* r : rs)
            {
                const double a = tm.secondsAtBeat (r->start), len = tm.secondsAtBeat (r->start + r->length) - a;
                if (a < cursor - 1.0e-6) { ++skipped; continue; }                           // overlapping clips cannot sit on one OTIO track
                if (a > cursor + 1.0e-6)
                {
                    auto* gap = new juce::DynamicObject();
                    gap->setProperty ("OTIO_SCHEMA", "Gap.1"); gap->setProperty ("name", ""); gap->setProperty ("source_range", timeRange (0, a - cursor));
                    kids.add (juce::var (gap));
                }
                auto* c = new juce::DynamicObject();
                c->setProperty ("OTIO_SCHEMA", "Clip.2"); c->setProperty ("name", r->name);
                c->setProperty ("source_range", timeRange (r->offset, len));
                auto* ref = new juce::DynamicObject();
                ref->setProperty ("OTIO_SCHEMA", "ExternalReference.1"); ref->setProperty ("target_url", juce::URL (juce::File (r->file)).toString (false));
                c->setProperty ("media_reference", juce::var (ref));
                kids.add (juce::var (c));
                cursor = a + len; ++clips;
            }
            tr->setProperty ("children", kids);
            tracks.add (juce::var (tr));
        }
        stack->setProperty ("children", tracks);
        juce::Array<juce::var> marks;
        for (auto& m : s.markers)
        {
            auto* mo = new juce::DynamicObject();
            mo->setProperty ("OTIO_SCHEMA", "Marker.2"); mo->setProperty ("name", m.name);
            mo->setProperty ("marked_range", timeRange (tm.secondsAtBeat (m.beat), 0.0));
            marks.add (juce::var (mo));
        }
        stack->setProperty ("markers", marks);
        tl->setProperty ("tracks", juce::var (stack));
        if (! out.replaceWithText (juce::JSON::toString (juce::var (tl)))) { rep.error = "Could not write " + out.getFullPathName(); return rep; }
        rep.ok = true;
        rep.notes.add ("OpenTimelineIO written: " + juce::String (clips) + " audio clips on " + juce::String (tracks.size()) + " tracks and " + juce::String ((int) s.markers.size()) + " markers. Times are in seconds at 48 kHz.");
        rep.notes.add ("Carried: clip positions, source offsets, names, markers. Not carried: MIDI (" + juce::String (skipped) + " regions skipped, including overlaps), gain, pan, fades, plug-ins, tempo (OTIO has no tempo concept).");
        rep.notes.add ("Not verified in an editorial tool: checked only by reading the file back here.");
        return rep;
    }

    // ======================================================================================
    // Ableton Live Set (.als: gzip-compressed XML). Written from the published structure of Live 9-12 sets and tested only on a file
    // built here to that structure; it has NOT been tried on a real Live project.
    // ======================================================================================
    inline const juce::XmlElement* child (const juce::XmlElement* e, const char* a, const char* b = nullptr, const char* c = nullptr, const char* d = nullptr, const char* f = nullptr)
    {
        for (auto* n : { a, b, c, d, f }) { if (n == nullptr || e == nullptr) break; e = e->getChildByName (n); }
        return e;
    }
    inline double valueOf (const juce::XmlElement* e, double def = 0.0) { return e != nullptr ? e->getDoubleAttribute ("Value", def) : def; }

    inline SessionImport::Result importAbleton (const juce::File& file)
    {
        SessionImport::Result res;
        std::unique_ptr<juce::XmlElement> xml;
        {
            juce::FileInputStream raw (file);
            if (raw.openedOk())
            {
                juce::GZIPDecompressorInputStream gz (&raw, false, juce::GZIPDecompressorInputStream::gzipFormat);
                xml = juce::parseXML (gz.readEntireStreamAsString());
            }
        }
        if (xml == nullptr || ! xml->hasTagName ("Ableton")) { res.error = "This is not an Ableton Live set (.als)."; return res; }
        auto* live = xml->getChildByName ("LiveSet");
        auto* tracks = live != nullptr ? live->getChildByName ("Tracks") : nullptr;
        if (tracks == nullptr) { res.error = "No tracks were found in that Live set."; return res; }
        auto& s = res.song;
        s = Song(); s.cycleOn = false;
        s.tempo = juce::jlimit (20.0, 400.0, valueOf (child (live->getChildByName ("MasterTrack"), "DeviceChain", "Mixer", "Tempo", "Manual"), 120.0));
        int audioClips = 0, midiClips = 0, missing = 0, skipped = 0, warped = 0, groups = 0;
        double maxEnd = 16;
        auto readTrack = [&] (const juce::XmlElement& te, int kind)
        {
            Track t; t.id = s.newId(); t.kind = kind; t.colour = (int) s.tracks.size() % 8;
            const auto* nm = child (&te, "Name", "EffectiveName");
            t.name = nm != nullptr ? nm->getStringAttribute ("Value") : "Track " + juce::String ((int) s.tracks.size() + 1);
            if (t.name.isEmpty()) t.name = "Track " + juce::String ((int) s.tracks.size() + 1);
            auto* mixer = child (&te, "DeviceChain", "Mixer");
            if (mixer != nullptr)
            {
                t.volume = (float) juce::jlimit (0.0, 1.4, valueOf (child (mixer, "Volume", "Manual"), 1.0));
                t.pan = (float) juce::jlimit (-1.0, 1.0, valueOf (child (mixer, "Pan", "Manual"), 0.0));
                const auto* sp = child (mixer, "Speaker", "Manual");
                t.mute = sp != nullptr && sp->getStringAttribute ("Value") == "false";
            }
            const auto* events = child (&te, "DeviceChain", "MainSequencer", "ClipTimeable", "ArrangerAutomation", "Events");
            if (events != nullptr)
                for (auto* c : events->getChildIterator())
                {
                    const bool isMidi = c->hasTagName ("MidiClip"), isAudio = c->hasTagName ("AudioClip");
                    if (! isMidi && ! isAudio) continue;
                    Region r; r.id = s.newId();
                    r.name = c->getChildByName ("Name") != nullptr ? c->getChildByName ("Name")->getStringAttribute ("Value") : juce::String();
                    const double cs = valueOf (c->getChildByName ("CurrentStart"), c->getDoubleAttribute ("Time", 0.0)), ce = valueOf (c->getChildByName ("CurrentEnd"), cs + 4.0);
                    r.start = cs; r.length = juce::jmax (0.0625, ce - cs);
                    const double loopStart = valueOf (child (c, "Loop", "LoopStart"), 0.0), startRel = valueOf (child (c, "Loop", "StartRelative"), 0.0);
                    if (isMidi)
                    {
                        if (const auto* keys = child (c, "Notes", "KeyTracks"))
                            for (auto* kt : keys->getChildWithTagNameIterator ("KeyTrack"))
                            {
                                const int key = (int) valueOf (kt->getChildByName ("MidiKey"), 60.0);
                                if (auto* ns = kt->getChildByName ("Notes"))
                                    for (auto* n : ns->getChildWithTagNameIterator ("MidiNoteEvent"))
                                    {
                                        if (n->getStringAttribute ("IsEnabled", "true") == "false") continue;
                                        Note note; note.id = s.newId(); note.pitch = juce::jlimit (0, 127, key);
                                        note.start = n->getDoubleAttribute ("Time", 0.0) - loopStart - startRel; note.length = juce::jmax (0.03, n->getDoubleAttribute ("Duration", 0.25));
                                        note.velocity = juce::jlimit (1, 127, (int) std::lround (n->getDoubleAttribute ("Velocity", 100.0)));
                                        if (note.start < 0 || note.start >= r.length) continue;
                                        r.notes.push_back (note);
                                    }
                            }
                        t.kind = Track::Instrument;
                        t.regions.push_back (std::move (r)); ++midiClips;
                    }
                    else
                    {
                        const auto* fr = child (c, "SampleRef", "FileRef");
                        juce::String path = fr != nullptr && fr->getChildByName ("Path") != nullptr ? fr->getChildByName ("Path")->getStringAttribute ("Value") : juce::String();
                        if (path.isEmpty() && fr != nullptr && fr->getChildByName ("RelativePath") != nullptr)
                        {
                            juce::StringArray parts;
                            for (auto* e : fr->getChildByName ("RelativePath")->getChildWithTagNameIterator ("RelativePathElement")) parts.add (e->getStringAttribute ("Dir"));
                            if (fr->getChildByName ("Name") != nullptr) parts.add (fr->getChildByName ("Name")->getStringAttribute ("Value"));
                            path = file.getParentDirectory().getChildFile (parts.joinIntoString ("/")).getFullPathName();
                        }
                        if (path.isEmpty()) { ++skipped; continue; }
                        const juce::File f = juce::File::isAbsolutePath (path) ? juce::File (path) : file.getParentDirectory().getChildFile (path);
                        r.file = f.getFullPathName();
                        if (! f.existsAsFile()) ++missing;
                        r.offset = juce::jmax (0.0, startRel * 60.0 / s.tempo);
                        if (c->getChildByName ("IsWarped") != nullptr && c->getChildByName ("IsWarped")->getStringAttribute ("Value") == "true") ++warped;
                        if (r.name.isEmpty()) r.name = f.getFileNameWithoutExtension();
                        t.kind = Track::Audio;
                        t.regions.push_back (std::move (r)); ++audioClips;
                    }
                    maxEnd = juce::jmax (maxEnd, ce);
                }
            s.tracks.push_back (std::move (t));
        };
        for (auto* te : tracks->getChildIterator())
        {
            if (te->hasTagName ("MidiTrack")) readTrack (*te, Track::Instrument);
            else if (te->hasTagName ("AudioTrack")) readTrack (*te, Track::Audio);
            else if (te->hasTagName ("ReturnTrack")) readTrack (*te, Track::Bus);
            else if (te->hasTagName ("GroupTrack")) ++groups;
        }
        if (s.tracks.empty()) { res.error = "No tracks were found in that Live set."; return res; }
        s.fit (maxEnd);
        res.ok = true;
        res.notes.add ("Imported from Ableton Live: " + juce::String ((int) s.tracks.size()) + " tracks, " + juce::String (midiClips) + " MIDI clips, " + juce::String (audioClips) + " audio clips, tempo " + juce::String (s.tempo, 1) + ".");
        res.notes.add ("Carried: names, volume, pan, mute, arrangement clips, note data, sample files. Not carried: devices and plug-ins, automation, session-view clips, warping (" + juce::String (warped) + " warped clips play at their original speed), tempo changes, groups, sends, signature changes.");
        if (groups > 0) res.notes.add (juce::String (groups) + " group tracks were skipped; the tracks inside them were imported on their own.");
        if (missing > 0) res.notes.add (juce::String (missing) + " audio files could not be found.");
        if (skipped > 0) res.notes.add (juce::String (skipped) + " audio clips without a file reference were skipped.");
        res.notes.add ("This reader was written from the documented structure and has only been tested on a file built here, not on a real Live project.");
        return res;
    }

    // ======================================================================================
    // Minimal ADM in a Broadcast WAV: a stereo programme described by `axml` and `chna` chunks appended to a finished WAV file.
    // It carries a two-channel DirectSpeakers programme (the stereo mix) so that ADM-aware tools can read the file; object-based
    // audio is not produced. It has not been validated with an EBU or Dolby ADM tool.
    // ======================================================================================
    inline bool addAdmChunks (const juce::File& wav, const juce::String& programmeName, int sampleRate, int bitDepth)
    {
        juce::MemoryBlock data;
        if (! wav.loadFileAsData (data) || data.getSize() < 44 || std::memcmp (data.getData(), "RIFF", 4) != 0) return false;
        const juce::String xml = juce::String ("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<ebuCoreMain xmlns=\"urn:ebu:metadata-schema:ebuCore_2016\" version=\"1\"><coreMetadata><format><audioFormatExtended version=\"ITU-R_BS.2076-2\">")
            + "<audioProgramme audioProgrammeID=\"APR_1001\" audioProgrammeName=\"" + xmlEscape (programmeName) + "\"><audioContentIDRef>ACO_1001</audioContentIDRef></audioProgramme>"
              "<audioContent audioContentID=\"ACO_1001\" audioContentName=\"Mix\"><audioObjectIDRef>AO_1001</audioObjectIDRef></audioContent>"
              "<audioObject audioObjectID=\"AO_1001\" audioObjectName=\"Stereo Mix\"><audioPackFormatIDRef>AP_00010002</audioPackFormatIDRef><audioTrackUIDRef>ATU_00000001</audioTrackUIDRef><audioTrackUIDRef>ATU_00000002</audioTrackUIDRef></audioObject>"
              "<audioPackFormat audioPackFormatID=\"AP_00010002\" audioPackFormatName=\"Stereo\" typeLabel=\"0001\" typeDefinition=\"DirectSpeakers\"><audioChannelFormatIDRef>AC_00010001</audioChannelFormatIDRef><audioChannelFormatIDRef>AC_00010002</audioChannelFormatIDRef></audioPackFormat>"
              "<audioChannelFormat audioChannelFormatID=\"AC_00010001\" audioChannelFormatName=\"FrontLeft\" typeLabel=\"0001\" typeDefinition=\"DirectSpeakers\"><audioBlockFormat audioBlockFormatID=\"AB_00010001_00000001\"><speakerLabel>M+030</speakerLabel><position coordinate=\"azimuth\">30.0</position><position coordinate=\"elevation\">0.0</position><position coordinate=\"distance\">1.0</position></audioBlockFormat></audioChannelFormat>"
              "<audioChannelFormat audioChannelFormatID=\"AC_00010002\" audioChannelFormatName=\"FrontRight\" typeLabel=\"0001\" typeDefinition=\"DirectSpeakers\"><audioBlockFormat audioBlockFormatID=\"AB_00010002_00000001\"><speakerLabel>M-030</speakerLabel><position coordinate=\"azimuth\">-30.0</position><position coordinate=\"elevation\">0.0</position><position coordinate=\"distance\">1.0</position></audioBlockFormat></audioChannelFormat>"
            + "<audioTrackUID UID=\"ATU_00000001\" sampleRate=\"" + juce::String (sampleRate) + "\" bitDepth=\"" + juce::String (bitDepth) + "\"><audioPackFormatIDRef>AP_00010002</audioPackFormatIDRef></audioTrackUID>"
              "<audioTrackUID UID=\"ATU_00000002\" sampleRate=\"" + juce::String (sampleRate) + "\" bitDepth=\"" + juce::String (bitDepth) + "\"><audioPackFormatIDRef>AP_00010002</audioPackFormatIDRef></audioTrackUID>"
              "</audioFormatExtended></format></coreMetadata></ebuCoreMain>";
        juce::MemoryOutputStream chunks;
        auto chunk = [&] (const char* id, const void* p, size_t size)
        {
            chunks.write (id, 4); chunks.writeInt ((int) size); chunks.write (p, size);
            if (size & 1) chunks.writeByte (0);
        };
        // chna: 2 tracks, 2 UIDs; each entry is trackIndex (2 bytes), UID (12), track format ref (14), pack format ref (11), padding (1)
        juce::MemoryOutputStream chna;
        chna.writeShort (2); chna.writeShort (2);
        for (int t = 1; t <= 2; ++t)
        {
            chna.writeShort ((short) t);
            char uid[12] = {}, tref[14] = {}, pref[11] = {};
            std::snprintf (uid, sizeof uid, "ATU_0000000%d", t); std::snprintf (tref, sizeof tref, "AT_0001000%d_01", t); std::snprintf (pref, sizeof pref, "AP_00010002");
            chna.write (uid, 12); chna.write (tref, 14); chna.write (pref, 11); chna.writeByte (0);
        }
        chunk ("chna", chna.getData(), chna.getDataSize());
        const auto utf8 = xml.toRawUTF8();
        chunk ("axml", utf8, std::strlen (utf8));
        data.append (chunks.getData(), chunks.getDataSize());
        const juce::uint32 riffSize = (juce::uint32) (data.getSize() - 8);
        char* p = static_cast<char*> (data.getData());
        p[4] = (char) (riffSize & 0xff); p[5] = (char) ((riffSize >> 8) & 0xff); p[6] = (char) ((riffSize >> 16) & 0xff); p[7] = (char) ((riffSize >> 24) & 0xff);
        return wav.replaceWithData (data.getData(), data.getSize());
    }

    // ======================================================================================
    // Logic Pro project package (.logicx). Logic keeps the arrangement in a proprietary file (ProjectData) that is not documented, so
    // it is NOT read. What is read is what the package stores openly: MetaData.plist (tempo, signature, key) and the audio files in Media.
    // Each audio file becomes a track starting at bar 1. Tested on real Logic projects.
    // ======================================================================================
    inline std::map<juce::String, juce::String> readPlistText (const juce::File& f, std::vector<juce::String>* audioFiles = nullptr)
    {
        std::map<juce::String, juce::String> out;
       #if defined (__APPLE__)
        juce::ChildProcess p;
        if (! p.start (juce::StringArray { "/usr/bin/plutil", "-convert", "xml1", "-o", "-", f.getFullPathName() })) return out;
        const auto text = p.readAllProcessOutput();
        p.waitForProcessToFinish (5000);
        auto xml = juce::parseXML (text);
        if (xml == nullptr) return out;
        auto* dict = xml->getChildByName ("dict");
        if (dict == nullptr) return out;
        const juce::XmlElement* key = nullptr;
        for (auto* e : dict->getChildIterator())
        {
            if (e->hasTagName ("key")) { key = e; continue; }
            if (key == nullptr) continue;
            const auto k = key->getAllSubText();
            if (e->hasTagName ("array")) { if (k == "AudioFiles" && audioFiles != nullptr) for (auto* s : e->getChildWithTagNameIterator ("string")) audioFiles->push_back (s->getAllSubText()); }
            else if (e->hasTagName ("true")) out[k] = "true"; else if (e->hasTagName ("false")) out[k] = "false";
            else out[k] = e->getAllSubText();
            key = nullptr;
        }
       #else
        juce::ignoreUnused (f, audioFiles);
       #endif
        return out;
    }

    inline SessionImport::Result importLogicPackage (const juce::File& pkg)
    {
        SessionImport::Result res;
        const auto meta = pkg.getChildFile ("Alternatives").getChildFile ("000").getChildFile ("MetaData.plist");
        const auto mediaDir = pkg.getChildFile ("Media").getChildFile ("Audio Files");
        if (! pkg.isDirectory() || ! (meta.existsAsFile() || mediaDir.isDirectory())) { res.error = "This is not a Logic Pro project package (.logicx)."; return res; }
        auto& s = res.song;
        s = Song(); s.cycleOn = false;
        std::vector<juce::String> listed;
        const auto m = readPlistText (meta, &listed);
        auto num = [&m] (const char* k, double def) { auto it = m.find (k); return it == m.end() ? def : it->second.getDoubleValue(); };
        s.tempo = juce::jlimit (20.0, 400.0, num ("BeatsPerMinute", 120.0));
        s.sigNum = juce::jlimit (1, 32, (int) num ("SongSignatureNumerator", 4)); s.sigDen = juce::jlimit (1, 32, (int) num ("SongSignatureDenominator", 4));
        if (m.count ("SignatureKey")) s.key = (int) num ("SignatureKey", 0) % 12;
        // the audio files: those the project lists that exist, or every audio file in the media folder
        std::vector<juce::File> files;
        for (auto& l : listed) { auto f = pkg.getChildFile ("Media").getChildFile (l); if (f.existsAsFile()) files.push_back (f); }
        if (files.empty()) for (auto& f : mediaDir.findChildFiles (juce::File::findFiles, true, "*.wav;*.aif;*.aiff;*.caf;*.mp3;*.m4a;*.flac")) files.push_back (f);
        std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b) { return a.getFileName().compareNatural (b.getFileName()) < 0; });
        double maxEnd = 16; int bad = 0;
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        for (auto& f : files)
        {
            std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (f));
            if (rd == nullptr || rd->lengthInSamples <= 0) { ++bad; continue; }
            Track t; t.id = s.newId(); t.kind = Track::Audio; t.name = f.getFileNameWithoutExtension(); t.colour = (int) s.tracks.size() % 8; t.stereo = rd->numChannels > 1;
            Region r; r.id = s.newId(); r.name = t.name; r.file = f.getFullPathName(); r.start = 0; r.offset = 0;
            const double sec = (double) rd->lengthInSamples / rd->sampleRate;
            r.durSec = sec; r.length = sec * s.tempo / 60.0;
            maxEnd = juce::jmax (maxEnd, r.length);
            t.regions.push_back (std::move (r)); s.tracks.push_back (std::move (t));
        }
        if (s.tracks.empty()) { res.error = "No audio files were found in that Logic project (it may keep its audio elsewhere)."; return res; }
        s.fit (maxEnd);
        res.ok = true;
        res.notes.add ("Imported from a Logic Pro package: tempo " + juce::String (s.tempo, 1) + ", " + juce::String (s.sigNum) + "/" + juce::String (s.sigDen) + ", " + juce::String ((int) s.tracks.size()) + " audio files as tracks.");
        res.notes.add ("Logic keeps the arrangement, MIDI, plug-ins, automation and mixer in a private file (ProjectData) that cannot be read. So every file starts at bar 1: the original positions and mixer settings are NOT carried. For a faithful move, export from Logic (File > Export > All Tracks as Audio Files, with the project's start position) or use its AAF/OMF export and import the stems here.");
        if (bad > 0) res.notes.add (juce::String (bad) + " audio files could not be read.");
        return res;
    }

    inline SessionImport::Result importOtio (const juce::File& file)
    {
        SessionImport::Result res;
        auto v = juce::JSON::parse (file);
        if (! v.isObject() || v["OTIO_SCHEMA"].toString().upToFirstOccurrenceOf (".", false, false) != "Timeline") { res.error = "This is not an OpenTimelineIO timeline."; return res; }
        auto& s = res.song;
        s = Song(); s.cycleOn = false;
        const double tempo = s.tempo, bps = tempo / 60.0;
        auto secs = [] (const juce::var& rt) { const double rate = (double) rt.getProperty ("rate", 1.0); return rate > 0 ? (double) rt.getProperty ("value", 0.0) / rate : 0.0; };
        int clips = 0, missing = 0, skipped = 0;
        double maxEnd = 16;
        if (auto* kids = v["tracks"]["children"].getArray())
            for (auto& tv : *kids)
            {
                Track t; t.id = s.newId(); t.kind = Track::Audio; t.name = tv["name"].toString(); t.colour = (int) s.tracks.size() % 8;
                if (t.name.isEmpty()) t.name = "Track " + juce::String ((int) s.tracks.size() + 1);
                double cursor = 0;
                if (auto* items = tv["children"].getArray())
                    for (auto& it : *items)
                    {
                        const auto kind = it["OTIO_SCHEMA"].toString().upToFirstOccurrenceOf (".", false, false);
                        const double len = secs (it["source_range"]["duration"]);
                        if (kind == "Gap") { cursor += len; continue; }
                        if (kind != "Clip") { ++skipped; cursor += len; continue; }
                        auto url = it["media_reference"]["target_url"].toString();
                        juce::File f = url.startsWith ("file:") ? juce::URL (url).getLocalFile() : (juce::File::isAbsolutePath (url) ? juce::File (url) : file.getParentDirectory().getChildFile (url));
                        if (url.isEmpty()) { ++skipped; cursor += len; continue; }
                        Region r; r.id = s.newId(); r.name = it["name"].toString(); r.file = f.getFullPathName();
                        r.start = cursor * bps; r.length = juce::jmax (0.0625, len * bps); r.offset = secs (it["source_range"]["start_time"]);
                        if (! f.existsAsFile()) ++missing;
                        maxEnd = juce::jmax (maxEnd, r.start + r.length);
                        t.regions.push_back (std::move (r)); ++clips; cursor += len;
                    }
                s.tracks.push_back (std::move (t));
            }
        if (auto* ms = v["tracks"]["markers"].getArray())
            for (auto& mv : *ms) { Marker m; m.id = s.newId(); m.name = mv["name"].toString(); m.beat = secs (mv["marked_range"]["start_time"]) * bps; s.markers.push_back (m); }
        if (s.tracks.empty()) { res.error = "No audio tracks were found in that timeline."; return res; }
        s.fit (maxEnd);
        res.ok = true;
        res.notes.add ("Imported from OpenTimelineIO: " + juce::String ((int) s.tracks.size()) + " audio tracks, " + juce::String (clips) + " clips at " + juce::String (tempo, 0) + " bpm (OTIO carries no tempo).");
        if (missing > 0) res.notes.add (juce::String (missing) + " audio files could not be found.");
        if (skipped > 0) res.notes.add (juce::String (skipped) + " items (transitions, video, empty references) were skipped.");
        return res;
    }
}
