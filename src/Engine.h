#pragma once
#if defined (__APPLE__)
 #include <AudioToolbox/AudioToolbox.h>
#endif
#include "Loudness.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <map>
#include <memory>
#include "Model.h"
#include "TempoMap.h"
#include "AudioStream.h"
#include "Scanner.h"
#include "Effects.h"
#include "Stretch.h"

// ============================================================================
// Transport: the audio callback works out, once per block, which stretch of
// the song the block covers. A block that crosses the cycle end is split in two.
// ============================================================================
struct BlockInfo
{
    bool playing = false;
    bool reset = false;          // stop/locate happened: silence held notes
    double beat = 0;             // position at the start of the block
    double samplesPerBeat = 1;   // average over the first segment
    double sampleRate = 48000;
    int numSamples = 0;
    int numSegs = 0;
    /** A stretch of the song inside this block: beats b0..b1 occupy samples s0..s1, starting at second sec0. */
    struct Seg { double b0 = 0, b1 = 0; int s0 = 0, s1 = 0; double spb = 1, sec0 = 0; } seg[2];
    const TempoMap* map = nullptr;
};

/** Remembers which plug-in the audio threads were running last. If the program dies, the next start knows who to suspect and keeps that
    plug-in switched off until the user turns it back on. */
namespace CrashGuard
{
    struct Entry { const void* p = nullptr; char name[64] = {}; };
    inline std::atomic<const void*> processing { nullptr };
    inline Entry registry[256];
    inline std::atomic<int> count { 0 };
    inline std::function<void()> saveNow;                  // set by the app: writes an automatic copy of the project
    inline void add (const void* p, const juce::String& name)
    {
        const int i = count.fetch_add (1);
        if (i < 256) { registry[i].p = p; std::strncpy (registry[i].name, name.toRawUTF8(), 63); }
    }
    inline juce::File crashFile()
    {
        auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
       #if defined (__APPLE__)
        base = base.getChildFile ("Application Support");
       #endif
        return base.getChildFile ("OverdubStudio").getChildFile ("crash.txt");
    }
    inline void handler (void*)
    {
        const void* p = processing.load();
        juce::String who;
        for (int i = 0; i < juce::jmin (256, count.load()); ++i) if (registry[i].p == p && p != nullptr) who = registry[i].name;
        crashFile().replaceWithText (who + "\n" + juce::SystemStats::getStackBacktrace());
        if (saveNow) saveNow();
    }
}

/** MIDI Time Code: eight quarter-frame messages carry one full timecode (30 fps, non-drop). Quarter frame q (counting from 0 seconds)
    belongs to the sequence that starts at frame (q / 8) * 2; a receiver adds the two frames the sequence took. */
namespace Mtc
{
    inline juce::uint8 quarterFrameData (long long q)
    {
        const long long frames = (q / 8) * 2, ff = frames % 30, secs = frames / 30, ss = secs % 60, mm = (secs / 60) % 60, hh = (secs / 3600) % 24;
        const int piece = (int) (q % 8);
        int nibble = 0;
        switch (piece)
        {
            case 0: nibble = (int) (ff & 15); break;           case 1: nibble = (int) (ff >> 4); break;
            case 2: nibble = (int) (ss & 15); break;           case 3: nibble = (int) (ss >> 4); break;
            case 4: nibble = (int) (mm & 15); break;           case 5: nibble = (int) (mm >> 4); break;
            case 6: nibble = (int) (hh & 15); break;           default: nibble = (int) ((hh >> 4) | (3 << 1)); break;      // rate code 3 = 30 fps
        }
        return (juce::uint8) ((piece << 4) | nibble);
    }
}

class Transport
{
public:
    static constexpr double noLocate = -1.0e9;
    std::atomic<double> bpm { 104 }, curBpm { 104 }, uiBeat { 0 }, cycleStart { 0 }, cycleEnd { 32 }, pendingLocate { noLocate }, beatsPerBar { 4 };
    std::atomic<bool> playing { false }, cycleOn { true }, metronome { false };
    std::atomic<int> cycleWraps { 0 };      // how many times the playhead has jumped back to the start of the cycle
    std::atomic<double> blockDueMs { 0 };   // wall-clock time (ms) at which the current block will be heard, for timing MIDI sent outside
    std::atomic<bool> sendExternal { true };
    // the device's input for this block, for tracks that monitor it (audio thread only)
    const float* inL = nullptr; const float* inR = nullptr; int inSamples = 0; const float* inChans[8] = {}; int numInChans = 0;
    BlockInfo info;   // audio thread only

    Transport() { activeMap = std::make_shared<const TempoMap>(); pendingMap = activeMap; retiredMaps.push_back (activeMap); }

    /** Message thread: the tempo map the audio thread should use from the next block on. */
    void setTempoMap (std::shared_ptr<const TempoMap> m)
    {
        const juce::SpinLock::ScopedLockType sl (mapLock);
        retiredMaps.push_back (m);                             // keeps every map alive long enough for the audio thread to let go
        if (retiredMaps.size() > 8) retiredMaps.erase (retiredMaps.begin());
        pendingMap = std::move (m);
        mapDirty.store (true, std::memory_order_release);
    }
    std::shared_ptr<const TempoMap> currentMap() const { const juce::SpinLock::ScopedLockType sl (mapLock); return pendingMap; }

    void prepareBlock (int n, double sr)
    {
        if (mapDirty.load (std::memory_order_acquire))
        {
            const juce::SpinLock::ScopedTryLockType sl (mapLock);
            if (sl.isLocked()) { activeMap = pendingMap; mapDirty.store (false, std::memory_order_relaxed); }
        }
        const TempoMap& m = *activeMap;
        info.map = &m; info.sampleRate = sr;
        info.reset = false; info.numSegs = 0; info.numSamples = n;
        const double loc = pendingLocate.exchange (noLocate);
        if (loc > noLocate * 0.5) { beat = loc; info.reset = true; }
        info.beat = beat;
        const bool p = playing.load();
        if (p != wasPlaying) { info.reset = true; wasPlaying = p; }
        info.playing = p;
        curBpm.store (m.bpmAtBeat (beat), std::memory_order_relaxed);
        beatsPerBar.store (m.barLengthAt (juce::jmax (0.0, beat)), std::memory_order_relaxed);
        info.samplesPerBeat = sr * 60.0 / juce::jmax (10.0, curBpm.load());
        if (p)
        {
            const double sec0 = m.secondsAtBeat (beat);
            const double end = m.beatAtSeconds (sec0 + n / sr);
            const double cs = cycleStart, ce = cycleEnd;
            if (cycleOn && ce > cs && beat < ce && end >= ce)
            {
                const int split = juce::jlimit (0, n, (int) std::ceil ((m.secondsAtBeat (ce) - sec0) * sr));
                info.seg[0] = { beat, ce, 0, split, split / juce::jmax (1.0e-9, ce - beat), sec0 }; info.numSegs = 1;
                cycleWraps.fetch_add (1, std::memory_order_relaxed);
                beat = cs;
                if (split < n)
                {
                    const double secC = m.secondsAtBeat (cs);
                    const double e2 = m.beatAtSeconds (secC + (n - split) / sr);
                    info.seg[1] = { cs, e2, split, n, (n - split) / juce::jmax (1.0e-9, e2 - cs), secC }; info.numSegs = 2; beat = e2;
                }
            }
            else { info.seg[0] = { beat, end, 0, n, n / juce::jmax (1.0e-9, end - beat), sec0 }; info.numSegs = 1; beat = end; }
            info.samplesPerBeat = info.seg[0].spb;
        }
        uiBeat = beat;
    }

private:
    double beat = 0;
    bool wasPlaying = false;
    std::shared_ptr<const TempoMap> activeMap, pendingMap;
    std::vector<std::shared_ptr<const TempoMap>> retiredMaps;
    mutable juce::SpinLock mapLock;
    std::atomic<bool> mapDirty { false };
};

