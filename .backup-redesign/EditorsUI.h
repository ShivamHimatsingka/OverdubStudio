#pragma once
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
    }

    void sync()
    {
        const int count = app.engine.known.getNumTypes();
        if (rows.empty() || count != pluginCount)
        {
            pluginCount = count; rows.clear(); plugins.clear();
            rows.push_back ({ "DRUMS", Header, 0 });
            rows.push_back ({ "Drum Kit", Drums, 0 });
            for (int p = 0; p < 128; ++p)
            {
                if (p % 8 == 0) rows.push_back ({ juce::String (GM::families[p / 8]).toUpperCase(), Header, 0 });
                rows.push_back ({ GM::names[p], Patch, p });
            }
            rows.push_back ({ "PLUG-IN INSTRUMENTS", Header, 0 });
            for (auto& d : app.engine.known.getTypes())
                if (d.isInstrument) { plugins.push_back (d); rows.push_back ({ d.name + "  (" + d.pluginFormatName + ")", Plugin, (int) plugins.size() - 1 }); }
            if (plugins.empty()) rows.push_back ({ app.engine.isScanning() ? "Scanning..." : "None found", Header, 0 });
            list.updateContent();
        }
        list.repaint(); repaint();
    }

    void resized() override { list.setBounds (getLocalBounds().withTrimmedTop (36)); }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::panel);
        g.setColour (Theme::panel2); g.fillRect (0, 0, getWidth(), 36);
        g.setColour (Theme::line); g.fillRect (0, 35, getWidth(), 1); g.fillRect (getWidth() - 1, 0, 1, getHeight());
        auto* t = app.selectedTrack();
        g.setColour (Theme::text); g.setFont (Theme::font (14.0f, true));
        const int tw = (int) juce::GlyphArrangement::getStringWidth (Theme::font (14.0f, true), "Library");
        g.drawText ("Library", 12, 0, tw + 4, 36, juce::Justification::centredLeft);
        g.setColour (Theme::dim); g.setFont (Theme::font (14.0f));
        g.drawText (t != nullptr ? t->name : juce::String(), 12 + tw + 10, 0, getWidth() - tw - 34, 36, juce::Justification::centredLeft, true);
    }

private:
    enum Kind { Header, Drums, Patch, Plugin };
    struct Row { juce::String text; Kind kind; int value; };
    AppState& app;
    juce::ListBox list;
    std::vector<Row> rows;
    std::vector<juce::PluginDescription> plugins;
    int pluginCount = -1;

    int getNumRows() override { return (int) rows.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool) override
    {
        if (row < 0 || row >= (int) rows.size()) return;
        auto& r = rows[(size_t) row];
        if (r.kind == Header)
        {
            g.setColour (Theme::faint); g.setFont (Theme::font (9.5f, true));
            g.drawText (r.text, 12, 0, w - 16, h, juce::Justification::bottomLeft, true);
            return;
        }
        bool current = false;
        if (auto* t = app.selectedTrack())
            current = (r.kind == Drums && ! t->hasInstrument && t->drums) || (r.kind == Patch && ! t->hasInstrument && ! t->drums && t->program == r.value)
                      || (r.kind == Plugin && t->hasInstrument && t->instrument.name == plugins[(size_t) r.value].name);
        if (current) { g.setColour (juce::Colour (0xff2f6fcf)); g.fillRect (0, 0, w, h); }
        g.setColour (current ? juce::Colours::white : Theme::text); g.setFont (Theme::font (13.5f));
        g.drawText (r.text, 20, 0, w - 24, h, juce::Justification::centredLeft, true);
    }
    void listBoxItemClicked (int row, const juce::MouseEvent&) override
    {
        auto* t = app.selectedTrack();
        if (t == nullptr || row < 0 || row >= (int) rows.size()) return;
        auto& r = rows[(size_t) row];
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
