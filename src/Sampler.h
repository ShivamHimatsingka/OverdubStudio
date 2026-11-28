#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>

// A sampler instrument: audio files mapped over key and velocity ranges, played at the right pitch with an envelope and optional
// looping. Zones come from audio files (root note taken from the file name when it has one) or from an SFZ file
// (sample, key/lokey/hikey, pitch_keycenter, lovel/hivel, tune, volume, loop_mode, loop_start/loop_end, offset).

class SamplerInstrument : public juce::AudioProcessor
{
public:
    struct Zone
    {
        juce::String file; int root = 60, lo = 0, hi = 127, loVel = 1, hiVel = 127;
        double tuneCents = 0, volumeDb = 0;
        bool loop = false; juce::int64 loopStart = 0, loopEnd = 0, offset = 0;      // frames; loopEnd 0 = the end of the sample
        bool oneShot = false;       // plays to its end whatever the note length (drums); a new hit of the same pad, or of its choke group, cuts the one still sounding
        int choke = 0;              // 0 = none; pads with the same number cut each other (an open and a closed hi-hat)
    };

    SamplerInstrument() : juce::AudioProcessor (BusesProperties().withOutput ("Out", juce::AudioChannelSet::stereo()))
    {
        formats.registerBasicFormats();
        sounds = std::make_shared<const std::vector<std::shared_ptr<Sound>>>();
    }

