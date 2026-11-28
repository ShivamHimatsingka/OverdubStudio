#pragma once
#include "Accessible.h"
#include "TracksUI.h"

// ============================================================================
// Piano roll: the MIDI editor
// ============================================================================
namespace Roll
{
    constexpr int topPitch = 108, lowPitch = 21, rows = topPitch - lowPitch + 1, rowH = 18, keyW = 92, rulerH = 28, velH = 92;
    inline bool isBlackKey (int p) { const int k = ((p % 12) + 12) % 12; return k == 1 || k == 3 || k == 6 || k == 8 || k == 10; }
    inline juce::Colour velocityColour (int v)
    {
        // quiet notes are cool, loud notes are hot
        return juce::Colour::fromHSV (0.60f - 0.60f * juce::jlimit (0.0f, 1.0f, (float) v / 127.0f), 0.55f, 0.72f, 1.0f);
    }
}

class NoteGrid : public juce::Component
{
public:
    ProxyList<AccessibleProxy> noteProxies;
    juce::String a11ySig;
    /** An accessible item for each note of the region being edited (up to 400): its pitch, position, length and velocity. */
    void syncAccessibility()
    {
        auto* r = app.notesRegion();
        juce::String sig;
        if (r != nullptr) { sig << r->id << "|" << app.selNote << "|"; for (auto& n : r->notes) sig << n.id << n.pitch << (int) (n.start * 100) << (int) (n.length * 100) << n.velocity << ";"; }
        if (sig == a11ySig) return;
        a11ySig = sig;
        setTitle ("Notes"); setDescription (r != nullptr ? juce::String ((int) r->notes.size()) + " notes in " + r->name : juce::String ("No region selected"));
        const size_t n = r != nullptr ? (size_t) juce::jmin (400, (int) r->notes.size()) : 0;
        noteProxies.resize (*this, n);
        for (size_t k = 0; k < n; ++k)
        {
            const auto& note = r->notes[k]; const int id = note.id;
            AccessibleProxy::Spec s; s.title = app.noteWords (note); s.description = id == app.selNote ? "selected" : ""; s.role = juce::AccessibilityRole::row;
            s.press = [this, id] { app.selectNote (id, false); app.refresh(); };
            noteProxies.items[k]->apply (noteRect (note), std::move (s));
        }
    }

    NoteGrid (AppState& a, double& pixelsPerBeat) : app (a), ppb (pixelsPerBeat) {}

    void paint (juce::Graphics& g) override
    {
        auto clip = g.getClipBounds();
        g.fillAll (Theme::bg);
        Track* owner = nullptr;
        auto* r = app.song.region (app.editRegion, &owner);
        if (r == nullptr) return;
        const bool drums = owner->drums;
        for (int i = 0; i < Roll::rows; ++i)
        {
            const int p = Roll::topPitch - i, y = i * Roll::rowH;
            if (y > clip.getBottom() || y + Roll::rowH < clip.getY()) continue;
            if (drums) { g.setColour ((i & 1) ? juce::Colour (0xff17171b) : juce::Colour (0xff1a1a1f)); g.fillRect (clip.getX(), y, clip.getWidth(), Roll::rowH); }
            else { g.setColour (Roll::isBlackKey (p) ? juce::Colour (0xff111114) : juce::Colour (0xff1b1b20)); g.fillRect (clip.getX(), y, clip.getWidth(), Roll::rowH); }
            if (app.song.scaleIdx >= 0 && ! drums && Scales::contains (app.song.scaleIdx, app.song.key, p))
            {
                g.setColour (Theme::accent.withAlpha (((((p - app.song.key) % 12) + 12) % 12) == 0 ? 0.16f : 0.07f));
                g.fillRect (clip.getX(), y, clip.getWidth(), Roll::rowH);
            }
            g.setColour (p % 12 == 0 ? juce::Colour (0xff3a3a42) : juce::Colour (0xff222228));
            g.fillRect (clip.getX(), y + Roll::rowH - 1, clip.getWidth(), 1);
        }
        const auto tm = app.song.map();
        const double gr = app.grid;
        const double first = std::floor (clip.getX() / ppb / gr) * gr, lastB = clip.getRight() / ppb;
        for (double b = first; b <= lastB; b += gr)
        {
            const double absBeat = r->start + b;
            const bool isBar = std::abs (tm.barFloorBeat (absBeat + 1.0e-6) - absBeat) < 1.0e-4, isBeat = std::abs (std::fmod (absBeat + 1.0e-6, 1.0)) < 1.0e-4;
            if (! isBar && ! isBeat && gr * ppb < 7) continue;
            g.setColour (isBar ? juce::Colour (0xff5a5d68) : (isBeat ? juce::Colour (0xff343640) : juce::Colour (0xff26272e)));
            g.fillRect ((int) (b * ppb), clip.getY(), isBar ? 2 : 1, clip.getHeight());
        }
        const int endX = (int) (r->length * ppb);
        g.setColour (juce::Colours::black.withAlpha (0.38f)); g.fillRect (endX, clip.getY(), juce::jmax (0, clip.getRight() - endX), clip.getHeight());
        g.setColour (Theme::accent.withAlpha (0.6f)); g.fillRect (endX, clip.getY(), 1, clip.getHeight());

        for (auto& n : r->notes)
        {
            auto nr = noteRect (n);
            if (! nr.intersects (clip)) continue;
            const bool sel = app.noteSelected (n.id);
            const auto col = Roll::velocityColour (n.velocity);
            auto rf = nr.toFloat();
            rf = rf.reduced (0.5f, 1.0f);
            const auto base = sel ? col.brighter (0.35f) : col;
            g.setColour (base); g.fillRect (rf);                                                       // Logic's notes: a flat fill, a dark outline and a light line through the middle
            g.setColour (juce::Colours::black.withAlpha (0.65f)); g.drawRect (rf, 1.0f);
            if (rf.getWidth() > 10.0f) { g.setColour (juce::Colours::white.withAlpha (0.78f)); g.fillRect (rf.getX() + 4.0f, rf.getCentreY() - 0.75f, rf.getWidth() - 8.0f, 1.5f); }
            if (sel) { g.setColour (juce::Colours::white); g.drawRect (rf.reduced (0.5f), 1.5f); }
        }
        if (mode == Band)
        {
            g.setColour (Theme::accent.withAlpha (0.15f)); g.fillRect (band);
            g.setColour (Theme::accent); g.drawRect (band, 1);
        }
        const double px = app.position() - r->start;
        if (px >= 0) { g.setColour (juce::Colours::white); g.fillRect ((int) (px * ppb), clip.getY(), 1, clip.getHeight()); }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        mode = None; moved = false; created = false; copied = false;
        app.focusEditor = true;
        auto* r = app.notesRegion();
        if (r == nullptr) return;
        for (int k = (int) r->notes.size(); --k >= 0;)
        {
            auto& n = r->notes[(size_t) k];
            auto nr = noteRect (n);
            if (nr.contains (e.getPosition()))
            {
                if (e.mods.isShiftDown()) app.selectNote (n.id, true);
                else if (! app.noteSelected (n.id)) app.selectNote (n.id, false);
                else app.selNote = n.id;
                mode = e.x > nr.getRight() - 6 ? Resize : (e.x < nr.getX() + 5 && nr.getWidth() > 16 ? ResizeLeft : Move);
                dragId = n.id; pitch0 = n.pitch;
                origs.clear();
                for (auto& o : r->notes) if (app.noteSelected (o.id)) origs.push_back (o);
                app.lastVelocity = n.velocity;
                audition (n.pitch, n.velocity); app.refresh();
                return;
            }
        }
        const double b = e.x / ppb;
        const int pitch = Roll::topPitch - e.y / Roll::rowH;
        if (app.rollTool == 1 || e.mods.isCommandDown()) { createNote (*r, b, pitch); return; }
        if (! e.mods.isShiftDown()) app.clearNoteSelection();
        prior = app.selNotes;
        mode = Band; band = { e.x, e.y, 0, 0 };
        app.refresh();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (mode == None) return;
        auto* r = app.notesRegion();
        if (r == nullptr) return;
        if (mode == Band)
        {
            band = juce::Rectangle<int> (e.getMouseDownPosition(), e.getPosition());
            app.selNotes = prior;
            for (auto& n : r->notes) if (noteRect (n).intersects (band) && ! app.noteSelected (n.id)) app.selNotes.push_back (n.id);
            app.selNote = app.selNotes.empty() ? 0 : app.selNotes.back();
            repaint();
            return;
        }
        if (! moved)
        {
            if (e.getDistanceFromDragStart() < 3) return;
            moved = true; app.begin();
            if (mode == Move && e.mods.isAltDown())          // leave copies behind
            {
                for (auto o : origs) { o.id = app.song.newId(); r->notes.push_back (o); }
                copied = true;
            }
        }
        const double gr = app.grid, d = std::round (e.getDistanceFromDragStartX() / ppb / gr) * gr;
        const int dp = -(int) std::round ((double) e.getDistanceFromDragStartY() / Roll::rowH);
        for (auto& n : r->notes)
            for (auto& o : origs)
            {
                if (o.id != n.id) continue;
                if (mode == Resize)
                {
                    if (! (created && std::abs (e.getDistanceFromDragStartX()) < 4)) n.length = juce::jmax (gr * 0.5, o.length + d);
                }
                else if (mode == ResizeLeft)
                {
                    const double dd = juce::jlimit (-o.start, o.length - gr * 0.5, d);
                    n.start = o.start + dd; n.length = o.length - dd;
                }
                else
                {
                    n.start = juce::jmax (0.0, o.start + d);
                    n.pitch = juce::jlimit (Roll::lowPitch, Roll::topPitch, o.pitch + dp);
                }
            }
        if (mode == Move) { const int np = juce::jlimit (Roll::lowPitch, Roll::topPitch, pitch0 + dp); if (np != auditioned) audition (np, app.lastVelocity); }
        app.changed();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        stopAudition();
        if (mode == Resize || mode == ResizeLeft)
            if (auto* r = app.notesRegion()) for (auto& n : r->notes) if (n.id == dragId) app.lastNoteLength = n.length;
        if (mode == Move && moved)
            if (auto* r = app.notesRegion())          // notes dragged past the end make the region longer
            {
                double end = r->length;
                for (auto& n : r->notes) end = juce::jmax (end, n.start + n.length);
                if (end > r->length + 1.0e-6) { r->length = std::ceil (end / app.song.barBeats()) * app.song.barBeats(); app.song.fit (r->start + r->length, 2); app.changed(); }
            }
        const bool wasBand = mode == Band;
        mode = None; created = false;
        if (wasBand) app.refresh();
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (juce::Time::getMillisecondCounter() - createdAt < 450) return;
        auto* r = app.notesRegion();
        if (r == nullptr) return;
        for (int k = (int) r->notes.size(); --k >= 0;)
            if (noteRect (r->notes[(size_t) k]).contains (e.getPosition()))
            {
                app.begin(); r->notes.erase (r->notes.begin() + k); app.clearNoteSelection(); app.changed(); return;
            }
        createNote (*r, e.x / ppb, Roll::topPitch - e.y / Roll::rowH);
        mode = None;
    }

