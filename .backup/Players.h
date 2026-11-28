#pragma once
#include "Model.h"

// Chord track helpers and the auto-players: regions whose notes are written for you
// from the chord track (keyboard, bass and drums), in a chosen style and intensity.

namespace Chords
{
    inline const char* const noteNames[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    struct Quality { const char* suffix; int n; int iv[5]; };
    inline const Quality qualities[] = {
        { "", 3, { 0, 4, 7 } }, { "m", 3, { 0, 3, 7 } }, { "7", 4, { 0, 4, 7, 10 } }, { "maj7", 4, { 0, 4, 7, 11 } }, { "m7", 4, { 0, 3, 7, 10 } },
        { "sus2", 3, { 0, 2, 7 } }, { "sus4", 3, { 0, 5, 7 } }, { "dim", 3, { 0, 3, 6 } }, { "aug", 3, { 0, 4, 8 } }, { "6", 4, { 0, 4, 7, 9 } },
        { "m6", 4, { 0, 3, 7, 9 } }, { "add9", 4, { 0, 4, 7, 14 } }, { "m7b5", 4, { 0, 3, 6, 10 } }, { "9", 5, { 0, 4, 7, 10, 14 } }, { "m9", 5, { 0, 3, 7, 10, 14 } } };
    constexpr int numQualities = (int) (sizeof (qualities) / sizeof (qualities[0]));

    inline juce::String name (const Chord& c)
    {
        return juce::String (noteNames[((c.root % 12) + 12) % 12]) + qualities[juce::jlimit (0, numQualities - 1, c.quality)].suffix;
    }
    inline juce::String keyName (int key, bool minor) { return juce::String (noteNames[((key % 12) + 12) % 12]) + (minor ? " minor" : " major"); }

    /** The chord sounding at a beat. With an empty chord track this is the song key's home chord. */
    inline Chord at (const Song& s, double beat)
    {
        Chord c { 0.0, s.key, s.minor ? 1 : 0 };
        for (auto& x : s.chords) { if (x.beat <= beat + 1.0e-6) c = x; else break; }
        return c;
    }
    /** Beat of the next chord change after this beat, or `limit`. */
    inline double nextChange (const Song& s, double beat, double limit)
    {
        for (auto& x : s.chords) if (x.beat > beat + 1.0e-6) return juce::jmin (limit, x.beat);
        return limit;
    }

    struct Progression { const char* name; int n; int degree[12]; };     // scale degrees, one per bar
    inline const Progression progressions[] = {
        { "I - V - vi - IV", 4, { 0, 4, 5, 3 } }, { "vi - IV - I - V", 4, { 5, 3, 0, 4 } }, { "I - vi - IV - V", 4, { 0, 5, 3, 4 } },
        { "I - IV - V - IV", 4, { 0, 3, 4, 3 } }, { "ii - V - I - I", 4, { 1, 4, 0, 0 } }, { "I - IV - vi - V", 4, { 0, 3, 5, 4 } },
        { "12-bar blues", 12, { 0, 0, 0, 0, 3, 3, 0, 0, 4, 3, 0, 4 } } };
    constexpr int numProgressions = (int) (sizeof (progressions) / sizeof (progressions[0]));

    /** The chord built on a degree of the song's scale. */
    inline Chord onDegree (const Song& s, int degree, double beat, bool sevenths)
    {
        static const int major[7] = { 0, 2, 4, 5, 7, 9, 11 }, minor[7] = { 0, 2, 3, 5, 7, 8, 10 };
        static const int majQ[7] = { 0, 1, 1, 0, 0, 1, 7 }, minQ[7] = { 1, 7, 0, 1, 1, 0, 0 };
        static const int majQ7[7] = { 3, 4, 4, 3, 2, 4, 12 }, minQ7[7] = { 4, 12, 3, 4, 4, 3, 2 };
        degree = ((degree % 7) + 7) % 7;
        const int root = (s.key + (s.minor ? minor[degree] : major[degree])) % 12;
        const int q = s.minor ? (sevenths ? minQ7[degree] : minQ[degree]) : (sevenths ? majQ7[degree] : majQ[degree]);
        return { beat, root, q };
    }

    /** Fills the chord track with a progression, repeated from `from` to `to`. */
    inline void apply (Song& s, int progression, double from, double to, bool sevenths)
    {
        const auto& p = progressions[juce::jlimit (0, numProgressions - 1, progression)];
        s.chords.erase (std::remove_if (s.chords.begin(), s.chords.end(), [from, to] (const Chord& c) { return c.beat >= from - 1.0e-6 && c.beat < to; }), s.chords.end());
        int k = 0;
        for (double b = from; b < to - 1.0e-6; b += s.barBeats(), ++k)
        {
            const bool blues = p.n == 12;
            s.chords.push_back (onDegree (s, p.degree[k % p.n], b, sevenths));
            if (blues && ! s.minor) s.chords.back().quality = 2;
        }
        std::sort (s.chords.begin(), s.chords.end(), [] (const Chord& a, const Chord& b) { return a.beat < b.beat; });
    }
}

namespace Players
{
    enum Kind { None = 0, Keyboard = 1, Bass = 2, Drums = 3 };
    inline const char* kindName (int k) { return k == Keyboard ? "Keyboard Player" : k == Bass ? "Bass Player" : k == Drums ? "Drummer" : ""; }

