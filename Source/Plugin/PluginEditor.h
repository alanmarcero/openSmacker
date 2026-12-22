#pragma once

#include "EdmLookAndFeel.h"
#include "Panels.h"
#include "PluginProcessor.h"
#include "suite/ExtendedSettingsDialog.h"
#include "suite/PatchBrowserComponent.h"
#include "suite/SuiteBar.h"
#include "suite/SuiteToolbar.h"

#include <array>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

class OpenSmackerEditor final : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer {
public:
    explicit OpenSmackerEditor(OpenSmackerProcessor& owner);
    ~OpenSmackerEditor() override;

    // Runs 30 times a second.
    void refresh();
    void setAdvancedView(bool isAdvanced);
    [[nodiscard]] bool isAdvancedView() const { return viewToggle_.getToggleState(); }
    // False when the processor can do the action itself.
    bool performMidiAction(const juce::String& id);
    // The ID of a parameter or button. Empty on the background and in a text field.
    [[nodiscard]] juce::String controlAt(const juce::Component* component) const;
    // Shows a control in the bar at the bottom.
    void describe(juce::Component* hovered);

    void paint(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

private:
    // The drum in the corner. It swells on the beat.
    class Badge final : public juce::Component {
    public:
        Badge();
        void show(float beatPhase);
        void paint(juce::Graphics& g) override;

    private:
        std::unique_ptr<juce::Drawable> drum_;
        float beatPhase_ = OpenSmackerProcessor::kRestingPhase;
    };

    // For right clicks and Alt clicks anywhere in the window.
    class MenuOpener final : public juce::MouseListener {
    public:
        explicit MenuOpener(OpenSmackerEditor& editor) : editor_(editor) {}
        void mouseDown(const juce::MouseEvent& event) override;

    private:
        OpenSmackerEditor& editor_;
    };

    struct Tab {
        suite::MidiActionButton button;
        std::unique_ptr<opensmacker::ui::Page> page;
    };

    void timerCallback() override { refresh(); }
    void showPage(size_t index);
    // Only one overlay is open at a time.
    void toggleOverlay(juce::Component& overlay);
    void toggleSettings();
    [[nodiscard]] suite::PatchBrowserComponent::Callbacks libraryCallbacks();

    OpenSmackerProcessor& processor_;
    opensmacker::ui::EdmLookAndFeel lookAndFeel_;
    MenuOpener menuOpener_{ *this };
    Badge badge_;
    juce::ComboBox presetBox_;
    suite::MidiActionButton previousPreset_{ "<" };
    suite::MidiActionButton nextPreset_{ ">" };
    suite::MidiActionButton audition_;
    suite::MidiActionButton viewToggle_{ "Advanced controls" };
    std::array<Tab, 3> tabs_;
    suite::SuiteBar suiteBar_;
    juce::Viewport workspace_;
    suite::HoverInfoBar hoverInfoBar_;
    // The panels over the pages. Clicks beside them go through.
    juce::Component overlays_;
    suite::PresetBrowser presetBrowser_;
    suite::PatchBrowserComponent library_;
    std::unique_ptr<suite::ExtendedSettingsDialog> settings_;
    std::unique_ptr<juce::FileChooser> fileChooser_;
    juce::TooltipWindow tooltips_{ this, 650 };
    size_t page_ = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OpenSmackerEditor)
};
