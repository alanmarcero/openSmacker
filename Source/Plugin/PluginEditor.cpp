#include "PluginEditor.h"

#include "BinaryData.h"
#include "Parameters.h"
#include "Presets.h"
#include "Theme.h"

#include <algorithm>
#include <cmath>
#include <ranges>

namespace {

namespace theme = opensmacker::theme;
namespace params = opensmacker::params;
namespace presets = opensmacker::presets;

constexpr int kMinWidth = 900;
constexpr int kMinHeight = 570;
constexpr int kMaxWidth = 1600;
constexpr int kMaxHeight = 1280;
constexpr int kDefaultWidth = 1080;
constexpr int kDefaultHeight = 764;
constexpr int kMargin = 20;
constexpr int kHeaderHeight = 72;
constexpr int kScrollBarWidth = 10;
constexpr const char* kPatchFiles = "*.preset;*.fxp;*.zip";

suite::ToolbarTheme barTheme() {
    suite::ToolbarTheme colours;
    colours.bg = theme::kSteel;
    colours.surface = theme::kInk;
    colours.border = theme::kEdge;
    colours.ink = theme::kText;
    colours.muted = theme::kTextDim;
    colours.accent = theme::kCyan;
    colours.ok = theme::kMint;
    colours.warn = theme::kAmber;
    return colours;
}

bool hasActiveTextEditor(const juce::Component& root) {
    if (const auto* focused = juce::Component::getCurrentlyFocusedComponent();
        focused != nullptr && (focused == &root || root.isParentOf(focused))) {
        if (dynamic_cast<const juce::TextEditor*>(focused) != nullptr
            || focused->findParentComponentOfClass<juce::TextEditor>() != nullptr)
            return true;
    }
    const auto hasEditingLabel = [](const auto& self, const juce::Component& parent) -> bool {
        return std::ranges::any_of(parent.getChildren(), [&](const juce::Component* child) {
            if (!child->isVisible()) return false;
            if (const auto* label = dynamic_cast<const juce::Label*>(child); label != nullptr && label->isBeingEdited())
                return true;
            return self(self, *child);
        });
    };
    return hasEditingLabel(hasEditingLabel, root);
}

// findChildWithID searches only one level.
juce::Button* findButton(juce::Component& root, const juce::String& id) {
    if (root.getComponentID() == id) return dynamic_cast<juce::Button*>(&root);
    juce::Button* found = nullptr;
    std::ignore = std::ranges::any_of(root.getChildren(), [&](juce::Component* child) {
        found = findButton(*child, id);
        return found != nullptr;
    });
    return found;
}

} // namespace

OpenSmackerEditor::Badge::Badge() : drum_(juce::Drawable::createFromImageData(BinaryData::membrane_svg, BinaryData::membrane_svgSize)) {
    setComponentID("badge");
    setInterceptsMouseClicks(false, false);
}

void OpenSmackerEditor::Badge::show(float beatPhase) {
    if (juce::exactlyEqual(beatPhase, beatPhase_)) return;
    beatPhase_ = beatPhase;
    repaint();
}

void OpenSmackerEditor::Badge::paint(juce::Graphics& g) {
    const float pulse = std::exp(-5.0f * beatPhase_);
    const float size = 50.0f + 8.0f * pulse;
    const auto area = getLocalBounds().toFloat().withSizeKeepingCentre(size, size);
    drum_->drawWithin(g, area, juce::RectanglePlacement::centred, 0.83f + 0.17f * pulse);
}

void OpenSmackerEditor::MenuOpener::mouseDown(const juce::MouseEvent& event) {
    if (!event.mods.isPopupMenu() && !event.mods.isAltDown()) return;
    auto& clicked = *event.eventComponent;
    auto& routing = editor_.processor_.routing();
    const auto id = editor_.controlAt(&clicked);
    if (id.isNotEmpty()) {
        routing.showMenu(id, clicked);
        return;
    }
    // A text field and an open panel are not the background.
    const bool isText = dynamic_cast<juce::TextEditor*>(&clicked) != nullptr || clicked.findParentComponentOfClass<juce::TextEditor>() != nullptr;
    if (!isText && !editor_.overlays_.isParentOf(&clicked)) routing.showList(editor_);
}

