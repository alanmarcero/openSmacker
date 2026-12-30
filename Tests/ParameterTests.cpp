#include "ParameterRouting.h"
#include "PluginRig.h"

#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <ranges>
#include <set>

using namespace opensmacker;
using namespace opensmacker::test;
using Catch::Matchers::WithinAbs;

namespace {

[[nodiscard]] float typed(const char* id, const juce::String& text) {
    ParameterRig rig;
    auto& parameter = parameterIn(rig.state, id);
    return parameter.convertFrom0to1(parameter.getValueForText(text));
}

[[nodiscard]] juce::String shown(const char* id, float value) {
    ParameterRig rig;
    const auto& parameter = parameterIn(rig.state, id);
    return parameter.getText(parameter.convertTo0to1(value), 64);
}

[[nodiscard]] std::vector<LegacyParameter> keptParameters(const ParameterRig& rig) {
    auto legacy = legacyParameters();
    std::erase_if(legacy, [&](const LegacyParameter& old) { return rig.state.getParameter(old.id) == nullptr; });
    return legacy;
}

// Every field that a parameter can drive, in a fixed order.
[[nodiscard]] std::vector<double> fingerprint(const core::EngineSettings& settings) {
    const auto& voice = settings.voice;
    const auto& effects = settings.effects;
    std::vector<double> fields{
        static_cast<double>(voice.mode), static_cast<double>(voice.bodyCharacter), voice.bodyScoopDb, voice.preShiftMs,
        voice.sweepOctaves, voice.sweepMs, voice.sweepShape, voice.snapOctaves, voice.snapMs, voice.ring,
        voice.bodyDecayMs, voice.bodyShape, static_cast<double>(voice.wireType), voice.wireAttackMs, voice.wireHoldMs, voice.wireDecayMs,
        voice.wireShape, voice.wireTension, voice.wireWidth, static_cast<double>(voice.strikeType), voice.strikeHz, voice.strikeMs,
        voice.punch, voice.ampAttackMs, voice.ampDecayMs, voice.ampSustain, voice.ampReleaseMs, static_cast<double>(settings.rootNote),
        settings.keyTracking, static_cast<double>(settings.flam.strokes), settings.flam.spreadMs, settings.flam.decayMs, settings.flam.jitter,
        settings.flam.width, settings.flam.level, static_cast<double>(settings.roll.isEnabled), settings.roll.stepBeats,
        settings.roll.probability, settings.roll.velocity, settings.roll.accentVelocity, static_cast<double>(settings.roll.accentEvery),
        static_cast<double>(settings.holdNotes), static_cast<double>(settings.monoMode), settings.midiVolume, settings.midiExpression,
        settings.midiBrightness, static_cast<double>(effects.drive.type), effects.drive.drive, effects.drive.tone, effects.drive.mix,
        effects.stereoWidth, effects.compressor.thresholdDb, effects.compressor.ratio, effects.compressor.attackMs,
        effects.compressor.releaseMs, effects.compressor.makeupDb, effects.compressor.mix, effects.echoMix, effects.reverb.size,
        effects.reverb.decayMs, effects.reverb.damp, effects.reverb.gateMs, effects.reverb.mix, effects.eq.lowHz, effects.eq.lowDb,
        effects.eq.midHz, effects.eq.midDb, effects.eq.highHz, effects.eq.highDb, effects.outputGain,
        static_cast<double>(effects.limiterEnabled), effects.ceiling, static_cast<double>(effects.reverseMode), effects.reverseMix,
        static_cast<double>(effects.reverseEnabled)
    };
    std::ranges::for_each(settings.layers, [&fields](const core::LayerSettings& layer) {
        fields.insert(fields.end(), { layer.level, layer.highPassHz, layer.lowPassHz, layer.velocityDepth, layer.pressureDepth });
    });
    return fields;
}

struct RoutingRig : ParameterRig {
    ParameterRouting routing{ state };
};

// The items of a submenu come right after its title.
[[nodiscard]] std::vector<juce::PopupMenu::Item> itemsOf(const juce::PopupMenu& menu, bool withSubmenus = true) {
    std::vector<juce::PopupMenu::Item> items;
    juce::PopupMenu::MenuItemIterator iterator(menu, withSubmenus);
    while (iterator.next()) items.push_back(iterator.getItem());
    return items;
}

[[nodiscard]] juce::PopupMenu::Item itemNamed(const juce::PopupMenu& menu, const juce::String& name) {
    const auto items = itemsOf(menu);
    const auto found = std::ranges::find(items, name, &juce::PopupMenu::Item::text);
    INFO(name);
    REQUIRE(found != items.end());
    return *found;
}

[[nodiscard]] std::vector<juce::String> valuesInMenu(const RoutingRig& rig, const char* id) {
    std::vector<juce::String> names;
    std::ranges::transform(itemsOf(*itemNamed(rig.routing.menu(id), "Value").subMenu), std::back_inserter(names), &juce::PopupMenu::Item::text);
    return names;
}

struct ProjectListener final : juce::AudioProcessorListener {
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& details) override {
        if (details.nonParameterStateChanged) ++projectChanges;
    }
    int projectChanges = 0;
};

} // namespace

