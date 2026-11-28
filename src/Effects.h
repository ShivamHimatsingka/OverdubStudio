#pragma once
#include "SwiftAlert.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "Theme.h"
#include "Loudness.h"
#include <signalsmith-stretch.h>

// Built-in effects. They are ordinary processors with parameters, so they sit in the same
// effect slots as third-party plug-ins and can be automated the same way. Each one draws
// its own display (response curve, transfer curve, echo pattern...) above its knobs.

/** Colours of the Logic "legacy" plug-in look. */
struct LPal { static inline const juce::Colour mint { 0xffb1fcb2 }, mintDim { 0xff6d9a7f }, label { 0xff8794a8 }, dimText { 0xff5d6b80 }, darkFill { 0xff1f2d3d }, btn { 0xff34445a };
              static float textW (const juce::Font& f, const juce::String& t) { juce::GlyphArrangement ga; ga.addLineOfText (f, t, 0.0f, 0.0f); return ga.getBoundingBox (0, -1, true).getWidth(); } };

/** One control or decoration in a Logic-style plug-in window (the navy "legacy" look). Positions are in points, relative to the body. */
struct LItem
{
    enum Kind { Knob, HSlider, VSlider, Toggle, Menu, Segment, Display, Meters, Text, Panel, Rule } kind = Knob;
    juce::AudioParameterFloat* p = nullptr;
    juce::Rectangle<int> r;
    juce::String label, lo, hi, text;
    juce::StringArray opts;              // Menu / Segment: the choices (the parameter holds the index)
    int dec = 1;                         // decimals shown
    bool bipolar = false, big = false;
    juce::Colour colour;                 // Panel fill
    static LItem knob (juce::AudioParameterFloat* p, juce::Point<int> centre, const juce::String& label, const juce::String& lo = {}, const juce::String& hi = {}, int dec = 1) { LItem i; i.kind = Knob; i.p = p; i.r = juce::Rectangle<int> (0, 0, 96, 112).withCentre (centre); i.label = label; i.lo = lo; i.hi = hi; i.dec = dec; return i; }
    static LItem hslider (juce::AudioParameterFloat* p, juce::Rectangle<int> r, const juce::String& label, int dec = 1) { LItem i; i.kind = HSlider; i.p = p; i.r = r; i.label = label; i.dec = dec; return i; }
    static LItem vslider (juce::AudioParameterFloat* p, juce::Rectangle<int> r, const juce::String& label, int dec = 1) { LItem i; i.kind = VSlider; i.p = p; i.r = r; i.label = label; i.dec = dec; return i; }
    static LItem toggle (juce::AudioParameterFloat* p, juce::Rectangle<int> r, const juce::String& label) { LItem i; i.kind = Toggle; i.p = p; i.r = r; i.label = label; return i; }
    static LItem menu (juce::AudioParameterFloat* p, juce::Rectangle<int> r, const juce::String& label, juce::StringArray o) { LItem i; i.kind = Menu; i.p = p; i.r = r; i.label = label; i.opts = std::move (o); return i; }
    static LItem segment (juce::AudioParameterFloat* p, juce::Rectangle<int> r, juce::StringArray o) { LItem i; i.kind = Segment; i.p = p; i.r = r; i.opts = std::move (o); return i; }
    static LItem display (juce::Rectangle<int> r) { LItem i; i.kind = Display; i.r = r; return i; }
    static LItem meters (juce::Rectangle<int> r) { LItem i; i.kind = Meters; i.r = r; return i; }
    static LItem textAt (juce::Rectangle<int> r, const juce::String& t, bool big = false) { LItem i; i.kind = Text; i.r = r; i.text = t; i.big = big; return i; }
    static LItem panel (juce::Rectangle<int> r, juce::Colour c) { LItem i; i.kind = Panel; i.r = r; i.colour = c; return i; }
    static LItem rule (juce::Rectangle<int> r) { LItem i; i.kind = Rule; i.r = r; return i; }
};

class BuiltinFx : public juce::AudioProcessor
{
public:
    BuiltinFx (const juce::String& n, juce::Colour accentColour)
        : juce::AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo())
                                                  .withOutput ("Out", juce::AudioChannelSet::stereo())), accent (accentColour), fxName (n) {}

    const juce::String getName() const override { return fxName; }
    /** Audio thread: the side-chain signal for the next block (valid for that block only). Effects that can use it override useSidechain(). */
    virtual bool useSidechain() const { return false; }
    const float* scL = nullptr; const float* scR = nullptr;
    void releaseResources() override {}
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& mb) override
    {
        const auto s = stateString();
        mb.append (s.toRawUTF8(), s.getNumBytesAsUTF8());
    }
    void setStateInformation (const void* data, int size) override { applyState (juce::String::fromUTF8 ((const char*) data, size)); }

    juce::String stateString() const { juce::String s; for (auto* p : floats) s << p->paramID << "=" << p->get() << ";"; return s; }
    void applyState (const juce::String& st)
    {
        for (auto& pair : juce::StringArray::fromTokens (st, ";", ""))
            for (auto* p : floats)
                if (p->paramID == pair.upToFirstOccurrenceOf ("=", false, false))
                    p->setValueNotifyingHost (p->convertTo0to1 (juce::jlimit (p->range.start, p->range.end, (float) pair.fromFirstOccurrenceOf ("=", false, false).getDoubleValue())));
    }
    juce::String defaultState() const { juce::String s; for (auto* p : floats) s << p->paramID << "=" << p->convertFrom0to1 (static_cast<juce::AudioProcessorParameter*> (p)->getDefaultValue()) << ";"; return s; }

    // ---- the plug-in window header: bypass, presets, compare, copy/paste, undo/redo, side chain ----
    std::function<bool()> hostBypassed;                    // set by the engine when the effect sits in a channel slot
    std::function<void()> hostToggle;
    std::function<std::vector<std::pair<int, juce::String>>()> scSources;   // tracks that can drive the side chain (id, name)
    std::function<int()> scCurrent;
    std::function<void (int)> scPick;
    bool powered() const { return ! hostBypassed || ! hostBypassed(); }

    /** Factory presets: the defaults plus whatever the effect adds (name, state). */
    virtual std::vector<std::pair<juce::String, juce::String>> factoryPresets() const { return {}; }
    juce::File presetFolder() const { return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("OverdubStudio/Presets").getChildFile (fxName); }
    struct PresetEntry { juce::String name, state; bool user = false; };
    std::vector<PresetEntry> allPresets() const
    {
        std::vector<PresetEntry> v;
        v.push_back ({ "Default", defaultState(), false });
        for (auto& f : factoryPresets()) v.push_back ({ f.first, f.second, false });
        auto files = presetFolder().findChildFiles (juce::File::findFiles, false, "*.preset");
        files.sort();
        for (auto& f : files) v.push_back ({ f.getFileNameWithoutExtension(), f.loadFileAsString(), true });
        return v;
    }
    bool saveUserPreset (const juce::String& name)
    {
        auto n = juce::File::createLegalFileName (name.trim());
        if (n.isEmpty()) return false;
        presetFolder().createDirectory();
        if (! presetFolder().getChildFile (n + ".preset").replaceWithText (stateString())) return false;
        presetName = n; loadedState = stateString(); return true;
    }
    bool deleteUserPreset (const juce::String& name) { return presetFolder().getChildFile (name + ".preset").deleteFile(); }
    void loadPreset (const PresetEntry& e) { comparing = false; applyState (e.state); presetName = e.name; loadedState = stateString(); presetIndexHint = -1; }
    /** The < > buttons: step through factory then user presets. */
    void stepPreset (int delta)
    {
        auto v = allPresets(); if (v.empty()) return;
        int cur = -1; for (int i = 0; i < (int) v.size(); ++i) if (v[(size_t) i].name == presetName) cur = i;
        int n = cur < 0 ? (delta > 0 ? 0 : (int) v.size() - 1) : (cur + delta + (int) v.size()) % (int) v.size();
        loadPreset (v[(size_t) n]);
    }
    /** Compare: swaps the settings with the ones from when the preset was loaded (press again to come back). */
    void toggleCompare()
    {
        if (! comparing) { compareSnap = stateString(); applyState (loadedState); comparing = true; }
        else { applyState (compareSnap); comparing = false; }
    }
    juce::String clipboardText() const { return "OverdubFx:" + fxName + "\n" + stateString(); }
    bool pasteClipboard (const juce::String& t)
    {
        if (! t.startsWith ("OverdubFx:")) return false;
        if (t.fromFirstOccurrenceOf ("OverdubFx:", false, false).upToFirstOccurrenceOf ("\n", false, false) != fxName) return false;
        applyState (t.fromFirstOccurrenceOf ("\n", false, false)); return true;
    }
    // parameter-state history for Undo / Redo
    void checkpoint()
    {
        const auto s = stateString();
        if (histPos >= 0 && histPos < (int) history.size() && history[(size_t) histPos] == s) return;
        if (histPos + 1 < (int) history.size()) history.resize ((size_t) histPos + 1);
        history.push_back (s);
        if (history.size() > 200) history.erase (history.begin());
        histPos = (int) history.size() - 1;
    }
    bool canUndo() const { return histPos > 0; }
    bool canRedo() const { return histPos >= 0 && histPos + 1 < (int) history.size(); }
    void undoState() { checkpoint(); if (histPos > 0) { --histPos; applyState (history[(size_t) histPos]); } }
    void redoState() { if (canRedo()) { ++histPos; applyState (history[(size_t) histPos]); } }
    juce::String presetName { "Default" }, loadedState, compareSnap;
    bool comparing = false;
    int presetIndexHint = -1;
    std::vector<juce::String> history;
    int histPos = -1;

    /** Instruments (the app's own synthesizer) take the MIDI too; effects ignore it. */
    virtual void renderMidi (juce::AudioBuffer<float>& buf, juce::MidiBuffer&) { render (buf); }
    void processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer& midi) final
    {
        const int n = buf.getNumSamples();
        if (buf.getNumChannels() > 0) inPeak = juce::jmax (buf.getMagnitude (0, n), inPeak.load() * 0.92f);
        renderMidi (buf, midi);
        if (buf.getNumChannels() > 0) outPeak = juce::jmax (buf.getMagnitude (0, n), outPeak.load() * 0.92f);
    }
    virtual void render (juce::AudioBuffer<float>&) = 0;

    std::vector<juce::AudioParameterFloat*> floats;
    const juce::Colour accent;
    std::atomic<float> gainReductionDb { 0 }, inPeak { 0 }, outPeak { 0 };

    // ---- what the mixer and the editor draw ----
    virtual bool hasCurve() const { return false; }
    virtual float curveDb (double) const { return 0; }
    virtual int displayHeight() const { return 150; }
    /** True for effects whose window is only a graph (the EQ): the knobs are left out and paintReadouts prints the numbers under it, as Logic's Channel EQ does. */
    virtual bool graphOnly() const { return false; }
    /** 1 = the ChromaVerb look: a dark graph above a pale strip of white knobs with orange values. */
    virtual int skin() const { return 0; }
    /** True for the Logic "legacy" look (navy body, mint values, dark knobs) with a hand-placed layout from logicLayout(). */
    virtual bool logicSkin() const { return false; }
    virtual juce::Point<int> logicSize() const { return { 388, 149 }; }
    virtual void logicLayout (std::vector<LItem>&) {}
    /** Whether the Copy / Paste / Undo / Redo buttons show (Logic leaves them out of narrow windows). */
    virtual bool wideHeader() const { return logicSize().x >= 500; }
    /** A row of buttons across the top of the window that picks one of a few modes (the Compressor's circuit types); the parameter holds the index. */
    virtual juce::StringArray choiceLabels() const { return {}; }
    virtual juce::AudioParameterFloat* choiceParam() const { return nullptr; }
    /** False for parameters that are only edited by dragging on the display (ChromaVerb's damping nodes), so they get no knob. */
    virtual bool knobShown (const juce::AudioParameterFloat*) const { return true; }
    /** True for parameters drawn as a vertical fader instead of a knob (ChromaVerb's Dry and Wet). */
    virtual bool faderParam (const juce::AudioParameterFloat*) const { return false; }
    virtual void paintReadouts (juce::Graphics&, juce::Rectangle<float>) {}
    /** Level meters in the Logic look (Limiter, Expander): input, reduction and output bars. */
    virtual void paintMeters (juce::Graphics&, juce::Rectangle<float>) {}
    virtual void paintDisplay (juce::Graphics&, juce::Rectangle<float>) {}
    virtual void displayDown (juce::Point<float>, juce::Rectangle<float>) {}
    virtual void displayDrag (juce::Point<float>, juce::Rectangle<float>) {}
    virtual void displayWheel (juce::Point<float>, juce::Rectangle<float>, float) {}
    virtual void displayUp() {}

    static void set (juce::AudioParameterFloat* p, float v) { p->setValueNotifyingHost (p->convertTo0to1 (juce::jlimit (p->range.start, p->range.end, v))); }

