#pragma once
// Operations behind Logic's menus that are bigger than a line: track alternatives, how overlapping recordings are handled, automation conversion and creation.
// They take the app state, so the menus, the tests and the editors all call the same code.

namespace LogicOps
{
    // ---------------------------------------------------------------- track alternatives
    inline void createAlt (AppState& app, int trackId, bool duplicate)
    {
        auto* t = app.song.track (trackId); if (t == nullptr) return;
        app.begin();
        if (t->altNames.empty()) { t->altNames = { "Alternative 1" }; t->altStore = { {} }; t->altActive = 0; }
        t->altStore.resize (t->altNames.size());
        t->altStore[(size_t) t->altActive] = t->regions;
        t->altNames.push_back ("Alternative " + juce::String ((int) t->altNames.size() + 1));
        t->altStore.push_back (duplicate ? t->regions : std::vector<Region>());
        t->altActive = (int) t->altNames.size() - 1;
        if (! duplicate) t->regions.clear();
        else for (auto& r : t->regions) r.id = app.song.newId();
        app.changed();
    }
    inline void switchAlt (AppState& app, int trackId, int index)
    {
        auto* t = app.song.track (trackId); if (t == nullptr || index < 0 || index >= (int) t->altNames.size() || index == t->altActive) return;
        app.begin(); t->altStore.resize (t->altNames.size());
        t->altStore[(size_t) t->altActive] = t->regions; t->regions = t->altStore[(size_t) index]; t->altActive = index; app.selRegion = 0; app.changed();
    }
    inline void deleteAlt (AppState& app, int trackId)
    {
        auto* t = app.song.track (trackId); if (t == nullptr || t->altNames.size() < 2) return;
        app.begin(); const int gone = t->altActive, to = gone > 0 ? gone - 1 : 1; t->altStore.resize (t->altNames.size());
        t->regions = t->altStore[(size_t) to];
        t->altNames.erase (t->altNames.begin() + gone); t->altStore.erase (t->altStore.begin() + gone); t->altActive = gone > 0 ? gone - 1 : 0;
        if (t->altNames.size() == 1) { t->altNames.clear(); t->altStore.clear(); t->altActive = -1; }
        app.changed();
    }

