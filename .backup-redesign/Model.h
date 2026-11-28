#pragma once
#include <juce_core/juce_core.h>
#include "TempoMap.h"
#include <vector>

// Positions and lengths are in quarter-note beats. Time signature is 4/4 for now.

/** Media paths are stored relative to the project file when the media sits inside the project folder, so a project can be moved. */
namespace Paths
{
    inline juce::String store (const juce::String& absolute, const juce::File& base)
    {
        if (base == juce::File() || absolute.isEmpty() || ! juce::File::isAbsolutePath (absolute)) return absolute;
        juce::File f (absolute);
        return f.isAChildOf (base) ? f.getRelativePathFrom (base) : absolute;
    }
    inline juce::String resolve (const juce::String& stored, const juce::File& base)
    {
        if (stored.isEmpty() || base == juce::File() || juce::File::isAbsolutePath (stored)) return stored;
        return base.getChildFile (stored).getFullPathName();
    }
}

struct Note
{
    int id = 0;
    int pitch = 60;
    double start = 0;      // relative to the region start
    double length = 1;
    int velocity = 100;
};

/** A MIDI event that is not a note: a controller, the pitch wheel, aftertouch or a program change. Beats are relative to the region start. */
struct CtrlEvent
{
    enum Type { CC = 0, PitchBend = 1, ChannelPressure = 2, PolyPressure = 3, Program = 4 };
    int type = CC;
    int number = 0;         // controller number, or the note for poly pressure
    double beat = 0;
    int value = 0;          // 0..127, or 0..16383 for the pitch wheel (8192 = centre)
};

struct Region
{
    int id = 0;
    juce::String name;
    double start = 0;
    double length = 4;
    std::vector<Note> notes;
    std::vector<CtrlEvent> ctrl;     // controllers, pitch bend, aftertouch (MIDI regions)
    juce::String file;      // audio regions: path of the audio file
    double offset = 0;      // audio regions: seconds into the file where the region starts
    double fadeIn = 0, fadeOut = 0;   // audio regions: fade lengths in beats
    // playback settings that leave the notes / audio untouched
    bool mute = false, loop = false;
    int transpose = 0;      // semitones (MIDI)
    int velocity = 0;       // added to every note's velocity (MIDI)
    double quantize = 0;    // grid in beats, 0 = off (MIDI)
    float gain = 1.0f;      // audio regions
    // auto-player regions: the notes are written by the player from the chord track
    int player = 0;         // 0 = none, 1 = keyboard, 2 = bass, 3 = drums
    int style = 0;
    float intensity = 0.5f;
    int leftHand = 0, rightHand = 0;   // voicing choices
    float swing = 0;        // 0..1
    float noteLength = 1.0f;
    double durSec = 0;      // audio regions: how long the audio plays, in seconds (the length in beats follows from the tempo map)
    double srcDur = 0;      // audio regions: how much of the file is used, in seconds (0 = durSec, i.e. not stretched)
    double rate = 1.0;      // audio regions: playback speed without changing pitch (1 = original)
    double pitch = 0.0;     // audio regions: semitones, without changing speed
    bool formant = false;   // audio regions: keep the voice character when the pitch moves
    bool flex = false;      // audio regions: follow the project tempo (time-stretch so the audio stays on the grid)
    double srcBpm = 0;      // audio regions: the tempo the audio was made at (needed for flex)
    bool reverse = false;   // audio regions: play backwards
    // takes: regions that belong together because they were recorded over the same range (loop recording)
    int takeGroup = 0;      // 0 = not part of a take group
    bool isTake = false;    // a recorded take (kept for comping, not played itself); the pieces that do play are normal regions of the same group
    int takeIndex = 0;      // 1, 2, 3 ... in recording order
    bool processed() const { return isAudio() && (reverse || flex || std::abs (rate - 1.0) > 1.0e-6 || std::abs (pitch) > 1.0e-6); }
    bool isAudio() const { return file.isNotEmpty(); }
};

struct AutoPoint
{
    double beat = 0;
    float value = 0;        // volume: fader position 0..1; pan: -1..1
};

struct Chord
{
    double beat = 0;
    int root = 0;           // 0 = C ... 11 = B
    int quality = 0;        // index into Chords::qualities
};

/** Automation of one plug-in parameter. */
struct ParamAuto
{
    int slot = -1;          // -1 = the instrument, otherwise the effect slot
    int index = 0;          // parameter index in the plug-in
    juce::String name;
    std::vector<AutoPoint> pts;   // values 0..1
};

struct SendAuto { int bus = 0; std::vector<AutoPoint> pts; };   // level automation of one send (fader positions 0..1)

struct Send
{
    int bus = 0;            // id of the bus track
    float level = 0.5f;
    bool pre = false;       // true: taken before the channel fader and mute (a cue or headphone mix)
};

