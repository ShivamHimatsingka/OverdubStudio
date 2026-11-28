#pragma once
#include "AudioStream.h"
#include <signalsmith-stretch.h>
#include <functional>

// Time-stretching and pitch-shifting of audio regions, rendered ahead of playback (and for bounces).
// Uses Signalsmith Stretch (MIT licence), kept under third_party/.

namespace Stretch
{
    struct Request
    {
        std::shared_ptr<const AudioData> src;
        double offsetSec = 0;               // where the slice starts in the file
        double srcDurSec = 0;               // how much of the file is used
        double outDurSec = 0;               // how long the result is
        double pitchSemitones = 0;
        bool preserveFormants = false;
        bool reverse = false;               // play the slice backwards
        /** Maps a time in the result (seconds) to the matching time in the slice (seconds). Must increase. */
        std::function<double (double)> srcAt;
    };

    /** Renders the stretched audio into memory. Returns nullptr if cancelled. */
    inline std::shared_ptr<AudioData> render (const Request& rq, const std::atomic<bool>* cancel = nullptr)
    {
        const auto& src = *rq.src;
        const double sr = src.sr;
        const int ch = juce::jlimit (1, 2, src.channels);
        const juce::int64 outLen = juce::jmax<juce::int64> (1, (juce::int64) std::llround (rq.outDurSec * sr));
        auto out = std::make_shared<AudioData>();
        out->sr = sr; out->channels = ch; out->length = outLen;
        out->buf.setSize (ch, (int) outLen);
        out->buf.clear();

        signalsmith::stretch::SignalsmithStretch<float> st;
        st.presetDefault (ch, (float) sr);
        st.setTransposeSemitones ((float) rq.pitchSemitones);
        if (rq.preserveFormants && std::abs (rq.pitchSemitones) > 1.0e-6) { st.setFormantFactor (1.0f, true); st.setFormantBase (200.0f / (float) sr); }
        const int inLat = st.inputLatency(), outLat = st.outputLatency();
        const juce::int64 srcStart = (juce::int64) std::llround (rq.offsetSec * sr);
        const juce::int64 srcLen = (juce::int64) std::llround (rq.srcDurSec * sr);

        std::vector<std::vector<float>> in ((size_t) ch);
        std::vector<float*> inPtr ((size_t) ch);
        auto fetch = [&] (juce::int64 x, int n)
        {
            for (int c = 0; c < ch; ++c)
            {
                in[(size_t) c].assign ((size_t) n, 0.0f);
                if (rq.reverse)      // read the mirrored part of the slice, then turn it around
                {
                    src.copyRange (c, srcStart + srcLen - (x + n), n, in[(size_t) c].data());
                    std::reverse (in[(size_t) c].begin(), in[(size_t) c].end());
                }
                else src.copyRange (c, srcStart + x, n, in[(size_t) c].data());
                for (int i = 0; i < n; ++i) if (x + i < 0 || x + i >= srcLen) in[(size_t) c][(size_t) i] = 0.0f;   // nothing outside the slice
                inPtr[(size_t) c] = in[(size_t) c].data();
            }
        };
        fetch (0, inLat);
        st.seek (inPtr.data(), inLat, 1.0);
        juce::int64 fed = inLat, produced = 0;
        const juce::int64 total = outLen + outLat;
        const int chunk = 2048;
        std::vector<std::vector<float>> outBuf ((size_t) ch, std::vector<float> ((size_t) chunk));
        std::vector<float*> outPtr ((size_t) ch);
        for (int c = 0; c < ch; ++c) outPtr[(size_t) c] = outBuf[(size_t) c].data();
        while (produced < total)
        {
            if (cancel != nullptr && cancel->load()) return nullptr;
            const int n = (int) juce::jmin<juce::int64> (chunk, total - produced);
            const double processingTime = (double) (produced + n) / sr;
            const juce::int64 target = (juce::int64) std::llround (rq.srcAt (processingTime) * sr) + inLat;
            const int nIn = (int) juce::jmax<juce::int64> (0, target - fed);
            fetch (fed - inLat, nIn);
            st.process (inPtr.data(), nIn, outPtr.data(), n);
            fed += nIn;
            for (int i = 0; i < n; ++i)
            {
                const juce::int64 k = produced + i - outLat;           // the first outLat samples are pre-roll
                if (k >= 0 && k < outLen) for (int c = 0; c < ch; ++c) out->buf.setSample (c, (int) k, outBuf[(size_t) c][(size_t) i]);
            }
            produced += n;
        }
        out->peaks.assign ((size_t) (outLen / AudioData::peakStep + 1), 0.0f);
        for (int c = 0; c < ch; ++c)
        {
            const float* p = out->buf.getReadPointer (c);
            for (juce::int64 i = 0; i < outLen; ++i) { auto& pk = out->peaks[(size_t) (i / AudioData::peakStep)]; pk = juce::jmax (pk, std::abs (p[i])); }
        }
        out->peaksReady = true;
        return out;
    }
}