TEST_CASE("A parameter kept from v2 maps every host position to the same value", "[parameters][legacy]") {
    ParameterRig rig;
    const auto kept = keptParameters(rig);
    juce::StringArray changed;
    std::ranges::for_each(kept, [&](const LegacyParameter& old) {
        const auto& parameter = parameterIn(rig.state, old.id);
        const bool isSame = std::ranges::all_of(std::views::iota(0, 5), [&](int step) {
            const float before = old.mapping[static_cast<size_t>(step)];
            return std::abs(parameter.convertFrom0to1(static_cast<float>(step) * 0.25f) - before) <= 0.0002f + 1.0e-5f * std::abs(before);
        });
        if (!isSame) changed.add(old.id);
    });
    // Wire Source kept its four v2 indices and appended two new choices.
    CHECK(kept.size() == 64);
    CHECK(changed.joinIntoString(", ") == params::kWireType);
}

TEST_CASE("Audio Units see parameters that v3 added as newer than the kept ones", "[parameters][legacy]") {
    ParameterRig rig;
    const auto kept = keptParameters(rig);
    juce::StringArray wrong;
    std::ranges::for_each(rangedParameters(rig.host), [&](const juce::RangedAudioParameter* parameter) {
        const bool isKept = std::ranges::any_of(kept, [&](const LegacyParameter& old) { return old.id == parameter->paramID; });
        if (parameter->getVersionHint() != (isKept ? 1 : 3)) wrong.add(parameter->paramID);
    });
    CHECK(wrong.joinIntoString(", ") == "");
}

TEST_CASE("Every parameter reads back the text it shows", "[parameters]") {
    ParameterRig rig;
    juce::StringArray wrong;
    std::ranges::for_each(rangedParameters(rig.host), [&](const juce::RangedAudioParameter* parameter) {
        const bool isStable = std::ranges::all_of(std::views::iota(0, 41), [parameter](int step) {
            const auto shown = parameter->getText(static_cast<float>(step) / 40.0f, 64);
            return parameter->getText(parameter->getValueForText(shown), 64) == shown;
        });
        if (!isStable) wrong.add(parameter->paramID);
    });
    CHECK(wrong.joinIntoString(", ") == "");
}

TEST_CASE("A new instance starts at the value that Reset to default gives", "[parameters]") {
    ParameterRig rig;
    juce::StringArray wrong;
    std::ranges::for_each(rangedParameters(rig.host), [&](const juce::RangedAudioParameter* parameter) {
        const float first = rig.state.getRawParameterValue(parameter->paramID)->load();
        const float reset = parameter->convertFrom0to1(parameter->getDefaultValue());
        if (std::abs(first - reset) > 1.0e-4f * std::max(1.0f, std::abs(reset))) wrong.add(parameter->paramID);
    });
    CHECK(wrong.joinIntoString(", ") == "");
}

TEST_CASE("Values show their sign and never a rounded number in the wrong unit", "[parameters]") {
    CHECK(shown(params::kBodyShape, 0.35f) == "+35%");
    CHECK(shown(params::kBodyShape, -0.35f) == "-35%");
    CHECK(shown(params::kOutput, 3.0f) == "+3.0 dB");
    CHECK(shown(params::kOutput, -0.04f) == "0.0 dB");
    CHECK(shown(params::kBodyDecay, 999.6f) == "1.00 s");
    CHECK(shown(params::kClickHz, 999.6f) == "1.00 kHz");
}

