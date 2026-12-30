#include "ParameterRouting.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <ranges>

namespace {

constexpr int kNumControllers = 128;
constexpr int kUnassignedItem = 1;
constexpr int kFirstCcItem = 2;
constexpr int kLockItem = 1000;
constexpr int kResetItem = 1001;
constexpr int kLearnItem = 1002;
constexpr int kUnlearnItem = 1003;
constexpr int kFirstValueItem = 2000;
constexpr int kFirstActionItem = 1000;
// The Value menu of a parameter with more steps lists only kDialMenuSteps of them.
constexpr int kMaxListedSteps = 128;
constexpr int kDialMenuSteps = 21;
constexpr const char* kActionTree = "MidiActions";
constexpr const char* kAuditionId = "audition";

[[nodiscard]] std::vector<float> valueSteps(const juce::RangedAudioParameter& parameter, int lastValueStep) {
    std::vector<float> steps;
    steps.reserve(static_cast<size_t>(lastValueStep + 2));
    std::ranges::for_each(std::views::iota(0, lastValueStep + 1), [&](int step) {
        steps.push_back(static_cast<float>(step) / static_cast<float>(lastValueStep));
    });
    const auto range = parameter.getNormalisableRange();
    if (lastValueStep + 1 == kDialMenuSteps && range.start < 0.0f && range.end > 0.0f) {
        const float zeroNorm = parameter.convertTo0to1(0.0f);
        const bool hasZero = std::ranges::any_of(steps, [zeroNorm](float v) {
            return std::abs(v - zeroNorm) < 1.0e-3f;
        });
        if (!hasZero)
            steps.insert(std::ranges::upper_bound(steps, zeroNorm), zeroNorm);
    }
    return steps;
}

constexpr std::array<std::pair<const char*, const char*>, 22> kActions{ {
    { kAuditionId, "Audition" }, { "prevPreset", "Previous preset" }, { "nextPreset", "Next preset" },
    { "undo", "Undo" }, { "redo", "Redo" }, { "abA", "Compare A" }, { "abB", "Compare B" },
    { "copyAtoB", "Copy A to B" }, { "copyBtoA", "Copy B to A" }, { "dragHit", "Export hit" },
    { "presets", "Preset browser" }, { "page_hit", "Hit page" }, { "page_perform", "Perform page" }, { "page_fx", "Effects page" },
    { "viewToggle", "Advanced controls" }, { "presetSave", "Save preset" }, { "presetRename", "Rename preset" },
    { "presetDelete", "Delete preset" }, { "presetFavsOnly", "Favorites only" }, { "panic", "MIDI panic" },
    { "library", "Patch library" }, { "settings", "Extended settings" }
} };

} // namespace

void editParameter(juce::AudioProcessorParameter& parameter, float normalised) {
    parameter.beginChangeGesture();
    parameter.setValueNotifyingHost(normalised);
    parameter.endChangeGesture();
}

