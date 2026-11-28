# Third-party software in Overdub Studio

| Component | Used for | Licence |
|---|---|---|
| JUCE 9 (juce.com) | the application framework: windows, audio, MIDI, plug-in hosting | AGPLv3 **or** the commercial JUCE licence. A closed-source product must hold a commercial JUCE licence (Indie or Pro). |
| Signalsmith Stretch (Signalsmith Audio) | time-stretch and pitch-shift engine | MIT (`third_party/signalsmith-stretch/LICENSE.txt`) |
| Signalsmith Linear (Signalsmith Audio) | FFT and linear-algebra helpers used by the stretch engine | MIT (`third_party/linear/LICENSE.txt`) |
| HT-Demucs (Meta Research) | source separation (Core ML conversion in `models/htdemucs.mlmodelc`) | MIT for the code; **confirm the licence of the weights you ship before release** |
| Basic Pitch (Spotify) | audio-to-MIDI transcription (Core ML conversion in `models/basicpitch.mlmodelc`) | Apache-2.0; keep the NOTICE text with the model |

Apple frameworks (Core Audio, Core ML, AVFoundation, PDFKit, AppKit) are used through the macOS SDK.

The Steinberg VST3 SDK is used through JUCE's VST3 hosting (MIT/GPLv3 dual licence since VST 3.8). VST2 is not supported.
