#pragma once
#include "App.h"
#include "Tune.h"

/** Flex Pitch: the notes of a single voice or instrument recording shown on a pitch grid, each one movable up or down. The pitch is followed with the YIN method and cut into notes
    where it changes; dragging a note moves that note's pitch (vibrato and the character of the sound are kept), double-clicking puts it back. "Apply" renders the edits into the
    region; the original recording is kept, so the edits can be redone from it at any time. */
namespace FlexPitch
{
    struct Note { double start = 0, end = 0; double detected = 60.0, target = 60.0; };       // seconds in the recording, MIDI note numbers (fractional)
    inline std::vector<Note> analyse (const std::vector<float>& mono, double sr, const std::function<bool (float)>& progress = nullptr)
    {
        const int hop = 512, win = 2048;
        const auto f0 = Tune::track (mono, sr, hop, win, progress);
        std::vector<Note> notes; std::vector<double> run;
        auto flush = [&] (int endFrame)
        {
            if (run.size() * hop / sr >= 0.07)
            {
                auto s = run; std::sort (s.begin(), s.end()); Note n; n.detected = n.target = s[s.size() / 2];
                n.end = (double) endFrame * hop / sr; n.start = n.end - (double) run.size() * hop / sr; notes.push_back (n);
            }
            run.clear();
        };
        for (size_t i = 0; i < f0.size(); ++i)
        {
            const double midi = f0[i] > 0 ? Tuner::noteOf (f0[i]) : -1.0;
            if (midi < 0) { if (! run.empty()) flush ((int) i); continue; }
            if (! run.empty()) { auto s = run; std::sort (s.begin(), s.end()); if (std::abs (midi - s[s.size() / 2]) > 0.75) flush ((int) i); }
            run.push_back (midi);
        }
        flush ((int) f0.size());
        return notes;
    }
    /** The audio with every note moved to its target pitch. */
    inline juce::AudioBuffer<float> render (const std::vector<float>& mono, double sr, const std::vector<Note>& notes, const std::function<bool (float)>& progress = nullptr)
    {
        const int hop = 512; const size_t frames = mono.size() / hop + 1;
        std::vector<double> want (frames, 0.0);
        for (auto& n : notes) { const double d = n.target - n.detected; if (std::abs (d) < 1.0e-6) continue; for (size_t i = (size_t) juce::jmax (0.0, n.start * sr / hop); i < frames && (double) i * hop / sr < n.end; ++i) want[i] = d; }
        std::vector<double> semis (frames, 0.0); double cur = 0.0; const double alpha = 1.0 - std::exp (-(double) hop / (sr * 0.02));
        for (size_t i = 0; i < frames; ++i) { cur += alpha * (want[i] - cur); semis[i] = cur; }                     // 20 ms to glide between notes
        return Tune::applyShifts (mono, sr, semis, hop, progress);
    }
    /** Reads the audio of a region as mono. */
    inline bool readMono (AppState& app, const juce::File& file, double offsetSec, double durSec, std::vector<float>& mono, double& sr)
    {
        std::unique_ptr<juce::AudioFormatReader> rd (app.engine.audioFormats.createReaderFor (file)); if (rd == nullptr) return false;
        const auto start = (juce::int64) (offsetSec * rd->sampleRate); const int frames = (int) juce::jmin<juce::int64> (rd->lengthInSamples - start, (juce::int64) (durSec * rd->sampleRate));
        if (frames < 4096) return false;
        juce::AudioBuffer<float> b ((int) juce::jmax (1u, rd->numChannels), frames); rd->read (&b, 0, frames, start, true, true);
        mono.assign ((size_t) frames, 0.0f); for (int c = 0; c < b.getNumChannels(); ++c) for (int i = 0; i < frames; ++i) mono[(size_t) i] += b.getSample (c, i) / (float) b.getNumChannels();
        sr = rd->sampleRate; return true;
    }
    /** Renders the edits into a new file and puts it in the region (the recording it came from is remembered). */
    inline bool apply (AppState& app, int regionId, const std::vector<Note>& notes, juce::String& error)
    {
        auto* r = app.song.region (regionId); if (r == nullptr || ! r->isAudio()) { error = "Select an audio region."; return false; }
        const juce::File src (r->origFile.isNotEmpty() ? r->origFile : r->file);
        std::vector<float> mono; double sr = 44100.0;
        if (! readMono (app, src, r->origFile.isNotEmpty() ? 0.0 : r->offset, r->origFile.isNotEmpty() ? 1.0e6 : (r->srcDur > 0 ? r->srcDur : r->durSec), mono, sr)) { error = "The audio could not be read."; return false; }
        auto out = render (mono, sr, notes);
        if (out.getNumSamples() == 0) { error = "Cancelled."; return false; }
        const auto dir = app.projectFile.existsAsFile() ? app.projectFile.getSiblingFile (app.projectFile.getFileNameWithoutExtension() + " Audio") : Engine::dataDir().getChildFile ("Bounced");
        dir.createDirectory();
        auto f = dir.getChildFile (juce::File::createLegalFileName (r->name + " (flex)") + ".wav"); f.deleteFile();
        std::unique_ptr<juce::OutputStream> os (f.createOutputStream()); juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (os != nullptr ? wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (24)) : nullptr);
        if (w == nullptr || ! w->writeFromAudioSampleBuffer (out, 0, out.getNumSamples())) { error = "The edited audio could not be written."; return false; }
        w.reset();
        app.begin();
        if (r->origFile.isEmpty()) r->origFile = r->file;
        r->file = f.getFullPathName(); r->offset = 0; r->srcDur = 0; r->durSec = (double) out.getNumSamples() / sr;
        app.changed(); return true;
    }
}

