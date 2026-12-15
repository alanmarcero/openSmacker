#include "PluginEditor.h"
#include "EditorSizing.h"
#include "Parameters.h"
#include "PresetBrowser.h"
#include "PresetStore.h"
#include "Theme.h"
#include "BinaryData.h"

using namespace opensmacker;
namespace {
constexpr std::array<const char*, 4> pageNames{ "Hit", "Layers", "Effects", "MIDI" };
constexpr int railWidth = 194;
constexpr int headerHeight = 131;

bool isUndoKey(const juce::KeyPress& key, bool wantRedo) {
    const auto code = juce::CharacterFunctions::toLowerCase(static_cast<juce::juce_wchar>(key.getKeyCode()));
    if (code != 'z' || !key.getModifiers().isCommandDown())
        return false;
    return key.getModifiers().isShiftDown() == wantRedo;
}

void markSelected(juce::TextButton& button, bool selected) {
    button.setToggleState(selected, juce::dontSendNotification);
    button.setColour(juce::TextButton::buttonOnColourId, theme::kLilac);
    button.setColour(juce::TextButton::textColourOnId, theme::kInk);
}

suite::Style suiteStyle() {
    return {
        theme::kBackground, theme::kPanel, theme::kInk, theme::kText,
        theme::kTextDim, theme::kApricot, theme::kPanelEdge
    };
}
}

class OpenSmackerEditor::ShortcutKeys : public juce::KeyListener {
public:
    explicit ShortcutKeys(OpenSmackerEditor& editor) : editor_(editor) {}
    bool keyPressed(const juce::KeyPress& key, juce::Component* originating) override {
        if (dynamic_cast<juce::TextEditor*>(originating) != nullptr)
            return false;
        return editor_.handleShortcut(key);
    }
private:
    OpenSmackerEditor& editor_;
};

