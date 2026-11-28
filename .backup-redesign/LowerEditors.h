#pragma once
#include "MixerUI.h"

// The lower area of the main window: a tab bar, a draggable divider, and the editors that are not the piano roll or the mixer:
// the audio editor (waveform, selection, sample-level edits), the event list and Smart Controls.

/** Tabs along the top of the lower area. */
class LowerTabs : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit LowerTabs (AppState& a) : app (a) { setTooltip ("Choose what the lower area shows"); }
    struct Tab { const char* name; BottomPane pane; bool step = false; };
    static const std::vector<Tab>& tabs()
    {
        static const std::vector<Tab> t = { { "Mixer", BottomPane::mixer }, { "Piano Roll", BottomPane::editor }, { "Step Sequencer", BottomPane::editor, true }, { "Audio Editor", BottomPane::audio },
                                            { "Smart Controls", BottomPane::smart }, { "Event List", BottomPane::events } };
        return t;
    }
    bool selected (const Tab& t) const { return app.bottom == t.pane && (t.pane != BottomPane::editor || app.stepView == t.step); }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::panel2);
        g.setColour (Theme::line); g.fillRect (0, getHeight() - 1, getWidth(), 1);
        g.setFont (Theme::font (13.0f));
        int total = 0;
        for (auto& t : tabs()) total += (int) juce::GlyphArrangement::getStringWidth (Theme::font (13.0f), t.name) + 28;
        auto group = juce::Rectangle<int> (9, 7, total, getHeight() - 14);
        Theme::drawGlass (g, group.toFloat(), 8.0f);
        int x = group.getX();
        rects.clear();
        for (auto& t : tabs())
        {
            const int w = (int) juce::GlyphArrangement::getStringWidth (Theme::font (13.0f), t.name) + 28;
            auto r = juce::Rectangle<int> (x, group.getY(), w, group.getHeight());
            rects.push_back (r);
            if (selected (t)) { g.setColour (Theme::accent); g.fillRoundedRectangle (r.toFloat().reduced (2.0f), 6.0f); }
            else if (hover == (int) rects.size() - 1) { g.setColour (Theme::fillSoft()); g.fillRoundedRectangle (r.toFloat().reduced (2.0f), 6.0f); }
            g.setColour (selected (t) ? juce::Colours::white : Theme::dim);
            g.drawText (t.name, r, juce::Justification::centred);
            x += w;
        }
        g.setColour (Theme::faint); g.setFont (Theme::font (10.0f));
        g.drawText (hint, getLocalBounds().withTrimmedRight (10), juce::Justification::centredRight);
    }
    void mouseMove (const juce::MouseEvent& e) override { int h = -1; for (size_t i = 0; i < rects.size(); ++i) if (rects[i].contains (e.getPosition())) h = (int) i; if (h != hover) { hover = h; repaint(); } }
    void mouseExit (const juce::MouseEvent&) override { hover = -1; repaint(); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        for (size_t i = 0; i < rects.size(); ++i)
            if (rects[i].contains (e.getPosition()))
            {
                const auto& t = tabs()[i];
                if (selected (t) && e.mods.isShiftDown()) app.bottom = BottomPane::none;      // shift-click closes the area
                else { app.bottom = t.pane; if (t.pane == BottomPane::editor) app.stepView = t.step; }
                app.refresh(); return;
            }
    }
    juce::String hint;
private:
    AppState& app; std::vector<juce::Rectangle<int>> rects; int hover = -1;
};

