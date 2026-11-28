#pragma once
// Reading and writing the file formats behind Logic's Import and Export menus: cue markers in WAV files, MusicXML, Final Cut Pro XML, AAF media, and ADM BWF.

namespace LogicIO
{
    struct Cue { double sec = 0; juce::String name; };
    inline std::vector<std::pair<juce::String, juce::MemoryBlock>> riffChunks (const juce::File& f, double& sampleRate, bool& rf64)
    {
        std::vector<std::pair<juce::String, juce::MemoryBlock>> v; juce::MemoryBlock all; f.loadFileAsData (all); sampleRate = 44100; rf64 = false;
        if (all.getSize() < 12 || ::memcmp (all.getData(), "RIFF", 4) != 0) return v;
        const auto* d = (const uint8_t*) all.getData(); size_t pos = 12; const size_t n = all.getSize();
        auto u32 = [&] (size_t p) { return (uint32_t) d[p] | ((uint32_t) d[p + 1] << 8) | ((uint32_t) d[p + 2] << 16) | ((uint32_t) d[p + 3] << 24); };
        while (pos + 8 <= n)
        {
            juce::String id (juce::CharPointer_ASCII ((const char*) d + pos), 4); size_t sz = u32 (pos + 4); if (pos + 8 + sz > n) sz = n - pos - 8;
            juce::MemoryBlock b ((const char*) d + pos + 8, sz); if (id == "fmt " && sz >= 8) sampleRate = u32 (pos + 12); v.emplace_back (id, b); pos += 8 + sz + (sz & 1);
        }
        return v;
    }
    inline std::vector<Cue> readCues (const juce::File& f)
    {
        std::vector<Cue> out; double sr; bool rf; auto ch = riffChunks (f, sr, rf); std::map<uint32_t, juce::String> labels; const juce::MemoryBlock* cue = nullptr;
        auto u32 = [] (const uint8_t* p) { return (uint32_t) p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24); };
        for (auto& c : ch)
        {
            if (c.first == "cue ") cue = &c.second;
            if (c.first == "LIST" && c.second.getSize() > 4 && ::memcmp (c.second.getData(), "adtl", 4) == 0)
            {
                const auto* d = (const uint8_t*) c.second.getData(); size_t p = 4;
                while (p + 8 <= c.second.getSize()) { const uint32_t sz = u32 (d + p + 4); if (::memcmp (d + p, "labl", 4) == 0 && sz >= 4 && p + 8 + sz <= c.second.getSize()) labels[u32 (d + p + 8)] = juce::String::fromUTF8 ((const char*) d + p + 12, (int) sz - 4).trimCharactersAtEnd (juce::String::charToString (0)); p += 8 + sz + (sz & 1); }
            }
        }
        if (cue != nullptr && cue->getSize() >= 4)
        {
            const auto* d = (const uint8_t*) cue->getData(); const uint32_t n = u32 (d);
            for (uint32_t i = 0; i < n && 4 + (i + 1) * 24 <= cue->getSize(); ++i) { const uint8_t* e = d + 4 + i * 24; Cue c; c.sec = (double) u32 (e + 20) / sr; c.name = labels.count (u32 (e)) ? labels[u32 (e)] : "Marker " + juce::String ((int) i + 1); out.push_back (c); }
        }
        return out;
    }
    /** Rewrites the file with the given cue markers (an empty list removes them). The audio data is untouched. */
    inline bool writeCues (const juce::File& f, const std::vector<Cue>& cues)
    {
        double sr; bool rf; auto ch = riffChunks (f, sr, rf); if (ch.empty()) return false;
        juce::MemoryOutputStream o; o.write ("RIFF", 4); o.writeInt (0); o.write ("WAVE", 4);
        auto put = [&] (const char* id, const juce::MemoryBlock& b) { o.write (id, 4); o.writeInt ((int) b.getSize()); o.write (b.getData(), b.getSize()); if (b.getSize() & 1) o.writeByte (0); };
        for (auto& c : ch) { if (c.first == "cue ") continue; if (c.first == "LIST" && c.second.getSize() > 4 && ::memcmp (c.second.getData(), "adtl", 4) == 0) continue; put (c.first.toRawUTF8(), c.second); }
        if (! cues.empty())
        {
            juce::MemoryOutputStream cu; cu.writeInt ((int) cues.size()); int id = 1;
            for (auto& c : cues) { cu.writeInt (id); cu.writeInt (0); cu.write ("data", 4); cu.writeInt (0); cu.writeInt (0); cu.writeInt ((int) std::round (c.sec * sr)); ++id; }
            put ("cue ", cu.getMemoryBlock());
            juce::MemoryOutputStream li; li.write ("adtl", 4); id = 1;
            for (auto& c : cues) { auto u = c.name.toRawUTF8(); const int len = (int) ::strlen (u) + 1; li.write ("labl", 4); li.writeInt (4 + len); li.writeInt (id); li.write (u, (size_t) len); if (len & 1) li.writeByte (0); ++id; }
            put ("LIST", li.getMemoryBlock());
        }
        auto block = o.getMemoryBlock(); const uint32_t sz = (uint32_t) block.getSize() - 8; ::memcpy ((char*) block.getData() + 4, &sz, 4);
        return f.replaceWithData (block.getData(), block.getSize());
    }

    // ---------------------------------------------------------------- MusicXML (score-partwise)
    inline int importMusicXml (AppState& app, const juce::File& f, juce::String& report)
    {
        auto doc = juce::XmlDocument::parse (f); if (doc == nullptr) { report = "The file is not valid XML."; return 0; }
        if (! doc->hasTagName ("score-partwise")) { report = "Only score-partwise MusicXML files can be imported."; return 0; }
        std::map<juce::String, juce::String> names; if (auto* pl = doc->getChildByName ("part-list")) for (auto* sp : pl->getChildWithTagNameIterator ("score-part")) if (auto* pn = sp->getChildByName ("part-name")) names[sp->getStringAttribute ("id")] = pn->getAllSubText();
        int tracks = 0; double tempo = 0; app.begin();
        for (auto* part : doc->getChildWithTagNameIterator ("part"))
        {
            Region reg; reg.id = app.song.newId(); reg.start = 0; double divisions = 1, pos = 0, lastStart = 0, endMax = 0;
            for (auto* meas : part->getChildWithTagNameIterator ("measure"))
            {
                for (auto* el : meas->getChildIterator())
                {
                    if (el->hasTagName ("attributes")) { if (auto* dv = el->getChildByName ("divisions")) divisions = juce::jmax (1.0, dv->getAllSubText().getDoubleValue()); }
                    else if (el->hasTagName ("direction")) { if (auto* sd = el->getChildByName ("sound")) if (sd->hasAttribute ("tempo") && tempo <= 0) tempo = sd->getDoubleAttribute ("tempo"); }
                    else if (el->hasTagName ("sound")) { if (el->hasAttribute ("tempo") && tempo <= 0) tempo = el->getDoubleAttribute ("tempo"); }
                    else if (el->hasTagName ("backup")) { if (auto* d = el->getChildByName ("duration")) pos -= d->getAllSubText().getDoubleValue() / divisions; }
                    else if (el->hasTagName ("forward")) { if (auto* d = el->getChildByName ("duration")) pos += d->getAllSubText().getDoubleValue() / divisions; }
                    else if (el->hasTagName ("note"))
                    {
                        const double dur = el->getChildByName ("duration") != nullptr ? el->getChildByName ("duration")->getAllSubText().getDoubleValue() / divisions : 0.0; const bool chord = el->getChildByName ("chord") != nullptr; const double start = chord ? lastStart : pos;
                        if (auto* p = el->getChildByName ("pitch"))
                        {
                            static const std::map<juce::String, int> step { { "C", 0 }, { "D", 2 }, { "E", 4 }, { "F", 5 }, { "G", 7 }, { "A", 9 }, { "B", 11 } };
                            const int alter = (int) std::round (p->getChildByName ("alter") != nullptr ? p->getChildByName ("alter")->getAllSubText().getDoubleValue() : 0.0), oct = p->getChildByName ("octave") != nullptr ? p->getChildByName ("octave")->getAllSubText().getIntValue() : 4;
                            const auto st = p->getChildByName ("step") != nullptr ? p->getChildByName ("step")->getAllSubText().trim() : juce::String ("C"); const int midi = 12 * (oct + 1) + (step.count (st) ? step.at (st) : 0) + alter;
                            bool tiedStop = false; for (auto* tie : el->getChildWithTagNameIterator ("tie")) if (tie->getStringAttribute ("type") == "stop") tiedStop = true;
                            if (tiedStop) { for (auto it = reg.notes.rbegin(); it != reg.notes.rend(); ++it) if (it->pitch == midi && std::abs (it->start + it->length - start) < 0.02) { it->length += dur; break; } }
                            else { Note n; n.id = app.song.newId(); n.pitch = juce::jlimit (0, 127, midi); n.start = start; n.length = juce::jmax (0.05, dur); n.velocity = 90; reg.notes.push_back (n); }
                        }
                        endMax = juce::jmax (endMax, start + dur); lastStart = start; if (! chord) pos += dur;
                    }
                }
            }
            if (reg.notes.empty()) continue;
            const auto pid = part->getStringAttribute ("id"); const int tid = app.addTrackOfKind (Track::Instrument, names.count (pid) ? names[pid] : "Part " + juce::String (tracks + 1));
            reg.length = juce::jmax (app.song.barBeats(), std::ceil (endMax / app.song.barBeats()) * app.song.barBeats()); if (auto* t = app.song.track (tid)) t->regions.push_back (reg);
            ++tracks;
        }
        if (tempo > 0) app.song.tempo = tempo;
        app.changed(); report = juce::String (tracks) + (tracks == 1 ? " part" : " parts") + " imported" + (tempo > 0 ? " at " + juce::String (tempo, 1) + " bpm" : juce::String()) + ".";
        return tracks;
    }

    // ---------------------------------------------------------------- Final Cut Pro XML: the audio clips of the spine, placed where they sit in the timeline
    inline double fcpTime (const juce::String& s)
    {
        if (s.isEmpty()) return 0.0; auto t = s.trimCharactersAtEnd ("s"); if (t.contains ("/")) { const double n = t.upToFirstOccurrenceOf ("/", false, false).getDoubleValue(), d = t.fromFirstOccurrenceOf ("/", false, false).getDoubleValue(); return d > 0 ? n / d : 0.0; } return t.getDoubleValue();
    }
    inline int importFcpXml (AppState& app, const juce::File& f, juce::String& report)
    {
        auto doc = juce::XmlDocument::parse (f); if (doc == nullptr || ! doc->hasTagName ("fcpxml")) { report = "The file is not a Final Cut Pro XML file."; return 0; }
        std::map<juce::String, juce::File> assets;
        if (auto* res = doc->getChildByName ("resources")) for (auto* a : res->getChildWithTagNameIterator ("asset"))
        {
            juce::String src = a->getStringAttribute ("src"); if (src.isEmpty()) if (auto* mr = a->getChildByName ("media-rep")) src = mr->getStringAttribute ("src");
            if (src.isNotEmpty()) assets[a->getStringAttribute ("id")] = juce::URL (src).isLocalFile() ? juce::URL (src).getLocalFile() : juce::File (src.replace ("file://", ""));
        }
        int n = 0; std::map<int, int> lanes; app.begin(); const double bpm = app.song.tempo;
        std::function<void (juce::XmlElement*, double)> walk = [&] (juce::XmlElement* e, double parentStart)
        {
            for (auto* c : e->getChildIterator())
            {
                const bool clip = c->hasTagName ("asset-clip") || c->hasTagName ("clip") || c->hasTagName ("audio");
                const double off = parentStart + fcpTime (c->getStringAttribute ("offset"));
                if (clip && assets.count (c->getStringAttribute ("ref")) && assets[c->getStringAttribute ("ref")].existsAsFile())
                {
                    const int lane = c->getIntAttribute ("lane", 0); if (! lanes.count (lane)) lanes[lane] = app.addTrackOfKind (Track::Audio, "FCP " + juce::String (lane));
                    if (app.importAudio (assets[c->getStringAttribute ("ref")], lanes[lane], off * bpm / 60.0)) ++n;
                }
                walk (c, off - fcpTime (c->getStringAttribute ("start")) + (c->hasAttribute ("start") ? fcpTime (c->getStringAttribute ("start")) : 0.0));
            }
        };
        walk (doc.get(), 0.0); app.changed(); report = juce::String (n) + " audio clips placed."; return n;
    }

    // ---------------------------------------------------------------- AAF: the sound embedded in the file is carried out and placed on tracks
    inline int importAafMedia (AppState& app, const juce::File& f, juce::String& report)
    {
        juce::MemoryBlock all; f.loadFileAsData (all); const auto* d = (const uint8_t*) all.getData(); const size_t n = all.getSize(); int found = 0;
        auto dir = Engine::dataDir().getChildFile ("Imported").getChildFile (f.getFileNameWithoutExtension() + " AAF"); dir.createDirectory(); app.begin();
        for (size_t p = 0; p + 12 < n; ++p)
        {
            if (::memcmp (d + p, "RIFF", 4) != 0 || ::memcmp (d + p + 8, "WAVE", 4) != 0) continue;
            const size_t sz = (size_t) d[p + 4] | ((size_t) d[p + 5] << 8) | ((size_t) d[p + 6] << 16) | ((size_t) d[p + 7] << 24); if (sz < 36 || p + 8 + sz > n) continue;
            auto out = dir.getChildFile ("Media " + juce::String (++found) + ".wav"); out.replaceWithData (d + p, sz + 8);
            app.importAudio (out, app.addTrackOfKind (Track::Audio, "AAF " + juce::String (found)), 0.0); p += sz + 7;
        }
        app.changed(); report = found > 0 ? juce::String (found) + " embedded audio files extracted. (An AAF's timeline cannot be read without Avid's toolkit; the clips are placed at the start of their own tracks.)" : "This AAF links to its media outside the file (no embedded audio found).";
        return found;
    }

    // ---------------------------------------------------------------- ADM BWF: every channel of the multichannel file becomes a mono track, named from the ADM description when it has one
    inline int importAdmBwf (AppState& app, const juce::File& f, juce::String& report)
    {
        juce::AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (f)); if (rd == nullptr) { report = "The file could not be read."; return 0; }
        juce::StringArray objNames; { juce::MemoryBlock all; f.loadFileAsData (all); juce::String txt (juce::CharPointer_UTF8 ((const char*) all.getData()), juce::jmin ((size_t) 4000000, all.getSize()));
          if (auto a = txt.indexOf ("<audioFormatExtended"); a >= 0) { auto xml = juce::XmlDocument::parse (txt.substring (a, txt.indexOf (a, "</ebuCoreMain>") > 0 ? txt.length() : txt.length()).upToFirstOccurrenceOf ("</ebuCoreMain>", false, false)); if (xml == nullptr) xml = juce::XmlDocument::parse (txt.substring (a).upToFirstOccurrenceOf ("</audioFormatExtended>", true, false));
            if (xml != nullptr) for (auto* o : xml->getChildWithTagNameIterator ("audioObject")) objNames.add (o->getStringAttribute ("audioObjectName")); } }
        const int chans = (int) rd->numChannels, total = (int) rd->lengthInSamples; auto dir = Engine::dataDir().getChildFile ("Imported").getChildFile (f.getFileNameWithoutExtension() + " ADM"); dir.createDirectory(); app.begin(); int made = 0;
        for (int c = 0; c < chans; ++c)
        {
            juce::AudioBuffer<float> b (1, total); { juce::AudioBuffer<float> all (chans, juce::jmin (total, 1 << 20)); int done = 0; juce::WavAudioFormat wav; auto out = dir.getChildFile ("Channel " + juce::String (c + 1) + ".wav");
                std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (out.createOutputStream().release(), rd->sampleRate, 1, 24, {}, 0)); if (w == nullptr) continue;
                while (done < total) { const int cnt = juce::jmin (all.getNumSamples(), total - done); rd->read (&all, 0, cnt, done, true, true); w->writeFromAudioSampleBuffer (all, c, cnt); done += cnt; } w.reset();
                const int tid = app.addTrackOfKind (Track::Audio, c < objNames.size() && objNames[c].isNotEmpty() ? objNames[c] : "ADM " + juce::String (c + 1)); if (app.importAudio (out, tid, 0.0)) ++made; }
        }
        app.changed(); report = juce::String (made) + " channels imported as tracks."; return made;
    }
}