class ParameterRouting::LearnBanner final : public juce::Component,
                                            private juce::ComponentListener,
                                            private juce::KeyListener,
                                            private juce::Timer {
public:
    explicit LearnBanner(ParameterRouting& owner) : owner_(owner) {
        setInterceptsMouseClicks(true, false);
        setWantsKeyboardFocus(false);
        setAlwaysOnTop(true);
    }

    ~LearnBanner() override {
        stopTimer();
        detach();
    }

    void attach(juce::Component* anchor) {
        if (!juce::MessageManager::existsAndIsCurrentThread()) return;
        auto* editor = resolveEditor(anchor);
        if (editor != nullptr) {
            if (editor_ != editor) {
                detach();
                editor_ = editor;
                editor_->addAndMakeVisible(this);
                editor_->addComponentListener(this);
                editor_->addKeyListener(this);
            }
            confirmedTicks_ = 0;
            learnedText_.clear();
            setVisible(true);
            toFront(false);
            updateLayout();
            repaint();
        }
        if (!isTimerRunning()) startTimer(40);
    }

    void dismiss() {
        stopTimer();
        confirmedTicks_ = 0;
        learnedText_.clear();
        detach();
    }

    void paint(juce::Graphics& g) override {
        const auto bounds = getLocalBounds().toFloat().reduced(1.0f);
        const bool confirmed = confirmedTicks_ > 0;
        const auto bg = confirmed ? juce::Colour(0xe8122b24) : juce::Colour(0xe8241d12);
        const auto border = confirmed ? juce::Colour(0xff3ee09c) : juce::Colour(0xffffb347);
        const auto textCol = confirmed ? juce::Colour(0xffc9ffe8) : juce::Colour(0xfffff0d4);
        g.setColour(bg);
        g.fillRoundedRectangle(bounds, 12.0f);
        g.setColour(border);
        g.drawRoundedRectangle(bounds, 12.0f, 1.5f);
        const float pulse = confirmed ? 1.0f : (0.55f + 0.45f * std::sin(static_cast<float>(pulseTick_) * 0.35f));
        g.setColour(border.withAlpha(pulse));
        g.fillEllipse(10.0f, bounds.getCentreY() - 4.0f, 8.0f, 8.0f);
        g.setColour(textCol);
        g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        const auto activeName = owner_.learningDisplayName();
        const auto display = activeName.isNotEmpty() ? activeName : juce::String("Parameter");
        const auto label = confirmed
            ? learnedText_
            : ("MIDI LEARN: " + display + " - move any MIDI CC (Esc or click to cancel)");
        g.drawText(label, getLocalBounds().withTrimmedLeft(24).withTrimmedRight(12),
                   juce::Justification::centredLeft, true);
    }

    void mouseDown(const juce::MouseEvent&) override {
        if (owner_.isLearning()) {
            owner_.cancelLearn();
            return;
        }
        dismiss();
    }

private:
    static juce::Component* resolveEditor(juce::Component* anchor) {
        if (anchor == nullptr) return nullptr;
        if (auto* ed = dynamic_cast<juce::AudioProcessorEditor*>(anchor)) return ed;
        return anchor->findParentComponentOfClass<juce::AudioProcessorEditor>();
    }

    void updateLayout() {
        if (editor_ == nullptr) return;
        const int maxW = std::max(160, editor_->getWidth() - 24);
        const int w = std::min(maxW, 470);
        const int x = (editor_->getWidth() - w) / 2;
        const int y = editor_->getHeight() > 120 ? 36 : 6;
        setBounds(x, y, w, 26);
    }

    void detach() {
        if (editor_ == nullptr) return;
        editor_->removeKeyListener(this);
        editor_->removeComponentListener(this);
        editor_->removeChildComponent(this);
        editor_ = nullptr;
    }

    using juce::Component::keyPressed;
    bool keyPressed(const juce::KeyPress& key, juce::Component*) override {
        if (key != juce::KeyPress::escapeKey || !owner_.isLearning()) return false;
        owner_.cancelLearn();
        return true;
    }

    void componentMovedOrResized(juce::Component&, bool, bool wasResized) override {
        if (wasResized) updateLayout();
    }

    void componentBeingDeleted(juce::Component&) override {
        detach();
        if (!owner_.isLearning()) stopTimer();
    }

    void timerCallback() override {
        juce::String learnedName;
        int learnedCc = -1;
        if (owner_.consumeLearned(learnedName, learnedCc)) {
            if (editor_ != nullptr) {
                const auto display = learnedName.isNotEmpty() ? learnedName : juce::String("Parameter");
                learnedText_ = "MIDI LEARNED: " + display + " -> CC " + juce::String(learnedCc);
                confirmedTicks_ = 35;
                updateLayout();
                repaint();
                editor_->repaint();
                return;
            }
            stopTimer();
            return;
        }
        if (confirmedTicks_ > 0) {
            if (--confirmedTicks_ == 0) dismiss();
            return;
        }
        if (!owner_.isLearning()) {
            dismiss();
            return;
        }
        ++pulseTick_;
        if (editor_ != nullptr) repaint();
    }

    ParameterRouting& owner_;
    juce::Component::SafePointer<juce::Component> editor_;
    juce::String learnedText_;
    int confirmedTicks_ = 0;
    int pulseTick_ = 0;
};