OpenSmackerEditor::OpenSmackerEditor(OpenSmackerProcessor& owner)
    : AudioProcessorEditor(owner), processor_(owner), presetBrowser_(presets::factoryNames()), library_(owner.patchBanks().manager(), libraryCallbacks()) {
    setLookAndFeel(&lookAndFeel_);
    addMouseListener(&menuOpener_, true);

    const auto addButton = [this](suite::MidiActionButton& button, const juce::String& id, const juce::String& title, const juce::String& tip,
                                  std::function<void()> press) {
        opensmacker::ui::prepareWidget(button, id, title);
        button.setTooltip(tip);
        button.setColour(juce::TextButton::buttonOnColourId, theme::kCyan);
        button.onClick = std::move(press);
        addAndMakeVisible(button);
    };
    addAndMakeVisible(badge_);
    addButton(previousPreset_, "prevPreset", "Previous preset", "Load the previous preset.", [this] { presetBrowser_.step(processor_.presetName(), -1); });
    addButton(nextPreset_, "nextPreset", "Next preset", "Load the next preset.", [this] { presetBrowser_.step(processor_.presetName(), 1); });
    addButton(audition_, "audition", "Audition", "Play one hit at Root.", [this] { processor_.triggerAudition(); });
    audition_.setColour(juce::TextButton::buttonColourId, theme::kMint);
    audition_.setColour(juce::TextButton::textColourOffId, theme::kInk);
    addButton(viewToggle_, "viewToggle", "Advanced controls", "Switch between the essential controls and all of them.", [this] { setAdvancedView(!isAdvancedView()); });
    viewToggle_.setToggleable(true);

    opensmacker::ui::prepareWidget(presetBox_, "preset", "Preset");
    presetBox_.setTooltip("Choose a factory preset. Locked controls keep their values.");
    presetBox_.setColour(juce::ComboBox::outlineColourId, theme::kCyan);
    // One submenu for each family, which is the part of a name before " / ".
    const auto names = presets::factoryNames();
    juce::StringArray families;
    std::ranges::for_each(names, [&families](const juce::String& name) { families.addIfNotAlreadyThere(name.upToFirstOccurrenceOf(" / ", false, false)); });
    std::ranges::for_each(families, [&](const juce::String& family) {
        juce::PopupMenu sounds;
        std::ranges::for_each(std::views::iota(0, static_cast<int>(names.size())), [&](int index) {
            const auto& name = names[static_cast<size_t>(index)];
            if (name.startsWith(family + " / ")) sounds.addItem(index + 1, name);
        });
        presetBox_.getRootMenu()->addSubMenu(family, sounds);
    });
    presetBox_.onChange = [this] {
        const int item = presetBox_.getSelectedId();
        if (item > 0) processor_.setCurrentProgram(item - 1);
    };
    addAndMakeVisible(presetBox_);

    addButton(tabs_[0].button, "page_hit", "Hit page", "Shape the hit.", [this] { showPage(0); });
    addButton(tabs_[1].button, "page_perform", "Perform page", "Set up flam, roll, velocity, clock and MIDI.", [this] { showPage(1); });
    addButton(tabs_[2].button, "page_fx", "Effects page", "Add reverse, drive, compression, echo and reverb.", [this] { showPage(2); });
    tabs_[0].button.setButtonText("Hit");
    tabs_[1].button.setButtonText("Perform");
    tabs_[2].button.setButtonText("Effects");
    tabs_[0].page = opensmacker::ui::makeHitPage(owner);
    tabs_[1].page = opensmacker::ui::makePerformPage(owner);
    tabs_[2].page = opensmacker::ui::makeEffectsPage(owner);
    std::ranges::for_each(tabs_, [this](Tab& tab) {
        tab.button.setToggleable(true);
        // A hidden page has no parent to take the look from.
        tab.page->setLookAndFeel(&lookAndFeel_);
    });

    suiteBar_.bind({ .undo = [this] { processor_.undo(); },
                     .redo = [this] { processor_.redo(); },
                     .selectA = [this] { processor_.selectAbSlot(0); },
                     .selectB = [this] { processor_.selectAbSlot(1); },
                     .copyAtoB = [this] { processor_.copyAbSlot(true); },
                     .copyBtoA = [this] { processor_.copyAbSlot(false); },
                     .canUndo = [this] { return processor_.canUndo(); },
                     .canRedo = [this] { return processor_.canRedo(); },
                     .activeSlot = [this] { return processor_.abSlot(); },
                     .renderHit = [this] { return processor_.renderHitToTemporaryWav(); },
                     .togglePresets = [this] { toggleOverlay(presetBrowser_); },
                     .panic = [this] { processor_.triggerPanic(); },
                     .toggleLibrary = [this] {
                         processor_.patchBanks().refresh();
                         library_.reload();
                         toggleOverlay(library_);
                     },
                     .toggleSettings = [this] { toggleSettings(); } });
    addAndMakeVisible(suiteBar_);

    workspace_.setComponentID("workspace");
    workspace_.setScrollBarsShown(true, false);
    workspace_.setScrollBarThickness(kScrollBarWidth);
    workspace_.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
    addAndMakeVisible(workspace_);
    hoverInfoBar_.setComponentID("hoverInfoBar");
    hoverInfoBar_.setTheme(barTheme());
    addAndMakeVisible(hoverInfoBar_);

    presetBrowser_.setDirectory(processor_.patchBanks().presetFolder());
    presetBrowser_.captureState = [this] { return processor_.captureSound(); };
    presetBrowser_.loadFactory = [this](int index) { processor_.setCurrentProgram(index); };
    presetBrowser_.loadUser = [this](const juce::MemoryBlock& sound, const juce::String& name) { processor_.applySound(sound, name); };
    presetBrowser_.onSave = [this](const juce::String& name) { processor_.setUserPreset(name); };
    library_.setComponentID("patchLibrary");
    library_.setTheme(barTheme());
    overlays_.setInterceptsMouseClicks(false, true);
    overlays_.addChildComponent(presetBrowser_);
    overlays_.addChildComponent(library_);
    addChildComponent(overlays_);

    // Read before the first layout, which stores the size.
    const int savedWidth = owner.editorWidth();
    const int savedHeight = owner.editorHeight();
    showPage(0);
    refresh();
    setResizable(true, true);
    setResizeLimits(kMinWidth, kMinHeight, kMaxWidth, kMaxHeight);
    setSize(std::clamp(savedWidth > 0 ? savedWidth : kDefaultWidth, kMinWidth, kMaxWidth),
            std::clamp(savedHeight > 0 ? savedHeight : kDefaultHeight, kMinHeight, kMaxHeight));
    startTimerHz(30);
}

