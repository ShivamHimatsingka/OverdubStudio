#pragma once
// Logic Pro's own versions of the basic effects. These replace the generic ones the app started with: the same names, the same
// controls (and ranges) as the Logic manual lists, behind Logic-style windows.

namespace Stock
{



    /** Multipressor: four bands, each with its own threshold, ratio and gain, as a compressor or an expander. */
    class MultipressorFx : public StockFx
    {
    public:
        static constexpr int nb = 4;
        MultipressorFx() : StockFx ("Multipressor", juce::Colour (0xff62b6e8))
        {
            x[0] = add ("x1", "Crossover 1", 40, 1000, 120, 200, "Hz"); x[1] = add ("x2", "Crossover 2", 200, 5000, 800, 1000, "Hz"); x[2] = add ("x3", "Crossover 3", 1000, 16000, 5000, 4000, "Hz");
            for (int b = 0; b < nb; ++b)
            {
                names.push_back ("b" + juce::String (b + 1) + "thr"); names.push_back ("b" + juce::String (b + 1) + "ratio"); names.push_back ("b" + juce::String (b + 1) + "gain"); names.push_back ("b" + juce::String (b + 1) + "exp");
                const juce::String p = "Band " + juce::String (b + 1) + " ";
                thr[b] = add (names[(size_t) b * 4].toRawUTF8(), (p + "Threshold").toRawUTF8(), -60, 0, -20, 0, "dB"); ratio[b] = add (names[(size_t) b * 4 + 1].toRawUTF8(), (p + "Ratio").toRawUTF8(), 1, 20, 3, 4, ":1");
                gn[b] = add (names[(size_t) b * 4 + 2].toRawUTF8(), (p + "Gain").toRawUTF8(), -12, 12, 0, 0, "dB"); ex[b] = add (names[(size_t) b * 4 + 3].toRawUTF8(), (p + "Expander (0/1)").toRawUTF8(), 0, 1, 0);
            }
            att = add ("attack", "Attack", 0.5f, 200, 10, 30, "ms"); rel = add ("release", "Release", 10, 2000, 150, 300, "ms"); rms = add ("rms", "RMS (0/1)", 0, 1, 1); mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
        }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& c : lp) for (auto& b : c) b.reset(); for (auto& c : hp) for (auto& b : c) b.reset(); for (auto& e : env) e = 0; for (auto& v : gdb) v = 0; for (auto& v : grView) v.store (0); }
        void process (juce::AudioBuffer<float>& buf) override
        {
            for (int c = 0; c < 2; ++c) for (int k = 0; k < 3; ++k) for (int s = 0; s < 2; ++s) { lp[c][k * 2 + s].set (SxBq::LP, x[k]->get(), 0.707, 0, rate); hp[c][k * 2 + s].set (SxBq::HP, x[k]->get(), 0.707, 0, rate); }
            const float ac = SxEnv::coef (att->get(), rate), rc = SxEnv::coef (rel->get(), rate), m = mix->get() * 0.01f; const bool useRms = rms->get() > 0.5f;
            float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                float outL = 0, outR = 0;
                for (int c = 0; c < 2; ++c)
                {
                    float band[nb], rest = d[c][i];
                    for (int k = 0; k < 3; ++k) { float l = rest, h = rest; for (int s = 0; s < 2; ++s) { l = lp[c][k * 2 + s].tick (l); h = hp[c][k * 2 + s].tick (h); } band[k] = l; rest = h; }
                    band[3] = rest;
                    for (int b = 0; b < nb; ++b) { if (c == 0) { const float v = useRms ? band[b] * band[b] : std::abs (band[b]); env[b] += (v > env[b] ? 0.25f : 0.004f) * (v - env[b]); } bandSig[c][b] = band[b]; }
                }
                for (int b = 0; b < nb; ++b)
                {
                    const float lvDb = useRms ? 10.0f * std::log10 (juce::jmax (env[b], 1.0e-12f)) : juce::Decibels::gainToDecibels (juce::jmax (env[b], 1.0e-6f));
                    const float T = thr[b]->get(), R = ratio[b]->get(); float red = 0;
                    if (ex[b]->get() > 0.5f) { if (lvDb < T) red = (T - lvDb) * (R - 1.0f); }           // expander: more reduction the further under the threshold
                    else if (lvDb > T) red = (lvDb - T) * (1.0f - 1.0f / R);
                    red = juce::jmin (red, 60.0f); gdb[b] += (red > gdb[b] ? ac : rc) * (red - gdb[b]);
                    const float g = sxDb (gn[b]->get() - gdb[b]); outL += bandSig[0][b] * g; outR += bandSig[1][b] * g;
                    if ((i & 255) == 0) grView[(size_t) b].store (gdb[b]);
                }
                d[0][i] = d[0][i] * (1 - m) + outL * m; d[1][i] = d[1][i] * (1 - m) + outR * m;
            }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); auto r = a.reduced (14.0f, 12.0f); const double e[5] = { 20, x[0]->get(), x[1]->get(), x[2]->get(), 20000 };
            for (int b = 0; b < nb; ++b) { const float x0 = r.getX() + r.getWidth() * (float) (std::log10 (e[b] / 20.0) / 3.0), x1 = r.getX() + r.getWidth() * (float) (std::log10 (e[b + 1] / 20.0) / 3.0); const float gr = juce::jlimit (0.0f, 1.0f, grView[(size_t) b].load() / 24.0f);
                g.setColour (accent.withAlpha (0.18f)); g.fillRect (x0 + 1, r.getY(), x1 - x0 - 2, r.getHeight()); g.setColour (accent); g.fillRect (x0 + 1, r.getY(), x1 - x0 - 2, gr * r.getHeight());
                g.setColour (juce::Colours::white); g.setFont (Theme::font (10.0f, true)); g.drawText ("B" + juce::String (b + 1) + "  -" + juce::String (grView[(size_t) b].load(), 1), (int) x0, (int) r.getBottom() - 14, (int) (x1 - x0), 13, juce::Justification::centred); }
        }
    private:
        std::vector<juce::String> names; juce::AudioParameterFloat *x[3], *thr[nb], *ratio[nb], *gn[nb], *ex[nb], *att, *rel, *rms, *mix; SxBq lp[2][6], hp[2][6]; float env[nb] = {}, gdb[nb] = {}, bandSig[2][nb] = {}; std::array<std::atomic<float>, nb> grView {};
    };

    // =====================================================================================
    // MODULATION (Logic's names and controls)
    // =====================================================================================

    /** Flanger: Intensity, Rate, Feedback, Phase, Delay, Mix. */
    class FlangerFx : public StockFx
    {
    public:
        FlangerFx() : StockFx ("Flanger", juce::Colour (0xff59c3c3))
        {
            inten = add ("intensity", "Intensity", 0, 100, 60, 0, "%"); rt = add ("rate", "Rate", 0.02f, 10, 0.25f, 1, "Hz"); fb = add ("feedback", "Feedback", -95, 95, 50, 0, "%"); phase = add ("phase", "Phase", 0, 180, 90, 0, "deg");
            dly = add ("delay", "Delay", 0.1f, 10, 1.5f, 2, "ms"); mix = add ("mix", "Mix", 0, 100, 50, 0, "%");
        }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& d : line) d.init ((int) (sr * 0.03) + 8); fbz[0] = fbz[1] = 0; lfo = {}; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const float base = (float) (dly->get() * 0.001 * rate), dp = base * 0.95f * inten->get() * 0.01f, f = fb->get() * 0.0095f, m = mix->get() * 0.01f, ph = phase->get() / 360.0f;
            float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i)
            { lfo.advance (rt->get(), rate); for (int c = 0; c < 2; ++c) { const float w = line[c].read (juce::jmax (1.0f, base + lfo.at (c * ph, true) * dp + dp)); line[c].write (d[c][i] + fbz[c] * f); fbz[c] = w; d[c][i] = d[c][i] * (1.0f - m * 0.5f) + w * m * 0.7f; } }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override { well (g, a); LfoScope::paint (g, a.reduced (12.0f), accent, rt->get(), inten->get() * 0.01f, phase->get() / 180.0f * 3.14159f, true); caption (g, a, "FLANGER"); }
        std::vector<std::pair<juce::String, juce::String>> factoryPresets() const override
        { return { { "Jet Plane", "intensity=85;rate=0.12;feedback=75;phase=60;delay=1;mix=60;" }, { "Gentle Flange", "intensity=40;rate=0.3;feedback=25;phase=100;delay=2.5;mix=40;" } }; }
    private:
        juce::AudioParameterFloat *inten, *rt, *fb, *phase, *dly, *mix; SxDelay line[2]; float fbz[2] = { 0, 0 }; SxLfo lfo;
    };

    /** Phaser: Intensity, Rate, Feedback, Sweep Floor / Ceiling, Order (number of stages), Phase, Mix. */
    class PhaserFx : public StockFx
    {
    public:
        PhaserFx() : StockFx ("Phaser", juce::Colour (0xffe07bbf))
        {
            inten = add ("intensity", "Intensity", 0, 100, 70, 0, "%"); rt = add ("rate", "Rate", 0.02f, 10, 0.4f, 1, "Hz"); fb = add ("feedback", "Feedback", -95, 95, 40, 0, "%");
            floorF = add ("floor", "Sweep Floor", 20, 1000, 200, 300, "Hz"); ceilF = add ("ceiling", "Sweep Ceiling", 500, 12000, 2500, 3000, "Hz"); order = add ("order", "Order", 0, 3, 1); phase = add ("phase", "Phase", 0, 180, 90, 0, "deg"); mix = add ("mix", "Mix", 0, 100, 50, 0, "%");
        }
        juce::StringArray choiceLabels() const override { return { "2 Stages", "4 Stages", "8 Stages", "12 Stages" }; }
        juce::AudioParameterFloat* choiceParam() const override { return order; }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& c : z) for (auto& v : c) v = 0; fbz[0] = fbz[1] = 0; lfo = {}; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            static const int ns[4] = { 2, 4, 8, 12 }; const int n = ns[juce::jlimit (0, 3, mode (order))]; const float f = fb->get() * 0.0095f, m = mix->get() * 0.01f, ph = phase->get() / 360.0f; const double lo = floorF->get(), hi = juce::jmax ((double) ceilF->get(), lo * 1.5);
            float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                lfo.advance (rt->get(), rate);
                for (int c = 0; c < 2; ++c)
                {
                    const float p = 0.5f + 0.5f * lfo.at (c * ph, true) * inten->get() * 0.01f; const double fc = lo * std::pow (hi / lo, (double) juce::jlimit (0.0f, 1.0f, p)), t = std::tan (juce::MathConstants<double>::pi * juce::jmin (fc, rate * 0.45) / rate); const float a = (float) ((t - 1) / (t + 1));
                    float x = d[c][i] + fbz[c] * f; for (int s = 0; s < n; ++s) { const float y = a * x + z[c][s]; z[c][s] = x - a * y; x = y; } fbz[c] = x; d[c][i] = d[c][i] * (1.0f - m * 0.5f) + x * m * 0.5f;
                }
            }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override { well (g, a); LfoScope::paint (g, a.reduced (12.0f), accent, rt->get(), inten->get() * 0.01f, phase->get() / 180.0f * 3.14159f, true); caption (g, a, "PHASER  " + juce::String (floorF->get(), 0) + " - " + juce::String (ceilF->get(), 0) + " Hz"); }
    private:
        juce::AudioParameterFloat *inten, *rt, *fb, *floorF, *ceilF, *order, *phase, *mix; float z[2][12] = {}, fbz[2] = { 0, 0 }; SxLfo lfo;
    };



    /** AutoFilter: a resonant filter swept by an LFO and/or the input's level, with Fatness and Distortion. */
    class AutoFilterFx : public StockFx
    {
    public:
        AutoFilterFx() : StockFx ("AutoFilter", juce::Colour (0xff8ecb6a))
        {
            type = add ("type", "Filter", 0, 3, 0); cutoff = add ("cutoff", "Cutoff", 20, 18000, 900, 1000, "Hz"); res = add ("resonance", "Resonance", 0, 100, 35, 0, "%"); fat = add ("fatness", "Fatness", 0, 100, 25, 0, "%");
            dist = add ("distortion", "Distortion", 0, 100, 10, 0, "%"); envA = add ("envamount", "Env Amount", -100, 100, 40, 0, "%"); envS = add ("envsens", "Env Sensitivity", 0, 100, 60, 0, "%"); lfoA = add ("lfoamount", "LFO Amount", 0, 100, 30, 0, "%");
            lfoR = add ("lforate", "LFO Rate", 0.02f, 20, 1.2f, 3, "Hz"); lfoW = add ("lfowave", "LFO Wave (0 sine, 1 tri)", 0, 1, 0); mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
        }
        juce::StringArray choiceLabels() const override { return { "Low Pass", "High Pass", "Band Pass", "Notch" }; }
        juce::AudioParameterFloat* choiceParam() const override { return type; }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& c : f) for (auto& b : c) b.reset(); env = {}; lfo = {}; cur = 900; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            static const SxBq::Type ty[4] = { SxBq::LP, SxBq::HP, SxBq::BP, SxBq::Notch }; const auto kind = ty[juce::jlimit (0, 3, mode (type))]; const float q = 0.6f + res->get() * 0.01f * 11.0f, ea = SxEnv::coef (3, rate), er = SxEnv::coef (90, rate), dr = 1.0f + dist->get() * 0.04f, fa = fat->get() * 0.01f, m = mix->get() * 0.01f;
            float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                const float e = env.tick ((d[0][i] + d[1][i]) * 0.5f, ea, er), l = lfoW->get() > 0.5f ? lfo.tri (lfoR->get(), rate) : lfo.sine (lfoR->get(), rate);
                const double oct = envA->get() * 0.01f * juce::jlimit (0.0f, 1.0f, e * (1.0f + envS->get() * 0.1f * 8.0f)) * 4.0 + l * lfoA->get() * 0.01f * 2.5; const double fc = juce::jlimit (20.0, rate * 0.45, (double) cutoff->get() * std::pow (2.0, oct)); cur += (float) (fc - cur) * 0.02f;
                if ((i & 7) == 0) for (int c = 0; c < 2; ++c) { f[c][0].set (kind, cur, q, 0, rate); f[c][1] = f[c][0]; }
                for (int c = 0; c < 2; ++c) { float x = d[c][i] * (1.0f + fa * 0.5f); x = f[c][0].tick (x); if (dist->get() > 0.5f) x = std::tanh (x * dr) / std::sqrt (dr); if (fa > 0.0f) x += 0.5f * fa * f[c][1].tick (d[c][i]); d[c][i] = d[c][i] * (1 - m) + x * m; }
            }
            shownCut.store (cur);
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); const double sr = rate > 0 ? rate : 48000.0; static const SxBq::Type ty[4] = { SxBq::LP, SxBq::HP, SxBq::BP, SxBq::Notch }; SxBq q; q.set (ty[juce::jlimit (0, 3, mode (type))], juce::jmax (20.0f, shownCut.load()), 0.6 + res->get() * 0.11, 0, sr);
            paintResponse (g, a, accent, [&] (double fr) { return q.magDb (fr, sr); }, sr, 36.0f); caption (g, a, "AUTOFILTER  " + juce::String ((int) shownCut.load()) + " Hz");
        }
    private:
        juce::AudioParameterFloat *type, *cutoff, *res, *fat, *dist, *envA, *envS, *lfoA, *lfoR, *lfoW, *mix; SxBq f[2][2]; SxEnv env; SxLfo lfo; float cur = 900; std::atomic<float> shownCut { 900 };
    };

    /** Pitch Shifter: Pitch in semitones and cents, Timbre (formants) and Mix. */
    class PitchShifterFx : public StretchFx
    {
    public:
        PitchShifterFx() : StretchFx ("Pitch Shifter", juce::Colour (0xff7bd88f))
        {
            semis = add ("semitones", "Pitch", -24, 24, 0); cents = add ("cents", "Fine", -100, 100, 0, 0, "ct"); timbre = add ("timbre", "Timbre", -12, 12, 0, 0, "st"); mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
        }
        void process (juce::AudioBuffer<float>& buf) override { st.setTransposeSemitones (semis->get() + cents->get() * 0.01f); st.setFormantSemitones (timbre->get(), false); st.setFormantBase (0.0f); runStretch (buf, mix->get() * 0.01f); }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); auto r = a.reduced (16.0f); const float shift = semis->get() + cents->get() * 0.01f; g.setColour (juce::Colours::white.withAlpha (0.1f)); g.drawLine (r.getX(), r.getCentreY(), r.getRight(), r.getCentreY());
            const float x = r.getCentreX() + juce::jlimit (-24.0f, 24.0f, shift) / 24.0f * r.getWidth() * 0.5f; g.setColour (accent); g.fillEllipse (x - 7.0f, r.getCentreY() - 7.0f, 14.0f, 14.0f); caption (g, a, (shift >= 0 ? "+" : "") + juce::String (shift, 2) + " semitones");
        }
    private:
        juce::AudioParameterFloat *semis, *cents, *timbre, *mix;
    };

}

