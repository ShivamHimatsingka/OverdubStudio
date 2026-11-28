#pragma once
#include <juce_dsp/juce_dsp.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <functional>
#include <vector>
#include "StemModel.h"

// Splits a stereo mix into drums, bass, other and vocals with the Demucs "htdemucs" network (Rouard, Massa, Defossez; MIT licence).
// Reproduces Demucs's own pipeline around the Core ML core: the same spectrogram (4096-point FFT, hop 1024, Hann, reflect padding),
// 7.8 s segments with 25 % overlap and a triangular cross-fade, and the same loudness normalisation.
namespace Stems
{
    constexpr int NFFT = 4096, HOP = 1024, BINS = StemModel::SpecBins, FRAMES = StemModel::SpecFrames, SEG = StemModel::SegmentSamples, PAD = HOP / 2 * 3;
    constexpr int Rate = 44100;
    inline const char* const names[4] = { "Drums", "Bass", "Other", "Vocals" };

    inline int reflect (int i, int n)
    {
        if (n <= 1) return 0;
        const int p = 2 * (n - 1);
        i %= p; if (i < 0) i += p;
        return i < n ? i : p - i;
    }

    struct Transform
    {
        juce::dsp::FFT fft { 12 };
        std::vector<float> win, env;
        float inverseScale = 1.0f;       // makes the inverse of "all ones" a unit impulse, as an inverse real FFT would
        static constexpr int fullLen = NFFT + HOP * (FRAMES + 4 - 1);

        Transform()
        {
            win.resize (NFFT);
            for (int i = 0; i < NFFT; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) NFFT);
            std::vector<std::complex<float>> a (NFFT, { 1.0f, 0.0f }), b (NFFT);
            fft.perform (a.data(), b.data(), true);
            inverseScale = std::abs (b[0].real()) > 1.0e-9f ? 1.0f / b[0].real() : 1.0f;
            env.assign ((size_t) fullLen, 0.0f);
            for (int f = 0; f < FRAMES + 4; ++f)
                for (int k = 0; k < NFFT; ++k) env[(size_t) (f * HOP + k)] += win[(size_t) k] * win[(size_t) k];
        }

        /** x: two channels of SEG samples. spec: [4][BINS][FRAMES]. */
        void forward (const float* const x[2], float* spec)
        {
            const int n = FRAMES * HOP + 2 * PAD;
            std::vector<float> a ((size_t) n);
            std::vector<std::complex<float>> in (NFFT), out (NFFT);
            for (int c = 0; c < 2; ++c)
            {
                for (int i = 0; i < n; ++i) a[(size_t) i] = x[c][reflect (i - PAD, SEG)];
                for (int f = 2; f < 2 + FRAMES; ++f)
                {
                    for (int k = 0; k < NFFT; ++k) in[(size_t) k] = { a[(size_t) reflect (f * HOP + k - NFFT / 2, n)] * win[(size_t) k], 0.0f };
                    fft.perform (in.data(), out.data(), false);
                    for (int b = 0; b < BINS; ++b)
                    {
                        spec[(size_t) ((2 * c) * BINS + b) * FRAMES + (size_t) (f - 2)] = out[(size_t) b].real() / 64.0f;
                        spec[(size_t) ((2 * c + 1) * BINS + b) * FRAMES + (size_t) (f - 2)] = out[(size_t) b].imag() / 64.0f;
                    }
                }
            }
        }