// ====================================================================================================================
/** Waveform editor for the selected audio region. */
class AudioEditor : public juce::Component, private juce::Timer
{
public:
    explicit AudioEditor (AppState& a) : app (a)
    {
        for (auto* b : { &silence, &fadeIn, &fadeOut, &gainUp, &gainDown, &invert, &normSel, &trim, &reverse, &strip, &tempo, &transients })
        { addAndMakeVisible (b); Theme::noFocus (*b); }
        silence.onClick = [this] { edit (0, 0); };       fadeIn.onClick = [this] { edit (1, 0); };       fadeOut.onClick = [this] { edit (2, 0); };
        gainUp.onClick = [this] { edit (3, 3.0); };      gainDown.onClick = [this] { edit (3, -3.0); };  invert.onClick = [this] { edit (4, 0); };
        normSel.onClick = [this] { edit (5, 0); };
        trim.onClick = [this] { if (auto* r = region()) if (hasSel()) { app.trimAudioRegionToSeconds (r->id, sel0, sel1); sel0 = sel1 = -1; } };
        reverse.onClick = [this] { if (auto* r = region()) app.reverseRegion (r->id); };
        strip.onClick = [this] { if (auto* r = region()) { const int n = app.stripSilence (r->id, -50.0, 150.0, 20.0); status = n > 0 ? "Cut into " + juce::String (n) + " regions" : "No silence found"; } };
        tempo.onClick = [this] { if (auto* r = region()) { const double b = app.detectRegionTempo (r->id); status = b > 0 ? "Tempo " + juce::String (b, 1) + " bpm" : "No steady tempo found"; } };
        transients.setClickingTogglesState (true); transients.setToggleState (true, juce::dontSendNotification); transients.onClick = [this] { repaint(); };
        zoom.setSliderStyle (juce::Slider::LinearHorizontal); zoom.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        zoom.setRange (20.0, 40000.0); zoom.setSkewFactorFromMidPoint (800.0); zoom.setValue (240.0, juce::dontSendNotification);
        zoom.onValueChange = [this] { pps = zoom.getValue(); layoutContent(); repaint(); };
        addAndMakeVisible (zoom); zoom.setTooltip ("Zoom: from the whole region down to single samples");
        for (auto* b : { &silence, &fadeIn, &fadeOut, &gainUp, &gainDown, &invert, &normSel, &trim, &reverse, &strip, &tempo, &transients }) b->setColour (juce::TextButton::buttonColourId, Theme::raised);
        silence.setTooltip ("Silence the selection"); fadeIn.setTooltip ("Fade in across the selection"); fadeOut.setTooltip ("Fade out across the selection"); gainUp.setTooltip ("Raise the selection by 3 dB");
        gainDown.setTooltip ("Lower the selection by 3 dB"); invert.setTooltip ("Invert the polarity of the selection"); normSel.setTooltip ("Normalise the selection to -1 dB"); trim.setTooltip ("Keep only the selection in this region");
        reverse.setTooltip ("Play the region backwards"); strip.setTooltip ("Cut out the quiet parts"); tempo.setTooltip ("Find the tempo of this audio"); transients.setTooltip ("Show the beginnings of notes and hits");
        startTimerHz (20);
    }
    ~AudioEditor() override { stopTimer(); }