ParameterRouting::ParameterRouting(juce::AudioProcessorValueTreeState& state) : processor_(state.processor) {
    std::ranges::for_each(kActions, [this](const auto& action) {
        auto entry = std::make_unique<Action>();
        entry->id = action.first;
        entry->title = action.second;
        actions_.push_back(std::move(entry));
    });
    std::ranges::for_each(processor_.getParameters(), [&](juce::AudioProcessorParameter* parameter) {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter);
        if (ranged == nullptr) return;
        auto entry = std::make_unique<Entry>();
        entry->parameter = ranged;
        entry->host = state.getRawParameterValue(ranged->paramID);
        const int numSteps = ranged->getNumSteps();
        entry->lastValueStep = (numSteps <= kMaxListedSteps ? numSteps : kDialMenuSteps) - 1;
        entry->effective.store(entry->host->load());
        entries_.push_back(std::move(entry));
        ranged->addListener(this);
    });
}

ParameterRouting::~ParameterRouting() {
    learnBanner_.reset();
    std::ranges::for_each(entries_, [this](const auto& entry) { entry->parameter->removeListener(this); });
}

void ParameterRouting::ensureLearnBanner(juce::Component* anchor) {
    if (!juce::MessageManager::existsAndIsCurrentThread()) return;
    if (learnBanner_ == nullptr) learnBanner_ = std::make_unique<LearnBanner>(*this);
    learnBanner_->attach(anchor);
}

void ParameterRouting::startLearn(const juce::String& id, juce::Component* anchor) {
    learnParamIndex_.store(-1, std::memory_order_release);
    learnActionIndex_.store(-1, std::memory_order_release);
    lastLearnedParamIndex_.store(-1, std::memory_order_relaxed);
    lastLearnedActionIndex_.store(-1, std::memory_order_relaxed);
    lastLearnedCc_.store(-1, std::memory_order_relaxed);
    learnHostDirty_.store(false, std::memory_order_relaxed);

    const auto pIt = std::ranges::find_if(entries_, [&](const auto& entry) { return entry->parameter->paramID == id; });
    if (pIt != entries_.end()) {
        learnParamIndex_.store(static_cast<int>(std::distance(entries_.begin(), pIt)), std::memory_order_release);
        ensureLearnBanner(anchor);
        return;
    }
    const auto aIt = std::ranges::find_if(actions_, [&](const auto& action) { return action->id == id; });
    if (aIt != actions_.end()) {
        learnActionIndex_.store(static_cast<int>(std::distance(actions_.begin(), aIt)), std::memory_order_release);
        ensureLearnBanner(anchor);
        return;
    }
    cancelLearn();
}

void ParameterRouting::cancelLearn() {
    learnParamIndex_.store(-1, std::memory_order_release);
    learnActionIndex_.store(-1, std::memory_order_release);
    if (learnBanner_ != nullptr && juce::MessageManager::existsAndIsCurrentThread())
        learnBanner_->dismiss();
}

bool ParameterRouting::isLearning() const noexcept {
    return learnParamIndex_.load(std::memory_order_acquire) >= 0
        || learnActionIndex_.load(std::memory_order_acquire) >= 0;
}

bool ParameterRouting::isLearning(const juce::String& id) const noexcept {
    const int pIdx = learnParamIndex_.load(std::memory_order_acquire);
    if (pIdx >= 0 && pIdx < static_cast<int>(entries_.size())
        && entries_[static_cast<size_t>(pIdx)]->parameter->paramID == id)
        return true;
    const int aIdx = learnActionIndex_.load(std::memory_order_acquire);
    return aIdx >= 0 && aIdx < static_cast<int>(actions_.size())
        && actions_[static_cast<size_t>(aIdx)]->id == id;
}

