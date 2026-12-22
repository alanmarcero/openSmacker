#include "SmackEngine.h"

#include <memory>
#include <random>

namespace opensmacker::core {
namespace {

constexpr double kGlideMs = 5.0;
constexpr double kButterworthQ = 0.7071;
constexpr float kOpenHz = 20000.0f;
constexpr float kDarkHz = 40.0f;
constexpr float kVelocityCurve = 1.45f;
// A host position further off than this is a jump, not rounding.
constexpr double kJumpBeats = 0.02;
constexpr double kStepTolerance = 1.0e-6;
constexpr float kTailFloor = 1.0e-5f;
constexpr float kNoCeiling = 1.0e6f;
// A rendered hit ends here, at -80 dB.
constexpr float kInaudible = 1.0e-4f;

template <class... Handlers>
struct Overloaded : Handlers... {
    using Handlers::operator()...;
};

} // namespace

double trackedFrequencyHz(int note, const EngineSettings& settings) noexcept {
    const double semitones = settings.rootNote - 69 + (note - settings.rootNote) * static_cast<double>(settings.keyTracking)
        + 0.01 * static_cast<double>(settings.masterTuneCents);
    return 440.0 * std::exp2(semitones / 12.0);
}

void LayerBus::prepare(double sampleRate) noexcept {
    sampleRate_ = sampleRate;
    level_ = dsp::Glide(sampleRate, kGlideMs);
    reset();
}

void LayerBus::reset() noexcept {
    highPass_ = {};
    lowPass_ = {};
    isPrimed_ = false;
}

void LayerBus::process(std::span<float> left, std::span<float> right, const LayerSettings& settings) noexcept {
    if (!isPrimed_) {
        level_.snap(settings.level);
        highPassHz_ = settings.highPassHz;
        lowPassHz_ = settings.lowPassHz;
        isPrimed_ = true;
    }
    const float glide = dsp::onePole(kGlideMs, sampleRate_, left.size());
    highPassHz_ += glide * (settings.highPassHz - highPassHz_);
    lowPassHz_ += glide * (settings.lowPassHz - lowPassHz_);
    const std::array<std::span<float>, 2> sides{ left, right };
    const auto filter = [&](std::array<dsp::Svf, 2>& filters, bool isOn, dsp::FilterShape shape, float hz) {
        const auto coefficients = dsp::svfCoeffs(shape, static_cast<double>(hz), kButterworthQ, sampleRate_);
        std::ranges::for_each(std::views::iota(size_t{ 0 }, filters.size()), [&](size_t side) {
            if (!isOn) return filters[side].reset();
            filters[side].c = coefficients;
            std::ranges::transform(sides[side], sides[side].begin(), [&](float sample) { return filters[side].process(sample); });
        });
    };
    filter(highPass_, highPassHz_ > kHighPassOffHz, dsp::FilterShape::highPass, highPassHz_);
    filter(lowPass_, lowPassHz_ < kLowPassOffHz, dsp::FilterShape::lowPass, lowPassHz_);
    std::ranges::for_each(std::views::iota(size_t{ 0 }, left.size()), [&](size_t index) {
        const float level = level_.next(settings.level);
        left[index] *= level;
        right[index] *= level;
    });
}

void SmackEngine::prepare(double sampleRate) {
    sampleRate_ = std::clamp(dsp::finiteOr(sampleRate, 48000.0), 8000.0, 384000.0);
    pool_.prepare(sampleRate_);
    std::ranges::for_each(buses_, [this](LayerBus& bus) { bus.prepare(sampleRate_); });
    rack_.prepare(sampleRate_);
    limiter_.prepare(sampleRate_);
    panic();
    beat_ = 0.0;
    lastRollPpq_ = std::numeric_limits<double>::lowest();
    hitCount_ = 0;
    controllers_ = {};
    isPlaying_ = false;
}

void SmackEngine::panic() noexcept {
    pool_.silence();
    resetEffects();
}

void SmackEngine::resetEffects() noexcept {
    std::ranges::for_each(buses_, [](LayerBus& bus) { bus.reset(); });
    std::ranges::for_each(layerDelays_, [](auto& delay) { delay.fill(0.0f); });
    rack_.reset();
    limiter_.reset();
    effectTailSamples_ = 0;
}

double SmackEngine::remainingTailSeconds() const noexcept {
    return pool_.remainingSeconds(live_.voice) + static_cast<double>(effectTailSamples_) / sampleRate_;
}

void SmackEngine::process(const EngineSettings& settings, const Transport& transport, std::span<const InputEvent> events,
                          const OutputBuffers& output, const ControllerHook& hook) noexcept {
    live_ = settings;
    beatsPerBar_ = transport.beatsPerBar;

    // Swells and the roll aim at song positions, so both start again when the position jumps.
    const bool hasHostBeat = transport.ppq.has_value() && std::isfinite(*transport.ppq);
    const bool hasToggled = transport.isPlaying != isPlaying_;
    const bool hasJumped = hasHostBeat && std::abs(*transport.ppq - beat_) > kJumpBeats;
    if (hasToggled || hasJumped) {
        pool_.cancelSwells();
        lastRollPpq_ = std::numeric_limits<double>::lowest();
    }
    if (hasToggled) beat_ = 0.0;
    if (hasHostBeat) beat_ = *transport.ppq;
    isPlaying_ = transport.isPlaying;

    const double bpm = std::clamp(dsp::finiteOr(transport.bpm, 120.0), TempoEcho::kSlowestBpm, 400.0);
    if (isPlaying_ && std::abs(bpm - bpm_) > 0.0) pool_.retimeSwells(beat_, bpm);
    bpm_ = bpm;

    position_ = 0;
    const auto numSamples = static_cast<int>(output.left.size());
    std::ranges::for_each(events, [&](const InputEvent& event) {
        const int sample = std::visit([](const auto& input) { return input.sample; }, event);
        renderUntil(std::min(sample, numSamples), output);
        handle(event, hook);
    });
    renderUntil(numSamples, output);
}

void SmackEngine::handle(const InputEvent& event, const ControllerHook& hook) noexcept {
    const auto strike = [this](const NoteOn& note) {
        const float velocity = std::clamp(dsp::finiteOr(note.velocity), 0.0f, 1.0f);
        if (velocity <= 0.0f) return;
        ++hitCount_;
        const int key = note.isAudition ? live_.rootNote : note.note;
        const bool isFrozen = live_.frozen != nullptr;
        Strike hit{ .note = key,
                    .channel = note.channel,
                    .noteHz = trackedFrequencyHz(key, live_),
                    .velocity = velocity,
                    .seed = hitCount_ * 0x9E3779B1u,
                    .isHeld = live_.holdNotes && !note.isAudition && !isFrozen,
                    .isFrozen = isFrozen,
                    .isSolo = live_.monoMode };
        const float loudness = std::pow(velocity, kVelocityCurve);
        std::ranges::transform(live_.layers, hit.gain.begin(),
                               [loudness](const LayerSettings& layer) { return std::lerp(1.0f, loudness, layer.velocityDepth); });

        const bool isCued = live_.effects.reverseEnabled || (controllers_.isReverseCued && !live_.assignedControllers[20]);
        const auto mode = isCued ? ReverseSyncMode::beatEnd : live_.effects.reverseMode;
        // A stopped host has no beat to aim at, so a swell then lasts one whole step.
        const double ppq = isPlaying_ ? beat_ : 0.0;
        if (shouldReverse(mode, ppq, beatsPerBar_)) {
            hit.swellLevel = std::min(1.0f, live_.effects.reverseMix);
            hit.swellTargetPpq = reverseTargetPpq(mode, ppq, beatsPerBar_);
            hit.swellSamples = samplesUntilPpq(ppq, hit.swellTargetPpq, bpm_, sampleRate_);
        }
        pool_.strike(live_.voice, live_.flam, hit);
        rack_.openGate(pool_.samplesUntilLanding());
    };

    const auto control = [&](const ControlChange& change) {
        const int midi = std::clamp(change.value, 0, 127);
        if (hook.apply != nullptr) hook.apply(hook.context, change.controller, midi, live_);
        const float value = static_cast<float>(midi) / 127.0f;
        const bool isOn = midi >= 64;
        switch (change.controller) {
            case 7: controllers_.volume = value; return;
            case 11: controllers_.expression = value; return;
            case 20: controllers_.isReverseCued = isOn; return;
            // A pedal that is assigned while it is down can still lift.
            case 64: pool_.setPedal(isOn && !live_.assignedControllers[64]); return;
            case 74: controllers_.brightness = value; return;
            case 120: panic(); return;
            case 121:
                controllers_ = {};
                pool_.setPedal(false);
                return;
            case 123: pool_.releaseAll(); return;
            default: return;
        }
    };

    std::visit(Overloaded{ strike, control,
                           [this](const NoteOff& note) { pool_.releaseKey(note.note, note.channel); },
                           [this](const Pressure& pressure) {
                               pool_.press(pressure.note, pressure.channel, std::clamp(dsp::finiteOr(pressure.amount), 0.0f, 1.0f));
                           },
                           [this](const PitchBend& bend) { controllers_.bendSemitones = std::clamp(dsp::finiteOr(bend.semitones), -48.0f, 48.0f); } },
               event);
}

void SmackEngine::renderUntil(int end, const OutputBuffers& output) noexcept {
    const double beatsPerSample = bpm_ / (60.0 * sampleRate_);
    while (position_ < end) {
        int count = std::min(kChunk, end - position_);

        // Render up to the next roll step, or play the step that is due.
        if (isPlaying_ && live_.roll.isEnabled) {
            const double steps = beat_ / live_.roll.stepBeats;
            const double first = std::ceil(steps - kStepTolerance);
            const bool isPlayed = first * live_.roll.stepBeats <= lastRollPpq_ + kStepTolerance;
            const double step = isPlayed ? first + 1.0 : first;
            const double stepPpq = step * live_.roll.stepBeats;
            const double gap = std::ceil((stepPpq - beat_) / beatsPerSample - 0.001);
            if (gap <= 0.0) {
                lastRollPpq_ = stepPpq;
                const auto index = static_cast<int64_t>(step);
                const bool isAccent = index % std::max(1, live_.roll.accentEvery) == 0;
                const float velocity = isAccent ? live_.roll.accentVelocity : live_.roll.velocity;
                // The step number is the seed, so a bounce repeats the roll that the user heard.
                std::mt19937_64 random(static_cast<uint64_t>(index));
                const double chance = static_cast<double>(random() >> 11) * 0x1.0p-53;
                if (chance < static_cast<double>(live_.roll.probability)) handle(NoteOn{ .velocity = velocity, .isAudition = true }, {});
                continue;
            }
            count = static_cast<int>(std::min(static_cast<double>(count), gap));
        }

        renderChunk(count, output);
        position_ += count;
        if (isPlaying_) beat_ += count * beatsPerSample;
    }
}

void SmackEngine::renderChunk(int count, const OutputBuffers& output) noexcept {
    const auto start = static_cast<size_t>(position_);
    const auto size = static_cast<size_t>(count);
    const auto left = output.left.subspan(start, size);
    const auto right = output.right.subspan(start, size);

    // After silence the next hit starts from clean effects and does not glide to new settings.
    const bool wasIdle = std::exchange(isIdle_, !pool_.isActive() && effectTailSamples_ <= 0);
    if (isIdle_) {
        if (!wasIdle) resetEffects();
        std::ranges::fill(left, 0.0f);
        std::ranges::fill(right, 0.0f);
        std::ranges::for_each(output.layers, [&](float* layer) {
            if (layer != nullptr) std::fill_n(layer + start, size, 0.0f);
        });
        return;
    }

    StemPointers stems{};
    std::ranges::transform(stems_, stems.begin(), [](auto& stem) {
        stem.fill(0.0f);
        return stem.data();
    });
    std::array<float, kNumLayers> pressureDepth{};
    std::ranges::transform(live_.layers, pressureDepth.begin(), &LayerSettings::pressureDepth);
    const double bendRatio = std::exp2(static_cast<double>(controllers_.bendSemitones) / 12.0);
    pool_.render(live_.voice, { .bendRatio = bendRatio, .gain = {}, .frozen = live_.frozen }, pressureDepth, stems, count);
    std::ranges::for_each(std::views::iota(size_t{ 0 }, kNumLayers), [&](size_t layer) {
        buses_[layer].process({ stems[layer * 2], size }, { stems[layer * 2 + 1], size }, live_.layers[layer]);
    });

    // An assigned controller has no fixed role.
    const auto& assigned = live_.assignedControllers;
    const float volume = assigned[7] ? 1.0f : controllers_.volume;
    const float expression = assigned[11] ? 1.0f : controllers_.expression;
    const float brightness = live_.midiBrightness * (assigned[74] ? 1.0f : controllers_.brightness);
    rack_.process(stems, left, right, live_.effects,
                  { .bpm = bpm_,
                    .gain = live_.effects.outputGain * volume * expression * live_.midiVolume * live_.midiExpression,
                    .brightnessHz = std::lerp(kDarkHz, kOpenHz, brightness) });

    const auto isAudible = [](float sample) { return std::abs(sample) > kTailFloor; };
    const double echoSeconds = live_.effects.echoMix > kSilentLevel ? TempoEcho::kBeats * 60.0 / bpm_ : 0.0;
    const double reverbSeconds = live_.effects.reverb.mix > kSilentLevel ? 0.1 : 0.0;
    effectTailSamples_ = std::max(int64_t{ 0 }, effectTailSamples_ - count);
    if (std::ranges::any_of(left, isAudible) || std::ranges::any_of(right, isAudible))
        effectTailSamples_ = kLatencySamples + static_cast<int64_t>((echoSeconds + reverbSeconds) * sampleRate_);

    // The limiter looks ahead, so the layer outputs wait for it.
    const float ceiling = live_.effects.limiterEnabled ? live_.effects.ceiling : kNoCeiling;
    limiter_.process(left, right, ceiling, !live_.zeroLatency);
    std::ranges::for_each(std::views::iota(size_t{ 0 }, kNumStems), [&](size_t stem) {
        float* const target = output.layers[stem];
        if (target == nullptr) return;
        std::ranges::for_each(std::views::iota(size_t{ 0 }, size), [&](size_t index) {
            const float current = stems[stem][index];
            const float delayed = std::exchange(layerDelays_[stem][(delayIndex_ + index) % kLatencySamples], current);
            target[start + index] = live_.zeroLatency ? current : delayed;
        });
    });
    delayIndex_ = (delayIndex_ + size) % kLatencySamples;
}

std::array<std::vector<float>, 2> renderHit(EngineSettings settings, const Transport& transport, const NoteOn& strike, double sampleRate) {
    settings.roll.isEnabled = false;
    const double heldSeconds = 0.001 * static_cast<double>(settings.voice.ampAttackMs + settings.voice.ampDecayMs);
    const std::array<InputEvent, 2> events{
        strike, NoteOff{ .sample = strike.sample + static_cast<int>(heldSeconds * sampleRate), .note = strike.note, .channel = strike.channel }
    };
    const std::vector<float> longest(static_cast<size_t>(kLongestHitSeconds * sampleRate));
    std::array<std::vector<float>, 2> sides{ longest, longest };
    const auto engine = std::make_unique<SmackEngine>();
    engine->prepare(sampleRate);
    engine->process(settings, transport, events, { .left = sides[0], .right = sides[1] });

    const auto lastSound = [&sides](size_t side) {
        const auto end = std::ranges::find_if(sides[side] | std::views::reverse, [](float sample) { return std::abs(sample) > kInaudible; });
        return end.base() - sides[side].begin();
    };
    const auto length = std::max(lastSound(0), lastSound(1));
    const auto delay = std::min<std::ptrdiff_t>(length, settings.zeroLatency ? 0 : SmackEngine::kLatencySamples);
    std::ranges::for_each(sides, [length, delay](std::vector<float>& side) { side = { side.begin() + delay, side.begin() + length }; });
    return sides;
}

} // namespace opensmacker::core