OpenSmackerEditor::OpenSmackerEditor(OpenSmackerProcessor& processorToEdit)
    : AudioProcessorEditor(&processorToEdit), processor_(processorToEdit),
      suiteBar_([this] { return processor_.createHitWavFile(); }),
      stagePanel_(processorToEdit), synthPanel_(processorToEdit),
      effectsPanel_(processorToEdit), performancePanel_(processorToEdit),
      tooltipWindow_(this, 500) {
    setLookAndFeel(&lookAndFeel_);
    membrane_ = juce::Drawable::createFromImageData(BinaryData::membrane_svg, BinaryData::membrane_svgSize);
    const auto& bank = presets::factoryPresets();
    juce::String style;
    juce::PopupMenu sounds;
    int presetId = 1;
    std::ranges::for_each(bank, [&](const auto& preset) {
        const juce::String name(preset.name);
        const auto nextStyle = name.upToFirstOccurrenceOf(" / ", false, false);
        if (style != nextStyle && sounds.getNumItems() > 0) {
            presetBox_.getRootMenu()->addSubMenu(style, sounds);
            sounds.clear();
        }
        style = nextStyle;
        sounds.addItem(presetId++, name);
    });
    if (sounds.getNumItems() > 0)
        presetBox_.getRootMenu()->addSubMenu(style, sounds);
    for (size_t i = 0; i < pages_.size(); ++i) {
        pages_[i].setButtonText(pageNames[i]);
        pages_[i].setTitle(juce::String(pageNames[i]) + " page");
        pages_[i].onClick = [this, i] { setPage(static_cast<int>(i)); };
        content_.addAndMakeVisible(pages_[i]);
    }
    presetBox_.setName("Preset");
    presetBox_.setTitle("Preset");
    presetBox_.setTooltip("Choose a factory preset across six dance styles.");
    prevPresetBtn_.setTooltip("Previous preset");
    nextPresetBtn_.setTooltip("Next preset");
    auditionBtn_.setTooltip("Play the current preset once.");
    viewToggleBtn_.setTooltip("Show every control, including the Body detail card on the Layers page.");
    const std::initializer_list<std::pair<juce::Button*, const char*>> titles{
        { &prevPresetBtn_, "Previous preset" }, { &nextPresetBtn_, "Next preset" }, { &auditionBtn_, "Audition hit" },
        { &viewToggleBtn_, "Advanced controls" }
    };
    std::ranges::for_each(titles, [](const auto& entry) { entry.first->setTitle(entry.second); });
    presetBox_.onChange = [this] { chooseProgram(presetBox_.getSelectedId() - 1); };
    presetBox_.onPopupMenu = [this](const juce::MouseEvent& event) {
        opensmacker::ui::showParameterLockMenu(processor_, presetBox_, params::kPreset, event.getScreenPosition());
    };
    prevPresetBtn_.onClick = [this] { chooseProgram((processor_.getCurrentProgram() + processor_.getNumPrograms() - 1) % processor_.getNumPrograms()); };
    nextPresetBtn_.onClick = [this] { chooseProgram((processor_.getCurrentProgram() + 1) % processor_.getNumPrograms()); };
    auditionBtn_.onClick = [this] { processor_.triggerAudition(); };
    auditionBtn_.setColour(juce::TextButton::buttonColourId, theme::kApricot);
    auditionBtn_.setColour(juce::TextButton::textColourOffId, theme::kInk);
    viewToggleBtn_.onClick = [this] { setAdvancedView(!synthPanel_.isAdvancedMode()); };
    suiteBar_.onUndo = [this] { processor_.undo(); syncSuiteButtons(); };
    suiteBar_.onRedo = [this] { processor_.redo(); syncSuiteButtons(); };
    suiteBar_.onShowA = [this] { processor_.selectAbSlot(0); syncSuiteButtons(); };
    suiteBar_.onShowB = [this] { processor_.selectAbSlot(1); syncSuiteButtons(); };
    suiteBar_.onCopyAToB = [this] { processor_.copyAbSlot(0, 1); syncSuiteButtons(); };
    suiteBar_.onCopyBToA = [this] { processor_.copyAbSlot(1, 0); syncSuiteButtons(); };
    suiteBar_.onPresets = [this] { openPresets(); };
    suiteBar_.onLibrary = [this] { togglePatchLibrary(); };
    suiteBar_.onSettings = [this] { toggleExtendedSettings(); };
    suiteBar_.onPanic = [this] { processor_.triggerPanic(); };
    for (auto* child : std::initializer_list<juce::Component*>{
             &presetBox_, &prevPresetBtn_, &nextPresetBtn_, &auditionBtn_, &viewToggleBtn_,
             &stagePanel_, &synthPanel_, &effectsPanel_, &performancePanel_, &hoverInfoBar_ })
        content_.addAndMakeVisible(child);
    hoverInfoBar_.setVisible(processor_.extendedSettings().hoverBarEnabled);
    addAndMakeVisible(content_);
    addAndMakeVisible(suiteBar_);
    content_.setBounds(0, 0, suite::kDefaultEditorWidth, suite::kDefaultEditorHeight);
    setWantsKeyboardFocus(processor_.wrapperType == juce::AudioProcessor::wrapperType_Standalone
                          || processor_.extendedSettings().qwertyCaptureEnabled);
    shortcuts_ = std::make_unique<ShortcutKeys>(*this);
    addKeyListener(shortcuts_.get());
    setResizeLimits(suite::kMinEditorWidth, suite::kMinEditorHeight, suite::kMaxEditorWidth, suite::kMaxEditorHeight);
    setResizable(true, true);
    if (auto* constrainer = getConstrainer())
        constrainer->setFixedAspectRatio(static_cast<double>(suite::kDefaultEditorWidth) / suite::kDefaultEditorHeight);
    const float savedScale = std::min(static_cast<float>(processor_.editorWidth()) / suite::kDefaultEditorWidth,
                                       static_cast<float>(processor_.editorHeight()) / suite::kDefaultEditorHeight);
    const float scale = std::clamp(savedScale > 0.0f ? savedScale : 1.0f, 0.7f, 2.0f);
    setSize(juce::roundToInt(suite::kDefaultEditorWidth * scale),
            juce::roundToInt(suite::kDefaultEditorHeight * scale));
    persistEditorSize_ = true;
    processor_.setEditorSize(getWidth(), getHeight());
    setAdvancedView(false);
    setPage(0);
    syncPresetBox();
    syncSuiteButtons();
    startTimerHz(30);
}

