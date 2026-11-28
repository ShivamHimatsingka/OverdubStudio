#pragma once
// Pitch, reverb and amp effects from the stock set.

namespace Stock
{
    /** An eight-line feedback delay network reverb core (Hadamard mixing, per-line damping, slow modulation, input diffusion). */
    struct SxFdn
    {
        static constexpr int N = 8;
        SxDelay line[N], pre[2]; SxDelay ap[3]; float apg = 0.6f; float lpz[N] = {}; float lens[N] = {}; float g[N] = {}; float damp = 0.3f, mod = 0.2f, lowDamp = 0.0f, lowHz = 300.0f; float lp2[8] = {}; double sr = 48000, ph[N] = {}; float apIn[3] = {};
        static constexpr int baseLen[N] = { 1087, 1283, 1489, 1699, 1949, 2203, 2477, 2731 };
        static constexpr int apLen[3] = { 142, 107, 379 };
        void init (double rate) { sr = rate; for (auto& l : line) l.init ((int) (rate * 0.12) + 64); for (auto& p : pre) p.init ((int) (rate * 0.31) + 8); for (int i = 0; i < 3; ++i) ap[i].init ((int) (apLen[i] * rate / 48000.0) + 16 + 8); for (int i = 0; i < N; ++i) { lpz[i] = 0; ph[i] = (double) i / N; } }
        void setParams (float size, float decaySec, float damping, float density, float modulation)
        {
            for (int i = 0; i < N; ++i) { lens[i] = baseLen[i] * size * (float) (sr / 48000.0); g[i] = std::pow (10.0f, -3.0f * lens[i] / (juce::jmax (0.1f, decaySec) * (float) sr)); }
            damp = juce::jlimit (0.02f, 1.0f, 1.0f - damping * 0.97f); apg = 0.2f + 0.55f * density; mod = modulation * 3.0f;
        }
        void tick (float inL, float inR, float& oL, float& oR)
        {
            float x = (inL + inR) * 0.5f;
            for (int i = 0; i < 3; ++i) { const float d = ap[i].read ((float) (apLen[i] * sr / 48000.0)); const float y = d - apg * x; ap[i].write (x + apg * d); x = y; }
            float y[N], s[N];
            for (int i = 0; i < N; ++i) { ph[i] += (0.07 + 0.013 * i) / sr; ph[i] -= std::floor (ph[i]); y[i] = line[i].read (lens[i] + mod * (float) std::sin (juce::MathConstants<double>::twoPi * ph[i])); lpz[i] += damp * (y[i] - lpz[i]); const float lk = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * lowHz / (float) sr); lp2[i] += lk * (lpz[i] - lp2[i]); s[i] = (lpz[i] - lowDamp * lp2[i]) * g[i]; }
            // fast Walsh-Hadamard transform, scaled to keep the loop lossless
            for (int len = 1; len < N; len <<= 1) for (int i = 0; i < N; i += len << 1) for (int j = i; j < i + len; ++j) { const float a = s[j], b = s[j + len]; s[j] = a + b; s[j + len] = a - b; }
            const float sc = 0.35355339f;
            for (int i = 0; i < N; ++i) line[i].write (x * ((i & 1) ? -0.5f : 0.5f) * 0.7f + s[i] * sc);
            oL = oR = 0; for (int i = 0; i < N; ++i) { if (i & 1) oR += y[i]; else oL += y[i]; if (i % 3 == 0) oL -= y[i] * 0.5f; else oR -= y[i] * 0.0f; }
            oL *= 0.45f; oR *= 0.45f;
        }
    };

    /** PlatinumVerb: a smooth, dense plate-style reverb with pre-delay, size, decay, damping, density, modulation and filtered, widened output. */
    class PlatinumVerbFx : public StockFx
    {
    public:
        PlatinumVerbFx() : StockFx ("PlatinumVerb", juce::Colour (0xffb7c0cc))
        {
            pre = add ("predelay", "Pre-Delay", 0, 250, 15, 60, "ms"); size = add ("size", "Size", 0.4f, 2.0f, 1.0f, 1.0f, ""); decay = add ("decay", "Decay", 0.2f, 20, 2.4f, 3, "s"); damp = add ("damping", "Damping", 0, 100, 40, 0, "%");
            dens = add ("density", "Density", 0, 100, 70, 0, "%"); modl = add ("modulation", "Modulation", 0, 100, 30, 0, "%"); lc = add ("lowcut", "Low Cut", 20, 1000, 80, 200, "Hz"); hc = add ("highcut", "High Cut", 1000, 20000, 12000, 6000, "Hz");
            wid = add ("stereo", "Stereo", 0, 200, 100, 100, "%"); mix = add ("mix", "Mix", 0, 100, 25, 0, "%");
        }
        double getTailLengthSeconds() const override { return 20.0; }
        void prepareToPlay (double sr, int) override { rate = sr; fdn.init (sr); for (auto& f : hp) f.reset(); for (auto& f : lpf) f.reset(); }
        void process (juce::AudioBuffer<float>& buf) override
        {
            fdn.setParams (size->get(), decay->get(), damp->get() * 0.01f, dens->get() * 0.01f, modl->get() * 0.01f);
            for (int c = 0; c < 2; ++c) { hp[c].set (SxBq::HP, lc->get(), 0.707, 0, rate); lpf[c].set (SxBq::LP, hc->get(), 0.707, 0, rate); }
            const float pd = (float) (pre->get() * 0.001 * rate), m = mix->get() * 0.01f, w = wid->get() * 0.01f;
            float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                fdn.pre[0].write (d[0][i]); fdn.pre[1].write (d[1][i]); float oL, oR; fdn.tick (fdn.pre[0].read (pd), fdn.pre[1].read (pd), oL, oR);
                oL = lpf[0].tick (hp[0].tick (oL)); oR = lpf[1].tick (hp[1].tick (oR)); const float mid = (oL + oR) * 0.5f, side = (oL - oR) * 0.5f * w;
                d[0][i] = d[0][i] * (1 - m * 0.4f) + (mid + side) * m * 1.6f; d[1][i] = d[1][i] * (1 - m * 0.4f) + (mid - side) * m * 1.6f;
            }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); auto r = a.reduced (16.0f, 14.0f); const float T = decay->get(), pd = pre->get() * 0.001f; juce::Path p; const float span = juce::jmax (1.0f, T * 1.2f);
            for (int x = 0; x <= (int) r.getWidth(); x += 2) { const float t = (float) x / r.getWidth() * span; const float lv = t < pd ? 0.0f : std::exp (-6.9f * (t - pd) / T); const float y = r.getBottom() - lv * r.getHeight(); if (x == 0) p.startNewSubPath (r.getX(), y); else p.lineTo (r.getX() + (float) x, y); }
            glowPath (g, p); caption (g, a, "DECAY  " + juce::String (T, 1) + " s");
        }
        std::vector<std::pair<juce::String, juce::String>> factoryPresets() const override
        { return { { "Bright Plate", "predelay=10;size=0.8;decay=1.6;damping=20;density=85;modulation=25;lowcut=120;highcut=16000;stereo=120;mix=22;" }, { "Dark Hall", "predelay=30;size=1.6;decay=5.5;damping=65;density=70;modulation=35;lowcut=60;highcut=6000;stereo=130;mix=30;" }, { "Tight Room", "predelay=2;size=0.5;decay=0.6;damping=45;density=90;modulation=10;lowcut=100;highcut=10000;stereo=90;mix=18;" } }; }
    private:
        juce::AudioParameterFloat *pre, *size, *decay, *damp, *dens, *modl, *lc, *hc, *wid, *mix; SxFdn fdn; SxBq hp[2], lpf[2];
    };

    /** EnVerb: a reverb whose tail is shaped by an envelope (attack, hold, release) that restarts on every note, so it can swell in or be cut short. */
    class EnVerbFx : public StockFx
    {
    public:
        EnVerbFx() : StockFx ("EnVerb", juce::Colour (0xffb7c0cc))
        {
            pre = add ("predelay", "Pre-Delay", 0, 250, 0, 60, "ms"); size = add ("size", "Size", 0.4f, 2.0f, 1.0f, 1.0f, ""); decay = add ("decay", "Decay", 0.2f, 12, 3, 3, "s"); att = add ("attack", "Attack", 0, 1000, 80, 150, "ms");
            hold = add ("hold", "Hold", 0, 2000, 300, 300, "ms"); rel = add ("release", "Release", 10, 3000, 600, 500, "ms"); thr = add ("threshold", "Trigger", -70, 0, -35, 0, "dB"); damp = add ("damping", "Damping", 0, 100, 40, 0, "%"); mix = add ("mix", "Mix", 0, 100, 40, 0, "%");
        }
        double getTailLengthSeconds() const override { return 12.0; }
        void prepareToPlay (double sr, int) override { rate = sr; fdn.init (sr); stage = 3; level = 0; tcount = 0; env = {}; armed = true; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            fdn.setParams (size->get(), decay->get(), damp->get() * 0.01f, 0.8f, 0.3f);
            const float pd = (float) (pre->get() * 0.001 * rate), m = mix->get() * 0.01f, ea = SxEnv::coef (2, rate), er = SxEnv::coef (40, rate), T = sxDb (thr->get());
            const int aS = (int) (att->get() * 0.001 * rate), hS = (int) (hold->get() * 0.001 * rate), rS = (int) (rel->get() * 0.001 * rate);
            float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                const float e = env.tick ((d[0][i] + d[1][i]) * 0.5f, ea, er);
                if (e > T && armed) { stage = 0; tcount = 0; armed = false; } else if (e < T * 0.5f) armed = true;
                switch (stage) { case 0: level = aS > 0 ? (float) tcount / (float) aS : 1.0f; if (++tcount >= aS) { stage = 1; tcount = 0; level = 1; } break; case 1: if (++tcount >= hS) { stage = 2; tcount = 0; } break; case 2: level = rS > 0 ? 1.0f - (float) tcount / (float) rS : 0.0f; if (++tcount >= rS) { stage = 3; level = 0; } break; default: level = 0; }
                fdn.pre[0].write (d[0][i]); fdn.pre[1].write (d[1][i]); float oL, oR; fdn.tick (fdn.pre[0].read (pd), fdn.pre[1].read (pd), oL, oR);
                d[0][i] += oL * level * m * 2.0f; d[1][i] += oR * level * m * 2.0f;
            }
            curLevel.store (level);
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); auto r = a.reduced (16.0f, 14.0f); const float A = att->get(), H = hold->get(), R = rel->get(), tot = juce::jmax (1.0f, A + H + R); juce::Path p; p.startNewSubPath (r.getX(), r.getBottom());
            p.lineTo (r.getX() + r.getWidth() * A / tot, r.getY()); p.lineTo (r.getX() + r.getWidth() * (A + H) / tot, r.getY()); p.lineTo (r.getRight(), r.getBottom()); glowPath (g, p);
            g.setColour (accent); g.fillEllipse (r.getX() + r.getWidth() * 0.0f - 4.0f, r.getBottom() - curLevel.load() * r.getHeight() - 4.0f, 8.0f, 8.0f); caption (g, a, "REVERB ENVELOPE");
        }
    private:
        juce::AudioParameterFloat *pre, *size, *decay, *att, *hold, *rel, *thr, *damp, *mix; SxFdn fdn; SxEnv env; int stage = 3, tcount = 0; float level = 0; bool armed = true; std::atomic<float> curLevel { 0 };
    };

    // =====================================================================================
    // PITCH (built on the time-stretch engine)
    // =====================================================================================
    /** Shared plumbing: runs the stretch engine with a time-aligned dry signal. */
    class StretchFx : public StockFx
    {
    public:
        using StockFx::StockFx;
        void prepareToPlay (double sr, int block) override
        {
            rate = sr; maxBlock = juce::jmax (64, block); st.presetDefault (2, (float) sr); lat = st.inputLatency() + st.outputLatency(); setLatencySamples (lat);
            dryDelay.assign (2, std::vector<float> ((size_t) lat + (size_t) maxBlock + 8, 0.0f)); dryPos = 0; for (auto& v : outTmp) v.assign ((size_t) maxBlock, 0.0f); analysis.assign (2048, 0.0f); fill = 0;
        }
    protected:
        /** Runs the engine over the block and mixes (wet 0..1) with the delayed dry signal. */
        void runStretch (juce::AudioBuffer<float>& buf, float wet)
        {
            const int n = buf.getNumSamples(); if (n > (int) outTmp[0].size()) for (auto& v : outTmp) v.assign ((size_t) n, 0.0f);
            const size_t len = dryDelay[0].size(); std::vector<std::vector<float>> dry (2, std::vector<float> ((size_t) n));
            for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) { dryDelay[(size_t) c][(dryPos + (size_t) i) % len] = buf.getSample (c, i); dry[(size_t) c][(size_t) i] = dryDelay[(size_t) c][(dryPos + (size_t) i + len - (size_t) lat) % len]; }
            dryPos = (dryPos + (size_t) n) % len;
            const float* in[2] = { buf.getReadPointer (0), buf.getReadPointer (1) }; float* out[2] = { outTmp[0].data(), outTmp[1].data() }; st.process (in, n, out, n);
            for (int c = 0; c < 2; ++c) { float* d = buf.getWritePointer (c); for (int i = 0; i < n; ++i) d[i] = dry[(size_t) c][(size_t) i] * (1 - wet) + outTmp[(size_t) c][(size_t) i] * wet; }
        }
        /** Feeds the pitch tracker; returns true when a new estimate was made (hz 0 = unvoiced). */
        bool track (const juce::AudioBuffer<float>& buf, float& hz, float thresholdLin)
        {
            bool got = false; const float* l = buf.getReadPointer (0); const float* r = buf.getReadPointer (1); float pk = 0;
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                analysis[(size_t) fill++] = (l[i] + r[i]) * 0.5f; pk = juce::jmax (pk, std::abs (analysis[(size_t) fill - 1]));
                if (fill >= (int) analysis.size()) { float conf = 0; const float f = pk > thresholdLin ? sxYin (analysis.data(), (int) analysis.size(), rate, conf) : 0.0f; hz = (f > 0 && conf > 0.55f) ? f : 0.0f; got = true; std::copy (analysis.begin() + 1024, analysis.end(), analysis.begin()); fill = 1024; pk = 0; }
            }
            return got;
        }
        signalsmith::stretch::SignalsmithStretch<float> st; std::array<std::vector<float>, 2> outTmp; std::vector<std::vector<float>> dryDelay; size_t dryPos = 0; int maxBlock = 512, lat = 0, fill = 0; std::vector<float> analysis;
    };

    /** Pitch Correction: finds the pitch of a monophonic voice and moves it to the nearest note of the chosen scale, at the chosen speed. */
    class PitchCorrectionFx : public StretchFx
    {
    public:
        PitchCorrectionFx() : StretchFx ("Pitch Correction", juce::Colour (0xff62d2a2))
        {
            scale = add ("scale", "Scale", 0, 5, 0); key = add ("key", "Key (0 = C)", 0, 11, 0); resp = add ("response", "Response", 1, 600, 60, 100, "ms"); detune = add ("detune", "Detune", -50, 50, 0, 0, "ct");
            sens = add ("sensitivity", "Sensitivity", -70, -20, -50, 0, "dB"); mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
        }
        juce::StringArray choiceLabels() const override { return { "Chromatic", "Major", "Minor", "Pentatonic", "Dorian", "Blues" }; }
        juce::AudioParameterFloat* choiceParam() const override { return scale; }
        bool inScale (int pc) const
        {
            static const int S[6][12] = { { 1,1,1,1,1,1,1,1,1,1,1,1 }, { 1,0,1,0,1,1,0,1,0,1,0,1 }, { 1,0,1,1,0,1,0,1,1,0,1,0 }, { 1,0,1,0,1,0,0,1,0,1,0,0 }, { 1,0,1,1,0,1,0,1,0,1,1,0 }, { 1,0,0,1,0,1,1,1,0,0,1,0 } };
            return S[juce::jlimit (0, 5, mode (scale))][((pc - (int) std::round (key->get())) % 12 + 12) % 12] != 0;
        }
        float nearestNote (float midi) const { float best = std::round (midi); float bd = 1.0e9f; for (int n = (int) std::floor (midi) - 6; n <= (int) std::floor (midi) + 7; ++n) if (inScale (((n % 12) + 12) % 12)) { const float dd = std::abs ((float) n - midi); if (dd < bd) { bd = dd; best = (float) n; } } return best; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            float hz = 0; if (track (buf, hz, sxDb (sens->get()))) { if (hz > 0) { const float midi = 69.0f + 12.0f * std::log2 (hz / 440.0f); target = nearestNote (midi) - midi; detected.store (midi); } else target = 0; }
            const float blockMs = (float) buf.getNumSamples() * 1000.0f / (float) rate, k = 1.0f - std::exp (-blockMs / juce::jmax (1.0f, resp->get())); corr += k * (target - corr);
            st.setTransposeSemitones (corr + detune->get() * 0.01f); st.setFormantFactor (1.0f, true); st.setFormantBase (200.0f / (float) rate);
            runStretch (buf, mix->get() * 0.01f); applied.store (corr);
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); const float m = detected.load(); static const char* const nm[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            g.setColour (juce::Colours::white); g.setFont (Theme::font (36.0f, true)); g.drawText (m > 0 ? juce::String (nm[(((int) std::round (m)) % 12 + 12) % 12]) : juce::String ("--"), a.withTrimmedBottom (30.0f), juce::Justification::centred);
            g.setColour (accent); g.setFont (Theme::font (13.0f, true)); g.drawText ("correction " + juce::String (applied.load(), 2) + " st", a.withTop (a.getBottom() - 28.0f), juce::Justification::centred);
            auto r = a.reduced (16.0f).withHeight (10.0f).translated (0, 6); for (int pc = 0; pc < 12; ++pc) { const bool on = inScale (pc); g.setColour (on ? accent : juce::Colours::white.withAlpha (0.1f)); g.fillRoundedRectangle (r.getX() + r.getWidth() * (float) pc / 12.0f + 1, r.getY(), r.getWidth() / 12.0f - 2, r.getHeight(), 2.0f); }
        }
        std::vector<std::pair<juce::String, juce::String>> factoryPresets() const override
        { return { { "Natural", "scale=0;key=0;response=120;detune=0;sensitivity=-50;mix=100;" }, { "Hard Tune (Major)", "scale=1;key=0;response=1;detune=0;sensitivity=-50;mix=100;" } }; }
    private:
        juce::AudioParameterFloat *scale, *key, *resp, *detune, *sens, *mix; float target = 0, corr = 0; std::atomic<float> detected { 0 }, applied { 0 };
    };

    /** Vocal Transformer: changes the pitch and, independently, the formants of a voice. */
    class VocalTransformerFx : public StretchFx
    {
    public:
        VocalTransformerFx() : StretchFx ("Vocal Transformer", juce::Colour (0xffe36ca0))
        {
            pitch = add ("pitch", "Pitch", -24, 24, 0, 0, "st"); fine = add ("fine", "Fine", -100, 100, 0, 0, "ct"); formant = add ("formant", "Formant", -24, 24, 0, 0, "st"); mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
        }
        void process (juce::AudioBuffer<float>& buf) override { st.setTransposeSemitones (pitch->get() + fine->get() * 0.01f); st.setFormantSemitones (formant->get(), false); st.setFormantBase (0.0f); runStretch (buf, mix->get() * 0.01f); }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); auto r = a.reduced (24.0f, 18.0f); g.setColour (juce::Colours::white.withAlpha (0.1f)); g.drawLine (r.getCentreX(), r.getY(), r.getCentreX(), r.getBottom()); g.drawLine (r.getX(), r.getCentreY(), r.getRight(), r.getCentreY());
            const float x = r.getCentreX() + pitch->get() / 24.0f * r.getWidth() * 0.5f, y = r.getCentreY() - formant->get() / 24.0f * r.getHeight() * 0.5f; g.setColour (accent); g.fillEllipse (x - 8, y - 8, 16, 16);
            caption (g, a, "PITCH (across) / FORMANT (up)");
        }
        std::vector<std::pair<juce::String, juce::String>> factoryPresets() const override
        { return { { "Deep Voice", "pitch=-5;fine=0;formant=-6;mix=100;" }, { "Child", "pitch=4;fine=0;formant=7;mix=100;" }, { "Gender Swap (up)", "pitch=0;fine=0;formant=5;mix=100;" } }; }
    private:
        juce::AudioParameterFloat *pitch, *fine, *formant, *mix;
    };

    // =====================================================================================
    // AMPS
    // =====================================================================================
    /** Amp Designer: preamp, tone stack, power amp and cabinet (with microphone position). Six amp voicings and six cabinets. */
    class AmpDesignerFx : public StockFx
    {
    public:
        AmpDesignerFx() : StockFx ("Amp Designer", juce::Colour (0xffd9742e))
        {
            model = add ("model", "Amp Model", 0, 5, 1); gain = add ("gain", "Gain", 0, 10, 5, 5, ""); bass = add ("bass", "Bass", 0, 10, 5, 5, ""); mid = add ("mid", "Mid", 0, 10, 5, 5, ""); treb = add ("treble", "Treble", 0, 10, 5, 5, "");
            pres = add ("presence", "Presence", 0, 10, 4, 5, ""); master = add ("master", "Master", 0, 10, 5, 5, ""); cab = add ("cabinet", "Cabinet", 0, 5, 2); mic = add ("mic", "Mic Position", 0, 100, 25, 0, "%"); out = add ("output", "Output", -24, 12, 0, 0, "dB");
        }
        juce::StringArray choiceLabels() const override { return { "Clean", "Crunch", "Brit Stack", "Modern", "Boutique", "Fuzz Box" }; }
        juce::AudioParameterFloat* choiceParam() const override { return model; }
        struct Voicing { float preDb, bias, midHz, midQ, bright, powerDrive; };
        static const Voicing& voicing (int m) { static const Voicing v[6] = { { 6, 0.0f, 500, 0.7f, 0.2f, 0.6f }, { 14, 0.15f, 650, 0.8f, 0.1f, 1.0f }, { 22, 0.2f, 800, 0.9f, 0.3f, 1.4f }, { 30, 0.1f, 450, 1.1f, 0.0f, 1.8f }, { 12, 0.3f, 550, 0.6f, 0.25f, 0.8f }, { 36, 0.35f, 1000, 1.2f, 0.0f, 2.2f } }; return v[juce::jlimit (0, 5, m)]; }
        struct Cab { float hp, peakHz, peakDb, dipHz, dipDb, topHz, topDb, lp; };
        static const Cab& cabinet (int c) { static const Cab v[6] = { { 90, 120, 3, 500, -2, 3000, 4, 5500 }, { 80, 100, 4, 800, -2, 2200, 3, 6000 }, { 70, 90, 5, 400, -3, 2500, 4, 5000 }, { 110, 200, 2, 600, -2, 4000, 5, 6500 }, { 100, 150, 1, 1000, -1, 5000, 4, 7500 }, { 20, 100, 0, 1000, 0, 4000, 0, 20000 } }; return v[juce::jlimit (0, 5, c)]; }
        void setup (SxBq q[12], double sr) const
        {
            const auto& v = voicing (mode (model)); const auto& cb = cabinet ((int) std::round (cab->get()));
            q[0].set (SxBq::HP, 70, 0.707, 0, sr); q[1].set (SxBq::LowShelf, 110, 0.7, (bass->get() - 5.0f) * 2.6f, sr); q[2].set (SxBq::Peak, v.midHz, v.midQ, (mid->get() - 5.0f) * 2.6f, sr);
            q[3].set (SxBq::HighShelf, 3200, 0.7, (treb->get() - 5.0f) * 2.6f + v.bright * 6.0f, sr); q[4].set (SxBq::HighShelf, 5200, 0.7, (pres->get() - 5.0f) * 2.0f, sr);
            q[5].set (SxBq::HP, cb.hp, 0.707, 0, sr); q[6].set (SxBq::Peak, cb.peakHz, 1.0, cb.peakDb, sr); q[7].set (SxBq::Peak, cb.dipHz, 1.2, cb.dipDb, sr); q[8].set (SxBq::Peak, cb.topHz, 1.4, cb.topDb, sr);
            const float edge = mic->get() * 0.01f; q[9].set (SxBq::LP, cb.lp * (1.0f - 0.35f * edge), 0.8, 0, sr); q[10].set (SxBq::LP, cb.lp * 1.15f * (1.0f - 0.35f * edge), 0.6, 0, sr); q[11].set (SxBq::HighShelf, 3500, 0.7, -9.0f * edge, sr);
            if ((int) std::round (cab->get()) == 5) for (int i = 5; i < 12; ++i) q[i] = SxBq();
        }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& c : f) for (auto& b : c) b.reset(); dc[0] = dc[1] = 0; }
        float preamp (float x, const Voicing& v, float pre) const { const float y = x * pre; return std::tanh (y + v.bias) - std::tanh (v.bias) + (v.bias > 0.25f ? 0.1f * std::tanh (3 * y) : 0.0f); }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const auto& v = voicing (mode (model)); SxBq q[12]; setup (q, rate); for (int c = 0; c < 2; ++c) for (int k = 0; k < 12; ++k) { auto& t = f[c][k]; t.b0 = q[k].b0; t.b1 = q[k].b1; t.b2 = q[k].b2; t.a1 = q[k].a1; t.a2 = q[k].a2; }
            const float pre = sxDb (v.preDb * (0.15f + gain->get() * 0.095f)), pwr = 1.0f + master->get() * 0.25f * v.powerDrive, o = sxDb (out->get()) * 0.5f;
            for (int c = 0; c < 2; ++c) { float* d = buf.getWritePointer (c); for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                float x = f[c][0].tick (d[i]); x = preamp (x, v, pre); dc[c] += 0.0008f * (x - dc[c]); x -= dc[c];
                x = f[c][1].tick (x); x = f[c][2].tick (x); x = f[c][3].tick (x); x = std::tanh (x * pwr) / std::sqrt (pwr); x = f[c][4].tick (x);
                for (int k = 5; k < 12; ++k) x = f[c][k].tick (x);
                d[i] = x * o * (1.2f + master->get() * 0.1f); } }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); const double sr = rate > 0 ? rate : 48000.0; SxBq q[12]; setup (q, sr);
            paintResponse (g, a, accent, [&] (double fr) { double s = 0; for (auto& b : q) s += b.magDb (fr, sr); return s * 0.6; }, sr, 30.0f); caption (g, a, "TONE STACK + CABINET");
        }
        std::vector<std::pair<juce::String, juce::String>> factoryPresets() const override
        { return { { "Sparkling Clean", "model=0;gain=3;bass=5;mid=5;treble=6;presence=5;master=5;cabinet=1;mic=20;output=0;" }, { "Classic Crunch", "model=1;gain=6;bass=5;mid=6;treble=5;presence=4;master=5;cabinet=2;mic=25;output=0;" }, { "High Gain Stack", "model=3;gain=8;bass=6;mid=4;treble=6;presence=5;master=6;cabinet=2;mic=30;output=-2;" } }; }
    private:
        juce::AudioParameterFloat *model, *gain, *bass, *mid, *treb, *pres, *master, *cab, *mic, *out; SxBq f[2][12]; float dc[2] = { 0, 0 };
    };

    /** Bass Amp Designer: four bass amp voicings with a four-band tone stack, a clean low path, compression and bass cabinets. */
    class BassAmpFx : public StockFx
    {
    public:
        BassAmpFx() : StockFx ("Bass Amp Designer", juce::Colour (0xff8a5a3a))
        {
            model = add ("model", "Amp Model", 0, 3, 1); gain = add ("gain", "Gain", 0, 10, 4, 5, ""); bass = add ("bass", "Bass", 0, 10, 5, 5, ""); lmid = add ("lowmid", "Low Mid", 0, 10, 5, 5, ""); hmid = add ("highmid", "High Mid", 0, 10, 5, 5, "");
            treb = add ("treble", "Treble", 0, 10, 5, 5, ""); comp = add ("compress", "Compressor", 0, 100, 30, 0, "%"); blend = add ("blend", "Clean Low Blend", 0, 100, 60, 0, "%"); cab = add ("cabinet", "Cabinet", 0, 3, 1); master = add ("master", "Output", -24, 12, 0, 0, "dB");
        }
        juce::StringArray choiceLabels() const override { return { "Clean DI", "Vintage Tube", "Modern Slap", "Fuzz Grind" }; }
        juce::AudioParameterFloat* choiceParam() const override { return model; }
        void setup (SxBq q[8], double sr) const
        {
            q[0].set (SxBq::LowShelf, 90, 0.7, (bass->get() - 5.0f) * 3.0f, sr); q[1].set (SxBq::Peak, 400, 0.9, (lmid->get() - 5.0f) * 2.8f, sr); q[2].set (SxBq::Peak, 1400, 0.9, (hmid->get() - 5.0f) * 2.8f, sr); q[3].set (SxBq::HighShelf, 3500, 0.7, (treb->get() - 5.0f) * 3.0f, sr);
            static const float cabHz[4][3] = { { 40, 2800, 3500 }, { 45, 4500, 3500 }, { 55, 5200, 2800 }, { 35, 20000, 9000 } }; const int c = juce::jlimit (0, 3, (int) std::round (cab->get()));
            q[4].set (SxBq::HP, cabHz[c][0], 0.707, 0, sr); q[5].set (SxBq::LP, cabHz[c][1], 0.7, 0, sr); q[6].set (SxBq::Peak, cabHz[c][2] * 0.4, 1.2, c == 3 ? 0.0 : 3.0, sr); q[7].set (SxBq::LP, cabHz[c][1] * 1.2, 0.6, 0, sr);
        }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& c : f) for (auto& b : c) b.reset(); for (auto& l : lo) l.reset(); for (auto& h : hi) h.reset(); env = {}; for (auto& v : dc) v = 0; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            SxBq q[8]; setup (q, rate); for (int c = 0; c < 2; ++c) for (int k = 0; k < 8; ++k) { auto& t = f[c][k]; t.b0 = q[k].b0; t.b1 = q[k].b1; t.b2 = q[k].b2; t.a1 = q[k].a1; t.a2 = q[k].a2; }
            for (int c = 0; c < 2; ++c) { lo[c].set (SxBq::LP, 150, 0.707, 0, rate); hi[c].set (SxBq::HP, 150, 0.707, 0, rate); }
            static const float drv[4] = { 0.6f, 1.4f, 2.0f, 4.5f }; const int md = juce::jlimit (0, 3, mode (model)); const float pre = (0.5f + gain->get() * 0.35f) * drv[md], bl = blend->get() * 0.01f, o = sxDb (master->get()), cp = comp->get() * 0.01f, ea = SxEnv::coef (8, rate), er = SxEnv::coef (150, rate);
            float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                const float e = env.tick ((d[0][i] + d[1][i]) * 0.5f, ea, er); const float cg = cp > 0 && e > 0.05f ? std::pow (0.05f / e, cp * 0.6f) * (1.0f + cp * 0.6f) : 1.0f;
                for (int c = 0; c < 2; ++c)
                {
                    float x = d[c][i] * cg; const float low = lo[c].tick (x), high = hi[c].tick (x);
                    float y = md == 0 ? std::tanh (high * pre * 0.8f) : md == 1 ? std::tanh (high * pre + 0.2f) - std::tanh (0.2f) : md == 2 ? juce::jlimit (-1.0f, 1.0f, high * pre * 1.5f) * 0.8f : std::tanh (high * pre * 3.0f + 0.3f);
                    dc[c] += 0.0008f * (y - dc[c]); y -= dc[c]; x = low * bl + y * (1.0f - bl * 0.5f) + low * (1.0f - bl) * 0.3f;
                    for (int k = 0; k < 8; ++k) x = f[c][k].tick (x);
                    d[c][i] = x * o * 0.9f;
                }
            }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); const double sr = rate > 0 ? rate : 48000.0; SxBq q[8]; setup (q, sr);
            paintResponse (g, a, accent, [&] (double fr) { double s = 0; for (auto& b : q) s += b.magDb (fr, sr); return s * 0.6; }, sr, 30.0f); caption (g, a, "TONE STACK + CABINET");
        }
    private:
        juce::AudioParameterFloat *model, *gain, *bass, *lmid, *hmid, *treb, *comp, *blend, *cab, *master; SxBq f[2][8], lo[2], hi[2]; SxEnv env; float dc[2] = { 0, 0 };
    };

    /** Pedalboard: a chain of stomp boxes (compressor, overdrive, fuzz, auto-wah, chorus, phaser, tremolo, delay, spring reverb), each with an on switch and its main control. */
    class PedalboardFx : public StockFx
    {
    public:
        PedalboardFx() : StockFx ("Pedalboard", juce::Colour (0xffcf4a4a))
        {
            cOn = add ("comp_on", "Compressor", 0, 1, 1); cAmt = add ("comp", "Sustain", 0, 100, 40, 0, "%"); oOn = add ("od_on", "Overdrive", 0, 1, 1); oAmt = add ("od", "Drive", 0, 100, 40, 0, "%");
            fOn = add ("fuzz_on", "Fuzz", 0, 1, 0); fAmt = add ("fuzz", "Fuzz Amt", 0, 100, 50, 0, "%"); wOn = add ("wah_on", "Auto-Wah", 0, 1, 0); wAmt = add ("wah", "Wah Sens", 0, 100, 60, 0, "%");
            chOn = add ("chorus_on", "Chorus", 0, 1, 0); chAmt = add ("chorus", "Chorus Depth", 0, 100, 50, 0, "%"); phOn = add ("phaser_on", "Phaser", 0, 1, 0); phAmt = add ("phaser", "Phaser Depth", 0, 100, 60, 0, "%");
            tOn = add ("trem_on", "Tremolo", 0, 1, 0); tAmt = add ("trem", "Trem Depth", 0, 100, 50, 0, "%"); dOn = add ("delay_on", "Delay", 0, 1, 0); dTime = add ("delay_time", "Delay Time", 60, 1000, 380, 300, "ms"); dAmt = add ("delay", "Delay Mix", 0, 100, 30, 0, "%");
            rOn = add ("spring_on", "Spring Reverb", 0, 1, 0); rAmt = add ("spring", "Reverb Amt", 0, 100, 30, 0, "%"); level = add ("level", "Level", -24, 12, 0, 0, "dB");
        }
        double getTailLengthSeconds() const override { return 6.0; }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& d : chLine) d.init ((int) (sr * 0.04) + 8); for (auto& d : dLine) d.init ((int) (sr * 1.1) + 8); fdn.init (sr); for (auto& c : ph) for (auto& v : c) v = 0; for (auto& b : wBp) b.reset(); for (auto& b : fLp) b.reset(); for (auto& b : oHp) b.reset(); for (auto& b : oLp) b.reset(); cEnv = {}; wEnv = {}; chLfo = {}; phLfo = {}; tLfo = {}; cg = 1; wCur = 0.3f; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const bool c1 = cOn->get() > 0.5f, o1 = oOn->get() > 0.5f, f1 = fOn->get() > 0.5f, w1 = wOn->get() > 0.5f, ch1 = chOn->get() > 0.5f, p1 = phOn->get() > 0.5f, t1 = tOn->get() > 0.5f, d1 = dOn->get() > 0.5f, r1 = rOn->get() > 0.5f;
            const float cA = cAmt->get() * 0.01f, oA = oAmt->get() * 0.01f, fA = fAmt->get() * 0.01f, wA = wAmt->get() * 0.01f, chA = chAmt->get() * 0.01f, phA = phAmt->get() * 0.01f, tA = tAmt->get() * 0.01f, dA = dAmt->get() * 0.01f, rA = rAmt->get() * 0.01f, lv = sxDb (level->get());
            fdn.setParams (0.7f, 1.8f, 0.55f, 0.7f, 0.2f); const float dT = (float) (dTime->get() * 0.001 * rate), ea = SxEnv::coef (5, rate), er = SxEnv::coef (110, rate);
            for (int c = 0; c < 2; ++c) { oHp[c].set (SxBq::HP, 90, 0.707, 0, rate); oLp[c].set (SxBq::LP, 4800, 0.707, 0, rate); fLp[c].set (SxBq::LP, 3800, 0.7, 0, rate); }
            float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                float x[2] = { d[0][i], d[1][i] };
                if (c1) { const float e = cEnv.tick ((x[0] + x[1]) * 0.5f, ea, er), th = sxDb (-8.0f - 30.0f * cA), g = e > th ? std::pow (th / e, 0.75f) : 1.0f; cg += 0.02f * (g - cg); const float mk = 1.0f + cA * 2.5f; x[0] *= cg * mk; x[1] *= cg * mk; }
                if (o1) for (int c = 0; c < 2; ++c) x[c] = oLp[c].tick (std::tanh (oHp[c].tick (x[c]) * (1.0f + oA * 25.0f)) * 0.7f);
                if (f1) for (int c = 0; c < 2; ++c) x[c] = fLp[c].tick (std::tanh (x[c] * (1.0f + fA * 70.0f) + 0.15f * fA) * 0.5f);
                if (w1) { const float e = wEnv.tick ((x[0] + x[1]) * 0.5f, ea, er); wCur += 0.01f * (juce::jlimit (0.0f, 1.0f, e * wA * 5.0f) - wCur); if ((i & 15) == 0) for (int c = 0; c < 2; ++c) wBp[c].set (SxBq::BP, 350.0 * std::pow (2.0, wCur * 2.6), 4.0, 0, rate); for (int c = 0; c < 2; ++c) x[c] = wBp[c].tick (x[c]) * 3.0f + x[c] * 0.3f; }
                if (ch1) { const float l = chLfo.sine (0.8, rate); for (int c = 0; c < 2; ++c) { chLine[c].write (x[c]); x[c] = 0.5f * x[c] + 0.5f * chLine[c].read ((float) (rate * 0.012) * (1.0f + (c == 0 ? l : -l) * chA * 0.5f)); } }
                if (p1) { const float l = phLfo.tri (0.5, rate); const double fc = 400.0 * std::pow (2.0, l * phA * 2.0 + 1.0), t = std::tan (juce::MathConstants<double>::pi * juce::jlimit (30.0, rate * 0.4, fc) / rate); const float a = (float) ((t - 1) / (t + 1));
                    for (int c = 0; c < 2; ++c) { float y = x[c] + ph[c][4] * 0.45f; for (int s = 0; s < 4; ++s) { const float o = a * y + ph[c][s]; ph[c][s] = y - a * o; y = o; } ph[c][4] = y; x[c] = 0.5f * x[c] + 0.5f * y; } }
                if (t1) { const float g = 1.0f - tA * (0.5f + 0.5f * tLfo.sine (5.0, rate)); x[0] *= g; x[1] *= g; }
                if (d1) for (int c = 0; c < 2; ++c) { const float w = dLine[c].read (dT); dLine[c].write (x[c] + w * 0.4f); x[c] += w * dA; }
                if (r1) { float oL, oR; fdn.tick (x[0], x[1], oL, oR); x[0] += oL * rA * 1.5f; x[1] += oR * rA * 1.5f; }
                d[0][i] = x[0] * lv; d[1][i] = x[1] * lv;
            }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); const juce::AudioParameterFloat* ons[9] = { cOn, oOn, fOn, wOn, chOn, phOn, tOn, dOn, rOn }; const char* const nm[9] = { "COMP", "OD", "FUZZ", "WAH", "CHO", "PHA", "TRM", "DLY", "REV" }; const juce::Colour cols[9] = { juce::Colour (0xff4a90d9), juce::Colour (0xff4fb34f), juce::Colour (0xffd9a441), juce::Colour (0xff9b59b6), juce::Colour (0xff2eb8b8), juce::Colour (0xffe0609c), juce::Colour (0xffd9742e), juce::Colour (0xff3a7bd5), juce::Colour (0xff8a8f99) };
            const float w = (a.getWidth() - 28.0f) / 9.0f; for (int i = 0; i < 9; ++i) { auto r = juce::Rectangle<float> (a.getX() + 14.0f + (float) i * w + 2.0f, a.getY() + 18.0f, w - 4.0f, a.getHeight() - 36.0f); const bool on = ons[i]->get() > 0.5f;
                g.setColour (on ? cols[i] : cols[i].withAlpha (0.2f)); g.fillRoundedRectangle (r, 6.0f); g.setColour (on ? juce::Colours::white : juce::Colour (0xff8d919c)); g.setFont (Theme::font (11.0f, true)); g.drawText (nm[i], r.toNearestInt(), juce::Justification::centred);
                g.setColour (on ? juce::Colour (0xff62d250) : juce::Colour (0xff3a3d44)); g.fillEllipse (r.getCentreX() - 4.0f, r.getY() + 6.0f, 8.0f, 8.0f); }
        }
        std::vector<std::pair<juce::String, juce::String>> factoryPresets() const override
        { return { { "Blues Rig", "comp_on=1;comp=30;od_on=1;od=45;fuzz_on=0;wah_on=0;chorus_on=0;phaser_on=0;trem_on=1;trem=30;delay_on=0;spring_on=1;spring=35;level=0;" }, { "Psychedelic", "comp_on=0;od_on=0;fuzz_on=1;fuzz=60;wah_on=1;wah=70;chorus_on=0;phaser_on=1;phaser=70;trem_on=0;delay_on=1;delay_time=450;delay=40;spring_on=1;spring=30;level=-3;" } }; }
    private:
        juce::AudioParameterFloat *cOn, *cAmt, *oOn, *oAmt, *fOn, *fAmt, *wOn, *wAmt, *chOn, *chAmt, *phOn, *phAmt, *tOn, *tAmt, *dOn, *dTime, *dAmt, *rOn, *rAmt, *level;
        SxDelay chLine[2], dLine[2]; SxFdn fdn; float ph[2][5] = {}; SxBq wBp[2], fLp[2], oHp[2], oLp[2]; SxEnv cEnv, wEnv; SxLfo chLfo, phLfo, tLfo; float cg = 1, wCur = 0.3f;
    };
}