juce::String ParameterRouting::learningDisplayName() const {
    const int pIdx = learnParamIndex_.load(std::memory_order_acquire);
    if (pIdx >= 0 && pIdx < static_cast<int>(entries_.size()))
        return entries_[static_cast<size_t>(pIdx)]->parameter->getName(64);
    const int aIdx = learnActionIndex_.load(std::memory_order_acquire);
    if (aIdx >= 0 && aIdx < static_cast<int>(actions_.size()))
        return actions_[static_cast<size_t>(aIdx)]->title;
    return {};
}

bool ParameterRouting::consumeLearned(juce::String& outName, int& outCc) {
    if (!learnHostDirty_.exchange(false, std::memory_order_acq_rel)) return false;
    outCc = lastLearnedCc_.load(std::memory_order_relaxed);
    const int pIdx = lastLearnedParamIndex_.exchange(-1, std::memory_order_relaxed);
    const int aIdx = lastLearnedActionIndex_.exchange(-1, std::memory_order_relaxed);
    if (pIdx >= 0 && pIdx < static_cast<int>(entries_.size()))
        outName = entries_[static_cast<size_t>(pIdx)]->parameter->getName(64);
    if (aIdx >= 0 && aIdx < static_cast<int>(actions_.size()))
        outName = actions_[static_cast<size_t>(aIdx)]->title;
    processor_.updateHostDisplay(juce::AudioProcessor::ChangeDetails{}.withNonParameterStateChanged(true));
    return true;
}

bool ParameterRouting::flushHostNotification() {
    juce::String ignoredName;
    int ignoredCc = -1;
    return consumeLearned(ignoredName, ignoredCc);
}

ParameterRouting::Entry* ParameterRouting::find(const juce::String& id) const {
    const auto found = std::ranges::find_if(entries_, [&](const auto& entry) { return entry->parameter->paramID == id; });
    if (found == entries_.end()) return nullptr;
    return found->get();
}

ParameterRouting::Action* ParameterRouting::findAction(const juce::String& id) const {
    const auto found = std::ranges::find_if(actions_, [&](const auto& action) { return action->id == id; });
    if (found == actions_.end()) return nullptr;
    return found->get();
}

std::atomic<int>* ParameterRouting::findCc(const juce::String& id) const {
    if (auto* entry = find(id)) return &entry->cc;
    if (auto* action = findAction(id)) return &action->cc;
    return nullptr;
}

void ParameterRouting::parameterValueChanged(int index, float normalised) {
    const auto found = std::ranges::find_if(entries_, [index](const auto& entry) { return entry->parameter->getParameterIndex() == index; });
    if (found == entries_.end()) return;
    (*found)->effective.store((*found)->parameter->convertFrom0to1(normalised));
    (*found)->isOverridden.store(false);
}

std::atomic<float>* ParameterRouting::effectiveRaw(const juce::String& id) const {
    auto* entry = find(id);
    return entry == nullptr ? nullptr : &entry->effective;
}

float ParameterRouting::displayValue(const juce::String& id) const {
    const auto* entry = find(id);
    if (entry == nullptr) return 0.0f;
    return entry->effective.load();
}

bool ParameterRouting::isOverridden(const juce::String& id) const {
    const auto* entry = find(id);
    return entry != nullptr && entry->isOverridden.load();
}

void ParameterRouting::setLocked(const juce::String& id, bool locked) {
    if (auto* entry = find(id)) entry->isLocked.store(locked);
}

bool ParameterRouting::isLocked(const juce::String& id) const {
    const auto* entry = find(id);
    return entry != nullptr && entry->isLocked.load();
}