    inline juce::StringArray styles (int kind)
    {
        if (kind == Keyboard) return { "Sustained Pad", "Block Chords", "Arpeggio", "Rhythmic Comp", "Broken Chords" };
        if (kind == Bass) return { "Long Roots", "Driving Eighths", "Walking", "Syncopated", "Octaves" };
        if (kind == Drums) return { "Rock", "Pop", "Funk", "Half-time", "Four on the Floor", "Shuffle" };
        return {};
    }
    inline juce::StringArray leftHandChoices (int kind)
    {
        if (kind == Keyboard) return { "Root Only", "Root + Fifth", "Octaves", "None" };
        if (kind == Bass) return { "Low", "Middle", "High" };
        if (kind == Drums) return { "Closed Hi-hat", "Open Hi-hat", "Ride", "None" };
        return {};
    }
    inline juce::StringArray rightHandChoices (int kind)
    {
        if (kind == Keyboard) return { "Full Chord", "Triad", "Shell (3rd + 7th)", "None" };
        if (kind == Bass) return { "Plain", "Add Slides", "Add Dead Notes" };
        if (kind == Drums) return { "Fill Every 4 Bars", "Fill Every 8 Bars", "Fill at End Only", "No Fills" };
        return {};
    }
    inline const char* leftLabel (int kind) { return kind == Keyboard ? "Left Hand" : kind == Bass ? "Register" : "Cymbal"; }
    inline const char* rightLabel (int kind) { return kind == Keyboard ? "Right Hand" : kind == Bass ? "Ornaments" : "Fills"; }

    // a repeatable pseudo-random number, so the same settings always give the same performance
    inline float rnd (int a, int b, int c = 0)
    {
        juce::uint32 h = ((juce::uint32) a * 73856093u) ^ ((juce::uint32) b * 19349663u) ^ ((juce::uint32) c * 83492791u);
        h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
        return (float) (h & 0xffff) / 65535.0f;
    }

    struct Writer
    {
        Region& r; Song& s; int seed;
        void add (int pitch, double start, double len, int vel)
        {
            if (start < 0 || start >= r.length - 1.0e-6 || pitch < 0 || pitch > 127) return;
            len = juce::jmax (0.05, juce::jmin (len, r.length - start));
            const int v = juce::jlimit (1, 127, vel + (int) ((rnd (seed, (int) (start * 96), pitch) - 0.5f) * 10.0f));
            r.notes.push_back ({ 0, pitch, start, len, v });   // ids are given only when a region is turned into ordinary MIDI
        }
    };

    /** Chord tones placed near a centre pitch, lowest first. */
    inline std::vector<int> voicing (const Chord& c, int centre, int mode)
    {
        const auto& q = Chords::qualities[juce::jlimit (0, Chords::numQualities - 1, c.quality)];
        std::vector<int> pcs;
        if (mode == 1) { for (int i = 0; i < juce::jmin (3, q.n); ++i) pcs.push_back (q.iv[i]); }
        else if (mode == 2) { pcs.push_back (q.iv[1]); pcs.push_back (q.n > 3 ? q.iv[3] : q.iv[2]); }
        else for (int i = 0; i < q.n; ++i) pcs.push_back (q.iv[i]);
        std::vector<int> out;
        for (int iv : pcs)
        {
            int p = c.root + iv % 12;
            while (p < centre - 6) p += 12;
            while (p >= centre + 6) p -= 12;
            out.push_back (p);
        }
        std::sort (out.begin(), out.end());
        out.erase (std::unique (out.begin(), out.end()), out.end());
        return out;
    }

    inline double swung (double beatInBar, double step, float swing)
    {
        // off-beats of the given step are pushed late
        const int idx = (int) std::round (beatInBar / step);
        return (idx % 2 == 1) ? beatInBar + step * swing * 0.34 : beatInBar;
    }