namespace Stock
{
    /** ChromaVerb, with the controls of Logic's window: Attack, Size, Density, Decay (and Freeze), Distance, Predelay, Dry and Wet, a room type, and the Damping EQ
        (a low and a high shelf that scale how long each end of the spectrum rings). */
    class ChromaVerbFx : public StockFx
    {
    public:
        ChromaVerbFx() : StockFx ("ChromaVerb", juce::Colour (0xffe8694a))
        {
            room = add ("room", "Room Type", 0, 4, 0);
            att = add ("attack", "Attack", 0, 100, 0, 0, "%"); size = add ("size", "Size", 0, 100, 9, 0, "%"); dens = add ("density", "Density", 0, 100, 93, 0, "%"); decay = add ("decay", "Decay", 0.3f, 100, 0.69f, 3, "s");
            dist = add ("distance", "Distance", 0, 100, 21, 0, "%"); pre = add ("predelay", "Predelay", 0, 250, 2, 60, "ms"); dry = add ("dry", "Dry", 0, 100, 100, 0, "%"); wet = add ("wet", "Wet", 0, 100, 30, 0, "%");
            lowF = add ("dampLowFreq", "Damping Low Freq", 20, 1000, 300, 300, "Hz"); lowD = add ("dampLow", "Damping Low", 20, 200, 50, 0, "%"); highF = add ("dampHighFreq", "Damping High Freq", 1000, 20000, 3800, 4000, "Hz"); highD = add ("dampHigh", "Damping High", 20, 200, 70, 0, "%");
            freeze = add ("freeze", "Freeze", 0, 1, 0);
        }
        juce::StringArray choiceLabels() const override { return { "Room", "Hall", "Plate", "Chamber", "Cathedral" }; }
        juce::AudioParameterFloat* choiceParam() const override { return room; }
        int skin() const override { return 1; }
        bool faderParam (const juce::AudioParameterFloat* p) const override { return p == dry || p == wet; }
        bool knobShown (const juce::AudioParameterFloat* p) const override { return p != lowF && p != lowD && p != highF && p != highD; }
        double getTailLengthSeconds() const override { return 20.0; }
        void prepareToPlay (double sr, int) override { rate = sr; fdn.init (sr); for (auto& e : er) e.init ((int) (sr * 0.12) + 8); soft[0] = soft[1] = 0; lowSt[0] = lowSt[1] = highSt[0] = highSt[1] = 0; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            static const float roomScale[5] = { 0.7f, 1.2f, 0.9f, 1.0f, 1.8f }, roomDiff[5] = { 0.85f, 0.7f, 1.0f, 0.8f, 0.6f }; const int rm = juce::jlimit (0, 4, mode (room)); const bool fz = freeze->get() > 0.5f;
            const float sz = (0.4f + size->get() * 0.016f) * roomScale[rm], T = fz ? 900.0f : decay->get();
            // the damping EQ: below lowF the decay is scaled by lowD %, above highF by highD %. The reverb loop is damped by the shelves' average so both ends ring as the curve says.
            fdn.setParams (sz, T, juce::jlimit (0.0f, 0.95f, 1.0f - highD->get() * 0.01f * 1.1f + 0.15f), juce::jlimit (0.0f, 1.0f, dens->get() * 0.01f * roomDiff[rm]), 0.3f);
            fdn.lowDamp = juce::jlimit (0.0f, 0.9f, 1.0f - lowD->get() * 0.01f); fdn.lowHz = lowF->get();
            const float pd = (float) (pre->get() * 0.001 * rate), dr = dry->get() * 0.01f, wt = wet->get() * 0.01f, ds = dist->get() * 0.01f, sk = SxOnePole::lpCoef (20000.0 * std::pow (0.0006, att->get() * 0.01f), rate), hk = SxOnePole::lpCoef (juce::jmax (2000.0, (double) highF->get() * (1.0 - 0.7 * ds)), rate);
            static const float tapMs[6] = { 7, 13, 19, 29, 37, 47 }, tapG[6] = { 0.8f, 0.6f, 0.5f, 0.4f, 0.3f, 0.25f };
            float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                for (int c = 0; c < 2; ++c) { er[c].write (d[c][i]); soft[c] += sk * (d[c][i] - soft[c]); }
                fdn.pre[0].write (fz ? 0.0f : soft[0]); fdn.pre[1].write (fz ? 0.0f : soft[1]); float oL, oR; fdn.tick (fdn.pre[0].read (pd), fdn.pre[1].read (pd), oL, oR);
                float eL = 0, eR = 0; for (int k = 0; k < 6; ++k) { eL += er[0].read ((float) (tapMs[k] * 0.001 * rate)) * tapG[k] * ((k & 1) ? -1.0f : 1.0f); eR += er[1].read ((float) (tapMs[5 - k] * 0.001 * rate)) * tapG[k] * ((k & 1) ? 1.0f : -1.0f); }
                const float early = (1.0f - ds) * 0.35f; float wl = oL + eL * early, wr = oR + eR * early;
                highSt[0] += hk * (wl - highSt[0]); highSt[1] += hk * (wr - highSt[1]); wl = highSt[0]; wr = highSt[1];
                const float g = wt * (1.0f - 0.55f * ds) * 2.0f;
                d[0][i] = d[0][i] * dr + wl * g; d[1][i] = d[1][i] * dr + wr * g;
            }
        }
        /** Decay scale (1 = the Decay knob) at a frequency, from the damping shelves: what the orange curve in Logic's window shows. */
        float dampAt (double f) const
        {
            const float lo = lowD->get() * 0.01f, hi = highD->get() * 0.01f;
            const float wLo = 1.0f / (1.0f + (float) std::pow (f / lowF->get(), 2.0)), wHi = 1.0f - 1.0f / (1.0f + (float) std::pow (f / highF->get(), 2.0));
            return 1.0f + (lo - 1.0f) * wLo + (hi - 1.0f) * wHi;
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            juce::ColourGradient gr (juce::Colour (0xff25272b), 0, a.getY(), juce::Colour (0xff17181b), 0, a.getBottom(), false); g.setGradientFill (gr); g.fillRect (a);
            auto r = a.reduced (44.0f, 20.0f); g.setColour (juce::Colour (0xff6b6f78)); g.setFont (Theme::font (11.0f));
            for (int p = 0; p <= 4; ++p) { const float y = r.getBottom() - r.getHeight() * (float) p / 4.0f; g.setColour (juce::Colours::white.withAlpha (0.06f)); g.fillRect (r.getX(), y, r.getWidth(), 1.0f); g.setColour (juce::Colour (0xff6b6f78)); g.drawText (juce::String (p * 50) + "%", (int) a.getX() + 4, (int) y - 7, 38, 14, juce::Justification::centredRight); }
            const double fs[] = { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 };
            for (double f : fs) { const float x = r.getX() + r.getWidth() * (float) (std::log10 (f / 20.0) / 3.0); g.setColour (juce::Colours::white.withAlpha (0.05f)); g.fillRect (x, r.getY(), 1.0f, r.getHeight()); g.setColour (juce::Colour (0xff6b6f78)); g.drawText (f >= 1000 ? juce::String ((int) (f / 1000)) + "k" : juce::String ((int) f), (int) x - 16, (int) r.getBottom() + 3, 32, 13, juce::Justification::centred); }
            juce::Path p; for (int x = 0; x <= (int) r.getWidth(); x += 2) { const double f = 20.0 * std::pow (1000.0, (double) x / r.getWidth()); const float y = r.getBottom() - juce::jlimit (0.0f, 2.0f, dampAt (f)) * 0.5f * r.getHeight(); if (x == 0) p.startNewSubPath (r.getX(), y); else p.lineTo (r.getX() + (float) x, y); }
            g.setColour (accent); g.strokePath (p, juce::PathStrokeType (2.4f));
            for (int n = 0; n < 2; ++n) { const double f = n == 0 ? lowF->get() : highF->get(); const float x = r.getX() + r.getWidth() * (float) (std::log10 (f / 20.0) / 3.0), y = r.getBottom() - juce::jlimit (0.0f, 2.0f, dampAt (f)) * 0.5f * r.getHeight(); g.setColour (juce::Colour (0xffbfc2c8)); g.fillEllipse (x - 6, y - 6, 12, 12); }
            g.setColour (juce::Colour (0xff6b6f78)); g.drawText (juce::String (freeze->get() > 0.5f ? 99.0f : decay->get() * juce::jlimit (0.0f, 2.0f, dampAt (1000.0)) , 2) + " s at 1 kHz", a.reduced (10.0f, 4.0f), juce::Justification::topRight);
        }
        void displayDown (juce::Point<float> p, juce::Rectangle<float> a) override { drag = -1; auto r = a.reduced (44.0f, 20.0f); for (int n = 0; n < 2; ++n) { const double f = n == 0 ? lowF->get() : highF->get(); const float x = r.getX() + r.getWidth() * (float) (std::log10 (f / 20.0) / 3.0), y = r.getBottom() - juce::jlimit (0.0f, 2.0f, dampAt (f)) * 0.5f * r.getHeight(); if (std::hypot (p.x - x, p.y - y) < 14.0f) drag = n; } }
        void displayDrag (juce::Point<float> p, juce::Rectangle<float> a) override
        {
            if (drag < 0) return; auto r = a.reduced (44.0f, 20.0f); const double f = 20.0 * std::pow (1000.0, juce::jlimit (0.0, 1.0, (double) ((p.x - r.getX()) / r.getWidth()))); const float pct = juce::jlimit (20.0f, 200.0f, (r.getBottom() - p.y) / r.getHeight() * 200.0f);
            set (drag == 0 ? lowF : highF, (float) f); set (drag == 0 ? lowD : highD, pct);                 // dragging a node moves its frequency and its damping
        }
        void displayUp() override { drag = -1; }
        std::vector<std::pair<juce::String, juce::String>> factoryPresets() const override
        { return { { "Small Bright Room", "room=0;attack=10;size=20;density=85;decay=0.7;distance=10;predelay=4;dry=100;wet=22;dampLowFreq=200;dampLow=80;dampHighFreq=8000;dampHigh=90;freeze=0;" },
                   { "Large Hall", "room=1;attack=30;size=80;density=75;decay=4.8;distance=35;predelay=28;dry=100;wet=32;dampLowFreq=250;dampLow=60;dampHighFreq=3500;dampHigh=60;freeze=0;" },
                   { "Ambient Wash", "room=4;attack=70;size=95;density=90;decay=9;distance=55;predelay=40;dry=80;wet=50;dampLowFreq=300;dampLow=70;dampHighFreq=4000;dampHigh=55;freeze=0;" } }; }
    private:
        juce::AudioParameterFloat *room, *att, *size, *dens, *decay, *dist, *pre, *dry, *wet, *lowF, *lowD, *highF, *highD, *freeze; SxFdn fdn; SxDelay er[2]; float soft[2] = { 0, 0 }, lowSt[2] = { 0, 0 }, highSt[2] = { 0, 0 }; int drag = -1;
    };
}
