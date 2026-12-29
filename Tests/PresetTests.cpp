#include "AudioProbe.h"
#include "PluginRig.h"
#include "Presets.h"

#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <map>
#include <ranges>

using namespace opensmacker;
using namespace opensmacker::test;
using Catch::Matchers::WithinAbs;

namespace {

constexpr double kRate = 48000.0;
constexpr float kPlayedVelocity = 110.0f / 127.0f;
constexpr auto kNothingProtected = [](const juce::String&) { return false; };

// How the user plays the drum. A preset must not touch it.
const juce::StringArray kPlayingSetup{ params::kKeyTracking, params::kMonoMode, params::kClockSync, params::kTempoBpm, params::kTimeSignature,
                                       params::kRollEnabled, params::kRollRate, params::kRollProbability, params::kRollVelocity, params::kRollAccent,
                                       params::kRollAccentEvery, params::kBodyVelocity, params::kWireVelocity, params::kClickVelocity,
                                       params::kBodyPressure, params::kWirePressure, params::kClickPressure, params::kMidiVolume,
                                       params::kMidiExpression, params::kMidiBrightness, params::kLimiterEnabled, params::kCeiling };

using Values = std::map<juce::String, float>;

[[nodiscard]] Values hostValues(ParameterRig& rig) {
    Values values;
    std::ranges::for_each(rangedParameters(rig.host), [&](const juce::RangedAudioParameter* parameter) { values[parameter->paramID] = parameter->getValue(); });
    return values;
}

void moveEverything(ParameterRig& rig) {
    std::ranges::for_each(rangedParameters(rig.host), [](juce::RangedAudioParameter* parameter) {
        parameter->setValueNotifyingHost(parameter->getDefaultValue() < 0.5f ? 1.0f : 0.0f);
    });
}

// Without the playing setup.
[[nodiscard]] juce::StringArray soundDifferences(const Values& one, const Values& other) {
    juce::StringArray result;
    std::ranges::for_each(one, [&](const auto& entry) {
        if (!kPlayingSetup.contains(entry.first) && entry.second != other.at(entry.first)) result.add(entry.first);
    });
    return result;
}

struct Take {
    juce::String name;
    core::VoiceMode drum = core::VoiceMode::snare;
    double rootHz = 0.0;
    float limiterDb = 0.0f;
    std::vector<float> left, right;
    // The same drum tuned to A2, where its pitch says nothing about which preset it is.
    std::vector<float> onSameKey;
};

[[nodiscard]] std::pair<std::vector<float>, std::vector<float>> play(const core::EngineSettings& settings, int note, bool isAudition = false) {
    core::SmackEngine engine;
    engine.prepare(kRate);
    std::vector<float> left(static_cast<size_t>(1.5 * kRate)), right(left.size());
    const std::array<core::InputEvent, 1> hit{ core::NoteOn{ .sample = 0, .note = note, .velocity = kPlayedVelocity, .isAudition = isAudition } };
    engine.process(settings, {}, hit, { left, right });
    return { left, right };
}

// Rendered once for all the tests that listen.
[[nodiscard]] const std::vector<Take>& takes() {
    static const std::vector<Take> all = [] {
        std::vector<Take> result;
        std::ranges::transform(presets::factoryPresets(), std::back_inserter(result), [](const presets::FactoryPreset& preset) {
            ParameterRig rig;
            presets::apply(preset, rig.state, kNothingProtected);
            auto settings = engineSettings(rig.state);
            auto [left, right] = play(settings, core::kBaseKey);
            auto sameRoot = settings;
            sameRoot.rootNote = 57;
            auto onSameKey = play(sameRoot, core::kBaseKey).first;
            settings.effects.limiterEnabled = false;
            const auto [openLeft, openRight] = play(settings, core::kBaseKey);
            return Take{ .name = preset.name, .drum = settings.voice.mode, .rootHz = core::trackedFrequencyHz(core::kBaseKey, settings),
                         .limiterDb = probe::decibels(std::max(probe::peak(openLeft), probe::peak(openRight)) / std::max(probe::peak(left), probe::peak(right))),
                         .left = std::move(left), .right = std::move(right), .onSameKey = std::move(onSameKey) };
        });
        return result;
    }();
    return all;
}

// The presets that miss a requirement, with their numbers.
template <typename Measure, typename IsGood>
[[nodiscard]] juce::String misses(Measure&& measure, IsGood&& isGood) {
    juce::StringArray result;
    std::ranges::for_each(takes(), [&](const Take& take) {
        const auto value = std::invoke(measure, take);
        if (!isGood(value)) result.add(take.name + " " + juce::String(value, 4));
    });
    return result.joinIntoString(", ");
}

// Until the hit stays 40 dB below its loudest moment.
[[nodiscard]] float tailMs(const Take& take) {
    constexpr size_t kWindow = 240;
    std::vector<float> levels;
    std::ranges::transform(std::views::iota(size_t{ 0 }, take.left.size() / kWindow), std::back_inserter(levels), [&](size_t index) {
        const auto start = index * kWindow;
        return std::max(probe::rms(std::span(take.left).subspan(start, kWindow)), probe::rms(std::span(take.right).subspan(start, kWindow)));
    });
    const float floor = 0.01f * std::ranges::max(levels);
    const auto last = std::ranges::find_if(levels.rbegin(), levels.rend(), [floor](float level) { return level > floor; });
    return static_cast<float>(std::distance(last, levels.rend())) * static_cast<float>(1000.0 * kWindow / kRate);
}

constexpr float kInaudibleDb = -50.0f;

// Levels in dB: eight octave bands in three parts of the hit.
[[nodiscard]] std::vector<float> fingerprint(const std::vector<float>& audio) {
    constexpr std::array<std::pair<double, double>, 3> kParts{ { { 0.0, 20.0 }, { 20.0, 60.0 }, { 80.0, 120.0 } } };
    std::vector<float> cells;
    std::ranges::for_each(std::views::iota(0, 8), [&](int octave) {
        // Three filters in a row, so that a loud body does not leak into the bands above it.
        const auto coeffs = dsp::svfCoeffs(dsp::FilterShape::bandPass, 90.0 * std::exp2(octave), 1.0, kRate);
        std::array<dsp::Svf, 3> filters{ { { coeffs }, { coeffs }, { coeffs } } };
        std::vector<float> band(audio.size());
        std::ranges::transform(audio, band.begin(), [&filters](float sample) {
            return std::accumulate(filters.begin(), filters.end(), sample, [](float signal, dsp::Svf& filter) { return filter.process(signal); });
        });
        std::ranges::transform(kParts, std::back_inserter(cells), [&](const auto& part) {
            return std::max(kInaudibleDb, probe::decibels(probe::rms(probe::slice(band, part.first, part.second, kRate))));
        });
    });
    return cells;
}

// The mean difference in dB, without the cells that are silent in both.
[[nodiscard]] float distance(const std::vector<float>& one, const std::vector<float>& other) {
    std::vector<float> differences;
    std::ranges::for_each(std::views::iota(size_t{ 0 }, one.size()), [&](size_t cell) {
        if (std::max(one[cell], other[cell]) > kInaudibleDb) differences.push_back(std::abs(one[cell] - other[cell]));
    });
    return std::accumulate(differences.begin(), differences.end(), 0.0f) / static_cast<float>(std::max<size_t>(1, differences.size()));
}

} // namespace

