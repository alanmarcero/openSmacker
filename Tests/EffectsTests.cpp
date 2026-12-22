#include "AudioProbe.h"
#include "Effects.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <limits>

using namespace opensmacker::core;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {
constexpr double kRate = 48000.0;
constexpr double kBpm = 120.0;

struct Stereo {
    std::vector<float> left;
    std::vector<float> right;
};

template <class Effect, class... Arguments>
Stereo run(Effect& effect, Stereo audio, const Arguments&... arguments) {
    std::ranges::for_each(std::views::iota(size_t{ 0 }, audio.left.size()),
                          [&](size_t index) { effect.process(audio.left[index], audio.right[index], arguments...); });
    return audio;
}

Stereo centred(std::vector<float> samples) { return { samples, samples }; }

std::vector<float> impulse(size_t length) {
    return probe::generate(length, [](size_t index) { return index == 0 ? 1.0f : 0.0f; });
}

std::vector<float> driven(const std::vector<float>& input, const DriveSettings& settings) {
    DriveStage stage;
    const DriveVoicing voicing(settings, kRate);
    std::vector<float> output(input.size());
    std::ranges::transform(input, output.begin(), [&](float sample) { return stage.process(sample, voicing, settings.mix); });
    return output;
}

float drivenToneLevel(const DriveSettings& settings, double hz, double measuredHz, float inputGain) {
    const auto output = driven(probe::sine(24000, hz, kRate, inputGain), settings);
    return probe::toneLevel(probe::slice(output, 100.0, 400.0, kRate), measuredHz, kRate);
}

float reverbTail(const ReverbSettings& settings, double startMs) {
    GatedReverb reverb;
    reverb.prepare(kRate);
    reverb.openGate(0);
    const auto output = run(reverb, centred(impulse(96000)), settings);
    return probe::rms(probe::slice(output.left, startMs, 100.0, kRate));
}

float equalisedLevel(const ThreeBandEqSettings& settings, double hz) {
    ThreeBandEq eq;
    eq.prepare(kRate);
    const auto output = run(eq, centred(probe::sine(24000, hz, kRate)), settings);
    return probe::decibels(probe::toneLevel(probe::slice(output.left, 200.0, 300.0, kRate), hz, kRate));
}

std::vector<float> limited(std::vector<float> samples, float ceiling, bool hasLookahead) {
    PeakLimiter limiter;
    limiter.prepare(kRate);
    auto right = samples;
    limiter.process(samples, right, ceiling, hasLookahead);
    return samples;
}
} // namespace

TEST_CASE("Beat End reverses towards the next beat", "[effects][reverse]") {
    CHECK(shouldReverse(ReverseSyncMode::beatEnd, 1.25, 4.0));
    CHECK_THAT(reverseTargetPpq(ReverseSyncMode::beatEnd, 1.25, 4.0), WithinAbs(2.0, 1.0e-9));
}

TEST_CASE("A hit exactly on a beat reverses towards the following beat", "[effects][reverse]") {
    CHECK_THAT(reverseTargetPpq(ReverseSyncMode::beatEnd, 2.0, 4.0), WithinAbs(3.0, 1.0e-9));
}

TEST_CASE("Half and quarter beat modes end on their own grid", "[effects][reverse]") {
    CHECK_THAT(reverseTargetPpq(ReverseSyncMode::halfBeat, 1.1, 4.0), WithinAbs(1.5, 1.0e-9));
    CHECK_THAT(reverseTargetPpq(ReverseSyncMode::quarterBeat, 1.1, 4.0), WithinAbs(1.25, 1.0e-9));
}

TEST_CASE("Beat 4 Auto reverses only in the last beat and ends with the bar", "[effects][reverse]") {
    CHECK_FALSE(shouldReverse(ReverseSyncMode::beat4Auto, 2.9, 4.0));
    CHECK(shouldReverse(ReverseSyncMode::beat4Auto, 3.0, 4.0));
    CHECK(shouldReverse(ReverseSyncMode::beat4Auto, 2.5, 3.0));
    CHECK_THAT(reverseTargetPpq(ReverseSyncMode::beat4Auto, 3.2, 4.0), WithinAbs(4.0, 1.0e-9));
}