class FlexEditor : public juce::Component, private juce::Timer
{
public:
    explicit FlexEditor (AppState& a) : app (a)
    {
        for (auto* b : { &analyseBtn, &fixBtn, &keyBtn, &resetBtn, &applyBtn }) { addAndMakeVisible (*b); b->setWantsKeyboardFocus (false); }
        analyseBtn.onClick = [this] { analyse (true); };
        fixBtn.onClick = [this] { for (auto& n : notes) n.target = std::round (n.detected); repaint(); };
        keyBtn.onClick = [this] { Tune::Params p; p.root = app.song.key; p.scale = app.song.minor ? 2 : 1; for (auto& n : notes) n.target = Tune::snap (n.detected, p); repaint(); };
        resetBtn.onClick = [this] { for (auto& n : notes) n.target = n.detected; repaint(); };
        applyBtn.onClick = [this] { juce::String err; if (! FlexPitch::apply (app, regionId, notes, err)) AppState::showError ("Could not apply the pitch edits", err); else { for (auto& n : notes) n.detected = n.target; repaint(); } };
        startTimerHz (4);
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::panel);
        g.setColour (Theme::panel2.withAlpha (0.8f)); g.fillRect (0, 0, getWidth(), toolbarH); g.setColour (Theme::line); g.fillRect (0, toolbarH - 1, getWidth(), 1);
        auto* r = app.song.region (regionId);
        auto grid = gridArea();
        if (r == nullptr || ! r->isAudio())
        {
            g.setColour (Theme::dim); g.setFont (Theme::font (14.0f)); g.drawText ("Select an audio region (a voice, a bass or a lead) to edit its notes", grid, juce::Justification::centred); return;
        }
        if (busy) { g.setColour (Theme::dim); g.setFont (Theme::font (14.0f)); g.drawText ("Finding the notes...", grid, juce::Justification::centred); return; }
        if (notes.empty()) { g.setColour (Theme::dim); g.setFont (Theme::font (14.0f)); g.drawText ("No clear pitch was found. Flex Pitch works on one voice or instrument at a time.", grid, juce::Justification::centred); return; }
        const auto range = pitchRange();
        for (int m = (int) std::floor (range.first); m <= (int) std::ceil (range.second); ++m)
        {
            const float y = yOf (m, grid); const bool black = juce::MidiMessage::isMidiNoteBlack (m);
            g.setColour (juce::Colours::white.withAlpha (black ? 0.025f : 0.05f)); g.fillRect (grid.getX(), y - rowH() * 0.5f, grid.getWidth(), rowH());
            g.setColour (juce::Colours::white.withAlpha (m % 12 == 0 ? 0.18f : 0.05f)); g.fillRect (grid.getX(), y - rowH() * 0.5f, grid.getWidth(), 1.0f);
            if (m % 12 == 0) { g.setColour (Theme::dim); g.setFont (Theme::font (10.0f)); g.drawText (Tuner::noteName (m), 4, (int) y - 8, 36, 16, juce::Justification::centredLeft); }
        }
        const auto col = app.song.tracks.empty() ? Theme::accent : Theme::track (colourOfRegion());
        for (size_t i = 0; i < notes.size(); ++i)
        {
            auto& n = notes[i]; const bool edited = std::abs (n.target - n.detected) > 0.01, sel = (int) i == selected;
            auto bar = barOf (n, n.target, grid);
            if (edited) { auto ghost = barOf (n, n.detected, grid); g.setColour (col.withAlpha (0.25f)); g.drawRoundedRectangle (ghost, 4.0f, 1.0f); g.setColour (juce::Colours::white.withAlpha (0.25f)); g.drawLine (bar.getCentreX(), ghost.getCentreY(), bar.getCentreX(), bar.getCentreY(), 1.0f); }
            g.setGradientFill (juce::ColourGradient (col.brighter (0.2f), bar.getX(), bar.getY(), col.darker (0.15f), bar.getX(), bar.getBottom(), false)); g.fillRoundedRectangle (bar, 4.0f);
            g.setColour (sel ? juce::Colours::white : juce::Colours::black.withAlpha (0.35f)); g.drawRoundedRectangle (bar, 4.0f, sel ? 1.6f : 1.0f);
            if (bar.getWidth() > 34.0f) { g.setColour (juce::Colour (0xff101012).withAlpha (0.9f)); g.setFont (Theme::font (10.5f, true)); g.drawText (Tuner::noteName ((int) std::lround (n.target)) + (std::abs (n.target - std::round (n.target)) > 0.04 ? " " + juce::String ((int) std::lround ((n.target - std::round (n.target)) * 100)) + "c" : ""), bar.reduced (4.0f, 0.0f), juce::Justification::centredLeft, true); }
        }
    }
    void resized() override
    {
        auto r = getLocalBounds().removeFromTop (toolbarH).reduced (8, 5);
        analyseBtn.setBounds (r.removeFromLeft (90)); r.removeFromLeft (6); fixBtn.setBounds (r.removeFromLeft (150)); r.removeFromLeft (6); keyBtn.setBounds (r.removeFromLeft (150)); r.removeFromLeft (6);
        resetBtn.setBounds (r.removeFromLeft (90)); r.removeFromLeft (6); applyBtn.setBounds (r.removeFromLeft (150));
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        selected = -1; auto grid = gridArea();
        for (size_t i = 0; i < notes.size(); ++i) if (barOf (notes[i], notes[i].target, grid).contains (e.position)) { selected = (int) i; break; }
        if (selected >= 0) { dragStartY = e.y; dragStartTarget = notes[(size_t) selected].target; if (e.getNumberOfClicks() > 1) { notes[(size_t) selected].target = notes[(size_t) selected].detected; } auto n = notes[(size_t) selected]; app.liveNoteOn ((int) std::lround (n.target), 70); heard = (int) std::lround (n.target); }
        repaint();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (selected < 0) return;
        const double dy = (double) (dragStartY - e.y) / rowH();
        notes[(size_t) selected].target = e.mods.isAltDown() ? dragStartTarget + dy : std::round (dragStartTarget + dy);
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override { if (heard >= 0) { app.liveNoteOff (heard); heard = -1; } }
    // for tests and scripting
    void setRegion (int id) { regionId = id; analyse (false); }
    bool isBusy() const { return busy; }
    std::vector<FlexPitch::Note>& noteList() { return notes; }

private:
    static constexpr int toolbarH = 38;
    AppState& app; int regionId = 0, selected = -1, dragStartY = 0, heard = -1; double dragStartTarget = 0; bool busy = false; std::vector<FlexPitch::Note> notes;
    juce::TextButton analyseBtn { "Analyze" }, fixBtn { "Nearest Semitone" }, keyBtn { "Correct to Song Key" }, resetBtn { "Reset" }, applyBtn { "Apply Edits" };
    juce::Rectangle<float> gridArea() const { return getLocalBounds().withTrimmedTop (toolbarH).toFloat().withTrimmedLeft (44.0f).reduced (0.0f, 6.0f).withTrimmedRight (8.0f); }
    std::pair<double, double> pitchRange() const { double lo = 127, hi = 0; for (auto& n : notes) { lo = juce::jmin (lo, juce::jmin (n.detected, n.target)); hi = juce::jmax (hi, juce::jmax (n.detected, n.target)); } return { lo - 2.5, hi + 2.5 }; }
    float rowH() const { auto r = pitchRange(); return juce::jlimit (8.0f, 28.0f, gridArea().getHeight() / (float) juce::jmax (6.0, r.second - r.first)); }
    float yOf (double midi, juce::Rectangle<float> grid) const { auto r = pitchRange(); return grid.getBottom() - (float) (midi - r.first) * rowH() - rowH() * 0.5f; }
    double totalSec() const { double t = 1.0; for (auto& n : notes) t = juce::jmax (t, n.end); return t * 1.02; }
    juce::Rectangle<float> barOf (const FlexPitch::Note& n, double midi, juce::Rectangle<float> grid) const
    {
        const float x0 = grid.getX() + grid.getWidth() * (float) (n.start / totalSec()), x1 = grid.getX() + grid.getWidth() * (float) (n.end / totalSec());
        return { x0, yOf (midi, grid) - rowH() * 0.42f, juce::jmax (4.0f, x1 - x0), rowH() * 0.84f };
    }
    int colourOfRegion() const { Track* t = nullptr; app.song.region (regionId, &t); return t != nullptr ? t->colour : 0; }
    void analyse (bool force)
    {
        auto* r = app.song.region (regionId);
        if (r == nullptr || ! r->isAudio()) { notes.clear(); repaint(); return; }
        std::vector<float> mono; double sr = 44100;
        const juce::File src (r->origFile.isNotEmpty() ? r->origFile : r->file);
        if (! FlexPitch::readMono (app, src, r->origFile.isNotEmpty() ? 0.0 : r->offset, r->origFile.isNotEmpty() ? 1.0e6 : (r->srcDur > 0 ? r->srcDur : r->durSec), mono, sr)) { notes.clear(); repaint(); return; }
        if (mono.size() > (size_t) (sr * 90)) mono.resize ((size_t) (sr * 90));                                         // the first 90 seconds
        analysedId = regionId; analysedFile = src.getFullPathName(); selected = -1; busy = true; repaint();
        const int forRegion = regionId; const auto serial = ++analysisSerial;
        juce::Thread::launch ([this, safe = juce::Component::SafePointer<FlexEditor> (this), mono = std::move (mono), sr, forRegion, serial]
        {
            auto found = FlexPitch::analyse (mono, sr);                                                                   // the analysis takes a few seconds: not on the interface thread
            juce::MessageManager::callAsync ([safe, found = std::move (found), forRegion, serial]
            {
                if (safe == nullptr || serial != safe->analysisSerial || forRegion != safe->regionId) return;
                safe->notes = found; safe->busy = false; safe->repaint();
            });
        });
        juce::ignoreUnused (force);
    }
    std::atomic<int> analysisSerial { 0 };
    int analysedId = -1; juce::String analysedFile;
    void timerCallback() override
    {
        const int want = app.song.region (app.selRegion) != nullptr && app.song.region (app.selRegion)->isAudio() ? app.selRegion : (app.song.region (app.editRegion) != nullptr && app.song.region (app.editRegion)->isAudio() ? app.editRegion : 0);
        if (isShowing() && want != 0 && want != regionId) { regionId = want; analyse (false); }
    }
};
