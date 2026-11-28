#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <cmath>
#include <vector>
#include <array>
#include <atomic>

// Loudness measurement after ITU-R BS.1770-4 / EBU R128: K-weighting, momentary (400 ms), short-term (3 s),
// gated integrated loudness, loudness range, and true peak (4x oversampled).

class LoudnessMeter
{
public:
    struct Result { double integrated = -200, momentaryMax = -200, shortTermMax = -200, range = 0, truePeakDb = -200, samplePeakDb = -200; };

    /** Live use (audio thread): keeps only the momentary and short-term values, so nothing grows. */
    void setLive (bool on) { live = on; }
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        steps.reserve (40100);
        // stage 1: high shelf (+4 dB at ~1.68 kHz), stage 2: high-pass at ~38 Hz (coefficients from the BS.1770 analog prototypes)
        {
            const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
            const double K = std::tan (juce::MathConstants<double>::pi * f0 / sr), Vh = std::pow (10.0, G / 20.0), Vb = std::pow (Vh, 0.4996667741545416);
            const double a0 = 1.0 + K / Q + K * K;
            s1.b0 = (Vh + Vb * K / Q + K * K) / a0; s1.b1 = 2.0 * (K * K - Vh) / a0; s1.b2 = (Vh - Vb * K / Q + K * K) / a0;
            s1.a1 = 2.0 * (K * K - 1.0) / a0; s1.a2 = (1.0 - K / Q + K * K) / a0;
        }
        {
            const double f0 = 38.13547087602444, Q = 0.5003270373238773;
            const double K = std::tan (juce::MathConstants<double>::pi * f0 / sr);
            const double a0 = 1.0 + K / Q + K * K;
            s2.b0 = 1.0; s2.b1 = -2.0; s2.b2 = 1.0;
            s2.a1 = 2.0 * (K * K - 1.0) / a0; s2.a2 = (1.0 - K / Q + K * K) / a0;
        }
        reset();
    }
    void reset()
    {
        for (auto& c : ch) c = {};
        blockSize = (int) std::round (sr * 0.1);           // 100 ms steps; 400 ms windows overlap by 75 %
        acc = 0; fill = 0; steps.clear(); gatedBlocks.clear(); shortBlocks.clear();
        peak = 0; tp = 0; res = {};
        for (auto& h : hist) h.fill (0.0f);
        histPos[0] = histPos[1] = 0; stepsTotal = 0;
    }

    /** Feed audio (1 or 2 channels). Cheap enough for the audio thread (no allocation after the first few blocks). */
    void process (const float* const* in, int numCh, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            double e = 0;
            for (int c = 0; c < juce::jmin (2, numCh); ++c)
            {
                const float x = in[c][i];
                peak = juce::jmax (peak, std::abs (x));
                tp = juce::jmax (tp, truePeakOf (c, x));
                double y = ch[c].z1(s1, x); y = ch[c].z2(s2, y);
                e += y * y;
            }
            acc += e; ++fill;
            if (fill == blockSize) { endStep (acc / blockSize); acc = 0; fill = 0; }
        }
    }

    double momentary() const { return lufs (windowMean (4)); }
    double shortTerm() const { return lufs (windowMean (30)); }
    Result result() const
    {
        Result r = res;
        r.samplePeakDb = juce::Decibels::gainToDecibels (peak, -200.0f);
        r.truePeakDb = juce::Decibels::gainToDecibels (tp, -200.0f);
        // integrated: 400 ms blocks, absolute gate -70 LUFS, relative gate -10 LU
        std::vector<double> abs;
        for (double z : gatedBlocks) if (lufs (z) > -70.0) abs.push_back (z);
        if (! abs.empty())
        {
            double m = 0; for (double z : abs) m += z; m /= (double) abs.size();
            const double rel = lufs (m) - 10.0;
            double s = 0; int k = 0;
            for (double z : abs) if (lufs (z) > rel) { s += z; ++k; }
            if (k > 0) r.integrated = lufs (s / k);
        }
        // loudness range: 3 s blocks, gate -70 abs and -20 relative, 10th to 95th percentile
        std::vector<double> sb;
        for (double z : shortBlocks) if (lufs (z) > -70.0) sb.push_back (z);
        if (sb.size() > 1)
        {
            double m = 0; for (double z : sb) m += z; m /= (double) sb.size();
            const double rel = lufs (m) - 20.0;
            std::vector<double> l;
            for (double z : sb) if (lufs (z) > rel) l.push_back (lufs (z));
            if (l.size() > 1) { std::sort (l.begin(), l.end()); r.range = l[(size_t) ((l.size() - 1) * 0.95)] - l[(size_t) ((l.size() - 1) * 0.10)]; }
        }
        return r;
    }

    static Result analyse (const juce::AudioBuffer<float>& b, double sampleRate)
    {
        LoudnessMeter m; m.prepare (sampleRate);
        const float* p[2] = { b.getReadPointer (0), b.getReadPointer (b.getNumChannels() > 1 ? 1 : 0) };
        m.process (p, juce::jmin (2, b.getNumChannels()), b.getNumSamples());
        return m.result();
    }

