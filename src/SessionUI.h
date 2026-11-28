#pragma once
#include "App.h"

/** Live Loops: a grid of clips. Each row is a track, each column a scene. Click a clip to start it (on the next bar line, replacing the one that is playing on that track),
    click a scene's play button to start a whole column, and click the stop square on a track to stop it. Right-click a clip to rename it, change its length or delete it. */
class SessionView : public juce::Component, private juce::Timer
{
public:
    explicit SessionView (AppState& a) : app (a) { startTimerHz (10); setWantsKeyboardFocus (false); }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::panel);
        const int n = (int) visibleTracks().size();
        paintHeader (g);
        int row = 0;
        for (auto* t : visibleTracks())
        {
            const auto y = headerH + row * rowH - scrollY;
            if (y + rowH >= headerH && y <= getHeight()) paintRow (g, *t, y);
            ++row;
        }
        if (n == 0) { g.setColour (Theme::dim); g.setFont (Theme::font (14.0f)); g.drawText ("Add an instrument or audio track to start with Live Loops", getLocalBounds(), juce::Justification::centred); }
        // the header covers whatever scrolled under it
        g.setColour (Theme::panel); g.fillRect (0, 0, getWidth(), headerH); paintHeader (g);
    }
    void resized() override {}
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        const int total = (int) visibleTracks().size() * rowH, view = getHeight() - headerH;
        scrollY = juce::jlimit (0, juce::jmax (0, total - view), scrollY - (int) (w.deltaY * 220.0f)); repaint();
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto hit = locate (e.getPosition());
        if (hit.kind == Hit::SceneLaunch) { app.launchScene (hit.scene); return; }
        if (hit.kind == Hit::StopAll) { app.stopAllLive(); return; }
        if (hit.kind == Hit::TrackStop) { app.stopTrackLive (hit.track); return; }
        if (hit.kind == Hit::Cell)
        {
            if (e.mods.isPopupMenu()) { cellMenu (hit.track, hit.scene); return; }
            if (app.cellOf (hit.track, hit.scene) != nullptr) app.launchCell (hit.track, hit.scene);
            else createCell (hit.track, hit.scene);
        }
    }
    int trackCount() const { return (int) visibleTracks().size(); }

