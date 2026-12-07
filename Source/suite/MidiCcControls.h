#pragma once

#include "MidiCcMapping.h"
#include <utility>

template <typename Widget>
class MidiCcPopupGuard : public Widget {
public:
    using Widget::Widget;

    void mouseDown(const juce::MouseEvent& event) override {
        popupClick_ = event.mods.isPopupMenu() || event.mods.isAltDown();
        if (!popupClick_) Widget::mouseDown(event);
    }

    void mouseDrag(const juce::MouseEvent& event) override {
        if (!popupClick_) Widget::mouseDrag(event);
    }

    void mouseUp(const juce::MouseEvent& event) override {
        if (!std::exchange(popupClick_, false)) Widget::mouseUp(event);
    }

    void mouseDoubleClick(const juce::MouseEvent& event) override {
        if (!event.mods.isPopupMenu() && !event.mods.isAltDown()) Widget::mouseDoubleClick(event);
    }

private:
    bool popupClick_ = false;
};

inline void refreshMidiCcControl(juce::Component& control, const juce::String& id,
                                 const juce::AudioProcessorValueTreeState& state, const MidiCcMapping& mapping)
{
    const auto* raw = state.getRawParameterValue(id);
    if (raw == nullptr || control.isMouseButtonDown(true))
        return;

    const float host = raw->load(std::memory_order_relaxed);
    const float effective = mapping.valueFor(raw);
    const bool showingMidi = !juce::approximatelyEqual(host, effective);
    const juce::Identifier mirrorProperty("midiCcMirror");
    auto& properties = control.getProperties();
    if (!showingMidi && !properties.contains(mirrorProperty))
        return;

    if (auto* slider = dynamic_cast<juce::Slider*>(&control)) {
        for (auto* child : slider->getChildren())
            if (auto* label = dynamic_cast<juce::Label*>(child); label != nullptr && label->isBeingEdited())
                return;
        slider->setValue(effective, juce::dontSendNotification);
    } else if (auto* combo = dynamic_cast<juce::ComboBox*>(&control)) {
        combo->setSelectedItemIndex(juce::roundToInt(effective), juce::dontSendNotification);
    } else if (auto* button = dynamic_cast<juce::Button*>(&control)) {
        button->setToggleState(effective > 0.5f, juce::dontSendNotification);
    } else {
        return;
    }

    if (showingMidi)
        properties.set(mirrorProperty, true);
    else
        properties.remove(mirrorProperty);
}

class MidiCcControlBindings final : private juce::MouseListener, private juce::Button::Listener,
                                    private juce::ComboBox::Listener, private juce::Slider::Listener {
public:
    MidiCcControlBindings(const juce::AudioProcessorValueTreeState& state, MidiCcMapping& mapping)
        : state_(state), mapping_(mapping) {}

    ~MidiCcControlBindings() override
    {
        for (const auto& binding : bindings_) {
            auto* control = binding.control.getComponent();
            if (control == nullptr) continue;
            if (binding.showPopup) control->removeMouseListener(this);
            if (auto* button = dynamic_cast<juce::Button*>(control)) button->removeListener(this);
            if (auto* combo = dynamic_cast<juce::ComboBox*>(control)) combo->removeListener(this);
            if (auto* slider = dynamic_cast<juce::Slider*>(control)) slider->removeListener(this);
        }
    }

    void bind(juce::Component& control, juce::String id, bool showPopup = true)
    {
        bindings_.push_back({&control, std::move(id), showPopup});
        if (showPopup)
            control.addMouseListener(this, true);
        if (auto* button = dynamic_cast<juce::Button*>(&control)) button->addListener(this);
        if (auto* combo = dynamic_cast<juce::ComboBox*>(&control)) combo->addListener(this);
        if (auto* slider = dynamic_cast<juce::Slider*>(&control)) slider->addListener(this);
    }

    void refresh() const
    {
        for (const auto& binding : bindings_)
            if (binding.control != nullptr)
                refreshMidiCcControl(*binding.control, binding.id, state_, mapping_);
    }

private:
    void buttonClicked(juce::Button* control) override { clearEditedOverride(control); }
    void comboBoxChanged(juce::ComboBox* control) override { clearEditedOverride(control); }
    void sliderValueChanged(juce::Slider* control) override { clearEditedOverride(control); }

    void clearEditedOverride(juce::Component* control) {
        if (!control->getProperties().contains("midiCcMirror")) return;
        const auto binding = std::find_if(bindings_.begin(), bindings_.end(), [control](const auto& item) {
            return item.control.getComponent() == control;
        });
        if (binding != bindings_.end()) mapping_.clearOverrideFor(binding->id);
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        if (!event.mods.isPopupMenu() && !event.mods.isAltDown()) return;
        for (const auto& binding : bindings_) {
            auto* control = binding.control.getComponent();
            if (control != nullptr && binding.showPopup
                && (event.originalComponent == control || control->isParentOf(event.originalComponent))) {
                mapping_.showMenu(binding.id, *control);
                return;
            }
        }
    }

    struct Binding {
        juce::Component::SafePointer<juce::Component> control;
        juce::String id;
        bool showPopup;
    };

    const juce::AudioProcessorValueTreeState& state_;
    MidiCcMapping& mapping_;
    std::vector<Binding> bindings_;
};
