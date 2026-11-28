#pragma once
#include "App.h"

/** Notation: the notes of the region being edited on a grand staff (treble and bass), with a key signature, time signature, bar lines, accidentals, rests, stems, beams-free flags
    and dots. Click an empty place on a staff to write a note (its length is the grid value), click a note to select it, drag it up or down to change its pitch, and press
    Delete to remove it. The pitch is spelled with sharps or flats to suit the song's key. */
#if JUCE_MAC
bool overdubWritePdf (const char* const* pngPaths, int count, const char* outPath);
#endif
namespace Score
{
    struct Spelled { int step = 0; int accidental = 0; };       // step: diatonic steps above C-1 (C4 = 35); accidental: -1 flat, 0 natural, +1 sharp
    inline bool useFlats (int keyPc, bool minor)
    {
        const int majorPc = minor ? (keyPc + 3) % 12 : keyPc;
        return majorPc == 5 || majorPc == 10 || majorPc == 3 || majorPc == 8 || majorPc == 1 || majorPc == 6;
    }
    inline Spelled spell (int midi, bool flats)
    {
        static const int sharpLetter[12] = { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 }, sharpAcc[12] = { 0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0 };
        static const int flatLetter[12] = { 0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6 }, flatAcc[12] = { 0, -1, 0, -1, 0, 0, -1, 0, -1, 0, -1, 0 };
        const int pc = ((midi % 12) + 12) % 12, oct = midi / 12 - 1;
        return { (oct + 1) * 7 + (flats ? flatLetter[pc] : sharpLetter[pc]), flats ? flatAcc[pc] : sharpAcc[pc] };
    }
    inline int midiOfStep (int step, int accidental)
    {
        static const int semis[7] = { 0, 2, 4, 5, 7, 9, 11 };
        return (step / 7) * 12 + semis[step % 7] + accidental;
    }
    /** Number of sharps (positive) or flats (negative) in the key signature. */
    inline int keySignature (int keyPc, bool minor)
    {
        static const int majorSharps[12] = { 0, -5, 2, -3, 4, -1, 6, 1, -4, 3, -2, 5 };
        return majorSharps[minor ? (keyPc + 3) % 12 : keyPc];
    }
    /** A note cut at the bar lines it crosses: each piece is in one bar, and the pieces are tied together. */
    struct Piece { int bar = 0; double inBar = 0, len = 0; bool tiedFrom = false, tiedTo = false; };
    inline std::vector<Piece> splitAtBars (double start, double length, double beatsPerBar)
    {
        std::vector<Piece> out; double remain = juce::jmax (0.03, length), at = start; int bar = (int) std::floor (at / beatsPerBar + 1.0e-9); bool first = true;
        while (remain > 1.0e-6 && bar < 100000)
        {
            Piece p; p.bar = bar; p.inBar = at - bar * beatsPerBar; p.len = juce::jmin (remain, beatsPerBar - p.inBar); p.tiedFrom = ! first; p.tiedTo = remain - p.len > 1.0e-6;
            out.push_back (p); remain -= p.len; at = (double) (bar + 1) * beatsPerBar; ++bar; first = false;
        }
        return out;
    }
    /** The written value of a duration in beats: the note type (4 whole, 2 half, 1 quarter, 0.5 eighth, 0.25 sixteenth) and whether it is dotted. */
    struct Value { double base = 1.0; bool dotted = false; };
    inline Value valueOf (double beats)
    {
        static const double bases[] = { 4.0, 2.0, 1.0, 0.5, 0.25, 0.125 };
        Value best; double err = 1.0e9;
        for (double b : bases) for (int d = 0; d < 2; ++d)
        {
            const double v = d ? b * 1.5 : b; const double e = std::abs (v - beats);
            if (e < err - 1.0e-9) { err = e; best = { b, d == 1 }; }
        }
        return best;
    }
}

