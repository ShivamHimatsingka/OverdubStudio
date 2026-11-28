#pragma once
// Dynamics, EQ and filter effects from the stock set.

namespace Stock
{
    // =====================================================================================
    // DYNAMICS
    // =====================================================================================


    /** Enveloper: raises or lowers the attack and the sustain of a sound by comparing a fast and a slow level follower. */
    class EnveloperFx : public StockFx
    {
    public:
        EnveloperFx() : StockFx ("Enveloper", juce::Colour (0xffd4893b))
        {
            att = add ("attack", "Attack", -100, 100, 30, 0, "%"); sus = add ("sustain", "Sustain", -100, 100, 0, 0, "%"); thr = add ("threshold", "Threshold", -80, 0, -60, 0, "dB");
            speed = add ("speed", "Speed", 0.2f, 10, 1, 2, "ms"); out = add ("output", "Output", -12, 12, 0, 0, "dB"); mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
        }
        void prepareToPlay (double sr, int) override { rate = sr; fast = {}; slow = {}; gdb = 0; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const float fa = SxEnv::coef (speed->get(), rate), fr = SxEnv::coef (speed->get() * 12.0f, rate), sa = SxEnv::coef (speed->get() * 25.0f, rate), sr2 = SxEnv::coef (speed->get() * 100.0f, rate);
            const float A = att->get() * 0.01f, S = sus->get() * 0.01f, T = sxDb (thr->get()), o = sxDb (out->get()), m = mix->get() * 0.01f, sm = SxEnv::coef (0.3f, rate);
            float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                const float x = (d[0][i] + d[1][i]) * 0.5f, f = fast.tick (x, fa, fr), s = slow.tick (x, sa, sr2);
                float target = 0;
                if (s > T)
                {
                    const float diff = juce::Decibels::gainToDecibels (juce::jmax (f, 1.0e-6f)) - juce::Decibels::gainToDecibels (juce::jmax (s, 1.0e-6f));   // + on the attack, - while it decays
                    target = diff > 0 ? A * juce::jmin (diff, 18.0f) * 1.0f : S * juce::jmin (-diff, 18.0f) * 1.0f;
                }
                gdb += sm * (target - gdb);
                const float gn = sxDb (juce::jlimit (-24.0f, 18.0f, gdb)) * o;
                for (int c = 0; c < 2; ++c) d[c][i] = d[c][i] * (1 - m) + d[c][i] * gn * m;
            }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); auto r = a.reduced (16.0f, 14.0f); juce::Path orig, shaped;
            for (int x = 0; x <= (int) r.getWidth(); x += 2)
            {
                const float t = (float) x / r.getWidth(), e = t < 0.08f ? t / 0.08f : std::exp (-(t - 0.08f) * 4.0f);
                const float bump = (t < 0.2f ? att->get() * 0.01f * 0.5f : 0.0f) + (t > 0.2f ? sus->get() * 0.01f * 0.6f * (t - 0.2f) * 1.5f : 0.0f);
                const float ys = r.getBottom() - juce::jlimit (0.0f, 1.0f, e * (1.0f + bump)) * r.getHeight(), yo = r.getBottom() - e * r.getHeight();
                if (x == 0) { orig.startNewSubPath (r.getX(), yo); shaped.startNewSubPath (r.getX(), ys); } else { orig.lineTo (r.getX() + (float) x, yo); shaped.lineTo (r.getX() + (float) x, ys); }
            }
            g.setColour (juce::Colours::white.withAlpha (0.25f)); g.strokePath (orig, juce::PathStrokeType (1.2f)); glowPath (g, shaped); caption (g, a, "ENVELOPE  (white = original)");
        }
    private:
        juce::AudioParameterFloat *att, *sus, *thr, *speed, *out, *mix; SxEnv fast, slow; float gdb = 0;
    };

    // =====================================================================================
    // EQ AND FILTERS
    // =====================================================================================
    /** Shared drawing of a filter chain's response on a log-frequency axis. */
    inline void paintResponse (juce::Graphics& g, juce::Rectangle<float> a, juce::Colour accent, const std::function<double (double)>& dbAt, double sr, float range = 18.0f)
    {
        auto r = a.reduced (14.0f, 12.0f);
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        for (int i = 1; i < 6; ++i) g.fillRect (r.getX() + r.getWidth() * (float) i / 6, r.getY(), 1.0f, r.getHeight());
        for (int i = 1; i < 4; ++i) g.fillRect (r.getX(), r.getY() + r.getHeight() * (float) i / 4, r.getWidth(), 1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.14f)); g.fillRect (r.getX(), r.getCentreY(), r.getWidth(), 1.0f);
        juce::Path p;
        for (int x = 0; x <= (int) r.getWidth(); x += 2)
        {
            const double f = 20.0 * std::pow (1000.0, (double) x / r.getWidth());
            const float y = r.getCentreY() - juce::jlimit (-1.0f, 1.0f, (float) (dbAt (f) / (double) range)) * r.getHeight() * 0.5f;
            if (x == 0) p.startNewSubPath (r.getX(), y); else p.lineTo (r.getX() + (float) x, y);
        }
        juce::Path fill (p); fill.lineTo (r.getRight(), r.getCentreY()); fill.lineTo (r.getX(), r.getCentreY()); fill.closeSubPath();
        g.setColour (accent.withAlpha (0.14f)); g.fillPath (fill);
        g.setColour (accent.withAlpha (0.2f)); g.strokePath (p, juce::PathStrokeType (6.0f)); g.setColour (accent.brighter (0.3f)); g.strokePath (p, juce::PathStrokeType (2.0f));
        g.setColour (juce::Colour (0xff8d919c)); g.setFont (Theme::font (9.0f, true));
        const char* labels[] = { "100", "1k", "10k" }; const double fr[] = { 100, 1000, 10000 };
        for (int i = 0; i < 3; ++i) g.drawText (labels[i], (int) (r.getX() + r.getWidth() * (float) (std::log10 (fr[i] / 20.0) / 3.0)) - 14, (int) r.getBottom() - 11, 28, 10, juce::Justification::centred);
        juce::ignoreUnused (sr);
    }

    /** Fat EQ: high-pass and low-pass filters, low and high shelves and two parametric bands. */
    class FatEqFx : public StockFx
    {
    public:
        FatEqFx() : StockFx ("Fat EQ", juce::Colour (0xff62b6e8))
        {
            hpf = add ("hpf", "High Pass", 20, 1000, 20, 100, "Hz"); lpf = add ("lpf", "Low Pass", 2000, 20000, 20000, 8000, "Hz");
            lsF = add ("lsf", "Low Shelf", 30, 800, 100, 150, "Hz"); lsG = add ("lsg", "LS Gain", -18, 18, 0, 0, "dB");
            p1F = add ("p1f", "Peak 1", 60, 8000, 400, 700, "Hz"); p1G = add ("p1g", "P1 Gain", -18, 18, 0, 0, "dB"); p1Q = add ("p1q", "P1 Q", 0.2f, 10, 1, 1, "");
            p2F = add ("p2f", "Peak 2", 200, 16000, 3000, 2000, "Hz"); p2G = add ("p2g", "P2 Gain", -18, 18, 0, 0, "dB"); p2Q = add ("p2q", "P2 Q", 0.2f, 10, 1, 1, "");
            hsF = add ("hsf", "High Shelf", 1500, 18000, 8000, 5000, "Hz"); hsG = add ("hsg", "HS Gain", -18, 18, 0, 0, "dB"); outG = add ("output", "Output", -18, 18, 0, 0, "dB");
        }
        void setup (SxBq* q, double sr) const
        {
            q[0].set (SxBq::HP, hpf->get(), 0.707, 0, sr); q[1].set (SxBq::LP, lpf->get(), 0.707, 0, sr); q[2].set (SxBq::LowShelf, lsF->get(), 0.7, lsG->get(), sr);
            q[3].set (SxBq::Peak, p1F->get(), p1Q->get(), p1G->get(), sr); q[4].set (SxBq::Peak, p2F->get(), p2Q->get(), p2G->get(), sr); q[5].set (SxBq::HighShelf, hsF->get(), 0.7, hsG->get(), sr);
        }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& c : f) for (auto& b : c) b.reset(); }
        void process (juce::AudioBuffer<float>& buf) override
        {
            SxBq tmp[6]; setup (tmp, rate); const float o = sxDb (outG->get());
            for (int c = 0; c < 2; ++c) { for (int k = 0; k < 6; ++k) { f[c][k].b0 = tmp[k].b0; f[c][k].b1 = tmp[k].b1; f[c][k].b2 = tmp[k].b2; f[c][k].a1 = tmp[k].a1; f[c][k].a2 = tmp[k].a2; }
                float* d = buf.getWritePointer (c); for (int i = 0; i < buf.getNumSamples(); ++i) { float x = d[i]; for (int k = 0; k < 6; ++k) x = f[c][k].tick (x); d[i] = x * o; } }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); const double sr = rate > 0 ? rate : 48000.0; SxBq q[6]; setup (q, sr);
            paintResponse (g, a, accent, [&] (double fr) { double s = 0; for (auto& b : q) s += b.magDb (fr, sr); return s + outG->get(); }, sr); caption (g, a, "FAT EQ");
        }
        std::vector<std::pair<juce::String, juce::String>> factoryPresets() const override
        { return { { "Vocal Presence", "hpf=90;lpf=20000;lsf=120;lsg=-2;p1f=300;p1g=-3;p1q=1.2;p2f=3500;p2g=3;p2q=1;hsf=10000;hsg=3;output=0;" }, { "Bass Heavy", "hpf=30;lpf=12000;lsf=80;lsg=5;p1f=250;p1g=-2;p1q=1;p2f=1500;p2g=1;p2q=1;hsf=8000;hsg=0;output=-1;" } }; }
    private:
        juce::AudioParameterFloat *hpf, *lpf, *lsF, *lsG, *p1F, *p1G, *p1Q, *p2F, *p2G, *p2Q, *hsF, *hsG, *outG; SxBq f[2][6];
    };


    /** Match EQ: listens to a source and a reference, then EQs the source towards the reference with a 24-band curve. */
    class MatchEqFx : public StockFx
    {
    public:
        static constexpr int nb = 24;
        MatchEqFx() : StockFx ("Match EQ", juce::Colour (0xff62b6e8))
        {
            learn = add ("learn", "Learn", 0, 2, 0); amount = add ("amount", "Apply", 0, 100, 100, 0, "%"); smooth = add ("smoothing", "Smoothing", 0, 100, 30, 0, "%");
            reset = add ("reset", "Reset (0/1)", 0, 1, 0); out = add ("output", "Output", -12, 12, 0, 0, "dB");
            for (int i = 0; i < nb; ++i) fc[i] = 40.0f * std::pow (2.0f, (float) i * 0.5f);   // 40 Hz ... ~ 66 kHz is clipped by the sample rate
        }
        juce::StringArray choiceLabels() const override { return { "Off", "Learn Source", "Learn Reference" }; }
        juce::AudioParameterFloat* choiceParam() const override { return learn; }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& c : an) for (auto& b : c) b.reset(); for (auto& c : eq) for (auto& b : c) b.reset(); for (int i = 0; i < nb; ++i) { src[i] = ref[i] = 1.0e-9f; acc[i] = 0; } srcN = refN = 0; for (int i = 0; i < nb; ++i) { gdb[i] = 0; } coefDirty = true; }
        float bandHz (int i) const { return juce::jmin (fc[i], (float) rate * 0.42f); }
        void process (juce::AudioBuffer<float>& buf) override
        {
            if (reset->get() > 0.5f) { for (int i = 0; i < nb; ++i) { src[i] = ref[i] = 1.0e-9f; gdb[i] = 0; } srcN = refN = 0; set (reset, 0.0f); coefDirty = true; }
            const int lm = mode (learn); const int n = buf.getNumSamples();
            if (lm != 0)
            {
                for (int i = 0; i < nb; ++i) { an[0][i].set (SxBq::BP, bandHz (i), 4.3, 0, rate); an[1][i] = an[0][i]; }
                float* d0 = buf.getWritePointer (0); float* d1 = buf.getWritePointer (1);
                for (int b = 0; b < nb; ++b) { float e = 0; SxBq f0 = an[0][b], f1 = an[1][b]; for (int i = 0; i < n; ++i) { const float v = f0.tick (d0[i]) + f1.tick (d1[i]); e += v * v; } an[0][b] = f0; an[1][b] = f1; acc[b] = e / (float) n; }
                auto& tgt = lm == 1 ? src : ref; int& cnt = lm == 1 ? srcN : refN;
                for (int b = 0; b < nb; ++b) tgt[b] = (tgt[b] * (float) cnt + acc[b]) / (float) (cnt + 1);
                cnt = juce::jmin (cnt + 1, 2000); coefDirty = true;
            }
            computeCurve();
            const float o = sxDb (out->get());
            for (int c = 0; c < 2; ++c) { float* d = buf.getWritePointer (c); for (int i = 0; i < n; ++i) { float x = d[i]; for (int b = 0; b < nb; ++b) if (active[b]) x = eq[c][b].tick (x); d[i] = x * o; } }
        }
        void computeCurve()
        {
            float raw[nb]; for (int b = 0; b < nb; ++b) raw[b] = (srcN > 0 && refN > 0) ? 10.0f * std::log10 (ref[b] / juce::jmax (1.0e-12f, src[b])) : 0.0f;
            // normalise so the overall level is unchanged, then smooth across bands
            float mean = 0; for (float v : raw) mean += v; mean /= (float) nb; const float sm = smooth->get() * 0.01f, ap = amount->get() * 0.01f;
            for (int b = 0; b < nb; ++b)
            {
                float v = raw[b] - mean, nbr = ((b > 0 ? raw[b - 1] : raw[b]) + (b < nb - 1 ? raw[b + 1] : raw[b])) * 0.5f - mean;
                v = v * (1 - sm) + nbr * sm; gdb[b] = juce::jlimit (-15.0f, 15.0f, v) * ap;
                active[b] = std::abs (gdb[b]) > 0.05f;
                for (int c = 0; c < 2; ++c) eq[c][b].set (SxBq::Peak, bandHz (b), 4.3, gdb[b], rate);
            }
        }
        void parameterChanged() { coefDirty = true; }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); auto r = a.reduced (14.0f, 12.0f); const int lm = mode (learn); const double sr = rate > 0 ? rate : 48000.0; juce::ignoreUnused (sr);
            auto curve = [&] (const float* v, juce::Colour c, bool relative)
            { juce::Path p; float mean = 0; if (relative) { for (int b = 0; b < nb; ++b) mean += 10.0f * std::log10 (v[b]); mean /= (float) nb; }
              for (int b = 0; b < nb; ++b) { const float db = relative ? 10.0f * std::log10 (juce::jmax (1.0e-12f, v[b])) - mean : v[b]; const float x = r.getX() + r.getWidth() * (float) b / (float) (nb - 1), y = r.getCentreY() - juce::jlimit (-1.0f, 1.0f, db / 30.0f) * r.getHeight() * 0.5f; if (b == 0) p.startNewSubPath (x, y); else p.lineTo (x, y); }
              g.setColour (c); g.strokePath (p, juce::PathStrokeType (2.0f)); };
            g.setColour (juce::Colours::white.withAlpha (0.12f)); g.fillRect (r.getX(), r.getCentreY(), r.getWidth(), 1.0f);
            if (srcN > 0) curve (src, juce::Colour (0xff62d250).withAlpha (0.8f), true);
            if (refN > 0) curve (ref, juce::Colour (0xffe8a23b).withAlpha (0.8f), true);
            curve (gdb, accent.brighter (0.3f), false);
            caption (g, a, lm == 1 ? "LEARNING SOURCE..." : lm == 2 ? "LEARNING REFERENCE..." : "green: source   orange: reference   blue: applied EQ");
        }
        // the editor calls this on any change; cheap enough to run every block when learning
        void notify() { coefDirty = true; }
        bool ready() const { return srcN > 0 && refN > 0; }
        float correctionDb (int b) const { return gdb[b]; }
    private:
        juce::AudioParameterFloat *learn, *amount, *smooth, *reset, *out; float fc[nb], src[nb], ref[nb], acc[nb], gdb[nb]; bool active[nb] = {}; int srcN = 0, refN = 0; bool coefDirty = true; SxBq an[2][nb], eq[2][nb];
    public:
        void process2() {}
        // curve parameters can change while idle, so the block re-reads them cheaply here
        void processBlock2() {}
    };
}
