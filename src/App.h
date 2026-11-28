#pragma once
#include "Engine.h"
#include "SwiftAlert.h"
#include "Foreign.h"
#include "Import.h"
#include "Interchange.h"
#include "ImportAbleton.h"
#include "ImportMore.h"
#include "ImportLogic.h"
#include "ImportOthers.h"
#include "Loudness.h"
#include "Assist.h"
#include "Transcribe.h"
#include "Separate.h"
#include "Players.h"
#include "Scales.h"
#include "ProjectTools.h"

class AppState;
namespace LogicOps { inline void applyRecordModes (AppState&, int, std::vector<int>, bool, int); }
enum class BottomPane { none, editor, mixer, audio, events, smart, score, session, flex };

/** What the "new project" chooser hands over. */
struct NewProjectOptions
{
    int templateIndex = 0;      // see AppState::templateNames()
    double tempo = 120;
    int sigNum = 4, sigDen = 4;
    int key = 0;
    bool minor = false;
};

/** Choices in the bounce dialog. */
struct ExportOptions
{
    int format = 0;             // 0 WAV, 1 AIFF, 2 FLAC
    int bits = 24;              // 16, 24 or 32 (float, WAV only)
    double rate = 0;            // 0 = the project's sample rate
    bool normalise = false;
    bool useTarget = false;     // set the integrated loudness to targetLufs (-14 streaming, -16 podcast, -23 EBU R128)
    double targetLufs = -14.0;
    double ceilingDb = -1.0;    // the true peak may not go above this: the gain is reduced if it would
    bool dither = true;         // TPDF dither when writing 16 or 24 bit
    double tail = 2.5;          // seconds added after the end for reverb and delay tails
    bool wholeSong = false;     // false = the cycle range when cycle is on
    bool stems = false;         // also write one file per track
    bool bwf = false;           // WAV only: write a Broadcast WAV (bext chunk) with description, date and the position of the first sample
    int onlyTrack = 0;          // nonzero: render just this track (and what it sends to), for bounce in place
    static const char* extension (int f) { return f == 1 ? "aif" : (f == 2 ? "flac" : (f == 3 ? "m4a" : (f == 4 ? "mp3" : "wav"))); }
    bool adm = false;           // WAV only: add a minimal stereo ADM description (axml + chna chunks)
    juce::String stemTemplate = "{project} - {track}";      // names of the stem files; {project}, {track} and {index} are replaced
    int aacKbps = 256;          // format 3: AAC in an .m4a file, encoded by the system (macOS)
};