class ScoreEditor : public juce::Component
{
public:
    explicit ScoreEditor (AppState& a) : app (a)
    {
        setWantsKeyboardFocus (true);
        addAndMakeVisible (viewport);
        viewport.setViewedComponent (&page, false); viewport.setScrollBarsShown (true, false);
        viewport.getVerticalScrollBar().setAutoHide (true);
        page.owner = this;
    }
    /** The region being shown: any MIDI region, including those a player (Drummer, Keyboard Player, Bass Player) writes; those can be read but not edited. */
    Region* region() const { auto* r = app.song.region (app.editRegion); return r != nullptr && ! r->isAudio() ? r : nullptr; }
    bool readOnly() const { auto* r = region(); return r == nullptr || r->player != 0; }
    /** Writes the score as a PDF (A4 pages, 2x resolution). Returns false if there is no region or the file could not be made. */
    bool exportPdf (const juce::File& pdf)
    {
        auto* r = region(); if (r == nullptr) return false;
        const int paper = (int) app.song.pget ("pgPaper", 0); const bool land = (bool) app.song.pget ("pgLandscape", false);       // File > Page Setup
        int W = paper == 1 ? 816 : paper == 2 ? 1123 : 794, pageH = paper == 1 ? 1056 : paper == 2 ? 1587 : 1123; if (land) std::swap (W, pageH);
        const auto geo = geometry (W);
        const int H = geo.systems * geo.systemH + 60, pages = juce::jmax (1, (H + pageH - 1) / pageH);
        juce::Image img (juce::Image::RGB, W * 2, pages * pageH * 2, true);
        { juce::Graphics g (img); g.addTransform (juce::AffineTransform::scale (2.0f)); page.paintScore (g, W); }
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("overdub-score-pages"); dir.deleteRecursively(); dir.createDirectory();
        juce::StringArray paths; std::vector<const char*> cpaths; juce::PNGImageFormat png;
        for (int pg = 0; pg < pages; ++pg)
        {
            auto f = dir.getChildFile ("page" + juce::String (pg + 1) + ".png"); juce::FileOutputStream os (f);
            if (! os.openedOk()) return false; os.setPosition (0); os.truncate();
            if (! png.writeImageToStream (img.getClippedImage ({ 0, pg * pageH * 2, W * 2, pageH * 2 }), os)) return false;
            paths.add (f.getFullPathName());
        }
        for (auto& p : paths) cpaths.push_back (p.toRawUTF8());
        pdf.deleteFile();
       #if JUCE_MAC
        const bool ok = overdubWritePdf (cpaths.data(), (int) cpaths.size(), pdf.getFullPathName().toRawUTF8());
       #else
        const bool ok = false;
       #endif
        dir.deleteRecursively(); return ok;
    }
    void sync() { page.setSize (juce::jmax (400, viewport.getWidth() - viewport.getScrollBarThickness()), page.neededHeight()); page.repaint(); repaint(); }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::panel);
        g.setColour (Theme::panel2.withAlpha (0.8f)); g.fillRect (0, 0, getWidth(), 30);
        g.setColour (Theme::line); g.fillRect (0, 29, getWidth(), 1);
        g.setColour (Theme::dim); g.setFont (Theme::font (12.0f));
        auto* r = region();
        g.drawText (r != nullptr ? "Score  -  " + r->name + (r->player != 0 ? "   (written by a player: read only)" : "   (click a staff to write a note, drag a note to change its pitch, Delete removes it)") : "Select a MIDI region to see it as notation", getLocalBounds().removeFromTop (30).reduced (12, 0), juce::Justification::centredLeft, true);
    }
    void resized() override { viewport.setBounds (getLocalBounds().withTrimmedTop (30)); sync(); }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) { if (auto* r = region()) if (app.selNote != 0) { app.begin(); std::erase_if (r->notes, [this] (const Note& n) { return n.id == app.selNote; }); app.selNote = 0; app.changed(); page.repaint(); return true; } }
        if (k.getTextCharacter() == 't' || k.getTextCharacter() == 'T') { tieSelected(); return true; }
        if (k.getTextCharacter() == 'b' || k.getTextCharacter() == 'B') { beamSelected(); return true; }
        return false;
    }