OpenSmackerEditor::~OpenSmackerEditor() {
    stopTimer();
    if (shortcuts_ != nullptr)
        removeKeyListener(shortcuts_.get());
    setLookAndFeel(nullptr);
}

bool OpenSmackerEditor::keyPressed(const juce::KeyPress& key) {
    return handleShortcut(key);
}

bool OpenSmackerEditor::handleShortcut(const juce::KeyPress& key) {
    if (isUndoKey(key, true)) {
        processor_.redo();
        syncSuiteButtons();
        return true;
    }
    if (isUndoKey(key, false)) {
        processor_.undo();
        syncSuiteButtons();
        return true;
    }
    if (key == juce::KeyPress::escapeKey) {
        bool closed = false;
        if (presetBrowser_ != nullptr && presetBrowser_->isVisible()) {
            presetBrowser_->setVisible(false);
            suiteBar_.setPresetsOpen(false);
            closed = true;
        }
        if (patchBrowser_ != nullptr && patchBrowser_->isVisible()) {
            patchBrowser_->setVisible(false);
            suiteBar_.setLibraryOpen(false);
            closed = true;
        }
        if (settingsDialog_ != nullptr && settingsDialog_->isVisible()) {
            settingsDialog_->setVisible(false);
            suiteBar_.setSettingsOpen(false);
            closed = true;
        }
        if (closed)
            return true;
    }
    return false;
}

bool OpenSmackerEditor::isInterestedInFileDrag(const juce::StringArray& files) {
    for (const auto& path : files) {
        const auto ext = juce::File(path).getFileExtension().toLowerCase();
        if (ext == ".xml" || ext == ".fxp" || ext == ".zip")
            return true;
    }
    return false;
}

void OpenSmackerEditor::filesDropped(const juce::StringArray& files, int, int) {
    for (const auto& path : files) {
        if (processor_.importPatchFile(juce::File(path))) {
            syncPresetBox();
            syncSuiteButtons();
            if (patchBrowser_ != nullptr)
                patchBrowser_->reload();
        }
    }
}

void OpenSmackerEditor::updateHoverInfo() {
    if (!hoverInfoBar_.isVisible())
        return;
    auto* under = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse();
    if (under == nullptr || !isParentOf(under)) {
        hoverInfoBar_.clearInfo();
        return;
    }
    for (auto* c = under; c != nullptr && c != this; c = c->getParentComponent()) {
        const auto id = c->getComponentID();
        if (id.isNotEmpty()) {
            if (auto* param = processor_.parameters.getParameter(id)) {
                const float val = processor_.midiCc.valueFor(id);
                const auto formatted = param->getText(param->convertTo0to1(val), 48);
                const int cc = processor_.midiCc.assignment(id);
                const bool locked = processor_.isParamLocked(id);
                juce::String tip;
                if (auto* tc = dynamic_cast<juce::SettableTooltipClient*>(c))
                    tip = tc->getTooltip();
                hoverInfoBar_.setInfo(param->getName(64), formatted, cc, locked, false, tip);
                return;
            }
        }
        if (auto* tc = dynamic_cast<juce::SettableTooltipClient*>(c); tc != nullptr && tc->getTooltip().isNotEmpty()) {
            const auto title = c->getTitle().isNotEmpty() ? c->getTitle() : c->getName();
            hoverInfoBar_.setInfo(title, {}, -1, false, false, tc->getTooltip());
            return;
        }
    }
    hoverInfoBar_.clearInfo();
}

