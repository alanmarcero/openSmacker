#include "SmackVoice.h"

#include <limits>

namespace opensmacker::core {
namespace {

constexpr float kSnapShape = 0.6f;
constexpr float kMaxDiveOctaves = 11.0f;
constexpr float kSwellFadeInMs = 8.0f;
constexpr float kPunchFadeMs = 4.5f;
constexpr float kPunchGain = 0.55f;
// A grace stroke is 60 dB down after this many time constants.
constexpr float kGraceTimeConstants = 7.0f;
constexpr float kNever = std::numeric_limits<float>::max();
const FrozenHit kNothingFrozen;

} // namespace

void SmackVoice::prepare(double sampleRate) {
    sampleRate_ = sampleRate;
    wires_.prepare(sampleRate);
    reset();
}

void SmackVoice::reset() noexcept { active_ = false; }

void SmackVoice::start(const VoiceSettings& settings, const Hit& hit) noexcept {
    hit_ = hit;
    body_.start(hit.seed);
    wires_.start(hit.seed);
    strike_.start(hit.seed);
    amp_.start();
    age_ = 0;
    fade_ = 1.0f;
    choking_ = false;
    active_ = hit_.frozen || lengthMs(settings) > 0.0f;
}

void SmackVoice::release() noexcept {
    // The main stroke of a flam can still be ahead when the key comes up. It then plays as a one-shot.
    if (hit_.delaySamples > 0) hit_.held = false;
    amp_.release();
}

void SmackVoice::choke() noexcept {
    choking_ = true;
    if (hit_.delaySamples > 0) active_ = false;
}

void SmackVoice::retimeReverse(int samplesUntilStrike) noexcept {
    if (isReversing()) hit_.reverseSamples = std::max(1, samplesUntilStrike);
}

int SmackVoice::samplesUntilStrike() const noexcept {
    if (!active_) return 0;
    return std::max(hit_.delaySamples, hit_.reverseSamples);
}

float SmackVoice::lengthMs(const VoiceSettings& settings) noexcept {
    return std::max(0.0f, settings.preShiftMs)
        + std::max({ settings.bodyDecayMs, settings.wireAttackMs + settings.wireHoldMs + settings.wireDecayMs, settings.strikeMs });
}

double SmackVoice::remainingSeconds(const VoiceSettings& settings) const noexcept {
    if (!active_) return 0.0;
    if (hit_.reverseSamples > 0) return hit_.reverseSamples / sampleRate_;
    if (hit_.held) return 0.001 * static_cast<double>(settings.ampReleaseMs);
    const double left = 0.001 * static_cast<double>(lengthMs(settings)) + (hit_.delaySamples - static_cast<double>(age_)) / sampleRate_;
    return std::max(0.0, left);
}

void SmackVoice::render(const VoiceSettings& settings, const Performance& performance, const StemPointers& stems, int count) noexcept {
    const dsp::FallCurve sweepCurve(settings.sweepShape);
    const dsp::FallCurve snapCurve(kSnapShape);
    const dsp::FallCurve wireCurve(settings.wireShape);
    const BodyVoicing bodyVoicing(settings, hit_.velocity, hit_.held);
    const WireVoicing wireVoicing(settings, sampleRate_);
    const StrikeVoicing strikeVoicing(settings, sampleRate_);
    const double noteHz = hit_.noteHz * performance.bendRatio;
    const double msPerSample = 1000.0 / sampleRate_;
    const float chokeStep = static_cast<float>(msPerSample) / kChokeMs;
    const std::array<float, 2> pan{ 1.0f - std::max(0.0f, hit_.pan), 1.0f + std::min(0.0f, hit_.pan) };
    const float requestedPreShift = std::max(0.0f, settings.preShiftMs);
    const bool hasPreShift = !hit_.frozen && !hit_.held && hit_.reverseSamples <= 0 && requestedPreShift > 0.0f;
    const float preShift = hasPreShift ? requestedPreShift : 0.0f;
    const float graceRate = hit_.graceMs > 0.0f ? 1.0f / hit_.graceMs : 0.0f;
    const float graceSpanMs = preShift + hit_.graceMs * kGraceTimeConstants;
    const float graceEndMs = hit_.graceMs > 0.0f ? graceSpanMs : kNever;
    const FrozenHit& frozen = performance.frozen != nullptr ? *performance.frozen : kNothingFrozen;
    const size_t frozenFrames = frozen.stems.front().size();
    const auto frozenMs = static_cast<float>(static_cast<double>(frozenFrames) * 1000.0 / frozen.sampleRate);
    const float shotMs = lengthMs(settings);
    const float forwardMs = std::min(hit_.frozen ? frozenMs : shotMs, graceEndMs);

    HitClock clock{ sampleRate_, 0.0f, hit_.reverseSamples > 0 ? -1.0 : 1.0 };
    std::ranges::for_each(std::views::iota(0, count), [&](int index) {
        if (!active_) return;
        if (hit_.delaySamples > 0) {
            --hit_.delaySamples;
            return;
        }
        const bool reversing = hit_.reverseSamples > 0;
        const auto age = static_cast<double>(age_);
        const double hitSample = reversing ? hit_.reverseSamples - 1 : age;
        const auto elapsedMs = static_cast<float>(hitSample * msPerSample);
        clock.ms = std::max(0.0f, elapsedMs - preShift);

        std::array<float, kNumStems> frame{};
        if (hit_.frozen) {
            const double position = hitSample * frozen.sampleRate / sampleRate_;
            const auto first = static_cast<size_t>(position);
            const auto blend = static_cast<float>(position - static_cast<double>(first));
            std::ranges::transform(frozen.stems, frame.begin(), [&](const std::vector<float>& stem) {
                if (first + 1 >= frozenFrames) return 0.0f;
                return std::lerp(stem[first], stem[first + 1], blend);
            });
        }
        const bool inPreShift = hasPreShift && elapsedMs < preShift;
        if (!hit_.frozen && inPreShift) {
            const HitClock scoopClock{ sampleRate_, elapsedMs, 1.0 };
            const float rise = std::sin(0.5f * std::numbers::pi_v<float> * (elapsedMs / preShift));
            const float scoopLevel = 0.62f * rise * rise;
            const auto [wireLeft, wireRight] = wires_.next(wireVoicing, 0.0f, noteHz, scoopClock);
            frame = { 0.0f, 0.0f, wireLeft * scoopLevel, wireRight * scoopLevel, 0.0f, 0.0f };
        }
        if (!hit_.frozen && !inPreShift) {
            const float dive = settings.sweepOctaves * sweepCurve.at(clock.ms / std::max(0.1f, settings.sweepMs))
                + settings.snapOctaves * snapCurve.at(clock.ms / std::max(0.1f, settings.snapMs));
            const double headHz = noteHz * std::exp2(static_cast<double>(std::clamp(dive, 0.0f, kMaxDiveOctaves)));
            const float amp = amp_.next(settings, sampleRate_);
            const float wireRise = std::clamp(clock.ms / std::max(0.001f, settings.wireAttackMs), 0.0f, 1.0f);
            const float wireFallMs = clock.ms - settings.wireAttackMs - settings.wireHoldMs;
            const float wireShot = wireRise * wireCurve.at(wireFallMs / std::max(1.0f, settings.wireDecayMs));
            const float wireLevel = hit_.held ? amp : wireShot;
            const float punch = 1.0f + settings.punch * kPunchGain * std::exp(-clock.ms / kPunchFadeMs);

            const float body = body_.next(bodyVoicing, headHz, noteHz, clock) * (hit_.held ? amp : 1.0f);
            const auto [wireLeft, wireRight] = wires_.next(wireVoicing, body_.headMotion(), noteHz, clock);
            const float strike = strike_.next(strikeVoicing, clock);
            frame = { body * punch, body * punch, wireLeft * wireLevel * punch, wireRight * wireLevel * punch, strike * punch, strike * punch };
        }

        const float swellMs = reversing ? static_cast<float>(age * msPerSample) : kSwellFadeInMs;
        const float level = fade_ * std::exp(-clock.ms * graceRate) * std::min(1.0f, swellMs / kSwellFadeInMs);
        std::ranges::for_each(std::views::iota(size_t{ 0 }, kNumStems), [&](size_t stem) {
            const size_t layer = stem / 2;
            stems[stem][index] += frame[stem] * level * pan[stem % 2] * hit_.gain[layer] * performance.gain[layer];
        });

        ++age_;
        if (reversing) --hit_.reverseSamples;
        if (choking_) fade_ -= chokeStep;
        const float playedMs = static_cast<float>(static_cast<double>(age_) * msPerSample);
        const bool swellEnded = reversing && hit_.reverseSamples <= 0;
        const bool shotEnded = !reversing && !hit_.held && playedMs > forwardMs;
        const bool noteEnded = hit_.held && amp_.isFinished() && playedMs > settings.strikeMs;
        active_ = fade_ > 0.0f && !swellEnded && !shotEnded && !noteEnded;
    });
}

FrozenHit renderStems(const VoiceSettings& settings, const Hit& hit, double sampleRate) {
    SmackVoice voice;
    voice.prepare(sampleRate);
    voice.start(settings, hit);
    const double seconds = 0.001 * static_cast<double>(SmackVoice::lengthMs(settings));
    const auto frames = static_cast<size_t>(std::ceil(seconds * sampleRate));
    FrozenHit frozen{ .stems = {}, .sampleRate = sampleRate };
    std::ranges::for_each(frozen.stems, [frames](std::vector<float>& stem) { stem.assign(frames, 0.0f); });
    StemPointers pointers{};
    std::ranges::transform(frozen.stems, pointers.begin(), [](std::vector<float>& stem) { return stem.data(); });
    voice.render(settings, {}, pointers, static_cast<int>(frames));
    return frozen;
}

} // namespace opensmacker::core
