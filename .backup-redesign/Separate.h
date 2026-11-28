#pragma once
#include <juce_dsp/juce_dsp.h>
#include <vector>

// Source separation by classical signal processing (no models): harmonic/percussive separation by median filtering the
// spectrogram (Fitzgerald 2010), and centre/side splitting of a stereo mix. These do not isolate instruments or vocals the way
// a trained model does; they split sustained from percussive material and centred from wide material.

namespace Separate
{
    /** Splits a mono signal. harm + perc is (very nearly) the input. */
    inline void hpssChannel (const float* in, int n, std::vector<float>& harm, std::vector<float>& perc, int kernel = 17)
    {
        constexpr int order = 11, N = 1 << order, hop = N / 4, bins = N / 2 + 1;
        juce::dsp::FFT fft (order);
        harm.assign ((size_t) n, 0.0f); perc.assign ((size_t) n, 0.0f);
        if (n < N) { harm.assign (in, in + n); return; }
        std::vector<float> win ((size_t) N);
        for (int i = 0; i < N; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) N);
        // find the scale the inverse transform applies, so that reconstruction is exact
        float invScale = 1.0f;
        {
            std::vector<float> d ((size_t) N * 2, 0.0f); d[10] = 1.0f;
            fft.performRealOnlyForwardTransform (d.data(), true); fft.performRealOnlyInverseTransform (d.data());
            if (std::abs (d[10]) > 1.0e-6f) invScale = 1.0f / d[10];
        }
        const int frames = (n - N) / hop + 1;
        std::vector<float> spec ((size_t) frames * bins * 2), mag ((size_t) frames * bins);
        std::vector<float> buf ((size_t) N * 2);
        for (int f = 0; f < frames; ++f)
        {
            for (int i = 0; i < N; ++i) buf[(size_t) i] = in[f * hop + i] * win[(size_t) i];
            std::fill (buf.begin() + N, buf.end(), 0.0f);
            fft.performRealOnlyForwardTransform (buf.data(), true);
            for (int k = 0; k < bins; ++k) { spec[((size_t) f * bins + k) * 2] = buf[(size_t) k * 2]; spec[((size_t) f * bins + k) * 2 + 1] = buf[(size_t) k * 2 + 1]; mag[(size_t) f * bins + k] = std::hypot (buf[(size_t) k * 2], buf[(size_t) k * 2 + 1]); }
        }
        std::vector<float> H (mag.size()), P (mag.size()), tmp ((size_t) kernel);
        const int half = kernel / 2;
        for (int f = 0; f < frames; ++f)
            for (int k = 0; k < bins; ++k)
            {
                int c = 0;
                for (int j = -half; j <= half; ++j) { const int ff = juce::jlimit (0, frames - 1, f + j); tmp[(size_t) c++] = mag[(size_t) ff * bins + k]; }
                std::nth_element (tmp.begin(), tmp.begin() + half, tmp.begin() + kernel);
                H[(size_t) f * bins + k] = tmp[(size_t) half];
                c = 0;
                for (int j = -half; j <= half; ++j) { const int kk = juce::jlimit (0, bins - 1, k + j); tmp[(size_t) c++] = mag[(size_t) f * bins + kk]; }
                std::nth_element (tmp.begin(), tmp.begin() + half, tmp.begin() + kernel);
                P[(size_t) f * bins + k] = tmp[(size_t) half];
            }
        std::vector<float> norm ((size_t) n, 0.0f);
        for (int pass = 0; pass < 2; ++pass)
        {
            auto& out = pass == 0 ? harm : perc;
            for (int f = 0; f < frames; ++f)
            {
                for (int k = 0; k < bins; ++k)
                {
                    const float h = H[(size_t) f * bins + k] * H[(size_t) f * bins + k], p = P[(size_t) f * bins + k] * P[(size_t) f * bins + k];
                    const float mask = (pass == 0 ? h : p) / (h + p + 1.0e-12f);
                    buf[(size_t) k * 2] = spec[((size_t) f * bins + k) * 2] * mask; buf[(size_t) k * 2 + 1] = spec[((size_t) f * bins + k) * 2 + 1] * mask;
                }
                fft.performRealOnlyInverseTransform (buf.data());
                for (int i = 0; i < N; ++i) { out[(size_t) (f * hop + i)] += buf[(size_t) i] * invScale * win[(size_t) i]; if (pass == 0) norm[(size_t) (f * hop + i)] += win[(size_t) i] * win[(size_t) i]; }
            }
        }
        for (int i = 0; i < n; ++i) { const float g = norm[(size_t) i] > 1.0e-3f ? 1.0f / norm[(size_t) i] : 0.0f; harm[(size_t) i] *= g; perc[(size_t) i] *= g; }
    }

    inline void hpss (const juce::AudioBuffer<float>& in, juce::AudioBuffer<float>& harm, juce::AudioBuffer<float>& perc)
    {
        const int n = in.getNumSamples(), chs = in.getNumChannels();
        harm.setSize (chs, n); perc.setSize (chs, n);
        for (int c = 0; c < chs; ++c)
        {
            std::vector<float> h, p;
            hpssChannel (in.getReadPointer (c), n, h, p);
            std::copy (h.begin(), h.end(), harm.getWritePointer (c)); std::copy (p.begin(), p.end(), perc.getWritePointer (c));
        }
    }

    /** Centre (what is the same in both channels: usually vocals, bass, kick) and sides (what differs). centre + sides = the input. */
    inline void centreSides (const juce::AudioBuffer<float>& in, juce::AudioBuffer<float>& centre, juce::AudioBuffer<float>& sides)
    {
        const int n = in.getNumSamples();
        centre.setSize (2, n); sides.setSize (2, n);
        const float* l = in.getReadPointer (0); const float* r = in.getReadPointer (in.getNumChannels() > 1 ? 1 : 0);
        for (int i = 0; i < n; ++i)
        {
            const float m = 0.5f * (l[i] + r[i]);
            centre.setSample (0, i, m); centre.setSample (1, i, m);
            sides.setSample (0, i, l[i] - m); sides.setSample (1, i, r[i] - m);
        }
    }
}