        /** z: [4][BINS][FRAMES] for one source (real and imaginary of both channels). Writes two channels of SEG samples. */
        void inverse (const float* z, float* const y[2])
        {
            std::vector<float> acc ((size_t) fullLen);
            std::vector<std::complex<float>> in (NFFT), out (NFFT);
            for (int c = 0; c < 2; ++c)
            {
                std::fill (acc.begin(), acc.end(), 0.0f);
                for (int f = 0; f < FRAMES; ++f)
                {
                    for (int b = 0; b < BINS; ++b)
                    {
                        const float re = z[(size_t) ((2 * c) * BINS + b) * FRAMES + (size_t) f] * 64.0f;
                        const float im = b == 0 ? 0.0f : z[(size_t) ((2 * c + 1) * BINS + b) * FRAMES + (size_t) f] * 64.0f;
                        in[(size_t) b] = { re, im };
                        if (b > 0) in[(size_t) (NFFT - b)] = { re, -im };
                    }
                    in[(size_t) BINS] = { 0.0f, 0.0f };              // the Nyquist bin was dropped before the network, and is zero after it
                    fft.perform (in.data(), out.data(), true);
                    const int base = (f + 2) * HOP;                    // two silent frames come first
                    for (int k = 0; k < NFFT; ++k) acc[(size_t) (base + k)] += out[(size_t) k].real() * inverseScale * win[(size_t) k];
                }
                for (int i = 0; i < SEG; ++i)
                {
                    const size_t p = (size_t) (NFFT / 2 + PAD + i);
                    y[c][i] = env[p] > 1.0e-11f ? acc[p] / env[p] : 0.0f;
                }
            }
        }
    };

    /** Mono or stereo audio at any rate to stereo at 44.1 kHz. */
    inline juce::AudioBuffer<float> toModelRate (const juce::AudioBuffer<float>& in, double rate)
    {
        const int L = in.getNumSamples();
        juce::AudioBuffer<float> st (2, L);
        st.copyFrom (0, 0, in, 0, 0, L); st.copyFrom (1, 0, in, in.getNumChannels() > 1 ? 1 : 0, 0, L);
        if (std::abs (rate - Rate) < 0.5) return st;
        const double ratio = rate / Rate;
        const int outLen = (int) std::ceil ((double) L / ratio);
        juce::AudioBuffer<float> o (2, outLen);
        for (int c = 0; c < 2; ++c) { juce::LagrangeInterpolator li; li.process (ratio, st.getReadPointer (c), o.getWritePointer (c), outLen); }
        return o;
    }
    inline juce::AudioBuffer<float> fromModelRate (const juce::AudioBuffer<float>& in, double rate, int frames)
    {
        juce::AudioBuffer<float> o (2, frames);
        if (std::abs (rate - Rate) < 0.5) { for (int c = 0; c < 2; ++c) { o.clear (c, 0, frames); o.copyFrom (c, 0, in, c, 0, juce::jmin (frames, in.getNumSamples())); } return o; }
        const double ratio = (double) Rate / rate;
        for (int c = 0; c < 2; ++c) { juce::LagrangeInterpolator li; li.process (ratio, in.getReadPointer (c), o.getWritePointer (c), frames); }
        return o;
    }

    /** in: stereo at 44.1 kHz. out gets four stereo buffers of the same length. progress returns false to cancel. */
    inline bool separate (const juce::AudioBuffer<float>& in, std::array<juce::AudioBuffer<float>, 4>& out,
                          const std::function<bool (float)>& progress, juce::String& error)
    {
        const int L = in.getNumSamples();
        if (L < 2048) { error = "The audio is too short to separate."; return false; }
        double sum = 0.0, sq = 0.0;
        for (int i = 0; i < L; ++i) { const double r = 0.5 * ((double) in.getSample (0, i) + in.getSample (1, i)); sum += r; sq += r * r; }
        const double mean = sum / L, sd = std::sqrt (juce::jmax (0.0, (sq - sum * mean) / juce::jmax (1, L - 1)));
        for (auto& o : out) { o.setSize (2, L); o.clear(); }
        if (sd < 1.0e-7) return true;                                   // silence in, silence out

        Transform tf;
        std::vector<float> mix ((size_t) 2 * SEG), spec ((size_t) 4 * BINS * FRAMES), freq ((size_t) 4 * 4 * BINS * FRAMES), time ((size_t) 4 * 2 * SEG), y ((size_t) 2 * SEG);
        std::vector<float> weight ((size_t) SEG), sumW ((size_t) L, 0.0f);
        const int half = SEG / 2;
        for (int i = 0; i < SEG; ++i) weight[(size_t) i] = (i < half ? (float) (i + 1) : (float) ((SEG - half) - (i - half))) / (float) half;
        const int stride = (int) (0.75 * SEG);
        const int chunks = (L + stride - 1) / stride;
        std::string e;
        for (int ci = 0, off = 0; off < L; off += stride, ++ci)
        {
            if (! progress ((float) ci / (float) chunks)) { error = "Cancelled."; return false; }
            const int len = juce::jmin (SEG, L - off);
            // a short last chunk is centred in a full-length window (real audio on both sides where there is some, zeros beyond the ends), as Demucs does
            const int delta = SEG - len, lead = delta / 2, first = off - lead;
            std::fill (mix.begin(), mix.end(), 0.0f);
            for (int c = 0; c < 2; ++c) for (int i = 0; i < SEG; ++i) { const int src = first + i; if (src >= 0 && src < L) mix[(size_t) c * SEG + (size_t) i] = (float) (((double) in.getSample (c, src) - mean) / sd); }
            const float* chans[2] = { mix.data(), mix.data() + SEG };
            tf.forward (chans, spec.data());
            if (! StemModel::run (mix.data(), spec.data(), freq.data(), time.data(), e)) { error = e; return false; }
            for (int s = 0; s < 4; ++s)
            {
                float* ych[2] = { y.data(), y.data() + SEG };
                tf.inverse (freq.data() + (size_t) s * 4 * BINS * FRAMES, ych);
                for (int c = 0; c < 2; ++c)
                {
                    float* dst = out[(size_t) s].getWritePointer (c) + off;
                    const float* t = time.data() + ((size_t) s * 2 + (size_t) c) * SEG;
                    for (int i = 0; i < len; ++i) dst[i] += weight[(size_t) i] * (y[(size_t) c * SEG + (size_t) (i + lead)] + t[i + lead]);
                }
            }
            for (int i = 0; i < len; ++i) sumW[(size_t) (off + i)] += weight[(size_t) i];
        }
        for (auto& o : out)
            for (int c = 0; c < 2; ++c)
            {
                auto* d = o.getWritePointer (c);
                for (int i = 0; i < L; ++i) d[i] = (float) ((double) d[i] / juce::jmax (1.0e-9f, sumW[(size_t) i]) * sd + mean);
            }
        progress (1.0f);
        return true;
    }
}