    const juce::String getName() const override { return "Sampler"; }
    void prepareToPlay (double sr, int) override { rate = sr; for (auto& v : voices) v.active = false; }
    void releaseResources() override {}
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return release; }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer& midi) override
    {
        buf.clear();
        std::shared_ptr<const std::vector<std::shared_ptr<Sound>>> snap;
        { const juce::SpinLock::ScopedLockType sl (lock); snap = sounds; }
        const int n = buf.getNumSamples();
        if (const int pn = pendingNote.exchange (-1); pn >= 0) noteOn (*snap, pn, pendingVel.load());
        int done = 0;
        auto render = [&] (int upTo) { if (upTo > done) { renderVoices (buf, done, upTo - done); done = upTo; } };
        for (auto meta : midi)
        {
            render (meta.samplePosition);
            const auto m = meta.getMessage();
            if (m.isNoteOn()) noteOn (*snap, m.getNoteNumber(), m.getVelocity());
            else if (m.isNoteOff()) noteOff (m.getNoteNumber());
            else if (m.isAllNotesOff() || m.isAllSoundOff()) for (auto& v : voices) if (v.active) v.env.noteOff();
        }
        render (n);
        buf.applyGain (gain);
    }

    // ---------- zones ----------
    std::vector<Zone> zones() const { const juce::SpinLock::ScopedLockType sl (lock); std::vector<Zone> z; for (auto& s : *sounds) z.push_back (s->z); return z; }
    int numLoaded() const { const juce::SpinLock::ScopedLockType sl (lock); return (int) sounds->size(); }
    void clearZones() { publish ({}); }

    /** Adds one zone (or replaces nothing: use setZones for edits). */
    bool addZone (const Zone& z)
    {
        auto s = load (z);
        if (s == nullptr) return false;
        std::vector<std::shared_ptr<Sound>> next; { const juce::SpinLock::ScopedLockType sl (lock); next = *sounds; }
        next.push_back (s); publish (std::move (next));
        return true;
    }
    /** Replaces every zone (used by the editor); sample data that is already loaded is reused. */
    void setZones (const std::vector<Zone>& zs)
    {
        std::vector<std::shared_ptr<Sound>> old; { const juce::SpinLock::ScopedLockType sl (lock); old = *sounds; }
        std::vector<std::shared_ptr<Sound>> next;
        for (auto& z : zs)
        {
            std::shared_ptr<Sound> s;
            for (auto& o : old) if (o->z.file == z.file) { s = std::make_shared<Sound>(); s->data = o->data; s->rate = o->rate; break; }
            if (s != nullptr) { s->z = z; next.push_back (s); } else if (auto l = load (z)) next.push_back (l);
        }
        publish (std::move (next));
    }

    int loadFiles (const juce::Array<juce::File>& files)
    {
        struct F { juce::File f; int root; };
        std::vector<F> list;
        int fallback = 36;
        for (auto& f : files) { const int r = rootFromName (f.getFileNameWithoutExtension()); list.push_back ({ f, r >= 0 ? r : fallback }); fallback += 1; }
        std::sort (list.begin(), list.end(), [] (const F& a, const F& b) { return a.root < b.root; });
        std::vector<Zone> zs;
        for (size_t i = 0; i < list.size(); ++i)
        {
            Zone z; z.file = list[i].f.getFullPathName(); z.root = list[i].root;
            z.lo = i == 0 ? 0 : (list[i - 1].root + list[i].root) / 2 + 1;
            z.hi = i + 1 == list.size() ? 127 : (list[i].root + list[i + 1].root) / 2;
            zs.push_back (z);
        }
        setZones ({});
        int n = 0; for (auto& z : zs) if (addZone (z)) ++n;
        return n;
    }

    int loadSfz (const juce::File& sfz)
    {
        const auto text = sfz.loadFileAsString();
        struct Opcodes { std::map<juce::String, juce::String> v; };
        Opcodes group, region; bool inRegion = false;
        std::vector<Opcodes> regions;
        juce::String defaultPath;
        auto flush = [&] { if (inRegion) { Opcodes m = group; for (auto& kv : region.v) m.v[kv.first] = kv.second; regions.push_back (m); } region.v.clear(); };
        for (auto line : juce::StringArray::fromLines (text))
        {
            line = line.upToFirstOccurrenceOf ("//", false, false).trim();
            while (line.isNotEmpty())
            {
                if (line.startsWith ("<"))
                {
                    const auto tag = line.substring (1).upToFirstOccurrenceOf (">", false, false);
                    line = line.fromFirstOccurrenceOf (">", false, false).trim();
                    if (tag == "region") { flush(); inRegion = true; }
                    else if (tag == "group" || tag == "global" || tag == "master") { flush(); inRegion = false; group.v.clear(); }
                    else { flush(); inRegion = false; }
                    continue;
                }
                const auto eq = line.indexOfChar ('=');
                if (eq < 0) { line = {}; break; }
                const auto key = line.substring (0, eq).trim();
                auto rest = line.substring (eq + 1);
                int end = rest.length();
                for (int i = 0; i < rest.length(); ++i)
                    if (rest[i] == ' ')
                    {
                        int j = i + 1; while (j < rest.length() && (juce::CharacterFunctions::isLetterOrDigit (rest[j]) || rest[j] == '_')) ++j;
                        if (j < rest.length() && rest[j] == '=' && j > i + 1) { end = i; break; }
                    }
                const auto val = rest.substring (0, end).trim();
                line = rest.substring (end).trim();
                (inRegion ? region : group).v[key] = val;
                if (key == "default_path") defaultPath = val;
            }
        }
        flush();
        std::vector<Zone> zs;
        for (auto& r : regions)
        {
            auto sample = r.v["sample"];
            if (sample.isEmpty()) continue;
            sample = sample.replaceCharacter ('\\', '/');
            juce::File f = sfz.getSiblingFile (defaultPath.replaceCharacter ('\\', '/')).getChildFile (sample);
            if (! f.existsAsFile()) f = sfz.getParentDirectory().getChildFile (sample);
            Zone z; z.file = f.getFullPathName();
            auto num = [&] (const char* name, int def) { auto it = r.v.find (name); return it == r.v.end() ? def : noteFromText (it->second, def); };
            const int k = num ("key", -1);
            z.lo = k >= 0 ? k : num ("lokey", 0); z.hi = k >= 0 ? k : num ("hikey", 127);
            z.root = num ("pitch_keycenter", k >= 0 ? k : 60);
            z.loVel = juce::jlimit (1, 127, num ("lovel", 1)); z.hiVel = juce::jlimit (1, 127, num ("hivel", 127));
            if (r.v.count ("tune")) z.tuneCents = r.v["tune"].getDoubleValue();
            if (r.v.count ("volume")) z.volumeDb = r.v["volume"].getDoubleValue();
            const auto lm = r.v.count ("loop_mode") ? r.v["loop_mode"] : juce::String();
            z.loop = lm == "loop_continuous" || lm == "loop_sustain";
            if (r.v.count ("loop_start")) z.loopStart = (juce::int64) r.v["loop_start"].getLargeIntValue();
            if (r.v.count ("loop_end")) z.loopEnd = (juce::int64) r.v["loop_end"].getLargeIntValue();
            if (r.v.count ("offset")) z.offset = (juce::int64) r.v["offset"].getLargeIntValue();
            zs.push_back (z);
        }
        setZones ({});
        int n = 0; for (auto& z : zs) if (addZone (z)) ++n;
        return n;
    }

    // ---------- state ----------
    void getStateInformation (juce::MemoryBlock& mb) override
    {
        juce::XmlElement x ("Sampler");
        x.setAttribute ("gain", (double) gain); x.setAttribute ("attack", attack); x.setAttribute ("release", release); x.setAttribute ("drum", drumRack);
        for (auto& z : zones())
        {
            auto* e = x.createNewChildElement ("Zone");
            e->setAttribute ("file", z.file); e->setAttribute ("root", z.root); e->setAttribute ("lo", z.lo); e->setAttribute ("hi", z.hi); e->setAttribute ("tune", z.tuneCents);
            e->setAttribute ("lovel", z.loVel); e->setAttribute ("hivel", z.hiVel); e->setAttribute ("vol", z.volumeDb);
            e->setAttribute ("loop", z.loop); e->setAttribute ("ls", (double) z.loopStart); e->setAttribute ("le", (double) z.loopEnd); e->setAttribute ("off", (double) z.offset); e->setAttribute ("oneshot", z.oneShot); e->setAttribute ("choke", z.choke);
        }
        copyXmlToBinary (x, mb);
    }
    void setStateInformation (const void* data, int size) override
    {
        auto x = getXmlFromBinary (data, size);
        if (x == nullptr || ! x->hasTagName ("Sampler")) return;
        gain = (float) x->getDoubleAttribute ("gain", 1.0); attack = x->getDoubleAttribute ("attack", 0.002); release = x->getDoubleAttribute ("release", 0.3); drumRack = x->getBoolAttribute ("drum", false);
        std::vector<Zone> zs;
        for (auto* e : x->getChildWithTagNameIterator ("Zone"))
        {
            Zone z; z.file = e->getStringAttribute ("file"); z.root = e->getIntAttribute ("root", 60); z.lo = e->getIntAttribute ("lo", 0); z.hi = e->getIntAttribute ("hi", 127); z.tuneCents = e->getDoubleAttribute ("tune", 0);
            z.loVel = e->getIntAttribute ("lovel", 1); z.hiVel = e->getIntAttribute ("hivel", 127); z.volumeDb = e->getDoubleAttribute ("vol", 0);
            z.oneShot = e->getBoolAttribute ("oneshot", false); z.choke = e->getIntAttribute ("choke", 0); z.loop = e->getBoolAttribute ("loop", false); z.loopStart = (juce::int64) e->getDoubleAttribute ("ls", 0); z.loopEnd = (juce::int64) e->getDoubleAttribute ("le", 0); z.offset = (juce::int64) e->getDoubleAttribute ("off", 0);
            zs.push_back (z);
        }
        setZones ({});
        for (auto& z : zs) addZone (z);
    }

    float gain = 1.0f;
    double attack = 0.002, release = 0.3;
    bool drumRack = false;          // shown as a grid of pads (see DrumRackEditor)
    /** Sets up a drum rack: the files become pads on consecutive keys from C1 (36), each played to its end, with the file name as the pad's name. Returns the number of pads. */
    /** Plays a note now (from the interface thread), for auditioning pads. */
    void auditionNote (int note, int vel) { pendingVel = vel; pendingNote = note; }
    std::atomic<int> pendingNote { -1 }, pendingVel { 100 };
    int loadPads (const juce::Array<juce::File>& files)
    {
        std::vector<Zone> zs; int key = 36;
        for (auto& f : files) { if (key > 51) break; Zone z; z.file = f.getFullPathName(); z.root = z.lo = z.hi = key++; z.oneShot = true; zs.push_back (z); }
        setZones ({}); int n = 0; for (auto& z : zs) if (addZone (z)) ++n;
        drumRack = true; return n;
    }

    static int noteFromText (const juce::String& t, int def)
    {
        const auto s = t.trim();
        if (s.containsOnly ("0123456789")) return juce::jlimit (0, 127, s.getIntValue());
        static const int base[7] = { 9, 11, 0, 2, 4, 5, 7 };
        const auto c = juce::CharacterFunctions::toLowerCase (s[0]);
        if (c < 'a' || c > 'g') return def;
        int pc = base[c - 'a'], i = 1;
        if (s[i] == '#') { ++pc; ++i; } else if (s[i] == 'b') { --pc; ++i; }
        if (! (juce::CharacterFunctions::isDigit (s[i]) || s[i] == '-')) return def;
        return juce::jlimit (0, 127, (s.substring (i).getIntValue() + 1) * 12 + pc);
    }
    static int rootFromName (const juce::String& name)
    {
        for (int i = name.length() - 1; i >= 0; --i)
            if (i > 0 && juce::CharacterFunctions::isDigit (name[i]) && ! juce::CharacterFunctions::isDigit (name[i - 1]) && name[i - 1] != '-')
            {
                int s = i - 1; if ((name[s] == '#' || name[s] == 'b') && s > 0) --s;
                const int n = noteFromText (name.substring (s), -1);
                if (n >= 0 && juce::CharacterFunctions::isLetter (name[s]) && (s == 0 || ! juce::CharacterFunctions::isLetter (name[s - 1]))) return n;
            }
        const auto digits = name.fromLastOccurrenceOf ("_", false, false);
        if (digits.isNotEmpty() && digits.containsOnly ("0123456789") && digits.getIntValue() <= 127) return digits.getIntValue();
        return -1;
    }