// ============================================================================
// Internal graph nodes
// ============================================================================
class InternalProcessor : public juce::AudioProcessor
{
public:
    explicit InternalProcessor (const BusesProperties& b) : juce::AudioProcessor (b) {}
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}
};

struct SeqEvent { double beat, length; juce::uint8 pitch, velocity; };
struct SeqCtrl { double beat; int type, number, value; };
struct TrackSeq { std::vector<SeqEvent> events; std::vector<SeqCtrl> ctrl; };   // both sorted by beat

/** Sends MIDI to hardware and other applications. The audio thread hands events over through a lock-free queue; a thread of its own
    sends each one when its time comes, so a slow MIDI driver can never stall the audio. */
class MidiOutRouter : private juce::Thread
{
public:
    MidiOutRouter() : juce::Thread ("MIDI output") { startThread (juce::Thread::Priority::high); }
    ~MidiOutRouter() override { stopThread (2000); }

    /** Message thread: the slot of an output device (opened on first use), or -1 if it cannot be opened. */
    int slotFor (const juce::String& identifier)
    {
        if (identifier.isEmpty()) return -1;
        const juce::ScopedLock sl (lock);
        for (size_t i = 0; i < ids.size(); ++i) if (ids[i] == identifier) return outs[i] != nullptr ? (int) i : -1;
        std::unique_ptr<juce::MidiOutput> out = juce::MidiOutput::openDevice (identifier);
        ids.push_back (identifier); outs.push_back (std::move (out));
        return outs.back() != nullptr ? (int) ids.size() - 1 : -1;
    }
    /** A virtual output that other applications can connect to (also used by the tests). */
    juce::String createVirtual (const juce::String& name)
    {
        auto out = juce::MidiOutput::createNewDevice (name);
        if (out == nullptr) return {};
        const auto id = out->getIdentifier();
        const juce::ScopedLock sl (lock);
        ids.push_back (id); outs.push_back (std::move (out));
        return id;
    }
    /** Audio thread. */
    void push (int slot, const juce::MidiMessage& m, double dueMs)
    {
        if (slot < 0 || m.getRawDataSize() > 3) return;
        int start1, size1, start2, size2;
        fifo.prepareToWrite (1, start1, size1, start2, size2);
        if (size1 < 1) return;                                    // queue full: drop rather than wait
        Ev& e = ring[(size_t) start1];
        e.slot = slot; e.n = m.getRawDataSize(); e.due = dueMs;
        std::memcpy (e.b, m.getRawData(), (size_t) e.n);
        fifo.finishedWrite (1);
    }
    void pushRaw (int slot, juce::uint8 a, juce::uint8 b, juce::uint8 c, int n, double dueMs)
    {
        if (slot < 0) return;
        int start1, size1, start2, size2;
        fifo.prepareToWrite (1, start1, size1, start2, size2);
        if (size1 < 1) return;
        Ev& e = ring[(size_t) start1];
        e.slot = slot; e.n = n; e.due = dueMs; e.b[0] = a; e.b[1] = b; e.b[2] = c;
        fifo.finishedWrite (1);
    }
    std::atomic<int> sent { 0 };

private:
    struct Ev { int slot = 0, n = 0; double due = 0; juce::uint8 b[3] = {}; };
    std::array<Ev, 8192> ring;
    juce::AbstractFifo fifo { 8192 };
    juce::CriticalSection lock;
    std::vector<juce::String> ids;
    std::vector<std::unique_ptr<juce::MidiOutput>> outs;
    std::vector<Ev> pending;

    void run() override
    {
        while (! threadShouldExit())
        {
            int s1, n1, s2, n2;
            fifo.prepareToRead (fifo.getNumReady(), s1, n1, s2, n2);
            for (int i = 0; i < n1; ++i) pending.push_back (ring[(size_t) (s1 + i)]);
            for (int i = 0; i < n2; ++i) pending.push_back (ring[(size_t) (s2 + i)]);
            fifo.finishedRead (n1 + n2);
            std::stable_sort (pending.begin(), pending.end(), [] (const Ev& a, const Ev& b) { return a.due < b.due; });
            const double now = juce::Time::getMillisecondCounterHiRes();
            size_t done = 0;
            for (; done < pending.size() && pending[done].due <= now + 0.2; ++done)
            {
                const auto& e = pending[done];
                const juce::ScopedLock sl (lock);
                if ((size_t) e.slot < outs.size() && outs[(size_t) e.slot] != nullptr)
                {
                    outs[(size_t) e.slot]->sendMessageNow (juce::MidiMessage (e.b, e.n, 0.0));
                    sent.fetch_add (1, std::memory_order_relaxed);
                }
            }
            pending.erase (pending.begin(), pending.begin() + (long) done);
            wait (1);
        }
    }
};

/** MIDI effects for one instrument track: transpose, chord trigger and arpeggiator, run on the audio thread after the notes of the
    track have been collected (sequenced and live). Settings are atomics written from the interface. */
class MidiFxEngine
{
public:
    std::atomic<bool> arpOn { false }, chordOn { false };
    std::atomic<int> pattern { 0 }, octaves { 1 }, chordType { 0 }, transpose { 0 };
    std::atomic<float> rate { 0.25f }, gate { 0.8f };

    static const std::vector<int>& chordIntervals (int type)
    {
        static const std::vector<std::vector<int>> t = { { 0, 4, 7 }, { 0, 3, 7 }, { 0, 4, 7, 10 }, { 0, 4, 7, 11 }, { 0, 3, 7, 10 }, { 0, 7, 12 }, { 0, 5, 7 }, { 0, 12 }, { 0, 4, 7, 9 }, { 0, 3, 6 } };
        return t[(size_t) juce::jlimit (0, (int) t.size() - 1, type)];
    }
    static juce::StringArray chordNames() { return { "Major", "Minor", "Dominant 7th", "Major 7th", "Minor 7th", "Power (5th + octave)", "Suspended 4th", "Octave", "Major 6th", "Diminished" }; }

    bool active() const { return arpOn.load() || chordOn.load() || transpose.load() != 0 || nHeld > 0 || sounding >= 0 || anyChordSounding || nRep > 0; }

