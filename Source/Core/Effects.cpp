#include "Effects.h"

#include <bit>
#include <numeric>

namespace opensmacker::core {
namespace {

// A hit this early counts as on the beat. A swell to that beat would be too short to hear.
constexpr double kEarlyBeats = 0.04;
constexpr float kFlatDb = 0.002f;

constexpr std::array<double, 8> kLineDelays{ 907.0, 1153.0, 1399.0, 1697.0, 1987.0, 2293.0, 2609.0, 2953.0 };
constexpr std::array<double, 8> kLineSmears{ 23.0, 29.0, 37.0, 43.0, 53.0, 61.0, 71.0, 83.0 };
constexpr std::array<double, 8> kLineLfoHz{ 0.17, 0.23, 0.31, 0.41, 0.53, 0.67, 0.79, 0.97 };
constexpr std::array<std::array<double, 3>, 2> kDiffuserDelays{ { { 149.0, 379.0, 541.0 }, { 113.0, 277.0, 467.0 } } };
constexpr std::array<float, 3> kDiffuserFeedback{ 0.62f, 0.56f, 0.51f };
constexpr double kLfoDepthSeconds = 0.00028;
constexpr double kTapeGain = 1.35;
constexpr double kTapeBias = 0.12;
const double kTapeNorm = std::tanh(kTapeGain + kTapeBias);
const double kTapeOffset = std::tanh(kTapeBias);

struct Shaped {
    double value;
    double antiderivative;
};

// The antiderivative of tanh(u) is log(cosh(u)), here in a form that does not overflow.
[[nodiscard]] Shaped shape(DistortionType type, double x) noexcept {
    switch (type) {
        case DistortionType::tape: {
            const double u = kTapeGain * x + kTapeBias;
            const double area = std::abs(u) + std::log1p(std::exp(-2.0 * std::abs(u))) - std::numbers::ln2;
            return { (std::tanh(u) - kTapeOffset) / kTapeNorm, (area / kTapeGain - x * kTapeOffset) / kTapeNorm };
        }
        case DistortionType::tube: {
            const double gain = x >= 0.0 ? 1.8 : 1.25;
            const double height = x >= 0.0 ? 1.0 : 0.88;
            const double u = gain * x;
            const double area = std::abs(u) + std::log1p(std::exp(-2.0 * std::abs(u))) - std::numbers::ln2;
            return { height * std::tanh(u), height * area / gain };
        }
        case DistortionType::hardClip: {
            constexpr double gain = 1.35;
            const double u = gain * x;
            const double size = std::abs(u);
            const double area = size <= 1.0 ? 0.5 * u * u : size - 0.5;
            return { std::clamp(u, -1.0, 1.0), area / gain };
        }
        case DistortionType::wavefold: {
            constexpr double gain = 0.82;
            const double cycle = 0.25 * (gain * x + 1.0);
            const double position = 4.0 * (cycle - std::floor(cycle));
            const double rising = 0.5 * (position - 1.0) * (position - 1.0);
            const double falling = 1.0 - 0.5 * (position - 3.0) * (position - 3.0);
            return { 1.0 - std::abs(position - 2.0), (position <= 2.0 ? rising : falling) / gain };
        }
    }
    return { x, 0.5 * x * x };
}

// The length of a line is a power of two, so that a mask can wrap the index.
[[nodiscard]] float readDelay(const std::vector<float>& line, size_t writeIndex, double delay) noexcept {
    const auto whole = static_cast<size_t>(delay);
    const auto part = static_cast<float>(delay - static_cast<double>(whole));
    const size_t mask = line.size() - 1;
    const size_t newer = writeIndex - whole;
    return std::lerp(line[newer & mask], line[(newer - 1) & mask], part);
}

} // namespace

bool shouldReverse(ReverseSyncMode mode, double ppq, double beatsPerBar) noexcept {
    if (mode == ReverseSyncMode::off) return false;
    if (mode != ReverseSyncMode::beat4Auto) return true;
    const double bar = std::max(1.0, beatsPerBar);
    const double position = ppq + kEarlyBeats;
    return std::floor(position - std::floor(position / bar) * bar) >= std::ceil(bar) - 1.0;
}

double reverseTargetPpq(ReverseSyncMode mode, double ppq, double beatsPerBar) noexcept {
    // In the order of ReverseSyncMode.
    const std::array<double, 5> gridByMode{ 1.0, 1.0, std::max(1.0, beatsPerBar), 0.5, 0.25 };
    const double grid = gridByMode[static_cast<size_t>(mode)];
    return (std::floor((ppq + kEarlyBeats) / grid) + 1.0) * grid;
}

int samplesUntilPpq(double ppq, double targetPpq, double bpm, double sampleRate) noexcept {
    const double seconds = std::max(0.0, targetPpq - ppq) * 60.0 / bpm;
    return static_cast<int>(std::lround(seconds * sampleRate));
}

DriveVoicing::DriveVoicing(const DriveSettings& settings, double sampleRate) noexcept
    : type(settings.type),
      isOn(settings.drive >= kSilentLevel),
      gain(static_cast<double>(dsp::dbToGain(settings.drive * 30.0f))),
      makeup(1.0 / (1.0 + 0.55 * static_cast<double>(settings.drive))),
      darken(static_cast<double>(std::clamp(-3.0f * settings.tone, 0.0f, 1.0f))),
      brighten(static_cast<double>(1.35f * std::max(0.0f, settings.tone))),
      offsetTracking(dsp::lowPassCoefficient(5.0, sampleRate)) {
    const double toneHz = settings.tone < 0.0f ? 8000.0 + 6200.0 * static_cast<double>(settings.tone) : 7000.0;
    smoothing = static_cast<double>(dsp::lowPassCoefficient(toneHz, 4.0 * sampleRate));
}

float DriveStage::process(float input, const DriveVoicing& voicing, float mix) noexcept {
    if (mix < kSilentLevel || !voicing.isOn) {
        isRunning_ = false;
        return input;
    }
    if (!isRunning_) {
        // Settle the filters on the current level, so that drive that starts during a hit does not click.
        *this = {};
        std::ranges::for_each(std::views::iota(0, 48), [&](int) { (void)down_.down(up_.up(static_cast<double>(input))); });
        lastInput_ = static_cast<double>(input) * voicing.gain;
    }
    if (!isRunning_ || type_ != voicing.type) lastArea_ = shape(voicing.type, lastInput_).antiderivative;
    isRunning_ = true;
    type_ = voicing.type;

    auto samples = up_.up(static_cast<double>(input));
    std::ranges::for_each(samples, [&](double& sample) {
        // Averaging the curve between two samples removes most of the aliasing that remains at 4x.
        const double current = sample * voicing.gain;
        const double step = current - lastInput_;
        const Shaped now = shape(voicing.type, current);
        const double shaped = std::abs(step) < 1.0e-5 ? now.value : (now.antiderivative - lastArea_) / step;
        lastInput_ = current;
        lastArea_ = now.antiderivative;

        toneState_ += voicing.smoothing * (shaped - toneState_);
        const double toned = std::lerp(shaped, toneState_, voicing.darken) + (shaped - toneState_) * voicing.brighten;
        sample = std::lerp(sample, toned * voicing.makeup, static_cast<double>(mix));
    });
    // Tape and tube are not symmetric, so they push the signal off centre.
    const float output = down_.down(samples);
    offset_ += voicing.offsetTracking * (output - offset_);
    return output - offset_;
}

void StereoWidth::prepare(double sampleRate) noexcept {
    coefficient_ = dsp::lowPassCoefficient(250.0, sampleRate);
    reset();
}

void StereoWidth::process(float& left, float& right, float width) noexcept {
    const float mid = 0.5f * (left + right);
    const float side = 0.5f * (left - right);
    lowSide_ += coefficient_ * (side - lowSide_);
    const float widened = lowSide_ * std::min(1.0f, width) + (side - lowSide_) * width;
    left = mid + widened;
    right = mid - widened;
}

void StereoCompressor::prepare(double sampleRate) noexcept {
    sampleRate_ = sampleRate;
    reset();
}

void StereoCompressor::reset() noexcept { envelopeDb_ = -120.0f; }

void StereoCompressor::process(float& left, float& right, const CompressorSettings& settings) noexcept {
    if (settings.mix < kSilentLevel) return;
    const float detectorDb = 20.0f * std::log10(std::max({ std::abs(left), std::abs(right), 1.0e-6f }));
    const float milliseconds = detectorDb > envelopeDb_ ? settings.attackMs : settings.releaseMs;
    envelopeDb_ += dsp::onePole(static_cast<double>(milliseconds), sampleRate_) * (detectorDb - envelopeDb_);
    const float overDb = std::max(0.0f, envelopeDb_ - settings.thresholdDb);
    const float gainDb = settings.makeupDb - overDb * (1.0f - 1.0f / std::max(1.0f, settings.ratio));
    const float gain = std::lerp(1.0f, dsp::dbToGain(gainDb), settings.mix);
    left *= gain;
    right *= gain;
}

void TempoEcho::prepare(double sampleRate) {
    sampleRate_ = sampleRate;
    const size_t length = std::bit_ceil(static_cast<size_t>(std::ceil(kBeats * 60.0 / kSlowestBpm * sampleRate)) + 2);
    left_.assign(length, 0.0f);
    right_.assign(length, 0.0f);
    reset();
}

void TempoEcho::reset() noexcept {
    std::ranges::fill(left_, 0.0f);
    std::ranges::fill(right_, 0.0f);
    writeIndex_ = 0;
    delay_ = 0.0;
}

void TempoEcho::process(float& left, float& right, double bpm, float mix) noexcept {
    const double target = kBeats * 60.0 / bpm * sampleRate_;
    delay_ = delay_ <= 0.0 ? target : delay_ + 0.0005 * (target - delay_);
    const float repeatLeft = readDelay(left_, writeIndex_, delay_);
    const float repeatRight = readDelay(right_, writeIndex_, delay_);
    left_[writeIndex_] = left + 0.35f * repeatRight;
    right_[writeIndex_] = right + 0.35f * repeatLeft;
    writeIndex_ = (writeIndex_ + 1) & (left_.size() - 1);
    left += 0.65f * mix * repeatLeft;
    right += 0.65f * mix * repeatRight;
}

float GatedReverb::Diffuser::process(float input) noexcept {
    const float delayed = buffer[index];
    const float stored = input + feedback * delayed;
    buffer[index] = stored;
    index = index + 1 < buffer.size() ? index + 1 : 0;
    return delayed - feedback * stored;
}

void GatedReverb::prepare(double sampleRate) {
    sampleRate_ = sampleRate;
    rumbleCoefficient_ = dsp::lowPassCoefficient(95.0, sampleRate);
    lowCoefficient_ = dsp::lowPassCoefficient(300.0, sampleRate);
    highCoefficient_ = dsp::lowPassCoefficient(3200.0, sampleRate);
    const double ratio = sampleRate / dsp::kReferenceRate;
    std::ranges::for_each(std::views::iota(size_t{ 0 }, kNumLines), [&](size_t index) {
        auto& line = lines_[index];
        line.delay.assign(std::bit_ceil(static_cast<size_t>(std::ceil(kLineDelays[index] * ratio + kLfoDepthSeconds * sampleRate)) + 2), 0.0f);
        line.smear.assign(static_cast<size_t>(std::ceil(kLineSmears[index] * ratio)), 0.0f);
    });
    std::ranges::for_each(std::views::iota(size_t{ 0 }, size_t{ 6 }), [&](size_t index) {
        auto& diffuser = diffusers_[index / 3][index % 3];
        diffuser.buffer.assign(static_cast<size_t>(std::ceil(kDiffuserDelays[index / 3][index % 3] * ratio)), 0.0f);
        diffuser.feedback = kDiffuserFeedback[index % 3];
    });
    designed_.size = -1.0f;
    reset();
}

void GatedReverb::reset() noexcept {
    std::ranges::for_each(std::views::iota(size_t{ 0 }, kNumLines), [&](size_t index) {
        auto& line = lines_[index];
        std::ranges::fill(line.delay, 0.0f);
        std::ranges::fill(line.smear, 0.0f);
        line.lowState = 0.0f;
        line.highState = 0.0f;
        line.lfoPhase = 0.125 * static_cast<double>(index);
    });
    std::ranges::for_each(std::views::iota(size_t{ 0 }, size_t{ 6 }),
                          [&](size_t index) { std::ranges::fill(diffusers_[index / 3][index % 3].buffer, 0.0f); });
    rumble_.fill(0.0f);
    isSilent_ = true;
}

void GatedReverb::design(const ReverbSettings& settings) noexcept {
    designed_ = settings;
    const float room = std::clamp(settings.size, 0.1f, 1.0f);
    const float midSeconds = settings.decayMs * 0.001f * (0.55f + 0.65f * room);
    const float lowSeconds = std::max(0.035f, midSeconds * (0.38f + 0.14f * room));
    const float highSeconds = std::max(0.025f, midSeconds * std::lerp(0.88f, 0.14f, std::clamp(settings.damp, 0.0f, 1.0f)));
    std::ranges::for_each(std::views::iota(size_t{ 0 }, kNumLines), [&](size_t index) {
        auto& line = lines_[index];
        const double seconds = kLineDelays[index] / dsp::kReferenceRate * static_cast<double>(0.58f + 0.42f * room);
        const auto gainFor = [&](float decaySeconds) { return std::min(0.965f, std::pow(10.0f, -3.0f * static_cast<float>(seconds) / decaySeconds)); };
        line.length = seconds * sampleRate_;
        line.lowGain = gainFor(lowSeconds);
        line.midGain = gainFor(midSeconds);
        line.highGain = gainFor(highSeconds);
    });
}

void GatedReverb::process(float& left, float& right, const ReverbSettings& settings) noexcept {
    if (settings.mix < kSilentLevel) {
        if (!isSilent_) reset();
        return;
    }
    const float gateSamples = settings.gateMs * 0.001f * static_cast<float>(sampleRate_);
    const float closing = (static_cast<float>(sinceHit_) - gateSamples) / (kGateReleaseMs * 0.001f * static_cast<float>(sampleRate_));
    const bool hasGate = settings.gateMs > 0.0f;
    ++sinceHit_;
    const float dryGain = 1.0f - 0.4f * settings.mix;
    if (hasGate && closing >= 1.0f) {
        if (!isSilent_) reset();
        left *= dryGain;
        right *= dryGain;
        return;
    }
    const float closed = hasGate && closing > 0.0f ? closing : 0.0f;
    const float gate = 0.5f + 0.5f * std::cos(std::numbers::pi_v<float> * closed);
    isSilent_ = false;
    const bool isDesigned = designed_.size == settings.size && designed_.decayMs == settings.decayMs && designed_.damp == settings.damp;
    if (!isDesigned) design(settings);

    rumble_[0] += rumbleCoefficient_ * (left - rumble_[0]);
    rumble_[1] += rumbleCoefficient_ * (right - rumble_[1]);
    const auto diffuse = [](std::array<Diffuser, 3>& chain, float input) {
        return std::accumulate(chain.begin(), chain.end(), input, [](float value, Diffuser& stage) { return stage.process(value); });
    };
    const float inputLeft = diffuse(diffusers_[0], left - rumble_[0]);
    const float inputRight = diffuse(diffusers_[1], right - rumble_[1]);

    const double lfoDepth = kLfoDepthSeconds * sampleRate_;
    std::array<float, kNumLines> outputs{};
    std::ranges::transform(lines_, kLineLfoHz, outputs.begin(), [&](Line& line, double lfoHz) {
        line.lfoPhase += lfoHz / sampleRate_;
        line.lfoPhase -= std::floor(line.lfoPhase);
        const double lfo = std::sin(dsp::kTwoPi * line.lfoPhase);
        const float delayed = readDelay(line.delay, line.delayIndex, line.length + lfo * lfoDepth);

        // A short all-pass in each line spreads the echoes, so that long tails do not ring.
        const float smearFeedback = 0.36f + 0.09f * static_cast<float>(lfo);
        const float smeared = line.smear[line.smearIndex];
        const float stored = delayed + smearFeedback * smeared;
        line.smear[line.smearIndex] = stored;
        line.smearIndex = line.smearIndex + 1 < line.smear.size() ? line.smearIndex + 1 : 0;
        return smeared - smearFeedback * stored;
    });

    // The Householder reflection mixes the lines without adding energy.
    const float reflection = 0.25f * std::accumulate(outputs.begin(), outputs.end(), 0.0f);
    const std::array<float, 2> feed{ std::lerp(inputLeft, inputRight, 0.15f), std::lerp(inputRight, inputLeft, 0.15f) };
    std::array<float, 2> wet{};
    std::ranges::for_each(std::views::iota(size_t{ 0 }, kNumLines), [&](size_t index) {
        auto& line = lines_[index];
        const float mixed = outputs[index] - reflection;
        line.lowState += lowCoefficient_ * (mixed - line.lowState);
        line.highState += highCoefficient_ * (mixed - line.highState);
        const float decayed = line.lowState * line.lowGain + (line.highState - line.lowState) * line.midGain
            + (mixed - line.highState) * line.highGain;
        const size_t side = index % 2;
        const float polarity = index % 4 < 2 ? 1.0f : -1.0f;
        line.delay[line.delayIndex] = feed[side] * polarity + decayed;
        line.delayIndex = (line.delayIndex + 1) & (line.delay.size() - 1);
        wet[side] += 0.24f * polarity * mixed;
    });
    left = left * dryGain + std::lerp(wet[0], wet[1], 0.12f) * gate * settings.mix;
    right = right * dryGain + std::lerp(wet[1], wet[0], 0.12f) * gate * settings.mix;
}

void ThreeBandEq::prepare(double sampleRate) noexcept {
    sampleRate_ = sampleRate;
    glide_ = dsp::onePole(20.0, sampleRate);
    reset();
}

void ThreeBandEq::reset() noexcept {
    std::ranges::for_each(bands_, [](Band& band) { band = Band{ .type = band.type }; });
}

void ThreeBandEq::process(float& left, float& right, const ThreeBandEqSettings& settings) noexcept {
    const std::array<std::pair<float, float>, 3> targets{
        { { settings.lowHz, settings.lowDb }, { settings.midHz, settings.midDb }, { settings.highHz, settings.highDb } }
    };
    std::array<double, 2> signal{ static_cast<double>(left), static_cast<double>(right) };
    std::ranges::for_each(std::views::iota(size_t{ 0 }, bands_.size()), [&](size_t index) {
        auto& band = bands_[index];
        const float targetLogHz = std::log(std::clamp(targets[index].first, 20.0f, static_cast<float>(0.45 * sampleRate_)));
        const float targetDb = targets[index].second;
        const float glide = band.isPrimed ? glide_ : 1.0f;
        const bool isMoving = !band.isPrimed || std::abs(targetLogHz - band.logHz) > 1.0e-5f || std::abs(targetDb - band.db) > 1.0e-4f;
        band.isPrimed = true;
        band.logHz += glide * (targetLogHz - band.logHz);
        band.db += glide * (targetDb - band.db);
        if (std::abs(band.db) < kFlatDb) {
            band.state = {};
            return;
        }
        if (isMoving) {
            const double angle = dsp::kTwoPi * std::exp(static_cast<double>(band.logHz)) / sampleRate_;
            const double cosine = std::cos(angle);
            const double amplitude = std::pow(10.0, static_cast<double>(band.db) / 40.0);
            const double bellWidth = std::sin(angle) / (2.0 * 0.9);
            const double slope = std::sqrt(2.0 * amplitude) * std::sin(angle);
            // A negative tilt turns the low-shelf formula into the high shelf.
            const double tilt = band.type == BandType::lowShelf ? amplitude - 1.0 : 1.0 - amplitude;
            const double sum = amplitude + 1.0;
            std::array<double, 6> raw{ amplitude * (sum - tilt * cosine + slope), 2.0 * amplitude * (tilt - sum * cosine),
                                       amplitude * (sum - tilt * cosine - slope), sum + tilt * cosine + slope,
                                       -2.0 * (tilt + sum * cosine), sum + tilt * cosine - slope };
            if (band.type == BandType::bell) {
                raw = { 1.0 + bellWidth * amplitude, -2.0 * cosine, 1.0 - bellWidth * amplitude,
                        1.0 + bellWidth / amplitude, -2.0 * cosine, 1.0 - bellWidth / amplitude };
            }
            band.weights = { raw[0] / raw[3], raw[1] / raw[3], raw[2] / raw[3], raw[4] / raw[3], raw[5] / raw[3] };
        }
        std::ranges::transform(signal, band.state, signal.begin(), [&](double input, std::array<double, 2>& state) {
            const double output = band.weights[0] * input + state[0];
            state[0] = band.weights[1] * input - band.weights[3] * output + state[1];
            state[1] = band.weights[2] * input - band.weights[4] * output;
            return output;
        });
    });
    left = static_cast<float>(signal[0]);
    right = static_cast<float>(signal[1]);
}

void PeakLimiter::prepare(double sampleRate) noexcept {
    fastRelease_ = dsp::onePole(12.0, sampleRate);
    slowAttack_ = dsp::onePole(25.0, sampleRate);
    slowRelease_ = dsp::onePole(140.0, sampleRate);
    std::ranges::for_each(std::views::iota(size_t{ 0 }, kPhases), [&](size_t phase) {
        auto& taps = interpolation_[phase];
        const double centre = static_cast<double>(kDetectorDelay) + static_cast<double>(phase) / static_cast<double>(kPhases);
        std::ranges::transform(std::views::iota(size_t{ 0 }, kTaps), taps.begin(), [&](size_t tap) {
            const double offset = centre - static_cast<double>(tap);
            // At its centre the sinc formula would divide by 0.
            const double angle = std::numbers::pi * (std::abs(offset) < 1.0e-9 ? 1.0e-9 : offset);
            const double window = std::cos(std::numbers::pi * offset / static_cast<double>(kTaps + 1));
            return static_cast<float>(std::sin(angle) / angle * window * window);
        });
        const float sum = std::accumulate(taps.begin(), taps.end(), 0.0f);
        std::ranges::for_each(taps, [sum](float& tap) { tap /= sum; });
    });
    reset();
}

void PeakLimiter::reset() noexcept {
    std::ranges::for_each(history_, [](auto& channel) { channel.fill(0.0f); });
    requiredGain_.fill(1.0f);
    easedGain_.fill(1.0f);
    easedSum_ = static_cast<double>(kWindow);
    historyIndex_ = 0;
    windowIndex_ = 0;
    fastGain_ = 1.0f;
    slowGain_ = 1.0f;
}

void PeakLimiter::process(std::span<float> left, std::span<float> right, float ceiling, bool hasLookahead) noexcept {
    const size_t historySize = history_[0].size();
    // A short peak releases fast. Long limiting releases slowly, so that it does not pump.
    const auto release = [this](float required) {
        const bool isRising = required > slowGain_;
        slowGain_ += (isRising ? slowRelease_ : slowAttack_) * (required - slowGain_);
        fastGain_ = std::min(required, fastGain_ + fastRelease_ * (required - fastGain_));
        return std::min(fastGain_, slowGain_);
    };
    const auto peakAtPhase = [this, historySize](size_t phaseAndChannel) {
        const auto& taps = interpolation_[phaseAndChannel / 2];
        const auto& samples = history_[phaseAndChannel % 2];
        const auto indices = std::views::iota(size_t{ 0 }, kTaps);
        return std::abs(std::accumulate(indices.begin(), indices.end(), 0.0f, [&](float sum, size_t tap) {
            return sum + taps[tap] * samples[(historyIndex_ + historySize - tap) % historySize];
        }));
    };
    std::ranges::for_each(std::views::iota(size_t{ 0 }, left.size()), [&](size_t index) {
        const std::array<float, 2> input{ dsp::finiteOr(left[index]), dsp::finiteOr(right[index]) };
        history_[0][historyIndex_] = input[0];
        history_[1][historyIndex_] = input[1];
        if (!hasLookahead) {
            historyIndex_ = (historyIndex_ + 1) % historySize;
            const float peak = std::max(std::abs(input[0]), std::abs(input[1]));
            const float gain = release(peak > ceiling ? ceiling / peak : 1.0f);
            left[index] = std::clamp(input[0] * gain, -ceiling, ceiling);
            right[index] = std::clamp(input[1] * gain, -ceiling, ceiling);
            return;
        }

        const float peak = std::ranges::max(std::views::iota(size_t{ 0 }, kPhases * 2) | std::views::transform(peakAtPhase));

        // The averaging window is as long as the hold window, so the gain is fully down when the peak leaves the delay.
        requiredGain_[windowIndex_] = peak > ceiling ? ceiling / peak : 1.0f;
        const float eased = release(std::ranges::min(requiredGain_));
        easedSum_ += static_cast<double>(eased) - static_cast<double>(std::exchange(easedGain_[windowIndex_], eased));
        windowIndex_ = (windowIndex_ + 1) % kWindow;
        const auto gain = static_cast<float>(easedSum_ / static_cast<double>(kWindow));

        historyIndex_ = (historyIndex_ + 1) % historySize;
        left[index] = std::clamp(history_[0][historyIndex_] * gain, -ceiling, ceiling);
        right[index] = std::clamp(history_[1][historyIndex_] * gain, -ceiling, ceiling);
    });
}

void EffectsRack::prepare(double sampleRate) {
    sampleRate_ = sampleRate;
    width_.prepare(sampleRate);
    compressor_.prepare(sampleRate);
    echo_.prepare(sampleRate);
    reverb_.prepare(sampleRate);
    eq_.prepare(sampleRate);
    glides_.fill(dsp::Glide(sampleRate, 5.0));
    reset();
}

void EffectsRack::reset() noexcept {
    drives_ = {};
    width_.reset();
    compressor_.reset();
    echo_.reset();
    reverb_.reset();
    eq_.reset();
    brightnessFilters_ = {};
    isPrimed_ = false;
}

void EffectsRack::process(const StemPointers& stems, std::span<float> left, std::span<float> right, const EffectSettings& settings,
                          const RackControls& controls) noexcept {
    const DriveVoicing drive(settings.drive, sampleRate_);
    auto reverb = settings.reverb;
    const std::array<float, numControls> targets{ settings.drive.mix, settings.stereoWidth, settings.echoMix,
                                                  settings.reverb.mix, controls.gain, controls.brightnessHz };
    const auto indices = std::views::iota(size_t{ 0 }, targets.size());
    if (!isPrimed_) std::ranges::for_each(indices, [&](size_t control) { glides_[control].snap(targets[control]); });
    isPrimed_ = true;

    std::ranges::for_each(std::views::iota(size_t{ 0 }, left.size()), [&](size_t index) {
        std::array<float, numControls> values{};
        std::ranges::transform(glides_, targets, values.begin(), [](dsp::Glide& glide, float target) { return glide.next(target); });
        float& outLeft = left[index];
        float& outRight = right[index];
        outLeft = drives_[0].process(stems[0][index] + stems[4][index], drive, values[driveMix])
            + drives_[2].process(stems[2][index], drive, values[driveMix]);
        outRight = drives_[1].process(stems[1][index] + stems[5][index], drive, values[driveMix])
            + drives_[3].process(stems[3][index], drive, values[driveMix]);
        width_.process(outLeft, outRight, values[width]);
        compressor_.process(outLeft, outRight, settings.compressor);
        echo_.process(outLeft, outRight, controls.bpm, values[echoMix]);
        reverb.mix = values[reverbMix];
        reverb_.process(outLeft, outRight, reverb);
        eq_.process(outLeft, outRight, settings.eq);
        if (values[brightness] < kLowPassOffHz) {
            const auto coefficients = dsp::svfCoeffs(dsp::FilterShape::lowPass, static_cast<double>(values[brightness]), 0.707, sampleRate_);
            brightnessFilters_[0].c = coefficients;
            brightnessFilters_[1].c = coefficients;
            outLeft = brightnessFilters_[0].process(outLeft);
            outRight = brightnessFilters_[1].process(outRight);
        }
        outLeft *= values[gain];
        outRight *= values[gain];
    });
}

} // namespace opensmacker::core