private:
    struct Sound { Zone z; std::shared_ptr<juce::AudioBuffer<float>> data; double rate = 44100; };
    struct Voice { std::shared_ptr<Sound> sound; double pos = 0, inc = 1; float gain = 1; int note = -1; bool active = false, released = false; juce::ADSR env; };

    std::shared_ptr<Sound> load (const Zone& z)
    {
        std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (juce::File (z.file)));
        if (r == nullptr || r->lengthInSamples <= 0) return nullptr;
        auto s = std::make_shared<Sound>();
        s->z = z; s->rate = r->sampleRate;
        s->data = std::make_shared<juce::AudioBuffer<float>> (2, (int) r->lengthInSamples);
        r->read (s->data.get(), 0, (int) r->lengthInSamples, 0, true, true);
        if (r->numChannels == 1) s->data->copyFrom (1, 0, *s->data, 0, 0, s->data->getNumSamples());
        return s;
    }
    void publish (std::vector<std::shared_ptr<Sound>> v)
    {
        auto next = std::make_shared<const std::vector<std::shared_ptr<Sound>>> (std::move (v));
        const juce::SpinLock::ScopedLockType sl (lock);
        sounds = next;
    }
    void noteOn (const std::vector<std::shared_ptr<Sound>>& snap, int note, int vel)
    {
        for (auto& s : snap)
        {
            if (note < s->z.lo || note > s->z.hi || vel < s->z.loVel || vel > s->z.hiVel) continue;
            Voice* v = nullptr;
            for (auto& x : voices) if (! x.active) { v = &x; break; }
            if (v == nullptr) { v = &voices[0]; for (auto& x : voices) if (x.released) { v = &x; break; } }
            if (s->z.oneShot) for (auto& o : voices) if (o.active && o.sound != nullptr && o.sound->z.oneShot && (o.note == note || (s->z.choke != 0 && o.sound->z.choke == s->z.choke))) o.active = false;     // a new hit cuts the pad's own tail and its choke group
            v->sound = s; v->note = note; v->active = true; v->released = false;
            v->pos = (double) s->z.offset;
            v->inc = std::pow (2.0, (note - s->z.root + s->z.tuneCents / 100.0) / 12.0) * s->rate / rate;
            v->gain = (float) (std::pow (vel / 127.0, 1.5) * juce::Decibels::decibelsToGain (s->z.volumeDb));
            v->env.setSampleRate (rate); v->env.setParameters ({ (float) attack, 0.0f, 1.0f, (float) release });
            v->env.noteOn();
        }
    }
    void noteOff (int note) { for (auto& v : voices) if (v.active && v.note == note && ! v.released && ! (v.sound != nullptr && v.sound->z.oneShot)) { v.released = true; v.env.noteOff(); } }
    void renderVoices (juce::AudioBuffer<float>& out, int start, int count)
    {
        for (auto& v : voices)
        {
            if (! v.active) continue;
            auto& d = *v.sound->data; const auto& z = v.sound->z;
            const int len = d.getNumSamples();
            const double loopEnd = z.loopEnd > 0 ? (double) juce::jmin<juce::int64> (z.loopEnd, len) : (double) len, loopStart = (double) z.loopStart;
            const float* l = d.getReadPointer (0); const float* r = d.getReadPointer (1);
            float* ol = out.getWritePointer (0, start); float* orr = out.getNumChannels() > 1 ? out.getWritePointer (1, start) : nullptr;
            for (int i = 0; i < count; ++i)
            {
                if (z.loop && loopEnd > loopStart + 2 && v.pos >= loopEnd - 1) v.pos = loopStart + (v.pos - (loopEnd - 1));
                if (v.pos >= len - 1) { v.active = false; break; }
                const int i0 = (int) v.pos; const float fr = (float) (v.pos - i0);
                const float e = v.env.getNextSample() * v.gain;
                ol[i] += (l[i0] + (l[i0 + 1] - l[i0]) * fr) * e;
                if (orr != nullptr) orr[i] += (r[i0] + (r[i0 + 1] - r[i0]) * fr) * e;
                v.pos += v.inc;
                if (! v.env.isActive()) { v.active = false; break; }
            }
        }
    }

    double rate = 44100;
    juce::AudioFormatManager formats;
    mutable juce::SpinLock lock;
    std::shared_ptr<const std::vector<std::shared_ptr<Sound>>> sounds;
    std::array<Voice, 64> voices;
};

