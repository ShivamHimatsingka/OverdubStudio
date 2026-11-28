#pragma once
// Effects laid out like Logic's own windows (navy body, mint values), with the controls Logic's versions have.
// Positions are in points, measured from captures of the real plug-in windows.

namespace Stock
{
    /** Vertical level meters in the Logic look: each column has a scale of dB labels (evenly spaced) and a bar. */
    struct MeterCol { juce::String title; std::vector<float> scale; float value = 0; bool reduction = false; };
    inline void paintMeterPanel (juce::Graphics& g, juce::Rectangle<float> a, const std::vector<MeterCol>& cols)
    {
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff131c2b), a.getX(), a.getY(), juce::Colour (0xff0e1623), a.getX(), a.getBottom(), false)); g.fillRect (a);
        const float cw = a.getWidth() / (float) cols.size(); auto r = a.reduced (0.0f, 8.0f);
        for (size_t c = 0; c < cols.size(); ++c)
        {
            auto col = juce::Rectangle<float> (a.getX() + cw * (float) c, r.getY(), cw, r.getHeight());
            g.setColour (LPal::label); g.setFont (Theme::font (11.0f)); g.drawText (cols[c].title, col.withHeight (14.0f).toNearestInt(), juce::Justification::centred);
            auto sc = col.withTrimmedTop (34.0f).withTrimmedBottom (6.0f); const int n = (int) cols[c].scale.size();
            const float x = col.getX() + cw * 0.34f;
            for (int i = 0; i < n; ++i)
            {
                const float y = sc.getY() + sc.getHeight() * (float) i / (float) (n - 1); const bool zero = std::abs (cols[c].scale[(size_t) i]) < 0.01f;
                g.setColour (zero ? juce::Colour (0xffbfc8d6) : LPal::dimText); g.setFont (Theme::font (9.0f)); g.drawText (juce::String (cols[c].scale[(size_t) i], std::abs (cols[c].scale[(size_t) i] - std::round (cols[c].scale[(size_t) i])) > 0.01f ? 1 : 0), (int) (col.getX() + 2), (int) y - 6, (int) (cw * 0.34f) - 2, 12, juce::Justification::centredRight);
                g.setColour (juce::Colour (zero ? 0x55ffffff : 0x14ffffff)); g.fillRect (x + 4.0f, y, cw * 0.5f, 1.0f);
            }
            // bar: position by interpolating the value through the scale
            const float v = cols[c].value; float pos = 0.0f;
            for (int i = 0; i + 1 < n; ++i) { const float a0 = cols[c].scale[(size_t) i], a1 = cols[c].scale[(size_t) i + 1]; if ((v <= a0 && v >= a1) || (v >= a0 && v <= a1)) { pos = ((float) i + (std::abs (a1 - a0) < 1.0e-6f ? 0.0f : (v - a0) / (a1 - a0))) / (float) (n - 1); break; } if (i == 0 && ((a0 > a1 && v > a0) || (a0 < a1 && v < a0))) pos = 0.0f; if (i == n - 2) pos = ((a0 > a1 && v < a1) || (a0 < a1 && v > a1)) ? 1.0f : pos; }
            const float zeroPos = cols[c].reduction ? 0.0f : 0.0f; juce::ignoreUnused (zeroPos);
            const float yb = sc.getY() + sc.getHeight() * juce::jlimit (0.0f, 1.0f, pos);
            g.setColour (LPal::mint.withAlpha (0.85f)); if (cols[c].reduction) g.fillRect (x + 4.0f, sc.getY(), 5.0f, juce::jmax (1.0f, yb - sc.getY())); else g.fillRect (x + 4.0f, yb, 5.0f, juce::jmax (1.0f, sc.getBottom() - yb));
        }
    }

    /** The look-ahead limiter engine shared by Limiter and Adaptive Limiter: a minimum filter followed by a box average so the gain reaches the target
        exactly when the peak arrives; the release is program-dependent; optional true-peak (inter-sample) detection and DC removal. */
    struct SxLimiter
    {
        SxDelay dly[2]; std::vector<float> need, mins; int wpos = 0, boxL = 0, cap = 0, L = 8; double boxSum = 0; float relG = 1; float h[2][4] = {}, dcz[2] = {}, worst = 1;
        void init (double sr, double maxMs)
        {
            cap = (int) (sr * maxMs * 0.001) + 32; for (auto& d : dly) d.init (cap + 8); need.assign ((size_t) cap, 1.0f); mins.assign ((size_t) cap, 1.0f); wpos = 0; boxSum = 0; boxL = 0; relG = 1; L = 8;
            for (auto& v : h) for (auto& x : v) x = 0; dcz[0] = dcz[1] = 0;
        }
        int clampLook (double sr, float ms) const { return juce::jlimit (8, cap - 16, (int) std::round (ms * 0.001 * sr)); }
        /** Returns the lowest gain applied in the block (1 = no reduction). */
        float process (float* l, float* r, int n, double sr, float gainLin, float ceilLin, float relMs, float lookMs, float adaptive, bool truePeak, bool dcBlock, float softKnee)
        {
            L = clampLook (sr, lookMs);
            if (boxL != L) { boxL = L; boxSum = 0; for (int k = 0; k < L; ++k) boxSum += mins[(size_t) ((wpos - 1 - k + 2 * cap) % cap)]; }
            const float slowC = SxEnv::coef (relMs, sr), fastC = SxEnv::coef (relMs * 0.2f, sr); float* d[2] = { l, r }; float w = 1.0f;
            for (int i = 0; i < n; ++i)
            {
                float x[2] = { d[0][i], d[1][i] };
                if (dcBlock) for (int c = 0; c < 2; ++c) { dcz[c] += 0.0004f * (x[c] - dcz[c]); x[c] -= dcz[c]; }
                for (int c = 0; c < 2; ++c) { x[c] *= gainLin; h[c][0] = h[c][1]; h[c][1] = h[c][2]; h[c][2] = h[c][3]; h[c][3] = x[c]; }
                float pk = juce::jmax (std::abs (x[0]), std::abs (x[1]));
                if (truePeak) for (int c = 0; c < 2; ++c) { const float mid = (9.0f * (h[c][1] + h[c][2]) - (h[c][0] + h[c][3])) / 16.0f; pk = juce::jmax (pk, std::abs (mid)); }       // the peak between two samples
                float req = pk > ceilLin ? ceilLin / pk : 1.0f;
                if (softKnee > 0.0f && pk > ceilLin * (1.0f - 0.35f * softKnee)) { const float k0 = ceilLin * (1.0f - 0.35f * softKnee); req = (k0 + (ceilLin - k0) * std::tanh ((pk - k0) / (ceilLin - k0))) / pk; }
                need[(size_t) wpos] = req;
                float mn = 1.0f; for (int k = 0; k < L; ++k) mn = juce::jmin (mn, need[(size_t) ((wpos - k + cap) % cap)]);
                mins[(size_t) wpos] = mn; boxSum += mn - mins[(size_t) ((wpos - L + cap) % cap)];
                const float smooth = (float) (boxSum / (double) L), depth = 1.0f - smooth, k = slowC + (fastC - slowC) * juce::jlimit (0.0f, 1.0f, adaptive * (0.35f + depth * 2.0f));
                if (smooth < relG) relG = smooth; else relG += k * (smooth - relG);
                const float gn = juce::jmin (relG, smooth);
                dly[0].write (x[0]); dly[1].write (x[1]);
                d[0][i] = dly[0].readInt (L - 1) * gn; d[1][i] = dly[1].readInt (L - 1) * gn; w = juce::jmin (w, gn); if (++wpos >= cap) wpos = 0;
            }
            worst = w; return w;
        }
    };

    /** Limiter: Gain, Release, Output Level, Lookahead, Mode and True Peak Detection. */
    class LimiterFx : public StockFx
    {
    public:
        LimiterFx() : StockFx ("Limiter", juce::Colour (0xffe84a5f))
        {
            gain = add ("gain", "Gain", -20, 20, 0, 0, "dB"); rel = add ("release", "Release", 2, 2000, 250, 100, "ms"); out = add ("ceiling", "Output Level", -10, 1, 0, 0, "dB");
            look = add ("lookahead", "Lookahead", 0, 10, 5, 0, "ms"); modeP = add ("mode", "Mode", 0, 1, 0); tp = add ("truepeak", "True Peak Detection", 0, 1, 1);
        }
        juce::StringArray choiceLabels() const override { return {}; }
        void prepareToPlay (double sr, int) override { rate = sr; lim.init (sr, 12.0); setLatencySamples (lim.clampLook (sr, 5.0f)); lastL = -1; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const float ms = juce::jmax (0.2f, look->get()); const int L = lim.clampLook (rate, ms); if (L != lastL) { lastL = L; setLatencySamples (L); }
            const float w = lim.process (buf.getWritePointer (0), buf.getWritePointer (1), buf.getNumSamples(), rate, sxDb (gain->get()), sxDb (out->get()), rel->get(), ms, mode (modeP) == 0 ? 0.35f : 0.0f, tp->get() > 0.5f, false, mode (modeP) == 0 ? 0.0f : 0.5f);
            gainReductionDb = -juce::Decibels::gainToDecibels (juce::jmax (1.0e-4f, w));
        }
        juce::Point<int> logicSize() const override { return { 729, 251 }; }
        void logicLayout (std::vector<LItem>& it) override
        {
            it.push_back (LItem::panel ({ 0, 0, 299, 251 }, juce::Colour (0x00000000))); it.push_back (LItem::meters ({ 0, 0, 299, 251 }));
            it.push_back (LItem::knob (gain, { 361, 110 }, "Gain", "-20", "20", 1)); it.back().bipolar = true; it.push_back (LItem::knob (rel, { 469, 110 }, "Release", "2", "2000", 1)); it.push_back (LItem::knob (out, { 570, 110 }, "Output Level", "-10", "1", 1)); it.push_back (LItem::knob (look, { 671, 110 }, "Lookahead", "0", "10", 1));
            it.push_back (LItem::menu (modeP, { 316, 180, 90, 40 }, "Mode", { "Precision", "Classic" })); it.push_back (LItem::toggle (tp, { 424, 180, 90, 40 }, "True Peak Detection"));
        }
        void paintMeters (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            paintMeterPanel (g, a, { { "INPUT", { 20, 12, 9, 6, 3, 0, -3, -6, -9, -12, -20, -30, -60 }, juce::Decibels::gainToDecibels (inPeak.load() + 1.0e-6f) },
                                     { "REDUCTION", { 0, 1.5f, 3, 6, 9, 12, 15, 20, 25, 30, 35, 40, 50, 60 }, gainReductionDb.load(), true }, { "OUTPUT", { 0, -1.5f, -3, -6, -9, -12, -15, -20, -25, -30, -35, -40, -50, -60 }, juce::Decibels::gainToDecibels (outPeak.load() + 1.0e-6f) } });
        }
    private:
        juce::AudioParameterFloat *gain, *rel, *out, *look, *modeP, *tp; SxLimiter lim; int lastL = -1;
    };

    /** Adaptive Limiter: Gain, Out Ceiling, Lookahead, Remove DC Offset, True Peak Detection and an Optimal Lookahead helper. */
    class AdaptiveLimiterFx : public StockFx
    {
    public:
        AdaptiveLimiterFx() : StockFx ("Adaptive Limiter", juce::Colour (0xffe84a5f))
        {
            gain = add ("gain", "Gain", 0, 12, 3, 0, "dB"); ceil = add ("ceiling", "Out Ceiling", -2, 0, 0, 0, "dB"); look = add ("lookahead", "Lookahead", 20, 200, 50, 80, "ms");
            dc = add ("removedc", "Remove DC Offset", 0, 1, 1); tp = add ("truepeak", "True Peak Detection", 0, 1, 0); apply = add ("apply", "Apply Optimal Lookahead", 0, 1, 0);
        }
        void prepareToPlay (double sr, int) override { rate = sr; lim.init (sr, 215.0); lastL = -1; setLatencySamples (lim.clampLook (sr, 50.0f)); }
        void process (juce::AudioBuffer<float>& buf) override
        {
            if (apply->get() > 0.5f) { set (look, 20.0f); set (apply, 0.0f); }                                // Apply: jumps to the optimal (shortest sensible) look-ahead
            const int L = lim.clampLook (rate, look->get()); if (L != lastL) { lastL = L; setLatencySamples (L); }
            const float w = lim.process (buf.getWritePointer (0), buf.getWritePointer (1), buf.getNumSamples(), rate, sxDb (gain->get()), sxDb (ceil->get()), 160.0f, look->get(), 1.0f, tp->get() > 0.5f, dc->get() > 0.5f, 0.0f);
            gainReductionDb = -juce::Decibels::gainToDecibels (juce::jmax (1.0e-4f, w));
        }
        juce::Point<int> logicSize() const override { return { 761, 251 }; }
        void logicLayout (std::vector<LItem>& it) override
        {
            it.push_back (LItem::meters ({ 0, 0, 346, 251 }));
            it.push_back (LItem::knob (gain, { 424, 100 }, "Gain", "0", "12", 1)); it.push_back (LItem::knob (ceil, { 553, 100 }, "Out Ceiling", "-2", "0", 1)); it.push_back (LItem::knob (look, { 682, 100 }, "Lookahead", "20", "200", 0));
            it.push_back (LItem::toggle (dc, { 379, 180, 90, 50 }, "Remove DC Offset")); it.push_back (LItem::toggle (tp, { 508, 180, 90, 50 }, "True Peak Detection"));
            it.push_back (LItem::textAt ({ 612, 178, 70, 50 }, "Optimal Lookahead\n20 ms")); it.push_back (LItem::toggle (apply, { 690, 200, 70, 40 }, "Apply"));
        }
        void paintMeters (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            paintMeterPanel (g, a, { { "INPUT", { 12, 9, 6, 3, 0, -1.5f, -3, -6, -9, -12, -20, -30, -60 }, juce::Decibels::gainToDecibels (inPeak.load() + 1.0e-6f) },
                                     { "REDUCTION", { 0, 1.5f, 3, 6, 9, 12, 15, 20, 25, 30, 40, 50, 60 }, gainReductionDb.load(), true }, { "OUTPUT", { 0, -1.5f, -3, -6, -9, -12, -15, -20, -25, -30, -40, -50, -60 }, juce::Decibels::gainToDecibels (outPeak.load() + 1.0e-6f) } });
        }
    private:
        juce::AudioParameterFloat *gain, *ceil, *look, *dc, *tp, *apply; SxLimiter lim; int lastL = -1;
    };

    /** Noise Gate (or Ducker): Threshold, Reduction, Attack, Hold, Release, Hysteresis, Lookahead and a side-chain filter with a Monitor. */
    class NoiseGateFx : public StockFx
    {
    public:
        NoiseGateFx() : StockFx ("Noise Gate", juce::Colour (0xff4fb0c6))
        {
            modeP = add ("mode", "Mode", 0, 1, 0); thr = add ("threshold", "Threshold", -100, 0, -50, 0, "dB"); red = add ("reduction", "Reduction", -100, 0, -100, 0, "dB"); att = add ("attack", "Attack", 0, 100, 3, 20, "ms");
            hold = add ("hold", "Hold", 0, 1000, 40, 200, "ms"); rel = add ("release", "Release", 0, 10000, 10, 300, "ms"); hyst = add ("hysteresis", "Hysteresis", -20, 0, -3, 0, "dB"); look = add ("lookahead", "Lookahead", 0, 20, 0, 0, "ms");
            chr = add ("characteristics", "Characteristics", 0, 3, 0); mon = add ("monitor", "Monitor", 0, 1, 0); hiCut = add ("highcut", "High Cutoff", 20, 20000, 20000, 1000, "Hz"); loCut = add ("lowcut", "Low Cutoff", 20, 20000, 20, 1000, "Hz");
        }
        bool useSidechain() const override { return true; }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& f : hp) f.reset(); for (auto& f : lp) f.reset(); dly[0].init ((int) (sr * 0.03) + 8); dly[1].init ((int) (sr * 0.03) + 8); env = 0; open = false; holdLeft = 0; gdb = 0; lastL = -1; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const int c = mode (chr); hp[0].set (SxBq::HP, loCut->get(), 0.707, 0, rate); lp[0].set (SxBq::LP, juce::jmin (hiCut->get(), (float) rate * 0.45f), 0.707, 0, rate);
            const bool useHp = c == 0 || c == 2, useLp = c == 0 || c == 1;                 // Bandpass uses both, Lowpass the top cut, Highpass the bottom cut, Fullband none
            const float T = thr->get(), H = hyst->get(), maxRed = -red->get(), ac = SxEnv::coef (juce::jmax (0.05f, att->get()), rate), rc = SxEnv::coef (juce::jmax (0.05f, rel->get()), rate); const int hs = (int) (hold->get() * 0.001 * rate);
            const int L = (int) (look->get() * 0.001 * rate); if (L != lastL) { lastL = L; setLatencySamples (L); } const bool ducker = mode (modeP) == 1, mn = mon->get() > 0.5f;
            float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) }; float lastOpen = 0;
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                float det = scL != nullptr ? (scR != nullptr ? (scL[i] + scR[i]) * 0.5f : scL[i]) : (d[0][i] + d[1][i]) * 0.5f; if (useHp) det = hp[0].tick (det); if (useLp) det = lp[0].tick (det);
                env += (std::abs (det) > env ? 0.3f : 0.002f) * (std::abs (det) - env); const float db = juce::Decibels::gainToDecibels (juce::jmax (env, 1.0e-7f));
                if (! open && db > T) { open = true; holdLeft = hs; } else if (open && db < T + H) { if (holdLeft > 0) --holdLeft; else open = false; } else if (open) holdLeft = hs;
                const bool pass = ducker ? ! open : open;                                    // a gate lets sound through when open; a ducker lets it through when the trigger is quiet
                const float target = pass ? 0.0f : maxRed; gdb += (target > gdb ? rc : ac) * (target - gdb);
                for (int ch = 0; ch < 2; ++ch) { dly[ch].write (d[ch][i]); const float x = L > 0 ? dly[ch].readInt (L - 1) : d[ch][i]; d[ch][i] = mn ? det : x * sxDb (-gdb); }
                lastOpen = pass ? 1.0f : 0.0f;
            }
            gateOpen.store (lastOpen); gainReductionDb = gdb;
        }
        juce::Point<int> logicSize() const override { return { 772, 251 }; }
        void logicLayout (std::vector<LItem>& it) override
        {
            it.push_back (LItem::rule ({ 237, 0, 1, 251 })); it.push_back (LItem::rule ({ 545, 0, 1, 251 }));
            it.push_back (LItem::segment (modeP, { 67, 11, 105, 21 }, { "Gate", "Ducker" }));
            it.push_back (LItem::knob (thr, { 65, 114 }, "Threshold", "-100", "0", 0)); it.back().bipolar = false; it.push_back (LItem::knob (red, { 174, 114 }, "Reduction", "-100", "0", 0));
            it.push_back (LItem::hslider (hyst, { 35, 183, 152, 34 }, "Hysteresis", 1));
            it.push_back (LItem::display ({ 330, 8, 200, 26 }));
            it.push_back (LItem::knob (att, { 297, 114 }, "Attack", "0", "100", 0)); it.push_back (LItem::knob (hold, { 392, 114 }, "Hold", "0", "1 k", 0)); it.push_back (LItem::knob (rel, { 485, 114 }, "Release", "0", "10 k", 1));
            it.push_back (LItem::hslider (look, { 315, 183, 152, 34 }, "Lookahead", 1));
            it.push_back (LItem::menu (chr, { 580, 52, 100, 36 }, "Characteristics", { "Bandpass", "Lowpass", "Highpass", "Fullband" })); it.push_back (LItem::toggle (mon, { 680, 52, 90, 40 }, "Monitor"));
            it.push_back (LItem::hslider (hiCut, { 590, 112, 154, 34 }, "High Cutoff", 0)); it.push_back (LItem::hslider (loCut, { 590, 176, 154, 34 }, "Low Cutoff", 0));
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            const bool o = gateOpen.load() > 0.5f; g.setFont (Theme::font (13.0f)); g.setColour (LPal::label); g.drawText ("Open", a.withWidth (70.0f).toNearestInt(), juce::Justification::centredRight); g.drawText ("Close", a.withX (a.getX() + 120.0f).withWidth (60.0f).toNearestInt(), juce::Justification::centredRight);
            g.setColour (o ? LPal::mint : juce::Colour (0xff1a2330)); g.fillEllipse (a.getX() + 78.0f, a.getCentreY() - 4.0f, 8.0f, 8.0f); g.setColour (! o ? LPal::mint : juce::Colour (0xff1a2330)); g.fillEllipse (a.getX() + 184.0f, a.getCentreY() - 4.0f, 8.0f, 8.0f);
        }
    private:
        juce::AudioParameterFloat *modeP, *thr, *red, *att, *hold, *rel, *hyst, *look, *chr, *mon, *hiCut, *loCut; SxBq hp[1], lp[1]; SxDelay dly[2]; float env = 0, gdb = 0; bool open = false; int holdLeft = 0, lastL = -1; std::atomic<float> gateOpen { 0 };
    };

    /** Expander: Threshold, Ratio, Gain, Knee, Attack, Release, Auto Gain, Output Clip, Peak or RMS detection, side-chain. */
    class ExpanderFx : public StockFx
    {
    public:
        ExpanderFx() : StockFx ("Expander", juce::Colour (0xff4fb0c6))
        {
            thr = add ("threshold", "Threshold", -50, 0, -20, 0, "dB"); ratio = add ("ratio", "Ratio", 0.5f, 1, 0.8f, 0, ":1"); gn = add ("gain", "Gain", -50, 20, 0, 0, "dB"); knee = add ("knee", "Knee", 0, 10, 1, 0, "");
            att = add ("attack", "Attack", 0, 200, 0, 40, "ms"); rel = add ("release", "Release", 2, 2000, 98, 200, "ms"); autoG = add ("autogain", "Auto Gain", 0, 1, 1); clip = add ("outclip", "Output Clip", 0, 2, 0); det = add ("detector", "Mode", 0, 1, 0);
        }
        bool useSidechain() const override { return true; }
        void prepareToPlay (double sr, int) override { rate = sr; env = 0; gdb = 0; }
        float reduction (float lvDb) const
        {
            const float T = thr->get(), W = knee->get(), slope = 1.0f / juce::jmax (0.1f, ratio->get()) - 1.0f, x = T - lvDb; float red = 0;
            if (W > 0.01f && std::abs (x) < W * 0.5f) { const float t = x + W * 0.5f; red = slope * t * t / (2.0f * W); } else if (x > 0) red = slope * x;
            return juce::jmin (red, 80.0f);
        }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const float ac = SxEnv::coef (juce::jmax (0.05f, att->get()), rate), rc = SxEnv::coef (rel->get(), rate); const bool rms = mode (det) == 1, ag = autoG->get() > 0.5f; const int oc = mode (clip);
            const float makeup = sxDb (gn->get() + (ag ? -juce::jmin (0.0f, thr->get()) * (1.0f / juce::jmax (0.1f, ratio->get()) - 1.0f) * 0.1f : 0.0f));
            float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) }; float worst = 0;
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                const float s = scL != nullptr ? (scR != nullptr ? (scL[i] + scR[i]) * 0.5f : scL[i]) : (d[0][i] + d[1][i]) * 0.5f, v = rms ? s * s : std::abs (s);
                env += (v > env ? 0.4f : (rms ? 0.0008f : 0.003f)) * (v - env); const float lv = rms ? 10.0f * std::log10 (juce::jmax (env, 1.0e-12f)) : juce::Decibels::gainToDecibels (juce::jmax (env, 1.0e-6f));
                const float red = reduction (lv); gdb += (red > gdb ? rc : ac) * (red - gdb); const float g = sxDb (-gdb) * makeup; worst = juce::jmax (worst, gdb);
                for (int c = 0; c < 2; ++c) { float y = d[c][i] * g; if (oc == 1) y = std::tanh (y); else if (oc == 2) y = juce::jlimit (-1.0f, 1.0f, y); d[c][i] = y; }       // Soft / Hard keep the output under 0 dBFS; 0 = Off
            }
            gainReductionDb = worst;
        }
        juce::Point<int> logicSize() const override { return { 729, 251 }; }
        void logicLayout (std::vector<LItem>& it) override
        {
            it.push_back (LItem::meters ({ 0, 0, 299, 251 }));
            it.push_back (LItem::knob (thr, { 357, 78 }, "Threshold", "-50", "0", 1)); it.push_back (LItem::knob (ratio, { 458, 78 }, "Ratio", "0.5", "1", 2)); it.push_back (LItem::knob (gn, { 559, 78 }, "Gain", "-50", "20", 1));
            it.push_back (LItem::knob (knee, { 357, 190 }, "Knee", "", "", 1)); it.push_back (LItem::knob (att, { 458, 190 }, "Attack", "0", "200", 1)); it.push_back (LItem::knob (rel, { 559, 190 }, "Release", "2", "2000", 1));
            it.push_back (LItem::toggle (autoG, { 620, 60, 90, 44 }, "Auto Gain")); it.push_back (LItem::menu (clip, { 620, 118, 90, 40 }, "Output Clip", { "Off", "Soft", "Hard" })); it.push_back (LItem::segment (det, { 608, 215, 112, 22 }, { "Peak", "RMS" }));
        }
        void paintMeters (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            paintMeterPanel (g, a, { { "INPUT", { 12, 9, 6, 3, 0, -1.5f, -3, -6, -9, -12, -20, -30, -60 }, juce::Decibels::gainToDecibels (inPeak.load() + 1.0e-6f) },
                                     { "EXPANSION", { 30, 27, 24, 21, 18, 15, 12, 9, 7.5f, 6, 4.5f, 3, 1.5f, 0 }, gainReductionDb.load(), true }, { "OUTPUT", { 0, -1.5f, -3, -6, -9, -12, -15, -20, -25, -30, -40, -50, -60 }, juce::Decibels::gainToDecibels (outPeak.load() + 1.0e-6f) } });
        }
        bool hasDisplay() const override { return false; }
    private:
        juce::AudioParameterFloat *thr, *ratio, *gn, *knee, *att, *rel, *autoG, *clip, *det; float env = 0, gdb = 0;
    };

    /** DeEsser 2: Threshold, Max Reduction, Frequency, Relative / Absolute mode, Split / Wide range, filter shape and Filter Solo. */
    class DeEsserFx : public StockFx
    {
    public:
        DeEsserFx() : StockFx ("DeEsser", juce::Colour (0xffe0609c))
        {
            thr = add ("threshold", "Threshold", -60, 0, -9.5f, 0, "dB"); maxRed = add ("maxreduction", "Max Reduction", 0, 25, 20, 0, "dB"); freq = add ("frequency", "Frequency", 1200, 12000, 7001, 5000, "Hz");
            modeP = add ("mode", "Mode", 0, 1, 0); range = add ("range", "Range", 0, 1, 0); filt = add ("filter", "Filter", 0, 1, 1); solo = add ("filtersolo", "Filter Solo", 0, 1, 0);
        }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& c : f) for (auto& b : c) b.reset(); env = 0; avg = 0; gdb = 0; detDb = -100; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const bool presence = filt->get() < 0.5f, split = range->get() < 0.5f, relative = modeP->get() < 0.5f, so = solo->get() > 0.5f; const double fr = freq->get();
            for (int c = 0; c < 2; ++c) { f[c][0].set (presence ? SxBq::BP : SxBq::HP, fr, presence ? 1.5 : 0.707, 0, rate); f[c][1].set (SxBq::HP, fr * 0.8, 0.707, 0, rate); f[c][2].set (SxBq::LP, fr * 0.8, 0.707, 0, rate); }
            const float T = thr->get(), M = maxRed->get(), ac = SxEnv::coef (0.8f, rate), rc = SxEnv::coef (20.0f, rate); float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) }; float worst = 0;
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                const float full = (d[0][i] + d[1][i]) * 0.5f, s = f[0][0].tick (full); env += (std::abs (s) > env ? 0.2f : 0.003f) * (std::abs (s) - env); avg += 0.00012f * (std::abs (full) - avg);
                float lv = juce::Decibels::gainToDecibels (juce::jmax (env, 1.0e-7f)); if (relative) lv -= juce::Decibels::gainToDecibels (juce::jmax (avg, 1.0e-6f)) + 10.0f;     // Relative: the sibilance against the level of the voice itself
                detDb = lv; const float target = juce::jlimit (0.0f, M, (lv - T) * 0.9f); gdb += (target > gdb ? ac : rc) * (target - gdb); worst = juce::jmax (worst, gdb); const float g = sxDb (-gdb);
                for (int c = 0; c < 2; ++c) { const float x = d[c][i], hi = f[c][1].tick (x), lo = f[c][2].tick (x); d[c][i] = so ? f[c][0].tick (x) * 0.0f + s : (split ? lo + hi * g : x * g); }
            }
            gainReductionDb = worst; shownDet.store (detDb);
        }
        juce::Point<int> logicSize() const override { return { 551, 251 }; }
        void logicLayout (std::vector<LItem>& it) override
        {
            it.push_back (LItem::meters ({ 0, 0, 181, 251 }));
            it.push_back (LItem::knob (thr, { 252, 83 }, "Threshold", "-60", "0", 1)); it.back().bipolar = false; it.push_back (LItem::knob (maxRed, { 362, 83 }, "Max Reduction", "25", "0", 1)); it.push_back (LItem::knob (freq, { 477, 83 }, "Frequency", "1200", "12 k", 0));
            it.push_back (LItem::menu (modeP, { 207, 136, 90, 40 }, "Mode", { "Relative", "Absolute" })); it.push_back (LItem::segment (range, { 201, 212, 104, 20 }, { "Split", "Wide" }));
            it.push_back (LItem::segment (filt, { 330, 212, 64, 20 }, { "BP", "HS" })); it.push_back (LItem::toggle (solo, { 432, 140, 90, 50 }, "Filter Solo")); it.push_back (LItem::textAt ({ 201, 190, 104, 16 }, "Range")); it.push_back (LItem::textAt ({ 330, 190, 64, 16 }, "Filter"));
        }
        void paintMeters (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            paintMeterPanel (g, a, { { "DETECTION", { 6, 3, 0, -3, -6, -9, -12, -16, -20, -24, -30, -40, -50, -60 }, shownDet.load() }, { "REDUCTION", { 0, 1, 2, 3, 4, 5, 6, 7, 9, 12, 15, 20, 25 }, gainReductionDb.load(), true } });
        }
        bool hasDisplay() const override { return false; }
    private:
        juce::AudioParameterFloat *thr, *maxRed, *freq, *modeP, *range, *filt, *solo; SxBq f[2][3]; float env = 0, avg = 0, gdb = 0, detDb = -100; std::atomic<float> shownDet { -100 };
    };

    /** Chorus: Rate, Intensity and Mix. */
    class ChorusFx : public StockFx
    {
    public:
        ChorusFx() : StockFx ("Chorus", juce::Colour (0xff59c3c3))
        {
            rt = add ("rate", "Rate", 0, 20, 0.5f, 2, "Hz"); inten = add ("intensity", "Intensity", 0, 100, 10, 0, "%"); mix = add ("mix", "Mix", 0, 100, 30, 0, "%");
        }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& d : line) d.init ((int) (sr * 0.05) + 8); l1 = {}; l2 = {}; l2.ph = 0.3; sm[0] = sm[1] = 0; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const float base = (float) (0.011 * rate), dp = base * 0.8f * inten->get() * 0.01f, m = mix->get() * 0.01f, r2 = rt->get() * 1.35f; float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                l1.advance (rt->get(), rate); l2.advance (r2, rate);
                for (int c = 0; c < 2; ++c) { const float mod = 0.65f * l1.at (c * 0.25, false) + 0.35f * l2.at (c * 0.25, true); sm[c] += 0.4f * (mod - sm[c]); line[c].write (d[c][i]); const float w = line[c].read (juce::jmax (1.0f, base + sm[c] * dp)); d[c][i] = d[c][i] * (1.0f - m * 0.5f) + w * m * 0.75f; }
            }
        }
        juce::Point<int> logicSize() const override { return { 388, 149 }; }
        void logicLayout (std::vector<LItem>& it) override
        {
            it.push_back (LItem::knob (rt, { 82, 91 }, "Rate", "0", "20", 3)); it.push_back (LItem::knob (inten, { 195, 91 }, "Intensity", "", "", 1)); it.push_back (LItem::knob (mix, { 306, 91 }, "Mix", "", "", 0));
        }
    private:
        juce::AudioParameterFloat *rt, *inten, *mix; SxDelay line[2]; SxLfo l1, l2; float sm[2] = { 0, 0 };
    };

    /** Microphaser: Rate, Intensity and Feedback. */
    class MicrophaserFx : public StockFx
    {
    public:
        MicrophaserFx() : StockFx ("Microphaser", juce::Colour (0xffe07bbf))
        {
            rt = add ("rate", "Rate", 0, 10, 0.22f, 1, "Hz"); inten = add ("intensity", "Intensity", 0, 100, 41, 0, "%"); fb = add ("feedback", "Feedback", 0, 100, 37, 0, "%");
        }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& c : z) for (auto& v : c) v = 0; fbz[0] = fbz[1] = 0; lfo = {}; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const float f = fb->get() * 0.0092f; float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                const float lf = lfo.tri (rt->get(), rate); const double fc = juce::jlimit (30.0, rate * 0.4, 600.0 * std::pow (2.0, (double) lf * inten->get() * 0.01 * 2.2)), t = std::tan (juce::MathConstants<double>::pi * fc / rate); const float a = (float) ((t - 1.0) / (t + 1.0));
                for (int c = 0; c < 2; ++c) { float x = d[c][i] + fbz[c] * f; for (int s = 0; s < 4; ++s) { const float y = a * x + z[c][s]; z[c][s] = x - a * y; x = y; } fbz[c] = x; d[c][i] = 0.5f * d[c][i] + 0.5f * x; }
            }
        }
        juce::Point<int> logicSize() const override { return { 388, 149 }; }
        void logicLayout (std::vector<LItem>& it) override
        {
            it.push_back (LItem::knob (rt, { 89, 91 }, "Rate", "0", "10", 2)); it.push_back (LItem::knob (inten, { 200, 91 }, "Intensity", "", "", 0)); it.push_back (LItem::knob (fb, { 313, 91 }, "Feedback", "", "", 0));
        }
    private:
        juce::AudioParameterFloat *rt, *inten, *fb; float z[2][4] = {}, fbz[2] = { 0, 0 }; SxLfo lfo;
    };

    /** Shared by Overdrive and Distortion: Drive, Output, Tone, Level Compensation, with the transfer curve and tone response drawn. */
    class DriveBase : public StockFx
    {
    public:
        DriveBase (const char* nm, float driveMax, float driveDef, float toneDef, float outDef) : StockFx (nm, juce::Colour (0xffb1fcb2))
        {
            drive = add ("drive", "Drive", 0, driveMax, driveDef, driveMax * 0.3f, "dB"); out = add ("output", "Output", -40, 20, outDef, 0, "dB"); tone = add ("tone", "Tone", 20, 20000, toneDef, 1000, "Hz"); comp = add ("levelcomp", "Level Compensation", 0, 1, 1);
        }
        void prepareToPlay (double sr, int) override { rate = sr; lp[0].reset(); lp[1].reset(); dc[0] = dc[1] = 0; }
        virtual float shape (float x) const = 0;
        void process (juce::AudioBuffer<float>& buf) override
        {
            const float o = sxDb (out->get() - (comp->get() > 0.5f ? drive->get() * 0.45f : 0.0f)); for (int c = 0; c < 2; ++c) lp[c].set (SxBq::LP, tone->get(), 0.707, 0, rate);
            for (int c = 0; c < 2; ++c) { float* d = buf.getWritePointer (c); for (int i = 0; i < buf.getNumSamples(); ++i) { const float w = shape (d[i]); dc[c] += 0.0006f * (w - dc[c]); d[i] = lp[c].tick (w - dc[c]) * o; } }
        }
        juce::Point<int> logicSize() const override { return { 551, 251 }; }
        void logicLayout (std::vector<LItem>& it) override
        {
            it.push_back (LItem::panel ({ 0, 0, 261, 251 }, juce::Colour (0x00000000)));
            it.push_back (LItem::knob (drive, { 72, 83 }, "Drive", "0", juce::String ((int) drive->range.end), 2)); it.push_back (LItem::knob (out, { 192, 83 }, "Output", "-40", "20", 1)); it.push_back (LItem::knob (tone, { 72, 199 }, "Tone", "20", "20 k", 0));
            it.push_back (LItem::toggle (comp, { 147, 176, 90, 50 }, "Level Compensation")); it.push_back (LItem::display ({ 261, 0, 290, 251 }));
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            g.setColour (juce::Colour (0xff111a27)); g.fillRect (a); auto r = a.reduced (18.0f, 24.0f); g.setColour (juce::Colour (0x12ffffff));
            for (int i = 1; i < 4; ++i) { g.fillRect (r.getX() + r.getWidth() * (float) i / 4, r.getY(), 1.0f, r.getHeight()); g.fillRect (r.getX(), r.getY() + r.getHeight() * (float) i / 4, r.getWidth(), 1.0f); }
            juce::Path p; for (int x = 0; x <= (int) r.getWidth(); ++x) { const float in = ((float) x / r.getWidth() * 2.0f - 1.0f) * 0.5f; const float y = r.getCentreY() - juce::jlimit (-1.0f, 1.0f, shape (in) * 0.9f) * r.getHeight() * 0.5f; if (x == 0) p.startNewSubPath (r.getX(), y); else p.lineTo (r.getX() + (float) x, y); }
            g.setColour (LPal::mint); g.strokePath (p, juce::PathStrokeType (1.4f)); const double sr = rate > 0 ? rate : 48000.0; SxBq q; q.set (SxBq::LP, tone->get(), 0.707, 0, sr); juce::Path t;
            for (int x = 0; x <= (int) r.getWidth(); ++x) { const double f = 20.0 * std::pow (1000.0, (double) x / r.getWidth()); const float y = r.getY() + r.getHeight() * 0.3f - (float) q.magDb (f, sr) / 60.0f * r.getHeight() * 0.7f * -1.0f; if (x == 0) t.startNewSubPath (r.getX(), y); else t.lineTo (r.getX() + (float) x, y); }
            g.setColour (juce::Colour (0xff7ec8f0)); g.strokePath (t, juce::PathStrokeType (1.2f)); g.setColour (LPal::dimText); g.setFont (Theme::font (9.5f)); g.drawText ("DRIVE", a.reduced (6.0f, 6.0f).toNearestInt().withTrimmedTop (22), juce::Justification::topRight); g.drawText ("TONE", a.reduced (6.0f, 6.0f).toNearestInt().withTrimmedTop (74), juce::Justification::topLeft);
        }
    protected:
        juce::AudioParameterFloat *drive, *out, *tone, *comp; SxBq lp[2]; float dc[2] = { 0, 0 };
    };
    class OverdriveFx : public DriveBase
    {
    public:
        OverdriveFx() : DriveBase ("Overdrive", 24, 6, 980, 0) {}
        float shape (float x) const override { return std::tanh (x * sxDb (drive->get()) + 0.06f) - std::tanh (0.06f); }
    };
    class DistortionFx : public DriveBase
    {
    public:
        DistortionFx() : DriveBase ("Distortion", 50, 10, 1100, -0.5f) {}
        float shape (float x) const override { const float y = x * sxDb (drive->get()); return juce::jlimit (-1.0f, 1.0f, y * 1.2f / (1.0f + 0.2f * std::abs (y))) * 0.9f; }
    };

    /** Bitcrusher: Mode (Fold, Clip, Wrap), Drive, Resolution, Downsampling, Mix and Clip Level. */
    class BitcrusherFx : public StockFx
    {
    public:
        BitcrusherFx() : StockFx ("Bitcrusher", juce::Colour (0xffc65f5f))
        {
            modeP = add ("mode", "Mode", 0, 2, 1); drive = add ("drive", "Drive", 0, 50, 3, 0, "dB"); bits = add ("resolution", "Resolution", 1, 24, 8, 0, "bit"); down = add ("downsampling", "Downsampling", 1, 40, 1, 0, "x");
            mix = add ("mix", "Mix", 0, 100, 100, 0, "%"); clip = add ("clip", "Clip Level", -20, 0, 0, 0, "dB");
        }
        void prepareToPlay (double sr, int) override { rate = sr; hold[0] = hold[1] = 0; cnt = 0; }
        float limit (float x) const
        {
            const float c = sxDb (clip->get()); switch (mode (modeP))
            { case 0: { while (std::abs (x) > c) x = x > 0 ? 2 * c - x : -2 * c - x; return x; }                         // Fold: what exceeds the level is reflected back
              case 1: return juce::jlimit (-c, c, x);                                                                    // Clip
              default: { const float p = 2 * c; x = std::fmod (x + c, p); if (x < 0) x += p; return x - c; } }           // Wrap: what exceeds the level comes in from the other side
        }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const float dr = sxDb (drive->get()), q = std::pow (2.0f, juce::jmax (1.0f, bits->get()) - 1.0f), m = mix->get() * 0.01f; const int dn = juce::jmax (1, (int) std::round (down->get())); float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i) { const bool t = cnt == 0; cnt = (cnt + 1) % dn; for (int c = 0; c < 2; ++c) { if (t) hold[c] = std::round (limit (d[c][i] * dr) * q) / q; d[c][i] = d[c][i] * (1 - m) + hold[c] * m; } }
        }
        juce::Point<int> logicSize() const override { return { 772, 251 }; }
        void logicLayout (std::vector<LItem>& it) override
        {
            it.push_back (LItem::textAt ({ 21, 38, 175, 16 }, "Mode")); it.push_back (LItem::segment (modeP, { 21, 58, 175, 20 }, { "Fold", "Clip", "Wrap" }));
            it.push_back (LItem::knob (drive, { 58, 178 }, "Drive", "0", "50", 1)); it.push_back (LItem::knob (bits, { 156, 178 }, "Resolution", "1", "24", 0)); it.push_back (LItem::knob (down, { 261, 178 }, "Downsampling", "1", "40", 0)); it.push_back (LItem::knob (mix, { 361, 178 }, "Mix", "", "", 2));
            it.push_back (LItem::panel ({ 420, 0, 352, 251 }, juce::Colour (0xff111a27))); it.push_back (LItem::display ({ 420, 0, 352, 251 })); it.push_back (LItem::hslider (clip, { 440, 205, 312, 34 }, "Clip Level", 1));
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            g.setColour (juce::Colour (0xff111a27)); g.fillRect (a); auto r = a.reduced (20.0f, 24.0f); g.setColour (juce::Colour (0x14ffffff)); for (int i = 1; i < 6; ++i) g.fillRect (r.getX() + r.getWidth() * (float) i / 6, r.getY(), 1.0f, r.getHeight());
            const float q = std::pow (2.0f, juce::jmax (1.0f, bits->get()) - 1.0f), dr = sxDb (drive->get()); const int dn = juce::jmax (1, (int) std::round (down->get())); juce::Path p; float held = 0;
            for (int x = 0; x <= (int) r.getWidth(); ++x) { if (x % (juce::jmax (1, dn * 3)) == 0) held = std::round (limit (0.7f * (float) std::sin (juce::MathConstants<double>::twoPi * 1.5 * x / r.getWidth()) * dr) * q) / q; const float y = r.getCentreY() - juce::jlimit (-1.0f, 1.0f, held) * r.getHeight() * 0.45f; if (x == 0) p.startNewSubPath (r.getX(), y); else p.lineTo (r.getX() + (float) x, y); }
            g.setColour (juce::Colour (0xff7ec8f0)); g.strokePath (p, juce::PathStrokeType (1.5f));
        }
    private:
        juce::AudioParameterFloat *modeP, *drive, *bits, *down, *mix, *clip; float hold[2] = { 0, 0 }; int cnt = 0;
    };

    /** Single Band EQ: five filter modes, Frequency, Gain, Slope and Q Factor. */
    class SingleBandEqFx : public StockFx
    {
    public:
        SingleBandEqFx() : StockFx ("Single Band EQ", juce::Colour (0xff62b6e8))
        {
            type = add ("type", "EQ Mode", 0, 4, 2); freq = add ("freq", "Frequency", 20, 20000, 1000, 1000, "Hz"); gain = add ("gain", "Gain", -24, 24, 0, 0, "dB"); slope = add ("slope", "Slope", 6, 48, 24, 0, "dB/Oct"); q = add ("q", "Q Factor", 0.1f, 100, 0.71f, 1, "");
        }
        static SxBq::Type kind (int m) { static const SxBq::Type t[] = { SxBq::HP, SxBq::LowShelf, SxBq::Peak, SxBq::HighShelf, SxBq::LP }; return t[juce::jlimit (0, 4, m)]; }
        int stages() const { const int m = mode (type); return (m == 0 || m == 4) ? juce::jlimit (1, 8, (int) std::round (slope->get() / 12.0f)) : 1; }
        void setup (SxBq& b, double sr) const { b.set (kind (mode (type)), freq->get(), q->get(), gain->get(), sr); }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& c : f) for (auto& b : c) b.reset(); }
        void process (juce::AudioBuffer<float>& buf) override
        {
            SxBq t; setup (t, rate); const int n = stages();
            for (int c = 0; c < 2; ++c) { for (auto& b : f[c]) { b.b0 = t.b0; b.b1 = t.b1; b.b2 = t.b2; b.a1 = t.a1; b.a2 = t.a2; } float* d = buf.getWritePointer (c); for (int i = 0; i < buf.getNumSamples(); ++i) { float x = d[i]; for (int k = 0; k < n; ++k) x = f[c][(size_t) k].tick (x); d[i] = x; } }
        }
        juce::Point<int> logicSize() const override { return { 388, 251 }; }
        void logicLayout (std::vector<LItem>& it) override
        {
            it.push_back (LItem::textAt ({ 28, 36, 332, 16 }, "EQ Mode", true)); it.push_back (LItem::segment (type, { 28, 56, 332, 24 }, { "Low Cut", "Low Shelf", "Parametric", "High Shelf", "High Cut" }));
            it.push_back (LItem::knob (freq, { 70, 176 }, "Frequency", "20", "20 k", 0)); it.push_back (LItem::knob (gain, { 160, 176 }, "Gain", "-24", "24", 1)); it.back().bipolar = true;
            it.push_back (LItem::knob (slope, { 250, 176 }, "Slope", "6", "48", 0)); it.push_back (LItem::knob (q, { 340, 176 }, "Q Factor", "0.10", "100", 2));
        }
        bool hasDisplay() const override { return false; }
    private:
        juce::AudioParameterFloat *type, *freq, *gain, *slope, *q; std::array<SxBq, 8> f[2];
    };

    /** Tremolo: Rate, Depth, Smoothing, Offset (left/right phase) and Symmetry. */
    class TremoloFx : public StockFx
    {
    public:
        TremoloFx() : StockFx ("Tremolo", juce::Colour (0xffd9742e))
        {
            rt = add ("rate", "Rate", 0.1f, 20, 4.5f, 4, "Hz"); depth = add ("depth", "Depth", 0, 100, 100, 0, "%"); smooth = add ("smoothing", "Smoothing", 0, 100, 100, 0, "%"); offset = add ("offset", "Offset", 0, 360, 0, 0, "deg"); sym = add ("symmetry", "Symmetry", 0, 100, 50, 0, "%");
        }
        void prepareToPlay (double sr, int) override { rate = sr; lfo = {}; sm[0] = sm[1] = 1; }
        float shape (double p) const
        {
            const float s = juce::jlimit (0.02f, 0.98f, sym->get() * 0.01f); const double q = p < s ? 0.5 * p / s : 0.5 + 0.5 * (p - s) / (1.0 - s), sine = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * q), tri = q < 0.5 ? 2 * q : 2 - 2 * q;
            const float sm2 = smooth->get() * 0.01f; return (float) (tri * (1.0f - sm2) + sine * sm2);                  // Smoothing rounds the corners between a triangle and a sine
        }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const float dp = depth->get() * 0.01f, off = offset->get() / 360.0f; float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i) { lfo.advance (rt->get(), rate); for (int c = 0; c < 2; ++c) { double p = lfo.ph + (c == 1 ? off : 0.0f); p -= std::floor (p); d[c][i] *= 1.0f - dp * (1.0f - shape (p)); } }
        }
        juce::Point<int> logicSize() const override { return { 580, 251 }; }
        void logicLayout (std::vector<LItem>& it) override
        {
            it.push_back (LItem::knob (rt, { 77, 76 }, "Rate", "", "", 1)); it.push_back (LItem::knob (depth, { 170, 76 }, "Depth", "", "", 0)); it.push_back (LItem::hslider (smooth, { 38, 148, 150, 30 }, "Smoothing", 0));
            it.push_back (LItem::hslider (offset, { 38, 186, 150, 30 }, "Offset", 0)); it.push_back (LItem::hslider (sym, { 38, 216, 150, 30 }, "Symmetry", 0)); it.push_back (LItem::display ({ 226, 0, 354, 251 }));
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            g.setColour (juce::Colour (0xff111a27)); g.fillRect (a); auto r = a.reduced (14.0f, 40.0f); juce::Path p; for (int x = 0; x <= (int) r.getWidth(); ++x) { const double t = (double) x / r.getWidth() * 2.0; const float v = shape (t - std::floor (t)); const float y = r.getBottom() - (1.0f - depth->get() * 0.01f * (1.0f - v)) * r.getHeight(); if (x == 0) p.startNewSubPath (r.getX(), y); else p.lineTo (r.getX() + (float) x, y); }
            g.setColour (LPal::mint); g.strokePath (p, juce::PathStrokeType (1.6f)); g.setColour (LPal::label); g.setFont (Theme::font (12.0f)); g.drawText ("Offset: " + juce::String ((int) offset->get()) + " deg", a.reduced (14.0f, 8.0f), juce::Justification::topLeft); g.drawText ("Symmetry: " + juce::String ((int) sym->get()) + " %", a.reduced (14.0f, 8.0f), juce::Justification::topRight);
        }
    private:
        juce::AudioParameterFloat *rt, *depth, *smooth, *offset, *sym; SxLfo lfo; float sm[2] = { 1, 1 };
    };
}