    inline void keyboard (Region& r, Song& s)
    {
        Writer w { r, s, r.id * 7 + r.style };
        const double bar = s.barBeats(), nl = juce::jlimit (0.2f, 1.0f, r.noteLength);
        const float in = r.intensity;
        const int baseVel = 62 + (int) (in * 45.0f);
        auto left = [&] (const Chord& c, double at, double len, int vel)
        {
            if (r.leftHand == 3) return;
            int root = c.root + 36; if (root > 43) root -= 12;
            w.add (root, at, len, vel);
            if (r.leftHand == 1) w.add (root + 7, at, len, vel - 8);
            if (r.leftHand == 2) w.add (root + 12, at, len, vel - 6);
        };
        auto right = [&] (const Chord& c, double at, double len, int vel)
        {
            if (r.rightHand == 3) return;
            for (int p : voicing (c, 64, r.rightHand)) w.add (p, at, len, vel);
        };
        for (double b0 = 0; b0 < r.length - 1.0e-6; b0 += bar)
        {
            const double abs0 = r.start + b0;
            const int barIndex = (int) std::round (b0 / bar);
            if (r.style == 0)             // sustained: one chord per change
            {
                for (double t = abs0; t < juce::jmin (abs0 + bar, r.start + r.length) - 1.0e-6;)
                {
                    const auto c = Chords::at (s, t);
                    const double end = Chords::nextChange (s, t, juce::jmin (abs0 + bar, r.start + r.length));
                    const bool sameAsBefore = t > r.start + 1.0e-6 && std::abs (t - abs0) < 1.0e-6
                                              && Chords::at (s, t - 0.01).root == c.root && Chords::at (s, t - 0.01).quality == c.quality && in < 0.5f;
                    if (! sameAsBefore)
                    {
                        // hold through following bars while the chord stays the same (low intensity only)
                        double hold = end;
                        if (in < 0.5f) while (hold < r.start + r.length - 1.0e-6 && Chords::at (s, hold).root == c.root && Chords::at (s, hold).quality == c.quality
                                              && Chords::nextChange (s, hold - 0.01, 1.0e9) > hold + 1.0e-6) hold = juce::jmin (r.start + r.length, hold + bar);
                        left (c, t - r.start, (hold - t) * nl, baseVel - 6);
                        right (c, t - r.start, (hold - t) * nl, baseVel - 10);
                    }
                    t = end;
                }
                continue;
            }
            const double step = r.style == 2 ? (in > 0.6f ? 0.25 : 0.5) : 0.5;
            const int steps = (int) std::round (bar / step);
            for (int k = 0; k < steps; ++k)
            {
                const double inBar = k * step, at = b0 + swung (inBar, step, r.swing);
                const auto c = Chords::at (s, abs0 + inBar);
                const bool beat = std::abs (std::fmod (inBar, 1.0)) < 1.0e-6;
                const bool down = k == 0 || std::abs (Chords::at (s, abs0 + inBar - 0.01).root - c.root) != 0;
                const auto tones = voicing (c, 64, r.rightHand);
                if (r.style == 1)          // block chords
                {
                    const bool hit = in > 0.75f ? beat : (in > 0.4f ? (beat && ((int) inBar % 2 == 0)) || down : down);
                    if (hit) { right (c, at, (in > 0.75f ? 1.0 : 2.0) * nl, baseVel - (down ? 0 : 8)); }
                    if (down || (in > 0.6f && beat && (int) inBar == (int) (bar / 2))) left (c, at, juce::jmin (bar - inBar, 2.0) * nl, baseVel);
                }
                else if (r.style == 2)     // arpeggio
                {
                    if (! tones.empty() && r.rightHand != 3)
                    {
                        static const int up[8] = { 0, 1, 2, 3, 2, 1, 2, 1 };
                        int idx = up[k % 8] % (int) tones.size();
                        int p = tones[(size_t) idx] + ((up[k % 8] >= (int) tones.size()) ? 12 : 0);
                        w.add (p, at, step * 1.6 * nl, baseVel - (beat ? 0 : 12));
                    }
                    if (down) left (c, at, juce::jmin (bar - inBar, bar) * nl, baseVel - 4);
                }
                else if (r.style == 3)     // syncopated comping on an eighth-note grid
                {
                    static const int patt[3][8] = { { 1, 0, 0, 1, 0, 0, 1, 0 }, { 1, 0, 1, 1, 0, 1, 0, 1 }, { 1, 1, 0, 1, 1, 0, 1, 1 } };
                    const int lvl = in > 0.7f ? 2 : (in > 0.35f ? 1 : 0);
                    if (patt[lvl][(k + barIndex % 2 * 0) % 8]) right (c, at, step * 0.8 * nl, baseVel - (beat ? 0 : 10));
                    if (down || (lvl > 0 && k == 5)) left (c, at, 1.0 * nl, baseVel - 2);
                }
                else                        // broken chords
                {
                    if (down) left (c, at, juce::jmin (bar - inBar, bar) * nl, baseVel - 2);
                    if (! tones.empty() && r.rightHand != 3)
                    {
                        static const int order[8] = { 0, 2, 1, 2, 0, 2, 1, 2 };
                        if (k > 0 || r.leftHand == 3)
                            if (in > 0.3f || k % 2 == 0)
                                w.add (tones[(size_t) (order[k % 8] % (int) tones.size())], at, step * 2.0 * nl, baseVel - 14 + (beat ? 6 : 0));
                    }
                }
            }
        }
    }