TEST_CASE("The bank keeps the 56 v2 names in their v2 slots", "[presets]") {
    juce::StringArray expected;
    fixture("v2-presets.txt").readLines(expected);
    expected.removeEmptyStrings();
    juce::StringArray names;
    std::ranges::for_each(presets::factoryPresets(), [&names](const presets::FactoryPreset& preset) { names.add(preset.name); });
    REQUIRE(expected.size() == 56);
    REQUIRE(names.size() >= expected.size());
    names.removeRange(expected.size(), names.size() - expected.size());
    CHECK(names == expected);
}

TEST_CASE("A preset holds only values that its parameters can reach", "[presets]") {
    ParameterRig rig;
    juce::StringArray wrong;
    std::ranges::for_each(presets::factoryPresets(), [&](const presets::FactoryPreset& preset) {
        std::ranges::for_each(preset.values, [&](const auto& entry) {
            const auto* parameter = rig.state.getParameter(entry.first);
            const bool isReachable = parameter != nullptr && std::abs(parameter->convertFrom0to1(parameter->convertTo0to1(entry.second)) - entry.second) < 0.051f;
            if (!isReachable) wrong.add(juce::String(preset.name) + " " + entry.first);
        });
    });
    CHECK(wrong.joinIntoString(", ") == "");
}

TEST_CASE("A preset replaces the whole sound that was there before", "[presets]") {
    ParameterRig fresh, used;
    moveEverything(used);
    presets::apply(presets::factoryPresets().front(), fresh.state, kNothingProtected);
    presets::apply(presets::factoryPresets().front(), used.state, kNothingProtected);
    CHECK(soundDifferences(hostValues(used), hostValues(fresh)).joinIntoString(", ") == "");
}

TEST_CASE("A preset leaves the playing setup alone", "[presets]") {
    ParameterRig rig;
    moveEverything(rig);
    const auto before = hostValues(rig);
    presets::apply(presets::factoryPresets().front(), rig.state, kNothingProtected);
    const auto after = hostValues(rig);
    juce::StringArray moved;
    std::ranges::for_each(kPlayingSetup, [&](const juce::String& id) {
        if (before.at(id) != after.at(id)) moved.add(id);
    });
    CHECK(moved.joinIntoString(", ") == "");
}