TEST_CASE("A hit just ahead of a beat counts as on the beat", "[effects][reverse]") {
    CHECK_THAT(reverseTargetPpq(ReverseSyncMode::beatEnd, 1.98, 4.0), WithinAbs(3.0, 1.0e-9));
    CHECK(shouldReverse(ReverseSyncMode::beat4Auto, 2.98, 4.0));
    CHECK_FALSE(shouldReverse(ReverseSyncMode::beat4Auto, 3.98, 4.0));
}

TEST_CASE("Reverse sync works in a count-in", "[effects][reverse]") {
    CHECK_THAT(reverseTargetPpq(ReverseSyncMode::beatEnd, -1.5, 4.0), WithinAbs(-1.0, 1.0e-9));
    CHECK(shouldReverse(ReverseSyncMode::beat4Auto, -0.5, 4.0));
}

TEST_CASE("Off never reverses on its own", "[effects][reverse]") {
    CHECK_FALSE(shouldReverse(ReverseSyncMode::off, 3.5, 4.0));
}

TEST_CASE("Half a beat at 120 BPM is a quarter of a second", "[effects][reverse]") {
    CHECK(samplesUntilPpq(1.5, 2.0, kBpm, kRate) == 12000);
}

TEST_CASE("Drive leaves the signal alone at zero mix or zero drive", "[effects][drive]") {
    const auto input = probe::sine(512, 1000.0, kRate);
    CHECK((driven(input, { .drive = 0.8f, .mix = 0.0f }) == input));
    CHECK((driven(input, { .drive = 0.0f, .mix = 1.0f }) == input));
}

TEST_CASE("Drive adds harmonics", "[effects][drive]") {
    const float clean = drivenToneLevel({}, 1000.0, 3000.0, 0.8f);
    const float dirty = drivenToneLevel({ .type = DistortionType::hardClip, .drive = 0.6f, .mix = 1.0f }, 1000.0, 3000.0, 0.8f);
    CHECK(clean < 0.001f);
    CHECK(dirty > 0.1f);
}

TEST_CASE("The four drive types sound different", "[effects][drive]") {
    const auto input = probe::sine(2048, 200.0, kRate, 0.8f);
    const auto shaped = [&](DistortionType type) { return driven(input, { .type = type, .drive = 0.5f, .mix = 1.0f }); };
    CHECK((shaped(DistortionType::tape) != shaped(DistortionType::tube)));
    CHECK((shaped(DistortionType::tube) != shaped(DistortionType::hardClip)));
    CHECK((shaped(DistortionType::hardClip) != shaped(DistortionType::wavefold)));
}

TEST_CASE("Drive aliases stay 50 dB down", "[effects][drive]") {
    const DriveSettings hard{ .type = DistortionType::hardClip, .drive = 0.8f, .mix = 1.0f };
    const float fundamental = drivenToneLevel(hard, 6100.0, 6100.0, 0.9f);
    // The 5th harmonic folds back to 17.5 kHz at 48 kHz, and the 31st folds back to 2.9 kHz at four times that rate.
    CHECK(probe::decibels(drivenToneLevel(hard, 6100.0, 17500.0, 0.9f) / fundamental) < -50.0f);
    CHECK(probe::decibels(drivenToneLevel(hard, 6100.0, 2900.0, 0.9f) / fundamental) < -50.0f);
}

TEST_CASE("Half mix is the average of dry and wet, with no phase loss", "[effects][drive]") {
    DriveSettings settings{ .type = DistortionType::tube, .drive = 0.2f, .mix = 1.0f };
    const float wet = drivenToneLevel(settings, 10000.0, 10000.0, 0.01f);
    settings.mix = 0.5f;
    CHECK_THAT(drivenToneLevel(settings, 10000.0, 10000.0, 0.01f), WithinRel(0.5f * (0.01f + wet), 0.02f));
}

TEST_CASE("Drive tone darkens below zero and brightens above", "[effects][drive]") {
    DriveSettings settings{ .drive = 0.4f, .tone = -1.0f, .mix = 1.0f };
    const float dark = drivenToneLevel(settings, 8000.0, 8000.0, 0.05f);
    settings.tone = 1.0f;
    CHECK(drivenToneLevel(settings, 8000.0, 8000.0, 0.05f) > dark * 2.0f);
}

