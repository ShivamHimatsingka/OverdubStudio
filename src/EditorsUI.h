#pragma once
#include "SwiftDialog.h"
#include "PianoRollUI.h"

// ============================================================================
// Plug-in menus
// ============================================================================
inline void addPluginItems (juce::PopupMenu& menu, const juce::KnownPluginList& known, bool instruments, int baseId, std::vector<juce::PluginDescription>& out)
{
    std::map<juce::String, juce::PopupMenu> byMaker;
    for (auto& d : known.getTypes())
    {
        if (d.isInstrument != instruments) continue;
        out.push_back (d);
        byMaker[d.manufacturerName.isEmpty() ? juce::String ("Other") : d.manufacturerName]
            .addItem (baseId + (int) out.size() - 1, d.name + "  (" + d.pluginFormatName + ")");
    }
    if (byMaker.empty()) { menu.addItem (-1, "No plug-ins found yet", false); return; }
    for (auto& kv : byMaker) menu.addSubMenu (kv.first, kv.second);
}

// ============================================================================
// Library
// ============================================================================
class Library : public juce::Component, private juce::ListBoxModel
{
public:
    explicit Library (AppState& a) : app (a)
    {
        list.setModel (this); list.setRowHeight (26);
        Theme::noFocus (list);
        addAndMakeVisible (list);
        search.setTextToShowWhenEmpty ("Search Sounds", Theme::faint); search.setFont (Theme::font (13.0f));
        search.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack); search.setColour (juce::TextEditor::outlineColourId, juce::Colours::white.withAlpha (0.07f));
        search.setColour (juce::TextEditor::focusedOutlineColourId, Theme::accent.withAlpha (0.7f)); search.setColour (juce::TextEditor::textColourId, Theme::text);
        search.setIndents (30, 4); search.setJustification (juce::Justification::centredLeft);
        search.onTextChange = [this] { rebuild(); };
        addAndMakeVisible (search);
        startSwift();
    }

    /** Library lists the sounds the way Logic does: categories with a chevron that open into their patches (a back row leads out), and a search field that looks through all of them. */
   #if JUCE_MAC
    std::unique_ptr<SwiftDialog> sw; juce::String lastJson;
    /** The Browser as SwiftUI (src/swiftui/Dialogs.swift, kind "browser"): the rows and the selected category go in as JSON, picks come back. */
    void startSwift()
    {
        if (! SwiftDialog::enabled()) return;
        sw = std::make_unique<SwiftDialog> ("browser", juce::var (new juce::DynamicObject())); addAndMakeVisible (*sw);
        sw->onEvent = [this] (const juce::String& name, const juce::var& v)
        {
            if (name == "search") { search.setText (v["text"].toString(), false); rebuild(); pushSwift(); }
            else if (name == "cat") { search.setText ({}, false); openCat = (int) v["i"] - 1; rebuild(); pushSwift(); }
            else if (name == "pick") { pick ((int) v["i"]); pushSwift(); }
        };
    }
    bool isCurrentRow (int kind, int value) const
    {
        auto* t = app.selectedTrack(); if (t == nullptr) return false;
        return (kind == (int) Drums && ! t->hasInstrument && t->drums) || (kind == (int) Patch && ! t->hasInstrument && ! t->drums && t->program == value)
               || (kind == (int) Plugin && t->hasInstrument && t->instrument.name == plugins[(size_t) value].name);
    }
    void pushSwift()
    {
        if (sw == nullptr) return;
        auto* o = new juce::DynamicObject(); juce::var v (o); juce::Array<juce::var> jr, cats;
        for (auto& r : rows) { auto* x = new juce::DynamicObject(); x->setProperty ("text", r.text); x->setProperty ("kind", (int) r.kind); x->setProperty ("cur", isCurrentRow ((int) r.kind, r.value)); jr.add (juce::var (x)); }
        cats.add ("All"); for (int f = 0; f < 16; ++f) cats.add (GM::families[f]); cats.add ("Plug-in Instruments");
        o->setProperty ("rows", jr); o->setProperty ("cats", cats); o->setProperty ("cat", openCat); o->setProperty ("wide", getWidth() >= 380);
        const auto json = juce::JSON::toString (v, true); if (json == lastJson) return; lastJson = json; sw->update (v);
    }
   #else
    void startSwift() {}
    void pushSwift() {}
   #endif

    void sync()
    {
        const int count = app.engine.known.getNumTypes();
        if (rows.empty() || count != pluginCount) { pluginCount = count; plugins.clear(); for (auto& d : app.engine.known.getTypes()) if (d.isInstrument) plugins.push_back (d); rebuild(); }
        list.repaint(); repaint(); pushSwift();
    }

    void resized() override
    {
       #if JUCE_MAC
        if (sw != nullptr) { for (auto* c : getChildren()) c->setVisible (c == sw.get()); sw->setBounds (getLocalBounds()); pushSwift(); return; }
       #endif
        // Logic Pro 13's Browser: a title, a search field, then a sidebar of categories next to the list of sounds
        auto r = getLocalBounds().withTrimmedTop (40);
        search.setBounds (r.removeFromTop (34).reduced (10, 3));
        r.removeFromTop (6);
        if (sideW() > 0) r.removeFromLeft (sideW());
        list.setBounds (r);
    }
    int sideW() const { return getWidth() >= 380 ? 190 : 0; }
    juce::Rectangle<int> sideRow (int i) const { return { 8, 88 + i * 30, sideW() - 16, 28 }; }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (sideW() == 0) return;
        for (int i = 0; i < 18; ++i) if (sideRow (i).contains (e.getPosition())) { openCat = i == 0 ? -1 : i - 1; rebuild(); list.scrollToEnsureRowIsOnscreen (0); repaint(); return; }
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff262626));
        g.setColour (juce::Colours::black); g.fillRect (getWidth() - 1, 0, 1, getHeight());
        g.setColour (Theme::text); g.setFont (Theme::font (14.5f, true));
        g.drawText ("Browser", 0, 8, getWidth(), 24, juce::Justification::centred);
        // the search field is a dark rounded pill with a magnifier
        { auto sr = search.getBounds().toFloat(); g.setColour (juce::Colour (0xff1c1c1c)); g.fillRoundedRectangle (sr, 8.0f);
          Theme::drawSymbol (g, "magnifyingglass", juce::Rectangle<float> (sr.getX() + 8.0f, sr.getCentreY() - 7.0f, 14.0f, 14.0f), Theme::dim); }
        if (sideW() > 0)
        {
            g.setColour (juce::Colour (0xff3a3a3a)); g.fillRect (sideW() - 1, 84, 1, getHeight() - 84);
            for (int i = 0; i < 18; ++i)
            {
                auto r = sideRow (i); const int cat = i - 1; const bool sel = (openCat == cat);
                if (sel) { g.setColour (juce::Colour (0xff3a3a3a)); g.fillRoundedRectangle (r.toFloat(), 5.0f); }
                g.setColour (Theme::text); g.setFont (Theme::font (13.5f, sel));
                const juce::String name = i == 0 ? juce::String ("All") : cat < 16 ? juce::String (GM::families[cat]) : juce::String ("Plug-in Instruments");
                g.drawText (name, r.withTrimmedLeft (12), juce::Justification::centredLeft, true);
            }
        }
    }