void OpenSmackerEditor::togglePatchLibrary() {
    if (presetBrowser_ != nullptr) {
        presetBrowser_->setVisible(false);
        suiteBar_.setPresetsOpen(false);
    }
    if (settingsDialog_ != nullptr) {
        settingsDialog_->setVisible(false);
        suiteBar_.setSettingsOpen(false);
    }
    if (patchBrowser_ == nullptr) {
        suite::PatchBrowserComponent::Callbacks cb;
        cb.onLoadPatch = [this](const suite::PatchRecord& rec) {
            processor_.loadPatchRecord(rec);
            syncPresetBox();
            syncSuiteButtons();
        };
        cb.onAutoAudition = [this] { processor_.triggerAudition(); };
        cb.onSavePatch = [this](const juce::String& name, const juce::String& bankId) {
            processor_.saveCurrentPatchToUserBank(name, bankId);
            syncPresetBox();
            if (patchBrowser_ != nullptr)
                patchBrowser_->reload();
        };
        cb.onSavePatchAs = cb.onSavePatch;
        cb.onRevertPatch = [this] { processor_.revertToSavedPatch(); syncPresetBox(); syncSuiteButtons(); };
        cb.onInitPatch = [this] { processor_.initPatch(); syncPresetBox(); syncSuiteButtons(); };
        cb.onMutatePatch = [this](float amt) { processor_.mutateCurrentPatch(amt); syncPresetBox(); syncSuiteButtons(); };
        cb.onCopyPatch = [this] { processor_.copyPatchToClipboard(); };
        cb.onPastePatch = [this] { processor_.pastePatchFromClipboard(); syncPresetBox(); syncSuiteButtons(); };
        cb.onImportFiles = [this] {
            fileChooser_ = std::make_unique<juce::FileChooser>("Import openSmacker Presets / Pack", juce::File(), "*.xml;*.fxp;*.zip");
            fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                      | juce::FileBrowserComponent::canSelectMultipleItems,
                [this](const juce::FileChooser& fc) {
                    for (const auto& f : fc.getResults())
                        processor_.importPatchFile(f);
                    syncPresetBox();
                    if (patchBrowser_ != nullptr)
                        patchBrowser_->reload();
                });
        };
        cb.onExportZip = [this] {
            fileChooser_ = std::make_unique<juce::FileChooser>("Export openSmacker Patch Pack (.zip)", juce::File(), "*.zip");
            fileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                [this](const juce::FileChooser& fc) {
                    const auto dest = fc.getResult();
                    if (dest != juce::File())
                        processor_.exportPatchPackZip(dest);
                });
        };
        cb.onCreateUserBank = [this](const juce::String& n) {
            processor_.createUserPatchBank(n);
            if (patchBrowser_ != nullptr)
                patchBrowser_->reload();
        };
        cb.onRenameUserBank = [this](const juce::String& id, const juce::String& n) {
            processor_.renameUserPatchBank(id, n);
            if (patchBrowser_ != nullptr)
                patchBrowser_->reload();
        };
        cb.onDuplicateUserBank = [this](const juce::String& id) {
            processor_.duplicateUserPatchBank(id);
            if (patchBrowser_ != nullptr)
                patchBrowser_->reload();
        };
        cb.onDeleteUserBank = [this](const juce::String& id) {
            processor_.deleteUserPatchBank(id);
            if (patchBrowser_ != nullptr)
                patchBrowser_->reload();
        };
        cb.onClose = [this] { suiteBar_.setLibraryOpen(false); layoutContent(); };
        patchBrowser_ = std::make_unique<suite::PatchBrowserComponent>(processor_.patchManager(), std::move(cb));
        content_.addChildComponent(*patchBrowser_);
    }
    const bool show = !patchBrowser_->isVisible();
    if (show) {
        processor_.rebuildPatchManagerBanks();
        patchBrowser_->reload();
    }
    patchBrowser_->setVisible(show);
    suiteBar_.setLibraryOpen(show);
    if (show)
        patchBrowser_->toFront(true);
    layoutContent();
}