TEST_CASE("No drive type leaves an offset under a steady tone", "[effects][drive]") {
    const auto offset = [](DistortionType type) {
        const auto output = driven(probe::sine(48000, 110.0, kRate, 0.5f), { .type = type, .drive = 0.35f, .mix = 1.0f });
        // 33 whole cycles.
        const auto steady = probe::slice(output, 500.0, 300.0, kRate);
        return std::abs(std::accumulate(steady.begin(), steady.end(), 0.0f) / static_cast<float>(steady.size()));
    };
    CHECK(offset(DistortionType::tape) < 0.001f);
    CHECK(offset(DistortionType::tube) < 0.001f);
    CHECK(offset(DistortionType::hardClip) < 0.001f);
    CHECK(offset(DistortionType::wavefold) < 0.001f);
}

TEST_CASE("Switching the drive type during a hit does not spike", "[effects][drive]") {
    const auto input = probe::sine(4800, 100.0, kRate, 0.8f);
    const DriveVoicing tape({ .type = DistortionType::tape, .drive = 0.5f }, kRate);
    const DriveVoicing fold({ .type = DistortionType::wavefold, .drive = 0.5f }, kRate);
    DriveStage stage;
    std::vector<float> output(input.size());
    // The type changes halfway up the wave, because the curves are close together at zero.
    std::ranges::transform(input, std::views::iota(60), output.begin(),
                           [&](float sample, int index) { return stage.process(sample, index % 480 < 240 ? tape : fold, 1.0f); });
    CHECK(probe::peak(output) < 1.5f);
}

TEST_CASE("Turning the drive up during a hit does not click", "[effects][drive]") {
    const DriveVoicing voicing({ .drive = 0.2f }, kRate);
    DriveStage stage;
    const auto output = probe::generate(120, [&](size_t index) { return stage.process(0.5f, voicing, index < 100 ? 0.0f : 0.01f); });
    CHECK_THAT(std::ranges::min(output), WithinAbs(0.5, 0.02));
}

TEST_CASE("Drive that was off starts without its old offset", "[effects][drive]") {
    DriveStage stage;
    const DriveVoicing voicing({ .type = DistortionType::tube, .drive = 0.8f }, kRate);
    std::ranges::for_each(probe::sine(4800, 220.0, kRate), [&](float sample) { (void)stage.process(sample, voicing, 1.0f); });
    (void)stage.process(0.0f, voicing, 0.0f);
    CHECK(stage.process(0.0f, voicing, 1.0f) == 0.0f);
}

TEST_CASE("The body does not distort the wires", "[effects][drive]") {
    const auto body = probe::sine(4800, 100.0, kRate, 0.5f);
    const auto wires = probe::sine(4800, 3100.0, kRate, 0.2f);
    const std::vector<float> silence(body.size());
    const auto rackOutput = [&silence](std::vector<float> bodyStem, std::vector<float> wireStem) {
        auto strikeStem = silence;
        auto output = centred(silence);
        EffectSettings settings;
        settings.drive = { .type = DistortionType::hardClip, .drive = 0.6f, .mix = 1.0f };
        EffectsRack rack;
        rack.prepare(kRate);
        rack.process({ bodyStem.data(), bodyStem.data(), wireStem.data(), wireStem.data(), strikeStem.data(), strikeStem.data() },
                     output.left, output.right, settings, {});
        return output.left;
    };
    auto rest = rackOutput(body, wires);
    std::ranges::transform(rest, rackOutput(body, silence), rest.begin(), std::minus<>{});
    std::ranges::transform(rest, rackOutput(silence, wires), rest.begin(), std::minus<>{});
    CHECK(probe::peak(rest) < 0.0001f);
}

TEST_CASE("Zero width makes the signal mono", "[effects][width]") {
    StereoWidth width;
    width.prepare(kRate);
    const auto output = run(width, { probe::sine(4800, 1000.0, kRate), probe::sine(4800, 1300.0, kRate) }, 0.0f);
    CHECK((output.left == output.right));
}

TEST_CASE("Width doubles the high sides and leaves the low sides alone", "[effects][width]") {
    const auto sideGain = [](double hz) {
        StereoWidth width;
        width.prepare(kRate);
        const auto right = probe::sine(24000, hz, kRate, -0.25f);
        const auto output = run(width, { probe::sine(24000, hz, kRate, 0.25f), right }, 2.0f);
        return probe::toneLevel(probe::slice(output.left, 100.0, 400.0, kRate), hz, kRate) / 0.25f;
    };
    CHECK_THAT(sideGain(5000.0), WithinAbs(2.0, 0.05));
    CHECK_THAT(sideGain(40.0), WithinAbs(1.0, 0.1));
}