void ParameterRouting::assignCc(const juce::String& id, int cc) {
    auto* const assigned = findCc(id);
    if (assigned == nullptr || assigned->exchange(cc) == cc) return;

    // What the old controller held ends here.
    if (auto* entry = find(id)) {
        entry->effective.store(entry->host->load());
        entry->isOverridden.store(false);
    }
    if (auto* action = findAction(id)) action->isPressed.store(false);
    processor_.updateHostDisplay(juce::AudioProcessor::ChangeDetails{}.withNonParameterStateChanged(true));
}

int ParameterRouting::assignment(const juce::String& id) const {
    const auto* assigned = findCc(id);
    if (assigned == nullptr) return kUnassigned;
    return assigned->load();
}

std::bitset<128> ParameterRouting::assignedControllers() const noexcept {
    std::bitset<128> controllers;
    const auto mark = [&controllers](const auto& target) {
        const int cc = target->cc.load(std::memory_order_relaxed);
        if (cc >= 0) controllers[static_cast<size_t>(cc)] = true;
    };
    std::ranges::for_each(entries_, mark);
    std::ranges::for_each(actions_, mark);
    return controllers;
}

bool ParameterRouting::applyCc(int controller, int value) noexcept {
    if (controller < 0 || controller >= kNumControllers) return false;
    // Channel mode messages (CC 120-127) are sent by DAWs on stop, so MIDI Learn ignores them.
    if (controller < 120 && learnParamIndex_.load(std::memory_order_relaxed) >= 0) {
        const int idx = learnParamIndex_.exchange(-1, std::memory_order_acq_rel);
        if (idx >= 0 && idx < static_cast<int>(entries_.size())) {
            entries_[static_cast<size_t>(idx)]->cc.store(controller, std::memory_order_release);
            lastLearnedActionIndex_.store(-1, std::memory_order_relaxed);
            lastLearnedParamIndex_.store(idx, std::memory_order_relaxed);
            lastLearnedCc_.store(controller, std::memory_order_relaxed);
            learnHostDirty_.store(true, std::memory_order_release);
        }
    }
    const float normalised = static_cast<float>(std::clamp(value, 0, 127)) / 127.0f;
    bool changed = false;
    std::ranges::for_each(entries_, [&](const auto& entry) {
        if (entry->cc.load(std::memory_order_relaxed) != controller) return;
        entry->effective.store(entry->parameter->convertFrom0to1(normalised), std::memory_order_relaxed);
        entry->isOverridden.store(true, std::memory_order_relaxed);
        changed = true;
    });
    return changed;
}

void ParameterRouting::clearPerformance() noexcept {
    std::ranges::for_each(entries_, [](const auto& entry) {
        entry->effective.store(entry->host->load());
        entry->isOverridden.store(false);
    });
}

bool ParameterRouting::hasAction(const juce::String& id) const { return findAction(id) != nullptr; }

bool ParameterRouting::captureActionCc(int controller, int value) noexcept {
    if (controller >= 0 && controller < 120 && learnActionIndex_.load(std::memory_order_relaxed) >= 0) {
        const int idx = learnActionIndex_.exchange(-1, std::memory_order_acq_rel);
        if (idx >= 0 && idx < static_cast<int>(actions_.size())) {
            actions_[static_cast<size_t>(idx)]->cc.store(controller, std::memory_order_release);
            actions_[static_cast<size_t>(idx)]->isPressed.store(false, std::memory_order_relaxed);
            lastLearnedParamIndex_.store(-1, std::memory_order_relaxed);
            lastLearnedActionIndex_.store(idx, std::memory_order_relaxed);
            lastLearnedCc_.store(controller, std::memory_order_relaxed);
            learnHostDirty_.store(true, std::memory_order_release);
        }
    }
    const bool isHigh = value >= 64;
    bool isAudition = false;
    std::ranges::for_each(std::views::iota(size_t{ 0 }, actions_.size()), [&](size_t index) {
        auto& action = *actions_[index];
        if (action.cc.load(std::memory_order_relaxed) != controller) return;
        const bool wasPressed = action.isPressed.exchange(isHigh, std::memory_order_relaxed);
        if (!isHigh || wasPressed) return;
        if (action.id == kAuditionId) {
            isAudition = true;
            return;
        }
        pressed_.push(index);
    });
    return isAudition;
}