    inline void bass (Region& r, Song& s)
    {
        Writer w { r, s, r.id * 11 + r.style };
        const double bar = s.barBeats(), nl = juce::jlimit (0.2f, 1.0f, r.noteLength);
        const float in = r.intensity;
        const int vel = 78 + (int) (in * 34.0f);
        const int lowest = r.leftHand == 0 ? 28 : (r.leftHand == 1 ? 33 : 40);
        auto rootOf = [lowest] (const Chord& c) { int p = c.root + 24; while (p < lowest) p += 12; while (p >= lowest + 12) p -= 12; return p; };
        for (double b0 = 0; b0 < r.length - 1.0e-6; b0 += bar)
        {
            const double abs0 = r.start + b0;
            const int steps = (int) std::round (bar / 0.5);
            for (int k = 0; k < steps; ++k)
            {
                const double inBar = k * 0.5, at = b0 + swung (inBar, 0.5, r.swing);
                const auto c = Chords::at (s, abs0 + inBar);
                const auto& q = Chords::qualities[juce::jlimit (0, Chords::numQualities - 1, c.quality)];
                const int root = rootOf (c), third = root + q.iv[1], fifth = root + q.iv[2];
                const bool beat = k % 2 == 0;
                const bool change = k == 0 || Chords::at (s, abs0 + inBar - 0.01).root != c.root;
                const auto next = Chords::at (s, abs0 + inBar + 1.0);
                if (r.style == 0)
                {
                    if (change) w.add (root, at, juce::jmin (bar - inBar, Chords::nextChange (s, abs0 + inBar, abs0 + bar) - abs0 - inBar) * nl, vel);
                    else if (in > 0.6f && beat && k == steps / 2) w.add (fifth, at, 1.5 * nl, vel - 10);
                }
                else if (r.style == 1)
                {
                    if (beat || in > 0.3f) w.add (root, at, 0.45 * nl, vel - (beat ? 0 : 12));
                }
                else if (r.style == 2)
                {
                    if (! beat) continue;
                    const int q4 = k / 2, last = steps / 2 - 1;
                    int p = root;
                    if (q4 == 1) p = third; else if (q4 == 2) p = fifth;
                    else if (q4 == last && q4 > 0) p = rootOf (next) + (rnd (r.id, (int) b0, 5) > 0.5f ? 1 : -1);     // approach the next chord
                    w.add (p, at, 0.95 * nl, vel - (q4 == 0 ? 0 : 8));
                }
                else if (r.style == 3)
                {
                    static const int patt[2][8] = { { 1, 0, 0, 1, 0, 0, 1, 0 }, { 1, 0, 1, 1, 0, 1, 1, 0 } };
                    if (patt[in > 0.5f ? 1 : 0][k % 8])
                        w.add (k % 8 == 6 ? fifth : (k % 8 == 3 && in > 0.5f ? root + 12 : root), at, (k % 8 == 0 ? 1.2 : 0.45) * nl, vel - (beat ? 0 : 8));
                }
                else
                {
                    if (beat || in > 0.4f) w.add (beat ? root : root + 12, at, 0.42 * nl, vel - (beat ? 0 : 6));
                }
                if (r.rightHand == 2 && ! beat && r.style != 2 && rnd (r.id, (int) (abs0 * 4), k) > 0.8f) w.add (root, at + 0.25, 0.08, vel - 40);
            }
            if (r.rightHand == 1 && r.style != 2)       // a short slide into the next bar's root
            {
                const auto next = Chords::at (s, abs0 + bar);
                if (b0 + bar < r.length - 1.0e-6 && next.root != Chords::at (s, abs0 + bar - 0.5).root)
                    w.add (rootOf (next) - 1, b0 + bar - 0.25, 0.22, vel - 14);
            }
        }
    }