/** A small editor for the sampler: one row per zone, with its key range, velocity range, root, loop switch and volume. */
class SamplerEditor : public juce::AudioProcessorEditor
{
public:
    explicit SamplerEditor (SamplerInstrument& s) : juce::AudioProcessorEditor (s), sampler (s)
    {
        setSize (820, 360);
        addAndMakeVisible (add); addAndMakeVisible (remove);
        add.onClick = [this]
        {
            chooser = std::make_unique<juce::FileChooser> ("Add samples", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.m4a");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems, [this] (const juce::FileChooser& fc)
            {
                auto zs = sampler.zones();
                for (auto& f : fc.getResults()) { SamplerInstrument::Zone z; z.file = f.getFullPathName(); const int r = SamplerInstrument::rootFromName (f.getFileNameWithoutExtension()); z.root = r >= 0 ? r : 60; z.lo = z.hi = z.root; zs.push_back (z); }
                sampler.setZones (zs); rebuild();
            });
        };
        remove.onClick = [this] { auto zs = sampler.zones(); if (selected >= 0 && selected < (int) zs.size()) { zs.erase (zs.begin() + selected); sampler.setZones (zs); selected = -1; rebuild(); } };
        rebuild();
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff1d1d21));
        g.setColour (juce::Colour (0xffbcbcc1)); g.setFont (12.0f);
        const int xs[] = { 12, 250, 322, 394, 466, 538, 610, 700 };
        const char* heads[] = { "Sample", "Root", "Low key", "High key", "Low vel", "High vel", "Volume dB", "Loop" };
        for (int i = 0; i < 8; ++i) g.drawText (heads[i], xs[i], 8, 80, 18, juce::Justification::centredLeft);
        g.setColour (juce::Colour (0xff1f1f21)); g.fillRect (0, 28, getWidth(), 1);
        if (rows.empty()) { g.setColour (juce::Colour (0xffbcbcc1)); g.setFont (13.0f); g.drawText ("No samples yet. Choose Add Samples to build an instrument from audio files.", getLocalBounds().withTrimmedTop (28).withTrimmedBottom (60), juce::Justification::centred); }
        g.setColour (juce::Colour (0xff1e1e21));
        for (int i = 0; i < (int) rows.size(); ++i) if (i == selected) g.fillRect (0, 28 + i * 30, getWidth(), 30);
    }
    void resized() override { add.setBounds (12, getHeight() - 34, 130, 26); remove.setBounds (150, getHeight() - 34, 130, 26); layoutRows(); }
    void mouseDown (const juce::MouseEvent& e) override { selected = (e.y - 28) / 30; if (selected >= (int) rows.size()) selected = -1; repaint(); }