/** Everything the UI edits: the song, the selection, undo history and transport control. */
class AppState : public juce::ChangeBroadcaster,
                 private juce::Timer,
                 private juce::MidiInputCallback
{
public:
    Engine engine;
    Song song;
    int selTrack = 0, selRegion = 0, editRegion = 0, selNote = 0;
    BottomPane bottom = BottomPane::editor;
    bool showLibrary = false, showInspector = true;
    // Navigate and Record menu options (Logic's "Play Button Options", "Stop Button Options", "Auto Set Locators" and the Record switches)
    int playMode = 0;                // 0 play from the playhead, 1 from the cycle start, 2 from the selected region, 3 from the last locate position
    int stopMode = 0;                // 0 stop, 1 stop and go to the left locator, 2 stop and go to the last locate position, 3..6 jump between a start and the project start when stopped
    bool autoLocators = false;       // keep the cycle on the selected region
    bool musicalGrid = false, quickPunch = true, autoInputMonitoring = true, lowLatencyMonitoring = false;
    bool showToolbar = true;
    bool automationQuickAccess = false, autoselectParam = false, groupsActive = true, preFaderMeters = false, showHiddenTracks = false;
    int quickHelpMode = 0;           // 0 in the Inspector, 1 in a floating window, 2 as bubbles at the pointer
    int recordButtonMode = 0;        // 0 record, 1 record / toggle, 2 record / repeat
    double lastLocateBeat = 0;       // where the playhead was last placed by hand (not by playback)
    bool showAutomation = false;
    bool showClipGain = false, showFlexTime = false;       // draw and edit the clip gain envelope / the Flex Time markers of the selected audio region       // draw and edit the clip gain envelope of the selected audio region
    bool stepView = false;        // drum regions: show the step sequencer instead of the piano roll
    bool showGlobal = false;       // markers, tempo and signature lanes under the ruler
    int sendsOnFaders = 0;    // Mixer "Sends on Faders": the id of the bus whose send level every fader shows and sets, 0 = off
    int snapMode = 0;         // 0 bar, 1 beat, 2 sixteenth, 3 off
    double grid = 0.25;       // piano roll grid in beats
    double lastNoteLength = 1.0;
    int lastVelocity = 100;
    std::vector<int> selNotes;       // notes selected in the piano roll (selNote is the one clicked last)
    bool focusEditor = false;        // true when the last click was in the piano roll, so edit keys act on notes
    int rollTool = 0;                // 0 pointer, 1 pencil
    bool musicalTyping = false;      // when on, letter keys play notes instead of running commands
    bool dirty = false;       // there are changes that have not been saved
    bool recording = false;
    bool openInputsForRecording = true;   // the self-test switches this off so no microphone prompt appears
    juce::File projectFile;
    juce::StringArray recentFiles;

    AppState()
    {
        loadSettings();
        song = demoSong(); groupSeen.clear();
        if (! song.tracks.empty())
        {
            selTrack = song.tracks.back().id;
            selRegion = editRegion = song.tracks.back().regions.empty() ? 0 : song.tracks.back().regions[0].id;
        }
        syncEngineTracks();
        pushToEngine();
        engine.deviceManager.addMidiInputDeviceCallback ({}, this);
        scanMidiDevices();
        engine.onPluginListChanged = [this] { sendChangeMessage(); };
        engine.onEffectsLoaded = [this] { pushToEngine(); };
        engine.onStretchReady = [this] { pushToEngine(); sendChangeMessage(); };
        engine.onBypassToggle = [this] (juce::AudioProcessor* p) { int t = 0, sl = 0; if (engine.locateEffect (p, t, sl)) toggleBypass (t, sl); };
        engine.sidechainSources = [this] { std::vector<std::pair<int, juce::String>> v; for (auto& t : song.tracks) v.push_back ({ t.id, t.name }); return v; };
        engine.sidechainOf = [this] (juce::AudioProcessor* p) { int t = 0, sl = 0; if (! engine.locateEffect (p, t, sl)) return 0; auto* fx = fxList (t); return fx != nullptr && sl < (int) fx->size() ? (*fx)[(size_t) sl].sidechain : 0; };
        engine.onSidechainPick = [this] (juce::AudioProcessor* p, int src) { int t = 0, sl = 0; if (engine.locateEffect (p, t, sl)) setSidechain (t, sl, src); };
        startTimerHz (30);
        CrashGuard::saveNow = [this] { if (dirty) writeAutosaveNow(); };
        engine.onPluginCrash = [this] (const juce::String& who, bool restarted)
        {
            lastCrashNotice = restarted ? who + " stopped working in its own process and was restarted with its last saved settings. The project kept playing."
                                        : who + " kept crashing in its own process and was switched off. The project kept playing.";
            announce (lastCrashNotice);
            OdAlert::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "A plug-in crashed", lastCrashNotice);
        };
    }

    ~AppState() override
    {
        stopTimer();
        engine.onEffectsLoaded = nullptr;
        engine.deviceManager.removeMidiInputDeviceCallback ({}, this);
    }

    static Song demoSong()
    {
        Song s = Song::demo();
        s.key = 9; s.minor = true;
        const int roots[4] = { 9, 5, 0, 7 }, quals[4] = { 1, 0, 0, 0 };
        for (int b = 0; b < 8; ++b) s.chords.push_back ({ b * 4.0, roots[b % 4], quals[b % 4] });
        return s;
    }

    // ---------- editing ----------
    void begin()
    {
        undoStack.push_back (song); undoSizes.push_back (song.approxBytes());
        redoStack.clear();
        size_t total = 0;
        for (auto b : undoSizes) total += b;
        // keep at most 200 steps and about 256 MB of history
        while (undoStack.size() > 1 && (undoStack.size() > 200 || total > (size_t) 256 * 1024 * 1024))
        {
            total -= undoSizes.front();
            undoStack.erase (undoStack.begin()); undoSizes.erase (undoSizes.begin());
        }
    }
    void changed() { dirty = true; linkGroups(); song.syncAudioLengths(); Players::regenerateAll (song); pushToEngine(); sendChangeMessage(); }

    // ---------- groups: tracks of one group share volume (keeping their balance), mute, solo and record arm ----------
    struct GroupState { float vol; bool mute, solo, arm; };
    std::map<int, GroupState> groupSeen;
    bool linkingGroups = false;
    void linkGroups()
    {
        if (linkingGroups || ! groupsActive) return;
        linkingGroups = true;
        for (auto& t : song.tracks)
        {
            auto it = groupSeen.find (t.id);
            if (t.group == 0 || it == groupSeen.end()) continue;
            const auto o = it->second;
            if (t.mute == o.mute && t.solo == o.solo && t.arm == o.arm && std::abs (t.volume - o.vol) < 1.0e-6f) continue;
            for (auto& u : song.tracks)
            {
                if (u.id == t.id || u.group != t.group) continue;
                if (t.mute != o.mute && (bool) song.pget ("grpMute", true)) u.mute = t.mute;
                if (t.solo != o.solo && (bool) song.pget ("grpSolo", true)) u.solo = t.solo;
                if (t.arm != o.arm && u.kind == t.kind && (bool) song.pget ("grpArm", true)) u.arm = t.arm;
                if (std::abs (t.volume - o.vol) >= 1.0e-6f && (bool) song.pget ("grpVolume", true)) u.volume = juce::jlimit (0.0f, 1.4f, o.vol > 1.0e-4f ? u.volume * t.volume / o.vol : t.volume);
            }
            break;
        }
        groupSeen.clear();
        for (auto& t : song.tracks) groupSeen[t.id] = { t.volume, t.mute, t.solo, t.arm };
        linkingGroups = false;
    }
    void setGroup (int trackId, int group)
    {
        if (auto* t = song.track (trackId)) { begin(); t->group = group; changed(); }
    }
    int newGroupId() const { int g = 0; for (auto& t : song.tracks) g = juce::jmax (g, t.group); return g + 1; }
    /** A bus can be turned into a VCA: its fader scales every track assigned to it, without any audio passing through it. */
    void setVca (int busId, bool on)
    {
        if (auto* t = song.track (busId); t != nullptr && t->kind == Track::Bus)
        {
            begin(); t->isVca = on;
            if (! on) for (auto& o : song.tracks) if (o.vca == busId) o.vca = 0;
            changed();
        }
    }
    void assignVca (int trackId, int vcaId)
    {
        auto* t = song.track (trackId); auto* v = song.track (vcaId);
        if (t == nullptr || t->kind == Track::Bus || (vcaId != 0 && (v == nullptr || ! v->isVca))) return;
        begin(); t->vca = vcaId; changed();
    }
    void setSoloSafe (int trackId, bool on) { if (auto* t = song.track (trackId)) { begin(); t->soloSafe = on; changed(); } }
    void setSendPre (int trackId, int busId, bool pre)
    {
        if (auto* t = song.track (trackId)) for (auto& s : t->sends) if (s.bus == busId) { begin(); s.pre = pre; changed(); return; }
    }
    /** Chooses which track drives the side-chain input of an effect (0 = none). Returns false if the effect has none. */
    bool setSidechain (int trackId, int index, int source)
    {
        auto* fx = fxList (trackId);
        if (fx == nullptr || index < 0 || index >= (int) fx->size()) return false;
        if (source != 0 && ! engine.supportsSidechain (trackId, index)) return false;
        begin(); (*fx)[(size_t) index].sidechain = source; changed();
        return true;
    }
    void refresh() { sendChangeMessage(); }
    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }

    void undo()
    {
        if (undoStack.empty()) return;
        redoStack.push_back (song); groupSeen.clear(); song = undoStack.back(); undoStack.pop_back(); undoSizes.pop_back();
        afterRestore();
    }
    void redo()
    {
        if (redoStack.empty()) return;
        undoStack.push_back (song); undoSizes.push_back (song.approxBytes()); groupSeen.clear(); song = redoStack.back(); redoStack.pop_back();
        afterRestore();
    }

    Track* selectedTrack() { return song.track (selTrack); }
    Region* selectedRegion() { return song.region (selRegion); }

    double snapBeats() const { return snapMode == 0 ? song.barBeats() : (snapMode == 1 ? 1.0 : (snapMode == 2 ? 0.25 : 0.0)); }
    double snapTo (double beat) const
    {
        if (snapMode == 0)                                     // to the nearest bar line, whatever the signatures are
        {
            const auto m = song.map();
            const int bar = m.barAt (beat);
            const double a = m.barStart (bar), b = m.barStart (bar + 1);
            return beat - a < b - beat ? a : b;
        }
        const double s = snapBeats();
        return s > 0 ? std::round (beat / s) * s : beat;
    }
    double barFloor (double beat) const { return song.map().barFloorBeat (beat); }

    void selectTrack (int id)
    {
        selTrack = id;
        Track* owner = nullptr;
        if (song.region (selRegion, &owner) == nullptr || owner->id != id) selRegion = 0;
        refresh();
    }

    void selectRegion (int id)
    {
        Track* owner = nullptr;
        if (auto* r = song.region (id, &owner))
        {
            if (editRegion != id) clearNoteSelection();
            selRegion = id; editRegion = r->isAudio() ? 0 : id; selTrack = owner->id; focusEditor = false;
            if (autoLocators) { song.cycleStart = r->start; song.cycleEnd = r->start + r->length; song.cycleOn = true; }
        }
        refresh();
    }

    // ---------- tracks ----------
    int countKind (int kind) const { int n = 0; for (auto& t : song.tracks) n += t.kind == kind; return n; }

    Track makeTrack (int kind, bool drums, const juce::String& name = {})
    {
        Track t;
        t.id = song.newId(); t.kind = kind; t.drums = drums;
        t.name = name.isNotEmpty() ? name : kind == Track::Bus ? "Bus " + juce::String (countKind (kind) + 1)
               : kind == Track::Audio ? "Audio " + juce::String (countKind (kind) + 1)
               : drums ? juce::String ("Drums") : "Inst " + juce::String (countKind (kind) + 1);
        t.colour = kind == Track::Bus ? 6 : (int) song.tracks.size() % 8;
        if (kind == Track::Bus) t.volume = 1.0f;
        return t;
    }

    int addTrack (bool drums)
    {
        begin();
        auto t = makeTrack (Track::Instrument, drums);
        const int id = t.id;
        song.tracks.push_back (t);
        selTrack = id; selRegion = 0;
        syncEngineTracks();
        changed();
        return id;
    }

    /** Adds an audio track or a bus. */
    int addTrackOfKind (int kind, const juce::String& name = {})
    {
        begin();
        auto t = makeTrack (kind, false, name);
        const int id = t.id;
        song.tracks.push_back (t);
        selTrack = id; selRegion = 0;
        syncEngineTracks();
        changed();
        return id;
    }

    /** Adds a track that plays by itself from the chord track. */
    int addPlayerTrack (int playerKind, int style = 0)
    {
        begin();
        const double bar = song.barBeats();
        auto t = makeTrack (Track::Instrument, playerKind == Players::Drums, Players::kindName (playerKind));
        t.program = playerKind == Players::Bass ? 33 : (playerKind == Players::Keyboard ? (style == 0 ? 89 : 4) : 0);
        Region r;
        r.id = song.newId(); r.player = playerKind; r.style = style; r.start = barFloor (juce::jmax (0.0, position())); r.length = bar * 8;
        r.name = juce::String (Players::kindName (playerKind)) + " - " + Players::styles (playerKind)[style];
        t.regions.push_back (r);
        const int id = t.id, rid = r.id;
        song.tracks.push_back (t);
        if (song.chords.empty()) Chords::apply (song, 0, 0.0, juce::jmax (r.start + r.length, bar * 8), false);
        song.fit (r.start + r.length);
        selTrack = id; selRegion = rid; editRegion = rid; bottom = BottomPane::editor;
        syncEngineTracks();
        changed();
        return id;
    }

    void deleteTrack (int id)
    {
        begin();
        for (auto& t : song.tracks)
        {
            t.sends.erase (std::remove_if (t.sends.begin(), t.sends.end(), [id] (const Send& x) { return x.bus == id; }), t.sends.end());
            if (t.output == id) t.output = 0;
            if (t.parent == id) { const auto* st = song.track (id); t.parent = st != nullptr ? st->parent : 0; }
        }
        song.tracks.erase (std::remove_if (song.tracks.begin(), song.tracks.end(), [id] (const Track& t) { return t.id == id; }), song.tracks.end());
        afterRestore();
    }

    void duplicateTrack (int id)
    {
        if (song.track (id) == nullptr) return;
        captureStates();
        begin();
        Track t = *song.track (id);
        t.id = song.newId(); t.name = t.name + " copy";
        for (auto& r : t.regions) { r.id = song.newId(); for (auto& n : r.notes) if (n.id != 0) n.id = song.newId(); }
        const int nid = t.id;
        auto it = std::find_if (song.tracks.begin(), song.tracks.end(), [id] (const Track& x) { return x.id == id; });
        song.tracks.insert (it + 1, t);
        selTrack = nid; selRegion = 0;
        syncEngineTracks();
        changed();
    }

    void moveTrack (int id, int newIndex)
    {
        auto it = std::find_if (song.tracks.begin(), song.tracks.end(), [id] (const Track& x) { return x.id == id; });
        if (it == song.tracks.end()) return;
        const int from = (int) (it - song.tracks.begin());
        newIndex = juce::jlimit (0, (int) song.tracks.size() - 1, newIndex);
        if (from == newIndex) return;
        begin();
        Track t = *it;
        song.tracks.erase (it);
        song.tracks.insert (song.tracks.begin() + newIndex, t);
        changed();
    }

    // ---------- regions ----------
    /** Where a looped region stops repeating: the next region on its track, or the end of the song. */
    double loopEnd (const Track& t, const Region& r) const
    {
        double end = song.lengthBeats();
        for (auto& o : t.regions) if (o.id != r.id && o.start >= r.start + r.length - 1.0e-6) end = juce::jmin (end, o.start);
        return juce::jmax (end, r.start + r.length);
    }

    void createRegion (int trackId, double start)
    {
        if (auto* t = song.track (trackId); t != nullptr && t->kind == Track::Instrument)
        {
            begin();
            Region r; r.id = song.newId(); r.name = t->name; r.start = start; r.length = song.barBeats();
            t->regions.push_back (r);
            selTrack = trackId; selRegion = editRegion = r.id; selNote = 0;
            if (bottom != BottomPane::editor) bottom = BottomPane::editor;
            changed();
        }
    }

    // ---------- notes (piano roll) ----------
    bool noteSelected (int id) const { return std::find (selNotes.begin(), selNotes.end(), id) != selNotes.end(); }
    void selectNote (int id, bool add)
    {
        if (! add) selNotes.clear();
        if (id != 0)
        {
            auto it = std::find (selNotes.begin(), selNotes.end(), id);
            if (it == selNotes.end()) selNotes.push_back (id); else if (add) selNotes.erase (it);
        }
        selNote = selNotes.empty() ? 0 : (noteSelected (id) ? id : selNotes.back());
    }
    void clearNoteSelection() { selNotes.clear(); selNote = 0; }
    Region* notesRegion() { auto* r = song.region (editRegion); return r != nullptr && ! r->isAudio() && r->player == 0 ? r : nullptr; }

    /** Runs fn on every selected note, or on every note when nothing is selected and `allIfNone` is set. */
    template <typename Fn> bool forNotes (bool allIfNone, Fn fn)
    {
        auto* r = notesRegion();
        if (r == nullptr || (selNotes.empty() && ! allIfNone) || r->notes.empty()) return false;
        begin();
        for (auto& n : r->notes) if (selNotes.empty() || noteSelected (n.id)) fn (n, *r);
        changed();
        return true;
    }
    void selectAllNotes() { if (auto* r = notesRegion()) { selNotes.clear(); for (auto& n : r->notes) selNotes.push_back (n.id); selNote = selNotes.empty() ? 0 : selNotes.back(); refresh(); } }
    void nudgeNotes (double beats, int semitones)
    {
        forNotes (false, [=] (Note& n, Region& r) { n.start = juce::jlimit (0.0, juce::jmax (0.0, r.length - 0.01), n.start + beats); n.pitch = juce::jlimit (0, 127, n.pitch + semitones); });
    }
    int quantStrength = 100, quantSwing = 50;               // the Time Quantize settings of the piano roll's left panel
    void quantizeNotes (double strength = 1.0, int swing = 50)
    {
        const double gr = grid;
        forNotes (true, [=] (Note& n, Region&)
        {
            const double k = std::round (n.start / gr);
            double target = k * gr;
            if (swing != 50 && std::fmod (std::abs (k), 2.0) > 0.5) target += (swing - 50) / 50.0 * gr;          // swing delays every second grid position
            n.start += (target - n.start) * strength;
        });
    }
    /** Moves the selected notes (or all of them) to the closest pitch of a scale. */
    void quantizeToScale (int root, int scale)
    {
        forNotes (true, [=] (Note& n, Region&) { n.pitch = juce::jlimit (0, 127, Scales::nearest (scale, root, n.pitch)); });
    }
    void legatoNotes()
    {
        auto* r = notesRegion();
        if (r == nullptr) return;
        begin();
        for (auto& n : r->notes)
        {
            if (! selNotes.empty() && ! noteSelected (n.id)) continue;
            double next = r->length;
            for (auto& o : r->notes) if (o.start > n.start + 1.0e-6) next = juce::jmin (next, o.start);
            n.length = juce::jmax (0.03, next - n.start);
        }
        changed();
    }
    void humanizeNotes()
    {
        juce::Random rnd;
        forNotes (true, [&rnd] (Note& n, Region& r)
        {
            n.start = juce::jlimit (0.0, juce::jmax (0.0, r.length - 0.01), n.start + (rnd.nextDouble() - 0.5) * 0.06);
            n.velocity = juce::jlimit (1, 127, n.velocity + rnd.nextInt (17) - 8);
        });
    }
    void scaleNoteLengths (double factor) { forNotes (true, [=] (Note& n, Region&) { n.start *= factor; n.length = juce::jmax (0.03, n.length * factor); }); }
    void setNoteVelocities (int v) { forNotes (true, [=] (Note& n, Region&) { n.velocity = juce::jlimit (1, 127, v); }); }
    void deleteNotes()
    {
        auto* r = notesRegion();
        if (r == nullptr || selNotes.empty()) return;
        begin();
        r->notes.erase (std::remove_if (r->notes.begin(), r->notes.end(), [this] (const Note& n) { return noteSelected (n.id); }), r->notes.end());
        clearNoteSelection();
        changed();
    }
    void copyNotes()
    {
        noteClipboard.clear();
        if (auto* r = notesRegion()) for (auto& n : r->notes) if (noteSelected (n.id)) noteClipboard.push_back (n);
        double first = 1.0e9;
        for (auto& n : noteClipboard) first = juce::jmin (first, n.start);
        for (auto& n : noteClipboard) n.start -= first;
    }
    void pasteNotes()
    {
        auto* r = notesRegion();
        if (r == nullptr || noteClipboard.empty()) return;
        begin();
        const double at = juce::jmax (0.0, std::round ((position() - r->start) / grid) * grid);
        selNotes.clear();
        for (auto n : noteClipboard)
        {
            n.id = song.newId(); n.start += at;
            if (n.start + n.length > r->length) r->length = std::ceil ((n.start + n.length) / song.barBeats()) * song.barBeats();
            r->notes.push_back (n); selNotes.push_back (n.id);
        }
        selNote = selNotes.back();
        song.fit (r->start + r->length, 2);
        changed();
    }
    void deleteDuplicateNotes()
    {
        auto* r = notesRegion();
        if (r == nullptr) return;
        begin();
        std::vector<Note> keep;
        for (auto& n : r->notes)
        {
            bool dup = false;
            for (auto& k : keep) if (k.pitch == n.pitch && std::abs (k.start - n.start) < 0.01) dup = true;
            if (! dup) keep.push_back (n);
        }
        r->notes = keep; clearNoteSelection();
        changed();
    }
    /** Glues the selected region to the one after it on the same track (MIDI regions). */
    void joinRegions()
    {
        Track* owner = nullptr;
        auto* r = song.region (selRegion, &owner);
        if (r == nullptr || r->isAudio() || r->player != 0) return;
        Region* next = nullptr;
        for (auto& o : owner->regions) if (o.id != r->id && ! o.isAudio() && o.player == 0 && o.start >= r->start && (next == nullptr || o.start < next->start)) next = &o;
        if (next == nullptr) return;
        begin();
        const double shift = next->start - r->start;
        for (auto n : next->notes) { n.start += shift; r->notes.push_back (n); }
        r->length = juce::jmax (r->length, shift + next->length);
        const int gone = next->id;
        owner->regions.erase (std::remove_if (owner->regions.begin(), owner->regions.end(), [gone] (const Region& x) { return x.id == gone; }), owner->regions.end());
        changed();
    }

    void deleteSelection()
    {
        Track* owner = nullptr;
        if (bottom == BottomPane::editor && focusEditor && ! selNotes.empty()) { deleteNotes(); return; }
        if (auto* r = song.region (selRegion, &owner))
        {
            begin();
            const int id = r->id;
            const double gapStart = r->start, gapLen = r->length;
            owner->regions.erase (std::remove_if (owner->regions.begin(), owner->regions.end(), [id] (const Region& x) { return x.id == id; }), owner->regions.end());
            if (rippleMode) for (auto& o : owner->regions) if (o.start >= gapStart + gapLen - 1.0e-6) o.start = juce::jmax (0.0, o.start - gapLen);
            if (editRegion == id) editRegion = 0;
            selRegion = 0;
            changed();
        }
    }

    void repeatRegion()
    {
        Track* owner = nullptr;
        if (auto* r = song.region (selRegion, &owner))
        {
            begin();
            Region c = *r;
            c.id = song.newId(); c.start = r->start + r->length;
            for (auto& n : c.notes) if (n.id != 0) n.id = song.newId();
            song.fit (c.start + c.length);
            const bool audio = c.isAudio();
            owner->regions.push_back (c);
            selRegion = c.id; editRegion = audio ? 0 : c.id;
            changed();
        }
    }

    void copyRegion()
    {
        Track* owner = nullptr;
        if (auto* r = song.region (selRegion, &owner)) { clipboard = *r; clipboardKind = owner->kind; hasClipboard = true; }
    }

    void pasteRegion()
    {
        if (! hasClipboard) return;
        auto* t = selectedTrack();
        if (t == nullptr || t->kind != clipboardKind)
        {
            t = nullptr;
            for (auto& o : song.tracks) if (o.kind == clipboardKind) { t = &o; break; }
        }
        if (t == nullptr) return;
        begin();
        Region c = clipboard;
        c.id = song.newId(); c.start = snapTo (juce::jmax (0.0, position()));
        for (auto& n : c.notes) if (n.id != 0) n.id = song.newId();
        song.fit (c.start + c.length);
        const bool audio = c.isAudio();
        t->regions.push_back (c);
        selTrack = t->id; selRegion = c.id; editRegion = audio ? 0 : c.id;
        changed();
    }

    void quantizeRegion() { quantizeNotes (1.0); }

    /** Cuts the selected region in two at the playhead. */
    void splitRegion()
    {
        Track* owner = nullptr;
        auto* r = song.region (selRegion, &owner);
        const double p = position();
        if (r == nullptr || p <= r->start + 1.0e-6 || p >= r->start + r->length - 1.0e-6) return;
        begin();
        const double cut = p - r->start;
        Region b = *r;
        b.id = song.newId(); b.start = p; b.length = r->length - cut;
        if (r->isAudio())
        {
            const auto m = song.map();
            const double cutSec = m.secondsAtBeat (p) - m.secondsAtBeat (r->start);
            b.offset = r->offset + cutSec; b.durSec = juce::jmax (0.01, r->durSec - cutSec); b.fadeIn = 0;
            r->durSec = juce::jmax (0.01, cutSec); r->fadeOut = 0;
        }
        else if (r->player == 0)
        {
            b.notes.clear();
            std::vector<Note> keep;
            for (auto& n : r->notes)
            {
                if (n.start >= cut) { Note m = n; m.start -= cut; b.notes.push_back (m); }
                else { Note m = n; m.length = juce::jmin (m.length, cut - m.start); keep.push_back (m); }
            }
            r->notes = keep;
        }
        r->length = cut;
        const int newId = b.id; const bool audio = b.isAudio();
        owner->regions.push_back (b);
        selRegion = newId; editRegion = audio ? 0 : newId; selNote = 0;
        changed();
    }

    /** Turns a player region into ordinary notes that can be edited by hand. */
    void convertPlayerRegion (int regionId)
    {
        if (auto* r = song.region (regionId); r != nullptr && r->player != 0)
        {
            begin();
            Players::generate (*r, song);
            r->player = 0;
            for (auto& n : r->notes) n.id = song.newId();
            changed();
        }
    }

    // ---------- scales, swing and groove ----------
    int scaleRoot() const { return song.key; }
    /** Moves the selected notes (or all notes) to the nearest note of the chosen scale. */
    void constrainToScale()
    {
        if (song.scaleIdx < 0) return;
        const int sc = song.scaleIdx, root = song.key;
        forNotes (true, [=] (Note& n, Region&) { n.pitch = juce::jlimit (0, 127, Scales::nearest (sc, root, n.pitch)); });
    }
    /** Finds the key of the notes in the region being edited (or in the whole song) and sets the song's key. */
    bool detectKeyFromNotes()
    {
        std::vector<double> w (12, 0.0);
        auto add = [&w] (const Region& r) { for (auto& n : r.notes) w[(size_t) (((n.pitch % 12) + 12) % 12)] += n.length * (0.5 + n.velocity / 254.0); };
        if (auto* r = notesRegion()) add (*r);
        else for (auto& t : song.tracks) if (! t.drums) for (auto& r : t.regions) if (! r.isTake) add (r);
        double total = 0; for (double x : w) total += x;
        if (total <= 0) return false;
        const auto k = Scales::detect (w);
        begin();
        song.key = k.root; song.minor = k.minor;
        if (song.scaleIdx >= 0) song.scaleIdx = k.minor ? 1 : 0;
        changed();
        return true;
    }
    /** Swing: every second grid step is pushed late. percent 50 = straight, 66 = triplet feel. */
    void swingNotes (double percent)
    {
        const double g = grid, shift = (2.0 * percent / 100.0 - 1.0) * g;
        forNotes (true, [=] (Note& n, Region&)
        {
            const long slot = std::lround (n.start / g);
            if ((slot & 1) != 0 && std::abs (n.start - slot * g) < g * 0.3) n.start = slot * g + shift;
        });
    }
    struct Groove { std::vector<double> offset = std::vector<double> (16, 0.0), velocity = std::vector<double> (16, 1.0); bool valid = false; };
    Groove groove;
    /** Remembers how the notes of the region sit against the 1/16 grid (timing and loudness per step of the bar). */
    bool extractGroove()
    {
        auto* r = notesRegion();
        if (r == nullptr || r->notes.size() < 8) return false;
        std::vector<double> off (16, 0.0), vel (16, 0.0), cnt (16, 0.0);
        double allVel = 0;
        for (auto& n : r->notes)
        {
            const long slot = std::lround (n.start / 0.25);
            const int k = (int) (((slot % 16) + 16) % 16);
            off[(size_t) k] += n.start - slot * 0.25; vel[(size_t) k] += n.velocity; cnt[(size_t) k] += 1; allVel += n.velocity;
        }
        allVel /= (double) r->notes.size();
        groove = {};
        for (int k = 0; k < 16; ++k) if (cnt[(size_t) k] > 0) { groove.offset[(size_t) k] = off[(size_t) k] / cnt[(size_t) k]; groove.velocity[(size_t) k] = juce::jlimit (0.5, 1.6, vel[(size_t) k] / cnt[(size_t) k] / allVel); }
        groove.valid = true;
        return true;
    }
    /** Quantizes the notes to 1/16 and lays the remembered groove over them. strength 0..1. */
    void applyGroove (double strength = 1.0)
    {
        if (! groove.valid) return;
        const Groove gr = groove;
        forNotes (true, [=] (Note& n, Region& r)
        {
            const long slot = std::lround (n.start / 0.25);
            const int k = (int) (((slot % 16) + 16) % 16);
            n.start = juce::jlimit (0.0, juce::jmax (0.0, r.length - 0.01), slot * 0.25 + gr.offset[(size_t) k] * strength);
            n.velocity = juce::jlimit (1, 127, (int) std::round (n.velocity * (1.0 + (gr.velocity[(size_t) k] - 1.0) * strength)));
        });
    }

    // ---------- chord track ----------
    void setChord (double beat, int root, int quality)
    {
        begin();
        bool found = false;
        for (auto& c : song.chords) if (std::abs (c.beat - beat) < 1.0e-6) { c.root = root; c.quality = quality; found = true; }
        if (! found) song.chords.push_back ({ beat, root, quality });
        std::sort (song.chords.begin(), song.chords.end(), [] (const Chord& a, const Chord& b) { return a.beat < b.beat; });
        changed();
    }
    void removeChord (double beat)
    {
        begin();
        song.chords.erase (std::remove_if (song.chords.begin(), song.chords.end(), [beat] (const Chord& c) { return std::abs (c.beat - beat) < 1.0e-6; }), song.chords.end());
        changed();
    }
    void applyProgression (int index, bool sevenths)
    {
        begin();
        double to = song.barBeats() * 8;
        for (auto& t : song.tracks) for (auto& r : t.regions) to = juce::jmax (to, r.start + r.length);
        Chords::apply (song, index, 0.0, std::ceil (to / song.barBeats()) * song.barBeats(), sevenths);
        changed();
    }

    // ---------- sends and routing ----------
    void addSend (int trackId, int busId)
    {
        auto* t = song.track (trackId);
        auto* b = song.track (busId);
        if (t == nullptr || b == nullptr || t->kind == Track::Bus || b->kind != Track::Bus) return;
        for (auto& sd : t->sends) if (sd.bus == busId) return;
        begin();
        t->sends.push_back ({ busId, 0.5f });
        changed();
    }

    void addSendToNewBus (int trackId)
    {
        const int keep = selTrack;
        const int bus = addTrackOfKind (Track::Bus);
        selTrack = keep;
        if (auto* t = song.track (trackId)) if (t->kind != Track::Bus) t->sends.push_back ({ bus, 0.5f });
        changed();
    }

    void removeSend (int trackId, int busId)
    {
        if (auto* t = song.track (trackId))
        {
            begin();
            t->sends.erase (std::remove_if (t->sends.begin(), t->sends.end(), [busId] (const Send& x) { return x.bus == busId; }), t->sends.end());
            changed();
        }
    }

    void setOutput (int trackId, int busId)
    {
        auto* t = song.track (trackId);
        if (t == nullptr) return;
        if (busId != 0)
        {
            auto* b = song.track (busId);
            if (b == nullptr || b->kind != Track::Bus || busId == trackId) return;
            // a bus may feed another bus, but not in a circle
            int hop = busId, guard = 0;
            while (hop != 0 && guard++ < 64) { if (hop == trackId) return; auto* n = song.track (hop); hop = n != nullptr ? n->output : 0; }
        }
        begin();
        t->output = busId;
        changed();
    }

    // ---------- automation ----------
    /** 0 = volume, 1 = pan, 2 = a plug-in parameter. */
    int autoKind (const Track& t) const { return t.autoView <= 1 || t.autoView - 2 >= (int) t.paramAuto.size() ? juce::jlimit (0, 1, t.autoView) : 2; }
    std::vector<AutoPoint>& autoPoints (Track& t)
    {
        if (t.autoView >= 2 && t.autoView - 2 < (int) t.paramAuto.size()) return t.paramAuto[(size_t) t.autoView - 2].pts;
        return t.autoView == 1 ? t.panAuto : t.volAuto;
    }
    juce::String autoName (const Track& t) const
    {
        if (t.autoView >= 2 && t.autoView - 2 < (int) t.paramAuto.size()) return t.paramAuto[(size_t) t.autoView - 2].name;
        return t.autoView == 1 ? "Pan" : "Volume";
    }

    /** Shows (and creates if needed) the automation lane for a plug-in parameter. */
    void showParamLane (int trackId, int slot, int index)
    {
        auto* t = song.track (trackId);
        auto* proc = engine.slotProcessor (trackId, slot);
        if (t == nullptr || proc == nullptr || index < 0 || index >= proc->getParameters().size()) return;
        for (int k = 0; k < (int) t->paramAuto.size(); ++k)
            if (t->paramAuto[(size_t) k].slot == slot && t->paramAuto[(size_t) k].index == index) { t->autoView = k + 2; refresh(); return; }
        begin();
        ParamAuto pa;
        pa.slot = slot; pa.index = index;
        pa.name = (slot < 0 ? (t->hasInstrument ? t->instrument.name : juce::String ("Instrument")) : t->fx[(size_t) juce::jmin (slot, (int) t->fx.size() - 1)].name)
                  + ": " + proc->getParameters()[index]->getName (40);
        t->paramAuto.push_back (pa);
        t->autoView = (int) t->paramAuto.size() + 1;
        changed();
    }

    /** Current value (0..1) of the parameter behind a lane, used as the line shown before any points exist. */
    float paramValue (const Track& t, const ParamAuto& pa)
    {
        if (auto* proc = engine.slotProcessor (t.id, pa.slot))
            if (pa.index < proc->getParameters().size()) return proc->getParameters()[pa.index]->getValue();
        return 0.5f;
    }

    // ---------- writing automation: Touch, Latch and Write ----------
    static const char* autoModeName (int m) { static const char* n[] = { "Off", "Read", "Touch", "Latch", "Write", "Trim" }; return n[juce::jlimit (0, 5, m)]; }
    void setAutoMode (int trackId, int mode)
    {
        if (auto* t = song.track (trackId)) { begin(); t->autoMode = juce::jlimit (0, 5, mode); t->autoRead = t->autoMode != 0; changed(); }
    }
    struct AutoRec { bool down = false, latched = false; double last = -1; float base = 0; bool trimming = false; };
    std::map<std::pair<int, int>, AutoRec> autoRecs;      // (track, lane: 0 volume, 1 pan)
    bool autoWriting = false;
    /** The fader (lane 0) or pan knob (lane 1) of a track was pressed or released. */
    void autoGesture (int trackId, int lane, bool down)
    {
        if (lane >= 100) { auto& rs = autoRecs[{ trackId, lane }]; rs.down = down; if (down && isPlaying()) if (auto* tt = song.track (trackId); tt != nullptr && tt->autoMode == 3) rs.latched = true; return; }
        auto& r = autoRecs[{ trackId, lane }];
        r.down = down;
        if (down) if (auto* t = song.track (trackId)) { r.base = lane == 0 ? t->volume : t->pan; r.trimming = true; r.last = position(); }
        if (down && isPlaying()) if (auto* t = song.track (trackId); t != nullptr && t->autoMode == 3) r.latched = true;
    }
    static void putAutoPoint (std::vector<AutoPoint>& pts, double beat, float value, double lastBeat)
    {
        const double lo = lastBeat < 0 ? beat : juce::jmin (lastBeat, beat);
        std::erase_if (pts, [=] (const AutoPoint& p) { return p.beat > lo + 1.0e-9 && p.beat <= beat + 1.0e-9; });
        for (auto& p : pts) if (std::abs (p.beat - beat) < 1.0e-6) { p.value = value; return; }
        pts.push_back ({ beat, value });
        std::stable_sort (pts.begin(), pts.end(), [] (const AutoPoint& x, const AutoPoint& y) { return x.beat < y.beat; });
    }
    /** Called about 30 times a second while playing: writes the fader and pan positions of the tracks that are being written. */
    void tickAutomation()
    {
        const double beat = position();
        bool wrote = false;
        for (auto& t : song.tracks)
        {
            if (t.autoMode < 2) continue;
            for (int lane = 0; lane < 2; ++lane)
            {
                auto& r = autoRecs[{ t.id, lane }];
                if (t.autoMode == 5)                // trim: the existing curve is raised or lowered by how far the fader has moved since it was touched
                {
                    auto& pts = lane == 0 ? t.volAuto : t.panAuto;
                    const float cur = lane == 0 ? t.volume : t.pan;
                    if (r.down && ! r.trimming) { r.trimming = true; r.base = cur; r.last = beat; }          // (normally set when the control is pressed)
                    if (! r.down) { r.trimming = false; r.last = -1; continue; }
                    if (! autoWriting) { begin(); autoWriting = true; }
                    for (auto& p : pts)
                        if (p.beat > r.last + 1.0e-9 && p.beat <= beat + 1.0e-9)
                        {
                            if (lane == 0) { const float g = 1.4f * p.value * p.value * p.value * (r.base > 1.0e-4f ? cur / r.base : 1.0f); p.value = std::cbrt (juce::jlimit (0.0f, 1.4f, g) / 1.4f); }
                            else p.value = juce::jlimit (-1.0f, 1.0f, p.value + (cur - r.base));
                            wrote = true;
                        }
                    r.last = beat;
                    continue;
                }
                const bool active = t.autoMode == 4 || (t.autoMode == 2 && r.down) || (t.autoMode == 3 && (r.down || r.latched));
                if (! active) { r.last = -1; continue; }
                if (! autoWriting) { begin(); autoWriting = true; }
                if (r.last >= 0 && beat < r.last - 1.0e-9) r.last = -1;           // the playhead jumped back (cycle)
                const float v = lane == 0 ? std::cbrt (juce::jlimit (0.0f, 1.4f, t.volume) / 1.4f) : t.pan;
                putAutoPoint (lane == 0 ? t.volAuto : t.panAuto, beat, v, r.last);
                r.last = beat; wrote = true;
            }
        }
        for (auto& t : song.tracks)           // send levels
        {
            if (t.autoMode < 2 || t.autoMode == 5) continue;
            for (auto& sd : t.sends)
            {
                auto& r = autoRecs[{ t.id, 100 + sd.bus }];
                const bool active = t.autoMode == 4 || (t.autoMode == 2 && r.down) || (t.autoMode == 3 && (r.down || r.latched));
                if (! active) { r.last = -1; continue; }
                if (! autoWriting) { begin(); autoWriting = true; }
                if (r.last >= 0 && beat < r.last - 1.0e-9) r.last = -1;
                SendAuto* sa = nullptr;
                for (auto& x : t.sendAuto) if (x.bus == sd.bus) sa = &x;
                if (sa == nullptr) { t.sendAuto.push_back ({ sd.bus, {} }); sa = &t.sendAuto.back(); }
                putAutoPoint (sa->pts, beat, std::cbrt (juce::jlimit (0.0f, 1.4f, sd.level) / 1.4f), r.last);
                r.last = beat; wrote = true;
            }
        }
        if (paramPushPending) { paramPushPending = false; wrote = true; }
        if (wrote) { dirty = true; pushToEngine(); refresh(); }
    }

    // ---------- recording plug-in parameter automation (a knob held in a plug-in's window is written like a fader) ----------
    bool paramPushPending = false;
    struct ParamRec : juce::AudioProcessorParameter::Listener
    {
        AppState* app = nullptr; int track = 0, slot = -1, index = 0; juce::AudioProcessorParameter* p = nullptr;
        bool down = false, latched = false; double last = -1;
        void parameterValueChanged (int, float v) override
        {
            if (! down && ! latched) return;
            auto* a = app; const int tr = track, sl = slot, ix = index; auto* pp = p;
            if (juce::MessageManager::getInstance()->isThisTheMessageThread()) a->writeParamPoint (tr, sl, ix, v, pp->getName (40));
            else juce::MessageManager::callAsync ([a, tr, sl, ix, v, nm = pp->getName (40)] { a->writeParamPoint (tr, sl, ix, v, nm); });
        }
        void parameterGestureChanged (int, bool starting) override { down = starting; if (starting && app->isPlaying()) if (auto* t = app->song.track (track); t != nullptr && t->autoMode == 3) latched = true; }
    };
    std::vector<std::unique_ptr<ParamRec>> paramRecs;
    juce::String paramRecSig;
    std::map<std::tuple<int, int, int>, double> paramLast;
    void writeParamPoint (int track, int slot, int index, float v, const juce::String& name)
    {
        auto* t = song.track (track);
        if (t == nullptr || ! isPlaying() || t->autoMode < 2 || t->autoMode == 5) return;
        ParamAuto* pa = nullptr;
        for (auto& x : t->paramAuto) if (x.slot == slot && x.index == index) pa = &x;
        if (pa == nullptr) { ParamAuto n; n.slot = slot; n.index = index; n.name = name; t->paramAuto.push_back (n); pa = &t->paramAuto.back(); }
        if (! autoWriting) { begin(); autoWriting = true; }
        const double beat = position();
        double& last = paramLast.emplace (std::make_tuple (track, slot, index), -1.0).first->second;
        if (last >= 0 && beat < last - 1.0e-9) last = -1;
        putAutoPoint (pa->pts, beat, juce::jlimit (0.0f, 1.0f, v), last);
        last = beat; paramPushPending = true; dirty = true;
    }
    void syncParamRecorders()
    {
        juce::String sig;
        std::vector<std::tuple<int, int, juce::AudioProcessor*>> wanted;
        for (auto& t : song.tracks)
        {
            if (t.autoMode < 2 || t.autoMode == 5) continue;
            if (auto* ip = engine.instrumentProcessor (t.id); ip != nullptr && t.hasInstrument) wanted.push_back ({ t.id, -1, ip });
            for (int i = 0; i < (int) t.fx.size(); ++i) if (auto* p = engine.effectProcessor (t.id, i)) wanted.push_back ({ t.id, i, p });
        }
        for (auto& w : wanted) sig << std::get<0> (w) << ":" << std::get<1> (w) << ":" << (juce::int64) (std::get<2> (w)) << ",";
        if (sig == paramRecSig) return;
        paramRecSig = sig;
        for (auto& r : paramRecs) r->p->removeListener (r.get());
        paramRecs.clear();
        for (auto& w : wanted)
        {
            auto& params = std::get<2> (w)->getParameters();
            for (int k = 0; k < params.size(); ++k)
            {
                if (! params[k]->isAutomatable()) continue;
                auto r = std::make_unique<ParamRec>();
                r->app = this; r->track = std::get<0> (w); r->slot = std::get<1> (w); r->index = k; r->p = params[k];
                params[k]->addListener (r.get());
                paramRecs.push_back (std::move (r));
            }
        }
    }

    // ---------- control room and listening ----------
    void setListen (int trackId, bool preFader) { listenId = listenId == trackId ? 0 : trackId; engine.setListen (listenId, preFader); refresh(); }
    int listenId = 0;
    /** Playback stopped: automation writing ends, and runs of identical points are thinned out. */
    void finishAutomation()
    {
        if (autoWriting)
        {
            for (auto& t : song.tracks)
                for (auto* pts : { &t.volAuto, &t.panAuto })
                {
                    std::vector<AutoPoint> out;
                    for (size_t i = 0; i < pts->size(); ++i)
                    {
                        const bool flat = i > 0 && i + 1 < pts->size() && std::abs ((*pts)[i].value - (*pts)[i - 1].value) < 1.0e-4f && std::abs ((*pts)[i].value - (*pts)[i + 1].value) < 1.0e-4f;
                        if (! flat) out.push_back ((*pts)[i]);
                    }
                    *pts = std::move (out);
                }
            autoWriting = false;
            changed();
        }
        for (auto& kv : autoRecs) { kv.second.latched = false; kv.second.last = -1; }
        for (auto& r : paramRecs) { r->latched = false; r->last = -1; }
        paramLast.clear();
    }

    float shownVolume (const Track& t)
    {
        if (t.autoRead && ! t.volAuto.empty()) if (auto* st = engine.strip (t.id)) return st->curGain.load();
        return t.volume;
    }
    float shownPan (const Track& t)
    {
        if (t.autoRead && ! t.panAuto.empty()) if (auto* st = engine.strip (t.id)) return st->curPan.load();
        return t.pan;
    }
    bool hasAutomation() const
    {
        for (auto& t : song.tracks) if (! t.volAuto.empty() || ! t.panAuto.empty()) return true;
        return false;
    }
    void clearAutomation (int trackId)
    {
        if (auto* t = song.track (trackId)) { begin(); autoPoints (*t).clear(); changed(); }
    }

    // ---------- instruments and effects ----------
    void setProgram (int trackId, int program, bool drums)
    {
        if (auto* t = song.track (trackId); t != nullptr && t->kind == Track::Instrument)
        {
            begin();
            if (t->hasInstrument) { t->hasInstrument = false; t->instrument = {}; dropParamLanes (*t, -1); engine.useBuiltIn (trackId); }
            t->program = program; t->drums = drums;
            changed();
        }
    }

    /** Gives a built-in-module track a SoundFont or DLS bank (empty file = back to the system's default sounds). */
    bool setSoundBank (int trackId, const juce::File& bank)
    {
        auto* t = song.track (trackId);
        if (t == nullptr || t->kind != Track::Instrument || t->hasInstrument) return false;
        if (bank == juce::File()) { begin(); t->soundBank = {}; engine.forgetBank (trackId); engine.useBuiltIn (trackId); changed(); return true; }
        if (! engine.setSoundBank (trackId, bank)) return false;
        begin();
        t->soundBank = bank.getFullPathName();
        changed();
        return true;
    }

    /** Turns an instrument track into a sampler playing these audio files (or one SFZ file). Returns the number of zones loaded. */
    int loadSampler (int trackId, const juce::Array<juce::File>& files)
    {
        auto* t = song.track (trackId);
        if (t == nullptr || t->kind != Track::Instrument || files.isEmpty()) return 0;
        auto s = std::make_unique<SamplerInstrument>();
        const int n = files.size() == 1 && files[0].hasFileExtension ("sfz") ? s->loadSfz (files[0]) : s->loadFiles (files);
        if (n == 0) return 0;
        begin();
        engine.replaceInstrument (trackId, std::move (s));
        t->hasInstrument = true; t->instrument = { "Sampler", juce::String (Builtin::prefix) + "Sampler", {} };
        dropParamLanes (*t, -1);
        changed();
        return n;
    }

    /** A drum rack on a track: the files become pads from C1 up. Returns the number of pads. */
    int loadDrumRack (int trackId, const juce::Array<juce::File>& files)
    {
        auto* t = song.track (trackId);
        if (t == nullptr || t->kind != Track::Instrument || files.isEmpty()) return 0;
        auto s = std::make_unique<SamplerInstrument>();
        const int n = s->loadPads (files);
        if (n == 0) return 0;
        begin();
        engine.replaceInstrument (trackId, std::move (s));
        t->hasInstrument = true; t->drums = false; t->instrument = { "Drum Rack", juce::String (Builtin::prefix) + "Sampler", {} };
        dropParamLanes (*t, -1);
        changed();
        return n;
    }
    /** Puts one of the app's own instruments (the synthesizer) on an instrument track. */
    bool setBuiltinInstrument (int trackId, const juce::String& name)
    {
        auto* t = song.track (trackId);
        if (t == nullptr || t->kind != Track::Instrument) return false;
        auto p = Builtin::create (name);
        if (p == nullptr) return false;
        begin();
        engine.replaceInstrument (trackId, std::move (p));
        t->hasInstrument = true; t->instrument = { name, juce::String (Builtin::prefix) + name, {} };
        dropParamLanes (*t, -1);
        changed();
        return true;
    }

    // ---------- plug-in presets: one file holds the name of the plug-in and its saved state ----------
    juce::AudioProcessor* slotProc (int trackId, int slot) { return engine.slotProcessor (trackId, slot); }
    bool savePreset (int trackId, int slot, const juce::File& f)
    {
        auto* p = slotProc (trackId, slot);
        if (p == nullptr) return false;
        juce::XmlElement x ("OverdubPreset");
        x.setAttribute ("plugin", p->getName()); x.setAttribute ("state", Engine::stateOf (p));
        return x.writeTo (f);
    }
    /** Loads a preset made for the same plug-in. Returns an empty string, or what went wrong. */
    juce::String loadPreset (int trackId, int slot, const juce::File& f)
    {
        auto* p = slotProc (trackId, slot);
        auto x = juce::parseXML (f);
        if (p == nullptr) return "There is no plug-in in that slot.";
        if (x == nullptr || ! x->hasTagName ("OverdubPreset")) return "That is not an Overdub preset file.";
        if (x->getStringAttribute ("plugin") != p->getName()) return "That preset is for " + x->getStringAttribute ("plugin") + ", not " + p->getName() + ".";
        begin();
        Engine::restoreState (p, x->getStringAttribute ("state"));
        changed();
        return {};
    }

    void setInstrumentPlugin (int trackId, const juce::PluginDescription& d)
    {
        if (auto* tr = song.track (trackId); tr == nullptr || tr->kind != Track::Instrument) return;
        engine.useInstrument (trackId, d, [this, trackId, d] (bool ok, juce::String err)
        {
            if (! ok) { showError ("Could not load " + d.name, err); return; }
            if (auto* t = song.track (trackId))
            {
                t->hasInstrument = true;
                t->instrument = { d.name, d.createXml()->toString(), {} };
                dropParamLanes (*t, -1);
                changed();
                engine.showEditor (engine.instrumentProcessor (trackId), t->name + " - " + d.name);
            }
        });
    }

    void addEffectPlugin (int trackId, const juce::PluginDescription& d, bool openWindow = true)
    {
        engine.addEffect (trackId, d, [this, trackId, d, openWindow] (bool ok, juce::String err)
        {
            if (! ok) { if (openWindow) showError ("Could not load " + d.name, err); return; }
            if (auto* fx = fxList (trackId))
            {
                fx->push_back ({ d.name, d.createXml()->toString(), {} });
                changed();
                if (openWindow) openEffect (trackId, (int) fx->size() - 1);
            }
        });
    }

    /** The effect slots of a track, or of the main output for Engine::masterId. */
    std::vector<PluginSlot>* fxList (int trackId)
    {
        if (trackId == Engine::masterId) return &song.masterFx;
        if (auto* t = song.track (trackId)) return &t->fx;
        return nullptr;
    }
    juce::String channelName (int trackId)
    {
        if (trackId == Engine::masterId) return "Stereo Out";
        if (auto* t = song.track (trackId)) return t->name;
        return {};
    }

    /** Adds one of the effects that come with the app. Returns the slot, or -1. */
    int addBuiltinEffect (int trackId, const juce::String& name, bool openWindow = true)
    {
        auto* fx = fxList (trackId);
        if (fx == nullptr || ! engine.addBuiltinEffect (trackId, name)) return -1;
        fx->push_back ({ name, juce::String (Builtin::prefix) + name, {} });
        const int slot = (int) fx->size() - 1;
        changed();
        if (openWindow) openEffect (trackId, slot);
        return slot;
    }

    void removeEffect (int trackId, int index)
    {
        if (auto* fx = fxList (trackId))
            if (index >= 0 && index < (int) fx->size())
            {
                engine.removeEffect (trackId, index);
                fx->erase (fx->begin() + index);
                if (auto* t = song.track (trackId))
                {
                    dropParamLanes (*t, index);
                    for (auto& pa : t->paramAuto) if (pa.slot > index) --pa.slot;
                }
                changed();
            }
    }

    void moveEffect (int trackId, int from, int to)
    {
        auto* fx = fxList (trackId);
        if (fx == nullptr || from < 0 || to < 0 || from >= (int) fx->size() || to >= (int) fx->size() || from == to) return;
        engine.clearParamAutomation();
        engine.moveEffect (trackId, from, to);
        auto slot = (*fx)[(size_t) from];
        fx->erase (fx->begin() + from);
        fx->insert (fx->begin() + to, slot);
        if (auto* t = song.track (trackId))
            for (auto& pa : t->paramAuto)
            {
                if (pa.slot == from) pa.slot = to;
                else if (from < to && pa.slot > from && pa.slot <= to) --pa.slot;
                else if (from > to && pa.slot >= to && pa.slot < from) ++pa.slot;
            }
        changed();
    }

    void toggleBypass (int trackId, int index)
    {
        if (auto* fx = fxList (trackId))
            if (index >= 0 && index < (int) fx->size()) { (*fx)[(size_t) index].bypass = ! (*fx)[(size_t) index].bypass; changed(); }
    }

    void openEffect (int trackId, int index)
    {
        if (auto* fx = fxList (trackId))
            if (index >= 0 && index < (int) fx->size())
                engine.showEditor (engine.effectProcessor (trackId, index), channelName (trackId) + " - " + (*fx)[(size_t) index].name);
    }

    static void showError (const juce::String& title, const juce::String& msg)
    {
        OdAlert::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, title, msg.isEmpty() ? "The plug-in could not be opened." : msg);
    }

    // ---------- transport ----------
    double position() const { return engine.transport.uiBeat.load(); }
    bool isPlaying() const { return engine.transport.playing.load(); }
    bool isCountingIn() const { return countingIn; }

    void locate (double beat)
    {
        beat = juce::jlimit (0.0, song.lengthBeats(), beat);
        if (! isPlaying()) lastLocateBeat = beat;
        engine.transport.pendingLocate = beat;
        engine.transport.uiBeat = beat;
        engine.prefetch (beat);                  // streamed audio starts loading before it is needed
        refresh();
    }

    void play()
    {
        if (isPlaying()) return;
        if (playMode == 1 && song.cycleEnd > song.cycleStart) locate (song.cycleStart);
        else if (playMode == 2) { if (auto* sr = selectedRegion()) locate (sr->start); }
        else if (playMode == 3) locate (lastLocateBeat);
        const double p = position();
        if (song.cycleOn && (p < song.cycleStart || p >= song.cycleEnd)) locate (song.cycleStart);
        else if (p >= song.lengthBeats()) locate (0);
        if (! recording) engine.resetLoudness();
        engine.transport.playing = true;
        refresh();
    }

    void stop()
    {
        if (! isPlaying())
        {
            // Stop Button Options: pressing stop while stopped jumps between a start position and the project start
            const double start = stopMode == 3 ? 0.0 : stopMode == 4 ? song.cycleStart : stopMode == 5 ? (selectedRegion() != nullptr ? selectedRegion()->start : 0.0) : stopMode == 6 ? lastLocateBeat : 0.0;
            if (stopMode >= 3) locate (std::abs (position() - start) < 1.0e-6 ? 0.0 : start); else locate (0);
            return;
        }
        if (recording) endRecording();
        engine.transport.playing = false;
        if (stopMode == 1) locate (song.cycleStart); else if (stopMode == 2) locate (lastLocateBeat);
        if (position() < 0) locate (0);
        if (! stopAllLiveKeep) { liveSegs.clear(); pushToEngine(); }                 // Live Loops stop with the transport
        refresh();
    }

    void togglePlay() { if (isPlaying()) stop(); else play(); }

    void toggleRecord()
    {
        if (recording) { endRecording(); refresh(); return; }
        auto* sel = selectedTrack();
        std::vector<int> armedAudio;
        for (auto& x : song.tracks) if (x.kind == Track::Audio && x.arm) armedAudio.push_back (x.id);
        if (armedAudio.empty() && sel != nullptr && sel->kind == Track::Audio) armedAudio.push_back (sel->id);
        if (! armedAudio.empty()) { startAudioRecording (armedAudio); return; }
        const auto targets = liveTargets();
        if (targets.empty()) return;
        if (isPlaying()) engine.transport.playing = false;
        begin();
        const auto m = song.map();
        midiRecs.clear();
        recLoop = song.cycleOn && ! song.punchOn;
        double start = 0, len = 0;
        if (song.punchOn) { start = song.punchIn; len = juce::jmax (0.25, song.punchOut - song.punchIn); }
        else if (song.cycleOn) { start = song.cycleStart; len = song.cycleEnd - song.cycleStart; }
        else { start = barFloor (juce::jmax (0.0, position())); len = m.barLengthAt (start); }
        recStart = start; recLength = len;
        for (int id : targets)
        {
            auto* t = song.track (id);
            MidiRec mr; mr.trackId = id;
            mr.regions.push_back (newMidiTake (*t, 0));
            midiRecs.push_back (mr);
            selRegion = editRegion = mr.regions[0];
        }
        recGrow = ! song.cycleOn && ! song.punchOn; recording = true; recAudio = false;
        recBaseWraps = engine.transport.cycleWraps.load();
        lastCtrl.clear();
        startTransportForRecording (start);
    }

    /** A new, empty recording region for the given pass of a loop recording. */
    int newMidiTake (Track& t, int pass)
    {
        Region r; r.id = song.newId(); r.name = t.name + (recLoop ? " Take " + juce::String (pass + 1) : juce::String (" Take"));
        r.start = recStart; r.length = recLength;
        t.regions.push_back (r);
        return r.id;
    }

    void tapTempo()
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (now - lastTap > 2000.0) taps.clear();
        lastTap = now;
        taps.push_back (now);
        if (taps.size() > 6) taps.erase (taps.begin());
        if (taps.size() >= 3)
        {
            const double avg = (taps.back() - taps.front()) / (double) (taps.size() - 1);
            if (avg > 100.0) { song.tempo = juce::jlimit (40.0, 240.0, std::round (60000.0 / avg)); changed(); }
        }
    }

    // ---------- live playing ----------
    /** Tracks that receive live notes: every record-armed instrument track, or the selected one when none is armed. */
    std::vector<int> liveTargets()
    {
        std::vector<int> v;
        for (auto& t : song.tracks) if (t.kind == Track::Instrument && t.arm) v.push_back (t.id);
        if (v.empty()) if (auto* t = selectedTrack(); t != nullptr && t->kind == Track::Instrument) v.push_back (t->id);
        return v;
    }

    void liveNoteOn (int pitch, int velocity)
    {
        if (pitch < 0 || pitch > 127) return;
        if (! recording) for (int id : liveTargets()) captured.push_back ({ id, pitch, juce::Time::getMillisecondCounterHiRes(), -1.0, velocity });
        if (captured.size() > 4000) captured.erase (captured.begin(), captured.begin() + 1000);
        for (int id : liveTargets())
        {
            if (auto* s = engine.source (id)) s->addLive (juce::MidiMessage::noteOn (s->channel(), pitch, (juce::uint8) juce::jlimit (1, 127, velocity)));
            held[pitch].push_back ({ id, position(), juce::Time::getMillisecondCounterHiRes(), velocity, engine.transport.cycleWraps.load() - recBaseWraps });
        }
    }

    void liveNoteOff (int pitch)
    {
        auto it = held.find (pitch);
        if (it == held.end()) return;
        const auto list = it->second;
        held.erase (it);
        for (auto& c : captured) if (c.pitch == pitch && c.offMs < 0) c.offMs = juce::Time::getMillisecondCounterHiRes();
        for (auto& h : list)
        {
            if (auto* s = engine.source (h.track)) s->addLive (juce::MidiMessage::noteOff (s->channel(), pitch));
            if (! recording || recAudio || ! isPlaying()) continue;
            for (auto& mr : midiRecs)
            {
                if (mr.trackId != h.track) continue;
                if (song.punchOn && (h.beat < song.punchIn || h.beat >= song.punchOut)) continue;       // outside the punch range
                const int pass = recLoop ? juce::jmax (0, h.wraps) : 0;
                while ((int) mr.regions.size() <= pass) { if (auto* tr = song.track (mr.trackId)) mr.regions.push_back (newMidiTake (*tr, (int) mr.regions.size())); else break; }
                if ((int) mr.regions.size() <= pass) continue;
                auto* r = song.region (mr.regions[(size_t) pass]);
                if (r == nullptr) continue;
                double st = std::round ((h.beat - r->start) / 0.25) * 0.25;
                if (! recGrow && st >= r->length) st -= r->length;
                if (st < 0) continue;
                const double beats = (juce::Time::getMillisecondCounterHiRes() - h.ms) * 0.001 * song.tempo / 60.0;
                const double len = juce::jmax (0.25, std::round (beats / 0.25) * 0.25);
                r->notes.push_back ({ song.newId(), pitch, st, len, h.velocity });
                if (recGrow && st + len > r->length) r->length = std::ceil ((st + len) / song.barBeats()) * song.barBeats();
                changed();
            }
        }
    }

    /** Turns what was played in the last minute (while not recording) into a recording at the playhead. Returns the number of notes. */
    int captureRecording()
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        std::map<int, std::vector<Captured>> byTrack;
        double firstOn = 1.0e18;
        for (auto& c : captured) if (c.offMs >= 0 && now - c.onMs < 60000.0) { byTrack[c.track].push_back (c); firstOn = juce::jmin (firstOn, c.onMs); }
        if (byTrack.empty()) return 0;
        begin();
        int total = 0;
        const double start = barFloor (juce::jmax (0.0, position()));
        for (auto& kv : byTrack)
        {
            auto* t = song.track (kv.first);
            if (t == nullptr) continue;
            Region r; r.id = song.newId(); r.name = t->name + " Capture"; r.start = start;
            double last = 0;
            for (auto& c : kv.second)
            {
                const double st = (c.onMs - firstOn) * 0.001 * song.tempo / 60.0, len = juce::jmax (0.1, (c.offMs - c.onMs) * 0.001 * song.tempo / 60.0);
                r.notes.push_back ({ song.newId(), c.pitch, std::round (st * 16.0) / 16.0, std::round (len * 16.0) / 16.0 + 0.0625, c.velocity });
                last = juce::jmax (last, st + len); ++total;
            }
            r.length = juce::jmax (song.barBeats(), std::ceil (last / song.barBeats()) * song.barBeats());
            t->regions.push_back (r);
            selTrack = kv.first; selRegion = editRegion = r.id;
        }
        captured.clear();
        song.fit (start + song.barBeats() * 4);
        changed();
        return total;
    }

    /** Record-enables a track (audio or instrument). Audio arming opens the inputs, so the level meter shows what is coming in. */
    void toggleArm (int trackId)
    {
        auto* t = song.track (trackId);
        if (t == nullptr || t->kind == Track::Bus) return;
        begin();
        t->arm = ! t->arm;
        if (t->arm && t->kind == Track::Audio && openInputsForRecording) engine.enableInputs();
        changed();
    }

    // ---------- audio files ----------
    /** Puts an audio file on an audio track (the one given, the selected one, or a new one). */
    /** A file with more than two channels is split into one mono file per channel (in the project's audio folder) and each goes on its own track. Returns how many tracks were made. */
    int importMultichannel (const juce::File& f, double at = -1.0)
    {
        std::unique_ptr<juce::AudioFormatReader> rd (engine.audioFormats.createReaderFor (f));
        if (rd == nullptr || rd->numChannels <= 2) return 0;
        const auto dir = projectFile.existsAsFile() ? projectFile.getSiblingFile (projectFile.getFileNameWithoutExtension() + " Audio") : Engine::dataDir().getChildFile ("Imported");
        dir.createDirectory();
        const int chs = (int) rd->numChannels;
        std::vector<juce::File> outs; std::vector<std::unique_ptr<juce::AudioFormatWriter>> writers;
        juce::WavAudioFormat wav;
        for (int c = 0; c < chs; ++c)
        {
            auto o = dir.getChildFile (f.getFileNameWithoutExtension() + " Ch " + juce::String (c + 1) + ".wav"); o.deleteFile();
            std::unique_ptr<juce::OutputStream> os (o.createOutputStream());
            auto w = os != nullptr ? wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (rd->sampleRate).withNumChannels (1).withBitsPerSample (24)) : nullptr;
            if (w == nullptr) return 0;
            outs.push_back (o); writers.push_back (std::move (w));
        }
        juce::AudioBuffer<float> buf (chs, 16384);
        for (juce::int64 p = 0; p < rd->lengthInSamples; p += 16384)
        {
            const int n = (int) juce::jmin<juce::int64> (16384, rd->lengthInSamples - p);
            rd->read (&buf, 0, n, p, true, true);
            for (int c = 0; c < chs; ++c) { const float* ch = buf.getReadPointer (c); if (! writers[(size_t) c]->writeFromAudioSampleBuffer (juce::AudioBuffer<float> (const_cast<float**> (&ch), 1, n), 0, n)) return 0; }
        }
        writers.clear();
        int made = 0;
        for (int c = 0; c < chs; ++c)
        {
            const int id = addTrackOfKind (Track::Audio, f.getFileNameWithoutExtension() + " Ch " + juce::String (c + 1));
            if (importAudio (outs[(size_t) c], id, at)) { if (auto* t = song.track (id)) t->stereo = false; ++made; }
        }
        return made;
    }

    bool importAudio (const juce::File& f, int trackId = 0, double at = -1.0)
    {
        const auto path = f.getFullPathName();
        if (f.existsAsFile()) { std::unique_ptr<juce::AudioFormatReader> probe (engine.audioFormats.createReaderFor (f)); if (probe != nullptr && probe->numChannels > 2) return importMultichannel (f, at) > 0; }
        auto data = engine.audioData (path);
        if (data == nullptr) return false;
        begin();
        auto* t = song.track (trackId);
        if (t == nullptr || t->kind != Track::Audio) t = selectedTrack();
        if (t == nullptr || t->kind != Track::Audio)
        {
            song.tracks.push_back (makeTrack (Track::Audio, false, f.getFileNameWithoutExtension().substring (0, 24)));
            t = &song.tracks.back();
        }
        Region r;
        r.id = song.newId(); r.name = f.getFileNameWithoutExtension(); r.file = path;
        r.start = at >= 0 ? at : juce::jmax (0.0, position());
        r.durSec = juce::jmax (0.01, data->seconds());
        r.length = juce::jmax (0.0625, song.map().beatAtSeconds (song.map().secondsAtBeat (r.start) + r.durSec) - r.start);
        song.fit (r.start + r.length, 4);
        t->regions.push_back (r);
        selTrack = t->id; selRegion = r.id; editRegion = 0;
        syncEngineTracks();
        changed();
        return true;
    }

    juce::File recordDir() const
    {
        if (projectFile.existsAsFile())
            return projectFile.getParentDirectory().getChildFile (projectFile.getFileNameWithoutExtension() + " Audio");
        return Engine::dataDir().getChildFile ("Recordings");
    }

    // ---------- projects ----------
    static juce::StringArray templateNames() { return { "Empty Project", "Songwriter", "Beat Making", "Band Recording", "Demo Song" }; }
    static juce::String templateBlurb (int i)
    {
        static const char* const text[] = { "One software instrument track, ready to play.",
                                            "Vocal and guitar audio tracks, with a keyboard player, bass player and drummer following a chord track, and a reverb bus.",
                                            "A drummer, a bass player and two synth tracks, with a compressor on the drums.",
                                            "Eight audio tracks for a live band, with a shared reverb bus.",
                                            "A short finished example to listen to and take apart." };
        return text[juce::jlimit (0, 4, i)];
    }

    void newProject (const NewProjectOptions& o = {})
    {
        stopAll();
        engine.removeAllTracks();
        Song s;
        if (o.templateIndex == 4) s = demoSong();
        else
        {
            s.cycleOn = false; s.tempo = o.tempo; s.sigNum = o.sigNum; s.sigDen = o.sigDen; s.key = o.key; s.minor = o.minor;
            s.cycleEnd = s.barBeats() * 4;
        }
        song = s; groupSeen.clear(); projectFile = juce::File();
        undoStack.clear(); undoSizes.clear(); redoStack.clear();
        selTrack = selRegion = editRegion = selNote = 0;
        auto add = [this] (int kind, bool drums, const char* name, int program = 0) -> int
        {
            auto t = makeTrack (kind, drums, name);
            t.program = program;
            song.tracks.push_back (t);
            return t.id;
        };
        auto player = [this] (int kind, int style, int program) -> int
        {
            auto t = makeTrack (Track::Instrument, kind == Players::Drums, Players::kindName (kind));
            t.program = program;
            Region r; r.id = song.newId(); r.player = kind; r.style = style; r.start = 0; r.length = song.barBeats() * 8;
            r.name = juce::String (Players::kindName (kind)) + " - " + Players::styles (kind)[style];
            t.regions.push_back (r);
            song.tracks.push_back (t);
            return t.id;
        };
        auto reverbBus = [this] () -> int
        {
            auto t = makeTrack (Track::Bus, false, "Reverb");
            t.fx.push_back ({ "ChromaVerb", juce::String (Builtin::prefix) + "ChromaVerb", {} });
            song.tracks.push_back (t);
            return t.id;
        };
        if (o.templateIndex == 0) add (Track::Instrument, false, "Inst 1");
        else if (o.templateIndex == 1)
        {
            const int vid = add (Track::Audio, false, "Vocals"), gid = add (Track::Audio, false, "Guitar");
            player (Players::Keyboard, 4, 0); player (Players::Bass, 0, 33); player (Players::Drums, 1, 0);
            const int bus = reverbBus();
            song.track (vid)->sends.push_back ({ bus, 0.35f }); song.track (gid)->sends.push_back ({ bus, 0.2f });
            Chords::apply (song, 0, 0.0, song.barBeats() * 8, false);
        }
        else if (o.templateIndex == 2)
        {
            const int d = player (Players::Drums, 4, 0);
            song.track (d)->fx.push_back ({ "Compressor", juce::String (Builtin::prefix) + "Compressor", {} });
            player (Players::Bass, 3, 38);
            add (Track::Instrument, false, "Synth Lead", 81); add (Track::Instrument, false, "Synth Pad", 89);
            Chords::apply (song, 1, 0.0, song.barBeats() * 8, true);
        }
        else if (o.templateIndex == 3)
        {
            std::vector<int> ids;
            for (auto* n : { "Kick", "Snare", "Overheads", "Bass", "Guitar 1", "Guitar 2", "Keys", "Vocals" }) ids.push_back (add (Track::Audio, false, n));
            const int bus = reverbBus();
            song.track (ids[1])->sends.push_back ({ bus, 0.2f }); song.track (ids[7])->sends.push_back ({ bus, 0.35f });
        }
        if (! song.tracks.empty()) selTrack = song.tracks[0].id;
        syncEngineTracks();
        changed();
        undoStack.clear(); undoSizes.clear();
        locate (0);
        dirty = false;
    }

    void captureStates()
    {
        for (auto& t : song.tracks)
        {
            if (t.hasInstrument) t.instrument.state = Engine::stateOf (engine.instrumentProcessor (t.id));
            for (int i = 0; i < (int) t.fx.size(); ++i)
                if (auto* p = engine.effectProcessor (t.id, i)) t.fx[(size_t) i].state = Engine::stateOf (p);
        }
        for (int i = 0; i < (int) song.masterFx.size(); ++i)
            if (auto* p = engine.effectProcessor (Engine::masterId, i)) song.masterFx[(size_t) i].state = Engine::stateOf (p);
    }

    juce::String lastOpenError;
    struct MediaReport { int missing = 0, relinked = 0; std::vector<juce::String> stillMissing; };
    MediaReport lastMedia;

    bool save (const juce::File& f)
    {
        captureStates();
        // recordings made before the project had a home are copied next to it, so the project is complete
        const auto audioDir = f.getSiblingFile (f.getFileNameWithoutExtension() + " Audio");
        const auto fromRecordings = Engine::dataDir().getChildFile ("Recordings");
        std::vector<std::pair<juce::File, juce::File>> adopt;
        for (auto& p : ProjectTools::collectPlan (song, audioDir)) if (p.first.isAChildOf (fromRecordings)) adopt.push_back (p);
        if (! adopt.empty()) { ProjectTools::copyPlan (adopt); ProjectTools::applyRemap (song, adopt); }
        ProjectTools::makeBackup (f);                       // the previous version is kept
        if (! f.replaceWithText (juce::JSON::toString (song.toVar (f.getParentDirectory())))) return false;
        const auto oldKey = ProjectTools::autosaveKey (projectFile);
        projectFile = f; dirty = false;
        ProjectTools::clearAutosave (Engine::dataDir(), projectFile);
        if (oldKey != ProjectTools::autosaveKey (projectFile)) ProjectTools::clearAutosave (Engine::dataDir(), juce::File());
        pushToEngine();
        addRecent (f);
        return true;
    }

    bool open (const juce::File& f)
    {
        lastOpenError.clear();
        auto v = juce::JSON::parse (f);
        if (! v.isObject()) { lastOpenError = "The file is not an Overdub project."; return false; }
        if ((int) v.getProperty ("schema", 1) > Song::kSchema) { lastOpenError = "This project was made by a newer version of Overdub Studio and cannot be opened by this one."; return false; }
        Song s;
        if (! Song::fromVar (v, s, f.getParentDirectory())) { lastOpenError = "The file is not an Overdub project."; return false; }
        loadSong (s);
        projectFile = f;
        addRecent (f);
        checkMedia();
        return true;
    }

    // ---------- media integrity ----------
    /** Counts missing audio files and tries to find them in the project folder and its audio folder. */
    MediaReport checkMedia()
    {
        lastMedia = {};
        lastMedia.missing = (int) ProjectTools::missingMedia (song).size();
        if (lastMedia.missing > 0)
        {
            std::vector<juce::File> roots;
            if (projectFile.existsAsFile()) roots.push_back (projectFile.getParentDirectory());
            const bool relinked = (lastMedia.relinked = ProjectTools::relinkMissing (song, roots)) > 0;
            if (relinked) { pushToEngine(); dirty = true; sendChangeMessage(); }
        }
        lastMedia.stillMissing = ProjectTools::missingMedia (song);
        return lastMedia;
    }
    /** Looks for the missing files inside a folder the user points at. */
    int relinkFrom (const juce::File& folder)
    {
        begin();
        const int n = ProjectTools::relinkMissing (song, { folder });
        if (n > 0) { changed(); lastMedia.relinked += n; } else if (! undoStack.empty()) { undoStack.pop_back(); undoSizes.pop_back(); }
        lastMedia.stillMissing = ProjectTools::missingMedia (song);
        lastMedia.missing = (int) lastMedia.stillMissing.size();
        return n;
    }
    /** Copies every audio file into the project's audio folder (needs a saved project). Returns the copies still to make, or runs them. */
    std::vector<std::pair<juce::File, juce::File>> collectPlan() const { return ProjectTools::collectPlan (song, recordDir()); }
    void finishCollect (const std::vector<std::pair<juce::File, juce::File>>& plan) { begin(); ProjectTools::applyRemap (song, plan); changed(); }

    // ---------- autosave, recovery, versions ----------
    bool autosave()
    {
        captureStates();
        return ProjectTools::writeAutosave (Engine::dataDir(), song, projectFile);
    }
    void discardAutosave() { ProjectTools::clearAutosave (Engine::dataDir(), projectFile); }
    std::vector<ProjectTools::Autosave> recoverables() const { return ProjectTools::listAutosaves (Engine::dataDir()); }
    bool recoverAutosave (const ProjectTools::Autosave& a)
    {
        auto v = juce::JSON::parse (a.file);
        Song s;
        if (! Song::fromVar (v["song"], s)) return false;
        loadSong (s);
        projectFile = a.project.existsAsFile() ? a.project : juce::File();
        dirty = true;                       // the recovered work has not been saved yet
        checkMedia();
        return true;
    }
    /** Replaces the current project with an earlier saved version; saving afterwards keeps the history. */
    bool revertToBackup (const juce::File& backup)
    {
        if (! projectFile.existsAsFile()) return false;
        Song s;
        if (! Song::fromVar (juce::JSON::parse (backup), s, projectFile.getParentDirectory())) return false;
        const auto keep = projectFile;
        loadSong (s);
        projectFile = keep; dirty = true;
        checkMedia();
        return true;
    }

    void syncEngineTracksPublic() { syncEngineTracks(); }
    int undoDepth() const { return (int) undoStack.size(); }
    void clearUndo() { undoStack.clear(); undoSizes.clear(); redoStack.clear(); sendChangeMessage(); }
    /** Goes back several steps at once (the undo history menu). */
    void undoSteps (int n) { while (n-- > 0 && canUndo()) undo(); }

    void loadSong (const Song& s)
    {
        stopAll();
        engine.removeAllTracks();
        song = s; groupSeen.clear();
        undoStack.clear(); undoSizes.clear(); redoStack.clear();
        selTrack = song.tracks.empty() ? 0 : song.tracks[0].id;
        selRegion = editRegion = selNote = 0;
        engine.resetMaster (song.masterFx);
        syncEngineTracks();
        changed();
        locate (0);
        dirty = false;
    }

    static bool isSessionFile (const juce::File& f) { return f.hasFileExtension ("rpp;rpp-bak;dawproject;otio;als;logicx;band;mmp;mmpz;flp;ardour;ptx;ptf;pts;cpr;npr;song;aup3;aup;cwp"); }

    /** Where audio unpacked from another DAW's project is written: beside the project when possible, otherwise in the app's data folder. */
    static juce::File mediaFolder (const juce::File& f)
    {
        auto dir = f.getSiblingFile (f.getFileNameWithoutExtension() + " Audio");
        if (! dir.isDirectory() && ! dir.createDirectory()) dir = Engine::dataDir().getChildFile ("Imported").getChildFile (f.getFileNameWithoutExtension());
        return dir;
    }

    /** Opens a session made in another DAW. The report says what came across and what did not. */
    bool importSession (const juce::File& f, juce::String& report)
    {
        SessionImport::Result r;
        const auto fmt = Foreign::detect (f);
        if (fmt == Foreign::Format::DawProject)
        {
            auto dir = f.getSiblingFile (f.getFileNameWithoutExtension() + " Audio");
            if (! dir.isDirectory() && ! dir.createDirectory())
                dir = Engine::dataDir().getChildFile ("Imported").getChildFile (f.getFileNameWithoutExtension());
            r = SessionImport::importDawProject (f, &engine.known, dir);
        }
        else if (fmt == Foreign::Format::Otio) r = Interchange::importOtio (f);
        else if (fmt == Foreign::Format::Ableton) r = Foreign::Ableton::read (f, &engine.known);
        else if (fmt == Foreign::Format::Lmms) r = Interchange::importLmms (f);
        else if (fmt == Foreign::Format::Logic || fmt == Foreign::Format::GarageBand) r = Interchange::importLogicPackage (f, &engine.known);
        else if (fmt == Foreign::Format::FLStudio) r = Foreign::FL::read (f, &engine.known);
        else if (fmt == Foreign::Format::Ardour) r = Foreign::Ardour::read (f, &engine.known);
        else if (fmt == Foreign::Format::ProTools && f.hasFileExtension ("txt")) r = Foreign::ProToolsText::read (f, &engine.known);
        else if (fmt == Foreign::Format::Reaper) r = SessionImport::importReaper (f, &engine.known);
        else if (fmt == Foreign::Format::StudioOne) r = Foreign::StudioOne::read (f, &engine.known, mediaFolder (f));
        else if (fmt == Foreign::Format::Audacity) r = f.hasFileExtension ("aup") ? Foreign::Audacity::readAup (f, mediaFolder (f)) : Foreign::Audacity::readAup3 (f, mediaFolder (f));
        else if (fmt == Foreign::Format::ProTools) r = Foreign::ProToolsBinary::read (f, &engine.known);
        else if (fmt == Foreign::Format::Cubase) r = Foreign::RiffProjects::read (f, "Cubase");
        else if (fmt == Foreign::Format::Nuendo) r = Foreign::RiffProjects::read (f, "Nuendo");
        else if (fmt == Foreign::Format::Cakewalk) r = Foreign::RiffProjects::read (f, "Cakewalk");
        else r = Foreign::guidance (fmt);
        if (! r.ok) { report = r.error; return false; }
        loadSong (r.song);
        projectFile = juce::File(); dirty = true;
        report = r.notes.joinIntoString ("\n\n");
        return true;
    }

    /** Writes the session for another DAW. format: "dawproject", "rpp" or "otio". Returns what was and was not carried. */
    Interchange::Report exportSession (const juce::File& f, const juce::String& format)
    {
        if (format == "dawproject") return Interchange::writeDawProject (song, f);
        if (format == "fcpxml") return Interchange::writeFcpXml (song, f);
        if (format == "rpp") return Interchange::writeReaper (song, f);
        if (format == "otio") return Interchange::writeOtio (song, f);
        Interchange::Report r; r.error = "Unknown format."; return r;
    }

    void writeAutosaveNow() { ProjectTools::writeAutosave (Engine::dataDir(), song, projectFile); }

    bool exportMidi (const juce::File& f)
    {
        juce::MidiFile mf;
        const int tpq = 480;
        mf.setTicksPerQuarterNote (tpq);
        juce::MidiMessageSequence tempo;
        {
            const auto tm = song.map();
            double lastBpm = -1;
            for (double b = 0; b <= song.lengthBeats() + 1.0e-9; b += 0.25)          // every tempo change and every step of a ramp
            {
                const double bpm = tm.bpmAtBeat (b);
                if (std::abs (bpm - lastBpm) > 0.005) { tempo.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::round (60000000.0 / bpm)), b * tpq); lastBpm = bpm; }
            }
            for (auto& sg : tm.signatureList()) tempo.addEvent (juce::MidiMessage::timeSignatureMetaEvent (sg.num, sg.den), tm.barStart (sg.bar) * tpq);
        }
        mf.addTrack (tempo);
        for (auto& t : song.tracks)
        {
            if (t.kind != Track::Instrument) continue;
            juce::MidiMessageSequence seq;
            const int ch = t.drums ? 10 : 1;
            seq.addEvent (juce::MidiMessage::textMetaEvent (3, t.name), 0);
            if (! t.drums) seq.addEvent (juce::MidiMessage::programChange (ch, t.program), 0);
            for (auto& e : flatten (t))
            {
                seq.addEvent (juce::MidiMessage::noteOn (ch, e.pitch, e.velocity), e.beat * tpq);
                seq.addEvent (juce::MidiMessage::noteOff (ch, e.pitch), (e.beat + e.length) * tpq);
            }
            for (auto& c : flattenCtrl (t))
            {
                juce::MidiMessage msg;
                switch (c.type)
                {
                    case CtrlEvent::CC: msg = juce::MidiMessage::controllerEvent (ch, c.number & 127, c.value & 127); break;
                    case CtrlEvent::PitchBend: msg = juce::MidiMessage::pitchWheel (ch, juce::jlimit (0, 16383, c.value)); break;
                    case CtrlEvent::ChannelPressure: msg = juce::MidiMessage::channelPressureChange (ch, c.value & 127); break;
                    case CtrlEvent::PolyPressure: msg = juce::MidiMessage::aftertouchChange (ch, c.number & 127, c.value & 127); break;
                    default: continue;
                }
                seq.addEvent (msg, c.beat * tpq);
            }
            seq.updateMatchedPairs();
            mf.addTrack (seq);
        }
        f.deleteFile();
        juce::FileOutputStream out (f);
        return out.openedOk() && mf.writeTo (out, 1);
    }

    bool importMidi (const juce::File& f)
    {
        juce::FileInputStream in (f);
        juce::MidiFile mf;
        if (! in.openedOk() || ! mf.readFrom (in)) return false;
        const double tpq = mf.getTimeFormat() > 0 ? mf.getTimeFormat() : 480.0;
        Song s; s.cycleOn = false; s.tempo = 120;
        double maxEnd = 4;
        std::vector<std::pair<double, double>> midiTempos;
        struct MidiSig { double beat; int num, den; };
        std::vector<MidiSig> midiSigs;
        for (int i = 0; i < mf.getNumTracks(); ++i)
        {
            juce::MidiMessageSequence seq (*mf.getTrack (i));
            seq.updateMatchedPairs();
            Track t; t.id = s.newId(); t.colour = (int) s.tracks.size() % 8;
            Region r; r.id = s.newId();
            for (int e = 0; e < seq.getNumEvents(); ++e)
            {
                auto* ev = seq.getEventPointer (e);
                auto& m = ev->message;
                if (m.isTempoMetaEvent())
                {
                    const double bpm = 60.0 / m.getTempoSecondsPerQuarterNote(), beat = m.getTimeStamp() / tpq;
                    if (beat < 1.0e-6) s.tempo = bpm; else midiTempos.push_back ({ beat, bpm });
                }
                else if (m.isTimeSignatureMetaEvent())
                {
                    int n = 4, d = 4;
                    m.getTimeSignatureInfo (n, d);
                    midiSigs.push_back ({ m.getTimeStamp() / tpq, juce::jlimit (1, 32, n), juce::jlimit (1, 32, d) });
                }
                else if (m.isController()) r.ctrl.push_back ({ CtrlEvent::CC, m.getControllerNumber(), m.getTimeStamp() / tpq, m.getControllerValue() });
                else if (m.isPitchWheel()) r.ctrl.push_back ({ CtrlEvent::PitchBend, 0, m.getTimeStamp() / tpq, m.getPitchWheelValue() });
                else if (m.isChannelPressure()) r.ctrl.push_back ({ CtrlEvent::ChannelPressure, 0, m.getTimeStamp() / tpq, m.getChannelPressureValue() });
                else if (m.isAftertouch()) r.ctrl.push_back ({ CtrlEvent::PolyPressure, m.getNoteNumber(), m.getTimeStamp() / tpq, m.getAfterTouchValue() });
                else if (m.isTrackNameEvent()) t.name = m.getTextFromTextMetaEvent();
                else if (m.isProgramChange()) t.program = m.getProgramChangeNumber();
                else if (m.isNoteOn())
                {
                    if (m.getChannel() == 10) t.drums = true;
                    const double st = m.getTimeStamp() / tpq;
                    const double en = ev->noteOffObject != nullptr ? ev->noteOffObject->message.getTimeStamp() / tpq : st + 0.25;
                    r.notes.push_back ({ s.newId(), m.getNoteNumber(), st, juce::jmax (0.05, en - st), (int) m.getVelocity() });
                    maxEnd = juce::jmax (maxEnd, en);
                }
            }
            if (r.notes.empty() && r.ctrl.empty()) continue;
            if (t.name.isEmpty()) t.name = t.drums ? "Drums" : juce::String (GM::names[juce::jlimit (0, 127, t.program)]);
            double last = 0;
            for (auto& n : r.notes) last = juce::jmax (last, n.start + n.length);
            for (auto& c : r.ctrl) last = juce::jmax (last, c.beat);
            r.name = t.name; r.start = 0; r.length = juce::jmax (s.barBeats(), std::ceil (last / s.barBeats()) * s.barBeats());
            t.regions.push_back (r);
            s.tracks.push_back (t);
        }
        if (s.tracks.empty()) return false;
        std::sort (midiTempos.begin(), midiTempos.end());
        for (auto& t : midiTempos)
            if (s.tempoPoints.empty() || t.first > s.tempoPoints.back().beat + 1.0e-6) s.tempoPoints.push_back ({ t.first, t.second, false });
        std::sort (midiSigs.begin(), midiSigs.end(), [] (const MidiSig& a, const MidiSig& b) { return a.beat < b.beat; });
        for (auto& g : midiSigs)
        {
            if (g.beat < 1.0e-6) { s.sigNum = g.num; s.sigDen = g.den; continue; }
            const TempoMap tm (120.0, {}, s.sigNum, s.sigDen, s.sigPoints);
            int bar = tm.barAt (g.beat);
            if (tm.barStart (bar) < g.beat - 1.0e-6) ++bar;               // signatures start at bar lines
            if (s.sigPoints.empty() || bar > s.sigPoints.back().bar) s.sigPoints.push_back ({ bar, g.num, g.den });
        }
        s.bars = 0; s.fit (maxEnd);
        s.cycleEnd = s.barBeats() * 4;
        loadSong (s);
        projectFile = juce::File();
        return true;
    }

    // ---------- bounce ----------
    /** The stretch a bounce covers: the cycle if it is on (unless the whole song is asked for), otherwise start to the end of the last region. */
    void bounceRange (double& from, double& to, bool wholeSong = false) const
    {
        if (! wholeSong && song.cycleOn && song.cycleEnd > song.cycleStart) { from = song.cycleStart; to = song.cycleEnd; return; }
        from = 0; to = 0;
        for (auto& t : song.tracks) for (auto& r : t.regions) if (! r.mute) to = juce::jmax (to, r.loop ? loopEnd (t, r) : r.start + r.length);
        if (to <= 0) to = song.barBeats() * 4;
    }

    /** For a bounce that runs on its own thread: beginBounce, then exportTo (any thread), then endBounce. */
    void beginBounce (const ExportOptions& o, double& from, double& to) { stopAll(); engine.waitForStretch (120000); pushToEngine(); bounceRange (from, to, o.wholeSong); engine.beginOffline (o.rate); }
    void endBounce (double from) { engine.endOffline(); pushToEngine(); locate (from); }

    /** Renders and writes the mix, and the stems if asked. Call between beginBounce and endBounce. */
    /** AAC through the system encoder (afconvert). Not available on other platforms yet. */
    static bool encodeAac (const juce::File& wav, const juce::File& dest, int kbps)
    {
       #if JUCE_MAC
        dest.deleteFile();
        juce::ChildProcess p;
        if (! p.start (juce::StringArray { "/usr/bin/afconvert", "-f", "m4af", "-d", "aac", "-b", juce::String (kbps * 1000), "-q", "127", wav.getFullPathName(), dest.getFullPathName() })) return false;
        p.waitForProcessToFinish (120000);
        return p.getExitCode() == 0 && dest.existsAsFile() && dest.getSize() > 0;
       #else
        juce::ignoreUnused (wav, dest, kbps);
        return false;
       #endif
    }
    /** MP3 through LAME (or ffmpeg) if one is installed (for example `brew install lame`). No encoder is bundled. */
    static juce::File findTool (const juce::String& name)
    {
        for (auto dir : { "/opt/homebrew/bin/", "/usr/local/bin/", "/usr/bin/", "/opt/local/bin/" }) { juce::File f (juce::String (dir) + name); if (f.existsAsFile()) return f; }
        return {};
    }
    static bool mp3Available() { return findTool ("lame") != juce::File() || findTool ("ffmpeg") != juce::File(); }
    static bool encodeMp3 (const juce::File& wav, const juce::File& dest, int kbps)
    {
        dest.deleteFile();
        juce::StringArray args;
        if (auto lame = findTool ("lame"); lame != juce::File()) args = { lame.getFullPathName(), "-b", juce::String (kbps), "-q", "2", "--silent", wav.getFullPathName(), dest.getFullPathName() };
        else if (auto ff = findTool ("ffmpeg"); ff != juce::File()) args = { ff.getFullPathName(), "-y", "-loglevel", "error", "-i", wav.getFullPathName(), "-b:a", juce::String (kbps) + "k", dest.getFullPathName() };
        else return false;
        juce::ChildProcess p;
        if (! p.start (args)) return false;
        p.waitForProcessToFinish (180000);
        return p.getExitCode() == 0 && dest.existsAsFile() && dest.getSize() > 0;
    }
    LoudnessMeter::Result lastExport;        // loudness of the last file written, after any gain change
    double lastExportGainDb = 0;
    bool exportTo (const juce::File& dest, const ExportOptions& o, double from, double to, const std::function<bool (double)>& progress = nullptr)
    {
        std::vector<int> stemIds;
        if (o.stems) for (auto& t : song.tracks) if (t.kind != Track::Bus && ! t.regions.empty() && song.audible (t)) stemIds.push_back (t.id);
        const int jobs = 1 + (int) stemIds.size();
        auto temp = dest.getSiblingFile ("." + dest.getFileNameWithoutExtension() + "-rendering.wav");
        auto one = [&] (const juce::File& out, int job) -> bool
        {
            auto prog = [&] (double p) { return progress ? progress ((job + p) / jobs) : true; };
            bool ok = engine.renderOffline (temp, from, to, o.tail, prog);
            if (ok && o.format == 4)
            {
                auto wavTemp = temp.getSiblingFile (".overdub-mp3-source.wav");
                ok = engine.convertAudio (temp, wavTemp, 0, 24, o.normalise, o.useTarget ? o.targetLufs : 1000.0, o.ceilingDb, false, &lastExport) && encodeMp3 (wavTemp, out, o.aacKbps);
                wavTemp.deleteFile();
            }
            else if (ok && o.format == 3)
            {
                auto wavTemp = temp.getSiblingFile (".overdub-aac-source.wav");
                ok = engine.convertAudio (temp, wavTemp, 0, 24, o.normalise, o.useTarget ? o.targetLufs : 1000.0, o.ceilingDb, false, &lastExport) && encodeAac (wavTemp, out, o.aacKbps);
                wavTemp.deleteFile();
            }
            else if (ok)
            {
                const juce::String desc = (projectFile.existsAsFile() ? projectFile.getFileNameWithoutExtension() : juce::String ("Untitled")) + " - " + out.getFileNameWithoutExtension();
                ok = engine.convertAudio (temp, out, o.format, o.bits, o.normalise, o.useTarget ? o.targetLufs : 1000.0, o.ceilingDb, o.dither, &lastExport, o.bwf ? &desc : nullptr, song.map().secondsAtBeat (from));
                if (ok && o.adm && o.format == 0) ok = Interchange::addAdmChunks (out, desc, (int) (o.rate > 0 ? o.rate : engine.getSampleRate()), o.bits);
            }
            temp.deleteFile();
            return ok;
        };
        if (o.onlyTrack != 0)
            for (auto& t : song.tracks)
                if (t.kind != Track::Bus) if (auto* st = engine.strip (t.id)) st->muted = t.id != o.onlyTrack;
        bool ok = one (dest, 0);
        for (size_t k = 0; ok && k < stemIds.size(); ++k)
        {
            juce::String name;
            for (auto& t : song.tracks)
            {
                if (t.kind == Track::Bus) continue;
                if (auto* st = engine.strip (t.id)) st->muted = t.id != stemIds[k] || ! song.audible (t);
                if (t.id == stemIds[k]) name = t.name;
            }
            auto stemName = o.stemTemplate.replace ("{project}", dest.getFileNameWithoutExtension()).replace ("{track}", name).replace ("{index}", juce::String ((int) k + 1).paddedLeft ('0', 2));
            ok = one (dest.getSiblingFile (juce::File::createLegalFileName (stemName) + "." + ExportOptions::extension (o.format)), (int) k + 1);
        }
        return ok;
    }

    /** Renders the mix to a file without playing it. Blocks until done. */
    bool bounceNow (const juce::File& f, const ExportOptions& o = {}, const std::function<bool (double)>& progress = nullptr)
    {
        double from = 0, to = 0;
        beginBounce (o, from, to);
        const bool ok = exportTo (f, o, from, to, progress);
        endBounce (from);
        return ok;
    }

    // ---------- Live Loops: clips that are started and stopped while the song plays, always on a bar line ----------
    static constexpr int numScenes = 8;
    struct LiveSeg { int track; int scene; double start, stop; bool followed = false; };       // a clip that plays from start until stop (beats); stop is huge until it is told to stop
    std::vector<LiveSeg> liveSegs;
    const Region* cellOf (int trackId, int scene) const
    {
        for (auto& t : song.tracks) if (t.id == trackId) for (auto& c : t.cells) if (c.scene == scene) return &c;
        return nullptr;
    }
    /** The next bar line at least a little ahead of the playhead. */
    double nextLaunchBeat() const
    {
        const auto m = song.map(); const double p = position() + 0.02;
        const int bar = m.barAt (p); const double s = m.barStart (bar);
        return s >= p - 1.0e-9 ? s : m.barStart (bar + 1);
    }
    /** Where a launch starts: the next bar line while playing, the bar line at or after the playhead while stopped. */
    double launchBeat() const
    {
        if (isPlaying()) return nextLaunchBeat();
        const auto m = song.map(); const double p = position();
        const int bar = m.barAt (p + 1.0e-6); const double s = m.barStart (bar);
        return s >= p - 1.0e-6 ? s : m.barStart (bar + 1);
    }
    bool hasLive() const { return ! liveSegs.empty(); }
    /** The repeats of every live clip of a track as ordinary regions, for the engine to play. */
    std::vector<Region> liveRegionsFor (int trackId) const
    {
        std::vector<Region> out;
        for (auto& sg : liveSegs)
        {
            if (sg.track != trackId) continue;
            const Region* c = cellOf (trackId, sg.scene); if (c == nullptr || c->length <= 0.01) continue;
            const double horizon = sg.start + 1024.0;
            for (double rs = sg.start; rs < sg.stop - 1.0e-6 && rs < horizon; rs += c->length)
            {
                Region r = *c; r.scene = -1; r.start = rs; r.loop = false; r.length = juce::jmin (c->length, sg.stop - rs); r.id = 0;
                out.push_back (r);
            }
        }
        return out;
    }
    void launchCell (int trackId, int scene)
    {
        if (cellOf (trackId, scene) == nullptr) return;
        const double at = launchBeat();
        for (auto& sg : liveSegs) if (sg.track == trackId && sg.stop > at) sg.stop = at;                // the clip that is playing makes way
        std::erase_if (liveSegs, [this] (const LiveSeg& s) { return s.stop <= s.start || s.stop < position() - 2.0; });
        liveSegs.push_back ({ trackId, scene, at, 1.0e9, false });
        if (! isPlaying()) { stopAllLiveKeep = true; play(); stopAllLiveKeep = false; }
        pushToEngine(); sendChangeMessage();
    }
    void stopTrackLive (int trackId)
    {
        const double at = nextLaunchBeat();
        for (auto& sg : liveSegs) if (sg.track == trackId && sg.stop > at) sg.stop = at;
        pushToEngine(); sendChangeMessage();
    }
    /** Starts one clip per track, those of the scene; tracks that have no clip in it stop. */
    void launchScene (int scene)
    {
        const double at = launchBeat();
        for (auto& t : song.tracks)
        {
            if (cellOf (t.id, scene) != nullptr) { for (auto& sg : liveSegs) if (sg.track == t.id && sg.stop > at) sg.stop = at; liveSegs.push_back ({ t.id, scene, at, 1.0e9, false }); }
            else for (auto& sg : liveSegs) if (sg.track == t.id && sg.stop > at) sg.stop = at;
        }
        if (! isPlaying()) { stopAllLiveKeep = true; play(); stopAllLiveKeep = false; }
        pushToEngine(); sendChangeMessage();
    }
    /** Follow actions: when a clip has played its number of repeats, start another (or stop), on the bar line where it ends. Called about thirty times a second while playing. */
    void tickLive()
    {
        if (liveSegs.empty() || ! isPlaying()) return;
        const double p = position();
        struct Act { int track, scene, action, from; }; std::vector<Act> acts;
        for (auto& sg : liveSegs)
        {
            if (sg.followed || sg.stop < 1.0e8 || sg.start > p) continue;
            const Region* c = cellOf (sg.track, sg.scene); if (c == nullptr || c->follow == 0) continue;
            const double end = sg.start + juce::jmax (1, c->followAfter) * c->length;
            if (p >= end - 0.5) { sg.followed = true; acts.push_back ({ sg.track, sg.scene, c->follow, sg.scene }); }
        }
        for (auto& a : acts)
        {
            std::vector<int> have; for (int sc = 0; sc < numScenes; ++sc) if (cellOf (a.track, sc) != nullptr) have.push_back (sc);
            if (have.empty()) continue;
            int target = -1;
            const auto at = std::find (have.begin(), have.end(), a.from); const size_t idx = at == have.end() ? 0 : (size_t) (at - have.begin());
            if (a.action == 1) target = have[(idx + 1) % have.size()];
            else if (a.action == 2) target = have[(idx + have.size() - 1) % have.size()];
            else if (a.action == 3) target = have.front();
            else if (a.action == 4) { std::vector<int> others; for (int s : have) if (s != a.from) others.push_back (s); target = others.empty() ? a.from : others[(size_t) juce::Random::getSystemRandom().nextInt ((int) others.size())]; }
            if (a.action == 5) stopTrackLive (a.track); else if (target >= 0) launchCell (a.track, target);
        }
    }
    // ---- recording audio into a Live Loops clip ----
    struct CellRec { bool active = false; int track = 0, scene = 0, bars = 4; double startBeat = 0, endBeat = 0; juce::File file; };
    CellRec cellRec;
    /** Records the track's input into the clip of a scene: from the next bar line for the given number of bars (the transport starts if it is stopped). The clip then loops straight away. */
    bool startCellRecording (int trackId, int scene, int bars)
    {
        auto* t = song.track (trackId);
        if (t == nullptr || t->kind != Track::Audio || scene < 0 || scene >= numScenes || recording || cellRec.active) return false;
        if (openInputsForRecording) engine.enableInputs();
        CellRec c; c.track = trackId; c.scene = scene; c.bars = juce::jlimit (1, 32, bars);
        c.startBeat = launchBeat(); c.endBeat = c.startBeat + c.bars * song.barBeats();
        c.file = recordDir().getChildFile (juce::File::createLegalFileName (t->name) + " Clip " + juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S") + ".wav");
        engine.recFromBeat = c.startBeat; engine.recToBeat = c.endBeat;
        if (! engine.startRecording ({ { trackId, t->input, c.file } })) { engine.recFromBeat = -1.0e9; engine.recToBeat = 1.0e9; showError ("Could not record", "The recording file could not be created."); return false; }
        c.active = true; cellRec = c;
        if (! isPlaying()) { stopAllLiveKeep = true; play(); stopAllLiveKeep = false; }
        sendChangeMessage(); return true;
    }
    void cancelCellRecording()
    {
        if (! cellRec.active) return;
        engine.stopRecording(); engine.recFromBeat = -1.0e9; engine.recToBeat = 1.0e9;
        cellRec.file.deleteFile(); cellRec.active = false; sendChangeMessage();
    }
    /** Ends the recording: the audio becomes the scene's clip. Returns false (and keeps nothing) if too little was recorded. */
    bool finishCellRecording()
    {
        if (! cellRec.active) return false;
        const auto c = cellRec; cellRec.active = false;
        engine.stopRecording(); engine.recFromBeat = -1.0e9; engine.recToBeat = 1.0e9;
        auto data = engine.audioData (c.file.getFullPathName());
        if (data == nullptr || data->seconds() < 0.05) { c.file.deleteFile(); sendChangeMessage(); return false; }
        return placeRecordedCell (c, data->seconds());
    }
    bool placeRecordedCell (const CellRec& c, double fileSeconds)
    {
        auto* t = song.track (c.track); if (t == nullptr) return false;
        const auto m = song.map();
        const double want = m.secondsAtBeat (c.endBeat) - m.secondsAtBeat (c.startBeat), latency = juce::jmin (engine.recordLatency(), fileSeconds * 0.5);
        Region r; r.name = t->name + " Clip"; r.file = c.file.getFullPathName(); r.offset = latency; r.durSec = juce::jmax (0.05, juce::jmin (want, fileSeconds - latency));
        r.length = c.bars * song.barBeats();
        if (! setCell (c.track, c.scene, r)) return false;
        const double at = c.endBeat;                                  // the clip loops from the very beat the recording ended on
        for (auto& sg : liveSegs) if (sg.track == c.track && sg.stop > at) sg.stop = at;
        liveSegs.push_back ({ c.track, c.scene, at, 1.0e9, false });
        pushToEngine(); sendChangeMessage(); return true;
    }
    void tickCellRec()
    {
        if (! cellRec.active) return;
        if (position() >= cellRec.endBeat) finishCellRecording();
        else if (! isPlaying()) cancelCellRecording();               // stopped part-way: a clip of whole bars cannot be made
    }
    /** Turns what was just played on the keyboard (the notes the app keeps for Capture) into the clip of a scene. Returns the number of notes. */
    int captureToCell (int trackId, int scene)
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        std::vector<Captured> mine; double firstOn = 1.0e18;
        for (auto& c : captured) if (c.track == trackId && c.offMs >= 0 && now - c.onMs < 60000.0) { mine.push_back (c); firstOn = juce::jmin (firstOn, c.onMs); }
        if (mine.empty()) return 0;
        Region r; r.name = "Played Clip"; double last = 0;
        for (auto& c : mine)
        {
            const double st = (c.onMs - firstOn) * 0.001 * song.tempo / 60.0, len = juce::jmax (0.1, (c.offMs - c.onMs) * 0.001 * song.tempo / 60.0);
            r.notes.push_back ({ song.newId(), c.pitch, std::round (st * 16.0) / 16.0, std::round (len * 16.0) / 16.0 + 0.0625, c.velocity }); last = juce::jmax (last, st + len);
        }
        r.length = juce::jmax (song.barBeats(), std::ceil (last / song.barBeats()) * song.barBeats());
        if (! setCell (trackId, scene, r)) return 0;
        std::erase_if (captured, [trackId] (const Captured& c) { return c.track == trackId; });
        return (int) mine.size();
    }
    void stopAllLive() { const double at = nextLaunchBeat(); for (auto& sg : liveSegs) if (sg.stop > at) sg.stop = at; pushToEngine(); sendChangeMessage(); }
    void clearLive() { if (liveSegs.empty()) return; liveSegs.clear(); pushToEngine(); sendChangeMessage(); }
    bool stopAllLiveKeep = false;
    /** 0 empty, 1 stopped, 2 queued (starts at the next bar), 3 playing, 4 playing but stopping at the next bar. */
    int cellState (int trackId, int scene) const
    {
        if (cellOf (trackId, scene) == nullptr) return 0;
        const double p = position();
        for (auto& sg : liveSegs)
        {
            if (sg.track != trackId || sg.scene != scene) continue;
            if (sg.stop <= p) continue;
            if (sg.start > p) return 2;
            return sg.stop < 1.0e8 ? 4 : 3;
        }
        return 1;
    }
    /** Puts a clip in a scene of a track (an empty MIDI clip of the given length in bars, or a copy of the region). Returns false if the scene already has one. */
    bool setCell (int trackId, int scene, Region r)
    {
        auto* t = song.track (trackId); if (t == nullptr || scene < 0 || scene >= numScenes) return false;
        begin();
        std::erase_if (t->cells, [scene] (const Region& c) { return c.scene == scene; });
        r.id = song.newId(); r.scene = scene; r.start = 0; r.loop = false;
        for (auto& n : r.notes) if (n.id != 0) n.id = song.newId();
        t->cells.push_back (r); changed(); return true;
    }
    bool newEmptyCell (int trackId, int scene, int bars = 4)
    {
        auto* t = song.track (trackId); if (t == nullptr || t->kind == Track::Audio || t->kind == Track::Bus) return false;
        Region r; r.name = "Clip " + juce::String (scene + 1); r.length = bars * song.barBeats();
        return setCell (trackId, scene, r);
    }
    void deleteCell (int trackId, int scene)
    {
        auto* t = song.track (trackId); if (t == nullptr) return;
        begin(); std::erase_if (t->cells, [scene] (const Region& c) { return c.scene == scene; });
        std::erase_if (liveSegs, [trackId, scene] (const LiveSeg& s) { return s.track == trackId && s.scene == scene; });
        changed();
    }
    /** Copies a region of the arrangement into the first free scene of its track. Returns the scene, or -1. */
    int addRegionToScenes (int regionId)
    {
        Track* owner = nullptr; auto* r = song.region (regionId, &owner); if (r == nullptr || owner == nullptr || r->isTake) return -1;
        for (int sc = 0; sc < numScenes; ++sc) { bool used = false; for (auto& c : owner->cells) if (c.scene == sc) used = true; if (! used) { Region copy = *r; const int tid = owner->id; return setCell (tid, sc, copy) ? sc : -1; } }
        return -1;
    }

    // ---------- freeze ----------
    /** Renders a track's instrument and effects (before its fader, pan and sends, and without the main output's effects) to a file, and plays that file in
        its place: the instrument and the effects are removed from the track until it is unfrozen, which saves processing time and keeps every setting.
        Returns false with a message if there is nothing to freeze or the render fails. */
    bool freezeTrack (int trackId, juce::String& error)
    {
        auto* t0 = song.track (trackId);
        if (t0 == nullptr || t0->kind == Track::Bus || t0->frozenFrom != nullptr || t0->regions.empty()) { error = "Only a track that has regions and is not already frozen can be frozen."; return false; }
        const auto dir = projectFile.existsAsFile() ? projectFile.getSiblingFile (projectFile.getFileNameWithoutExtension() + " Audio") : Engine::dataDir().getChildFile ("Bounced");
        dir.createDirectory();
        auto f = dir.getChildFile (juce::File::createLegalFileName (t0->name) + " (freeze) " + juce::Time::getCurrentTime().formatted ("%H.%M.%S") + ".wav");
        const Song saved = song;
        {   // render the track alone, straight from its effects: unity fader, centre pan, no sends, no main-output processing
            auto* t = song.track (trackId);
            t->volume = 1.0f; t->pan = 0.0f; t->volAuto.clear(); t->panAuto.clear(); t->sends.clear(); t->sendAuto.clear(); t->output = 0; t->vca = 0; t->mute = false; t->solo = false;
            for (auto& m : song.masterFx) m.bypass = true;
            song.master = 1.0f;
        }
        ExportOptions o; o.wholeSong = true; o.tail = 2.0; o.bits = 24; o.dither = false; o.onlyTrack = trackId;
        pushToEngine();
        const bool ok = bounceNow (f, o);
        song = saved; pushToEngine();
        if (! ok || ! f.existsAsFile()) { error = "The track could not be rendered."; f.deleteFile(); return false; }
        auto data = engine.audioData (f.getFullPathName());
        if (data == nullptr) { error = "The frozen audio could not be read back."; return false; }
        begin();
        auto* t = song.track (trackId);
        t->frozenFrom = std::make_shared<const Track> (*t); t->frozenFile = f.getFullPathName();
        t->kind = Track::Audio; t->hasInstrument = false; t->instrument = {}; t->fx.clear(); t->paramAuto.clear(); t->regions.clear();
        t->arpOn = false; t->chordOn = false; t->midiTranspose = 0; t->arm = false; t->drums = false;
        Region r; r.id = song.newId(); r.name = t->name + " (frozen)"; r.file = f.getFullPathName(); r.start = 0; r.offset = 0;
        r.durSec = juce::jmax (0.01, data->seconds());
        r.length = juce::jmax (0.0625, song.map().beatAtSeconds (r.durSec) - r.start);
        t->regions.push_back (r);
        song.fit (r.start + r.length, 4);
        selRegion = 0; selNote = 0; editRegion = 0;
        engine.removeTrack (trackId); syncEngineTracks();
        changed();
        return true;
    }

    /** Puts the track back as it was before it was frozen, keeping the fader, pan, sends, mute and solo it has now. The rendered file is left on disk. */
    bool unfreezeTrack (int trackId)
    {
        auto* t = song.track (trackId);
        if (t == nullptr || t->frozenFrom == nullptr) return false;
        begin();
        Track orig = *t->frozenFrom;
        orig.id = t->id; orig.name = t->name; orig.colour = t->colour; orig.icon = t->icon;
        orig.volume = t->volume; orig.pan = t->pan; orig.mute = t->mute; orig.solo = t->solo; orig.sends = t->sends; orig.sendAuto = t->sendAuto;
        orig.volAuto = t->volAuto; orig.panAuto = t->panAuto; orig.output = t->output; orig.vca = t->vca; orig.group = t->group; orig.parent = t->parent;
        orig.frozenFrom = nullptr; orig.frozenFile = {};
        *t = std::move (orig);
        selRegion = 0; selNote = 0; editRegion = 0;
        engine.removeTrack (trackId); syncEngineTracks();
        changed();
        return true;
    }

    /** Renders one track (instrument, effects, fader, sends) to an audio file and puts the result on a new audio track at the start of the
        song; the original track is muted, not deleted, so it can be un-frozen. Returns the new track's id, or 0. */
    int bounceInPlace (int trackId)
    {
        auto* t = song.track (trackId);
        if (t == nullptr || t->kind == Track::Bus || t->regions.empty()) return 0;
        const auto dir = projectFile.existsAsFile() ? projectFile.getSiblingFile (projectFile.getFileNameWithoutExtension() + " Audio") : Engine::dataDir().getChildFile ("Bounced");
        dir.createDirectory();
        auto f = dir.getChildFile (juce::File::createLegalFileName (t->name) + " (frozen) " + juce::Time::getCurrentTime().formatted ("%H.%M.%S") + ".wav");
        ExportOptions o; o.wholeSong = true; o.tail = 1.5; o.bits = 24; o.dither = false; o.onlyTrack = trackId;
        if (! bounceNow (f, o)) return 0;
        const auto name = t->name; const auto colour = t->colour;
        begin();
        song.track (trackId)->mute = true;
        const int id = addTrackOfKind (Track::Audio, name + " (frozen)");
        song.track (id)->colour = colour;
        importAudio (f, id, 0.0);
        changed();
        return id;
    }

    /** One folder that any other DAW can take in: stems (all starting at the same point, with their position written as Broadcast WAV time reference),
        the mix, a MIDI file with the tempo map, the same session as DAWproject and REAPER files, and a plain-text note. Returns an empty string or what went wrong. */
    juce::String exportPackage (const juce::File& dir)
    {
        if (! dir.createDirectory() && ! dir.isDirectory()) return "Could not create the folder.";
        const auto name = projectFile.existsAsFile() ? projectFile.getFileNameWithoutExtension() : juce::String ("Untitled");
        ExportOptions o; o.wholeSong = true; o.stems = true; o.bits = 24; o.bwf = true; o.tail = 2.0; o.dither = false; o.stemTemplate = "{index} {track}";
        if (! bounceNow (dir.getChildFile (name + " - Mix.wav"), o)) return "Rendering the stems failed.";
        if (! exportMidi (dir.getChildFile (name + ".mid"))) return "Writing the MIDI file failed.";
        exportSession (dir.getChildFile (name + ".dawproject"), "dawproject");
        exportSession (dir.getChildFile (name + ".rpp"), "rpp");
        juce::String t;
        t << "Session: " << name << "\n\nTempo: " << juce::String (song.tempo, 2) << " bpm";
        for (auto& tp : song.tempoPoints) t << ", then " << juce::String (tp.bpm, 2) << " at beat " << juce::String (tp.beat, 2) << (tp.ramp ? " (ramp)" : "");
        t << "\nSignature: " << song.sigNum << "/" << song.sigDen << "\n";
        for (auto& m : song.markers) t << "Marker \"" << m.name << "\" at bar " << juce::String (song.map().barAt (m.beat) + 1) << "\n";
        t << "\nFiles\n  * \"" << name << " - Mix.wav\": the whole mix.\n  * \"NN Track.wav\": one stem per track, all rendered from bar 1 (they line up when imported at the start).\n  * \"" << name << ".mid\": every instrument track with the tempo and signature map.\n  * \"" << name << ".dawproject\" / \".rpp\": the arrangement for DAWproject-capable DAWs and REAPER.\n\nTo move this into Pro Tools, Logic, Cubase, Studio One, Ableton or others: import the stems at the session start, import the MIDI file, and set the tempo map from this note.\n";
        dir.getChildFile ("README.txt").replaceWithText (t);
        return {};
    }

    // ---------- mastering assistant ----------
    /** Listens to the whole mix and puts an EQ and a limiter on the main output, set to nudge the tone toward a typical finished record and the loudness
        toward targetLufs. They are ordinary effects: change or remove them. Returns false with a message if there is nothing to hear. */
    bool masterAssist (double targetLufs, juce::String& report)
    {
        auto tmp = Engine::dataDir().getChildFile ("Bounced").getChildFile (".assist-listen.wav");
        tmp.getParentDirectory().createDirectory(); tmp.deleteFile();
        ExportOptions o; o.format = 0; o.bits = 24;
        if (! bounceNow (tmp, o)) { report = "The mix could not be rendered."; return false; }
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (tmp));
        if (rd == nullptr || rd->lengthInSamples < 8192) { tmp.deleteFile(); report = "There is nothing to listen to yet."; return false; }
        const int frames = (int) juce::jmin<juce::int64> (rd->lengthInSamples, (juce::int64) (rd->sampleRate * 600.0));
        juce::AudioBuffer<float> mix ((int) juce::jmin (2u, rd->numChannels), frames);
        rd->read (&mix, 0, frames, 0, true, true);
        const double rate = rd->sampleRate; rd.reset(); tmp.deleteFile();
        const auto plan = Assist::planMaster (mix, rate, targetLufs);
        if (! plan.ok) { report = "The mix is too short or too quiet to judge."; return false; }
        begin();
        auto setParams = [this] (int slot, const std::vector<std::pair<juce::String, float>>& values)
        {
            if (auto* bf = dynamic_cast<BuiltinFx*> (engine.effectProcessor (Engine::masterId, slot)))
                for (auto* pf : bf->floats) for (auto& kv : values) if (pf->paramID == kv.first) *pf = kv.second;
        };
        const int eqSlot = addBuiltinEffect (Engine::masterId, "EQ", false);
        if (eqSlot >= 0) setParams (eqSlot, { { "lowgain", plan.eq[0] }, { "lowfreq", 110.0f }, { "m1gain", plan.eq[1] }, { "m1freq", 400.0f }, { "m1q", 0.8f },
                                              { "m2gain", plan.eq[2] }, { "m2freq", 1600.0f }, { "m2q", 0.8f }, { "highgain", plan.eq[3] }, { "highfreq", 6200.0f } });
        const int limSlot = addBuiltinEffect (Engine::masterId, "Limiter", false);
        if (limSlot >= 0) setParams (limSlot, { { "gain", plan.limiterGain }, { "ceiling", plan.ceiling } });
        changed();
        report = "Measured " + juce::String (plan.lufs, 1) + " LUFS. Added an EQ (low " + juce::String (plan.eq[0], 1) + ", low-mid " + juce::String (plan.eq[1], 1) + ", mid " + juce::String (plan.eq[2], 1)
               + ", high " + juce::String (plan.eq[3], 1) + " dB) and a limiter (+" + juce::String (plan.limiterGain, 1) + " dB in, ceiling " + juce::String (plan.ceiling, 1) + " dB) on the main output, aiming at "
               + juce::String (targetLufs, 0) + " LUFS. They are ordinary effects: adjust or remove them.";
        return true;
    }

    // ---------- splitting audio into parts ----------
    /** mode 0: sustained (harmonic) and percussive parts, mode 1: centre and side parts. Both parts become new audio tracks. Returns false if the audio cannot be read. */
    bool separateRegion (int regionId, int mode)
    {
        auto* r = song.region (regionId);
        if (r == nullptr || ! r->isAudio()) return false;
        std::unique_ptr<juce::AudioFormatReader> rd (engine.audioFormats.createReaderFor (juce::File (r->file)));
        if (rd == nullptr) return false;
        const auto start = (juce::int64) (r->offset * rd->sampleRate);
        const auto frames = (int) juce::jmin<juce::int64> (rd->lengthInSamples - start, (juce::int64) ((r->srcDur > 0 ? r->srcDur : r->durSec) * rd->sampleRate));
        if (frames < 4096) return false;
        juce::AudioBuffer<float> in (2, frames);
        rd->read (&in, 0, frames, start, true, true);
        if (rd->numChannels == 1) in.copyFrom (1, 0, in, 0, 0, frames);
        juce::AudioBuffer<float> a, b;
        if (mode == 0) Separate::hpss (in, a, b); else Separate::centreSides (in, a, b);
        const auto dir = projectFile.existsAsFile() ? projectFile.getSiblingFile (projectFile.getFileNameWithoutExtension() + " Audio") : Engine::dataDir().getChildFile ("Bounced");
        dir.createDirectory();
        const juce::String names[2] = { mode == 0 ? "Sustained" : "Centre", mode == 0 ? "Percussive" : "Sides" };
        const auto base = r->name; const double at = r->start;
        begin();
        for (int k = 0; k < 2; ++k)
        {
            auto f = dir.getChildFile (juce::File::createLegalFileName (base + " " + names[k]) + ".wav");
            f.deleteFile();
            std::unique_ptr<juce::OutputStream> os (f.createOutputStream());
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> w (os != nullptr ? wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (rd->sampleRate).withNumChannels (2).withBitsPerSample (24)) : nullptr);
            if (w == nullptr || ! w->writeFromAudioSampleBuffer (k == 0 ? a : b, 0, frames)) return false;
            w.reset();
            const int id = addTrackOfKind (Track::Audio, base + " " + names[k]);
            importAudio (f, id, at);
        }
        changed();
        return true;
    }

    // ---------- MIDI learn and transform ----------
    struct CcMap { int cc, track, target; };       // target: 0 volume, 1 pan, 2 mute, 3 solo
    std::vector<CcMap> ccMaps;
    int learnTrack = 0, learnTarget = -1;
    void startLearn (int trackId, int target) { learnTrack = trackId; learnTarget = target; refresh(); }
    void clearCcMaps (int trackId) { std::erase_if (ccMaps, [trackId] (const CcMap& c) { return c.track == trackId; }); }
    /** A controller from a MIDI input: bound to a control if one is being learned, applied if it is bound, otherwise left for the instrument. Returns true if it was used. */
    bool controllerForMapping (int cc, int value)
    {
        if (learnTarget >= 0)
        {
            std::erase_if (ccMaps, [&] (const CcMap& c) { return c.cc == cc || (c.track == learnTrack && c.target == learnTarget); });
            ccMaps.push_back ({ cc, learnTrack, learnTarget }); learnTarget = -1; saveSettings(); refresh();
            return true;
        }
        bool used = false;
        for (auto& c : ccMaps)
        {
            if (c.cc != cc) continue;
            auto* t = song.track (c.track);
            if (t == nullptr) continue;
            const float pos = value / 127.0f;
            if (c.target == 0) t->volume = 1.4f * pos * pos * pos; else if (c.target == 1) t->pan = pos * 2.0f - 1.0f;
            else if (c.target == 2) t->mute = value >= 64; else if (c.target == 3) t->solo = value >= 64;
            used = true;
        }
        if (used) changed();
        return used;
    }
    void humanizeNotes (double timingBeats, int velocity)
    {
        juce::Random rnd (42);
        forNotes (true, [&] (Note& n, Region& r) { n.start = juce::jlimit (0.0, juce::jmax (0.0, r.length - 0.01), n.start + (rnd.nextDouble() - 0.5) * 2.0 * timingBeats); n.velocity = juce::jlimit (1, 127, n.velocity + rnd.nextInt (velocity * 2 + 1) - velocity); });
    }
    void reverseNotesInTime()
    {
        auto* r = notesRegion();
        if (r == nullptr) return;
        double lo = 1.0e9, hi = -1.0e9;
        for (auto& n : r->notes) if (selNotes.empty() || noteSelected (n.id)) { lo = juce::jmin (lo, n.start); hi = juce::jmax (hi, n.start + n.length); }
        if (hi <= lo) return;
        forNotes (true, [=] (Note& n, Region&) { n.start = lo + (hi - (n.start + n.length)); });
    }
    void invertNotePitches()
    {
        auto* r = notesRegion();
        if (r == nullptr) return;
        int lo = 127, hi = 0;
        for (auto& n : r->notes) if (selNotes.empty() || noteSelected (n.id)) { lo = juce::jmin (lo, n.pitch); hi = juce::jmax (hi, n.pitch); }
        forNotes (true, [=] (Note& n, Region&) { n.pitch = juce::jlimit (0, 127, lo + hi - n.pitch); });
    }

    // ---------- Mackie Control style hardware surface (faders, buttons, transport, bank switching) ----------
    bool surfaceOn = false; int surfaceBank = 0;
    juce::String surfaceDevice;
    std::unique_ptr<juce::MidiOutput> surfaceOut;
    std::atomic<int> surfaceSent { 0 };
    std::map<int, int> surfaceShown;      // what the surface displays: key -> value
    void setSurfaceDevice (const juce::String& id)
    {
        surfaceDevice = id; surfaceOut.reset(); surfaceShown.clear();
        if (id.isNotEmpty()) surfaceOut = juce::MidiOutput::openDevice (id);
        surfaceOn = id.isNotEmpty(); saveSettings();
    }
    Track* surfaceTrack (int strip) { const int i = surfaceBank * 8 + strip; return i >= 0 && i < (int) song.tracks.size() ? &song.tracks[(size_t) i] : nullptr; }
    /** Handles a message from the surface. Returns true if it was one of its messages. */
    bool surfaceMessage (const juce::MidiMessage& m)
    {
        if (m.isPitchWheel() && m.getChannel() >= 1 && m.getChannel() <= 8)
        {
            if (auto* t = surfaceTrack (m.getChannel() - 1)) { const float pos = m.getPitchWheelValue() / 16383.0f; t->volume = 1.4f * pos * pos * pos; changed(); }
            return true;
        }
        if (m.isNoteOn() && m.getVelocity() > 0)
        {
            const int n = m.getNoteNumber();
            if (n >= 0x00 && n <= 0x1F)
            {
                auto* t = surfaceTrack (n & 7);
                if (t == nullptr) return true;
                begin();
                switch (n >> 3) { case 0: t->arm = ! t->arm; break; case 1: t->solo = ! t->solo; break; case 2: t->mute = ! t->mute; break; default: selTrack = t->id; break; }
                changed();
                return true;
            }
            switch (n)
            {
                case 0x5B: locate (juce::jmax (0.0, barFloor (position() - 0.01))); return true;
                case 0x5C: locate (barFloor (position()) + song.barBeats()); return true;
                case 0x5D: stop(); return true;
                case 0x5E: play(); return true;
                case 0x5F: toggleArm (selTrack); if (! isPlaying()) startRecordingFromSurface(); return true;
                case 0x2E: surfaceBank = juce::jmax (0, surfaceBank - 1); surfaceShown.clear(); return true;
                case 0x2F: if ((surfaceBank + 1) * 8 < (int) song.tracks.size()) ++surfaceBank; surfaceShown.clear(); return true;
                default: break;
            }
        }
        return false;
    }
    void startRecordingFromSurface() { play(); }
    /** Sends what changed to the surface (fader positions and the lights of arm, solo and mute). Called from the timer. */
    void refreshSurface()
    {
        if (! surfaceOn || surfaceOut == nullptr) return;
        auto put = [this] (int key, int value, const juce::MidiMessage& m) { auto it = surfaceShown.find (key); if (it != surfaceShown.end() && it->second == value) return; surfaceShown[key] = value; surfaceOut->sendMessageNow (m); ++surfaceSent; };
        for (int s = 0; s < 8; ++s)
        {
            auto* t = surfaceTrack (s);
            const int fader = t != nullptr ? (int) std::lround (std::cbrt (juce::jlimit (0.0f, 1.4f, t->volume) / 1.4f) * 16383.0f) : 0;
            put (1000 + s, fader, juce::MidiMessage::pitchWheel (s + 1, fader));
            put (s, t != nullptr && t->arm, juce::MidiMessage::noteOn (1, s, (juce::uint8) (t != nullptr && t->arm ? 127 : 0)));
            put (8 + s, t != nullptr && t->solo, juce::MidiMessage::noteOn (1, 8 + s, (juce::uint8) (t != nullptr && t->solo ? 127 : 0)));
            put (16 + s, t != nullptr && t->mute, juce::MidiMessage::noteOn (1, 16 + s, (juce::uint8) (t != nullptr && t->mute ? 127 : 0)));
        }
        put (0x5E, isPlaying(), juce::MidiMessage::noteOn (1, 0x5E, (juce::uint8) (isPlaying() ? 127 : 0)));
    }

    // ---------- settings ----------
    /** How many processor cores render tracks: 0 = automatic, 1 = one. */
    void setThreads (int n) { engine.setThreads (n); saveSettings(); refresh(); }

    void addRecent (const juce::File& f)
    {
        recentFiles.removeString (f.getFullPathName());
        recentFiles.insert (0, f.getFullPathName());
        while (recentFiles.size() > 12) recentFiles.remove (recentFiles.size() - 1);
        saveSettings();
    }

    /** Every note that will sound on a track, with loops, transposition and the other region settings applied. */
    struct FlatNote { double beat, length; int pitch; juce::uint8 velocity; };
    std::vector<FlatNote> flatten (const Track& t) const
    {
        std::vector<FlatNote> out;
        const auto live = liveRegionsFor (t.id);
        const std::vector<Region>* all = &t.regions; std::vector<Region> combined;
        if (! live.empty()) { combined = t.regions; combined.insert (combined.end(), live.begin(), live.end()); all = &combined; }
        for (auto& r : *all)
        {
            if (r.mute || r.isTake || r.isAudio() || r.length <= 0) continue;
            const double end = r.loop ? loopEnd (t, r) : r.start + r.length;
            for (double base = r.start; base < end - 1.0e-6; base += r.length)
                for (auto& n : r.notes)
                {
                    double st = n.start;
                    if (r.quantize > 0) st = std::round (st / r.quantize) * r.quantize;
                    if (st < 0 || st >= r.length - 1.0e-6 || base + st >= end - 1.0e-6) continue;
                    const double len = juce::jmax (0.02, juce::jmin (n.length, r.length - st, end - base - st));
                    out.push_back ({ base + st, len, juce::jlimit (0, 127, n.pitch + (t.drums ? 0 : r.transpose + song.transpose)),
                                     (juce::uint8) juce::jlimit (1, 127, n.velocity + r.velocity) });
                }
        }
        std::sort (out.begin(), out.end(), [] (const FlatNote& a, const FlatNote& b) { return a.beat < b.beat; });
        return out;
    }

    /** The stretched/pitch-shifted audio for a region, or nullptr while it is being rendered. */
    /** The settings that turn a region's file into what is heard (stretch, pitch, reverse), the same ones playback uses. */
    Stretch::Request stretchRequestFor (const Region& r, const std::shared_ptr<const AudioData>& src, const TempoMap& tmap) const
    {
        const double natural = juce::jmin (src->seconds() - r.offset, r.srcDur > 0 ? r.srcDur : r.durSec);
        const double startSec = tmap.secondsAtBeat (r.start);
        Stretch::Request rq;
        rq.src = src; rq.offsetSec = r.offset; rq.srcDurSec = natural; rq.outDurSec = juce::jmax (0.01, r.durSec); rq.pitchSemitones = r.pitch; rq.preserveFormants = r.formant; rq.reverse = r.reverse;
        if (r.flex && r.srcBpm > 0 && ! r.warps.empty()) rq.srcAt = [tmap, startSec, startBeat = r.start, bpm = r.srcBpm, w = r.warps] (double t) { return warpSrcAt (w, tmap.beatAtSeconds (startSec + t) - startBeat, bpm); };
        else if (r.flex && r.srcBpm > 0) rq.srcAt = [tmap, startSec, startBeat = r.start, bpm = r.srcBpm] (double t) { return (tmap.beatAtSeconds (startSec + t) - startBeat) * 60.0 / bpm; };
        else rq.srcAt = [rate = r.rate] (double t) { return t * rate; };
        return rq;
    }
    std::function<void (int)> onMenuCommand;                 // set by the main window: runs a menu command by its id (the region right-click menu uses it)
    std::shared_ptr<const AudioData> processedAudio (const Region& r, const std::shared_ptr<const AudioData>& src, const TempoMap& tmap)
    {
        const double natural = juce::jmin (src->seconds() - r.offset, r.srcDur > 0 ? r.srcDur : r.durSec);
        const double outDur = juce::jmax (0.01, r.durSec);
        const double startSec = tmap.secondsAtBeat (r.start);
        juce::String key = r.file + "|" + juce::String (r.offset, 4) + "|" + juce::String (natural, 4) + "|" + juce::String (outDur, 4) + "|" + juce::String (r.rate, 5) + "|" + juce::String (r.pitch, 3)
                         + "|" + juce::String ((int) r.formant) + "|" + juce::String ((int) (r.flex && r.srcBpm > 0)) + "|" + juce::String ((int) r.reverse);
        auto rq = stretchRequestFor (r, src, tmap);
        if (r.flex && r.srcBpm > 0)
        {
            // source time follows the song's beats: the audio is pulled onto the grid whatever the tempo does
            key += "|" + juce::String (r.srcBpm, 3) + "|" + juce::String (r.start, 4) + "|" + juce::String::toHexString (mapKey (tmap));
            for (auto& w : r.warps) key += "|w" + juce::String (w.srcSec, 4) + ":" + juce::String (w.beat, 4);
        }
        juce::ignoreUnused (startSec);
        return engine.stretched (key, [rq] { return Stretch::render (rq); });
    }
    static juce::int64 mapKey (const TempoMap& m)
    {
        juce::String k;
        for (double b : { 0.0, 4.0, 16.0, 64.0, 256.0, 1024.0 }) k << juce::String (m.secondsAtBeat (b), 6) << ",";
        return k.hashCode64();
    }

    /** Call after the length of an audio region was changed by dragging its end: brings the audio's own duration in line. */
    void audioLengthEdited (Region& r)
    {
        auto data = engine.audioData (r.file);
        const double fileLeft = data != nullptr ? data->seconds() - r.offset : 1.0e9;
        const auto tm = song.map();
        double outDur = tm.secondsAtBeat (r.start + r.length) - tm.secondsAtBeat (r.start);
        if (r.flex && r.srcBpm > 0)
        {
            double src = r.length * 60.0 / r.srcBpm;
            if (src > fileLeft) { src = fileLeft; r.length = src * r.srcBpm / 60.0; }
            r.srcDur = juce::jmax (0.01, src);
        }
        else
        {
            const double rate = r.rate > 0.01 ? r.rate : 1.0;
            double src = outDur * rate;
            if (src > fileLeft) { src = fileLeft; outDur = src / rate; }
            r.durSec = juce::jmax (0.01, outDur);
            if (r.srcDur > 0 || std::abs (rate - 1.0) > 1.0e-6) r.srcDur = juce::jmax (0.01, src);
        }
    }

    /** Switches a region to follow the project tempo (time-stretch), or back to its own speed. */
    void setRegionFlex (int regionId, bool on, double sourceBpm = 0)
    {
        auto* r = song.region (regionId);
        if (r == nullptr || ! r->isAudio()) return;
        begin();
        if (on)
        {
            const double bpm = sourceBpm > 0 ? sourceBpm : (r->srcBpm > 0 ? r->srcBpm : song.tempo);
            if (r->srcDur <= 0) r->srcDur = r->durSec;
            r->flex = true; r->srcBpm = bpm; r->rate = 1.0;
            r->length = juce::jmax (0.0625, r->srcDur * bpm / 60.0);          // the audio's own length in beats at its tempo
        }
        else
        {
            r->flex = false;
            if (r->srcDur > 0) r->durSec = r->srcDur;
        }
        changed();
    }
    /** Speed (1 = original) and pitch (semitones) of an audio region. */
    void setRegionSpeedPitch (int regionId, double rate, double pitch)
    {
        auto* r = song.region (regionId);
        if (r == nullptr || ! r->isAudio()) return;
        if (r->srcDur <= 0) r->srcDur = r->durSec;
        r->rate = juce::jlimit (0.25, 4.0, rate); r->pitch = juce::jlimit (-36.0, 36.0, pitch);
        changed();
    }
    // ---------- audio editing tools ----------
    /** Cuts an audio region into the parts that are louder than a threshold. Returns how many regions it made (0 = nothing changed). */
    int stripSilence (int regionId, double thresholdDb, double minSilenceMs, double padMs)
    {
        Track* owner = nullptr;
        auto* r = song.region (regionId, &owner);
        if (r == nullptr || ! r->isAudio() || r->processed()) return 0;
        auto data = engine.audioData (r->file);
        if (data == nullptr) return 0;
        const double sr = data->sr;
        const int win = juce::jmax (32, (int) (0.005 * sr));
        const float thr = juce::Decibels::decibelsToGain ((float) thresholdDb);
        const juce::int64 first = (juce::int64) std::llround (r->offset * sr), count = (juce::int64) std::llround (juce::jmin (r->durSec, data->seconds() - r->offset) * sr);
        std::vector<float> a ((size_t) win), b ((size_t) win);
        std::vector<char> loud;
        for (juce::int64 pos = 0; pos < count; pos += win)
        {
            const int n = (int) juce::jmin<juce::int64> (win, count - pos);
            data->copyRange (0, first + pos, n, a.data());
            float mx = 0;
            for (int i = 0; i < n; ++i) mx = juce::jmax (mx, std::abs (a[(size_t) i]));
            if (data->channels > 1) { data->copyRange (1, first + pos, n, b.data()); for (int i = 0; i < n; ++i) mx = juce::jmax (mx, std::abs (b[(size_t) i])); }
            loud.push_back (mx > thr ? 1 : 0);
        }
        const int minGap = juce::jmax (1, (int) (minSilenceMs * 0.001 * sr / win)), pad = (int) (padMs * 0.001 * sr);
        std::vector<std::pair<juce::int64, juce::int64>> segs;
        int i = 0;
        while (i < (int) loud.size())
        {
            if (! loud[(size_t) i]) { ++i; continue; }
            int j = i, lastLoud = i;
            while (j < (int) loud.size() && j - lastLoud < minGap) { if (loud[(size_t) j]) lastLoud = j; ++j; }
            segs.push_back ({ juce::jmax<juce::int64> (0, (juce::int64) i * win - pad), juce::jmin (count, (juce::int64) (lastLoud + 1) * win + pad) });
            i = lastLoud + 1;
        }
        if (segs.empty() || (segs.size() == 1 && segs[0].first == 0 && segs[0].second >= count)) return 0;
        begin();
        const Region base = *r;
        const auto m = song.map();
        const double baseSec = m.secondsAtBeat (base.start);
        std::erase_if (owner->regions, [regionId] (const Region& x) { return x.id == regionId; });
        int made = 0;
        for (auto& sg : segs)
        {
            Region n = base;
            n.id = song.newId();
            n.offset = base.offset + (double) sg.first / sr; n.durSec = juce::jmax (0.01, (double) (sg.second - sg.first) / sr);
            n.start = m.beatAtSeconds (baseSec + (double) sg.first / sr);
            n.fadeIn = n.fadeOut = 0.01;
            n.length = juce::jmax (0.0625, m.beatAtSeconds (baseSec + (double) sg.second / sr) - n.start);
            owner->regions.push_back (n);
            selRegion = n.id; ++made;
        }
        changed();
        return made;
    }

    /** Sets the region's gain so that its loudest sample reaches the target level. Returns the gain in dB (0 if it could not be measured). */
    double normalizeRegion (int regionId, double targetDb = -1.0)
    {
        auto* r = song.region (regionId);
        if (r == nullptr || ! r->isAudio()) return 0;
        auto data = engine.audioData (r->file);
        if (data == nullptr || ! data->peaksReady.load()) return 0;
        const double sr = data->sr;
        const size_t a = (size_t) juce::jmax (0.0, r->offset * sr / AudioData::peakStep), b = juce::jmin (data->peaks.size() - 1, (size_t) ((r->offset + (r->srcDur > 0 ? r->srcDur : r->durSec)) * sr / AudioData::peakStep));
        float peak = 0;
        for (size_t k = a; k <= b && k < data->peaks.size(); ++k) peak = juce::jmax (peak, data->peaks[k]);
        if (peak < 1.0e-5f) return 0;
        begin();
        r->gain = juce::Decibels::decibelsToGain ((float) targetDb) / peak;
        changed();
        return juce::Decibels::gainToDecibels (r->gain);
    }
    void reverseRegion (int regionId)
    {
        if (auto* r = song.region (regionId); r != nullptr && r->isAudio()) { begin(); r->reverse = ! r->reverse; if (r->srcDur <= 0) r->srcDur = r->durSec; changed(); }
    }

    /** Finds the tempo of an audio region and returns it (0 if it could not be found). */
    double detectRegionTempo (int regionId)
    {
        auto* r = song.region (regionId);
        if (r == nullptr || ! r->isAudio()) return 0;
        auto data = engine.audioData (r->file);
        if (data == nullptr) return 0;
        const auto res = Analysis::detectTempo (*data, r->offset, r->offset + (r->srcDur > 0 ? r->srcDur : r->durSec));
        return res.confidence > 0.0 ? res.bpm : 0.0;
    }

    // ---------- Smart Tempo ----------
    /** Makes the song's tempo follow an audio region: finds the region's tempo, sets the song to it and lets the region follow the song from then on.
        Returns the tempo, or 0 if no steady pulse was found. */
    double smartTempoFromRegion (int regionId)
    {
        double bpm = detectRegionTempo (regionId);
        if (bpm < 40.0 || bpm > 240.0) return 0.0;
        while (bpm >= 160.0) bpm *= 0.5;                      // a pulse found at double speed is the same beat; songs mostly lie between 80 and 160
        while (bpm < 80.0) bpm *= 2.0;
        begin();
        song.tempo = std::round (bpm * 10.0) / 10.0;
        song.tempoPoints.clear();
        changed();
        setRegionFlex (regionId, true, song.tempo);
        return song.tempo;
    }
    /** Lets every audio region that is not flexed yet follow the song tempo: each region's own tempo is found and its audio is stretched to the song's. Returns how many regions changed. */
    int flexAllToSongTempo()
    {
        std::vector<std::pair<int, double>> found;
        for (auto& t : song.tracks) for (auto& r : t.regions) if (r.isAudio() && ! r.flex && ! r.isTake)
        {
            double bpm = detectRegionTempo (r.id);
            if (bpm < 40.0) continue;
            while (bpm > song.tempo * 1.5) bpm *= 0.5;            // a pulse found at double or half speed is the same beat
            while (bpm < song.tempo / 1.5 && bpm > 0) bpm *= 2.0;
            found.push_back ({ r.id, bpm });
        }
        for (auto& f : found) setRegionFlex (f.first, true, f.second);
        return (int) found.size();
    }

    /** The key of an audio region (root and major/minor), or a negative root if there is not enough pitched material. */
    Scales::Key detectRegionKey (int regionId)
    {
        Scales::Key none; none.root = -1;
        auto* r = song.region (regionId);
        if (r == nullptr || ! r->isAudio()) return none;
        auto data = engine.audioData (r->file);
        if (data == nullptr) return none;
        const auto w = Analysis::chroma (*data, r->offset, r->offset + (r->srcDur > 0 ? r->srcDur : r->durSec));
        double total = 0; for (double x : w) total += x;
        if (total <= 0) return none;
        return Scales::detect (w);
    }
    /** Writes a melody (one note at a time) found in an audio region to a new instrument track. Returns the number of notes. */
    int audioToMidi (int regionId)
    {
        auto* r = song.region (regionId);
        if (r == nullptr || ! r->isAudio()) return 0;
        auto data = engine.audioData (r->file);
        if (data == nullptr) return 0;
        const double dur = r->srcDur > 0 ? r->srcDur : r->durSec;
        const auto notes = Analysis::monophonicNotes (*data, r->offset, r->offset + dur);
        if (notes.empty()) return 0;
        const auto tm = song.map();
        const double startSec = tm.secondsAtBeat (r->start), regionStart = r->start, name = 0; juce::ignoreUnused (name);
        const auto trackName = r->name + " (MIDI)";
        begin();
        const int id = addTrack (false);
        auto* t = song.track (id);
        t->name = trackName;
        Region mr; mr.id = song.newId(); mr.name = trackName; mr.start = regionStart;
        for (auto& n : notes)
        {
            const double b0 = tm.beatAtSeconds (startSec + (n.startSec - r->offset)) - regionStart, b1 = tm.beatAtSeconds (startSec + (n.startSec - r->offset) + n.durSec) - regionStart;
            mr.notes.push_back ({ song.newId(), n.midi, juce::jmax (0.0, b0), juce::jmax (0.05, b1 - b0), n.velocity });
        }
        mr.length = r->length;
        t->regions.push_back (mr);
        changed();
        return (int) notes.size();
    }

    /** Writes the notes of any audio region, chords and several instruments included, to a new instrument track, with the bundled Basic Pitch network.
        Returns the number of notes, or -1 with a message in `error`. Positions follow the song's tempo map; pitch bends and the like are not kept. */
    int polyToMidi (int regionId, juce::String& error)
    {
        auto* r = song.region (regionId);
        if (r == nullptr || ! r->isAudio()) { error = "Select an audio region first."; return -1; }
        std::unique_ptr<juce::AudioFormatReader> rd (engine.audioFormats.createReaderFor (juce::File (r->file)));
        if (rd == nullptr) { error = "The audio could not be read."; return -1; }
        const auto start = (juce::int64) (r->offset * rd->sampleRate);
        const auto frames = (int) juce::jmin<juce::int64> (rd->lengthInSamples - start, (juce::int64) (juce::jmin (600.0, r->srcDur > 0 ? r->srcDur : r->durSec) * rd->sampleRate));
        if (frames < 4096) { error = "The audio is too short to transcribe."; return -1; }
        juce::AudioBuffer<float> in ((int) juce::jmax (1u, rd->numChannels), frames);
        rd->read (&in, 0, frames, start, true, true);
        std::vector<Transcribe::NoteEvent> found;
        if (! Transcribe::transcribe (in, rd->sampleRate, found, [] (float) { return true; }, error)) return -1;
        if (found.empty()) { error = "No notes were found in that audio."; return -1; }
        const auto tm = song.map();
        const double startSec = tm.secondsAtBeat (r->start), regionStart = r->start;
        const auto trackName = r->name + " (MIDI)";
        begin();
        const int id = addTrack (false);
        auto* t = song.track (id);
        t->name = trackName;
        Region mr; mr.id = song.newId(); mr.name = trackName; mr.start = regionStart;
        for (auto& n : found)
        {
            const double b0 = tm.beatAtSeconds (startSec + n.startSec) - regionStart, b1 = tm.beatAtSeconds (startSec + n.endSec) - regionStart;
            mr.notes.push_back ({ song.newId(), n.pitch, juce::jmax (0.0, b0), juce::jmax (0.05, b1 - b0), juce::jlimit (1, 127, (int) std::lround (127.0f * n.amplitude)) });
        }
        mr.length = r->length;
        t->regions.push_back (mr);
        changed();
        return (int) found.size();
    }

    /** Fills the chord track from the harmony of an audio region: one chord per bar, chosen from triads and sevenths. Returns the number of chords written. */
    int detectChordsFromRegion (int regionId)
    {
        auto* r = song.region (regionId);
        if (r == nullptr || ! r->isAudio()) return 0;
        auto data = engine.audioData (r->file);
        if (data == nullptr) return 0;
        const auto tm = song.map();
        const double barSec = tm.secondsAtBeat (r->start + song.barBeats()) - tm.secondsAtBeat (r->start);
        if (barSec < 0.5) return 0;
        const double dur = r->srcDur > 0 ? r->srcDur : r->durSec;
        struct Found { double beat; int root, quality; };
        std::vector<Found> found;
        const int qs[] = { 0, 1, 2, 3, 4 };
        for (int bar = 0; (bar + 1) * barSec <= dur + 0.01; ++bar)
        {
            const auto w = Analysis::chroma (*data, r->offset + bar * barSec, r->offset + (bar + 1) * barSec);
            double norm = 0; for (double x : w) norm += x * x;
            if (norm <= 0) continue;
            norm = std::sqrt (norm);
            double best = 0; int bestRoot = -1, bestQ = 0;
            for (int root = 0; root < 12; ++root)
                for (int q : qs)
                {
                    const auto& ql = Chords::qualities[q];
                    double dot = 0, tn = 0;
                    for (int k = 0; k < ql.n; ++k) { dot += w[(size_t) ((root + ql.iv[k]) % 12)] * (k == 0 ? 1.2 : 1.0); tn += 1.0; }
                    const double score = dot / (norm * std::sqrt (tn)) - (ql.n > 3 ? 0.04 : 0.0);
                    if (score > best) { best = score; bestRoot = root; bestQ = q; }
                }
            if (bestRoot >= 0 && best > 0.55) found.push_back ({ r->start + bar * song.barBeats(), bestRoot, bestQ });
        }
        if (found.empty()) return 0;
        begin();
        int written = 0;
        for (size_t k = 0; k < found.size(); ++k)
        {
            if (k > 0 && found[k].root == found[k - 1].root && found[k].quality == found[k - 1].quality) continue;      // no change of chord
            bool replaced = false;
            for (auto& c : song.chords) if (std::abs (c.beat - found[k].beat) < 1.0e-6) { c.root = found[k].root; c.quality = found[k].quality; replaced = true; }
            if (! replaced) song.chords.push_back ({ found[k].beat, found[k].root, found[k].quality });
            ++written;
        }
        std::sort (song.chords.begin(), song.chords.end(), [] (const Chord& a, const Chord& b) { return a.beat < b.beat; });
        changed();
        return written;
    }

    /** Sets the song's key from the audio of a region. Returns false if no key was found. */
    bool setKeyFromRegion (int regionId)
    {
        const auto k = detectRegionKey (regionId);
        if (k.root < 0) return false;
        begin(); song.key = k.root; song.minor = k.minor; changed();
        return true;
    }

    /** Controller, pitch-bend and aftertouch events of a track, with loops applied. */
    std::vector<SeqCtrl> flattenCtrl (const Track& t) const
    {
        std::vector<SeqCtrl> out;
        const auto live = liveRegionsFor (t.id);
        const std::vector<Region>* all = &t.regions; std::vector<Region> combined;
        if (! live.empty()) { combined = t.regions; combined.insert (combined.end(), live.begin(), live.end()); all = &combined; }
        for (auto& r : *all)
        {
            if (r.mute || r.isTake || r.isAudio() || r.length <= 0 || r.ctrl.empty()) continue;
            const double end = r.loop ? loopEnd (t, r) : r.start + r.length;
            for (double base = r.start; base < end - 1.0e-6; base += r.length)
                for (auto& c : r.ctrl)
                    if (c.beat >= 0 && c.beat < r.length - 1.0e-6 && base + c.beat < end - 1.0e-6) out.push_back ({ base + c.beat, c.type, c.number, c.value });
        }
        std::stable_sort (out.begin(), out.end(), [] (const SeqCtrl& a, const SeqCtrl& b) { return a.beat < b.beat; });
        return out;
    }

    /** Sets a controller value at a position in a MIDI region (replacing what is at that exact position). */
    void setCtrl (int regionId, int type, int number, double beat, int value)
    {
        auto* r = song.region (regionId);
        if (r == nullptr || r->isAudio()) return;
        for (auto& c : r->ctrl) if (c.type == type && c.number == number && std::abs (c.beat - beat) < 1.0e-6) { c.value = value; return; }
        r->ctrl.push_back ({ type, number, beat, value });
        std::stable_sort (r->ctrl.begin(), r->ctrl.end(), [] (const CtrlEvent& a, const CtrlEvent& b) { return a.beat < b.beat; });
    }
    void eraseCtrl (int regionId, int type, int number, double b0, double b1)
    {
        if (auto* r = song.region (regionId))
            std::erase_if (r->ctrl, [=] (const CtrlEvent& c) { return c.type == type && c.number == number && c.beat >= b0 - 1.0e-6 && c.beat <= b1 + 1.0e-6; });
    }

    /** A controller, pitch-bend or aftertouch message from a keyboard: played live, and recorded when recording. */
    void liveController (const juce::MidiMessage& m)
    {
        int type = -1, number = 0, value = 0;
        if (m.isController()) { type = CtrlEvent::CC; number = m.getControllerNumber(); value = m.getControllerValue(); }
        else if (m.isPitchWheel()) { type = CtrlEvent::PitchBend; value = m.getPitchWheelValue(); }
        else if (m.isChannelPressure()) { type = CtrlEvent::ChannelPressure; value = m.getChannelPressureValue(); }
        else if (m.isAftertouch()) { type = CtrlEvent::PolyPressure; number = m.getNoteNumber(); value = m.getAfterTouchValue(); }
        else return;
        for (int id : liveTargets())
        {
            if (auto* s = engine.source (id))
            {
                auto msg = m; msg.setChannel (s->channel());
                s->addLive (msg);
            }
            if (! recording || recAudio || ! isPlaying()) continue;
            for (auto& mr : midiRecs)
            {
                if (mr.trackId != id || mr.regions.empty()) continue;
                const double beat = position();
                if (song.punchOn && (beat < song.punchIn || beat >= song.punchOut)) continue;
                const int pass = recLoop ? juce::jmax (0, engine.transport.cycleWraps.load() - recBaseWraps) : 0;
                while ((int) mr.regions.size() <= pass) { if (auto* tr = song.track (id)) mr.regions.push_back (newMidiTake (*tr, (int) mr.regions.size())); else break; }
                if ((int) mr.regions.size() <= pass) continue;
                auto* r = song.region (mr.regions[(size_t) pass]);
                if (r == nullptr) continue;
                const double rel = beat - r->start;
                if (rel < 0) continue;
                auto& last = lastCtrl[type * 1000 + number];
                if (std::abs (rel - last.first) < 1.0 / 48.0 && std::abs (value - last.second) < (type == CtrlEvent::PitchBend ? 96 : 2)) continue;     // thin out streams
                last = { rel, value };
                r->ctrl.push_back ({ type, number, rel, value });
            }
        }
    }

    void pushToEngine()
    {
        auto& tr = engine.transport;
        tr.bpm = song.tempo; tr.cycleOn = song.cycleOn; tr.cycleStart = song.cycleStart; tr.cycleEnd = song.cycleEnd;
        tr.metronome = song.metronome || countingIn;
        const auto tmap = std::make_shared<const TempoMap> (song.map());
        tr.setTempoMap (tmap);
        engine.masterGain = song.master;
        std::vector<Engine::ParamLane> lanes;
        for (auto& t : song.tracks)
        {
            if (auto* st = engine.strip (t.id))
            {
                { float v = 1.0f; if (t.vca != 0) if (auto* vm = song.track (t.vca)) v = vm->volume; st->vcaMul = v; }
                st->gain = t.volume; st->pan = t.pan; st->muted = ! song.audible (t); st->mono = ! t.stereo;
                auto curve = [&t] (const std::vector<AutoPoint>& pts, int lane) -> std::shared_ptr<const AutoCurve>
                {
                    // the track's own points plus the automation that sits on its regions (which moves with them)
                    std::vector<AutoPoint> all = pts;
                    for (auto& r : t.regions) for (auto& p : (lane == 0 ? r.volAuto : r.panAuto)) all.push_back ({ r.start + p.beat, p.value });
                    if (all.empty() || ! t.autoRead) return nullptr;
                    std::stable_sort (all.begin(), all.end(), [] (const AutoPoint& a, const AutoPoint& b) { return a.beat < b.beat; });
                    auto c = std::make_shared<AutoCurve>();
                    for (auto& pt : all) c->pts.push_back ({ pt.beat, pt.value });
                    return c;
                };
                st->setAutomation (curve (t.volAuto, 0), curve (t.panAuto, 1));
                if (t.autoRead)
                    for (auto& pa : t.paramAuto)
                    {
                        if (pa.pts.empty()) continue;
                        auto* proc = engine.slotProcessor (t.id, pa.slot);
                        if (proc == nullptr || pa.index < 0 || pa.index >= proc->getParameters().size()) continue;
                        lanes.push_back ({ proc->getParameters()[pa.index], curve (pa.pts, 2) });
                    }
            }
            for (int i = 0; i < (int) t.fx.size(); ++i) { engine.setBypass (t.id, i, t.fx[(size_t) i].bypass); engine.setSidechain (t.id, i, t.fx[(size_t) i].sidechain); }
            if (auto* src = engine.source (t.id))
            {
                if (t.soundBank.isNotEmpty() && ! t.hasInstrument && engine.bankOf (t.id) != t.soundBank) engine.setSoundBank (t.id, juce::File (t.soundBank));
                src->setProgram (t.drums ? 0 : t.program, t.drums);
                src->fx.arpOn = t.arpOn; src->fx.pattern = t.arpPattern; src->fx.rate = (float) t.arpRate; src->fx.octaves = t.arpOctaves; src->fx.gate = t.arpGate;
                src->fx.chordOn = t.chordOn; src->fx.chordType = t.chordType; src->fx.transpose = t.midiTranspose;
                auto seq = std::make_shared<TrackSeq>();
                for (auto& e : flatten (t)) seq->events.push_back ({ e.beat, e.length, (juce::uint8) e.pitch, e.velocity });
                seq->ctrl = flattenCtrl (t);
                src->setSequence (seq);
            }
            if (auto* a = engine.audioSource (t.id))
            {
                a->monitor = t.monitor; a->input = t.input;
                auto seq = std::make_shared<AudioSeq>();
                const auto liveAudio = liveRegionsFor (t.id);
                const std::vector<Region>* allAudio = &t.regions; std::vector<Region> combinedAudio;
                if (! liveAudio.empty()) { combinedAudio = t.regions; combinedAudio.insert (combinedAudio.end(), liveAudio.begin(), liveAudio.end()); allAudio = &combinedAudio; }
                for (auto& r : *allAudio)
                {
                    if (! r.isAudio() || r.mute || r.isTake || r.length <= 0) continue;
                    auto data = engine.audioData (r.file);
                    double clipOffset = r.offset;
                    if (data != nullptr && r.processed()) { data = processedAudio (r, data, *tmap); clipOffset = 0; if (data == nullptr) continue; }       // still rendering: silent until ready
                    const double end = r.loop ? loopEnd (t, r) : r.start + r.length;
                    for (double base = r.start; base < end - 1.0e-6; base += r.length)
                    {
                        const double endBeat = juce::jmin (base + r.length, end);
                        const double startSec = tmap->secondsAtBeat (base), endSec = tmap->secondsAtBeat (endBeat);
                        const double natural = r.durSec > 0 ? r.durSec : endSec - startSec;
                        const double fi = juce::jmax (0.0, tmap->secondsAtBeat (base + r.fadeIn) - startSec), fo = juce::jmax (0.0, endSec - tmap->secondsAtBeat (endBeat - r.fadeOut));
                        AudioClip clip { base, endBeat, startSec, juce::jmin (natural, endSec - startSec + 1.0e-6), clipOffset, fi, fo, data, r.gain, nullptr };
                        if (! r.gainEnv.empty())
                        {
                            auto env = std::make_shared<std::vector<std::pair<double, float>>>();
                            for (auto& gp : r.gainEnv) env->push_back ({ juce::jmax (0.0, tmap->secondsAtBeat (base + gp.beat) - startSec), gp.gain });
                            std::sort (env->begin(), env->end(), [] (auto& a, auto& b) { return a.first < b.first; });
                            clip.env = env;
                        }
                        seq->clips.push_back (clip);
                    }
                }
                if (song.autoCrossfade)                          // regions that overlap blend into each other
                {
                    std::sort (seq->clips.begin(), seq->clips.end(), [] (const AudioClip& x, const AudioClip& y) { return x.startSec < y.startSec; });
                    for (size_t i = 0; i < seq->clips.size(); ++i)
                        for (size_t j = i + 1; j < seq->clips.size(); ++j)
                        {
                            auto& x = seq->clips[i]; auto& y = seq->clips[j];
                            const double xEnd = x.startSec + x.durSec;
                            if (y.startSec >= xEnd) break;
                            if (y.startSec > x.startSec && xEnd < y.startSec + y.durSec)
                            {
                                const double ov = xEnd - y.startSec;
                                x.fadeOutSec = juce::jmax (x.fadeOutSec, ov); y.fadeInSec = juce::jmax (y.fadeInSec, ov);
                            }
                        }
                }
                a->setSequence (seq);
            }
        }
        {
            std::set<std::pair<int, int>> automated;
            for (auto& t : song.tracks) if (t.autoRead) for (auto& sa : t.sendAuto) if (! sa.pts.empty()) automated.insert ({ t.id, sa.bus });
            engine.setSendsAutomated (automated);
        }
        for (auto& t : song.tracks)
        {
            engine.setSends (t.id, t.sends); engine.setOutput (t.id, t.output);
            if (t.autoRead)
                for (auto& sa : t.sendAuto)
                    if (! sa.pts.empty())
                        if (auto* sp = engine.sendParam (t.id, sa.bus))
                        {
                            auto c = std::make_shared<AutoCurve>();
                            for (auto& pt : sa.pts) c->pts.push_back ({ pt.beat, pt.value });
                            lanes.push_back ({ sp, c });
                        }
            if (t.kind == Track::Instrument) engine.setTrackMidiOut (t.id, t.midiOutDevice, t.midiOutChannel);
        }
        engine.setClockDevice ((song.clockOn || song.mtcOn) ? song.clockDevice : juce::String(), song.clockOn, song.mtcOn);
        for (int i = 0; i < (int) song.masterFx.size(); ++i) { engine.setBypass (Engine::masterId, i, song.masterFx[(size_t) i].bypass); engine.setSidechain (Engine::masterId, i, song.masterFx[(size_t) i].sidechain); }
        engine.setParamAutomation (std::move (lanes));
        syncParamRecorders();
    }

