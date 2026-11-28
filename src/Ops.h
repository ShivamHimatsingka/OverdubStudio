#pragma once
#include "App.h"
#include "ScoreUI.h"

/** Editing operations that work on the whole project or on groups of notes: cutting, inserting and repeating sections, MIDI transforms, swing, drum replacement, tempo operations,
    project alternatives and going to a typed position. They are plain functions on the app's state so they can be tested without the interface. */
namespace Ops
{
    // ---------- MIDI transforms (on a list of notes) ----------
    enum class Xf { Transpose, VelocityAdd, VelocityScale, VelocityRandom, LengthScale, LengthSet, Shift, Reverse, Invert, Thin, DoubleOctave, FixOverlaps, Humanize };
    /** Applies a transform to the notes (those with selectedOnly ids if the set is not empty). amount depends on the transform: semitones, velocity, a factor, beats or a percentage. */
    inline int transform (std::vector<Note>& notes, Xf op, double amount, const std::set<int>& only = {}, juce::Random* rnd = nullptr, int newIdBase = 0)
    {
        int changed = 0;
        auto use = [&] (const Note& n) { return only.empty() || only.count (n.id) > 0; };
        double lo = 1.0e9, hi = -1.0e9, pLo = 127, pHi = 0;
        for (auto& n : notes) if (use (n)) { lo = juce::jmin (lo, n.start); hi = juce::jmax (hi, n.start + n.length); pLo = juce::jmin<double> (pLo, n.pitch); pHi = juce::jmax<double> (pHi, n.pitch); }
        if (op == Xf::Thin) { int k = 0; std::vector<Note> keep; for (auto& n : notes) { if (use (n) && (k++ % 2) == 1) { ++changed; continue; } keep.push_back (n); } notes = keep; return changed; }
        if (op == Xf::DoubleOctave) { std::vector<Note> add; for (auto& n : notes) if (use (n) && n.pitch + (int) amount <= 127) { Note c = n; c.id = newIdBase != 0 ? newIdBase + (int) add.size() : 0; c.pitch += (int) amount; add.push_back (c); ++changed; } notes.insert (notes.end(), add.begin(), add.end()); return changed; }
        if (op == Xf::FixOverlaps)
        {
            std::sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b) { return a.pitch < b.pitch || (a.pitch == b.pitch && a.start < b.start); });
            for (size_t i = 0; i + 1 < notes.size(); ++i) if (notes[i].pitch == notes[i + 1].pitch && use (notes[i]) && notes[i].start + notes[i].length > notes[i + 1].start + 1.0e-9) { notes[i].length = juce::jmax (0.03, notes[i + 1].start - notes[i].start); ++changed; }
            std::sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b) { return a.start < b.start; });
            return changed;
        }
        for (auto& n : notes)
        {
            if (! use (n)) continue;
            switch (op)
            {
                case Xf::Transpose: n.pitch = juce::jlimit (0, 127, n.pitch + (int) std::lround (amount)); break;
                case Xf::VelocityAdd: n.velocity = juce::jlimit (1, 127, n.velocity + (int) std::lround (amount)); break;
                case Xf::VelocityScale: n.velocity = juce::jlimit (1, 127, (int) std::lround (n.velocity * amount)); break;
                case Xf::VelocityRandom: if (rnd != nullptr) n.velocity = juce::jlimit (1, 127, n.velocity + (int) std::lround ((rnd->nextDouble() * 2.0 - 1.0) * amount)); break;
                case Xf::LengthScale: n.length = juce::jmax (0.03, n.length * amount); break;
                case Xf::LengthSet: n.length = juce::jmax (0.03, amount); break;
                case Xf::Shift: n.start = juce::jmax (0.0, n.start + amount); break;
                case Xf::Reverse: n.start = lo + (hi - lo) - (n.start - lo) - n.length; break;                  // retrograde: the last note becomes the first
                case Xf::Invert: n.pitch = juce::jlimit (0, 127, (int) std::lround (pLo + pHi - n.pitch)); break;  // mirror the pitches around the middle of the range
                case Xf::Humanize: if (rnd != nullptr) { n.start = juce::jmax (0.0, n.start + (rnd->nextDouble() * 2.0 - 1.0) * amount); n.velocity = juce::jlimit (1, 127, n.velocity + (int) std::lround ((rnd->nextDouble() * 2.0 - 1.0) * 8.0)); } break;
                default: break;
            }
            ++changed;
        }
        return changed;
    }
    /** Swing: notes are moved to the grid and every second grid step is delayed. amount is the share of the pair the first step takes: 0.5 straight, 0.667 triplet feel. */
    inline void swing (std::vector<Note>& notes, double grid, double amount)
    {
        for (auto& n : notes)
        {
            const double step = std::floor (n.start / grid + 0.5); const bool off = ((long long) step) % 2 != 0;
            const double pair = grid * 2.0; const double base = std::floor (step / 2.0) * pair;
            n.start = base + (off ? amount * pair : 0.0);
        }
    }

    // ---------- sections of the whole song (between two positions in beats) ----------
    /** Cuts every region that crosses the position into two, on every track (flexed or stretched audio is left whole). */
    inline void splitAllAt (AppState& app, double beat)
    {
        const auto m = app.song.map();
        for (auto& t : app.song.tracks)
        {
            std::vector<Region> add;
            for (auto& r : t.regions)
            {
                if (r.start >= beat - 1.0e-9 || r.start + r.length <= beat + 1.0e-9 || r.processed()) continue;
                const double cut = beat - r.start;
                Region b = r; b.id = app.song.newId(); b.start = beat; b.length = r.length - cut;
                if (r.isAudio()) { const double cs = m.secondsAtBeat (beat) - m.secondsAtBeat (r.start); b.offset = r.offset + cs; b.durSec = juce::jmax (0.01, r.durSec - cs); b.fadeIn = 0; r.durSec = juce::jmax (0.01, cs); r.fadeOut = 0; }
                else if (r.player == 0)
                {
                    b.notes.clear(); std::vector<Note> keep;
                    for (auto& n : r.notes) { if (n.start >= cut) { Note c = n; c.start -= cut; if (c.id != 0) c.id = app.song.newId(); b.notes.push_back (c); } else { Note c = n; c.length = juce::jmin (c.length, cut - c.start); keep.push_back (c); } }
                    r.notes = keep;
                }
                r.length = cut; add.push_back (b);
            }
            for (auto& b : add) t.regions.push_back (b);
        }
    }
    inline void shiftAfter (AppState& app, double from, double by)
    {
        for (auto& t : app.song.tracks) for (auto& r : t.regions) if (r.start >= from - 1.0e-9) r.start = juce::jmax (0.0, r.start + by);
        for (auto& c : app.song.chords) if (c.beat >= from - 1.0e-9) c.beat = juce::jmax (0.0, c.beat + by);
        for (auto& mk : app.song.markers) if (mk.beat >= from - 1.0e-9) mk.beat = juce::jmax (0.0, mk.beat + by);
        for (auto& tp : app.song.tempoPoints) if (tp.beat >= from - 1.0e-9) tp.beat = juce::jmax (0.0, tp.beat + by);
        for (auto& t : app.song.tracks) for (auto* a : { &t.volAuto, &t.panAuto }) for (auto& p : *a) if (p.beat >= from - 1.0e-9) p.beat = juce::jmax (0.0, p.beat + by);
    }
    /** Removes the music between a and b and closes the gap. */
    inline bool cutSection (AppState& app, double a, double b)
    {
        if (b <= a + 1.0e-6) return false;
        app.begin();
        splitAllAt (app, a); splitAllAt (app, b);
        for (auto& t : app.song.tracks) std::erase_if (t.regions, [&] (const Region& r) { return r.start >= a - 1.0e-9 && r.start + r.length <= b + 1.0e-9; });
        std::erase_if (app.song.chords, [&] (const Chord& c) { return c.beat >= a - 1.0e-9 && c.beat < b - 1.0e-9; });
        std::erase_if (app.song.markers, [&] (const Marker& m) { return m.beat >= a - 1.0e-9 && m.beat < b - 1.0e-9; });
        shiftAfter (app, b, -(b - a));
        app.changed(); return true;
    }
    /** Opens an empty gap of len beats at a: everything from there on moves later. */
    inline bool insertSection (AppState& app, double a, double len)
    {
        if (len <= 1.0e-6) return false;
        app.begin();
        splitAllAt (app, a);
        shiftAfter (app, a, len);
        app.song.fit (app.song.lengthBeats() + len);
        app.changed(); return true;
    }
    /** Copies the music between a and b to follow it, times times, pushing the rest of the song later. */
    inline bool repeatSection (AppState& app, double a, double b, int times)
    {
        if (b <= a + 1.0e-6 || times < 1) return false;
        app.begin();
        const double len = b - a;
        splitAllAt (app, a); splitAllAt (app, b);
        std::vector<std::pair<int, Region>> copies;
        for (auto& t : app.song.tracks) for (auto& r : t.regions) if (r.start >= a - 1.0e-9 && r.start + r.length <= b + 1.0e-9) copies.push_back ({ t.id, r });
        std::vector<Chord> chords; for (auto& c : app.song.chords) if (c.beat >= a - 1.0e-9 && c.beat < b - 1.0e-9) chords.push_back (c);
        shiftAfter (app, b, len * times);
        for (int k = 1; k <= times; ++k)
        {
            for (auto& cp : copies) if (auto* t = app.song.track (cp.first)) { Region c = cp.second; c.id = app.song.newId(); c.start += len * k; for (auto& n : c.notes) if (n.id != 0) n.id = app.song.newId(); t->regions.push_back (c); }
            for (auto c : chords) { c.beat += len * k; app.song.chords.push_back (c); }
        }
        std::sort (app.song.chords.begin(), app.song.chords.end(), [] (const Chord& x, const Chord& y) { return x.beat < y.beat; });
        app.song.fit (app.song.lengthBeats() + len * times);
        app.changed(); return true;
    }
    /** Keeps only what lies between a and b, and moves it to the start of the song. */
    inline bool cropToRange (AppState& app, double a, double b)
    {
        if (b <= a + 1.0e-6) return false;
        app.begin();
        splitAllAt (app, a); splitAllAt (app, b);
        for (auto& t : app.song.tracks) std::erase_if (t.regions, [&] (const Region& r) { return r.start < a - 1.0e-9 || r.start + r.length > b + 1.0e-9; });
        std::erase_if (app.song.chords, [&] (const Chord& c) { return c.beat < a - 1.0e-9 || c.beat >= b - 1.0e-9; });
        std::erase_if (app.song.markers, [&] (const Marker& m) { return m.beat < a - 1.0e-9 || m.beat >= b - 1.0e-9; });
        shiftAfter (app, 0.0, -a);
        app.changed(); return true;
    }
    /** Makes a MIDI region fill the range, scaling the notes' times with it. */
    inline bool stretchToRange (AppState& app, int regionId, double a, double b)
    {
        auto* r = app.song.region (regionId);
        if (r == nullptr || r->isAudio() || r->player != 0 || b <= a + 1.0e-6 || r->length <= 0) return false;
        app.begin();
        const double f = (b - a) / r->length;
        for (auto& n : r->notes) { n.start *= f; n.length *= f; }
        r->start = a; r->length = b - a;
        app.song.fit (b);
        app.changed(); return true;
    }

    // ---------- tempo ----------
    inline void scaleTempo (AppState& app, double factor)
    {
        app.begin();
        app.song.tempo = juce::jlimit (20.0, 400.0, app.song.tempo * factor);
        for (auto& tp : app.song.tempoPoints) tp.bpm = juce::jlimit (20.0, 400.0, tp.bpm * factor);
        app.changed();
    }
    /** Sets the tempo so that the region lasts exactly the given number of bars (audio regions follow it if they are flexed). */
    inline bool fitTempoToBars (AppState& app, int regionId, double bars)
    {
        auto* r = app.song.region (regionId);
        if (r == nullptr || ! r->isAudio() || bars <= 0) return false;
        const double sec = r->srcDur > 0 ? r->srcDur : r->durSec;
        if (sec <= 0.05) return false;
        app.begin();
        app.song.tempo = juce::jlimit (20.0, 400.0, bars * app.song.barBeats() * 60.0 / sec); app.song.tempoPoints.clear();
        app.changed();
        app.setRegionFlex (regionId, true, app.song.tempo);
        return true;
    }

    // ---------- drum replacement ----------
    struct Hit { double sec = 0; int pitch = 36; int velocity = 100; };
    /** Finds the drum hits in audio and sorts each by how bright it is: low is a kick (36), middle a snare (38), high a hi-hat (42). */
    inline std::vector<Hit> findDrumHits (const juce::AudioBuffer<float>& in, double sr)
    {
        std::vector<Hit> hits; const int n = in.getNumSamples(); if (n < 2048) return hits;
        std::vector<float> x ((size_t) n, 0.0f);
        for (int c = 0; c < in.getNumChannels(); ++c) for (int i = 0; i < n; ++i) x[(size_t) i] += in.getSample (c, i) / (float) in.getNumChannels();
        const int hop = 256, frames = n / hop; std::vector<float> env ((size_t) frames, 0.0f), flux ((size_t) frames, 0.0f);
        for (int f = 0; f < frames; ++f) { float e = 0; for (int i = 0; i < hop; ++i) e += std::abs (x[(size_t) (f * hop + i)]); env[(size_t) f] = e / hop; }
        float maxFlux = 0; for (int f = 1; f < frames; ++f) { flux[(size_t) f] = juce::jmax (0.0f, env[(size_t) f] - env[(size_t) f - 1]); maxFlux = juce::jmax (maxFlux, flux[(size_t) f]); }
        if (maxFlux <= 0) return hits;
        const float thr = maxFlux * 0.18f; int last = -100;
        juce::dsp::FFT fft (10);
        for (int f = 2; f + 6 < frames; ++f)
        {
            if (flux[(size_t) f] < thr || flux[(size_t) f] < flux[(size_t) f - 1] || flux[(size_t) f] < flux[(size_t) f + 1] || f - last < (int) (0.06 * sr / hop)) continue;
            last = f;
            const int s0 = f * hop; if (s0 + 1024 > n) break;
            std::vector<float> buf (2048, 0.0f); for (int i = 0; i < 1024; ++i) buf[(size_t) i] = x[(size_t) (s0 + i)] * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / 1024.0f));
            fft.performRealOnlyForwardTransform (buf.data(), true);
            double num = 0, den = 0; for (int b = 1; b < 512; ++b) { const double m = std::hypot (buf[(size_t) b * 2], buf[(size_t) b * 2 + 1]); num += m * b * sr / 1024.0; den += m; }
            const double centroid = den > 0 ? num / den : 0; float pk = 0; for (int i = 0; i < 2048 && s0 + i < n; ++i) pk = juce::jmax (pk, std::abs (x[(size_t) (s0 + i)]));
            Hit h; h.sec = (double) s0 / sr; h.pitch = centroid < 900 ? 36 : centroid < 3500 ? 38 : 42; h.velocity = juce::jlimit (30, 127, (int) std::lround (40.0 + 87.0 * pk / juce::jmax (0.05f, pk > 0.6f ? pk : 0.6f)));
            hits.push_back (h);
        }
        return hits;
    }
    /** Reads an audio region, finds its drum hits and writes them as notes on a new drum track. Returns the number of hits, or 0. */
    inline int drumReplace (AppState& app, int regionId)
    {
        auto* r = app.song.region (regionId);
        if (r == nullptr || ! r->isAudio()) return 0;
        std::unique_ptr<juce::AudioFormatReader> rd (app.engine.audioFormats.createReaderFor (juce::File (r->file)));
        if (rd == nullptr) return 0;
        const auto start = (juce::int64) (r->offset * rd->sampleRate);
        const int frames = (int) juce::jmin<juce::int64> (rd->lengthInSamples - start, (juce::int64) ((r->srcDur > 0 ? r->srcDur : r->durSec) * rd->sampleRate));
        if (frames < 4096) return 0;
        juce::AudioBuffer<float> b ((int) juce::jmax (1u, rd->numChannels), frames); rd->read (&b, 0, frames, start, true, true);
        const auto hits = findDrumHits (b, rd->sampleRate);
        if (hits.empty()) return 0;
        const auto tm = app.song.map(); const double t0 = tm.secondsAtBeat (r->start); const double regionStart = r->start, len = r->length; const auto nm = r->name + " (Drums)";
        app.begin();
        const int id = app.addTrack (true);
        auto* t = app.song.track (id); t->name = nm; t->drums = true;
        Region mr; mr.id = app.song.newId(); mr.name = nm; mr.start = regionStart; mr.length = len;
        for (auto& h : hits) mr.notes.push_back ({ app.song.newId(), h.pitch, juce::jmax (0.0, tm.beatAtSeconds (t0 + h.sec) - regionStart), 0.25, h.velocity });
        t->regions.push_back (mr); app.changed();
        return (int) hits.size();
    }
    /** Turns an audio region into a sampler instrument on a new track that plays the whole sample from middle C. */
    inline int convertToSampler (AppState& app, int regionId)
    {
        auto* r = app.song.region (regionId);
        if (r == nullptr || ! r->isAudio() || ! juce::File (r->file).existsAsFile()) return 0;
        const auto file = juce::File (r->file); const auto name = r->name; const double start = r->start, len = r->length;
        app.begin();
        const int id = app.addTrack (false);
        if (app.loadSampler (id, juce::Array<juce::File> (file)) == 0) return 0;
        auto* t = app.song.track (id); t->name = name + " (Sampler)";
        Region mr; mr.id = app.song.newId(); mr.name = t->name; mr.start = start; mr.length = len; mr.notes.push_back ({ app.song.newId(), 60, 0.0, len, 100 });
        t->regions.push_back (mr); app.changed();
        return id;
    }

    // ---------- project alternatives: named versions of the whole project kept next to it ----------
    inline juce::File alternativesDir (const AppState& app)
    {
        const auto name = app.projectFile.existsAsFile() ? app.projectFile.getFileNameWithoutExtension() : juce::String ("Untitled");
        return Engine::dataDir().getChildFile ("Alternatives").getChildFile (juce::File::createLegalFileName (name));
    }
    inline bool saveAlternative (AppState& app, const juce::String& name)
    {
        auto dir = alternativesDir (app); dir.createDirectory();
        return dir.getChildFile (juce::File::createLegalFileName (name) + ".alt").replaceWithText (juce::JSON::toString (app.song.toVar()));
    }
    inline juce::StringArray alternativeNames (const AppState& app)
    {
        juce::StringArray out; for (auto& f : alternativesDir (app).findChildFiles (juce::File::findFiles, false, "*.alt")) out.add (f.getFileNameWithoutExtension());
        out.sort (true); return out;
    }
    /** Switches the project to a saved alternative (undo returns to what it was). */
    inline bool loadAlternative (AppState& app, const juce::String& name)
    {
        auto f = alternativesDir (app).getChildFile (juce::File::createLegalFileName (name) + ".alt");
        Song s; if (! f.existsAsFile() || ! Song::fromVar (juce::JSON::parse (f), s)) return false;
        app.begin(); app.song = s; app.selRegion = app.editRegion = app.selNote = 0;
        app.engine.resetMaster (app.song.masterFx); app.syncEngineTracksPublic(); app.changed();
        return true;
    }
    inline bool deleteAlternative (AppState& app, const juce::String& name) { return alternativesDir (app).getChildFile (juce::File::createLegalFileName (name) + ".alt").deleteFile(); }

    // ---------- going to a typed position ----------
    /** "5" is bar 5, "5.3" bar 5 beat 3, "5.3.2" with a sixteenth, "1:30" is a time in minutes and seconds. Returns the position in beats, or a negative number if it cannot be read. */
    inline double parsePosition (const Song& s, const juce::String& text)
    {
        const auto t = text.trim(); if (t.isEmpty()) return -1.0;
        const auto tm = s.map();
        if (t.contains (":")) { const auto p = juce::StringArray::fromTokens (t, ":", ""); if (p.size() == 2) return tm.beatAtSeconds (p[0].getDoubleValue() * 60.0 + p[1].getDoubleValue()); return -1.0; }
        const auto p = juce::StringArray::fromTokens (t, ".", "");
        const int bar = p[0].getIntValue() - 1; if (bar < 0) return -1.0;
        double beat = tm.barStart (bar);
        if (p.size() > 1) beat += juce::jmax (0, p[1].getIntValue() - 1);
        if (p.size() > 2) beat += juce::jmax (0, p[2].getIntValue() - 1) * 0.25;
        return beat;
    }
    inline std::vector<std::tuple<int, int, int>> pendingTies;

    // ---------- MusicXML (the notation interchange format: MuseScore, Sibelius, Finale, Dorico and Logic read it) ----------
    /** The notes of a track as absolute beats (loops and region transposition applied), for writing out as notation. */
    struct XNote { double beat, length; int pitch; bool tieNext = false, tieStop = false; };
    inline std::vector<XNote> trackNotes (const Song& s, const Track& t)
    {
        std::vector<XNote> out;
        for (auto& r : t.regions)
        {
            if (r.mute || r.isTake || r.isAudio() || r.length <= 0) continue;
            for (auto& n : r.notes) { if (n.start < 0 || n.start >= r.length - 1.0e-6) continue; out.push_back ({ r.start + n.start, juce::jmin (n.length, r.length - n.start), juce::jlimit (0, 127, n.pitch + r.transpose + s.transpose), std::find (r.tieNext.begin(), r.tieNext.end(), n.id) != r.tieNext.end(), false }); }
        }
        std::sort (out.begin(), out.end(), [] (const XNote& a, const XNote& b) { return a.beat < b.beat || (a.beat == b.beat && a.pitch < b.pitch); });
        for (auto& a : out)                                  // a tie written by hand ends on the next note of the same pitch that starts where this one ends
        {
            if (! a.tieNext) continue; bool found = false;
            for (auto& b : out) if (&b != &a && ! b.tieStop && b.pitch == a.pitch && std::abs (b.beat - (a.beat + a.length)) < 0.02) { b.tieStop = true; found = true; break; }
            if (! found) a.tieNext = false;
        }
        return out;
    }
    inline juce::String musicXml (const Song& s, const juce::String& title)
    {
        const bool flats = Score::useFlats (s.key, s.minor);
        const int fifths = Score::keySignature (s.key, s.minor);
        const int divisions = 4;                                                             // per quarter note: a sixteenth is one division
        const int measureDiv = juce::jmax (1, (int) std::lround (s.sigNum * 4.0 * divisions / s.sigDen));
        struct Part { juce::String name; std::vector<XNote> notes; };
        std::vector<Part> parts;
        for (auto& t : s.tracks) if (t.kind == Track::Instrument && ! t.drums && ! t.isStack) { auto n = trackNotes (s, t); if (! n.empty()) parts.push_back ({ t.name, std::move (n) }); }
        auto esc = [] (const juce::String& x) { return x.replace ("&", "&amp;").replace ("<", "&lt;").replace (">", "&gt;"); };
        juce::String x;
        x << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE score-partwise PUBLIC \"-//Recordare//DTD MusicXML 3.1 Partwise//EN\" \"http://www.musicxml.org/dtds/partwise.dtd\">\n"
          << "<score-partwise version=\"3.1\">\n  <work><work-title>" << esc (title) << "</work-title></work>\n  <identification><encoding><software>Overdub Studio</software></encoding></identification>\n  <part-list>\n";
        for (size_t i = 0; i < parts.size(); ++i) x << "    <score-part id=\"P" << (int) (i + 1) << "\"><part-name>" << esc (parts[i].name) << "</part-name></score-part>\n";
        x << "  </part-list>\n";
        static const int allowed[] = { 1, 2, 3, 4, 6, 8, 12, 16 };
        auto typeOf = [] (int d, bool& dot) { dot = false; switch (d) { case 1: return "16th"; case 2: return "eighth"; case 3: dot = true; return "eighth"; case 4: return "quarter"; case 6: dot = true; return "quarter"; case 8: return "half"; case 12: dot = true; return "half"; default: return "whole"; } };
        static const char* const stepName[7] = { "C", "D", "E", "F", "G", "A", "B" };
        for (size_t pi = 0; pi < parts.size(); ++pi)
        {
            auto& notes = parts[pi].notes;
            long long lastDiv = 0; for (auto& n : notes) lastDiv = juce::jmax<long long> (lastDiv, (long long) std::lround ((n.beat + n.length) * divisions));
            const int measures = juce::jmax (1, (int) ((lastDiv + measureDiv - 1) / measureDiv));
            x << "  <part id=\"P" << (int) (pi + 1) << "\">\n";
            size_t next = 0;
            for (int m = 0; m < measures; ++m)
            {
                x << "    <measure number=\"" << (m + 1) << "\">\n";
                if (m == 0)
                {
                    const bool low = notes.front().pitch < 57;
                    x << "      <attributes><divisions>" << divisions << "</divisions><key><fifths>" << fifths << "</fifths><mode>" << (s.minor ? "minor" : "major") << "</mode></key><time><beats>" << s.sigNum << "</beats><beat-type>" << s.sigDen
                      << "</beat-type></time><clef><sign>" << (low ? "F" : "G") << "</sign><line>" << (low ? 4 : 2) << "</line></clef></attributes>\n"
                      << "      <direction placement=\"above\"><direction-type><words>" << juce::String (s.tempo, 0) << " bpm</words></direction-type><sound tempo=\"" << juce::String (s.tempo, 2) << "\"/></direction>\n";
                }
                const long long m0 = (long long) m * measureDiv, m1 = m0 + measureDiv; long long cursor = m0; bool any = false;
                // the notes that start in this measure, as (start, duration) in divisions inside the measure; a note that runs past the bar line is tied into the next bar
                std::vector<std::tuple<int, int, int, bool, bool>> items;       // start, duration, pitch, tieStart, tieStop
                std::vector<std::tuple<int, int, int>> carry;                   // carried over from the previous measure: pitch, remaining
                for (auto& c : pendingTies) carry.push_back (c);
                pendingTies.clear();
                for (auto& c : carry) { const int d = juce::jmin ((int) std::get<2> (c), measureDiv); const bool over = std::get<2> (c) > measureDiv; items.push_back ({ 0, d, std::get<1> (c), over, true }); if (over) pendingTies.push_back ({ 0, std::get<1> (c), std::get<2> (c) - measureDiv }); }
                while (next < notes.size() && (long long) std::lround (notes[next].beat * divisions) < m1)
                {
                    auto& n = notes[next++]; const long long st = (long long) std::lround (n.beat * divisions) - m0;
                    int len = juce::jmax (1, (int) std::lround (n.length * divisions));
                    if (st + len > measureDiv) { const int first = (int) (measureDiv - st); pendingTies.push_back ({ 0, n.pitch, len - first }); items.push_back ({ (int) st, first, n.pitch, true, n.tieStop }); continue; }
                    int best = allowed[0]; for (int a : allowed) if (std::abs (a - len) < std::abs (best - len)) best = a;
                    items.push_back ({ (int) st, best, n.pitch, n.tieNext, n.tieStop });
                }
                std::stable_sort (items.begin(), items.end(), [] (auto& a, auto& b) { return std::get<0> (a) < std::get<0> (b); });
                for (auto& it : items)
                {
                    const int st = std::get<0> (it); int d = std::get<1> (it); const int pitch = std::get<2> (it);
                    int snapped = allowed[0]; for (int a : allowed) if (std::abs (a - d) < std::abs (snapped - d)) snapped = a; d = snapped;
                    if (st + m0 != cursor) { if (st + m0 > cursor) x << "      <forward><duration>" << (int) (st + m0 - cursor) << "</duration></forward>\n"; else x << "      <backup><duration>" << (int) (cursor - (st + m0)) << "</duration></backup>\n"; cursor = st + m0; }
                    const auto sp = Score::spell (pitch, flats);
                    bool dot = false; const char* type = typeOf (d, dot);
                    x << "      <note><pitch><step>" << stepName[sp.step % 7] << "</step>" << (sp.accidental != 0 ? "<alter>" + juce::String (sp.accidental) + "</alter>" : juce::String()) << "<octave>" << (sp.step / 7 - 1) << "</octave></pitch><duration>" << d << "</duration>"
                      << (std::get<4> (it) ? "<tie type=\"stop\"/>" : "") << (std::get<3> (it) ? "<tie type=\"start\"/>" : "") << "<type>" << type << "</type>" << (dot ? "<dot/>" : "");
                    if (std::get<3> (it) || std::get<4> (it)) x << "<notations>" << (std::get<4> (it) ? "<tied type=\"stop\"/>" : "") << (std::get<3> (it) ? "<tied type=\"start\"/>" : "") << "</notations>";
                    x << "</note>\n"; cursor += d; any = true;
                }
                if (! any) x << "      <note><rest measure=\"yes\"/><duration>" << measureDiv << "</duration></note>\n";
                x << "    </measure>\n";
            }
            pendingTies.clear();
            x << "  </part>\n";
        }
        if (parts.empty()) x << "  <part id=\"P1\"><measure number=\"1\"><note><rest measure=\"yes\"/><duration>16</duration></note></measure></part>\n";
        x << "</score-partwise>\n";
        return x;
    }

    // ---------- bake a region's processing into a new file ----------
    /** Writes what is heard of an audio region (time-stretch, pitch, reverse, gain) to a new file and puts that in the region, with all of those settings reset. Returns false with a reason. */
    inline bool bounceRegionInPlace (AppState& app, int regionId, juce::String& error)
    {
        auto* r = app.song.region (regionId);
        if (r == nullptr || ! r->isAudio()) { error = "Select an audio region."; return false; }
        if (! r->processed() && std::abs (r->gain - 1.0f) < 1.0e-6f) { error = "This region has no stretch, pitch change, reverse or gain to bake in."; return false; }
        auto data = app.engine.audioData (r->file); if (data == nullptr) { error = "The audio could not be read."; return false; }
        const auto tm = app.song.map();
        std::shared_ptr<AudioData> out;
        if (r->processed()) { auto rq = app.stretchRequestFor (*r, data, tm); out = Stretch::render (rq); if (out == nullptr) { error = "Rendering was cancelled."; return false; } }
        else
        {
            out = std::make_shared<AudioData>(); out->sr = data->sr; out->channels = data->channels; const int n = (int) juce::jmin<juce::int64> (data->length - (juce::int64) (r->offset * data->sr), (juce::int64) (juce::jmax (0.01, r->durSec) * data->sr));
            out->length = n; out->buf.setSize (data->channels, n);
            for (int c = 0; c < data->channels; ++c) data->copyRange (c, (juce::int64) (r->offset * data->sr), n, out->buf.getWritePointer (c));
        }
        const auto dir = app.projectFile.existsAsFile() ? app.projectFile.getSiblingFile (app.projectFile.getFileNameWithoutExtension() + " Audio") : Engine::dataDir().getChildFile ("Bounced");
        dir.createDirectory();
        auto f = dir.getChildFile (juce::File::createLegalFileName (r->name + " (bounced)") + ".wav"); f.deleteFile();
        std::unique_ptr<juce::OutputStream> os (f.createOutputStream()); juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (os != nullptr ? wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (out->sr).withNumChannels (out->channels).withBitsPerSample (24)) : nullptr);
        if (w == nullptr) { error = "The new file could not be written."; return false; }
        out->buf.applyGain (r->gain);
        if (! w->writeFromAudioSampleBuffer (out->buf, 0, out->buf.getNumSamples())) { error = "The new file could not be written."; return false; }
        w.reset();
        app.begin();
        r->file = f.getFullPathName(); r->offset = 0; r->srcDur = 0; r->durSec = (double) out->buf.getNumSamples() / out->sr;
        r->rate = 1.0; r->pitch = 0.0; r->reverse = false; r->formant = false; r->flex = false; r->srcBpm = 0.0; r->gain = 1.0f; r->origFile = {};
        app.changed(); return true;
    }

    // ---------- offline processing with an effect (what Pro Tools calls AudioSuite) ----------
    /** Runs audio through an effect and returns the result, including its tail and with the effect's own delay taken out. */
    inline juce::AudioBuffer<float> processOffline (const juce::AudioBuffer<float>& in, double sr, juce::AudioProcessor& fx, double tailSeconds = 2.0)
    {
        const int n = in.getNumSamples(), tail = (int) (tailSeconds * sr), total = n + tail;
        fx.setPlayConfigDetails (2, 2, sr, 512); fx.prepareToPlay (sr, 512);
        if (fx.getName() == "Space Designer")                    // its impulse response loads on another thread: let it arrive before the audio starts
        {
            juce::AudioBuffer<float> warm (2, 512); juce::MidiBuffer wm; warm.clear(); fx.processBlock (warm, wm);
            juce::Thread::sleep (900);
        }
        const int lat = fx.getLatencySamples();
        juce::AudioBuffer<float> out (2, total); out.clear();
        juce::AudioBuffer<float> blk (2, 512); juce::MidiBuffer mb;
        const int run = total + lat;
        for (int pos = 0; pos < run; pos += 512)
        {
            const int len = juce::jmin (512, run - pos); blk.clear();
            for (int c = 0; c < 2; ++c) { const int sc = juce::jmin (c, in.getNumChannels() - 1); for (int i = 0; i < len; ++i) if (pos + i < n) blk.setSample (c, i, in.getSample (sc, pos + i)); }
            juce::AudioBuffer<float> part (blk.getArrayOfWritePointers(), 2, 0, len);
            fx.processBlock (part, mb);
            for (int c = 0; c < 2; ++c) for (int i = 0; i < len; ++i) { const int o = pos + i - lat; if (o >= 0 && o < total) out.setSample (c, o, blk.getSample (c, i)); }
        }
        fx.releaseResources();
        return out;
    }
    /** Processes an audio region with an effect and puts the result in the region (a little longer, for the effect's tail). */
    inline bool applyEffectToRegion (AppState& app, int regionId, juce::AudioProcessor& fx, juce::String& error)
    {
        auto* r = app.song.region (regionId);
        if (r == nullptr || ! r->isAudio()) { error = "Select an audio region."; return false; }
        std::unique_ptr<juce::AudioFormatReader> rd (app.engine.audioFormats.createReaderFor (juce::File (r->file))); if (rd == nullptr) { error = "The audio could not be read."; return false; }
        const auto start = (juce::int64) (r->offset * rd->sampleRate);
        const int frames = (int) juce::jmin<juce::int64> (rd->lengthInSamples - start, (juce::int64) ((r->srcDur > 0 ? r->srcDur : r->durSec) * rd->sampleRate));
        if (frames < 64) { error = "The audio is too short."; return false; }
        juce::AudioBuffer<float> in ((int) juce::jmax (1u, rd->numChannels), frames); rd->read (&in, 0, frames, start, true, true);
        const double sr = rd->sampleRate;
        auto out = processOffline (in, sr, fx);
        const auto dir = app.projectFile.existsAsFile() ? app.projectFile.getSiblingFile (app.projectFile.getFileNameWithoutExtension() + " Audio") : Engine::dataDir().getChildFile ("Bounced");
        dir.createDirectory();
        auto f = dir.getChildFile (juce::File::createLegalFileName (r->name + " (" + fx.getName() + ")") + ".wav"); f.deleteFile();
        std::unique_ptr<juce::OutputStream> os (f.createOutputStream()); juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (os != nullptr ? wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (24)) : nullptr);
        if (w == nullptr || ! w->writeFromAudioSampleBuffer (out, 0, out.getNumSamples())) { error = "The processed audio could not be written."; return false; }
        w.reset();
        const auto tm = app.song.map();
        app.begin();
        r->origFile = {}; r->file = f.getFullPathName(); r->offset = 0; r->srcDur = 0; r->durSec = (double) out.getNumSamples() / sr;
        r->rate = 1.0; r->pitch = 0.0; r->reverse = false; r->formant = false; r->flex = false; r->gain = 1.0f;
        r->length = juce::jmax (r->length, tm.beatAtSeconds (tm.secondsAtBeat (r->start) + r->durSec) - r->start);
        app.song.fit (r->start + r->length, 2);
        app.changed(); return true;
    }

    // ---------- Flex Time: quantizing audio ----------
    /** Moves the transients of an audio region toward the grid by setting Flex Time markers on them. grid is in beats (0.25 is a sixteenth), strength 0..1. The region follows the song tempo
        from then on. Returns the number of markers, or 0 if no transients were found. */
    inline int quantizeAudio (AppState& app, int regionId, double grid, double strength)
    {
        auto* r = app.song.region (regionId);
        if (r == nullptr || ! r->isAudio() || grid <= 0.0) return 0;
        double bpm = r->flex && r->srcBpm > 0 ? r->srcBpm : app.detectRegionTempo (regionId);
        if (bpm < 40.0 || bpm > 240.0) bpm = app.song.tempo;
        std::unique_ptr<juce::AudioFormatReader> rd (app.engine.audioFormats.createReaderFor (juce::File (r->file))); if (rd == nullptr) return 0;
        const auto start = (juce::int64) (r->offset * rd->sampleRate);
        const int frames = (int) juce::jmin<juce::int64> (rd->lengthInSamples - start, (juce::int64) ((r->srcDur > 0 ? r->srcDur : r->durSec) * rd->sampleRate));
        if (frames < 4096) return 0;
        juce::AudioBuffer<float> b ((int) juce::jmax (1u, rd->numChannels), frames); rd->read (&b, 0, frames, start, true, true);
        const auto hits = findDrumHits (b, rd->sampleRate);
        if (hits.empty()) return 0;
        std::vector<WarpPt> w; double lastBeat = -1.0, lastSrc = -1.0;
        // the first transient defines where the grid starts: the recording is lined up as a whole to the nearest grid position of it
        for (auto& h : hits)
        {
            const double beat = h.sec * bpm / 60.0, target = std::round (beat / grid) * grid, nb = beat + (target - beat) * juce::jlimit (0.0, 1.0, strength);
            if (nb <= lastBeat + 0.02 || h.sec <= lastSrc + 0.02) continue;
            w.push_back ({ h.sec, nb }); lastBeat = nb; lastSrc = h.sec;
        }
        if (w.empty()) return 0;
        app.begin();
        if (r->srcDur <= 0) r->srcDur = r->durSec;
        r->flex = true; r->srcBpm = bpm; r->rate = 1.0; r->warps = w;
        r->length = juce::jmax (0.0625, r->srcDur * bpm / 60.0);
        app.changed();
        return (int) w.size();
    }
}