    // ---------------------------------------------------------------- overlapping recordings
    /** Moves a region to a new track of the same kind (named after the original). */
    inline int toNewTrack (AppState& app, int fromTrack, int regionId, bool mute)
    {
        auto* src = app.song.track (fromTrack); if (src == nullptr) return 0;
        Region copy; bool found = false; for (auto& r : src->regions) if (r.id == regionId) { copy = r; found = true; }
        if (! found) return 0;
        const int kind = src->kind, selKeep = app.selTrack; const auto name = src->name + " " + juce::String ((int) app.song.tracks.size() + 1);
        const int nid = app.addTrackOfKind (kind == Track::Audio ? Track::Audio : Track::Instrument, name);
        src = app.song.track (fromTrack); if (src == nullptr) return nid;
        std::erase_if (src->regions, [regionId] (const Region& x) { return x.id == regionId; });
        if (auto* d = app.song.track (nid)) { d->regions.push_back (copy); d->mute = mute; if (kind != Track::Audio) { d->program = src->program; d->hasInstrument = src->hasInstrument; d->instrument = src->instrument; } }
        app.selTrack = selKeep; return nid;
    }
    inline void mergeNotes (Region& into, const Region& from)
    {
        const double off = from.start - into.start;
        for (auto n : from.notes) { n.start += off; into.notes.push_back (n); }
        const double end = juce::jmax (into.start + into.length, from.start + from.length); into.length = end - into.start;
    }
    inline std::vector<int> overlapping (Track& t, const Region& r)
    {
        std::vector<int> v; for (auto& o : t.regions) if (o.id != r.id && ! o.isTake && o.start < r.start + r.length - 1.0e-9 && o.start + o.length > r.start + 1.0e-9) v.push_back (o.id); return v;
    }
    /** Replace recording: what happens to what was already there (0 region erase, 1 region punch, 2 content erase, 3 content punch). */
    inline void replaceUnder (AppState& app, int trackId, int regionId, int mode)
    {
        auto* t = app.song.track (trackId); if (t == nullptr) return;
        Region nr; bool ok = false; for (auto& r : t->regions) if (r.id == regionId) { nr = r; ok = true; } if (! ok) return;
        const double a = mode == 3 && app.song.punchOn ? app.song.punchIn : nr.start, b = mode == 3 && app.song.punchOn ? app.song.punchOut : nr.start + nr.length;
        std::vector<Region> out;
        for (auto& o : t->regions)
        {
            if (o.id == regionId || o.isTake || o.start >= b - 1.0e-9 || o.start + o.length <= a + 1.0e-9) { out.push_back (o); continue; }
            if (mode == 0) continue;                                                                                           // Region Erase: the old region is gone
            if (mode == 1)                                                                                                     // Region Punch: only what lies outside the new recording stays
            {
                if (o.start < a - 1.0e-9) { Region l = o; l.length = a - o.start; l.notes.erase (std::remove_if (l.notes.begin(), l.notes.end(), [&] (const Note& n) { return n.start >= l.length; }), l.notes.end()); out.push_back (l); }
                if (o.start + o.length > b + 1.0e-9) { Region r2 = o; r2.id = app.song.newId(); const double cut = b - o.start; r2.start = b; r2.length = o.start + o.length - b; r2.notes.clear(); for (auto n : o.notes) if (n.start >= cut) { n.start -= cut; r2.notes.push_back (n); } if (o.isAudio()) r2.offset = o.offset + (b - o.start) * 60.0 / app.song.tempo; out.push_back (r2); }
                continue;
            }
            Region c = o; if (! c.isAudio()) c.notes.erase (std::remove_if (c.notes.begin(), c.notes.end(), [&] (const Note& n) { const double s = o.start + n.start; return s >= a - 1.0e-9 && s < b - 1.0e-9; }), c.notes.end()); out.push_back (c);   // Content Erase / Punch: the notes under the new part go, the region stays
        }
        t->regions = out;
    }
    /** Called when a recording ends, with the regions it produced on one track. cycle = the take came from a looped recording (several passes). */
    inline void applyRecordModes (AppState& app, int trackId, std::vector<int> ids, bool audio, int compId)
    {
        auto* t = app.song.track (trackId); if (t == nullptr || ids.empty()) return;
        const int cycleOn = (int) app.song.pget (audio ? "audRecOn" : "midRecOn", 0), cycleOff = (int) app.song.pget (audio ? "audRecOff" : "midRecOff", 2), repl = (int) app.song.pget ("recReplace", 0);
        const bool passes = ids.size() > 1;
        if (app.song.punchOn) { replaceUnder (app, trackId, ids.back(), repl); t = app.song.track (trackId); }
        if (passes)
        {
            if (cycleOn == 0) return;                                                                                          // take folder (the default)
            if (compId != 0) std::erase_if (t->regions, [compId] (const Region& x) { return x.id == compId; });                // the comp is only for take folders
            if (cycleOn == 3 || cycleOn == 4) { for (size_t k = 0; k + 1 < ids.size(); ++k) { if (auto* r = app.song.region (ids[k])) { r->isTake = false; r->takeGroup = 0; r->takeIndex = 0; } toNewTrack (app, trackId, ids[k], cycleOn == 4); } if (auto* r = app.song.region (ids.back())) { r->isTake = false; r->takeGroup = 0; r->takeIndex = 0; } return; }
            if (cycleOn == 5) { for (size_t k = 0; k + 1 < ids.size(); ++k) { if (auto* r = app.song.region (ids[k])) { r->isTake = false; r->takeGroup = 0; } } if (t->altNames.empty()) { t->altNames = { "Alternative 1" }; t->altStore = { {} }; t->altActive = 0; }
                Region last; for (auto& r : t->regions) if (r.id == ids.back()) last = r; std::vector<std::vector<Region>> alts;
                for (size_t k = 0; k < ids.size(); ++k) { std::vector<Region> one; for (auto& r : t->regions) if (r.id == ids[k]) one.push_back (r); alts.push_back (one); }
                std::erase_if (t->regions, [&] (const Region& x) { return std::find (ids.begin(), ids.end(), x.id) != ids.end(); });
                t->altStore.resize (t->altNames.size()); const auto live = t->regions; t->altStore[(size_t) t->altActive] = live;
                for (size_t k = 0; k < alts.size(); ++k) { t->altNames.push_back ("Pass " + juce::String ((int) k + 1)); auto v = live; for (auto r : alts[k]) { r.isTake = false; v.push_back (r); } t->altStore.push_back (v); }
                t->altActive = (int) t->altNames.size() - 1; t->regions = t->altStore.back(); return; }
            if ((cycleOn == 1 || cycleOn == 2) && ! audio)                                                                     // Merge (with older regions) / Merge Current Recording Only
            {
                auto* first = app.song.region (ids.front()); if (first == nullptr) return; first->isTake = false; first->takeGroup = 0;
                for (size_t k = 1; k < ids.size(); ++k) if (auto* r = app.song.region (ids[k])) { mergeNotes (*first, *r); }
                std::erase_if (t->regions, [&] (const Region& x) { return x.id != ids.front() && std::find (ids.begin(), ids.end(), x.id) != ids.end(); });
                if (cycleOn == 1) { first = app.song.region (ids.front()); for (auto id : overlapping (*t, *first)) if (auto* o = app.song.region (id)) if (! o->isAudio()) { mergeNotes (*first, *o); const int oid = id; std::erase_if (t->regions, [oid] (const Region& x) { return x.id == oid; }); first = app.song.region (ids.front()); } }
            }
            return;
        }
        auto* r = app.song.region (ids.front()); if (r == nullptr) return;
        const auto over = overlapping (*t, *r);
        if (audio)
        {
            if (cycleOff == 1) toNewTrack (app, trackId, r->id, false);                                                        // Create New Track
            else if (cycleOff == 2 && ! over.empty()) { createAlt (app, trackId, true); }                                      // Create Track Alternative (the old content stays in the previous alternative)
            else if (cycleOff == 0 && ! over.empty()) { const int g = app.song.newId(); int k = 1; for (auto id : over) if (auto* o = app.song.region (id)) { o->takeGroup = g; o->takeIndex = k++; o->isTake = true; } r->takeGroup = g; r->takeIndex = k; r->isTake = false; }
            return;
        }
        switch (cycleOff)
        {
            case 0: if (! over.empty()) { const int g = app.song.newId(); int k = 1; for (auto id : over) if (auto* o = app.song.region (id)) { o->takeGroup = g; o->takeIndex = k++; o->isTake = true; } r->takeGroup = g; r->takeIndex = k; r->isTake = false; } break;
            case 1: if (! over.empty()) { auto* first = app.song.region (over.front()); if (first != nullptr) { const Region copy = *r; mergeNotes (*first, copy); const int rid = copy.id; std::erase_if (t->regions, [rid] (const Region& x) { return x.id == rid; }); app.selRegion = app.editRegion = over.front(); } } break;
            case 2: break;                                                                                                     // Overlap: leave it on top of the older regions
            case 3: for (auto id : over) if (id == app.selRegion) { if (auto* sel = app.song.region (id)) { const Region copy = *r; mergeNotes (*sel, copy); const int rid = copy.id; std::erase_if (t->regions, [rid] (const Region& x) { return x.id == rid; }); } break; } break;
            case 4: if (! over.empty()) toNewTrack (app, trackId, r->id, false); break;
            case 5: if (! over.empty()) createAlt (app, trackId, true); break;
            default: break;
        }
    }