struct PluginSlot
{
    juce::String name;
    juce::String descXml;   // juce::PluginDescription as XML
    juce::String state;     // base64 plug-in state
    bool bypass = false;
    int sidechain = 0;      // id of the track whose signal drives this effect's side-chain input (0 = none)
};

struct Track
{
    enum Kind { Instrument = 0, Audio = 1, Bus = 2 };
    int id = 0;
    int kind = Instrument;
    juce::String name;
    int colour = 0;
    float volume = 0.7f;    // linear gain 0..1.4
    float pan = 0;          // -1..1
    bool mute = false, solo = false;
    bool soloSafe = false;  // stays audible while other tracks are soloed
    bool isVca = false;     // a bus used only as a master fader (and mute) for the tracks assigned to it
    int vca = 0;            // id of the VCA track that scales this track's level (0 = none)
    int group = 0;          // tracks of one group move together (volume, mute, solo, record arm); 0 = none
    juce::String soundBank;         // SoundFont (.sf2) or DLS bank loaded into the built-in sound module (macOS); empty = the system's default sounds
    int program = 0;        // General MIDI program for the built-in sound module
    bool drums = false;
    bool hasInstrument = false;   // false = built-in sound module
    PluginSlot instrument;
    std::vector<PluginSlot> fx;
    std::vector<Send> sends;
    std::vector<SendAuto> sendAuto;
    std::vector<AutoPoint> volAuto, panAuto;   // sorted by beat; empty = not automated
    std::vector<ParamAuto> paramAuto;
    int autoView = 0;       // lane shown in the tracks area: 0 volume, 1 pan, 2+ = paramAuto[autoView - 2]
    bool autoRead = true;   // false = automation is ignored (always equal to autoMode != 0)
    int autoMode = 1;       // 0 off, 1 read, 2 touch, 3 latch, 4 write
    int output = 0;         // 0 = main output, otherwise the id of a bus
    bool arm = false;       // record-enabled
    bool monitor = false;   // audio tracks: hear the input
    int input = -1;         // audio tracks: -1 = inputs 1+2 in stereo, otherwise one input channel
    int icon = 0;
    bool stereo = true;     // false = the channel is summed to mono before the pan control
    // MIDI effects on instrument tracks (applied to playback and to live playing)
    bool arpOn = false; int arpPattern = 0; double arpRate = 0.25; int arpOctaves = 1; float arpGate = 0.8f;      // pattern: 0 up, 1 down, 2 up-down, 3 random, 4 as played
    bool chordOn = false; int chordType = 0;                                                                        // plays a chord for every note
    int midiTranspose = 0;
    juce::String midiOutDevice;     // identifier of a MIDI output (hardware synth or another app); empty = none
    int midiOutChannel = 0;         // 0 = the track's own channel, otherwise 1..16
    std::vector<Region> regions;
};

struct Song
{
    double tempo = 104;
    int bars = 32;
    bool cycleOn = true;
    double cycleStart = 0, cycleEnd = 32;
    bool metronome = false;
    bool countIn = false;
    bool clockOn = false, mtcOn = false; juce::String clockDevice;   // send MIDI clock, start and stop to this output
    int scaleIdx = -1;                      // scale shown and used in the piano roll (index into Scales::list), -1 = off
    bool punchOn = false;                   // record only between punchIn and punchOut (beats)
    double punchIn = 0, punchOut = 0;
    double preRoll = 0, postRoll = 0;       // beats of playback before and after the punch range
    bool autoCrossfade = true;              // overlapping audio regions on a track crossfade
    int sigNum = 4, sigDen = 4;
    int key = 0;            // 0 = C ... 11 = B
    bool minor = false;
    std::vector<Chord> chords;      // the chord track, sorted by beat
    std::vector<PluginSlot> masterFx;   // effects on the main output
    float master = 0.8f;
    int nextId = 1;
    juce::String notes;                 // free text about the project
    static constexpr int kSchema = 2;   // file format version; v1 had only absolute media paths
    std::vector<Track> tracks;

    int newId() { return nextId++; }
    /** A rough size in memory, used to cap the undo history. */
    size_t approxBytes() const
    {
        size_t b = sizeof (Song);
        for (auto& t : tracks)
        {
            b += sizeof (Track) + t.fx.size() * 256 + (t.volAuto.size() + t.panAuto.size()) * sizeof (AutoPoint);
            for (auto& r : t.regions) b += sizeof (Region) + r.notes.size() * sizeof (Note) + r.ctrl.size() * sizeof (CtrlEvent) + (size_t) r.file.length();
            for (auto& f : t.fx) b += (size_t) f.state.length();
            b += (size_t) t.instrument.state.length();
        }
        return b;
    }
    bool baseRamp = false;                  // the first tempo moves in a line to the first change
    std::vector<TempoPoint> tempoPoints;    // tempo changes after beat 0 (tempo is the value at the start)
    std::vector<SigPoint> sigPoints;        // signature changes after bar 0 (sigNum/sigDen apply at the start)
    std::vector<Marker> markers;