bool ParameterRouting::popAction(juce::String& id) {
    size_t index = 0;
    if (!pressed_.pop(index)) return false;
    id = actions_[index]->id;
    return true;
}

juce::PopupMenu ParameterRouting::menu(const juce::String& id) const {
    if (findCc(id) == nullptr) return {};
    const int assigned = assignment(id);
    const bool learning = isLearning(id);
    const auto learnLabel = learning ? juce::String("Cancel MIDI Learn") : juce::String("MIDI Learn");
    juce::PopupMenu controllers;
    controllers.addItem(kLearnItem, learnLabel, true, learning);
    controllers.addItem(kUnassignedItem, "Unassigned", true, assigned == kUnassigned);
    controllers.addSeparator();
    std::ranges::for_each(std::views::iota(0, kNumControllers), [&controllers, assigned](int cc) {
        controllers.addItem(kFirstCcItem + cc, "CC " + juce::String(cc), true, assigned == cc);
    });
    const auto* entry = find(id);
    if (entry == nullptr) {
        juce::PopupMenu actionMenu;
        actionMenu.addItem(kLearnItem, learnLabel, true, learning);
        if (assigned >= 0) actionMenu.addItem(kUnlearnItem, "MIDI Unlearn (CC " + juce::String(assigned) + ")");
        actionMenu.addSeparator();
        actionMenu.addItem(kUnassignedItem, "Unassigned", true, assigned == kUnassigned);
        std::ranges::for_each(std::views::iota(0, kNumControllers), [&actionMenu, assigned](int cc) {
            actionMenu.addItem(kFirstCcItem + cc, "CC " + juce::String(cc), true, assigned == cc);
        });
        return actionMenu;
    }

    const auto& parameter = *entry->parameter;
    const float current = parameter.convertTo0to1(entry->effective.load());
    const auto steps = valueSteps(parameter, entry->lastValueStep);
    juce::PopupMenu values;
    std::ranges::for_each(std::views::iota(size_t{ 0 }, steps.size()), [&](size_t idx) {
        const float normalised = steps[idx];
        values.addItem(kFirstValueItem + static_cast<int>(idx), parameter.getText(normalised, 64), true,
                       std::abs(current - normalised) < 1.0e-4f);
    });
    juce::PopupMenu menu;
    menu.addItem(kLockItem, "Lock Param", true, entry->isLocked.load());
    menu.addItem(kLearnItem, learnLabel, true, learning);
    if (assigned >= 0) menu.addItem(kUnlearnItem, "MIDI Unlearn (CC " + juce::String(assigned) + ")");
    menu.addSubMenu("MIDI CC", controllers);
    menu.addSubMenu("Value", values);
    menu.addItem(kResetItem, "Reset to default");
    return menu;
}

void ParameterRouting::choose(const juce::String& id, int item, juce::Component* anchor) {
    if (item == kLearnItem) {
        if (isLearning(id)) {
            cancelLearn();
            return;
        }
        startLearn(id, anchor);
        return;
    }
    if (item == kUnlearnItem) {
        assignCc(id, kUnassigned);
        return;
    }
    if (item >= kUnassignedItem && item < kFirstCcItem + kNumControllers) {
        assignCc(id, item - kFirstCcItem);
        return;
    }
    auto* entry = find(id);
    if (entry == nullptr || item <= 0) return;

    if (item == kLockItem) {
        entry->isLocked.store(!entry->isLocked.load());
        processor_.updateHostDisplay(juce::AudioProcessor::ChangeDetails{}.withNonParameterStateChanged(true));
        return;
    }

    auto& parameter = *entry->parameter;
    const auto steps = valueSteps(parameter, entry->lastValueStep);
    const int valueIndex = item - kFirstValueItem;
    if (item != kResetItem && (valueIndex < 0 || valueIndex >= static_cast<int>(steps.size()))) return;
    const float targetNorm = item == kResetItem ? parameter.getDefaultValue() : steps[static_cast<size_t>(valueIndex)];
    entry->effective.store(parameter.convertFrom0to1(targetNorm));
    entry->isOverridden.store(false);
    editParameter(parameter, targetNorm);
}