public:
    /** Ties the selected note to the next note of the same pitch that starts where it ends (or removes that tie). Returns false if there is nothing to tie to. */
    bool tieSelected()
    {
        auto* r = region(); if (r == nullptr || app.selNote == 0 || r->player != 0) return false;
        const Note* me = nullptr; for (auto& n : r->notes) if (n.id == app.selNote) me = &n;
        if (me == nullptr) return false;
        auto it = std::find (r->tieNext.begin(), r->tieNext.end(), me->id);
        if (it != r->tieNext.end()) { app.begin(); r->tieNext.erase (it); app.changed(); page.repaint(); return true; }
        bool has = false; for (auto& n : r->notes) if (&n != me && n.pitch == me->pitch && std::abs (n.start - (me->start + me->length)) < 0.02) has = true;
        if (! has) return false;
        app.begin(); r->tieNext.push_back (me->id); app.changed(); page.repaint(); return true;
    }
    /** Keeps the selected note out of any beam (it gets a flag), or lets it be beamed again. */
    bool beamSelected()
    {
        auto* r = region(); if (r == nullptr || app.selNote == 0 || r->player != 0) return false;
        app.begin();
        auto it = std::find (r->noBeam.begin(), r->noBeam.end(), app.selNote);
        if (it != r->noBeam.end()) r->noBeam.erase (it); else r->noBeam.push_back (app.selNote);
        app.changed(); page.repaint(); return true;
    }
private:

    // ---- layout, shared by drawing and clicking ----
    struct Geometry { int barsPerSystem = 1, systems = 1; double beatsPerBar = 4; int left = 96, usable = 600, systemH = 230; int trebleTop = 54, bassTop = 134; double barW = 200; };
    Geometry geometry (int width) const
    {
        Geometry g;
        g.beatsPerBar = app.song.sigNum * 4.0 / app.song.sigDen;
        g.usable = width - g.left - 30;
        const double minBar = juce::jmax (150.0, g.beatsPerBar * 36.0);
        g.barsPerSystem = juce::jmax (1, (int) (g.usable / minBar));
        g.barW = (double) g.usable / g.barsPerSystem;
        auto* r = region();
        const int bars = r != nullptr ? juce::jmax (1, (int) std::ceil (r->length / g.beatsPerBar - 1.0e-9)) : 1;
        g.systems = (bars + g.barsPerSystem - 1) / g.barsPerSystem;
        return g;
    }

