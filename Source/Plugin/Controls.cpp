#include "Controls.h"

#include "EdmLookAndFeel.h"
#include "Theme.h"
#include "suite/MidiActionButton.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <ranges>

namespace opensmacker::ui {
namespace {

using suite::MenuGuard;

constexpr float kDimAlpha = 0.49f;
constexpr int kTitleHeight = 19;
constexpr int kMaxWidgetHeight = 40;
constexpr int kMaxWidgetWidth = 220;
// A dial with more steps moves freely, and by 1% with an arrow key.
constexpr int kMaxDialSteps = 128;
constexpr int kFullDragPixels = 250;

class ParameterLink {
public:
    ParameterLink(OpenSmackerProcessor& processor, const juce::String& id)
        : parameter(*processor.parameters.getParameter(id)), playing_(*processor.routing().effectiveRaw(id)) {}

    // Only a change, so that a dial can rest between two steps and a menu keeps a pick that it has not reported yet.
    [[nodiscard]] std::optional<float> takeChange() {
        const float value = playing_.load();
        if (shown_ == value) return std::nullopt;
        shown_ = value;
        return parameter.convertTo0to1(value);
    }

    juce::RangedAudioParameter& parameter;

private:
    const std::atomic<float>& playing_;
    std::optional<float> shown_;
};

class Dial : public MenuGuard<juce::Slider> {
public:
    Dial(OpenSmackerProcessor& processor, const juce::String& id, juce::Colour accent, int fullDragPixels = kFullDragPixels)
        : link_(processor, id), fullDragPixels_(fullDragPixels) {
        auto& parameter = link_.parameter;
        prepareWidget(*this, id, parameter.getName(64));
        setSliderStyle(RotaryHorizontalVerticalDrag);
        setTextBoxStyle(NoTextBox, false, 0, 0);
        setColour(rotarySliderFillColourId, accent);
        const auto& range = parameter.getNormalisableRange();
        if (range.start < 0.0f && range.end > 0.0f) getProperties().set(kArcStart, parameter.convertTo0to1(0.0f));

        const int steps = parameter.getNumSteps();
        const double step = steps <= kMaxDialSteps ? 1.0 / (steps - 1) : 0.0;
        setRange(0.0, 1.0, step);
        setDoubleClickReturnValue(true, static_cast<double>(parameter.getDefaultValue()));
        textFromValueFunction = [&parameter](double value) { return parameter.getText(static_cast<float>(value), 64); };
        valueFromTextFunction = [&parameter](const juce::String& text) { return static_cast<double>(parameter.getValueForText(text)); };
        updateText();

        onDragStart = [this, &parameter] {
            isDragged_ = true;
            parameter.beginChangeGesture();
        };
        onDragEnd = [this, &parameter] {
            isDragged_ = false;
            parameter.endChangeGesture();
        };
        onValueChange = [this, &parameter] {
            const auto value = static_cast<float>(getValue());
            if (isDragged_) parameter.setValueNotifyingHost(value);
            if (!isDragged_) editParameter(parameter, value);
            // The dial shows its own edit already.
            std::ignore = link_.takeChange();
        };
    }

    void refresh() {
        if (const auto value = link_.takeChange()) setValue(*value, juce::dontSendNotification);
    }
    void mouseDown(const juce::MouseEvent& event) override {
        setMouseDragSensitivity(event.mods.isShiftDown() ? 4 * fullDragPixels_ : fullDragPixels_);
        MenuGuard::mouseDown(event);
    }

private:
    ParameterLink link_;
    int fullDragPixels_;
    bool isDragged_ = false;
};

// The note of an EQ band, with a longer mark for each A.
class NoteRing final : public Dial {
public:
    using Dial::Dial;

