#pragma once
// Modulation, imaging and utility effects from the stock set.

namespace Stock
{
    // =====================================================================================
    // MODULATION
    // =====================================================================================
    /** Ensemble: a string-machine chorus of up to eight voices, each with its own LFO phase and rate. */
    class EnsembleFx : public StockFx
    {
    public:
        static constexpr int maxV = 8;
        EnsembleFx() : StockFx ("Ensemble", juce::Colour (0xff8ecb6a))
        {
            voices = add ("voices", "Voices", 2, 8, 4); rt = add ("rate", "Rate", 0.05f, 6, 0.6f, 1, "Hz"); depth = add ("depth", "Depth", 0, 100, 50, 0, "%");
            spread = add ("spread", "Stereo Spread", 0, 100, 80, 0, "%"); dly = add ("delay", "Delay", 4, 30, 14, 12, "ms"); mix = add ("mix", "Mix", 0, 100, 50, 0, "%");
        }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& d : line) d.init ((int) (sr * 0.06) + 8); for (auto& l : lfo) l = {}; for (int v = 0; v < maxV; ++v) lfo[v].ph = (double) v / maxV; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const int nv = juce::jlimit (2, maxV, (int) std::round (voices->get())); const float base = (float) (dly->get() * 0.001 * rate), dp = depth->get() * 0.01f * base * 0.6f, sp = spread->get() * 0.01f, m = mix->get() * 0.01f, norm = 1.0f / std::sqrt ((float) nv * 0.5f);
            float gl[maxV], gr[maxV]; for (int v = 0; v < nv; ++v) { const float pan = nv > 1 ? ((float) v / (float) (nv - 1) * 2.0f - 1.0f) * sp : 0.0f, a = (pan * 0.5f + 0.5f) * juce::MathConstants<float>::halfPi; gl[v] = std::cos (a) * 1.414f; gr[v] = std::sin (a) * 1.414f; }
            float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                const float mono = (d[0][i] + d[1][i]) * 0.5f; line[0].write (d[0][i]); line[1].write (d[1][i]); float wl = 0, wr = 0;
                for (int v = 0; v < nv; ++v) { const float mod = lfo[v].sine (rt->get() * (1.0f + 0.083f * (float) v), rate); const float dd = base * (0.7f + 0.06f * (float) v) + mod * dp;
                    const float s = (line[0].read (dd) + line[1].read (dd)) * 0.5f; wl += s * gl[v]; wr += s * gr[v]; }
                juce::ignoreUnused (mono);
                d[0][i] = d[0][i] * (1 - m * 0.5f) + wl * norm * m * 0.5f; d[1][i] = d[1][i] * (1 - m * 0.5f) + wr * norm * m * 0.5f;
            }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); auto r = a.reduced (12.0f); const int nv = juce::jlimit (2, maxV, (int) std::round (voices->get()));
            for (int v = 0; v < nv; ++v) { juce::Path p; for (int x = 0; x <= (int) r.getWidth(); x += 3) { const double t = (double) x / r.getWidth() * 3.0; const float y = r.getCentreY() - (float) std::sin (juce::MathConstants<double>::twoPi * (rt->get() * (1.0 + 0.083 * v) * t * 0.5 + (double) v / maxV)) * depth->get() * 0.01f * r.getHeight() * 0.42f; if (x == 0) p.startNewSubPath (r.getX(), y); else p.lineTo (r.getX() + (float) x, y); }
                g.setColour (accent.withAlpha (0.55f)); g.strokePath (p, juce::PathStrokeType (1.6f)); }
            caption (g, a, "ENSEMBLE  " + juce::String (nv) + " VOICES");
        }
        std::vector<std::pair<juce::String, juce::String>> factoryPresets() const override
        { return { { "String Machine", "voices=6;rate=0.5;depth=60;spread=90;delay=16;mix=60;" }, { "Subtle Widen", "voices=3;rate=0.3;depth=25;spread=100;delay=10;mix=35;" } }; }
    private:
        juce::AudioParameterFloat *voices, *rt, *depth, *spread, *dly, *mix; SxDelay line[2]; SxLfo lfo[maxV];
    };


    /** Modulation Delay: one swept delay that works as a flanger, a chorus or a vibrato depending on the mode. */
    class ModulationDelayFx : public StockFx
    {
    public:
        ModulationDelayFx() : StockFx ("Modulation Delay", juce::Colour (0xff59c3c3))
        {
            kind = add ("mode", "Mode", 0, 2, 1); dly = add ("delay", "Delay", 0.1f, 30, 8, 4, "ms"); rt = add ("rate", "Rate", 0.02f, 12, 0.7f, 1, "Hz"); depth = add ("depth", "Depth", 0, 100, 50, 0, "%");
            fb = add ("feedback", "Feedback", -95, 95, 0, 0, "%"); phase = add ("phase", "Stereo Phase", 0, 180, 90, 0, "deg"); mix = add ("mix", "Mix", 0, 100, 50, 0, "%");
        }
        juce::StringArray choiceLabels() const override { return { "Flanger", "Chorus", "Vibrato" }; }
        juce::AudioParameterFloat* choiceParam() const override { return kind; }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& d : line) d.init ((int) (sr * 0.08) + 8); fbz[0] = fbz[1] = 0; lfo = {}; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const float base = (float) (dly->get() * 0.001 * rate), dp = base * 0.9f * depth->get() * 0.01f, f = fb->get() * 0.0095f, m = mode (kind) == 2 ? 1.0f : mix->get() * 0.01f, ph = phase->get() / 360.0f;
            float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                lfo.advance (rt->get(), rate);
                for (int c = 0; c < 2; ++c)
                {
                    const float mod = lfo.at (c * ph, false), dd = juce::jmax (1.0f, base + mod * dp);
                    const float w = line[c].read (dd); line[c].write (d[c][i] + fbz[c] * f); fbz[c] = w;
                    d[c][i] = mode (kind) == 2 ? w : d[c][i] * (1 - m * 0.5f) + w * m * 0.5f + (mode (kind) == 0 ? 0.0f : 0.0f);
                }
            }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override { well (g, a); LfoScope::paint (g, a.reduced (12.0f), accent, rt->get(), depth->get() * 0.01f, phase->get() / 180.0f * 3.14159f, true); caption (g, a, "DELAY SWEEP"); }
        std::vector<std::pair<juce::String, juce::String>> factoryPresets() const override
        { return { { "Jet Flange", "mode=0;delay=2;rate=0.25;depth=80;feedback=70;phase=60;mix=60;" }, { "Lush Chorus", "mode=1;delay=12;rate=0.6;depth=40;feedback=0;phase=120;mix=50;" }, { "Pitch Vibrato", "mode=2;delay=6;rate=5.5;depth=30;feedback=0;phase=0;mix=100;" } }; }
    private:
        juce::AudioParameterFloat *kind, *dly, *rt, *depth, *fb, *phase, *mix; SxDelay line[2]; float fbz[2] = { 0, 0 }; SxLfo lfo;
    };

    /** Rotor Cabinet: a rotating-speaker simulation (horn and drum, each with its own speed, Doppler and tremolo, picked up by two microphones). */
    class RotorCabinetFx : public StockFx
    {
    public:
        RotorCabinetFx() : StockFx ("Rotor Cabinet", juce::Colour (0xffc9a14a))
        {
            speed = add ("speed", "Speed", 0, 2, 1); hornL = add ("horn", "Horn Level", -24, 6, 0, 0, "dB"); drumL = add ("drum", "Drum Level", -24, 6, 0, 0, "dB"); dist = add ("distance", "Mic Distance", 0, 100, 60, 0, "%");
            accel = add ("accel", "Ramp Time", 0.2f, 4, 1, 1, "s"); xo = add ("crossover", "Crossover", 400, 1600, 800, 800, "Hz"); drive = add ("drive", "Drive", 0, 24, 4, 0, "dB"); mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
        }
        juce::StringArray choiceLabels() const override { return { "Stop", "Slow (Chorale)", "Fast (Tremolo)" }; }
        juce::AudioParameterFloat* choiceParam() const override { return speed; }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& d : hornLine) d.init ((int) (sr * 0.01) + 8); for (auto& d : drumLine) d.init ((int) (sr * 0.01) + 8); for (auto& c : lp) for (auto& f : c) f.reset(); for (auto& c : hp) for (auto& f : c) f.reset(); hornHz = 0; drumHz = 0; hornPh = 0; drumPh = 0; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            static const float hornT[3] = { 0, 0.8f, 6.7f }, drumT[3] = { 0, 0.66f, 5.7f }; const int sp = juce::jlimit (0, 2, mode (speed));
            for (int c = 0; c < 2; ++c) for (int k = 0; k < 2; ++k) { lp[c][k].set (SxBq::LP, xo->get(), 0.707, 0, rate); hp[c][k].set (SxBq::HP, xo->get(), 0.707, 0, rate); }
            const float hl = sxDb (hornL->get()), dl = sxDb (drumL->get()), m = mix->get() * 0.01f, dr = sxDb (drive->get()), ds = dist->get() * 0.01f;
            const float hornRamp = 1.0f / (float) (rate * accel->get() * 0.8f), drumRamp = 1.0f / (float) (rate * accel->get() * 3.0f);      // the horn spins up quickly, the heavy drum slowly
            float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                const float x = std::tanh ((d[0][i] + d[1][i]) * 0.5f * dr) / juce::jmax (1.0f, std::sqrt (dr));
                hornHz += juce::jlimit ((double) (-hornRamp * hornT[2]), (double) (hornRamp * hornT[2]), hornT[sp] - hornHz); drumHz += juce::jlimit ((double) (-drumRamp * drumT[2]), (double) (drumRamp * drumT[2]), drumT[sp] - drumHz);
                hornPh += hornHz / rate; hornPh -= std::floor (hornPh); drumPh += drumHz / rate; drumPh -= std::floor (drumPh);
                float lowIn = x, highIn = x; for (int k = 0; k < 2; ++k) { lowIn = lp[0][k].tick (lowIn); highIn = hp[0][k].tick (highIn); }
                hornLine[0].write (highIn); drumLine[0].write (lowIn);
                float outL = 0, outR = 0;
                for (int mic = 0; mic < 2; ++mic)
                {
                    const double off = mic == 0 ? 0.0 : 0.25 + 0.15 * ds;                                  // the second mic sits at an angle to the first
                    const float hs = (float) std::sin (juce::MathConstants<double>::twoPi * (hornPh + off)), ds2 = (float) std::sin (juce::MathConstants<double>::twoPi * (drumPh + off));
                    const float hd = (float) (rate * 0.0004) * (1.0f + ds) * (hs + 1.0f), dd2 = (float) (rate * 0.0002) * (1.0f + ds) * (ds2 + 1.0f);
                    const float h = hornLine[0].read (hd) * (1.0f - 0.45f * (hs * 0.5f + 0.5f)) * hl * 1.2f, dm = drumLine[0].read (dd2) * (1.0f - 0.25f * (ds2 * 0.5f + 0.5f)) * dl;
                    (mic == 0 ? outL : outR) += h + dm;
                }
                d[0][i] = d[0][i] * (1 - m) + outL * m; d[1][i] = d[1][i] * (1 - m) + outR * m;
            }
            hornAngle.store ((float) hornPh); drumAngle.store ((float) drumPh);
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); const auto c = a.getCentre(); const float R = juce::jmin (a.getHeight() * 0.38f, 46.0f);
            g.setColour (juce::Colour (0xff3a3d44)); g.drawEllipse (c.x - R, c.y - R, 2 * R, 2 * R, 2.0f);
            const float h = hornAngle.load() * juce::MathConstants<float>::twoPi, dr = drumAngle.load() * juce::MathConstants<float>::twoPi;
            g.setColour (accent); g.drawLine (c.x - R * std::cos (h), c.y - R * std::sin (h), c.x + R * std::cos (h), c.y + R * std::sin (h), 4.0f);
            g.setColour (accent.darker (0.3f)); g.drawLine (c.x - R * 0.6f * std::cos (dr), c.y - R * 0.6f * std::sin (dr), c.x + R * 0.6f * std::cos (dr), c.y + R * 0.6f * std::sin (dr), 6.0f);
            caption (g, a, "ROTOR  (horn on top of the drum)");
        }
        std::vector<std::pair<juce::String, juce::String>> factoryPresets() const override
        { return { { "Chorale", "speed=1;horn=0;drum=0;distance=60;accel=1;crossover=800;drive=5;mix=100;" }, { "Tremolo Screamer", "speed=2;horn=2;drum=-1;distance=80;accel=0.8;crossover=700;drive=10;mix=100;" } }; }
    private:
        juce::AudioParameterFloat *speed, *hornL, *drumL, *dist, *accel, *xo, *drive, *mix; SxBq lp[2][2], hp[2][2]; SxDelay hornLine[1], drumLine[1]; double hornPh = 0, drumPh = 0, hornHz = 0, drumHz = 0; std::atomic<float> hornAngle { 0 }, drumAngle { 0 };
    };

    /** Scanner Vibrato: the Hammond organ's scanner, six settings (three vibratos V1-V3 and three choruses C1-C3). */
    class ScannerVibratoFx : public StockFx
    {
    public:
        ScannerVibratoFx() : StockFx ("Scanner Vibrato", juce::Colour (0xffd96a3a))
        {
            type = add ("type", "Type", 0, 5, 1); rt = add ("rate", "Rate", 4, 9, 6.1f, 6, "Hz"); amount = add ("amount", "Depth Scale", 0, 200, 100, 100, "%"); mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
        }
        juce::StringArray choiceLabels() const override { return { "V1", "V2", "V3", "C1", "C2", "C3" }; }
        juce::AudioParameterFloat* choiceParam() const override { return type; }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& d : line) d.init ((int) (sr * 0.01) + 8); lfo = {}; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            static const float depthMs[3] = { 0.22f, 0.45f, 0.85f }; const int t = juce::jlimit (0, 5, mode (type)); const bool chorus = t >= 3;
            const float dp = depthMs[t % 3] * 0.001f * (float) rate * amount->get() * 0.01f, base = dp + 2.0f, m = mix->get() * 0.01f;
            float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                const float tri = lfo.tri (rt->get(), rate);
                for (int c = 0; c < 2; ++c) { line[c].write (d[c][i]); const float w = line[c].read (base + tri * dp); const float y = chorus ? 0.5f * (w + d[c][i]) : w; d[c][i] = d[c][i] * (1 - m) + y * m; }
            }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override { well (g, a); LfoScope::paint (g, a.reduced (12.0f), accent, rt->get(), 0.3f + 0.2f * (float) (mode (type) % 3), 0.0f, false); caption (g, a, "SCANNER  " + juce::StringArray { "V1", "V2", "V3", "C1", "C2", "C3" }[juce::jlimit (0, 5, mode (type))]); }
    private:
        juce::AudioParameterFloat *type, *rt, *amount, *mix; SxDelay line[2]; SxLfo lfo;
    };

    // =====================================================================================
    // IMAGING
    // =====================================================================================
    /** Stereo Spread: splits the sound into four frequency bands and places them alternately left and right. */
    class StereoSpreadFx : public StockFx
    {
    public:
        StereoSpreadFx() : StockFx ("Stereo Spread", juce::Colour (0xff6aa8e8))
        {
            lower = add ("lower", "Lower Freq", 100, 1500, 300, 500, "Hz"); upper = add ("upper", "Upper Freq", 1500, 14000, 4500, 4000, "Hz"); inten = add ("intensity", "Intensity", 0, 100, 70, 0, "%"); mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
        }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& a : lp1) a.reset(); for (auto& a : hp1) a.reset(); for (auto& a : lp2) a.reset(); for (auto& a : hp2) a.reset(); for (auto& a : lp3) a.reset(); for (auto& a : hp3) a.reset(); }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const double f1 = lower->get(), f3 = juce::jmax ((double) upper->get(), f1 * 2.0), f2 = std::sqrt (f1 * f3);
            for (int k = 0; k < 2; ++k) { lp1[k].set (SxBq::LP, f1, 0.707, 0, rate); hp1[k].set (SxBq::HP, f1, 0.707, 0, rate); lp2[k].set (SxBq::LP, f2, 0.707, 0, rate); hp2[k].set (SxBq::HP, f2, 0.707, 0, rate); lp3[k].set (SxBq::LP, f3, 0.707, 0, rate); hp3[k].set (SxBq::HP, f3, 0.707, 0, rate); }
            const float I = inten->get() * 0.01f, m = mix->get() * 0.01f; float gl[4], gr[4];
            static const float pans[4] = { 0.0f, -1.0f, 1.0f, -0.5f };
            for (int b = 0; b < 4; ++b) { const float p = pans[b] * I, a = (p * 0.5f + 0.5f) * juce::MathConstants<float>::halfPi; gl[b] = std::cos (a) * 1.414f; gr[b] = std::sin (a) * 1.414f; }
            float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                const float x = (d[0][i] + d[1][i]) * 0.5f;
                float lo = x, rest = x; for (int k = 0; k < 2; ++k) { lo = lp1[k].tick (lo); rest = hp1[k].tick (rest); }
                float b1 = rest, r2 = rest; for (int k = 0; k < 2; ++k) { b1 = lp2[k].tick (b1); r2 = hp2[k].tick (r2); }
                float b2 = r2, b3 = r2; for (int k = 0; k < 2; ++k) { b2 = lp3[k].tick (b2); b3 = hp3[k].tick (b3); }
                const float bands[4] = { lo, b1, b2, b3 }; float wl = 0, wr = 0; for (int b = 0; b < 4; ++b) { wl += bands[b] * gl[b]; wr += bands[b] * gr[b]; }
                const float sideL = d[0][i] - x, sideR = d[1][i] - x;                       // whatever stereo the source already had is kept
                d[0][i] = d[0][i] * (1 - m) + (wl + sideL * (1 - I)) * m; d[1][i] = d[1][i] * (1 - m) + (wr + sideR * (1 - I)) * m;
            }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); auto r = a.reduced (14.0f, 12.0f); const double f1 = lower->get(), f3 = juce::jmax ((double) upper->get(), f1 * 2.0), f2 = std::sqrt (f1 * f3);
            const double edges[5] = { 20, f1, f2, f3, 20000 }; static const float pans[4] = { 0.0f, -1.0f, 1.0f, -0.5f };
            for (int b = 0; b < 4; ++b) { const float x0 = r.getX() + r.getWidth() * (float) (std::log10 (edges[b] / 20.0) / 3.0), x1 = r.getX() + r.getWidth() * (float) (std::log10 (edges[b + 1] / 20.0) / 3.0); const float p = pans[b] * inten->get() * 0.01f;
                const float h = r.getHeight() * 0.8f, cx = (x0 + x1) * 0.5f; g.setColour (accent.withAlpha (0.2f)); g.fillRect (x0 + 1, r.getY(), x1 - x0 - 2, r.getHeight());
                g.setColour (accent); g.fillEllipse (cx - 6.0f + p * (x1 - x0) * 0.35f, r.getCentreY() - 6.0f, 12.0f, 12.0f); juce::ignoreUnused (h); }
            caption (g, a, "BANDS (dot = left/right position)");
        }
    private:
        juce::AudioParameterFloat *lower, *upper, *inten, *mix; SxBq lp1[2], hp1[2], lp2[2], hp2[2], lp3[2], hp3[2];
    };

    /** Binaural Panner: places a source around the listener's head with inter-aural delay, head shadow, rear and elevation filtering. */
    class BinauralPannerFx : public StockFx
    {
    public:
        BinauralPannerFx() : StockFx ("Binaural Panner", juce::Colour (0xff9a7bff))
        {
            az = add ("azimuth", "Azimuth", -180, 180, 0, 0, "deg"); el = add ("elevation", "Elevation", -40, 90, 0, 0, "deg"); dist = add ("distance", "Distance", 0, 100, 20, 0, "%");
            wid = add ("width", "Source Width", 0, 100, 0, 0, "%"); mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
        }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& d : line) d.init ((int) (sr * 0.004) + 8); for (auto& f : shadow) f.reset(); for (auto& f : pinna) f.reset(); for (auto& f : air) f.reset(); }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const float a = az->get() * juce::MathConstants<float>::pi / 180.0f, s = std::sin (a), c = std::cos (a), e = el->get(), m = mix->get() * 0.01f, dst = dist->get() * 0.01f;
            const float itd = 0.0875f / 343.0f * (std::abs (a) <= 1.5708f ? (std::abs (a) + std::abs (s)) : (3.14159f - std::abs (a) + std::abs (s)));       // Woodworth
            const float farD = itd * (float) rate, sideAmt = std::abs (s);
            // sound arriving from the right (s > 0): left ear is the far ear
            const int farCh = s >= 0 ? 0 : 1, nearCh = 1 - farCh;
            for (int ch = 0; ch < 2; ++ch)
            {
                const bool far = ch == farCh; shadow[ch].set (SxBq::LP, far ? 18000.0 * std::pow (0.14, sideAmt) : 20000.0, 0.6, 0, rate);
                pinna[ch].set (SxBq::Peak, 7000.0 + e * 35.0 - (c < 0 ? 800.0 : 0.0), 3.0, -4.0 - 6.0 * juce::jlimit (0.0f, 1.0f, e / 90.0f) - (c < 0 ? 4.0 : 0.0), rate);
                air[ch].set (SxBq::LP, 20000.0 - 15000.0 * dst, 0.6, 0, rate);
            }
            const float farGain = sxDb (-6.0f * sideAmt), dg = 1.0f / (1.0f + dst * 3.0f), w = wid->get() * 0.01f; float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                const float mono = (d[0][i] + d[1][i]) * 0.5f; float out[2];
                for (int ch = 0; ch < 2; ++ch)
                {
                    const float srcv = mono * (1 - w) + d[ch][i] * w; line[ch].write (srcv); const bool far = ch == farCh;
                    float y = line[ch].read (far ? farD : 0.0f) * (far ? farGain : 1.0f) * dg; y = air[ch].tick (pinna[ch].tick (shadow[ch].tick (y))); out[ch] = y * 1.2f;
                }
                juce::ignoreUnused (nearCh);
                d[0][i] = d[0][i] * (1 - m) + out[0] * m; d[1][i] = d[1][i] * (1 - m) + out[1] * m;
            }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); const auto c = a.getCentre(); const float R = juce::jmin (a.getHeight() * 0.38f, 46.0f);
            g.setColour (juce::Colour (0xff3a3d44)); g.drawEllipse (c.x - R, c.y - R, 2 * R, 2 * R, 1.5f);
            g.setColour (juce::Colour (0xff6b6f78)); g.fillEllipse (c.x - 12, c.y - 14, 24, 28); g.fillEllipse (c.x - 3, c.y - 19, 6, 8); g.fillEllipse (c.x - 15, c.y - 4, 4, 8); g.fillEllipse (c.x + 11, c.y - 4, 4, 8);
            const float an = az->get() * juce::MathConstants<float>::pi / 180.0f, rr = R * (0.55f + 0.45f * dist->get() * 0.01f); g.setColour (accent); g.fillEllipse (c.x + rr * std::sin (an) - 6, c.y - rr * std::cos (an) - 6, 12, 12);
            caption (g, a, "AZIMUTH " + juce::String ((int) az->get()) + "  ELEVATION " + juce::String ((int) el->get()));
        }
    private:
        juce::AudioParameterFloat *az, *el, *dist, *wid, *mix; SxDelay line[2]; SxBq shadow[2], pinna[2], air[2];
    };

    /** Directional Mixer: a stereo image control: direction (angle), and spread of the sides. */
    class DirectionalMixerFx : public StockFx
    {
    public:
        DirectionalMixerFx() : StockFx ("Directional Mixer", juce::Colour (0xff6aa8e8))
        {
            ang = add ("direction", "Direction", -90, 90, 0, 0, "deg"); spread = add ("spread", "Spread", 0, 200, 100, 100, "%"); gain = add ("gain", "Gain", -18, 18, 0, 0, "dB"); mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
        }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const float p = ang->get() / 90.0f, a = (p * 0.5f + 0.5f) * juce::MathConstants<float>::halfPi, gl = std::cos (a) * 1.41421356f, gr = std::sin (a) * 1.41421356f, sp = spread->get() * 0.01f, o = sxDb (gain->get()), m = mix->get() * 0.01f;
            float* l = buf.getWritePointer (0); float* r = buf.getWritePointer (1);
            for (int i = 0; i < buf.getNumSamples(); ++i) { const float mid = (l[i] + r[i]) * 0.5f, side = (l[i] - r[i]) * 0.5f * sp, nl = (mid + side) * gl * o, nr = (mid - side) * gr * o; l[i] = l[i] * (1 - m) + nl * m; r[i] = r[i] * (1 - m) + nr * m; }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); const auto c = a.getCentre().translated (0, a.getHeight() * 0.3f); const float R = juce::jmin (a.getHeight() * 0.7f, 80.0f), s = spread->get() * 0.01f, an = ang->get() * juce::MathConstants<float>::pi / 180.0f;
            juce::Path fan; fan.startNewSubPath (c); const float half = juce::jlimit (0.1f, 1.2f, 0.5f * s * 0.9f);
            for (int k = 0; k <= 20; ++k) { const float t = an - half + 2.0f * half * (float) k / 20.0f; fan.lineTo (c.x + R * std::sin (t), c.y - R * std::cos (t)); } fan.closeSubPath();
            g.setColour (accent.withAlpha (0.3f)); g.fillPath (fan); g.setColour (accent); g.strokePath (fan, juce::PathStrokeType (1.5f)); caption (g, a, "DIRECTION " + juce::String ((int) ang->get()) + "   SPREAD " + juce::String ((int) spread->get()) + "%");
        }
    private:
        juce::AudioParameterFloat *ang, *spread, *gain, *mix;
    };

    // =====================================================================================
    // UTILITY
    // =====================================================================================
    /** MultiMeter: peak and RMS for both channels, the correlation between them, and a phase scope. */
    class MultiMeterFx : public StockFx
    {
    public:
        MultiMeterFx() : StockFx ("MultiMeter", juce::Colour (0xff59c3c3))
        {
            hold = add ("hold", "Peak Hold", 0, 10, 2, 0, "s"); win = add ("window", "RMS Window", 50, 1000, 300, 300, "ms"); range = add ("range", "Range", 30, 90, 60, 60, "dB"); reset = add ("reset", "Reset Peaks (0/1)", 0, 1, 0);
        }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& v : peak) v = 0; for (auto& v : holdV) v = 0; for (auto& v : holdT) v = 0; ms[0] = ms[1] = 0; sLL = sRR = sLR = 0; sp = 0; for (auto& v : view) v.store (0); }
        void process (juce::AudioBuffer<float>& buf) override
        {
            if (reset->get() > 0.5f) { for (auto& v : holdV) v = 0; set (reset, 0.0f); }
            const float* in[2] = { buf.getReadPointer (0), buf.getReadPointer (1) }; const int n = buf.getNumSamples();
            const float k = 1.0f - std::exp (-1.0f / (win->get() * 0.001f * (float) rate)); float pk[2] = { 0, 0 };
            for (int i = 0; i < n; ++i)
            {
                const float l = in[0][i], r = in[1][i]; ms[0] += k * (l * l - ms[0]); ms[1] += k * (r * r - ms[1]); sLL += k * (l * l - sLL); sRR += k * (r * r - sRR); sLR += k * (l * r - sLR);
                pk[0] = juce::jmax (pk[0], std::abs (l)); pk[1] = juce::jmax (pk[1], std::abs (r));
                if ((i & 31) == 0) { scope[(size_t) (sp & 255)] = { l, r }; ++sp; }
            }
            for (int c = 0; c < 2; ++c)
            {
                peak[c] = juce::jmax (pk[c], peak[c] * std::exp (-(float) n / (0.3f * (float) rate)));
                if (pk[c] >= holdV[c]) { holdV[c] = pk[c]; holdT[c] = 0; } else { holdT[c] += (float) n / (float) rate; if (holdT[c] > hold->get()) holdV[c] = peak[c]; }
                view[(size_t) c].store (peak[c]); view[(size_t) (2 + c)].store (std::sqrt (ms[c])); view[(size_t) (4 + c)].store (holdV[c]);
            }
            const float den = std::sqrt (juce::jmax (1.0e-12f, sLL * sRR)); view[6].store (juce::jlimit (-1.0f, 1.0f, sLR / den));
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); auto r = a.reduced (14.0f, 12.0f); auto bars = r.removeFromLeft (r.getWidth() * 0.5f); r.removeFromLeft (10.0f); const float rg = range->get();
            auto pos = [rg] (float lin) { return juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (juce::jmax (lin, 1.0e-6f)) + rg) / rg); };
            const float bw = bars.getWidth() / 4.0f;
            for (int c = 0; c < 2; ++c)
            {
                auto col = juce::Rectangle<float> (bars.getX() + (float) c * bw * 2, bars.getY(), bw - 4.0f, bars.getHeight() - 14.0f);
                g.setColour (juce::Colours::white.withAlpha (0.07f)); g.fillRect (col); g.fillRect (col.translated (bw, 0));
                const float pv = pos (view[(size_t) c].load()), rv = pos (view[(size_t) (2 + c)].load()), hv = pos (view[(size_t) (4 + c)].load());
                g.setColour (pv > 0.97f ? juce::Colour (0xffe8482f) : juce::Colour (0xff62d250)); g.fillRect (col.withTop (col.getBottom() - pv * col.getHeight()));
                auto rc = col.translated (bw, 0); g.setColour (accent); g.fillRect (rc.withTop (rc.getBottom() - rv * rc.getHeight()));
                g.setColour (juce::Colours::white); g.fillRect (col.getX(), col.getBottom() - hv * col.getHeight(), col.getWidth(), 2.0f);
                g.setColour (juce::Colour (0xff8d919c)); g.setFont (Theme::font (9.0f, true)); g.drawText (c == 0 ? "L pk / rms" : "R pk / rms", (int) col.getX(), (int) bars.getBottom() - 12, (int) bw * 2 - 4, 11, juce::Justification::centredLeft);
            }
            auto scopeR = r.removeFromTop (r.getHeight() - 18.0f).withSizeKeepingCentre (juce::jmin (r.getWidth(), r.getHeight() - 18.0f), juce::jmin (r.getWidth(), r.getHeight() - 18.0f));
            g.setColour (juce::Colours::white.withAlpha (0.08f)); g.drawRect (scopeR); g.drawLine (scopeR.getX(), scopeR.getBottom(), scopeR.getRight(), scopeR.getY()); g.drawLine (scopeR.getX(), scopeR.getY(), scopeR.getRight(), scopeR.getBottom());
            for (int i = 0; i < 256; ++i) { const auto s = scope[(size_t) i]; const float x = scopeR.getCentreX() + (s.first - s.second) * 0.7071f * scopeR.getWidth() * 0.5f * 1.4f, y = scopeR.getCentreY() - (s.first + s.second) * 0.7071f * scopeR.getHeight() * 0.5f * 1.4f; g.setColour (accent.withAlpha (0.6f)); g.fillRect (x, y, 2.0f, 2.0f); }
            const float corr = view[6].load(); auto cr = r.withTrimmedTop (4.0f).withHeight (10.0f).reduced (4.0f, 0.0f);
            g.setColour (juce::Colours::white.withAlpha (0.1f)); g.fillRect (cr); g.setColour (corr >= 0 ? juce::Colour (0xff62d250) : juce::Colour (0xffe8482f)); const float cx = cr.getCentreX(); g.fillRect (corr >= 0 ? juce::Rectangle<float> (cx, cr.getY(), corr * cr.getWidth() * 0.5f, cr.getHeight()) : juce::Rectangle<float> (cx + corr * cr.getWidth() * 0.5f, cr.getY(), -corr * cr.getWidth() * 0.5f, cr.getHeight()));
            caption (g, a, "CORRELATION  " + juce::String (corr, 2));
        }
    private:
        juce::AudioParameterFloat *hold, *win, *range, *reset; float peak[2] = { 0, 0 }, holdV[2] = { 0, 0 }, holdT[2] = { 0, 0 }, ms[2] = { 0, 0 }, sLL = 0, sRR = 0, sLR = 0; std::array<std::atomic<float>, 7> view {}; std::array<std::pair<float, float>, 256> scope {}; int sp = 0;
    };

    /** Test Oscillator: sine, square, sawtooth, triangle, white and pink noise, with a logarithmic sweep. */
    class TestOscillatorFx : public StockFx
    {
    public:
        TestOscillatorFx() : StockFx ("Test Oscillator", juce::Colour (0xffe8c24a))
        {
            wave = add ("wave", "Wave", 0, 5, 0); freq = add ("freq", "Frequency", 20, 20000, 1000, 1000, "Hz"); level = add ("level", "Level", -90, 0, -20, 0, "dB"); sweep = add ("sweep", "Sweep (0/1)", 0, 1, 0);
            sweepT = add ("sweeptime", "Sweep Time", 1, 30, 10, 8, "s"); pass = add ("input", "Pass Input", 0, 100, 0, 0, "%"); mute = add ("mute", "Mute (0/1)", 0, 1, 0);
        }
        juce::StringArray choiceLabels() const override { return { "Sine", "Square", "Sawtooth", "Triangle", "White Noise", "Pink Noise" }; }
        juce::AudioParameterFloat* choiceParam() const override { return wave; }
        void prepareToPlay (double sr, int) override { rate = sr; ph = 0; sw = 0; seed = 4242; for (auto& v : pk) v = 0; }
        float rnd() { seed = seed * 1664525u + 1013904223u; return (float) (seed >> 8) / 8388608.0f - 1.0f; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const float lv = mute->get() > 0.5f ? 0.0f : sxDb (level->get()), p = pass->get() * 0.01f; const bool sw_ = sweep->get() > 0.5f; const int wv = juce::jlimit (0, 5, mode (wave));
            float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                double f = freq->get();
                if (sw_) { sw += 1.0 / (sweepT->get() * rate); if (sw >= 1.0) sw -= 1.0; f = 20.0 * std::pow (1000.0, sw); }
                ph += f / rate; ph -= std::floor (ph); float s = 0;
                switch (wv)
                {
                    case 0: s = (float) std::sin (juce::MathConstants<double>::twoPi * ph); break;
                    case 1: s = ph < 0.5 ? 0.7f : -0.7f; break;
                    case 2: s = (float) (2 * ph - 1) * 0.7f; break;
                    case 3: s = (float) (ph < 0.5 ? 4 * ph - 1 : 3 - 4 * ph) * 0.8f; break;
                    case 4: s = rnd() * 0.6f; break;
                    default: { const float w = rnd(); b0 = 0.99886f * b0 + w * 0.0555179f; b1 = 0.99332f * b1 + w * 0.0750759f; b2 = 0.96900f * b2 + w * 0.1538520f; b3 = 0.86650f * b3 + w * 0.3104856f; b4 = 0.55000f * b4 + w * 0.5329522f; b5 = -0.7616f * b5 - w * 0.0168980f; s = (b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362f) * 0.11f; b6 = w * 0.115926f; break; }
                }
                const float o = s * lv; d[0][i] = d[0][i] * p + o; d[1][i] = d[1][i] * p + o;
            }
            curF.store (sw_ ? (float) (20.0 * std::pow (1000.0, sw)) : freq->get());
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); auto r = a.reduced (16.0f, 14.0f); juce::Path p; const int wv = juce::jlimit (0, 5, mode (wave)); uint32_t s2 = 99;
            for (int x = 0; x <= (int) r.getWidth(); x += 2)
            {
                const double t = (double) x / r.getWidth() * 3.0; const double ph2 = t - std::floor (t); float v;
                if (wv == 0) v = (float) std::sin (juce::MathConstants<double>::twoPi * ph2); else if (wv == 1) v = ph2 < 0.5 ? 0.8f : -0.8f; else if (wv == 2) v = (float) (2 * ph2 - 1) * 0.8f; else if (wv == 3) v = (float) (ph2 < 0.5 ? 4 * ph2 - 1 : 3 - 4 * ph2) * 0.8f; else { s2 = s2 * 1664525u + 1013904223u; v = (float) (s2 >> 8) / 8388608.0f - 1.0f; v *= 0.7f; }
                const float y = r.getCentreY() - v * r.getHeight() * 0.45f; if (x == 0) p.startNewSubPath (r.getX(), y); else p.lineTo (r.getX() + (float) x, y);
            }
            glowPath (g, p); caption (g, a, juce::String ((int) curF.load()) + " Hz   " + juce::String (level->get(), 1) + " dB");
        }
    private:
        juce::AudioParameterFloat *wave, *freq, *level, *sweep, *sweepT, *pass, *mute; double ph = 0, sw = 0; uint32_t seed = 1; float b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0, pk[2] = { 0, 0 }; std::atomic<float> curF { 1000 };
    };

    /** Exciter: generates harmonics from the top end (soft saturation of a high-passed copy, blending even and odd harmonics) and adds them back. */
    class ExciterFx : public StockFx
    {
    public:
        ExciterFx() : StockFx ("Exciter", juce::Colour (0xffff9f4a))
        {
            freq = add ("freq", "Frequency", 800, 12000, 3500, 4000, "Hz"); drive = add ("drive", "Drive", 0, 30, 12, 0, "dB"); amount = add ("amount", "Amount", 0, 100, 35, 0, "%");
            evenOdd = add ("evenodd", "Even / Odd", 0, 100, 50, 0, "%"); out = add ("output", "Output", -12, 12, 0, 0, "dB");
        }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& f : hp) f.reset(); for (auto& f : hp2) f.reset(); for (auto& v : dc) v = 0; }
        float gen (float x) const { const float dr = sxDb (drive->get()), eo = evenOdd->get() * 0.01f, y = x * dr; return std::tanh (y) * (1 - eo) + (std::tanh (y + 0.4f) - std::tanh (0.4f)) * eo * 2.0f; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            for (int c = 0; c < 2; ++c) { hp[c].set (SxBq::HP, freq->get(), 0.707, 0, rate); hp2[c].set (SxBq::HP, freq->get(), 0.707, 0, rate); }
            const float am = amount->get() * 0.01f, o = sxDb (out->get());
            for (int c = 0; c < 2; ++c) { float* d = buf.getWritePointer (c); for (int i = 0; i < buf.getNumSamples(); ++i) { const float hi = hp[c].tick (d[i]), h = hp2[c].tick (gen (hi)); dc[c] += 0.001f * (h - dc[c]); d[i] = (d[i] + (h - dc[c]) * am * 0.8f) * o; } }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); const double sr = rate > 0 ? rate : 48000.0; SxBq q; q.set (SxBq::HP, freq->get(), 0.707, 0, sr);
            paintResponse (g, a, accent, [&] (double f) { return q.magDb (f, sr) * amount->get() * 0.01 + 0.0; }, sr, 24.0f); caption (g, a, "EXCITED BAND (above " + juce::String ((int) freq->get()) + " Hz)");
        }
    private:
        juce::AudioParameterFloat *freq, *drive, *amount, *evenOdd, *out; SxBq hp[2], hp2[2]; float dc[2] = { 0, 0 };
    };

    /** SubBass: adds a synthesized octave below the bass by flip-flop frequency division, following the level of the original. */
    class SubBassFx : public StockFx
    {
    public:
        SubBassFx() : StockFx ("SubBass", juce::Colour (0xff5a7bff))
        {
            lpf = add ("source", "Source LP", 60, 300, 140, 100, "Hz"); sub = add ("subfreq", "Sub Filter", 30, 120, 70, 60, "Hz"); subLv = add ("sublevel", "Sub Level", -24, 12, -3, 0, "dB"); dryLv = add ("dry", "Dry Level", -24, 6, 0, 0, "dB");
            follow = add ("follow", "Follow", 5, 300, 40, 60, "ms"); mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
        }
        void prepareToPlay (double sr, int) override { rate = sr; src.reset(); sf1.reset(); sf2.reset(); flip = 1; last = 0; env = {}; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            src.set (SxBq::LP, lpf->get(), 0.707, 0, rate); sf1.set (SxBq::LP, sub->get(), 0.9, 0, rate); sf2.set (SxBq::LP, sub->get(), 0.9, 0, rate);
            const float sl = sxDb (subLv->get()), dl = sxDb (dryLv->get()), m = mix->get() * 0.01f, ea = SxEnv::coef (4, rate), er = SxEnv::coef (follow->get(), rate);
            float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                const float x = src.tick ((d[0][i] + d[1][i]) * 0.5f), e = env.tick (x, ea, er);
                if (last <= 0.0f && x > 0.0f && std::abs (x) > 0.003f) flip = -flip;          // every second rising zero crossing = one octave down
                last = x;
                const float sq = flip * juce::jmin (1.0f, e * 8.0f), subv = sf2.tick (sf1.tick (sq)) * 1.8f * sl;
                d[0][i] = d[0][i] * (1 - m + m * dl) + subv * m; d[1][i] = d[1][i] * (1 - m + m * dl) + subv * m;
            }
        }
    private:
        juce::AudioParameterFloat *lpf, *sub, *subLv, *dryLv, *follow, *mix; SxBq src, sf1, sf2; float flip = 1, last = 0; SxEnv env;
    };

    /** Tuner: shows the note and how many cents sharp or flat it is; the audio passes through (or is muted). */
    class TunerFx : public StockFx
    {
    public:
        TunerFx() : StockFx ("Tuner", juce::Colour (0xff62d250))
        {
            refA = add ("reference", "Reference A", 415, 466, 440, 440, "Hz"); sens = add ("sensitivity", "Sensitivity", -70, -20, -50, 0, "dB"); mute = add ("mute", "Mute Output (0/1)", 0, 1, 0);
        }
        int displayHeight() const override { return 150; }
        void prepareToPlay (double sr, int) override { rate = sr; fill = 0; win.assign (2048, 0.0f); }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const float* l = buf.getReadPointer (0); const float* r = buf.getReadPointer (1); const int n = buf.getNumSamples(); float pk = 0;
            for (int i = 0; i < n; ++i)
            {
                const float x = (l[i] + r[i]) * 0.5f; pk = juce::jmax (pk, std::abs (x)); win[(size_t) fill++] = x;
                if (fill >= (int) win.size())
                {
                    if (pk > sxDb (sens->get())) { float conf = 0; const float f = sxYin (win.data(), (int) win.size(), rate, conf, 28.0, 1500.0); if (f > 0 && conf > 0.6f) hz.store (f); else hz.store (0); } else hz.store (0);
                    std::copy (win.begin() + 1024, win.end(), win.begin()); fill = 1024; pk = 0;
                }
            }
            if (mute->get() > 0.5f) buf.clear();
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); const float f = hz.load(); static const char* const nm[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            if (f > 0)
            {
                const float midi = 69.0f + 12.0f * std::log2 (f / refA->get()), nearest = std::round (midi), cents = (midi - nearest) * 100.0f; const int n = (int) nearest;
                const bool inTune = std::abs (cents) < 5.0f; g.setColour (inTune ? juce::Colour (0xff62d250) : juce::Colours::white); g.setFont (Theme::font (46.0f, true));
                g.drawText (juce::String (nm[((n % 12) + 12) % 12]) + juce::String (n / 12 - 1), a.withTrimmedBottom (50.0f), juce::Justification::centred);
                auto bar = a.reduced (30.0f, 0.0f).withTop (a.getBottom() - 46.0f).withHeight (14.0f);
                g.setColour (juce::Colours::white.withAlpha (0.12f)); g.fillRoundedRectangle (bar, 3.0f); g.setColour (juce::Colours::white.withAlpha (0.5f)); g.fillRect (bar.getCentreX() - 1.0f, bar.getY() - 4.0f, 2.0f, bar.getHeight() + 8.0f);
                const float px = bar.getCentreX() + juce::jlimit (-50.0f, 50.0f, cents) / 50.0f * bar.getWidth() * 0.5f; g.setColour (inTune ? juce::Colour (0xff62d250) : juce::Colour (0xffe8a23b)); g.fillEllipse (px - 8.0f, bar.getCentreY() - 8.0f, 16.0f, 16.0f);
                g.setColour (juce::Colour (0xff8d919c)); g.setFont (Theme::font (12.0f, true)); g.drawText (juce::String (f, 1) + " Hz   " + (cents >= 0 ? "+" : "") + juce::String (cents, 0) + " cents", a.withTop (a.getBottom() - 24.0f), juce::Justification::centred);
            }
            else { g.setColour (juce::Colour (0xff8d919c)); g.setFont (Theme::font (22.0f)); g.drawText ("Play a note", a, juce::Justification::centred); }
        }
    float detectedHz() const { return hz.load(); }
    private:
        juce::AudioParameterFloat *refA, *sens, *mute; std::vector<float> win; int fill = 0; std::atomic<float> hz { 0 };
    };
}
