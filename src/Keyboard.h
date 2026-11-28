#pragma once
#include "App.h"

/** An on-screen piano that plays the record-enabled (or selected) instrument track, like a hardware keyboard would. Clicking and dragging across the keys plays them;
    the velocity slider sets how hard, Hold keeps notes sounding until it is switched off, and the octave buttons move the range. */
class VirtualKeyboard : public juce::DocumentWindow
{
public:
    explicit VirtualKeyboard (AppState& a, std::function<void()> onClosed)
        : DocumentWindow ("Keyboard", Theme::bg, DocumentWindow::closeButton | DocumentWindow::minimiseButton), closed (std::move (onClosed))
    {
        setUsingNativeTitleBar (true);
        panel = new Panel (a);
        setContentOwned (panel, true);
        setResizable (true, false);
        setResizeLimits (520, 140, 2400, 400);
        setAlwaysOnTop (true);
        centreWithSize (940, 176);
        if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()) setTopLeftPosition (d->userArea.getCentreX() - getWidth() / 2, d->userArea.getBottom() - getHeight() - 40);
        setVisible (true);
    }
    ~VirtualKeyboard() override { clearContentComponent(); }
    void closeButtonPressed() override { if (closed) closed(); }

private:
    struct Panel : juce::Component, private juce::MidiKeyboardState::Listener, private juce::Timer
    {
        explicit Panel (AppState& a) : app (a), kb (state, juce::MidiKeyboardComponent::horizontalKeyboard)
        {
            kb.clearKeyMappings();                              // the app's own musical typing handles the computer keyboard
            kb.setAvailableRange (24, 108); kb.setLowestVisibleKey (48); kb.setOctaveForMiddleC (4);
            kb.setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, Theme::accent.withAlpha (0.75f));
            kb.setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, Theme::accent.withAlpha (0.25f));
            kb.setColour (juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour (0xffe8e9ec));
            kb.setColour (juce::MidiKeyboardComponent::blackNoteColourId, juce::Colour (0xff17171a));
            kb.setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId, juce::Colour (0xff6b6e76));
            kb.setColour (juce::MidiKeyboardComponent::shadowColourId, juce::Colours::black.withAlpha (0.4f));
            kb.setKeyWidth (28.0f);
            kb.setWantsKeyboardFocus (false);
            addAndMakeVisible (kb);
            vel.setSliderStyle (juce::Slider::LinearHorizontal); vel.setRange (1, 127, 1); vel.setValue (96, juce::dontSendNotification); vel.setTextBoxStyle (juce::Slider::TextBoxRight, false, 38, 20);
            vel.setColour (juce::Slider::trackColourId, Theme::accent);
            addAndMakeVisible (vel);
            for (auto* b : { &down, &up }) { addAndMakeVisible (*b); b->setWantsKeyboardFocus (false); }
            for (auto* b : { &hold, &typing }) { addAndMakeVisible (*b); b->setWantsKeyboardFocus (false); }
            hold.setClickingTogglesState (true); typing.setClickingTogglesState (true);
            down.onClick = [this] { kb.setLowestVisibleKey (juce::jmax (0, kb.getLowestVisibleKey() - 12)); };
            up.onClick = [this] { kb.setLowestVisibleKey (juce::jmin (96, kb.getLowestVisibleKey() + 12)); };
            hold.onClick = [this] { if (! hold.getToggleState()) releaseHeld(); };
            typing.onClick = [this] { app.musicalTyping = typing.getToggleState(); app.refresh(); };
            for (auto* l : { &velLabel, &target }) { l->setFont (Theme::font (12.0f)); l->setColour (juce::Label::textColourId, Theme::dim); addAndMakeVisible (*l); }
            velLabel.setText ("Velocity", juce::dontSendNotification);
            state.addListener (this);
            startTimerHz (6);
            timerCallback();
            setSize (940, 176);
        }
        ~Panel() override { releaseHeld(); state.removeListener (this); }
        void paint (juce::Graphics& g) override { g.fillAll (Theme::bg); }
        void resized() override
        {
            auto r = getLocalBounds().reduced (10, 8);
            auto top = r.removeFromTop (26);
            down.setBounds (top.removeFromLeft (34)); top.removeFromLeft (4); up.setBounds (top.removeFromLeft (34)); top.removeFromLeft (14);
            hold.setBounds (top.removeFromLeft (64)); top.removeFromLeft (6); typing.setBounds (top.removeFromLeft (132)); top.removeFromLeft (14);
            velLabel.setBounds (top.removeFromLeft (60)); vel.setBounds (top.removeFromLeft (190)); top.removeFromLeft (14);
            target.setBounds (top);
            r.removeFromTop (6);
            kb.setBounds (r);
            kb.setKeyWidth (juce::jmax (18.0f, (float) r.getWidth() / 24.0f));
        }

        AppState& app;
        juce::MidiKeyboardState state;
        juce::MidiKeyboardComponent kb;
        juce::Slider vel;
        juce::TextButton down { "<" }, up { ">" };
        juce::ToggleButton hold { "Hold" }, typing { "Computer keys" };
        juce::Label velLabel, target;
        std::set<int> sounding;

    private:
        void handleNoteOn (juce::MidiKeyboardState*, int, int note, float) override
        {
            if (fromApp) return;
            if (sounding.count (note)) app.liveNoteOff (note);
            sounding.insert (note);
            app.liveNoteOn (note, (int) vel.getValue());
        }
        void handleNoteOff (juce::MidiKeyboardState*, int, int note, float) override
        {
            if (fromApp || ! sounding.count (note)) return;
            if (hold.getToggleState()) return;                  // held: the note keeps sounding until Hold is switched off
            sounding.erase (note);
            app.liveNoteOff (note);
        }
        void releaseHeld() { for (int n : std::set<int> (sounding)) { app.liveNoteOff (n); } sounding.clear(); }
        void timerCallback() override
        {
            typing.setToggleState (app.musicalTyping, juce::dontSendNotification);
            auto targets = app.liveTargets();
            juce::String text = "Not playing anything: select an instrument track";
            if (! targets.empty())
            {
                juce::StringArray names; for (int id : targets) if (auto* t = app.song.track (id)) names.add (t->name);
                text = "Playing  " + names.joinIntoString (", ");
            }
            if (target.getText() != text) target.setText (text, juce::dontSendNotification);
        }
        bool fromApp = false;
    };
    Panel* panel = nullptr;
    std::function<void()> closed;
};