    juce::Rectangle<int> noteRect (const Note& n) const
    {
        return { (int) (n.start * ppb), (Roll::topPitch - n.pitch) * Roll::rowH + 1, juce::jmax (4, (int) (n.length * ppb) - 1), Roll::rowH - 2 };
    }

private:
    AppState& app; double& ppb;
    enum Mode { None, Move, Resize, ResizeLeft, Band } mode = None;
    bool moved = false, created = false, copied = false;
    int dragId = 0, pitch0 = 60, auditioned = -1, auditionTrack = 0;
    std::vector<Note> origs;
    std::vector<int> prior;
    juce::Rectangle<int> band;
    juce::uint32 createdAt = 0;

    void createNote (Region& r, double b, int pitch)
    {
        if (b < 0 || pitch < Roll::lowPitch || pitch > Roll::topPitch) return;
        app.begin();
        Note n { app.song.newId(), pitch, std::floor (b / app.grid) * app.grid, app.lastNoteLength, app.lastVelocity };
        r.notes.push_back (n);
        if (n.start + n.length > r.length) { r.length = std::ceil ((n.start + n.length) / app.song.barBeats()) * app.song.barBeats(); app.song.fit (r.start + r.length, 2); }
        mode = Resize; moved = true; created = true; createdAt = juce::Time::getMillisecondCounter();
        dragId = n.id; pitch0 = pitch; origs = { n };
        app.selectNote (n.id, false);
        audition (pitch, n.velocity); app.changed();
    }
    void audition (int pitch, int velocity)
    {
        stopAudition();
        Track* owner = nullptr;
        if (app.song.region (app.editRegion, &owner) == nullptr) return;
        if (auto* s = app.engine.source (owner->id)) { s->addLive (juce::MidiMessage::noteOn (s->channel(), pitch, (juce::uint8) juce::jlimit (1, 127, velocity))); auditioned = pitch; auditionTrack = owner->id; }
    }
    void stopAudition()
    {
        if (auditioned < 0) return;
        if (auto* s = app.engine.source (auditionTrack)) s->addLive (juce::MidiMessage::noteOff (s->channel(), auditioned));
        auditioned = -1;
    }
};

/** The lane under the notes: note velocities, or a controller (modulation, sustain, expression...), pitch bend or aftertouch. Draw with the mouse. */
class VelocityLane : public juce::Component
{
public:
    VelocityLane (AppState& a, double& pixelsPerBeat) : app (a), ppb (pixelsPerBeat) {}
    int scrollX = 0;
    int type = -1, number = 0;          // -1 = velocity, otherwise a CtrlEvent type and controller number

    void setMode (int t, int n) { type = t; number = n; repaint(); }
    int maxValue() const { return type == CtrlEvent::PitchBend ? 16383 : 127; }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::bg);
        g.setColour (Theme::line); g.fillRect (0, 0, getWidth(), 1);
        auto* r = app.song.region (app.editRegion);
        if (type >= 0)
        {
            g.setColour (juce::Colours::white.withAlpha (0.05f));
            for (int k = 1; k < 4; ++k) g.fillRect (0, yFor (maxValue() * k / 4), getWidth(), 1);
            if (type == CtrlEvent::PitchBend) { g.setColour (juce::Colours::white.withAlpha (0.2f)); g.fillRect (0, yFor (8192), getWidth(), 1); }
            if (r == nullptr || r->isAudio()) return;
            const auto col = juce::Colour (0xff6fb4ff);
            juce::Path p; bool first = true; int lastV = type == CtrlEvent::PitchBend ? 8192 : 0;
            juce::Array<std::pair<int, int>> pts;
            for (auto& c : r->ctrl) if (c.type == type && c.number == number) pts.add ({ (int) (c.beat * ppb) - scrollX, c.value });
            for (auto& pt : pts)
            {
                if (first) { p.startNewSubPath (0.0f, (float) yFor (lastV)); first = false; }
                p.lineTo ((float) pt.first, (float) yFor (lastV)); p.lineTo ((float) pt.first, (float) yFor (pt.second)); lastV = pt.second;
            }
            if (! first) { p.lineTo ((float) getWidth(), (float) yFor (lastV)); g.setColour (col.withAlpha (0.18f)); g.strokePath (p, juce::PathStrokeType (5.0f)); g.setColour (col); g.strokePath (p, juce::PathStrokeType (1.6f)); }
            for (auto& pt : pts) { g.setColour (juce::Colours::white); g.fillEllipse ((float) pt.first - 2.5f, (float) yFor (pt.second) - 2.5f, 5.0f, 5.0f); }
            if (shown >= 0) { g.setColour (Theme::text); g.setFont (Theme::font (10.0f, true)); g.drawText (juce::String (shown), getWidth() - 90, 3, 84, 12, juce::Justification::centredRight); }
            return;
        }
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        for (int v : { 32, 64, 96 }) g.fillRect (0, yFor (v), getWidth(), 1);
        if (r == nullptr) return;
        for (auto& n : r->notes)
        {
            const int x = (int) (n.start * ppb) - scrollX;
            if (x < -8 || x > getWidth()) continue;
            const bool sel = app.noteSelected (n.id);
            const auto col = Roll::velocityColour (n.velocity);
            const int y = yFor (n.velocity);
            g.setColour (col.withAlpha (sel ? 1.0f : 0.75f)); g.fillRect (x, y, 3, getHeight() - y);
            g.setColour (sel ? juce::Colours::white : col.brighter (0.4f)); g.fillEllipse ((float) x - 2.0f, (float) y - 3.0f, 7.0f, 7.0f);
        }
        if (shown > 0)
        {
            g.setColour (Theme::text); g.setFont (Theme::font (10.0f, true));
            g.drawText ("Velocity " + juce::String (shown), getWidth() - 110, 3, 104, 12, juce::Justification::centredRight);
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        app.focusEditor = true;
        if (app.notesRegion() == nullptr && type < 0) return;
        app.begin();
        lastX = e.x; lastV = valueAt (e.y);
        if (type < 0) { applyVelocity (e); return; }
        if (e.mods.isPopupMenu() || e.mods.isAltDown()) { erasing = true; eraseAt (e.x, e.x); return; }
        erasing = false;
        draw (e.x, e.x, lastV, lastV);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (type < 0) { applyVelocity (e); return; }
        if (erasing) { eraseAt (lastX, e.x); lastX = e.x; return; }
        const int v = valueAt (e.y);
        draw (lastX, e.x, lastV, v);
        lastX = e.x; lastV = v;
    }
    void mouseUp (const juce::MouseEvent&) override { shown = type < 0 ? 0 : -1; repaint(); }

