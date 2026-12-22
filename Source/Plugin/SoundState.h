#pragma once

#include "suite/ParameterUndo.h"

#include <juce_audio_processors/juce_audio_processors.h>

// The saved form of projects, presets and compare slots.
namespace opensmacker::state {

inline constexpr const char* kSoundTree = "PARAMETERS";

[[nodiscard]] juce::MemoryBlock encode(const juce::ValueTree& sound);

// Converts sounds from before v3. Invalid when the data holds no sound.
[[nodiscard]] juce::ValueTree read(const void* data, size_t size);

// The name, the program and the frozen hit. The attachment is a core::FrozenHit.
void writeContext(juce::ValueTree& sound, const suite::EditContext& context);
[[nodiscard]] suite::EditContext readContext(const juce::ValueTree& sound);

} // namespace opensmacker::state
