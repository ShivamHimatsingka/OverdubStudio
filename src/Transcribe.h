#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <algorithm>
#include <functional>
#include <vector>
#include "StemModel.h"

// Polyphonic audio-to-MIDI with Spotify's Basic Pitch network (Apache 2.0). Windowing, overlap handling and the note decoding follow the
// reference implementation: onsets are peaks of the onset activation (plus onsets inferred from jumps in the frame activation), each note
// runs while the frame activation stays above a threshold, and a second "melodia" pass picks up sustained energy that has no onset.
namespace Transcribe
{
    struct NoteEvent { double startSec = 0, endSec = 0; int pitch = 60; float amplitude = 0; };

    constexpr int Rate = 22050, Hop = 256, Window = StemModel::PitchWindow, Keys = StemModel::PitchKeys, Overlap = 30 * Hop;

    /** frames and onsets: [n][88]. Times are in frames. */
    struct Raw { int n = 0; std::vector<float> frames, onsets; float f (int t, int k) const { return frames[(size_t) t * Keys + (size_t) k]; } };

    inline std::vector<std::array<int, 4>> decode (Raw& raw, float onsetThresh = 0.5f, float frameThresh = 0.3f, int minLen = 11, int energyTol = 11, bool infer = true, bool melodia = true)
    {
        const int n = raw.n; const int K = Keys;
        std::vector<std::array<int, 4>> notes;      // start, end, pitch, amplitude * 1000
        if (n < 3) return notes;
        auto& on = raw.onsets; auto& fr = raw.frames;
        auto at = [K] (std::vector<float>& m, int t, int k) -> float& { return m[(size_t) t * K + (size_t) k]; };
        if (infer)
        {
            std::vector<float> diff ((size_t) n * K, 0.0f);
            float maxDiff = 0, maxOn = 0;
            for (float v : on) maxOn = std::max (maxOn, v);
            for (int t = 2; t < n; ++t)
                for (int k = 0; k < K; ++k)
                {
                    const float d1 = at (fr, t, k) - at (fr, t - 1, k), d2 = at (fr, t, k) - at (fr, t - 2, k);
                    const float d = std::max (0.0f, std::min (d1, d2));
                    at (diff, t, k) = d; maxDiff = std::max (maxDiff, d);
                }
            if (maxDiff > 0) for (size_t i = 0; i < diff.size(); ++i) on[i] = std::max (on[i], maxOn * diff[i] / maxDiff);
        }
        std::vector<float> remaining = fr;
        // onsets that are local maxima in time and above the threshold, latest first
        struct On { int t, k; };
        std::vector<On> ons;
        for (int t = 1; t < n - 1; ++t)
            for (int k = 0; k < K; ++k)
            {
                const float v = at (on, t, k);
                if (v > at (on, t - 1, k) && v > at (on, t + 1, k) && v >= onsetThresh) ons.push_back ({ t, k });
            }
        std::reverse (ons.begin(), ons.end());
        auto clearNeighbours = [&] (int from, int to, int k)
        {
            for (int t = from; t < to; ++t) { at (remaining, t, k) = 0; if (k < K - 1) at (remaining, t, k + 1) = 0; if (k > 0) at (remaining, t, k - 1) = 0; }
        };
        auto meanAmp = [&] (int a, int b, int k) { double s = 0; for (int t = a; t < b; ++t) s += at (fr, t, k); return (int) std::lround (1000.0 * s / (double) std::max (1, b - a)); };
        for (auto& o : ons)
        {
            if (o.t >= n - 1) continue;
            int i = o.t + 1, kk = 0;
            while (i < n - 1 && kk < energyTol) { if (at (remaining, i, o.k) < frameThresh) ++kk; else kk = 0; ++i; }
            i -= kk;
            if (i - o.t <= minLen) continue;
            clearNeighbours (o.t, i, o.k);
            notes.push_back ({ o.t, i, o.k + 21, meanAmp (o.t, i, o.k) });
        }
        if (melodia)
        {
            struct Cell { float v; int t, k; };
            std::vector<Cell> cells;
            for (int t = 0; t < n; ++t) for (int k = 0; k < K; ++k) if (at (remaining, t, k) > frameThresh) cells.push_back ({ at (remaining, t, k), t, k });
            std::stable_sort (cells.begin(), cells.end(), [] (const Cell& a, const Cell& b) { return a.v > b.v; });
            for (auto& c : cells)
            {
                if (at (remaining, c.t, c.k) <= frameThresh) continue;       // already used by an earlier note
                const int mid = c.t, k = c.k;
                at (remaining, mid, k) = 0;
                int i = mid + 1, kk = 0;
                while (i < n - 1 && kk < energyTol)
                {
                    if (at (remaining, i, k) < frameThresh) ++kk; else kk = 0;
                    at (remaining, i, k) = 0; if (k < K - 1) at (remaining, i, k + 1) = 0; if (k > 0) at (remaining, i, k - 1) = 0;
                    ++i;
                }
                const int iEnd = i - 1 - kk;
                i = mid - 1; kk = 0;
                while (i > 0 && kk < energyTol)
                {
                    if (at (remaining, i, k) < frameThresh) ++kk; else kk = 0;
                    at (remaining, i, k) = 0; if (k < K - 1) at (remaining, i, k + 1) = 0; if (k > 0) at (remaining, i, k - 1) = 0;
                    --i;
                }
                const int iStart = i + 1 + kk;
                if (iStart < 0 || iEnd >= n || iEnd - iStart <= minLen) continue;
                notes.push_back ({ iStart, iEnd, k + 21, meanAmp (iStart, iEnd, k) });
            }
        }
        return notes;
    }