void OpenSmackerEditor::toggleExtendedSettings() {
    if (presetBrowser_ != nullptr) {
        presetBrowser_->setVisible(false);
        suiteBar_.setPresetsOpen(false);
    }
    if (patchBrowser_ != nullptr) {
        patchBrowser_->setVisible(false);
        suiteBar_.setLibraryOpen(false);
    }
    if (settingsDialog_ == nullptr) {
        suite::HardwareRomInfo hw;
        hw.isHardwareEmulator = false;
        suite::ExtendedSettingsDialog::Callbacks cb;
        cb.onSettingsChanged = [this](const suite::ExtendedSettings& s) {
            processor_.applyExtendedSettings(s);
            setWantsKeyboardFocus(processor_.wrapperType == juce::AudioProcessor::wrapperType_Standalone
                                  || s.qwertyCaptureEnabled);
            hoverInfoBar_.setVisible(s.hoverBarEnabled);
            layoutContent();
        };
        cb.onSaveCcProfile = [this](const juce::File& f) { processor_.midiCc.saveProfile(f); };
        cb.onLoadCcProfile = [this](const juce::File& f) { processor_.midiCc.loadProfile(f); };
        cb.onSaveDefaults = [this] { processor_.extendedSettings().saveDefaults("openSmacker"); };
        cb.onClose = [this] { suiteBar_.setSettingsOpen(false); layoutContent(); };
        settingsDialog_ = std::make_unique<suite::ExtendedSettingsDialog>(
            processor_.extendedSettings(), &processor_.midiCc, &processor_.mtsClient(), hw, std::move(cb), "openSmacker");
        content_.addChildComponent(*settingsDialog_);
    }
    const bool show = !settingsDialog_->isVisible();
    settingsDialog_->setVisible(show);
    suiteBar_.setSettingsOpen(show);
    if (show)
        settingsDialog_->toFront(true);
    layoutContent();
}

void OpenSmackerEditor::chooseProgram(int program) {
    if (program < 0) return;
    processor_.setCurrentProgram(program);
    syncPresetBox();
}

void OpenSmackerEditor::openPresets() {
    if (patchBrowser_ != nullptr) {
        patchBrowser_->setVisible(false);
        suiteBar_.setLibraryOpen(false);
    }
    if (settingsDialog_ != nullptr) {
        settingsDialog_->setVisible(false);
        suiteBar_.setSettingsOpen(false);
    }
    if (presetBrowser_ != nullptr && presetBrowser_->isVisible()) {
        presetBrowser_->setVisible(false);
        suiteBar_.setPresetsOpen(false);
        return;
    }
    std::vector<suite::PresetBrowser::FactoryPreset> factory;
    factory.reserve(static_cast<size_t>(processor_.getNumPrograms()));
    for (int i = 0; i < processor_.getNumPrograms(); ++i)
        factory.push_back({ processor_.getProgramName(i), i });
    presetBrowser_ = std::make_unique<suite::PresetBrowser>(
        processor_.presetStore(), std::move(factory),
        [this](int index) { chooseProgram(index); },
        [this](const juce::String& name, const juce::String& xml) {
            if (processor_.loadUserPresetXml(name, xml))
                syncPresetBox();
        },
        [this](const juce::String& name) { return processor_.saveUserPreset(name); },
        suiteStyle());
    presetBrowser_->setOnRename([this](const juce::String& oldName, const juce::String& newName) {
        if (processor_.presetName() == oldName) {
            processor_.parameters.state.setProperty("presetName", newName, nullptr);
            syncPresetBox();
        }
    });
    content_.addChildComponent(*presetBrowser_);
    presetBrowser_->setVisible(true);
    suiteBar_.setPresetsOpen(true);
    layoutContent();
}

void OpenSmackerEditor::setAdvancedView(bool advanced) {
    synthPanel_.setAdvancedMode(advanced);
    effectsPanel_.setAdvancedMode(advanced);
    performancePanel_.setAdvancedMode(advanced);
    markSelected(viewToggleBtn_, advanced);
    layoutContent();
}

void OpenSmackerEditor::setPage(int page) {
    if (presetBrowser_ != nullptr)
        presetBrowser_->setVisible(false);
    suiteBar_.setPresetsOpen(false);
    currentPage_ = juce::jlimit(0, 3, page);
    for (size_t i = 0; i < pages_.size(); ++i)
        markSelected(pages_[i], static_cast<int>(i) == currentPage_);
    synthPanel_.setPage(currentPage_ == 1 ? 1 : 0);
    stagePanel_.setVisible(currentPage_ == 0);
    synthPanel_.setVisible(currentPage_ <= 1);
    effectsPanel_.setVisible(currentPage_ == 2);
    performancePanel_.setVisible(currentPage_ == 3);
    layoutContent();
}

