#include "EdmLookAndFeel.h"

#include "Theme.h"

#include <algorithm>
#include <cmath>

namespace opensmacker::ui {
namespace {

constexpr float kCorner = 7.0f;
constexpr float kDisabledAlpha = 0.4f;
constexpr const char* kTabPrefix = "page_";

} // namespace

void strokeArc(juce::Graphics& g, juce::Point<float> centre, float radius, float fromAngle, float toAngle) {
    juce::Path arc;
    arc.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, fromAngle, toAngle, true);
    g.strokePath(arc, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

EdmLookAndFeel::EdmLookAndFeel() {
    setColour(juce::ResizableWindow::backgroundColourId, theme::kInk);
    setColour(juce::Label::textColourId, theme::kText);
    setColour(juce::Slider::textBoxTextColourId, theme::kText);
    setColour(juce::Slider::textBoxHighlightColourId, theme::kCyan.withAlpha(0.3f));
    setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour(juce::Slider::textBoxBackgroundColourId, theme::kField);
    setColour(juce::ComboBox::backgroundColourId, theme::kSteel);
    setColour(juce::ComboBox::textColourId, theme::kText);
    setColour(juce::ComboBox::arrowColourId, theme::kCyan);
    setColour(juce::ScrollBar::thumbColourId, theme::kEdge.brighter(0.25f));
    setColour(juce::TextEditor::backgroundColourId, theme::kInk);
    setColour(juce::TextEditor::textColourId, theme::kText);
    setColour(juce::TextEditor::outlineColourId, theme::kEdge);
    setColour(juce::TextEditor::focusedOutlineColourId, theme::kCyan);
    setColour(juce::ListBox::backgroundColourId, theme::kInk);
    setColour(juce::TabbedComponent::outlineColourId, theme::kEdge);
    setColour(juce::TabbedButtonBar::tabOutlineColourId, theme::kEdge);
    setColour(juce::PopupMenu::backgroundColourId, theme::kSteel);
    setColour(juce::PopupMenu::textColourId, theme::kText);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, theme::kCyan);
    setColour(juce::PopupMenu::highlightedTextColourId, theme::kInk);
    setColour(juce::TextButton::buttonColourId, theme::kSteel);
    setColour(juce::TextButton::textColourOffId, theme::kText);
    setColour(juce::TextButton::textColourOnId, theme::kInk);
    setColour(juce::TooltipWindow::backgroundColourId, theme::kSteel.brighter(0.1f));
    setColour(juce::TooltipWindow::textColourId, theme::kText);
}

void EdmLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float position,
                                      float startAngle, float endAngle, juce::Slider& slider) {
    const auto area = juce::Rectangle<int>(x, y, width, height).toFloat().reduced(4.0f);
    const auto centre = area.getCentre();
    const float radius = std::max(4.0f, std::min(area.getWidth(), area.getHeight()) * 0.5f - 4.0f);
    const float arcStart = slider.getProperties()[kArcStart];
    const float angle = std::lerp(startAngle, endAngle, position);

    g.setColour(theme::kEdge);
    strokeArc(g, centre, radius, startAngle, endAngle);
    g.setColour(slider.findColour(juce::Slider::rotarySliderFillColourId));
    strokeArc(g, centre, radius, std::lerp(startAngle, endAngle, arcStart), angle);

    const float capRadius = std::max(2.0f, radius - 5.5f);
    const auto cap = juce::Rectangle<float>(2.0f * capRadius, 2.0f * capRadius).withCentre(centre);
    g.setColour(juce::Colours::black.withAlpha(0.28f));
    g.fillEllipse(cap.translated(0.0f, 2.0f));
    g.setGradientFill({ theme::kSteel.brighter(0.2f), cap.getTopLeft(), theme::kInk, cap.getBottomRight(), false });
    g.fillEllipse(cap);
    g.setColour(theme::kEdge);
    g.drawEllipse(cap, 1.0f);
    if (slider.hasKeyboardFocus(true)) {
        g.setColour(theme::kCyan);
        g.drawEllipse(cap.expanded(2.0f), 1.5f);
    }
    g.setColour(theme::kText);
    g.drawLine({ centre.getPointOnCircumference(capRadius * 0.15f, angle), centre.getPointOnCircumference(capRadius * 0.78f, angle) }, 1.7f);
}

