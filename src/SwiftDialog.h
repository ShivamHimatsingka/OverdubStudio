#pragma once
#include <juce_gui_extra/juce_gui_extra.h>

// A dialog written in SwiftUI (src/swiftui/Dialogs.swift) hosted in a JUCE component. The choices it shows go in as JSON,
// what the person did comes back through onEvent (name, payload). The self-test and --juce-ui keep the JUCE dialogs.
#if JUCE_MAC
void* overdubDialogCreate (const char* kind, const char* configJson, void (*cb) (void*, const char*, const char*), void* ctx);
void* overdubDialogView (void* handle);
void overdubDialogUpdate (void* handle, const char* json);
void overdubDialogDestroy (void* handle);

class SwiftDialog : public juce::Component
{
public:
    static bool enabled()
    {
        static const bool v = ! juce::JUCEApplication::getCommandLineParameters().contains ("--test") && ! juce::JUCEApplication::getCommandLineParameters().contains ("--juce-ui");
        return v;
    }
    std::function<void (const juce::String&, const juce::var&)> onEvent;

    SwiftDialog (const char* kind, const juce::var& config)
    {
        handle = overdubDialogCreate (kind, juce::JSON::toString (config, true).toRawUTF8(), &SwiftDialog::trampoline, this);
        host.setView (overdubDialogView (handle));
        addAndMakeVisible (host);
    }
    ~SwiftDialog() override { host.setView (nullptr); overdubDialogDestroy (handle); }
    void update (const juce::var& config) { overdubDialogUpdate (handle, juce::JSON::toString (config, true).toRawUTF8()); }
    void resized() override { host.setBounds (getLocalBounds()); }

private:
    void* handle = nullptr;
    juce::NSViewComponent host;
    static void trampoline (void* ctx, const char* name, const char* json)
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<SwiftDialog> ((SwiftDialog*) ctx), n = juce::String::fromUTF8 (name), j = juce::String::fromUTF8 (json)]
                                         { if (safe != nullptr && safe->onEvent) safe->onEvent (n, juce::JSON::parse (j)); });
    }
};
#else
class SwiftDialog : public juce::Component { public: static bool enabled() { return false; } };
#endif
