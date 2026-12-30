#pragma once

#include "suite/LockFreeQueue.h"

#include <atomic>
#include <bitset>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

// One whole edit, which the host and undo take as one step.
void editParameter(juce::AudioProcessorParameter& parameter, float normalised);

// Locks, and MIDI controllers for parameters and buttons.
// A controller does not write host automation, so every parameter has a host value and an effective value.
class ParameterRouting final : private juce::AudioProcessorParameter::Listener {
public:
    static constexpr int kUnassigned = -1;
    static constexpr const char* kStateTree = "ParameterRouting";

    explicit ParameterRouting(juce::AudioProcessorValueTreeState& state);
    ~ParameterRouting() override;

    [[nodiscard]] std::atomic<float>* effectiveRaw(const juce::String& id) const;
    [[nodiscard]] float displayValue(const juce::String& id) const;
    [[nodiscard]] bool isOverridden(const juce::String& id) const;

    void setLocked(const juce::String& id, bool locked);
    [[nodiscard]] bool isLocked(const juce::String& id) const;

    // For a parameter or a button.
    void assignCc(const juce::String& id, int cc);
    [[nodiscard]] int assignment(const juce::String& id) const;
    [[nodiscard]] std::bitset<128> assignedControllers() const noexcept;
    void startLearn(const juce::String& id, juce::Component* anchor = nullptr);
    void cancelLearn();
    [[nodiscard]] bool isLearning() const noexcept;
    [[nodiscard]] bool isLearning(const juce::String& id) const noexcept;
    [[nodiscard]] juce::String learningDisplayName() const;
    bool flushHostNotification();
    bool applyCc(int controller, int value) noexcept;
    void clearPerformance() noexcept;

    [[nodiscard]] bool hasAction(const juce::String& id) const;
    // Queues button presses. Returns true for Audition, which has to start at its sample.
    bool captureActionCc(int controller, int value) noexcept;
    bool popAction(juce::String& id);

    // Empty for an ID that is neither a parameter nor a button.
    [[nodiscard]] juce::PopupMenu menu(const juce::String& id) const;
    // Item 0 is a menu that closed without a pick.
    void choose(const juce::String& id, int item, juce::Component* anchor = nullptr);
    void showMenu(const juce::String& id, juce::Component& target);
    // A list of every parameter and button, which opens their menus.
    void showList(juce::Component& target);

    void writeState(juce::ValueTree& state, bool includeMidi) const;
    void restoreState(const juce::ValueTree& state, bool includeMidi);

private:
    struct Entry {
        juce::RangedAudioParameter* parameter = nullptr;
        std::atomic<float>* host = nullptr;
        // The Value menu runs from step 0 to this one.
        int lastValueStep = 0;
        std::atomic<float> effective{ 0.0f };
        std::atomic<int> cc{ kUnassigned };
        std::atomic<bool> isLocked{ false };
        std::atomic<bool> isOverridden{ false };
    };
    struct Action {
        juce::String id;
        juce::String title;
        std::atomic<int> cc{ kUnassigned };
        std::atomic<bool> isPressed{ false };
    };

    [[nodiscard]] Entry* find(const juce::String& id) const;
    [[nodiscard]] Action* findAction(const juce::String& id) const;
    [[nodiscard]] std::atomic<int>* findCc(const juce::String& id) const;
    void parameterValueChanged(int index, float normalised) override;
    void parameterGestureChanged(int, bool) override {}
    class LearnBanner;
    void ensureLearnBanner(juce::Component* anchor);
    bool consumeLearned(juce::String& outName, int& outCc);

    juce::AudioProcessor& processor_;
    std::vector<std::unique_ptr<Entry>> entries_;
    std::vector<std::unique_ptr<Action>> actions_;
    // Indices into actions_.
    suite::SpscRing<size_t, 256> pressed_;
    std::atomic<int> learnParamIndex_{ -1 };
    std::atomic<int> learnActionIndex_{ -1 };
    std::atomic<int> lastLearnedParamIndex_{ -1 };
    std::atomic<int> lastLearnedActionIndex_{ -1 };
    std::atomic<int> lastLearnedCc_{ -1 };
    std::atomic<bool> learnHostDirty_{ false };
    std::unique_ptr<LearnBanner> learnBanner_;
};
