#pragma once

#include "SmackVoice.h"

#include <optional>

namespace opensmacker::core {

struct FlamSettings {
    int strokes = 1;
    float spreadMs = 11.0f;
    float decayMs = 8.0f;
    float jitter = 0.12f;
    float width = 0.4f;
    float level = 0.55f;

    bool operator==(const FlamSettings&) const noexcept = default;
};

// One struck key. A flam or a reverse swell turns it into several voices.
struct Strike {
    int note = 57;
    int channel = 1;
    double noteHz = 220.0;
    float velocity = 1.0f;
    std::array<float, kNumLayers> gain{ 1.0f, 1.0f, 1.0f };
    uint32_t seed = 1u;
    bool isHeld = false;
    bool isFrozen = false;
    // Stops every other note.
    bool isSolo = false;
    // This share of the hit plays backwards and lands on swellTargetPpq.
    float swellLevel = 0.0f;
    int swellSamples = 0;
    double swellTargetPpq = 0.0;
};

// Owns the voices and decides which ones a new strike replaces.
class HitPool {
public:
    static constexpr size_t kPolyphony = 24;
    static constexpr int kMaxStrokes = 5;

    void prepare(double sampleRate);
    void silence() noexcept;
    void strike(const VoiceSettings& settings, const FlamSettings& flam, const Strike& strike) noexcept;
    void releaseKey(int note, int channel) noexcept;
    void setPedal(bool isDown) noexcept;
    void releaseAll() noexcept;
    // Without a note, the pressure is for the whole channel.
    void press(std::optional<int> note, int channel, float amount) noexcept;
    void cancelSwells() noexcept;
    void retimeSwells(double ppq, double bpm) noexcept;
    // Adds to the stems.
    void render(const VoiceSettings& settings, const Performance& performance, const std::array<float, kNumLayers>& pressureDepth,
                const StemPointers& stems, int count) noexcept;

    [[nodiscard]] bool isActive() const noexcept;
    [[nodiscard]] bool isReversing() const noexcept;
    [[nodiscard]] int samplesUntilLanding() const noexcept;
    [[nodiscard]] double remainingSeconds(const VoiceSettings& settings) const noexcept;

private:
    struct Slot {
        SmackVoice voice;
        int note = 0;
        int channel = 0;
        uint64_t order = 0;
        double swellTargetPpq = 0.0;
        float pressure = 0.0f;
        float pressureTarget = 0.0f;
        bool isHeld = false;
        bool isPedalled = false;
    };

    std::array<Slot, kPolyphony * static_cast<size_t>(kMaxStrokes)> slots_{};
    double sampleRate_ = 48000.0;
    uint64_t order_ = 0;
    bool isPedalDown_ = false;
};

} // namespace opensmacker::core