    void resized() override
    {
        auto r = getLocalBounds();
        auto bar = r.removeFromTop (30).reduced (6, 3);
        for (auto* b : { &silence, &fadeIn, &fadeOut, &gainUp, &gainDown, &invert, &normSel, &trim, &reverse, &strip, &tempo, &transients })
        { const int w = juce::GlyphArrangement::getStringWidthInt (Theme::font (11.0f), b->getButtonText()) + 18; b->setBounds (bar.removeFromLeft (w)); bar.removeFromLeft (3); }
        zoom.setBounds (bar.removeFromRight (160).reduced (0, 2));
        area = r.withTrimmedTop (18);
        layoutContent();
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::bg);
        auto* r = region();
        g.setColour (Theme::panel); g.fillRect (0, 0, getWidth(), 30);
        g.setColour (Theme::line); g.fillRect (0, 29, getWidth(), 1);
        if (r == nullptr) { g.setColour (Theme::dim); g.setFont (Theme::font (13.0f)); g.drawText ("Select an audio region to edit its waveform.", area, juce::Justification::centred); return; }
        auto data = app.engine.audioData (r->file);
        if (data == nullptr) { g.setColour (Theme::dim); g.drawText ("The audio file could not be read.", area, juce::Justification::centred); return; }
        const auto tm = app.song.map();
        const double dur = r->srcDur > 0 ? r->srcDur : r->durSec;
        // ruler
        auto ruler = juce::Rectangle<int> (area.getX(), area.getY() - 18, area.getWidth(), 18);
        g.setColour (Theme::panel2); g.fillRect (ruler);
        g.setColour (Theme::dim); g.setFont (Theme::font (9.5f));
        const double stepSec = pps > 8000 ? 0.001 : pps > 2000 ? 0.01 : pps > 400 ? 0.1 : pps > 80 ? 1.0 : 5.0;
        for (double t = std::floor (viewStart() / stepSec) * stepSec; t <= viewStart() + area.getWidth() / pps; t += stepSec)
        { const int x = area.getX() + (int) ((t - viewStart()) * pps); if (x < area.getX() || t < 0 || t > dur) continue; g.fillRect (x, ruler.getBottom() - 5, 1, 5); g.drawText (juce::String (t, stepSec < 0.01 ? 3 : stepSec < 1 ? 2 : 0) + "s", x + 2, ruler.getY(), 56, 12, juce::Justification::left); }
        g.saveState(); g.reduceClipRegion (area);
        const int chs = juce::jmin (2, data->channels);
        const int laneH = area.getHeight() / juce::jmax (1, chs);
        const double rate = data->sr;
        for (int c = 0; c < chs; ++c)
        {
            auto lane = juce::Rectangle<int> (area.getX(), area.getY() + c * laneH, area.getWidth(), laneH);
            g.setColour (juce::Colour (0xff131316)); g.fillRect (lane);
            g.setColour (Theme::grid); g.fillRect (lane.getX(), lane.getCentreY(), lane.getWidth(), 1);
            const juce::Colour wave = Theme::track (app.song.track (ownerId()) != nullptr ? app.song.track (ownerId())->colour : 3);
            std::vector<float> buf;
            const double spp = 1.0 / pps;                                           // seconds per pixel
            if (pps * 1.0 >= rate * 0.5)                                            // sample level: draw the samples themselves
            {
                const int n = (int) (area.getWidth() * spp * rate) + 3;
                buf.assign ((size_t) n, 0.0f);
                const juce::int64 first = (juce::int64) ((r->offset + viewStart()) * rate);
                data->copyRange (c, first, n, buf.data());
                juce::Path p; bool started = false;
                for (int i = 0; i < n; ++i)
                {
                    const float x = (float) area.getX() + (float) (((first + i) / rate - r->offset - viewStart()) * pps), y = (float) lane.getCentreY() - buf[(size_t) i] * (float) laneH * 0.45f;
                    if (! started) { p.startNewSubPath (x, y); started = true; } else p.lineTo (x, y);
                    if (pps > rate * 6) { g.setColour (wave); g.fillEllipse (x - 2.5f, y - 2.5f, 5.0f, 5.0f); }
                }
                g.setColour (wave); g.strokePath (p, juce::PathStrokeType (1.3f));
            }
            else
            {
                const int step = juce::jmax (1, (int) (spp * rate)), total = area.getWidth();
                buf.assign ((size_t) step, 0.0f);
                for (int x = 0; x < total; ++x)
                {
                    const double t = viewStart() + x * spp;
                    if (t < 0 || t > dur) continue;
                    const juce::int64 s0 = (juce::int64) ((r->offset + t) * rate);
                    float mn = 0, mx = 0;
                    if (step > 4096 && data->peaksReady.load() && c == 0) { const size_t k0 = (size_t) (s0 / AudioData::peakStep); for (size_t k = k0; k < juce::jmin (data->peaks.size(), k0 + (size_t) (step / AudioData::peakStep)); ++k) mx = juce::jmax (mx, data->peaks[k]); mn = -mx; }
                    else { data->copyRange (c, s0, step, buf.data()); for (int i = 0; i < step; i += juce::jmax (1, step / 64)) { mn = juce::jmin (mn, buf[(size_t) i]); mx = juce::jmax (mx, buf[(size_t) i]); } }
                    g.setColour (wave.withAlpha (0.9f));
                    g.fillRect ((float) (area.getX() + x), (float) lane.getCentreY() - mx * laneH * 0.46f * r->gain, 1.0f, juce::jmax (1.0f, (mx - mn) * laneH * 0.46f * r->gain));
                }
            }
        }
        // fades
        g.setColour (juce::Colours::white.withAlpha (0.55f));
        const double fi = tm.secondsAtBeat (r->start + r->fadeIn) - tm.secondsAtBeat (r->start), fo = tm.secondsAtBeat (r->start + r->length) - tm.secondsAtBeat (r->start + r->length - r->fadeOut);
        if (fi > 0) { g.drawLine ((float) xOf (0), (float) area.getBottom(), (float) xOf (fi), (float) area.getY(), 1.5f); g.fillEllipse ((float) xOf (fi) - 4, (float) area.getY() + 2, 8, 8); }
        if (fo > 0) { g.drawLine ((float) xOf (dur - fo), (float) area.getY(), (float) xOf (dur), (float) area.getBottom(), 1.5f); g.fillEllipse ((float) xOf (dur - fo) - 4, (float) area.getY() + 2, 8, 8); }
        // transients
        if (transients.getToggleState())
        {
            g.setColour (Theme::cycle.withAlpha (0.65f));
            for (double t : onsets (*data, r->offset, dur)) if (t >= viewStart() && t <= viewStart() + area.getWidth() / pps) g.fillRect (xOf (t), area.getY(), 1, area.getHeight());
        }
        // selection
        if (hasSel()) { auto sr = juce::Rectangle<int> (xOf (juce::jmin (sel0, sel1)), area.getY(), juce::jmax (1, xOf (juce::jmax (sel0, sel1)) - xOf (juce::jmin (sel0, sel1))), area.getHeight()); g.setColour (Theme::accent.withAlpha (0.22f)); g.fillRect (sr); g.setColour (Theme::accent); g.drawRect (sr, 1); }
        // playhead
        const double ph = tm.secondsAtBeat (app.position()) - tm.secondsAtBeat (r->start);
        if (ph >= viewStart() && ph <= viewStart() + area.getWidth() / pps) { g.setColour (juce::Colours::white); g.fillRect (xOf (ph), area.getY(), 1, area.getHeight()); }
        g.restoreState();
        g.setColour (Theme::dim); g.setFont (Theme::font (10.5f));
        juce::String info = r->name + "   " + juce::String (rate / 1000.0, 1) + " kHz, " + juce::String (data->channels) + (data->channels == 1 ? " channel" : " channels") + ", " + juce::String (dur, 3) + " s";
        if (hasSel()) info << "   Selection " << juce::String (juce::jmin (sel0, sel1), 3) << " to " << juce::String (juce::jmax (sel0, sel1), 3) << " s (" << juce::String ((juce::int64) (std::abs (sel1 - sel0) * rate)) << " samples)";
        if (status.isNotEmpty()) info << "   " << status;
        g.drawText (info, getLocalBounds().removeFromBottom (18).withTrimmedLeft (8), juce::Justification::centredLeft);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        auto* r = region(); if (r == nullptr || ! area.contains (e.getPosition())) return;
        const double t = secOf (e.x);
        dragMode = 0;
        const auto tm = app.song.map();
        const double dur = r->srcDur > 0 ? r->srcDur : r->durSec;
        const double fi = tm.secondsAtBeat (r->start + r->fadeIn) - tm.secondsAtBeat (r->start), fo = tm.secondsAtBeat (r->start + r->length) - tm.secondsAtBeat (r->start + r->length - r->fadeOut);
        if (e.y < area.getY() + 14 && std::abs (e.x - xOf (fi)) < 8) dragMode = 1;
        else if (e.y < area.getY() + 14 && std::abs (e.x - xOf (dur - fo)) < 8) dragMode = 2;
        else if (e.getNumberOfClicks() >= 2) { sel0 = 0; sel1 = dur; repaint(); return; }
        else { dragMode = 3; anchor = juce::jlimit (0.0, dur, t); sel0 = sel1 = anchor; }
        if (dragMode != 3) app.begin();
        status = {};
        // clicking in the waveform also moves the playhead there
        if (dragMode == 3) app.locate (tm.beatAtSeconds (tm.secondsAtBeat (r->start) + anchor));
        repaint();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        auto* r = region(); if (r == nullptr || dragMode == 0) return;
        const double t = secOf (e.x);
        const auto tm = app.song.map();
        const double dur = r->srcDur > 0 ? r->srcDur : r->durSec;
        if (dragMode == 3) sel1 = juce::jlimit (0.0, dur, t);
        else if (dragMode == 1) { const double s = juce::jlimit (0.0, dur * 0.95, t); r->fadeIn = juce::jmax (0.0, tm.beatAtSeconds (tm.secondsAtBeat (r->start) + s) - r->start); app.changed(); }
        else if (dragMode == 2) { const double s = juce::jlimit (0.0, dur * 0.95, dur - t); r->fadeOut = juce::jmax (0.0, (r->start + r->length) - tm.beatAtSeconds (tm.secondsAtBeat (r->start + r->length) - s)); app.changed(); }
        repaint();
    }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (e.mods.isCommandDown() || e.mods.isCtrlDown()) { zoom.setValue (zoom.getValue() * (w.deltaY > 0 ? 1.15 : 1.0 / 1.15)); return; }
        scroll = juce::jmax (0.0, scroll - (w.deltaX != 0 ? w.deltaX : -w.deltaY) * 150.0 / pps);
        repaint();
    }
    bool hasSel() const { return sel0 >= 0 && std::abs (sel1 - sel0) > 1.0e-6; }

    // ---- helpers used by tests ----
    void selectSeconds (double a, double b) { sel0 = a; sel1 = b; }
    double selStart() const { return juce::jmin (sel0, sel1); }
    bool edit (int op, double param)
    {
        auto* r = region();
        if (r == nullptr) return false;
        if (! hasSel()) { status = "Select part of the waveform first"; repaint(); return false; }
        const bool ok = app.editAudioRange (r->id, juce::jmin (sel0, sel1), juce::jmax (sel0, sel1), op, param);
        status = ok ? "Done" : "That edit could not be made"; repaint();
        return ok;
    }
    int transientCount()
    {
        auto* r = region(); if (r == nullptr) return 0;
        auto d = app.engine.audioData (r->file); if (d == nullptr) return 0;
        return (int) onsets (*d, r->offset, r->srcDur > 0 ? r->srcDur : r->durSec).size();
    }