TEST_CASE("Typed frequencies accept a k for kilohertz", "[parameters]") {
    CHECK_THAT(typed(params::kClickHz, "3.2k"), WithinAbs(3200.0, 1.0));
    CHECK_THAT(typed(params::kClickHz, "900 Hz"), WithinAbs(900.0, 1.0));
}

TEST_CASE("Typed times accept seconds, milliseconds or a plain number", "[parameters]") {
    CHECK_THAT(typed(params::kBodyDecay, "1.2 s"), WithinAbs(1200.0, 1.0));
    CHECK_THAT(typed(params::kBodyDecay, "250 ms"), WithinAbs(250.0, 1.0));
    CHECK_THAT(typed(params::kBodyDecay, "90"), WithinAbs(90.0, 1.0));
}

TEST_CASE("Typed percentages work with and without the sign", "[parameters]") {
    CHECK_THAT(typed(params::kBodyLevel, "50"), WithinAbs(0.5, 0.001));
    CHECK_THAT(typed(params::kBodyLevel, "50%"), WithinAbs(0.5, 0.001));
}

TEST_CASE("Off opens a filter all the way", "[parameters]") {
    CHECK_THAT(typed(params::kWireHighPass, "off"), WithinAbs(20.0, 0.1));
    CHECK_THAT(typed(params::kWireLowPass, "Off"), WithinAbs(20000.0, 1.0));
}

TEST_CASE("Root reads note names, flats and MIDI note numbers", "[parameters]") {
    CHECK(typed(params::kRootNote, "A2") == 57.0f);
    CHECK(typed(params::kRootNote, "Bb1") == 46.0f);
    CHECK(typed(params::kRootNote, "c#3") == 61.0f);
    CHECK(typed(params::kRootNote, "60") == 60.0f);
}

TEST_CASE("An EQ frequency reads note names, flats and Hz", "[parameters][eq]") {
    CHECK_THAT(typed(params::kEqLowFreq, "G#0"), WithinAbs(51.91, 0.01));
    CHECK_THAT(typed(params::kEqLowFreq, "Cb1"), WithinAbs(61.74, 0.01));
    CHECK_THAT(typed(params::kEqLowFreq, "B#0"), WithinAbs(65.41, 0.01));
    CHECK_THAT(typed(params::kEqLowFreq, "BB0"), WithinAbs(58.27, 0.01));
    CHECK_THAT(typed(params::kEqLowFreq, "60 Hz"), WithinAbs(61.74, 0.01));
}

TEST_CASE("Each parameter drives an engine setting of its own", "[parameters][engine]") {
    ParameterRig rig;
    const auto untouched = fingerprint({});
    juce::StringArray wrong;
    std::set<size_t> driven;
    std::ranges::for_each(params::engineBindings(), [&](const params::Binding& binding) {
        const auto& range = parameterIn(rig.state, binding.id).getNormalisableRange();
        core::EngineSettings low;
        core::EngineSettings high;
        binding.apply(low, range.start);
        binding.apply(high, range.end);
        const auto lowFields = fingerprint(low);
        const auto highFields = fingerprint(high);
        const auto moved = std::ranges::mismatch(lowFields, highFields).in1 - lowFields.begin();
        const auto count = std::ranges::count_if(std::views::iota(size_t{ 0 }, lowFields.size()),
                                                 [&](size_t field) { return lowFields[field] != highFields[field] || lowFields[field] != untouched[field]; });
        if (count != 1 || !driven.insert(static_cast<size_t>(moved)).second) wrong.add(binding.id);
    });
    CHECK(wrong.joinIntoString(", ") == "");
    CHECK(driven.size() == untouched.size());
}

TEST_CASE("Only freeze and the clock stay out of the engine settings", "[parameters][engine]") {
    ParameterRig rig;
    juce::StringArray unbound;
    std::ranges::for_each(rangedParameters(rig.host), [&](const juce::RangedAudioParameter* parameter) {
        const bool isBound = std::ranges::any_of(params::engineBindings(), [&](const params::Binding& binding) { return parameter->paramID == binding.id; });
        if (!isBound) unbound.add(parameter->paramID);
    });
    CHECK(unbound.joinIntoString(" ") == "lock_in clock_sync tempo_bpm time_sig");
}