private:
    struct Row
    {
        juce::Label name; juce::Slider root, lo, hi, loV, hiV, vol; juce::ToggleButton loop;
    };
    SamplerInstrument& sampler;
    std::vector<std::unique_ptr<Row>> rows;
    juce::TextButton add { "Add Samples..." }, remove { "Remove Selected" };
    std::unique_ptr<juce::FileChooser> chooser;
    int selected = -1;
    bool building = false;

    void rebuild()
    {
        building = true;
        rows.clear();
        const auto zs = sampler.zones();
        for (size_t i = 0; i < zs.size(); ++i)
        {
            auto r = std::make_unique<Row>();
            r->name.setText (juce::File (zs[i].file).getFileName(), juce::dontSendNotification); r->name.setColour (juce::Label::textColourId, juce::Colours::white);
            auto setup = [this] (juce::Slider& s, double mn, double mx, double v, double step)
            { s.setSliderStyle (juce::Slider::LinearBar); s.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 50, 20); s.setRange (mn, mx, step); s.setValue (v, juce::dontSendNotification); s.onValueChange = [this] { commit(); }; addAndMakeVisible (s); };
            setup (r->root, 0, 127, zs[i].root, 1); setup (r->lo, 0, 127, zs[i].lo, 1); setup (r->hi, 0, 127, zs[i].hi, 1);
            setup (r->loV, 1, 127, zs[i].loVel, 1); setup (r->hiV, 1, 127, zs[i].hiVel, 1); setup (r->vol, -24, 12, zs[i].volumeDb, 0.5);
            r->loop.setToggleState (zs[i].loop, juce::dontSendNotification); r->loop.onClick = [this] { commit(); };
            addAndMakeVisible (r->name); addAndMakeVisible (r->loop);
            rows.push_back (std::move (r));
        }
        building = false;
        layoutRows(); repaint();
    }
    void layoutRows()
    {
        const int xs[] = { 12, 250, 322, 394, 466, 538, 610, 700 };
        for (size_t i = 0; i < rows.size(); ++i)
        {
            const int y = 30 + (int) i * 30;
            rows[i]->name.setBounds (xs[0], y, 230, 22);
            juce::Slider* sl[] = { &rows[i]->root, &rows[i]->lo, &rows[i]->hi, &rows[i]->loV, &rows[i]->hiV, &rows[i]->vol };
            for (int k = 0; k < 6; ++k) sl[k]->setBounds (xs[k + 1], y, 68, 22);
            rows[i]->loop.setBounds (xs[7], y, 60, 22);
        }
    }
    void commit()
    {
        if (building) return;
        auto zs = sampler.zones();
        for (size_t i = 0; i < zs.size() && i < rows.size(); ++i)
        {
            zs[i].root = (int) rows[i]->root.getValue(); zs[i].lo = (int) rows[i]->lo.getValue(); zs[i].hi = (int) rows[i]->hi.getValue();
            zs[i].loVel = (int) rows[i]->loV.getValue(); zs[i].hiVel = (int) rows[i]->hiV.getValue(); zs[i].volumeDb = rows[i]->vol.getValue(); zs[i].loop = rows[i]->loop.getToggleState();
        }
        sampler.setZones (zs);
    }
};