    /** Mono audio at the given rate in; note events in seconds out. progress returns false to cancel. */
    inline bool transcribe (const juce::AudioBuffer<float>& in, double rate, std::vector<NoteEvent>& out, const std::function<bool (float)>& progress, juce::String& error)
    {
        const int L = in.getNumSamples();
        if (L < Rate / 4) { error = "The audio is too short to transcribe."; return false; }
        // mono at 22.05 kHz
        const double ratio = rate / Rate;
        const int outLen = (int) std::floor ((double) L / ratio);
        std::vector<float> mono ((size_t) L, 0.0f), x ((size_t) outLen);
        for (int c = 0; c < in.getNumChannels(); ++c) { const float* d = in.getReadPointer (c); for (int i = 0; i < L; ++i) mono[(size_t) i] += d[i] / (float) in.getNumChannels(); }
        { juce::LagrangeInterpolator li; li.process (ratio, mono.data(), x.data(), outLen); }
        // half an overlap of silence in front, windows that advance by (window - overlap)
        const int hop = Window - Overlap, pre = Overlap / 2;
        std::vector<float> padded ((size_t) pre + (size_t) outLen, 0.0f);
        std::copy (x.begin(), x.end(), padded.begin() + pre);
        const int windows = std::max (1, (int) std::ceil ((double) padded.size() / hop));
        const int keep = StemModel::PitchFrames - 30;                 // frames kept per window (15 trimmed from each end)
        Raw raw; raw.frames.reserve ((size_t) windows * keep * Keys); raw.onsets.reserve (raw.frames.capacity());
        std::vector<float> win ((size_t) Window), note ((size_t) StemModel::PitchFrames * Keys), onset ((size_t) StemModel::PitchFrames * Keys);
        std::string e;
        for (int w = 0; w < windows; ++w)
        {
            if (! progress ((float) w / (float) windows)) { error = "Cancelled."; return false; }
            std::fill (win.begin(), win.end(), 0.0f);
            const int s0 = w * hop;
            for (int i = 0; i < Window && s0 + i < (int) padded.size(); ++i) win[(size_t) i] = padded[(size_t) (s0 + i)];
            if (! StemModel::pitchRun (win.data(), note.data(), onset.data(), e)) { error = e; return false; }
            for (int t = 15; t < StemModel::PitchFrames - 15; ++t)
                for (int k = 0; k < Keys; ++k) { raw.frames.push_back (note[(size_t) t * Keys + (size_t) k]); raw.onsets.push_back (onset[(size_t) t * Keys + (size_t) k]); }
        }
        raw.n = (int) (raw.frames.size() / Keys);
        const int nOrig = (int) std::floor ((double) outLen * ((double) Rate / Hop) / Rate);
        if (raw.n > nOrig) { raw.frames.resize ((size_t) nOrig * Keys); raw.onsets.resize ((size_t) nOrig * Keys); raw.n = nOrig; }
        // frame j of window w sits at sample w*hop + (15 + j) * Hop in the padded signal; minus the silence we put in front
        auto toSec = [&] (int frame) { const int w = frame / keep, j = frame % keep; return ((double) w * hop + (15 + j) * Hop - pre) / Rate; };
        const auto notes = decode (raw);
        out.clear();
        for (auto& n : notes)
        {
            NoteEvent ev; ev.startSec = std::max (0.0, toSec (n[0])); ev.endSec = std::max (ev.startSec + 0.02, toSec (n[1])); ev.pitch = n[2]; ev.amplitude = (float) n[3] / 1000.0f;
            out.push_back (ev);
        }
        std::sort (out.begin(), out.end(), [] (const NoteEvent& a, const NoteEvent& b) { return a.startSec < b.startSec || (a.startSec == b.startSec && a.pitch < b.pitch); });
        progress (1.0f);
        return true;
    }
}