void OpenSmackerEditor::syncPresetBox() {
    const auto name = processor_.presetName();
    const int program = processor_.getCurrentProgram();
    const bool isFactory = program >= 0 && program < processor_.getNumPrograms()
        && name == processor_.getProgramName(program);
    presetBox_.setActiveItemId(isFactory ? program + 1 : 0);
    if (isFactory && !processor_.isPresetEdited()) {
        if (presetBox_.getSelectedId() != program + 1)
            presetBox_.setSelectedId(program + 1, juce::dontSendNotification);
        return;
    }
    const juce::String suffix = processor_.isPresetEdited() ? " *" : "";
    const auto text = name.isEmpty() ? juce::String("Custom sound") : name + suffix;
    if (presetBox_.getText() != text)
        presetBox_.setText(text, juce::dontSendNotification);
}

void OpenSmackerEditor::syncSuiteButtons() {
    suiteBar_.setUndoEnabled(processor_.canUndo(), processor_.canRedo());
    suiteBar_.setAbSlotB(processor_.abSlot() == 1);
}

void OpenSmackerEditor::timerCallback() {
    processor_.servicePendingMidiProgram();
    updateHoverInfo();
    if (!artBounds_.isEmpty())
        content_.repaint(artBounds_);
    syncPresetBox();
    syncSuiteButtons();
}

void OpenSmackerEditor::paint(juce::Graphics& g) {
    g.fillAll(theme::kInk);
}

void OpenSmackerEditor::paintContent(juce::Graphics& g) {
    g.fillAll(theme::kBackground);
    g.setColour(theme::kInk);
    g.fillRect(0, 0, content_.getWidth(), headerHeight);
    g.fillRect(0, headerHeight, railWidth, content_.getHeight() - headerHeight);
    g.setColour(theme::kPanelEdge);
    g.drawHorizontalLine(headerHeight - 1, 0, static_cast<float>(content_.getWidth()));
    g.setColour(theme::kText);
    g.setFont(juce::FontOptions(30.0f, juce::Font::bold));
    g.drawText("openSmacker", 18, 2, 196, 32, juce::Justification::centredLeft);
    g.setFont(juce::FontOptions(13.0f));
    g.setColour(theme::kTextDim);
    g.drawText("Trance percussion synth", 20, 32, 190, 16, juce::Justification::centredLeft);
    g.setFont(juce::FontOptions(14.5f, juce::Font::bold));
    g.setColour(theme::kText);
    g.drawText("Preset", 220, 7, 200, 19, juce::Justification::centredLeft);
    g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
    g.setColour(theme::kCaption);
    if (!editLabelBounds_.isEmpty())
        g.drawText("Edit", editLabelBounds_, juce::Justification::centredLeft);
    g.setFont(juce::FontOptions(13.5f));
    if (!versionBounds_.isEmpty())
        g.drawText("v" JucePlugin_VersionString, versionBounds_, juce::Justification::centredLeft);
    if (membrane_ && !artBounds_.isEmpty() && g.clipRegionIntersects(artBounds_)) {
        const float phase = processor_.animationBeatPhase(juce::Time::getMillisecondCounterHiRes() * 0.001);
        const float pulse = std::exp(-6.0f * phase);
        const auto centre = artBounds_.getCentre().toFloat();
        juce::Graphics::ScopedSaveState saved(g);
        g.addTransform(juce::AffineTransform::scale(1.0f + pulse * 0.05f, 1.0f - pulse * 0.18f, centre.x, centre.y));
        membrane_->drawWithin(g, artBounds_.toFloat().reduced(6, 3), juce::RectanglePlacement::centred, 0.76f + pulse * 0.24f);
    }
}