private:
    AppState& app; double& ppb;
    int shown = 0, lastX = 0, lastV = 0;
    bool erasing = false;
    int yFor (int v) const { return 6 + (int) ((1.0f - (float) v / (float) (type < 0 ? 127 : maxValue())) * (float) (getHeight() - 8)); }
    int valueAt (int y) const { return juce::jlimit (type < 0 ? 1 : 0, type < 0 ? 127 : maxValue(), (int) std::round ((1.0f - (float) (y - 6) / (float) (getHeight() - 8)) * (float) (type < 0 ? 127 : maxValue()))); }

    /** Draws a line of controller values between two mouse positions, one event per grid step. */
    void draw (int xa, int xb, int va, int vb)
    {
        auto* r = app.song.region (app.editRegion);
        if (r == nullptr || r->isAudio()) return;
        const double step = juce::jmax (1.0 / 24.0, app.grid * 0.5);
        double a = (juce::jmin (xa, xb) + scrollX) / ppb, b = (juce::jmax (xa, xb) + scrollX) / ppb;
        const int vLeft = xa <= xb ? va : vb, vRight = xa <= xb ? vb : va;
        a = std::floor (a / step) * step; b = std::ceil (b / step) * step;
        if (a < 0) a = 0;
        app.eraseCtrl (r->id, type, number, a - step * 0.5, b + step * 0.5);
        for (double beat = a; beat <= b + 1.0e-9 && beat < r->length; beat += step)
        {
            const double f = b > a ? (beat - a) / (b - a) : 0.0;
            app.setCtrl (r->id, type, number, beat, juce::jlimit (0, maxValue(), (int) std::round (vLeft + (vRight - vLeft) * f)));
        }
        shown = vb;
        app.changed();
    }
    void eraseAt (int xa, int xb)
    {
        if (auto* r = app.song.region (app.editRegion))
        {
            app.eraseCtrl (r->id, type, number, (juce::jmin (xa, xb) + scrollX) / ppb - 0.1, (juce::jmax (xa, xb) + scrollX) / ppb + 0.1);
            app.changed();
        }
    }
    void applyVelocity (const juce::MouseEvent& e)
    {
        auto* r = app.notesRegion();
        if (r == nullptr) return;
        const int v = juce::jlimit (1, 127, (int) std::round ((1.0f - (float) (e.y - 6) / (float) (getHeight() - 8)) * 127.0f));
        bool any = false;
        for (auto& n : r->notes)
        {
            const int x = (int) (n.start * ppb) - scrollX;
            if (std::abs (x + 1 - e.x) > 5) continue;
            if (! app.selNotes.empty() && app.selNotes.size() > 1 && ! app.noteSelected (n.id)) continue;
            n.velocity = v; any = true;
        }
        if (any) { shown = v; app.lastVelocity = v; app.changed(); }
    }
};

/** Bar numbers above the notes. Click to move the playhead. */
class RollRuler : public juce::Component
{
public:
    RollRuler (AppState& a, double& pixelsPerBeat) : app (a), ppb (pixelsPerBeat) {}
    int scrollX = 0;
    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::panel2);
        auto* r = app.song.region (app.editRegion);
        if (r == nullptr) return;
        const auto tm = app.song.map();
        g.setFont (Theme::mono (10.0f));
        const double lastBeat = r->start + (scrollX + getWidth()) / ppb;
        for (int bar = tm.barAt (r->start - 1.0e-6) + (tm.barStart (tm.barAt (r->start)) < r->start - 1.0e-6 ? 1 : 0); tm.barStart (bar) < lastBeat; ++bar)
        {
            const double b = tm.barStart (bar);
            const int x = (int) ((b - r->start) * ppb) - scrollX;
            if (x < -40) continue;
            g.setColour (juce::Colour (0xff4a4d57)); g.fillRect (x, 6, 1, getHeight() - 6);
            g.setColour (Theme::dim); g.drawText (juce::String (bar + 1), x + 4, 2, 40, getHeight() - 3, juce::Justification::centredLeft);
        }
        const float px = (float) ((app.position() - r->start) * ppb) - scrollX;
        juce::Path tri; tri.addTriangle (px - 5, 8, px + 5, 8, px, 16);
        g.setColour (juce::Colours::white); g.fillPath (tri);
        g.setColour (Theme::line); g.fillRect (0, getHeight() - 1, getWidth(), 1);
    }
    void mouseDown (const juce::MouseEvent& e) override { mouseDrag (e); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (auto* r = app.song.region (app.editRegion)) app.locate (r->start + std::round ((e.x + scrollX) / ppb / app.grid) * app.grid);
    }
private:
    AppState& app; double& ppb;
};

class PianoKeys : public juce::Component
{
public:
    explicit PianoKeys (AppState& a) : app (a) {}
    int scrollY = 0;

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff17171b));
        Track* owner = nullptr;
        app.song.region (app.editRegion, &owner);
        drumsShown = owner != nullptr && owner->drums;
        std::array<bool, 128> lit {};
        if (auto* r = app.song.region (app.editRegion)) for (auto& n : r->notes) if (app.noteSelected (n.id)) lit[(size_t) juce::jlimit (0, 127, n.pitch)] = true;
        const float w = (float) getWidth() - 2.0f;
        if (drumsShown)
        {
            for (int i = 0; i < Roll::rows; ++i)
            {
                const int p = Roll::topPitch - i, y = i * Roll::rowH - scrollY;
                if (y > getHeight() || y + Roll::rowH < 0 || DrumMap::name (p)[0] == 0) continue;
                const bool hot = p == down || lit[(size_t) p];
                g.setColour (hot ? Theme::accent : juce::Colour (0xff2a2a30)); g.fillRoundedRectangle (4.0f, (float) y + 1.0f, w - 6.0f, (float) Roll::rowH - 2.0f, 4.0f);
                g.setColour (hot ? juce::Colours::white : Theme::text); g.setFont (Theme::font (10.5f));
                g.drawText (DrumMap::name (p), 10, y, getWidth() - 20, Roll::rowH, juce::Justification::centredLeft, true);
            }
            return;
        }
        // white keys first (one gradient strip per semitone row, so a key looks continuous), then the black keys on top
        for (int i = 0; i < Roll::rows; ++i)
        {
            const int p = Roll::topPitch - i, y = i * Roll::rowH - scrollY;
            if (y > getHeight() || y + Roll::rowH < 0 || Roll::isBlackKey (p)) continue;
            const bool hot = p == down || lit[(size_t) p];
            g.setGradientFill (juce::ColourGradient (hot ? Theme::accent.brighter (0.2f) : juce::Colour (0xfff7f7f9), 0, (float) y, hot ? Theme::accent : juce::Colour (0xffdcdde2), (float) getWidth(), 0, false));
            g.fillRect (0, y, getWidth() - 1, Roll::rowH);
            const bool aboveBlack = Roll::isBlackKey (p + 1), belowBlack = Roll::isBlackKey (p - 1);
            if (! aboveBlack || ! belowBlack || p % 12 == 0 || p % 12 == 5)   // a line between two white keys
            {
                g.setColour (juce::Colour (0xffa9abb4)); g.fillRect (0, y + Roll::rowH - 1, getWidth() - 1, 1);
            }
            if (p % 12 == 0)
            {
                g.setColour (hot ? juce::Colours::white : juce::Colour (0xff4a4d57)); g.setFont (Theme::font (10.5f, true));
                g.drawText (juce::MidiMessage::getMidiNoteName (p, true, true, 3), 0, y, getWidth() - 7, Roll::rowH, juce::Justification::centredRight);
            }
        }
        for (int i = 0; i < Roll::rows; ++i)
        {
            const int p = Roll::topPitch - i, y = i * Roll::rowH - scrollY;
            if (y > getHeight() || y + Roll::rowH < 0 || ! Roll::isBlackKey (p)) continue;
            const bool hot = p == down || lit[(size_t) p];
            auto k = juce::Rectangle<float> (-6.0f, (float) y + 1.0f, w * 0.62f + 6.0f, (float) Roll::rowH - 2.0f);
            g.setGradientFill (juce::ColourGradient (hot ? Theme::accent.brighter (0.2f) : juce::Colour (0xff4a4b54), k.getX(), k.getY(), hot ? Theme::accent.darker (0.2f) : juce::Colour (0xff141417), k.getRight(), k.getY(), false));
            g.fillRoundedRectangle (k, 3.5f);
            g.setColour (juce::Colours::white.withAlpha (0.18f)); g.drawLine (k.getX() + 8.0f, k.getY() + 0.8f, k.getRight() - 3.0f, k.getY() + 0.8f, 1.0f);
        }
        g.setColour (juce::Colour (0xff060607)); g.fillRect (getWidth() - 1, 0, 1, getHeight());
    }
    void mouseDown (const juce::MouseEvent& e) override { down = Roll::topPitch - (e.y + scrollY) / Roll::rowH; app.liveNoteOn (down, 100); repaint(); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        const int p = Roll::topPitch - (e.y + scrollY) / Roll::rowH;
        if (p != down) { app.liveNoteOff (down); down = p; app.liveNoteOn (down, 100); repaint(); }
    }
    void mouseUp (const juce::MouseEvent&) override { app.liveNoteOff (down); down = -1; repaint(); }

