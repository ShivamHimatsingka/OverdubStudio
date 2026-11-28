#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "Theme.h"

// Built-in effects. They are ordinary processors with parameters, so they sit in the same
// effect slots as third-party plug-ins and can be automated the same way. Each one draws
// its own display (response curve, transfer curve, echo pattern...) above its knobs.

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
        juce::String s;
        for (auto* p : floats) s << p->paramID << "=" << p->get() << ";";
        mb.append (s.toRawUTF8(), s.getNumBytesAsUTF8());
    }
    void setStateInformation (const void* data, int size) override
    {
        for (auto& pair : juce::StringArray::fromTokens (juce::String::fromUTF8 ((const char*) data, size), ";", ""))
            for (auto* p : floats)
                if (p->paramID == pair.upToFirstOccurrenceOf ("=", false, false))
                    *p = (float) pair.fromFirstOccurrenceOf ("=", false, false).getDoubleValue();
    }

    void processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer&) final
    {
        const int n = buf.getNumSamples();
        if (buf.getNumChannels() > 0) inPeak = juce::jmax (buf.getMagnitude (0, n), inPeak.load() * 0.92f);
        render (buf);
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
        if (lowCut->get() > 21.0f) mag *= C::makeHighPass (sr, f (lowCut->get()))->getMagnitudeForFrequency (freq, sr);
        if (highCut->get() < 19900.0f) mag *= C::makeLowPass (sr, f (highCut->get()))->getMagnitudeForFrequency (freq, sr);
        mag *= C::makeLowShelf (sr, f (lowFreq->get()), 0.7f, juce::Decibels::decibelsToGain (lowGain->get()))->getMagnitudeForFrequency (freq, sr);
        mag *= C::makePeakFilter (sr, f (m1Freq->get()), m1Q->get(), juce::Decibels::decibelsToGain (m1Gain->get()))->getMagnitudeForFrequency (freq, sr);
        mag *= C::makePeakFilter (sr, f (m2Freq->get()), m2Q->get(), juce::Decibels::decibelsToGain (m2Gain->get()))->getMagnitudeForFrequency (freq, sr);
        mag *= C::makeHighShelf (sr, f (highFreq->get()), 0.7f, juce::Decibels::decibelsToGain (highGain->get()))->getMagnitudeForFrequency (freq, sr);
        return (float) juce::Decibels::gainToDecibels (mag, -60.0);
    }

    // ---- display: analyser, response curve and draggable bands ----
    int displayHeight() const override { return 250; }
    static float xOf (juce::Rectangle<float> r, double f) { return r.getX() + (float) (std::log (f / 20.0) / std::log (1000.0)) * r.getWidth(); }
    static double freqAt (juce::Rectangle<float> r, float x) { return 20.0 * std::pow (1000.0, juce::jlimit (0.0f, 1.0f, (x - r.getX()) / r.getWidth())); }
    static float yOf (juce::Rectangle<float> r, float db) { return r.getCentreY() - db / 24.0f * r.getHeight() * 0.5f; }
    static float dbAt (juce::Rectangle<float> r, float y) { return (r.getCentreY() - y) / (r.getHeight() * 0.5f) * 24.0f; }

    struct Node { juce::AudioParameterFloat *freq, *gain, *q; juce::Colour colour; const char* tag; };
    std::array<Node, 6> nodes() const
    {
        return { { { lowCut, nullptr, nullptr, juce::Colour (0xffe2557a), "HP" }, { lowFreq, lowGain, nullptr, juce::Colour (0xffe59a3a), "LS" },
                   { m1Freq, m1Gain, m1Q, juce::Colour (0xffd8c24a), "1" }, { m2Freq, m2Gain, m2Q, juce::Colour (0xff5fb85a), "2" },
                   { highFreq, highGain, nullptr, juce::Colour (0xff3fb6a8), "HS" }, { highCut, nullptr, nullptr, juce::Colour (0xff7b6cf6), "LP" } } };
    }
    juce::Point<float> nodePos (juce::Rectangle<float> r, const Node& n) const
    {
        return { xOf (r, n.freq->get()), n.gain != nullptr ? yOf (r, n.gain->get()) : r.getCentreY() };
    }

    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        well (g, area);
        auto r = area.reduced (1.0f);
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
        for (int i = 0; i < 6; ++i)
        {
            const auto pt = nodePos (r, ns[(size_t) i]);
            const bool active = i == dragNode;
            g.setColour (ns[(size_t) i].colour.withAlpha (0.25f)); g.fillEllipse (pt.x - 12, pt.y - 12, 24, 24);
            g.setColour (ns[(size_t) i].colour); g.fillEllipse (pt.x - 8, pt.y - 8, 16, 16);
            g.setColour (active ? juce::Colours::white : juce::Colours::black.withAlpha (0.5f)); g.drawEllipse (pt.x - 8, pt.y - 8, 16, 16, 1.5f);
            g.setColour (juce::Colour (0xff101114)); g.setFont (Theme::font (8.5f, true));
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
        for (int i = 0; i < 6; ++i)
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
        for (int i = 2; i <= 3; ++i)
            if (nodePos (area.reduced (1.0f), ns[(size_t) i]).getDistanceFrom (pos) < 22.0f)
                set (ns[(size_t) i].q, ns[(size_t) i].q->get() * (delta > 0 ? 1.12f : 1.0f / 1.12f));
    }