TEST_CASE("Roll rates are eighth, sixteenth and thirty-second notes", "[parameters][engine]") {
    const auto& bindings = params::engineBindings();
    const auto rate = std::ranges::find_if(bindings, [](const params::Binding& binding) { return juce::String(binding.id) == params::kRollRate; });
    REQUIRE(rate != bindings.end());
    core::EngineSettings settings;
    rate->apply(settings, 0.0f);
    CHECK(settings.roll.stepBeats == 0.5);
    rate->apply(settings, 1.0f);
    CHECK(settings.roll.stepBeats == 0.25);
    rate->apply(settings, 2.0f);
    CHECK(settings.roll.stepBeats == 0.125);
}

TEST_CASE("Bar length counts quarter notes for each time signature", "[parameters]") {
    CHECK(params::beatsPerBarForSignature(0) == 4.0);
    CHECK(params::beatsPerBarForSignature(5) == 3.0);
    CHECK(params::beatsPerBarForSignature(6) == 3.5);
    CHECK(params::beatsPerBarForSignature(99) == 6.0);
}

TEST_CASE("An assigned controller changes the sound and leaves the host value alone", "[routing]") {
    RoutingRig rig;
    const auto* playing = rig.routing.effectiveRaw(params::kLimiterEnabled);
    REQUIRE(playing != nullptr);
    rig.routing.assignCc(params::kLimiterEnabled, 35);
    CHECK(rig.routing.applyCc(35, 0));
    CHECK(playing->load() == 0.0f);
    CHECK(rig.routing.isOverridden(params::kLimiterEnabled));
    CHECK(hostValue(rig.state, params::kLimiterEnabled) == 1.0f);
}

TEST_CASE("One controller reaches every parameter that uses it", "[routing]") {
    RoutingRig rig;
    rig.routing.assignCc(params::kAmpEnabled, 35);
    rig.routing.assignCc(params::kClickType, 35);
    rig.routing.applyCc(35, 127);
    CHECK(rig.routing.displayValue(params::kAmpEnabled) == 1.0f);
    CHECK(rig.routing.displayValue(params::kClickType) == 3.0f);
}

TEST_CASE("An unassigned controller changes nothing", "[routing]") {
    RoutingRig rig;
    rig.routing.assignCc(params::kBodyLevel, 35);
    CHECK_FALSE(rig.routing.applyCc(36, 0));
    CHECK_THAT(rig.routing.displayValue(params::kBodyLevel), WithinAbs(0.85, 0.001));
}

TEST_CASE("Host automation takes over from a controller", "[routing]") {
    RoutingRig rig;
    rig.routing.assignCc(params::kBodyLevel, 35);
    rig.routing.applyCc(35, 0);
    setValue(rig.state, params::kBodyLevel, 0.6f);
    CHECK_FALSE(rig.routing.isOverridden(params::kBodyLevel));
    CHECK_THAT(rig.routing.displayValue(params::kBodyLevel), WithinAbs(0.6, 0.001));
}

TEST_CASE("Setting a control back to its host value ends what a controller holds", "[routing]") {
    RoutingRig rig;
    rig.routing.assignCc(params::kBodyLevel, 35);
    rig.routing.applyCc(35, 0);
    setValue(rig.state, params::kBodyLevel, 0.85f);
    CHECK_FALSE(rig.routing.isOverridden(params::kBodyLevel));
    CHECK_THAT(rig.routing.displayValue(params::kBodyLevel), WithinAbs(0.85, 0.001));
}

TEST_CASE("A new controller ends what the last one held", "[routing]") {
    RoutingRig rig;
    rig.routing.assignCc(params::kBodyLevel, 35);
    rig.routing.applyCc(35, 0);
    rig.routing.assignCc(params::kBodyLevel, 36);
    CHECK_FALSE(rig.routing.isOverridden(params::kBodyLevel));
    CHECK_THAT(rig.routing.displayValue(params::kBodyLevel), WithinAbs(0.85, 0.001));
}

TEST_CASE("Clearing the performance returns every parameter to its host value", "[routing]") {
    RoutingRig rig;
    rig.routing.assignCc(params::kBodyLevel, 35);
    rig.routing.applyCc(35, 0);
    rig.routing.clearPerformance();
    CHECK_FALSE(rig.routing.isOverridden(params::kBodyLevel));
    CHECK_THAT(rig.routing.displayValue(params::kBodyLevel), WithinAbs(0.85, 0.001));
}

