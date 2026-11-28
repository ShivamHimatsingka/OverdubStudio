#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <vector>

// Pop-up menus and pop-up buttons drawn by macOS itself (NSMenu), so every menu in the app looks and behaves like a system menu.

struct NativeMenuItem
{
    int id = 0; juce::String text, shortcut; bool enabled = true, ticked = false, separator = false, header = false; std::vector<NativeMenuItem> sub;
};
/** Shows the menu at a screen position (the menu's top-left, in JUCE screen coordinates) and returns the chosen id (0 = dismissed). Blocks while the menu is open, like any system menu. */
int overdubShowNativeMenu (const std::vector<NativeMenuItem>& items, juce::Point<int> screenTopLeft, int minWidth, const juce::String& title = {});

/** Hands a file to AirDrop or the Mail composer (kind 0 = Mail, 1 = AirDrop). */
void overdubShareFile (const juce::String& path, int kind);

/** Movie helpers (AVFoundation): scene cuts as times in seconds, and a movie with its sound replaced by an audio file. */
std::vector<double> overdubDetectScenes (const juce::String& moviePath, double fromSec, double toSec);
bool overdubMuxMovie (const juce::String& moviePath, const juce::String& audioPath, const juce::String& outPath);

namespace NativeMenu
{
    inline std::vector<NativeMenuItem> convert (const juce::PopupMenu& m)
    {
        std::vector<NativeMenuItem> v;
        for (juce::PopupMenu::MenuItemIterator it (m); it.next();)
        {
            auto& i = it.getItem(); NativeMenuItem n;
            n.id = i.itemID; n.text = i.text; n.enabled = i.isEnabled; n.ticked = i.isTicked; n.separator = i.isSeparator; n.header = i.isSectionHeader; n.shortcut = i.shortcutKeyDescription;
            if (i.subMenu != nullptr) n.sub = convert (*i.subMenu);
            v.push_back (std::move (n));
        }
        return v;
    }
    /** Drop-in for PopupMenu::showMenuAsync: same options and callback, shown by the system. */
    inline void show (const juce::PopupMenu& m, const juce::PopupMenu::Options& o, std::function<void (int)> cb = nullptr)
    {
        auto area = o.getTargetScreenArea(); juce::Point<int> p;
        if (! area.isEmpty()) p = { area.getX(), area.getBottom() }; else p = juce::Desktop::getMousePosition();
        const int w = o.getMinimumWidth() > 0 ? o.getMinimumWidth() : (area.isEmpty() ? 0 : area.getWidth());
        const auto items = convert (m);
        juce::MessageManager::callAsync ([items, p, w, cb] { const int r = overdubShowNativeMenu (items, p, w); if (cb) cb (r); });
    }
    inline void show (const juce::PopupMenu& m, std::function<void (int)> cb = nullptr) { show (m, juce::PopupMenu::Options(), std::move (cb)); }
}

/** A ComboBox whose list is a system menu. */
class OverdubCombo : public juce::ComboBox
{
public:
    using juce::ComboBox::ComboBox;
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! isEnabled() || getRootMenu() == nullptr || getNumItems() == 0) { juce::ComboBox::mouseDown (e); return; }
        auto m = *getRootMenu(); const int cur = getSelectedId();
        for (juce::PopupMenu::MenuItemIterator it (m, true); it.next();) { /* tick the current item */ }
        auto items = NativeMenu::convert (m);
        std::function<void (std::vector<NativeMenuItem>&)> tick = [&] (std::vector<NativeMenuItem>& v) { for (auto& n : v) { if (n.id != 0 && n.id == cur) n.ticked = true; tick (n.sub); } }; tick (items);
        const auto pos = localPointToGlobal (juce::Point<int> (0, getHeight())); const int w = getWidth();
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<OverdubCombo> (this), items, pos, w] { const int r = overdubShowNativeMenu (items, pos, w); if (safe != nullptr && r != 0) safe->setSelectedId (r, juce::sendNotificationAsync); });
    }
};
