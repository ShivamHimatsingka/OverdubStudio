#pragma once
// The rest of the stock effects, grouped as in Logic's plug-in menu. Every control is a parameter that the DSP reads,
// so nothing here is decorative.
#include <complex>

namespace Stock
{
    inline void paintShape (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour accent, const std::function<float (float)>& f, const juce::String& cap)
    {
        auto r = area.reduced (12.0f);
        g.setColour (juce::Colours::white.withAlpha (0.045f));
        for (int i = 1; i < 4; ++i) { g.fillRect (r.getX() + r.getWidth() * (float) i / 4, r.getY(), 1.0f, r.getHeight()); g.fillRect (r.getX(), r.getY() + r.getHeight() * (float) i / 4, r.getWidth(), 1.0f); }
        g.setColour (juce::Colours::white.withAlpha (0.10f)); g.drawLine (r.getX(), r.getBottom(), r.getRight(), r.getY(), 1.0f);
        juce::Path p;
        for (int x = 0; x <= (int) r.getWidth(); x += 2)
        {
            const float in = (float) x / r.getWidth() * 2.0f - 1.0f;
            const float y = r.getCentreY() - juce::jlimit (-1.0f, 1.0f, f (in)) * r.getHeight() * 0.5f;
            if (x == 0) p.startNewSubPath (r.getX(), y); else p.lineTo (r.getX() + (float) x, y);
        }
        g.setColour (accent.withAlpha (0.18f)); g.strokePath (p, juce::PathStrokeType (7.0f));
        g.setColour (accent.brighter (0.25f)); g.strokePath (p, juce::PathStrokeType (2.0f));
        g.setColour (juce::Colour (0xff8d919c)); g.setFont (Theme::font (10.0f, true)); g.drawText (cap, area.reduced (9.0f, 6.0f), juce::Justification::topLeft);
    }

    /** Echo pattern: bars at each repeat, left above the line and right below. */
    inline void paintTaps (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour accent, float tL, float tR, float fb, bool cross)
    {
        auto r = area.reduced (14.0f, 16.0f); const float mid = r.getCentreY();
        g.setColour (juce::Colours::white.withAlpha (0.08f)); g.fillRect (r.getX(), mid, r.getWidth(), 1.0f);
        g.setColour (juce::Colour (0xff8d919c)); g.setFont (Theme::font (9.0f, true));
        g.drawText ("L", r.withHeight (12.0f), juce::Justification::topRight); g.drawText ("R", r.withTop (r.getBottom() - 12.0f), juce::Justification::bottomRight);
        const float span = juce::jmax (0.05f, juce::jmax (tL, tR) * 0.001f * 6.0f);
        g.setColour (juce::Colours::white); g.fillRoundedRectangle (r.getX(), r.getY() + 4.0f, 4.0f, r.getHeight() - 8.0f, 2.0f);
        float level = 1.0f;
        for (int k = 1; k < 40 && level > 0.02f; ++k)
        {
            const bool wantL = cross ? (k % 2 == 1) : true;
            const float tl = tL * 0.001f * (float) (cross ? (k + 1) / 2 : k), tr = tR * 0.001f * (float) (cross ? (k + 1) / 2 : k);
            for (int side = 0; side < 2; ++side)
            {
                if (cross && ((side == 0) != wantL)) continue;
                const float at = side == 0 ? tl : tr; if (at > span) continue;
                const float x = r.getX() + r.getWidth() * at / span, h = (r.getHeight() * 0.5f - 6.0f) * level;
                g.setColour (accent.withAlpha (0.35f + 0.6f * level));
                if (side == 0) g.fillRoundedRectangle (x - 2.5f, mid - h - 1.0f, 5.0f, h, 2.0f); else g.fillRoundedRectangle (x - 2.5f, mid + 1.0f, 5.0f, h, 2.0f);
            }
            level *= juce::jmax (0.001f, fb);
        }
    }