TEST_CASE("A protected parameter keeps its value when a preset loads", "[presets]") {
    ParameterRig rig;
    moveEverything(rig);
    const auto before = hostValues(rig);
    presets::apply(presets::factoryPresets().front(), rig.state, [](const juce::String& id) { return id == params::kBodyDecay; });
    CHECK(hostValues(rig).at(params::kBodyDecay) == before.at(params::kBodyDecay));
    CHECK(hostValues(rig).at(params::kWireDecay) != before.at(params::kWireDecay));
}

TEST_CASE("Every preset plays its Root at C3, as Audition does, and other keys move from C3", "[presets]") {
    juce::StringArray wrong;
    std::ranges::for_each(presets::factoryPresets(), [&wrong](const presets::FactoryPreset& preset) {
        ParameterRig rig;
        presets::apply(preset, rig.state, kNothingProtected);
        const auto settings = engineSettings(rig.state);
        const double rootHz = 440.0 * std::exp2((settings.rootNote - 69) / 12.0);
        const auto isNear = [](double hz, double expected) { return std::abs(hz / expected - 1.0) < 1.0e-9; };
        const bool isTuned = isNear(core::trackedFrequencyHz(core::kBaseKey, settings), rootHz)
            && isNear(core::trackedFrequencyHz(core::kBaseKey - 12, settings), rootHz / 2.0)
            && isNear(core::trackedFrequencyHz(core::kBaseKey + 5, settings), rootHz * std::exp2(5.0 / 12.0));
        if (!isTuned || play(settings, core::kBaseKey) != play(settings, core::kBaseKey, true)) wrong.add(preset.name);
    });
    CHECK(wrong.joinIntoString(", ") == "");
}

TEST_CASE("Presets play at one comfortable level", "[presets][audio]") {
    CHECK(misses([](const Take& take) { return std::max(probe::peak(take.left), probe::peak(take.right)); },
                 [](float peak) { return peak > 0.42f && peak < 0.9f; }) == "");
}

TEST_CASE("Presets do not lean on the limiter", "[presets][audio]") {
    CHECK(misses(&Take::limiterDb, [](float db) { return db < 0.5f; }) == "");
}

TEST_CASE("Presets carry no DC", "[presets][audio]") {
    CHECK(misses([](const Take& take) { return std::abs(std::accumulate(take.left.begin(), take.left.end(), 0.0f) / static_cast<float>(take.left.size())); },
                 [](float offset) { return offset < 0.0015f; }) == "");
}

TEST_CASE("A drum is over before the next beat and a bell before the beat after", "[presets][audio]") {
    // One beat at 140 BPM.
    constexpr float kBeatMs = 428.0f;
    CHECK(misses([](const Take& take) { return tailMs(take) / (take.drum == core::VoiceMode::bell ? 2.0f : 1.0f); },
                 [](float ms) { return ms > 40.0f && ms < kBeatMs; }) == "");
}

TEST_CASE("Every snare rings longer than every rim", "[presets][audio]") {
    std::map<core::VoiceMode, std::vector<float>> tails;
    std::ranges::for_each(takes(), [&](const Take& take) { tails[take.drum].push_back(tailMs(take)); });
    REQUIRE(tails[core::VoiceMode::snare].size() >= 14);
    REQUIRE(tails[core::VoiceMode::rim].size() >= 14);
    CHECK(std::ranges::min(tails[core::VoiceMode::snare]) > std::ranges::max(tails[core::VoiceMode::rim]));
}

TEST_CASE("Toms and bells sound at their Root", "[presets][audio]") {
    CHECK(misses([](const Take& take) {
        const bool isPitched = take.drum == core::VoiceMode::tom || take.drum == core::VoiceMode::bell;
        if (!isPitched) return 1.0f;
        // Five semitones off to each side, after the dive.
        const auto ring = probe::slice(take.left, 150.0, 150.0, kRate);
        const float beside = std::max(probe::toneLevel(ring, take.rootHz * 0.749, kRate), probe::toneLevel(ring, take.rootHz * 1.335, kRate));
        return probe::toneLevel(ring, take.rootHz, kRate) / (4.0f * beside);
    }, [](float clarity) { return clarity >= 1.0f; }) == "");
}

TEST_CASE("No two presets of one drum sound alike on the same key", "[presets][audio]") {
    std::vector<std::vector<float>> prints;
    std::ranges::transform(takes(), std::back_inserter(prints), [](const Take& take) { return fingerprint(take.onSameKey); });
    juce::StringArray twins;
    std::ranges::for_each(std::views::iota(size_t{ 0 }, prints.size()), [&](size_t first) {
        std::ranges::for_each(std::views::iota(first + 1, prints.size()), [&](size_t second) {
            const float difference = distance(prints[first], prints[second]);
            const bool isSameDrum = takes()[first].drum == takes()[second].drum;
            if (isSameDrum && difference < 2.5f) twins.add(takes()[first].name + " = " + takes()[second].name + " " + juce::String(difference, 2));
        });
    });
    CHECK(twins.joinIntoString(", ") == "");
}