    void paint(juce::Graphics& g) override {
        const auto angles = getRotaryParameters();
        const auto angleAt = [&angles](float position) { return std::lerp(angles.startAngleRadians, angles.endAngleRadians, position); };
        const auto centre = getLocalBounds().toFloat().getCentre();
        const float radius = 0.5f * static_cast<float>(getWidth()) - 5.0f;
        const float angle = angleAt(static_cast<float>(getValue()));
        const float lift = isMouseOverOrDragging() ? 0.25f : 0.0f;

        g.setColour(theme::kEdge);
        strokeArc(g, centre, radius, angles.startAngleRadians, angles.endAngleRadians);
        g.setColour(findColour(rotarySliderFillColourId).brighter(lift));
        strokeArc(g, centre, radius, angles.startAngleRadians, angle);

        g.setColour(theme::kTextDim.withAlpha(0.55f));
        const int last = juce::roundToInt(1.0 / getInterval());
        std::ranges::for_each(std::views::iota(0, last + 1), [&](int note) {
            const float mark = angleAt(static_cast<float>(note) / static_cast<float>(last));
            // Each band starts at an A.
            const bool isA = note % 12 == 0;
            const float length = isA ? 4.0f : 2.0f;
            const float thickness = isA ? 1.2f : 0.75f;
            g.drawLine({ centre.getPointOnCircumference(radius - length, mark), centre.getPointOnCircumference(radius + length, mark) }, thickness);
        });
        g.setColour(hasKeyboardFocus(false) ? theme::kCyan : theme::kText);
        g.fillEllipse(juce::Rectangle<float>(6.0f, 6.0f).withCentre(centre.getPointOnCircumference(radius, angle)));
    }
};

// Leaves clicks in its corners to the ring around it.
class GainDial final : public Dial {
public:
    using Dial::Dial;
    bool hitTest(int x, int y) override {
        return getLocalBounds().getCentre().getDistanceFrom({ x, y }) <= getWidth() / 2;
    }
};

// A double click edits the value, and a drag turns the dial.
class Readout final : public juce::Label {
public:
    explicit Readout(Dial& dial) : dial_(dial) {
        setComponentID(dial.getComponentID());
        setFont(juce::FontOptions(12.0f, juce::Font::bold));
        setJustificationType(juce::Justification::centred);
        setBorderSize({ 1, 2, 1, 2 });
        setColour(backgroundColourId, theme::kField);
        setEditable(false, true, false);
        setWantsKeyboardFocus(false);
        onTextChange = [this] { dial_.setValue(dial_.getValueFromText(getText()), juce::sendNotificationSync); };
    }

    void refresh() {
        if (!isBeingEdited()) setText(dial_.getTextFromValue(dial_.getValue()), juce::dontSendNotification);
    }
    void mouseDown(const juce::MouseEvent& event) override { dial_.mouseDown(event); }
    void mouseDrag(const juce::MouseEvent& event) override { dial_.mouseDrag(event); }
    void mouseUp(const juce::MouseEvent& event) override { dial_.mouseUp(event); }
    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override { dial_.mouseWheelMove(event, wheel); }

private:
    Dial& dial_;
};

// JUCE asks the component under the pointer for its tooltip, so every part needs one.
void explain(juce::Component& component, const juce::String& tip) {
    if (auto* client = dynamic_cast<juce::SettableTooltipClient*>(&component)) client->setTooltip(tip);
    std::ranges::for_each(component.getChildren(), [&tip](juce::Component* child) { explain(*child, tip); });
}

// Dims while it has no effect, and its tooltip then says how to change that.
class Control : public Cell, public juce::SettableTooltipClient {
public:
    Control(OpenSmackerProcessor& processor, ControlSpec spec) : routing_(processor.routing()), spec_(std::move(spec)) { setComponentID(spec_.id); }

    void refresh() final {
        showValue();
        const auto unmet = std::ranges::find_if(spec_.rules, [this](const Rule& rule) { return !rule.isMet(routing_); });
        const bool hasEffect = unmet == spec_.rules.end();
        const char* const tip = hasEffect ? spec_.tip : unmet->advice;
        if (tip == shownTip_) return;
        shownTip_ = tip;
        setAlpha(hasEffect ? 1.0f : kDimAlpha);
        explain(*this, tip);
    }
    void setAdvanced(bool isAdvanced) final { setVisible(isAdvanced || !spec_.isAdvanced); }

protected:
    virtual void showValue() = 0;

private:
    const ParameterRouting& routing_;
    ControlSpec spec_;
    const char* shownTip_ = nullptr;
};

class Knob final : public Control {
public:
    Knob(OpenSmackerProcessor& processor, const ControlSpec& spec, juce::Colour accent)
        : Control(processor, spec), dial_(processor, spec.id, accent), title_(spec.title) {
        addAndMakeVisible(title_);
        addAndMakeVisible(dial_);
    }
    void resized() override {
        auto area = getLocalBounds().withSizeKeepingCentre(std::min(getWidth(), 132), getHeight());
        title_.setBounds(area.removeFromTop(kTitleHeight));
        dial_.setTextBoxStyle(juce::Slider::TextBoxBelow, false, std::min(78, area.getWidth()), std::min(19, area.getHeight() / 4));
        dial_.setBounds(area.withSizeKeepingCentre(std::min(124, area.getWidth()), std::min(104, area.getHeight())));
    }

private:
    void showValue() override { dial_.refresh(); }