private:
    AppState& app; int scrollY = 0;
    static constexpr int headerH = 44, rowH = 54, nameW = 150, stopW = 36;
    int cellW() const { return juce::jmax (84, (getWidth() - nameW - stopW - 10) / AppState::numScenes); }
    std::vector<const Track*> visibleTracks() const
    {
        std::vector<const Track*> v; for (auto& t : app.song.tracks) if (t.kind != Track::Bus && ! t.isStack && ! t.hidden) v.push_back (&t); return v;
    }
    struct Hit { enum Kind { None, Cell, SceneLaunch, StopAll, TrackStop } kind = None; int track = 0, scene = 0; };
    Hit locate (juce::Point<int> p) const
    {
        Hit h;
        if (p.y < headerH)
        {
            if (p.x < nameW) { h.kind = Hit::StopAll; return h; }
            const int s = (p.x - nameW) / cellW(); if (p.x >= nameW && s >= 0 && s < AppState::numScenes) { h.kind = Hit::SceneLaunch; h.scene = s; }
            return h;
        }
        const int row = (p.y - headerH + scrollY) / rowH; auto v = visibleTracks();
        if (row < 0 || row >= (int) v.size()) return h;
        h.track = v[(size_t) row]->id;
        if (p.x >= getWidth() - stopW) { h.kind = Hit::TrackStop; return h; }
        if (p.x >= nameW) { const int s = (p.x - nameW) / cellW(); if (s >= 0 && s < AppState::numScenes) { h.kind = Hit::Cell; h.scene = s; } }
        return h;
    }
    void paintHeader (juce::Graphics& g)
    {
        g.setColour (Theme::panel2.withAlpha (0.8f)); g.fillRect (0, 0, getWidth(), headerH);
        g.setColour (Theme::line); g.fillRect (0, headerH - 1, getWidth(), 1);
        auto stopAll = juce::Rectangle<float> (10.0f, 9.0f, (float) nameW - 20.0f, 26.0f);
        Theme::drawGlass (g, stopAll, 7.0f); g.setColour (Theme::text); g.setFont (Theme::font (12.0f, true)); g.drawText ("Stop All Clips", stopAll, juce::Justification::centred);
        for (int s = 0; s < AppState::numScenes; ++s)
        {
            auto c = juce::Rectangle<float> ((float) (nameW + s * cellW()) + 3.0f, 7.0f, (float) cellW() - 6.0f, 30.0f);
            Theme::drawGlass (g, c, 7.0f);
            Theme::drawSymbol (g, "play.fill", juce::Rectangle<float> (c.getX() + 8.0f, c.getCentreY() - 7.0f, 14.0f, 14.0f), Theme::text.withAlpha (0.9f), 0.3f);
            g.setColour (Theme::text); g.setFont (Theme::font (12.5f, true)); g.drawText ("Scene " + juce::String (s + 1), c.withTrimmedLeft (26.0f), juce::Justification::centredLeft);
        }
    }
    void paintRow (juce::Graphics& g, const Track& t, int y)
    {
        const auto col = Theme::track (t.colour);
        g.setColour (Theme::panel); g.fillRect (0, y, getWidth(), rowH);
        g.setColour (col); g.fillRect (0, y, 6, rowH - 1);
        g.setColour (Theme::text); g.setFont (Theme::font (13.5f, true)); g.drawText (t.name, 16, y + 8, nameW - 24, 20, juce::Justification::centredLeft, true);
        g.setColour (Theme::dim); g.setFont (Theme::font (11.0f)); g.drawText (t.kind == Track::Audio ? "Audio" : t.drums ? "Drums" : "Instrument", 16, y + 28, nameW - 24, 16, juce::Justification::centredLeft);
        for (int s = 0; s < AppState::numScenes; ++s)
        {
            auto c = juce::Rectangle<float> ((float) (nameW + s * cellW()) + 3.0f, (float) y + 4.0f, (float) cellW() - 6.0f, (float) rowH - 9.0f);
            const int st = app.cellState (t.id, s); const auto* cell = app.cellOf (t.id, s);
            if (app.cellRec.active && app.cellRec.track == t.id && app.cellRec.scene == s)
            {
                const bool live = app.position() >= app.cellRec.startBeat;
                g.setColour (juce::Colour (0xffe5484d).withAlpha (live ? 0.9f : 0.45f)); g.fillRoundedRectangle (c, 7.0f);
                g.setColour (juce::Colours::white); g.setFont (Theme::font (12.0f, true)); g.drawText (live ? "Recording..." : "Waiting for the bar", c, juce::Justification::centred);
                continue;
            }
            if (cell == nullptr) { g.setColour (juce::Colours::white.withAlpha (0.035f)); g.fillRoundedRectangle (c, 7.0f); g.setColour (Theme::faint); g.setFont (Theme::font (16.0f)); g.drawText ("+", c, juce::Justification::centred); continue; }
            const bool playing = st == 3 || st == 4, queued = st == 2;
            g.setGradientFill (juce::ColourGradient (col.withAlpha (playing ? 0.95f : 0.62f), c.getX(), c.getY(), col.darker (0.35f).withAlpha (playing ? 0.95f : 0.55f), c.getX(), c.getBottom(), false));
            g.fillRoundedRectangle (c, 7.0f);
            g.setColour (juce::Colours::white.withAlpha (queued ? 0.9f : playing ? 0.55f : 0.16f)); g.drawRoundedRectangle (c.reduced (0.5f), 7.0f, queued ? 1.8f : 1.0f);
            // a play or stop mark, and for a playing clip the position inside the loop
            auto mark = c.withWidth (c.getHeight()).reduced (9.0f);
            g.setColour (juce::Colours::white.withAlpha (0.95f));
            if (playing) g.fillRoundedRectangle (mark.reduced (2.0f), 2.0f); else { juce::Path tri; tri.addTriangle (mark.getX() + 2.0f, mark.getY(), mark.getX() + 2.0f, mark.getBottom(), mark.getRight(), mark.getCentreY()); g.fillPath (tri); }
            g.setFont (Theme::font (12.0f, true)); g.drawText (cell->name, c.withTrimmedLeft (c.getHeight()).withTrimmedRight (6.0f).withHeight (c.getHeight() * 0.55f), juce::Justification::bottomLeft, true);
            g.setFont (Theme::font (10.0f)); g.setColour (juce::Colours::white.withAlpha (0.7f));
            g.drawText (juce::String (juce::roundToInt (cell->length / app.song.barBeats())) + (juce::roundToInt (cell->length / app.song.barBeats()) == 1 ? " bar" : " bars"), c.withTrimmedLeft (c.getHeight()).withTrimmedRight (6.0f).withTrimmedTop (c.getHeight() * 0.55f), juce::Justification::topLeft);
            if (playing) for (auto& sg : app.liveSegs) if (sg.track == t.id && sg.scene == s && sg.start <= app.position() && sg.stop > app.position())
            {
                const double ph = std::fmod (app.position() - sg.start, juce::jmax (0.01, cell->length)) / juce::jmax (0.01, cell->length);
                g.setColour (juce::Colours::white.withAlpha (0.85f)); g.fillRect (c.getX() + 4.0f, c.getBottom() - 4.0f, (c.getWidth() - 8.0f) * (float) ph, 2.0f);
            }
        }
        auto sq = juce::Rectangle<float> ((float) getWidth() - stopW + 6.0f, (float) y + 12.0f, 24.0f, 24.0f);
        Theme::drawGlass (g, sq, 6.0f); g.setColour (Theme::text.withAlpha (0.85f)); g.fillRoundedRectangle (sq.reduced (8.0f), 1.5f);
        g.setColour (Theme::line); g.fillRect (0, y + rowH - 1, getWidth(), 1);
    }
    void timerCallback() override { if (isShowing()) repaint(); }
    void createCell (int trackId, int scene)
    {
        auto* t = app.song.track (trackId); if (t == nullptr) return;
        if (t->kind == Track::Audio)
        {
            if (auto* r = app.selectedRegion(); r != nullptr && r->isAudio()) { app.setCell (trackId, scene, *r); return; }
            chooser = std::make_shared<juce::FileChooser> ("Choose an audio file for the clip", juce::File::getSpecialLocation (juce::File::userMusicDirectory), Engine::audioFileWildcard());
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, trackId, scene] (const juce::FileChooser& fc)
            {
                auto f = fc.getResult(); if (! f.existsAsFile()) return;
                auto data = app.engine.audioData (f.getFullPathName()); if (data == nullptr) { AppState::showError ("Could not open the audio file", f.getFullPathName()); return; }
                Region r; r.name = f.getFileNameWithoutExtension(); r.file = f.getFullPathName(); r.durSec = data->seconds(); r.length = juce::jmax (0.25, app.song.map().beatAtSeconds (data->seconds()));
                const double bars = std::max (1.0, std::round (r.length / app.song.barBeats())); r.length = bars * app.song.barBeats();     // loops are whole bars
                app.setCell (trackId, scene, r);
            });
            return;
        }
        if (auto* r = app.selectedRegion(); r != nullptr && ! r->isAudio() && app.selTrack == trackId) { app.setCell (trackId, scene, *r); return; }     // the selected region of this track
        app.newEmptyCell (trackId, scene, 4);
    }
    void cellMenu (int trackId, int scene)
    {
        juce::PopupMenu m; const bool has = app.cellOf (trackId, scene) != nullptr;
        m.addItem (1, "Start", has); m.addSeparator(); m.addItem (2, "Rename...", has);
        juce::PopupMenu len; for (int b : { 1, 2, 4, 8, 16 }) len.addItem (100 + b, juce::String (b) + (b == 1 ? " bar" : " bars"), has);
        m.addSubMenu ("Length", len, has);
        juce::PopupMenu fa; static const char* const fn[] = { "None (Loop)", "Play the Next Clip", "Play the Previous Clip", "Play the First Clip", "Play a Random Clip", "Stop" };
        int curFollow = 0, curAfter = 1; if (auto* c = app.cellOf (trackId, scene)) { curFollow = c->follow; curAfter = c->followAfter; }
        for (int i = 0; i < 6; ++i) fa.addItem (200 + i, fn[i], has, curFollow == i);
        fa.addSeparator(); for (int n : { 1, 2, 4, 8 }) fa.addItem (300 + n, "After " + juce::String (n) + (n == 1 ? " time through" : " times through"), has && curFollow != 0, curAfter == n);
        m.addSubMenu ("Follow Action", fa, has);
        m.addItem (3, "Copy the Selected Region Here"); m.addItem (5, "Capture What I Just Played", app.song.track (trackId) != nullptr && app.song.track (trackId)->kind == Track::Instrument); m.addItem (4, "Delete", has);
        { const bool aud = app.song.track (trackId) != nullptr && app.song.track (trackId)->kind == Track::Audio; juce::PopupMenu rec; for (int b : { 1, 2, 4, 8 }) rec.addItem (400 + b, juce::String (b) + (b == 1 ? " bar" : " bars"), aud && ! app.cellRec.active); m.addSubMenu ("Record Audio Into Clip", rec, aud); }
        NativeMenu::show (m, juce::PopupMenu::Options().withMousePosition(), [this, trackId, scene] (int res)
        {
            if (res == 1) app.launchCell (trackId, scene);
            else if (res == 3) { if (auto* r = app.selectedRegion()) app.setCell (trackId, scene, *r); }
            else if (res >= 401 && res <= 408) app.startCellRecording (trackId, scene, res - 400);
            else if (res == 4) app.deleteCell (trackId, scene);
            else if (res == 5) { if (app.captureToCell (trackId, scene) == 0) AppState::showError ("Nothing to capture", "Play some notes on this instrument track first; the last notes you played are kept."); }
            else if (res >= 200 && res < 206) { if (auto* t = app.song.track (trackId)) for (auto& c : t->cells) if (c.scene == scene) { app.begin(); c.follow = res - 200; app.changed(); } }
            else if (res >= 301 && res <= 308) { if (auto* t = app.song.track (trackId)) for (auto& c : t->cells) if (c.scene == scene) { app.begin(); c.followAfter = res - 300; app.changed(); } }
            else if (res >= 100) { if (auto* t = app.song.track (trackId)) for (auto& c : t->cells) if (c.scene == scene) { app.begin(); c.length = (res - 100) * app.song.barBeats(); app.changed(); } }
            else if (res == 2)
            {
                auto* w = new juce::AlertWindow ("Rename clip", {}, juce::MessageBoxIconType::NoIcon);
                juce::String cur; if (auto* c = app.cellOf (trackId, scene)) cur = c->name;
                w->addTextEditor ("name", cur); w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey)); w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
                w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, trackId, scene] (int r) { if (r == 1) if (auto* t = app.song.track (trackId)) for (auto& c : t->cells) if (c.scene == scene) { app.begin(); c.name = w->getTextEditorContents ("name"); app.changed(); } delete w; }), false);
            }
        });
    }
    std::shared_ptr<juce::FileChooser> chooser;
};