protected:
    juce::String fxName;
    double rate = 48000;

    juce::AudioParameterFloat* add (const char* id, const char* label, float mn, float mx, float def, float centre = 0, const char* unit = "")
    {
        juce::NormalisableRange<float> range (mn, mx);
        if (centre > mn && centre < mx) range.setSkewForCentre (centre);
        auto* p = new juce::AudioParameterFloat (juce::ParameterID { id, 1 }, label, range, def,
                                                 juce::AudioParameterFloatAttributes().withLabel (unit));
        addParameter (p);
        floats.push_back (p);
        return p;
    }

    // ---- shared drawing helpers ----
    static void well (juce::Graphics& g, juce::Rectangle<float> r)
    {
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0c0d11), 0, r.getY(), juce::Colour (0xff14161b), 0, r.getBottom(), false));
        g.fillRoundedRectangle (r, 7.0f);
        g.setColour (juce::Colours::black.withAlpha (0.7f)); g.drawRoundedRectangle (r, 7.0f, 1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.05f)); g.drawRoundedRectangle (r.expanded (1.0f), 8.0f, 1.0f);
    }
    static void gridLines (juce::Graphics& g, juce::Rectangle<float> r, int cols, int rows)
    {
        g.setColour (juce::Colours::white.withAlpha (0.045f));
        for (int i = 1; i < cols; ++i) g.fillRect (r.getX() + r.getWidth() * (float) i / (float) cols, r.getY(), 1.0f, r.getHeight());
        for (int i = 1; i < rows; ++i) g.fillRect (r.getX(), r.getY() + r.getHeight() * (float) i / (float) rows, r.getWidth(), 1.0f);
    }
    void glowPath (juce::Graphics& g, const juce::Path& p, float width = 2.0f) const
    {
        g.setColour (accent.withAlpha (0.18f)); g.strokePath (p, juce::PathStrokeType (width + 5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (accent.brighter (0.25f)); g.strokePath (p, juce::PathStrokeType (width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    static void caption (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& text, juce::Justification j = juce::Justification::topLeft)
    {
        g.setColour (juce::Colour (0xff8d919c)); g.setFont (Theme::font (10.0f, true));
        g.drawText (text, r.reduced (9.0f, 6.0f), j);
    }
};

// ---------------------------------------------------------------------------
class EqFx : public BuiltinFx
{
public:
    EqFx() : BuiltinFx ("EQ", juce::Colour (0xff4f9dff))
    {
        lowCut = add ("lowcut", "Low Cut", 20, 1000, 20, 120, "Hz");
        lowFreq = add ("lowfreq", "Low Freq", 40, 600, 100, 150, "Hz");
        lowGain = add ("lowgain", "Low Gain", -18, 18, 0, 0, "dB");
        m1Freq = add ("m1freq", "Mid 1 Freq", 100, 8000, 500, 800, "Hz");
        m1Gain = add ("m1gain", "Mid 1 Gain", -18, 18, 0, 0, "dB");
        m1Q = add ("m1q", "Mid 1 Q", 0.3f, 8, 1, 1.2f);
        m2Freq = add ("m2freq", "Mid 2 Freq", 200, 16000, 3000, 2500, "Hz");
        m2Gain = add ("m2gain", "Mid 2 Gain", -18, 18, 0, 0, "dB");
        m2Q = add ("m2q", "Mid 2 Q", 0.3f, 8, 1, 1.2f);
        highFreq = add ("highfreq", "High Freq", 1500, 16000, 8000, 6000, "Hz");
        highGain = add ("highgain", "High Gain", -18, 18, 0, 0, "dB");
        highCut = add ("highcut", "High Cut", 1000, 20000, 20000, 8000, "Hz");
        m3Freq = add ("m3freq", "Mid 3 Freq", 200, 16000, 1500, 2500, "Hz");
        m3Gain = add ("m3gain", "Mid 3 Gain", -18, 18, 0, 0, "dB");
        m3Q = add ("m3q", "Mid 3 Q", 0.3f, 8, 1, 1.2f);
        m4Freq = add ("m4freq", "Mid 4 Freq", 200, 16000, 5000, 3000, "Hz");
        m4Gain = add ("m4gain", "Mid 4 Gain", -18, 18, 0, 0, "dB");
        m4Q = add ("m4q", "Mid 4 Q", 0.3f, 8, 1, 1.2f);
        lowSlope = add ("lowslope", "Low Cut Slope", 6, 48, 12, 0, "dB/Oct");
        highSlope = add ("highslope", "High Cut Slope", 6, 48, 12, 0, "dB/Oct");
        for (auto& x : fifo) x.store (0.0f, std::memory_order_relaxed);
        std::fill (std::begin (spectrum), std::end (spectrum), -100.0f);
    }

    void prepareToPlay (double sr, int) override
    {
        rate = sr;
        for (auto& ch : filters) for (auto& f : ch) { f.reset(); }
        last.fill (-1.0f);
        update();
    }

    void render (juce::AudioBuffer<float>& buf) override
    {
        update();
        const int n = buf.getNumSamples(), chs = juce::jmin (2, buf.getNumChannels());
        for (int c = 0; c < chs; ++c)
        {
            float* d = buf.getWritePointer (c);
            for (auto& f : filters[c])
                for (int i = 0; i < n; ++i) d[i] = f.processSample (d[i]);
        }
        if (chs > 0)        // feed the analyser
        {
            const float* l = buf.getReadPointer (0);
            const float* r = buf.getReadPointer (chs > 1 ? 1 : 0);
            int pos = fifoPos.load (std::memory_order_relaxed);
            for (int i = 0; i < n; ++i) { fifo[pos].store ((l[i] + r[i]) * 0.5f, std::memory_order_relaxed); pos = (pos + 1) & (fifoSize - 1); }
            fifoPos.store (pos, std::memory_order_relaxed);
        }
    }

    bool hasCurve() const override { return true; }
    float curveDb (double freq) const override
    {
        using C = juce::dsp::IIR::Coefficients<float>;
        const double sr = rate, top = sr * 0.45;
        double mag = 1.0;
        auto f = [top] (float v) { return (float) juce::jmin ((double) v, top); };
        int sec = 0; bool first = false;
        if (lowCut->get() > 21.0f) { cutPlan (lowSlope->get(), sec, first); const auto h = C::makeHighPass (sr, f (lowCut->get())); for (int i = 0; i < sec; ++i) mag *= h->getMagnitudeForFrequency (freq, sr); if (first) mag *= C::makeFirstOrderHighPass (sr, f (lowCut->get()))->getMagnitudeForFrequency (freq, sr); }
        if (highCut->get() < 19900.0f) { cutPlan (highSlope->get(), sec, first); const auto l = C::makeLowPass (sr, f (highCut->get())); for (int i = 0; i < sec; ++i) mag *= l->getMagnitudeForFrequency (freq, sr); if (first) mag *= C::makeFirstOrderLowPass (sr, f (highCut->get()))->getMagnitudeForFrequency (freq, sr); }
        mag *= C::makeLowShelf (sr, f (lowFreq->get()), 0.7f, juce::Decibels::decibelsToGain (lowGain->get()))->getMagnitudeForFrequency (freq, sr);
        mag *= C::makePeakFilter (sr, f (m1Freq->get()), m1Q->get(), juce::Decibels::decibelsToGain (m1Gain->get()))->getMagnitudeForFrequency (freq, sr);
        mag *= C::makePeakFilter (sr, f (m2Freq->get()), m2Q->get(), juce::Decibels::decibelsToGain (m2Gain->get()))->getMagnitudeForFrequency (freq, sr);
        mag *= C::makePeakFilter (sr, f (m3Freq->get()), m3Q->get(), juce::Decibels::decibelsToGain (m3Gain->get()))->getMagnitudeForFrequency (freq, sr);
        mag *= C::makePeakFilter (sr, f (m4Freq->get()), m4Q->get(), juce::Decibels::decibelsToGain (m4Gain->get()))->getMagnitudeForFrequency (freq, sr);
        mag *= C::makeHighShelf (sr, f (highFreq->get()), 0.7f, juce::Decibels::decibelsToGain (highGain->get()))->getMagnitudeForFrequency (freq, sr);
        return (float) juce::Decibels::gainToDecibels (mag, -60.0);
    }

    // ---- display: analyser, response curve and draggable bands ----
    int displayHeight() const override { return 430; }
    bool graphOnly() const override { return true; }
    void paintReadouts (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        const auto ns = nodes(); const float w = area.getWidth() / 8.0f;
        for (size_t i = 0; i < ns.size(); ++i)
        {
            auto col = juce::Rectangle<float> (area.getX() + (float) i * w, area.getY(), w, area.getHeight());
            const float f = ns[i].freq->get();
            g.setColour (juce::Colour (0xffe9edf6)); g.setFont (Theme::font (16.0f));
            g.drawText ((f >= 1000.0f ? juce::String (f / 1000.0f, 2) + " kHz" : juce::String ((int) std::round (f)) + " Hz"), col.removeFromTop (28.0f).toNearestInt(), juce::Justification::centred);
            if (ns[i].gain != nullptr) g.drawText ((ns[i].gain->get() >= 0 ? "+" : "") + juce::String (ns[i].gain->get(), 1) + " dB", col.removeFromTop (28.0f).toNearestInt(), juce::Justification::centred);
            else { g.setColour (juce::Colour (0xff9aa3b8)); int sec = 0; bool fo = false; cutPlan (i == 0 ? lowSlope->get() : highSlope->get(), sec, fo); g.drawText (juce::String (sec * 12 + (fo ? 6 : 0)) + " dB/Oct", col.removeFromTop (28.0f).toNearestInt(), juce::Justification::centred); }
            g.setColour (juce::Colour (0xffe9edf6)); if (ns[i].q != nullptr) g.drawText (juce::String (ns[i].q->get(), 2), col.removeFromTop (28.0f).toNearestInt(), juce::Justification::centred);
        }
    }
    static float xOf (juce::Rectangle<float> r, double f) { return r.getX() + (float) (std::log (f / 20.0) / std::log (1000.0)) * r.getWidth(); }
    static double freqAt (juce::Rectangle<float> r, float x) { return 20.0 * std::pow (1000.0, juce::jlimit (0.0f, 1.0f, (x - r.getX()) / r.getWidth())); }
    static float yOf (juce::Rectangle<float> r, float db) { return r.getCentreY() - db / 24.0f * r.getHeight() * 0.5f; }
    static float dbAt (juce::Rectangle<float> r, float y) { return (r.getCentreY() - y) / (r.getHeight() * 0.5f) * 24.0f; }

    struct Node { juce::AudioParameterFloat *freq, *gain, *q; juce::Colour colour; const char* tag; };
    static constexpr int numNodes = 8;
    std::array<Node, 8> nodes() const
    {
        return { { { lowCut, nullptr, nullptr, juce::Colour (0xffe2557a), "HP" }, { lowFreq, lowGain, nullptr, juce::Colour (0xffe59a3a), "LS" },
                   { m1Freq, m1Gain, m1Q, juce::Colour (0xffd8c24a), "1" }, { m2Freq, m2Gain, m2Q, juce::Colour (0xff5fb85a), "2" },
                   { m3Freq, m3Gain, m3Q, juce::Colour (0xff3fb6a8), "3" }, { m4Freq, m4Gain, m4Q, juce::Colour (0xff4a9ae8), "4" },
                   { highFreq, highGain, nullptr, juce::Colour (0xff9a7be8), "HS" }, { highCut, nullptr, nullptr, juce::Colour (0xffe86ab8), "LP" } } };
    }
    juce::Point<float> nodePos (juce::Rectangle<float> r, const Node& n) const
    {
        return { xOf (r, n.freq->get()), n.gain != nullptr ? yOf (r, n.gain->get()) : r.getCentreY() };
    }

    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        well (g, area);
        auto r = area.reduced (1.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff102246), r.getCentreX(), r.getCentreY(), juce::Colour (0xff070d1b), r.getX(), r.getY(), true)); g.fillRoundedRectangle (r, 6.0f);
        g.saveState(); g.reduceClipRegion (r.toNearestInt());
        g.setFont (Theme::font (9.0f));
        for (double f : { 30.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
        {
            g.setColour (juce::Colours::white.withAlpha (0.05f)); g.fillRect (xOf (r, f), r.getY(), 1.0f, r.getHeight());
            g.setColour (juce::Colour (0xff5d616b));
            g.drawText (f >= 1000.0 ? juce::String ((int) (f / 1000.0)) + "k" : juce::String ((int) f), (int) xOf (r, f) + 3, (int) r.getBottom() - 14, 30, 12, juce::Justification::centredLeft);
        }
        for (float db : { -18.0f, -12.0f, -6.0f, 0.0f, 6.0f, 12.0f, 18.0f })
        {
            g.setColour (juce::Colours::white.withAlpha (db == 0.0f ? 0.12f : 0.05f)); g.fillRect (r.getX(), yOf (r, db), r.getWidth(), 1.0f);
            g.setColour (juce::Colour (0xff5d616b));
            if (db != 0.0f) g.drawText ((db > 0 ? "+" : "") + juce::String ((int) db), (int) r.getRight() - 30, (int) yOf (r, db) - 11, 26, 10, juce::Justification::centredRight);
        }
        // analyser
        analyse();
        juce::Path spec;
        spec.startNewSubPath (r.getX(), r.getBottom());
        for (int x = 0; x <= (int) r.getWidth(); x += 2)
        {
            const double f = freqAt (r, r.getX() + (float) x);
            const double bin = f / (rate / fftSize);
            const int b0 = juce::jlimit (1, fftSize / 2 - 2, (int) bin);
            const float frac = (float) (bin - b0);
            const float db = spectrum[b0] + frac * (spectrum[b0 + 1] - spectrum[b0]);
            spec.lineTo (r.getX() + (float) x, juce::jlimit (r.getY(), r.getBottom(), r.getBottom() - (db + 84.0f) / 84.0f * r.getHeight()));
        }
        spec.lineTo (r.getRight(), r.getBottom()); spec.closeSubPath();
        g.setGradientFill (juce::ColourGradient (accent.withAlpha (0.30f), 0, r.getY(), accent.withAlpha (0.03f), 0, r.getBottom(), false));
        g.fillPath (spec);
        // response
        juce::Path p, fill;
        for (int x = 0; x <= (int) r.getWidth(); x += 2)
        {
            const float y = juce::jlimit (r.getY() - 4.0f, r.getBottom() + 4.0f, yOf (r, curveDb (freqAt (r, r.getX() + (float) x))));
            if (x == 0) p.startNewSubPath (r.getX(), y); else p.lineTo (r.getX() + (float) x, y);
        }
        fill = p; fill.lineTo (r.getRight(), r.getCentreY()); fill.lineTo (r.getX(), r.getCentreY()); fill.closeSubPath();
        g.setColour (juce::Colours::white.withAlpha (0.07f)); g.fillPath (fill);
        g.setColour (juce::Colours::white.withAlpha (0.95f)); g.strokePath (p, juce::PathStrokeType (1.8f));
        const auto ns = nodes();
        for (int i = 0; i < numNodes; ++i)
        {
            const auto pt = nodePos (r, ns[(size_t) i]);
            const bool active = i == dragNode;
            g.setColour (ns[(size_t) i].colour.withAlpha (0.25f)); g.fillEllipse (pt.x - 12, pt.y - 12, 24, 24);
            g.setColour (ns[(size_t) i].colour); g.fillEllipse (pt.x - 8, pt.y - 8, 16, 16);
            g.setColour (active ? juce::Colours::white : juce::Colours::black.withAlpha (0.5f)); g.drawEllipse (pt.x - 8, pt.y - 8, 16, 16, 1.5f);
            g.setColour (juce::Colour (0xff0e0e11)); g.setFont (Theme::font (8.5f, true));
            g.drawText (ns[(size_t) i].tag, juce::Rectangle<float> (pt.x - 8, pt.y - 8, 16, 16), juce::Justification::centred);
        }
        g.restoreState();
        if (dragNode >= 0)
        {
            const auto& n = ns[(size_t) dragNode];
            juce::String t = n.freq->get() >= 1000.0f ? juce::String (n.freq->get() / 1000.0f, 2) + " kHz" : juce::String ((int) n.freq->get()) + " Hz";
            if (n.gain != nullptr) t << "   " << (n.gain->get() > 0 ? "+" : "") << juce::String (n.gain->get(), 1) << " dB";
            if (n.q != nullptr) t << "   Q " << juce::String (n.q->get(), 2);
            caption (g, area, t);
        }
        else caption (g, area, "Drag a band.  Scroll over a numbered band to change its width.");
    }

    void displayDown (juce::Point<float> pos, juce::Rectangle<float> area) override
    {
        dragNode = -1;
        const auto ns = nodes();
        float best = 18.0f;
        for (int i = 0; i < numNodes; ++i)
        {
            const float d = nodePos (area.reduced (1.0f), ns[(size_t) i]).getDistanceFrom (pos);
            if (d < best) { best = d; dragNode = i; }
        }
        if (dragNode >= 0) { auto& n = ns[(size_t) dragNode]; n.freq->beginChangeGesture(); if (n.gain != nullptr) n.gain->beginChangeGesture(); }
    }
    void displayDrag (juce::Point<float> pos, juce::Rectangle<float> area) override
    {
        if (dragNode < 0) return;
        const auto n = nodes()[(size_t) dragNode];
        auto r = area.reduced (1.0f);
        set (n.freq, (float) freqAt (r, pos.x));
        if (n.gain != nullptr) set (n.gain, std::abs (dbAt (r, pos.y)) < 0.4f ? 0.0f : dbAt (r, pos.y));
    }
    void displayUp() override
    {
        if (dragNode >= 0) { auto n = nodes()[(size_t) dragNode]; n.freq->endChangeGesture(); if (n.gain != nullptr) n.gain->endChangeGesture(); }
        dragNode = -1;
    }
    void displayWheel (juce::Point<float> pos, juce::Rectangle<float> area, float delta) override
    {
        const auto ns = nodes();
        for (int i = 2; i <= 5; ++i)
            if (nodePos (area.reduced (1.0f), ns[(size_t) i]).getDistanceFrom (pos) < 22.0f)
                set (ns[(size_t) i].q, ns[(size_t) i].q->get() * (delta > 0 ? 1.12f : 1.0f / 1.12f));
    }

private:
    juce::AudioParameterFloat *lowCut, *lowFreq, *lowGain, *m1Freq, *m1Gain, *m1Q, *m2Freq, *m2Gain, *m2Q, *highFreq, *highGain, *highCut;
    juce::AudioParameterFloat *m3Freq, *m3Gain, *m3Q, *m4Freq, *m4Gain, *m4Q, *lowSlope, *highSlope;
    // per channel: 5 sections for each cut (up to four second-order sections and one first-order), two shelves and four peaks
    static constexpr int nFilters = 16;
    juce::dsp::IIR::Filter<float> filters[2][nFilters];
    std::array<float, 20> last {};
    /** A cut of 6, 12, 18, 24, 36 or 48 dB per octave is made of second-order sections (12 dB each) and, for the odd 6, one first-order section. */
    static void cutPlan (float slope, int& second, bool& first)
    {
        static const float steps[] = { 6, 12, 18, 24, 36, 48 }; int best = 0;
        for (int i = 1; i < 6; ++i) if (std::abs (steps[i] - slope) < std::abs (steps[best] - slope)) best = i;
        const int s = (int) steps[best]; second = s / 12; first = (s % 12) != 0;
    }
    int dragNode = -1;
    static constexpr int fftOrder = 11, fftSize = 1 << fftOrder, fifoSize = 4096;
    std::atomic<float> fifo[fifoSize];          // written by the audio thread, read for the display
    std::atomic<int> fifoPos { 0 };
    float spectrum[fftSize / 2];
    juce::dsp::FFT fft { fftOrder };

    void analyse()
    {
        float data[fftSize * 2] = {};
        const int end = fifoPos.load (std::memory_order_relaxed);
        for (int i = 0; i < fftSize; ++i)
        {
            const float w = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) (fftSize - 1));
            data[i] = fifo[(end - fftSize + i + fifoSize * 2) & (fifoSize - 1)].load (std::memory_order_relaxed) * w;
        }
        fft.performFrequencyOnlyForwardTransform (data);
        for (int i = 0; i < fftSize / 2; ++i)
        {
            const float db = juce::Decibels::gainToDecibels (data[i] / (float) (fftSize / 4), -100.0f);
            spectrum[i] = db > spectrum[i] ? db : spectrum[i] + (db - spectrum[i]) * 0.18f;      // quick rise, slow fall
        }
    }

    void update()
    {
        std::array<float, 20> now { lowCut->get(), lowFreq->get(), lowGain->get(), m1Freq->get(), m1Gain->get(), m1Q->get(),
                                    m2Freq->get(), m2Gain->get(), m2Q->get(), highFreq->get(), highGain->get(), highCut->get(),
                                    m3Freq->get(), m3Gain->get(), m3Q->get(), m4Freq->get(), m4Gain->get(), m4Q->get(), lowSlope->get(), highSlope->get() };
        if (now == last) return;
        last = now;
        using A = juce::dsp::IIR::ArrayCoefficients<float>;
        using C = juce::dsp::IIR::Coefficients<float>;
        const double sr = rate;
        const float top = (float) (sr * 0.45);
        auto f = [top] (float v) { return juce::jmin (v, top); };
        auto db = [] (float v) { return juce::Decibels::decibelsToGain (v); };
        const std::array<float, 6> unity { 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f };
        std::array<std::array<float, 6>, nFilters> c;
        c.fill (unity);
        int sec = 0; bool first = false;
        cutPlan (now[18], sec, first);
        for (int i = 0; i < sec; ++i) c[(size_t) i] = A::makeHighPass (sr, f (now[0]));                 // sections 0..3: the low cut
        if (first) { const auto fo = A::makeFirstOrderHighPass (sr, f (now[0])); c[4] = { fo[0], fo[1], 0.0f, fo[2], fo[3], 0.0f }; }
        cutPlan (now[19], sec, first);
        for (int i = 0; i < sec; ++i) c[(size_t) (5 + i)] = A::makeLowPass (sr, f (now[11]));          // sections 5..8: the high cut
        if (first) { const auto fo = A::makeFirstOrderLowPass (sr, f (now[11])); c[9] = { fo[0], fo[1], 0.0f, fo[2], fo[3], 0.0f }; }
        c[10] = A::makeLowShelf (sr, f (now[1]), 0.7f, db (now[2]));
        c[11] = A::makePeakFilter (sr, f (now[3]), now[5], db (now[4]));
        c[12] = A::makePeakFilter (sr, f (now[6]), now[8], db (now[7]));
        c[13] = A::makePeakFilter (sr, f (now[12]), now[14], db (now[13]));
        c[14] = A::makePeakFilter (sr, f (now[15]), now[17], db (now[16]));
        c[15] = A::makeHighShelf (sr, f (now[9]), 0.7f, db (now[10]));
        for (auto& ch : filters)
            for (int k = 0; k < nFilters; ++k)
            {
                std::array<float, 6> row = c[(size_t) k];
                if (ch[(size_t) k].coefficients == nullptr) ch[(size_t) k].coefficients = new C (row);
                else *ch[(size_t) k].coefficients = row;
            }
    }
};

// ---------------------------------------------------------------------------
/** Shared drawing for the dynamics effects: the input/output curve with a moving dot at the current level. */
struct DynamicsGraph
{
    static float toX (juce::Rectangle<float> r, float db) { return r.getX() + (db + 60.0f) / 60.0f * r.getWidth(); }
    static float toY (juce::Rectangle<float> r, float db) { return r.getBottom() - (db + 60.0f) / 60.0f * r.getHeight(); }

    template <typename Fn>
    static void paint (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour accent, Fn outForIn, float thresholdDb, float inDb)
    {
        g.setColour (juce::Colours::white.withAlpha (0.045f));
        for (float db = -48.0f; db < 0.0f; db += 12.0f) { g.fillRect (toX (r, db), r.getY(), 1.0f, r.getHeight()); g.fillRect (r.getX(), toY (r, db), r.getWidth(), 1.0f); }
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.drawLine (r.getX(), r.getBottom(), r.getRight(), r.getY(), 1.0f);
        g.setColour (accent.withAlpha (0.35f));
        g.drawVerticalLine ((int) toX (r, thresholdDb), r.getY(), r.getBottom());
        juce::Path p, fill;
        for (float db = -60.0f; db <= 0.01f; db += 0.5f)
        {
            const float x = toX (r, db), y = juce::jlimit (r.getY(), r.getBottom(), toY (r, outForIn (db)));
            if (db == -60.0f) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        fill = p; fill.lineTo (r.getRight(), r.getBottom()); fill.lineTo (r.getX(), r.getBottom()); fill.closeSubPath();
        g.setGradientFill (juce::ColourGradient (accent.withAlpha (0.22f), 0, r.getY(), accent.withAlpha (0.02f), 0, r.getBottom(), false));
        g.fillPath (fill);
        g.setColour (accent.withAlpha (0.2f)); g.strokePath (p, juce::PathStrokeType (6.0f));
        g.setColour (accent.brighter (0.3f)); g.strokePath (p, juce::PathStrokeType (2.0f));
        if (inDb > -60.0f)
        {
            const float x = toX (r, juce::jmin (0.0f, inDb)), y = juce::jlimit (r.getY(), r.getBottom(), toY (r, outForIn (juce::jmin (0.0f, inDb))));
            g.setColour (juce::Colours::white.withAlpha (0.25f)); g.fillEllipse (x - 7, y - 7, 14, 14);
            g.setColour (juce::Colours::white); g.fillEllipse (x - 3.5f, y - 3.5f, 7, 7);
        }
    }

    /** A vertical gain-reduction meter that fills downward. */
    static void reduction (juce::Graphics& g, juce::Rectangle<float> r, float grDb, float range = 24.0f)
    {
        g.setColour (juce::Colour (0xff08090b)); g.fillRoundedRectangle (r, 3.0f);
        const float f = juce::jlimit (0.0f, 1.0f, -grDb / range);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffffc53d), 0, r.getY(), juce::Colour (0xffff5a3d), 0, r.getBottom(), false));
        if (f > 0.0f) g.fillRoundedRectangle (r.withHeight (r.getHeight() * f), 3.0f);
        g.setColour (juce::Colour (0xff8d919c)); g.setFont (Theme::font (9.0f));
        for (float db = 0.0f; db <= range; db += 6.0f)
            g.drawText (juce::String ((int) db), juce::Rectangle<float> (r.getRight() + 3.0f, r.getY() + db / range * r.getHeight() - 5.0f, 22.0f, 10.0f), juce::Justification::centredLeft);
    }
};

class CompressorFx : public BuiltinFx
{
public:
    // Seven circuit types with their own detectors and timing, written from the published behaviour of those classic designs (not from Logic's code):
    // 0 Platinum Digital (clean peak, transparent), 1 Studio VCA (peak, fast), 2 Studio FET (feedback, fast and punchy), 3 Classic VCA (RMS),
    // 4 Vintage VCA (slow RMS), 5 Vintage FET (feedback, harder knee, adds colour), 6 Vintage Opto (programme-dependent release, soft knee)
    CompressorFx() : BuiltinFx ("Compressor", juce::Colour (0xffe6a23c))
    {
        threshold = add ("threshold", "Threshold", -60, 0, -18, 0, "dB");
        ratio = add ("ratio", "Ratio", 1, 20, 3, 4, ":1");
        attack = add ("attack", "Attack", 0.1f, 200, 10, 20, "ms");
        release = add ("release", "Release", 5, 2000, 120, 200, "ms");
        knee = add ("knee", "Knee", 0, 24, 6, 0, "dB");
        makeup = add ("makeup", "Make-up", 0, 24, 0, 0, "dB");
        mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
        circuit = add ("circuit", "Circuit", 0, 6, 0);
        inGain = add ("ingain", "Input Gain", -30, 30, 0, 0, "dB");
        outGain = add ("outgain", "Output Gain", -30, 30, 0, 0, "dB");
        autoGain = add ("autogain", "Auto Gain", 0, 2, 0);
        limOn = add ("limon", "Limiter", 0, 1, 0);
        limThr = add ("limthr", "Limiter Threshold", -10, 0, 0, 0, "dB");
        dist = add ("dist", "Distortion", 0, 3, 0);
    }
    void prepareToPlay (double sr, int) override { rate = sr; env = 0; rms = 0; slow = 0; lastOut = 0; }
    bool useSidechain() const override { return true; }
    juce::StringArray choiceLabels() const override { return { "Platinum Digital", "Studio VCA", "Studio FET", "Classic VCA", "Vintage VCA", "Vintage FET", "Vintage Opto" }; }
    juce::AudioParameterFloat* choiceParam() const override { return circuit; }
    int skin() const override { return 3; }

    float reductionFor (float inDb) const
    {
        const int c = (int) std::round (circuit->get());
        const float thr = threshold->get(), slope = 1.0f / ratio->get() - 1.0f;
        float k = knee->get();
        if (c == 6) k = juce::jmax (k, 10.0f);        // the opto cell has a soft, wide knee
        if (c == 5) k = juce::jmin (k, 2.0f);         // the vintage FET is nearly hard-kneed
        const float over = inDb - thr;
        if (k > 0.01f && std::abs (over) < k * 0.5f) { const float x = over + k * 0.5f; return slope * x * x / (2.0f * k); }
        return over > 0 ? over * slope : 0.0f;
    }
    float autoMakeup() const
    {
        const int m = (int) std::round (autoGain->get());
        if (m == 0) return 0.0f;
        return -reductionFor (0.0f) - (m == 2 ? 12.0f : 0.0f);      // 1: a full-scale input leaves at 0 dB, 2: at -12 dB
    }

    void render (juce::AudioBuffer<float>& buf) override
    {
        const int n = buf.getNumSamples(), chs = juce::jmin (2, buf.getNumChannels());
        if (chs < 1) return;
        const int c = (int) std::round (circuit->get());
        const float mk = makeup->get() + autoMakeup(), wet = mix->get() * 0.01f;
        const float ig = juce::Decibels::decibelsToGain (inGain->get()), og = juce::Decibels::decibelsToGain (outGain->get());
        float attMs = attack->get(), relMs = release->get();
        if (c == 2 || c == 5) { attMs = juce::jmax (0.02f, attMs * 0.25f); relMs = juce::jmax (5.0f, relMs * 0.8f); }     // FET: very fast attack
        if (c == 4) { attMs *= 1.6f; relMs *= 1.3f; }
        const float a = std::exp (-1.0f / (float) (attMs * 0.001 * rate)), r = std::exp (-1.0f / (float) (relMs * 0.001 * rate));
        const float rSlow = std::exp (-1.0f / (float) (juce::jmax (relMs * 5.0f, 600.0f) * 0.001 * rate));           // the opto cell's slow recovery
        const float rmsCoef = std::exp (-1.0f / (float) ((c == 4 ? 30.0 : 12.0) * 0.001 * rate));
        const bool limiter = limOn->get() > 0.5f; const float lim = juce::Decibels::decibelsToGain (limThr->get());
        const int dmode = (int) std::round (dist->get());
        float* l = buf.getWritePointer (0);
        float* rr = chs > 1 ? buf.getWritePointer (1) : nullptr;
        float worst = 0;
        for (int i = 0; i < n; ++i)
        {
            if (ig != 1.0f) { l[i] *= ig; if (rr != nullptr) rr[i] *= ig; }
            float in = scL != nullptr ? juce::jmax (std::abs (scL[i]), scR != nullptr ? std::abs (scR[i]) : 0.0f)
                                      : juce::jmax (std::abs (l[i]), rr != nullptr ? std::abs (rr[i]) : 0.0f);
            if (c == 3 || c == 4) { rms = in * in + rmsCoef * (rms - in * in); in = std::sqrt (juce::jmax (0.0f, rms)) * 1.2f; }       // RMS detector
            else if (c == 2 || c == 5) in = juce::jmax (in, lastOut * 0.5f);                                                            // feedback detector: partly watches its own output
            float coefRel = r;
            if (c == 6) { slow = in > slow ? in + a * (slow - in) : in + rSlow * (slow - in); coefRel = std::exp (-1.0f / (float) (relMs * 0.001 * rate * (1.0f + 3.0f * juce::jlimit (0.0f, 1.0f, slow * 4.0f)))); }   // programme-dependent release
            env = in > env ? in + a * (env - in) : in + coefRel * (env - in);
            const float gr = reductionFor (juce::Decibels::gainToDecibels (env, -100.0f));
            worst = juce::jmin (worst, gr);
            float g = 1.0f - wet + wet * juce::Decibels::decibelsToGain (gr + mk);
            float ol = l[i] * g, orr = rr != nullptr ? rr[i] * g : 0.0f;
            if (c == 5 || c == 2) { const float d = c == 5 ? 1.6f : 1.15f; ol = std::tanh (ol * d) / d; orr = std::tanh (orr * d) / d; }   // FET colour
            if (dmode == 1) { ol = std::tanh (ol * 1.8f); orr = std::tanh (orr * 1.8f); }
            else if (dmode == 2) { ol = juce::jlimit (-0.7f, 0.7f, ol * 1.4f); orr = juce::jlimit (-0.7f, 0.7f, orr * 1.4f); }
            else if (dmode == 3) { ol = juce::jlimit (-1.0f, 1.0f, ol * 2.0f); orr = juce::jlimit (-1.0f, 1.0f, orr * 2.0f); }
            if (limiter) { ol = std::tanh (ol / lim) * lim; orr = std::tanh (orr / lim) * lim; }
            ol *= og; orr *= og;
            lastOut = juce::jmax (std::abs (ol), std::abs (orr));
            l[i] = ol; if (rr != nullptr) rr[i] = orr;
        }
        gainReductionDb = juce::jmin (worst, gainReductionDb.load() * 0.85f);
        envDb = juce::Decibels::gainToDecibels (env, -100.0f);
    }

    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        auto meter = area.removeFromRight (64.0f);
        area.removeFromRight (8.0f);
        well (g, area); well (g, meter);
        DynamicsGraph::paint (g, area.reduced (10.0f), accent, [this] (float in) { return in + reductionFor (in) + makeup->get() + autoMakeup(); }, threshold->get(), envDb.load());
        caption (g, area, "INPUT  >  OUTPUT");
        caption (g, meter, "GR");
        DynamicsGraph::reduction (g, meter.reduced (10.0f, 24.0f).withWidth (14.0f).translated (4.0f, 4.0f), gainReductionDb.load());
    }
private:
    juce::AudioParameterFloat *threshold, *ratio, *attack, *release, *knee, *makeup, *mix, *circuit, *inGain, *outGain, *autoGain, *limOn, *limThr, *dist;
    float env = 0, rms = 0, slow = 0, lastOut = 0;
    std::atomic<float> envDb { -100.0f };
};