private:
    AppState& app; int down = -1; bool drumsShown = false;
};

// ============================================================================
// Comp editor: shown for audio regions that come from loop recording (takes)
// ============================================================================
class CompEditor : public juce::Component
{
public:
    explicit CompEditor (AppState& a) : app (a)
    {
        addAndMakeVisible (deleteBtn); Theme::noFocus (deleteBtn);
        deleteBtn.onClick = [this] { if (trackId != 0) app.deleteTakes (trackId, group); };
    }

    /** The take group of the selected region, if it has one. */
    static bool groupOf (AppState& app, int& trackId, int& group)
    {
        Track* owner = nullptr;
        auto* r = app.song.region (app.selRegion, &owner);
        if (r == nullptr || ! r->isAudio() || r->takeGroup == 0) return false;
        trackId = owner->id; group = r->takeGroup;
        return true;
    }

    void sync()
    {
        trackId = 0; group = 0; takes.clear(); pieces.clear();
        if (! groupOf (app, trackId, group)) { repaint(); return; }
        auto* t = app.song.track (trackId);
        b0 = 1.0e9; b1 = -1.0e9;
        const auto m = app.song.map();
        for (auto& r : t->regions)
        {
            if (r.takeGroup != group || ! r.isAudio()) continue;
            (r.isTake ? takes : pieces).push_back (r);
            const double e = m.beatAtSeconds (m.secondsAtBeat (r.start) + r.durSec);
            b0 = juce::jmin (b0, r.start); b1 = juce::jmax (b1, e);
        }
        std::sort (takes.begin(), takes.end(), [] (const Region& x, const Region& y) { return x.takeIndex < y.takeIndex; });
        if (b1 <= b0) b1 = b0 + 1;
        repaint();
    }

    void resized() override { deleteBtn.setBounds (getWidth() - 190, 4, 180, 22); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::panel);
        g.setColour (Theme::panel2); g.fillRect (0, 0, getWidth(), 30);
        g.setColour (Theme::line); g.fillRect (0, 29, getWidth(), 1);
        g.setColour (Theme::text); g.setFont (Theme::font (12.0f, true));
        auto* t = app.song.track (trackId);
        g.drawText (t != nullptr ? "Comp   |   " + t->name + "   |   " + juce::String ((int) takes.size()) + " takes" : juce::String ("Select a comped region"), 12, 0, getWidth() - 220, 30, juce::Justification::centredLeft, true);
        if (t == nullptr || takes.empty()) return;
        g.setColour (Theme::dim); g.setFont (Theme::font (10.5f));
        g.drawText ("Drag across a take to play it there. Click a take's name to play all of it.", getWidth() - 560, 0, 360, 30, juce::Justification::centredRight, true);
        const auto m = app.song.map();
        auto laneRect = [this] (int row) { return juce::Rectangle<int> (labelW, topH + row * (laneH + 4), getWidth() - labelW - 12, laneH); };
        // the comp
        auto cr = laneRect (0);
        g.setColour (juce::Colour (0xff0e0e11)); g.fillRoundedRectangle (cr.toFloat(), 4.0f);
        g.setColour (Theme::accent); g.setFont (Theme::font (11.0f, true));
        g.drawText ("COMP", 10, cr.getY(), labelW - 14, laneH, juce::Justification::centredLeft);
        for (auto& p : pieces)
        {
            const auto pr = pieceRect (p, cr, m);
            const int src = sourceTake (p, m);
            const auto col = Theme::track (src + 1);
            g.setColour (col.withAlpha (0.55f)); g.fillRoundedRectangle (pr.toFloat(), 3.0f);
            paintWave (g, p, pr, col.brighter (0.5f), m);
            g.setColour (col); g.drawRoundedRectangle (pr.toFloat(), 3.0f, 1.0f);
            g.setColour (juce::Colours::white); g.setFont (Theme::font (10.0f, true));
            g.drawText (src > 0 ? "Take " + juce::String (src) : juce::String(), pr.reduced (4, 1), juce::Justification::topLeft, true);
        }
        // the takes
        for (size_t k = 0; k < takes.size(); ++k)
        {
            auto lr = laneRect ((int) k + 1);
            const auto col = Theme::track ((int) takes[k].takeIndex);
            g.setColour (Theme::bg); g.fillRoundedRectangle (lr.toFloat(), 4.0f);
            g.setColour (col); g.fillRoundedRectangle (juce::Rectangle<float> (6.0f, (float) lr.getY() + 6.0f, 4.0f, (float) laneH - 12.0f), 2.0f);
            g.setColour (Theme::text); g.setFont (Theme::font (11.0f, true));
            g.drawText ("Take " + juce::String (takes[k].takeIndex), 16, lr.getY(), labelW - 20, laneH, juce::Justification::centredLeft);
            const auto pr = pieceRect (takes[k], lr, m);
            g.setColour (col.withAlpha (0.18f)); g.fillRoundedRectangle (pr.toFloat(), 3.0f);
            paintWave (g, takes[k], pr, col.brighter (0.3f), m);
        }
        if (dragLane > 0)
        {
            auto lr = laneRect (dragLane);
            const int xa = juce::jmin (dragX0, dragX1), xb = juce::jmax (dragX0, dragX1);
            g.setColour (Theme::accent.withAlpha (0.25f)); g.fillRect (xa, lr.getY(), xb - xa, lr.getHeight());
            g.setColour (Theme::accent); g.drawRect (xa, lr.getY(), xb - xa, lr.getHeight(), 1);
        }
        const float px = (float) beatToX ((float) app.position());
        if (px >= labelW && px <= getWidth()) { g.setColour (juce::Colours::white); g.fillRect (px, (float) topH, 1.0f, (float) getHeight() - (float) topH); }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        dragLane = 0;
        const int row = (e.y - topH) / (laneH + 4);
        if (row == 0) { app.locate (xToBeat (e.x)); return; }
        if (row >= 1 && row <= (int) takes.size())
        {
            if (e.x < labelW) { app.activateTake (trackId, group, takes[(size_t) row - 1].takeIndex); return; }
            dragLane = row; dragX0 = dragX1 = e.x;
        }
    }
    void mouseDrag (const juce::MouseEvent& e) override { if (dragLane > 0) { dragX1 = juce::jlimit (labelW, getWidth() - 12, e.x); repaint(); } }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragLane <= 0) return;
        const int lane = dragLane; dragLane = 0;
        if (std::abs (dragX1 - dragX0) < 4) { repaint(); return; }
        const double a = std::round (xToBeat (juce::jmin (dragX0, dragX1)) * 4.0) / 4.0, b = std::round (xToBeat (juce::jmax (dragX0, dragX1)) * 4.0) / 4.0;
        app.compSwipe (trackId, group, takes[(size_t) lane - 1].takeIndex, a, b);
    }