private:
    AppState& app;
    juce::TextButton silence { "Silence" }, fadeIn { "Fade In" }, fadeOut { "Fade Out" }, gainUp { "+3 dB" }, gainDown { "-3 dB" }, invert { "Invert" }, normSel { "Normalize" }, trim { "Trim to Selection" },
                     reverse { "Reverse" }, strip { "Strip Silence" }, tempo { "Find Tempo" }, transients { "Transients" };
    juce::Slider zoom;
    juce::Rectangle<int> area;
    double pps = 240.0, scroll = 0.0, sel0 = -1, sel1 = -1, anchor = 0;
    int dragMode = 0, cachedFor = -1;
    juce::String status;
    std::map<juce::String, std::vector<double>> onsetCache;

    Region* region() { auto* r = app.song.region (app.selRegion); return r != nullptr && r->isAudio() ? r : nullptr; }
    int ownerId() { for (auto& t : app.song.tracks) for (auto& r : t.regions) if (r.id == app.selRegion) return t.id; return 0; }
    double viewStart() const { return scroll; }
    int xOf (double sec) const { return area.getX() + (int) ((sec - scroll) * pps); }
    double secOf (int x) const { return scroll + (x - area.getX()) / pps; }
    void layoutContent() {}
    void timerCallback() override { if (isShowing()) repaint(); }

    /** Where the audio gets suddenly louder: a rough list of note and hit starts. */
    const std::vector<double>& onsets (const AudioData& d, double offset, double dur)
    {
        const juce::String key = juce::String ((juce::int64) &d) + "|" + juce::String (offset, 3) + "|" + juce::String (dur, 3) + "|" + juce::String ((int) d.length);
        auto it = onsetCache.find (key);
        if (it != onsetCache.end()) return it->second;
        std::vector<double> out;
        const int hop = 512; std::vector<float> buf ((size_t) hop);
        const juce::int64 start = (juce::int64) (offset * d.sr), frames = (juce::int64) (dur * d.sr);
        std::vector<float> env;
        for (juce::int64 p = 0; p + hop <= frames; p += hop) { d.copyRange (0, start + p, hop, buf.data()); double e = 0; for (float v : buf) e += (double) v * v; env.push_back ((float) std::sqrt (e / hop)); }
        for (size_t i = 3; i + 1 < env.size(); ++i)
        {
            const float before = (env[i - 1] + env[i - 2] + env[i - 3]) / 3.0f;
            if (env[i] > 0.02f && env[i] > before * 2.2f && env[i] >= env[i + 1] * 0.8f && (out.empty() || (i * hop / d.sr) - out.back() > 0.08)) out.push_back ((double) (i * hop) / d.sr);
        }
        if (onsetCache.size() > 20) onsetCache.clear();
        return onsetCache[key] = out;
    }
};