TEST_CASE("The compressor lowers a loud tone by its ratio", "[effects][compressor]") {
    StereoCompressor compressor;
    compressor.prepare(kRate);
    const CompressorSettings settings{ .thresholdDb = -20.0f, .ratio = 4.0f, .attackMs = 1.0f, .releaseMs = 500.0f, .mix = 1.0f };
    const auto output = run(compressor, centred(probe::sine(48000, 1000.0, kRate)), settings);
    CHECK_THAT(probe::decibels(probe::peak(probe::slice(output.left, 500.0, 400.0, kRate))), WithinAbs(-15.0, 1.0));
}

TEST_CASE("The louder side turns both sides down", "[effects][compressor]") {
    StereoCompressor compressor;
    compressor.prepare(kRate);
    const CompressorSettings settings{ .thresholdDb = -20.0f, .ratio = 4.0f, .attackMs = 1.0f, .releaseMs = 500.0f, .mix = 1.0f };
    const auto output = run(compressor, { probe::sine(48000, 1000.0, kRate, 0.05f), probe::sine(48000, 1000.0, kRate) }, settings);
    CHECK(probe::peak(probe::slice(output.left, 500.0, 400.0, kRate)) < 0.02f);
}

TEST_CASE("Makeup raises a quiet tone by its share of the mix", "[effects][compressor]") {
    const auto gainAt = [](float mix) {
        StereoCompressor compressor;
        compressor.prepare(kRate);
        const auto input = centred(probe::sine(4800, 1000.0, kRate, 0.1f));
        return probe::peak(run(compressor, input, CompressorSettings{ .thresholdDb = 0.0f, .makeupDb = 6.0f, .mix = mix }).left) / 0.1f;
    };
    CHECK_THAT(gainAt(1.0f), WithinAbs(1.995, 0.01));
    CHECK_THAT(gainAt(0.5f), WithinAbs(1.498, 0.01));
}

TEST_CASE("Compressor mix at zero changes nothing", "[effects][compressor]") {
    StereoCompressor compressor;
    compressor.prepare(kRate);
    const auto input = centred(probe::sine(4800, 1000.0, kRate));
    CHECK((run(compressor, input, CompressorSettings{ .thresholdDb = -30.0f, .makeupDb = 12.0f }).left == input.left));
}

TEST_CASE("The echo repeats after three eighths of a beat on the other side", "[effects][echo]") {
    TempoEcho echo;
    echo.prepare(kRate);
    const auto output = run(echo, { impulse(24000), std::vector<float>(24000, 0.0f) }, kBpm, 1.0f);
    // 0.375 beats at 120 BPM is 9000 samples.
    CHECK(probe::peak(std::span(output.left).subspan(1, 8990)) == 0.0f);
    CHECK(probe::peak(std::span(output.left).subspan(8995, 10)) > 0.5f);
    CHECK(probe::peak(std::span(output.right).subspan(17995, 10)) > 0.15f);
    CHECK(probe::peak(std::span(output.left).subspan(17995, 10)) == 0.0f);
}

TEST_CASE("The echo glides to a new tempo without a click", "[effects][echo]") {
    TempoEcho echo;
    echo.prepare(kRate);
    const auto tone = centred(probe::sine(48000, 190.0, kRate));
    (void)run(echo, tone, kBpm, 1.0f);
    const auto gliding = run(echo, tone, 90.0, 1.0f).left;
    std::vector<float> steps(gliding.size());
    std::adjacent_difference(gliding.begin(), gliding.end(), steps.begin());
    CHECK(probe::peak(std::span(steps).subspan(1)) < 0.1f);
    // 0.375 beats at 90 BPM is 12000 samples.
    (void)run(echo, centred(std::vector<float>(96000)), 90.0, 1.0f);
    const auto settled = run(echo, centred(impulse(24000)), 90.0, 1.0f).left;
    CHECK(probe::peak(std::span(settled).subspan(11990, 20)) > 0.3f);
}

TEST_CASE("The echo stays on the beat at the slowest tempo", "[effects][echo]") {
    TempoEcho echo;
    echo.prepare(kRate);
    const auto output = run(echo, centred(impulse(60000)), TempoEcho::kSlowestBpm, 1.0f);
    // 0.375 beats at 20 BPM is 54000 samples.
    CHECK(probe::peak(std::span(output.left).subspan(53990, 20)) > 0.3f);
}