void EdmLookAndFeel::drawComboBox(juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box) {
    const auto bounds = juce::Rectangle<int>(width, height).toFloat().reduced(0.5f);
    g.setColour(box.findColour(juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle(bounds, kCorner);

    const float strength = box.isMouseOver(true) ? 0.9f : 0.55f;
    const auto outline = box.findColour(juce::ComboBox::outlineColourId).withAlpha(strength);
    g.setColour(box.hasKeyboardFocus(true) ? theme::kCyan : outline);
    g.drawRoundedRectangle(bounds, kCorner, 1.0f);

    const auto arrow = bounds.withLeft(bounds.getRight() - 19.0f).withSizeKeepingCentre(9.0f, 6.0f);
    juce::Path triangle;
    triangle.addTriangle(arrow.getTopLeft(), arrow.getTopRight(), { arrow.getCentreX(), arrow.getBottom() });
    g.setColour(box.findColour(juce::ComboBox::arrowColourId));
    g.fillPath(triangle);
}

void EdmLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label) {
    label.setBounds(8, 0, box.getWidth() - 25, box.getHeight());
    label.setFont(getComboBoxFont(box));
}

void EdmLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour&, bool isHighlighted, bool isDown) {
    const float alpha = button.isEnabled() ? 1.0f : kDisabledAlpha;
    const bool isOn = button.getToggleState();
    const bool isFocused = button.hasKeyboardFocus(true);
    const auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);

    if (button.getComponentID().startsWith(kTabPrefix)) {
        const float fill = isHighlighted ? 1.0f : 0.0f;
        const float line = isOn || isFocused ? 1.0f : 0.0f;
        g.setColour(theme::kSteel.withAlpha(fill));
        g.fillRoundedRectangle(bounds, kCorner);
        g.setColour(theme::kCyan.withAlpha(line));
        g.fillRoundedRectangle(bounds.reduced(8.0f, 0.0f).removeFromBottom(3.0f), 1.5f);
        return;
    }

    const float lift = (isHighlighted ? 0.07f : 0.0f) + (isDown ? 0.05f : 0.0f);
    const auto accent = button.findColour(juce::TextButton::buttonOnColourId);
    const auto fill = button.findColour(isOn ? juce::TextButton::buttonOnColourId : juce::TextButton::buttonColourId);
    const auto edge = isOn || isHighlighted ? accent : theme::kEdge;
    g.setColour(fill.brighter(lift).withMultipliedAlpha(alpha));
    g.fillRoundedRectangle(bounds, kCorner);
    g.setColour((isFocused ? theme::kCyan : edge).withMultipliedAlpha(alpha));
    g.drawRoundedRectangle(bounds, kCorner, isFocused ? 1.8f : 1.0f);
}

void EdmLookAndFeel::drawButtonText(juce::Graphics& g, juce::TextButton& button, bool, bool) {
    const float alpha = button.isEnabled() ? 1.0f : kDisabledAlpha;
    const bool isOn = button.getToggleState();
    const auto colour = button.findColour(isOn ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId);
    const bool isOpenTab = isOn && button.getComponentID().startsWith(kTabPrefix);
    g.setColour((isOpenTab ? theme::kCyan : colour).withMultipliedAlpha(alpha));
    // The patch library has lower buttons.
    g.setFont(juce::FontOptions(std::min(kControlFont, 0.5f * static_cast<float>(button.getHeight())), juce::Font::bold));
    g.drawFittedText(button.getButtonText(), button.getLocalBounds().reduced(4, 0), juce::Justification::centred, 1);
}

juce::Font EdmLookAndFeel::getComboBoxFont(juce::ComboBox&) { return juce::FontOptions(kControlFont); }
juce::Font EdmLookAndFeel::getPopupMenuFont() { return juce::FontOptions(13.0f); }

juce::Label* EdmLookAndFeel::createSliderTextBox(juce::Slider& slider) {
    auto* label = LookAndFeel_V4::createSliderTextBox(slider);
    label->setFont(juce::FontOptions(12.5f, juce::Font::bold));
    label->setJustificationType(juce::Justification::centred);
    label->setBorderSize({ 1, 2, 1, 2 });
    return label;
}

} // namespace opensmacker::ui