void ParameterRouting::showMenu(const juce::String& id, juce::Component& target) {
    const juce::Component::SafePointer<juce::Component> safe(&target);
    menu(id).showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&target).withMousePosition(), [this, safe, id](int item) {
        if (safe != nullptr) choose(id, item, safe.getComponent());
    });
}

void ParameterRouting::showList(juce::Component& target) {
    juce::PopupMenu buttons;
    std::ranges::for_each(std::views::iota(size_t{ 0 }, actions_.size()),
                          [&](size_t index) { buttons.addItem(kFirstActionItem + static_cast<int>(index), actions_[index]->title); });
    juce::PopupMenu list;
    std::ranges::for_each(std::views::iota(size_t{ 0 }, entries_.size()),
                          [&](size_t index) { list.addItem(1 + static_cast<int>(index), entries_[index]->parameter->getName(128)); });
    list.addSubMenu("Buttons", buttons);

    const juce::Component::SafePointer<juce::Component> safe(&target);
    list.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&target).withMousePosition(), [this, safe](int item) {
        if (safe == nullptr || item <= 0) return;
        if (item >= kFirstActionItem) {
            showMenu(actions_[static_cast<size_t>(item - kFirstActionItem)]->id, *safe);
            return;
        }
        showMenu(entries_[static_cast<size_t>(item - 1)]->parameter->paramID, *safe);
    });
}

void ParameterRouting::writeState(juce::ValueTree& state, bool includeMidi) const {
    state.removeChild(state.getChildWithName(kStateTree), nullptr);
    state.removeChild(state.getChildWithName(kActionTree), nullptr);
    juce::ValueTree parameters(kStateTree);
    std::ranges::for_each(entries_, [&](const auto& entry) {
        const int cc = entry->cc.load();
        const bool hasCc = includeMidi && cc >= 0;
        if (!entry->isLocked.load() && !hasCc) return;
        juce::ValueTree parameter("Parameter", { { "id", entry->parameter->paramID }, { "locked", entry->isLocked.load() } });
        if (hasCc) parameter.setProperty("cc", cc, nullptr);
        parameters.appendChild(parameter, nullptr);
    });
    state.appendChild(parameters, nullptr);
    if (!includeMidi) return;

    juce::ValueTree buttons(kActionTree);
    std::ranges::for_each(actions_, [&](const auto& action) {
        if (action->cc.load() >= 0) buttons.appendChild(juce::ValueTree("Action", { { "id", action->id }, { "cc", action->cc.load() } }), nullptr);
    });
    state.appendChild(buttons, nullptr);
}

void ParameterRouting::restoreState(const juce::ValueTree& state, bool includeMidi) {
    const auto parameters = state.getChildWithName(kStateTree);
    std::ranges::for_each(entries_, [&](const auto& entry) {
        const auto saved = parameters.getChildWithProperty("id", entry->parameter->paramID);
        entry->isLocked.store(saved.getProperty("locked", false));
        if (includeMidi) entry->cc.store(std::clamp(static_cast<int>(saved.getProperty("cc", kUnassigned)), kUnassigned, kNumControllers - 1));
    });
    clearPerformance();
    if (!includeMidi) return;

    const auto buttons = state.getChildWithName(kActionTree);
    std::ranges::for_each(actions_, [&](const auto& action) {
        const auto saved = buttons.getChildWithProperty("id", action->id);
        action->cc.store(std::clamp(static_cast<int>(saved.getProperty("cc", kUnassigned)), kUnassigned, kNumControllers - 1));
        action->isPressed.store(false);
    });
}