    // =====================================================================================
    // DELAYS
    // =====================================================================================
    /** Echo: two independent times, feedback through a high-pass and low-pass, optional ping-pong. */
    class EchoFx : public StockFx
    {
    public:
        EchoFx() : StockFx ("Echo", juce::Colour (0xff3fc4b4))
        {
            tL = add ("timel", "Time L", 1, 2000, 375, 400, "ms"); tR = add ("timer", "Time R", 1, 2000, 500, 400, "ms");
            fb = add ("feedback", "Feedback", 0, 95, 40, 0, "%"); lo = add ("lowcut", "Low Cut", 20, 2000, 120, 300, "Hz"); hi = add ("highcut", "High Cut", 500, 20000, 8000, 4000, "Hz");
            pp = add ("pingpong", "Ping-Pong", 0, 1, 0); mix = add ("mix", "Mix", 0, 100, 30, 0, "%");
        }
        double getTailLengthSeconds() const override { return 10.0; }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& d : line) d.init ((int) (sr * 2.05) + 8); for (auto& s : sm) s = -1; for (auto& f : hp) f.reset(); for (auto& f : lp) f.reset(); }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const float f = fb->get() * 0.01f, m = mix->get() * 0.01f; const bool cross = pp->get() > 0.5f;
            const float tgt[2] = { (float) (tL->get() * 0.001 * rate), (float) (tR->get() * 0.001 * rate) };
            for (int c = 0; c < 2; ++c) { hp[c].set (SxBq::HP, lo->get(), 0.707, 0, rate); lp[c].set (SxBq::LP, hi->get(), 0.707, 0, rate); if (sm[c] < 0) sm[c] = tgt[c]; }
            float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                float w[2], in[2] = { d[0][i], d[1][i] };
                for (int c = 0; c < 2; ++c) { sm[c] += (tgt[c] - sm[c]) * 0.0006f; w[c] = line[c].read (sm[c]); fed[c] = lp[c].tick (hp[c].tick (w[c])); }
                line[0].write (in[0] + f * (cross ? fed[1] : fed[0]));
                line[1].write (in[1] + f * (cross ? fed[0] : fed[1]));
                d[0][i] = in[0] + m * w[0]; d[1][i] = in[1] + m * w[1];
            }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override { well (g, a); paintTaps (g, a, accent, tL->get(), tR->get(), fb->get() * 0.01f, pp->get() > 0.5f); caption (g, a, "ECHO  " + juce::String ((int) tL->get()) + " / " + juce::String ((int) tR->get()) + " ms"); }
        std::vector<std::pair<juce::String, juce::String>> factoryPresets() const override
        { return { { "Slapback", "timel=90;timer=110;feedback=10;lowcut=120;highcut=9000;pingpong=0;mix=30;" }, { "Ping-Pong Eighths", "timel=250;timer=250;feedback=55;lowcut=200;highcut=6500;pingpong=1;mix=35;" }, { "Long Dub", "timel=620;timer=930;feedback=70;lowcut=300;highcut=3500;pingpong=0;mix=40;" } }; }
    private:
        juce::AudioParameterFloat *tL, *tR, *fb, *lo, *hi, *pp, *mix;
        SxDelay line[2]; SxBq hp[2], lp[2]; float sm[2] = { -1, -1 }, fed[2] = { 0, 0 };
    };

    /** Stereo Delay: separate time and feedback per side, with a cross-feed between the sides. */
    class StereoDelayFx : public StockFx
    {
    public:
        StereoDelayFx() : StockFx ("Stereo Delay", juce::Colour (0xff3fc4b4))
        {
            tL = add ("timel", "Time L", 1, 2000, 300, 400, "ms"); tR = add ("timer", "Time R", 1, 2000, 450, 400, "ms");
            fL = add ("fbl", "Feedback L", 0, 95, 35, 0, "%"); fR = add ("fbr", "Feedback R", 0, 95, 35, 0, "%");
            xf = add ("cross", "Crossfeed", 0, 100, 0, 0, "%"); tone = add ("tone", "Tone", 500, 20000, 9000, 4000, "Hz"); mix = add ("mix", "Mix", 0, 100, 30, 0, "%");
        }
        double getTailLengthSeconds() const override { return 10.0; }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& d : line) d.init ((int) (sr * 2.05) + 8); lpz[0] = lpz[1] = 0; sm[0] = sm[1] = -1; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const float tgt[2] = { (float) (tL->get() * 0.001 * rate), (float) (tR->get() * 0.001 * rate) }, fb[2] = { fL->get() * 0.01f, fR->get() * 0.01f };
            const float x = xf->get() * 0.01f, m = mix->get() * 0.01f, k = SxOnePole::lpCoef (tone->get(), rate);
            float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int c = 0; c < 2; ++c) if (sm[c] < 0) sm[c] = tgt[c];
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                float w[2];
                for (int c = 0; c < 2; ++c) { sm[c] += (tgt[c] - sm[c]) * 0.0006f; w[c] = line[c].read (sm[c]); lpz[c] += k * (w[c] - lpz[c]); }
                const float in0 = d[0][i], in1 = d[1][i];
                line[0].write (in0 + fb[0] * (lpz[0] * (1 - x) + lpz[1] * x));
                line[1].write (in1 + fb[1] * (lpz[1] * (1 - x) + lpz[0] * x));
                d[0][i] = in0 + m * w[0]; d[1][i] = in1 + m * w[1];
            }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override { well (g, a); paintTaps (g, a, accent, tL->get(), tR->get(), juce::jmax (fL->get(), fR->get()) * 0.01f, false); caption (g, a, "STEREO DELAY"); }
        std::vector<std::pair<juce::String, juce::String>> factoryPresets() const override
        { return { { "Wide Quarters", "timel=375;timer=500;fbl=40;fbr=40;cross=20;tone=8000;mix=30;" }, { "Haas Doubler", "timel=18;timer=27;fbl=0;fbr=0;cross=0;tone=12000;mix=60;" } }; }
    private:
        juce::AudioParameterFloat *tL, *tR, *fL, *fR, *xf, *tone, *mix;
        SxDelay line[2]; float sm[2] = { -1, -1 }, lpz[2] = { 0, 0 };
    };

    /** Tape Delay: a delay whose repeats pass through tape saturation, wow and flutter, and a darkening filter. */
    class TapeDelayFx : public StockFx
    {
    public:
        TapeDelayFx() : StockFx ("Tape Delay", juce::Colour (0xffd9a441))
        {
            time = add ("time", "Time", 20, 1500, 420, 400, "ms"); fb = add ("feedback", "Feedback", 0, 100, 45, 0, "%");
            wow = add ("wow", "Wow", 0, 100, 25, 0, "%"); flutter = add ("flutter", "Flutter", 0, 100, 15, 0, "%");
            sat = add ("saturation", "Saturation", 0, 24, 6, 0, "dB"); tone = add ("tone", "Tone", 800, 12000, 4200, 3000, "Hz"); mix = add ("mix", "Mix", 0, 100, 30, 0, "%");
        }
        double getTailLengthSeconds() const override { return 10.0; }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& d : line) d.init ((int) (sr * 1.7) + 8); lpz[0] = lpz[1] = hpz[0] = hpz[1] = 0; sm = -1; wowLfo = {}; fluLfo = {}; wowLfo.ph = 0.1; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const float tgt = (float) (time->get() * 0.001 * rate), f = fb->get() * 0.01f, m = mix->get() * 0.01f, k = SxOnePole::lpCoef (tone->get(), rate), hk = SxOnePole::lpCoef (90.0, rate);
            const float wowD = wow->get() * 0.01f * 0.004f * (float) rate * 0.6f, fluD = flutter->get() * 0.01f * 0.0006f * (float) rate, drive = sxDb (sat->get());
            if (sm < 0) sm = tgt;
            float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                sm += (tgt - sm) * 0.0004f;
                const float mod = wowLfo.sine (0.55, rate) * wowD + fluLfo.sine (6.3, rate) * fluD + fluLfo.at (0.37, false) * fluD * 0.4f;
                for (int c = 0; c < 2; ++c)
                {
                    const float w = line[c].read (sm + mod);
                    lpz[c] += k * (w - lpz[c]); hpz[c] += hk * (lpz[c] - hpz[c]);
                    const float back = std::tanh ((lpz[c] - hpz[c]) * drive) / juce::jmax (1.0f, std::sqrt (drive));
                    const float in = d[c][i];
                    line[c].write (in + f * back);
                    d[c][i] = in + m * w;
                }
            }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); paintTaps (g, a, accent, time->get(), time->get(), fb->get() * 0.01f, false);
            // two little reels whose spin shows the tape running
            const float t = (float) (juce::Time::getMillisecondCounterHiRes() * 0.002);
            for (int s = 0; s < 2; ++s) { const auto c = juce::Point<float> (a.getRight() - 60.0f + (float) s * 38.0f, a.getY() + 28.0f); g.setColour (juce::Colour (0xff3a3d44)); g.fillEllipse (c.x - 14, c.y - 14, 28, 28); g.setColour (accent);
                for (int k2 = 0; k2 < 3; ++k2) { const float an = t + (float) k2 * 2.0944f; g.drawLine (c.x, c.y, c.x + 11 * std::cos (an), c.y + 11 * std::sin (an), 2.0f); } }
            caption (g, a, "TAPE DELAY  " + juce::String ((int) time->get()) + " ms");
        }
        std::vector<std::pair<juce::String, juce::String>> factoryPresets() const override
        { return { { "Worn Reel", "time=380;feedback=50;wow=55;flutter=35;saturation=10;tone=3000;mix=35;" }, { "Clean Studio Tape", "time=300;feedback=30;wow=8;flutter=5;saturation=3;tone=7000;mix=25;" } }; }
    private:
        juce::AudioParameterFloat *time, *fb, *wow, *flutter, *sat, *tone, *mix;
        SxDelay line[2]; float lpz[2] = { 0, 0 }, hpz[2] = { 0, 0 }, sm = -1; SxLfo wowLfo, fluLfo;
    };

    /** Sample Delay: delays each side by a whole number of samples (or milliseconds), for time-aligning microphones. */
    class SampleDelayFx : public StockFx
    {
    public:
        SampleDelayFx() : StockFx ("Sample Delay", juce::Colour (0xff6fa8dc))
        {
            l = add ("left", "Left", 0, 2000, 0, 0, ""); r = add ("right", "Right", 0, 2000, 0, 0, ""); ms = add ("ms", "Milliseconds (0/1)", 0, 1, 0); mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
        }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& d : line) d.init ((int) (sr * 2.1) + 8); }
        int samples (juce::AudioParameterFloat* p) const { return (int) std::round (ms->get() > 0.5f ? p->get() * 0.001 * rate : p->get()); }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const int dl[2] = { samples (l), samples (r) }; const float m = mix->get() * 0.01f;
            for (int c = 0; c < 2; ++c) { float* d = buf.getWritePointer (c); for (int i = 0; i < buf.getNumSamples(); ++i) { line[c].write (d[i]); d[i] = d[i] * (1 - m) + line[c].readInt (dl[c]) * m; } }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); auto r2 = a.reduced (16.0f, 14.0f); const float full = ms->get() > 0.5f ? 2000.0f : 2000.0f;
            for (int c = 0; c < 2; ++c)
            {
                auto row = juce::Rectangle<float> (r2.getX(), r2.getY() + (float) c * r2.getHeight() * 0.5f + 4.0f, r2.getWidth(), r2.getHeight() * 0.5f - 10.0f);
                g.setColour (juce::Colours::white.withAlpha (0.07f)); g.fillRoundedRectangle (row, 3.0f);
                const float v = (c == 0 ? l : r)->get() / full; g.setColour (accent); g.fillRoundedRectangle (row.withWidth (juce::jmax (3.0f, row.getWidth() * v)), 3.0f);
                g.setColour (juce::Colours::white); g.setFont (Theme::font (11.0f, true)); g.drawText (juce::String (c == 0 ? "L  " : "R  ") + juce::String (samples (c == 0 ? l : r)) + " samples", row.reduced (6, 0), juce::Justification::centredLeft);
            }
        }
    private:
        juce::AudioParameterFloat *l, *r, *ms, *mix; SxDelay line[2];
    };

    /** Delay Designer: eight taps, each with its own time and level, spread across the stereo field, with feedback and a filter. */
    class DelayDesignerFx : public StockFx
    {
    public:
        static constexpr int taps = 8;
        DelayDesignerFx() : StockFx ("Delay Designer", juce::Colour (0xff3fc4b4))
        {
            for (int k = 0; k < taps; ++k)
            {
                ids.push_back (juce::String ("t") + juce::String (k + 1)); ids.push_back (juce::String ("l") + juce::String (k + 1));
                t[k] = add (ids[(size_t) k * 2].toRawUTF8(), (juce::String ("Tap ") + juce::String (k + 1) + " Time").toRawUTF8(), 0, 2000, 125.0f * (float) (k + 1), 500, "ms");
                lv[k] = add (ids[(size_t) k * 2 + 1].toRawUTF8(), (juce::String ("Tap ") + juce::String (k + 1) + " Level").toRawUTF8(), -60, 0, k < 6 ? -4.0f - 3.0f * (float) k : -60.0f, 0, "dB");
            }
            fb = add ("feedback", "Feedback", 0, 95, 25, 0, "%"); cut = add ("cutoff", "Cutoff", 200, 20000, 7000, 3000, "Hz"); sp = add ("spread", "Spread", 0, 100, 60, 0, "%"); mix = add ("mix", "Mix", 0, 100, 35, 0, "%");
        }
        double getTailLengthSeconds() const override { return 12.0; }
        void prepareToPlay (double sr, int) override { rate = sr; line.init ((int) (sr * 2.2) + 8); lpz = 0; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const float f = fb->get() * 0.01f, m = mix->get() * 0.01f, k = SxOnePole::lpCoef (cut->get(), rate), spread = sp->get() * 0.01f;
            float gl[taps], gr[taps], ts[taps];
            for (int j = 0; j < taps; ++j)
            {
                ts[j] = (float) (t[j]->get() * 0.001 * rate); const float g = lv[j]->get() <= -59.9f ? 0.0f : sxDb (lv[j]->get());
                const float pan = (j % 2 == 0 ? -1.0f : 1.0f) * spread * (0.4f + 0.6f * (float) (j / 2) / 3.0f); const float a = (pan * 0.5f + 0.5f) * juce::MathConstants<float>::halfPi;
                gl[j] = g * std::cos (a) * 1.414f; gr[j] = g * std::sin (a) * 1.414f;
            }
            float* d0 = buf.getWritePointer (0); float* d1 = buf.getWritePointer (1);
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                const float in = (d0[i] + d1[i]) * 0.5f; float wl = 0, wr = 0, sum = 0;
                for (int j = 0; j < taps; ++j) { if (gl[j] == 0.0f && gr[j] == 0.0f) continue; const float s = line.read (juce::jmax (1.0f, ts[j])); wl += s * gl[j]; wr += s * gr[j]; sum += s * (gl[j] + gr[j]) * 0.5f; }
                lpz += k * (sum - lpz); line.write (in + f * lpz);
                d0[i] += m * wl; d1[i] += m * wr;
            }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); auto r2 = a.reduced (14.0f, 14.0f); float span = 100.0f; for (int j = 0; j < taps; ++j) span = juce::jmax (span, t[j]->get());
            for (int j = 0; j < taps; ++j)
            {
                const float x = r2.getX() + r2.getWidth() * t[j]->get() / (span * 1.05f), h = r2.getHeight() * juce::jlimit (0.0f, 1.0f, (lv[j]->get() + 60.0f) / 60.0f);
                g.setColour (accent.withAlpha (lv[j]->get() <= -59.9f ? 0.12f : 0.9f)); g.fillRoundedRectangle (x - 4.0f, r2.getBottom() - h, 8.0f, juce::jmax (2.0f, h), 2.0f);
                g.setColour (juce::Colours::white.withAlpha (0.8f)); g.setFont (Theme::font (9.0f, true)); g.drawText (juce::String (j + 1), (int) x - 8, (int) r2.getBottom() - 12, 16, 11, juce::Justification::centred);
            }
            caption (g, a, "DELAY DESIGNER");
        }
        std::vector<std::pair<juce::String, juce::String>> factoryPresets() const override
        { return { { "Rhythmic Eighths", "t1=125;l1=-3;t2=250;l2=-9;t3=375;l3=-6;t4=500;l4=-12;t5=625;l5=-60;t6=750;l6=-60;t7=875;l7=-60;t8=1000;l8=-60;feedback=20;cutoff=6000;spread=70;mix=35;" } }; }
    private:
        std::vector<juce::String> ids; juce::AudioParameterFloat *t[taps], *lv[taps], *fb, *cut, *sp, *mix; SxDelay line; float lpz = 0;
    };

    // =====================================================================================
    // DISTORTION
    // =====================================================================================
    /** Clip Distortion: hard (soft-knee) clipping with a ceiling, asymmetry, tone and output. */
    class ClipDistortionFx : public StockFx
    {
    public:
        ClipDistortionFx() : StockFx ("Clip Distortion", juce::Colour (0xffff7043))
        {
            drive = add ("drive", "Drive", 0, 48, 14, 0, "dB"); ceil = add ("ceiling", "Ceiling", -24, 0, -6, 0, "dB"); knee = add ("knee", "Knee", 0, 100, 20, 0, "%");
            sym = add ("symmetry", "Symmetry", -100, 100, 0, 0, "%"); tone = add ("tone", "Tone", 500, 20000, 9000, 3000, "Hz"); out = add ("output", "Output", -24, 12, 0, 0, "dB"); mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
        }
        void prepareToPlay (double sr, int) override { rate = sr; lpz[0] = lpz[1] = 0; }
        float shape (float x) const
        {
            const float c = sxDb (ceil->get()), s = sym->get() * 0.01f, kn = knee->get() * 0.01f, y = x * sxDb (drive->get());
            const float lim = y >= 0 ? c * (1.0f + 0.6f * s) : c * (1.0f - 0.6f * s);
            const float hard = juce::jlimit (-c * (1.0f - 0.6f * s), c * (1.0f + 0.6f * s), y), soft = lim * std::tanh (y / juce::jmax (1.0e-3f, lim));
            return hard * (1.0f - kn) + soft * kn;
        }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const float m = mix->get() * 0.01f, o = sxDb (out->get()), k = SxOnePole::lpCoef (tone->get(), rate);
            for (int c = 0; c < 2; ++c) { float* d = buf.getWritePointer (c); for (int i = 0; i < buf.getNumSamples(); ++i) { lpz[c] += k * (shape (d[i]) - lpz[c]); d[i] = (d[i] * (1 - m) + lpz[c] * m) * o; } }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override { well (g, a); paintShape (g, a, accent, [this] (float x) { return shape (x); }, "CLIP CURVE"); }
        std::vector<std::pair<juce::String, juce::String>> factoryPresets() const override
        { return { { "Gentle Squash", "drive=8;ceiling=-3;knee=70;symmetry=0;tone=12000;output=-2;mix=100;" }, { "Brickwall Crunch", "drive=30;ceiling=-8;knee=0;symmetry=25;tone=6000;output=-4;mix=100;" } }; }
    private:
        juce::AudioParameterFloat *drive, *ceil, *knee, *sym, *tone, *out, *mix; float lpz[2] = { 0, 0 };
    };


    /** Distortion II: a three-stage amp-style distortion (pre-filter, asymmetric clipping, post EQ) with three voicings. */
    class Distortion2Fx : public StockFx
    {
    public:
        Distortion2Fx() : StockFx ("Distortion II", juce::Colour (0xffff5a36))
        {
            model = add ("model", "Voicing", 0, 2, 0); drive = add ("drive", "Drive", 0, 48, 20, 0, "dB"); bias = add ("bias", "Bias", 0, 100, 30, 0, "%");
            lowcut = add ("lowcut", "Low Cut", 20, 800, 90, 200, "Hz"); highcut = add ("highcut", "High Cut", 1000, 20000, 6500, 4000, "Hz"); body = add ("body", "Body", -12, 12, 0, 0, "dB"); out = add ("output", "Output", -24, 12, -6, 0, "dB"); mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
        }
        juce::StringArray choiceLabels() const override { return { "Tube", "Transistor", "Fuzz" }; }
        juce::AudioParameterFloat* choiceParam() const override { return model; }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& f : pre) f.reset(); for (auto& f : post) f.reset(); for (auto& f : bd) f.reset(); dc[0] = dc[1] = 0; }
        float shape (float x) const
        {
            const float y = x * sxDb (drive->get()), b = bias->get() * 0.008f;
            switch (mode (model))
            {
                case 0: return std::tanh (y + b) - std::tanh (b) + 0.15f * std::tanh (2 * y) * b;
                case 1: return juce::jlimit (-1.0f, 1.0f, 1.5f * y - 0.5f * y * y * y * (std::abs (y) < 1 ? 1.0f : 0.0f)) * 0.9f;
                default: return std::tanh (y * 3.0f + b * 2.0f) * (y > 0 ? 1.0f : 0.8f);
            }
        }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const float m = mix->get() * 0.01f, o = sxDb (out->get());
            for (int c = 0; c < 2; ++c) { pre[c].set (SxBq::HP, lowcut->get(), 0.707, 0, rate); post[c].set (SxBq::LP, highcut->get(), 0.8, 0, rate); bd[c].set (SxBq::LowShelf, 180, 0.7, body->get(), rate); }
            for (int c = 0; c < 2; ++c) { float* d = buf.getWritePointer (c); for (int i = 0; i < buf.getNumSamples(); ++i)
            { const float w = shape (pre[c].tick (d[i])); dc[c] += 0.0005f * (w - dc[c]); const float y = post[c].tick (bd[c].tick (w - dc[c])); d[i] = (d[i] * (1 - m) + y * m) * o; } }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override { well (g, a); paintShape (g, a, accent, [this] (float x) { return shape (x); }, "DISTORTION II"); }
        std::vector<std::pair<juce::String, juce::String>> factoryPresets() const override
        { return { { "Vintage Crunch", "model=0;drive=16;bias=35;lowcut=100;highcut=5500;body=2;output=-5;mix=100;" }, { "Fuzz Face", "model=2;drive=28;bias=50;lowcut=140;highcut=4200;body=-2;output=-9;mix=100;" } }; }
    private:
        juce::AudioParameterFloat *model, *drive, *bias, *lowcut, *highcut, *body, *out, *mix; SxBq pre[2], post[2], bd[2]; float dc[2] = { 0, 0 };
    };

    /** Phase Distortion: a short delay whose length is swept by an oscillator and/or by the signal's own level, so the waveform's phase is bent. */
    class PhaseDistortionFx : public StockFx
    {
    public:
        PhaseDistortionFx() : StockFx ("Phase Distortion", juce::Colour (0xffb06cff))
        {
            delay = add ("delay", "Delay", 0.1f, 20, 4, 5, "ms"); inten = add ("intensity", "Intensity", 0, 100, 50, 0, "%"); rt = add ("rate", "Rate", 0.05f, 20, 1.2f, 2, "Hz");
            follow = add ("follow", "Follow Input", 0, 100, 0, 0, "%"); mix = add ("mix", "Mix", 0, 100, 50, 0, "%");
        }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& d : line) d.init ((int) (sr * 0.05) + 8); env = {}; lfo = {}; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const float base = (float) (delay->get() * 0.001 * rate), a = inten->get() * 0.01f, f = follow->get() * 0.01f, m = mix->get() * 0.01f, ea = SxEnv::coef (3, rate), er = SxEnv::coef (60, rate);
            float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                const float e = env.tick ((d[0][i] + d[1][i]) * 0.5f, ea, er), lf = lfo.sine (rt->get(), rate);
                const float mod = lf * (1 - f) + (juce::jlimit (0.0f, 1.0f, e * 3.0f) * 2.0f - 1.0f) * f;
                const float dl = juce::jmax (1.0f, base * (1.0f + a * mod * 0.95f));
                for (int c = 0; c < 2; ++c) { line[c].write (d[c][i]); d[c][i] = d[c][i] * (1 - m) + line[c].read (dl) * m; }
            }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override { well (g, a); LfoScopeAdapter::paint (g, a.reduced (12.0f), accent, rt->get(), inten->get() * 0.01f); caption (g, a, "DELAY SWEEP"); }
    private:
        struct LfoScopeAdapter { static void paint (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour accent, float hz, float depth) { LfoScope::paint (g, r, accent, hz, depth, 0.0f, false); } };
        juce::AudioParameterFloat *delay, *inten, *rt, *follow, *mix; SxDelay line[2]; SxEnv env; SxLfo lfo;
    };

    /** Fuzz-Wah: a fuzz box into a wah, worked by hand (Position) or by playing dynamics (Auto). */
    class FuzzWahFx : public StockFx
    {
    public:
        FuzzWahFx() : StockFx ("Fuzz-Wah", juce::Colour (0xffe8a23b))
        {
            fuzz = add ("fuzz", "Fuzz", 0, 100, 55, 0, "%"); pos = add ("position", "Wah Position", 0, 100, 50, 0, "%"); autoW = add ("auto", "Auto Wah (0/1)", 0, 1, 0);
            sens = add ("sensitivity", "Sensitivity", 0, 100, 60, 0, "%"); res = add ("resonance", "Resonance", 0.5f, 12, 4, 3, ""); level = add ("level", "Level", -24, 12, -4, 0, "dB"); mix = add ("mix", "Mix", 0, 100, 100, 0, "%");
        }
        void prepareToPlay (double sr, int) override { rate = sr; for (auto& f : bp) f.reset(); env = {}; cur = 0.5f; }
        void process (juce::AudioBuffer<float>& buf) override
        {
            const float fz = fuzz->get() * 0.01f, m = mix->get() * 0.01f, lv = sxDb (level->get()), g = 1.0f + fz * fz * 60.0f, ea = SxEnv::coef (4, rate), er = SxEnv::coef (90, rate);
            float* d[2] = { buf.getWritePointer (0), buf.getWritePointer (1) };
            for (int i = 0; i < buf.getNumSamples(); ++i)
            {
                const float e = env.tick ((d[0][i] + d[1][i]) * 0.5f, ea, er);
                const float target = autoW->get() > 0.5f ? juce::jlimit (0.0f, 1.0f, e * sens->get() * 0.05f) : pos->get() * 0.01f;
                cur += (target - cur) * 0.01f;
                if ((i & 15) == 0) for (int c = 0; c < 2; ++c) bp[c].set (SxBq::BP, 320.0 * std::pow (2.0, cur * 2.8), res->get(), 0, rate);
                for (int c = 0; c < 2; ++c)
                {
                    const float x = d[c][i], f = std::tanh (x * g + 0.1f * fz) * (0.7f + 0.3f * (1 - fz));
                    const float w = bp[c].tick (f) * (1.0f + res->get() * 0.12f);
                    d[c][i] = (x * (1 - m) + w * m) * lv;
                }
            }
        }
        void paintDisplay (juce::Graphics& g, juce::Rectangle<float> a) override
        {
            well (g, a); auto r = a.reduced (14.0f, 12.0f); juce::Path p; const float c = autoW->get() > 0.5f ? cur : pos->get() * 0.01f;
            for (int x = 0; x <= (int) r.getWidth(); x += 2)
            {
                const double f = 20.0 * std::pow (1000.0, (double) x / r.getWidth()); SxBq q; q.set (SxBq::BP, 320.0 * std::pow (2.0, c * 2.8), res->get(), 0, rate > 0 ? rate : 48000);
                const float y = r.getBottom() - juce::jlimit (0.0f, 1.0f, (float) (q.magDb (f, rate > 0 ? rate : 48000) + 40.0) / 52.0f) * r.getHeight();
                if (x == 0) p.startNewSubPath (r.getX(), y); else p.lineTo (r.getX() + (float) x, y);
            }
            glowPath (g, p); caption (g, a, "WAH FILTER");
        }
    private:
        juce::AudioParameterFloat *fuzz, *pos, *autoW, *sens, *res, *level, *mix; SxBq bp[2]; SxEnv env; float cur = 0.5f;
    };
}