OpenSmackerEditor::~OpenSmackerEditor() {
    stopTimer();
    juce::PopupMenu::dismissAllActiveMenus();
    removeMouseListener(&menuOpener_);
    workspace_.setViewedComponent(nullptr, false);
    std::ranges::for_each(tabs_, [](Tab& tab) {
        if (tab.page != nullptr) tab.page->setLookAndFeel(nullptr);
    });
    setLookAndFeel(nullptr);
}

void OpenSmackerEditor::refresh() {
    const auto settings = processor_.extendedSettings();
    // The standalone app has no host that needs the keyboard.
    setWantsKeyboardFocus(settings.qwertyCaptureEnabled || processor_.wrapperType == juce::AudioProcessor::wrapperType_Standalone);
    if (hoverInfoBar_.isVisible() != settings.hoverBarEnabled) {
        hoverInfoBar_.setVisible(settings.hoverBarEnabled);
        resized();
    }
    tabs_[page_].page->refresh();
    suiteBar_.refresh();
    badge_.show(processor_.displayBeatPhase.load());
    audition_.setButtonText("Audition " + params::noteName(juce::roundToInt(processor_.routing().displayValue(params::kRootNote))));
    const auto preset = processor_.presetDisplayName();
    if (presetBox_.getText() != preset) presetBox_.setText(preset, juce::dontSendNotification);
    describe(juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse());
}