    void reset (juce::MidiBuffer& out, int channel)
    {
        for (int i = 0; i < 128; ++i) if (chordCount[i] > 0) { for (int k = 0; k < chordCount[i]; ++k) out.addEvent (juce::MidiMessage::noteOff (channel, chordNotes[i][k]), 0); chordCount[i] = 0; }
        if (sounding >= 0) { out.addEvent (juce::MidiMessage::noteOff (channel, sounding), 0); sounding = -1; }
        for (int k = 0; k < nRep; ++k) out.addEvent (juce::MidiMessage::noteOff (channel, repNotes[k]), 0);
        nRep = 0;
        nHeld = 0; offIn = -1; anyChordSounding = false;
    }

    void process (juce::MidiBuffer& midi, const BlockInfo& bi, int n, int channel)
    {
        if (! active() && midi.isEmpty()) return;
        const bool arp = arpOn.load(), chord = chordOn.load();
        const int tr = transpose.load();
        if (arp != lastArp) { lastArp = arp; if (! arp) { juce::MidiBuffer extra; reset (extra, channel); for (auto m : extra) tmp.addEvent (m.getMessage(), 0); } }
        tmp.clear();
        if (bi.reset) { reset (tmp, channel); }
        const auto& iv = chordIntervals (chordType.load());
        for (auto meta : midi)
        {
            const auto msg = meta.getMessage();
            const int pos = meta.samplePosition;
            if (msg.isNoteOn())
            {
                const int p = msg.getNoteNumber(), v = msg.getVelocity();
                if (arp)
                {
                    addHeld (juce::jlimit (0, 127, p + tr), v);
                    continue;
                }
                if (chord) { chordCount[p] = 0; for (int semi : iv) if (chordCount[p] < 6) { const int q = juce::jlimit (0, 127, p + tr + semi); chordNotes[p][chordCount[p]++] = q; tmp.addEvent (juce::MidiMessage::noteOn (channel, q, (juce::uint8) v), pos); } anyChordSounding = true; }
                else { const int q = juce::jlimit (0, 127, p + tr); chordCount[p] = 1; chordNotes[p][0] = q; tmp.addEvent (juce::MidiMessage::noteOn (channel, q, (juce::uint8) v), pos); anyChordSounding = true; }
            }
            else if (msg.isNoteOff())
            {
                const int p = msg.getNoteNumber();
                if (arp) { removeHeld (juce::jlimit (0, 127, p + tr)); continue; }
                if (chordCount[p] > 0) { for (int k = 0; k < chordCount[p]; ++k) tmp.addEvent (juce::MidiMessage::noteOff (channel, chordNotes[p][k]), pos); chordCount[p] = 0; }
                else tmp.addEvent (msg, pos);
            }
            else tmp.addEvent (msg, pos);
        }
        if (arp) runArp (tmp, bi, n, channel);
        else if (sounding >= 0) { tmp.addEvent (juce::MidiMessage::noteOff (channel, sounding), 0); sounding = -1; }
        midi.swapWith (tmp);
    }

private:
    juce::MidiBuffer tmp;
    int heldNote[16] = {}, heldVel[16] = {}, nHeld = 0, sounding = -1, stepIndex = 0, dirUp = 1;
    int repNotes[16] = {}, nRep = 0;                       // pattern 5, Note Repeat: every held note is struck again at each step
    int chordNotes[128][6] = {}, chordCount[128] = {};
    bool anyChordSounding = false, lastArp = false;
    int offIn = -1;
    double freePhase = 0;
    juce::Random rnd { 11 };

    void addHeld (int p, int v)
    {
        for (int i = 0; i < nHeld; ++i) if (heldNote[i] == p) { heldVel[i] = v; return; }
        if (nHeld < 16) { heldNote[nHeld] = p; heldVel[nHeld] = v; ++nHeld; }
    }
    void removeHeld (int p)
    {
        for (int i = 0; i < nHeld; ++i) if (heldNote[i] == p) { for (int k = i; k + 1 < nHeld; ++k) { heldNote[k] = heldNote[k + 1]; heldVel[k] = heldVel[k + 1]; } --nHeld; return; }
    }
    /** The note for the next step of the pattern. */
    bool nextNote (int& note, int& vel)
    {
        if (nHeld == 0) return false;
        int pool[16 * 8], pv[16 * 8], count = 0;
        const int octs = juce::jlimit (1, 4, octaves.load()), mode = pattern.load();
        int order[16];
        for (int i = 0; i < nHeld; ++i) order[i] = i;
        if (mode != 4) std::sort (order, order + nHeld, [this] (int a, int b) { return heldNote[a] < heldNote[b]; });
        for (int o = 0; o < octs; ++o) for (int i = 0; i < nHeld && count < 16 * 8; ++i) { pool[count] = juce::jmin (127, heldNote[order[i]] + 12 * o); pv[count++] = heldVel[order[i]]; }
        int idx = 0;
        if (mode == 3) idx = rnd.nextInt (count);
        else if (mode == 1) { idx = count - 1 - (stepIndex % count); ++stepIndex; }
        else if (mode == 2 && count > 1)
        {
            const int span = count * 2 - 2;
            const int k = stepIndex % span; idx = k < count ? k : span - k; ++stepIndex;
        }
        else { idx = stepIndex % count; ++stepIndex; }
        note = pool[idx]; vel = pv[idx];
        return true;
    }
    void runArp (juce::MidiBuffer& out, const BlockInfo& bi, int n, int channel)
    {
        const double rt = juce::jmax (1.0 / 16.0, (double) rate.load());
        const double g = juce::jlimit (0.05, 1.0, (double) gate.load());
        const bool repeat = pattern.load() == 5;
        // a note that was left sounding by the previous block
        if (offIn >= 0) { if (offIn < n) { if (sounding >= 0) out.addEvent (juce::MidiMessage::noteOff (channel, sounding), offIn); for (int k = 0; k < nRep; ++k) out.addEvent (juce::MidiMessage::noteOff (channel, repNotes[k]), offIn); nRep = 0; sounding = -1; offIn = -1; } else offIn -= n; }
        auto step = [&] (int pos, double spb)
        {
            if (repeat)
            {
                for (int k = 0; k < nRep; ++k) out.addEvent (juce::MidiMessage::noteOff (channel, repNotes[k]), pos);
                nRep = 0;
                if (nHeld == 0) return;
                for (int i = 0; i < nHeld; ++i) { out.addEvent (juce::MidiMessage::noteOn (channel, heldNote[i], (juce::uint8) juce::jlimit (1, 127, heldVel[i])), pos); repNotes[nRep++] = heldNote[i]; }
                const int len = juce::jmax (8, (int) (rt * g * spb));
                if (pos + len < n) { for (int k = 0; k < nRep; ++k) out.addEvent (juce::MidiMessage::noteOff (channel, repNotes[k]), pos + len); nRep = 0; offIn = -1; }
                else offIn = pos + len - n;
                return;
            }
            if (sounding >= 0) { out.addEvent (juce::MidiMessage::noteOff (channel, sounding), pos); sounding = -1; offIn = -1; }
            int note, vel;
            if (! nextNote (note, vel)) return;
            out.addEvent (juce::MidiMessage::noteOn (channel, note, (juce::uint8) juce::jlimit (1, 127, vel)), pos);
            sounding = note;
            const int len = juce::jmax (8, (int) (rt * g * spb));
            if (pos + len < n) { out.addEvent (juce::MidiMessage::noteOff (channel, note), pos + len); sounding = -1; offIn = -1; }
            else offIn = pos + len - n;
        };
        if (bi.playing && bi.numSegs > 0)
        {
            for (int k = 0; k < bi.numSegs; ++k)
            {
                const auto& sg = bi.seg[k];
                for (double b = std::ceil (sg.b0 / rt - 1.0e-9) * rt; b < sg.b1 - 1.0e-9; b += rt)
                    step (juce::jlimit (0, n - 1, sg.s0 + (int) ((b - sg.b0) * sg.spb)), sg.spb);
            }
        }
        else if (nHeld > 0 || sounding >= 0 || nRep > 0)                       // transport stopped: the arpeggiator runs on its own clock
        {
            const double spb = bi.samplesPerBeat;
            const double before = freePhase;
            freePhase += n / spb;
            for (double b = std::ceil (before / rt) * rt; b < freePhase - 1.0e-9; b += rt) step (juce::jlimit (0, n - 1, (int) ((b - before) * spb)), spb);
            if (nHeld == 0 && sounding >= 0 && offIn < 0) { out.addEvent (juce::MidiMessage::noteOff (channel, sounding), 0); sounding = -1; }
            if (nHeld == 0 && nRep > 0 && offIn < 0) { for (int k = 0; k < nRep; ++k) out.addEvent (juce::MidiMessage::noteOff (channel, repNotes[k]), 0); nRep = 0; }
        }
        else freePhase = 0;
    }
};