    Dial dial_;
    Title title_;
};

class EqBand final : public Control {
public:
    EqBand(OpenSmackerProcessor& processor, const ControlSpec& spec, juce::Colour accent)
        : Control(processor, spec), ring_(processor, spec.noteId, theme::kCyan, 140), gain_(processor, spec.id, accent), title_(spec.title) {
        ring_.addAndMakeVisible(gain_);
        addAndMakeVisible(title_);
        addAndMakeVisible(ring_);
        addAndMakeVisible(level_);
        addAndMakeVisible(note_);
    }
    [[nodiscard]] Width width() const override { return { 0, 1.37f }; }
    void resized() override {
        constexpr int kRing = 62;
        constexpr int kGain = 42;
        constexpr int kReadout = 20;
        auto area = getLocalBounds().withSizeKeepingCentre(std::min(160, getWidth()), getHeight());
        title_.setBounds(area.removeFromTop(kTitleHeight));
        ring_.setBounds(area.removeFromLeft(kRing).withSizeKeepingCentre(kRing, kRing));
        gain_.setBounds(ring_.getLocalBounds().withSizeKeepingCentre(kGain, kGain));
        auto readouts = area.withTrimmedLeft(3).withSizeKeepingCentre(area.getWidth() - 3, 2 * kReadout + 3);
        level_.setBounds(readouts.removeFromTop(kReadout));
        note_.setBounds(readouts.removeFromBottom(kReadout));
    }

private:
    void showValue() override {
        ring_.refresh();
        gain_.refresh();
        level_.refresh();
        note_.refresh();
    }

    NoteRing ring_;
    GainDial gain_;
    Title title_;
    Readout level_{ gain_ };
    Readout note_{ ring_ };
};

class Choice final : public Control {
public:
    Choice(OpenSmackerProcessor& processor, const ControlSpec& spec, juce::Colour accent)
        : Control(processor, spec), link_(processor, spec.id), title_(spec.title, juce::Justification::centredLeft) {
        prepareWidget(box_, spec.id, link_.parameter.getName(64));
        box_.addItemList(link_.parameter.getAllValueStrings(), 1);
        box_.setColour(juce::ComboBox::outlineColourId, accent);
        box_.onChange = [this] {
            editParameter(link_.parameter, link_.parameter.convertTo0to1(static_cast<float>(box_.getSelectedItemIndex())));
            // The menu shows its own pick already.
            std::ignore = link_.takeChange();
        };
        addAndMakeVisible(title_);
        addAndMakeVisible(box_);
    }
    [[nodiscard]] Width width() const override { return { 0, 1.7f }; }
    void resized() override {
        auto area = getLocalBounds().withSizeKeepingCentre(std::min(kMaxWidgetWidth, getWidth()), getHeight());
        title_.setBounds(area.removeFromTop(kTitleHeight));
        box_.setBounds(area.withSizeKeepingCentre(area.getWidth(), std::min(kMaxWidgetHeight, area.getHeight())));
    }

private:
    void showValue() override {
        const auto value = link_.takeChange();
        if (value) box_.setSelectedItemIndex(juce::roundToInt(link_.parameter.convertFrom0to1(*value)), juce::dontSendNotification);
    }

    ParameterLink link_;
    Title title_;
    MenuGuard<juce::ComboBox> box_;
};

class Toggle final : public Control {
public:
    Toggle(OpenSmackerProcessor& processor, const ControlSpec& spec, juce::Colour accent)
        : Control(processor, spec), link_(processor, spec.id), button_(spec.title) {
        prepareWidget(button_, spec.id, link_.parameter.getName(64));
        button_.setToggleable(true);
        button_.setColour(juce::TextButton::buttonOnColourId, accent);
        button_.onClick = [this] { editParameter(link_.parameter, button_.getToggleState() ? 0.0f : 1.0f); };
        addAndMakeVisible(button_);
    }
    void resized() override {
        // Lines up with a menu, which has a title above it.
        const int top = getHeight() >= kTitleHeight + kMaxWidgetHeight ? kTitleHeight : 0;
        const auto area = getLocalBounds().withTrimmedTop(top);
        button_.setBounds(area.withSizeKeepingCentre(std::min(kMaxWidgetWidth, area.getWidth()), std::min(kMaxWidgetHeight, area.getHeight())));
    }

private:
    void showValue() override {
        if (const auto value = link_.takeChange()) button_.setToggleState(*value >= 0.5f, juce::dontSendNotification);
    }

