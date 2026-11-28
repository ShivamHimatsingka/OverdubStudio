#pragma once
#include <juce_dsp/juce_dsp.h>
#include "Loudness.h"

// On-device assistants that look at the audio and suggest settings. They use measurements (spectrum, loudness), not models, and they
// only ever propose; the caller applies the result as ordinary, editable effects.
namespace Assist
{
    struct MasterPlan
    {
        double lufs = -200;                 // integrated loudness of the mix as measured
        double bandDb[4] = { 0, 0, 0, 0 };  // average level in four bands, dB
        static constexpr double bandHz[4] = { 110.0, 400.0, 1600.0, 6200.0 };
        float eq[4] = { 0, 0, 0, 0 };       // suggested gain for the low shelf and the two mid bells and the high shelf, dB
        float limiterGain = 0.0f;           // input gain into the limiter to reach the target loudness, dB
        float ceiling = -1.0f;
        bool ok = false;
    };

    /** Suggests a gentle tonal correction and a limiter gain.
        The spectrum is compared with a typical finished record, a power spectrum that falls by about 4.5 dB per octave; only the tilt
        between four bands is judged, never the overall level, and half of the difference is corrected, within +-3 dB. */
    inline MasterPlan planMaster (const juce::AudioBuffer<float>& mix, double rate, double targetLufs)
    {
        MasterPlan p;
        const int n = mix.getNumSamples();
        if (n < 8192 || rate < 8000) return p;
        constexpr int order = 12, N = 1 << order;
        juce::dsp::FFT fft (order);
        std::vector<float> win ((size_t) N), buf ((size_t) N * 2);
        for (int i = 0; i < N; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) N);
        std::vector<double> psd ((size_t) N / 2, 0.0);
        int frames = 0;
        for (int pos = 0; pos + N <= n; pos += N / 2)
        {
            double energy = 0;
            for (int i = 0; i < N; ++i)
            {
                float v = 0.0f; for (int c = 0; c < mix.getNumChannels(); ++c) v += mix.getSample (c, pos + i);
                v /= (float) juce::jmax (1, mix.getNumChannels());
                buf[(size_t) i] = v * win[(size_t) i]; energy += (double) v * v;
            }
            if (energy / N < 1.0e-8) continue;                      // skip silence
            std::fill (buf.begin() + N, buf.end(), 0.0f);
            fft.performRealOnlyForwardTransform (buf.data(), true);
            for (int b = 1; b < N / 2; ++b) { const double re = buf[(size_t) b * 2], im = buf[(size_t) b * 2 + 1]; psd[(size_t) b] += re * re + im * im; }
            ++frames;
        }
        if (frames < 2) return p;
        const double edges[5] = { 60.0, 220.0, 800.0, 3200.0, 12000.0 };
        for (int k = 0; k < 4; ++k)
        {
            const int lo = juce::jmax (1, (int) (edges[k] / rate * N)), hi = juce::jmin (N / 2 - 1, (int) (edges[k + 1] / rate * N));
            double sum = 0; for (int b = lo; b <= hi; ++b) sum += psd[(size_t) b];
            p.bandDb[k] = 10.0 * std::log10 (juce::jmax (1.0e-20, sum / (double) (hi - lo + 1) / frames));
        }
        double dev[4], mean = 0;
        for (int k = 0; k < 4; ++k) { dev[k] = p.bandDb[k] - (-4.5 * std::log2 (MasterPlan::bandHz[k] / 1000.0)); mean += dev[k] / 4.0; }
        for (int k = 0; k < 4; ++k) p.eq[k] = (float) juce::jlimit (-3.0, 3.0, -0.5 * (dev[k] - mean));
        p.lufs = LoudnessMeter::analyse (mix, rate).integrated;
        if (p.lufs > -100.0) p.limiterGain = (float) juce::jlimit (0.0, 18.0, targetLufs - p.lufs);
        p.ok = true;
        return p;
    }
}