/** Turns a track's regions into sample-accurate MIDI on the audio thread, and merges live playing. */
class TrackSource : public InternalProcessor
{
public:
    explicit TrackSource (Transport& t) : InternalProcessor (BusesProperties()), transport (t) {}
    const juce::String getName() const override { return "Track Source"; }
    bool producesMidi() const override { return true; }
    void prepareToPlay (double sr, int) override { collector.reset (sr); }

    void setSequence (std::shared_ptr<const TrackSeq> s)
    {
        {
            const juce::SpinLock::ScopedLockType sl (lock);
            std::swap (seq, s);
        }
        retired.push_back (std::move (s));          // keep old data alive so the audio thread never frees it
        if (retired.size() > 16) retired.erase (retired.begin());
    }

    void setProgram (int p, bool isDrums)
    {
        if (p != program.load() || isDrums != drums.load()) { program = p; drums = isDrums; programDirty = true; }
    }

    void addLive (const juce::MidiMessage& m)
    {
        auto msg = m;
        msg.setTimeStamp (juce::Time::getMillisecondCounterHiRes() * 0.001);
        collector.addMessageToQueue (msg);
    }

    int channel() const { return drums.load() ? 10 : 1; }
    MidiFxEngine fx;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer& midi) override
    {
        generate (midi);
        fx.process (midi, transport.info, transport.info.numSamples, channel());
        sendExternal (midi);
    }

    std::atomic<int> extSlot { -1 }, extChannel { 0 };
    MidiOutRouter* router = nullptr;
    /** Copies the track's notes and controllers to its MIDI output, if it has one. */
    void sendExternal (const juce::MidiBuffer& midi)
    {
        const int slot = extSlot.load (std::memory_order_relaxed);
        if (slot < 0 || router == nullptr || ! transport.sendExternal.load (std::memory_order_relaxed)) return;
        const int ch = extChannel.load (std::memory_order_relaxed);
        const double base = transport.blockDueMs.load (std::memory_order_relaxed), sr = transport.info.sampleRate;
        for (auto meta : midi)
        {
            auto msg = meta.getMessage();
            if (! (msg.isNoteOnOrOff() || msg.isController() || msg.isPitchWheel() || msg.isChannelPressure() || msg.isAftertouch() || msg.isProgramChange())) continue;
            if (ch > 0) msg.setChannel (ch);
            router->push (slot, msg, base + meta.samplePosition * 1000.0 / sr);
        }
    }

    void generate (juce::MidiBuffer& midi)
    {
        const auto& bi = transport.info;
        const int n = bi.numSamples;
        midi.clear();
        if (n <= 0) return;
        collector.removeNextBlockOfMessages (midi, n);
        const int ch = channel();
        if (programDirty.exchange (false))
            midi.addEvent (juce::MidiMessage::programChange (ch, juce::jlimit (0, 127, program.load())), 0);

        if (bi.reset)
        {
            for (int i = 0; i < numActive; ++i) midi.addEvent (juce::MidiMessage::noteOff (active[i].channel, active[i].pitch), 0);
            numActive = 0;
            midi.addEvent (juce::MidiMessage::allNotesOff (ch), 0);
            midi.addEvent (juce::MidiMessage::controllerEvent (ch, 64, 0), 0);          // sustain off
            midi.addEvent (juce::MidiMessage::pitchWheel (ch, 8192), 0);
            if (bi.playing)                                                              // chase: bring controllers to the values they have at this position
            {
                std::shared_ptr<const TrackSeq> cs;
                { const juce::SpinLock::ScopedLockType sl (lock); cs = seq; }
                if (cs != nullptr && ! cs->ctrl.empty())
                {
                    std::fill (std::begin (chase), std::end (chase), -1);
                    for (auto& c : cs->ctrl)
                    {
                        if (c.beat >= bi.beat) break;
                        if (c.type == CtrlEvent::CC) chase[c.number & 127] = c.value;
                        else if (c.type == CtrlEvent::PitchBend) chase[128] = c.value;
                        else if (c.type == CtrlEvent::ChannelPressure) chase[129] = c.value;
                    }
                    for (int k = 0; k < 128; ++k) if (chase[k] >= 0 && k != 64) midi.addEvent (juce::MidiMessage::controllerEvent (ch, k, chase[k]), 0);
                    if (chase[64] > 0) midi.addEvent (juce::MidiMessage::controllerEvent (ch, 64, chase[64]), 0);
                    if (chase[128] >= 0) midi.addEvent (juce::MidiMessage::pitchWheel (ch, chase[128]), 0);
                }
            }
        }

        for (int i = 0; i < numActive;)
        {
            if (active[i].remaining < n)
            {
                midi.addEvent (juce::MidiMessage::noteOff (active[i].channel, active[i].pitch), (int) juce::jmax ((juce::int64) 0, active[i].remaining));
                active[i] = active[--numActive];
            }
            else { active[i].remaining -= n; ++i; }
        }

        if (! bi.playing) return;
        std::shared_ptr<const TrackSeq> s;
        {
            const juce::SpinLock::ScopedLockType sl (lock);
            s = seq;
        }
        if (s == nullptr) return;
        const auto& ev = s->events;
        for (int k = 0; k < bi.numSegs; ++k)
        {
            const auto& sg = bi.seg[k];
            auto it = std::lower_bound (ev.begin(), ev.end(), sg.b0, [] (const SeqEvent& e, double b) { return e.beat < b; });
            for (; it != ev.end() && it->beat < sg.b1; ++it)
            {
                const int pos = juce::jlimit (0, n - 1, sg.s0 + (int) ((it->beat - sg.b0) * sg.spb));
                midi.addEvent (juce::MidiMessage::noteOn (ch, it->pitch, it->velocity), pos);
                const juce::int64 end = pos + juce::jmax ((juce::int64) 32, (juce::int64) (it->length * sg.spb) - 16);
                if (end < n) midi.addEvent (juce::MidiMessage::noteOff (ch, it->pitch), (int) end);
                else if (numActive < maxActive) active[numActive++] = { end - n, ch, it->pitch };
            }
            auto ct = std::lower_bound (s->ctrl.begin(), s->ctrl.end(), sg.b0, [] (const SeqCtrl& e, double b) { return e.beat < b; });
            for (; ct != s->ctrl.end() && ct->beat < sg.b1; ++ct)
            {
                const int pos = juce::jlimit (0, n - 1, sg.s0 + (int) ((ct->beat - sg.b0) * sg.spb));
                switch (ct->type)
                {
                    case CtrlEvent::CC: midi.addEvent (juce::MidiMessage::controllerEvent (ch, ct->number & 127, ct->value & 127), pos); break;
                    case CtrlEvent::PitchBend: midi.addEvent (juce::MidiMessage::pitchWheel (ch, juce::jlimit (0, 16383, ct->value)), pos); break;
                    case CtrlEvent::ChannelPressure: midi.addEvent (juce::MidiMessage::channelPressureChange (ch, ct->value & 127), pos); break;
                    case CtrlEvent::PolyPressure: midi.addEvent (juce::MidiMessage::aftertouchChange (ch, ct->number & 127, ct->value & 127), pos); break;
                    case CtrlEvent::Program: midi.addEvent (juce::MidiMessage::programChange (ch, ct->value & 127), pos); break;
                    default: break;
                }
            }
        }
    }

