#pragma once
// Shared building blocks for the stock effects (the ones Logic Pro ships): filters, delay lines, envelope followers,
// LFOs, and StockFx, the base class that records a picture of the output for the default display.
// The algorithms are the published textbook designs (RBJ biquads, Schroeder/FDN reverbs, Hammond-style scanner delay...).

struct SxBq
{
    enum Type { LP, HP, BP, Notch, Peak, LowShelf, HighShelf, AllPass };
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void set (Type t, double f, double q, double gainDb, double sr)
    {
        f = juce::jlimit (8.0, sr * 0.47, f); q = juce::jmax (0.05, q);
        const double w = juce::MathConstants<double>::twoPi * f / sr, c = std::cos (w), s = std::sin (w), A = std::pow (10.0, gainDb / 40.0), al = s / (2.0 * q);
        double B0 = 1, B1 = 0, B2 = 0, A0 = 1, A1 = 0, A2 = 0;
        switch (t)
        {
            case LP:   B0 = (1 - c) / 2; B1 = 1 - c; B2 = (1 - c) / 2; A0 = 1 + al; A1 = -2 * c; A2 = 1 - al; break;
            case HP:   B0 = (1 + c) / 2; B1 = -(1 + c); B2 = (1 + c) / 2; A0 = 1 + al; A1 = -2 * c; A2 = 1 - al; break;
            case BP:   B0 = al; B1 = 0; B2 = -al; A0 = 1 + al; A1 = -2 * c; A2 = 1 - al; break;
            case Notch:B0 = 1; B1 = -2 * c; B2 = 1; A0 = 1 + al; A1 = -2 * c; A2 = 1 - al; break;
            case AllPass: B0 = 1 - al; B1 = -2 * c; B2 = 1 + al; A0 = 1 + al; A1 = -2 * c; A2 = 1 - al; break;
            case Peak: B0 = 1 + al * A; B1 = -2 * c; B2 = 1 - al * A; A0 = 1 + al / A; A1 = -2 * c; A2 = 1 - al / A; break;
            case LowShelf: { const double sq = 2 * std::sqrt (A) * al;
                B0 = A * ((A + 1) - (A - 1) * c + sq); B1 = 2 * A * ((A - 1) - (A + 1) * c); B2 = A * ((A + 1) - (A - 1) * c - sq);
                A0 = (A + 1) + (A - 1) * c + sq; A1 = -2 * ((A - 1) + (A + 1) * c); A2 = (A + 1) + (A - 1) * c - sq; break; }
            case HighShelf: { const double sq = 2 * std::sqrt (A) * al;
                B0 = A * ((A + 1) + (A - 1) * c + sq); B1 = -2 * A * ((A - 1) + (A + 1) * c); B2 = A * ((A + 1) + (A - 1) * c - sq);
                A0 = (A + 1) - (A - 1) * c + sq; A1 = 2 * ((A - 1) - (A + 1) * c); A2 = (A + 1) - (A - 1) * c - sq; break; }
        }
        b0 = (float) (B0 / A0); b1 = (float) (B1 / A0); b2 = (float) (B2 / A0); a1 = (float) (A1 / A0); a2 = (float) (A2 / A0);
    }
    float tick (float x) { const float y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    void reset() { z1 = z2 = 0; }
    /** Magnitude response in dB at f. */
    double magDb (double f, double sr) const
    {
        const double w = juce::MathConstants<double>::twoPi * f / sr;
        const std::complex<double> e1 = std::polar (1.0, -w), e2 = std::polar (1.0, -2 * w);
        const auto num = (double) b0 + (double) b1 * e1 + (double) b2 * e2, den = 1.0 + (double) a1 * e1 + (double) a2 * e2;
        return 20.0 * std::log10 (juce::jmax (1.0e-9, std::abs (num / den)));
    }
};

struct SxDelay
{
    std::vector<float> b; int w = 0;
    void init (int n) { b.assign ((size_t) juce::jmax (4, n), 0.0f); w = 0; }
    int size() const { return (int) b.size(); }
    void write (float x) { b[(size_t) w] = x; if (++w >= (int) b.size()) w = 0; }
    /** The sample written d samples ago (d = 0 is the newest), linearly interpolated. */
    float read (float d) const
    {
        const int n = (int) b.size();
        d = juce::jlimit (0.0f, (float) n - 3.0f, d);
        float pos = (float) w - 1.0f - d; if (pos < 0) pos += (float) n;
        int i0 = (int) pos; if (i0 >= n) i0 -= n; if (i0 < 0) i0 = 0;            // float rounding can land exactly on n
        const int i1 = (i0 + 1) % n; const float fr = juce::jlimit (0.0f, 1.0f, pos - (float) i0);
        return b[(size_t) i0] + fr * (b[(size_t) i1] - b[(size_t) i0]);
    }
    float readInt (int d) const { const int n = (int) b.size(); int p = w - 1 - juce::jlimit (0, n - 1, d); if (p < 0) p += n; return b[(size_t) p]; }
    void clear() { std::fill (b.begin(), b.end(), 0.0f); w = 0; }
};

struct SxEnv
{
    float v = 0;
    static float coef (float ms, double sr) { return 1.0f - std::exp (-1.0f / juce::jmax (1.0f, ms * 0.001f * (float) sr)); }
    float tick (float x, float a, float r) { x = std::abs (x); v += (x > v ? a : r) * (x - v); return v; }
};

struct SxLfo
{
    double ph = 0;
    float sine (double hz, double sr, double offset = 0) { ph += hz / sr; ph -= std::floor (ph); return (float) std::sin (juce::MathConstants<double>::twoPi * (ph + offset)); }
    float tri (double hz, double sr, double offset = 0) { ph += hz / sr; ph -= std::floor (ph); double p = ph + offset; p -= std::floor (p); return (float) (p < 0.5 ? 4 * p - 1 : 3 - 4 * p); }
    float at (double offset, bool triangle) const { double p = ph + offset; p -= std::floor (p); return triangle ? (float) (p < 0.5 ? 4 * p - 1 : 3 - 4 * p) : (float) std::sin (juce::MathConstants<double>::twoPi * p); }
    void advance (double hz, double sr) { ph += hz / sr; ph -= std::floor (ph); }
};

struct SxOnePole
{
    float z = 0;
    static float lpCoef (double f, double sr) { return 1.0f - std::exp (-juce::MathConstants<float>::twoPi * (float) juce::jmin (f, sr * 0.45) / (float) sr); }
    float lp (float x, float k) { z += k * (x - z); return z; }
};

inline float sxDb (float db) { return juce::Decibels::decibelsToGain (db); }
inline float sxSoft (float x) { return std::tanh (x); }

/** Base for the stock effects: `process` does the work, and a slow picture of the output level is kept for the default display. */
class StockFx : public BuiltinFx
{
public:
    using BuiltinFx::BuiltinFx;
    void prepareToPlay (double sr, int) override { rate = sr; }
    void render (juce::AudioBuffer<float>& buf) override
    {
        if (buf.getNumChannels() < 2) return;
        process (buf);
        float pk = buf.getMagnitude (0, 0, buf.getNumSamples());
        const int i = ring[(size_t) 0].load();
        ring[(size_t) (1 + i % 255)].store (pk); ring[0].store ((i + 1) % 255);
    }
    virtual void process (juce::AudioBuffer<float>&) = 0;
    int displayHeight() const override { return 120; }
    bool logicSkin() const override { return true; }
    juce::Point<int> logicSize() const override { return autoSize; }
    /** The layout every stock effect gets unless it places its own controls: an optional row of mode buttons, its display, then the knobs in rows. */
    void logicLayout (std::vector<LItem>& items) override
    {
        std::vector<juce::AudioParameterFloat*> ps; for (auto* p : floats) if (p != choiceParam() && knobShown (p)) ps.push_back (p);
        const int n = (int) ps.size(); const int perRow = n <= 6 ? juce::jmax (1, n) : (n <= 12 ? (n + 1) / 2 : 8); const int rowsN = (n + perRow - 1) / juce::jmax (1, perRow);
        const int w = juce::jmax (388, perRow * 100 + 28); int y = 8;
        if (auto* cp = choiceParam()) { auto labs = choiceLabels(); items.push_back (LItem::segment (cp, { 14, y, w - 28, 22 }, labs)); y += 32; }
        if (hasDisplay()) { items.push_back (LItem::display ({ 14, y, w - 28, displayHeight() })); y += displayHeight() + 8; }
        for (int i = 0; i < n; ++i)
        {
            auto* p = ps[(size_t) i]; const int cx = 14 + (w - 28) / perRow / 2 + (i % perRow) * ((w - 28) / perRow), cy = y + 66 + (i / perRow) * 122;
            const bool sw = p->range.start == 0.0f && p->range.end == 1.0f && p->getLabel().isEmpty() && ! faderParam (p);
            if (sw) items.push_back (LItem::toggle (p, juce::Rectangle<int> (0, 0, 90, 40).withCentre ({ cx, cy }), p->getName (24).replace (" (0/1)", "")));
            else { const float span = p->range.end - p->range.start; auto k = LItem::knob (p, { cx, cy }, p->getName (24), compact (p->range.start), compact (p->range.end), span >= 500 ? 0 : span >= 20 ? 1 : span >= 2 ? 2 : 3); k.bipolar = p->range.start < 0 && p->range.end > 0 && std::abs (p->range.start + p->range.end) < 0.1f * span; items.push_back (k); }
        }
        autoSize = { w, y + rowsN * 122 + 10 };
    }
    virtual bool hasDisplay() const { return true; }
    static juce::String compact (float v) { const float a = std::abs (v); if (a >= 1000.0f) return juce::String (v / 1000.0f, a >= 10000.0f ? 0 : 1) + " k"; return a >= 100.0f || v == std::round (v) ? juce::String ((int) std::round (v)) : juce::String (v, 2); }
    juce::Point<int> autoSize { 388, 149 };
    void paintDisplay (juce::Graphics& g, juce::Rectangle<float> area) override
    {
        well (g, area);
        auto r = area.reduced (14.0f, 12.0f);
        gridLines (g, r, 8, 2);
        const int start = ring[0].load();
        juce::Path p;
        for (int x = 0; x < 255; ++x)
        {
            const float v = juce::jlimit (0.0f, 1.0f, ring[(size_t) (1 + (start + x) % 255)].load());
            const float h = r.getHeight() * 0.5f * Theme::meterPos (v);
            const float px = r.getX() + r.getWidth() * (float) x / 254.0f;
            g.setColour (accent.withAlpha (0.35f + 0.55f * v)); g.fillRect (px, r.getCentreY() - h, juce::jmax (1.5f, r.getWidth() / 254.0f), 2.0f * h + 1.0f);
        }
        caption (g, area, getName().toUpperCase());
    }
protected:
    std::array<std::atomic<float>, 256> ring {};
    /** A mode choice stored as a parameter; the editor draws it as a strip of buttons. */
    int mode (juce::AudioParameterFloat* p) const { return (int) std::round (p->get()); }
};

/** Short-time Fourier transform engine (1024-point Hann, 75 % overlap) used by the spectral effects. Latency is one frame (N samples). */
struct SxStft
{
    static constexpr int N = 1024, H = 256, B = N / 2 + 1;
    juce::dsp::FFT fft { 10 };
    std::vector<float> win, data;
    struct Chan { std::vector<float> in, acc; int pos = 0, hop = 0; } ch[2];
    void init()
    {
        win.resize (N); for (int i = 0; i < N; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) N);
        data.assign (2 * N, 0.0f);
        for (auto& c : ch) { c.in.assign (N, 0.0f); c.acc.assign (N, 0.0f); c.pos = c.hop = 0; }
    }
    /** onFrame (float* complexBins, int channel) edits the N/2+1 interleaved (re, im) bins in place. */
    template <class F> float tick (int c, float x, F&& onFrame)
    {
        auto& s = ch[c];
        s.in[(size_t) s.pos] = x;
        const float out = s.acc[(size_t) s.pos]; s.acc[(size_t) s.pos] = 0.0f;
        s.pos = (s.pos + 1) % N;
        if (++s.hop >= H)
        {
            s.hop = 0;
            for (int i = 0; i < N; ++i) data[(size_t) i] = s.in[(size_t) ((s.pos + i) % N)] * win[(size_t) i];
            std::fill (data.begin() + N, data.end(), 0.0f);
            fft.performRealOnlyForwardTransform (data.data());
            onFrame (data.data(), c);
            fft.performRealOnlyInverseTransform (data.data());
            for (int i = 0; i < N; ++i) s.acc[(size_t) ((s.pos + i) % N)] += data[(size_t) i] * win[(size_t) i] * (1.0f / 1.5f);
        }
        return out;
    }
};