TEST_CASE("An echo that falls between two samples reaches both", "[effects][echo]") {
    TempoEcho echo;
    echo.prepare(kRate);
    const auto output = run(echo, centred(impulse(12000)), kBpm * 9000.0 / 9000.5, 1.0f);
    CHECK_THAT(output.left[9000], WithinAbs(0.325, 0.001));
    CHECK_THAT(output.left[9001], WithinAbs(0.325, 0.001));
}

TEST_CASE("Echo mix at zero changes nothing", "[effects][echo]") {
    TempoEcho echo;
    echo.prepare(kRate);
    CHECK((run(echo, centred(impulse(24000)), kBpm, 0.0f).left == impulse(24000)));
}

TEST_CASE("Reverb decay sets the tail length", "[effects][reverb]") {
    const float shortTail = reverbTail({ .decayMs = 200.0f, .mix = 1.0f }, 500.0);
    const float longTail = reverbTail({ .decayMs = 2500.0f, .mix = 1.0f }, 500.0);
    CHECK(longTail > 0.0001f);
    CHECK(longTail > shortTail * 10.0f);
}

TEST_CASE("Size and decay lengthen the tail of a running reverb", "[effects][reverb]") {
    GatedReverb reverb;
    reverb.prepare(kRate);
    const auto lateLevel = [&reverb](float size, float decayMs) {
        const auto output = run(reverb, centred(impulse(48000)), ReverbSettings{ .size = size, .decayMs = decayMs, .mix = 1.0f });
        return probe::rms(probe::slice(output.left, 400.0, 100.0, kRate));
    };
    const float shortTail = lateLevel(0.2f, 500.0f);
    CHECK(lateLevel(1.0f, 500.0f) > shortTail * 2.0f);
    CHECK(lateLevel(1.0f, 1500.0f) > lateLevel(1.0f, 500.0f) * 2.0f);
}

TEST_CASE("Damp darkens the tail of a running reverb", "[effects][reverb]") {
    GatedReverb reverb;
    reverb.prepare(kRate);
    const auto tailBrightness = [&reverb](float damp) {
        const auto output = run(reverb, centred(impulse(24000)), ReverbSettings{ .decayMs = 1000.0f, .damp = damp, .mix = 1.0f });
        return probe::brightness(probe::slice(output.left, 100.0, 300.0, kRate));
    };
    const float open = tailBrightness(0.0f);
    CHECK(tailBrightness(1.0f) < open * 0.8f);
}

TEST_CASE("Reverb mix at zero changes nothing", "[effects][reverb]") {
    GatedReverb reverb;
    reverb.prepare(kRate);
    reverb.openGate(0);
    CHECK((run(reverb, centred(impulse(4800)), ReverbSettings{ .mix = 0.0f }).left == impulse(4800)));
}

TEST_CASE("A reverb that was off starts without its old tail", "[effects][reverb]") {
    GatedReverb reverb;
    reverb.prepare(kRate);
    const ReverbSettings settings{ .decayMs = 2500.0f, .mix = 1.0f };
    (void)run(reverb, centred(impulse(4800)), settings);
    (void)run(reverb, centred(std::vector<float>(1)), ReverbSettings{ .mix = 0.0f });
    CHECK(probe::peak(run(reverb, centred(std::vector<float>(4800)), settings).left) == 0.0f);
}

TEST_CASE("The reverb gate cuts the tail", "[effects][reverb]") {
    CHECK(reverbTail({ .decayMs = 2500.0f, .gateMs = 200.0f, .mix = 1.0f }, 100.0) > 0.0001f);
    CHECK(reverbTail({ .decayMs = 2500.0f, .gateMs = 200.0f, .mix = 1.0f }, 230.0) == 0.0f);
}

TEST_CASE("The reverb gate fades out", "[effects][reverb]") {
    const double halfway = 200.0 + 0.5 * static_cast<double>(GatedReverb::kGateReleaseMs);
    CHECK(reverbTail({ .decayMs = 2500.0f, .gateMs = 200.0f, .mix = 1.0f }, halfway) > 0.0f);
}

