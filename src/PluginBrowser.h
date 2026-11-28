#pragma once
#include "App.h"

/** A searchable list of every effect (or instrument) that can be put on a channel: the app's own effects and every installed Audio Unit and VST3.
    Type to filter (every word has to match the name, the maker, the category or the format), use the arrow keys and Return, or double-click.
    Recently used ones come first while the search is empty. */
class PluginBrowser : public juce::Component, private juce::ListBoxModel, private juce::TextEditor::Listener
{
public:
    struct Item
    {
        juce::String name, maker, format, category;
        bool builtin = false; int builtinIndex = -1;
        juce::PluginDescription desc;
        juce::String key() const { return builtin ? "builtin:" + name : desc.createIdentifierString(); }
    };

    PluginBrowser (AppState& a, bool wantInstruments, std::function<void (const Item&)> picked)
        : app (a), instruments (wantInstruments), onPick (std::move (picked)), search (*this)
    {
        if (! instruments)
        {
            const auto names = Builtin::names();
            for (int i = 0; i < names.size(); ++i) { Item it; it.name = names[i]; it.maker = "Overdub"; it.format = "Built-in"; it.builtin = true; it.builtinIndex = i; it.category = "effect"; all.push_back (it); }
        }
        if (instruments) { Item it; it.name = "Overdub Synth"; it.maker = "Overdub"; it.format = "Built-in"; it.builtin = true; it.category = "synthesizer"; all.push_back (it); }
        for (auto& d : app.engine.known.getTypes())
        {
            if (d.isInstrument != instruments) continue;
            Item it; it.name = d.name; it.maker = d.manufacturerName; it.format = d.pluginFormatName == "AudioUnit" ? "AU" : d.pluginFormatName; it.category = d.category; it.desc = d; all.push_back (it);
        }
        std::sort (all.begin(), all.end(), [] (const Item& x, const Item& y) { return x.name.compareIgnoreCase (y.name) < 0; });
        for (auto& it : all) if (it.format == "AU") hasAU.insert (it.name.toLowerCase() + "|" + it.maker.toLowerCase());
        search.setTextToShowWhenEmpty ((instruments ? "Search " : "Search ") + juce::String ((int) all.size()) + (instruments ? " instruments" : " effects") + " by name, maker or type", Theme::faint);
        search.setFont (Theme::font (15.0f)); search.setColour (juce::TextEditor::backgroundColourId, juce::Colours::white.withAlpha (0.08f));
        search.setColour (juce::TextEditor::textColourId, Theme::text); search.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        search.setColour (juce::TextEditor::focusedOutlineColourId, Theme::accent);
        search.setIndents (10, 6); search.setReturnKeyStartsNewLine (false);
        search.addListener (this);
        addAndMakeVisible (search);
        for (auto* b : { &fAll, &fBuiltin, &fAU, &fVST })
        {
            b->setRadioGroupId (88); b->setClickingTogglesState (true); b->setWantsKeyboardFocus (false);
            b->onClick = [this] { refilter(); };
            addAndMakeVisible (*b);
        }
        fAll.setToggleState (true, juce::dontSendNotification);
        fAll.setConnectedEdges (juce::Button::ConnectedOnRight); fBuiltin.setConnectedEdges (juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
        fAU.setConnectedEdges (juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight); fVST.setConnectedEdges (juce::Button::ConnectedOnLeft);

        list.setModel (this); list.setRowHeight (34); list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        list.setWantsKeyboardFocus (false);
        addAndMakeVisible (list);
        setSize (470, 540);
        refilter();
        search.grabKeyboardFocus();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff232327));
        g.setColour (Theme::dim); g.setFont (Theme::font (11.0f));
        g.drawText (status, getLocalBounds().removeFromBottom (22).reduced (12, 0), juce::Justification::centredLeft);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (10);
        search.setBounds (r.removeFromTop (34)); r.removeFromTop (8);
        auto f = r.removeFromTop (26);
        const int each = f.getWidth() / 4;
        fAll.setBounds (f.removeFromLeft (each)); fBuiltin.setBounds (f.removeFromLeft (each)); fAU.setBounds (f.removeFromLeft (each)); fVST.setBounds (f);
        r.removeFromTop (8);
        r.removeFromBottom (18);
        list.setBounds (r);
    }

    // for tests and scripting
    void setSearchText (const juce::String& t) { search.setText (t, false); refilter(); }
    int resultCount() const { return (int) shown.size(); }
    juce::String resultName (int i) const { return i >= 0 && i < (int) shown.size() ? all[(size_t) shown[(size_t) i]].name : juce::String(); }
    void chooseRow (int i) { choose (i); }

    /** Recently used plug-ins (by key), newest first; kept for the session and written to the settings by the caller if wanted. */
    static std::vector<juce::String>& recents (bool instruments) { static std::vector<juce::String> fx, inst; return instruments ? inst : fx; }

    /** Opens the browser under a point on the screen. */
    static void show (AppState& a, bool instruments, juce::Point<int> screenPoint, std::function<void (const Item&)> picked)
    {
        auto box = std::make_unique<PluginBrowser> (a, instruments, std::move (picked));
        juce::CallOutBox::launchAsynchronously (std::move (box), juce::Rectangle<int> (screenPoint.x, screenPoint.y, 1, 1), nullptr);
    }

