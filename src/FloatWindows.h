#pragma once
// The floating windows and editors of Logic's Window menu: Transport, Event and Region Inspector floats, MIDI Transform, Step Editor, Audio File Editor and Smart Tempo Editor.

namespace Floaters
{
    inline juce::TextEditor* makeField (juce::Component& parent, const juce::String& restrict = {})
    { auto* e = new juce::TextEditor(); e->setMultiLine (false); if (restrict.isNotEmpty()) e->setInputRestrictions (12, restrict); parent.addAndMakeVisible (e); return e; }

    class Window : public juce::DocumentWindow
    {
    public:
        Window (const juce::String& title, juce::Component* content, bool onTop, std::function<void()> closed) : juce::DocumentWindow (title, juce::Colour (0xff2b2b2d), juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton), onClosed (std::move (closed))
        { setUsingNativeTitleBar (true); setContentOwned (content, true); setAlwaysOnTop (onTop); centreWithSize (getWidth(), getHeight()); setResizable (false, false); setVisible (true); }
        void closeButtonPressed() override { if (onClosed) onClosed(); }
        std::function<void()> onClosed;
    };

    /** Transport buttons and the position, in a small window that stays on top. */
    class TransportFloat : public juce::Component, private juce::Timer
    {
    public:
        explicit TransportFloat (AppState& a) : app (a)
        {
            setSize (360, 92);
            auto add = [this] (juce::TextButton& b, const char* t, std::function<void()> f) { b.setButtonText (t); b.onClick = std::move (f); addAndMakeVisible (b); };
            add (rew, "|<", [this] { app.locate (0); }); add (play, "Play", [this] { app.togglePlay(); }); add (stop, "Stop", [this] { app.stop(); }); add (rec, "Rec", [this] { app.toggleRecord(); });
            add (cyc, "Cycle", [this] { app.begin(); app.song.cycleOn = ! app.song.cycleOn; app.changed(); }); add (met, "Click", [this] { app.begin(); app.song.metronome = ! app.song.metronome; app.changed(); });
            startTimerHz (15);
        }
        void resized() override { auto r = getLocalBounds().reduced (10).withTrimmedTop (34); const int w = r.getWidth() / 6; for (auto* b : { &rew, &play, &stop, &rec, &cyc, &met }) b->setBounds (r.removeFromLeft (w).reduced (2)); }
        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colour (0xff2b2b2d)); const auto m = app.song.map(); const double beat = app.position(); const int bar = m.barAt (beat) + 1; const double inBar = beat - m.barStart (bar - 1);
            g.setColour (juce::Colour (0xff0e0e0f)); g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (10, 8).withHeight (30), 5.0f);
            const double sec = m.secondsAtBeat (beat); g.setColour (juce::Colour (0xffb1fcb2)); g.setFont (juce::FontOptions (20.0f, juce::Font::bold));
            g.drawText (juce::String (bar) + "." + juce::String ((int) inBar + 1) + "." + juce::String ((int) ((inBar - std::floor (inBar)) * 960.0) + 1) + "   " + juce::String::formatted ("%d:%02d.%03d", (int) sec / 60, (int) sec % 60, (int) ((sec - std::floor (sec)) * 1000)), 14, 8, getWidth() - 28, 30, juce::Justification::centred);
        }
    private:
        void timerCallback() override { play.setToggleState (app.isPlaying(), juce::dontSendNotification); rec.setToggleState (app.recording, juce::dontSendNotification); cyc.setToggleState (app.song.cycleOn, juce::dontSendNotification); met.setToggleState (app.song.metronome, juce::dontSendNotification); repaint(); }
        AppState& app; juce::TextButton rew, play, stop, rec, cyc, met;
    };

    /** The selected note (or audio region): position, length, pitch and velocity, editable. */
    class EventFloat : public juce::Component, private juce::Timer
    {
    public:
        explicit EventFloat (AppState& a) : app (a)
        {
            const char* names[] = { "Position (beats)", "Length (beats)", "Pitch", "Velocity" };
            for (int i = 0; i < 4; ++i) { f[i].reset (makeField (*this, i < 2 ? "0123456789." : "0123456789")); f[i]->onReturnKey = [this, i] { apply (i); }; f[i]->onFocusLost = [this, i] { apply (i); }; labels[i] = names[i]; }
            setSize (300, 176); startTimerHz (8);
        }
        void resized() override { for (int i = 0; i < 4; ++i) if (f[i] != nullptr) f[i]->setBounds (150, 14 + i * 36, getWidth() - 166, 26); }
        void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xffececec)); g.setColour (juce::Colour (0xff222222)); g.setFont (juce::FontOptions (13.0f)); for (int i = 0; i < 4; ++i) g.drawText (labels[i], 16, 14 + i * 36, 130, 26, juce::Justification::centredLeft); if (! has) { g.setColour (juce::Colour (0xff77777a)); g.drawText ("No note selected", getLocalBounds().withTrimmedTop (150), juce::Justification::centred); } }
    private:
        Note* note() { auto* r = app.notesRegion(); if (r == nullptr) return nullptr; for (auto& n : r->notes) if (n.id == app.selNote) return &n; return nullptr; }
        void apply (int i)
        {
            auto* n = note(); if (n == nullptr) return; app.begin(); const auto t = f[i]->getText();
            if (i == 0) n->start = juce::jmax (0.0, t.getDoubleValue()); else if (i == 1) n->length = juce::jmax (0.01, t.getDoubleValue()); else if (i == 2) n->pitch = juce::jlimit (0, 127, t.getIntValue()); else n->velocity = juce::jlimit (1, 127, t.getIntValue());
            app.changed();
        }
        void timerCallback() override
        {
            auto* n = note(); has = n != nullptr; for (int i = 0; i < 4; ++i) f[i]->setEnabled (has);
            if (n != nullptr && lastId != n->id + (int) (n->start * 1000) + n->pitch * 7 + n->velocity + (int) (n->length * 1000)) { lastId = n->id + (int) (n->start * 1000) + n->pitch * 7 + n->velocity + (int) (n->length * 1000); if (! f[0]->hasKeyboardFocus (true) && ! f[1]->hasKeyboardFocus (true) && ! f[2]->hasKeyboardFocus (true) && ! f[3]->hasKeyboardFocus (true)) { f[0]->setText (juce::String (n->start, 3), false); f[1]->setText (juce::String (n->length, 3), false); f[2]->setText (juce::String (n->pitch), false); f[3]->setText (juce::String (n->velocity), false); } }
            if (n == nullptr) for (int i = 0; i < 4; ++i) f[i]->setText ({}, false); repaint();
        }
        AppState& app; std::unique_ptr<juce::TextEditor> f[4]; juce::String labels[4]; bool has = false; int lastId = -1;
    };

    /** The selected region's settings. */
    class RegionFloat : public juce::Component, private juce::Timer
    {
    public:
        explicit RegionFloat (AppState& a) : app (a)
        {
            name.reset (makeField (*this)); start.reset (makeField (*this, "0123456789.")); length.reset (makeField (*this, "0123456789.")); trans.reset (makeField (*this, "-0123456789")); vel.reset (makeField (*this, "-0123456789"));
            name->onReturnKey = name->onFocusLost = [this] { edit ([&] (Region& r) { if (name->getText().isNotEmpty()) r.name = name->getText(); }); };
            start->onReturnKey = start->onFocusLost = [this] { edit ([&] (Region& r) { r.start = juce::jmax (0.0, start->getText().getDoubleValue()); }); };
            length->onReturnKey = length->onFocusLost = [this] { edit ([&] (Region& r) { r.length = juce::jmax (0.05, length->getText().getDoubleValue()); }); };
            trans->onReturnKey = trans->onFocusLost = [this] { edit ([&] (Region& r) { r.transpose = juce::jlimit (-48, 48, trans->getText().getIntValue()); }); };
            vel->onReturnKey = vel->onFocusLost = [this] { edit ([&] (Region& r) { r.velocity = juce::jlimit (-100, 100, vel->getText().getIntValue()); }); };
            loop.setButtonText ("Loop"); mute.setButtonText ("Mute"); addAndMakeVisible (loop); addAndMakeVisible (mute);
            loop.onClick = [this] { edit ([&] (Region& r) { r.loop = loop.getToggleState(); }); }; mute.onClick = [this] { edit ([&] (Region& r) { r.mute = mute.getToggleState(); }); };
            setSize (320, 300); startTimerHz (8);
        }
        void resized() override { int y = 14; for (auto* e : { name.get(), start.get(), length.get(), trans.get(), vel.get() }) { if (e == nullptr) continue; e->setBounds (140, y, getWidth() - 156, 26); y += 36; } loop.setBounds (16, y + 6, 120, 24); mute.setBounds (150, y + 6, 120, 24); }
        void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xffececec)); g.setColour (juce::Colour (0xff222222)); g.setFont (juce::FontOptions (13.0f)); const char* l[] = { "Name", "Start (beats)", "Length (beats)", "Transpose", "Velocity" }; for (int i = 0; i < 5; ++i) g.drawText (l[i], 16, 14 + i * 36, 120, 26, juce::Justification::centredLeft); if (app.selectedRegion() == nullptr) { g.setColour (juce::Colour (0xff77777a)); g.drawText ("No region selected", getLocalBounds().withTrimmedTop (240), juce::Justification::centred); } }
    private:
        template <class F> void edit (F f) { if (auto* r = app.selectedRegion()) { app.begin(); f (*r); app.changed(); } }
        void timerCallback() override
        {
            auto* r = app.selectedRegion(); const bool has = r != nullptr; for (auto* e : { name.get(), start.get(), length.get(), trans.get(), vel.get() }) e->setEnabled (has); loop.setEnabled (has); mute.setEnabled (has);
            if (! has) return; const int sig = r->id * 31 + (int) (r->start * 100) + (int) (r->length * 100) + r->transpose * 7 + r->velocity + (r->loop ? 3 : 0) + (r->mute ? 5 : 0) + r->name.hashCode(); if (sig == last) return; last = sig;
            auto focus = [this] { for (auto* e : { name.get(), start.get(), length.get(), trans.get(), vel.get() }) if (e->hasKeyboardFocus (true)) return true; return false; }; if (focus()) return;
            name->setText (r->name, false); start->setText (juce::String (r->start, 3), false); length->setText (juce::String (r->length, 3), false); trans->setText (juce::String (r->transpose), false); vel->setText (juce::String (r->velocity), false); loop.setToggleState (r->loop, juce::dontSendNotification); mute.setToggleState (r->mute, juce::dontSendNotification);
        }
        AppState& app; std::unique_ptr<juce::TextEditor> name, start, length, trans, vel; juce::ToggleButton loop, mute; int last = 0;
    };

    /** MIDI Transform: pick the notes by a condition, then change them. */
    class MidiTransform : public juce::Component
    {
    public:
        explicit MidiTransform (AppState& a) : app (a)
        {
            const char* names[] = { "Pitch from", "Pitch to", "Velocity from", "Velocity to", "Amount" };
            int init[] = { 0, 127, 1, 127, 0 }; for (int i = 0; i < 5; ++i) { f[i].reset (makeField (*this, "-0123456789.")); f[i]->setText (juce::String (init[i]), false); labels[i] = names[i]; }
            scope.addItem ("Selected notes", 1); scope.addItem ("All notes of the region", 2); scope.setSelectedId (2); addAndMakeVisible (scope);
            op.addItem ("Transpose (semitones)", 1); op.addItem ("Velocity: add", 2); op.addItem ("Velocity: scale (%)", 3); op.addItem ("Velocity: set", 4); op.addItem ("Velocity: randomise (+-)", 5); op.addItem ("Length: scale (%)", 6); op.addItem ("Length: set (beats)", 7);
            op.addItem ("Position: shift (beats)", 8); op.addItem ("Position: randomise (+- beats)", 9); op.addItem ("Quantise to grid (beats)", 10); op.addItem ("Delete the notes", 11); op.addItem ("Invert pitches around a pitch", 12); op.setSelectedId (1); addAndMakeVisible (op);
            apply.setButtonText ("Apply"); apply.onClick = [this] { run(); }; addAndMakeVisible (apply); addAndMakeVisible (status);
            setSize (420, 430);
        }
        int lastCount = 0;
        void resized() override { if (f[4] == nullptr) return; scope.setBounds (150, 14, getWidth() - 166, 26); int y = 58; for (int i = 0; i < 4; ++i) { f[i]->setBounds (150, y, getWidth() - 166, 26); y += 36; } op.setBounds (150, y + 10, getWidth() - 166, 26); f[4]->setBounds (150, y + 50, getWidth() - 166, 26); apply.setBounds (getWidth() - 130, getHeight() - 52, 110, 32); status.setBounds (16, getHeight() - 52, getWidth() - 160, 32); }
        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colour (0xffececec)); g.setColour (juce::Colour (0xff222222)); g.setFont (juce::FontOptions (13.0f)); g.drawText ("Apply to", 16, 14, 130, 26, juce::Justification::centredLeft);
            for (int i = 0; i < 4; ++i) g.drawText (labels[i], 16, 58 + i * 36, 130, 26, juce::Justification::centredLeft); g.drawText ("Operation", 16, 212, 130, 26, juce::Justification::centredLeft); g.drawText ("Amount / value", 16, 252, 130, 26, juce::Justification::centredLeft);
            g.setColour (juce::Colour (0xff6b6b6e)); g.drawText ("Only notes inside both ranges are changed.", 16, 300, getWidth() - 32, 20, juce::Justification::centredLeft);
        }
        int apply_ (Region& r)
        {
            const int p0 = f[0]->getText().getIntValue(), p1 = f[1]->getText().getIntValue(), v0 = f[2]->getText().getIntValue(), v1 = f[3]->getText().getIntValue(); const double amt = f[4]->getText().getDoubleValue(); const int o = op.getSelectedId();
            juce::Random rnd; int n = 0; const bool sel = scope.getSelectedId() == 1; std::vector<int> del;
            for (auto& nt : r.notes)
            {
                if (sel && std::find (app.selNotes.begin(), app.selNotes.end(), nt.id) == app.selNotes.end()) continue; if (nt.pitch < p0 || nt.pitch > p1 || nt.velocity < v0 || nt.velocity > v1) continue; ++n;
                switch (o)
                {
                    case 1: nt.pitch = juce::jlimit (0, 127, nt.pitch + (int) std::round (amt)); break; case 2: nt.velocity = juce::jlimit (1, 127, nt.velocity + (int) std::round (amt)); break;
                    case 3: nt.velocity = juce::jlimit (1, 127, (int) std::round (nt.velocity * amt / 100.0)); break; case 4: nt.velocity = juce::jlimit (1, 127, (int) std::round (amt)); break;
                    case 5: nt.velocity = juce::jlimit (1, 127, nt.velocity + (int) std::round ((rnd.nextDouble() * 2 - 1) * amt)); break; case 6: nt.length = juce::jmax (0.01, nt.length * amt / 100.0); break; case 7: nt.length = juce::jmax (0.01, amt); break;
                    case 8: nt.start = juce::jmax (0.0, nt.start + amt); break; case 9: nt.start = juce::jmax (0.0, nt.start + (rnd.nextDouble() * 2 - 1) * amt); break;
                    case 10: if (amt > 0) nt.start = std::round (nt.start / amt) * amt; break; case 11: del.push_back (nt.id); break; case 12: nt.pitch = juce::jlimit (0, 127, (int) std::round (2 * amt - nt.pitch)); break; default: break;
                }
            }
            if (! del.empty()) std::erase_if (r.notes, [&] (const Note& x) { return std::find (del.begin(), del.end(), x.id) != del.end(); });
            return n;
        }
    private:
        void run() { auto* r = app.notesRegion(); if (r == nullptr) { status.setText ("Select a MIDI region first.", juce::dontSendNotification); return; } app.begin(); const int n = apply_ (*r); app.changed(); status.setText (juce::String (n) + (n == 1 ? " note changed." : " notes changed."), juce::dontSendNotification); }
        AppState& app; std::unique_ptr<juce::TextEditor> f[5]; juce::String labels[5]; OverdubCombo scope, op; juce::TextButton apply; juce::Label status;
    };

    /** Step Editor: a grid of the region's pitches against the steps of one grid division; click a cell for a note, drag up or down for its velocity. */
    class StepEditor : public juce::Component, private juce::Timer
    {
    public:
        explicit StepEditor (AppState& a) : app (a) { setSize (760, 460); grid.addItem ("1/4", 1); grid.addItem ("1/8", 2); grid.addItem ("1/16", 3); grid.addItem ("1/32", 4); grid.setSelectedId (3); addAndMakeVisible (grid); grid.onChange = [this] { repaint(); }; startTimerHz (10); }
        double step() const { return grid.getSelectedId() == 1 ? 1.0 : grid.getSelectedId() == 2 ? 0.5 : grid.getSelectedId() == 3 ? 0.25 : 0.125; }
        void resized() override { grid.setBounds (getWidth() - 110, 8, 98, 24); }
        std::vector<int> pitches() { std::set<int> s; if (auto* r = app.notesRegion()) for (auto& n : r->notes) s.insert (n.pitch); for (int p : extra) s.insert (p); std::vector<int> v (s.rbegin(), s.rend()); if (v.empty()) for (int p = 72; p >= 60; --p) v.push_back (p); return v; }
        juce::Rectangle<int> cellArea() const { return getLocalBounds().withTrimmedTop (40).withTrimmedLeft (60).reduced (6); }
        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colour (0xff1c1c1e)); auto* r = app.notesRegion(); g.setColour (juce::Colours::white); g.setFont (juce::FontOptions (13.0f)); g.drawText (r != nullptr ? r->name + " - click a cell to add or remove a note, drag to set the velocity" : juce::String ("Select a MIDI region"), 12, 8, getWidth() - 140, 24, juce::Justification::centredLeft);
            if (r == nullptr) return; const auto ps = pitches(); auto a = cellArea(); const int cols = juce::jmax (1, (int) std::round (r->length / step())); const float cw = (float) a.getWidth() / (float) cols, rh = (float) a.getHeight() / (float) ps.size();
            static const char* const nn[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            for (size_t i = 0; i < ps.size(); ++i)
            {
                const float y = (float) a.getY() + (float) i * rh; g.setColour (juce::Colour (0xffb1b1b5)); g.setFont (juce::FontOptions (11.0f)); g.drawText (juce::String (nn[ps[i] % 12]) + juce::String (ps[i] / 12 - 1), 6, (int) y, 52, (int) rh, juce::Justification::centredRight);
                for (int c = 0; c < cols; ++c)
                {
                    auto cell = juce::Rectangle<float> ((float) a.getX() + (float) c * cw, y, cw, rh).reduced (1.0f); const bool beat = std::fmod (c * step(), 1.0) < 1.0e-6; g.setColour (beat ? juce::Colour (0xff3a3a3f) : juce::Colour (0xff2c2c30)); g.fillRoundedRectangle (cell, 2.0f);
                    for (auto& n : r->notes) if (n.pitch == ps[i] && std::abs (n.start - (double) c * step()) < step() * 0.5 - 1.0e-6) { g.setColour (juce::Colour (0xff3d6dc2).interpolatedWith (juce::Colour (0xffb1fcb2), n.velocity / 127.0f)); g.fillRoundedRectangle (cell, 2.0f); break; }
                }
            }
        }
        void mouseDown (const juce::MouseEvent& e) override
        {
            auto* r = app.notesRegion(); if (r == nullptr) return; const auto ps = pitches(); auto a = cellArea(); if (! a.contains (e.getPosition())) return;
            const int cols = juce::jmax (1, (int) std::round (r->length / step())), c = (int) ((e.x - a.getX()) * cols / a.getWidth()), row = (e.y - a.getY()) * (int) ps.size() / a.getHeight(); if (row < 0 || row >= (int) ps.size()) return;
            const int pitch = ps[(size_t) row]; const double st = c * step(); dragNote = 0; app.begin();
            for (auto& n : r->notes) if (n.pitch == pitch && std::abs (n.start - st) < step() * 0.5 - 1.0e-6) { if (e.mods.isShiftDown() || e.mods.isPopupMenu()) { const int id = n.id; std::erase_if (r->notes, [id] (const Note& x) { return x.id == id; }); app.changed(); return; } dragNote = n.id; dragV = n.velocity; dragY = e.y; return; }
            Note n; n.id = app.song.newId(); n.pitch = pitch; n.start = st; n.length = step() * 0.95; n.velocity = 100; r->notes.push_back (n); app.changed(); app.liveNoteOn (pitch, 100); juce::Timer::callAfterDelay (150, [this, pitch] { app.liveNoteOff (pitch); });
        }
        void mouseDrag (const juce::MouseEvent& e) override { if (dragNote == 0) return; if (auto* r = app.notesRegion()) for (auto& n : r->notes) if (n.id == dragNote) { n.velocity = juce::jlimit (1, 127, dragV + (dragY - e.y)); app.changed(); repaint(); } }
        void mouseUp (const juce::MouseEvent&) override { dragNote = 0; }
    private:
        void timerCallback() override { repaint(); }
        AppState& app; OverdubCombo grid; std::set<int> extra; int dragNote = 0, dragV = 100, dragY = 0;
    };

    /** Audio File Editor: the waveform of the selected audio region's file, with operations on a selection that write a new file for the region. */
    class AudioFileEditor : public juce::Component, private juce::Timer
    {
    public:
        explicit AudioFileEditor (AppState& a) : app (a), thumb (512, fm, cache)
        {
            fm.registerBasicFormats(); setSize (820, 380);
            const char* names[] = { "Normalise", "Reverse", "Fade In", "Fade Out", "Silence", "Gain +3 dB", "Gain -3 dB", "Select All" };
            for (int i = 0; i < 8; ++i) { auto* b = new juce::TextButton (names[i]); buttons.add (b); addAndMakeVisible (b); b->onClick = [this, i] { op (i); }; }
            startTimerHz (6);
        }
        void resized() override { int x = 10; for (auto* b : buttons) { b->setBounds (x, 8, 96, 26); x += 100; } }
        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colour (0xff1c1c1e)); auto w = getLocalBounds().withTrimmedTop (46).reduced (10, 6); g.setColour (juce::Colour (0xff0e0e10)); g.fillRoundedRectangle (w.toFloat(), 6.0f);
            auto* r = app.selectedRegion(); if (r == nullptr || ! r->isAudio()) { g.setColour (juce::Colours::grey); g.drawText ("Select an audio region", w, juce::Justification::centred); return; }
            if (thumb.getTotalLength() > 0) { g.setColour (juce::Colour (0xff8fd0ff)); thumb.drawChannels (g, w.reduced (4), 0.0, thumb.getTotalLength(), 1.0f); }
            if (selB > selA) { auto sx = [&] (double t) { return (float) w.getX() + (float) (t / juce::jmax (0.001, thumb.getTotalLength())) * (float) w.getWidth(); }; g.setColour (juce::Colour (0x553d73cf)); g.fillRect (sx (selA), (float) w.getY(), sx (selB) - sx (selA), (float) w.getHeight()); }
            g.setColour (juce::Colours::white); g.setFont (juce::FontOptions (11.5f)); g.drawText (juce::File (r->file).getFileName() + (selB > selA ? "   selection " + juce::String (selA, 3) + " - " + juce::String (selB, 3) + " s" : juce::String()), w.withHeight (18).translated (6, 2), juce::Justification::centredLeft);
        }
        juce::Rectangle<int> wave() const { return getLocalBounds().withTrimmedTop (46).reduced (10, 6); }
        double timeAt (int x) const { return juce::jlimit (0.0, thumb.getTotalLength(), (double) (x - wave().getX()) / (double) wave().getWidth() * thumb.getTotalLength()); }
        void mouseDown (const juce::MouseEvent& e) override { selA = selB = anchor = timeAt (e.x); }
        void mouseDrag (const juce::MouseEvent& e) override { const double t = timeAt (e.x); selA = juce::jmin (anchor, t); selB = juce::jmax (anchor, t); repaint(); }
    private:
        void timerCallback() override
        {
            auto* r = app.selectedRegion(); const juce::String f = r != nullptr && r->isAudio() ? r->file : juce::String(); if (f != shown) { shown = f; selA = selB = 0; if (f.isNotEmpty()) thumb.setSource (new juce::FileInputSource (juce::File (f))); else thumb.clear(); repaint(); }
        }
        void op (int i)
        {
            auto* r = app.selectedRegion(); if (r == nullptr || ! r->isAudio()) return; if (i == 7) { selA = 0; selB = thumb.getTotalLength(); repaint(); return; }
            std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (juce::File (r->file))); if (rd == nullptr) return; const int n = (int) rd->lengthInSamples; juce::AudioBuffer<float> b ((int) rd->numChannels, n); rd->read (&b, 0, n, 0, true, true);
            const int s0 = selB > selA ? (int) (selA * rd->sampleRate) : 0, s1 = selB > selA ? juce::jmin (n, (int) (selB * rd->sampleRate)) : n; const int len = juce::jmax (1, s1 - s0);
            if (i == 0) { float pk = 0; for (int c = 0; c < b.getNumChannels(); ++c) pk = juce::jmax (pk, b.getMagnitude (c, s0, len)); if (pk > 1.0e-6f) b.applyGain (0, n, 0.891f / pk); }
            else if (i == 1) { for (int c = 0; c < b.getNumChannels(); ++c) std::reverse (b.getWritePointer (c) + s0, b.getWritePointer (c) + s0 + len); }
            else if (i == 2) { for (int c = 0; c < b.getNumChannels(); ++c) b.applyGainRamp (c, s0, len, 0.0f, 1.0f); }
            else if (i == 3) { for (int c = 0; c < b.getNumChannels(); ++c) b.applyGainRamp (c, s0, len, 1.0f, 0.0f); }
            else if (i == 4) { for (int c = 0; c < b.getNumChannels(); ++c) b.clear (c, s0, len); }
            else { for (int c = 0; c < b.getNumChannels(); ++c) b.applyGain (c, s0, len, i == 5 ? 1.4125f : 0.7079f); }
            juce::File src (r->file); auto dst = src.getSiblingFile (src.getFileNameWithoutExtension() + " edit " + juce::String (juce::Time::currentTimeMillis() % 100000) + ".wav"); juce::WavAudioFormat wav;
            { std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (dst.createOutputStream().release(), rd->sampleRate, (unsigned) b.getNumChannels(), 24, {}, 0)); if (w == nullptr) return; w->writeFromAudioSampleBuffer (b, 0, n); }
            app.begin(); r->file = dst.getFullPathName(); app.changed();
        }
        AppState& app; juce::AudioFormatManager fm; juce::AudioThumbnailCache cache { 4 }; juce::AudioThumbnail thumb; juce::OwnedArray<juce::TextButton> buttons; juce::String shown; double selA = 0, selB = 0, anchor = 0;
    };

    /** Smart Tempo Editor: finds the tempo of an audio region, sets the project to it, or makes the audio follow the project. */
    class SmartTempoEditor : public juce::Component, private juce::Timer
    {
    public:
        explicit SmartTempoEditor (AppState& a) : app (a)
        {
            setSize (460, 260);
            auto add = [this] (juce::TextButton& b, const char* t, std::function<void()> f) { b.setButtonText (t); b.onClick = std::move (f); addAndMakeVisible (b); };
            add (detect, "Analyse the Selected Region", [this] { auto* r = app.selectedRegion(); if (r != nullptr && r->isAudio()) { found = app.detectRegionTempo (r->id); repaint(); } });
            add (setProj, "Set the Project Tempo to It", [this] { if (found > 0) { app.begin(); app.song.tempo = found; app.changed(); } });
            add (follow, "Make the Region Follow the Project Tempo", [this] { auto* r = app.selectedRegion(); if (r != nullptr && r->isAudio() && found > 0) { app.setRegionFlex (r->id, true, found); } });
            add (all, "Make All Audio Follow the Project Tempo", [this] { app.flexAllToSongTempo(); }); startTimerHz (4);
        }
        void resized() override { int y = 100; for (auto* b : { &detect, &setProj, &follow, &all }) { b->setBounds (20, y, getWidth() - 40, 30); y += 38; } }
        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colour (0xffececec)); g.setColour (juce::Colour (0xff222222)); g.setFont (juce::FontOptions (14.0f)); auto* r = app.selectedRegion();
            g.drawText (r != nullptr && r->isAudio() ? "Region: " + (r->name.isNotEmpty() ? r->name : juce::File (r->file).getFileName()) : juce::String ("Select an audio region"), 20, 16, getWidth() - 40, 22, juce::Justification::centredLeft);
            g.drawText ("Project tempo: " + juce::String (app.song.tempo, 2) + " bpm", 20, 42, getWidth() - 40, 22, juce::Justification::centredLeft);
            g.setFont (juce::FontOptions (22.0f, juce::Font::bold)); g.drawText (found > 0 ? "Detected: " + juce::String (found, 2) + " bpm" : juce::String ("Detected: -"), 20, 64, getWidth() - 40, 30, juce::Justification::centredLeft);
        }
    private:
        void timerCallback() override { auto* r = app.selectedRegion(); const bool ok = r != nullptr && r->isAudio(); detect.setEnabled (ok); setProj.setEnabled (found > 0); follow.setEnabled (ok && found > 0); repaint(); }
        AppState& app; juce::TextButton detect, setProj, follow, all; double found = 0;
    };

    /** Quick Help in a window of its own: it describes whatever the pointer is over. */
    class QuickHelpFloat : public juce::Component, private juce::Timer
    {
    public:
        QuickHelpFloat() { setSize (320, 170); startTimerHz (8); }
        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colour (0xff3a3a3d)); g.setColour (juce::Colours::white); g.setFont (juce::FontOptions (14.0f, juce::Font::bold)); g.drawText (title, 14, 10, getWidth() - 28, 22, juce::Justification::centredLeft);
            g.setColour (juce::Colour (0xffd0d0d3)); g.setFont (juce::FontOptions (13.0f)); g.drawFittedText (body, 14, 38, getWidth() - 28, getHeight() - 48, juce::Justification::topLeft, 8);
        }
    private:
        void timerCallback() override
        {
            auto* c = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse(); juce::String tip;
            for (auto* p = c; p != nullptr && tip.isEmpty(); p = p->getParentComponent()) { if (p == this || p == getTopLevelComponent()) { if (p == this) { return; } } if (auto* tc = dynamic_cast<juce::TooltipClient*> (p)) tip = tc->getTooltip(); }
            const juce::String t = tip.isNotEmpty() ? tip.upToFirstOccurrenceOf (":", false, false).upToFirstOccurrenceOf (".", false, false) : juce::String ("Quick Help"), b = tip.isNotEmpty() ? tip : juce::String ("Move the pointer over an item to show its name and function.");
            if (t != title || b != body) { title = t; body = b; repaint(); }
        }
        juce::String title { "Quick Help" }, body { "Move the pointer over an item to show its name and function." };
    };
}