class GateFx : public BuiltinFx
{
public:
    GateFx() : BuiltinFx ("Noise Gate", juce::Colour (0xff4fc27a))
    {
        threshold = add ("threshold", "Threshold", -80, 0, -45, 0, "dB");
        attack = add ("attack", "Attack", 0.1f, 100, 2, 10, "ms");
        hold = add ("hold", "Hold", 0, 500, 40, 100, "ms");
        release = add ("release", "Release", 5, 2000, 150, 200, "ms");
        range = add ("range", "Reduction", -80, 0, -60, 0, "dB");
    }
    void prepareToPlay (double sr, int) override { rate = sr; env = 0; gain = 1; held = 0; }
    void render (juce::AudioBuffer<float>& buf) override
    {
        const int n = buf.getNumSamples(), chs = juce::jmin (2, buf.getNumChannels());
        if (chs < 1) return;
        const float thr = juce::Decibels::decibelsToGain (threshold->get()), floorG = juce::Decibels::decibelsToGain (range->get());
        const float a = std::exp (-1.0f / (float) (attack->get() * 0.001 * rate)), r = std::exp (-1.0f / (float) (release->get() * 0.001 * rate));
        const float envRel = std::exp (-1.0f / (float) (0.01 * rate));
        const int holdSamples = (int) (hold->get() * 0.001 * rate);
        float* l = buf.getWritePointer (0);
        float* rr = chs > 1 ? buf.getWritePointer (1) : nullptr;
        for (int i = 0; i < n; ++i)
        {
            const float in = juce::jmax (std::abs (l[i]), rr != nullptr ? std::abs (rr[i]) : 0.0f);
            env = in > env ? in : in + envRel * (env - in);
            if (env >= thr) held = holdSamples; else if (held > 0) --held;
            const float target = (env >= thr || held > 0) ? 1.0f : floorG;
            gain = target > gain ? target + a * (gain - target) : target + r * (gain - target);
            l[i] *= gain; if (rr != nullptr) rr[i] *= gain;
        }
        envDb = juce::Decibels::gainToDecibels (env, -100.0f);
        gateGain = gain;
    }
    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        auto lamp = area.removeFromRight (90.0f);
        area.removeFromRight (8.0f);
        well (g, area); well (g, lamp);
        const float thr = threshold->get(), rg = range->get();
        DynamicsGraph::paint (g, area.reduced (10.0f), accent, [thr, rg] (float in) { return in >= thr ? in : in + rg; }, thr, envDb.load());
        caption (g, area, "INPUT  >  OUTPUT");
        const bool open = gateGain.load() > 0.5f;
        auto c = lamp.getCentre();
        g.setColour ((open ? accent : juce::Colour (0xff3a3d45)).withAlpha (0.25f)); g.fillEllipse (c.x - 24, c.y - 24, 48, 48);
        g.setColour (open ? accent.brighter (0.3f) : juce::Colour (0xff3a3d45)); g.fillEllipse (c.x - 14, c.y - 14, 28, 28);
        caption (g, lamp, open ? "OPEN" : "CLOSED", juce::Justification::centredBottom);
    }
private:
    juce::AudioParameterFloat *threshold, *attack, *hold, *release, *range;
    float env = 0, gain = 1; int held = 0;
    std::atomic<float> envDb { -100.0f }, gateGain { 1.0f };
};

/** A four-band equaliser with no phase shift: its response is turned into a symmetric FIR filter (2048 taps) and applied by fast convolution.
    The price is a delay of 1024 samples, which the engine compensates for like any plug-in latency. */
class LinearPhaseEqFx : public BuiltinFx
{
public:
    static constexpr int taps = 2048;
    LinearPhaseEqFx() : BuiltinFx ("Linear Phase EQ", juce::Colour (0xff5bc0be))
    {
        lowF = add ("lowF", "Low Shelf", 30, 400, 100, 100, "Hz");   lowG = add ("lowG", "Low Gain", -18, 18, 0, 0, "dB");
        m1F = add ("m1F", "Mid 1", 100, 4000, 500, 500, "Hz");        m1G = add ("m1G", "Mid 1 Gain", -18, 18, 0, 0, "dB");  m1Q = add ("m1Q", "Mid 1 Q", 0.3f, 8, 1, 1, "");
        m2F = add ("m2F", "Mid 2", 500, 12000, 3000, 3000, "Hz");     m2G = add ("m2G", "Mid 2 Gain", -18, 18, 0, 0, "dB");  m2Q = add ("m2Q", "Mid 2 Q", 0.3f, 8, 1, 1, "");
        highF = add ("highF", "High Shelf", 2000, 16000, 8000, 8000, "Hz"); highG = add ("highG", "High Gain", -18, 18, 0, 0, "dB");
        setLatencySamples (taps / 2);
    }
    void prepareToPlay (double sr, int block) override
    {
        rate = sr;
        spec = { sr, (juce::uint32) juce::jmax (16, block), 2 };
        conv.prepare (spec); conv.reset();
        lastKey = {}; buildIr();
    }
    void render (juce::AudioBuffer<float>& buf) override
    {
        const auto key = keyOf();
        if (key != lastKey) buildIr();
        if (conv.getCurrentIRSize() == 0) return;          // the filter is still being prepared in the background: pass the sound through meanwhile
        juce::dsp::AudioBlock<float> block (buf);
        conv.process (juce::dsp::ProcessContextReplacing<float> (block));
    }
    bool irReady() const { return conv.getCurrentIRSize() > 0; }
    /** The magnitude (linear gain) the settings give at a frequency. For tests and for drawing. */
    double magnitudeAt (double hz) const
    {
        double m = 1.0;
        for (auto& c : coefficients()) m *= c->getMagnitudeForFrequency (hz, rate);
        return m;
    }
private:
    juce::AudioParameterFloat *lowF, *lowG, *m1F, *m1G, *m1Q, *m2F, *m2G, *m2Q, *highF, *highG;
    juce::dsp::Convolution conv { juce::dsp::Convolution::NonUniform { 512 } };
    juce::dsp::ProcessSpec spec { 44100, 512, 2 };
    juce::String lastKey;
    juce::String keyOf() const { return juce::String (lowF->get()) + juce::String (lowG->get()) + juce::String (m1F->get()) + juce::String (m1G->get()) + juce::String (m1Q->get()) + juce::String (m2F->get()) + juce::String (m2G->get()) + juce::String (m2Q->get()) + juce::String (highF->get()) + juce::String (highG->get()); }
    std::vector<juce::dsp::IIR::Coefficients<float>::Ptr> coefficients() const
    {
        std::vector<juce::dsp::IIR::Coefficients<float>::Ptr> c;
        auto lin = [] (float db) { return juce::Decibels::decibelsToGain (db); };
        c.push_back (juce::dsp::IIR::Coefficients<float>::makeLowShelf (rate, lowF->get(), 0.707f, lin (lowG->get())));
        c.push_back (juce::dsp::IIR::Coefficients<float>::makePeakFilter (rate, m1F->get(), m1Q->get(), lin (m1G->get())));
        c.push_back (juce::dsp::IIR::Coefficients<float>::makePeakFilter (rate, m2F->get(), m2Q->get(), lin (m2G->get())));
        c.push_back (juce::dsp::IIR::Coefficients<float>::makeHighShelf (rate, highF->get(), 0.707f, lin (highG->get())));
        return c;
    }
    void buildIr()
    {
        lastKey = keyOf();
        const auto cs = coefficients();
        juce::dsp::FFT fft (11);                                    // 2048
        std::vector<float> spectrum ((size_t) taps * 2, 0.0f);
        for (int k = 0; k <= taps / 2; ++k)
        {
            double m = 1.0; const double hz = k * rate / taps;
            for (auto& c : cs) m *= c->getMagnitudeForFrequency (juce::jmax (1.0, hz), rate);
            spectrum[(size_t) k * 2] = (float) m;                  // real part only: a zero-phase response
            if (k > 0 && k < taps / 2) spectrum[(size_t) (taps - k) * 2] = (float) m;
        }
        fft.perform (reinterpret_cast<juce::dsp::Complex<float>*> (spectrum.data()), reinterpret_cast<juce::dsp::Complex<float>*> (spectrum.data()), true);
        juce::AudioBuffer<float> ir (1, taps);
        for (int i = 0; i < taps; ++i)
        {
            const int src = (i + taps / 2) % taps;                  // centre the symmetric response: linear phase, delay taps / 2
            const float w = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) (i + 0.5f) / (float) taps);
            ir.setSample (0, i, spectrum[(size_t) src * 2] * w);
        }
        conv.loadImpulseResponse (std::move (ir), rate, juce::dsp::Convolution::Stereo::no, juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::no);
    }
};

/** An equaliser whose bands only act when their own frequency range gets loud: each band cuts (or boosts) by up to `range` dB
    once the level in the band passes the threshold. */
class DynamicEqFx : public BuiltinFx
{
public:
    DynamicEqFx() : BuiltinFx ("Dynamic EQ", juce::Colour (0xff7ad07a))
    {
        for (int b = 0; b < 3; ++b)
        {
            const juce::String n = "b" + juce::String (b + 1);
            freq[b] = add ((n + "F").toRawUTF8(), ("Band " + juce::String (b + 1) + " Freq").toRawUTF8(), 40, 12000, b == 0 ? 200.0f : b == 1 ? 1500.0f : 6000.0f, b == 0 ? 200.0f : b == 1 ? 1500.0f : 6000.0f, "Hz");
            q[b] = add ((n + "Q").toRawUTF8(), ("Band " + juce::String (b + 1) + " Q").toRawUTF8(), 0.3f, 8, 1.5f, 1.5f, "");
            thr[b] = add ((n + "T").toRawUTF8(), ("Band " + juce::String (b + 1) + " Threshold").toRawUTF8(), -60, 0, -30, 0, "dB");
            range[b] = add ((n + "R").toRawUTF8(), ("Band " + juce::String (b + 1) + " Range").toRawUTF8(), -18, 18, -6, 0, "dB");
        }
        attack = add ("attack", "Attack", 1, 100, 10, 20, "ms");
        release = add ("release", "Release", 10, 1000, 150, 200, "ms");
    }
    void prepareToPlay (double sr, int) override
    {
        rate = sr;
        for (int b = 0; b < 3; ++b) for (int c = 0; c < 2; ++c) { det[b][c].reset(); eq[b][c].reset(); env[b] = 0; curDb[b] = 0; }
    }
    void render (juce::AudioBuffer<float>& buf) override
    {
        const int n = buf.getNumSamples(), chs = juce::jmin (2, buf.getNumChannels());
        if (chs < 1) return;
        const float a = std::exp (-(float) n / (float) (attack->get() * 0.001 * rate)), r = std::exp (-(float) n / (float) (release->get() * 0.001 * rate));
        for (int b = 0; b < 3; ++b)
        {
            auto bp = juce::dsp::IIR::Coefficients<float>::makeBandPass (rate, freq[b]->get(), q[b]->get());
            float level = 0;
            for (int c = 0; c < chs; ++c)
            {
                *det[b][c].coefficients = *bp;
                juce::AudioBuffer<float> tmp (1, n); tmp.copyFrom (0, 0, buf, c, 0, n);
                float* d = tmp.getWritePointer (0);
                for (int i = 0; i < n; ++i) d[i] = det[b][c].processSample (d[i]);
                level = juce::jmax (level, tmp.getMagnitude (0, n));
            }
            env[b] = level > env[b] ? level + a * (env[b] - level) : level + r * (env[b] - level);
            const float over = juce::Decibels::gainToDecibels (env[b], -100.0f) - thr[b]->get();
            const float amount = juce::jlimit (0.0f, 1.0f, over / 12.0f);                       // reaches the full range 12 dB above the threshold
            const float targetDb = range[b]->get() * amount;
            curDb[b] += (targetDb - curDb[b]) * 0.5f;
            amountShown[b] = curDb[b];
            auto pk = juce::dsp::IIR::Coefficients<float>::makePeakFilter (rate, freq[b]->get(), q[b]->get(), juce::Decibels::decibelsToGain (curDb[b]));
            for (int c = 0; c < chs; ++c)
            {
                *eq[b][c].coefficients = *pk;
                float* d = buf.getWritePointer (c);
                for (int i = 0; i < n; ++i) d[i] = eq[b][c].processSample (d[i]);
            }
        }
    }
    float bandGainDb (int b) const { return amountShown[b]; }
private:
    juce::AudioParameterFloat *freq[3], *q[3], *thr[3], *range[3], *attack, *release;
    juce::dsp::IIR::Filter<float> det[3][2], eq[3][2];
    float env[3] = {}, curDb[3] = {}, amountShown[3] = {};
};

class MultibandCompFx : public BuiltinFx
{
public:
    MultibandCompFx() : BuiltinFx ("Multiband Compressor", juce::Colour (0xffe6a23c))
    {
        x1 = add ("x1", "Low / Mid", 60, 600, 200, 200, "Hz");
        x2 = add ("x2", "Mid / High", 1000, 8000, 2500, 2500, "Hz");
        for (int b = 0; b < 3; ++b)
        {
            const juce::String n = juce::String (b == 0 ? "low" : b == 1 ? "mid" : "high");
            thr[b] = add ((n + "Thr").toRawUTF8(), (n + " Threshold").toRawUTF8(), -60, 0, -20, 0, "dB");
            rat[b] = add ((n + "Rat").toRawUTF8(), (n + " Ratio").toRawUTF8(), 1, 20, 3, 4, ":1");
            mk[b] = add ((n + "Mk").toRawUTF8(), (n + " Make-up").toRawUTF8(), -12, 12, 0, 0, "dB");
        }
        attack = add ("attack", "Attack", 0.5f, 100, 10, 20, "ms");
        release = add ("release", "Release", 10, 1000, 150, 200, "ms");
    }
    void prepareToPlay (double sr, int) override
    {
        rate = sr;
        for (int c = 0; c < 2; ++c)
            for (auto* f : { &lp1[c], &hp1[c], &lp2[c], &hp2[c] }) { f->prepare ({ sr, 512, 1 }); f->reset(); }
        for (auto& e : env) e = 0;
    }
    void render (juce::AudioBuffer<float>& buf) override
    {
        const int n = buf.getNumSamples(), chs = juce::jmin (2, buf.getNumChannels());
        if (chs < 1) return;
        for (int c = 0; c < 2; ++c)
        {
            lp1[c].setType (juce::dsp::LinkwitzRileyFilterType::lowpass);  lp1[c].setCutoffFrequency (x1->get());
            hp1[c].setType (juce::dsp::LinkwitzRileyFilterType::highpass); hp1[c].setCutoffFrequency (x1->get());
            lp2[c].setType (juce::dsp::LinkwitzRileyFilterType::lowpass);  lp2[c].setCutoffFrequency (x2->get());
            hp2[c].setType (juce::dsp::LinkwitzRileyFilterType::highpass); hp2[c].setCutoffFrequency (x2->get());
        }
        const float a = std::exp (-1.0f / (float) (attack->get() * 0.001 * rate)), r = std::exp (-1.0f / (float) (release->get() * 0.001 * rate));
        for (int i = 0; i < n; ++i)
        {
            float band[3][2] = {};
            for (int c = 0; c < chs; ++c)
            {
                const float x = buf.getSample (c, i);
                const float low = lp1[c].processSample (0, x), rest = hp1[c].processSample (0, x);
                band[0][c] = low; band[1][c] = lp2[c].processSample (0, rest); band[2][c] = hp2[c].processSample (0, rest);
            }
            for (int c = 0; c < chs; ++c) buf.setSample (c, i, 0.0f);
            for (int b = 0; b < 3; ++b)
            {
                const float in = juce::jmax (std::abs (band[b][0]), chs > 1 ? std::abs (band[b][1]) : 0.0f);
                env[b] = in > env[b] ? in + a * (env[b] - in) : in + r * (env[b] - in);
                const float db = juce::Decibels::gainToDecibels (env[b], -100.0f), over = db - thr[b]->get();
                const float gr = over > 0 ? over * (1.0f / rat[b]->get() - 1.0f) : 0.0f;
                const float g = juce::Decibels::decibelsToGain (gr + mk[b]->get());
                reduction[b] = juce::jmin (gr, reduction[b] * 0.999f);
                for (int c = 0; c < chs; ++c) buf.addSample (c, i, band[b][c] * g);
            }
        }
    }
    float bandReductionDb (int b) const { return reduction[b]; }
private:
    juce::AudioParameterFloat *x1, *x2, *thr[3], *rat[3], *mk[3], *attack, *release;
    juce::dsp::LinkwitzRileyFilter<float> lp1[2], hp1[2], lp2[2], hp2[2];
    float env[3] = {}; float reduction[3] = {};
};

class LimiterFx : public BuiltinFx
{
public:
    LimiterFx() : BuiltinFx ("Limiter", juce::Colour (0xffff6b5a))
    {
        gain = add ("gain", "Input Gain", 0, 24, 0, 0, "dB");
        ceiling = add ("ceiling", "Ceiling", -12, 0, -0.3f, 0, "dB");
        release = add ("release", "Release", 1, 1000, 80, 100, "ms");
        history.fill (0.0f);
    }
    void prepareToPlay (double sr, int block) override
    {
        rate = sr;
        limiter.prepare ({ sr, (juce::uint32) juce::jmax (16, block), 2 });
    }
    void render (juce::AudioBuffer<float>& buf) override
    {
        buf.applyGain (juce::Decibels::decibelsToGain (gain->get()));
        const float before = buf.getMagnitude (0, buf.getNumSamples());
        limiter.setThreshold (ceiling->get());
        limiter.setRelease (release->get());
        juce::dsp::AudioBlock<float> block (buf);
        limiter.process (juce::dsp::ProcessContextReplacing<float> (block));
        const float after = buf.getMagnitude (0, buf.getNumSamples());
        const float gr = before > 1.0e-5f && after < before ? juce::Decibels::gainToDecibels (after / before) : 0.0f;
        gainReductionDb = juce::jmin (gr, gainReductionDb.load() * 0.85f);
        levelDb = juce::Decibels::gainToDecibels (before, -100.0f);
    }
    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        auto meter = area.removeFromRight (64.0f);
        area.removeFromRight (8.0f);
        well (g, area); well (g, meter);
        // a scrolling picture of the level coming in and how much is being taken off
        std::rotate (history.begin(), history.begin() + 1, history.end());
        std::rotate (reduction.begin(), reduction.begin() + 1, reduction.end());
        history.back() = levelDb.load(); reduction.back() = gainReductionDb.load();
        auto r = area.reduced (10.0f);
        gridLines (g, r, 8, 4);
        auto y = [r] (float db) { return juce::jlimit (r.getY(), r.getBottom(), r.getY() - db / 36.0f * r.getHeight()); };
        juce::Path level, red;
        level.startNewSubPath (r.getX(), r.getBottom());
        for (size_t i = 0; i < history.size(); ++i) level.lineTo (r.getX() + r.getWidth() * (float) i / (float) (history.size() - 1), y (history[i] - 0.0f));
        level.lineTo (r.getRight(), r.getBottom()); level.closeSubPath();
        g.setColour (juce::Colour (0xff3d4250)); g.fillPath (level);
        for (size_t i = 0; i < reduction.size(); ++i)
        {
            const float x = r.getX() + r.getWidth() * (float) i / (float) (reduction.size() - 1);
            if (i == 0) red.startNewSubPath (x, y (reduction[i])); else red.lineTo (x, y (reduction[i]));
        }
        glowPath (g, red, 1.8f);
        g.setColour (juce::Colours::white.withAlpha (0.5f));
        g.drawHorizontalLine ((int) y (ceiling->get()), r.getX(), r.getRight());
        caption (g, area, "LEVEL AND REDUCTION");
        caption (g, meter, "GR");
        DynamicsGraph::reduction (g, meter.reduced (10.0f, 24.0f).withWidth (14.0f).translated (4.0f, 4.0f), gainReductionDb.load(), 12.0f);
    }
private:
    juce::AudioParameterFloat *gain, *ceiling, *release;
    juce::dsp::Limiter<float> limiter;
    std::atomic<float> levelDb { -100.0f };
    std::array<float, 160> history {}, reduction {};
};

// ---------------------------------------------------------------------------
class ReverbFx : public BuiltinFx
{
public:
    int skin() const override { return 1; }
    ReverbFx() : BuiltinFx ("Reverb", juce::Colour (0xff9a7bf0))
    {
        size = add ("size", "Size", 0, 1, 0.6f);
        damping = add ("damping", "Damping", 0, 1, 0.4f);
        width = add ("width", "Width", 0, 1, 1.0f);
        predelay = add ("predelay", "Pre-delay", 0, 200, 10, 0, "ms");
        lowcut = add ("lowcut", "Low Cut", 20, 1000, 120, 200, "Hz");
        mix = add ("mix", "Mix", 0, 100, 25, 0, "%");
    }
    double getTailLengthSeconds() const override { return 6.0; }
    void prepareToPlay (double sr, int) override
    {
        rate = sr;
        reverb.setSampleRate (sr); reverb.reset();
        pre.setSize (2, (int) (sr * 0.25) + 8); pre.clear(); prePos = 0;
        wet.setSize (2, 8192);
        hp[0] = hp[1] = 0;
    }
    void render (juce::AudioBuffer<float>& buf) override
    {
        const int n = buf.getNumSamples();
        if (buf.getNumChannels() < 2 || n > wet.getNumSamples()) return;
        juce::Reverb::Parameters p;
        p.roomSize = size->get(); p.damping = damping->get(); p.width = width->get(); p.wetLevel = 1.0f; p.dryLevel = 0.0f; p.freezeMode = 0;
        reverb.setParameters (p);
        const int len = pre.getNumSamples(), d = juce::jlimit (0, len - 1, (int) (predelay->get() * 0.001 * rate));
        const float k = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * lowcut->get() / (float) rate);
        for (int c = 0; c < 2; ++c)
        {
            const float* in = buf.getReadPointer (c);
            float* line = pre.getWritePointer (c);
            float* w = wet.getWritePointer (c);
            int pos = prePos;
            for (int i = 0; i < n; ++i)
            {
                hp[c] += k * (in[i] - hp[c]);            // only what is above the low cut feeds the reverb
                line[pos] = in[i] - hp[c];
                w[i] = line[(pos - d + len) % len];
                if (++pos >= len) pos = 0;
            }
        }
        prePos = (prePos + n) % len;
        reverb.processStereo (wet.getWritePointer (0), wet.getWritePointer (1), n);
        const float m = mix->get() * 0.01f;
        for (int c = 0; c < 2; ++c)
        {
            buf.applyGain (c, 0, n, 1.0f - m * 0.5f);
            buf.addFrom (c, 0, wet, c, 0, n, m * 1.6f);
        }
    }
    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        well (g, area);
        auto r = area.reduced (12.0f, 14.0f);
        gridLines (g, r, 6, 3);
        // a picture of the tail: early reflections, then a decay whose length follows Size and whose brightness follows Damping
        const float seconds = 0.4f + size->get() * size->get() * 5.6f, span = 6.0f;
        const float pd = predelay->get() * 0.001f;
        const int bars = 90;
        for (int i = 0; i < bars; ++i)
        {
            const float t = span * (float) i / (float) bars;
            if (t < pd) continue;
            const float decay = std::exp (-6.9f * (t - pd) / seconds);
            const float jitter = 0.55f + 0.45f * (float) ((i * 7919) % 97) / 97.0f;
            const float h = r.getHeight() * decay * jitter;
            if (h < 0.7f) continue;
            const float x = r.getX() + r.getWidth() * t / span;
            g.setColour (accent.withMultipliedSaturation (1.0f - damping->get() * 0.6f * (1.0f - decay)).withAlpha (0.35f + 0.6f * decay));
            g.fillRoundedRectangle (x, r.getBottom() - h, juce::jmax (2.0f, r.getWidth() / (float) bars - 1.5f), h, 1.0f);
        }
        g.setColour (juce::Colours::white); g.fillRoundedRectangle (r.getX(), r.getY(), 3.0f, r.getHeight(), 1.0f);
        caption (g, area, "TAIL   about " + juce::String (seconds, 1) + " s", juce::Justification::topRight);
    }
private:
    juce::AudioParameterFloat *size, *damping, *width, *predelay, *lowcut, *mix;
    juce::Reverb reverb;
    juce::AudioBuffer<float> pre, wet;
    int prePos = 0; float hp[2] = { 0, 0 };
};

