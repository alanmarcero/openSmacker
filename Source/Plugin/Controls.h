#pragma once

#include "PluginProcessor.h"

#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <vector>

namespace opensmacker::ui {

inline constexpr float kLabelFont = 13.0f;

// A fixed width, plus a share of the width that is left.
struct Width {
    int fixed = 0;
    float share = 1.0f;
};

// A part of a page that shows what plays now.
class Cell : public juce::Component {
public:
    virtual void refresh() = 0;
    virtual void setAdvanced(bool) {}
    [[nodiscard]] virtual Width width() const { return {}; }
};

// Only visible cells get room.
void layoutRow(juce::Rectangle<int> area, const std::vector<Cell*>& cells, int gap);

class Title final : public juce::Label {
public:
    explicit Title(const juce::String& text, juce::Justification justification = juce::Justification::centred);
};

// Gives a widget a spoken name. A click on it leaves the keyboard to the host.
void prepareWidget(juce::Component& widget, const juce::String& id, const juce::String& title);

// When a control has an effect, and how to give it one.
struct Rule {
    bool (*isMet)(const ParameterRouting& routing);
    const char* advice;
};

struct ControlSpec {
    const char* id;
    const char* title;
    const char* tip;
    std::vector<Rule> rules{};
    bool isAdvanced = false;
    // Replaces the colour of the card.
    std::optional<juce::Colour> accent{};
    // The note of an EQ band. The ID is then its gain.
    const char* noteId = nullptr;
};

// A knob, menu, switch or EQ band for a parameter.
[[nodiscard]] std::unique_ptr<Cell> makeControl(OpenSmackerProcessor& processor, const ControlSpec& spec, juce::Colour cardAccent);
[[nodiscard]] std::unique_ptr<Cell> makeDrumPads(OpenSmackerProcessor& processor, const ControlSpec& spec);

} // namespace opensmacker::ui