/** YIN pitch estimate of x[0..n): returns Hz (0 when unvoiced) and a confidence in 0..1. */
inline float sxYin (const float* x, int n, double sr, float& confidence, double fmin = 60.0, double fmax = 1000.0)
{
    const int tauMin = juce::jmax (2, (int) (sr / fmax)), tauMax = juce::jmin (n / 2 - 1, (int) (sr / fmin));
    if (tauMax <= tauMin + 2) { confidence = 0; return 0; }
    static thread_local std::vector<float> d; d.assign ((size_t) tauMax + 2, 0.0f);
    const int w = n / 2;
    for (int tau = 1; tau <= tauMax; ++tau) { float s = 0; for (int i = 0; i < w; ++i) { const float v = x[i] - x[i + tau]; s += v * v; } d[(size_t) tau] = s; }
    float run = 0; int best = -1;
    for (int tau = 1; tau <= tauMax; ++tau)
    {
        run += d[(size_t) tau]; const float cm = run > 0 ? d[(size_t) tau] * (float) tau / run : 1.0f; d[(size_t) tau] = cm;
        if (tau >= tauMin && best < 0 && cm < 0.15f) { while (tau + 1 <= tauMax && false) ++tau; best = tau; }
    }
    if (best < 0) { confidence = 0; return 0; }
    while (best + 1 <= tauMax && d[(size_t) best + 1] < d[(size_t) best]) ++best;
    const float a = d[(size_t) best - 1], b = d[(size_t) best], c = d[(size_t) juce::jmin (best + 1, tauMax)];
    const float den = a - 2 * b + c; const float shift = std::abs (den) > 1.0e-9f ? 0.5f * (a - c) / den : 0.0f;
    confidence = juce::jlimit (0.0f, 1.0f, 1.0f - b);
    return (float) (sr / ((double) best + (double) shift));
}