private:
    Transport& transport;
    juce::MidiMessageCollector collector;
    juce::SpinLock lock;
    std::shared_ptr<const TrackSeq> seq;
    std::vector<std::shared_ptr<const TrackSeq>> retired;
    std::atomic<int> program { 0 };
    std::atomic<bool> drums { false }, programDirty { true };
    int chase[130] = {};
    static constexpr int maxActive = 256;
    struct Active { juce::int64 remaining; int channel; int pitch; };
    Active active[maxActive];
    int numActive = 0;
};

// ---------- audio tracks ----------
/** One placed piece of audio. It plays at its natural speed starting at startSec; positions are in seconds so a tempo change moves it without changing its sound. */
struct AudioClip
{
    double startBeat, endBeat;           // where it sits on the song's beat grid (used to skip clips quickly)
    double startSec, durSec, offsetSec, fadeInSec, fadeOutSec;
    std::shared_ptr<const AudioData> data;
    float gain = 1.0f;
    std::shared_ptr<const std::vector<std::pair<double, float>>> env;     // clip gain envelope: seconds from the clip's start and linear gain, sorted
    float envAt (double sec) const
    {
        if (env == nullptr || env->empty()) return 1.0f;
        const auto& e = *env;
        if (sec <= e.front().first) return e.front().second;
        if (sec >= e.back().first) return e.back().second;
        size_t lo = 0, hi = e.size() - 1; while (hi - lo > 1) { const size_t mid = (lo + hi) / 2; if (e[mid].first <= sec) lo = mid; else hi = mid; }
        const double t = (sec - e[lo].first) / juce::jmax (1.0e-9, e[hi].first - e[lo].first);
        return (float) (e[lo].second + t * (e[hi].second - e[lo].second));
    }
};
struct AudioSeq { std::vector<AudioClip> clips; };

/** Plays a track's audio regions in time with the transport. */
class AudioTrackSource : public InternalProcessor
{
public:
    explicit AudioTrackSource (Transport& t)
        : InternalProcessor (BusesProperties().withOutput ("Out", juce::AudioChannelSet::stereo())), transport (t)
    {
        for (auto& v : scratch) v.assign ((size_t) srcScratchSize + 16, 0.0f);
    }
    const juce::String getName() const override { return "Audio Track"; }
    void prepareToPlay (double sr, int) override { rate = sr; }

    void setSequence (std::shared_ptr<const AudioSeq> s)
    {
        {
            const juce::SpinLock::ScopedLockType sl (lock);
            std::swap (seq, s);
        }
        retired.push_back (std::move (s));
        if (retired.size() > 16) retired.erase (retired.begin());
    }

    std::atomic<bool> monitor { false };
    std::atomic<int> input { -1 };