private:
    AppState& app;
    juce::TextButton deleteBtn { "Delete the Other Takes" };
    int trackId = 0, group = 0, dragLane = 0, dragX0 = 0, dragX1 = 0;
    double b0 = 0, b1 = 1;
    std::vector<Region> takes, pieces;
    static constexpr int labelW = 86, topH = 38, laneH = 46;

    double xToBeat (int x) const { return b0 + (double) (x - labelW) / (double) juce::jmax (1, getWidth() - labelW - 12) * (b1 - b0); }
    double beatToX (double beat) const { return labelW + (beat - b0) / (b1 - b0) * (getWidth() - labelW - 12); }
    juce::Rectangle<int> pieceRect (const Region& r, juce::Rectangle<int> lane, const TempoMap& m) const
    {
        const double e = m.beatAtSeconds (m.secondsAtBeat (r.start) + r.durSec);
        const int x0 = (int) beatToX (r.start), x1 = (int) beatToX (e);
        return { x0, lane.getY() + 2, juce::jmax (2, x1 - x0), lane.getHeight() - 4 };
    }
    /** Which take a piece of the comp comes from (matched by file and position in the file; 0 if it was edited into something else). */
    int sourceTake (const Region& p, const TempoMap& m) const
    {
        for (auto& t : takes)
        {
            if (t.file != p.file) continue;
            const double expected = t.offset + (m.secondsAtBeat (p.start) - m.secondsAtBeat (t.start));
            if (std::abs (expected - p.offset) < 0.03) return t.takeIndex;
        }
        return 0;
    }
    void paintWave (juce::Graphics& g, const Region& r, juce::Rectangle<int> area, juce::Colour col, const TempoMap& m)
    {
        auto data = app.engine.audioData (r.file);
        if (data == nullptr || ! data->peaksReady.load() || data->peaks.empty()) return;
        const double startSec = m.secondsAtBeat (r.start);
        const float mid = (float) area.getCentreY(), half = (float) area.getHeight() * 0.5f - 2.0f;
        g.setColour (col);
        for (int x = area.getX(); x < area.getRight(); ++x)
        {
            const double t0 = r.offset + m.secondsAtBeat (xToBeat (x)) - startSec, t1 = r.offset + m.secondsAtBeat (xToBeat (x + 1)) - startSec;
            const int a = (int) (t0 * data->sr / AudioData::peakStep), b = juce::jmax (a + 1, (int) (t1 * data->sr / AudioData::peakStep));
            if (a < 0 || a >= (int) data->peaks.size()) continue;
            float pk = 0;
            for (int i = a; i < juce::jmin ((int) data->peaks.size(), b); ++i) pk = juce::jmax (pk, data->peaks[(size_t) i]);
            const float h = juce::jmax (0.5f, juce::jmin (1.0f, pk) * half);
            g.fillRect ((float) x, mid - h, 1.0f, h * 2.0f);
        }
    }
};

// ============================================================================
// Step sequencer for drum regions: one row per drum, one cell per 1/16 step
// ============================================================================
namespace Steps
{
    constexpr int labelW = 200, cellW = 40, rowH = 49, headH = 24;
    /** Logic colours the drum rows by family: kicks magenta, snares and claps orange, hats and cymbals teal, toms purple. */
    inline juce::Colour rowColour (const juce::String& label)
    {
        const auto l = label.toLowerCase();
        if (l.contains ("kick")) return juce::Colour (0xffe21fc3);
        if (l.contains ("snare") || l.contains ("clap") || l.contains ("rim") || l.contains ("stick")) return juce::Colour (0xffe8860e);
        if (l.contains ("hat") || l.contains ("cymbal") || l.contains ("crash") || l.contains ("ride")) return juce::Colour (0xff10cfd0);
        if (l.contains ("tom")) return juce::Colour (0xff9a43ee);
        return juce::Colour (0xff3b8ff0);
    }
}

class StepLabels : public juce::Component
{
public:
    explicit StepLabels (AppState& a) : app (a) {}
    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff3d3d3d));
        g.setColour (juce::Colour (0xff474747)); g.fillRect (0, 0, getWidth(), Steps::headH);
        for (int i = 0; i < DrumMap::numRows; ++i)
        {
            const int y = Steps::headH + i * Steps::rowH - scrollY;
            if (y + Steps::rowH < 0 || y > getHeight()) continue;
            g.setColour (i % 2 == 0 ? juce::Colour (0xff434343) : juce::Colour (0xff3d3d3d)); g.fillRect (0, y, getWidth(), Steps::rowH);
            g.setColour (juce::Colour (0xff2c2c2c)); g.fillRect (0, y + Steps::rowH - 1, getWidth(), 1);
            const auto col = Steps::rowColour (DrumMap::rows[i].label);
            g.setColour (col); g.fillEllipse (22.0f, (float) y + 7.0f, 34.0f, 34.0f);
            g.setColour (juce::Colours::white.withAlpha (0.9f)); g.fillEllipse (33.0f, (float) y + 18.0f, 12.0f, 12.0f);
            g.setColour (juce::Colour (0xfff2f2f2)); g.setFont (Theme::font (15.0f));
            g.drawText (DrumMap::rows[i].label, 64, y + 5, getWidth() - 150, 20, juce::Justification::centredLeft, true);
            auto ms = juce::Rectangle<float> (64.0f, (float) y + 27.0f, 40.0f, 16.0f);
            Theme::drawBevelButton (g, ms, juce::Colour (0xff585858), false, 3.5f);
            g.setColour (juce::Colour (0xff2c2c2c)); g.fillRect (ms.getCentreX() - 0.4f, ms.getY() + 2.0f, 0.8f, ms.getHeight() - 4.0f);
            g.setColour (juce::Colour (0xfff0f0f0)); g.setFont (Theme::font (12.0f)); g.drawText ("M", ms.withWidth (20.0f).toNearestInt(), juce::Justification::centred); g.drawText ("S", ms.withLeft (ms.getX() + 20.0f).toNearestInt(), juce::Justification::centred);
            g.setColour (Theme::dim); g.setFont (Theme::font (13.0f)); g.drawText ("On/Off", getWidth() - 74, y + 5, 66, 20, juce::Justification::centredRight);
        }
        g.setColour (Theme::line); g.fillRect (getWidth() - 1, 0, 1, getHeight());
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const int i = (e.y + scrollY - Steps::headH) / Steps::rowH;
        if (i >= 0 && i < DrumMap::numRows) { app.liveNoteOn (DrumMap::rows[i].pitch, 100); juce::Timer::callAfterDelay (150, [this, p = DrumMap::rows[i].pitch] { app.liveNoteOff (p); }); }
    }
    int scrollY = 0;
private:
    AppState& app;
};

class StepGrid : public juce::Component
{
public:
    explicit StepGrid (AppState& a) : app (a) {}

    int numSteps() const { auto* r = app.song.region (app.editRegion); return r != nullptr ? juce::jmax (4, (int) std::lround (r->length * 4.0)) : 16; }
    int contentWidth() const { return numSteps() * Steps::cellW; }
    int contentHeight() const { return Steps::headH + DrumMap::numRows * Steps::rowH; }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff2c2c2c));
        auto* r = app.song.region (app.editRegion);
        if (r == nullptr) return;
        const int steps = numSteps();
        const double barBeats = app.song.barBeats();
        for (int s = 0; s < steps; ++s)
        {
            const int x = s * Steps::cellW;
            const bool beat = s % 4 == 0, bar = std::fmod (s * 0.25, barBeats) < 1.0e-6;
            if (bar) { g.setColour (juce::Colours::white.withAlpha (0.18f)); g.fillRect (x, Steps::headH, 1, getHeight()); }
            if (beat) { g.setColour (Theme::dim); g.setFont (Theme::mono (9.5f)); g.drawText (bar ? juce::String ((int) (s * 0.25 / barBeats) + 1) : juce::String (), x + 3, 0, 40, Steps::headH, juce::Justification::centredLeft); }
        }
        g.setColour (Theme::line); g.fillRect (0, Steps::headH - 1, getWidth(), 1);
        for (int i = 0; i < DrumMap::numRows; ++i)
        {
            const int y = Steps::headH + i * Steps::rowH;
            const auto rc = Steps::rowColour (DrumMap::rows[i].label);
            for (int s = 0; s < steps; ++s)
            {
                juce::Rectangle<float> off ((float) s * Steps::cellW + 1.0f, (float) y + 2.0f, Steps::cellW - 2.0f, Steps::rowH - 4.0f);
                g.setColour ((s / 4) % 2 == 0 ? juce::Colour (0xff211e3f) : juce::Colour (0xff1b1936)); g.fillRoundedRectangle (off, 4.0f); juce::ignoreUnused (rc);
            }
            for (auto& n : r->notes)
            {
                if (n.pitch != DrumMap::rows[i].pitch) continue;
                const int s = (int) std::lround (n.start * 4.0);
                if (s < 0 || s >= steps) continue;
                juce::Rectangle<float> cell ((float) s * Steps::cellW + 1.0f, (float) y + 2.0f, Steps::cellW - 2.0f, Steps::rowH - 4.0f);
                g.setColour (rc.interpolatedWith (juce::Colour (0xff141416), 0.35f * (1.0f - (float) n.velocity / 127.0f))); g.fillRoundedRectangle (cell, 3.0f);
            }
        }
        const double px = app.position() - r->start;
        if (px >= 0 && px < r->length) { g.setColour (juce::Colours::white); g.fillRect ((int) (px * 4.0 * Steps::cellW), 0, 1, getHeight()); }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        app.focusEditor = true;
        auto* r = app.song.region (app.editRegion);
        if (r == nullptr || r->isAudio() || r->player != 0) return;
        const int s = e.x / Steps::cellW, row = (e.y - Steps::headH) / Steps::rowH;
        if (s < 0 || s >= numSteps() || row < 0 || row >= DrumMap::numRows) return;
        app.begin();
        const int pitch = DrumMap::rows[row].pitch;
        int found = -1;
        for (int k = 0; k < (int) r->notes.size(); ++k) if (r->notes[(size_t) k].pitch == pitch && std::lround (r->notes[(size_t) k].start * 4.0) == s) found = k;
        paintOn = found < 0;
        if (found >= 0)
        {
            if (e.mods.isShiftDown())                       // shift-click cycles soft, medium, loud
            {
                auto& n = r->notes[(size_t) found];
                n.velocity = n.velocity < 80 ? 100 : (n.velocity < 115 ? 127 : 64);
                paintOn = true; app.changed(); repaint(); return;
            }
            r->notes.erase (r->notes.begin() + found);
        }
        else
        {
            r->notes.push_back ({ app.song.newId(), pitch, s * 0.25, 0.25, app.lastVelocity });
            app.liveNoteOn (pitch, app.lastVelocity); juce::Timer::callAfterDelay (120, [this, pitch] { app.liveNoteOff (pitch); });
        }
        lastCell = { s, row };
        app.changed();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        auto* r = app.song.region (app.editRegion);
        if (r == nullptr || r->isAudio() || r->player != 0) return;
        const int s = e.x / Steps::cellW, row = (e.y - Steps::headH) / Steps::rowH;
        if (s < 0 || s >= numSteps() || row < 0 || row >= DrumMap::numRows || (s == lastCell.first && row == lastCell.second)) return;
        lastCell = { s, row };
        const int pitch = DrumMap::rows[row].pitch;
        int found = -1;
        for (int k = 0; k < (int) r->notes.size(); ++k) if (r->notes[(size_t) k].pitch == pitch && std::lround (r->notes[(size_t) k].start * 4.0) == s) found = k;
        if (paintOn && found < 0) r->notes.push_back ({ app.song.newId(), pitch, s * 0.25, 0.25, app.lastVelocity });
        else if (! paintOn && found >= 0) r->notes.erase (r->notes.begin() + found);
        app.changed();
    }

