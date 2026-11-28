#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

// Screen-reader support for the parts of the interface that are drawn by hand (track rows, mixer slots, regions, notes).
// An AccessibleProxy is an invisible component laid over the drawn thing. It tells assistive software what it is
// (a title, a description, a role, a value, whether it is switched on) and what can be done to it (press, switch, change a value).

class AccessibleProxy : public juce::Component
{
public:
    struct Spec
    {
        juce::String title, description;
        juce::AccessibilityRole role = juce::AccessibilityRole::button;
        bool toggleable = false, on = false;
        std::function<void()> press, menu, toggle;
        // a value that can be read and changed (a fader, a send level)
        bool numeric = false;
        double minV = 0.0, maxV = 1.0, step = 0.01;
        std::function<double()> get;
        std::function<void (double)> set;
        std::function<juce::String (double)> format;
    };

    AccessibleProxy() { setInterceptsMouseClicks (false, false); setWantsKeyboardFocus (false); }

    void apply (juce::Rectangle<int> bounds, Spec s)
    {
        const bool shape = s.role != spec.role || s.numeric != spec.numeric || s.toggleable != spec.toggleable || (bool) s.press != (bool) spec.press || (bool) s.menu != (bool) spec.menu;
        spec = std::move (s);
        setBounds (bounds);
        setTitle (spec.title); setDescription (spec.description);
        if (shape) invalidateAccessibilityHandler();
    }
    const Spec& current() const { return spec; }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        juce::AccessibilityActions actions;
        auto* self = this;
        if (spec.press) actions.addAction (juce::AccessibilityActionType::press, [self] { if (self->spec.press) self->spec.press(); });
        if (spec.toggleable && spec.toggle) actions.addAction (juce::AccessibilityActionType::toggle, [self] { if (self->spec.toggle) self->spec.toggle(); });
        if (spec.menu) actions.addAction (juce::AccessibilityActionType::showMenu, [self] { if (self->spec.menu) self->spec.menu(); });
        std::unique_ptr<juce::AccessibilityValueInterface> value;
        if (spec.numeric) value = std::make_unique<Value> (*this);
        return std::make_unique<Handler> (*this, spec.role, std::move (actions), juce::AccessibilityHandler::Interfaces { std::move (value) });
    }

private:
    struct Value : juce::AccessibilityValueInterface
    {
        explicit Value (AccessibleProxy& p) : proxy (p) {}
        bool isReadOnly() const override { return ! proxy.spec.set; }
        double getCurrentValue() const override { return proxy.spec.get ? proxy.spec.get() : 0.0; }
        juce::String getCurrentValueAsString() const override { const double v = getCurrentValue(); return proxy.spec.format ? proxy.spec.format (v) : juce::String (v, 2); }
        void setValue (double v) override { if (proxy.spec.set) proxy.spec.set (juce::jlimit (proxy.spec.minV, proxy.spec.maxV, v)); }
        void setValueAsString (const juce::String& s) override { setValue (s.getDoubleValue()); }
        AccessibleValueRange getRange() const override { return AccessibleValueRange ({ proxy.spec.minV, proxy.spec.maxV }, proxy.spec.step); }
        AccessibleProxy& proxy;
    };
    struct Handler : juce::AccessibilityHandler
    {
        Handler (AccessibleProxy& p, juce::AccessibilityRole r, juce::AccessibilityActions a, Interfaces i) : juce::AccessibilityHandler (p, r, std::move (a), std::move (i)), proxy (p) {}
        juce::AccessibleState getCurrentState() const override
        {
            auto s = juce::AccessibilityHandler::getCurrentState();
            if (proxy.spec.toggleable) { s = s.withCheckable(); if (proxy.spec.on) s = s.withChecked(); }
            return s;
        }
        AccessibleProxy& proxy;
    };
    Spec spec;
};

/** Keeps a list of proxies in step with a list of things: creates and deletes them as the list grows and shrinks. */
template <typename Proxy = AccessibleProxy>
struct ProxyList
{
    std::vector<std::unique_ptr<Proxy>> items;
    void resize (juce::Component& parent, size_t n)
    {
        while (items.size() > n) items.pop_back();
        while (items.size() < n) { items.push_back (std::make_unique<Proxy>()); parent.addAndMakeVisible (*items.back()); }
    }
};
