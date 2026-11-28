#pragma once
#include <juce_core/juce_core.h>
#include <vector>
#include <cmath>

// Time model. Positions in the song are in quarter-note beats. The tempo map turns beats into seconds
// (and back) across tempo changes and linear tempo ramps, and the signature map turns beats into bars.

struct TempoPoint
{
    double beat = 0;
    double bpm = 120;
    bool ramp = false;      // true: the tempo moves in a straight line to the next point's tempo
};

struct SigPoint
{
    int bar = 0;            // zero-based bar where the new signature starts
    int num = 4, den = 4;
};

struct Marker
{
    int id = 0;
    double beat = 0;
    juce::String name;
    int colour = 0;
};

class TempoMap
{
public:
    /** baseBpm applies from beat 0. points are further changes (any order). The first signature applies from bar 0. */
    TempoMap (double baseBpm = 120.0, std::vector<TempoPoint> points = {}, int firstNum = 4, int firstDen = 4, std::vector<SigPoint> sigs = {})
    {
        baseBpm = juce::jlimit (10.0, 999.0, baseBpm);
        std::sort (points.begin(), points.end(), [] (const TempoPoint& a, const TempoPoint& b) { return a.beat < b.beat; });
        std::vector<TempoPoint> p;
        p.push_back ({ 0.0, baseBpm, false });
        for (auto& t : points) if (t.beat > p.back().beat + 1.0e-9) p.push_back ({ t.beat, juce::jlimit (10.0, 999.0, t.bpm), t.ramp });
        // the first point's own ramp flag comes from a point at beat 0 if there was one
        for (auto& t : points) if (t.beat <= 1.0e-9) { p.front().bpm = juce::jlimit (10.0, 999.0, t.bpm); p.front().ramp = t.ramp; }
        double sec = 0;
        for (size_t i = 0; i < p.size(); ++i)
        {
            Seg s;
            s.b0 = p[i].beat; s.s0 = sec; s.bpm0 = p[i].bpm;
            const bool last = i + 1 == p.size();
            s.len = last ? 1.0e12 : p[i + 1].beat - p[i].beat;
            s.bpm1 = (! last && p[i].ramp) ? p[i + 1].bpm : s.bpm0;
            if (! last) sec += secondsIn (s, s.len);
            segs.push_back (s);
        }
        // signatures
        std::sort (sigs.begin(), sigs.end(), [] (const SigPoint& a, const SigPoint& b) { return a.bar < b.bar; });
        BarSeg b;
        b.bar0 = 0; b.beat0 = 0; b.num = juce::jlimit (1, 32, firstNum); b.den = juce::jlimit (1, 32, firstDen);
        bars.push_back (b);
        for (auto& sp : sigs)
        {
            if (sp.bar <= bars.back().bar0) { if (sp.bar == 0) { bars.back().num = juce::jlimit (1, 32, sp.num); bars.back().den = juce::jlimit (1, 32, sp.den); } continue; }
            BarSeg n;
            n.bar0 = sp.bar;
            n.beat0 = bars.back().beat0 + (sp.bar - bars.back().bar0) * bars.back().barLength();
            n.num = juce::jlimit (1, 32, sp.num); n.den = juce::jlimit (1, 32, sp.den);
            bars.push_back (n);
        }
    }