private:
    struct Search : juce::TextEditor
    {
        explicit Search (PluginBrowser& b) : owner (b) {}
        bool keyPressed (const juce::KeyPress& k) override
        {
            if (k == juce::KeyPress::downKey) { owner.move (1); return true; }
            if (k == juce::KeyPress::upKey) { owner.move (-1); return true; }
            if (k == juce::KeyPress::pageDownKey) { owner.move (8); return true; }
            if (k == juce::KeyPress::pageUpKey) { owner.move (-8); return true; }
            if (k == juce::KeyPress::returnKey) { owner.choose (owner.list.getSelectedRow()); return true; }
            if (k == juce::KeyPress::escapeKey) { if (auto* c = owner.findParentComponentOfClass<juce::CallOutBox>()) c->dismiss(); return true; }
            return juce::TextEditor::keyPressed (k);
        }
        PluginBrowser& owner;
    };

    AppState& app; bool instruments;
    std::function<void (const Item&)> onPick;
    std::vector<Item> all; std::vector<int> shown; std::set<juce::String> hasAU;
    Search search;
    juce::ListBox list;
    juce::TextButton fAll { "All" }, fBuiltin { "Built-in" }, fAU { "Audio Units" }, fVST { "VST3" };
    juce::String status;

    void textEditorTextChanged (juce::TextEditor&) override { refilter(); }
    void move (int d) { const int n = (int) shown.size(); if (n == 0) return; list.selectRow (juce::jlimit (0, n - 1, juce::jmax (0, list.getSelectedRow()) + d)); }
    void choose (int row)
    {
        if (row < 0 || row >= (int) shown.size()) return;
        const Item it = all[(size_t) shown[(size_t) row]];
        auto& rec = recents (instruments);
        std::erase (rec, it.key()); rec.insert (rec.begin(), it.key()); if (rec.size() > 12) rec.resize (12);
        if (auto* c = findParentComponentOfClass<juce::CallOutBox>()) c->dismiss();
        if (onPick) onPick (it);
    }
    static bool matches (const Item& it, const juce::StringArray& words)
    {
        const auto hay = (it.name + " " + it.maker + " " + it.category + " " + it.format).toLowerCase();
        for (auto& w : words) if (! hay.contains (w)) return false;
        return true;
    }
    void refilter()
    {
        const auto words = juce::StringArray::fromTokens (search.getText().toLowerCase().trim(), " ", "");
        const bool onlyBuiltin = fBuiltin.getToggleState(), onlyAU = fAU.getToggleState(), onlyVST = fVST.getToggleState();
        std::vector<std::pair<int, int>> scored;                       // index, rank (lower first)
        const auto& rec = recents (instruments);
        for (int i = 0; i < (int) all.size(); ++i)
        {
            auto& it = all[(size_t) i];
            if (onlyBuiltin && ! it.builtin) continue;
            if (onlyAU && it.format != "AU") continue;
            if (onlyVST && ! it.format.startsWith ("VST")) continue;
            if (! onlyVST && it.format.startsWith ("VST") && hasAU.count (it.name.toLowerCase() + "|" + it.maker.toLowerCase())) continue;     // one entry per plug-in: the Audio Unit wins unless VST3 is chosen
            if (! matches (it, words)) continue;
            int rank = 1000;
            if (words.isEmpty()) { const auto at = std::find (rec.begin(), rec.end(), it.key()); rank = at != rec.end() ? (int) (at - rec.begin()) : 500; }
            else { const auto n = it.name.toLowerCase(); rank = n.startsWith (words[0]) ? 0 : (n.contains (words[0]) ? 1 : 2); }
            scored.push_back ({ i, rank });
        }
        std::stable_sort (scored.begin(), scored.end(), [] (auto& a, auto& b) { return a.second < b.second; });
        shown.clear(); for (auto& s : scored) shown.push_back (s.first);
        status = juce::String ((int) shown.size()) + " of " + juce::String ((int) all.size()) + (words.isEmpty() && ! recents (instruments).empty() ? "   (recently used first)" : "");
        list.updateContent(); list.repaint(); repaint();
        if (! shown.empty()) list.selectRow (0, true);
    }

    int getNumRows() override { return (int) shown.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= (int) shown.size()) return;
        auto& it = all[(size_t) shown[(size_t) row]];
        if (selected) { g.setColour (Theme::accent); g.fillRoundedRectangle (2.0f, 1.0f, (float) w - 4.0f, (float) h - 2.0f, 6.0f); }
        g.setColour (selected ? juce::Colours::white : Theme::text); g.setFont (Theme::font (14.0f, true));
        g.drawText (it.name, 12, 2, w - 120, 18, juce::Justification::centredLeft, true);
        g.setColour (selected ? juce::Colours::white.withAlpha (0.8f) : Theme::dim); g.setFont (Theme::font (11.5f));
        g.drawText (it.maker.isEmpty() ? juce::String ("Unknown maker") : it.maker, 12, 18, w - 120, 14, juce::Justification::centredLeft, true);
        auto chip = juce::Rectangle<float> ((float) w - 84.0f, (float) h * 0.5f - 9.0f, 72.0f, 18.0f);
        g.setColour (juce::Colours::white.withAlpha (selected ? 0.22f : 0.09f)); g.fillRoundedRectangle (chip, 9.0f);
        g.setColour (selected ? juce::Colours::white : Theme::dim); g.setFont (Theme::font (10.5f, true));
        g.drawText (it.format, chip, juce::Justification::centred);
    }
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override { choose (row); }
    void returnKeyPressed (int row) override { choose (row); }
};
