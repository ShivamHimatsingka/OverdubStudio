#pragma once
// Vocoder, tracking oscillator, spectral gate and denoiser.

namespace Stock
{
    /** EVOC 20 Filterbank: a 20-band vocoder. The input (or the side chain, if one is set) shapes the 20 bands; the carrier is the side chain or an internal sawtooth. */
    class Evoc20FilterbankFx : public StockFx
    {
    public:
        static constexpr int nb = 20;
        Evoc20FilterbankFx() : StockFx ("EVOC 20 Filterbank", juce::Colour (0xff7a5cff))
        {
            lo = add ("lowfreq", "Low Freq", 60, 800, 120, 200, "Hz"); hi = add ("highfreq", "High Freq", 3000, 14000, 9000, 6000, "Hz"); formant = add ("formant", "Formant Shift", -12, 12, 0, 0, "st");
            att = add ("attack", "Attack", 0.5f, 100, 4, 10, "ms"); rel = add ("release", "Release", 5, 500, 40, 80, "ms"); res = add ("resonance", "Resonance", 2, 25, 8, 8, "");
            unv = add ("unvoiced", "Unvoiced", 0, 100, 35, 0, "%"); pitch = add ("pitch", "Carrier Pitch", 24, 96, 48, 0, "note"); level = add ("level", "Level", -12, 18, 6, 0, "dB"); mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
        }
        bool useSidechain() const override { return true; }
        void prepareToPlay (double sr, int) override { rate = sr; for (int b = 0; b < nb; ++b) { an[b].reset(); syn[b].reset(); env[b] = {}; } hp.reset(); ph = 0; seed = 12345; for (auto& e : bandEnv) e.store (0); }
        float rnd() { seed = seed * 1664525u + 1013904223u; return (float) (seed >> 8) / 8388608.0f - 1.0f; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const double fl = lo->get(), fh = juce::jmin ((double) hi->get(), rate * 0.42), sh = std::pow (2.0, formant->get() / 12.0);
            for (int b = 0; b < nb; ++b) { const double f = fl * std::pow (fh / fl, (double) b / (nb - 1)); an[b].set (SxBq::BP, f, res->get(), 0, rate); syn[b].set (SxBq::BP, juce::jmin (f * sh, rate * 0.45), res->get(), 0, rate); }
            hp.set (SxBq::HP, 5500, 0.7, 0, rate);
            const float ac = SxEnv::coef (att->get(), rate), rc = SxEnv::coef (rel->get(), rate), lv = sxDb (level->get()) * 0.25f, m = mix->get() * 0.01f, uv = unv->get() * 0.01f;
            const double f0 = 440.0 * std::pow (2.0, (pitch->get() - 69.0) / 12.0);
            float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                const float mod = (d[0][i] + d[1][i]) * 0.5f;
                float car;
                if (scL != nullptr) car = scR != nullptr ? (scL[i] + scR[i]) * 0.5f : scL[i];
                else { ph += f0 / rate; ph -= std::floor (ph); car = (float) (2.0 * ph - 1.0) * 0.8f + (float) (2.0 * std::fmod (ph * 1.004 + 0.3, 1.0) - 1.0) * 0.4f; }
                const float modSrc = scL != nullptr ? mod : mod;   // the analysis side is always the track's own signal
                float sum = 0;
                for (int b = 0; b < nb; ++b) { const float e = env[b].tick (an[b].tick (modSrc), ac, rc); sum += syn[b].tick (car) * e; if ((i & 63) == 0) bandEnv[(size_t) b].store (e); }
                const float fric = hp.tick (modSrc) * 3.0f * uv * (0.4f + 0.6f * (rnd() * 0.5f + 0.5f));
                const float wet = (sum * 3.0f + fric) * lv * 4.0f;
                d[0][i] = d[0][i] * (1 - m) + wet * m; d[1][i] = d[1][i] * (1 - m) + wet * m;
            }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); auto r = a.reduced (16.0f, 12.0f); const float w = r.getWidth() / (float) nb;
            for (int b = 0; b < nb; ++b) { const float v = juce::jlimit (0.0f, 1.0f, Theme::meterPos (bandEnv[(size_t) b].load() * 2.0f)); g.setColour (accent.withAlpha (0.25f + 0.7f * v)); g.fillRoundedRectangle (r.getX() + (float) b * w + 1.5f, r.getBottom() - juce::jmax (2.0f, v * r.getHeight()), w - 3.0f, juce::jmax (2.0f, v * r.getHeight()), 2.0f); }
            caption (g, a, scL != nullptr ? "VOCODER  (carrier: side chain)" : "VOCODER  (carrier: internal saw)");
        }
        std::vector<std::pair<juce::String, juce::String>> factoryPresets() const override
        { return { { "Classic Robot", "lowfreq=120;highfreq=9000;formant=0;attack=3;release=35;resonance=10;unvoiced=40;pitch=48;level=6;mix=100;" }, { "Chipmunk Choir", "lowfreq=200;highfreq=10000;formant=7;attack=4;release=45;resonance=8;unvoiced=30;pitch=60;level=6;mix=100;" } }; }
    private:
        juce::AudioParameterFloat *lo, *hi, *formant, *att, *rel, *res, *unv, *pitch, *level, *mix;
        SxBq an[nb], syn[nb], hp; SxEnv env[nb]; double ph = 0; uint32_t seed = 1; std::array<std::atomic<float>, nb> bandEnv {};
    };

    /** EVOC 20 TrackOscillator: follows the pitch of a monophonic input and plays a synthesizer wave at that pitch, shaped by the input's level. */
    class Evoc20TrackOscFx : public StockFx
    {
    public:
        Evoc20TrackOscFx() : StockFx ("EVOC 20 TrackOscillator", juce::Colour (0xff7a5cff))
        {
            trans = add ("transpose", "Transpose", -24, 24, 0, 0, "st"); glide = add ("glide", "Glide", 0, 500, 40, 100, "ms"); shape = add ("shape", "Wave Shape", 0, 100, 0, 0, "%");
            cutoff = add ("cutoff", "Cutoff", 200, 14000, 6000, 3000, "Hz"); res = add ("resonance", "Resonance", 0.5f, 10, 1.2f, 2, ""); noise = add ("noise", "Unvoiced Noise", 0, 100, 40, 0, "%");
            sens = add ("sensitivity", "Sensitivity", -70, -10, -45, 0, "dB"); mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
        }
        void prepareToPlay (double sr, int) override { rate = sr; lp.reset(); lpf.reset(); lpf2.reset(); ph = 0; cur = 0; est = 0; lastSign = 0; sinceCross = 0; env = {}; seed = 777; heldHz = 0; }
        float rnd() { seed = seed * 1664525u + 1013904223u; return (float) (seed >> 8) / 8388608.0f - 1.0f; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            lp.set (SxBq::LP, 1100, 0.7, 0, rate); lpf.set (SxBq::LP, cutoff->get(), res->get(), 0, rate); lpf2 = lpf;
            const float m = mix->get() * 0.01f, thr = sxDb (sens->get()), gl = glide->get() <= 0.5f ? 1.0f : 1.0f - std::exp (-1.0f / (glide->get() * 0.001f * (float) rate)), ea = SxEnv::coef (3, rate), er = SxEnv::coef (40, rate);
            const double tr = std::pow (2.0, trans->get() / 12.0); const float nz = noise->get() * 0.01f, sh = shape->get() * 0.01f;
            float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                const float x = (d[0][i] + d[1][i]) * 0.5f, e = env.tick (x, ea, er), y = lp.tick (x);
                const int sgn = y > 0.004f * 0 + (e * 0.08f) ? 1 : (y < -(e * 0.08f) ? -1 : lastSign);
                ++sinceCross;
                if (sgn == 1 && lastSign == -1)
                {
                    const double hz = rate / (double) juce::jmax (1, sinceCross);
                    if (hz > 60.0 && hz < 1100.0 && e > thr) { heldHz = heldHz <= 0 ? hz : (std::abs (hz / heldHz - 1.0) < 0.25 ? heldHz * 0.6 + hz * 0.4 : hz); voiced = true; }
                    sinceCross = 0;
                }
                if (sgn != 0) lastSign = sgn;
                if (sinceCross > (int) (rate * 0.03)) voiced = false;
                if (e < thr) voiced = false;
                const double target = (voiced ? heldHz : cur) * tr; cur += (target - cur) * gl; if (cur < 20) cur = target;
                ph += cur / rate; ph -= std::floor (ph);
                const float saw = (float) (2 * ph - 1), pulse = ph < 0.5 ? 1.0f : -1.0f, osc = saw * (1 - sh) + pulse * sh * 0.8f;
                const float sig = voiced ? osc : rnd() * nz;
                const float amp = juce::jlimit (0.0f, 1.0f, e * 6.0f);
                const float wet = lpf2.tick (lpf.tick (sig)) * amp;
                d[0][i] = d[0][i] * (1 - m) + wet * m; d[1][i] = d[1][i] * (1 - m) + wet * m;
            }
            tracked.store (voiced ? (float) (heldHz * tr) : 0.0f);
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); const float f = tracked.load();
            g.setColour (juce::Colours::white); g.setFont (Theme::font (34.0f, true));
            g.drawText (f > 0 ? juce::String (f, 1) + " Hz" : juce::String ("--"), a, juce::Justification::centred);
            if (f > 0) { const float midi = 69.0f + 12.0f * std::log2 (f / 440.0f); static const char* const nm[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; const int n = (int) std::round (midi);
                g.setColour (accent); g.setFont (Theme::font (16.0f, true)); g.drawText (juce::String (nm[((n % 12) + 12) % 12]) + juce::String (n / 12 - 1), a.withTrimmedBottom (8.0f), juce::Justification::centredBottom); }
            caption (g, a, "TRACKED PITCH");
        }
    private:
        juce::AudioParameterFloat *trans, *glide, *shape, *cutoff, *res, *noise, *sens, *mix; SxBq lp, lpf, lpf2; SxEnv env; double ph = 0, cur = 0, est = 0, heldHz = 0; int lastSign = 0, sinceCross = 0; bool voiced = false; uint32_t seed = 1; std::atomic<float> tracked { 0 };
    };

    /** Spektral Gate: a gate for every frequency bin of the spectrum, so only the parts of the sound above the threshold pass. */
    class SpektralGateFx : public StockFx
    {
    public:
        SpektralGateFx() : StockFx ("Spektral Gate", juce::Colour (0xff4fd1a5))
        {
            thr = add ("threshold", "Threshold", -90, 0, -55, 0, "dB"); red = add ("reduction", "Reduction", 0, 80, 60, 0, "dB"); att = add ("attack", "Attack", 1, 200, 8, 30, "ms"); rel = add ("release", "Release", 5, 2000, 120, 200, "ms");
            lo = add ("lowfreq", "Low Freq", 20, 5000, 20, 300, "Hz"); hi = add ("highfreq", "High Freq", 500, 20000, 20000, 5000, "Hz"); smooth = add ("smoothing", "Smoothing", 0, 100, 30, 0, "%"); mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
        }
        void prepareToPlay (double sr, int) override { rate = sr; st.init(); for (auto& c : gain) c.assign (SxStft::B, 1.0f); dry[0].init (SxStft::N + 8); dry[1].init (SxStft::N + 8); setLatencySamples (SxStft::N); for (auto& v : view) v.store (0); }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const float hopMs = (float) (SxStft::H * 1000.0 / rate), aC = 1.0f - std::exp (-hopMs / att->get()), rC = 1.0f - std::exp (-hopMs / rel->get()), floorG = sxDb (-red->get()), m = mix->get() * 0.01f, sm = smooth->get() * 0.01f;
            const int bLo = (int) (lo->get() / rate * SxStft::N), bHi = hi->get() >= 19990.0f ? SxStft::B : (int) (hi->get() / rate * SxStft::N); const float T = thr->get();
            auto frame = [&] (float* data, int c)
            {
                auto& gv = gain[(size_t) c]; std::array<float, SxStft::B> tgt {};
                for (int k = 0; k < SxStft::B; ++k)
                {
                    const float re = data[2 * k], im = data[2 * k + 1], mag = std::sqrt (re * re + im * im) / (SxStft::N / 4.0f), db = juce::Decibels::gainToDecibels (mag + 1.0e-9f);
                    tgt[(size_t) k] = (k < bLo || k > bHi || db >= T) ? 1.0f : floorG;
                    if (c == 0 && (k & 7) == 0 && k / 8 < 64) view[(size_t) (k / 8)].store (juce::jlimit (0.0f, 1.0f, (db + 90.0f) / 90.0f));
                }
                for (int k = 0; k < SxStft::B; ++k)
                {
                    const float nb = (tgt[(size_t) juce::jmax (0, k - 1)] + tgt[(size_t) juce::jmin (SxStft::B - 1, k + 1)]) * 0.5f, t = tgt[(size_t) k] * (1 - sm) + nb * sm;
                    gv[(size_t) k] += (t > gv[(size_t) k] ? aC : rC) * (t - gv[(size_t) k]);
                    data[2 * k] *= gv[(size_t) k]; data[2 * k + 1] *= gv[(size_t) k];
                }
            };
            for (int c = 0; c < 2; ++c) { float* d = buf.getWritePointer (c); for (int i = 0; i < buf.getNumSamples(); ++i) { dry[c].write (d[i]); const float w = st.tick (c, d[i], frame); d[i] = dry[c].readInt (SxStft::N - 1) * (1 - m) + w * m; } }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); auto r = a.reduced (14.0f, 12.0f); const float ty = r.getBottom() - (thr->get() + 90.0f) / 90.0f * r.getHeight();
            for (int k = 0; k < 64; ++k) { const float v = view[(size_t) k].load(), h = v * r.getHeight(), x = r.getX() + r.getWidth() * (float) k / 64.0f; const bool above = r.getBottom() - h < ty; g.setColour (above ? accent : accent.withAlpha (0.25f)); g.fillRect (x, r.getBottom() - h, r.getWidth() / 64.0f - 1.0f, h); }
            g.setColour (juce::Colour (0xffe8a23b)); g.drawLine (r.getX(), ty, r.getRight(), ty, 1.5f); caption (g, a, "SPEKTRAL GATE  (bins above the line pass)");
        }
    private:
        juce::AudioParameterFloat *thr, *red, *att, *rel, *lo, *hi, *smooth, *mix; SxStft st; std::array<std::vector<float>, 2> gain; SxDelay dry[2]; std::array<std::atomic<float>, 64> view {};
    };

    /** Denoiser: learns the spectrum of the noise (switch Learn on over a noise-only passage) and subtracts it; with no profile it follows the noise floor by itself. */
    class DenoiserFx : public StockFx
    {
    public:
        DenoiserFx() : StockFx ("Denoiser", juce::Colour (0xff4fd1a5))
        {
            learn = add ("learn", "Learn Noise (0/1)", 0, 1, 0); red = add ("reduction", "Reduction", 0, 40, 18, 0, "dB"); sens = add ("sensitivity", "Sensitivity", 0, 100, 50, 0, "%");
            smooth = add ("smoothing", "Smoothing", 0, 100, 40, 0, "%"); clear = add ("clear", "Clear Profile (0/1)", 0, 1, 0); mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
        }
        void prepareToPlay (double sr, int) override { rate = sr; st.init(); for (auto& c : gain) c.assign (SxStft::B, 1.0f); for (auto& c : noise) c.assign (SxStft::B, 0.0f); for (auto& c : floorEst) c.assign (SxStft::B, 1.0e-3f); learned = 0; dry[0].init (SxStft::N + 8); dry[1].init (SxStft::N + 8); setLatencySamples (SxStft::N); for (auto& v : view) v.store (0); }
        void process (juce::AudioBuffer<float>& buf) override
        {
            if (clear->get() > 0.5f) { for (auto& c : noise) std::fill (c.begin(), c.end(), 0.0f); learned = 0; set (clear, 0.0f); }
            const bool lrn = learn->get() > 0.5f; const float floorG = sxDb (-red->get()), m = mix->get() * 0.01f, alpha = 1.0f + sens->get() * 0.04f, sm = smooth->get() * 0.01f;
            auto frame = [&] (float* data, int c)
            {
                auto& gv = gain[(size_t) c]; auto& nz = noise[(size_t) c]; auto& fe = floorEst[(size_t) c];
                for (int k = 0; k < SxStft::B; ++k)
                {
                    const float re = data[2 * k], im = data[2 * k + 1], mag = std::sqrt (re * re + im * im) / (SxStft::N / 4.0f);
                    fe[(size_t) k] = mag < fe[(size_t) k] ? mag : fe[(size_t) k] + 0.002f * (mag - fe[(size_t) k]);       // running minimum, for when nothing was learned
                    if (lrn) nz[(size_t) k] += (mag - nz[(size_t) k]) / (float) juce::jmin (learned + 1, 200);
                    const float n = learned > 0 ? nz[(size_t) k] : fe[(size_t) k] * 1.5f;
                    float g = mag > 1.0e-9f ? std::sqrt (juce::jmax (0.0f, 1.0f - alpha * alpha * n * n / (mag * mag))) : 0.0f;
                    g = juce::jmax (floorG, g); if (lrn) g = 1.0f;
                    gv[(size_t) k] += (1.0f - sm * 0.85f) * (g - gv[(size_t) k]);
                    data[2 * k] *= gv[(size_t) k]; data[2 * k + 1] *= gv[(size_t) k];
                    if (c == 0 && (k & 7) == 0 && k / 8 < 64) view[(size_t) (k / 8)].store (juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (n + 1.0e-9f) + 90.0f) / 90.0f));
                }
            };
            for (int c = 0; c < 2; ++c) { float* d = buf.getWritePointer (c); for (int i = 0; i < buf.getNumSamples(); ++i) { dry[c].write (d[i]); const float w = st.tick (c, d[i], frame); d[i] = dry[c].readInt (SxStft::N - 1) * (1 - m) + w * m; } }
            if (lrn) learned = juce::jmin (learned + buf.getNumSamples() / SxStft::H + 1, 100000);
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); auto r = a.reduced (14.0f, 12.0f);
            for (int k = 0; k < 64; ++k) { const float v = view[(size_t) k].load(), h = v * r.getHeight(); g.setColour (accent.withAlpha (0.8f)); g.fillRect (r.getX() + r.getWidth() * (float) k / 64.0f, r.getBottom() - h, r.getWidth() / 64.0f - 1.0f, h); }
            caption (g, a, learn->get() > 0.5f ? "LEARNING NOISE..." : learned > 0 ? "NOISE PROFILE (learned)" : "NOISE FLOOR (automatic)");
        }
    private:
        juce::AudioParameterFloat *learn, *red, *sens, *smooth, *clear, *mix; SxStft st; std::array<std::vector<float>, 2> gain, noise, floorEst; int learned = 0; SxDelay dry[2]; std::array<std::atomic<float>, 64> view {};
    };
}