class DelayFx : public BuiltinFx
{
public:
    DelayFx() : BuiltinFx ("Delay", juce::Colour (0xff3fc4b4))
    {
        time = add ("time", "Time", 1, 2000, 375, 300, "ms");
        feedback = add ("feedback", "Feedback", 0, 95, 35, 0, "%");
        tone = add ("tone", "Tone", 500, 18000, 6000, 3000, "Hz");
        spread = add ("spread", "Ping-pong", 0, 100, 0, 0, "%");
        mix = add ("mix", "Mix", 0, 100, 25, 0, "%");
    }
    double getTailLengthSeconds() const override { return 8.0; }
    void prepareToPlay (double sr, int) override
    {
        rate = sr;
        line.setSize (2, (int) (sr * 2.1) + 8); line.clear(); pos = 0; lp[0] = lp[1] = 0; smoothed = -1;
    }
    void render (juce::AudioBuffer<float>& buf) override
    {
        const int n = buf.getNumSamples(), len = line.getNumSamples();
        if (buf.getNumChannels() < 2 || len < 16) return;
        const float target = (float) (time->get() * 0.001 * rate);
        if (smoothed < 0) smoothed = target;
        const float fb = feedback->get() * 0.01f, m = mix->get() * 0.01f, cross = spread->get() * 0.01f;
        const float k = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * tone->get() / (float) rate);
        float* l = buf.getWritePointer (0); float* r = buf.getWritePointer (1);
        float* dl = line.getWritePointer (0); float* dr = line.getWritePointer (1);
        for (int i = 0; i < n; ++i)
        {
            smoothed += (target - smoothed) * 0.0005f;
            const float rp = (float) pos - juce::jlimit (1.0f, (float) len - 2.0f, smoothed);
            const float rpos = rp < 0 ? rp + (float) len : rp;
            int i0 = (int) rpos; if (i0 >= len) i0 -= len; const int i1 = (i0 + 1) % len;
            const float fr = rpos - (float) i0;
            const float wl = dl[i0] + fr * (dl[i1] - dl[i0]), wr = dr[i0] + fr * (dr[i1] - dr[i0]);
            lp[0] += k * (wl - lp[0]); lp[1] += k * (wr - lp[1]);
            const float inL = l[i], inR = r[i];
            dl[pos] = inL + fb * (lp[0] * (1.0f - cross) + lp[1] * cross);
            dr[pos] = inR * (1.0f - cross) + fb * (lp[1] * (1.0f - cross) + lp[0] * cross);
            l[i] = inL + m * wl; r[i] = inR + m * wr;
            if (++pos >= len) pos = 0;
        }
    }
    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        well (g, area);
        auto r = area.reduced (14.0f, 16.0f);
        const float mid = r.getCentreY();
        g.setColour (juce::Colours::white.withAlpha (0.08f)); g.fillRect (r.getX(), mid, r.getWidth(), 1.0f);
        g.setColour (juce::Colour (0xff8d919c)); g.setFont (Theme::font (9.0f, true));
        g.drawText ("L", r.withHeight (12.0f), juce::Justification::topRight); g.drawText ("R", r.withTop (r.getBottom() - 12.0f), juce::Justification::bottomRight);
        const float t = time->get() * 0.001f, fb = feedback->get() * 0.01f, cross = spread->get() * 0.01f, span = juce::jmax (2.0f, t * 6.0f);
        g.setColour (juce::Colours::white); g.fillRoundedRectangle (r.getX(), r.getY() + 4.0f, 4.0f, r.getHeight() - 8.0f, 2.0f);
        float level = 1.0f;
        for (int k = 1; k < 40; ++k)
        {
            const float at = t * (float) k;
            if (at > span || level < 0.02f) break;
            const float x = r.getX() + r.getWidth() * at / span, h = (r.getHeight() * 0.5f - 6.0f) * level;
            const bool right = k % 2 == 0;
            const float lAmt = cross > 0.0f ? (right ? 1.0f - cross : 1.0f) : 1.0f, rAmt = cross > 0.0f ? (right ? 1.0f : 1.0f - cross) : 1.0f;
            g.setColour (accent.withAlpha (0.35f + 0.6f * level));
            g.fillRoundedRectangle (x - 2.5f, mid - h * lAmt - 1.0f, 5.0f, h * lAmt, 2.0f);
            g.fillRoundedRectangle (x - 2.5f, mid + 1.0f, 5.0f, h * rAmt, 2.0f);
            level *= juce::jmax (0.001f, fb);
        }
        caption (g, area, juce::String ((int) time->get()) + " ms");
    }
private:
    juce::AudioParameterFloat *time, *feedback, *tone, *spread, *mix;
    juce::AudioBuffer<float> line;
    int pos = 0; float lp[2] = { 0, 0 }, smoothed = -1;
};

/** Shared drawing for the modulation effects: the sweep as a moving wave. */
struct LfoScope
{
    static void paint (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour accent, float rateHz, float depth, float stereoPhase, bool second)
    {
        const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
        for (int ch = 0; ch < (second ? 2 : 1); ++ch)
        {
            juce::Path p;
            for (int x = 0; x <= (int) r.getWidth(); x += 2)
            {
                const double t = now - (r.getWidth() - x) / r.getWidth() * 2.0;
                const float v = (float) std::sin (juce::MathConstants<double>::twoPi * rateHz * t + ch * stereoPhase);
                const float y = r.getCentreY() - v * depth * r.getHeight() * 0.44f;
                if (x == 0) p.startNewSubPath (r.getX(), y); else p.lineTo (r.getX() + (float) x, y);
            }
            const auto col = ch == 0 ? accent : accent.withRotatedHue (0.12f);
            g.setColour (col.withAlpha (0.18f)); g.strokePath (p, juce::PathStrokeType (6.0f));
            g.setColour (col.brighter (0.25f)); g.strokePath (p, juce::PathStrokeType (2.0f));
        }
    }
};

class ChorusFx : public BuiltinFx
{
public:
    ChorusFx() : BuiltinFx ("Chorus", juce::Colour (0xffe46aa6))
    {
        rateP = add ("rate", "Rate", 0.05f, 8, 0.8f, 1, "Hz");
        depth = add ("depth", "Depth", 0, 100, 30, 0, "%");
        delay = add ("delay", "Delay", 1, 40, 8, 0, "ms");
        feedback = add ("feedback", "Feedback", -90, 90, 0, 0, "%");
        mix = add ("mix", "Mix", 0, 100, 50, 0, "%");
    }
    void prepareToPlay (double sr, int block) override { rate = sr; chorus.prepare ({ sr, (juce::uint32) juce::jmax (16, block), 2 }); chorus.reset(); }
    void render (juce::AudioBuffer<float>& buf) override
    {
        chorus.setRate (rateP->get()); chorus.setDepth (depth->get() * 0.01f); chorus.setCentreDelay (delay->get());
        chorus.setFeedback (feedback->get() * 0.01f); chorus.setMix (mix->get() * 0.01f);
        juce::dsp::AudioBlock<float> block (buf);
        chorus.process (juce::dsp::ProcessContextReplacing<float> (block));
    }
    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        well (g, area); gridLines (g, area.reduced (10.0f), 8, 4);
        LfoScope::paint (g, area.reduced (12.0f), accent, rateP->get(), 0.15f + depth->get() * 0.0085f, juce::MathConstants<float>::halfPi, true);
        caption (g, area, "DELAY SWEEP   " + juce::String (rateP->get(), 2) + " Hz");
    }
private:
    juce::AudioParameterFloat *rateP, *depth, *delay, *feedback, *mix;
    juce::dsp::Chorus<float> chorus;
};

class PhaserFx : public BuiltinFx
{
public:
    PhaserFx() : BuiltinFx ("Phaser", juce::Colour (0xffef8a3c))
    {
        rateP = add ("rate", "Rate", 0.05f, 8, 0.5f, 1, "Hz");
        depth = add ("depth", "Depth", 0, 100, 60, 0, "%");
        centre = add ("centre", "Centre", 200, 6000, 1200, 1000, "Hz");
        feedback = add ("feedback", "Feedback", -90, 90, 40, 0, "%");
        mix = add ("mix", "Mix", 0, 100, 50, 0, "%");
    }
    void prepareToPlay (double sr, int block) override { rate = sr; phaser.prepare ({ sr, (juce::uint32) juce::jmax (16, block), 2 }); phaser.reset(); }
    void render (juce::AudioBuffer<float>& buf) override
    {
        phaser.setRate (rateP->get()); phaser.setDepth (depth->get() * 0.01f); phaser.setCentreFrequency (centre->get());
        phaser.setFeedback (feedback->get() * 0.01f); phaser.setMix (mix->get() * 0.01f);
        juce::dsp::AudioBlock<float> block (buf);
        phaser.process (juce::dsp::ProcessContextReplacing<float> (block));
    }
    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        well (g, area);
        auto r = area.reduced (12.0f);
        gridLines (g, r, 8, 4);
        // the notches the phaser cuts, sweeping around the centre frequency
        const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
        const float sweep = (float) std::sin (juce::MathConstants<double>::twoPi * rateP->get() * now) * depth->get() * 0.01f;
        const float c = (float) (std::log (centre->get() / 20.0) / std::log (1000.0)) + sweep * 0.16f;
        juce::Path p;
        for (int x = 0; x <= (int) r.getWidth(); x += 2)
        {
            const float f = (float) x / r.getWidth();
            float v = 0;
            for (int k = -1; k <= 1; ++k) { const float d = (f - (c + k * 0.17f)) / 0.035f; v += std::exp (-d * d); }
            const float y = r.getY() + 10.0f + v * (r.getHeight() - 20.0f) * (0.35f + 0.6f * mix->get() * 0.01f);
            if (x == 0) p.startNewSubPath (r.getX(), y); else p.lineTo (r.getX() + (float) x, y);
        }
        glowPath (g, p);
        caption (g, area, "NOTCHES");
    }
private:
    juce::AudioParameterFloat *rateP, *depth, *centre, *feedback, *mix;
    juce::dsp::Phaser<float> phaser;
};

class TremoloFx : public BuiltinFx
{
public:
    TremoloFx() : BuiltinFx ("Tremolo", juce::Colour (0xffd9c64a))
    {
        rateP = add ("rate", "Rate", 0.1f, 20, 5, 4, "Hz");
        depth = add ("depth", "Depth", 0, 100, 50, 0, "%");
        pan = add ("pan", "Auto-pan", 0, 100, 0, 0, "%");
    }
    void prepareToPlay (double sr, int) override { rate = sr; phase = 0; }
    void render (juce::AudioBuffer<float>& buf) override
    {
        if (buf.getNumChannels() < 2) return;
        const float d = depth->get() * 0.01f, p = pan->get() * 0.01f;
        const double inc = juce::MathConstants<double>::twoPi * rateP->get() / rate;
        float* l = buf.getWritePointer (0); float* r = buf.getWritePointer (1);
        for (int i = 0; i < buf.getNumSamples(); ++i)
        {
            const float sL = (float) std::sin (phase), sR = (float) std::sin (phase + juce::MathConstants<double>::pi * p);
            l[i] *= 1.0f - d * (0.5f + 0.5f * sL);
            r[i] *= 1.0f - d * (0.5f + 0.5f * sR);
            phase += inc; if (phase > juce::MathConstants<double>::twoPi) phase -= juce::MathConstants<double>::twoPi;
        }
    }
    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        well (g, area); gridLines (g, area.reduced (10.0f), 8, 4);
        LfoScope::paint (g, area.reduced (12.0f), accent, rateP->get(), 0.1f + depth->get() * 0.009f, juce::MathConstants<float>::pi * pan->get() * 0.01f, pan->get() > 1.0f);
        caption (g, area, "LEVEL   " + juce::String (rateP->get(), 1) + " Hz");
    }
private:
    juce::AudioParameterFloat *rateP, *depth, *pan;
    double phase = 0;
};

class DriveFx : public BuiltinFx
{
public:
    DriveFx() : BuiltinFx ("Overdrive", juce::Colour (0xffff7043))
    {
        drive = add ("drive", "Drive", 0, 40, 12, 0, "dB");
        bias = add ("bias", "Asymmetry", 0, 100, 0, 0, "%");
        tone = add ("tone", "Tone", 500, 18000, 7000, 3000, "Hz");
        mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
        level = add ("level", "Output", -24, 12, -6, 0, "dB");
    }
    void prepareToPlay (double sr, int) override { rate = sr; lp[0] = lp[1] = 0; }
    float shape (float x) const
    {
        const float g = juce::Decibels::decibelsToGain (drive->get()), b = bias->get() * 0.004f;
        return std::tanh (x * g + b) - std::tanh (b);
    }
    void render (juce::AudioBuffer<float>& buf) override
    {
        const float out = juce::Decibels::decibelsToGain (level->get()), m = mix->get() * 0.01f;
        const float k = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * tone->get() / (float) rate);
        for (int c = 0; c < juce::jmin (2, buf.getNumChannels()); ++c)
        {
            float* d = buf.getWritePointer (c);
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                lp[c] += k * (shape (d[i]) - lp[c]);
                d[i] = (d[i] * (1.0f - m) + lp[c] * m) * out;
            }
        }
    }
    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        auto wave = area.removeFromRight (area.getWidth() * 0.5f - 4.0f);
        area.removeFromRight (8.0f);
        well (g, area); well (g, wave);
        auto r = area.reduced (12.0f);
        gridLines (g, r, 4, 4);
        g.setColour (juce::Colours::white.withAlpha (0.10f)); g.drawLine (r.getX(), r.getBottom(), r.getRight(), r.getY(), 1.0f);
        juce::Path p;
        for (int x = 0; x <= (int) r.getWidth(); x += 2)
        {
            const float in = (float) x / r.getWidth() * 2.0f - 1.0f;
            const float y = r.getCentreY() - juce::jlimit (-1.0f, 1.0f, shape (in)) * r.getHeight() * 0.5f;
            if (x == 0) p.startNewSubPath (r.getX(), y); else p.lineTo (r.getX() + (float) x, y);
        }
        glowPath (g, p);
        caption (g, area, "SHAPE");
        auto w = wave.reduced (12.0f);
        gridLines (g, w, 4, 2);
        juce::Path clean, dirty;
        for (int x = 0; x <= (int) w.getWidth(); x += 2)
        {
            const float s = 0.7f * (float) std::sin (juce::MathConstants<double>::twoPi * 2.0 * x / w.getWidth());
            const float yc = w.getCentreY() - s * w.getHeight() * 0.5f, yd = w.getCentreY() - juce::jlimit (-1.0f, 1.0f, shape (s)) * w.getHeight() * 0.5f;
            if (x == 0) { clean.startNewSubPath (w.getX(), yc); dirty.startNewSubPath (w.getX(), yd); } else { clean.lineTo (w.getX() + (float) x, yc); dirty.lineTo (w.getX() + (float) x, yd); }
        }
        g.setColour (juce::Colours::white.withAlpha (0.22f)); g.strokePath (clean, juce::PathStrokeType (1.2f));
        glowPath (g, dirty);
        caption (g, wave, "A SINE WAVE THROUGH IT");
    }
private:
    juce::AudioParameterFloat *drive, *bias, *tone, *mix, *level;
    float lp[2] = { 0, 0 };
};

class GainFx : public BuiltinFx
{
public:
    GainFx() : BuiltinFx ("Gain", juce::Colour (0xff8fa3c8))
    {
        gain = add ("gain", "Gain", -36, 24, 0, 0, "dB");
        width = add ("width", "Stereo Width", 0, 200, 100, 0, "%");
        balance = add ("balance", "Balance", -100, 100, 0, 0, "%");
        invert = add ("invert", "Invert Phase", 0, 1, 0);
        mono = add ("mono", "Mono", 0, 1, 0);
    }
    void prepareToPlay (double sr, int) override { rate = sr; }
    void render (juce::AudioBuffer<float>& buf) override
    {
        const float g = juce::Decibels::decibelsToGain (gain->get()) * (invert->get() > 0.5f ? -1.0f : 1.0f);
        const float w = mono->get() > 0.5f ? 0.0f : width->get() * 0.01f, b = balance->get() * 0.01f;
        const float gl = g * (b > 0 ? 1.0f - b : 1.0f), gr = g * (b < 0 ? 1.0f + b : 1.0f);
        if (buf.getNumChannels() > 1)
        {
            float* l = buf.getWritePointer (0); float* r = buf.getWritePointer (1);
            float corr = 0, el = 1.0e-9f, er = 1.0e-9f, pl = 0, pr = 0;
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                const float mid = (l[i] + r[i]) * 0.5f, side = (l[i] - r[i]) * 0.5f * w;
                l[i] = (mid + side) * gl; r[i] = (mid - side) * gr;
                corr += l[i] * r[i]; el += l[i] * l[i]; er += r[i] * r[i];
                pl = juce::jmax (pl, std::abs (l[i])); pr = juce::jmax (pr, std::abs (r[i]));
            }
            correlation = correlation.load() * 0.9f + 0.1f * corr / std::sqrt (el * er);
            peakL = juce::jmax (pl, peakL.load() * 0.92f); peakR = juce::jmax (pr, peakR.load() * 0.92f);
        }
        else buf.applyGain (g);
    }
    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        well (g, area);
        auto r = area.reduced (16.0f, 14.0f);
        auto meters = r.removeFromLeft (r.getWidth() * 0.62f);
        r.removeFromLeft (20.0f);
        const char* const names[2] = { "L", "R" };
        const float vals[2] = { peakL.load(), peakR.load() };
        for (int c = 0; c < 2; ++c)
        {
            auto row = meters.removeFromTop (meters.getHeight() / (2 - c) - (c == 0 ? 6.0f : 0.0f));
            if (c == 0) meters.removeFromTop (12.0f);
            g.setColour (juce::Colour (0xff8d919c)); g.setFont (Theme::font (10.0f, true));
            g.drawText (names[c], row.removeFromLeft (16.0f), juce::Justification::centredLeft);
            auto bar = row.withSizeKeepingCentre (row.getWidth(), 12.0f);
            g.setColour (juce::Colour (0xff08090b)); g.fillRoundedRectangle (bar, 3.0f);
            juce::ColourGradient grad (juce::Colour (0xff1f9d4d), bar.getX(), 0, juce::Colour (0xffff3b3b), bar.getRight(), 0, false);
            grad.addColour (0.7, juce::Colour (0xff45d476)); grad.addColour (0.88, juce::Colour (0xffffc53d));
            g.setGradientFill (grad);
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * Theme::meterPos (vals[c])), 3.0f);
        }
        // stereo correlation: right of centre is mono-compatible, left of centre is out of phase
        g.setColour (juce::Colour (0xff8d919c)); g.setFont (Theme::font (9.5f, true));
        g.drawText ("CORRELATION", r.removeFromTop (14.0f), juce::Justification::centred);
        auto bar = r.withSizeKeepingCentre (r.getWidth(), 12.0f);
        g.setColour (juce::Colour (0xff08090b)); g.fillRoundedRectangle (bar, 3.0f);
        const float cval = juce::jlimit (-1.0f, 1.0f, correlation.load());
        g.setColour (cval >= 0 ? juce::Colour (0xff45d476) : juce::Colour (0xffff5a3d));
        const float cx = bar.getCentreX(), x1 = cx + cval * bar.getWidth() * 0.5f;
        g.fillRoundedRectangle (juce::jmin (cx, x1), bar.getY(), std::abs (x1 - cx), bar.getHeight(), 3.0f);
        g.setColour (juce::Colours::white.withAlpha (0.6f)); g.fillRect (cx - 0.5f, bar.getY() - 2.0f, 1.0f, bar.getHeight() + 4.0f);
        g.setColour (juce::Colour (0xff5d616b)); g.setFont (Theme::font (9.0f));
        g.drawText ("-1", bar.translated (0.0f, 16.0f), juce::Justification::centredLeft); g.drawText ("+1", bar.translated (0.0f, 16.0f), juce::Justification::centredRight);
    }
private:
    juce::AudioParameterFloat *gain, *width, *balance, *invert, *mono;
    std::atomic<float> correlation { 1.0f }, peakL { 0 }, peakR { 0 };
};

#include "Sampler.h"
// ---------------------------------------------------------------------------
/** A resonant filter (low-pass, high-pass or band-pass) with a drive stage and a dry/wet mix. */
class FilterFx : public BuiltinFx
{
public:
    FilterFx() : BuiltinFx ("Filter", juce::Colour (0xff5ac8c8))
    {
        type = add ("type", "Type (0 LP, 1 HP, 2 BP)", 0, 2, 0);
        cutoff = add ("cutoff", "Cutoff", 20, 20000, 2000, 1000, "Hz");
        res = add ("res", "Resonance", 0, 100, 20, 0, "%");
        drive = add ("drive", "Drive", 0, 24, 0, 0, "dB");
        mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
    }
    void prepareToPlay (double sr, int block) override
    {
        rate = sr;
        for (auto& f : flt) { f.prepare ({ sr, (juce::uint32) juce::jmax (16, block), 1 }); f.reset(); }
    }
    void render (juce::AudioBuffer<float>& buf) override
    {
        const int t = juce::jlimit (0, 2, (int) std::lround (type->get()));
        const float q = 0.5f + res->get() * 0.01f * 11.5f, wet = mix->get() * 0.01f, dg = juce::Decibels::decibelsToGain (drive->get());
        for (int c = 0; c < juce::jmin (2, buf.getNumChannels()); ++c)
        {
            auto& f = flt[(size_t) c];
            f.setType (t == 0 ? juce::dsp::StateVariableTPTFilterType::lowpass : t == 1 ? juce::dsp::StateVariableTPTFilterType::highpass : juce::dsp::StateVariableTPTFilterType::bandpass);
            f.setCutoffFrequency (juce::jlimit (20.0f, (float) rate * 0.45f, cutoff->get())); f.setResonance (q);
            float* d = buf.getWritePointer (c);
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                const float dry = d[i];
                float x = dry * dg; if (dg > 1.01f) x = std::tanh (x) / std::tanh (dg);
                d[i] = dry + wet * (f.processSample (0, x) - dry);
            }
        }
    }
    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        well (g, area); gridLines (g, area.reduced (10.0f), 8, 4);
        auto r = area.reduced (14.0f);
        juce::Path p; const int t = juce::jlimit (0, 2, (int) std::lround (type->get())); const float q = 0.5f + res->get() * 0.01f * 11.5f;
        for (int i = 0; i <= 160; ++i)
        {
            const double fx = 20.0 * std::pow (1000.0, i / 160.0), w = fx / cutoff->get();
            const double d = std::sqrt (std::pow (1.0 - w * w, 2.0) + std::pow (w / q, 2.0));
            double mag = t == 0 ? 1.0 / d : t == 1 ? (w * w) / d : (w / q) / d;
            const float db = juce::jlimit (-36.0f, 18.0f, 20.0f * std::log10 ((float) juce::jmax (1.0e-4, mag)));
            const float x = r.getX() + r.getWidth() * (float) i / 160.0f, y = r.getY() + r.getHeight() * (1.0f - (db + 36.0f) / 54.0f);
            if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        glowPath (g, p);
        caption (g, area, juce::String (cutoff->get(), 0) + " Hz");
    }
private:
    juce::AudioParameterFloat *type, *cutoff, *res, *drive, *mix;
    std::array<juce::dsp::StateVariableTPTFilter<float>, 2> flt;
};

