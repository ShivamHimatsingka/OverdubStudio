#pragma once
#include <juce_core/juce_core.h>
#include <vector>
#include <cmath>

// Musical scales: which notes belong to a key, snapping notes into a scale, and finding the key of a set of notes.

namespace Scales
{
    struct Scale { const char* name; int n; int iv[12]; };
    inline const Scale list[] = {
        { "Major", 7, { 0, 2, 4, 5, 7, 9, 11 } }, { "Natural Minor", 7, { 0, 2, 3, 5, 7, 8, 10 } }, { "Harmonic Minor", 7, { 0, 2, 3, 5, 7, 8, 11 } },
        { "Melodic Minor", 7, { 0, 2, 3, 5, 7, 9, 11 } }, { "Dorian", 7, { 0, 2, 3, 5, 7, 9, 10 } }, { "Phrygian", 7, { 0, 1, 3, 5, 7, 8, 10 } },
        { "Lydian", 7, { 0, 2, 4, 6, 7, 9, 11 } }, { "Mixolydian", 7, { 0, 2, 4, 5, 7, 9, 10 } }, { "Locrian", 7, { 0, 1, 3, 5, 6, 8, 10 } },
        { "Major Pentatonic", 5, { 0, 2, 4, 7, 9 } }, { "Minor Pentatonic", 5, { 0, 3, 5, 7, 10 } }, { "Blues", 6, { 0, 3, 5, 6, 7, 10 } },
        { "Whole Tone", 6, { 0, 2, 4, 6, 8, 10 } }, { "Chromatic", 12, { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } } };
    constexpr int count = (int) (sizeof (list) / sizeof (list[0]));

    inline bool contains (int scale, int root, int pitch)
    {
        const int pc = (((pitch - root) % 12) + 12) % 12;
        for (int i = 0; i < list[scale].n; ++i) if (list[scale].iv[i] == pc) return true;
        return false;
    }
    /** The closest pitch that is in the scale (ties go downwards). */
    inline int nearest (int scale, int root, int pitch)
    {
        for (int d = 0; d < 7; ++d)
        {
            if (contains (scale, root, pitch - d)) return pitch - d;
            if (contains (scale, root, pitch + d)) return pitch + d;
        }
        return pitch;
    }

    struct Key { int root = 0; bool minor = false; double score = 0; };
    /** Finds the most likely major or minor key from how long each pitch class is heard (Krumhansl-Schmuckler key profiles). */
    inline Key detect (const std::vector<double>& weights)
    {
        static const double major[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
        static const double minor[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
        Key best; best.score = -2;
        double mean = 0; for (double w : weights) mean += w; mean /= 12.0;
        for (int root = 0; root < 12; ++root)
            for (int mode = 0; mode < 2; ++mode)
            {
                const double* prof = mode == 0 ? major : minor;
                double pm = 0; for (int i = 0; i < 12; ++i) pm += prof[i]; pm /= 12.0;
                double num = 0, dx = 0, dy = 0;
                for (int i = 0; i < 12; ++i)
                {
                    const double x = weights[(size_t) ((i + root) % 12)] - mean, y = prof[i] - pm;
                    num += x * y; dx += x * x; dy += y * y;
                }
                const double r = dx > 0 && dy > 0 ? num / std::sqrt (dx * dy) : 0.0;
                if (r > best.score) { best.root = root; best.minor = mode == 1; best.score = r; }
            }
        return best;
    }
}

namespace DrumMap
{
    inline const char* name (int pitch)
    {
        static const char* const n[] = { "Acoustic Bass Drum", "Bass Drum", "Side Stick", "Snare", "Hand Clap", "Electric Snare", "Low Floor Tom", "Closed Hi-Hat", "High Floor Tom", "Pedal Hi-Hat", "Low Tom",
                                         "Open Hi-Hat", "Low-Mid Tom", "Hi-Mid Tom", "Crash Cymbal", "High Tom", "Ride Cymbal", "Chinese Cymbal", "Ride Bell", "Tambourine", "Splash Cymbal", "Cowbell",
                                         "Crash Cymbal 2", "Vibraslap", "Ride Cymbal 2", "High Bongo", "Low Bongo", "Mute High Conga", "Open High Conga", "Low Conga", "High Timbale", "Low Timbale", "High Agogo",
                                         "Low Agogo", "Cabasa", "Maracas", "Short Whistle", "Long Whistle", "Short Guiro", "Long Guiro", "Claves", "High Wood Block", "Low Wood Block", "Mute Cuica", "Open Cuica",
                                         "Mute Triangle", "Open Triangle" };
        return pitch >= 35 && pitch < 35 + (int) (sizeof (n) / sizeof (n[0])) ? n[pitch - 35] : "";
    }
    /** The rows of the step sequencer. */
    struct Row { int pitch; const char* label; };
    inline const Row rows[] = { { 36, "Kick" }, { 38, "Snare" }, { 37, "Side Stick" }, { 39, "Clap" }, { 42, "Closed Hat" }, { 46, "Open Hat" }, { 44, "Pedal Hat" },
                                { 41, "Low Tom" }, { 45, "Mid Tom" }, { 48, "High Tom" }, { 49, "Crash" }, { 51, "Ride" }, { 56, "Cowbell" }, { 54, "Tambourine" } };
    constexpr int numRows = (int) (sizeof (rows) / sizeof (rows[0]));
}
