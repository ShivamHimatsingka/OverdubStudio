#pragma once
#include "Ops.h"

/** Offline processing of one audio region with one of the app's effects: the effect's own window opens with all its controls, and Process runs the region through it and replaces
    the region's audio with the result (undo brings the original back). */
class AudioSuiteWindow : public juce::DocumentWindow
{
public:
    AudioSuiteWindow (AppState& a, int regionId, const juce::String& effect, std::function<void()> onClosed)
        : DocumentWindow ("Process: " + effect, Theme::bg, DocumentWindow::closeButton), closed (std::move (onClosed))
    {
        setUsingNativeTitleBar (true);
        fx = Builtin::create (effect);
        if (fx == nullptr) return;
        panel = new Panel (a, regionId, *fx, [this] { if (closed) closed(); });
        setContentOwned (panel, true);
        centreWithSize (getWidth(), getHeight());
        setAlwaysOnTop (true);
        setVisible (true);
    }
    bool ok() const { return fx != nullptr; }
    ~AudioSuiteWindow() override { clearContentComponent(); }
    void closeButtonPressed() override { if (closed) closed(); }
private:
    struct Panel : juce::Component
    {
        Panel (AppState& a, int rid, juce::AudioProcessor& p, std::function<void()> done) : app (a), regionId (rid), fx (p), finished (std::move (done))
        {
            if (fx.hasEditor()) editor.reset (fx.createEditorIfNeeded()); else editor = std::make_unique<juce::GenericAudioProcessorEditor> (fx);
            addAndMakeVisible (*editor);
            for (auto* b : { &process, &cancel }) { addAndMakeVisible (*b); b->setWantsKeyboardFocus (false); }
            process.onClick = [this]
            {
                juce::String err;
                if (! Ops::applyEffectToRegion (app, regionId, fx, err)) AppState::showError ("Could not process the region", err);
                if (finished) finished();
            };
            cancel.onClick = [this] { if (finished) finished(); };
            const int w = juce::jmax (420, editor->getWidth()), h = editor->getHeight();
            setSize (w, h + 54);
        }
        void paint (juce::Graphics& g) override { g.fillAll (Theme::bg); g.setColour (Theme::line); g.fillRect (0, getHeight() - 54, getWidth(), 1); }
        void resized() override
        {
            editor->setTopLeftPosition ((getWidth() - editor->getWidth()) / 2, 0);
            auto r = getLocalBounds().removeFromBottom (54).reduced (12, 10);
            process.setBounds (r.removeFromRight (150)); r.removeFromRight (8); cancel.setBounds (r.removeFromRight (100));
        }
        AppState& app; int regionId; juce::AudioProcessor& fx; std::function<void()> finished;
        std::unique_ptr<juce::AudioProcessorEditor> editor; juce::TextButton process { "Process Region" }, cancel { "Cancel" };
    };
    std::unique_ptr<juce::AudioProcessor> fx; Panel* panel = nullptr; std::function<void()> closed;
};