private:
    AppState& app;
    bool paintOn = true;
    std::pair<int, int> lastCell { -1, -1 };
};

/** The piano roll's left panel, as in Logic: Time Quantize (grid, strength, swing), Scale Quantize and the velocity of new notes. */
class RollPanel : public juce::Component
{
public:
    explicit RollPanel (AppState& a) : app (a)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &gridBox, &qBtn, &strength, &swing, &rootBox, &scaleBox, &qBtn2, &snapBox, &vel }) { addAndMakeVisible (c); Theme::noFocus (*c); }
        static const char* const g[] = { "1/4 Note", "1/8 Note", "1/16 Note", "1/32 Note", "1/8 Triplet", "1/16 Triplet" };
        for (int i = 0; i < 6; ++i) gridBox.addItem (g[i], i + 1);
        gridBox.setSelectedId (3, juce::dontSendNotification);
        gridBox.onChange = [this] { static const double v[] = { 1.0, 0.5, 0.25, 0.125, 1.0 / 3.0, 1.0 / 6.0 }; app.grid = v[juce::jlimit (0, 5, gridBox.getSelectedId() - 1)]; };
        qBtn.onClick = [this] { app.quantizeNotes (app.quantStrength / 100.0, app.quantSwing); };
        for (auto* sl : { &strength, &swing, &vel }) { sl->setSliderStyle (juce::Slider::LinearHorizontal); sl->setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0); sl->getProperties().set ("panelSlider", true); }
        strength.setRange (0, 100, 1); strength.setValue (100, juce::dontSendNotification); strength.onValueChange = [this] { app.quantStrength = (int) strength.getValue(); repaint(); };
        swing.setRange (0, 100, 1); swing.setValue (50, juce::dontSendNotification); swing.onValueChange = [this] { app.quantSwing = (int) swing.getValue(); repaint(); };
        vel.setRange (1, 127, 1); vel.setValue (app.lastVelocity, juce::dontSendNotification); vel.onValueChange = [this] { app.lastVelocity = (int) vel.getValue(); repaint(); };
        rootBox.addItem ("Off", 1); for (int k = 0; k < 12; ++k) rootBox.addItem (Chords::noteNames[k], k + 2);
        rootBox.setSelectedId (1, juce::dontSendNotification);
        for (int i = 0; i < Scales::count; ++i) scaleBox.addItem (Scales::list[i].name, i + 1);
        scaleBox.setSelectedId (1, juce::dontSendNotification);
        qBtn2.onClick = [this] { if (rootBox.getSelectedId() > 1) app.quantizeToScale (rootBox.getSelectedId() - 2, scaleBox.getSelectedId() - 1); };
        snapBox.onClick = [this] { if (snapBox.getToggleState() && rootBox.getSelectedId() > 1) { app.begin(); app.song.scaleIdx = scaleBox.getSelectedId() - 1; app.song.key = rootBox.getSelectedId() - 2; app.changed(); } };
        for (auto* b : { &qBtn, &qBtn2 }) b->setColour (juce::TextButton::buttonColourId, Theme::raised.withAlpha (0.99f));
        startTimerHz (4);
    }
    ~RollPanel() override { stopTimer(); }
    void resized() override
    {
        gridBox.setBounds (20, 34, 156, 20); qBtn.setBounds (184, 34, 34, 20);
        strength.setBounds (20, 84, 198, 20); swing.setBounds (20, 133, 198, 20);
        rootBox.setBounds (20, 204, 54, 20); scaleBox.setBounds (80, 204, 96, 20); qBtn2.setBounds (184, 204, 34, 20);
        snapBox.setBounds (24, 232, 190, 20);
        vel.setBounds (20, 296, 198, 20);
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::panel);
        g.setColour (Theme::line); g.fillRect (0, 0, getWidth(), 1);
        auto head = [&g] (const char* t, int y) { g.setColour (juce::Colour (0xffd0d0d0)); g.setFont (Theme::font (14.0f)); g.drawText (t, 20, y, 160, 20, juce::Justification::centredLeft); };
        auto val = [&g] (int v, int y) { g.setColour (juce::Colour (0xffc0c0c0)); g.setFont (Theme::font (14.0f)); g.drawText (juce::String (v), 150, y, 68, 20, juce::Justification::centredRight); };
        head ("Time Quantize (classic)", 10); head ("Strength", 58); val (app.quantStrength, 58); head ("Swing", 108); val (app.quantSwing, 108);
        g.setColour (Theme::line); g.fillRect (0, 168, getWidth(), 1);
        head ("Scale Quantize", 178);
        g.setColour (Theme::line); g.fillRect (0, 268, getWidth(), 1);
        head ("Velocity", 272); val (app.lastVelocity, 272);
    }
    void timerCallback() { if (std::abs (vel.getValue() - app.lastVelocity) > 0.5 && ! vel.isMouseButtonDown()) vel.setValue (app.lastVelocity, juce::dontSendNotification); }
private:
    struct T : juce::Timer { void timerCallback() override {} };
    void startTimerHz (int) { tm.owner = this; tm.startTimerHz (4); }
    void stopTimer() { tm.stopTimer(); }
    struct Tick : juce::Timer { RollPanel* owner = nullptr; void timerCallback() override { if (owner) owner->timerCallback(); } } tm;
    AppState& app;
    OverdubCombo gridBox, rootBox, scaleBox; juce::TextButton qBtn { "Q" }, qBtn2 { "Q" }; juce::Slider strength, swing, vel; juce::ToggleButton snapBox { "Snap To Scale" };
};