void OpenSmackerEditor::setAdvancedView(bool isAdvanced) {
    viewToggle_.setToggleState(isAdvanced, juce::dontSendNotification);
    std::ranges::for_each(tabs_, [isAdvanced](Tab& tab) { tab.page->setAdvanced(isAdvanced); });
    workspace_.setViewPosition(0, 0);
    resized();
}

void OpenSmackerEditor::showPage(size_t index) {
    page_ = index;
    std::ranges::for_each(tabs_, [](Tab& tab) { tab.button.setToggleState(false, juce::dontSendNotification); });
    tabs_[index].button.setToggleState(true, juce::dontSendNotification);
    tabs_[index].page->refresh();
    workspace_.setViewedComponent(tabs_[index].page.get(), false);
    resized();
}

bool OpenSmackerEditor::performMidiAction(const juce::String& id) {
    auto* button = findButton(*this, id);
    if (button == nullptr || button->onClick == nullptr) return false;
    if (button->isEnabled()) button->onClick();
    return true;
}

juce::String OpenSmackerEditor::controlAt(const juce::Component* component) const {
    if (component == nullptr || component == this || dynamic_cast<const juce::TextEditor*>(component) != nullptr) return {};
    const auto id = component->getComponentID();
    if (processor_.parameters.getParameter(id) != nullptr || processor_.routing().hasAction(id)) return id;
    return controlAt(component->getParentComponent());
}

void OpenSmackerEditor::describe(juce::Component* hovered) {
    const auto& routing = processor_.routing();
    if (routing.isLearning()) {
        hoverInfoBar_.setInfo(routing.learningDisplayName(), {}, -1, false, true,
                              "Listening for incoming MIDI CC (Esc or click banner to cancel)");
        return;
    }
    auto* client = dynamic_cast<juce::TooltipClient*>(hovered);
    if (client == nullptr) {
        hoverInfoBar_.clearInfo();
        return;
    }
    const auto id = controlAt(hovered);
    if (const auto* parameter = processor_.parameters.getParameter(id)) {
        const auto value = parameter->getText(parameter->convertTo0to1(routing.displayValue(id)), 48);
        hoverInfoBar_.setInfo(parameter->getName(64), value, routing.assignment(id), routing.isLocked(id), routing.isLearning(id), client->getTooltip());
        return;
    }
    // The text of a menu is a component without a title.
    if (hovered->getTitle().isEmpty()) {
        describe(hovered->getParentComponent());
        return;
    }
    hoverInfoBar_.setInfo(hovered->getTitle(), {}, routing.assignment(id), false, routing.isLearning(id), client->getTooltip());
}

void OpenSmackerEditor::toggleOverlay(juce::Component& overlay) {
    const bool opens = !overlay.isVisible();
    std::ranges::for_each(overlays_.getChildren(), [](juce::Component* other) { other->setVisible(false); });
    overlay.setVisible(opens);
    overlays_.setVisible(opens);
    resized();
}