    TempoMap map() const
    {
        auto pts = tempoPoints;
        if (baseRamp) pts.insert (pts.begin(), { 0.0, tempo, true });
        return TempoMap (tempo, pts, sigNum, sigDen, sigPoints);
    }
    /** Length of the first bar. Code that does not care about signature changes uses this; the map knows the rest. */
    double barBeats() const { return sigNum * 4.0 / juce::jmax (1, sigDen); }
    double lengthBeats() const { return sigPoints.empty() ? bars * barBeats() : map().barStart (bars); }
    /** Makes audio regions as long (in beats) as their audio is (in seconds) under the current tempo map. */
    void syncAudioLengths()
    {
        const auto m = map();
        for (auto& t : tracks)
            for (auto& r : t.regions)
            {
                if (! r.isAudio()) continue;
                if (r.flex && r.srcBpm > 0)                           // the grid decides: the region keeps its length in beats
                    r.durSec = juce::jmax (0.01, m.secondsAtBeat (r.start + r.length) - m.secondsAtBeat (r.start));
                else if (r.durSec <= 0) r.durSec = juce::jmax (0.01, m.secondsAtBeat (r.start + r.length) - m.secondsAtBeat (r.start));
                else
                {
                    if (r.srcDur > 0 && r.rate > 0.01) r.durSec = r.srcDur / r.rate;
                    r.length = juce::jmax (0.0625, m.beatAtSeconds (m.secondsAtBeat (r.start) + r.durSec) - r.start);
                }
            }
    }
    /** Makes the song long enough to hold something ending at this beat. */
    void fit (double endBeat, int spareBars = 8) { const int need = map().barAt (juce::jmax (0.0, endBeat)) + 1 + spareBars; if (need > bars) bars = need; }

    bool audible (const Track& t) const
    {
        if (t.mute) return false;
        if (t.vca != 0) for (auto& o : tracks) if (o.id == t.vca && o.mute) return false;
        for (auto& o : tracks) if (o.solo) return t.solo || t.soloSafe || t.kind == Track::Bus;   // buses stay open so returns are heard
        return true;
    }

    Track* track (int id)
    {
        for (auto& t : tracks) if (t.id == id) return &t;
        return nullptr;
    }

    Region* region (int id, Track** owner = nullptr)
    {
        for (auto& t : tracks)
            for (auto& r : t.regions)
                if (r.id == id) { if (owner) *owner = &t; return &r; }
        return nullptr;
    }