private:
    static constexpr int headH = 160;
    enum Kind { Header, Category, Back, Drums, Patch, Plugin };
    struct Row { juce::String text; Kind kind; int value; };
    AppState& app;
    juce::ListBox list;
    juce::TextEditor search;
    std::vector<Row> rows;
    std::vector<juce::PluginDescription> plugins;
    int pluginCount = -1, openCat = -1;                      // -1 = the top level; 0..15 a General MIDI family; 16 the plug-in instruments

    void rebuild()
    {
        rows.clear();
        const auto q = search.getText().trim();
        if (q.isNotEmpty())
        {
            if (juce::String ("Drum Kit").containsIgnoreCase (q)) rows.push_back ({ "Drum Kit", Drums, 0 });
            for (int p = 0; p < 128; ++p) if (juce::String (GM::names[p]).containsIgnoreCase (q) || juce::String (GM::families[p / 8]).containsIgnoreCase (q)) rows.push_back ({ GM::names[p], Patch, p });
            for (size_t i = 0; i < plugins.size(); ++i) if (plugins[i].name.containsIgnoreCase (q)) rows.push_back ({ plugins[i].name + "  (" + plugins[i].pluginFormatName + ")", Plugin, (int) i });
            if (rows.empty()) rows.push_back ({ "No sounds match", Header, 0 });
        }
        else if (openCat < 0)
        {
            rows.push_back ({ "Drum Kit", Drums, 0 });
            for (int p = 0; p < 128; ++p) rows.push_back ({ GM::names[p], Patch, p });
            for (size_t i = 0; i < plugins.size(); ++i) rows.push_back ({ plugins[i].name + "  (" + plugins[i].pluginFormatName + ")", Plugin, (int) i });
        }
        else
        {
            if (openCat < 16) for (int p = openCat * 8; p < openCat * 8 + 8; ++p) rows.push_back ({ GM::names[p], Patch, p });
            else { for (size_t i = 0; i < plugins.size(); ++i) rows.push_back ({ plugins[i].name + "  (" + plugins[i].pluginFormatName + ")", Plugin, (int) i }); if (plugins.empty()) rows.push_back ({ "None found", Header, 0 }); }
        }
        list.updateContent(); list.repaint();
    }

    int getNumRows() override { return (int) rows.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool) override
    {
        if (row < 0 || row >= (int) rows.size()) return;
        auto& r = rows[(size_t) row];
        g.setColour (juce::Colour (row % 2 == 0 ? 0xff1e1e1e : 0xff262626)); g.fillRect (0, 0, w, h);
        if (r.kind == Header) { g.setColour (Theme::faint); g.setFont (Theme::font (12.0f)); g.drawText (r.text, 16, 0, w - 20, h, juce::Justification::centredLeft, true); return; }
        bool current = false;
        if (auto* t = app.selectedTrack())
            current = (r.kind == Drums && ! t->hasInstrument && t->drums) || (r.kind == Patch && ! t->hasInstrument && ! t->drums && t->program == r.value)
                      || (r.kind == Plugin && t->hasInstrument && t->instrument.name == plugins[(size_t) r.value].name);
        if (current) { g.setColour (juce::Colour (0xff2f6fcf)); g.fillRect (0, 0, w, h); }
        g.setColour (current ? juce::Colours::white : Theme::text); g.setFont (Theme::font (r.kind == Back ? 13.5f : 14.0f, r.kind == Back));
        if (r.kind == Patch || r.kind == Drums || r.kind == Plugin) Theme::drawSymbol (g, "pianokeys", juce::Rectangle<float> (10.0f, (float) h * 0.5f - 7.0f, 16.0f, 14.0f), juce::Colour (0xff4ca143));
        g.drawText (r.text, r.kind == Back ? 34 : 36, 0, w - 50, h, juce::Justification::centredLeft, true);
        if (r.kind == Category || r.kind == Back)
        {
            juce::Path chev; const float cx = r.kind == Back ? 18.0f : (float) w - 16.0f, cy = (float) h * 0.5f, d = r.kind == Back ? -1.0f : 1.0f;
            chev.startNewSubPath (cx - 3.0f * d, cy - 5.0f); chev.lineTo (cx + 2.0f * d, cy); chev.lineTo (cx - 3.0f * d, cy + 5.0f);
            g.setColour (Theme::dim); g.strokePath (chev, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }
    void listBoxItemClicked (int row, const juce::MouseEvent&) override { pick (row); }
    void pick (int row)
    {
        if (row < 0 || row >= (int) rows.size()) return;
        auto& r = rows[(size_t) row];
        if (r.kind == Category) { openCat = r.value; rebuild(); list.scrollToEnsureRowIsOnscreen (0); return; }
        if (r.kind == Back) { openCat = -1; rebuild(); return; }
        auto* t = app.selectedTrack();
        if (t == nullptr) return;
        const int id = t->id;
        if (r.kind == Drums) app.setProgram (id, 0, true);
        else if (r.kind == Patch) app.setProgram (id, r.value, false);
        else if (r.kind == Plugin) { app.setInstrumentPlugin (id, plugins[(size_t) r.value]); return; }
        else return;
        // short preview
        app.liveNoteOn (r.kind == Drums ? 38 : 60, 96);
        juce::Timer::callAfterDelay (350, [this, k = r.kind] { app.liveNoteOff (k == Drums ? 38 : 60); });
    }
};