TEST_CASE("A gate that opens again does not bring the old tail back", "[effects][reverb]") {
    GatedReverb reverb;
    reverb.prepare(kRate);
    const ReverbSettings settings{ .decayMs = 2500.0f, .gateMs = 100.0f, .mix = 1.0f };
    reverb.openGate(0);
    (void)run(reverb, centred(impulse(9600)), settings);
    reverb.openGate(0);
    CHECK(probe::peak(run(reverb, centred(std::vector<float>(4800)), settings).left) == 0.0f);
}

TEST_CASE("Each EQ band moves only its own range", "[effects][eq]") {
    CHECK_THAT(equalisedLevel({ .lowDb = 6.0f }, 30.0), WithinAbs(6.0, 0.7));
    CHECK_THAT(equalisedLevel({ .midDb = 6.0f }, 1000.0), WithinAbs(6.0, 0.2));
    CHECK_THAT(equalisedLevel({ .highDb = -6.0f }, 18000.0), WithinAbs(-6.0, 0.7));
    CHECK_THAT(equalisedLevel({ .lowDb = 6.0f }, 5000.0), WithinAbs(0.0, 0.1));
    CHECK_THAT(equalisedLevel({ .highDb = 6.0f }, 100.0), WithinAbs(0.0, 0.1));
}

TEST_CASE("A flat EQ changes nothing", "[effects][eq]") {
    ThreeBandEq eq;
    eq.prepare(kRate);
    const auto input = centred(probe::sine(4800, 1000.0, kRate));
    CHECK((run(eq, input, ThreeBandEqSettings{}).left == input.left));
}

TEST_CASE("An EQ band glides to a new gain", "[effects][eq]") {
    ThreeBandEq eq;
    eq.prepare(kRate);
    const auto tone = centred(probe::sine(4800, 1000.0, kRate));
    (void)run(eq, tone, ThreeBandEqSettings{});
    const auto output = run(eq, tone, ThreeBandEqSettings{ .midDb = 12.0f });
    CHECK(probe::peak(probe::slice(output.left, 0.0, 1.0, kRate)) < 1.5f);
    CHECK(probe::peak(probe::slice(output.left, 90.0, 10.0, kRate)) > 3.5f);
}

TEST_CASE("An EQ band starts at its gain", "[effects][eq]") {
    ThreeBandEq eq;
    eq.prepare(kRate);
    const auto output = run(eq, centred(probe::sine(480, 1000.0, kRate)), ThreeBandEqSettings{ .midDb = 12.0f });
    CHECK(probe::peak(probe::slice(output.left, 1.0, 4.0, kRate)) > 3.5f);
}

TEST_CASE("An EQ band follows its frequency", "[effects][eq]") {
    ThreeBandEq eq;
    eq.prepare(kRate);
    const auto tone = centred(probe::sine(24000, 4000.0, kRate));
    const auto before = run(eq, tone, ThreeBandEqSettings{ .midHz = 200.0f, .midDb = 12.0f });
    CHECK(probe::peak(probe::slice(before.left, 400.0, 100.0, kRate)) < 1.1f);
    const auto after = run(eq, tone, ThreeBandEqSettings{ .midHz = 4000.0f, .midDb = 12.0f });
    CHECK(probe::peak(probe::slice(after.left, 400.0, 100.0, kRate)) > 3.5f);
}

TEST_CASE("An EQ band that was flat starts without old sound", "[effects][eq]") {
    ThreeBandEq eq;
    eq.prepare(kRate);
    const auto tone = centred(probe::sine(24000, 1000.0, kRate));
    const ThreeBandEqSettings boosted{ .midDb = 12.0f };
    (void)run(eq, tone, boosted);
    (void)run(eq, tone, ThreeBandEqSettings{});
    CHECK(probe::peak(run(eq, centred(std::vector<float>(4800)), boosted).left) == 0.0f);
}

TEST_CASE("The limiter holds a loud burst at its ceiling", "[effects][limiter]") {
    const auto output = limited(probe::sine(9600, 300.0, kRate, 3.0f), 0.5f, true);
    CHECK(probe::peak(output) <= 0.5f);
    CHECK(probe::peak(output) > 0.45f);
}

TEST_CASE("The limiter catches peaks that fall between samples", "[effects][limiter]") {
    // A quarter-rate tone at 45 degrees reads 3 dB low at every sample.
    const auto tone = probe::generate(9600, [](size_t index) {
        return 1.2f * static_cast<float>(std::sin(std::numbers::pi * (0.5 * static_cast<double>(index) + 0.25)));
    });
    const auto output = limited(tone, 0.5f, true);
    CHECK(probe::peak(probe::slice(output, 50.0, 100.0, kRate)) < 0.5f * 0.72f);
}

