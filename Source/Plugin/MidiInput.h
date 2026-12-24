#pragma once

#include "ParameterRouting.h"
#include "SmackEngine.h"
#include "suite/ExtendedSettings.h"

#include <atomic>
#include <juce_audio_basics/juce_audio_basics.h>
#include <optional>
#include <span>
#include <vector>

// Turns host MIDI into engine events.
class MidiInput {
public:
    static constexpr size_t kMaxEvents = 8192;

    MidiInput();

    // Both take effect at the start of the next block.
    void audition() noexcept { isAuditionDue_.store(true); }
    void panic() noexcept { isPanicDue_.store(true); }

    // The events stay valid until the next call.
    [[nodiscard]] std::span<const opensmacker::core::InputEvent> translate(const juce::MidiBuffer& midi, const suite::RtSettings& settings,
                                                                           ParameterRouting& routing) noexcept;

    // The factory program of a Program Change since the last call.
    [[nodiscard]] std::optional<int> takeProgram() noexcept;
    // Empty after an audition, which plays the root note.
    [[nodiscard]] std::optional<int> lastNote() const noexcept;
    [[nodiscard]] float lastVelocity() const noexcept { return lastVelocity_.load(); }

private:
    static constexpr int kNone = -1;

    const int numPrograms_;
    // Never grows past its first allocation.
    std::vector<opensmacker::core::InputEvent> events_;
    std::atomic<bool> isAuditionDue_{ false };
    std::atomic<bool> isPanicDue_{ false };
    std::atomic<int> program_{ kNone };
    std::atomic<int> lastNote_{ kNone };
    std::atomic<float> lastVelocity_{ 1.0f };
    int bankMsb_ = 0;
    int bankLsb_ = 0;
};
