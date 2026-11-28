#pragma once
#include "SwiftDialog.h"

// OdAlert: the alert and prompt windows of the app. In the real app they are SwiftUI (src/swiftui/Dialogs.swift, kind "alert");
// the self-test and --juce-ui use juce::AlertWindow. The calls are the ones juce::AlertWindow has (addButton, addTextEditor,
// getTextEditorContents, enterModalState and the show... functions), so call sites only change the class name.
class OdAlert : public juce::DocumentWindow
{
public:
    OdAlert (const juce::String& title, const juce::String& message, juce::MessageBoxIconType icon = juce::MessageBoxIconType::NoIcon)
        : juce::DocumentWindow (title, juce::Colour (0xff292d30), juce::DocumentWindow::closeButton), titleText (title), messageText (message)
    {
        if (! SwiftDialog::enabled()) legacy = std::make_unique<juce::AlertWindow> (title, message, icon);
        setUsingNativeTitleBar (true); setResizable (false, false);
    }
    ~OdAlert() override { setVisible (false); }

    void addButton (const juce::String& text, int returnValue, const juce::KeyPress& shortcut = {}, const juce::KeyPress& shortcut2 = {})
    {
        if (legacy) { legacy->addButton (text, returnValue, shortcut, shortcut2); return; }
        buttons.add (text); values.add (returnValue);
    }
    void addTextEditor (const juce::String& name, const juce::String& initial, const juce::String& label = {}, bool password = false)
    {
        if (legacy) { legacy->addTextEditor (name, initial, label, password); return; }
        fieldName = name; fieldText = initial; fieldLabel = label;
    }
    juce::String getTextEditorContents (const juce::String& name) const { return legacy ? legacy->getTextEditorContents (name) : (name == fieldName ? fieldText : juce::String()); }

    void enterModalState (bool takeFocus, juce::ModalComponentManager::Callback* cb = nullptr, bool deleteWhenDismissed = false)
    {
        if (legacy) { legacy->enterModalState (takeFocus, cb, deleteWhenDismissed); legacy.release(); delete this; return; }     // the juce window owns itself from here
        callback.reset (cb); selfDelete = deleteWhenDismissed;
        if (buttons.isEmpty()) { buttons.add ("OK"); values.add (1); }
        auto* o = new juce::DynamicObject(); juce::var cfg (o);
        juce::Array<juce::var> b; for (auto& s : buttons) b.add (s);
        o->setProperty ("title", titleText); o->setProperty ("message", messageText); o->setProperty ("buttons", b);
        if (fieldName.isNotEmpty()) o->setProperty ("field", fieldText);
        auto* sd = new SwiftDialog ("alert", cfg);
        const int lines = juce::jmax (1, messageText.length() / 52 + 1 + messageText.retainCharacters ("\n").length());
        const int h = 118 + lines * 18 + (fieldName.isNotEmpty() ? 40 : 0);
        sd->setSize (440, h);
        sd->onEvent = [this] (const juce::String& name, const juce::var& v)
        {
            if (name != "button") return;
            const int i = juce::jlimit (0, values.size() - 1, (int) v["i"]); fieldText = v["text"].toString();
            finish (values[i]);
        };
        setContentOwned (sd, true); centreWithSize (440, h + getTitleBarHeight()); setVisible (true); toFront (true);
    }
    void closeButtonPressed() override { finish (values.isEmpty() ? 0 : values[values.size() - 1] == 1 ? 0 : values[values.size() - 1]); }

    static void showMessageBoxAsync (juce::MessageBoxIconType icon, const juce::String& title, const juce::String& message, const juce::String& button = {}, juce::Component* = nullptr, juce::ModalComponentManager::Callback* cb = nullptr)
    {
        if (! SwiftDialog::enabled()) { juce::AlertWindow::showMessageBoxAsync (icon, title, message, button, nullptr, cb); return; }
        auto* a = new OdAlert (title, message, icon); a->addButton (button.isEmpty() ? "OK" : button, 1); a->enterModalState (true, cb, true);
    }
    static void showOkCancelBox (juce::MessageBoxIconType icon, const juce::String& title, const juce::String& message, const juce::String& b1 = {}, const juce::String& b2 = {}, juce::Component* assoc = nullptr, juce::ModalComponentManager::Callback* cb = nullptr)
    {
        if (! SwiftDialog::enabled()) { juce::AlertWindow::showOkCancelBox (icon, title, message, b1, b2, assoc, cb); return; }
        auto* a = new OdAlert (title, message, icon); a->addButton (b1.isEmpty() ? "OK" : b1, 1); a->addButton (b2.isEmpty() ? "Cancel" : b2, 0); a->enterModalState (true, cb, true);
    }
    static void showYesNoCancelBox (juce::MessageBoxIconType icon, const juce::String& title, const juce::String& message, const juce::String& b1 = {}, const juce::String& b2 = {}, const juce::String& b3 = {}, juce::Component* assoc = nullptr, juce::ModalComponentManager::Callback* cb = nullptr)
    {
        if (! SwiftDialog::enabled()) { juce::AlertWindow::showYesNoCancelBox (icon, title, message, b1, b2, b3, assoc, cb); return; }
        auto* a = new OdAlert (title, message, icon); a->addButton (b1.isEmpty() ? "Yes" : b1, 1); a->addButton (b2.isEmpty() ? "No" : b2, 2); a->addButton (b3.isEmpty() ? "Cancel" : b3, 0); a->enterModalState (true, cb, true);
    }

private:
    void finish (int result)
    {
        setVisible (false);
        if (callback != nullptr) { std::unique_ptr<juce::ModalComponentManager::Callback> cb (std::move (callback)); cb->modalStateFinished (result); }
        if (selfDelete) juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<OdAlert> (this)] { delete safe.getComponent(); });
    }
    juce::String titleText, messageText, fieldName, fieldText, fieldLabel;
    juce::StringArray buttons; juce::Array<int> values;
    std::unique_ptr<juce::AlertWindow> legacy;
    std::unique_ptr<juce::ModalComponentManager::Callback> callback; bool selfDelete = false;
};