TEST_CASE("Nothing is assigned or locked in a new instance", "[routing]") {
    RoutingRig rig;
    CHECK(rig.routing.assignedControllers().none());
    CHECK(rig.routing.assignment(params::kBodyLevel) == ParameterRouting::kUnassigned);
    CHECK_FALSE(rig.routing.isLocked(params::kBodyLevel));
}

TEST_CASE("Assigned controllers include those of buttons", "[routing]") {
    RoutingRig rig;
    rig.routing.assignCc(params::kBodyLevel, 35);
    rig.routing.assignCc("panic", 36);
    CHECK(rig.routing.assignedControllers().count() == 2);
    CHECK(rig.routing.assignedControllers()[35]);
    CHECK(rig.routing.assignedControllers()[36]);
}

TEST_CASE("The menu of a control has a lock, MIDI Learn, the controllers, its values and a reset", "[routing][menu]") {
    RoutingRig rig;
    const auto items = itemsOf(rig.routing.menu(params::kVoiceMode), false);
    REQUIRE(items.size() == 5);
    CHECK(items[0].text == "Lock Param");
    CHECK(items[1].text == "MIDI Learn");
    CHECK(items[2].text == "MIDI CC");
    CHECK(items[2].subMenu->getNumItems() == 130);
    CHECK(items[3].text == "Value");
    CHECK(items[3].subMenu->getNumItems() == 4);
    CHECK(items[4].text == "Reset to default");
}

TEST_CASE("The menu of a button has MIDI Learn and the controllers", "[routing][menu]") {
    RoutingRig rig;
    const auto menu = rig.routing.menu("panic");
    CHECK(menu.getNumItems() == 130);
    rig.routing.choose("panic", itemNamed(menu, "CC 36").itemID);
    CHECK(rig.routing.assignment("panic") == 36);
}

TEST_CASE("MIDI Learn binds any control or button to incoming MIDI CC and ignores channel mode CCs", "[routing][midi-learn]") {
    RoutingRig rig;
    ProjectListener listener;
    rig.host.addListener(&listener);

    rig.routing.choose(params::kBodyLevel, itemNamed(rig.routing.menu(params::kBodyLevel), "MIDI Learn").itemID);
    CHECK(rig.routing.isLearning(params::kBodyLevel));
    CHECK(itemNamed(rig.routing.menu(params::kBodyLevel), "Cancel MIDI Learn").isTicked);

    // CC 123 (All Notes Off) must not hijack MIDI Learn.
    CHECK_FALSE(rig.routing.applyCc(123, 0));
    CHECK(rig.routing.isLearning(params::kBodyLevel));
    CHECK(rig.routing.assignment(params::kBodyLevel) == ParameterRouting::kUnassigned);

    // First CC 0-119 binds and applies immediately.
    CHECK(rig.routing.applyCc(74, 127));
    CHECK_FALSE(rig.routing.isLearning());
    CHECK(rig.routing.assignment(params::kBodyLevel) == 74);
    CHECK(rig.routing.flushHostNotification());
    CHECK(listener.projectChanges == 1);

    // MIDI Unlearn appears when assigned and clears the binding.
    rig.routing.choose(params::kBodyLevel, itemNamed(rig.routing.menu(params::kBodyLevel), "MIDI Unlearn (CC 74)").itemID);
    CHECK(rig.routing.assignment(params::kBodyLevel) == ParameterRouting::kUnassigned);
    CHECK(listener.projectChanges == 2);

    // Action buttons also support MIDI Learn.
    rig.routing.choose("panic", itemNamed(rig.routing.menu("panic"), "MIDI Learn").itemID);
    CHECK(rig.routing.isLearning("panic"));
    rig.routing.captureActionCc(22, 127);
    CHECK_FALSE(rig.routing.isLearning());
    CHECK(rig.routing.assignment("panic") == 22);
    CHECK(rig.routing.flushHostNotification());
    CHECK(listener.projectChanges == 3);
    rig.host.removeListener(&listener);
}

