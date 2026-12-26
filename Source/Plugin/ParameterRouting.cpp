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
    std::ranges::for_each(entries_, [this](const auto& entry) { entry->parameter->removeListener(this); });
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
    juce::PopupMenu controllers;
    controllers.addItem(kUnassignedItem, "Unassigned", true, assigned == kUnassigned);
    std::ranges::for_each(std::views::iota(0, kNumControllers), [&controllers, assigned](int cc) {
        controllers.addItem(kFirstCcItem + cc, "CC " + juce::String(cc), true, assigned == cc);
    });
    const auto* entry = find(id);
    if (entry == nullptr) return controllers;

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
    menu.addSubMenu("MIDI CC", controllers);
    menu.addSubMenu("Value", values);
    menu.addItem(kResetItem, "Reset to default");
    return menu;
}

void ParameterRouting::choose(const juce::String& id, int item) {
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
        if (safe != nullptr) choose(id, item);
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