    // ---------- JSON ----------
    static juce::var slotToVar (const PluginSlot& s)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("name", s.name); o->setProperty ("desc", s.descXml); o->setProperty ("state", s.state); o->setProperty ("bypass", s.bypass); if (s.sidechain != 0) o->setProperty ("sc", s.sidechain);
        return o;
    }
    static PluginSlot slotFromVar (const juce::var& v)
    {
        return { v["name"].toString(), v["desc"].toString(), v["state"].toString(), (bool) v.getProperty ("bypass", false), (int) v.getProperty ("sc", 0) };
    }

    juce::var toVar (const juce::File& base = {}) const
    {
        auto* root = new juce::DynamicObject();
        root->setProperty ("format", "overdub-2"); root->setProperty ("schema", kSchema); root->setProperty ("notes", notes);
        root->setProperty ("tempo", tempo); root->setProperty ("bars", bars);
        root->setProperty ("cycleOn", cycleOn); root->setProperty ("cycleStart", cycleStart); root->setProperty ("cycleEnd", cycleEnd);
        root->setProperty ("metronome", metronome); root->setProperty ("master", master); root->setProperty ("nextId", nextId);
        {
            juce::Array<juce::var> tp, sp, mk;
            for (auto& t : tempoPoints) { juce::Array<juce::var> a; a.add (t.beat); a.add (t.bpm); a.add (t.ramp); tp.add (a); }
            for (auto& g : sigPoints) { juce::Array<juce::var> a; a.add (g.bar); a.add (g.num); a.add (g.den); sp.add (a); }
            for (auto& k : markers) { juce::Array<juce::var> a; a.add (k.id); a.add (k.beat); a.add (k.name); a.add (k.colour); mk.add (a); }
            root->setProperty ("baseRamp", baseRamp); root->setProperty ("tempoPoints", tp); root->setProperty ("sigPoints", sp); root->setProperty ("markers", mk);
        }
        root->setProperty ("countIn", countIn); root->setProperty ("scaleIdx", scaleIdx); root->setProperty ("clockOn", clockOn); root->setProperty ("mtcOn", mtcOn); root->setProperty ("clockDevice", clockDevice); root->setProperty ("punchOn", punchOn); root->setProperty ("punchIn", punchIn); root->setProperty ("punchOut", punchOut);
        root->setProperty ("preRoll", preRoll); root->setProperty ("postRoll", postRoll); root->setProperty ("autoCrossfade", autoCrossfade); root->setProperty ("sigNum", sigNum); root->setProperty ("sigDen", sigDen);
        root->setProperty ("key", key); root->setProperty ("minor", minor);
        {
            juce::Array<juce::var> cs;
            for (auto& c : chords) { juce::Array<juce::var> a; a.add (c.beat); a.add (c.root); a.add (c.quality); cs.add (a); }
            root->setProperty ("chords", cs);
            juce::Array<juce::var> mfx;
            for (auto& f : masterFx) mfx.add (slotToVar (f));
            root->setProperty ("masterFx", mfx);
        }
        juce::Array<juce::var> ts;
        for (auto& t : tracks)
        {
            auto* to = new juce::DynamicObject();
            to->setProperty ("id", t.id); to->setProperty ("kind", t.kind); to->setProperty ("name", t.name); to->setProperty ("colour", t.colour);
            to->setProperty ("volume", t.volume); to->setProperty ("pan", t.pan);
            to->setProperty ("mute", t.mute); to->setProperty ("solo", t.solo); if (t.soloSafe) to->setProperty ("soloSafe", true); if (t.group != 0) to->setProperty ("group", t.group); if (t.isVca) to->setProperty ("isVca", true); if (t.vca != 0) to->setProperty ("vca", t.vca);
            to->setProperty ("program", t.program); if (t.soundBank.isNotEmpty()) to->setProperty ("soundBank", t.soundBank); to->setProperty ("drums", t.drums);
            to->setProperty ("hasInstrument", t.hasInstrument);
            if (t.hasInstrument) to->setProperty ("instrument", slotToVar (t.instrument));
            juce::Array<juce::var> fx;
            for (auto& f : t.fx) fx.add (slotToVar (f));
            to->setProperty ("fx", fx);
            juce::Array<juce::var> sends;
            for (auto& sd : t.sends) { juce::Array<juce::var> a; a.add (sd.bus); a.add (sd.level); if (sd.pre) a.add (true); sends.add (a); }
            to->setProperty ("sends", sends);
            if (! t.sendAuto.empty())
            {
                juce::Array<juce::var> sa;
                for (auto& s2 : t.sendAuto) { juce::Array<juce::var> a; a.add (s2.bus); juce::Array<juce::var> pts; for (auto& p : s2.pts) { juce::Array<juce::var> q; q.add (p.beat); q.add (p.value); pts.add (q); } a.add (pts); sa.add (a); }
                to->setProperty ("sendAuto", sa);
            }
            auto autoVar = [] (const std::vector<AutoPoint>& pts)
            {
                juce::Array<juce::var> out;
                for (auto& pt : pts) { juce::Array<juce::var> a; a.add (pt.beat); a.add (pt.value); out.add (a); }
                return out;
            };
            to->setProperty ("volAuto", autoVar (t.volAuto)); to->setProperty ("panAuto", autoVar (t.panAuto));
            juce::Array<juce::var> pas;
            for (auto& pa : t.paramAuto)
            {
                auto* po = new juce::DynamicObject();
                po->setProperty ("slot", pa.slot); po->setProperty ("index", pa.index); po->setProperty ("name", pa.name); po->setProperty ("pts", autoVar (pa.pts));
                pas.add (po);
            }
            to->setProperty ("paramAuto", pas);
            to->setProperty ("autoRead", t.autoRead); to->setProperty ("autoMode", t.autoMode); to->setProperty ("output", t.output); to->setProperty ("arm", t.arm);
            to->setProperty ("monitor", t.monitor);
            if (t.arpOn || t.chordOn || t.midiTranspose != 0 || t.arpRate != 0.25 || t.midiOutDevice.isNotEmpty())
            {
                auto* fo = new juce::DynamicObject();
                fo->setProperty ("arpOn", t.arpOn); fo->setProperty ("arpPattern", t.arpPattern); fo->setProperty ("arpRate", t.arpRate); fo->setProperty ("arpOctaves", t.arpOctaves);
                fo->setProperty ("arpGate", t.arpGate); fo->setProperty ("chordOn", t.chordOn); fo->setProperty ("chordType", t.chordType); fo->setProperty ("transpose", t.midiTranspose);
                fo->setProperty ("outDevice", t.midiOutDevice); fo->setProperty ("outChannel", t.midiOutChannel);
                to->setProperty ("midiFx", fo);
            } to->setProperty ("input", t.input); to->setProperty ("icon", t.icon); to->setProperty ("stereo", t.stereo);
            juce::Array<juce::var> rs;
            for (auto& r : t.regions)
            {
                auto* ro = new juce::DynamicObject();
                ro->setProperty ("id", r.id); ro->setProperty ("name", r.name);
                ro->setProperty ("start", r.start); ro->setProperty ("length", r.length);
                juce::Array<juce::var> ns;
                for (auto& n : r.notes)
                {
                    juce::Array<juce::var> a;
                    a.add (n.pitch); a.add (n.start); a.add (n.length); a.add (n.velocity);
                    ns.add (a);
                }
                ro->setProperty ("notes", ns);
                if (! r.ctrl.empty())
                {
                    juce::Array<juce::var> cs;
                    for (auto& c : r.ctrl) { juce::Array<juce::var> a; a.add (c.type); a.add (c.number); a.add (c.beat); a.add (c.value); cs.add (a); }
                    ro->setProperty ("ctrl", cs);
                }
                ro->setProperty ("mute", r.mute); ro->setProperty ("loop", r.loop); ro->setProperty ("transpose", r.transpose);
                ro->setProperty ("velocity", r.velocity); ro->setProperty ("quantize", r.quantize); ro->setProperty ("gain", r.gain);
                if (r.player != 0)
                {
                    ro->setProperty ("player", r.player); ro->setProperty ("style", r.style); ro->setProperty ("intensity", r.intensity);
                    ro->setProperty ("leftHand", r.leftHand); ro->setProperty ("rightHand", r.rightHand);
                    ro->setProperty ("swing", r.swing); ro->setProperty ("noteLength", r.noteLength);
                }
                if (r.isAudio())
                {
                    ro->setProperty ("file", Paths::store (r.file, base)); ro->setProperty ("offset", r.offset);
                    ro->setProperty ("fadeIn", r.fadeIn); ro->setProperty ("fadeOut", r.fadeOut); ro->setProperty ("durSec", r.durSec); ro->setProperty ("srcDur", r.srcDur); ro->setProperty ("rate", r.rate); ro->setProperty ("pitch", r.pitch);
                    ro->setProperty ("formant", r.formant); ro->setProperty ("reverse", r.reverse);
                    if (r.takeGroup != 0) { ro->setProperty ("takeGroup", r.takeGroup); ro->setProperty ("isTake", r.isTake); ro->setProperty ("takeIndex", r.takeIndex); } ro->setProperty ("flex", r.flex); ro->setProperty ("srcBpm", r.srcBpm);
                }
                rs.add (ro);
            }
            to->setProperty ("regions", rs);
            ts.add (to);
        }
        root->setProperty ("tracks", ts);
        return root;
    }

    static bool fromVar (const juce::var& v, Song& s, const juce::File& base = {})
    {
        if (! v.isObject() || ! v["tracks"].isArray()) return false;
        s = Song();
        s.notes = v["notes"].toString(); s.baseRamp = v.getProperty ("baseRamp", false);
        if (auto* a = v["tempoPoints"].getArray()) for (auto& x : *a) if (auto* q = x.getArray(); q != nullptr && q->size() >= 3) s.tempoPoints.push_back ({ (double) (*q)[0], (double) (*q)[1], (bool) (*q)[2] });
        if (auto* a = v["sigPoints"].getArray()) for (auto& x : *a) if (auto* q = x.getArray(); q != nullptr && q->size() >= 3) s.sigPoints.push_back ({ (int) (*q)[0], (int) (*q)[1], (int) (*q)[2] });
        if (auto* a = v["markers"].getArray()) for (auto& x : *a) if (auto* q = x.getArray(); q != nullptr && q->size() >= 4) s.markers.push_back ({ (int) (*q)[0], (double) (*q)[1], (*q)[2].toString(), (int) (*q)[3] });
        s.tempo = v.getProperty ("tempo", 120.0); s.bars = v.getProperty ("bars", 32);
        s.cycleOn = v.getProperty ("cycleOn", false); s.cycleStart = v.getProperty ("cycleStart", 0.0); s.cycleEnd = v.getProperty ("cycleEnd", 16.0);
        s.metronome = v.getProperty ("metronome", false); s.master = (float) (double) v.getProperty ("master", 0.8);
        s.countIn = v.getProperty ("countIn", false); s.scaleIdx = v.getProperty ("scaleIdx", -1); s.clockOn = v.getProperty ("clockOn", false); s.mtcOn = v.getProperty ("mtcOn", false); s.clockDevice = v.getProperty ("clockDevice", "").toString(); s.punchOn = v.getProperty ("punchOn", false); s.punchIn = v.getProperty ("punchIn", 0.0); s.punchOut = v.getProperty ("punchOut", 0.0);
        s.preRoll = v.getProperty ("preRoll", 0.0); s.postRoll = v.getProperty ("postRoll", 0.0); s.autoCrossfade = v.getProperty ("autoCrossfade", true); s.sigNum = juce::jlimit (1, 16, (int) v.getProperty ("sigNum", 4));
        s.sigDen = juce::jlimit (1, 16, (int) v.getProperty ("sigDen", 4));
        s.key = juce::jlimit (0, 11, (int) v.getProperty ("key", 0)); s.minor = v.getProperty ("minor", false);
        if (auto* cs = v["chords"].getArray())
            for (auto& cv : *cs)
                if (auto* a = cv.getArray(); a != nullptr && a->size() >= 3) s.chords.push_back ({ (double) (*a)[0], (int) (*a)[1], (int) (*a)[2] });
        if (auto* mfx = v["masterFx"].getArray()) for (auto& f : *mfx) s.masterFx.push_back (slotFromVar (f));
        s.tracks.clear();
        int maxId = 0;
        for (auto& tv : *v["tracks"].getArray())
        {
            Track t;
            t.id = tv.getProperty ("id", 0); t.kind = tv.getProperty ("kind", 0); t.name = tv["name"].toString(); t.colour = tv.getProperty ("colour", 0);
            t.volume = (float) (double) tv.getProperty ("volume", 0.7); t.pan = (float) (double) tv.getProperty ("pan", 0.0);
            t.mute = tv.getProperty ("mute", false); t.solo = tv.getProperty ("solo", false); t.soloSafe = tv.getProperty ("soloSafe", false); t.group = tv.getProperty ("group", 0); t.isVca = tv.getProperty ("isVca", false); t.vca = tv.getProperty ("vca", 0);
            t.program = tv.getProperty ("program", 0); t.soundBank = tv.getProperty ("soundBank", "").toString(); t.drums = tv.getProperty ("drums", false);
            t.hasInstrument = tv.getProperty ("hasInstrument", false);
            if (t.hasInstrument) t.instrument = slotFromVar (tv["instrument"]);
            if (auto* fx = tv["fx"].getArray()) for (auto& f : *fx) t.fx.push_back (slotFromVar (f));
            if (auto* sd = tv["sends"].getArray())
                for (auto& sv : *sd)
                    if (auto* a = sv.getArray(); a != nullptr && a->size() >= 2) t.sends.push_back ({ (int) (*a)[0], (float) (double) (*a)[1], a->size() >= 3 && (bool) (*a)[2] });
            if (auto* sa = tv["sendAuto"].getArray())
                for (auto& sv : *sa)
                    if (auto* a = sv.getArray(); a != nullptr && a->size() == 2)
                    {
                        SendAuto s2; s2.bus = (int) (*a)[0];
                        if (auto* pts = (*a)[1].getArray()) for (auto& pv : *pts) if (auto* q = pv.getArray(); q != nullptr && q->size() == 2) s2.pts.push_back ({ (double) (*q)[0], (float) (double) (*q)[1] });
                        t.sendAuto.push_back (std::move (s2));
                    }
            auto readAuto = [] (const juce::var& v, std::vector<AutoPoint>& pts)
            {
                if (auto* arr = v.getArray())
                    for (auto& pv : *arr)
                        if (auto* a = pv.getArray(); a != nullptr && a->size() >= 2) pts.push_back ({ (double) (*a)[0], (float) (double) (*a)[1] });
                std::sort (pts.begin(), pts.end(), [] (const AutoPoint& x, const AutoPoint& y) { return x.beat < y.beat; });
            };
            readAuto (tv["volAuto"], t.volAuto); readAuto (tv["panAuto"], t.panAuto);
            if (auto* pas = tv["paramAuto"].getArray())
                for (auto& pv : *pas)
                {
                    ParamAuto pa;
                    pa.slot = pv.getProperty ("slot", -1); pa.index = pv.getProperty ("index", 0); pa.name = pv["name"].toString();
                    readAuto (pv["pts"], pa.pts);
                    t.paramAuto.push_back (std::move (pa));
                }
            t.autoRead = tv.getProperty ("autoRead", true); t.autoMode = tv.getProperty ("autoMode", t.autoRead ? 1 : 0); t.autoRead = t.autoMode != 0; t.output = tv.getProperty ("output", 0); t.arm = tv.getProperty ("arm", false);
            if (auto fo = tv["midiFx"]; fo.isObject())
            {
                t.arpOn = fo.getProperty ("arpOn", false); t.arpPattern = fo.getProperty ("arpPattern", 0); t.arpRate = fo.getProperty ("arpRate", 0.25); t.arpOctaves = fo.getProperty ("arpOctaves", 1);
                t.arpGate = (float) (double) fo.getProperty ("arpGate", 0.8); t.chordOn = fo.getProperty ("chordOn", false); t.chordType = fo.getProperty ("chordType", 0); t.midiTranspose = fo.getProperty ("transpose", 0);
                t.midiOutDevice = fo.getProperty ("outDevice", "").toString(); t.midiOutChannel = fo.getProperty ("outChannel", 0);
            }
            t.monitor = tv.getProperty ("monitor", false); t.input = tv.getProperty ("input", -1); t.icon = tv.getProperty ("icon", 0); t.stereo = tv.getProperty ("stereo", true);
            if (auto* rs = tv["regions"].getArray())
                for (auto& rv : *rs)
                {
                    Region r;
                    r.id = rv.getProperty ("id", 0); r.name = rv["name"].toString();
                    r.start = rv.getProperty ("start", 0.0); r.length = rv.getProperty ("length", 4.0);
                    r.file = Paths::resolve (rv["file"].toString(), base); r.offset = rv.getProperty ("offset", 0.0);
                    r.fadeIn = rv.getProperty ("fadeIn", 0.0); r.fadeOut = rv.getProperty ("fadeOut", 0.0); r.durSec = rv.getProperty ("durSec", 0.0); r.srcDur = rv.getProperty ("srcDur", 0.0); r.rate = rv.getProperty ("rate", 1.0); r.pitch = rv.getProperty ("pitch", 0.0);
                    r.formant = rv.getProperty ("formant", false); r.reverse = rv.getProperty ("reverse", false);
                    r.takeGroup = rv.getProperty ("takeGroup", 0); r.isTake = rv.getProperty ("isTake", false); r.takeIndex = rv.getProperty ("takeIndex", 0); r.flex = rv.getProperty ("flex", false); r.srcBpm = rv.getProperty ("srcBpm", 0.0);
                    r.mute = rv.getProperty ("mute", false); r.loop = rv.getProperty ("loop", false); r.transpose = rv.getProperty ("transpose", 0);
                    r.velocity = rv.getProperty ("velocity", 0); r.quantize = rv.getProperty ("quantize", 0.0); r.gain = (float) (double) rv.getProperty ("gain", 1.0);
                    r.player = rv.getProperty ("player", 0); r.style = rv.getProperty ("style", 0); r.intensity = (float) (double) rv.getProperty ("intensity", 0.5);
                    r.leftHand = rv.getProperty ("leftHand", 0); r.rightHand = rv.getProperty ("rightHand", 0);
                    r.swing = (float) (double) rv.getProperty ("swing", 0.0); r.noteLength = (float) (double) rv.getProperty ("noteLength", 1.0);
                    if (auto* ns = rv["notes"].getArray())
                        for (auto& nv : *ns)
                            if (auto* a = nv.getArray(); a != nullptr && a->size() >= 4)
                                r.notes.push_back ({ 0, (int) (*a)[0], (double) (*a)[1], (double) (*a)[2], (int) (*a)[3] });
                    if (auto* cs = rv["ctrl"].getArray())
                        for (auto& cv : *cs)
                            if (auto* a = cv.getArray(); a != nullptr && a->size() >= 4) r.ctrl.push_back ({ (int) (*a)[0], (int) (*a)[1], (double) (*a)[2], (int) (*a)[3] });
                    maxId = juce::jmax (maxId, r.id);
                    t.regions.push_back (std::move (r));
                }
            maxId = juce::jmax (maxId, t.id);
            s.tracks.push_back (std::move (t));
        }
        for (auto& k : s.markers) maxId = juce::jmax (maxId, k.id);
        s.nextId = juce::jmax ((int) v.getProperty ("nextId", 1), maxId + 1);
        s.syncAudioLengths();
        for (auto& t : s.tracks) for (auto& r : t.regions) for (auto& n : r.notes) n.id = s.newId();
        return true;
    }

    // ---------- demo song ----------
    static Song demo()
    {
        Song s;
        auto addTrack = [&s] (const char* name, int colour, float vol, float pan, int program, bool drums) -> Track&
        {
            Track t; t.id = s.newId(); t.name = name; t.colour = colour; t.volume = vol; t.pan = pan; t.program = program; t.drums = drums;
            s.tracks.push_back (t);
            return s.tracks.back();
        };
        auto note = [&s] (Region& r, int p, double st, double len, int vel) { r.notes.push_back ({ s.newId(), p, st, len, vel }); };
        const int roots[8] = { 45, 41, 48, 43, 45, 41, 48, 43 };
        const int chords[4][3] = { { 57, 60, 64 }, { 57, 60, 65 }, { 55, 60, 64 }, { 55, 59, 62 } };

        s.tracks.reserve (8);
        {
            auto& t = addTrack ("Drums", 2, 0.8f, 0, 0, true);
            for (int half = 0; half < 2; ++half)
            {
                Region r; r.id = s.newId(); r.name = half ? "Chorus Beat" : "Verse Beat"; r.start = half * 16.0; r.length = 16;
                for (int b = 0; b < 4; ++b)
                {
                    const double o = b * 4.0;
                    for (double k : { 0.0, 1.5, 2.5 }) note (r, 36, o + k, 0.25, 118);
                    for (double k : { 1.0, 3.0 }) { note (r, 38, o + k, 0.25, 105); if (half) note (r, 39, o + k, 0.25, 70); }
                    for (int h = 0; h < 8; ++h)
                    {
                        const double k = h * 0.5;
                        if (h == 7 && b % 2 == 1) note (r, 46, o + k, 0.5, 70);
                        else note (r, 42, o + k, 0.25, h % 2 ? 55 : 85);
                    }
                }
                if (half) note (r, 49, 0, 1, 90);
                else { note (r, 48, 15, 0.25, 90); note (r, 48, 15.25, 0.25, 80); note (r, 45, 15.5, 0.25, 95); note (r, 45, 15.75, 0.25, 90); }
                t.regions.push_back (r);
            }
        }
        {
            auto& t = addTrack ("Bass", 0, 0.75f, 0, 33, false);
            Region r; r.id = s.newId(); r.name = "Bass"; r.start = 0; r.length = 32;
            const double pat[6][2] = { { 0, 0.5 }, { 0.75, 0.25 }, { 1.5, 0.5 }, { 2, 0.5 }, { 2.75, 0.25 }, { 3.5, 0.5 } };
            const int iv[6] = { 0, 0, 12, 0, 0, 7 };
            for (int b = 0; b < 8; ++b)
                for (int i = 0; i < 6; ++i)
                    note (r, roots[b] + iv[i] - 12, b * 4.0 + pat[i][0], pat[i][1], iv[i] == 0 ? 112 : 90);
            t.regions.push_back (r);
        }
        {
            auto& t = addTrack ("Keys", 1, 0.6f, -0.25f, 4, false);
            Region r; r.id = s.newId(); r.name = "Keys"; r.start = 0; r.length = 32;
            const double hits[3][2] = { { 0, 1.5 }, { 1.5, 0.5 }, { 2.5, 1.5 } };
            for (int b = 0; b < 8; ++b)
                for (auto& h : hits)
                    for (int p : chords[b % 4]) note (r, p, b * 4.0 + h[0], h[1], 82);
            t.regions.push_back (r);
        }
        {
            auto& t = addTrack ("Pad", 5, 0.45f, 0.2f, 89, false);
            Region r; r.id = s.newId(); r.name = "Pad"; r.start = 16; r.length = 16;
            for (int b = 0; b < 4; ++b) for (int p : chords[b]) note (r, p + 12, b * 4.0, 4, 70);
            t.regions.push_back (r);
        }
        {
            auto& t = addTrack ("Lead", 3, 0.5f, 0.15f, 80, false);
            Region r; r.id = s.newId(); r.name = "Hook"; r.start = 16; r.length = 16;
            const double mel[17][3] = { { 76, 0, 1 }, { 72, 1, 0.5 }, { 74, 1.5, 0.5 }, { 76, 2, 1.5 },
                                        { 77, 4, 1 }, { 76, 5, 0.5 }, { 72, 5.5, 0.5 }, { 69, 6, 2 },
                                        { 67, 8, 0.5 }, { 69, 8.5, 0.5 }, { 72, 9, 1 }, { 76, 10, 0.75 }, { 74, 10.75, 0.25 }, { 72, 11, 1 },
                                        { 71, 12, 1.5 }, { 74, 13.5, 0.5 }, { 79, 14, 2 } };
            for (auto& m : mel) note (r, (int) m[0], m[1], m[2], 100);
            t.regions.push_back (r);
        }
        return s;
    }
};

namespace GM
{
    inline const char* const families[16] = { "Piano", "Chromatic Percussion", "Organ", "Guitar", "Bass", "Strings", "Ensemble", "Brass",
                                              "Reed", "Pipe", "Synth Lead", "Synth Pad", "Synth Effects", "World", "Percussive", "Sound Effects" };
    inline const char* const names[128] = {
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
        "Guitar Fret Noise", "Breath Noise", "Seashore", "Bird Tweet", "Telephone Ring", "Helicopter", "Applause", "Gunshot" };
}