TEST_CASE("What is neither a control nor a button has no menu", "[routing][menu]") {
    RoutingRig rig;
    CHECK(rig.routing.menu("viewport").getNumItems() == 0);
}

TEST_CASE("Choosing a controller changes the project once", "[routing][menu]") {
    RoutingRig rig;
    ProjectListener listener;
    rig.host.addListener(&listener);
    const int item = itemNamed(rig.routing.menu(params::kBodyLevel), "CC 35").itemID;
    rig.routing.choose(params::kBodyLevel, item);
    rig.routing.choose(params::kBodyLevel, item);
    rig.routing.choose(params::kBodyLevel, 0);
    rig.host.removeListener(&listener);
    CHECK(rig.routing.assignment(params::kBodyLevel) == 35);
    CHECK(itemNamed(rig.routing.menu(params::kBodyLevel), "CC 35").isTicked);
    CHECK(listener.projectChanges == 1);
}

TEST_CASE("Unassigned in the menu takes the controller away", "[routing][menu]") {
    RoutingRig rig;
    rig.routing.assignCc(params::kBodyLevel, 35);
    rig.routing.choose(params::kBodyLevel, itemNamed(rig.routing.menu(params::kBodyLevel), "Unassigned").itemID);
    CHECK(rig.routing.assignment(params::kBodyLevel) == ParameterRouting::kUnassigned);
}

TEST_CASE("Lock Param turns the lock on and off and changes the project", "[routing][menu]") {
    RoutingRig rig;
    ProjectListener listener;
    rig.host.addListener(&listener);
    const auto item = itemNamed(rig.routing.menu(params::kBodyLevel), "Lock Param");
    CHECK_FALSE(item.isTicked);
    rig.routing.choose(params::kBodyLevel, item.itemID);
    CHECK(rig.routing.isLocked(params::kBodyLevel));
    CHECK(itemNamed(rig.routing.menu(params::kBodyLevel), "Lock Param").isTicked);
    rig.routing.choose(params::kBodyLevel, item.itemID);
    rig.host.removeListener(&listener);
    CHECK_FALSE(rig.routing.isLocked(params::kBodyLevel));
    CHECK(listener.projectChanges == 2);
}

TEST_CASE("Reset to default sets the default and ends what a controller holds", "[routing][menu]") {
    RoutingRig rig;
    setValue(rig.state, params::kBodyLevel, 0.2f);
    rig.routing.assignCc(params::kBodyLevel, 35);
    rig.routing.applyCc(35, 0);
    rig.routing.choose(params::kBodyLevel, itemNamed(rig.routing.menu(params::kBodyLevel), "Reset to default").itemID);
    CHECK_THAT(hostValue(rig.state, params::kBodyLevel), WithinAbs(0.85, 0.001));
    CHECK_THAT(rig.routing.displayValue(params::kBodyLevel), WithinAbs(0.85, 0.001));
}

TEST_CASE("A value from the menu reaches the host", "[routing][menu]") {
    RoutingRig rig;
    CHECK(itemNamed(rig.routing.menu(params::kVoiceMode), "Snare").isTicked);
    rig.routing.choose(params::kVoiceMode, itemNamed(rig.routing.menu(params::kVoiceMode), "Bell").itemID);
    CHECK(hostValue(rig.state, params::kVoiceMode) == 2.0f);
}

TEST_CASE("The values of a dial cover its whole range", "[routing][menu]") {
    RoutingRig rig;
    const auto values = valuesInMenu(rig, params::kBodyLevel);
    REQUIRE(values.size() == 21);
    CHECK(values.front() == "0%");
    CHECK(values[1] == "5%");
    CHECK(values.back() == "100%");
}

TEST_CASE("The values of an EQ frequency are its 25 notes", "[routing][menu][eq]") {
    RoutingRig rig;
    const auto values = valuesInMenu(rig, params::kEqLowFreq);
    REQUIRE(values.size() == 25);
    CHECK(values.front() == "A-1");
    CHECK(values[1] == "A#-1");
    CHECK(values.back() == "A1");
}