    inline void drums (Region& r, Song& s)
    {
        Writer w { r, s, r.id * 13 + r.style };
        const double bar = s.barBeats();
        const float in = r.intensity;
        const int kick = 36, snare = 38, rim = 37, clap = 39, hat = r.leftHand == 2 ? 51 : 42, openHat = 46, crash = 49, tomH = 48, tomM = 45, tomL = 43;
        const int steps = (int) std::round (bar / 0.25);
        const int totalBars = (int) std::ceil (r.length / bar - 1.0e-6);
        const int fillEvery = r.rightHand == 0 ? 4 : (r.rightHand == 1 ? 8 : 0);
        const bool shuffle = r.style == 5;
        for (int bi = 0; bi < totalBars; ++bi)
        {
            const double b0 = bi * bar;
            const bool lastBar = bi == totalBars - 1;
            const bool fill = r.rightHand != 3 && totalBars > 1 && ((fillEvery > 0 && (bi + 1) % fillEvery == 0) || lastBar);
            if (bi == 0 || (fillEvery > 0 && bi % fillEvery == 0 && bi > 0)) if (in > 0.25f) w.add (crash, b0, 1.0, 96);
            for (int k = 0; k < steps; ++k)
            {
                const double inBar = k * 0.25;
                const double at = b0 + (shuffle ? (k % 2 == 1 ? inBar + 0.25 * 0.33 : inBar) : swung (inBar, 0.25, r.swing));
                const int q = k % 16;
                const bool inFill = fill && k >= steps - (in > 0.6f ? 8 : 4);
                if (inFill)
                {
                    const int pos = k - (steps - (in > 0.6f ? 8 : 4)), span = in > 0.6f ? 8 : 4;
                    if (in < 0.3f && k % 2 == 1) continue;
                    const int drum = pos < span / 4 ? snare : (pos < span / 2 ? tomH : (pos < span * 3 / 4 ? tomM : tomL));
                    w.add (drum, at, 0.2, 84 + pos * 4);
                    if (pos == 0) w.add (kick, at, 0.2, 100);
                    continue;
                }
                bool k1 = false, s1 = false, ghost = false;
                switch (r.style)
                {
                    case 0: k1 = q == 0 || q == 8 || (in > 0.5f && q == 10) || (in > 0.8f && q == 7); s1 = q == 4 || q == 12; break;
                    case 1: k1 = q == 0 || q == 6 || q == 8 || (in > 0.7f && q == 14); s1 = q == 4 || q == 12; break;
                    case 2: k1 = q == 0 || q == 3 || q == 10 || (in > 0.6f && q == 7); s1 = q == 4 || q == 12; ghost = in > 0.35f && (q == 7 || q == 9 || q == 15); break;
                    case 3: k1 = q == 0 || (in > 0.5f && q == 10) || (in > 0.8f && q == 3); s1 = q == 8; ghost = in > 0.6f && q == 15; break;
                    case 4: k1 = q % 4 == 0; s1 = q == 4 || q == 12; break;
                    default: k1 = q == 0 || q == 8 || (in > 0.6f && q == 11); s1 = q == 4 || q == 12; break;
                }
                if (k1) w.add (kick, at, 0.2, 108 + (q == 0 ? 6 : 0));
                if (s1) { w.add (in < 0.2f ? rim : snare, at, 0.2, 100); if (r.style == 4 && in > 0.5f) w.add (clap, at, 0.2, 80); }
                if (ghost && ! s1) w.add (snare, at, 0.1, 38);
                if (r.leftHand != 3)
                {
                    const bool eighth = k % 2 == 0, quarter = k % 4 == 0;
                    const bool play = shuffle ? (k % 4 == 0 || k % 4 == 3 || (in > 0.7f && eighth))
                                              : (in > 0.8f && r.style != 3 ? true : (in > 0.3f ? eighth : quarter));
                    if (play)
                    {
                        const bool open = r.leftHand == 1 ? (k % 4 == 2) : (in > 0.55f && q == 14 && ! shuffle);
                        w.add (open ? openHat : hat, at, 0.2, (quarter ? 86 : (eighth ? 66 : 48)) + (int) (in * 12.0f));
                    }
                }
            }
        }
    }

    /** Rewrites a player region's notes from the chord track and its settings. */
    inline void generate (Region& r, Song& s)
    {
        if (r.player == None) return;
        r.notes.clear();
        if (r.player == Keyboard) keyboard (r, s);
        else if (r.player == Bass) bass (r, s);
        else drums (r, s);
    }

    inline void regenerateAll (Song& s)
    {
        for (auto& t : s.tracks) for (auto& r : t.regions) if (r.player != None) generate (r, s);
    }
}
