#pragma once
// A small settings window built from rows (switches, choices, text, numbers, buttons), used by the many dialogs Logic has in its menus.
#include <juce_gui_basics/juce_gui_basics.h>
#include "NativeMenu.h"

struct FormRow
{
    enum Kind { Toggle, Choice, Text, Number, Button, Info, Heading } kind = Info;
    juce::String label;
    juce::StringArray options;
    std::function<bool()> getB; std::function<void (bool)> setB;
    std::function<int()> getI; std::function<void (int)> setI;
    std::function<juce::String()> getS; std::function<void (const juce::String&)> setS;
    std::function<void()> action;
    double lo = 0, hi = 100;
    static FormRow toggle (const juce::String& l, std::function<bool()> g, std::function<void (bool)> s) { FormRow r; r.kind = Toggle; r.label = l; r.getB = std::move (g); r.setB = std::move (s); return r; }
    static FormRow choice (const juce::String& l, juce::StringArray o, std::function<int()> g, std::function<void (int)> s) { FormRow r; r.kind = Choice; r.label = l; r.options = std::move (o); r.getI = std::move (g); r.setI = std::move (s); return r; }
    static FormRow text (const juce::String& l, std::function<juce::String()> g, std::function<void (const juce::String&)> s) { FormRow r; r.kind = Text; r.label = l; r.getS = std::move (g); r.setS = std::move (s); return r; }
    static FormRow number (const juce::String& l, double lo, double hi, std::function<int()> g, std::function<void (int)> s) { FormRow r; r.kind = Number; r.label = l; r.lo = lo; r.hi = hi; r.getI = std::move (g); r.setI = std::move (s); return r; }
    static FormRow button (const juce::String& l, std::function<void()> a) { FormRow r; r.kind = Button; r.label = l; r.action = std::move (a); return r; }
    static FormRow info (const juce::String& l) { FormRow r; r.kind = Info; r.label = l; return r; }
    static FormRow heading (const juce::String& l) { FormRow r; r.kind = Heading; r.label = l; return r; }
};

class FormPanel : public juce::Component
{
public:
    explicit FormPanel (std::vector<FormRow> r, int width = 460) : rows (std::move (r))
    {
        int y = 14;
        for (auto& row : rows)
        {
            auto* c = new Ctl(); ctl.add (c); c->row = &row; c->y = y; int h = 26;
            switch (row.kind)
            {
                case FormRow::Toggle: { auto* b = new juce::ToggleButton (row.label); b->setToggleState (row.getB(), juce::dontSendNotification); b->onClick = [&row, b] { row.setB (b->getToggleState()); }; c->comp.reset (b); break; }
                case FormRow::Choice: { auto* cb = new OverdubCombo(); for (int i = 0; i < row.options.size(); ++i) cb->addItem (row.options[i], i + 1); cb->setSelectedId (row.getI() + 1, juce::dontSendNotification); cb->onChange = [&row, cb] { row.setI (cb->getSelectedId() - 1); }; c->comp.reset (cb); break; }
                case FormRow::Text: { auto* e = new juce::TextEditor(); e->setText (row.getS(), false); e->onTextChange = [&row, e] { row.setS (e->getText()); }; c->comp.reset (e); break; }
                case FormRow::Number: { auto* e = new juce::TextEditor(); e->setInputRestrictions (6, "-0123456789"); e->setText (juce::String (row.getI()), false); e->onTextChange = [&row, e] { row.setI (juce::jlimit ((int) row.lo, (int) row.hi, e->getText().getIntValue())); }; c->comp.reset (e); break; }
                case FormRow::Button: { auto* b = new juce::TextButton (row.label); b->onClick = row.action; c->comp.reset (b); break; }
                case FormRow::Info: h = 20 * juce::jmax (1, row.label.length() / 58 + 1); break;
                case FormRow::Heading: h = 24; break;
            }
            if (c->comp != nullptr) addAndMakeVisible (*c->comp);
            c->h = h; y += h + 8;
        }
        total = y + 10; setSize (width, total);
    }
    void resized() override
    {
        for (auto* c : ctl)
        {
            if (c->comp == nullptr) continue;
            auto* r = c->row; const int lw = (r->kind == FormRow::Toggle || r->kind == FormRow::Button) ? 0 : 170;
            c->comp->setBounds (16 + lw, c->y, getWidth() - 32 - lw, c->h);
        }
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xffececec));
        for (auto* c : ctl)
        {
            auto* r = c->row;
            if (r->kind == FormRow::Heading) { g.setColour (juce::Colour (0xff6b6b6e)); g.setFont (juce::FontOptions (12.5f, juce::Font::bold)); g.drawText (r->label.toUpperCase(), 16, c->y, getWidth() - 32, c->h, juce::Justification::bottomLeft); }
            else if (r->kind == FormRow::Info) { g.setColour (juce::Colour (0xff4a4a4d)); g.setFont (juce::FontOptions (13.0f)); g.drawFittedText (r->label, 16, c->y, getWidth() - 32, c->h, juce::Justification::topLeft, 6); }
            else if (r->kind == FormRow::Choice || r->kind == FormRow::Text || r->kind == FormRow::Number) { g.setColour (juce::Colour (0xff222222)); g.setFont (juce::FontOptions (13.0f)); g.drawText (r->label, 16, c->y, 160, c->h, juce::Justification::centredLeft); }
        }
    }
private:
    struct Ctl { FormRow* row = nullptr; std::unique_ptr<juce::Component> comp; int y = 0, h = 0; };
    std::vector<FormRow> rows; juce::OwnedArray<Ctl> ctl; int total = 0;
};

class FormWindow : public juce::DocumentWindow
{
public:
    FormWindow (const juce::String& title, std::vector<FormRow> rows, int width = 460)
        : juce::DocumentWindow (title, juce::Colour (0xffececec), juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton)
    {
        setUsingNativeTitleBar (true); setContentOwned (new FormPanel (std::move (rows), width), true); centreWithSize (getWidth(), getHeight()); setResizable (false, false); setVisible (true);
    }
    void closeButtonPressed() override { delete this; }
    /** Opens a window that closes itself. */
    static void show (const juce::String& title, std::vector<FormRow> rows, int width = 460) { new FormWindow (title, std::move (rows), width); }
};