    ParameterLink link_;
    MenuGuard<juce::TextButton> button_;
};

class DrumPads final : public Control {
public:
    DrumPads(OpenSmackerProcessor& processor, const ControlSpec& spec) : Control(processor, spec), link_(processor, spec.id) {
        const auto drums = link_.parameter.getAllValueStrings();
        std::ranges::for_each(std::views::iota(size_t{ 0 }, pads_.size()), [&](size_t index) {
            auto& pad = pads_[index];
            const auto drum = drums[static_cast<int>(index)];
            prepareWidget(pad, "pad_" + drum, drum);
            pad.setButtonText(drum);
            pad.setToggleable(true);
            pad.setColour(juce::TextButton::buttonOnColourId, theme::kMint);
            pad.onClick = [this, index] { editParameter(link_.parameter, link_.parameter.convertTo0to1(static_cast<float>(index))); };
            addAndMakeVisible(pad);
        });
    }
    void resized() override {
        constexpr int kGap = 4;
        const int width = (getWidth() - kGap) / 2;
        const int height = (getHeight() - kGap) / 2;
        std::ranges::for_each(std::views::iota(0, static_cast<int>(pads_.size())), [&](int index) {
            pads_[static_cast<size_t>(index)].setBounds(index % 2 * (width + kGap), index / 2 * (height + kGap), width, height);
        });
    }

private:
    void showValue() override {
        const auto value = link_.takeChange();
        if (!value) return;
        const auto drum = static_cast<size_t>(juce::roundToInt(link_.parameter.convertFrom0to1(*value)));
        std::ranges::for_each(pads_, [](auto& pad) { pad.setToggleState(false, juce::dontSendNotification); });
        pads_[drum].setToggleState(true, juce::dontSendNotification);
    }

    ParameterLink link_;
    std::array<MenuGuard<juce::TextButton>, 4> pads_;
};

} // namespace

void layoutRow(juce::Rectangle<int> area, const std::vector<Cell*>& cells, int gap) {
    std::vector<Cell*> shown;
    std::ranges::copy_if(cells, std::back_inserter(shown), [](const Cell* cell) { return cell->isVisible(); });
    if (shown.empty()) return;

    const auto total = std::accumulate(shown.begin(), shown.end(), Width{ gap * (static_cast<int>(shown.size()) - 1), 0.0f }, [](Width sum, const Cell* cell) {
        const auto width = cell->width();
        return Width{ sum.fixed + width.fixed, sum.share + width.share };
    });
    const float unit = static_cast<float>(std::max(0, area.getWidth() - total.fixed)) / std::max(1.0f, total.share);
    auto left = static_cast<float>(area.getX());
    std::ranges::for_each(shown, [&](Cell* cell) {
        const auto width = cell->width();
        const float right = left + static_cast<float>(width.fixed) + unit * width.share;
        // Round the edges, not the widths, so that the row fills the area.
        cell->setBounds(area.withLeft(juce::roundToInt(left)).withRight(juce::roundToInt(right)));
        left = right + static_cast<float>(gap);
    });
}

Title::Title(const juce::String& text, juce::Justification justification) : juce::Label({}, text) {
    setFont(juce::FontOptions(kLabelFont, juce::Font::bold));
    setJustificationType(justification);
    setBorderSize({});
}

void prepareWidget(juce::Component& widget, const juce::String& id, const juce::String& title) {
    widget.setComponentID(id);
    widget.setTitle(title);
    widget.setWantsKeyboardFocus(true);
    widget.setMouseClickGrabsKeyboardFocus(false);
}

std::unique_ptr<Cell> makeControl(OpenSmackerProcessor& processor, const ControlSpec& spec, juce::Colour cardAccent) {
    const auto accent = spec.accent.value_or(cardAccent);
    const auto* parameter = processor.parameters.getParameter(spec.id);
    if (spec.noteId != nullptr) return std::make_unique<EqBand>(processor, spec, accent);
    if (dynamic_cast<const juce::AudioParameterBool*>(parameter) != nullptr) return std::make_unique<Toggle>(processor, spec, accent);
    if (dynamic_cast<const juce::AudioParameterChoice*>(parameter) != nullptr) return std::make_unique<Choice>(processor, spec, accent);
    return std::make_unique<Knob>(processor, spec, accent);
}

std::unique_ptr<Cell> makeDrumPads(OpenSmackerProcessor& processor, const ControlSpec& spec) { return std::make_unique<DrumPads>(processor, spec); }

} // namespace opensmacker::ui