// ====================================================================================================================
/** Every note and controller event of the region being edited, as a table that can be edited. */
class EventList : public juce::Component, private juce::TableListBoxModel, private juce::Timer
{
public:
    explicit EventList (AppState& a) : app (a)
    {
        addAndMakeVisible (table);
        table.setModel (this); table.setColour (juce::ListBox::backgroundColourId, Theme::bg); table.setRowHeight (22);
        auto& h = table.getHeader();
        h.addColumn ("Position", 1, 110); h.addColumn ("Type", 2, 100); h.addColumn ("Number / Note", 3, 110); h.addColumn ("Value / Velocity", 4, 110); h.addColumn ("Length (beats)", 5, 110);
        h.setStretchToFitActive (false);
        for (auto* b : { &addNote, &addCc, &del }) { addAndMakeVisible (b); Theme::noFocus (*b); b->setColour (juce::TextButton::buttonColourId, Theme::raised); }
        addNote.onClick = [this] { if (auto* r = app.notesRegion()) { app.begin(); r->notes.push_back ({ app.song.newId(), 60, juce::jmax (0.0, app.position() - r->start), 1.0, 100 }); app.changed(); rebuild(); } };
        addCc.onClick = [this] { if (auto* r = app.song.region (app.editRegion); r != nullptr && ! r->isAudio()) { app.begin(); app.setCtrl (r->id, CtrlEvent::CC, 1, juce::jmax (0.0, app.position() - r->start), 64); app.changed(); rebuild(); } };
        del.onClick = [this] { deleteSelected(); };
        addNote.setTooltip ("Add a note at the playhead"); addCc.setTooltip ("Add a controller event (modulation) at the playhead"); del.setTooltip ("Delete the selected events");
        table.setMultipleSelectionEnabled (true);
        startTimerHz (4);
    }
    ~EventList() override { stopTimer(); }
    struct Row { int kind; int index; double beat; };       // kind 0 note, 1 controller
    int numRows() const { return (int) rows.size(); }
    int builtFor = -1;
    void rebuild()
    {
        rows.clear();
        auto* r = app.song.region (app.editRegion);
        builtFor = r != nullptr ? r->id : -1;
        if (r != nullptr && ! r->isAudio())
        {
            for (size_t i = 0; i < r->notes.size(); ++i) rows.push_back ({ 0, (int) i, r->notes[i].start });
            for (size_t i = 0; i < r->ctrl.size(); ++i) rows.push_back ({ 1, (int) i, r->ctrl[i].beat });
            std::stable_sort (rows.begin(), rows.end(), [] (const Row& a, const Row& b) { return a.beat < b.beat; });
        }
        table.updateContent(); table.repaint();
    }
    void selectRowForTest (int row) { table.selectRow (row); }
    void deleteSelected()
    {
        auto* r = app.song.region (app.editRegion);
        if (r == nullptr) return;
        auto sel = table.getSelectedRows();
        std::vector<int> noteIdx, ctrlIdx;
        for (int i = 0; i < sel.size(); ++i) { const int row = sel[i]; if (row >= 0 && row < (int) rows.size()) (rows[(size_t) row].kind == 0 ? noteIdx : ctrlIdx).push_back (rows[(size_t) row].index); }
        if (noteIdx.empty() && ctrlIdx.empty()) return;
        app.begin();
        std::sort (noteIdx.rbegin(), noteIdx.rend()); std::sort (ctrlIdx.rbegin(), ctrlIdx.rend());
        for (int i : noteIdx) r->notes.erase (r->notes.begin() + i);
        for (int i : ctrlIdx) r->ctrl.erase (r->ctrl.begin() + i);
        app.clearNoteSelection(); app.changed(); rebuild();
    }
    /** For tests: the text in a cell. */
    juce::String cellText (int row, int col) const
    {
        auto* r = const_cast<AppState&> (app).song.region (app.editRegion);
        if (r == nullptr || row < 0 || row >= (int) rows.size()) return {};
        const auto& w = rows[(size_t) row];
        if ((w.kind == 0 && w.index >= (int) r->notes.size()) || (w.kind == 1 && w.index >= (int) r->ctrl.size())) return {};      // the region changed since the table was built
        const auto tm = app.song.map();
        auto pos = [&] (double b) { const double beat = r->start + b; const int bar = tm.barAt (beat); const double inBar = beat - tm.barStart (bar), unit = tm.unitAt (tm.barStart (bar) + 1.0e-6); const int bt = (int) std::floor (inBar / unit + 1.0e-9); return juce::String (bar + 1) + "." + juce::String (bt + 1) + "." + juce::String ((int) std::round ((inBar / unit - bt) * 960.0)); };
        if (w.kind == 0)
        {
            const auto& n = r->notes[(size_t) w.index];
            switch (col) { case 1: return pos (n.start); case 2: return "Note"; case 3: return juce::MidiMessage::getMidiNoteName (n.pitch, true, true, 3) + " (" + juce::String (n.pitch) + ")"; case 4: return juce::String (n.velocity); case 5: return juce::String (n.length, 3); }
        }
        else
        {
            const auto& c = r->ctrl[(size_t) w.index];
            static const char* names[] = { "Controller", "Pitch bend", "Channel pressure", "Poly pressure", "Program" };
            switch (col) { case 1: return pos (c.beat); case 2: return names[juce::jlimit (0, 4, c.type)]; case 3: return c.type == CtrlEvent::CC || c.type == CtrlEvent::PolyPressure ? juce::String (c.number) : juce::String(); case 4: return juce::String (c.value); case 5: return {}; }
        }
        return {};
    }
    void setCell (int row, int col, const juce::String& text)
    {
        auto* r = app.song.region (app.editRegion);
        if (r == nullptr || row < 0 || row >= (int) rows.size()) return;
        const auto& w = rows[(size_t) row];
        if ((w.kind == 0 && w.index >= (int) r->notes.size()) || (w.kind == 1 && w.index >= (int) r->ctrl.size())) return;
        app.begin();
        if (w.kind == 0)
        {
            auto& n = r->notes[(size_t) w.index];
            if (col == 3) { int p = text.getIntValue(); if (! text.containsOnly ("0123456789")) p = SamplerInstrument::noteFromText (text, n.pitch); n.pitch = juce::jlimit (0, 127, p); }
            else if (col == 4) n.velocity = juce::jlimit (1, 127, text.getIntValue());
            else if (col == 5) n.length = juce::jmax (0.01, text.getDoubleValue());
            else if (col == 1) n.start = juce::jmax (0.0, parsePos (text, r->start) - r->start);
        }
        else
        {
            auto& c = r->ctrl[(size_t) w.index];
            if (col == 3) c.number = juce::jlimit (0, 127, text.getIntValue());
            else if (col == 4) c.value = juce::jlimit (0, c.type == CtrlEvent::PitchBend ? 16383 : 127, text.getIntValue());
            else if (col == 1) c.beat = juce::jmax (0.0, parsePos (text, r->start) - r->start);
        }
        app.changed(); rebuild();
    }