class PianoRoll : public juce::Component, private juce::Timer
{
public:
    explicit PianoRoll (AppState& a) : app (a), keys (a), grid (a, ppb), velocityLane (a, ppb), velocityLane2 (a, ppb), ruler (a, ppb), stepGrid (a), stepLabels (a)
    {
        addChildComponent (stepViewport); addChildComponent (stepLabels); addAndMakeVisible (rollPanel); addAndMakeVisible (scaleBox); addAndMakeVisible (stepBtn);
        Theme::noFocus (scaleBox); Theme::noFocus (stepBtn);
        stepViewport.setViewedComponent (&stepGrid, false);
        stepViewport.setScrollBarsShown (true, true);
        stepViewport.onScroll = [this] { stepLabels.scrollY = stepViewport.getViewPositionY(); stepLabels.repaint(); };
        stepBtn.setClickingTogglesState (true);
        stepBtn.onClick = [this] { app.stepView = stepBtn.getToggleState(); app.refresh(); };
        scaleBox.addItem ("Scale: Off", 1);
        for (int i = 0; i < Scales::count; ++i) scaleBox.addItem (Scales::list[i].name, i + 2);
        scaleBox.setSelectedId (1, juce::dontSendNotification);
        scaleBox.onChange = [this] { app.begin(); app.song.scaleIdx = scaleBox.getSelectedId() - 2; app.changed(); };
        for (auto* c : std::initializer_list<juce::Component*> { &keys, &viewport, &velocityLane, &velocityLane2, &ruler, &gridBox, &functions, &pointer, &pencil, &zoom, &velocity, &laneBox, &laneBox2, &laneToggle })
            addAndMakeVisible (c);
        Theme::noFocus (laneBox);
        laneBox.addItem ("Velocity", 1); laneBox.addItem ("Modulation (CC 1)", 2); laneBox.addItem ("Volume (CC 7)", 3); laneBox.addItem ("Pan (CC 10)", 4); laneBox.addItem ("Expression (CC 11)", 5);
        laneBox.addItem ("Sustain (CC 64)", 6); laneBox.addItem ("Pitch Bend", 7); laneBox.addItem ("Aftertouch", 8); laneBox.addItem ("Other Controller...", 9);
        laneBox.setSelectedId (1, juce::dontSendNotification);
        laneBox.onChange = [this] { applyLane (velocityLane, laneBox); };
        for (int i = 1; i <= laneBox.getNumItems(); ++i) laneBox2.addItem (laneBox.getItemText (i - 1), i);
        laneBox2.setSelectedId (2, juce::dontSendNotification); velocityLane2.setMode (CtrlEvent::CC, 1);
        laneBox2.onChange = [this] { applyLane (velocityLane2, laneBox2); };
        Theme::noFocus (laneBox2); Theme::noFocus (laneToggle);
        laneToggle.setTooltip ("Show a second controller lane under the first"); laneBox2.setTooltip ("What the second lane edits");
        laneToggle.onClick = [this] { lane2On = ! lane2On; laneToggle.setButtonText (lane2On ? "- Lane" : "+ Lane"); resized(); };
        for (auto* c : std::initializer_list<juce::Component*> { &gridBox, &functions, &pointer, &pencil, &zoom, &velocity }) Theme::noFocus (*c);
        viewport.setViewedComponent (&grid, false);
        viewport.onScroll = [this]
        {
            keys.scrollY = viewport.getViewPositionY(); ruler.scrollX = velocityLane.scrollX = velocityLane2.scrollX = viewport.getViewPositionX();
            keys.repaint(); ruler.repaint(); velocityLane.repaint();
        };
        static const char* const gridNames[7] = { "Grid: 1/16", "Grid: 1/8", "Grid: 1/4", "Grid: 1/32", "Grid: 1/8 triplet", "Grid: 1/16 triplet", "Grid: 1/64" };
        for (int i = 0; i < 7; ++i) gridBox.addItem (gridNames[i], i + 1);
        gridBox.setSelectedId (1, juce::dontSendNotification);
        gridBox.onChange = [this]
        {
            static const double grids[7] = { 0.25, 0.5, 1.0, 0.125, 1.0 / 3.0, 1.0 / 6.0, 0.0625 };
            app.grid = grids[juce::jlimit (0, 6, gridBox.getSelectedId() - 1)];
            grid.repaint();
        };
        pointer.setClickingTogglesState (true); pencil.setClickingTogglesState (true);
        pointer.setRadioGroupId (71); pencil.setRadioGroupId (71);
        pointer.setConnectedEdges (juce::Button::ConnectedOnRight); pencil.setConnectedEdges (juce::Button::ConnectedOnLeft);
        pointer.setToggleState (true, juce::dontSendNotification);
        pointer.onClick = [this] { app.rollTool = 0; };
        pencil.onClick = [this] { app.rollTool = 1; };
        functions.onClick = [this] { functionsMenu(); };
        velocity.setSliderStyle (juce::Slider::LinearBar); velocity.setRange (1, 127, 1);
        velocity.setColour (juce::Slider::trackColourId, juce::Colour (0xff2f6fcf));
        velocity.textFromValueFunction = [] (double v) { return "Velocity " + juce::String ((int) v); };
        velocity.onDragStart = [this] { app.begin(); };
        velocity.onValueChange = [this]
        {
            app.lastVelocity = (int) velocity.getValue();
            if (auto* r = app.notesRegion()) { bool any = false; for (auto& n : r->notes) if (app.noteSelected (n.id)) { n.velocity = app.lastVelocity; any = true; } if (any) app.changed(); }
        };
        zoom.setSliderStyle (juce::Slider::LinearHorizontal); zoom.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        zoom.setRange (16.0, 260.0); zoom.setSkewFactorFromMidPoint (80.0); zoom.setValue (ppb, juce::dontSendNotification);
        zoom.onValueChange = [this] { ppb = zoom.getValue(); sync(); };
        startTimerHz (30);
    }

    void syncAccessibility() { grid.syncAccessibility(); }

    void sync()
    {
        Track* owner = nullptr;
        auto* r = app.song.region (app.editRegion, &owner);
        grid.setSize (juce::jmax (viewport.getWidth(), r != nullptr ? (int) (r->length * ppb) + 240 : 0), Roll::rows * Roll::rowH);
        if (r != nullptr && shown != r->id)
        {
            shown = r->id;
            double sum = 0; for (auto& n : r->notes) sum += n.pitch;
            const double centre = r->notes.empty() ? 60.0 : sum / (double) r->notes.size();
            viewport.setViewPosition (0, juce::jmax (0, (int) ((Roll::topPitch - centre) * Roll::rowH) - viewport.getHeight() / 2));
        }
        if (r == nullptr) shown = 0;
        const int selected = (int) app.selNotes.size();
        info = r != nullptr ? r->name + "   |   " + owner->name + "   |   " + juce::String ((int) r->notes.size()) + " notes" + (selected > 0 ? ",  " + juce::String (selected) + " selected" : juce::String())
                            : juce::String();
        const bool has = r != nullptr;
        const bool drums = has && owner != nullptr && owner->drums, stepMode = drums && app.stepView && r->player == 0;
        stepBtn.setVisible (drums); stepBtn.setToggleState (app.stepView, juce::dontSendNotification);
        scaleBox.setSelectedId (app.song.scaleIdx + 2, juce::dontSendNotification);
        viewport.setVisible (has && ! stepMode); keys.setVisible (has && ! stepMode); velocityLane.setVisible (has && ! stepMode); velocityLane2.setVisible (has && ! stepMode && lane2On); laneBox2.setVisible (has && ! stepMode && lane2On); laneToggle.setVisible (has && ! stepMode); ruler.setVisible (has && ! stepMode);
        laneBox.setVisible (! stepMode); stepViewport.setVisible (stepMode); stepLabels.setVisible (stepMode);
        if (stepMode) { stepGrid.setSize (stepGrid.contentWidth(), stepGrid.contentHeight()); stepLabels.repaint(); stepGrid.repaint(); }
        if (has && ! velocity.isMouseButtonDown())
            for (auto& n : r->notes) if (n.id == app.selNote) { velocity.setValue (n.velocity, juce::dontSendNotification); velocity.updateText(); }
        pointer.setToggleState (app.rollTool == 0, juce::dontSendNotification); pencil.setToggleState (app.rollTool == 1, juce::dontSendNotification);
        grid.repaint(); keys.repaint(); velocityLane.repaint(); ruler.repaint(); repaint();
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto bar = r.removeFromTop (30).reduced (8, 4);
        zoom.setBounds (bar.removeFromRight (100)); bar.removeFromRight (8);
        gridBox.setBounds (bar.removeFromRight (132)); bar.removeFromRight (8);
        scaleBox.setBounds (bar.removeFromRight (140)); bar.removeFromRight (8);
        stepBtn.setBounds (bar.removeFromRight (56)); bar.removeFromRight (8);
        velocity.setBounds (bar.removeFromRight (116)); bar.removeFromRight (8);
        pencil.setBounds (bar.removeFromRight (58)); pointer.setBounds (bar.removeFromRight (58)); bar.removeFromRight (8);
        functions.setBounds (bar.removeFromRight (86)); bar.removeFromRight (8);
        infoRect = bar;
        rollPanel.setVisible (r.getWidth() > 760);
        if (rollPanel.isVisible()) rollPanel.setBounds (r.removeFromLeft (238));
        auto left = r.removeFromLeft (Roll::keyW);
        ruler.setBounds (r.removeFromTop (Roll::rulerH));
        left.removeFromTop (Roll::rulerH);
        const int laneH = lane2On ? juce::jmax (46, juce::jmin (Roll::velH, (r.getHeight() - Roll::rulerH) / 4)) : Roll::velH;
        auto vel2 = lane2On ? r.removeFromBottom (laneH) : juce::Rectangle<int>();
        auto vel = r.removeFromBottom (laneH);
        auto lab2 = lane2On ? left.removeFromBottom (laneH) : juce::Rectangle<int>();
        velLabel = left.removeFromBottom (laneH);
        laneBox.setBounds (velLabel.reduced (3, 4).withHeight (22).withX (velLabel.getX() + 3).withWidth (Roll::keyW - 6));
        laneToggle.setBounds (velLabel.reduced (3, 4).withY (velLabel.getY() + 30).withHeight (20).withX (velLabel.getX() + 3).withWidth (Roll::keyW - 6));
        if (lane2On) { laneBox2.setBounds (lab2.reduced (3, 4).withHeight (22).withX (lab2.getX() + 3).withWidth (Roll::keyW - 6)); velocityLane2.setBounds (vel2.withTrimmedRight (viewport.getScrollBarThickness())); }
        velocityLane.setBounds (vel.withTrimmedRight (viewport.getScrollBarThickness()));
        keys.setBounds (left.withTrimmedBottom (viewport.getScrollBarThickness()));
        viewport.setBounds (r);
        stepLabels.setBounds (getLocalBounds().withTrimmedTop (30).removeFromLeft (Steps::labelW).withTrimmedBottom (stepViewport.getScrollBarThickness()));
        stepViewport.setBounds (getLocalBounds().withTrimmedTop (30).withTrimmedLeft (Steps::labelW));
        sync();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::panel);
        g.setColour (Theme::panel2); g.fillRect (0, 0, getWidth(), 30);
        g.setColour (Theme::line); g.fillRect (0, 29, getWidth(), 1);
        g.setColour (Theme::dim); g.setFont (Theme::font (11.5f));
        g.drawText (info, infoRect, juce::Justification::centredLeft, true);
        if (app.song.region (app.editRegion) == nullptr)
        {
            g.setColour (Theme::dim); g.setFont (Theme::font (13.0f));
            g.drawFittedText ("Click a region in the tracks area to edit its notes here.\nDouble-click an empty spot in a lane to create a region.",
                              getLocalBounds().withTrimmedTop (30), juce::Justification::centred, 3);
            return;
        }
        g.setColour (Theme::bg); g.fillRect (velLabel);
    }