    void processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer&) override
    {
        buf.clear();
        const auto& bi = transport.info;
        if (monitor.load() && transport.numInChans > 0 && transport.inSamples >= buf.getNumSamples())
        {
            const int in = input.load(), nIn = transport.numInChans;
            for (int ch = 0; ch < juce::jmin (2, buf.getNumChannels()); ++ch)
            {
                const float* src = transport.inChans[in < 0 ? juce::jmin (ch, nIn - 1) : juce::jmin (in, nIn - 1)];
                if (src != nullptr) buf.addFrom (ch, 0, src, buf.getNumSamples());
            }
        }
        if (! bi.playing) return;
        std::shared_ptr<const AudioSeq> s;
        {
            const juce::SpinLock::ScopedLockType sl (lock);
            s = seq;
        }
        if (s == nullptr) return;
        const int chs = juce::jmin (2, buf.getNumChannels());
        const double sr = rate;
        const double fade = 0.003 * sr;
        for (int k = 0; k < bi.numSegs; ++k)
        {
            const auto& sg = bi.seg[k];
            const double segEndSec = sg.sec0 + (sg.s1 - sg.s0) / sr;
            for (auto& c : s->clips)
            {
                if (c.data == nullptr || c.endBeat <= sg.b0 - 1.0e-9 || c.startBeat >= sg.b1 + 1.0e-9) continue;
                const double tStart = juce::jmax (sg.sec0, c.startSec), tEnd = juce::jmin (segEndSec, c.startSec + c.durSec);
                if (tEnd <= tStart) continue;
                const int i0 = sg.s0 + (int) std::round ((tStart - sg.sec0) * sr);
                const int i1 = juce::jmin (sg.s1, sg.s0 + (int) std::round ((tEnd - sg.sec0) * sr));
                if (i1 <= i0) continue;
                const auto& d = *c.data;
                if (d.length < 2) continue;
                const double inc = d.sr / sr;
                const double pos0 = (c.offsetSec + (tStart - c.startSec)) * d.sr;
                const double fromStart = (tStart - c.startSec) * sr, toEnd = (c.startSec + c.durSec - tStart) * sr;
                const double fadeInLen = juce::jmax (fade, c.fadeInSec * sr), fadeOutLen = juce::jmax (fade, c.fadeOutSec * sr);
                // pull the needed part of the file in chunks, then interpolate
                const int maxChunk = juce::jmax (16, (int) ((srcScratchSize - 8) / juce::jmax (1.0, inc)));
                for (int done = 0; done < i1 - i0;)
                {
                    const int cn = juce::jmin (i1 - i0 - done, maxChunk);
                    const double p0 = pos0 + done * inc;
                    const juce::int64 first = (juce::int64) std::floor (p0) - 1;
                    const int need = (int) std::ceil (cn * inc) + 5;
                    for (int ch = 0; ch < chs; ++ch)
                    {
                        float* sc = scratch[(size_t) (d.channels == 1 ? 0 : ch)].data();
                        if (d.channels == 1 && ch == 1) { /* reuse the mono data already fetched for channel 0 */ }
                        else d.copyRange (ch, first, need, sc);
                        const float* src = scratch[(size_t) (d.channels == 1 ? 0 : ch)].data();
                        float* out = buf.getWritePointer (ch);
                        for (int j = 0; j < cn; ++j)
                        {
                            const double rel = p0 + j * inc - (double) first;
                            const int ii = (int) rel;
                            const float fr = (float) (rel - ii);
                            const double e = juce::jmin (1.0, (fromStart + (done + j)) / fadeInLen, (toEnd - (done + j)) / fadeOutLen);
                            // Catmull-Rom cubic interpolation: far better than linear when the file rate differs from the device
                            const float s0 = src[ii - 1 >= 0 ? ii - 1 : 0], s1 = src[ii], s2 = src[ii + 1], s3 = src[ii + 2];
                            const float v = s1 + 0.5f * fr * (s2 - s0 + fr * (2.0f * s0 - 5.0f * s1 + 4.0f * s2 - s3 + fr * (3.0f * (s1 - s2) + s3 - s0)));
                            out[i0 + done + j] += v * (float) juce::jmax (0.0, e) * c.gain * (c.env != nullptr ? c.envAt ((fromStart + (done + j)) / sr) : 1.0f);
                        }
                    }
                    done += cn;
                }
            }
        }
    }

    /** Message thread: asks the streaming loader for the audio that will be needed from this time on. */
    void prefetch (double fromSec, double seconds)
    {
        std::shared_ptr<const AudioSeq> s;
        { const juce::SpinLock::ScopedLockType sl (lock); s = seq; }
        if (s == nullptr) return;
        for (auto& c : s->clips)
        {
            if (c.data == nullptr || c.data->stream == nullptr) continue;
            const double a = juce::jmax (fromSec, c.startSec), b = juce::jmin (fromSec + seconds, c.startSec + c.durSec);
            if (b <= a) continue;
            c.data->stream->request ((juce::int64) ((c.offsetSec + (a - c.startSec)) * c.data->sr) - 1, (juce::int64) ((b - a) * c.data->sr) + 8);
        }
    }

private:
    static constexpr int srcScratchSize = 32768;
    Transport& transport;
    double rate = 48000;
    std::array<std::vector<float>, 2> scratch;
    juce::SpinLock lock;
    std::shared_ptr<const AudioSeq> seq;
    std::vector<std::shared_ptr<const AudioSeq>> retired;
};

/** Where a bus collects everything sent to it. */
class BusInput : public InternalProcessor
{
public:
    BusInput() : InternalProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo())
                                                      .withOutput ("Out", juce::AudioChannelSet::stereo())) {}
    const juce::String getName() const override { return "Bus"; }
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
};

/** Level of one send, taken after the channel fader. */
class SendGain : public InternalProcessor
{
public:
    SendGain() : InternalProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo())
                                                      .withOutput ("Out", juce::AudioChannelSet::stereo())) {}
    const juce::String getName() const override { return "Send"; }
    std::atomic<float> gain { 0.5f };
    void processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer&) override
    {
        const float g = gain.load();
        buf.applyGainRamp (0, buf.getNumSamples(), last, g);
        last = g;
    }
private:
    float last = 0;
};

/** Automation for one control: points joined by straight lines. */
struct AutoCurve
{
    std::vector<std::pair<double, float>> pts;   // sorted by beat, never empty
    float at (double b) const
    {
        if (b <= pts.front().first) return pts.front().second;
        if (b >= pts.back().first) return pts.back().second;
        auto hi = std::upper_bound (pts.begin(), pts.end(), b, [] (double v, const std::pair<double, float>& p) { return v < p.first; });
        auto lo = hi - 1;
        const double span = hi->first - lo->first;
        return span <= 0 ? hi->second : lo->second + (hi->second - lo->second) * (float) ((b - lo->first) / span);
    }
};

/** Channel fader: gain, pan and a peak meter. Volume and pan can follow automation. */
class TrackStrip : public InternalProcessor
{
public:
    explicit TrackStrip (Transport& t) : InternalProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo())
                                                                              .withOutput ("Out", juce::AudioChannelSet::stereo())), transport (t) {}
    const juce::String getName() const override { return "Channel Strip"; }
    std::atomic<float> gain { 0.7f }, pan { 0 }, peak { 0 }, peakR { 0 };
    std::atomic<float> curGain { 0.7f }, curPan { 0 };     // what is applied right now, automation included
    std::atomic<bool> muted { false }, mono { false };
    std::atomic<float> vcaMul { 1.0f };      // the level of the VCA master this channel is assigned to

    /** Volume points are fader positions (0..1); pan points are -1..1. Pass nullptr for "not automated". */
    void setAutomation (std::shared_ptr<const AutoCurve> vol, std::shared_ptr<const AutoCurve> pn)
    {
        {
            const juce::SpinLock::ScopedLockType sl (lock);
            std::swap (volCurve, vol); std::swap (panCurve, pn);
        }
        retired.push_back (std::move (vol)); retired.push_back (std::move (pn));
        while (retired.size() > 32) retired.erase (retired.begin());
    }

    void processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer&) override
    {
        std::shared_ptr<const AutoCurve> vc, pc;
        {
            const juce::SpinLock::ScopedLockType sl (lock);
            vc = volCurve; pc = panCurve;
        }
        const auto& bi = transport.info;
        const double beat = bi.numSegs > 0 ? bi.seg[bi.numSegs - 1].b1 : bi.beat;
        float g = gain.load(), p = pan.load();
        if (vc != nullptr) { const float pos = juce::jlimit (0.0f, 1.0f, vc->at (beat)); g = 1.4f * pos * pos * pos; }
        if (pc != nullptr) p = juce::jlimit (-1.0f, 1.0f, pc->at (beat));
        curGain = g; curPan = p;
        g *= vcaMul.load (std::memory_order_relaxed);
        if (muted.load()) g = 0;
        const bool isMono = mono.load();
        // stereo channels use balance (the centre stays at 0 dB); mono channels use a constant-power -3 dB pan law
        float l, r;
        if (isMono) { const float th = (p + 1.0f) * juce::MathConstants<float>::pi * 0.25f; l = g * std::cos (th); r = g * std::sin (th); }
        else { l = g * (p > 0 ? 1.0f - p : 1.0f); r = g * (p < 0 ? 1.0f + p : 1.0f); }
        const int n = buf.getNumSamples();
        if (isMono && buf.getNumChannels() > 1)
        {
            float* a = buf.getWritePointer (0); float* b = buf.getWritePointer (1);
            for (int i = 0; i < n; ++i) a[i] = b[i] = (a[i] + b[i]) * 0.5f;
        }
        if (buf.getNumChannels() > 0) buf.applyGainRamp (0, 0, n, lastL, l);
        if (buf.getNumChannels() > 1) buf.applyGainRamp (1, 0, n, lastR, r);
        lastL = l; lastR = r;
        const float m = buf.getNumChannels() > 0 ? buf.getMagnitude (0, n) : 0.0f;
        const float m2 = buf.getNumChannels() > 1 ? buf.getMagnitude (1, n) : m;
        peak = juce::jmax (m, peak.load() * 0.9f);
        peakR = juce::jmax (m2, peakR.load() * 0.9f);
    }