    void resized() override { auto r = getLocalBounds(); auto bar = r.removeFromBottom (30).reduced (6, 3); addNote.setBounds (bar.removeFromLeft (90)); bar.removeFromLeft (4); addCc.setBounds (bar.removeFromLeft (110)); bar.removeFromLeft (4); del.setBounds (bar.removeFromLeft (80)); table.setBounds (r); }
    void paint (juce::Graphics& g) override { g.fillAll (Theme::bg); if (rows.empty()) { g.setColour (Theme::dim); g.setFont (Theme::font (13.0f)); g.drawText ("Select a MIDI region to list its notes and controller events.", getLocalBounds().withTrimmedBottom (30), juce::Justification::centred); } }

private:
    AppState& app; juce::TableListBox table { "events", nullptr }; juce::TextButton addNote { "+ Note" }, addCc { "+ Controller" }, del { "Delete" };
    std::vector<Row> rows; juce::String sig;

    double parsePos (const juce::String& t, double regionStart) const
    {
        auto parts = juce::StringArray::fromTokens (t, ".", "");
        const auto tm = app.song.map();
        if (parts.size() < 2) return regionStart + t.getDoubleValue();
        const int bar = juce::jmax (1, parts[0].getIntValue()) - 1;
        const double bs = tm.barStart (bar), unit = tm.unitAt (bs + 1.0e-6);
        return bs + (juce::jmax (1, parts[1].getIntValue()) - 1) * unit + (parts.size() > 2 ? parts[2].getIntValue() / 960.0 * unit : 0.0);
    }
    void timerCallback() override
    {
        auto* r = app.song.region (app.editRegion);
        juce::String s; if (r != nullptr && ! r->isAudio()) { s << r->id << ":" << (int) r->notes.size() << ":" << (int) r->ctrl.size(); for (auto& n : r->notes) s << n.pitch << n.velocity << (int) (n.start * 1000) << (int) (n.length * 1000); for (auto& c : r->ctrl) s << c.number << c.value << (int) (c.beat * 1000); }
        if (s != sig) { sig = s; rebuild(); }
    }
    int getNumRows() override { if (stale()) const_cast<EventList*> (this)->rebuildNow(); return (int) rows.size(); }
    bool stale() const { auto* r = const_cast<AppState&> (app).song.region (app.editRegion); return (r == nullptr || r->isAudio()) ? ! rows.empty() : (r->id != builtFor || (int) (r->notes.size() + r->ctrl.size()) != (int) rows.size()); }
    void rebuildNow() { rebuild(); }
    void paintRowBackground (juce::Graphics& g, int row, int, int, bool selected) override { g.fillAll (selected ? Theme::accent.withAlpha (0.28f) : (row % 2 ? Theme::panel : Theme::bg)); }
    void paintCell (juce::Graphics&, int, int, int, int, bool) override {}
    juce::Component* refreshComponentForCell (int row, int col, bool, juce::Component* existing) override
    {
        if (row >= (int) rows.size()) { delete existing; return nullptr; }
        auto* l = dynamic_cast<Cell*> (existing);
        if (l == nullptr) { delete existing; l = new Cell (*this); }
        l->row = row; l->col = col;
        l->setText (cellText (row, col), juce::dontSendNotification);
        l->setEditable (false, col != 2, false);
        return l;
    }
    struct Cell : juce::Label
    {
        explicit Cell (EventList& o) : owner (o) { setColour (juce::Label::textColourId, Theme::text); setFont (Theme::mono (11.5f)); setColour (juce::Label::outlineWhenEditingColourId, Theme::accent); }
        void mouseDown (const juce::MouseEvent& e) override { owner.table.selectRowsBasedOnModifierKeys (row, e.mods, false); juce::Label::mouseDown (e); }
        void textWasEdited() override { owner.setCell (row, col, getText()); }
        EventList& owner; int row = 0, col = 0;
    };
    void deleteKeyPressed (int) override { deleteSelected(); }
};