// ---------------------------------------------------------------------------
/** Tape-style saturation: soft clipping with a touch of even harmonics, a tone control and a level that stays roughly constant as drive goes up. */
class SaturationFx : public BuiltinFx
{
public:
    SaturationFx() : BuiltinFx ("Tape Saturation", juce::Colour (0xffd99a5a))
    {
        drive = add ("drive", "Drive", 0, 36, 8, 12, "dB");
        warmth = add ("warmth", "Warmth", 0, 100, 30, 0, "%");
        tone = add ("tone", "Tone", 1000, 20000, 12000, 6000, "Hz");
        mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
        out = add ("out", "Output", -18, 6, 0, 0, "dB");
    }
    void prepareToPlay (double sr, int) override { rate = sr; lp = { 0.0f, 0.0f }; dc = { 0.0f, 0.0f }; }
    void render (juce::AudioBuffer<float>& buf) override
    {
        const float dg = juce::Decibels::decibelsToGain (drive->get()), bias = warmth->get() * 0.01f * 0.25f, wet = mix->get() * 0.01f;
        const float og = juce::Decibels::decibelsToGain (out->get()), comp = 1.0f / std::tanh (juce::jmax (1.0f, dg * 0.5f));
        const float a = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * juce::jmin (tone->get(), (float) rate * 0.45f) / (float) rate);
        for (int c = 0; c < juce::jmin (2, buf.getNumChannels()); ++c)
        {
            float* d = buf.getWritePointer (c);
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                const float dry = d[i];
                float x = std::tanh (dry * dg * 0.5f + bias) - std::tanh (bias);          // the offset adds even harmonics; subtracting the constant keeps silence silent
                x *= comp;
                lp[(size_t) c] += a * (x - lp[(size_t) c]);
                dc[(size_t) c] += 0.0005f * (lp[(size_t) c] - dc[(size_t) c]);               // slow high-pass removes the DC the bias leaves
                d[i] = (dry + wet * ((lp[(size_t) c] - dc[(size_t) c]) - dry)) * og;
            }
        }
    }
    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        well (g, area); gridLines (g, area.reduced (10.0f), 4, 4);
        auto r = area.reduced (14.0f); juce::Path p;
        const float dg = juce::Decibels::decibelsToGain (drive->get()), bias = warmth->get() * 0.0025f;
        for (int i = 0; i <= 120; ++i)
        {
            const float x = -1.0f + 2.0f * (float) i / 120.0f, y = juce::jlimit (-1.0f, 1.0f, (std::tanh (x * dg * 0.5f + bias) - std::tanh (bias)) / std::tanh (juce::jmax (1.0f, dg * 0.5f)));
            const juce::Point<float> pt (r.getX() + r.getWidth() * (x + 1.0f) * 0.5f, r.getCentreY() - y * r.getHeight() * 0.5f);
            if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
        }
        glowPath (g, p);
        caption (g, area, "DRIVE   " + juce::String (drive->get(), 1) + " dB");
    }
private:
    juce::AudioParameterFloat *drive, *warmth, *tone, *mix, *out;
    std::array<float, 2> lp { 0.0f, 0.0f }, dc { 0.0f, 0.0f };
};

// ---------------------------------------------------------------------------
/** A flanger: a very short delay swept by a low-frequency oscillator, with feedback; the right channel's oscillator runs a quarter cycle behind. */
class FlangerFx : public BuiltinFx
{
public:
    FlangerFx() : BuiltinFx ("Flanger", juce::Colour (0xff8f7bea))
    {
        rateP = add ("rate", "Rate", 0.05f, 10, 0.4f, 1, "Hz");
        depth = add ("depth", "Depth", 0, 100, 60, 0, "%");
        delay = add ("delay", "Delay", 0.1f, 10, 2, 2, "ms");
        feedback = add ("feedback", "Feedback", -95, 95, 50, 0, "%");
        mix = add ("mix", "Mix", 0, 100, 50, 0, "%");
    }
    void prepareToPlay (double sr, int) override
    {
        rate = sr; size = (int) (sr * 0.03) + 8;
        for (auto& l : line) l.assign ((size_t) size, 0.0f);
        pos = 0; phase = 0;
    }
    void render (juce::AudioBuffer<float>& buf) override
    {
        if (buf.getNumChannels() < 2 || size < 8) return;
        const double inc = juce::MathConstants<double>::twoPi * rateP->get() / rate;
        const float fb = feedback->get() * 0.01f, wet = mix->get() * 0.01f, base = delay->get() * 0.001f * (float) rate, dep = depth->get() * 0.01f;
        for (int i = 0; i < buf.getNumSamples(); ++i)
        {
            for (int c = 0; c < 2; ++c)
            {
                float* d = buf.getWritePointer (c);
                const double lfo = 0.5 + 0.5 * std::sin (phase + (c == 1 ? juce::MathConstants<double>::halfPi : 0.0));
                const float dl = juce::jlimit (1.0f, (float) size - 3.0f, base * (1.0f - dep + 2.0f * dep * (float) lfo));
                float rp = (float) pos - dl; if (rp < 0) rp += (float) size;
                int i0 = (int) rp; if (i0 >= size) i0 -= size; const int i1 = (i0 + 1) % size; const float fr = rp - (float) i0;
                const float del = line[(size_t) c][(size_t) i0] * (1.0f - fr) + line[(size_t) c][(size_t) i1] * fr;
                line[(size_t) c][(size_t) pos] = d[i] + del * fb;
                d[i] = d[i] * (1.0f - 0.5f * wet) + del * wet;
            }
            pos = (pos + 1) % size; phase += inc; if (phase > juce::MathConstants<double>::twoPi) phase -= juce::MathConstants<double>::twoPi;
        }
    }
    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        well (g, area); gridLines (g, area.reduced (10.0f), 8, 4);
        LfoScope::paint (g, area.reduced (12.0f), accent, rateP->get(), 0.1f + depth->get() * 0.009f, juce::MathConstants<float>::halfPi, true);
        caption (g, area, "SWEEP   " + juce::String (rateP->get(), 2) + " Hz");
    }
private:
    juce::AudioParameterFloat *rateP, *depth, *delay, *feedback, *mix;
    std::array<std::vector<float>, 2> line; int size = 0, pos = 0; double phase = 0;
};

// ---------------------------------------------------------------------------
/** Stereo width by mid/side, with the side signal removed below a frequency so the bass stays centred. */
class ImagerFx : public BuiltinFx
{
public:
    ImagerFx() : BuiltinFx ("Stereo Imager", juce::Colour (0xff6cc7ff))
    {
        width = add ("width", "Width", 0, 200, 100, 100, "%");
        bassMono = add ("bassmono", "Mono Below", 20, 500, 20, 120, "Hz");
        balance = add ("balance", "Balance", -100, 100, 0, 0, "%");
    }
    void prepareToPlay (double sr, int) override { rate = sr; z = 0; }
    void render (juce::AudioBuffer<float>& buf) override
    {
        if (buf.getNumChannels() < 2) return;
        const float w = width->get() * 0.01f, bal = balance->get() * 0.01f;
        const float a = bassMono->get() <= 21.0f ? 0.0f : 1.0f - std::exp (-juce::MathConstants<float>::twoPi * bassMono->get() / (float) rate);
        float* l = buf.getWritePointer (0); float* r = buf.getWritePointer (1);
        for (int i = 0; i < buf.getNumSamples(); ++i)
        {
            const float m = 0.5f * (l[i] + r[i]); float s = 0.5f * (l[i] - r[i]);
            if (a > 0.0f) { z += a * (s - z); s -= z; }                    // what a low-pass would keep is taken out of the side signal
            s *= w;
            float L = m + s, R = m - s;
            L *= bal > 0 ? 1.0f - bal : 1.0f; R *= bal < 0 ? 1.0f + bal : 1.0f;
            l[i] = L; r[i] = R;
        }
    }
    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        well (g, area);
        auto r = area.reduced (14.0f); const float cx = r.getCentreX(), cy = r.getCentreY(), w = juce::jlimit (0.0f, 2.0f, width->get() * 0.01f);
        g.setColour (juce::Colours::white.withAlpha (0.08f)); g.drawLine (cx, r.getY(), cx, r.getBottom()); g.drawLine (r.getX(), cy, r.getRight(), cy);
        juce::Path p; const float hw = r.getWidth() * 0.25f * w, hh = r.getHeight() * 0.42f;
        p.addEllipse (cx - hw, cy - hh, hw * 2.0f, hh * 2.0f);
        g.setColour (accent.withAlpha (0.25f)); g.fillPath (p); glowPath (g, p, 1.5f);
        caption (g, area, "WIDTH   " + juce::String (width->get(), 0) + " %");
    }
private:
    juce::AudioParameterFloat *width, *bassMono, *balance;
    float z = 0;
};

// ---------------------------------------------------------------------------
/** A de-esser: only the band above the frequency is turned down, and only while it is louder than the threshold, so the rest of the voice is untouched. */
class DeEsserFx : public BuiltinFx
{
public:
    DeEsserFx() : BuiltinFx ("De-esser", juce::Colour (0xfff2a65a))
    {
        freq = add ("freq", "Frequency", 2000, 12000, 6500, 5000, "Hz");
        thresh = add ("thresh", "Threshold", -60, 0, -28, -30, "dB");
        range = add ("range", "Max Reduction", 0, 24, 10, 0, "dB");
    }
    void prepareToPlay (double sr, int) override { rate = sr; lp = { 0.0f, 0.0f }; env = 0.0f; gr = 0.0f; }
    void render (juce::AudioBuffer<float>& buf) override
    {
        const int chs = juce::jmin (2, buf.getNumChannels()); if (chs == 0) return;
        const float a = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * freq->get() / (float) rate);
        const float th = thresh->get(), mx = range->get(), atk = std::exp (-1.0f / (0.0006f * (float) rate)), rel = std::exp (-1.0f / (0.05f * (float) rate));
        float worst = 0.0f;
        for (int i = 0; i < buf.getNumSamples(); ++i)
        {
            float hi[2], lo[2], sc = 0.0f;
            for (int c = 0; c < chs; ++c) { const float x = buf.getSample (c, i); lp[(size_t) c] += a * (x - lp[(size_t) c]); lo[c] = lp[(size_t) c]; hi[c] = x - lo[c]; sc = juce::jmax (sc, std::abs (hi[c])); }
            env = sc > env ? atk * env + (1.0f - atk) * sc : rel * env + (1.0f - rel) * sc;
            const float db = juce::Decibels::gainToDecibels (env, -120.0f);
            const float target = db > th ? juce::jmin (mx, (db - th) * 0.75f) : 0.0f;     // gentle: three quarters of the excess, never more than the maximum
            gr += 0.25f * (target - gr);
            const float g = juce::Decibels::decibelsToGain (-gr);
            for (int c = 0; c < chs; ++c) buf.setSample (c, i, lo[c] + hi[c] * g);
            worst = juce::jmax (worst, gr);
        }
        gainReductionDb = worst;
    }
    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        well (g, area); gridLines (g, area.reduced (10.0f), 8, 4);
        auto r = area.reduced (14.0f);
        const float x = r.getX() + r.getWidth() * (float) (std::log (freq->get() / 2000.0) / std::log (6.0));
        g.setColour (accent.withAlpha (0.2f)); g.fillRect (x, r.getY(), r.getRight() - x, r.getHeight());
        g.setColour (accent); g.fillRect (x - 1.0f, r.getY(), 2.0f, r.getHeight());
        caption (g, area, "ABOVE   " + juce::String (freq->get(), 0) + " Hz     REDUCING   " + juce::String (gainReductionDb.load(), 1) + " dB");
    }
private:
    juce::AudioParameterFloat *freq, *thresh, *range;
    std::array<float, 2> lp { 0.0f, 0.0f }; float env = 0, gr = 0;
};

// ---------------------------------------------------------------------------
/** A transient shaper: the difference between a fast and a slow envelope follower says whether a moment is an attack or a sustain; each can be raised or lowered. */
class TransientFx : public BuiltinFx
{
public:
    TransientFx() : BuiltinFx ("Transient Shaper", juce::Colour (0xffe56b6b))
    {
        attack = add ("attack", "Attack", -100, 100, 0, 0, "%");
        sustain = add ("sustain", "Sustain", -100, 100, 0, 0, "%");
        out = add ("out", "Output", -18, 12, 0, 0, "dB");
    }
    void prepareToPlay (double sr, int) override { rate = sr; fast = slow = 0.0f; }
    void render (juce::AudioBuffer<float>& buf) override
    {
        const int chs = juce::jmin (2, buf.getNumChannels()); if (chs == 0) return;
        const float fa = std::exp (-1.0f / (0.001f * (float) rate)), fr = std::exp (-1.0f / (0.02f * (float) rate)), sa = std::exp (-1.0f / (0.02f * (float) rate)), sr2 = std::exp (-1.0f / (0.3f * (float) rate));
        const float at = attack->get() * 0.01f, su = sustain->get() * 0.01f, og = juce::Decibels::decibelsToGain (out->get());
        for (int i = 0; i < buf.getNumSamples(); ++i)
        {
            float lvl = 0; for (int c = 0; c < chs; ++c) lvl = juce::jmax (lvl, std::abs (buf.getSample (c, i)));
            fast = lvl > fast ? fa * fast + (1 - fa) * lvl : fr * fast + (1 - fr) * lvl;
            slow = lvl > slow ? sa * slow + (1 - sa) * lvl : sr2 * slow + (1 - sr2) * lvl;
            const float diff = (fast - slow) / (slow + 1.0e-4f);                       // > 0 while the signal is rising
            const float t = juce::jlimit (0.0f, 1.0f, diff * 2.0f), s = 1.0f - t;
            const float gdb = 12.0f * (at * t + su * s);
            const float g = juce::Decibels::decibelsToGain (gdb) * og;
            for (int c = 0; c < chs; ++c) buf.setSample (c, i, buf.getSample (c, i) * g);
        }
    }
    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        well (g, area); gridLines (g, area.reduced (10.0f), 8, 4);
        auto r = area.reduced (14.0f); juce::Path p;
        for (int i = 0; i <= 140; ++i)
        {
            const float t = (float) i / 140.0f;
            const float base = t < 0.12f ? t / 0.12f : std::exp (-(t - 0.12f) * 4.0f);
            const float shape = t < 0.2f ? 1.0f + attack->get() * 0.01f * 0.6f : 1.0f + sustain->get() * 0.01f * 0.6f;
            const float y = juce::jlimit (0.0f, 1.2f, base * shape);
            const juce::Point<float> pt (r.getX() + r.getWidth() * t, r.getBottom() - y * r.getHeight() * 0.8f);
            if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
        }
        glowPath (g, p);
        caption (g, area, "ATTACK " + juce::String (attack->get(), 0) + "   SUSTAIN " + juce::String (sustain->get(), 0));
    }
private:
    juce::AudioParameterFloat *attack, *sustain, *out;
    float fast = 0, slow = 0;
};

// ---------------------------------------------------------------------------
/** A pitch shifter: the signal is moved up or down by semitones and cents with the phase-vocoder stretcher the app uses for audio regions, in real time. */
class PitchShiftFx : public BuiltinFx
{
public:
    PitchShiftFx() : BuiltinFx ("Pitch Shifter", juce::Colour (0xff7bd88f))
    {
        semis = add ("semis", "Semitones", -24, 24, 0);
        cents = add ("cents", "Fine", -100, 100, 0, 0, "ct");
        formant = add ("formant", "Keep Formants (0/1)", 0, 1, 0);
        mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
    }
    void prepareToPlay (double sr, int block) override
    {
        rate = sr; maxBlock = juce::jmax (64, block);
        st.presetDefault (2, (float) sr);
        setLatencySamples (st.inputLatency() + st.outputLatency());
        dryDelay.assign (2, std::vector<float> ((size_t) latency() + (size_t) maxBlock + 8, 0.0f)); dryPos = 0;
        for (auto& v : outTmp) v.assign ((size_t) maxBlock, 0.0f);
    }
    void render (juce::AudioBuffer<float>& buf) override
    {
        if (buf.getNumChannels() < 2) return;
        const int n = buf.getNumSamples();
        if (n > (int) outTmp[0].size()) for (auto& v : outTmp) v.assign ((size_t) n, 0.0f);
        const float shift = semis->get() + cents->get() * 0.01f, wet = mix->get() * 0.01f;
        st.setTransposeSemitones (shift);
        if (formant->get() > 0.5f) { st.setFormantFactor (1.0f, true); st.setFormantBase (200.0f / (float) rate); } else st.setFormantFactor (1.0f, false);
        // keep the dry signal aligned with the delayed wet signal
        const int lat = latency(); const size_t len = dryDelay[0].size();
        std::vector<std::vector<float>> dry (2, std::vector<float> ((size_t) n));
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i)
            {
                dryDelay[(size_t) c][(dryPos + (size_t) i) % len] = buf.getSample (c, i);
                dry[(size_t) c][(size_t) i] = dryDelay[(size_t) c][(dryPos + (size_t) i + len - (size_t) lat) % len];
            }
        dryPos = (dryPos + (size_t) n) % len;
        const float* in[2] = { buf.getReadPointer (0), buf.getReadPointer (1) };
        float* out[2] = { outTmp[0].data(), outTmp[1].data() };
        st.process (in, n, out, n);
        for (int c = 0; c < 2; ++c)
        {
            float* d = buf.getWritePointer (c);
            for (int i = 0; i < n; ++i) d[i] = dry[(size_t) c][(size_t) i] * (1.0f - wet) + outTmp[(size_t) c][(size_t) i] * wet;
        }
    }
    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        well (g, area);
        auto r = area.reduced (16.0f); const float shift = semis->get() + cents->get() * 0.01f;
        g.setColour (juce::Colours::white.withAlpha (0.1f)); g.drawLine (r.getX(), r.getCentreY(), r.getRight(), r.getCentreY());
        const float x = r.getCentreX() + juce::jlimit (-24.0f, 24.0f, shift) / 24.0f * r.getWidth() * 0.5f;
        g.setColour (accent); g.fillEllipse (x - 7.0f, r.getCentreY() - 7.0f, 14.0f, 14.0f);
        caption (g, area, (shift >= 0 ? "+" : "") + juce::String (shift, 2) + " semitones");
    }
private:
    int latency() const { return st.inputLatency() + st.outputLatency(); }
    juce::AudioParameterFloat *semis, *cents, *formant, *mix;
    signalsmith::stretch::SignalsmithStretch<float> st;
    std::array<std::vector<float>, 2> outTmp; std::vector<std::vector<float>> dryDelay; size_t dryPos = 0; int maxBlock = 512;
};

// ---------------------------------------------------------------------------
/** A reverb made from an impulse response: five generated spaces (room, studio, hall, plate, cathedral) with size, pre-delay, damping and a stereo width control,
    or any audio file of your own (see loadFile). The impulse response is built from decaying noise with early reflections, so it needs no files. */
class ConvolutionFx : public BuiltinFx
{
public:
    ConvolutionFx() : BuiltinFx ("Space Designer", juce::Colour (0xff5b9bd5))
    {
        room = add ("room", "Space (0 room, 1 studio, 2 hall, 3 plate, 4 cathedral)", 0, 4, 2);
        size = add ("size", "Size", 25, 200, 100, 100, "%");
        predelay = add ("predelay", "Pre-delay", 0, 200, 12, 0, "ms");
        damping = add ("damping", "Damping", 0, 100, 40, 0, "%");
        width = add ("width", "Width", 0, 100, 100, 0, "%");
        mix = add ("mix", "Mix", 0, 100, 30, 0, "%");
    }
    void prepareToPlay (double sr, int block) override
    {
        rate = sr; conv.prepare ({ sr, (juce::uint32) juce::jmax (16, block), 2 }); conv.reset(); lastKey = -1;
        setLatencySamples (0);
    }
    void render (juce::AudioBuffer<float>& buf) override
    {
        if (buf.getNumChannels() < 2) return;
        const int key = (int) std::lround (room->get()) * 1000000 + (int) size->get() * 1000 + (int) damping->get() * 10 + (int) (width->get() * 0.1f) + (int) predelay->get() * 100000000LL;
        if (key != lastKey && ! customLoaded) { lastKey = key; loadGenerated(); }
        juce::AudioBuffer<float> wetBuf; wetBuf.makeCopyOf (buf);
        juce::dsp::AudioBlock<float> blk (wetBuf); juce::dsp::ProcessContextReplacing<float> ctx (blk);
        conv.process (ctx);
        const float w = mix->get() * 0.01f;
        for (int c = 0; c < 2; ++c) { float* d = buf.getWritePointer (c); const float* e = wetBuf.getReadPointer (c); for (int i = 0; i < buf.getNumSamples(); ++i) d[i] = d[i] * (1.0f - w * 0.6f) + e[i] * w; }
    }
    /** Use an audio file as the impulse response instead of the generated space. */
    void loadFile (const juce::File& f)
    {
        customLoaded = true;
        conv.loadImpulseResponse (f, juce::dsp::Convolution::Stereo::yes, juce::dsp::Convolution::Trim::yes, 0, juce::dsp::Convolution::Normalise::yes);
    }
    /** The generated impulse response (also used by tests). */
    static juce::AudioBuffer<float> makeIr (int roomKind, float sizePct, float dampPct, float widthPct, float preMs, double sr)
    {
        static const float decay[5] = { 0.45f, 0.9f, 2.2f, 1.6f, 5.5f };             // seconds to -60 dB at 100 % size
        const float rt = decay[juce::jlimit (0, 4, roomKind)] * sizePct * 0.01f;
        const int pre = (int) (preMs * 0.001 * sr), len = pre + (int) (rt * sr) + 1;
        juce::AudioBuffer<float> ir (2, len); ir.clear();
        juce::Random rnd (1234 + roomKind);
        const float damp = juce::jlimit (0.0f, 0.98f, dampPct * 0.01f);
        float lpL = 0, lpR = 0;
        for (int i = pre; i < len; ++i)
        {
            const float t = (float) (i - pre) / (float) sr;
            const float env = std::pow (10.0f, -3.0f * t / rt);                       // -60 dB at the reverb time
            const float a = 1.0f - damp * juce::jmin (1.0f, t / rt * 3.0f) * 0.97f;  // the highs die faster than the lows
            const float nl = rnd.nextFloat() * 2.0f - 1.0f, nr = rnd.nextFloat() * 2.0f - 1.0f;
            lpL += a * (nl - lpL); lpR += a * (nr - lpR);
            const float common = 0.5f * (lpL + lpR);
            ir.setSample (0, i, env * (common + (lpL - common) * widthPct * 0.01f));
            ir.setSample (1, i, env * (common + (lpR - common) * widthPct * 0.01f));
        }
        // a few distinct early reflections make the space sound like a room before the diffuse tail
        static const float early[6] = { 0.011f, 0.017f, 0.023f, 0.031f, 0.043f, 0.057f };
        for (int k = 0; k < 6; ++k)
        {
            const int at = pre + (int) (early[k] * (0.5f + sizePct * 0.005f) * (float) sr);
            if (at < len) { ir.addSample (0, at, 0.7f / (1.0f + (float) k)); ir.addSample (1, juce::jmin (len - 1, at + 7 + k * 3), 0.7f / (1.0f + (float) k)); }
        }
        ir.setSample (0, 0, ir.getSample (0, 0)); 
        return ir;
    }
    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        well (g, area); gridLines (g, area.reduced (10.0f), 8, 4);
        auto r = area.reduced (14.0f); juce::Path p;
        const float rt = std::array<float, 5> { 0.45f, 0.9f, 2.2f, 1.6f, 5.5f }[(size_t) juce::jlimit (0, 4, (int) std::lround (room->get()))] * size->get() * 0.01f;
        for (int i = 0; i <= 160; ++i)
        {
            const float t = (float) i / 160.0f, y = std::pow (10.0f, -3.0f * t) * (0.7f + 0.3f * std::sin (t * 90.0f));
            const juce::Point<float> pt (r.getX() + r.getWidth() * t, r.getBottom() - r.getHeight() * juce::jlimit (0.0f, 1.0f, y));
            if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
        }
        glowPath (g, p);
        caption (g, area, customLoaded ? "IMPULSE RESPONSE FILE" : "REVERB TIME   " + juce::String (rt, 1) + " s");
    }
private:
    void loadGenerated()
    {
        auto ir = makeIr ((int) std::lround (room->get()), size->get(), damping->get(), width->get(), predelay->get(), rate);
        conv.loadImpulseResponse (std::move (ir), rate, juce::dsp::Convolution::Stereo::yes, juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::yes);
    }
    juce::AudioParameterFloat *room, *size, *predelay, *damping, *width, *mix;
    juce::dsp::Convolution conv;
    long long lastKey = -1; bool customLoaded = false;
};

