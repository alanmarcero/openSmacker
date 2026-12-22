#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace suite {

// Leaves right clicks and Alt clicks to the menu of the editor.
template <typename Widget>
class MenuGuard : public Widget {
public:
    using Widget::Widget;
    void mouseDown(const juce::MouseEvent& event) override {
        opensMenu_ = event.mods.isPopupMenu() || event.mods.isAltDown();
        if (!opensMenu_) Widget::mouseDown(event);
    }
    void mouseDrag(const juce::MouseEvent& event) override {
        if (!opensMenu_) Widget::mouseDrag(event);
    }
    void mouseUp(const juce::MouseEvent& event) override {
        if (!opensMenu_) Widget::mouseUp(event);
    }
    void mouseDoubleClick(const juce::MouseEvent& event) override {
        if (!opensMenu_) Widget::mouseDoubleClick(event);
    }

protected:
    bool opensMenu_ = false;
};

// A button that a MIDI controller can press.
class MidiActionButton : public MenuGuard<juce::TextButton> {
public:
    using MenuGuard::MenuGuard;
};

} // namespace suite