void OpenSmackerEditor::toggleSettings() {
    // A project can load other settings while the panel is closed.
    if (settings_ == nullptr || !settings_->isVisible()) {
        suite::ExtendedSettingsDialog::Callbacks callbacks;
        callbacks.onSettingsChanged = [this](const suite::ExtendedSettings& settings) {
            processor_.applyExtendedSettings(settings);
            refresh();
        };
        callbacks.onSaveDefaults = [this] { processor_.extendedSettings().saveDefaults("openSmacker"); };
        // Hide the controls whose settings openSmacker does not read.
        const suite::ExtendedSettingsCapabilities caps{ .showQuality = false, .showLimiterMode = false,
            .showSafetyBuffer = false, .showTurboMidi = false, .showMulticore = false, .showOpenGl = false,
            .showMpe = false, .showMacros = false, .showVoiceControls = false, .showVoiceSpread = false,
            .showAuthenticDac = false, .showScrollWheel = false, .showTooltips = false, .showKeyboard = false,
            .showPostFxTab = false };
        settings_ = std::make_unique<suite::ExtendedSettingsDialog>(processor_.extendedSettings(), nullptr, nullptr,
                                                                    suite::HardwareRomInfo{ .isHardwareEmulator = false },
                                                                    std::move(callbacks), "openSmacker", caps);
        settings_->setComponentID("extendedSettings");
        settings_->setTheme(barTheme());
        overlays_.addChildComponent(*settings_);
    }
    toggleOverlay(*settings_);
}

suite::PatchBrowserComponent::Callbacks OpenSmackerEditor::libraryCallbacks() {
    suite::PatchBrowserComponent::Callbacks callbacks;
    callbacks.onLoadPatch = [this](const suite::PatchRecord& patch) { processor_.loadPatch(patch); };
    callbacks.onAutoAudition = [this] { processor_.triggerAudition(); };
    callbacks.onSavePatch = [this](const juce::String& name, const juce::String&) {
        processor_.savePatch(name);
        library_.reload();
    };
    callbacks.onSavePatchAs = callbacks.onSavePatch;
    callbacks.onRevertPatch = [this] { processor_.revertPatch(); };
    callbacks.onInitPatch = [this] { processor_.initPatch(); };
    callbacks.onMutatePatch = [this](float amount) { processor_.mutatePatch(amount); };
    callbacks.onCopyPatch = [this] { processor_.copyPatch(); };
    callbacks.onPastePatch = [this] { processor_.pastePatch(); };
    callbacks.onCreateUserBank = [this](const juce::String& name) {
        processor_.patchBanks().createBank(name);
        library_.reload();
    };
    callbacks.onImportFiles = [this] {
        using Browser = juce::FileBrowserComponent;
        fileChooser_ = std::make_unique<juce::FileChooser>("Import presets or a patch pack", juce::File(), kPatchFiles);
        const juce::Component::SafePointer<OpenSmackerEditor> safeThis(this);
        fileChooser_->launchAsync(Browser::openMode | Browser::canSelectFiles | Browser::canSelectMultipleItems,
                                  [safeThis](const juce::FileChooser& chooser) {
                                      if (safeThis == nullptr) return;
                                      std::ranges::for_each(chooser.getResults(), [safeThis](const juce::File& file) {
                                          safeThis->processor_.importPatchFile(file);
                                      });
                                      safeThis->library_.reload();
                                  });
    };
    callbacks.onExportZip = [this] {
        using Browser = juce::FileBrowserComponent;
        fileChooser_ = std::make_unique<juce::FileChooser>("Export a patch pack", juce::File(), "*.zip");
        const juce::Component::SafePointer<OpenSmackerEditor> safeThis(this);
        fileChooser_->launchAsync(Browser::saveMode | Browser::canSelectFiles,
                                  [safeThis](const juce::FileChooser& chooser) {
                                      if (safeThis == nullptr) return;
                                      if (chooser.getResult() != juce::File())
                                          safeThis->processor_.exportPatchPack(chooser.getResult());
                                  });
    };
    return callbacks;
}

bool OpenSmackerEditor::isInterestedInFileDrag(const juce::StringArray& files) {
    return std::ranges::any_of(files, [](const juce::String& path) { return juce::File(path).hasFileExtension("preset;fxp;zip"); });
}

void OpenSmackerEditor::filesDropped(const juce::StringArray& files, int, int) {
    std::ranges::for_each(files, [this](const juce::String& path) { processor_.importPatchFile(juce::File(path)); });
    library_.reload();
}