// Tempo and beat detection ---------------------------------------------------------------------------------------
#include <juce_dsp/juce_dsp.h>
namespace Analysis
{
    /** How strongly each of the 12 pitch classes is present in a stretch of audio (a chromagram summed over time), from 65 Hz to 2 kHz. */
    inline std::vector<double> chroma (const AudioData& d, double fromSec, double toSec)
    {
        std::vector<double> out (12, 0.0);
        toSec = juce::jmin (toSec, d.seconds());
        if (toSec - fromSec < 0.5) return out;
        constexpr int order = 13, N = 1 << order;                         // 8192-point frames
        juce::dsp::FFT fft (order);
        std::vector<float> frame ((size_t) N * 2), mono ((size_t) N), tmp ((size_t) N);
        std::vector<float> window ((size_t) N);
        for (int i = 0; i < N; ++i) window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) N);
        const juce::int64 start = (juce::int64) (fromSec * d.sr), total = (juce::int64) ((toSec - fromSec) * d.sr);
        const int hop = N / 2;
        for (juce::int64 pos = 0; pos + N <= total; pos += hop)
        {
            std::fill (mono.begin(), mono.end(), 0.0f);
            for (int c = 0; c < d.channels; ++c) { d.copyRange (c, start + pos, N, tmp.data()); for (int i = 0; i < N; ++i) mono[(size_t) i] += tmp[(size_t) i] / (float) d.channels; }
            for (int i = 0; i < N; ++i) frame[(size_t) i] = mono[(size_t) i] * window[(size_t) i];
            std::fill (frame.begin() + N, frame.end(), 0.0f);
            fft.performRealOnlyForwardTransform (frame.data(), true);
            for (int k = 1; k < N / 2; ++k)
            {
                const double f = k * d.sr / N;
                if (f < 65.0 || f > 2000.0) continue;
                const double mag = std::hypot (frame[(size_t) k * 2], frame[(size_t) k * 2 + 1]);
                const double midi = 69.0 + 12.0 * std::log2 (f / 440.0);
                const int pc = ((int) std::lround (midi) % 12 + 12) % 12;
                if (std::abs (midi - std::round (midi)) < 0.35) out[(size_t) pc] += mag / (1.0 + f / 500.0);       // only bins close to a semitone, bass weighted a little more
            }
        }
        return out;
    }

    struct MonoNote { double startSec, durSec; int midi; int velocity; };

    /** One voice at a time: finds the pitch every ~12 ms (YIN, 70 Hz to 1.2 kHz), and joins steady runs into notes. */
    inline std::vector<MonoNote> monophonicNotes (const AudioData& d, double fromSec, double toSec, double gateDb = -45.0)
    {
        std::vector<MonoNote> out;
        toSec = juce::jmin (toSec, d.seconds());
        if (toSec - fromSec < 0.1) return out;
        const int win = 2048, hop = 512, maxLag = (int) (d.sr / 70.0), minLag = (int) (d.sr / 1200.0);
        if (maxLag * 2 > win) return out;
        const juce::int64 start = (juce::int64) (fromSec * d.sr), total = (juce::int64) ((toSec - fromSec) * d.sr);
        std::vector<float> a ((size_t) win), tmp ((size_t) win);
        std::vector<double> diff ((size_t) maxLag + 1), cmnd ((size_t) maxLag + 1);
        struct Frame { double t; int midi; float rms; };
        std::vector<Frame> frames;
        for (juce::int64 pos = 0; pos + win <= total; pos += hop)
        {
            std::fill (a.begin(), a.end(), 0.0f);
            for (int c = 0; c < d.channels; ++c) { d.copyRange (c, start + pos, win, tmp.data()); for (int i = 0; i < win; ++i) a[(size_t) i] += tmp[(size_t) i] / (float) d.channels; }
            double e = 0; for (float v : a) e += (double) v * v;
            const float rms = (float) std::sqrt (e / win);
            int midi = -1;
            if (juce::Decibels::gainToDecibels (rms) > gateDb)
            {
                const int w = win / 2;
                for (int lag = 1; lag <= maxLag; ++lag) { double s = 0; for (int i = 0; i < w; ++i) { const double x = a[(size_t) i] - a[(size_t) (i + lag)]; s += x * x; } diff[(size_t) lag] = s; }
                double run = 0; cmnd[0] = 1;
                for (int lag = 1; lag <= maxLag; ++lag) { run += diff[(size_t) lag]; cmnd[(size_t) lag] = run > 0 ? diff[(size_t) lag] * lag / run : 1.0; }
                int best = -1;
                for (int lag = minLag; lag < maxLag; ++lag)
                    if (cmnd[(size_t) lag] < 0.15) { while (lag + 1 < maxLag && cmnd[(size_t) lag + 1] < cmnd[(size_t) lag]) ++lag; best = lag; break; }
                if (best > 0)
                {
                    double lagF = best;
                    if (best > 1 && best + 1 <= maxLag)
                    {
                        const double y0 = cmnd[(size_t) best - 1], y1 = cmnd[(size_t) best], y2 = cmnd[(size_t) best + 1], den = y0 - 2 * y1 + y2;
                        if (std::abs (den) > 1.0e-12) lagF = best + 0.5 * (y0 - y2) / den;
                    }
                    midi = (int) std::lround (69.0 + 12.0 * std::log2 ((d.sr / lagF) / 440.0));
                }
            }
            frames.push_back ({ fromSec + (double) (pos + win / 2) / d.sr, midi, rms });
        }
        // join frames: a note lasts while the pitch stays the same (one stray frame is forgiven)
        size_t i = 0;
        while (i < frames.size())
        {
            if (frames[i].midi < 0) { ++i; continue; }
            const int m = frames[i].midi; size_t j = i; float peak = 0; int miss = 0;
            while (j < frames.size())
            {
                if (frames[j].midi == m) { peak = juce::jmax (peak, frames[j].rms); miss = 0; }
                else if (++miss > 1) break;
                ++j;
            }
            const size_t last = j - (size_t) miss;
            const double t0 = frames[i].t - hop * 0.5 / d.sr, t1 = frames[juce::jmax (i, last - 1)].t + hop * 0.5 / d.sr;
            if (t1 - t0 >= 0.06) out.push_back ({ t0, t1 - t0, m, juce::jlimit (20, 127, (int) (60 + juce::Decibels::gainToDecibels (peak) * 1.5)) });
            i = juce::jmax (last, i + 1);
        }
        return out;
    }

    struct TempoResult { double bpm = 0; double firstBeatSec = 0; double confidence = 0; };

    /** Estimates the tempo of a stretch of audio from how often its loudness jumps (an onset envelope and its autocorrelation). */
    inline TempoResult detectTempo (const AudioData& d, double fromSec, double toSec)
    {
        TempoResult res;
        toSec = juce::jmin (toSec, d.seconds());
        if (toSec - fromSec < 3.0) return res;
        const int hop = 256, win = 1024;
        const double envRate = d.sr / hop;
        const juce::int64 start = (juce::int64) (fromSec * d.sr), frames = (juce::int64) ((toSec - fromSec) * d.sr);
        std::vector<float> env;
        std::vector<float> a ((size_t) win), b ((size_t) win);
        double prevEnergy = 0;
        juce::dsp::FFT fft (10);
        std::vector<float> spec ((size_t) win * 2), prevMag ((size_t) win / 2, 0.0f);
        for (juce::int64 pos = 0; pos + win < frames; pos += hop)
        {
            d.copyRange (0, start + pos, win, a.data());
            if (d.channels > 1) { d.copyRange (1, start + pos, win, b.data()); for (int i = 0; i < win; ++i) a[(size_t) i] = 0.5f * (a[(size_t) i] + b[(size_t) i]); }
            for (int i = 0; i < win; ++i) spec[(size_t) i] = a[(size_t) i] * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) win));
            std::fill (spec.begin() + win, spec.end(), 0.0f);
            fft.performFrequencyOnlyForwardTransform (spec.data());
            double flux = 0;                                           // spectral flux: only increases count
            for (int k = 1; k < win / 2; ++k) { const float m = std::log1p (spec[(size_t) k] * 20.0f); flux += juce::jmax (0.0f, m - prevMag[(size_t) k]); prevMag[(size_t) k] = m; }
            env.push_back ((float) flux);
            prevEnergy = flux;
        }
        juce::ignoreUnused (prevEnergy);
        if (env.size() < 200) return res;
        double mean = 0; for (float v : env) mean += v; mean /= (double) env.size();
        for (auto& v : env) v = juce::jmax (0.0f, v - (float) mean);
        const int minLag = (int) (envRate * 60.0 / 200.0), maxLag = (int) (envRate * 60.0 / 60.0);
        std::vector<double> ac ((size_t) maxLag + 2, 0.0);
        for (int lag = minLag; lag <= maxLag; ++lag)
        {
            double sum = 0; for (size_t i = 0; i + (size_t) lag < env.size(); ++i) sum += env[i] * env[i + (size_t) lag];
            ac[(size_t) lag] = sum / (double) (env.size() - (size_t) lag);
        }
        // a pulse also repeats at twice and half its period: prefer the tempo whose multiples are all strong
        double best = 0; int bestLag = 0;
        for (int lag = minLag; lag <= maxLag; ++lag)
        {
            double score = ac[(size_t) lag];
            if (lag * 2 <= maxLag) score += 0.5 * ac[(size_t) (lag * 2)];
            if (lag * 3 <= maxLag) score += 0.25 * ac[(size_t) (lag * 3)];
            const double bpm = envRate * 60.0 / lag;
            score *= std::exp (-0.5 * std::pow (std::log2 (bpm / 115.0) / 0.7, 2.0));       // preference for common tempi, to settle double/half-time ambiguity
            if (score > best) { best = score; bestLag = lag; }
        }
        if (bestLag == 0) return res;
        // refine with a parabola through the neighbouring lags
        double lag = bestLag;
        if (bestLag > minLag && bestLag < maxLag)
        {
            const double y0 = ac[(size_t) bestLag - 1], y1 = ac[(size_t) bestLag], y2 = ac[(size_t) bestLag + 1], den = y0 - 2 * y1 + y2;
            if (std::abs (den) > 1.0e-12) lag += 0.5 * (y0 - y2) / den;
        }
        res.bpm = envRate * 60.0 / lag;
        double total = 0; for (size_t i = 0; i < ac.size(); ++i) total += ac[i];
        res.confidence = total > 0 ? juce::jlimit (0.0, 1.0, ac[(size_t) bestLag] * (double) ac.size() / total / 4.0) : 0.0;
        // where the grid falls: the phase of the beat that collects the most onset energy
        const double period = lag;
        double bestPhase = 0, bestSum = -1;
        for (int ph = 0; ph < (int) period; ++ph)
        {
            double sum = 0; int cnt = 0;
            for (double p = ph; p < (double) env.size(); p += period) { sum += env[(size_t) p]; ++cnt; }
            if (cnt > 0 && sum / cnt > bestSum) { bestSum = sum / cnt; bestPhase = ph; }
        }
        res.firstBeatSec = fromSec + bestPhase / envRate;
        return res;
    }
}