// ====================================================================================================================
/** Smart Controls: the most useful controls of the selected channel as a row of knobs: volume, pan, sends, and the parameters of a plug-in. */
class SmartControls : public juce::Component, private juce::Timer
{
public:
    explicit SmartControls (AppState& a) : app (a)
    {
        addAndMakeVisible (source); source.onChange = [this] { rebuildKnobs(); };
        source.setTooltip ("Which plug-in these knobs control");
        startTimerHz (15);
    }
    ~SmartControls() override { stopTimer(); }
    int numKnobs() const { return (int) knobs.size(); }
    juce::String knobName (int i) const { return i < (int) knobs.size() ? knobs[(size_t) i]->name : juce::String(); }
    void refreshForTest() { sig = {}; timerCallback(); }
    void selectSourceForTest (int id) { source.setSelectedId (id, juce::sendNotificationSync); }
    bool setKnob (int i, float norm01) { if (i < 0 || i >= (int) knobs.size()) return false; knobs[(size_t) i]->slider.setValue (norm01, juce::sendNotificationSync); return true; }

    void resized() override { auto r = getLocalBounds(); source.setBounds (r.removeFromTop (28).reduced (8, 3).removeFromLeft (260)); layoutKnobs (r); }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::bg);
        if (app.selectedTrack() == nullptr) { g.setColour (Theme::dim); g.setFont (Theme::font (13.0f)); g.drawText ("Select a track to see its controls.", getLocalBounds(), juce::Justification::centred); }
        g.setColour (Theme::line); g.fillRect (0, 28, getWidth(), 1);
    }

