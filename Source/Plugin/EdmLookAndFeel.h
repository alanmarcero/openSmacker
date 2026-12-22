#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace opensmacker::ui {

inline constexpr float kControlFont = 15.0f;
// A dial property: where its arc starts, from 0 to 1.
inline const juce::Identifier kArcStart{ "arcStart" };

void strokeArc(juce::Graphics& g, juce::Point<float> centre, float radius, float fromAngle, float toAngle);

class EdmLookAndFeel final : public juce::LookAndFeel_V4 {
public:
    EdmLookAndFeel();

    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float position,
                          float startAngle, float endAngle, juce::Slider& slider) override;
    void drawComboBox(juce::Graphics& g, int width, int height, bool isButtonDown, int buttonX, int buttonY,
                      int buttonWidth, int buttonHeight, juce::ComboBox& box) override;
    void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override;
    void drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour& background,
                              bool isHighlighted, bool isDown) override;
    void drawButtonText(juce::Graphics& g, juce::TextButton& button, bool isHighlighted, bool isDown) override;
    juce::Font getComboBoxFont(juce::ComboBox& box) override;
    juce::Font getPopupMenuFont() override;
    juce::Label* createSliderTextBox(juce::Slider& slider) override;
};

} // namespace opensmacker::ui