    // ---------------------------------------------------------------- automation
    /** Track automation inside a region's span becomes automation of the region (it then travels with it), or back. */
    inline void trackToRegionAuto (AppState& app, Track& t, bool visibleOnly)
    {
        for (auto& r : t.regions)
            for (int lane = 0; lane < 2; ++lane)
            {
                if (visibleOnly && lane != (t.autoView == 1 ? 1 : 0)) continue;
                auto& tp = lane == 0 ? t.volAuto : t.panAuto; auto& rp = lane == 0 ? r.volAuto : r.panAuto; std::vector<AutoPoint> keep;
                for (auto& p : tp) { if (p.beat >= r.start - 1.0e-9 && p.beat <= r.start + r.length + 1.0e-9) rp.push_back ({ p.beat - r.start, p.value }); else keep.push_back (p); }
                tp = keep; std::stable_sort (rp.begin(), rp.end(), [] (const AutoPoint& a, const AutoPoint& b) { return a.beat < b.beat; });
            }
        juce::ignoreUnused (app);
    }
    inline void regionToTrackAuto (Track& t, bool visibleOnly)
    {
        for (auto& r : t.regions)
            for (int lane = 0; lane < 2; ++lane)
            {
                if (visibleOnly && lane != (t.autoView == 1 ? 1 : 0)) continue;
                auto& tp = lane == 0 ? t.volAuto : t.panAuto; auto& rp = lane == 0 ? r.volAuto : r.panAuto;
                for (auto& p : rp) tp.push_back ({ r.start + p.beat, p.value }); rp.clear(); std::stable_sort (tp.begin(), tp.end(), [] (const AutoPoint& a, const AutoPoint& b) { return a.beat < b.beat; });
            }
    }
    inline void putPoint (std::vector<AutoPoint>& pts, double beat, float v) { for (auto& p : pts) if (std::abs (p.beat - beat) < 1.0e-6) { p.value = v; return; } pts.push_back ({ beat, v }); std::sort (pts.begin(), pts.end(), [] (const AutoPoint& a, const AutoPoint& b) { return a.beat < b.beat; }); }
    /** Points for volume, pan and every send, at the region's borders. */
    inline void pointsEachParameter (AppState& app, Track& t, const Region& r, bool both)
    {
        const float vol = std::cbrt (juce::jlimit (0.0f, 1.4f, t.volume) / 1.4f);
        for (double b : both ? std::vector<double> { r.start, r.start + r.length } : std::vector<double> { r.start })
        {
            putPoint (t.volAuto, b, vol); putPoint (t.panAuto, b, t.pan);
            for (auto& s : t.sends) { SendAuto* sa = nullptr; for (auto& x : t.sendAuto) if (x.bus == s.bus) sa = &x; if (sa == nullptr) { t.sendAuto.push_back ({ s.bus, {} }); sa = &t.sendAuto.back(); } putPoint (sa->pts, b, Theme::gainToPos (s.level)); }
        }
        juce::ignoreUnused (app);
    }
    inline void fadeOutMain (AppState& app, double lengthBeats)
    {
        // the main output has no automation lane of its own: the fade is done by automating every track's volume down to silence over the last beats of the song
        const double end = app.song.lengthBeats(), start = juce::jmax (0.0, end - lengthBeats); app.begin();
        for (auto& t : app.song.tracks) { if (t.kind == Track::Bus && t.isStack) continue; const float v = t.volAuto.empty() ? std::cbrt (juce::jlimit (0.0f, 1.4f, t.volume) / 1.4f) : t.volAuto.back().value; putPoint (t.volAuto, start, v); putPoint (t.volAuto, end, 0.0f); }
        app.changed();
    }
    /** Points that nothing can hear: automation on a track that no longer has the thing it controls (a send to a bus that is gone, a plug-in slot that is empty). */
    inline int deleteOrphaned (AppState& app, Track& t)
    {
        int n = 0;
        for (auto it = t.sendAuto.begin(); it != t.sendAuto.end();) { bool has = false; for (auto& s : t.sends) if (s.bus == it->bus) has = true; if (! has) { it = t.sendAuto.erase (it); ++n; } else ++it; }
        for (auto it = t.paramAuto.begin(); it != t.paramAuto.end();) { if (it->slot >= (int) t.fx.size()) { it = t.paramAuto.erase (it); ++n; } else ++it; }
        juce::ignoreUnused (app); return n;
    }