// ---------------------------------------------------------------------------
/** Lowers the resolution of the sound: fewer bits make it grainy, a lower sample rate makes it aliased and lo-fi. */
class CrusherFx : public BuiltinFx
{
public:
    CrusherFx() : BuiltinFx ("Bitcrusher", juce::Colour (0xffd9534f))
    {
        bits = add ("bits", "Bit Depth", 1, 16, 8);
        down = add ("down", "Downsample", 1, 60, 1, 8);
        mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
        out = add ("out", "Output", -18, 6, 0, 0, "dB");
    }
    void prepareToPlay (double sr, int) override { rate = sr; hold = { 0.0f, 0.0f }; count = 0; }
    void render (juce::AudioBuffer<float>& buf) override
    {
        const float levels = std::pow (2.0f, std::round (juce::jlimit (1.0f, 16.0f, bits->get()))) - 1.0f, w = mix->get() * 0.01f, og = juce::Decibels::decibelsToGain (out->get());
        const int step = juce::jmax (1, (int) std::lround (down->get()));
        for (int i = 0; i < buf.getNumSamples(); ++i)
        {
            if (count == 0) for (int c = 0; c < juce::jmin (2, buf.getNumChannels()); ++c) hold[(size_t) c] = std::round ((buf.getSample (c, i) * 0.5f + 0.5f) * levels) / levels * 2.0f - 1.0f;
            count = (count + 1) % step;
            for (int c = 0; c < juce::jmin (2, buf.getNumChannels()); ++c) buf.setSample (c, i, (buf.getSample (c, i) * (1.0f - w) + hold[(size_t) c] * w) * og);
        }
    }
    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        well (g, area); gridLines (g, area.reduced (10.0f), 8, 4);
        auto r = area.reduced (14.0f); juce::Path p;
        const float levels = std::pow (2.0f, std::round (juce::jlimit (1.0f, 16.0f, bits->get()))) - 1.0f; const int step = juce::jmax (1, (int) std::lround (down->get()));
        float held = 0;
        for (int i = 0; i <= 200; ++i)
        {
            const float v = std::sin ((float) i * 0.08f);
            if (i % step == 0) held = std::round ((v * 0.5f + 0.5f) * levels) / levels * 2.0f - 1.0f;
            const juce::Point<float> pt (r.getX() + r.getWidth() * (float) i / 200.0f, r.getCentreY() - held * r.getHeight() * 0.45f);
            if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
        }
        glowPath (g, p);
        caption (g, area, juce::String ((int) bits->get()) + " BIT   /" + juce::String (step));
    }
private:
    juce::AudioParameterFloat *bits, *down, *mix, *out;
    std::array<float, 2> hold { 0.0f, 0.0f }; int count = 0;
};

// ---------------------------------------------------------------------------
/** A filter that moves by itself: with the sound's own loudness (an envelope follower, like a wah pedal) or with a slow oscillator. */
class AutoFilterFx : public BuiltinFx
{
public:
    AutoFilterFx() : BuiltinFx ("Auto-Filter", juce::Colour (0xff4fc3a1))
    {
        mode = add ("mode", "Mode (0 envelope, 1 LFO)", 0, 1, 0);
        freq = add ("freq", "Base Frequency", 40, 8000, 300, 500, "Hz");
        range = add ("range", "Range", 0, 6, 3, 3, "oct");
        sens = add ("sens", "Sensitivity", 0, 100, 60, 0, "%");
        rateP = add ("rate", "LFO Rate", 0.05f, 12, 1, 1, "Hz");
        res = add ("res", "Resonance", 0, 100, 40, 0, "%");
        mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
    }
    void prepareToPlay (double sr, int block) override { rate = sr; for (auto& f : flt) { f.prepare ({ sr, (juce::uint32) juce::jmax (16, block), 1 }); f.reset(); f.setType (juce::dsp::StateVariableTPTFilterType::lowpass); } env = 0; phase = 0; }
    void render (juce::AudioBuffer<float>& buf) override
    {
        const bool lfo = mode->get() > 0.5f; const float wet = mix->get() * 0.01f, q = 0.6f + res->get() * 0.01f * 9.0f, base = freq->get(), rg = range->get(), sn = sens->get() * 0.01f;
        const float atk = std::exp (-1.0f / (0.004f * (float) rate)), rel = std::exp (-1.0f / (0.12f * (float) rate)); const double inc = juce::MathConstants<double>::twoPi * rateP->get() / rate;
        for (int c = 0; c < juce::jmin (2, buf.getNumChannels()); ++c) flt[(size_t) c].setResonance (q);
        for (int i = 0; i < buf.getNumSamples(); ++i)
        {
            float lvl = 0; for (int c = 0; c < juce::jmin (2, buf.getNumChannels()); ++c) lvl = juce::jmax (lvl, std::abs (buf.getSample (c, i)));
            env = lvl > env ? atk * env + (1 - atk) * lvl : rel * env + (1 - rel) * lvl;
            const float m = lfo ? 0.5f + 0.5f * (float) std::sin (phase) : juce::jlimit (0.0f, 1.0f, env * 4.0f * sn + (sn > 0 ? 0 : 0));
            phase += inc; if (phase > juce::MathConstants<double>::twoPi) phase -= juce::MathConstants<double>::twoPi;
            const float fc = juce::jlimit (30.0f, (float) rate * 0.45f, base * std::pow (2.0f, rg * m));
            for (int c = 0; c < juce::jmin (2, buf.getNumChannels()); ++c)
            {
                flt[(size_t) c].setCutoffFrequency (fc);
                const float dry = buf.getSample (c, i);
                buf.setSample (c, i, dry + wet * (flt[(size_t) c].processSample (0, dry) - dry));
            }
        }
    }
    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        well (g, area); gridLines (g, area.reduced (10.0f), 8, 4);
        auto r = area.reduced (14.0f); juce::Path p;
        for (int i = 0; i <= 160; ++i)
        {
            const float t = (float) i / 160.0f, m = mode->get() > 0.5f ? 0.5f + 0.5f * std::sin (t * juce::MathConstants<float>::twoPi * 2.0f) : std::pow (std::sin (t * 6.0f) * 0.5f + 0.5f, 2.0f);
            const juce::Point<float> pt (r.getX() + r.getWidth() * t, r.getBottom() - r.getHeight() * (0.1f + 0.8f * m * range->get() / 6.0f));
            if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
        }
        glowPath (g, p);
        caption (g, area, mode->get() > 0.5f ? "LFO   " + juce::String (rateP->get(), 2) + " Hz" : "FOLLOWS LEVEL");
    }
private:
    juce::AudioParameterFloat *mode, *freq, *range, *sens, *rateP, *res, *mix;
    std::array<juce::dsp::StateVariableTPTFilter<float>, 2> flt; float env = 0; double phase = 0;
};

// ---------------------------------------------------------------------------
/** The app's own synthesizer: two oscillators (sine, saw, square, triangle) with a sub oscillator and noise, a resonant low-pass filter with its own envelope, an amplitude
    envelope, a low-frequency oscillator for pitch and filter, portamento, 16 voices and eight factory sounds. It is an instrument: put it on an instrument track. */
class SynthInstrument : public BuiltinFx
{
public:
    int skin() const override { return 2; }
    SynthInstrument() : BuiltinFx ("Overdub Synth", juce::Colour (0xffc77dff))
    {
        w1 = add ("w1", "Osc 1 Wave (0 sine, 1 saw, 2 square, 3 triangle)", 0, 3, 1);
        o1 = add ("o1", "Osc 1 Octave", -2, 2, 0);
        w2 = add ("w2", "Osc 2 Wave", 0, 3, 1);
        o2 = add ("o2", "Osc 2 Octave", -2, 2, 0);
        det = add ("det", "Osc 2 Detune", -50, 50, 7, 0, "ct");
        mixo = add ("mixo", "Osc 2 Level", 0, 100, 50, 0, "%");
        sub = add ("sub", "Sub", 0, 100, 0, 0, "%");
        noise = add ("noise", "Noise", 0, 100, 0, 0, "%");
        cut = add ("cut", "Cutoff", 20, 20000, 6000, 1000, "Hz");
        res = add ("res", "Resonance", 0, 100, 15, 0, "%");
        fenv = add ("fenv", "Filter Env", -100, 100, 30, 0, "%");
        aA = add ("aA", "Attack", 0.001f, 4, 0.01f, 0.2f, "s"); aD = add ("aD", "Decay", 0.001f, 4, 0.3f, 0.5f, "s");
        aS = add ("aS", "Sustain", 0, 100, 70, 0, "%"); aR = add ("aR", "Release", 0.005f, 8, 0.25f, 0.6f, "s");
        fA = add ("fA", "Filter Attack", 0.001f, 4, 0.01f, 0.2f, "s"); fD = add ("fD", "Filter Decay", 0.001f, 4, 0.4f, 0.5f, "s");
        fS = add ("fS", "Filter Sustain", 0, 100, 30, 0, "%"); fR = add ("fR", "Filter Release", 0.005f, 8, 0.3f, 0.6f, "s");
        lr = add ("lr", "LFO Rate", 0.05f, 20, 5, 4, "Hz"); lp = add ("lp", "LFO > Pitch", 0, 100, 0, 0, "ct"); lc = add ("lc", "LFO > Cutoff", 0, 100, 0, 0, "%");
        glide = add ("glide", "Glide", 0, 1000, 0, 100, "ms");
        vol = add ("vol", "Volume", -24, 6, -6, 0, "dB");
    }
    bool acceptsMidi() const override { return true; }
    double getTailLengthSeconds() const override { return aR->get(); }
    int getNumPrograms() override { return 8; }
    int getCurrentProgram() override { return prog; }
    const juce::String getProgramName (int i) override { return presetNames()[juce::jlimit (0, 7, i)]; }
    void setCurrentProgram (int i) override
    {
        prog = juce::jlimit (0, 7, i);
        struct P { const char* id; float v; };
        auto apply = [this] (std::initializer_list<P> l) { for (auto& p : l) for (auto* f : floats) if (f->paramID == p.id) set (f, p.v); };
        // every sound sets everything that matters, so switching between them is clean
        switch (prog)
        {
            case 0: apply ({ {"w1",1},{"o1",0},{"w2",1},{"o2",0},{"det",7},{"mixo",50},{"sub",0},{"noise",0},{"cut",6000},{"res",15},{"fenv",30},{"aA",0.01f},{"aD",0.3f},{"aS",70},{"aR",0.25f},{"fA",0.01f},{"fD",0.4f},{"fS",30},{"fR",0.3f},{"lp",0},{"lc",0},{"glide",0} }); break;     // Init
            case 1: apply ({ {"w1",1},{"o1",0},{"w2",3},{"o2",0},{"det",12},{"mixo",70},{"sub",0},{"noise",0},{"cut",1800},{"res",20},{"fenv",20},{"aA",0.9f},{"aD",1.2f},{"aS",80},{"aR",1.6f},{"fA",1.0f},{"fD",1.5f},{"fS",60},{"fR",1.5f},{"lr",0.3f},{"lp",0},{"lc",20},{"glide",0} }); break;   // Warm pad
            case 2: apply ({ {"w1",2},{"o1",0},{"w2",1},{"o2",1},{"det",4},{"mixo",30},{"sub",0},{"noise",0},{"cut",900},{"res",35},{"fenv",70},{"aA",0.002f},{"aD",0.25f},{"aS",0},{"aR",0.2f},{"fA",0.002f},{"fD",0.22f},{"fS",0},{"fR",0.2f},{"lp",0},{"lc",0},{"glide",0} }); break;           // Pluck
            case 3: apply ({ {"w1",1},{"o1",-1},{"w2",2},{"o2",-1},{"det",3},{"mixo",40},{"sub",60},{"noise",0},{"cut",700},{"res",30},{"fenv",50},{"aA",0.003f},{"aD",0.3f},{"aS",60},{"aR",0.12f},{"fA",0.003f},{"fD",0.25f},{"fS",20},{"fR",0.15f},{"lp",0},{"lc",0},{"glide",30} }); break;    // Bass
            case 4: apply ({ {"w1",1},{"o1",0},{"w2",1},{"o2",0},{"det",14},{"mixo",80},{"sub",0},{"noise",0},{"cut",3500},{"res",25},{"fenv",35},{"aA",0.01f},{"aD",0.2f},{"aS",85},{"aR",0.3f},{"fA",0.01f},{"fD",0.3f},{"fS",50},{"fR",0.3f},{"lr",5.5f},{"lp",12},{"lc",0},{"glide",60} }); break;   // Lead
            case 5: apply ({ {"w1",1},{"o1",0},{"w2",1},{"o2",0},{"det",9},{"mixo",90},{"sub",0},{"noise",0},{"cut",1200},{"res",12},{"fenv",55},{"aA",0.08f},{"aD",0.4f},{"aS",75},{"aR",0.3f},{"fA",0.12f},{"fD",0.5f},{"fS",55},{"fR",0.3f},{"lp",0},{"lc",0},{"glide",0} }); break;         // Brass
            case 6: apply ({ {"w1",1},{"o1",0},{"w2",1},{"o2",0},{"det",18},{"mixo",100},{"sub",0},{"noise",2},{"cut",2800},{"res",10},{"fenv",15},{"aA",0.5f},{"aD",0.6f},{"aS",85},{"aR",0.9f},{"fA",0.5f},{"fD",0.6f},{"fS",70},{"fR",0.9f},{"lr",4.5f},{"lp",6},{"lc",0},{"glide",0} }); break;     // Strings
            default: apply ({ {"w1",0},{"o1",1},{"w2",0},{"o2",2},{"det",3},{"mixo",35},{"sub",0},{"noise",0},{"cut",9000},{"res",5},{"fenv",0},{"aA",0.001f},{"aD",2.5f},{"aS",0},{"aR",1.8f},{"fA",0.001f},{"fD",1.0f},{"fS",100},{"fR",1.0f},{"lr",6},{"lp",4},{"lc",0},{"glide",0} }); break;    // Bell
        }
    }
    void prepareToPlay (double sr, int block) override
    {
        rate = sr;
        for (auto& v : voices) { v.active = false; v.flt.prepare ({ sr, (juce::uint32) juce::jmax (16, block), 1 }); v.flt.setType (juce::dsp::StateVariableTPTFilterType::lowpass); }
        lfoPhase = 0; counter = 0;
    }
    void renderMidi (juce::AudioBuffer<float>& buf, juce::MidiBuffer& midi) override
    {
        buf.clear();
        const int n = buf.getNumSamples(); int done = 0;
        auto renderTo = [&] (int upTo) { if (upTo > done) { renderVoices (buf, done, upTo - done); done = upTo; } };
        for (auto meta : midi)
        {
            renderTo (meta.samplePosition);
            const auto m = meta.getMessage();
            if (m.isNoteOn()) noteOn (m.getNoteNumber(), m.getFloatVelocity());
            else if (m.isNoteOff()) noteOff (m.getNoteNumber());
            else if (m.isAllNotesOff() || m.isAllSoundOff()) for (auto& v : voices) if (v.active) { v.ampEnv.noteOff(); v.fltEnv.noteOff(); }
        }
        renderTo (n);
        buf.applyGain (juce::Decibels::decibelsToGain (vol->get()));
    }
    void render (juce::AudioBuffer<float>& buf) override { buf.clear(); }
    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        well (g, area); gridLines (g, area.reduced (10.0f), 8, 4);
        auto r = area.reduced (14.0f); juce::Path p;                    // the amplitude envelope
        const float a = aA->get(), d = aD->get(), s = aS->get() * 0.01f, rl = aR->get(), tot = a + d + 0.4f + rl;
        auto X = [&] (float t) { return r.getX() + r.getWidth() * t / tot; }; auto Y = [&] (float v) { return r.getBottom() - r.getHeight() * 0.85f * v; };
        p.startNewSubPath (X (0), Y (0)); p.lineTo (X (a), Y (1)); p.lineTo (X (a + d), Y (s)); p.lineTo (X (a + d + 0.4f), Y (s)); p.lineTo (X (tot), Y (0));
        glowPath (g, p);
        caption (g, area, getProgramName (prog).toUpperCase() + "   cutoff " + juce::String ((int) cut->get()) + " Hz");
    }

private:
    static juce::StringArray presetNames() { return { "Init", "Warm Pad", "Pluck", "Bass", "Lead", "Brass", "Strings", "Bell" }; }
    struct Voice
    {
        bool active = false; int note = 0; float vel = 0; double ph1 = 0, ph2 = 0, phSub = 0, freq = 440, target = 440; juce::uint64 age = 0;
        juce::ADSR ampEnv, fltEnv; juce::dsp::StateVariableTPTFilter<float> flt; float tri1 = 0, tri2 = 0;
    };
    static float blep (double t, double dt) { if (t < dt) { t /= dt; return (float) (t + t - t * t - 1.0); } if (t > 1.0 - dt) { t = (t - 1.0) / dt; return (float) (t * t + t + t + 1.0); } return 0.0f; }
    float osc (int wave, double& ph, double dt, float& tri) const
    {
        float v = 0;
        switch (wave)
        {
            case 0: v = (float) std::sin (juce::MathConstants<double>::twoPi * ph); break;
            case 1: v = (float) (2.0 * ph - 1.0) - blep (ph, dt); break;
            case 2: v = (ph < 0.5 ? 1.0f : -1.0f) + blep (ph, dt) - blep (std::fmod (ph + 0.5, 1.0), dt); break;
            default: { const float sq = (ph < 0.5 ? 1.0f : -1.0f) + blep (ph, dt) - blep (std::fmod (ph + 0.5, 1.0), dt); tri += (float) (4.0 * dt) * sq; tri = juce::jlimit (-1.0f, 1.0f, tri * 0.999f); v = tri; } break;
        }
        ph += dt; if (ph >= 1.0) ph -= 1.0;
        return v;
    }
    void noteOn (int note, float vel)
    {
        Voice* v = nullptr;
        for (auto& x : voices) if (! x.active) { v = &x; break; }
        if (v == nullptr) { juce::uint64 oldest = ~0ull; for (auto& x : voices) if (x.age < oldest) { oldest = x.age; v = &x; } }
        const double f = 440.0 * std::pow (2.0, (note - 69) / 12.0);
        const bool legato = glide->get() > 1.0f && lastFreq > 0;
        v->active = true; v->note = note; v->vel = vel; v->target = f; v->freq = legato ? lastFreq : f; v->age = ++counter;
        v->ph1 = v->ph2 = v->phSub = 0.0; v->tri1 = v->tri2 = 0.0f; v->flt.reset();
        v->ampEnv.setSampleRate (rate); v->fltEnv.setSampleRate (rate);
        v->ampEnv.setParameters ({ aA->get(), aD->get(), aS->get() * 0.01f, aR->get() }); v->fltEnv.setParameters ({ fA->get(), fD->get(), fS->get() * 0.01f, fR->get() });
        v->ampEnv.noteOn(); v->fltEnv.noteOn();
        lastFreq = f;
    }
    void noteOff (int note) { for (auto& v : voices) if (v.active && v.note == note) { v.ampEnv.noteOff(); v.fltEnv.noteOff(); } }
    void renderVoices (juce::AudioBuffer<float>& buf, int start, int count)
    {
        const int wv1 = (int) std::lround (w1->get()), wv2 = (int) std::lround (w2->get());
        const double m1 = std::pow (2.0, std::lround (o1->get())), m2 = std::pow (2.0, std::lround (o2->get()) + det->get() / 1200.0);
        const float l2 = mixo->get() * 0.01f, sb = sub->get() * 0.01f, nz = noise->get() * 0.01f, q = 0.5f + res->get() * 0.01f * 9.0f, fe = fenv->get() * 0.01f;
        const float lfoP = lp->get() / 1200.0f, lfoC = lc->get() * 0.01f; const double lfoInc = lr->get() / rate;
        const double gl = glide->get() > 1.0f ? 1.0 - std::exp (-1.0 / (glide->get() * 0.001 * rate)) : 1.0;
        for (int i = 0; i < count; ++i)
        {
            const float lfo = (float) std::sin (juce::MathConstants<double>::twoPi * lfoPhase); lfoPhase += lfoInc; if (lfoPhase >= 1.0) lfoPhase -= 1.0;
            float mix = 0;
            for (auto& v : voices)
            {
                if (! v.active) continue;
                v.freq += (v.target - v.freq) * gl;
                const double fp = v.freq * std::pow (2.0, (double) (lfoP * lfo));
                const double d1 = juce::jmin (0.45, fp * m1 / rate), d2 = juce::jmin (0.45, fp * m2 / rate);
                float s = osc (wv1, v.ph1, d1, v.tri1) + l2 * osc (wv2, v.ph2, d2, v.tri2);
                s *= 1.0f / (1.0f + l2);
                if (sb > 0) { v.phSub += d1 * 0.5; if (v.phSub >= 1.0) v.phSub -= 1.0; s += sb * (float) std::sin (juce::MathConstants<double>::twoPi * v.phSub); }
                if (nz > 0) s += nz * (rnd.nextFloat() * 2.0f - 1.0f);
                const float fenvV = v.fltEnv.getNextSample();
                const float cutHz = juce::jlimit (20.0f, (float) rate * 0.45f, cut->get() * std::pow (2.0f, fe * 5.0f * fenvV + lfoC * 2.0f * lfo));
                v.flt.setCutoffFrequency (cutHz); v.flt.setResonance (q);
                s = v.flt.processSample (0, s);
                const float amp = v.ampEnv.getNextSample();
                s *= amp * (0.25f + 0.75f * v.vel) * 0.5f;
                mix += s;
                if (! v.ampEnv.isActive()) v.active = false;
            }
            for (int c = 0; c < buf.getNumChannels(); ++c) buf.addSample (c, start + i, mix);
        }
    }
    juce::AudioParameterFloat *w1, *o1, *w2, *o2, *det, *mixo, *sub, *noise, *cut, *res, *fenv, *aA, *aD, *aS, *aR, *fA, *fD, *fS, *fR, *lr, *lp, *lc, *glide, *vol;
    std::array<Voice, 16> voices; juce::Random rnd; double lfoPhase = 0, lastFreq = 0; juce::uint64 counter = 0; int prog = 0;
};

// ---------------------------------------------------------------------------
/** A spectrum analyzer: the sound passes through unchanged while its spectrum is drawn live, in 64 bands from 20 Hz to 20 kHz with a slowly falling peak line. */
class SpectrumFx : public BuiltinFx
{
public:
    SpectrumFx() : BuiltinFx ("Spectrum Analyzer", juce::Colour (0xff4fd1c5))
    {
        floor = add ("floor", "Range", 40, 120, 90, 80, "dB");
        speed = add ("speed", "Fall Speed", 5, 100, 40, 0, "%");
        tilt = add ("tilt", "Slope Compensation (dB/oct)", 0, 6, 3);
        for (auto& b : bands) b.store (-120.0f, std::memory_order_relaxed);
        for (auto& b : peaks) b.store (-120.0f, std::memory_order_relaxed);
    }
    void prepareToPlay (double sr, int) override { rate = sr; fill = 0; frame.fill (0.0f); }
    void render (juce::AudioBuffer<float>& buf) override
    {
        const int n = buf.getNumSamples(), chs = juce::jmin (2, buf.getNumChannels());
        for (int i = 0; i < n; ++i)
        {
            float m = 0; for (int c = 0; c < chs; ++c) m += buf.getSample (c, i); frame[(size_t) fill++] = m / (float) juce::jmax (1, chs);
            if (fill == N) { analyse(); std::copy (frame.begin() + N / 2, frame.end(), frame.begin()); fill = N / 2; }
        }
    }
    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        well (g, area); auto r = area.reduced (12.0f, 14.0f); const float fl = floor->get();
        g.setColour (juce::Colours::white.withAlpha (0.05f)); for (int d = 1; d < 6; ++d) g.fillRect (r.getX(), r.getY() + r.getHeight() * (float) d / 6.0f, r.getWidth(), 1.0f);
        const float bw = r.getWidth() / (float) nb;
        for (int i = 0; i < nb; ++i)
        {
            const float v = juce::jlimit (0.0f, 1.0f, (bands[(size_t) i].load() + fl) / fl), p = juce::jlimit (0.0f, 1.0f, (peaks[(size_t) i].load() + fl) / fl);
            g.setColour (accent.withAlpha (0.8f)); g.fillRect (r.getX() + (float) i * bw + 0.5f, r.getBottom() - v * r.getHeight(), bw - 1.0f, v * r.getHeight());
            g.setColour (juce::Colours::white.withAlpha (0.7f)); g.fillRect (r.getX() + (float) i * bw + 0.5f, r.getBottom() - p * r.getHeight() - 1.0f, bw - 1.0f, 1.5f);
        }
        g.setColour (juce::Colour (0xff8d919c)); g.setFont (Theme::font (9.5f));
        for (double hz : { 100.0, 1000.0, 10000.0 }) { const float x = r.getX() + r.getWidth() * (float) (std::log (hz / 20.0) / std::log (1000.0)); g.drawText (hz >= 1000 ? juce::String ((int) (hz / 1000)) + "k" : juce::String ((int) hz), (int) x - 14, (int) r.getBottom() - 12, 28, 12, juce::Justification::centred); }
        caption (g, area, "SPECTRUM");
    }
    /** The level of the band that holds a frequency (for tests). */
    float bandLevelAt (double hz) const { const int i = juce::jlimit (0, nb - 1, (int) (nb * std::log (hz / 20.0) / std::log (1000.0))); return bands[(size_t) i].load(); }
