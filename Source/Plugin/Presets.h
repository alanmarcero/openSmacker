#pragma once

#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <utility>
#include <vector>

namespace opensmacker::presets {

struct FactoryPreset {
    const char* name;
    // A sound parameter that is not here loads at its default.
    std::vector<std::pair<const char*, float>> values;
};

[[nodiscard]] const std::vector<FactoryPreset>& factoryPresets();
[[nodiscard]] std::vector<juce::String> factoryNames();

// How the user plays the drum, such as Roll and Tempo.
[[nodiscard]] bool isPlayingSetup(const juce::String& id);

// Leaves the playing setup and protected parameters alone.
void apply(const FactoryPreset& preset, juce::AudioProcessorValueTreeState& state, const std::function<bool(const juce::String& id)>& isProtected);

} // namespace opensmacker::presets
