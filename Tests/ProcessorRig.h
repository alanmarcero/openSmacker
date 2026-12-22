#pragma once

#include "PluginProcessor.h"
#include "PluginRig.h"

namespace opensmacker::test {

constexpr double kRate = 48000.0;

// What a test does not set stays unknown, as in some hosts.
struct TestPlayHead final : juce::AudioPlayHead {
    juce::Optional<PositionInfo> getPosition() const override { return position; }
    PositionInfo position;
};

// With its own user folder, so that no test touches the presets on this computer.
struct ProcessorRig {
    ProcessorRig() {
        processor.patchBanks().manager().setDatabaseFile(folder.getChildFile("patch-db.json"));
        processor.setRateAndBufferSizeDetails(kRate, 512);
        processor.prepareToPlay(kRate, 512);
    }
    ~ProcessorRig() {
        processor.setPlayHead(nullptr);
        folder.deleteRecursively();
    }

    juce::AudioBuffer<float> play(int samples, const std::vector<TimedMessage>& messages = {}, int channels = 2) {
        juce::AudioBuffer<float> audio(channels, samples);
        juce::MidiBuffer midi;
        std::ranges::for_each(messages, [&midi](const TimedMessage& timed) { midi.addEvent(timed.message, timed.sample); });
        processor.processBlock(audio, midi);
        return audio;
    }

    void startHost(double ppq, double bpm = 120.0) {
        host.position.setPpqPosition(ppq);
        host.position.setBpm(bpm);
        host.position.setIsPlaying(true);
        processor.setPlayHead(&host);
    }

    void set(const juce::String& id, float value) { setValue(processor.parameters, id, value); }
    [[nodiscard]] float value(const juce::String& id) { return hostValue(processor.parameters, id); }

    [[nodiscard]] juce::MemoryBlock save() {
        juce::MemoryBlock data;
        processor.getStateInformation(data);
        return data;
    }
    void load(const juce::MemoryBlock& data) { processor.setStateInformation(data.getData(), static_cast<int>(data.getSize())); }

    // Plain enough to measure pitch, level and length.
    void makeTom() {
        processor.initPatch();
        set(params::kVoiceMode, 1.0f);
        set(params::kWireLevel, 0.0f);
        set(params::kClickLevel, 0.0f);
        set(params::kSweepOctaves, 0.0f);
        set(params::kSnapOctaves, 0.0f);
        set(params::kBodyDecay, 1200.0f);
    }

    juce::ScopedJuceInitialiser_GUI gui;
    juce::File folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("openSmacker-test-" + juce::Uuid().toString());
    TestPlayHead host;
    OpenSmackerProcessor processor{ folder };
};

[[nodiscard]] inline std::vector<float> hostValues(const juce::AudioProcessor& processor) {
    std::vector<float> values;
    std::ranges::transform(processor.getParameters(), std::back_inserter(values), &juce::AudioProcessorParameter::getValue);
    return values;
}

[[nodiscard]] inline juce::MidiMessage noteOn(int note, float velocity = 1.0f) { return juce::MidiMessage::noteOn(1, note, velocity); }
[[nodiscard]] inline juce::MidiMessage controller(int cc, int value) { return juce::MidiMessage::controllerEvent(1, cc, value); }

} // namespace opensmacker::test