private:
    AppState& app;
    double ppb = 64;
    PianoKeys keys; NoteGrid grid; VelocityLane velocityLane; RollRuler ruler; SyncViewport viewport;
    StepGrid stepGrid; StepLabels stepLabels; SyncViewport stepViewport;
    OverdubCombo scaleBox;
    juce::TextButton stepBtn { "Steps" };
    OverdubCombo gridBox, laneBox, laneBox2;
    juce::TextButton laneToggle { "+ Lane" };
    VelocityLane velocityLane2;
    bool lane2On = false;
    int customCc = 74;
    void applyLane (VelocityLane& lane, juce::ComboBox& box)
    {
        static const int ccs[] = { 0, 1, 7, 10, 11, 64 };
        const int id = box.getSelectedId();
        auto* laneP = &lane;
        if (id == 1) lane.setMode (-1, 0);
        else if (id <= 6) lane.setMode (CtrlEvent::CC, ccs[id - 1]);
        else if (id == 7) lane.setMode (CtrlEvent::PitchBend, 0);
        else if (id == 8) lane.setMode (CtrlEvent::ChannelPressure, 0);
        else
        {
            auto* w = new juce::AlertWindow ("Controller", "Controller number (0 to 127)", juce::MessageBoxIconType::NoIcon);
            w->addTextEditor ("n", juce::String (customCc));
            w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey)); w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, laneP] (int res) { if (res == 1) { customCc = juce::jlimit (0, 127, w->getTextEditorContents ("n").getIntValue()); laneP->setMode (CtrlEvent::CC, customCc); } }), true);
        }
        repaint();
    }
    juce::TextButton functions { "Functions" }, pointer { "Pointer" }, pencil { "Pencil" };
    juce::Slider zoom, velocity;
    juce::String info; juce::Rectangle<int> infoRect, velLabel; RollPanel rollPanel { app };
    int shown = 0, lastX = -1;

    void functionsMenu()
    {
        juce::PopupMenu m, vel;
        const bool sel = ! app.selNotes.empty();
        const juce::String scope = sel ? " Selected Notes" : " All Notes";
        m.addItem (1, "Select All  (Cmd+A)");
        m.addSeparator();
        m.addItem (2, "Quantize" + scope + "  (Q)");
        m.addItem (3, "Quantize 50%");
        m.addItem (4, "Force Legato");
        m.addItem (5, "Humanize");
        m.addSeparator();
        m.addItem (6, "Transpose Up an Octave  (Shift+Option+Up)", sel); m.addItem (7, "Transpose Down an Octave  (Shift+Option+Down)", sel);
        m.addItem (8, "Double the Length (half speed)"); m.addItem (9, "Halve the Length (double speed)");
        for (int v : { 127, 112, 96, 80, 64, 48, 32 }) vel.addItem (100 + v, juce::String (v));
        m.addSubMenu ("Set Velocity", vel);
        m.addSeparator();
        m.addItem (10, "Copy  (Cmd+C)", sel); m.addItem (11, "Paste at Playhead  (Cmd+V)");
        m.addItem (12, "Delete Duplicates"); m.addItem (13, "Delete  (Delete)", sel);
        m.addSeparator();
        juce::PopupMenu swing;
        for (int p : { 54, 58, 62, 66, 70 }) swing.addItem (200 + p, juce::String (p) + " %");
        m.addSubMenu ("Swing", swing);
        m.addItem (14, "Constrain to Scale", app.song.scaleIdx >= 0);
        m.addItem (15, "Find the Key of These Notes");
        m.addItem (16, "Extract Groove from This Region");
        m.addItem (17, "Apply the Extracted Groove", app.groove.valid);
        m.addSeparator();
        m.addItem (20, "Humanize (timing and velocity)"); m.addItem (21, "Legato (each note lasts until the next)");
        m.addItem (22, "Reverse in Time"); m.addItem (23, "Invert Pitches");
        auto* state = &app;
        NativeMenu::show (m, juce::PopupMenu::Options().withTargetComponent (functions), [state] (int r)
        {
            state->focusEditor = true;
            switch (r)
            {
                case 1: state->selectAllNotes(); break;
                case 2: state->quantizeNotes (1.0); break;
                case 3: state->quantizeNotes (0.5); break;
                case 4: state->legatoNotes(); break;
                case 5: state->humanizeNotes(); break;
                case 6: state->nudgeNotes (0, 12); break;
                case 7: state->nudgeNotes (0, -12); break;
                case 8: state->scaleNoteLengths (2.0); break;
                case 9: state->scaleNoteLengths (0.5); break;
                case 10: state->copyNotes(); break;
                case 11: state->pasteNotes(); break;
                case 12: state->deleteDuplicateNotes(); break;
                case 13: state->deleteNotes(); break;
                case 14: state->constrainToScale(); break;
                case 15: if (! state->detectKeyFromNotes()) AppState::showError ("No notes", "There are no notes to find a key from."); break;
                case 16: if (! state->extractGroove()) AppState::showError ("Not enough notes", "A groove needs at least 8 notes in the region."); break;
                case 17: state->applyGroove (1.0); break;
                case 20: state->humanizeNotes (0.03, 8); break;
                case 21: state->legatoNotes(); break;
                case 22: state->reverseNotesInTime(); break;
                case 23: state->invertNotePitches(); break;
                default: if (r > 250) state->swingNotes (r - 200); else if (r > 100) state->setNoteVelocities (r - 100); break;
            }
        });
    }

    void timerCallback() override
    {
        if (! isShowing()) return;
        if (auto* r = app.song.region (app.editRegion))
        {
            const int x = (int) ((app.position() - r->start) * ppb);
            if (x != lastX)
            {
                grid.repaint (lastX - 2, 0, 5, grid.getHeight()); grid.repaint (x - 2, 0, 5, grid.getHeight());
                ruler.repaint(); lastX = x;
                if (app.isPlaying() && x >= 0 && x < grid.getWidth())
                {
                    const int vx = viewport.getViewPositionX(), vw = viewport.getViewWidth();
                    if (x < vx || x > vx + vw - 30) viewport.setViewPosition (juce::jmax (0, x - 30), viewport.getViewPositionY());
                }
            }
        }
    }
};