private:
    static constexpr int N = 2048, nb = 64;
    void analyse()
    {
        std::array<float, N * 2> d {}; for (int i = 0; i < N; ++i) d[(size_t) i] = frame[(size_t) i] * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) N));
        fft.performRealOnlyForwardTransform (d.data(), true);
        const float fall = speed->get() * 0.01f * 3.0f, tl = tilt->get();
        for (int b = 0; b < nb; ++b)
        {
            const double f0 = 20.0 * std::pow (1000.0, (double) b / nb), f1 = 20.0 * std::pow (1000.0, (double) (b + 1) / nb);
            const int k0 = juce::jmax (1, (int) (f0 / rate * N)), k1 = juce::jmin (N / 2 - 1, juce::jmax (k0, (int) (f1 / rate * N)));
            float m = 0; for (int k = k0; k <= k1; ++k) m = juce::jmax (m, std::hypot (d[(size_t) k * 2], d[(size_t) k * 2 + 1]));
            float db = juce::Decibels::gainToDecibels (m * 4.0f / (float) N, -120.0f) + tl * (float) std::log2 (std::sqrt (f0 * f1) / 1000.0);
            const float old = bands[(size_t) b].load(); const float nv = db > old ? db : old - fall;
            bands[(size_t) b].store (nv, std::memory_order_relaxed);
            const float po = peaks[(size_t) b].load(); peaks[(size_t) b].store (nv > po ? nv : po - 0.35f, std::memory_order_relaxed);
        }
    }
    juce::AudioParameterFloat *floor, *speed, *tilt;
    juce::dsp::FFT fft { 11 }; std::array<float, N> frame {}; int fill = 0;
    std::array<std::atomic<float>, nb> bands, peaks;
};

// ---------------------------------------------------------------------------
/** A loudness meter (ITU BS.1770 / EBU R128): momentary, short-term and the highest peak, with a marker at the loudness you are aiming for. The sound is not changed. */
class LoudnessFx : public BuiltinFx
{
public:
    LoudnessFx() : BuiltinFx ("Loudness Meter", juce::Colour (0xffffb454)) { target = add ("target", "Target", -30, -6, -14, -14, "LUFS"); meter.setLive (true); }
    void prepareToPlay (double sr, int) override { rate = sr; meter.prepare (sr); peak = 0.0f; }
    void render (juce::AudioBuffer<float>& buf) override
    {
        const float* ch[2] = { buf.getReadPointer (0), buf.getReadPointer (buf.getNumChannels() > 1 ? 1 : 0) };
        meter.process (ch, 2, buf.getNumSamples());
        mom.store ((float) meter.momentary()); st.store ((float) meter.shortTerm());
        peak = juce::jmax (peak.load(), buf.getMagnitude (0, buf.getNumSamples()));
    }
    float momentary() const { return mom.load(); }
    float shortTerm() const { return st.load(); }
    float peakDb() const { return juce::Decibels::gainToDecibels (peak.load(), -120.0f); }
    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        well (g, area); auto r = area.reduced (16.0f, 14.0f);
        auto bar = [&] (juce::Rectangle<float> b, float lufs, const juce::String& label)
        {
            g.setColour (juce::Colours::white.withAlpha (0.07f)); g.fillRoundedRectangle (b, 3.0f);
            const float f = juce::jlimit (0.0f, 1.0f, (lufs + 60.0f) / 54.0f);
            const bool over = lufs > target->get() + 1.0f;
            g.setColour (over ? juce::Colour (0xffff6b5a) : accent); g.fillRoundedRectangle (b.withWidth (juce::jmax (2.0f, b.getWidth() * f)), 3.0f);
            const float tx = b.getX() + b.getWidth() * (target->get() + 60.0f) / 54.0f; g.setColour (juce::Colours::white); g.fillRect (tx - 0.75f, b.getY() - 3.0f, 1.5f, b.getHeight() + 6.0f);
            g.setColour (Theme::text); g.setFont (Theme::font (13.0f, true)); g.drawText (label + "  " + (lufs > -100.0f ? juce::String (lufs, 1) : juce::String ("--")) + " LUFS", b.withY (b.getBottom() + 3.0f).withHeight (18.0f), juce::Justification::centredLeft);
        };
        bar (juce::Rectangle<float> (r.getX(), r.getY(), r.getWidth(), 16.0f), momentary(), "Momentary");
        bar (juce::Rectangle<float> (r.getX(), r.getY() + 52.0f, r.getWidth(), 16.0f), shortTerm(), "Short-term");
        g.setColour (Theme::dim); g.setFont (Theme::font (12.0f)); g.drawText ("Peak  " + juce::String (peakDb(), 1) + " dB", r.withTop (r.getY() + 108.0f), juce::Justification::topLeft);
    }
private:
    juce::AudioParameterFloat* target; LoudnessMeter meter; std::atomic<float> mom { -200.0f }, st { -200.0f }, peak { 0.0f };
};

#include "StockCore.h"
#include "StockFx.h"

namespace Builtin
{
    inline juce::StringArray names() { juce::StringArray a { "EQ", "Compressor", "Linear Phase EQ", "Gain", "Space Designer", "Loudness Meter" }; a.addArray (Stock::names()); return a; }

    /** Names an older project may hold, mapped to Logic's. */
    inline juce::String canonical (const juce::String& n)
    {
        if (n == "Channel EQ") return "EQ";
        if (n == "De-esser") return "DeEsser";
        if (n == "Multiband Compressor") return "Multipressor";
        if (n == "Auto-Filter" || n == "Filter") return "AutoFilter";
        if (n == "Reverb") return "ChromaVerb";
        if (n == "Convolution Reverb") return "Space Designer";
        if (n == "Delay") return "Echo";
        if (n == "Stereo Imager") return "Directional Mixer";
        if (n == "Transient Shaper") return "Enveloper";
        if (n == "Tape Saturation") return "Distortion";
        return n;
    }

    inline std::unique_ptr<juce::AudioProcessor> create (const juce::String& requested)
    {
        const auto name = canonical (requested);
        if (auto s = Stock::create (name)) return s;
        if (name == "EQ") return std::make_unique<EqFx>();
        if (name == "Compressor") return std::make_unique<CompressorFx>();
        if (name == "Linear Phase EQ") return std::make_unique<LinearPhaseEqFx>();
        if (name == "Gain") return std::make_unique<GainFx>();
        if (name == "Dynamic EQ") return std::make_unique<DynamicEqFx>();
        if (name == "Space Designer") return std::make_unique<ConvolutionFx>();
        if (name == "Loudness Meter") return std::make_unique<LoudnessFx>();
        if (name == "Spectrum Analyzer") return std::make_unique<SpectrumFx>();           // no longer in the menu (Logic has none by that name); old projects still load it
        if (name == "Overdub Synth") return std::make_unique<SynthInstrument>();
        if (name == "Sampler") return std::make_unique<SamplerInstrument>();
        return nullptr;
    }
    inline const char* const prefix = "builtin:";
}

// ---------------------------------------------------------------------------
/** One labelled knob (or a switch, for on/off parameters) bound to a parameter. */
class FxKnob : public juce::Component
{
public:
    FxKnob (juce::AudioParameterFloat& p, juce::Colour accent, bool chromaSkin = false, bool alchemy = false, bool asFader = false) : chroma (chromaSkin), dark (alchemy), fader (asFader), param (p), isSwitch (p.range.end - p.range.start <= 1.0f && p.range.start == 0.0f && p.getLabel().isEmpty() && p.range.end == 1.0f && p.paramID != "size" && p.paramID != "damping" && p.paramID != "width"),
                                                                 attachment (p, slider)
    {
        slider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
        slider.getProperties().set (chroma ? "chromaKnob" : "logicFxKnob", true); if (dark) slider.getProperties().set ("alchemy", true);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        slider.setColour (juce::Slider::thumbColourId, accent);
        slider.setDoubleClickReturnValue (true, p.range.convertFrom0to1 (static_cast<juce::AudioProcessorParameter&> (p).getDefaultValue()));
        slider.setMouseDragSensitivity (180);
        slider.setWantsKeyboardFocus (false);
        slider.onValueChange = [this] { repaint(); };
        if (isSwitch || fader) { slider.setVisible (false); }
        addAndMakeVisible (slider);
        col = accent;
    }
    void resized() override { slider.setBounds (chroma ? getLocalBounds().withTrimmedTop (46).reduced (6, 0) : getLocalBounds().withTrimmedTop (16).withTrimmedBottom (18).reduced (6, 0)); }
    void paint (juce::Graphics& g) override
    {
        if (chroma) { g.setColour (dark ? juce::Colour (0xffd5dae3) : juce::Colour (0xff3a3a3c)); g.setFont (Theme::font (dark ? 13.0f : 16.0f)); g.drawText (param.getName (30), 0, 0, getWidth(), 20, juce::Justification::centred); }
        else { g.setColour (juce::Colour (0xff5b5d62)); g.setFont (Theme::font (13.0f, true)); g.drawText (param.getName (30).toUpperCase(), 0, 0, getWidth(), 16, juce::Justification::centred); }
        if (fader)
        {
            auto tr = faderTrack(); const float n = param.convertTo0to1 (param.get());
            const float x = tr.getCentreX(), yTop = tr.getY(), yBot = tr.getBottom(), yv = yBot - n * (yBot - yTop);
            g.setColour (juce::Colour (0xff9a9a9c)); g.fillRect (x - 1.0f, yTop, 2.0f, yBot - yTop); g.setColour (col); g.fillRect (x - 2.0f, yv, 4.0f, yBot - yv);
            auto cap = juce::Rectangle<float> (30.0f, 13.0f).withCentre ({ x, yv });
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xfffbfbfb), 0, cap.getY(), juce::Colour (0xffd2d2d4), 0, cap.getBottom(), false)); g.fillRoundedRectangle (cap, 2.0f); g.setColour (juce::Colour (0xff8a8a8e)); g.drawRoundedRectangle (cap, 2.0f, 1.0f); g.setColour (col); g.fillRect (cap.getX() + 3.0f, cap.getCentreY() - 0.75f, cap.getWidth() - 6.0f, 1.5f);
            return;
        }
        if (isSwitch)
        {
            const bool on = param.get() > 0.5f;
            auto r = getLocalBounds().toFloat().withSizeKeepingCentre (46.0f, 24.0f);
            g.setColour (on ? juce::Colour (0xff3d73cf) : juce::Colour (0xffb9bbc0)); g.fillRoundedRectangle (r, 12.0f);
            g.setColour (juce::Colours::black.withAlpha (0.35f)); g.drawRoundedRectangle (r, 12.0f, 1.0f);
            auto knob = juce::Rectangle<float> (20.0f, 20.0f).withCentre ({ on ? r.getRight() - 12.0f : r.getX() + 12.0f, r.getCentreY() });
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xfff0f1f4), 0, knob.getY(), juce::Colour (0xff9da0a9), 0, knob.getBottom(), false));
            g.fillEllipse (knob);
            g.setColour (juce::Colour (0xff4a4c50)); g.setFont (Theme::font (12.0f, true));
            g.drawText (on ? "On" : "Off", 0, getHeight() - 17, getWidth(), 14, juce::Justification::centred);
            return;
        }
        const float v = param.get();
        juce::String t = std::abs (v) >= 1000.0f ? juce::String (v / 1000.0f, 2) + " k" : juce::String (v, std::abs (v) >= 100.0f ? 0 : (param.range.end - param.range.start <= 2.0f ? 2 : 1));
        if (chroma) { g.setColour (dark ? juce::Colour (0xff4aa3df) : juce::Colour (0xffe8694a)); g.setFont (Theme::font (dark ? 13.0f : 18.0f)); g.drawText (t + (param.getLabel().isNotEmpty() ? " " + param.getLabel() : juce::String()), 0, 20, getWidth(), 24, juce::Justification::centred); return; }
        g.setColour (juce::Colour (0xff3d3f43)); g.setFont (Theme::font (12.0f, true));
        g.drawText (t + (param.getLabel().isNotEmpty() ? " " + param.getLabel() : juce::String()), 0, getHeight() - 17, getWidth(), 14, juce::Justification::centred);
    }
    juce::Rectangle<float> faderTrack() const { return juce::Rectangle<float> (0.0f, 54.0f, (float) getWidth(), (float) getHeight() - 60.0f); }
    void setFromY (float y) { auto tr = faderTrack(); BuiltinFx::set (&param, param.convertFrom0to1 (juce::jlimit (0.0f, 1.0f, (tr.getBottom() - y) / tr.getHeight()))); repaint(); }
    void mouseDown (const juce::MouseEvent& e) override { if (fader) { setFromY (e.position.y); return; } if (isSwitch) { BuiltinFx::set (&param, param.get() > 0.5f ? 0.0f : 1.0f); repaint(); } }
    void mouseDrag (const juce::MouseEvent& e) override { if (fader) setFromY (e.position.y); }
    void mouseDoubleClick (const juce::MouseEvent&) override { if (fader) { BuiltinFx::set (&param, param.convertFrom0to1 (static_cast<juce::AudioProcessorParameter&> (param).getDefaultValue())); repaint(); } }

private:
    bool chroma = false, dark = false, fader = false;
    juce::AudioParameterFloat& param;
    bool isSwitch;
    juce::Slider slider;
    juce::SliderParameterAttachment attachment;
    juce::Colour col;
};


// ---------------------------------------------------------------------------
/** One widget of a Logic-style window: knob, slider, switch, menu, segmented buttons, meters, or the effect's own display. */
class LogicControl : public juce::Component
{
public:
    static inline const juce::Colour mint = LPal::mint, mintDim = LPal::mintDim, label = LPal::label, dimText = LPal::dimText, darkFill = LPal::darkFill, btn = LPal::btn;
    LogicControl (BuiltinFx& f, LItem it) : fx (f), item (std::move (it)) { setOpaque (false); }
    LItem item;

    float norm() const { return item.p != nullptr ? item.p->convertTo0to1 (item.p->get()) : 0.0f; }
    void setNorm (float n) { if (item.p != nullptr) item.p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, n)); repaint(); }
    juce::String number() const
    {
        if (item.p == nullptr) return {};
        const float v = item.p->get();
        if (item.kind == LItem::Menu || item.kind == LItem::Segment) return item.opts[juce::jlimit (0, item.opts.size() - 1, (int) std::round (v))];
        if (item.kind == LItem::Toggle) return v > 0.5f ? "ON" : "OFF";
        return juce::String (v, item.dec);
    }
    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        switch (item.kind)
        {
            case LItem::Panel: g.setColour (item.colour); g.fillRect (b); break;
            case LItem::Rule: g.setColour (juce::Colour (0x22000000)); g.fillRect (b); break;
            case LItem::Text: g.setColour (item.big ? mint.withAlpha (0.8f) : label); g.setFont (Theme::font (item.big ? 15.0f : 11.0f)); g.drawText (item.text, b.toNearestInt(), juce::Justification::centred); break;
            case LItem::Display: fx.paintDisplay (g, b); break;
            case LItem::Meters: fx.paintMeters (g, b); break;
            case LItem::Knob: paintKnob (g, b); break;
            case LItem::HSlider: paintHSlider (g, b); break;
            case LItem::VSlider: paintVSlider (g, b); break;
            case LItem::Toggle:
            {
                g.setColour (label); g.setFont (Theme::font (11.0f)); g.drawText (item.label, b.removeFromTop (14.0f).toNearestInt(), juce::Justification::centred);
                auto bx = juce::Rectangle<float> (34.0f, 20.0f).withCentre ({ b.getCentreX(), b.getY() + 14.0f }); g.setColour (darkFill); g.fillRoundedRectangle (bx, 3.0f);
                g.setColour (item.p != nullptr && item.p->get() > 0.5f ? mint : mintDim); g.setFont (Theme::font (12.0f)); g.drawText (number(), bx.toNearestInt(), juce::Justification::centred); break;
            }
            case LItem::Menu:
            {
                g.setColour (label); g.setFont (Theme::font (11.0f)); g.drawText (item.label, b.removeFromTop (14.0f).toNearestInt(), juce::Justification::centred);
                g.setColour (mint); g.setFont (Theme::font (14.0f)); const auto t = number(); const float tw = LPal::textW (g.getCurrentFont(), t); const float x0 = b.getCentreX() - (tw + 14.0f) * 0.5f, cy = b.getCentreY() + 1.0f;
                g.drawText (t, (int) x0, (int) b.getY(), (int) tw + 2, (int) b.getHeight(), juce::Justification::centredLeft);
                juce::Path ch; const float ax = x0 + tw + 9.0f; ch.startNewSubPath (ax - 3.0f, cy - 2.0f); ch.lineTo (ax, cy - 5.0f); ch.lineTo (ax + 3.0f, cy - 2.0f); ch.startNewSubPath (ax - 3.0f, cy + 2.0f); ch.lineTo (ax, cy + 5.0f); ch.lineTo (ax + 3.0f, cy + 2.0f); g.strokePath (ch, juce::PathStrokeType (1.2f)); break;
            }
            case LItem::Segment:
            {
                const int n = item.opts.size(); const float w = b.getWidth() / (float) juce::jmax (1, n);
                for (int i = 0; i < n; ++i)
                {
                    auto r = juce::Rectangle<float> (b.getX() + w * (float) i, b.getY(), w - 1.0f, b.getHeight()); const bool on = i == (int) std::round (item.p->get());
                    g.setColour (on ? darkFill : btn); g.fillRect (r); g.setColour (on ? mint : label); g.setFont (Theme::font (12.5f)); g.drawText (item.opts[i], r.toNearestInt(), juce::Justification::centred);
                }
                break;
            }
        }
    }
    void paintKnob (juce::Graphics& g, juce::Rectangle<float> b)
    {
        const float cx = b.getCentreX(), cy = 64.0f, R = 25.0f;
        g.setColour (label); g.setFont (Theme::font (11.0f)); g.drawText (item.label, 0, 0, getWidth(), 14, juce::Justification::centred);
        // value: the number in mint, the unit a little smaller beside it
        const auto unit = item.p != nullptr ? item.p->getLabel() : juce::String(); const auto num = number();
        juce::Font nf = Theme::font (14.0f), uf = Theme::font (11.0f); const float nw = LPal::textW (nf, num), uw = unit.isEmpty() ? 0.0f : LPal::textW (uf, " " + unit); const float x0 = cx - (nw + uw) * 0.5f;
        g.setColour (mint); g.setFont (nf); g.drawText (num, (int) x0, 14, (int) nw + 2, 18, juce::Justification::centredLeft);
        if (uw > 0.0f) { g.setFont (uf); g.drawText (" " + unit, (int) (x0 + nw), 15, (int) uw + 4, 18, juce::Justification::centredLeft); }
        // the knob
        auto kr = juce::Rectangle<float> (2 * R, 2 * R).withCentre ({ cx, cy });
        g.setColour (juce::Colour (0xff10151d)); g.fillEllipse (kr.expanded (1.5f));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3d485a), cx, kr.getY(), juce::Colour (0xff2f3a4b), cx, kr.getBottom(), false)); g.fillEllipse (kr);
        const float a0 = -2.356f, a1 = 2.356f, n = norm(), an = a0 + n * (a1 - a0);
        juce::Path arc; if (item.bipolar) arc.addCentredArc (cx, cy, R + 1.0f, R + 1.0f, 0.0f, 0.0f, an, true); else arc.addCentredArc (cx, cy, R + 1.0f, R + 1.0f, 0.0f, a0, an, true);
        g.setColour (mint); g.strokePath (arc, juce::PathStrokeType (3.2f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
        g.setColour (mint); g.drawLine (cx + 6.0f * std::sin (an), cy - 6.0f * std::cos (an), cx + (R - 3.0f) * std::sin (an), cy - (R - 3.0f) * std::cos (an), 1.6f);
        g.setColour (dimText); g.setFont (Theme::font (9.5f));
        g.drawText (item.lo, (int) (cx - R - 8), (int) (cy + 34), 40, 12, juce::Justification::centredLeft); g.drawText (item.hi, (int) (cx + R - 32), (int) (cy + 34), 40, 12, juce::Justification::centredRight);
    }
    void paintHSlider (juce::Graphics& g, juce::Rectangle<float> b)
    {
        g.setColour (label); g.setFont (Theme::font (11.5f)); g.drawText (item.label, b.toNearestInt().withHeight (16), juce::Justification::centredLeft);
        const auto unit = item.p != nullptr ? item.p->getLabel() : juce::String(); g.setColour (mint); g.setFont (Theme::font (13.0f)); g.drawText (number() + (unit.isEmpty() ? "" : " " + unit), b.toNearestInt().withHeight (16), juce::Justification::centredRight);
        auto tr = juce::Rectangle<float> (b.getX() + 2.0f, b.getBottom() - 10.0f, b.getWidth() - 4.0f, 2.0f); g.setColour (juce::Colour (0xff0e131b)); g.fillRect (tr); g.setColour (mint); g.fillRect (tr.withWidth (tr.getWidth() * norm()));
        g.setColour (juce::Colour (0xff6e7b8e)); g.fillRect (tr.getX() + tr.getWidth() * norm() - 3.0f, tr.getCentreY() - 7.0f, 6.0f, 14.0f); g.setColour (mint); g.fillRect (tr.getX() + tr.getWidth() * norm() - 0.5f, tr.getCentreY() - 6.0f, 1.0f, 12.0f);
    }
    void paintVSlider (juce::Graphics& g, juce::Rectangle<float> b)
    {
        g.setColour (label); g.setFont (Theme::font (11.0f)); g.drawText (item.label, b.toNearestInt().withHeight (14), juce::Justification::centred);
        const auto unit = item.p != nullptr ? item.p->getLabel() : juce::String(); g.setColour (mint); g.setFont (Theme::font (12.5f)); g.drawText (number() + (unit.isEmpty() ? "" : " " + unit), b.toNearestInt().withTop (14).withHeight (16), juce::Justification::centred);
        auto tr = juce::Rectangle<float> (b.getCentreX() - 1.0f, b.getY() + 36.0f, 2.0f, b.getHeight() - 40.0f); g.setColour (juce::Colour (0xff0e131b)); g.fillRect (tr);
        const float y = tr.getBottom() - tr.getHeight() * norm(); g.setColour (mint); g.fillRect (tr.withTop (y));
        g.setColour (juce::Colour (0xff6e7b8e)); g.fillRect (tr.getCentreX() - 8.0f, y - 3.0f, 16.0f, 6.0f); g.setColour (mint); g.fillRect (tr.getCentreX() - 8.0f, y - 0.5f, 16.0f, 1.0f);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (item.kind == LItem::Display) { fx.displayDown (e.position, getLocalBounds().toFloat()); return; }
        if (item.p == nullptr) return;
        startNorm = norm(); startPos = e.position;
        if (item.kind == LItem::Toggle) { BuiltinFx::set (item.p, item.p->get() > 0.5f ? 0.0f : 1.0f); repaint(); }
        else if (item.kind == LItem::Segment) { const int i = juce::jlimit (0, item.opts.size() - 1, (int) (e.position.x / ((float) getWidth() / (float) item.opts.size()))); BuiltinFx::set (item.p, (float) i); repaint(); }
        else if (item.kind == LItem::Menu)
        {
            juce::PopupMenu m; const int cur = (int) std::round (item.p->get()); for (int i = 0; i < item.opts.size(); ++i) m.addItem (i + 1, item.opts[i], true, i == cur);
            NativeMenu::show (m, juce::PopupMenu::Options().withTargetComponent (this), [safe = juce::Component::SafePointer<LogicControl> (this)] (int r) { if (safe != nullptr && r > 0) { BuiltinFx::set (safe->item.p, (float) (r - 1)); safe->repaint(); } });
        }
        else if (item.kind == LItem::HSlider) setNorm ((e.position.x - 2.0f) / (float) (getWidth() - 4));
        else if (item.kind == LItem::VSlider) setNorm (1.0f - (e.position.y - 36.0f) / (float) (getHeight() - 40));
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (item.kind == LItem::Display) { fx.displayDrag (e.position, getLocalBounds().toFloat()); return; }
        if (item.p == nullptr) return;
        if (item.kind == LItem::Knob) setNorm (startNorm + (startPos.y - e.position.y) / (e.mods.isShiftDown() ? 800.0f : 200.0f));
        else if (item.kind == LItem::HSlider) setNorm ((e.position.x - 2.0f) / (float) (getWidth() - 4));
        else if (item.kind == LItem::VSlider) setNorm (1.0f - (e.position.y - 36.0f) / (float) (getHeight() - 40));
        else if (item.kind == LItem::Segment) { const int i = juce::jlimit (0, item.opts.size() - 1, (int) (e.position.x / ((float) getWidth() / (float) item.opts.size()))); BuiltinFx::set (item.p, (float) i); repaint(); }
    }
    void mouseUp (const juce::MouseEvent&) override { if (item.kind == LItem::Display) fx.displayUp(); }
    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        if (item.p != nullptr && (item.kind == LItem::Knob || item.kind == LItem::HSlider || item.kind == LItem::VSlider)) setNorm (static_cast<juce::AudioProcessorParameter*> (item.p)->getDefaultValue());
    }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override { if (item.p != nullptr && (item.kind == LItem::Knob || item.kind == LItem::HSlider || item.kind == LItem::VSlider)) setNorm (norm() + w.deltaY * 0.1f); }