private:
    juce::AudioParameterFloat *lowCut, *lowFreq, *lowGain, *m1Freq, *m1Gain, *m1Q, *m2Freq, *m2Gain, *m2Q, *highFreq, *highGain, *highCut;
    juce::dsp::IIR::Filter<float> filters[2][6];
    std::array<float, 12> last {};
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
        std::array<float, 12> now { lowCut->get(), lowFreq->get(), lowGain->get(), m1Freq->get(), m1Gain->get(), m1Q->get(),
                                    m2Freq->get(), m2Gain->get(), m2Q->get(), highFreq->get(), highGain->get(), highCut->get() };
        if (now == last) return;
        last = now;
        using A = juce::dsp::IIR::ArrayCoefficients<float>;
        using C = juce::dsp::IIR::Coefficients<float>;
        const double sr = rate;
        const float top = (float) (sr * 0.45);
        auto f = [top] (float v) { return juce::jmin (v, top); };
        auto db = [] (float v) { return juce::Decibels::decibelsToGain (v); };
        const std::array<float, 6> c[6] = { A::makeHighPass (sr, f (now[0])), A::makeLowShelf (sr, f (now[1]), 0.7f, db (now[2])),
                                            A::makePeakFilter (sr, f (now[3]), now[5], db (now[4])), A::makePeakFilter (sr, f (now[6]), now[8], db (now[7])),
                                            A::makeHighShelf (sr, f (now[9]), 0.7f, db (now[10])), A::makeLowPass (sr, f (now[11])) };
        for (auto& ch : filters)
            for (int k = 0; k < 6; ++k)
            {
                if (ch[k].coefficients == nullptr) ch[k].coefficients = new C (c[k]);
                else *ch[k].coefficients = c[k];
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
    CompressorFx() : BuiltinFx ("Compressor", juce::Colour (0xffe6a23c))
    {
        threshold = add ("threshold", "Threshold", -60, 0, -18, 0, "dB");
        ratio = add ("ratio", "Ratio", 1, 20, 3, 4, ":1");
        attack = add ("attack", "Attack", 0.1f, 200, 10, 20, "ms");
        release = add ("release", "Release", 5, 2000, 120, 200, "ms");
        knee = add ("knee", "Knee", 0, 24, 6, 0, "dB");
        makeup = add ("makeup", "Make-up", 0, 24, 0, 0, "dB");
        mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
    }
    void prepareToPlay (double sr, int) override { rate = sr; env = 0; }
    bool useSidechain() const override { return true; }

    float reductionFor (float inDb) const
    {
        const float thr = threshold->get(), slope = 1.0f / ratio->get() - 1.0f, k = knee->get();
        const float over = inDb - thr;
        if (k > 0.01f && std::abs (over) < k * 0.5f) { const float x = over + k * 0.5f; return slope * x * x / (2.0f * k); }
        return over > 0 ? over * slope : 0.0f;
    }

    void render (juce::AudioBuffer<float>& buf) override
    {
        const int n = buf.getNumSamples(), chs = juce::jmin (2, buf.getNumChannels());
        if (chs < 1) return;
        const float mk = makeup->get(), wet = mix->get() * 0.01f;
        const float a = std::exp (-1.0f / (float) (attack->get() * 0.001 * rate)), r = std::exp (-1.0f / (float) (release->get() * 0.001 * rate));
        float* l = buf.getWritePointer (0);
        float* rr = chs > 1 ? buf.getWritePointer (1) : nullptr;
        float worst = 0;
        for (int i = 0; i < n; ++i)
        {
            const float in = scL != nullptr ? juce::jmax (std::abs (scL[i]), scR != nullptr ? std::abs (scR[i]) : 0.0f)
                                            : juce::jmax (std::abs (l[i]), rr != nullptr ? std::abs (rr[i]) : 0.0f);
            env = in > env ? in + a * (env - in) : in + r * (env - in);
            const float gr = reductionFor (juce::Decibels::gainToDecibels (env, -100.0f));
            worst = juce::jmin (worst, gr);
            const float g = 1.0f - wet + wet * juce::Decibels::decibelsToGain (gr + mk);
            l[i] *= g; if (rr != nullptr) rr[i] *= g;
        }
        gainReductionDb = juce::jmin (worst, gainReductionDb.load() * 0.85f);
        envDb = juce::Decibels::gainToDecibels (env, -100.0f);
    }

    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        auto meter = area.removeFromRight (64.0f);
        area.removeFromRight (8.0f);
        well (g, area); well (g, meter);
        DynamicsGraph::paint (g, area.reduced (10.0f), accent, [this] (float in) { return in + reductionFor (in) + makeup->get(); }, threshold->get(), envDb.load());
        caption (g, area, "INPUT  >  OUTPUT");
        caption (g, meter, "GR");
        DynamicsGraph::reduction (g, meter.reduced (10.0f, 24.0f).withWidth (14.0f).translated (4.0f, 4.0f), gainReductionDb.load());
    }