private:
    Transport& transport;
    juce::SpinLock lock;
    std::shared_ptr<const AutoCurve> volCurve, panCurve;
    std::vector<std::shared_ptr<const AutoCurve>> retired;
    float lastL = 0, lastR = 0;
};

/** Small built-in synth, used when the system sound module is not available. */
class BasicSynth : public InternalProcessor
{
    struct Sound : juce::SynthesiserSound
    {
        bool appliesToNote (int) override { return true; }
        bool appliesToChannel (int) override { return true; }
    };
    struct Voice : juce::SynthesiserVoice
    {
        double phase = 0, inc = 0; float level = 0, lp = 0; juce::ADSR adsr;
        bool canPlaySound (juce::SynthesiserSound* s) override { return dynamic_cast<Sound*> (s) != nullptr; }
        void startNote (int note, float vel, juce::SynthesiserSound*, int) override
        {
            inc = juce::MidiMessage::getMidiNoteInHertz (note) / getSampleRate();
            level = vel * 0.22f; phase = 0; lp = 0;
            adsr.setSampleRate (getSampleRate());
            adsr.setParameters ({ 0.004f, 0.35f, 0.55f, 0.25f });
            adsr.noteOn();
        }
        void stopNote (float, bool tail) override { if (tail) adsr.noteOff(); else { adsr.reset(); clearCurrentNote(); } }
        void pitchWheelMoved (int) override {}
        void controllerMoved (int, int) override {}
        void renderNextBlock (juce::AudioBuffer<float>& out, int start, int num) override
        {
            if (! adsr.isActive()) return;
            for (int i = 0; i < num; ++i)
            {
                const float saw = (float) (2.0 * phase - 1.0);
                phase += inc; if (phase >= 1.0) phase -= 1.0;
                lp += 0.22f * (saw - lp);
                const float s = lp * level * adsr.getNextSample();
                for (int c = 0; c < out.getNumChannels(); ++c) out.addSample (c, start + i, s);
                if (! adsr.isActive()) { clearCurrentNote(); break; }
            }
        }
    };

public:
    BasicSynth() : InternalProcessor (BusesProperties().withOutput ("Out", juce::AudioChannelSet::stereo()))
    {
        for (int i = 0; i < 16; ++i) synth.addVoice (new Voice());
        synth.addSound (new Sound());
    }
    const juce::String getName() const override { return "Basic Synth"; }
    bool acceptsMidi() const override { return true; }
    void prepareToPlay (double sr, int) override { synth.setCurrentPlaybackSampleRate (sr); }
    void processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer& midi) override
    {
        buf.clear();
        synth.renderNextBlock (buf, midi, 0, buf.getNumSamples());
    }

private:
    juce::Synthesiser synth;
};

// ============================================================================
// Keys pressed in a plug-in window that the plug-in did not use are passed on to the app, so transport and editing shortcuts keep working there
// ============================================================================
namespace PluginKeys
{
    /** Set by the main window: runs the app's key command. Returns true if it used the key. */
    inline std::function<bool (const juce::KeyPress&)> handler;
    /** Which unused keys an app should still get: the space bar, function keys and anything with Command or Control held. */
    inline bool worthForwarding (const juce::KeyPress& k)
    {
        const auto m = k.getModifiers();
        if (m.isCommandDown() || m.isCtrlDown()) return true;
        const int c = k.getKeyCode();
        return c == juce::KeyPress::spaceKey || (c >= juce::KeyPress::F1Key && c <= juce::KeyPress::F12Key) || c == juce::KeyPress::escapeKey;
    }
    struct Forwarder : juce::KeyListener
    {
        std::function<bool (const juce::KeyPress&)> send;      // used when the window is not in the app's own process
        std::function<void()> close;                            // Cmd+W closes the plug-in window itself
        bool keyPressed (const juce::KeyPress& k, juce::Component*) override
        {
            if (close && k.getModifiers().isCommandDown() && ! k.getModifiers().isShiftDown() && (k.getKeyCode() == 'W' || k.getKeyCode() == 'w')) { close(); return true; }
            if (! worthForwarding (k)) return false;
            if (send) return send (k);
            return handler != nullptr && handler (k);
        }
    };
}

