#pragma once

#include "EdmLookAndFeel.h"
#include "Panels.h"
#include "PluginProcessor.h"
#include "PresetBrowser.h"
#include "SuiteBar.h"
#include "../suite/ExtendedSettingsDialog.h"
#include "../suite/PatchBrowserComponent.h"
#include "../suite/SuiteToolbar.h"
#include <juce_gui_basics/juce_gui_basics.h>

class OpenSmackerEditor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget,
                          private juce::Timer {
public:
    explicit OpenSmackerEditor(OpenSmackerProcessor& processorToEdit);
    ~OpenSmackerEditor() override;
    void paint(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;
    void setAdvancedView(bool advanced);
    void setPage(int page);
    [[nodiscard]] juce::Rectangle<int> drumheadBounds() const noexcept { return artBounds_; }

private:
    class ShortcutKeys;
    class Content : public juce::Component {
    public:
        explicit Content(OpenSmackerEditor& editor) : editor_(editor) {}
        void paint(juce::Graphics& g) override { editor_.paintContent(g); }
        void resized() override { editor_.layoutContent(); }
    private:
        OpenSmackerEditor& editor_;
    };

    void paintContent(juce::Graphics& g);
    void layoutContent();
    void timerCallback() override;
    bool handleShortcut(const juce::KeyPress& key);
    void syncPresetBox();
    void syncSuiteButtons();
    void chooseProgram(int program);
    void openPresets();
    void togglePatchLibrary();
    void toggleExtendedSettings();
    void updateHoverInfo();

    OpenSmackerProcessor& processor_;
    opensmacker::ui::EdmLookAndFeel lookAndFeel_;
    Content content_{ *this };
    std::unique_ptr<juce::Drawable> membrane_;
    std::array<juce::TextButton, 4> pages_;
    opensmacker::ui::PopupComboBox presetBox_;
    juce::TextButton prevPresetBtn_{ "<" }, nextPresetBtn_{ ">" };
    juce::TextButton auditionBtn_{ "Audition hit" }, viewToggleBtn_{ "Advanced controls" };
    suite::SuiteBar suiteBar_;
    suite::HoverInfoBar hoverInfoBar_;
    std::unique_ptr<suite::PresetBrowser> presetBrowser_;
    std::unique_ptr<suite::PatchBrowserComponent> patchBrowser_;
    std::unique_ptr<suite::ExtendedSettingsDialog> settingsDialog_;
    std::unique_ptr<juce::FileChooser> fileChooser_;
    int currentPage_ = 0;
    juce::Rectangle<int> artBounds_;
    juce::Rectangle<int> versionBounds_;
    juce::Rectangle<int> editLabelBounds_;
    bool persistEditorSize_ = false;
    opensmacker::ui::SmackerStagePanel stagePanel_;
    opensmacker::ui::SmackSynthPanel synthPanel_;
    opensmacker::ui::EffectsPanel effectsPanel_;
    opensmacker::ui::PerformancePanel performancePanel_;
    juce::TooltipWindow tooltipWindow_;
    std::unique_ptr<ShortcutKeys> shortcuts_;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OpenSmackerEditor)
};