#include "StockFx2.h"
#include "StockFx3.h"
#include "StockFx4.h"
#include "StockFx5.h"
#include "StockFx6.h"
#include "StockLogic.h"

namespace Stock
{
    /** Everything below is Logic's own set, by Logic's names. (EQ, Compressor, Linear Phase EQ, Gain, Space Designer and Loudness Meter live in Effects.h.) */
    inline juce::StringArray names()
    {
        return { "Limiter", "Adaptive Limiter", "Noise Gate", "DeEsser", "Expander", "Enveloper", "Multipressor",
                 "ChromaVerb", "PlatinumVerb", "EnVerb",
                 "Echo", "Stereo Delay", "Tape Delay", "Sample Delay", "Delay Designer",
                 "Chorus", "Ensemble", "Flanger", "Phaser", "Microphaser", "Modulation Delay", "Tremolo", "Rotor Cabinet", "Scanner Vibrato",
                 "Overdrive", "Distortion", "Distortion II", "Clip Distortion", "Phase Distortion", "Fuzz-Wah", "Bitcrusher", "AutoFilter",
                 "Fat EQ", "Single Band EQ", "Match EQ", "EVOC 20 Filterbank", "EVOC 20 TrackOscillator", "Spektral Gate", "Denoiser",
                 "Pitch Shifter", "Pitch Correction", "Vocal Transformer", "Amp Designer", "Bass Amp Designer", "Pedalboard",
                 "Directional Mixer", "Stereo Spread", "Binaural Panner", "Exciter", "SubBass", "MultiMeter", "Tuner", "Test Oscillator" };
    }
    template <class T> std::unique_ptr<juce::AudioProcessor> make() { return std::make_unique<T>(); }
    inline std::unique_ptr<juce::AudioProcessor> create (const juce::String& n)
    {
        static const std::map<juce::String, std::unique_ptr<juce::AudioProcessor> (*)()> table = {
            { "Limiter", make<LimiterFx> }, { "Noise Gate", make<NoiseGateFx> }, { "DeEsser", make<DeEsserFx> }, { "Multipressor", make<MultipressorFx> }, { "ChromaVerb", make<ChromaVerbFx> },
            { "Chorus", make<ChorusFx> }, { "Flanger", make<FlangerFx> }, { "Phaser", make<PhaserFx> }, { "Tremolo", make<TremoloFx> }, { "Overdrive", make<OverdriveFx> }, { "AutoFilter", make<AutoFilterFx> }, { "Pitch Shifter", make<PitchShifterFx> }, { "Bitcrusher", make<BitcrusherFx> },
            { "Echo", make<EchoFx> }, { "Stereo Delay", make<StereoDelayFx> }, { "Tape Delay", make<TapeDelayFx> }, { "Sample Delay", make<SampleDelayFx> }, { "Delay Designer", make<DelayDesignerFx> },
            { "Clip Distortion", make<ClipDistortionFx> }, { "Distortion", make<DistortionFx> }, { "Distortion II", make<Distortion2Fx> }, { "Phase Distortion", make<PhaseDistortionFx> }, { "Fuzz-Wah", make<FuzzWahFx> },
            { "Adaptive Limiter", make<AdaptiveLimiterFx> }, { "Expander", make<ExpanderFx> }, { "Enveloper", make<EnveloperFx> }, { "Fat EQ", make<FatEqFx> }, { "Single Band EQ", make<SingleBandEqFx> }, { "Match EQ", make<MatchEqFx> },
            { "EVOC 20 Filterbank", make<Evoc20FilterbankFx> }, { "EVOC 20 TrackOscillator", make<Evoc20TrackOscFx> }, { "Spektral Gate", make<SpektralGateFx> }, { "Denoiser", make<DenoiserFx> },
            { "Ensemble", make<EnsembleFx> }, { "Microphaser", make<MicrophaserFx> }, { "Modulation Delay", make<ModulationDelayFx> }, { "Rotor Cabinet", make<RotorCabinetFx> }, { "Scanner Vibrato", make<ScannerVibratoFx> },
            { "Stereo Spread", make<StereoSpreadFx> }, { "Binaural Panner", make<BinauralPannerFx> }, { "Directional Mixer", make<DirectionalMixerFx> }, { "MultiMeter", make<MultiMeterFx> }, { "Test Oscillator", make<TestOscillatorFx> },
            { "Exciter", make<ExciterFx> }, { "SubBass", make<SubBassFx> }, { "Tuner", make<TunerFx> }, { "PlatinumVerb", make<PlatinumVerbFx> }, { "EnVerb", make<EnVerbFx> },
            { "Pitch Correction", make<PitchCorrectionFx> }, { "Vocal Transformer", make<VocalTransformerFx> }, { "Amp Designer", make<AmpDesignerFx> }, { "Bass Amp Designer", make<BassAmpFx> }, { "Pedalboard", make<PedalboardFx> } };
        auto it = table.find (n); return it == table.end() ? nullptr : it->second();
    }
}
