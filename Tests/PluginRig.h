#pragma once

// The tests compare exact values on purpose.
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wfloat-equal"
#endif

#include "Parameters.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <iterator>
#include <juce_audio_processors/juce_audio_processors.h>
#include <vector>

namespace opensmacker::test {

// The parameters without the plugin around them.
struct ParameterRig {
    juce::ScopedJuceInitialiser_GUI gui;
    juce::AudioProcessorGraph host;
    juce::AudioProcessorValueTreeState state{ host, nullptr, "PARAMETERS", params::createParameterLayout() };
};

[[nodiscard]] inline std::vector<juce::RangedAudioParameter*> rangedParameters(const juce::AudioProcessor& processor) {
    std::vector<juce::RangedAudioParameter*> result;
    std::ranges::transform(processor.getParameters(), std::back_inserter(result),
                           [](juce::AudioProcessorParameter* parameter) { return dynamic_cast<juce::RangedAudioParameter*>(parameter); });
    return result;
}

[[nodiscard]] inline juce::RangedAudioParameter& parameterIn(juce::AudioProcessorValueTreeState& state, const juce::String& id) {
    auto* parameter = state.getParameter(id);
    INFO(id);
    REQUIRE(parameter != nullptr);
    return *parameter;
}

inline void setValue(juce::AudioProcessorValueTreeState& state, const juce::String& id, float value) {
    auto& parameter = parameterIn(state, id);
    parameter.setValueNotifyingHost(parameter.convertTo0to1(value));
}

[[nodiscard]] inline float hostValue(juce::AudioProcessorValueTreeState& state, const juce::String& id) {
    auto& parameter = parameterIn(state, id);
    return parameter.convertFrom0to1(parameter.getValue());
}

[[nodiscard]] inline core::EngineSettings engineSettings(juce::AudioProcessorValueTreeState& state) {
    core::EngineSettings settings;
    std::ranges::for_each(params::engineBindings(), [&](const params::Binding& binding) { binding.apply(settings, hostValue(state, binding.id)); });
    return settings;
}

struct TimedMessage {
    juce::MidiMessage message;
    int sample = 0;
};

[[nodiscard]] inline juce::File fixture(const juce::String& name) { return juce::File(OPENSMACKER_FIXTURES).getChildFile(name); }

[[nodiscard]] inline juce::MemoryBlock fixtureData(const juce::String& name) {
    juce::MemoryBlock data;
    REQUIRE(fixture(name).loadFileAsData(data));
    return data;
}

// From the real v2.9.0 build: the values at five even host positions, and the default.
struct LegacyParameter {
    juce::String id;
    std::array<float, 5> mapping{};
    float initial = 0.0f;
};

[[nodiscard]] inline std::vector<LegacyParameter> legacyParameters() {
    juce::StringArray lines;
    fixture("v2-parameters.txt").readLines(lines);
    lines.removeEmptyStrings();
    std::vector<LegacyParameter> result;
    std::ranges::transform(lines, std::back_inserter(result), [](const juce::String& line) {
        const auto words = juce::StringArray::fromTokens(line, " ", {});
        LegacyParameter parameter{ .id = words[0], .initial = words[6].getFloatValue() };
        std::ranges::transform(words.begin() + 1, words.begin() + 6, parameter.mapping.begin(), std::identity{}, &juce::String::getFloatValue);
        return parameter;
    });
    return result;
}

[[nodiscard]] inline float savedValue(const juce::ValueTree& sound, const juce::String& id) {
    const auto saved = sound.getChildWithProperty("id", id);
    INFO(id);
    REQUIRE(saved.isValid());
    return saved["value"];
}

} // namespace opensmacker::test
