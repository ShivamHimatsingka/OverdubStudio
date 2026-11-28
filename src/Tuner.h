#pragma once
#include "App.h"

/** Pitch detection and a tuner window for the audio input (a guitar, a voice). The pitch comes from the YIN method: the difference function of the signal with itself,
    normalised, and the first lag where it dips under a threshold. */
namespace Tuner
{
    /** Returns the frequency in Hz, or 0 if there is no clear pitch. confidence is 0..1. */
    inline double detect (const float* x, int n, double sr, double* confidence = nullptr, double minHz = 40.0, double maxHz = 1500.0)
    {
        const int maxLag = juce::jmin (n / 2, (int) (sr / minHz)), minLag = juce::jmax (2, (int) (sr / maxHz));
        if (maxLag <= minLag + 2) return 0.0;
        double energy = 0; for (int i = 0; i < n; ++i) energy += (double) x[i] * x[i];
        if (energy / n < 1.0e-6) { if (confidence) *confidence = 0; return 0.0; }
        std::vector<double> d ((size_t) maxLag + 1, 0.0), cm ((size_t) maxLag + 1, 1.0);
        const int w = n - maxLag;
        for (int tau = 1; tau <= maxLag; ++tau) { double s = 0; for (int i = 0; i < w; ++i) { const double diff = (double) x[i] - x[i + tau]; s += diff * diff; } d[(size_t) tau] = s; }
        double run = 0;
        for (int tau = 1; tau <= maxLag; ++tau) { run += d[(size_t) tau]; cm[(size_t) tau] = run > 0 ? d[(size_t) tau] * tau / run : 1.0; }
        int best = -1;
        for (int tau = minLag; tau < maxLag; ++tau)
            if (cm[(size_t) tau] < 0.15) { while (tau + 1 < maxLag && cm[(size_t) tau + 1] < cm[(size_t) tau]) ++tau; best = tau; break; }
        if (best < 0) { if (confidence) *confidence = 0; return 0.0; }
        const double a = cm[(size_t) best - 1], b = cm[(size_t) best], c = cm[(size_t) juce::jmin (best + 1, maxLag)];
        const double denom = a - 2.0 * b + c;
        const double shift = std::abs (denom) > 1.0e-12 ? 0.5 * (a - c) / denom : 0.0;
        if (confidence) *confidence = juce::jlimit (0.0, 1.0, 1.0 - b);
        return sr / (best + shift);
    }
    /** Note number (fractional) of a frequency, with A4 at refHz. */
    inline double noteOf (double hz, double refHz = 440.0) { return 69.0 + 12.0 * std::log2 (hz / refHz); }
    inline juce::String noteName (int midi) { static const char* n[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; return juce::String (n[((midi % 12) + 12) % 12]) + juce::String (midi / 12 - 1); }
}

class TunerWindow : public juce::DocumentWindow
{
public:
    TunerWindow (AppState& a, std::function<void()> onClosed) : DocumentWindow ("Tuner", Theme::bg, DocumentWindow::closeButton | DocumentWindow::minimiseButton), closed (std::move (onClosed))
    {
        setUsingNativeTitleBar (true);
        panel = new Panel (a); setContentOwned (panel, true);
        setResizable (true, false); setResizeLimits (300, 220, 1200, 700); setAlwaysOnTop (true);
        centreWithSize (440, 300); setVisible (true);
    }
    ~TunerWindow() override { clearContentComponent(); }
    void closeButtonPressed() override { if (closed) closed(); }
private:
    struct Panel : juce::Component, private juce::Timer
    {
        explicit Panel (AppState& a) : app (a)
        {
            ref.setSliderStyle (juce::Slider::LinearHorizontal); ref.setRange (415, 466, 1); ref.setValue (440, juce::dontSendNotification); ref.setTextBoxStyle (juce::Slider::TextBoxRight, false, 60, 20);
            ref.setTextValueSuffix (" Hz"); addAndMakeVisible (ref);
            app.engine.enableInputs();
            startTimerHz (30); setSize (440, 300);
        }
        void paint (juce::Graphics& g) override
        {
            g.fillAll (Theme::bg);
            auto r = getLocalBounds().reduced (16); auto top = r.removeFromTop (r.getHeight() - 36);
            const bool has = freq > 0;
            g.setColour (has ? Theme::text : Theme::faint); g.setFont (Theme::font (top.getHeight() * 0.38f, true));
            g.drawText (has ? Tuner::noteName (note) : "--", top.removeFromTop (top.getHeight() * 0.55f), juce::Justification::centred);
            g.setColour (Theme::dim); g.setFont (Theme::font (14.0f));
            g.drawText (has ? juce::String (freq, 1) + " Hz     " + juce::String (cents >= 0 ? "+" : "") + juce::String ((int) std::lround (cents)) + " cents" : "Play a note into the audio input", top.removeFromTop (22), juce::Justification::centred);
            auto bar = top.reduced (10, 6).withHeight (juce::jmax (30, top.getHeight() - 6)).toFloat();
            const float cx = bar.getCentreX();
            g.setColour (juce::Colours::white.withAlpha (0.08f)); g.fillRoundedRectangle (bar, 8.0f);
            for (int c = -50; c <= 50; c += 10)
            {
                const float x = cx + (float) c / 50.0f * bar.getWidth() * 0.5f;
                g.setColour (juce::Colours::white.withAlpha (c == 0 ? 0.6f : 0.2f)); g.fillRect (x - 0.5f, bar.getY() + (c % 50 == 0 ? 4.0f : 10.0f), 1.0f, bar.getHeight() - (c % 50 == 0 ? 8.0f : 20.0f));
            }
            if (has)
            {
                const bool inTune = std::abs (cents) < 5.0;
                g.setColour (inTune ? juce::Colour (0xff34c759) : (std::abs (cents) < 20 ? juce::Colour (0xffffd60a) : juce::Colour (0xffff453a)));
                const float x = cx + (float) juce::jlimit (-50.0, 50.0, cents) / 50.0f * bar.getWidth() * 0.5f;
                g.fillRoundedRectangle (x - 4.0f, bar.getY() + 2.0f, 8.0f, bar.getHeight() - 4.0f, 3.0f);
            }
            g.setColour (Theme::dim); g.setFont (Theme::font (11.0f)); g.drawText ("Reference A4", getLocalBounds().removeFromBottom (36).reduced (16, 0).removeFromLeft (100), juce::Justification::centredLeft);
        }
        void resized() override { auto r = getLocalBounds().removeFromBottom (36).reduced (16, 6); r.removeFromLeft (100); ref.setBounds (r); }
        void timerCallback() override
        {
            std::vector<float> buf (4096);
            app.engine.copyTunerInput (buf.data(), 4096);
            double conf = 0; const double hz = Tuner::detect (buf.data(), 4096, app.engine.getSampleRate(), &conf);
            if (hz > 0 && conf > 0.8)
            {
                const double nn = Tuner::noteOf (hz, ref.getValue());
                const double smooth = freq > 0 ? 0.6 : 0.0;
                freq = smooth * freq + (1.0 - smooth) * hz; note = (int) std::lround (nn); cents = (Tuner::noteOf (freq, ref.getValue()) - note) * 100.0;
                hold = 10;
            }
            else if (--hold <= 0) freq = 0;
            repaint();
        }
        AppState& app; juce::Slider ref; double freq = 0, cents = 0; int note = 69, hold = 0;
    };
    Panel* panel = nullptr; std::function<void()> closed;
};