TEST_CASE("The limiter delays a quiet signal by its latency and nothing else", "[effects][limiter]") {
    const auto input = probe::sine(4800, 500.0, kRate, 0.3f);
    const auto output = limited(input, 0.9f, true);
    CHECK(std::ranges::equal(std::span(output).subspan(PeakLimiter::kLatency), std::span(input).first(input.size() - PeakLimiter::kLatency)));
}

TEST_CASE("The limiter turns a peak down without changing its shape", "[effects][limiter]") {
    std::vector<float> input(4800);
    input[1000] = 1.5f;
    input[1001] = 3.0f;
    input[1002] = 1.5f;
    const auto output = limited(input, 0.5f, true);
    const auto top = std::ranges::max_element(output);
    REQUIRE(*top > 0.3f);
    CHECK_THAT(*std::prev(top) / *top, WithinAbs(0.5, 0.03));
    CHECK_THAT(*std::next(top) / *top, WithinAbs(0.5, 0.03));
}

TEST_CASE("The limiter eases down before a peak", "[effects][limiter]") {
    std::vector<float> input(4800, 0.3f);
    input[1000] = 3.0f;
    const auto output = limited(input, 0.5f, true);
    std::vector<float> steps(output.size());
    std::adjacent_difference(output.begin(), output.end(), steps.begin());
    const auto untilPeak = std::span(steps).subspan(500, 500 + static_cast<size_t>(PeakLimiter::kLatency));
    CHECK(output[1000 + static_cast<size_t>(PeakLimiter::kLatency) - 1] < 0.1f);
    CHECK(probe::peak(untilPeak) < 0.02f);
}

TEST_CASE("The limiter recovers fast from a short peak and slowly from a loud passage", "[effects][limiter]") {
    const auto gainAfter = [](double loudMs) {
        const auto loudSamples = static_cast<size_t>(loudMs * 0.001 * kRate);
        const auto quiet = probe::sine(48000, 500.0, kRate, 0.2f);
        const auto input = probe::generate(48000, [&](size_t index) { return index < loudSamples ? 10.0f * quiet[index] : quiet[index]; });
        return probe::peak(probe::slice(limited(input, 0.5f, true), loudMs + 50.0, 10.0, kRate)) / 0.2f;
    };
    CHECK(gainAfter(2.0) > 0.85f);
    CHECK(gainAfter(500.0) < 0.65f);
}

TEST_CASE("Zero-latency limiting holds the ceiling with no delay", "[effects][limiter]") {
    const auto quiet = probe::sine(4800, 500.0, kRate, 0.3f);
    CHECK((limited(quiet, 0.9f, false) == quiet));
    CHECK(probe::peak(limited(probe::sine(9600, 300.0, kRate, 3.0f), 0.5f, false)) <= 0.5f);
}

TEST_CASE("Zero-latency limiting turns a loud tone down instead of clipping it", "[effects][limiter]") {
    const auto output = limited(probe::sine(24000, 300.0, kRate, 3.0f), 0.5f, false);
    const auto steady = probe::slice(output, 200.0, 300.0, kRate);
    CHECK(probe::toneLevel(steady, 900.0, kRate) < probe::toneLevel(steady, 300.0, kRate) * 0.1f);
}

TEST_CASE("A sample that is not a number does not get past the limiter", "[effects][limiter]") {
    auto input = probe::sine(4800, 500.0, kRate, 0.3f);
    input[1000] = std::numeric_limits<float>::quiet_NaN();
    const auto output = limited(input, 0.9f, true);
    CHECK(probe::allFinite(output));
    CHECK(probe::peak(std::span(output).last(1000)) > 0.25f);
}

TEST_CASE("The limiter returns to unity after a peak", "[effects][limiter]") {
    const auto input = probe::generate(48000, [](size_t index) {
        const float gain = index < 480 ? 2.0f : 0.25f;
        return gain * static_cast<float>(std::sin(2.0 * std::numbers::pi * 1000.0 * static_cast<double>(index) / kRate));
    });
    const auto output = limited(input, 0.5f, true);
    CHECK_THAT(probe::peak(probe::slice(output, 800.0, 150.0, kRate)), WithinAbs(0.25, 0.002));
}