private:
    struct Knob : juce::Component
    {
        Knob() { slider.setSliderStyle (juce::Slider::RotaryVerticalDrag); slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 16); slider.setRange (0.0, 1.0, 0.0); slider.setMouseDragSensitivity (180); addAndMakeVisible (slider); slider.setColour (juce::Slider::thumbColourId, Theme::accent); }
        void resized() override { slider.setBounds (getLocalBounds().withTrimmedTop (16)); }
        void paint (juce::Graphics& g) override { g.setColour (Theme::dim); g.setFont (Theme::font (10.5f, true)); g.drawText (name, getLocalBounds().removeFromTop (16), juce::Justification::centred, true); }
        juce::Slider slider; juce::String name; std::function<float()> get; std::function<void (float)> set; std::function<juce::String (float)> text;
    };
    AppState& app; juce::ComboBox source; std::vector<std::unique_ptr<Knob>> knobs; int forTrack = -1; juce::String sig; bool building = false;

    void timerCallback() override
    {
        auto* t = app.selectedTrack();
        const juce::String s = t != nullptr ? juce::String (t->id) + ":" + juce::String ((int) t->fx.size()) + ":" + t->instrument.name + juce::String ((int) t->hasInstrument) : juce::String();
        if (s != sig) { sig = s; fillSources(); }
        for (auto& k : knobs) if (! k->slider.isMouseButtonDown() && k->get) { const float v = k->get(); if (std::abs ((float) k->slider.getValue() - v) > 1.0e-4f) { building = true; k->slider.setValue (v, juce::dontSendNotification); building = false; } }
    }
    void fillSources()
    {
        source.clear (juce::dontSendNotification);
        auto* t = app.selectedTrack();
        if (t == nullptr) { knobs.clear(); repaint(); return; }
        source.addItem ("Channel (volume, pan, sends)", 1);
        if (t->hasInstrument) source.addItem ("Instrument: " + t->instrument.name, 2);
        for (size_t i = 0; i < t->fx.size(); ++i) source.addItem ("Plug-in " + juce::String (i + 1) + ": " + t->fx[i].name, 10 + (int) i);
        source.setSelectedId (t->hasInstrument ? 2 : (t->fx.empty() ? 1 : 10), juce::dontSendNotification);
        rebuildKnobs();
    }
    void rebuildKnobs()
    {
        knobs.clear();
        auto* t = app.selectedTrack();
        if (t == nullptr) { repaint(); return; }
        const int id = t->id, sel = source.getSelectedId();
        auto add = [this] (juce::String name, std::function<float()> get, std::function<void (float)> set, std::function<juce::String (float)> text)
        {
            auto k = std::make_unique<Knob>(); k->name = std::move (name); k->get = std::move (get); k->set = std::move (set); k->text = std::move (text);
            auto* kp = k.get();
            k->slider.textFromValueFunction = [kp] (double v) { return kp->text ? kp->text ((float) v) : juce::String (v, 2); };
            k->slider.onValueChange = [this, kp] { if (! building && kp->set) kp->set ((float) kp->slider.getValue()); };
            k->slider.setValue (kp->get ? kp->get() : 0.0f, juce::dontSendNotification);
            addAndMakeVisible (*k); knobs.push_back (std::move (k));
        };
        if (sel <= 1)
        {
            add ("Volume", [this, id] { auto* x = app.song.track (id); return x != nullptr ? Theme::gainToPos (x->volume) : 0.0f; }, [this, id] (float v) { if (auto* x = app.song.track (id)) { app.begin(); x->volume = Theme::posToGain (v); app.changed(); } }, [] (float v) { return Theme::dbText (Theme::posToGain (v)); });
            add ("Pan", [this, id] { auto* x = app.song.track (id); return x != nullptr ? (x->pan + 1.0f) * 0.5f : 0.5f; }, [this, id] (float v) { if (auto* x = app.song.track (id)) { app.begin(); x->pan = std::abs (v - 0.5f) < 0.02f ? 0.0f : v * 2.0f - 1.0f; app.changed(); } }, [] (float v) { return v < 0.49f ? juce::String ((int) std::round ((0.5f - v) * 200)) + " L" : v > 0.51f ? juce::String ((int) std::round ((v - 0.5f) * 200)) + " R" : juce::String ("Center"); });
            for (size_t s = 0; s < t->sends.size(); ++s)
            {
                const int bus = t->sends[s].bus; auto* b = app.song.track (bus);
                add ("Send " + (b != nullptr ? b->name : juce::String ("bus")), [this, id, bus] { if (auto* x = app.song.track (id)) for (auto& sd : x->sends) if (sd.bus == bus) return Theme::gainToPos (sd.level); return 0.0f; },
                    [this, id, bus] (float v) { if (auto* x = app.song.track (id)) for (auto& sd : x->sends) if (sd.bus == bus) { app.begin(); sd.level = Theme::posToGain (v); app.changed(); } }, [] (float v) { return Theme::dbText (Theme::posToGain (v)); });
            }
        }
        else
        {
            const int slot = sel == 2 ? -1 : sel - 10;
            if (auto* p = app.engine.slotProcessor (id, slot))
            {
                int n = 0;
                for (auto* prm : p->getParameters())
                {
                    if (! prm->isAutomatable() || prm->getName (30).isEmpty() || n >= 16) continue;
                    auto* pp = prm;
                    add (prm->getName (14), [pp] { return pp->getValue(); }, [pp] (float v) { pp->setValueNotifyingHost (v); }, [pp] (float v) { return pp->getText (v, 12) + (pp->getLabel().isNotEmpty() ? " " + pp->getLabel() : juce::String()); });
                    ++n;
                }
            }
        }
        layoutKnobs (getLocalBounds().withTrimmedTop (30)); repaint();
    }
    void layoutKnobs (juce::Rectangle<int> r)
    {
        const int w = 92, h = juce::jmin (130, r.getHeight() - 8);
        int x = r.getX() + 12;
        for (auto& k : knobs) { k->setBounds (x, r.getY() + 8, w, h); x += w + 6; }
    }
};