bool OpenSmackerEditor::keyPressed(const juce::KeyPress& key) {
    if (key == juce::KeyPress(juce::KeyPress::escapeKey)) {
        if (library_.isVisible() && library_.clearSearchIfNotEmpty()) return true;
        if (presetBrowser_.isVisible() && presetBrowser_.clearSearchIfNotEmpty()) return true;
        const auto& overlays = overlays_.getChildren();
        const auto open = std::ranges::find_if(overlays, [](const juce::Component* overlay) { return overlay->isVisible(); });
        if (open == overlays.end()) return false;
        (*open)->setVisible(false);
        overlays_.setVisible(false);
        return true;
    }
    if (hasActiveTextEditor(*this)) return false;
    constexpr auto command = juce::ModifierKeys::commandModifier;
    if (key == juce::KeyPress('z', command, 0)) return performMidiAction("undo");
    if (key == juce::KeyPress('z', command | juce::ModifierKeys::shiftModifier, 0)) return performMidiAction("redo");
    return false;
}

void OpenSmackerEditor::paint(juce::Graphics& g) {
    g.fillAll(theme::kInk);
    g.setColour(theme::kSteel);
    g.fillRect(getLocalBounds().removeFromTop(kHeaderHeight));

    const juce::Font nameFont(juce::FontOptions(26.0f, juce::Font::bold));
    const int nameWidth = juce::GlyphArrangement::getStringWidthInt(nameFont, JucePlugin_Name);
    g.setColour(theme::kText);
    g.setFont(nameFont);
    g.drawText(JucePlugin_Name, 72, 12, nameWidth + 2, 30, juce::Justification::centredLeft);
    g.setColour(theme::kTextDim);
    g.setFont(juce::FontOptions(opensmacker::ui::kLabelFont));
    g.drawText("Percussion synthesizer", 73, 40, 175, 18, juce::Justification::centredLeft);
}

void OpenSmackerEditor::resized() {
    processor_.setEditorSize(getWidth(), getHeight());
    auto area = getLocalBounds().reduced(kMargin, 0);

    auto header = area.removeFromTop(kHeaderHeight).withSizeKeepingCentre(area.getWidth(), 40);
    badge_.setBounds(12, 6, 58, 60);
    audition_.setBounds(header.removeFromRight(122));
    header.removeFromRight(16);
    nextPreset_.setBounds(header.removeFromRight(40));
    header.removeFromRight(4);
    previousPreset_.setBounds(header.removeFromRight(40));
    header.removeFromRight(4);
    presetBox_.setBounds(header.removeFromRight(std::min(310, header.getWidth() - 290)));

    auto nav = area.removeFromTop(60).reduced(0, 10);
    std::ranges::for_each(tabs_, [&nav](Tab& tab) {
        tab.button.setBounds(nav.removeFromLeft(90));
        nav.removeFromLeft(4);
    });
    viewToggle_.setBounds(nav.removeFromRight(164));
    suiteBar_.setBounds(area.removeFromTop(48).reduced(0, 4));

    area.removeFromBottom(4);
    if (hoverInfoBar_.isVisible()) hoverInfoBar_.setBounds(area.removeFromBottom(suite::HoverInfoBar::kBarHeight));
    area.removeFromBottom(4);
    workspace_.setBounds(area);
    auto& page = *tabs_[page_].page;
    const int needed = page.minimumHeight();
    const int scrollBar = needed > area.getHeight() ? kScrollBarWidth : 0;
    page.setSize(area.getWidth() - scrollBar, std::max(area.getHeight(), needed));

    overlays_.setBounds(getLocalBounds());
    const auto belowHeader = getLocalBounds().withTrimmedTop(kHeaderHeight).reduced(kMargin, 8);
    std::ranges::for_each(overlays_.getChildren(), [&belowHeader](juce::Component* overlay) { overlay->setBounds(belowHeader); });
    presetBrowser_.setBounds(area.removeFromRight(420).withTrimmedTop(8).withHeight(std::min(460, area.getHeight() - 16)));
}