    // ---------- seconds <-> beats ----------
    double secondsAtBeat (double beat) const
    {
        if (beat <= 0) return beat * 60.0 / segs.front().bpm0;            // before the start: the first tempo continues backwards
        const Seg& s = segs[segIndexForBeat (beat)];
        return s.s0 + secondsIn (s, beat - s.b0);
    }
    double beatAtSeconds (double sec) const
    {
        if (sec <= 0) return sec * segs.front().bpm0 / 60.0;
        size_t i = segs.size() - 1;
        for (size_t k = 0; k + 1 < segs.size(); ++k) if (sec < segs[k + 1].s0) { i = k; break; }
        const Seg& s = segs[i];
        const double t = sec - s.s0;
        if (std::abs (s.bpm1 - s.bpm0) < 1.0e-9) return s.b0 + t * s.bpm0 / 60.0;
        const double bpm = s.bpm0 * std::exp (t * (s.bpm1 - s.bpm0) / (60.0 * s.len));
        return s.b0 + s.len * (bpm - s.bpm0) / (s.bpm1 - s.bpm0);
    }
    double bpmAtBeat (double beat) const
    {
        const Seg& s = segs[segIndexForBeat (juce::jmax (0.0, beat))];
        if (std::abs (s.bpm1 - s.bpm0) < 1.0e-9) return s.bpm0;
        return s.bpm0 + (s.bpm1 - s.bpm0) * juce::jlimit (0.0, 1.0, (beat - s.b0) / s.len);
    }
    int numSegments() const { return (int) segs.size(); }

    // ---------- bars ----------
    int numAt (double beat) const { return bars[barSegForBeat (beat)].num; }
    int denAt (double beat) const { return bars[barSegForBeat (beat)].den; }
    double barLengthAt (double beat) const { return bars[barSegForBeat (beat)].barLength(); }
    int barAt (double beat) const
    {
        const auto& b = bars[barSegForBeat (beat)];
        return b.bar0 + (int) std::floor ((beat - b.beat0) / b.barLength() + 1.0e-9);
    }
    double barStart (int bar) const
    {
        size_t i = 0;
        for (size_t k = 0; k < bars.size(); ++k) if (bars[k].bar0 <= bar) i = k;
        return bars[i].beat0 + (bar - bars[i].bar0) * bars[i].barLength();
    }
    double barLength (int bar) const { return barLengthAt (barStart (bar) + 1.0e-6); }
    /** The beat of the start of the bar that contains this beat. */
    double barFloorBeat (double beat) const { return barStart (barAt (beat)); }
    double unitAt (double beat) const { return 4.0 / bars[barSegForBeat (beat)].den; }

    /** Calls fn(beat, isBarStart) for every metronome click in [b0, b1): one per beat of the signature's denominator. */
    template <typename Fn> void clicks (double b0, double b1, Fn fn) const
    {
        for (int bar = barAt (b0); barStart (bar) < b1; ++bar)
        {
            const double start = barStart (bar), unit = unitAt (start + 1.0e-6), len = barLength (bar);
            for (double b = start; b < start + len - 1.0e-9; b += unit)
                if (b >= b0 - 1.0e-9 && b < b1) fn (b, b == start);
        }
    }

    const std::vector<SigPoint> signatureList() const
    {
        std::vector<SigPoint> v;
        for (auto& b : bars) v.push_back ({ b.bar0, b.num, b.den });
        return v;
    }

private:
    struct Seg { double b0 = 0, s0 = 0, bpm0 = 120, bpm1 = 120, len = 1.0e12; };
    struct BarSeg
    {
        int bar0 = 0; double beat0 = 0; int num = 4, den = 4;
        double barLength() const { return num * 4.0 / den; }
    };
    std::vector<Seg> segs;
    std::vector<BarSeg> bars;

    static double secondsIn (const Seg& s, double x)
    {
        if (std::abs (s.bpm1 - s.bpm0) < 1.0e-9) return x * 60.0 / s.bpm0;
        const double bpm = s.bpm0 + (s.bpm1 - s.bpm0) * x / s.len;
        return 60.0 * s.len / (s.bpm1 - s.bpm0) * std::log (bpm / s.bpm0);
    }
    size_t segIndexForBeat (double beat) const
    {
        size_t i = 0;
        for (size_t k = 1; k < segs.size(); ++k) { if (beat >= segs[k].b0) i = k; else break; }
        return i;
    }
    size_t barSegForBeat (double beat) const
    {
        size_t i = 0;
        for (size_t k = 1; k < bars.size(); ++k) { if (beat >= bars[k].beat0 - 1.0e-9) i = k; else break; }
        return i;
    }
};