private:
    std::vector<Song> undoStack, redoStack;
    std::vector<size_t> undoSizes;
    struct Held { int track; double beat; double ms; int velocity; int wraps; };
    std::map<int, std::vector<Held>> held;
    struct Captured { int track, pitch; double onMs, offMs; int velocity; };
    std::vector<Captured> captured;
    struct MidiRec { int trackId = 0; std::vector<int> regions; };       // one region per pass of a loop recording
    struct AudioRec { int trackId, regionId; juce::File file; };
    std::vector<MidiRec> midiRecs;
    std::vector<AudioRec> audioRecs;
    bool recGrow = false, recAudio = false, countingIn = false, recLoop = false;
    double recStart = 0, recLength = 0;
    int recBaseWraps = 0;
    double countInEnd = 0;
    juce::StringArray knownMidi;
    int midiPollTicks = 0, autosaveTicks = 0;
    std::map<int, std::pair<double, int>> lastCtrl;
    Region clipboard; int clipboardKind = 0; bool hasClipboard = false;
    std::vector<Note> noteClipboard;
    std::vector<double> taps; double lastTap = 0;

public:
    static juce::File settingsFile() { return Engine::dataDir().getChildFile ("settings.json"); }
    juce::String lastCrashNotice;
    juce::String lastAnnouncement;
    /** Says something to a screen reader (and keeps the last text, for tests). */
    // ---------- window layout (kept between runs) and the arrangement tool ----------
    int uiInspectorW = 235, uiLibraryW = 450, uiLowerH = 0, uiHeaderW = 325, uiTrackH = 65;
    bool inspQuickOpen = false, inspRegionOpen = false, inspTrackOpen = false, inspFxOpen = false;      // which Inspector sections are expanded
    int arrTool = 0;                                   // 0 pointer, 1 scissors, 2 glue, 3 eraser, 4 mute, 5 pencil, 6 slip
    bool rippleMode = false;                           // deleting or shortening a region pulls the later regions of the track in with it
    static const char* toolName (int t) { static const char* n[] = { "Pointer", "Scissors", "Glue", "Eraser", "Mute", "Pencil", "Slip" }; return n[juce::jlimit (0, 6, t)]; }
    void saveLayout() { saveSettings(); }
    int countKindForMenu (int kind) const { int n = 0; for (auto& t : song.tracks) n += t.kind == kind; return n; }
    /** Stops playback where it is (the playhead is not sent back). */
    void pausePlayback() { if (! isPlaying()) return; if (recording) endRecording(); engine.transport.playing = false; refresh(); }

    /** A sample-level edit of part of an audio region's file, written to a new file so that the original stays as it was.
        from and to are seconds from the start of what the region plays. op: 0 silence, 1 fade in, 2 fade out, 3 gain (param dB), 4 invert polarity, 5 normalise. */
    bool editAudioRange (int regionId, double from, double to, int op, double param)
    {
        auto* r = song.region (regionId);
        if (r == nullptr || ! r->isAudio() || to <= from) return false;
        std::unique_ptr<juce::AudioFormatReader> rd (engine.audioFormats.createReaderFor (juce::File (r->file)));
        if (rd == nullptr) return false;
        const double sr = rd->sampleRate;
        const juce::int64 a = juce::jlimit<juce::int64> (0, rd->lengthInSamples, (juce::int64) std::llround ((r->offset + from) * sr)), b = juce::jlimit<juce::int64> (0, rd->lengthInSamples, (juce::int64) std::llround ((r->offset + to) * sr));
        if (b <= a) return false;
        const int chs = (int) juce::jmin<unsigned int> (2, rd->numChannels);
        float gain = 1.0f;
        if (op == 3) gain = juce::Decibels::decibelsToGain ((float) param);
        if (op == 5)
        {
            float peak = 0; juce::AudioBuffer<float> t (chs, 16384);
            for (juce::int64 p = a; p < b; p += 16384) { const int n = (int) juce::jmin<juce::int64> (16384, b - p); rd->read (&t, 0, n, p, true, true); for (int c = 0; c < chs; ++c) peak = juce::jmax (peak, t.getMagnitude (c, 0, n)); }
            if (peak < 1.0e-6f) return false;
            gain = juce::Decibels::decibelsToGain (-1.0f) / peak;
        }
        const auto dir = projectFile.existsAsFile() ? projectFile.getSiblingFile (projectFile.getFileNameWithoutExtension() + " Audio") : Engine::dataDir().getChildFile ("Edited");
        dir.createDirectory();
        auto base = juce::File (r->file).getFileNameWithoutExtension().upToFirstOccurrenceOf (" (edited", false, false);
        juce::File out;
        for (int n = 1; n < 10000; ++n) { out = dir.getChildFile (base + " (edited " + juce::String (n) + ").wav"); if (! out.exists()) break; }
        std::unique_ptr<juce::OutputStream> os (out.createOutputStream());
        if (os == nullptr) return false;
        juce::WavAudioFormat wav;
        const bool isFloat = rd->usesFloatingPointData;
        auto opts = juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (chs).withBitsPerSample (isFloat ? 32 : 24);
        if (isFloat) opts = opts.withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);
        std::unique_ptr<juce::AudioFormatWriter> wr (wav.createWriterFor (os, opts));
        if (wr == nullptr) return false;
        juce::AudioBuffer<float> buf (chs, 16384);
        for (juce::int64 p = 0; p < rd->lengthInSamples; p += 16384)
        {
            const int n = (int) juce::jmin<juce::int64> (16384, rd->lengthInSamples - p);
            rd->read (&buf, 0, n, p, true, true);
            for (int i = 0; i < n; ++i)
            {
                const juce::int64 pos = p + i;
                if (pos < a || pos >= b) continue;
                const float f = (float) (pos - a) / (float) juce::jmax<juce::int64> (1, b - a - 1);
                float g = 1.0f;
                switch (op) { case 0: g = 0.0f; break; case 1: g = f; break; case 2: g = 1.0f - f; break; case 3: case 5: g = gain; break; case 4: g = -1.0f; break; default: break; }
                for (int c = 0; c < chs; ++c) buf.setSample (c, i, buf.getSample (c, i) * g);
            }
            if (! wr->writeFromAudioSampleBuffer (buf, 0, n)) return false;
        }
        wr.reset();
        begin();
        r->file = out.getFullPathName();
        changed();
        return true;
    }
    /** Keeps only part of an audio region (seconds from the start of what it plays). Not for stretched regions. */
    bool trimAudioRegionToSeconds (int regionId, double from, double to)
    {
        auto* r = song.region (regionId);
        if (r == nullptr || ! r->isAudio() || to <= from + 0.001 || std::abs (r->rate - 1.0) > 1.0e-6 || r->flex) return false;
        const auto tm = song.map();
        const double s0 = tm.secondsAtBeat (r->start);
        const double lo = juce::jmin (from, to), hi = juce::jmax (from, to);
        begin();
        r->start = tm.beatAtSeconds (s0 + lo);
        r->offset += lo;
        r->durSec = hi - lo; if (r->srcDur > 0) r->srcDur = hi - lo;
        r->fadeIn = 0; r->fadeOut = 0;
        changed();
        return true;
    }

    void announce (const juce::String& text)
    {
        lastAnnouncement = text;
        if (! announcementsOn) return;
        juce::AccessibilityHandler::postAnnouncement (text, juce::AccessibilityHandler::AnnouncementPriority::medium);
    }
    bool announcementsOn = true;
    int a11yTicks = 0;
    std::function<void (int, int)> onTunePitch;               // region id, mode (0 nearest semitone, 1 song key): set by the main window
    std::function<void (int)> onSplitStems;                  // set by the main window: starts the AI stem separation of an audio region (with a progress window)
    std::function<void()> onA11yTick;                        // set by the main window: refreshes the screen-reader proxies about five times a second

    // ---------- plain-language descriptions, for screen readers and for the status command ----------
    juce::String positionText (double beat) const
    {
        const auto tm = song.map();
        const int bar = tm.barAt (juce::jmax (0.0, beat));
        const double inBar = juce::jmax (0.0, beat) - tm.barStart (bar), unit = tm.unitAt (tm.barStart (bar) + 1.0e-6);
        return "bar " + juce::String (bar + 1) + " beat " + juce::String ((int) std::floor (inBar / unit + 1.0e-6) + 1);
    }
    static juce::String dbWords (float gain) { return gain <= 0.0001f ? juce::String ("minus infinity decibels") : juce::String (juce::Decibels::gainToDecibels (gain), 1) + " decibels"; }
    juce::String trackWords (const Track& t) const
    {
        int idx = 0; for (size_t i = 0; i < song.tracks.size(); ++i) if (song.tracks[i].id == t.id) idx = (int) i + 1;
        juce::String s = "Track " + juce::String (idx) + ", " + t.name + ", " + (t.kind == Track::Audio ? "audio track" : t.kind == Track::Bus ? (t.isVca ? "VCA" : "bus") : (t.drums ? "drum track" : "instrument track"));
        s << ", volume " << dbWords (t.volume);
        if (t.mute) s << ", muted"; if (t.solo) s << ", soloed"; if (t.arm) s << ", record enabled";
        return s;
    }
    juce::String regionWords (const Region& r, const Track* owner) const
    {
        const auto tm = song.map();
        juce::String s = (r.name.isNotEmpty() ? r.name : juce::String (r.isAudio() ? "Audio region" : "MIDI region")) + (owner != nullptr ? " on " + owner->name : juce::String())
                       + ", from " + positionText (r.start) + " to " + positionText (r.start + r.length);
        if (! r.isAudio()) s << ", " << (int) r.notes.size() << (r.notes.size() == 1 ? " note" : " notes");
        if (r.mute) s << ", muted";
        juce::ignoreUnused (tm);
        return s;
    }
    juce::String noteWords (const Note& n) const
    {
        const double len = n.length;
        return juce::MidiMessage::getMidiNoteName (n.pitch, true, true, 3) + " at " + positionText (n.start + (notesRegion() != nullptr ? notesRegion()->start : 0.0))
             + ", length " + juce::String (len, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + (std::abs (len - 1.0) < 1.0e-6 ? " beat" : " beats") + ", velocity " + juce::String (n.velocity);
    }
    const Region* notesRegion() const { auto* r = const_cast<AppState*> (this)->song.region (editRegion); return r != nullptr && ! r->isAudio() && r->player == 0 ? r : nullptr; }
    juce::String statusWords() const
    {
        juce::String s = juce::String (isPlaying() ? (recording ? "Recording" : "Playing") : "Stopped") + " at " + positionText (position())
                       + ". Tempo " + juce::String (song.map().bpmAtBeat (position()), 1) + ", " + juce::String (song.map().numAt (position())) + " over " + juce::String (song.map().denAt (position()))
                       + ", key " + Chords::keyName (song.key, song.minor) + ". " + juce::String ((int) song.tracks.size()) + " tracks.";
        if (auto* t = const_cast<AppState*> (this)->selectedTrack()) s << " Selected: " << trackWords (*t) << ".";
        if (auto* r = const_cast<AppState*> (this)->song.region (selRegion)) { Track* o = nullptr; const_cast<AppState*> (this)->song.region (selRegion, &o); s << " Region: " << regionWords (*r, o) << "."; }
        return s;
    }
    void speakStatus() { announce (statusWords()); }
    /** Moves the region selection to the next (or previous) region on the selected track, in time order. */
    bool selectRelativeRegion (int dir)
    {
        auto* t = selectedTrack();
        if (t == nullptr) return false;
        std::vector<const Region*> rs; for (auto& r : t->regions) if (! r.isTake) rs.push_back (&r);
        if (rs.empty()) { announce ("No regions on " + t->name); return false; }
        std::sort (rs.begin(), rs.end(), [] (const Region* a, const Region* b) { return a->start < b->start; });
        int cur = -1; for (size_t i = 0; i < rs.size(); ++i) if (rs[i]->id == selRegion) cur = (int) i;
        int next = cur < 0 ? (dir > 0 ? 0 : (int) rs.size() - 1) : cur + dir;
        if (next < 0 || next >= (int) rs.size()) { announce (dir > 0 ? "Last region" : "First region"); return false; }
        selRegion = editRegion = rs[(size_t) next]->id; selNotes.clear(); selNote = 0;
        locate (rs[(size_t) next]->start);
        refresh();
        return true;
    }
    /** Moves the note selection to the next (or previous) note of the region being edited, in time order. */
    bool selectRelativeNote (int dir)
    {
        auto* r = const_cast<Region*> (notesRegion());
        if (r == nullptr || r->notes.empty()) { announce ("No notes to move through"); return false; }
        std::vector<const Note*> ns; for (auto& n : r->notes) ns.push_back (&n);
        std::sort (ns.begin(), ns.end(), [] (const Note* a, const Note* b) { return a->start < b->start || (a->start == b->start && a->pitch < b->pitch); });
        int cur = -1; for (size_t i = 0; i < ns.size(); ++i) if (ns[i]->id == selNote) cur = (int) i;
        int next = cur < 0 ? (dir > 0 ? 0 : (int) ns.size() - 1) : cur + dir;
        if (next < 0 || next >= (int) ns.size()) { announce (dir > 0 ? "Last note" : "First note"); return false; }
        selectNote (ns[(size_t) next]->id, false);
        announce (noteWords (*ns[(size_t) next]));
        return true;
    }

    // what was said last time, so that only changes are spoken
    struct AnnSnap { int sel = -1, region = -1, note = -1, tracks = -1; bool play = false, rec = false, cycle = false, metro = false, mute = false, solo = false, arm = false; double tempo = 0; };
    AnnSnap annPrev; bool annStarted = false; double annTempoChangedAt = 0; double annTempoPending = 0;
    void announceChanges()
    {
        AnnSnap c;
        c.sel = selTrack; c.region = selRegion; c.note = selNote; c.tracks = (int) song.tracks.size(); c.play = isPlaying(); c.rec = recording; c.cycle = song.cycleOn; c.metro = song.metronome; c.tempo = song.tempo;
        const Track* t = song.track (selTrack);
        if (t != nullptr) { c.mute = t->mute; c.solo = t->solo; c.arm = t->arm; }
        if (! annStarted) { annPrev = c; annStarted = true; return; }
        juce::StringArray say;
        if (c.tracks != annPrev.tracks) say.add (juce::String (c.tracks) + (c.tracks == 1 ? " track" : " tracks"));
        if (c.sel != annPrev.sel && t != nullptr) say.add (trackWords (*t));
        else if (t != nullptr)
        {
            if (c.mute != annPrev.mute) say.add (t->name + (c.mute ? " muted" : " unmuted"));
            if (c.solo != annPrev.solo) say.add (t->name + (c.solo ? " soloed" : " solo off"));
            if (c.arm != annPrev.arm) say.add (t->name + (c.arm ? " record enabled" : " record disabled"));
        }
        if (c.region != annPrev.region && c.region != 0) { Track* o = nullptr; if (auto* r = song.region (c.region, &o)) say.add (regionWords (*r, o)); }
        if (c.note != annPrev.note && c.note != 0 && notesRegion() != nullptr) for (auto& n : notesRegion()->notes) if (n.id == c.note) say.add (noteWords (n));
        if (c.rec != annPrev.rec) say.add (c.rec ? "Recording" : (c.play ? "Recording stopped" : juce::String()));
        else if (c.play != annPrev.play) say.add (c.play ? "Playing" : "Stopped at " + positionText (position()));
        if (c.cycle != annPrev.cycle) say.add (c.cycle ? "Cycle on" : "Cycle off");
        if (c.metro != annPrev.metro) say.add (c.metro ? "Metronome on" : "Metronome off");
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (std::abs (c.tempo - annPrev.tempo) > 1.0e-6) { annTempoChangedAt = now; annTempoPending = c.tempo; }
        if (annTempoPending > 0 && now - annTempoChangedAt > 500.0) { say.add ("Tempo " + juce::String (annTempoPending, 1)); annTempoPending = 0; }
        say.removeEmptyStrings();
        annPrev = c;
        if (! say.isEmpty()) announce (say.joinIntoString (". "));
    }
    void setSandboxPlugins (bool on) { engine.sandboxPlugins = on; sandboxChosen = true; saveSettings(); }
    juce::StringArray loopFolders;                       // folders added to the loop browser
    void addLoopFolder (const juce::File& f) { loopFolders.addIfNotAlreadyThere (f.getFullPathName()); saveSettings(); }
    bool sandboxChosen = false;      // false: plug-ins run inside the app (their windows are the app's own, shortcuts and menus keep working); true: the user picked one way or the other

    // ---------- screensets: nine remembered arrangements of the panes (and the size of the main window) ----------
    struct Screenset { bool set = false, library = false, inspector = true, automation = false, global = true; int bottom = 1; int x = 0, y = 0, w = 0, h = 0; };
    Screenset screensets[9];
    void saveScreenset (int i)
    {
        if (i < 0 || i > 8) return;
        screensets[i] = { true, showLibrary, showInspector, showAutomation, showGlobal, (int) bottom, 0, 0, 0, 0 };
        if (auto* w = juce::TopLevelWindow::getNumTopLevelWindows() > 0 ? juce::TopLevelWindow::getTopLevelWindow (0) : nullptr) { auto b = w->getBounds(); screensets[i].x = b.getX(); screensets[i].y = b.getY(); screensets[i].w = b.getWidth(); screensets[i].h = b.getHeight(); }
        saveSettings();
    }
    bool recallScreenset (int i)
    {
        if (i < 0 || i > 8 || ! screensets[i].set) return false;
        const auto& s = screensets[i];
        showLibrary = s.library; showInspector = s.inspector; showAutomation = s.automation; showGlobal = s.global; bottom = (BottomPane) s.bottom;
        if (s.w > 200 && s.h > 150 && juce::TopLevelWindow::getNumTopLevelWindows() > 0) juce::TopLevelWindow::getTopLevelWindow (0)->setBounds (s.x, s.y, s.w, s.h);
        refresh();
        return true;
    }

    // ---------- track stacks ----------
    const Track* trackC (int id) const { if (id == 0) return nullptr; for (auto& t : song.tracks) if (t.id == id) return &t; return nullptr; }
    /** A track is hidden while a stack that contains it (at any depth) is closed. */
    bool trackHidden (const Track& t) const
    {
        if (t.hidden && ! showHiddenTracks) return true;
        int guard = 0;
        for (const Track* p = trackC (t.parent); p != nullptr && guard < 16; p = trackC (p->parent), ++guard)
            if (p->isStack && ! p->stackOpen) return true;
        return false;
    }
    /** The row (0 = top) a track is drawn in, or -1 while it is hidden inside a closed stack. */
    int rowOfIndex (int index) const
    {
        int row = 0;
        for (int i = 0; i < (int) song.tracks.size(); ++i)
        {
            if (trackHidden (song.tracks[(size_t) i])) { if (i == index) return -1; continue; }
            if (i == index) return row;
            ++row;
        }
        return -1;
    }
    /** The track index drawn in a row, or -1 if there is none. */
    int indexOfRow (int row) const
    {
        int r = 0;
        for (int i = 0; i < (int) song.tracks.size(); ++i)
        {
            if (trackHidden (song.tracks[(size_t) i])) continue;
            if (r == row) return i;
            ++r;
        }
        return -1;
    }
    int visibleRowCount() const { int n = 0; for (auto& t : song.tracks) if (! trackHidden (t)) ++n; return n; }
    int stackDepth (const Track& t) const { int d = 0; for (const Track* p = trackC (t.parent); p != nullptr && d < 16; p = trackC (p->parent)) ++d; return d; }
    std::vector<int> stackMembers (int stackId) const { std::vector<int> v; for (auto& t : song.tracks) if (t.parent == stackId) v.push_back (t.id); return v; }

    /** Puts the tracks in a new stack, which is drawn above them. A summing stack also sends their output to the stack's own fader (a bus); a folder stack only keeps them together
        so they can be folded away. Returns the stack's id, or 0. */
    int createStack (const std::vector<int>& ids, bool summing)
    {
        std::vector<int> members;
        for (int id : ids) if (auto* t = song.track (id)) if (! (t->kind == Track::Bus && t->isVca)) members.push_back (id);
        if (members.empty()) return 0;
        begin();
        const int keep = selTrack;
        const int first = indexOfTrack (members.front());
        auto st = makeTrack (Track::Bus, false, summing ? "Summing Stack" : "Folder Stack");
        st.isStack = true; st.stackSumming = summing; st.stackOpen = true;
        st.parent = song.tracks[(size_t) first].parent;
        st.colour = song.tracks[(size_t) first].colour;
        const int sid = st.id;
        // the stack goes where its first member was, followed by its members in their old order
        std::vector<Track> reordered; std::vector<Track> moved;
        for (auto& t : song.tracks) if (std::find (members.begin(), members.end(), t.id) != members.end()) moved.push_back (t);
        bool placed = false;
        for (auto& t : song.tracks)
        {
            if (std::find (members.begin(), members.end(), t.id) != members.end())
            {
                if (! placed) { reordered.push_back (st); for (auto& m : moved) reordered.push_back (m); placed = true; }
                continue;
            }
            reordered.push_back (t);
        }
        song.tracks = std::move (reordered);
        for (int id : members) { auto* t = song.track (id); t->parent = sid; if (summing && t->kind != Track::Bus) t->output = sid; }
        syncEngineTracks();
        selTrack = keep;
        changed();
        return sid;
    }
    int indexOfTrack (int id) const { for (int i = 0; i < (int) song.tracks.size(); ++i) if (song.tracks[(size_t) i].id == id) return i; return 0; }
    /** Takes the stack apart: its members stay where they are, and the stack's own channel is removed. */
    void dissolveStack (int stackId)
    {
        auto* st = song.track (stackId);
        if (st == nullptr || ! st->isStack) return;
        begin();
        const int up = st->parent;
        for (auto& t : song.tracks) { if (t.parent == stackId) { t.parent = up; if (t.output == stackId) t.output = 0; } }
        song.tracks.erase (std::remove_if (song.tracks.begin(), song.tracks.end(), [stackId] (const Track& t) { return t.id == stackId; }), song.tracks.end());
        afterRestore();
    }
    void setStackOpen (int stackId, bool open)
    {
        auto* st = song.track (stackId);
        if (st == nullptr || ! st->isStack || st->stackOpen == open) return;
        st->stackOpen = open;
        if (! open) { auto* sel = song.track (selTrack); if (sel != nullptr && trackHidden (*sel)) selTrack = stackId; }
        dirty = true; sendChangeMessage();
    }
    void addToStack (int trackId, int stackId)
    {
        auto* t = song.track (trackId); auto* st = song.track (stackId);
        if (t == nullptr || st == nullptr || ! st->isStack || trackId == stackId) return;
        for (const Track* p = st; p != nullptr; p = song.track (p->parent)) if (p->id == trackId) return;     // a stack cannot go inside itself
        begin();
        t->parent = stackId; if (st->stackSumming && t->kind != Track::Bus) t->output = stackId;
        // keep a stack's members together: the track moves to just after the stack's last member
        int last = indexOfTrack (stackId);
        for (int i = 0; i < (int) song.tracks.size(); ++i) if (song.tracks[(size_t) i].parent == stackId && song.tracks[(size_t) i].id != trackId) last = juce::jmax (last, i);
        Track copy = *t; const int from = indexOfTrack (trackId);
        song.tracks.erase (song.tracks.begin() + from);
        int to = indexOfTrack (stackId); for (int i = 0; i < (int) song.tracks.size(); ++i) if (song.tracks[(size_t) i].parent == stackId) to = juce::jmax (to, i);
        song.tracks.insert (song.tracks.begin() + to + 1, copy);
        changed();
    }
    void removeFromStack (int trackId)
    {
        auto* t = song.track (trackId); if (t == nullptr || t->parent == 0) return;
        begin();
        if (auto* st = song.track (t->parent)) if (st->stackSumming && t->output == st->id) t->output = 0;
        t->parent = 0; changed();
    }

    // ---------- summing stack: every track of a group goes to one new bus, which gets the group's fader ----------
    int createSummingStack (int group)
    {
        if (group == 0) return 0;
        std::vector<int> ids; juce::String first;
        for (auto& t : song.tracks) if (t.group == group && t.kind != Track::Bus) { ids.push_back (t.id); if (first.isEmpty()) first = t.name; }
        if (ids.empty()) return 0;
        const int bus = createStack (ids, true);
        if (auto* st = song.track (bus)) st->name = "Stack " + juce::String (group);
        return bus;
    }
    bool selectPluginProgram (int trackId, int slot, int index) { return engine.selectProgram (trackId, slot, index); }

    // ---------- following an external MIDI clock ----------
    std::atomic<bool> followClock { false };
    /** Tempo from the pulses (24 per quarter note, smoothed), and start/continue/stop/song position from the other sync messages. */
    struct ClockFollower
    {
        double lastPulse = -1, avgInterval = 0; int pulses = 0;
        /** Returns the tempo once it is steady (after 24 pulses), or 0. */
        double pulse (double timeSec)
        {
            if (lastPulse > 0)
            {
                const double d = timeSec - lastPulse;
                if (d > 0.5) { avgInterval = 0; pulses = 0; }                                    // the clock stopped for a while
                else if (d > 1.0e-4) avgInterval = avgInterval == 0 ? d : avgInterval + (d - avgInterval) * 0.08;
            }
            lastPulse = timeSec; ++pulses;
            return pulses >= 24 && avgInterval > 0 ? 60.0 / (avgInterval * 24.0) : 0.0;
        }
        void reset() { lastPulse = -1; avgInterval = 0; pulses = 0; }
    } clockIn;
    void externalTransport (const juce::MidiMessage& m, double timeSec)
    {
        if (m.isMidiClock())
        {
            const double bpm = clockIn.pulse (timeSec);
            if (bpm > 20.0 && std::abs (bpm - song.tempo) > 0.4) { song.tempo = std::round (bpm * 10.0) / 10.0; pushToEngine(); refresh(); }
        }
        else if (m.isMidiStart()) { clockIn.reset(); locate (0); play(); }
        else if (m.isMidiContinue()) play();
        else if (m.isMidiStop()) { if (isPlaying()) engine.transport.playing = false; refresh(); }
        else if (m.isSongPositionPointer()) locate (m.getSongPositionPointerMidiBeat() * 0.25);       // one MIDI beat is a sixteenth
    }

    // ---------- key remapping: pressing `to` does what `from` does, and `from` itself no longer does it ----------
    std::vector<std::pair<juce::String, juce::String>> keyRemaps;
    int accentIdx = 0;
    juce::String myName, myEmail;                 // "My Info" in Settings
    /** The key to act on, or an invalid key if this one was moved elsewhere. */
    juce::KeyPress translateKey (const juce::KeyPress& k) const
    {
        const auto d = k.getTextDescription();
        for (auto& r : keyRemaps) if (r.second == d) return juce::KeyPress::createFromDescription (r.first);
        for (auto& r : keyRemaps) if (r.first == d) return juce::KeyPress();
        return k;
    }
    void addKeyRemap (const juce::KeyPress& from, const juce::KeyPress& to)
    {
        const auto f = from.getTextDescription(), t = to.getTextDescription();
        std::erase_if (keyRemaps, [&] (auto& r) { return r.first == f || r.second == t; });
        if (f != t) keyRemaps.push_back ({ f, t });
        saveSettings(); refresh();
    }
    void resetKeyRemaps() { keyRemaps.clear(); saveSettings(); refresh(); }
    void setAccentIndex (int i) { accentIdx = juce::jlimit (0, 4, i); saveSettings(); }
    void setMyInfo (const juce::String& n, const juce::String& e) { myName = n; myEmail = e; saveSettings(); }
    const juce::String& getMyName() const { return myName; } const juce::String& getMyEmail() const { return myEmail; }
    void saveSettingsNow() { saveSettings(); }

private:
    void loadSettings()
    {
        auto v = juce::JSON::parse (settingsFile());
        if (auto* kr = v["keyRemaps"].getArray()) for (auto& x : *kr) if (auto* p = x.getArray(); p != nullptr && p->size() == 2) keyRemaps.push_back ({ (*p)[0].toString(), (*p)[1].toString() });
        accentIdx = (int) v.getProperty ("accent", 0);
        myName = v.getProperty ("myName", "").toString(); myEmail = v.getProperty ("myEmail", "").toString();
        sandboxChosen = (bool) v.getProperty ("sandboxChosen", false);
        if (auto* lf = v["loopFolders"].getArray()) for (auto& x : *lf) loopFolders.addIfNotAlreadyThere (x.toString());
        engine.sandboxPlugins = sandboxChosen ? (bool) v.getProperty ("sandbox", false) : false;
        { auto ui = v["ui"]; uiInspectorW = (int) ui.getProperty ("inspector", 235); uiLibraryW = (int) ui.getProperty ("library", 450); uiLowerH = (int) ui.getProperty ("lower", 0); uiHeaderW = (int) ui.getProperty ("header", 325); uiTrackH = (int) ui.getProperty ("trackH", 65);
                       inspQuickOpen = (bool) ui.getProperty ("inspQuick", false); inspRegionOpen = (bool) ui.getProperty ("inspRegion", false); inspTrackOpen = (bool) ui.getProperty ("inspTrack", false); inspFxOpen = (bool) ui.getProperty ("inspFx", false); }
        if (auto* cm = v["ccMaps"].getArray()) for (auto& x : *cm) if (auto* p = x.getArray(); p != nullptr && p->size() == 3) ccMaps.push_back ({ (int) (*p)[0], (int) (*p)[1], (int) (*p)[2] });
        surfaceDevice = v.getProperty ("surface", "").toString();
        if (auto* ss = v["screensets"].getArray()) for (int i = 0; i < juce::jmin (9, ss->size()); ++i) { const juce::var e = (*ss)[i]; if (e.isObject()) screensets[i] = { true, (bool) e["lib"], (bool) e["insp"], (bool) e["auto"], (bool) e["global"], (int) e["bottom"], (int) e["x"], (int) e["y"], (int) e["w"], (int) e["h"] }; }
        if (auto* a = v["recent"].getArray()) for (auto& x : *a) if (juce::File (x.toString()).existsAsFile()) recentFiles.add (x.toString());
        engine.setThreads ((int) v.getProperty ("threads", 0));
    }
    void saveSettings()
    {
        auto* o = new juce::DynamicObject();
        juce::Array<juce::var> a;
        for (auto& r : recentFiles) a.add (r);
        o->setProperty ("recent", a);
        o->setProperty ("threads", engine.threadSetting);
        o->setProperty ("accent", accentIdx); o->setProperty ("myName", myName); o->setProperty ("myEmail", myEmail);
        { juce::Array<juce::var> lf; for (auto& f : loopFolders) lf.add (f); o->setProperty ("loopFolders", lf); }
        o->setProperty ("sandbox", engine.sandboxPlugins.load()); o->setProperty ("sandboxChosen", sandboxChosen);
        { auto* ui = new juce::DynamicObject(); ui->setProperty ("inspector", uiInspectorW); ui->setProperty ("library", uiLibraryW); ui->setProperty ("lower", uiLowerH); ui->setProperty ("header", uiHeaderW); ui->setProperty ("trackH", uiTrackH); ui->setProperty ("inspQuick", inspQuickOpen); ui->setProperty ("inspRegion", inspRegionOpen); ui->setProperty ("inspTrack", inspTrackOpen); ui->setProperty ("inspFx", inspFxOpen); o->setProperty ("ui", juce::var (ui)); }
        o->setProperty ("surface", surfaceDevice);
        { juce::Array<juce::var> cm; for (auto& c : ccMaps) { juce::Array<juce::var> p; p.add (c.cc); p.add (c.track); p.add (c.target); cm.add (p); } o->setProperty ("ccMaps", cm); }
        { juce::Array<juce::var> ss; for (auto& s : screensets) { auto* e = new juce::DynamicObject(); if (s.set) { e->setProperty ("lib", s.library); e->setProperty ("insp", s.inspector); e->setProperty ("auto", s.automation); e->setProperty ("global", s.global); e->setProperty ("bottom", s.bottom); e->setProperty ("x", s.x); e->setProperty ("y", s.y); e->setProperty ("w", s.w); e->setProperty ("h", s.h); } ss.add (s.set ? juce::var (e) : juce::var()); if (! s.set) delete e; } o->setProperty ("screensets", ss); }
        { juce::Array<juce::var> kr; for (auto& r : keyRemaps) { juce::Array<juce::var> p; p.add (r.first); p.add (r.second); kr.add (p); } o->setProperty ("keyRemaps", kr); }
        settingsFile().replaceWithText (juce::JSON::toString (juce::var (o)));
    }

public:
    // ---- macro rack ----
    /** Moves macro k of a track to v (0..1) and drives everything it is mapped to. */
    void setMacro (int trackId, int k, float v)
    {
        auto* t = song.track (trackId); if (t == nullptr || k < 0 || k >= (int) t->macros.size()) return;
        auto& m = t->macros[(size_t) k]; m.value = juce::jlimit (0.0f, 1.0f, v);
        for (auto& x : m.targets)
        {
            const float val = juce::jlimit (0.0f, 1.0f, x.lo + (x.hi - x.lo) * m.value);
            if (x.slot == -2) t->volume = Theme::posToGain (val);
            else if (x.slot == -3) t->pan = std::abs (val - 0.5f) < 0.02f ? 0.0f : val * 2.0f - 1.0f;
            else if (auto* p = engine.slotProcessor (trackId, x.slot)) if (x.index >= 0 && x.index < p->getParameters().size()) p->getParameters()[x.index]->setValueNotifyingHost (val);
        }
    }
    /** Maps a parameter to macro k (growing the rack as needed, at most 8). Mapping the same parameter again replaces its range. */
    bool assignMacro (int trackId, int k, int slot, int index, const juce::String& name, float lo = 0.0f, float hi = 1.0f)
    {
        auto* t = song.track (trackId); if (t == nullptr || k < 0 || k >= 8) return false;
        begin();
        while ((int) t->macros.size() <= k) { Macro m; m.name = "Macro " + juce::String ((int) t->macros.size() + 1); t->macros.push_back (m); }
        auto& tg = t->macros[(size_t) k].targets;
        for (auto& x : tg) if (x.slot == slot && x.index == index) { x.lo = lo; x.hi = hi; changed(); return true; }
        tg.push_back ({ slot, index, name, lo, hi }); changed(); return true;
    }
    void clearMacro (int trackId, int k)
    {
        if (auto* t = song.track (trackId)) if (k >= 0 && k < (int) t->macros.size()) { begin(); t->macros[(size_t) k].targets.clear(); changed(); }
    }

private:
    void dropParamLanes (Track& t, int slot)
    {
        for (auto& m : t.macros) m.targets.erase (std::remove_if (m.targets.begin(), m.targets.end(), [slot] (const MacroTarget& x) { return x.slot == slot; }), m.targets.end());
        if (slot >= 0) for (auto& m : t.macros) for (auto& x : m.targets) if (x.slot > slot) --x.slot;
        t.paramAuto.erase (std::remove_if (t.paramAuto.begin(), t.paramAuto.end(), [slot] (const ParamAuto& p) { return p.slot == slot; }), t.paramAuto.end());
        if (t.autoView >= 2) t.autoView = 0;
    }

    /** Starts playback for a recording: with a one-bar count-in, or (when punching) a pre-roll that plays the song before the punch-in point. */
    void startTransportForRecording (double recordFrom)
    {
        countingIn = song.countIn && ! song.punchOn;
        countInEnd = recordFrom;
        double from = recordFrom;
        if (song.punchOn) from = juce::jmax (0.0, recordFrom - song.preRoll);
        else if (countingIn) from = recordFrom - song.barBeats();
        engine.transport.pendingLocate = from;
        engine.transport.uiBeat = from;
        changed();
        engine.transport.playing = true;
        refresh();
    }

    void startAudioRecording (const std::vector<int>& trackIds)
    {
        if (isPlaying()) engine.transport.playing = false;
        if (openInputsForRecording) engine.enableInputs();
        const auto stamp = juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S");
        recLoop = song.cycleOn && ! song.punchOn;
        const double start = song.punchOn ? song.punchIn : (song.cycleOn ? song.cycleStart : juce::jmax (0.0, position()));
        std::vector<Engine::RecTarget> targets;
        for (int id : trackIds)
            if (auto* t = song.track (id))
                targets.push_back ({ id, t->input, recordDir().getChildFile (juce::File::createLegalFileName (t->name) + " " + stamp + ".wav") });
        if (targets.empty()) return;
        engine.recFromBeat = song.punchOn ? song.punchIn : (song.countIn ? start : -1.0e9);
        engine.recToBeat = song.punchOn ? song.punchOut : 1.0e9;
        if (! engine.startRecording (targets)) { showError ("Could not record", "The recording files could not be created."); return; }
        begin();
        audioRecs.clear();
        recStart = start;
        for (auto& tg : targets)
        {
            auto* t = song.track (tg.trackId);
            Region r; r.id = song.newId(); r.name = t->name + " Take"; r.start = start; r.length = song.punchOn ? juce::jmax (0.25, song.punchOut - song.punchIn) : 0.25;
            t->regions.push_back (r);
            audioRecs.push_back ({ tg.trackId, r.id, tg.file });
            selTrack = tg.trackId; selRegion = r.id; editRegion = 0;
        }
        recGrow = ! song.cycleOn && ! song.punchOn; recAudio = true; recording = true;
        recBaseWraps = engine.transport.cycleWraps.load();
        startTransportForRecording (start);
    }

    void stopAll()
    {
        if (recording) endRecording();
        engine.transport.playing = false;
    }

    void afterRestore()
    {
        if (song.track (selTrack) == nullptr) selTrack = song.tracks.empty() ? 0 : song.tracks[0].id;
        if (song.region (selRegion) == nullptr) selRegion = 0;
        if (song.region (editRegion) == nullptr) editRegion = 0;
        selNote = 0;
        syncEngineTracks();
        changed();
    }

    void syncEngineTracks()
    {
        for (int id : engine.trackIds()) if (song.track (id) == nullptr) engine.removeTrack (id);
        // buses first, so sends and outputs into them can be connected
        for (auto& t : song.tracks) if (t.kind == Track::Bus && ! engine.hasTrack (t.id)) engine.addTrack (t);
        for (auto& t : song.tracks) if (! engine.hasTrack (t.id)) engine.addTrack (t);
    }

    struct ModeJob { int track; std::vector<int> ids; bool audio; int comp; };
    std::vector<ModeJob> modeJobs;
    void endRecording()
    {
        countingIn = false;
        if (recAudio)
        {
            engine.stopRecording();
            engine.recFromBeat = -1.0e9; engine.recToBeat = 1.0e9;
            recAudio = false; recording = false;
            const auto m = song.map();
            for (auto& ar : audioRecs)
            {
                auto data = engine.audioData (ar.file.getFullPathName());
                Track* owner = nullptr;
                auto* placeholder = song.region (ar.regionId, &owner);
                if (placeholder == nullptr) continue;
                const int placeholderId = placeholder->id;
                const Region base = *placeholder;
                auto removePlaceholder = [&] { std::erase_if (owner->regions, [placeholderId] (const Region& x) { return x.id == placeholderId; }); };
                if (data == nullptr || data->seconds() < 0.05) { removePlaceholder(); if (selRegion == placeholderId) selRegion = 0; ar.file.deleteFile(); continue; }
                const double latency = juce::jmin (engine.recordLatency(), data->seconds() * 0.5);
                const double total = data->seconds() - latency;
                const double passDur = m.secondsAtBeat (song.cycleEnd) - m.secondsAtBeat (song.cycleStart);
                int passes = 1;
                if (recLoop && passDur > 0.2) passes = juce::jmax (1, (int) std::ceil (total / passDur - 0.3));        // the last pass counts if it lasted a good part of the cycle
                if (passes <= 1)
                {
                    placeholder->file = ar.file.getFullPathName();
                    placeholder->offset = latency;
                    placeholder->durSec = juce::jmax (0.01, recLoop ? juce::jmin (total, passDur) : total);
                    modeJobs.push_back ({ owner->id, { placeholderId }, true, 0 });
                    continue;
                }
                // loop recording: every pass over the cycle becomes a take; the last one plays until the user comps something else
                removePlaceholder();
                const int group = song.newId();
                int lastTake = 0;
                for (int k = 0; k < passes; ++k)
                {
                    Region t = base;
                    t.id = song.newId(); t.name = owner->name + " Take " + juce::String (k + 1);
                    t.file = ar.file.getFullPathName(); t.offset = latency + k * passDur; t.durSec = juce::jmax (0.05, juce::jmin (passDur, total - k * passDur));
                    t.start = song.cycleStart; t.takeGroup = group; t.takeIndex = k + 1; t.isTake = true;
                    owner->regions.push_back (t);
                    lastTake = t.id;
                }
                Region comp = *song.region (lastTake);
                comp.id = song.newId(); comp.isTake = false; comp.name = owner->name + " Comp";
                owner->regions.push_back (comp);
                selRegion = comp.id; editRegion = 0;
                { std::vector<int> takeIds; for (auto& rr : owner->regions) if (rr.takeGroup == group && rr.isTake) takeIds.push_back (rr.id); takeIds.push_back (lastTake); modeJobs.push_back ({ owner->id, takeIds, true, comp.id }); }
            }
            audioRecs.clear();
            for (auto& j : modeJobs) LogicOps::applyRecordModes (*this, j.track, j.ids, j.audio, j.comp);
            modeJobs.clear();
            changed();
            return;
        }
        std::vector<int> pitches;
        for (auto& kv : held) pitches.push_back (kv.first);
        for (int p : pitches) liveNoteOff (p);
        for (auto& mr : midiRecs)
        {
            Track* owner = song.track (mr.trackId);
            if (owner == nullptr) continue;
            std::vector<int> keep;                                   // passes that have notes
            for (int id : mr.regions)
            {
                auto* r = song.region (id);
                if (r != nullptr && ! r->notes.empty()) keep.push_back (id);
                else std::erase_if (owner->regions, [id] (const Region& x) { return x.id == id; });
            }
            if (keep.empty()) { selRegion = editRegion = 0; continue; }
            if (keep.size() > 1)
            {
                const int group = song.newId();
                for (size_t k = 0; k < keep.size(); ++k)
                    if (auto* r = song.region (keep[k])) { r->takeGroup = group; r->takeIndex = (int) k + 1; r->isTake = k + 1 < keep.size(); }
            }
            modeJobs.push_back ({ owner->id, keep, false, 0 });
            if (auto* r = song.region (keep.back()))
            {
                if (recGrow)
                {
                    double last = 0;
                    for (auto& n : r->notes) last = juce::jmax (last, n.start + n.length);
                    r->length = juce::jmax (song.barBeats(), std::ceil (last / song.barBeats()) * song.barBeats());
                }
                selRegion = editRegion = r->id;
            }
        }
        midiRecs.clear();
        for (auto& j : modeJobs) LogicOps::applyRecordModes (*this, j.track, j.ids, j.audio, j.comp);
        modeJobs.clear();
        recording = false;
        changed();
    }

public:
    /** Chooses which take of a take group plays. MIDI takes swap in; for audio the comp is replaced by the whole of that take. */
    void activateTake (int trackId, int group, int takeIndex)
    {
        auto* t = song.track (trackId);
        if (t == nullptr) return;
        begin();
        const Region* take = nullptr;
        for (auto& r : t->regions) if (r.takeGroup == group && r.takeIndex == takeIndex) take = &r;
        if (take == nullptr) return;
        if (take->isAudio())
        {
            Region piece = *take;
            std::erase_if (t->regions, [group] (const Region& r) { return r.takeGroup == group && ! r.isTake; });
            piece.id = song.newId(); piece.isTake = false; piece.name = t->name + " Comp";
            t->regions.push_back (piece);
            selRegion = piece.id;
        }
        else
        {
            for (auto& r : t->regions) if (r.takeGroup == group) r.isTake = r.takeIndex != takeIndex;
            if (auto* r = song.region (selRegion)) juce::ignoreUnused (r);
            for (auto& r : t->regions) if (r.takeGroup == group && r.takeIndex == takeIndex) selRegion = editRegion = r.id;
        }
        changed();
    }

    /** Comping: from now on the given take plays between the two positions (the rest of the comp is trimmed around it). */
    void compSwipe (int trackId, int group, int takeIndex, double b0, double b1)
    {
        auto* t = song.track (trackId);
        if (t == nullptr || b1 - b0 < 0.01) return;
        const Region* takePtr = nullptr;
        for (auto& r : t->regions) if (r.takeGroup == group && r.isTake && r.takeIndex == takeIndex) takePtr = &r;
        if (takePtr == nullptr || ! takePtr->isAudio()) return;
        const Region take = *takePtr;
        const auto m = song.map();
        const double xf = 0.012;                                         // seconds of overlap, for a crossfade at each edge
        const double takeStartSec = m.secondsAtBeat (take.start), takeEndSec = takeStartSec + take.durSec;
        double s0 = juce::jlimit (takeStartSec, takeEndSec, m.secondsAtBeat (b0)), s1 = juce::jlimit (takeStartSec, takeEndSec, m.secondsAtBeat (b1));
        if (s1 - s0 < 0.01) return;
        begin();
        // trim the pieces that are in the way
        std::vector<Region> out;
        for (auto& r : t->regions)
        {
            if (r.takeGroup != group || r.isTake || ! r.isAudio()) { out.push_back (r); continue; }
            const double rs = m.secondsAtBeat (r.start), re = rs + r.durSec;
            if (re <= s0 || rs >= s1) { out.push_back (r); continue; }
            if (rs < s0)                                                 // the part before the swipe stays
            {
                Region left = r; left.durSec = s0 - rs; left.fadeOut = 0; left.length = juce::jmax (0.0625, m.beatAtSeconds (rs + left.durSec) - left.start);
                if (left.durSec > 0.01) out.push_back (left);
            }
            if (re > s1)                                                 // the part after it stays
            {
                Region right = r; right.id = song.newId();
                right.offset = r.offset + (s1 - rs); right.durSec = re - s1; right.start = m.beatAtSeconds (s1); right.fadeIn = 0;
                right.length = juce::jmax (0.0625, m.beatAtSeconds (s1 + right.durSec) - right.start);
                if (right.durSec > 0.01) out.push_back (right);
            }
        }
        // the new piece reaches a little into its neighbours so that they crossfade
        const double p0 = juce::jmax (takeStartSec, s0 - xf), p1 = juce::jmin (takeEndSec, s1 + xf);
        Region piece = take;
        piece.id = song.newId(); piece.isTake = false; piece.name = take.name;
        piece.start = m.beatAtSeconds (p0); piece.offset = take.offset + (p0 - takeStartSec); piece.durSec = p1 - p0;
        piece.length = juce::jmax (0.0625, m.beatAtSeconds (p1) - piece.start);
        piece.fadeIn = piece.fadeOut = 0;
        out.push_back (piece);
        t->regions = out;
        changed();
    }

    /** Removes the recorded takes of a group (what is playing stays). */
    void deleteTakes (int trackId, int group)
    {
        if (auto* t = song.track (trackId))
        {
            begin();
            std::erase_if (t->regions, [group] (const Region& r) { return r.takeGroup == group && r.isTake; });
            for (auto& r : t->regions) if (r.takeGroup == group) r.takeGroup = 0;
            changed();
        }
    }

private:
    /** Opens every MIDI input that appeared since the last look and forgets the ones that went away. */
    void scanMidiDevices()
    {
        juce::StringArray now;
        for (auto& d : juce::MidiInput::getAvailableDevices())
        {
            now.add (d.identifier);
            if (! knownMidi.contains (d.identifier)) engine.deviceManager.setMidiInputDeviceEnabled (d.identifier, true);
        }
        knownMidi = now;
    }

    void timerCallback() override
    {
        engine.notifyAutomatedParameters();
        refreshSurface();
        announceChanges();
        if (++a11yTicks >= 6) { a11yTicks = 0; if (onA11yTick) onA11yTick(); }
        if (++midiPollTicks >= 45) { midiPollTicks = 0; scanMidiDevices(); }
        if (++autosaveTicks >= 1800)                         // about once a minute while there are unsaved changes
        {
            autosaveTicks = 0;
            if (dirty && ! recording) autosave();
        }
        if (! isPlaying()) { if (autoWriting) finishAutomation(); return; }
        tickLive(); tickCellRec();
        tickAutomation();
        const double p = position();
        if (countingIn && p >= countInEnd) { countingIn = false; engine.transport.metronome = song.metronome; }
        if (recording && song.punchOn && p >= song.punchOut + song.postRoll) { stop(); return; }       // post-roll is over
        if (recording && recAudio)
        {
            if (recGrow)
            {
                for (auto& ar : audioRecs)
                    if (auto* r = song.region (ar.regionId))
                    {
                        r->length = juce::jmax (0.25, p - r->start);
                        const auto m = song.map();
                        r->durSec = juce::jmax (0.05, m.secondsAtBeat (p) - m.secondsAtBeat (r->start));
                    }
                if (p + 4 > song.lengthBeats()) song.bars += 8;
            }
            refresh();
        }
        else if (recording && recGrow)
            for (auto& mr : midiRecs)
                if (auto* r = mr.regions.empty() ? nullptr : song.region (mr.regions.back()))
                {
                    const double bar = song.barBeats();
                    const double need = std::ceil ((p - r->start + 0.001) / bar) * bar;
                    if (need > r->length) { r->length = need; if (r->start + need > song.lengthBeats()) song.bars += 8; changed(); }
                }
        if (p >= song.lengthBeats() && ! song.cycleOn) stop();
    }

    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m) override
    {
        if (surfaceOn && (m.isPitchWheel() || m.isNoteOn()) && m.getChannel() >= 1 && (m.isPitchWheel() || m.getNoteNumber() <= 0x5F) && surfaceOut != nullptr)
        {
            // messages from a Mackie-style surface: faders are pitch bend on channels 1-8, buttons are notes 0-0x5F
            if (m.isPitchWheel() || m.getNoteNumber() < 0x20 || m.getNoteNumber() >= 0x2E)
            { juce::MessageManager::callAsync ([this, m] { surfaceMessage (m); }); return; }
        }
        if (m.isController() && (learnTarget >= 0 || ! ccMaps.empty()))
        {
            const int cc = m.getControllerNumber(), v = m.getControllerValue();
            juce::MessageManager::callAsync ([this, cc, v] { controllerForMapping (cc, v); });
            if (learnTarget >= 0) return;
            for (auto& c : ccMaps) if (c.cc == cc) return;
        }
        if (followClock.load() && (m.isMidiClock() || m.isMidiStart() || m.isMidiContinue() || m.isMidiStop() || m.isSongPositionPointer()))
        {
            const double t = juce::Time::getMillisecondCounterHiRes() * 0.001;
            juce::MessageManager::callAsync ([this, m, t] { externalTransport (m, t); });
            return;
        }
        if (m.isNoteOn())
        {
            const int p = m.getNoteNumber(), v = m.getVelocity();
            juce::MessageManager::callAsync ([this, p, v] { liveNoteOn (p, v); });
        }
        else if (m.isNoteOff())
        {
            const int p = m.getNoteNumber();
            juce::MessageManager::callAsync ([this, p] { liveNoteOff (p); });
        }
        else if (m.isController() || m.isPitchWheel() || m.isChannelPressure() || m.isAftertouch())
            juce::MessageManager::callAsync ([this, m] { liveController (m); });
    }
};