TEST_CASE("Every parameter takes a lock and a controller and keeps both in the project", "[routing][state]") {
    RoutingRig source;
    const auto parameters = rangedParameters(source.host);
    std::ranges::for_each(parameters, [&](const juce::RangedAudioParameter* parameter) {
        source.routing.setLocked(parameter->paramID, true);
        source.routing.assignCc(parameter->paramID, parameter->getParameterIndex());
    });
    auto project = source.state.copyState();
    source.routing.writeState(project, true);

    RoutingRig restored;
    restored.routing.restoreState(project, true);
    juce::StringArray lost;
    std::ranges::for_each(parameters, [&](const juce::RangedAudioParameter* parameter) {
        const bool isKept = restored.routing.isLocked(parameter->paramID) && restored.routing.assignment(parameter->paramID) == parameter->getParameterIndex();
        if (!isKept) lost.add(parameter->paramID);
    });
    CHECK(parameters.size() > 90);
    CHECK(lost.joinIntoString(", ") == "");
}

TEST_CASE("A sound without MIDI data leaves the assignments alone", "[routing][state]") {
    RoutingRig source;
    source.routing.assignCc(params::kBodyLevel, 35);
    source.routing.setLocked(params::kBodyLevel, true);
    auto sound = source.state.copyState();
    source.routing.writeState(sound, false);

    RoutingRig target;
    target.routing.assignCc(params::kWireLevel, 40);
    target.routing.assignCc("panic", 41);
    target.routing.restoreState(sound, false);
    CHECK(target.routing.isLocked(params::kBodyLevel));
    CHECK(target.routing.assignment(params::kBodyLevel) == ParameterRouting::kUnassigned);
    CHECK(target.routing.assignment(params::kWireLevel) == 40);
    CHECK(target.routing.assignment("panic") == 41);
}

TEST_CASE("A loaded project ends what a controller held", "[routing][state]") {
    RoutingRig rig;
    rig.routing.assignCc(params::kBodyLevel, 35);
    auto project = rig.state.copyState();
    rig.routing.writeState(project, true);
    rig.routing.applyCc(35, 0);
    rig.routing.restoreState(project, true);
    CHECK_FALSE(rig.routing.isOverridden(params::kBodyLevel));
    CHECK_THAT(rig.routing.displayValue(params::kBodyLevel), WithinAbs(0.85, 0.001));
}

TEST_CASE("A damaged controller number in a project is pulled into range", "[routing][state]") {
    RoutingRig source;
    source.routing.assignCc(params::kBodyLevel, 35);
    source.routing.assignCc("panic", 36);
    auto project = source.state.copyState();
    source.routing.writeState(project, true);
    const auto damaged = project.toXmlString().replace("cc=\"35\"", "cc=\"900\"").replace("cc=\"36\"", "cc=\"-7\"");

    RoutingRig restored;
    restored.routing.restoreState(juce::ValueTree::fromXml(damaged), true);
    CHECK(restored.routing.assignment(params::kBodyLevel) == 127);
    CHECK(restored.routing.assignment("panic") == ParameterRouting::kUnassigned);
}

TEST_CASE("Saving twice stores the routing once", "[routing][state]") {
    RoutingRig rig;
    auto project = rig.state.copyState();
    rig.routing.writeState(project, true);
    const int children = project.getNumChildren();
    rig.routing.writeState(project, true);
    CHECK(project.getNumChildren() == children);
}

TEST_CASE("A button controller fires on the press and not while it is held", "[routing][actions]") {
    RoutingRig rig;
    rig.routing.assignCc("nextPreset", 40);
    juce::String id;
    CHECK_FALSE(rig.routing.captureActionCc(40, 127));
    CHECK(rig.routing.popAction(id));
    CHECK(id == "nextPreset");
    rig.routing.captureActionCc(40, 100);
    CHECK_FALSE(rig.routing.popAction(id));
    rig.routing.captureActionCc(40, 0);
    rig.routing.captureActionCc(40, 127);
    CHECK(rig.routing.popAction(id));
}

TEST_CASE("A button controller fires from the middle of its range", "[routing][actions]") {
    RoutingRig rig;
    rig.routing.assignCc("nextPreset", 40);
    juce::String id;
    rig.routing.captureActionCc(40, 63);
    CHECK_FALSE(rig.routing.popAction(id));
    rig.routing.captureActionCc(40, 64);
    CHECK(rig.routing.popAction(id));
}

