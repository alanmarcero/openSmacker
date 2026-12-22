#include "SoundState.h"

#include "ParameterRouting.h"
#include "Parameters.h"
#include "Presets.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <juce_audio_formats/juce_audio_formats.h>
#include <map>
#include <memory>
#include <ranges>
#include <vector>

namespace opensmacker::state {
namespace {

// Only sounds from v3 or later have this property.
constexpr const char* kVersionProperty = "stateVersion";
constexpr const char* kFrozenTree = "FrozenHit";
constexpr float kLoudestSample = 8.0f;

// v2 played every sound around A4.
constexpr float kV2Root = 69.0f;
// v2 layers ran at twice the level of v3 layers.
constexpr float kV2LayerDb = 6.0206f;
constexpr int kV2BankChannels = 32;
constexpr int kV2ChannelsPerDrum = 8;

struct NamedValue {
    const char* id;
    float value;
};

struct Rename {
    const char* from;
    const char* to;
};

// The v2 defaults that differ from v3 or that the conversion reads.
constexpr std::array<NamedValue, 32> kV2Defaults{ {
    { "voice_mode", 0.0f }, { "tone_level", 0.85f }, { "noise_level", 0.8f }, { "click_level", 0.5f },
    { "tone_decay", 180.0f }, { "tone_pitch_env", 12.0f }, { "tone_pitch_decay", 22.0f },
    { "noise_attack", 0.0f }, { "noise_hold", 2.0f }, { "noise_decay", 210.0f }, { "noise_curve", -0.35f },
    { "noise_stereo_width", 1.15f }, { "click_freq", 3800.0f },
    { "amp_attack", 0.35f }, { "amp_decay", 72.0f }, { "amp_sustain", 0.7f }, { "amp_release", 180.0f },
    { "dist_drive", 0.14f }, { "dist_mix", 0.22f }, { "comp_makeup", 3.0f }, { "comp_mix", 1.0f },
    { "reverb_decay", 480.0f }, { "reverb_damp", 0.38f }, { "reverb_gate", 180.0f }, { "reverb_mix", 0.32f }, { "reverse_mix", 0.5f },
    { "output_gain", 0.0f }, { "limiter_ceiling", -0.3f }, { "preset", 0.0f },
    { "midi_cc_body", 20.0f }, { "midi_cc_wire", 21.0f }, { "midi_cc_transient", 22.0f }
} };

// Where the lock and the controller of a renamed v2 parameter go.
constexpr std::array<Rename, 12> kRenames{ {
    { "tone_decay", params::kBodyDecay }, { "noise_decay", params::kWireDecay }, { "noise_curve", params::kWireShape },
    { "tone_pitch_env", params::kSweepOctaves }, { "tone_pitch_decay", params::kSweepMs }, { "click_freq", params::kClickHz },
    { "amp_attack", params::kAmpAttack }, { "amp_decay", params::kAmpDecay }, { "amp_release", params::kAmpRelease },
    { "output_gain", params::kOutput }, { "limiter_ceiling", params::kCeiling }, { "reverb_gate", params::kReverbGate }
} };

constexpr std::array<Rename, 3> kLayerControllers{ {
    { "midi_cc_body", params::kBodyLevel }, { "midi_cc_wire", params::kWireLevel }, { "midi_cc_transient", params::kClickLevel }
} };

// By parameter ID.
using Values = std::map<juce::String, float>;

struct Fall {
    float ms;
    float shape;
};

// A v3 fall with the slope of a v2 exponential, cut at the limit.
Fall fallWith(float dropPerMs, float longestMs) {
    const float ms = std::min(6.0f / dropPerMs, longestMs);
    return { ms, 0.5f * std::log2(ms * dropPerMs) - 1.0f };
}

std::vector<NamedValue> convertedValues(const Values& v2) {
    // A second envelope shaped the whole v2 hit, which ended with its longest layer.
    const float bodyDecay = v2.at("tone_decay");
    const float wireDecay = v2.at("noise_decay");
    const float wireStart = v2.at("noise_attack") + v2.at("noise_hold");
    const float hitMs = std::max({ 32.0f, bodyDecay, wireStart + wireDecay });
    const float hitDrop = 1.0f / std::max(12.0f, std::max(8.0f, v2.at("amp_decay")) * std::lerp(0.62f, 1.25f, v2.at("amp_sustain")));

    // Each v2 drum rang for a share of Body decay, up to a limit.
    struct Shell {
        float share;
        float longestMs;
    };
    constexpr std::array<Shell, 4> shells{ { { 0.48f, 160.0f }, { 0.58f, 280.0f }, { 0.95f, 1140.0f }, { 0.42f, 55.0f } } };
    const auto& shell = shells[static_cast<size_t>(std::clamp(static_cast<int>(v2.at("voice_mode")), 0, 3))];
    const Fall body = fallWith(1.0f / std::min(bodyDecay * shell.share, shell.longestMs) + hitDrop, hitMs);

    // A negative v2 curve fell faster. A positive one was mixed with a straight line that ended after the decay time.
    const float curve = v2.at("noise_curve");
    const float straightness = std::max(0.0f, curve);
    const float steepness = 2.4f + 2.2f * std::max(0.0f, -curve);
    const Fall wires = fallWith(std::lerp(steepness, 1.0f, straightness) / wireDecay + hitDrop, std::lerp(hitMs - wireStart, wireDecay, straightness));

    // 58% of the v2 sweep was a snap that lasted longer than any v3 snap.
    const float sweepOctaves = std::max(0.0f, v2.at("tone_pitch_env")) / 12.0f;
    const Fall sweep = fallWith(1.0f / std::clamp(1.15f * v2.at("tone_pitch_decay"), 5.0f, 140.0f), 400.0f);

    return {
        { params::kRootNote, kV2Root },
        { params::kBodyDecay, body.ms },
        { params::kBodyShape, body.shape },
        { params::kWireDecay, wires.ms },
        { params::kWireShape, wires.shape },
        { params::kSnapOctaves, 0.58f * sweepOctaves },
        { params::kSnapMs, 12.0f },
        { params::kSweepOctaves, 0.42f * sweepOctaves },
        { params::kSweepMs, sweep.ms },
        { params::kSweepShape, sweep.shape },
        { params::kClickHz, v2.at("click_freq") },
        { params::kAmpAttack, v2.at("amp_attack") },
        { params::kAmpDecay, v2.at("amp_decay") },
        { params::kAmpRelease, v2.at("amp_release") },
        { params::kReverbGate, v2.at("reverb_gate") },
        { params::kOutput, v2.at("output_gain") + kV2LayerDb },
        { params::kCeiling, v2.at("limiter_ceiling") }
    };
}

juce::ValueTree convertedRouting(const juce::ValueTree& v2, const Values& values) {
    juce::ValueTree routing(ParameterRouting::kStateTree);
    const auto set = [&routing](const juce::String& v2Id, const char* property, const juce::var& value) {
        const auto renamed = std::ranges::find_if(kRenames, [&v2Id](const Rename& entry) { return v2Id == entry.from; });
        juce::String id = v2Id;
        if (renamed != kRenames.end()) id = renamed->to;
        auto entry = routing.getChildWithProperty("id", id);
        if (!entry.isValid()) {
            entry = juce::ValueTree("Parameter", { { "id", id } });
            routing.appendChild(entry, nullptr);
        }
        entry.setProperty(property, value, nullptr);
    };

    // Controller 0 was Off for a v2 layer.
    std::ranges::for_each(kLayerControllers, [&](const Rename& layer) {
        const int cc = static_cast<int>(values.at(layer.from));
        if (cc > 0) set(layer.to, "cc", cc);
    });
    const auto mappings = v2.getChildWithName("MidiCcMappings");
    std::ranges::for_each(std::views::iota(0, mappings.getNumChildren()), [&](int index) {
        const auto mapping = mappings.getChild(index);
        set(mapping["id"].toString(), "cc", mapping["cc"]);
    });
    const auto locked = juce::StringArray::fromTokens(v2["locked_params"].toString(), ",", {});
    std::ranges::for_each(locked, [&](const juce::String& id) { set(id, "locked", true); });
    return routing;
}

// v2 saved all four drums with the layer levels in the audio. v3 keeps one and applies the levels on playback.
std::shared_ptr<const core::FrozenHit> convertedHit(const juce::ValueTree& v2, const Values& values) {
    juce::MemoryBlock bank;
    if (!bank.fromBase64Encoding(v2["locked_wav_bank"].toString())) return nullptr;
    const std::unique_ptr<juce::AudioFormatReader> reader(
        juce::WavAudioFormat().createReaderFor(new juce::MemoryInputStream(bank, false), true));
    if (reader == nullptr || reader->numChannels != kV2BankChannels) return nullptr;
    // A damaged header can promise more audio than there is.
    const auto frames = static_cast<size_t>(std::max<juce::int64>(0, reader->lengthInSamples));
    if (frames > bank.getSize() / (kV2BankChannels * sizeof(float))) return nullptr;
    juce::AudioBuffer<float> channels(kV2BankChannels, static_cast<int>(frames));
    reader->read(&channels, 0, channels.getNumSamples(), 0, true, true);

    const std::array<float, core::kNumLayers> levels{ values.at(params::kBodyLevel), values.at(params::kWireLevel), values.at(params::kClickLevel) };
    const int firstStem = std::clamp(static_cast<int>(values.at("voice_mode")), 0, 3) * kV2ChannelsPerDrum + 2;
    auto hit = std::make_shared<core::FrozenHit>();
    hit->sampleRate = reader->sampleRate;
    std::ranges::for_each(std::views::iota(size_t{ 0 }, hit->stems.size()), [&](size_t index) {
        const float level = levels[index / 2];
        const float gain = level > 0.0f ? 1.0f / level : 0.0f;
        const auto* samples = channels.getReadPointer(firstStem + static_cast<int>(index));
        std::ranges::transform(samples, samples + frames, std::back_inserter(hit->stems[index]), [gain](float sample) { return gain * sample; });
    });
    return hit;
}

std::shared_ptr<const core::FrozenHit> savedHit(const juce::ValueTree& sound) {
    const auto saved = sound.getChildWithName(kFrozenTree);
    const auto* samples = saved["samples"].getBinaryData();
    const double rate = saved["rate"];
    const bool isUsableRate = rate >= 8000.0 && rate <= 384000.0;
    if (samples == nullptr || samples->isEmpty() || !isUsableRate) return nullptr;
    const size_t stemBytes = samples->getSize() / core::kNumStems;
    if (stemBytes * core::kNumStems != samples->getSize() || stemBytes % sizeof(float) != 0) return nullptr;

    auto hit = std::make_shared<core::FrozenHit>();
    hit->sampleRate = rate;
    std::ranges::for_each(std::views::iota(size_t{ 0 }, hit->stems.size()), [&](size_t index) {
        auto& stem = hit->stems[index];
        stem.resize(stemBytes / sizeof(float));
        std::memcpy(stem.data(), static_cast<const char*>(samples->getData()) + index * stemBytes, stemBytes);
        // One sample that is not a number would silence the reverb for good.
        std::ranges::transform(stem, stem.begin(), [](float sample) { return std::clamp(dsp::finiteOr(sample), -kLoudestSample, kLoudestSample); });
    });
    return hit;
}

juce::ValueTree convertedFromV2(const juce::ValueTree& v2) {
    auto sound = v2.createCopy();
    const auto add = [&sound](const NamedValue& entry) {
        sound.appendChild(juce::ValueTree("PARAM", { { "id", entry.id }, { "value", entry.value } }), nullptr);
    };
    // The first entry of a parameter counts, so a default never replaces a saved value.
    std::ranges::for_each(kV2Defaults, add);
    Values values;
    std::ranges::for_each(std::views::iota(0, sound.getNumChildren()), [&](int index) {
        const auto parameter = sound.getChild(index);
        values.try_emplace(parameter["id"].toString(), dsp::finiteOr<float>(parameter["value"]));
    });
    std::ranges::for_each(convertedValues(values), add);
    sound.appendChild(convertedRouting(v2, values), nullptr);

    const bool isFactorySound = static_cast<int>(v2["factoryBank"]) == 2 && !static_cast<bool>(v2["customSound"]);
    // The v3 preset with this name sounds different, so the sound counts as edited.
    writeContext(sound, { .program = static_cast<int>(values.at("preset")),
                          .custom = !isFactorySound,
                          .presetName = v2["presetName"].toString(),
                          .edited = true,
                          .attachment = convertedHit(v2, values) });

    const int slot = v2["abActive"];
    const auto other = v2[slot == 0 ? "abSlot1" : "abSlot0"].toString();
    const auto otherSound = read(other.toRawUTF8(), other.getNumBytesAsUTF8());
    sound.setProperty("abSlot", slot, nullptr);
    if (otherSound.isValid()) sound.setProperty("abOther", encode(otherSound), nullptr);
    return sound;
}

} // namespace

juce::MemoryBlock encode(const juce::ValueTree& sound) {
    juce::MemoryBlock data;
    if (const auto xml = sound.createXml()) juce::AudioProcessor::copyXmlToBinary(*xml, data);
    return data;
}

juce::ValueTree read(const void* data, size_t size) {
    auto xml = juce::AudioProcessor::getXmlFromBinary(data, static_cast<int>(size));
    // v2 wrote presets and compare slots as plain XML.
    if (xml == nullptr) xml = juce::parseXML(juce::String::fromUTF8(static_cast<const char*>(data), static_cast<int>(size)));
    if (xml == nullptr || !xml->hasTagName(kSoundTree)) return {};
    const auto sound = juce::ValueTree::fromXml(*xml);
    if (sound.hasProperty(kVersionProperty)) return sound;
    return convertedFromV2(sound);
}

void writeContext(juce::ValueTree& sound, const suite::EditContext& context) {
    sound.setProperty(kVersionProperty, 3, nullptr);
    sound.setProperty("program", context.program, nullptr);
    sound.setProperty("programCustom", context.custom, nullptr);
    sound.setProperty("presetName", context.presetName, nullptr);
    sound.setProperty("presetEdited", context.edited, nullptr);
    const auto hit = std::static_pointer_cast<const core::FrozenHit>(context.attachment);
    if (hit == nullptr) return;
    juce::MemoryBlock samples;
    std::ranges::for_each(hit->stems, [&samples](const std::vector<float>& stem) { samples.append(stem.data(), stem.size() * sizeof(float)); });
    sound.appendChild(juce::ValueTree(kFrozenTree, { { "rate", hit->sampleRate }, { "samples", samples } }), nullptr);
}

suite::EditContext readContext(const juce::ValueTree& sound) {
    const auto& factory = presets::factoryPresets();
    suite::EditContext context{ .program = std::clamp(static_cast<int>(sound["program"]), 0, static_cast<int>(factory.size()) - 1),
                                .custom = sound["programCustom"],
                                .presetName = sound["presetName"].toString(),
                                .edited = sound["presetEdited"],
                                .attachment = savedHit(sound) };
    if (context.custom) return context;

    // A project from a later release can name a preset that this one does not have.
    if (context.presetName.isEmpty()) context.presetName = factory[static_cast<size_t>(context.program)].name;
    const auto preset = std::ranges::find_if(factory, [&context](const presets::FactoryPreset& entry) { return context.presetName == entry.name; });
    context.custom = preset == factory.end();
    if (!context.custom) context.program = static_cast<int>(preset - factory.begin());
    return context;
}

} // namespace opensmacker::state