/** A drum rack: sixteen pads (C1 to D#2, the first at the bottom left like a drum machine). Click a pad to hear it, click an empty pad or drop a file on it to load a sample,
    right-click for the pad's name, volume, pitch and choke group. */
class DrumRackEditor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit DrumRackEditor (SamplerInstrument& s) : juce::AudioProcessorEditor (s), sampler (s) { setSize (520, 540); startTimerHz (10); }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff17171a));
        const auto zs = sampler.zones();
        for (int pad = 0; pad < 16; ++pad)
        {
            auto r = padRect (pad).toFloat(); const int key = 36 + pad;
            const SamplerInstrument::Zone* z = nullptr; for (auto& q : zs) if (q.lo <= key && q.hi >= key) z = &q;
            g.setGradientFill (juce::ColourGradient (z != nullptr ? juce::Colour (0xff3a3d46) : juce::Colour (0xff25262b), r.getX(), r.getY(), z != nullptr ? juce::Colour (0xff2b2d34) : juce::Colour (0xff1e1f23), r.getX(), r.getBottom(), false));
            g.fillRoundedRectangle (r, 10.0f);
            g.setColour (lit == pad ? juce::Colour (0xff2f7bf6) : juce::Colours::white.withAlpha (z != nullptr ? 0.16f : 0.07f)); g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, lit == pad ? 2.4f : 1.0f);
            if (lit == pad) { g.setColour (juce::Colour (0xff2f7bf6).withAlpha (0.25f)); g.fillRoundedRectangle (r, 10.0f); }
            g.setColour (juce::Colours::white.withAlpha (0.45f)); g.setFont (juce::Font (juce::FontOptions (11.0f)));
            g.drawText (juce::MidiMessage::getMidiNoteName (key, true, true, 3), r.reduced (8.0f, 6.0f), juce::Justification::topLeft);
            if (z != nullptr) { g.setColour (juce::Colours::white); g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold))); g.drawText (juce::File (z->file).getFileNameWithoutExtension(), r.reduced (8.0f, 4.0f), juce::Justification::centred, true);
                                if (z->choke != 0) { g.setColour (juce::Colour (0xffffd24a)); g.setFont (juce::Font (juce::FontOptions (10.0f))); g.drawText ("choke " + juce::String (z->choke), r.reduced (8.0f, 6.0f), juce::Justification::bottomRight); } }
            else { g.setColour (juce::Colours::white.withAlpha (0.3f)); g.setFont (juce::Font (juce::FontOptions (22.0f))); g.drawText ("+", r, juce::Justification::centred); }
        }
        g.setColour (juce::Colours::white.withAlpha (0.4f)); g.setFont (juce::Font (juce::FontOptions (11.0f)));
        g.drawText ("Click a pad to hear it. Empty pad: click to load a sample, or drop a file on it. Right-click for pitch, volume and choke group.", getLocalBounds().removeFromBottom (36).reduced (14, 0), juce::Justification::centredLeft);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const int pad = padAt (e.getPosition()); if (pad < 0) return;
        const int key = 36 + pad; auto zs = sampler.zones(); int zi = -1; for (size_t i = 0; i < zs.size(); ++i) if (zs[i].lo <= key && zs[i].hi >= key) zi = (int) i;
        if (e.mods.isPopupMenu())
        {
            juce::PopupMenu m; m.addItem (1, "Load a Sample..."); m.addItem (2, "Clear the Pad", zi >= 0);
            juce::PopupMenu vol, pit, ch; for (int d = -12; d <= 6; d += 3) vol.addItem (100 + d + 12, juce::String (d) + " dB", zi >= 0, zi >= 0 && std::abs (zs[(size_t) zi].volumeDb - d) < 0.1);
            for (int p = -12; p <= 12; p += 4) pit.addItem (200 + p + 12, (p > 0 ? "+" : "") + juce::String (p) + " semitones", zi >= 0, zi >= 0 && std::abs (zs[(size_t) zi].tuneCents - p * 100) < 1.0);
            ch.addItem (300, "None", zi >= 0, zi >= 0 && zs[(size_t) zi].choke == 0); for (int c = 1; c <= 4; ++c) ch.addItem (300 + c, "Group " + juce::String (c), zi >= 0, zi >= 0 && zs[(size_t) zi].choke == c);
            m.addSubMenu ("Volume", vol, zi >= 0); m.addSubMenu ("Pitch", pit, zi >= 0); m.addSubMenu ("Choke Group", ch, zi >= 0);
            NativeMenu::show (m, juce::PopupMenu::Options().withMousePosition(), [this, pad, key, zi] (int r)
            {
                auto z2 = sampler.zones();
                if (r == 1) loadInto (pad);
                else if (r == 2 && zi >= 0) { z2.erase (z2.begin() + zi); sampler.setZones (z2); repaint(); }
                else if (zi >= 0 && r >= 100 && r < 200) { z2[(size_t) zi].volumeDb = r - 112; sampler.setZones (z2); }
                else if (zi >= 0 && r >= 200 && r < 300) { z2[(size_t) zi].tuneCents = (r - 212) * 100.0; sampler.setZones (z2); }
                else if (zi >= 0 && r >= 300 && r <= 304) { z2[(size_t) zi].choke = r - 300; sampler.setZones (z2); repaint(); }
                juce::ignoreUnused (key);
            });
            return;
        }
        if (zi < 0) { loadInto (pad); return; }
        lit = pad; sampler.auditionNote (key, 100); repaint();
    }
    void mouseUp (const juce::MouseEvent&) override { lit = -1; repaint(); }
    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray& files, int x, int y) override
    {
        int pad = padAt ({ x, y }); if (pad < 0) pad = 0;
        for (auto& f : files) { if (pad > 15) break; putSample (pad++, juce::File (f)); }
        repaint();
    }
    void putSample (int pad, const juce::File& f)
    {
        auto zs = sampler.zones(); const int key = 36 + pad; std::erase_if (zs, [key] (const SamplerInstrument::Zone& z) { return z.lo <= key && z.hi >= key; });
        SamplerInstrument::Zone z; z.file = f.getFullPathName(); z.root = z.lo = z.hi = key; z.oneShot = true; zs.push_back (z); sampler.setZones (zs); sampler.drumRack = true;
    }
private:
    SamplerInstrument& sampler; int lit = -1; std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> padRect (int pad) const { const int col = pad % 4, row = 3 - pad / 4; auto a = getLocalBounds().reduced (14).withTrimmedBottom (30); const int w = a.getWidth() / 4, h = a.getHeight() / 4; return juce::Rectangle<int> (a.getX() + col * w, a.getY() + row * h, w, h).reduced (5); }
    int padAt (juce::Point<int> p) const { for (int i = 0; i < 16; ++i) if (padRect (i).contains (p)) return i; return -1; }
    void loadInto (int pad)
    {
        chooser = std::make_unique<juce::FileChooser> ("Choose a sample for this pad", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.m4a;*.caf");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, pad] (const juce::FileChooser& fc) { auto f = fc.getResult(); if (f.existsAsFile()) { putSample (pad, f); repaint(); } });
    }
    void timerCallback() override {}
};

inline juce::AudioProcessorEditor* SamplerInstrument::createEditor() { if (drumRack) return new DrumRackEditor (*this); return new SamplerEditor (*this); }