TEST_CASE("A button that is held during a change of controllers fires on its next press", "[routing][actions]") {
    RoutingRig rig;
    rig.routing.assignCc("nextPreset", 40);
    auto project = rig.state.copyState();
    rig.routing.writeState(project, true);
    const auto fires = [&rig](int cc) {
        juce::String id;
        rig.routing.captureActionCc(cc, 127);
        return rig.routing.popAction(id);
    };
    REQUIRE(fires(40));
    rig.routing.assignCc("nextPreset", 41);
    CHECK(fires(41));
    rig.routing.restoreState(project, true);
    CHECK(fires(40));
}

TEST_CASE("Audition reports its press instead of waiting for the message thread", "[routing][actions]") {
    RoutingRig rig;
    rig.routing.assignCc("audition", 40);
    juce::String id;
    CHECK(rig.routing.captureActionCc(40, 127));
    CHECK_FALSE(rig.routing.popAction(id));
}

TEST_CASE("Button assignments survive the project", "[routing][actions]") {
    RoutingRig source;
    source.routing.assignCc("undo", 45);
    auto project = source.state.copyState();
    source.routing.writeState(project, true);

    RoutingRig restored;
    restored.routing.restoreState(project, true);
    CHECK(restored.routing.assignment("undo") == 45);
}

TEST_CASE("Unknown buttons take no assignment", "[routing][actions]") {
    RoutingRig rig;
    rig.routing.assignCc("explode", 45);
    CHECK(rig.routing.assignment("explode") == ParameterRouting::kUnassigned);
    CHECK(rig.routing.hasAction("undo"));
    CHECK_FALSE(rig.routing.hasAction("explode"));
}

TEST_CASE("Reset to default clears a controller override even when the host is already at default, and output_db lists 0.0 dB",
          "[routing][menu]") {
    RoutingRig rig;
    rig.routing.assignCc(params::kBodyLevel, 35);
    rig.routing.applyCc(35, 0);
    REQUIRE(rig.routing.isOverridden(params::kBodyLevel));
    REQUIRE_THAT(rig.routing.displayValue(params::kBodyLevel), WithinAbs(0.0, 0.001));
    rig.routing.choose(params::kBodyLevel, itemNamed(rig.routing.menu(params::kBodyLevel), "Reset to default").itemID);
    CHECK_FALSE(rig.routing.isOverridden(params::kBodyLevel));
    CHECK_THAT(rig.routing.displayValue(params::kBodyLevel), WithinAbs(0.85, 0.001));

    const auto outputValues = valuesInMenu(rig, params::kOutput);
    CHECK(std::ranges::find(outputValues, juce::String("0.0 dB")) != outputValues.end());
    setValue(rig.state, params::kOutput, -6.0f);
    const auto zeroItem = itemNamed(*itemNamed(rig.routing.menu(params::kOutput), "Value").subMenu, "0.0 dB");
    rig.routing.choose(params::kOutput, zeroItem.itemID);
    CHECK_THAT(hostValue(rig.state, params::kOutput), WithinAbs(0.0, 0.001));
}

TEST_CASE("Body shell, box cut, pre-shift and expanded wire sources map to engine settings", "[parameters][engine]") {
    ParameterRig rig;
    CHECK(parameterIn(rig.state, params::kBodyCharacter).getAllValueStrings()
          == juce::StringArray({ "Classic", "Heavy Chest", "Hex Synth", "Hand Drum", "Hollow Wood", "FM Metal" }));
    CHECK(parameterIn(rig.state, params::kWireType).getAllValueStrings()
          == juce::StringArray({ "Snare Wires", "White Sizzle", "Velvet Air", "Metallic Ring", "Clap Sizzle", "Rattle Grain" }));

    setValue(rig.state, params::kBodyCharacter, 2.0f);
    setValue(rig.state, params::kBodyScoop, 9.5f);
    setValue(rig.state, params::kPreShift, 24.0f);
    setValue(rig.state, params::kWireType, 5.0f);
    const auto settings = engineSettings(rig.state);
    CHECK(settings.voice.bodyCharacter == core::BodyCharacter::hexSynth);
    CHECK_THAT(settings.voice.bodyScoopDb, WithinAbs(9.5, 0.05));
    CHECK_THAT(settings.voice.preShiftMs, WithinAbs(24.0, 0.05));
    CHECK(settings.voice.wireType == core::WireType::rattleGrain);
}