private:
    BuiltinFx& fx; float startNorm = 0; juce::Point<float> startPos;
};

/** Editor shared by the built-in effects: title bar with level meters, the effect's own display, then its knobs. */
class BuiltinEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit BuiltinEditor (BuiltinFx& p) : juce::AudioProcessorEditor (p), fx (p)
    {
        if (fx.logicSkin())
        {
            headerH = 63; footerH = 36; std::vector<LItem> items; fx.logicLayout (items);
            for (auto& it : items) { auto* c = logicCtl.add (new LogicControl (fx, it)); addAndMakeVisible (c); }
            setSize (fx.logicSize().x, headerH + fx.logicSize().y + footerH);
            fx.checkpoint(); if (fx.loadedState.isEmpty()) fx.loadedState = fx.stateString();
            setOpaque (true); startTimerHz (24); return;
        }
        for (auto* param : fx.floats) { if (param == fx.choiceParam() || ! fx.knobShown (param)) continue; addAndMakeVisible (knobs.add (new FxKnob (*param, fx.accent, fx.skin() == 1 || fx.skin() == 2, fx.skin() == 2, fx.faderParam (param)))); }
        if (fx.graphOnly()) for (auto* k : knobs) k->setVisible (false);
        const int n = knobs.size();
        cols = n <= 7 ? n : (n <= 14 ? (n + 1) / 2 : 10);
        rows = (n + cols - 1) / juce::jmax (1, cols);
        if (fx.graphOnly()) { rows = 0; setSize (1028, headerH + fx.displayHeight() + 36 + 120 + footerH); } else setSize (juce::jmax (780, cols * knobW + 56), headerH + fx.displayHeight() + 36 + rows * knobH + 14 + footerH + (fx.choiceLabels().isEmpty() ? 0 : 54));
        fx.checkpoint(); if (fx.loadedState.isEmpty()) fx.loadedState = fx.stateString();
        setOpaque (true);
        startTimerHz (24);
    }

    void resized() override
    {
        if (fx.logicSkin()) { for (auto* c : logicCtl) c->setBounds (c->item.r.translated (0, headerH)); return; }
        display = juce::Rectangle<int> (28, headerH + 24 + (fx.choiceLabels().isEmpty() ? 0 : 54), getWidth() - 56, fx.displayHeight());
        const int x0 = (getWidth() - cols * knobW) / 2, y0 = display.getBottom() + 24;
        for (int i = 0; i < knobs.size(); ++i) knobs[i]->setBounds (x0 + (i % cols) * knobW, y0 + (i / cols) * knobH, knobW, knobH - 6);
    }

    void paint (juce::Graphics& g) override
    {
        // Logic's own plug-in window: a black header with the power button and preset bar, a pale brushed body with sunken panels, and a black footer with the name
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffe9e9ea), 0, (float) headerH, juce::Colour (0xffc8c8ca), 0, (float) getHeight() - footerH, false));
        g.fillAll();
        g.setColour (juce::Colour (L() ? 0xff262626 : 0xff1f1f20)); g.fillRect (0, 0, getWidth(), headerH);
        const bool on = fx.powered();
        g.setColour (on ? juce::Colour (0xff3d73cf) : juce::Colour (0xff3a3a3c)); g.fillEllipse (powerR().toFloat());
        g.setColour (on ? juce::Colours::white : juce::Colour (0xff8a8a8e)); { const auto c = powerR().toFloat().getCentre(); const float rr = powerR().getWidth() * 0.225f; juce::Path ar; ar.addCentredArc (c.x, c.y + 0.5f, rr, rr, 0.0f, 0.65f, 5.63f, true); g.strokePath (ar, juce::PathStrokeType (juce::jmax (1.8f, rr * 0.26f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); g.drawLine (c.x, c.y - rr * 1.15f, c.x, c.y - 0.5f, juce::jmax (1.8f, rr * 0.26f)); }
        auto bar = [&g] (juce::Rectangle<int> r, const char* t, bool strong, bool enabled = true, bool lit = false)
        { g.setColour (lit ? juce::Colour (0xff3d73cf) : juce::Colour (strong ? 0xff3a3a3b : 0xff2c2c2d)); g.fillRoundedRectangle (r.toFloat(), 4.0f); g.setColour (! enabled ? juce::Colour (0xff6a6a6d) : (strong || lit ? juce::Colours::white : juce::Colour (0xffa5a5a8))); g.setFont (Theme::font (14.0f)); g.drawText (t, r, juce::Justification::centred); };
        { auto pr = presetR(); g.setColour (juce::Colour (0xff343435)); g.fillRoundedRectangle (pr.toFloat(), 4.0f); g.setColour (juce::Colours::white); g.setFont (Theme::font (14.0f)); g.drawText (fx.comparing ? fx.presetName + " (original)" : fx.presetName, pr.withTrimmedLeft (8).withTrimmedRight (24), juce::Justification::centredLeft, true);
          g.setColour (juce::Colour (0xffa5a5a8)); g.drawText ("v", pr.withTrimmedRight (8), juce::Justification::centredRight); }
        bar (prevR(), "<", true); bar (nextR(), ">", true); bar (compareR(), "Compare", false, true, fx.comparing);
        if (showCopy()) { bar (copyR(), "Copy", true); bar (pasteR(), "Paste", false); }
        if (showUndo()) { bar (undoR(), "Undo", true, fx.canUndo()); bar (redoR(), "Redo", false, fx.canRedo()); }
        if (fx.useSidechain()) { auto sc = scR(); g.setColour (juce::Colour (0xff8a8a8e)); g.setFont (Theme::font (13.0f)); g.drawText ("Side Chain:", sc.withX (sc.getX() - 88).withWidth (80), juce::Justification::centredRight);
          g.setColour (juce::Colour (0xff343435)); g.fillRoundedRectangle (sc.toFloat(), 4.0f); g.setColour (juce::Colours::white); g.drawText (sideChainLabel(), sc.withTrimmedLeft (8).withTrimmedRight (22), juce::Justification::centredLeft, true);
          g.setColour (juce::Colour (0xffa5a5a8)); g.drawText ("v", sc.withTrimmedRight (8), juce::Justification::centredRight); }
        g.setColour (juce::Colour (0xff8a8a8e)); g.setFont (Theme::font (13.0f)); g.drawText ("View:", viewR().getX() - 88, 38, 80, 22, juce::Justification::centredRight);
        g.setColour (juce::Colour (0xff343435)); g.fillRoundedRectangle (viewR().toFloat(), 4.0f); g.setColour (juce::Colours::white); g.drawText (juce::String ((int) std::round (viewScale * 100.0f)) + "%", viewR().withTrimmedLeft (8), juce::Justification::centredLeft);
        g.setColour (juce::Colour (0xffa5a5a8)); g.drawText ("v", viewR().withTrimmedRight (8), juce::Justification::centredRight);
        { auto lr = linkR().toFloat(); g.setColour (pinned ? juce::Colour (0xff3d73cf) : juce::Colour (0xff343435)); g.fillRoundedRectangle (lr, 4.0f); g.setColour (juce::Colours::white);   // keeps the window on top of the others
          auto c = lr.getCentre(); g.drawRoundedRectangle (c.x - 8.0f, c.y - 4.0f, 10.0f, 8.0f, 4.0f, 1.6f); g.drawRoundedRectangle (c.x - 2.0f, c.y - 4.0f, 10.0f, 8.0f, 4.0f, 1.6f); }
        if (L())
        {
            auto body = juce::Rectangle<float> (0.0f, (float) headerH, (float) getWidth(), (float) (getHeight() - headerH - footerH));
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2e4059), 0, body.getY(), juce::Colour (0xff212d40), 0, body.getBottom(), false)); g.fillRect (body);
            g.setColour (juce::Colour (0xff262626)); g.fillRect (0, getHeight() - footerH, getWidth(), footerH);
            g.setColour (juce::Colours::white); g.setFont (Theme::font (19.0f)); g.drawText (fx.getName(), 0, getHeight() - footerH, getWidth(), footerH, juce::Justification::centred);
            return;
        }
        // sunken panels around the display and the knobs
        auto panel = [&g] (juce::Rectangle<float> r) { g.setColour (juce::Colour (0xffd9d9db)); g.fillRoundedRectangle (r, 18.0f); g.setColour (juce::Colour (0xff8f8f92)); g.drawRoundedRectangle (r.reduced (1.0f), 18.0f, 2.0f); g.setColour (juce::Colours::white.withAlpha (0.8f)); g.drawRoundedRectangle (r, 18.0f, 1.0f); };
        if (fx.skin() == 2) { g.setGradientFill (juce::ColourGradient (juce::Colour (0xff222b3a), 0, (float) headerH, juce::Colour (0xff141a25), 0, (float) getHeight(), false)); g.fillRect (0, headerH, getWidth(), getHeight() - headerH - footerH);
            const char* const tabs[3] = { "BROWSE", "SIMPLE", "ADVANCED" }; for (int i = 0; i < 3; ++i) { auto tr = juce::Rectangle<float> (16.0f + (float) i * 108.0f, (float) headerH + 12.0f, 106.0f, 30.0f); g.setColour (i == 1 ? juce::Colour (0xff4aa3df) : juce::Colour (0xff3a4558)); g.fillRoundedRectangle (tr, 3.0f); g.setColour (juce::Colours::white); g.setFont (Theme::font (13.5f)); g.drawText (tabs[i], tr.toNearestInt(), juce::Justification::centred); }
            g.setColour (juce::Colour (0xffcfd5e0)); g.setFont (Theme::font (13.0f)); g.drawText ("PERFORM", 16, display.getBottom() + 6, 120, 18, juce::Justification::centredLeft); }
        else if (fx.skin() == 1) { g.setGradientFill (juce::ColourGradient (juce::Colour (0xff17181b), 0, (float) headerH, juce::Colour (0xff25272b), 0, (float) display.getBottom() + 10.0f, false)); g.fillRect (0, headerH, getWidth(), display.getBottom() + 22 - headerH); g.setColour (juce::Colour (0xffdedede)); g.fillRect (0, display.getBottom() + 22, getWidth(), getHeight() - footerH - display.getBottom() - 22); }
        if (fx.skin() == 0 || fx.skin() == 3) panel (juce::Rectangle<float> (12.0f, (float) headerH + 12.0f, (float) getWidth() - 24.0f, (float) (display.getBottom() - headerH - 4 + 8 + rows * knobH + 10)));
        if (fx.graphOnly()) { g.setColour (juce::Colour (0xff1f1f20)); g.fillRect (0, headerH, getWidth(), getHeight() - headerH - footerH); g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0d1830), 0, (float) headerH, juce::Colour (0xff070d1b), 0, (float) getHeight(), false)); g.fillRect (0, headerH, getWidth(), getHeight() - headerH - footerH); fx.paintReadouts (g, juce::Rectangle<float> (display.getX() + 6.0f, (float) display.getBottom() + 14.0f, (float) display.getWidth() - 12.0f, 100.0f)); }
        else if (fx.skin() == 0 || fx.skin() == 3) { g.setColour (juce::Colour (0xff1b1b1c)); g.fillRoundedRectangle (display.toFloat().expanded (6.0f), 6.0f); }
        g.setColour (juce::Colour (0xff1f1f20)); g.fillRect (0, getHeight() - footerH, getWidth(), footerH);
        g.setColour (juce::Colours::white); g.setFont (Theme::font (22.0f)); g.drawText (fx.getName(), 0, getHeight() - footerH, getWidth(), footerH, juce::Justification::centred);
        if (auto labels = fx.choiceLabels(); ! labels.isEmpty())
        {
            const int cur = (int) std::round (fx.choiceParam()->get());
            const float bw = ((float) getWidth() - 56.0f) / (float) labels.size();
            for (int i = 0; i < labels.size(); ++i)
            {
                auto br = choiceRect (i);
                Theme::drawBevelButton (g, br.toFloat(), i == cur ? juce::Colour (0xffa9a9ac) : juce::Colour (0xffeeeeef), i == cur, 5.0f);
                g.setColour (juce::Colour (0xff2b2b2d)); g.setFont (Theme::font (14.0f));
                g.drawFittedText (labels[i], br.reduced (4, 2), juce::Justification::centred, 2);
            }
            juce::ignoreUnused (bw);
        }
        fx.paintDisplay (g, display.toFloat());
    }
    juce::Rectangle<int> choiceRect (int i) const { const int n = fx.choiceLabels().size(); const float bw = ((float) getWidth() - 56.0f) / (float) juce::jmax (1, n); return { (int) (28.0f + bw * (float) i), headerH + 18, (int) bw - 2, 44 }; }

    // ---- header geometry and actions ----
    bool L() const { return fx.logicSkin(); }
    juce::Rectangle<int> powerR() const { return L() ? juce::Rectangle<int> (17, 12, 38, 38) : juce::Rectangle<int> (14, 16, 40, 40); }
    juce::Rectangle<int> presetR() const { return L() ? juce::Rectangle<int> (68, 4, 270, 20) : juce::Rectangle<int> (68, 8, 270, 22); }
    int row2() const { return L() ? 34 : 38; }
    int rh() const { return L() ? 19 : 22; }
    juce::Rectangle<int> prevR() const { return { 68, row2(), L() ? 34 : 33, rh() }; }
    juce::Rectangle<int> nextR() const { return { prevR().getRight(), row2(), L() ? 33 : 33, rh() }; }
    juce::Rectangle<int> compareR() const { return { 145, row2(), 68, rh() }; }
    juce::Rectangle<int> copyR() const { return { 223, row2(), 58, rh() }; }
    juce::Rectangle<int> pasteR() const { return { 281, row2(), 57, rh() }; }
    bool showCopy() const { return ! L() || getWidth() >= 640; }
    bool showUndo() const { return ! L() || getWidth() >= 500; }
    juce::Rectangle<int> undoR() const { return { showCopy() ? 348 : 223, row2(), 56, rh() }; }
    juce::Rectangle<int> redoR() const { return { undoR().getRight(), row2(), 57, rh() }; }
    juce::Rectangle<int> scR() const { return { getWidth() - 135, L() ? 4 : 8, 115, L() ? 20 : 22 }; }
    juce::Rectangle<int> viewR() const { return { getWidth() - (L() ? 128 : 132), row2(), L() ? 62 : 80, rh() }; }
    juce::Rectangle<int> linkR() const { return { getWidth() - 52, row2(), 32, rh() }; }
    juce::String sideChainLabel() const
    {
        if (! fx.scCurrent) return "Internal";
        const int cur = fx.scCurrent();
        if (cur == 0) return "None";
        if (fx.scSources) for (auto& t : fx.scSources()) if (t.first == cur) return t.second;
        return "None";
    }
    void applyScale (float sc)
    {
        viewScale = sc;
        if (baseW == 0) { baseW = getWidth(); baseH = getHeight(); }
        setTransform (juce::AffineTransform::scale (sc));
        if (auto* par = getParentComponent()) par->childBoundsChanged (this);
        repaint();
    }
    void headerClick (juce::Point<int> p)
    {
        auto safe = juce::Component::SafePointer<BuiltinEditor> (this);
        if (powerR().contains (p)) { if (fx.hostToggle) fx.hostToggle(); repaint(); return; }
        if (presetR().contains (p))
        {
            auto all = std::make_shared<std::vector<BuiltinFx::PresetEntry>> (fx.allPresets());
            juce::PopupMenu m; bool sepDone = false;
            for (int i = 0; i < (int) all->size(); ++i)
            {
                if ((*all)[(size_t) i].user && ! sepDone) { m.addSeparator(); sepDone = true; }
                m.addItem (100 + i, (*all)[(size_t) i].name, true, (*all)[(size_t) i].name == fx.presetName);
            }
            m.addSeparator(); m.addItem (1, "Save As...");
            if (fx.presetFolder().getChildFile (fx.presetName + ".preset").existsAsFile()) m.addItem (2, "Delete \"" + fx.presetName + "\"");
            m.addItem (3, "Show Presets in Finder");
            NativeMenu::show (m, juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (presetR())), [safe, all] (int r)
            {
                if (safe == nullptr || r == 0) return;
                auto& f = safe->fx;
                if (r >= 100) { f.loadPreset ((*all)[(size_t) (r - 100)]); safe->repaint(); }
                else if (r == 1)
                {
                    auto* w = new OdAlert ("Save Preset", "Name for this setting:", juce::MessageBoxIconType::NoIcon);
                    w->addTextEditor ("n", f.presetName == "Default" ? juce::String() : f.presetName);
                    w->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey)); w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
                    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w] (int res) { if (res == 1 && safe != nullptr) { safe->fx.saveUserPreset (w->getTextEditorContents ("n")); safe->repaint(); } }), true);
                }
                else if (r == 2) { f.deleteUserPreset (f.presetName); f.presetName = "Default"; safe->repaint(); }
                else if (r == 3) { f.presetFolder().createDirectory(); f.presetFolder().revealToUser(); }
            });
            return;
        }
        if (prevR().contains (p)) { fx.stepPreset (-1); repaint(); return; }
        if (nextR().contains (p)) { fx.stepPreset (1); repaint(); return; }
        if (compareR().contains (p)) { if (fx.loadedState.isEmpty()) fx.loadedState = fx.stateString(); fx.toggleCompare(); repaint(); return; }
        if (showCopy() && copyR().contains (p)) { juce::SystemClipboard::copyTextToClipboard (fx.clipboardText()); return; }
        if (showCopy() && pasteR().contains (p)) { fx.checkpoint(); fx.pasteClipboard (juce::SystemClipboard::getTextFromClipboard()); fx.checkpoint(); repaint(); return; }
        if (showUndo() && undoR().contains (p)) { fx.undoState(); repaint(); return; }
        if (showUndo() && redoR().contains (p)) { fx.redoState(); repaint(); return; }
        if (fx.useSidechain() && scR().contains (p) && fx.scSources && fx.scPick)
        {
            auto src = fx.scSources();
            juce::PopupMenu m; const int cur = fx.scCurrent ? fx.scCurrent() : 0;
            m.addItem (1, "None", true, cur == 0); m.addSeparator();
            for (auto& t : src) m.addItem (1000 + t.first, t.second, true, cur == t.first);
            NativeMenu::show (m, juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (scR())), [safe] (int r) { if (safe == nullptr || r == 0) return; safe->fx.scPick (r == 1 ? 0 : r - 1000); safe->repaint(); });
            return;
        }
        if (viewR().contains (p))
        {
            juce::PopupMenu m; const float opts[] = { 0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 2.0f };
            for (int i = 0; i < 6; ++i) m.addItem (i + 1, juce::String ((int) (opts[i] * 100)) + "%", true, std::abs (opts[i] - viewScale) < 0.01f);
            NativeMenu::show (m, juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (viewR())), [safe, opts] (int r) { if (safe != nullptr && r > 0) safe->applyScale (opts[r - 1]); });
            return;
        }
        if (linkR().contains (p)) { pinned = ! pinned; if (auto* top = getTopLevelComponent()) top->setAlwaysOnTop (pinned); repaint(); }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.y < headerH) { headerClick (e.getPosition()); return; }
        for (int i = 0; i < fx.choiceLabels().size(); ++i) if (choiceRect (i).contains (e.getPosition())) { BuiltinFx::set (fx.choiceParam(), (float) i); repaint(); return; }
        if (display.contains (e.getPosition())) { inDisplay = true; fx.displayDown (e.position, display.toFloat()); }
    }
    void mouseDrag (const juce::MouseEvent& e) override { if (inDisplay) fx.displayDrag (e.position, display.toFloat()); }
    void mouseUp (const juce::MouseEvent&) override { if (inDisplay) fx.displayUp(); inDisplay = false; }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (display.contains (e.getPosition()) && w.deltaY != 0) fx.displayWheel (e.position, display.toFloat(), w.deltaY);
    }

private:
    BuiltinFx& fx;
    juce::OwnedArray<FxKnob> knobs;
    juce::Rectangle<int> display;
    int cols = 1, rows = 1;
    bool inDisplay = false, pinned = false;
    float viewScale = 1.0f; int baseW = 0, baseH = 0;
    int quietTicks = 0; int headerDirty = 0;
    int headerH = 72, footerH = 44; static constexpr int knobW = 100, knobH = 108;
    juce::OwnedArray<LogicControl> logicCtl;
    void timerCallback() override
    {
        // an edit counts for Undo once the mouse is up and the settings have been still for a moment
        if (juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown()) quietTicks = 0;
        else if (++quietTicks == 8) { if (fx.loadedState.isEmpty()) fx.loadedState = fx.stateString(); fx.checkpoint(); }
        if (L()) { for (auto* c : logicCtl) if (c->item.kind == LItem::Display || c->item.kind == LItem::Meters || c->item.p != nullptr) c->repaint(); } else repaint (display.expanded (8));
        if (headerDirty != fx.stateString().hashCode() + (fx.powered() ? 1 : 0) + (fx.comparing ? 2 : 0) + (fx.canUndo() ? 4 : 0) + (fx.canRedo() ? 8 : 0)) { headerDirty = fx.stateString().hashCode() + (fx.powered() ? 1 : 0) + (fx.comparing ? 2 : 0) + (fx.canUndo() ? 4 : 0) + (fx.canRedo() ? 8 : 0); repaint (0, 0, getWidth(), headerH); }
    }
};

inline juce::AudioProcessorEditor* BuiltinFx::createEditor() { return new BuiltinEditor (*this); }