private:
    struct Page : juce::Component
    {
        ScoreEditor* owner = nullptr;
        int neededHeight() const { auto g = owner->geometry (getWidth() > 0 ? getWidth() : 800); return g.systems * g.systemH + 40; }
        void paint (juce::Graphics& g) override { owner->paintPage (g, getWidth()); }
        void paintScore (juce::Graphics& g, int width) { owner->paintPage (g, width); }
        void mouseDown (const juce::MouseEvent& e) override { owner->pageDown (e); }
        void mouseDrag (const juce::MouseEvent& e) override { owner->pageDrag (e); }
        void mouseUp (const juce::MouseEvent&) override { owner->dragNote = 0; }
    };
    AppState& app; juce::Viewport viewport; Page page;
    int dragNote = 0, dragStartPitch = 60; int dragStartY = 0;
    static constexpr float sp = 9.0f;                         // distance between staff lines

    struct Placed { int id; juce::Rectangle<float> head; };
    std::vector<Placed> placed;

    float stepY (int step, bool treble, int top) const
    {
        const int bottomStep = treble ? 35 + 2 - 7 + 0 : 28 + 4 - 7 + 0;      // E4 = 37 is the treble staff's bottom line; G2 = 25 is the bass staff's
        (void) bottomStep;
        const int bottom = treble ? 37 : 25;
        return (float) top + 4.0f * sp - (float) (step - bottom) * sp * 0.5f;
    }
    void paintClef (juce::Graphics& g, bool treble, int top) const
    {
        g.setColour (juce::Colour (0xff1b1b1f));
        g.setFont (juce::Font (juce::FontOptions().withName ("Apple Symbols").withHeight (treble ? 54.0f : 40.0f)));
        g.drawText (treble ? juce::String::charToString (0x1D11E) : juce::String::charToString (0x1D122), 10, top - (treble ? 22 : 8), 52, 70, juce::Justification::centred);
    }
    void paintPage (juce::Graphics& g, int width)
    {
        placed.clear();
        g.fillAll (juce::Colour (0xfff4f1ea));
        auto* r = region();
        if (r == nullptr) { g.setColour (juce::Colours::black.withAlpha (0.5f)); g.setFont (Theme::font (15.0f)); g.drawText ("No MIDI region selected", getLocalBounds(), juce::Justification::centred); return; }
        const auto geo = geometry (width);
        const bool flats = Score::useFlats (app.song.key, app.song.minor);
        const int ks = Score::keySignature (app.song.key, app.song.minor);
        const juce::Colour ink (0xff1b1b1f);
        for (int sys = 0; sys < geo.systems; ++sys)
        {
            const int y0 = sys * geo.systemH;
            for (int st = 0; st < 2; ++st)
            {
                const bool treble = st == 0; const int top = y0 + (treble ? geo.trebleTop : geo.bassTop);
                g.setColour (ink.withAlpha (0.8f));
                for (int l = 0; l < 5; ++l) g.fillRect ((float) geo.left - 40.0f, (float) top + (float) l * sp, (float) geo.usable + 40.0f, 1.0f);
                g.setColour (ink); paintClef (g, treble, top);
                // key signature: the accidentals sit on the staff lines and spaces they belong to (the bass staff's are two octaves lower)
                static const int sharpTreble[7] = { 45, 42, 46, 43, 40, 44, 41 }, flatTreble[7] = { 41, 44, 40, 43, 39, 42, 38 };
                int x = geo.left - 36;
                g.setColour (ink);
                g.setFont (Theme::font (22.0f, true));
                for (int k = 0; k < std::abs (ks); ++k)
                {
                    const int s = (ks > 0 ? sharpTreble[k] : flatTreble[k]) - (treble ? 0 : 14);
                    g.drawText (ks > 0 ? juce::String (juce::CharPointer_UTF8 ("\xe2\x99\xaf")) : juce::String (juce::CharPointer_UTF8 ("\xe2\x99\xad")), x, (int) stepY (s, treble, top) - 14, 12, 28, juce::Justification::centred);
                    x += 9;
                }
                // time signature on the first system only
                if (sys == 0)
                {
                    g.setColour (ink); g.setFont (Theme::font (26.0f, true));
                    g.drawText (juce::String (app.song.sigNum), x + 4, top - 2, 24, 22, juce::Justification::centred);
                    g.drawText (juce::String (app.song.sigDen), x + 4, top + 18, 24, 22, juce::Justification::centred);
                }
            }
            // bar lines and the bracket
            g.setColour (ink);
            g.fillRect ((float) geo.left - 41.0f, (float) (y0 + geo.trebleTop), 2.0f, (float) (geo.bassTop + 4 * (int) sp - geo.trebleTop));
            for (int b = 0; b <= geo.barsPerSystem; ++b)
                g.fillRect ((float) (geo.left + b * geo.barW) - 0.5f, (float) (y0 + geo.trebleTop), 1.0f, (float) (geo.bassTop + 4 * (int) sp - geo.trebleTop));
            g.setColour (ink.withAlpha (0.5f)); g.setFont (Theme::font (10.0f));
            g.drawText (juce::String (sys * geo.barsPerSystem + 1), geo.left - 36, y0 + geo.trebleTop - 18, 30, 12, juce::Justification::centredLeft);
        }
        // notes
        const double grid = juce::jmax (0.25, app.grid);
        std::map<int, std::map<int, int>> shown;                                      // per bar: letter+octave step -> accidental already shown
        std::vector<const Note*> sorted; for (auto& n : r->notes) sorted.push_back (&n);
        std::sort (sorted.begin(), sorted.end(), [] (const Note* a, const Note* b) { return a->start < b->start; });
        std::map<int, std::vector<std::pair<double, double>>> occupied[2];            // per bar: [start, end) in beats, per staff (for rests)
        static const int keyAccSharp[7] = { 3, 0, 4, 1, 5, 2, 6 }, keyAccFlat[7] = { 6, 2, 5, 1, 4, 0, 3 };
        std::array<int, 7> keyAcc {}; for (int k = 0; k < std::abs (ks); ++k) keyAcc[(size_t) (ks > 0 ? keyAccSharp[k] : keyAccFlat[k])] = ks > 0 ? 1 : -1;       // letter index (C=0..B=6) -> accidental in the key
        // every note is cut at the bar lines it crosses; the pieces are tied. Notes that follow each other inside a beat and are eighths or shorter are beamed.
        struct Seg { const Note* n = nullptr; int bar = 0, sys = 0, col = 0; double inBar = 0, len = 0; bool tiedFrom = false, tiedTo = false, treble = true, up = true, beamed = false; float tieX2 = -1.0f; Score::Spelled sp; float x = 0, y = 0; Score::Value val; int top = 0; };
        std::vector<Seg> segs;
        for (auto* n : sorted)
        {
            for (auto& pc : Score::splitAtBars (n->start, n->length, geo.beatsPerBar))
            {
                Seg sg; sg.n = n; sg.bar = pc.bar; sg.inBar = pc.inBar; sg.len = pc.len; sg.tiedFrom = pc.tiedFrom; sg.tiedTo = pc.tiedTo;
                sg.sys = pc.bar / geo.barsPerSystem; sg.col = pc.bar % geo.barsPerSystem; sg.treble = n->pitch >= 60;
                sg.top = sg.sys * geo.systemH + (sg.treble ? geo.trebleTop : geo.bassTop);
                sg.sp = Score::spell (n->pitch, flats); sg.val = Score::valueOf (pc.len);
                sg.x = (float) (geo.left + sg.col * geo.barW + 18.0 + sg.inBar / geo.beatsPerBar * (geo.barW - 28.0)); sg.y = stepY (sg.sp.step, sg.treble, sg.top);
                sg.up = sg.sp.step < (sg.treble ? 41 : 29);
                if (sg.sys < geo.systems) segs.push_back (sg);
            }
        }
        // ties written by hand: the last piece of a note joins the first piece of the next note of the same pitch that begins where it ends
        for (size_t i = 0; i < segs.size(); ++i)
        {
            auto& a = segs[i]; if (a.tiedTo || std::find (r->tieNext.begin(), r->tieNext.end(), a.n->id) == r->tieNext.end()) continue;
            for (size_t j = 0; j < segs.size(); ++j)
                if (! segs[j].tiedFrom && segs[j].n != a.n && segs[j].n->pitch == a.n->pitch && std::abs (segs[j].n->start - (a.n->start + a.n->length)) < 0.02)
                {
                    a.tiedTo = true; segs[j].tiedFrom = true;
                    a.tieX2 = segs[j].sys == a.sys ? segs[j].x : (float) (geo.left + geo.usable) + 6.0f;
                    break;
                }
        }
        const auto kept = [&] (const Seg& sg) { return std::find (r->noBeam.begin(), r->noBeam.end(), sg.n->id) == r->noBeam.end(); };
        std::map<long long, std::vector<size_t>> beamGroups;
        for (size_t i = 0; i < segs.size(); ++i) if (segs[i].val.base <= 0.5 && ! segs[i].tiedTo && kept (segs[i])) beamGroups[((long long) segs[i].bar * 2 + (segs[i].treble ? 0 : 1)) * 64 + (long long) std::floor (segs[i].inBar + 1.0e-6)].push_back (i);
        std::vector<std::vector<size_t>> beams;
        for (auto& kv : beamGroups)
        {
            auto idx = kv.second; if (idx.size() < 2) continue;
            std::sort (idx.begin(), idx.end(), [&] (size_t a, size_t b) { return segs[a].inBar < segs[b].inBar; });
            std::vector<std::vector<size_t>> runs (1, std::vector<size_t> { idx[0] });          // a chord or a gap ends a run
            for (size_t k = 1; k < idx.size(); ++k)
            {
                if (std::abs (segs[idx[k - 1]].inBar + segs[idx[k - 1]].len - segs[idx[k]].inBar) > 0.02) runs.emplace_back();
                runs.back().push_back (idx[k]);
            }
            for (auto& run : runs)
            {
                if (run.size() < 2) continue;
                double avg = 0; for (auto i : run) avg += segs[i].sp.step - (segs[i].treble ? 41 : 29); const bool up = avg < 0;
                for (auto i : run) { segs[i].beamed = true; segs[i].up = up; }
                beams.push_back (run);
            }
        }
        for (size_t si = 0; si < segs.size(); ++si)
        {
            auto& sg = segs[si]; const Note* n = sg.n; const bool treble = sg.treble; const int top = sg.top, bar = sg.bar; const auto sp2 = sg.sp; const double inBar = sg.inBar;
            const float x = sg.x, y = sg.y; const bool selected = n->id != 0 && n->id == app.selNote; const auto val = sg.val;
            // ledger lines
            g.setColour (ink);
            const int bottomStep = treble ? 37 : 25, topStep = bottomStep + 8;
            for (int s = bottomStep - 2; s >= sp2.step; s -= 2) if (s < bottomStep) g.fillRect (x - 8.0f, stepY (s, treble, top), 16.0f, 1.0f);
            for (int s = topStep + 2; s <= sp2.step; s += 2) g.fillRect (x - 8.0f, stepY (s, treble, top), 16.0f, 1.0f);
            if (treble && sp2.step <= 35) g.fillRect (x - 8.0f, stepY (35, true, top), 16.0f, 1.0f);                // middle C
            // accidental (not on the continuation of a tied note)
            const int letter = sp2.step % 7;
            const int want = sp2.accidental, have = shown[bar].count (sp2.step) ? shown[bar][sp2.step] : keyAcc[(size_t) letter];
            if (want != have && ! sg.tiedFrom)
            {
                g.setColour (selected ? Theme::accent : ink); g.setFont (Theme::font (20.0f, true));
                g.drawText (want == 1 ? juce::String (juce::CharPointer_UTF8 ("\xe2\x99\xaf")) : want == -1 ? juce::String (juce::CharPointer_UTF8 ("\xe2\x99\xad")) : juce::String (juce::CharPointer_UTF8 ("\xe2\x99\xae")), (int) x - 24, (int) y - 14, 14, 28, juce::Justification::centred);
                shown[bar][sp2.step] = want;
            }
            const bool filled = val.base < 2.0, hasStem = val.base < 4.0;
            juce::Path head; head.addEllipse (-5.2f, -3.8f, 10.4f, 7.6f); head.applyTransform (juce::AffineTransform::rotation (-0.35f).translated (x, y));
            g.setColour (selected ? Theme::accent : ink);
            if (filled) g.fillPath (head); else g.strokePath (head, juce::PathStrokeType (1.6f));
            const bool up = sg.up;
            if (hasStem && ! sg.beamed)
            {
                const float sx = up ? x + 4.6f : x - 4.6f, sy2 = up ? y - 3.5f * sp : y + 3.5f * sp;
                g.fillRect (juce::Rectangle<float> (sx - 0.6f, juce::jmin (y, sy2), 1.2f, std::abs (sy2 - y)));
                if (val.base <= 0.5)
                    for (int f = 0; f < (val.base <= 0.125 ? 3 : val.base <= 0.25 ? 2 : 1); ++f)
                    {
                        juce::Path fl; const float fy = up ? sy2 + (float) f * 5.0f : sy2 - (float) f * 5.0f, dir = up ? 1.0f : -1.0f;
                        fl.startNewSubPath (sx, fy); fl.cubicTo (sx + 9.0f, fy + dir * 5.0f, sx + 9.0f, fy + dir * 12.0f, sx + 3.0f, fy + dir * 16.0f);
                        g.strokePath (fl, juce::PathStrokeType (1.6f));
                    }
            }
            if (val.dotted) g.fillEllipse (x + 8.0f, y - 1.5f + ((sp2.step % 2) == 0 ? -sp * 0.5f : 0.0f), 3.0f, 3.0f);
            // a tie to the piece of the same note in the next bar
            if (sg.tiedTo)
            {
                float x2 = sg.tieX2 >= 0.0f ? sg.tieX2 : (float) (geo.left + (sg.col + 1) * geo.barW + 18.0);
                if (sg.tieX2 < 0.0f && sg.col + 1 >= geo.barsPerSystem) x2 = (float) (geo.left + geo.usable) - 6.0f;                      // the next piece is on the next line: the tie runs to the end of this one
                juce::Path tie; const float dy = up ? 5.0f : -5.0f, bend = up ? 9.0f : -9.0f;
                tie.startNewSubPath (x + 6.0f, y + dy); tie.quadraticTo ((x + x2) * 0.5f, y + dy + bend, x2 - 6.0f, y + dy);
                g.setColour (ink); g.strokePath (tie, juce::PathStrokeType (1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
            placed.push_back ({ n->id, juce::Rectangle<float> (x - 8.0f, y - 6.0f, 16.0f, 12.0f) });
            occupied[treble ? 0 : 1][bar].push_back ({ inBar, inBar + sg.len });
        }
        // beams: the stems of a group run to one slanted bar, with a second bar over the sixteenths
        g.setColour (ink);
        for (auto& grp : beams)
        {
            const auto& f = segs[grp.front()]; const auto& l = segs[grp.back()]; const bool up = f.up;
            const float x0 = up ? f.x + 4.6f : f.x - 4.6f, x1 = up ? l.x + 4.6f : l.x - 4.6f;
            float y0 = up ? f.y - 3.5f * sp : f.y + 3.5f * sp, y1 = up ? l.y - 3.5f * sp : l.y + 3.5f * sp;
            const float slope = juce::jlimit (-0.35f, 0.35f, (y1 - y0) / juce::jmax (1.0f, x1 - x0)); y1 = y0 + slope * (x1 - x0);
            // keep every stem at least as long as an ordinary one
            for (auto i : grp) { const auto& sg = segs[i]; const float sx = up ? sg.x + 4.6f : sg.x - 4.6f, yb = y0 + slope * (sx - x0); if (up && yb > sg.y - 3.0f * sp) { const float d = yb - (sg.y - 3.0f * sp); y0 -= d; y1 -= d; } if (! up && yb < sg.y + 3.0f * sp) { const float d = (sg.y + 3.0f * sp) - yb; y0 += d; y1 += d; } }
            auto yAt = [&] (float x) { return y0 + slope * (x - x0); };
            for (auto i : grp) { const auto& sg = segs[i]; const float sx = up ? sg.x + 4.6f : sg.x - 4.6f; g.fillRect (juce::Rectangle<float> (sx - 0.6f, juce::jmin (sg.y, yAt (sx)), 1.2f, std::abs (yAt (sx) - sg.y))); }
            auto bar = [&] (float xa, float xb, float off)
            {
                juce::Path p; const float d = up ? 1.0f : -1.0f;
                p.startNewSubPath (xa, yAt (xa) + d * off); p.lineTo (xb, yAt (xb) + d * off); p.lineTo (xb, yAt (xb) + d * (off + 3.4f)); p.lineTo (xa, yAt (xa) + d * (off + 3.4f)); p.closeSubPath(); g.fillPath (p);
            };
            bar (x0 - 0.6f, x1 + 0.6f, 0.0f);
            for (size_t k = 0; k < grp.size(); ++k)
            {
                const auto& a = segs[grp[k]]; const float ax = up ? a.x + 4.6f : a.x - 4.6f;
                if (a.val.base > 0.25) continue;
                if (k + 1 < grp.size() && segs[grp[k + 1]].val.base <= 0.25) { const auto& b2 = segs[grp[k + 1]]; bar (ax, up ? b2.x + 4.6f : b2.x - 4.6f, up ? 5.5f : 5.5f); }
                else if (k > 0 && segs[grp[k - 1]].val.base <= 0.25) {}                                           // joined from the left already
                else bar (ax - (k > 0 ? 6.0f : 0.0f) , ax + (k + 1 < grp.size() ? 6.0f : -6.0f), 5.5f);          // a lone sixteenth gets a short stub
            }
        }
        // rests: every beat of a bar that has no note sounding in a staff, or one whole-bar rest
        g.setColour (ink);
        const int bars = geo.systems * geo.barsPerSystem;
        for (int bar = 0; bar < bars && bar * geo.beatsPerBar < r->length - 1.0e-9; ++bar)
            for (int st = 0; st < 2; ++st)
            {
                const int sys = bar / geo.barsPerSystem, col = bar % geo.barsPerSystem; if (sys >= geo.systems) continue;
                const bool treble = st == 0; const int top = sys * geo.systemH + (treble ? geo.trebleTop : geo.bassTop);
                auto& occ = occupied[st][bar];
                if (occ.empty()) { g.fillRect ((float) (geo.left + col * geo.barW + geo.barW * 0.5 - 7), (float) top + 2.0f * sp, 14.0f, 4.5f); continue; }
                for (int b = 0; b < (int) geo.beatsPerBar; ++b)
                {
                    bool busy = false; for (auto& o : occ) if (o.first < b + 1 - 1.0e-6 && o.second > b + 1.0e-6) busy = true;
                    if (busy) continue;
                    const float x = (float) (geo.left + col * geo.barW + 18.0 + b / geo.beatsPerBar * (geo.barW - 28.0));
                    juce::Path rest; const float yc = (float) top + 2.0f * sp;
                    rest.startNewSubPath (x - 2.0f, yc - 14.0f); rest.lineTo (x + 4.0f, yc - 7.0f); rest.lineTo (x - 2.0f, yc - 1.0f); rest.lineTo (x + 4.0f, yc + 6.0f);
                    rest.cubicTo (x - 4.0f, yc + 5.0f, x - 4.0f, yc + 13.0f, x + 1.0f, yc + 14.0f);
                    g.strokePath (rest, juce::PathStrokeType (1.8f));
                }
            }
    }
    void pageDown (const juce::MouseEvent& e)
    {
        grabKeyboardFocus();
        auto* r = region(); if (r == nullptr) return;
        if (r->player != 0) return;                                  // written by a player: change the player's settings, or turn the region into a normal MIDI region first
        for (auto& p : placed) if (p.head.expanded (3.0f).contains (e.position))
        {
            app.selNote = p.id;
            if (e.mods.isPopupMenu())
            {
                juce::PopupMenu m; const bool tied = std::find (r->tieNext.begin(), r->tieNext.end(), p.id) != r->tieNext.end(), apart = std::find (r->noBeam.begin(), r->noBeam.end(), p.id) != r->noBeam.end();
                m.addItem (1, tied ? "Remove Tie to Next Note   T" : "Tie to Next Note   T"); m.addItem (2, apart ? "Allow Beaming   B" : "Keep Out of Beams   B");
                NativeMenu::show (m, juce::PopupMenu::Options().withMousePosition(), [this] (int res) { if (res == 1) tieSelected(); else if (res == 2) beamSelected(); });
                page.repaint(); return;
            }
            dragNote = p.id; dragStartY = e.y;
            for (auto& n : r->notes) if (n.id == p.id) dragStartPitch = n.pitch;
            app.begin(); page.repaint(); app.refresh(); return;
        }
        // write a note where the click is: the staff, the bar, the beat and the pitch of the line or space
        const auto geo = geometry (page.getWidth());
        const bool flats = Score::useFlats (app.song.key, app.song.minor);
        const int sys = e.y / geo.systemH; if (sys < 0 || sys >= geo.systems) return;
        const int yIn = e.y - sys * geo.systemH;
        const bool treble = std::abs (yIn - (geo.trebleTop + 2 * (int) sp)) <= std::abs (yIn - (geo.bassTop + 2 * (int) sp));
        const int top = sys * geo.systemH + (treble ? geo.trebleTop : geo.bassTop);
        if (e.x < geo.left) return;
        const int col = juce::jlimit (0, geo.barsPerSystem - 1, (int) ((e.x - geo.left) / geo.barW));
        const double inBar = juce::jlimit (0.0, geo.beatsPerBar - 0.25, (e.x - (geo.left + col * geo.barW + 18.0)) / (geo.barW - 28.0) * geo.beatsPerBar);
        const double grid = juce::jmax (0.25, app.grid);
        const double beat = (sys * geo.barsPerSystem + col) * geo.beatsPerBar + std::floor (inBar / grid + 0.5) * grid;
        const int bottom = treble ? 37 : 25;
        const int step = bottom + (int) std::lround (((double) top + 4.0 * sp - e.y) / (sp * 0.5));
        const int pitch = juce::jlimit (0, 127, Score::midiOfStep (step, 0) + (Score::spell (Score::midiOfStep (step, 0), flats).accidental == 0 ? 0 : 0));
        if (beat >= r->length) return;
        app.begin();
        Note n; n.id = app.song.newId(); n.pitch = pitch; n.start = beat; n.length = grid < 1.0 ? juce::jmax (grid, 1.0) : grid; n.velocity = app.lastVelocity;
        r->notes.push_back (n); app.selNote = n.id; app.changed(); page.repaint();
        app.liveNoteOn (pitch, 80); juce::Timer::callAfterDelay (220, [this, pitch] { app.liveNoteOff (pitch); });
    }
    void pageDrag (const juce::MouseEvent& e)
    {
        if (dragNote == 0) return;
        auto* r = region(); if (r == nullptr) return;
        const int np = juce::jlimit (0, 127, dragStartPitch + (dragStartY - e.y) / 5);
        for (auto& n : r->notes) if (n.id == dragNote && n.pitch != np) { n.pitch = np; app.changed(); page.repaint(); }
    }
};