private:
    struct Bq
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    };
    struct State
    {
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0, u1 = 0, u2 = 0, v1 = 0, v2 = 0;
        double z1 (const Bq& q, double x) { const double y = q.b0 * x + q.b1 * x1 + q.b2 * x2 - q.a1 * y1 - q.a2 * y2; x2 = x1; x1 = x; y2 = y1; y1 = y; return y; }
        double z2 (const Bq& q, double x) { const double y = q.b0 * x + q.b1 * u1 + q.b2 * u2 - q.a1 * v1 - q.a2 * v2; u2 = u1; u1 = x; v2 = v1; v1 = y; return y; }
    };
    static double lufs (double meanSquare) { return meanSquare > 0 ? -0.691 + 10.0 * std::log10 (meanSquare) : -200.0; }

    void endStep (double ms)
    {
        steps.push_back (ms);
        if (steps.size() > 40000) steps.erase (steps.begin(), steps.begin() + 10000);
        if (stepsTotal++ >= 3 && ! live) gatedBlocks.push_back (windowMean (4));
        if (stepsTotal >= 30 && (stepsTotal - 30) % 10 == 0 && ! live) shortBlocks.push_back (windowMean (30));
        const double m = lufs (windowMean (4)), s = lufs (windowMean (30));
        if (stepsTotal >= 4) res.momentaryMax = juce::jmax (res.momentaryMax, m);
        if (stepsTotal >= 30) res.shortTermMax = juce::jmax (res.shortTermMax, s);
    }
    double windowMean (size_t n) const
    {
        if (steps.size() < n) return 0;
        double s = 0; for (size_t i = steps.size() - n; i < steps.size(); ++i) s += steps[i];
        return s / (double) n;
    }
    /** Largest of the four sub-sample positions between the previous samples and this one (4x polyphase, 12 taps). */
    float truePeakOf (int c, float x)
    {
        auto& h = hist[(size_t) c];
        h[(size_t) histPos[c]] = x;
        float best = std::abs (x);
        for (int ph = 1; ph < 4; ++ph)
        {
            double s = 0;
            for (int k = -5; k <= 6; ++k)
            {
                const double d = k - ph * 0.25;
                const double w = 0.5 + 0.5 * std::cos (juce::MathConstants<double>::pi * d / 6.5);
                const double sinc = std::abs (d) < 1.0e-9 ? 1.0 : std::sin (juce::MathConstants<double>::pi * d) / (juce::MathConstants<double>::pi * d);
                s += h[(size_t) ((histPos[c] - 6 + k + 24) & 15)] * sinc * w;
            }
            best = juce::jmax (best, (float) std::abs (s));
        }
        histPos[c] = (histPos[c] + 1) & 15;
        return best;
    }

    bool live = false;
    double sr = 48000;
    Bq s1, s2;
    State ch[2];
    int blockSize = 4800, fill = 0;
    double acc = 0;
    std::vector<double> steps, gatedBlocks, shortBlocks;
    size_t stepsTotal = 0;
    float peak = 0, tp = 0;
    Result res;
public:
    float truePeakLinear() const { return tp; }
private:
    std::array<std::array<float, 16>, 2> hist {};
    int histPos[2] = { 0, 0 };
};
