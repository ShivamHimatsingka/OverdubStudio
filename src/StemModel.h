#pragma once
#include <string>

namespace StemModel
{
    constexpr int SegmentSamples = 343980;    // 7.8 s at 44.1 kHz: what the network was trained on
    constexpr int SpecBins = 2048, SpecFrames = 336;

    /** True when the compiled model is inside the app bundle. */
    bool available();
    /** mix: [2][SegmentSamples]; spec: [4][SpecBins][SpecFrames] (real and imaginary parts of both channels).
        freq: [4 sources][4][SpecBins][SpecFrames]; time: [4 sources][2][SegmentSamples]. */
    bool run (const float* mix, const float* spec, float* freq, float* time, std::string& error);

    // Basic Pitch (Spotify, Apache 2.0): polyphonic note transcription. One window is 43844 samples of mono audio at 22050 Hz and gives 172 frames of 88 piano keys.
    constexpr int PitchWindow = 43844, PitchFrames = 172, PitchKeys = 88;
    bool pitchAvailable();
    bool pitchRun (const float* audio, float* note, float* onset, std::string& error);
}