void OpenSmackerEditor::resized() {
    const float fit = std::min(static_cast<float>(getWidth()) / suite::kDefaultEditorWidth,
                                static_cast<float>(getHeight()) / suite::kDefaultEditorHeight);
    const float scale = std::clamp(fit, 0.7f, 2.0f);
    const int width = juce::roundToInt(suite::kDefaultEditorWidth * scale);
    const int height = juce::roundToInt(suite::kDefaultEditorHeight * scale);
    if (std::abs(width - getWidth()) > 1 || std::abs(height - getHeight()) > 1) {
        setSize(width, height);
        return;
    }
    const float ox = (static_cast<float>(getWidth()) - suite::kDefaultEditorWidth * scale) * 0.5f;
    const float oy = (static_cast<float>(getHeight()) - suite::kDefaultEditorHeight * scale) * 0.5f;
    const auto design = juce::AffineTransform::scale(scale).translated(ox, oy);
    content_.setTransform(design);
    constexpr int suiteX = 16;
    constexpr int suiteY = 82;
    suiteBar_.setBounds(0, 0, suite::kDefaultEditorWidth - suiteX - 18, 36);
    suiteBar_.setTransform(juce::AffineTransform::translation(static_cast<float>(suiteX), static_cast<float>(suiteY))
                                .followedBy(design));
    AudioProcessorEditor::resized();
    if (persistEditorSize_)
        processor_.setEditorSize(getWidth(), getHeight());
}

void OpenSmackerEditor::layoutContent() {
    auto top = content_.getLocalBounds().withTrimmedLeft(220).withTrimmedRight(18).withY(29).withHeight(38);
    auditionBtn_.setBounds(top.removeFromRight(159));
    top.removeFromRight(12);
    nextPresetBtn_.setBounds(top.removeFromRight(40).withHeight(40));
    top.removeFromRight(6);
    prevPresetBtn_.setBounds(top.removeFromRight(40).withHeight(40));
    top.removeFromRight(8);
    presetBox_.setBounds(top);

    auto rail = content_.getLocalBounds().withTrimmedTop(headerHeight).withWidth(railWidth).reduced(16, 8);
    versionBounds_ = rail.removeFromBottom(20);
    rail.removeFromBottom(6);
    viewToggleBtn_.setBounds(rail.removeFromBottom(40));
    rail.removeFromBottom(8);
    artBounds_ = rail.removeFromBottom(71).withSizeKeepingCentre(150, 71);
    rail.removeFromBottom(8);
    editLabelBounds_ = rail.removeFromTop(19);
    rail.removeFromTop(6);
    for (auto& page : pages_) {
        page.setBounds(rail.removeFromTop(37));
        rail.removeFromTop(6);
    }
    auto area = content_.getLocalBounds().withTrimmedTop(headerHeight).withTrimmedLeft(railWidth).reduced(14);
    if (currentPage_ == 0) {
        stagePanel_.setBounds(area.removeFromTop(88));
        area.removeFromTop(6);
    }
    synthPanel_.setBounds(area);
    effectsPanel_.setBounds(area);
    performancePanel_.setBounds(area);
    hoverInfoBar_.setBounds(content_.getLocalBounds()
                                .withTrimmedLeft(railWidth + 14)
                                .withTrimmedRight(14)
                                .removeFromBottom(14));
    if (presetBrowser_ != nullptr && presetBrowser_->isVisible()) {
        auto browser = content_.getLocalBounds().withTrimmedTop(headerHeight).withTrimmedLeft(railWidth).reduced(14);
        browser = browser.removeFromRight(std::min(420, browser.getWidth() - 24));
        browser.setHeight(std::min(460, browser.getHeight()));
        presetBrowser_->setBounds(browser);
        presetBrowser_->toFront(false);
    }
    if (patchBrowser_ != nullptr && patchBrowser_->isVisible()) {
        patchBrowser_->setBounds(content_.getLocalBounds().withTrimmedTop(headerHeight).reduced(16));
        patchBrowser_->toFront(false);
    }
    if (settingsDialog_ != nullptr && settingsDialog_->isVisible()) {
        settingsDialog_->setBounds(content_.getLocalBounds().withTrimmedTop(headerHeight).reduced(24));
        settingsDialog_->toFront(false);
    }
}