private:
    juce::AudioParameterFloat *threshold, *ratio, *attack, *release, *knee, *makeup, *mix;
    float env = 0;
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
            const int i0 = (int) rpos, i1 = (i0 + 1) % len;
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
namespace Builtin
{
    inline juce::StringArray names() { return { "EQ", "Compressor", "Limiter", "Noise Gate", "Reverb", "Delay", "Chorus", "Phaser", "Tremolo", "Overdrive", "Gain", "Multiband Compressor", "Linear Phase EQ", "Dynamic EQ" }; }

    inline std::unique_ptr<juce::AudioProcessor> create (const juce::String& name)
    {
        if (name == "EQ") return std::make_unique<EqFx>();
        if (name == "Compressor") return std::make_unique<CompressorFx>();
        if (name == "Limiter") return std::make_unique<LimiterFx>();
        if (name == "Noise Gate") return std::make_unique<GateFx>();
        if (name == "Reverb") return std::make_unique<ReverbFx>();
        if (name == "Delay") return std::make_unique<DelayFx>();
        if (name == "Chorus") return std::make_unique<ChorusFx>();
        if (name == "Phaser") return std::make_unique<PhaserFx>();
        if (name == "Tremolo") return std::make_unique<TremoloFx>();
        if (name == "Overdrive") return std::make_unique<DriveFx>();
        if (name == "Gain") return std::make_unique<GainFx>();
        if (name == "Multiband Compressor") return std::make_unique<MultibandCompFx>();
        if (name == "Linear Phase EQ") return std::make_unique<LinearPhaseEqFx>();
        if (name == "Dynamic EQ") return std::make_unique<DynamicEqFx>();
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
    FxKnob (juce::AudioParameterFloat& p, juce::Colour accent) : param (p), isSwitch (p.range.end - p.range.start <= 1.0f && p.range.start == 0.0f && p.getLabel().isEmpty() && p.range.end == 1.0f && p.paramID != "size" && p.paramID != "damping" && p.paramID != "width"),
                                                                 attachment (p, slider)
    {
        slider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        slider.setColour (juce::Slider::thumbColourId, accent);
        slider.setDoubleClickReturnValue (true, p.range.convertFrom0to1 (static_cast<juce::AudioProcessorParameter&> (p).getDefaultValue()));
        slider.setMouseDragSensitivity (180);
        slider.setWantsKeyboardFocus (false);
        slider.onValueChange = [this] { repaint(); };
        if (isSwitch) { slider.setVisible (false); }
        addAndMakeVisible (slider);
        col = accent;
    }
    void resized() override { slider.setBounds (getLocalBounds().withTrimmedTop (16).withTrimmedBottom (18).reduced (6, 0)); }
    void paint (juce::Graphics& g) override
    {
        g.setColour (juce::Colour (0xff9a9da6)); g.setFont (Theme::font (10.5f));
        g.drawText (param.getName (30).toUpperCase(), 0, 0, getWidth(), 14, juce::Justification::centred);
        if (isSwitch)
        {
            const bool on = param.get() > 0.5f;
            auto r = getLocalBounds().toFloat().withSizeKeepingCentre (46.0f, 24.0f);
            g.setColour (on ? col : juce::Colour (0xff0b0c0f)); g.fillRoundedRectangle (r, 12.0f);
            g.setColour (juce::Colours::black.withAlpha (0.6f)); g.drawRoundedRectangle (r, 12.0f, 1.0f);
            auto knob = juce::Rectangle<float> (20.0f, 20.0f).withCentre ({ on ? r.getRight() - 12.0f : r.getX() + 12.0f, r.getCentreY() });
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xfff0f1f4), 0, knob.getY(), juce::Colour (0xff9da0a9), 0, knob.getBottom(), false));
            g.fillEllipse (knob);
            g.setColour (juce::Colour (0xffe8eaee)); g.setFont (Theme::font (11.0f, true));
            g.drawText (on ? "On" : "Off", 0, getHeight() - 17, getWidth(), 14, juce::Justification::centred);
            return;
        }
        const float v = param.get();
        juce::String t = std::abs (v) >= 1000.0f ? juce::String (v / 1000.0f, 2) + " k" : juce::String (v, std::abs (v) >= 100.0f ? 0 : (param.range.end - param.range.start <= 2.0f ? 2 : 1));
        g.setColour (juce::Colour (0xffe8eaee)); g.setFont (Theme::font (11.0f, true));
        g.drawText (t + (param.getLabel().isNotEmpty() ? " " + param.getLabel() : juce::String()), 0, getHeight() - 17, getWidth(), 14, juce::Justification::centred);
    }
    void mouseDown (const juce::MouseEvent&) override { if (isSwitch) { BuiltinFx::set (&param, param.get() > 0.5f ? 0.0f : 1.0f); repaint(); } }

