#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <signalsmith-stretch.h>
#include "Tuner.h"

/** Pitch correction for a single voice or instrument: the pitch is followed through the recording and each stretch of it is moved toward the nearest note of a scale (or the nearest
    semitone). Strength says how far, speed how quickly the correction follows a new note (a few milliseconds sounds like the effect on pop records, a few hundred natural). */
namespace Tune
{
    struct Params
    {
        int root = 0;                 // key (0 = C), used when scale is not chromatic
        int scale = 0;                // 0 chromatic, 1 major, 2 natural minor
        float strength = 1.0f;        // 0..1
        float speedMs = 30.0f;        // time the correction takes to follow a change of note
        double refHz = 440.0;
    };
    inline bool inScale (int pc, const Params& p)
    {
        static const bool major[12] = { 1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 0, 1 }, minor[12] = { 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 1, 0 };
        const int rel = ((pc - p.root) % 12 + 12) % 12;
        return p.scale == 0 ? true : p.scale == 1 ? major[rel] : minor[rel];
    }
    /** The nearest note allowed by the scale, as a fractional MIDI note number. */
    inline double snap (double note, const Params& p)
    {
        const int base = (int) std::lround (note);
        double best = base, bestD = 1.0e9;
        for (int k = -3; k <= 3; ++k) { const int n = base + k; if (! inScale (((n % 12) + 12) % 12, p)) continue; const double d = std::abs (n - note); if (d < bestD) { bestD = d; best = n; } }
        return best;
    }
    /** The pitch of each hop of the signal in Hz (0 where there is none), by the YIN method. */
    inline std::vector<double> track (const std::vector<float>& x, double sr, int hop, int win, const std::function<bool (float)>& progress)
    {
        std::vector<double> f0;
        const int frames = (int) x.size() / hop;
        for (int i = 0; i < frames; ++i)
        {
            if (progress && (i & 63) == 0 && ! progress (0.5f * (float) i / (float) juce::jmax (1, frames))) return {};
            const int start = juce::jlimit (0, juce::jmax (0, (int) x.size() - win), i * hop + hop / 2 - win / 2);
            double conf = 0; const double hz = (int) x.size() >= win ? Tuner::detect (x.data() + start, win, sr, &conf, 70.0, 900.0) : 0.0;
            f0.push_back (conf > 0.7 ? hz : 0.0);
        }
        return f0;
    }
    inline juce::AudioBuffer<float> applyShifts (const std::vector<float>& mono, double sr, const std::vector<double>& semis, int hop, const std::function<bool (float)>& progress = nullptr, float progressFrom = 0.0f);
    /** Returns the corrected audio (mono in, mono out), or an empty buffer if cancelled. */
    inline juce::AudioBuffer<float> correct (const juce::AudioBuffer<float>& in, double sr, const Params& p, const std::function<bool (float)>& progress = nullptr)
    {
        const int n = in.getNumSamples(), hop = 512, win = 2048;
        std::vector<float> mono ((size_t) n, 0.0f);
        for (int c = 0; c < in.getNumChannels(); ++c) for (int i = 0; i < n; ++i) mono[(size_t) i] += in.getSample (c, i) / (float) in.getNumChannels();
        auto f0 = track (mono, sr, hop, win, progress);
        if (f0.empty() && n >= hop) return {};
        // a median of three removes single wrong frames
        auto med = f0; for (size_t i = 1; i + 1 < f0.size(); ++i) { double a = f0[i - 1], b = f0[i], c = f0[i + 1]; if (a > 0 && b > 0 && c > 0) { double m[3] = { a, b, c }; std::sort (m, m + 3); med[i] = m[1]; } }
        const double alpha = p.speedMs <= 0.5f ? 1.0 : 1.0 - std::exp (-(double) hop / (sr * p.speedMs * 0.001));
        std::vector<double> semis (f0.size(), 0.0);                       // the shift wanted for each hop, in semitones
        double cur = 0.0;
        for (size_t i = 0; i < med.size(); ++i)
        {
            double want = 0.0;
            if (med[i] > 0)
            {
                const double note = Tuner::noteOf (med[i], p.refHz), target = snap (note, p);
                want = (target - note) * p.strength;
            }
            else want = cur;                                              // no pitch (a breath, a consonant): hold the last correction
            cur += alpha * (want - cur);
            semis[i] = cur;
        }
        return applyShifts (mono, sr, semis, hop, progress, 0.5f);
    }
    /** Moves the pitch of a mono signal by a number of semitones that changes over time: semis[k] applies to the hop starting at sample k * hop. */
    inline juce::AudioBuffer<float> applyShifts (const std::vector<float>& mono, double sr, const std::vector<double>& semis, int hop, const std::function<bool (float)>& progress, float progressFrom)
    {
        const int n = (int) mono.size();
        signalsmith::stretch::SignalsmithStretch<float> st;
        st.presetDefault (1, (float) sr);
        const int lat = st.inputLatency() + st.outputLatency();
        juce::AudioBuffer<float> out (1, n); out.clear();
        std::vector<float> padded ((size_t) n + (size_t) lat + (size_t) hop, 0.0f), result (padded.size(), 0.0f);
        std::copy (mono.begin(), mono.end(), padded.begin());
        for (int pos = 0; pos < (int) padded.size(); pos += hop)
        {
            const int len = juce::jmin (hop, (int) padded.size() - pos);
            const size_t k = juce::jmin ((size_t) (pos / hop), semis.size() - 1);
            st.setTransposeSemitones ((float) (semis.empty() ? 0.0 : semis[k]));
            const float* ip[1] = { padded.data() + pos }; float* op[1] = { result.data() + pos };
            st.process (ip, len, op, len);
            if (progress && ((pos / hop) & 63) == 0 && ! progress (progressFrom + (1.0f - progressFrom) * (float) pos / (float) padded.size())) return {};
        }
        for (int i = 0; i < n; ++i) out.setSample (0, i, result[(size_t) i + (size_t) lat]);
        return out;
    }
}