    // ---------------------------------------------------------------- rendering a region or a track to audio
    /** Renders one track over a range (what the cycle would play) into a file. */
    inline bool renderTrack (AppState& app, int trackId, double fromBeat, double toBeat, const juce::File& out, int format = 0, double tail = 0.0)
    {
        const bool oldOn = app.song.cycleOn; const double oc0 = app.song.cycleStart, oc1 = app.song.cycleEnd;
        app.song.cycleOn = true; app.song.cycleStart = fromBeat; app.song.cycleEnd = toBeat;
        ExportOptions o; o.format = format; o.onlyTrack = trackId; o.wholeSong = false; o.tail = tail; o.dither = false;
        const bool ok = app.bounceNow (out, o);
        app.song.cycleOn = oldOn; app.song.cycleStart = oc0; app.song.cycleEnd = oc1; return ok;
    }
    inline bool renderRegion (AppState& app, int regionId, const juce::File& out, int format = 0)
    {
        Track* owner = nullptr; auto* r = app.song.region (regionId, &owner); if (r == nullptr || owner == nullptr) return false;
        return renderTrack (app, owner->id, r->start, r->start + r->length, out, format);
    }
    /** Bounce Tracks in Place: the track's sound (instrument, effects, fader and pan) becomes an audio track; the original is muted, or removed with its effects when `replace`. */
    inline int bounceTrackInPlace (AppState& app, int trackId, bool replace)
    {
        auto* t = app.song.track (trackId); if (t == nullptr || t->kind == Track::Bus) return 0;
        const auto name = t->name; auto dir = app.projectFile.existsAsFile() ? app.projectFile.getSiblingFile (app.projectFile.getFileNameWithoutExtension() + " Audio") : Engine::dataDir().getChildFile ("Imported"); dir.createDirectory();
        auto out = dir.getChildFile (juce::File::createLegalFileName (name + " (Bounced).wav")); double end = 0; for (auto& r : t->regions) end = juce::jmax (end, r.start + r.length); if (end <= 0) return 0;
        if (! renderTrack (app, trackId, 0.0, end, out, 0, 1.5)) return 0;
        const int nid = app.addTrackOfKind (Track::Audio, name + " Bounce"); if (! app.importAudio (out, nid, 0.0)) return 0;
        t = app.song.track (trackId); if (t == nullptr) return nid;
        if (replace) { if (auto* n = app.song.track (nid)) { n->name = name; n->volume = 1.0f; n->colour = t->colour; } app.deleteTrack (trackId); } else { t->mute = true; }
        app.changed(); return nid;
    }
}