private:
    juce::AudioParameterFloat& param;
    bool isSwitch;
    juce::Slider slider;
    juce::SliderParameterAttachment attachment;
    juce::Colour col;
};

/** Editor shared by the built-in effects: title bar with level meters, the effect's own display, then its knobs. */
class BuiltinEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit BuiltinEditor (BuiltinFx& p) : juce::AudioProcessorEditor (p), fx (p)
    {
        for (auto* param : fx.floats) addAndMakeVisible (knobs.add (new FxKnob (*param, fx.accent)));
        const int n = knobs.size();
        cols = n > 7 ? (n + 1) / 2 : n;
        rows = n > 7 ? 2 : 1;
        setSize (juce::jmax (460, cols * knobW + 36), headerH + fx.displayHeight() + 20 + rows * knobH + 14);
        startTimerHz (30);
    }

    void resized() override
    {
        display = juce::Rectangle<int> (16, headerH + 6, getWidth() - 32, fx.displayHeight());
        const int x0 = (getWidth() - cols * knobW) / 2, y0 = display.getBottom() + 14;
        for (int i = 0; i < knobs.size(); ++i) knobs[i]->setBounds (x0 + (i % cols) * knobW, y0 + (i / cols) * knobH, knobW, knobH - 6);
    }

    void paint (juce::Graphics& g) override
    {
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff24262d), 0, 0, juce::Colour (0xff17181d), 0, (float) getHeight(), false));
        g.fillAll();
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff30333c), 0, 0, juce::Colour (0xff25272e), 0, (float) headerH, false));
        g.fillRect (0, 0, getWidth(), headerH);
        g.setColour (juce::Colours::black.withAlpha (0.6f)); g.fillRect (0, headerH - 1, getWidth(), 1);
        g.setColour (fx.accent); g.fillRoundedRectangle (16.0f, 13.0f, 4.0f, (float) headerH - 26.0f, 2.0f);
        g.setColour (juce::Colour (0xfff2f3f6)); g.setFont (Theme::font (16.0f, true));
        g.drawText (fx.getName(), 30, 0, 240, headerH, juce::Justification::centredLeft);
        g.setColour (juce::Colour (0xff6d717b)); g.setFont (Theme::font (9.5f, true));
        g.drawText ("OVERDUB", 30, headerH - 15, 100, 10, juce::Justification::centredLeft);
        // in / out meters
        auto m = juce::Rectangle<float> ((float) getWidth() - 176.0f, 11.0f, 160.0f, (float) headerH - 22.0f);
        const char* const names[2] = { "IN", "OUT" };
        const float vals[2] = { fx.inPeak.load(), fx.outPeak.load() };
        for (int i = 0; i < 2; ++i)
        {
            auto row = m.removeFromTop (m.getHeight() / (float) (2 - i));
            g.setColour (juce::Colour (0xff8d919c)); g.setFont (Theme::font (8.5f, true));
            g.drawText (names[i], row.removeFromLeft (26.0f), juce::Justification::centredLeft);
            auto bar = row.reduced (0.0f, 2.5f);
            g.setColour (juce::Colour (0xff08090b)); g.fillRoundedRectangle (bar, 2.0f);
            juce::ColourGradient grad (juce::Colour (0xff1f9d4d), bar.getX(), 0, juce::Colour (0xffff3b3b), bar.getRight(), 0, false);
            grad.addColour (0.7, juce::Colour (0xff45d476)); grad.addColour (0.88, juce::Colour (0xffffc53d));
            g.setGradientFill (grad);
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * Theme::meterPos (vals[i])), 2.0f);
        }
        fx.paintDisplay (g, display.toFloat());
    }

    void mouseDown (const juce::MouseEvent& e) override { if (display.contains (e.getPosition())) { inDisplay = true; fx.displayDown (e.position, display.toFloat()); } }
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
    bool inDisplay = false;
    static constexpr int headerH = 50, knobW = 92, knobH = 104;
    void timerCallback() override { repaint (0, 0, getWidth(), display.getBottom() + 2); }
};

inline juce::AudioProcessorEditor* BuiltinFx::createEditor() { return new BuiltinEditor (*this); }