// ============================================================================
// Plug-in editor window
// ============================================================================
/** What a plug-in window holds: a bar with a bypass switch and the plug-in's name, then the plug-in's own editor. */
class PluginFrame : public juce::Component, private juce::Timer
{
public:
    PluginFrame (juce::AudioProcessor& p, juce::AudioProcessorEditor* ed, juce::String titleText, std::function<bool()> bypassed, std::function<void()> toggleBypass)
        : proc (p), editor (ed), title (std::move (titleText)), isBypassed (std::move (bypassed)), toggle (std::move (toggleBypass))
    {
        if (dynamic_cast<BuiltinFx*> (&p) != nullptr) barH = 0;
        addAndMakeVisible (*editor);
        setSize (juce::jmax (260, editor->getBoundsInParent().getWidth()), editor->getBoundsInParent().getHeight() + barH);
        startTimerHz (4);
    }
    void resized() override
    {
        if (busy) return;
        busy = true;
        if (editor->isResizable()) editor->setBounds (0, barH, getWidth(), getHeight() - barH);
        else editor->setTopLeftPosition ((getWidth() - editor->getBoundsInParent().getWidth()) / 2, barH);
        busy = false;
    }
    void childBoundsChanged (juce::Component* c) override
    {
        if (c != editor.get() || busy) return;
        busy = true;
        setSize (juce::jmax (260, editor->getBoundsInParent().getWidth()), editor->getBoundsInParent().getHeight() + barH);
        editor->setTopLeftPosition ((getWidth() - editor->getBoundsInParent().getWidth()) / 2, barH);
        busy = false;
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff2b2b2d));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1c1c1f), 0, 0, juce::Colour (0xff232326), 0, (float) barH, false));
        g.fillRect (0, 0, getWidth(), barH);
        g.setColour (juce::Colour (0xff1f1f21)); g.fillRect (0, barH - 1, getWidth(), 1);
        int x = 10;
        if (toggle)
        {
            const bool off = isBypassed && isBypassed();
            auto r = powerRect().toFloat();
            g.setColour (off ? juce::Colour (0xff1f1f22) : juce::Colour (0xff2e7cf6)); g.fillRoundedRectangle (r, 5.0f);
            auto c = r.getCentre();
            juce::Path p; p.addCentredArc (c.x, c.y + 0.5f, 5.0f, 5.0f, 0.0f, 0.7f, juce::MathConstants<float>::twoPi - 0.7f, true);
            g.setColour (off ? juce::Colour (0xff7a7d86) : juce::Colours::white);
            g.strokePath (p, juce::PathStrokeType (1.6f));
            g.fillRect (c.x - 0.8f, c.y - 6.5f, 1.6f, 6.0f);
            x = powerRect().getRight() + 10;
            if (off) { g.setColour (juce::Colour (0xffe6c14b)); g.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold))); g.drawText ("BYPASSED", getWidth() - 90, 0, 80, barH, juce::Justification::centredRight); }
        }
        // right side: the Parameters switch and, when the plug-in has factory presets, previous / name / next
        int right = getWidth() - 8;
        const auto pr = paramsRect(); (void) pr;
        {
            auto r = paramsRect().toFloat();
            g.setColour (showingGeneric ? juce::Colour (0xff2e7cf6) : juce::Colour (0xff1f1f22)); g.fillRoundedRectangle (r, 5.0f);
            g.setColour (showingGeneric ? juce::Colours::white : juce::Colour (0xffa9acb5)); g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
            g.drawText ("Parameters", r, juce::Justification::centred);
            right = paramsRect().getX() - 8;
        }
        if (proc.getNumPrograms() > 1)
        {
            auto nm = nameRect().toFloat();
            g.setColour (juce::Colour (0xff1f1f22)); g.fillRoundedRectangle (nm, 5.0f);
            g.setColour (juce::Colour (0xffdcdee4)); g.setFont (juce::Font (juce::FontOptions (11.5f)));
            g.drawText (proc.getProgramName (proc.getCurrentProgram()), nm.reduced (8.0f, 0.0f), juce::Justification::centredLeft, true);
            g.setColour (juce::Colour (0xffa9acb5));
            g.drawText ("<", prevRect(), juce::Justification::centred); g.drawText (">", nextRect(), juce::Justification::centred);
            right = prevRect().getX() - 8;
        }
        g.setColour (juce::Colour (0xffdcdee4)); g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
        g.drawText (title, x, 0, juce::jmax (40, right - x), barH, juce::Justification::centredLeft, true);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto p = e.getPosition();
        if (toggle && powerRect().contains (p)) { toggle(); repaint(); return; }
        if (paramsRect().contains (p)) { setGeneric (! showingGeneric); return; }
        if (proc.getNumPrograms() > 1)
        {
            const int n = proc.getNumPrograms(), cur = proc.getCurrentProgram();
            if (prevRect().contains (p)) { proc.setCurrentProgram ((cur + n - 1) % n); repaint(); return; }
            if (nextRect().contains (p)) { proc.setCurrentProgram ((cur + 1) % n); repaint(); return; }
            if (nameRect().contains (p))
            {
                juce::PopupMenu m;
                for (int i = 0; i < juce::jmin (n, 400); ++i) m.addItem (i + 1, proc.getProgramName (i), true, i == cur);
                NativeMenu::show (m, juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (nameRect())), [this, safe = juce::Component::SafePointer<PluginFrame> (this)] (int r)
                { if (safe != nullptr && r > 0) { proc.setCurrentProgram (r - 1); repaint(); } });
            }
        }
    }
    /** Switches between the plug-in's own window and a plain list of its parameters (useful when the plug-in's window is hard to use or does not open). */
    void setGeneric (bool on)
    {
        if (on == showingGeneric) return;
        showingGeneric = on;
        busy = true;
        if (on)
        {
            nativeHolder = std::move (editor);                    // the plug-in's own editor is kept hidden so it can come back
            nativeHolder->setVisible (false);
            editor = std::make_unique<juce::GenericAudioProcessorEditor> (proc);
            addAndMakeVisible (*editor);
        }
        else
        {
            editor.reset();
            editor = std::move (nativeHolder);
            editor->setVisible (true);
        }
        busy = false;
        setSize (juce::jmax (360, editor->getWidth()), editor->getHeight() + barH);
        resized(); repaint();
    }
    bool isGenericEditor() const { return dynamic_cast<juce::GenericAudioProcessorEditor*> (editor.get()) != nullptr; }
    int barH = 30;            // Logic-style built-in effects draw their own header (with the same power button), so the bar is left out for them

private:
    juce::AudioProcessor& proc;
    std::unique_ptr<juce::AudioProcessorEditor> editor, nativeHolder;
    bool showingGeneric = false;
    juce::Rectangle<int> paramsRect() const { return { getWidth() - 88, 5, 80, 20 }; }
    juce::Rectangle<int> nextRect() const { return { paramsRect().getX() - 28, 5, 20, 20 }; }
    juce::Rectangle<int> nameRect() const { return { nextRect().getX() - 150, 5, 148, 20 }; }
    juce::Rectangle<int> prevRect() const { return { nameRect().getX() - 22, 5, 20, 20 }; }
    juce::String title;
    std::function<bool()> isBypassed;
    std::function<void()> toggle;
    bool busy = false, lastOff = false;
    juce::Rectangle<int> powerRect() const { return { 8, 5, 26, 20 }; }
    void timerCallback() override { const bool off = isBypassed && isBypassed(); if (off != lastOff) { lastOff = off; repaint(); } }
};

class PluginWindow : public juce::DocumentWindow
{
public:
    PluginWindow (juce::AudioProcessor& p, const juce::String& title, std::function<bool()> bypassed, std::function<void()> toggleBypass,
                  std::function<void (PluginWindow*)> onClose)
        : DocumentWindow (title, juce::Colour (0xff1f2025), DocumentWindow::closeButton | DocumentWindow::minimiseButton),
          processor (p), closed (std::move (onClose))
    {
        setUsingNativeTitleBar (true);
        keys.close = [this] { closeButtonPressed(); };
        addKeyListener (&keys);
        // JUCE refuses to make a second editor while one is still registered as active (it returns null, and the window then fell back to the plain parameter list),
        // so an editor left over from an earlier window is cleared first, and the built-in effects are given an editor that never registers as active
        juce::AudioProcessorEditor* ed = nullptr;
        if (p.hasEditor())
        {
            if (auto* old = p.getActiveEditor()) if (old->getParentComponent() == nullptr) delete old;
            if (auto* bf = dynamic_cast<BuiltinFx*> (&p)) ed = bf->createEditor(); else ed = p.createEditorIfNeeded();
        }
        if (ed == nullptr) ed = new juce::GenericAudioProcessorEditor (p);
        const bool canResize = ed->isResizable();
        setContentOwned (new PluginFrame (p, ed, title, std::move (bypassed), std::move (toggleBypass)), true);
        setResizable (canResize, false);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
    }
    ~PluginWindow() override { removeKeyListener (&keys); clearContentComponent(); }
    void closeButtonPressed() override { if (closed) closed (this); }
    juce::AudioProcessor& processor;
    PluginKeys::Forwarder keys;

private:
    std::function<void (PluginWindow*)> closed;
};

#include "PluginHost.h"
#include "EngineClass.h"
