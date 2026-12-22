#include "HitPool.h"

#include "Effects.h"

#include <tuple>

namespace opensmacker::core {
namespace {

constexpr double kPressureGlideMs = 5.0;

} // namespace

void HitPool::prepare(double sampleRate) {
    sampleRate_ = sampleRate;
    std::ranges::for_each(slots_, [sampleRate](Slot& slot) { slot.voice.prepare(sampleRate); });
    silence();
}

void HitPool::silence() noexcept {
    std::ranges::for_each(slots_, [](Slot& slot) { slot.voice.reset(); });
    isPedalDown_ = false;
}

void HitPool::strike(const VoiceSettings& settings, const FlamSettings& flam, const Strike& strike) noexcept {
    const auto replace = [](Slot& slot) {
        slot.voice.choke();
        slot.isHeld = false;
    };
    // A one-shot replaces the last one. A running swell plays on to its beat unless a new swell takes over.
    std::ranges::for_each(slots_, [&](Slot& slot) {
        const bool isSameKey = slot.note == strike.note && slot.channel == strike.channel;
        const bool isLastShot = !slot.isHeld && (strike.swellLevel > 0.0f || !slot.voice.isReversing());
        const bool isReplaced = strike.isHeld ? isSameKey : isLastShot;
        if (strike.isSolo || isReplaced) replace(slot);
    });
    auto held = slots_ | std::views::filter([](const Slot& slot) { return slot.isHeld && slot.voice.isActive(); });
    if (strike.isHeld && std::ranges::distance(held) >= static_cast<std::ptrdiff_t>(kPolyphony))
        replace(*std::ranges::min_element(held, {}, &Slot::order));

    const auto start = [&](Hit hit, float level) {
        std::ranges::transform(strike.gain, hit.gain.begin(), [level](float gain) { return gain * level; });
        auto& slot = *std::ranges::min_element(slots_, {}, [](const Slot& candidate) {
            return std::tuple(candidate.voice.isActive(), candidate.isHeld, candidate.order);
        });
        slot.note = strike.note;
        slot.channel = strike.channel;
        slot.order = ++order_;
        slot.swellTargetPpq = strike.swellTargetPpq;
        slot.pressure = 0.0f;
        slot.pressureTarget = 0.0f;
        slot.isHeld = hit.held;
        slot.isPedalled = false;
        slot.voice.start(settings, hit);
    };

    const Hit plain{ .noteHz = strike.noteHz, .velocity = strike.velocity, .seed = strike.seed, .frozen = strike.isFrozen };
    if (strike.swellLevel > kSilentLevel) {
        Hit swell = plain;
        swell.reverseSamples = std::max(1, strike.swellSamples);
        start(swell, strike.swellLevel);
    }
    const float forwardLevel = 1.0f - strike.swellLevel;
    if (forwardLevel <= kSilentLevel) return;

    const int strokes = std::clamp(flam.strokes, 1, kMaxStrokes);
    const float spreadSamples = flam.spreadMs * 0.001f * static_cast<float>(sampleRate_);
    dsp::Noise timing(strike.seed);
    std::ranges::for_each(std::views::iota(0, strokes - 1), [&](int index) {
        const float rise = static_cast<float>(index + 1) / static_cast<float>(strokes);
        const float side = index % 2 == 0 ? -1.0f : 1.0f;
        const float drift = 0.22f * flam.jitter * timing.next();
        // The first stroke lands exactly on the note.
        const float steps = index > 0 ? static_cast<float>(index) + drift : 0.0f;
        Hit grace = plain;
        grace.delaySamples = static_cast<int>(std::lround(steps * spreadSamples));
        grace.graceMs = std::max(0.1f, flam.decayMs);
        grace.pan = side * flam.width * rise;
        grace.seed = strike.seed + static_cast<uint32_t>(index) + 1u;
        start(grace, forwardLevel * flam.level * (0.25f + 0.75f * rise));
    });
    Hit main = plain;
    main.delaySamples = static_cast<int>(std::lround(static_cast<float>(strokes - 1) * spreadSamples));
    main.held = strike.isHeld;
    start(main, forwardLevel);
}

void HitPool::releaseKey(int note, int channel) noexcept {
    std::ranges::for_each(slots_, [&](Slot& slot) {
        if (!slot.isHeld || slot.note != note || slot.channel != channel) return;
        slot.isPedalled = isPedalDown_;
        if (!isPedalDown_) slot.voice.release();
    });
}

void HitPool::setPedal(bool isDown) noexcept {
    isPedalDown_ = isDown;
    if (isDown) return;
    std::ranges::for_each(slots_, [](Slot& slot) {
        if (slot.isPedalled) slot.voice.release();
    });
}

void HitPool::releaseAll() noexcept {
    std::ranges::for_each(slots_, [](Slot& slot) {
        if (slot.isHeld) slot.voice.release();
        if (!slot.isHeld) slot.voice.choke();
    });
    isPedalDown_ = false;
}

void HitPool::press(std::optional<int> note, int channel, float amount) noexcept {
    std::ranges::for_each(slots_, [&](Slot& slot) {
        if (slot.channel == channel && slot.note == note.value_or(slot.note)) slot.pressureTarget = amount;
    });
}

void HitPool::cancelSwells() noexcept {
    std::ranges::for_each(slots_, [](Slot& slot) {
        if (slot.voice.isReversing()) slot.voice.choke();
    });
}

void HitPool::retimeSwells(double ppq, double bpm) noexcept {
    std::ranges::for_each(slots_, [&](Slot& slot) { slot.voice.retimeReverse(samplesUntilPpq(ppq, slot.swellTargetPpq, bpm, sampleRate_)); });
}

void HitPool::render(const VoiceSettings& settings, const Performance& performance, const std::array<float, kNumLayers>& pressureDepth,
                     const StemPointers& stems, int count) noexcept {
    const float glide = dsp::onePole(kPressureGlideMs, sampleRate_, static_cast<size_t>(count));
    std::ranges::for_each(slots_, [&](Slot& slot) {
        if (!slot.voice.isActive()) return;
        slot.pressure += glide * (slot.pressureTarget - slot.pressure);
        Performance pressed = performance;
        std::ranges::transform(pressureDepth, pressed.gain.begin(), [&slot](float depth) { return 1.0f + depth * slot.pressure; });
        slot.voice.render(settings, pressed, stems, count);
    });
}

bool HitPool::isActive() const noexcept {
    return std::ranges::any_of(slots_, [](const Slot& slot) { return slot.voice.isActive(); });
}

bool HitPool::isReversing() const noexcept {
    return std::ranges::any_of(slots_, [](const Slot& slot) { return slot.voice.isReversing(); });
}

int HitPool::samplesUntilLanding() const noexcept {
    return std::ranges::max(slots_ | std::views::transform([](const Slot& slot) { return slot.voice.samplesUntilStrike(); }));
}

double HitPool::remainingSeconds(const VoiceSettings& settings) const noexcept {
    return std::ranges::max(slots_ | std::views::transform([&](const Slot& slot) { return slot.voice.remainingSeconds(settings); }));
}

} // namespace opensmacker::core
