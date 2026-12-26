#include "PluginProcessor.h"

#include "Parameters.h"
#include "PluginEditor.h"
#include "Presets.h"
#include "SoundState.h"
#include "suite/StandaloneAudioBridge.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <juce_audio_formats/juce_audio_formats.h>
#include <ranges>

namespace core = opensmacker::core;
namespace params = opensmacker::params;
namespace presets = opensmacker::presets;
namespace state = opensmacker::state;

namespace {

constexpr const char* kSettingsTree = "OpenAMExtendedSettings";
constexpr int kResetControllers = 121;

} // namespace

OpenSmackerProcessor::OpenSmackerProcessor(const juce::File& userFolder)
    : AudioProcessor(BusesProperties()
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Body", juce::AudioChannelSet::stereo(), false)
                         .withOutput("Wires", juce::AudioChannelSet::stereo(), false)
                         .withOutput("Transient", juce::AudioChannelSet::stereo(), false)),
      parameters(*this, nullptr, state::kSoundTree, params::createParameterLayout()), freeze_(routing_.effectiveRaw(params::kFreeze)),
      clockSync_(routing_.effectiveRaw(params::kClockSync)), tempo_(routing_.effectiveRaw(params::kTempoBpm)),
      timeSignature_(routing_.effectiveRaw(params::kTimeSignature)), bpm_(tempo_->load()), patchBanks_(userFolder),
      standalone_(suite::StandaloneAudioBridge::instance()) {
    std::ranges::transform(params::engineBindings(), std::back_inserter(liveValues_), [this](const params::Binding& binding) {
        return LiveValue{ binding.apply, routing_.effectiveRaw(binding.id) };
    });
    history_.captureContext = [this] { return context(); };
    history_.restoreContext = [this](const suite::EditContext& saved) { setContext(saved); };
    history_.onParameterChange = [this] { isEdited_.store(true); };

    suite::ExtendedSettings settings;
    settings.qwertyCaptureEnabled = wrapperType == wrapperType_Standalone;
    if (wrapperType != wrapperType_Undefined) {
        settings.loadDefaults("openSmacker");
        patchBanks_.manager().loadDatabase();
    }
    storeExtendedSettings(settings);

    setCurrentProgram(0);
    history_.clear();
    ab_.seed(captureSound());
    lastSession_.initialize();
    startTimerHz(30);
}

OpenSmackerProcessor::~OpenSmackerProcessor() {
    stopTimer();
    lastSession_.shutdown();
}

void OpenSmackerProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    engine_.prepare(sampleRate);
    scratchRight_.resize(static_cast<size_t>(std::max(0, samplesPerBlock)));
    partEvents_.reserve(MidiInput::kMaxEvents);
}

bool OpenSmackerProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto main = layouts.getMainOutputChannelSet();
    if (main != juce::AudioChannelSet::mono() && main != juce::AudioChannelSet::stereo()) return false;
    return std::ranges::all_of(layouts.outputBuses | std::views::drop(1), [](const juce::AudioChannelSet& layer) {
        return layer.isDisabled() || layer == juce::AudioChannelSet::stereo();
    });
}

core::EngineSettings OpenSmackerProcessor::engineSettings(const suite::RtSettings& settings, const core::FrozenHit* hit) const noexcept {
    core::EngineSettings current;
    std::ranges::for_each(liveValues_, [&current](const LiveValue& live) { live.apply(current, live.value->load(std::memory_order_relaxed)); });
    current.masterTuneCents = static_cast<float>(1200.0 * std::log2(settings.masterTuneA4Hz / 440.0) + settings.masterTuneCents);
    current.zeroLatency = settings.zeroLatencyMode;
    current.assignedControllers = routing_.assignedControllers();
    if (freeze_->load() > 0.5f) current.frozen = hit;
    return current;
}

void OpenSmackerProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const juce::ScopedNoDenormals noDenormals;
    // An offline render can run faster than the timer.
    if (isNonRealtime()) updateFrozenHit();

    const core::Transport transport = [this] {
        const int signature = static_cast<int>(timeSignature_->load());
        core::Transport clock{ .bpm = tempo_->load(), .beatsPerBar = params::beatsPerBarForSignature(signature), .isPlaying = true };
        const auto* playHead = getPlayHead();
        if (playHead == nullptr) return clock;
        const auto position = playHead->getPosition();
        // The standalone app reports only the time, so there is no beat to follow.
        if (!position.hasValue() || (!position->getBpm().hasValue() && !position->getPpqPosition().hasValue())) return clock;

        clock.isPlaying = position->getIsPlaying();
        if (clockSync_->load() < 0.5f) return clock;
        clock.bpm = position->getBpm().orFallback(clock.bpm);
        if (const auto ppq = position->getPpqPosition()) clock.ppq = *ppq;
        const auto meter = position->getTimeSignature();
        if (signature == 0 && meter.hasValue() && meter->numerator > 0 && meter->denominator > 0)
            clock.beatsPerBar = 4.0 * meter->numerator / meter->denominator;
        return clock;
    }();
    bpm_.store(transport.bpm);
    beatsPerBar_.store(transport.beatsPerBar);

    const auto count = static_cast<size_t>(buffer.getNumSamples());
    const bool isMono = std::min(buffer.getNumChannels(), getMainBusNumOutputChannels()) < 2;
    // Some hosts send longer blocks than they announced. A mono block renders in parts that fit the scratch side.
    if (isMono && scratchRight_.empty()) scratchRight_.resize(count);
    const size_t part = isMono ? scratchRight_.size() : count;
    buffer.clear();
    auto* const* channels = buffer.getArrayOfWritePointers();
    auto* scratch = scratchRight_.data();
    float* left = channels[0];
    float* right = isMono ? scratch : channels[1];
    core::StemPointers layers{};
    std::ranges::for_each(std::views::iota(size_t{ 0 }, core::kNumLayers), [&](size_t layer) {
        const int bus = static_cast<int>(layer) + 1;
        const int first = getChannelIndexInProcessBlockBuffer(false, bus, 0);
        if (getChannelCountOfBus(false, bus) != 2 || first + 1 >= buffer.getNumChannels()) return;
        layers[2 * layer] = channels[first];
        layers[2 * layer + 1] = channels[first + 1];
    });

    struct Block {
        OpenSmackerProcessor& processor;
        const suite::RtSettings& settings;
        const core::FrozenHit* hit;
    };
    Block block{ *this, rtSettings_.read(), frozenHit_.read().get() };
    const core::ControllerHook hook{ &block, [](void* context, int controller, int value, core::EngineSettings& settings) noexcept {
        const auto& [processor, rtSettings, hit] = *static_cast<const Block*>(context);
        const bool isReset = controller == kResetControllers;
        if (isReset) processor.routing_.clearPerformance();
        if (processor.routing_.applyCc(controller, value) || isReset) settings = processor.engineSettings(rtSettings, hit);
    } };
    const auto events = midiInput_.translate(midi, block.settings, routing_);
    size_t start = 0;
    do {
        const size_t length = std::min(part, count - start);
        auto partTransport = transport;
        auto partLayers = layers;
        std::span<const core::InputEvent> partEvents = events;
        if (length < count) {
            if (partTransport.ppq) *partTransport.ppq += static_cast<double>(start) * transport.bpm / (60.0 * getSampleRate());
            std::ranges::for_each(partLayers, [start](float*& stem) { if (stem != nullptr) stem += start; });
            partEvents_.clear();
            std::ranges::for_each(events, [&](const core::InputEvent& event) {
                const auto sample = static_cast<size_t>(std::visit([](const auto& input) { return input.sample; }, event));
                // The last part also takes events past the end of the block, as one whole block would.
                if (sample < start || (sample >= start + length && start + length < count)) return;
                std::visit([start](auto& input) { input.sample -= static_cast<int>(start); }, partEvents_.emplace_back(event));
            });
            partEvents = partEvents_;
        }
        engine_.process(engineSettings(block.settings, block.hit), partTransport, partEvents,
                        { .left = { left + start, length }, .right = { isMono ? scratch : right + start, length }, .layers = partLayers }, hook);
        if (isMono)
            std::transform(left + start, left + start + length, scratch, left + start, [](float a, float b) { return 0.5f * (a + b); });
        start += length;
    } while (start < count);
    if (isMono) right = left;

    // Keep the highest peak until the editor takes it.
    const std::array<float*, 2> sides{ left, right };
    const juce::AudioBuffer<float> heard(sides.data(), 2, buffer.getNumSamples());
    const float peak = heard.getMagnitude(0, heard.getNumSamples());
    float unread = displayPeak.load();
    while (peak > unread && !displayPeak.compare_exchange_weak(unread, peak)) {}
    const double beat = engine_.beatPosition();
    const double phase = beat - std::floor(beat);
    displayBeatPhase.store(transport.isPlaying ? static_cast<float>(phase) : kRestingPhase);
    tailSeconds_.store(engine_.remainingTailSeconds());

    standalone_.mixMetronomeIfEnabled(left, right, heard.getNumSamples(), getSampleRate());
    standalone_.tapAudioBlock(heard.getArrayOfReadPointers(), 2, heard.getNumSamples());
}

void OpenSmackerProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    // The engine keeps running, so that a key released during the bypass does not hang.
    processBlock(buffer, midi);
    buffer.clear();
    displayPeak.store(0.0f);
}

juce::AudioProcessorEditor* OpenSmackerProcessor::createEditor() { return new OpenSmackerEditor(*this); }

suite::EditContext OpenSmackerProcessor::context() const {
    const juce::ScopedLock lock(stateLock_);
    auto current = context_;
    current.edited = isEdited_.load();
    return current;
}

void OpenSmackerProcessor::setContext(const suite::EditContext& context) {
    const juce::ScopedLock lock(stateLock_);
    context_ = context;
    isEdited_.store(context.edited);
    frozenHit_.publish(std::static_pointer_cast<const core::FrozenHit>(context.attachment));
}

void OpenSmackerProcessor::updateFrozenHit() {
    const juce::ScopedLock lock(stateLock_);
    auto next = context();
    const bool isFrozen = freeze_->load() > 0.5f;
    if (isFrozen == (next.attachment != nullptr)) return;
    next.attachment = nullptr;
    if (isFrozen) {
        const auto settings = engineSettings(extendedSettings_.rt, nullptr);
        // Zero before the host prepares the plugin.
        const double sessionRate = getSampleRate();
        next.attachment = std::make_shared<const core::FrozenHit>(core::renderStems(
            settings.voice, { .noteHz = core::trackedFrequencyHz(settings.rootNote, settings) }, sessionRate > 0.0 ? sessionRate : 48000.0));
    }
    setContext(next);
}

void OpenSmackerProcessor::setValues(const juce::ValueTree& sound, bool keepsLocked) {
    std::ranges::for_each(getParameters(), [&](juce::AudioProcessorParameter* entry) {
        auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(entry);
        if (parameter == nullptr || (keepsLocked && routing_.isLocked(parameter->paramID))) return;
        const float standard = parameter->convertFrom0to1(parameter->getDefaultValue());
        const float saved = sound.getChildWithProperty("id", parameter->paramID).getProperty("value", standard);
        const float normalised = parameter->convertTo0to1(opensmacker::dsp::finiteOr(saved, standard));
        const bool isSame = juce::exactlyEqual(parameter->getValue(), normalised) && !routing_.isOverridden(parameter->paramID);
        if (!isSame) parameter->setValueNotifyingHost(normalised);
    });
}

void OpenSmackerProcessor::loadSound(const juce::ValueTree& sound, bool includeMidi) {
    setValues(sound, false);
    routing_.restoreState(sound, includeMidi);
    setContext(state::readContext(sound));
    updateFrozenHit();
}

void OpenSmackerProcessor::loadPreset(const juce::String& stepName, suite::EditContext next, const std::function<void()>& load) {
    // Some hosts change the program on another thread, but undo belongs to the message thread.
    const bool isUndoable = juce::MessageManager::existsAndIsCurrentThread();
    if (isUndoable) history_.beginGroup(stepName);
    load();
    if (routing_.isLocked(params::kFreeze)) next.attachment = context().attachment;
    setContext(next);
    updateFrozenHit();
    if (isUndoable) history_.endGroup();
    updateHostDisplay(ChangeDetails{}.withProgramChanged(true).withNonParameterStateChanged(true));
}

int OpenSmackerProcessor::getNumPrograms() { return static_cast<int>(presets::factoryPresets().size()); }

int OpenSmackerProcessor::getCurrentProgram() { return context().program; }

void OpenSmackerProcessor::setCurrentProgram(int index) {
    if (!juce::isPositiveAndBelow(index, getNumPrograms())) return;
    const auto& preset = presets::factoryPresets()[static_cast<size_t>(index)];
    loadPreset("Preset", { .program = index, .presetName = preset.name }, [&] {
        presets::apply(preset, parameters, [this](const juce::String& id) { return routing_.isLocked(id); });
    });
}

const juce::String OpenSmackerProcessor::getProgramName(int index) {
    if (!juce::isPositiveAndBelow(index, getNumPrograms())) return {};
    return presets::factoryPresets()[static_cast<size_t>(index)].name;
}

void OpenSmackerProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto project = parameters.copyState();
    routing_.writeState(project, true);
    state::writeContext(project, context());
    project.setProperty("editorWidth", editorWidth_.load(), nullptr);
    project.setProperty("editorHeight", editorHeight_.load(), nullptr);
    if (const auto settings = extendedSettings().toXml()) project.appendChild(juce::ValueTree::fromXml(*settings), nullptr);
    {
        const juce::ScopedLock lock(stateLock_);
        project.setProperty("abSlot", ab_.active(), nullptr);
        project.setProperty("abOther", ab_.slot(1 - ab_.active()), nullptr);
    }
    destData = state::encode(project);
}

void OpenSmackerProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (data == nullptr || sizeInBytes <= 0 || lastSession_.shouldIgnoreIncomingState()) return;
    auto project = state::read(data, static_cast<size_t>(sizeInBytes));
    if (!project.isValid()) return;
    {
        const auto suppression = lastSession_.suppressMarkingDirty();
        loadSound(project, true);

        const int slot = static_cast<int>(project["abSlot"]) == 0 ? 0 : 1;
        if (project["abOther"].getBinaryData() == nullptr) project.setProperty("abOther", captureSound(), nullptr);
        {
            const juce::ScopedLock lock(stateLock_);
            ab_.seed(*project["abOther"].getBinaryData());
            ab_.setActive(slot);
        }
        history_.clear();
        history_.selectHistory(slot);

        setEditorSize(project["editorWidth"], project["editorHeight"]);
        if (const auto saved = project.getChildWithName(kSettingsTree); saved.isValid()) {
            auto settings = extendedSettings();
            settings.fromXml(saved.createXml().get());
            storeExtendedSettings(settings);
        }
    }
    lastSession_.onExternalStateRestored();
}

juce::String OpenSmackerProcessor::presetName() const { return context().presetName; }

juce::String OpenSmackerProcessor::presetDisplayName() const {
    const auto current = context();
    if (current.presetName.isEmpty()) return "Custom sound";
    if (current.edited) return current.presetName + " *";
    return current.presetName;
}

void OpenSmackerProcessor::setUserPreset(const juce::String& name) {
    auto next = context();
    next.custom = true;
    next.presetName = suite::PresetLibrary::sanitise(name);
    next.edited = false;
    setContext(next);
    updateHostDisplay(ChangeDetails{}.withNonParameterStateChanged(true));
}

juce::MemoryBlock OpenSmackerProcessor::captureSound() {
    auto sound = parameters.copyState();
    routing_.writeState(sound, false);
    state::writeContext(sound, context());
    return state::encode(sound);
}

bool OpenSmackerProcessor::applySound(const juce::MemoryBlock& data, const juce::String& name) {
    const auto sound = state::read(data.getData(), data.getSize());
    if (!sound.isValid()) return false;
    auto next = state::readContext(sound);
    if (name.isNotEmpty()) {
        next.custom = true;
        next.presetName = name;
        next.edited = false;
    }
    loadPreset("Sound", next, [&] { setValues(sound, true); });
    return true;
}

void OpenSmackerProcessor::initPatch() {
    loadPreset("Init", { .program = getCurrentProgram(), .custom = true, .presetName = "Init" }, [this] { setValues({}, true); });
}

void OpenSmackerProcessor::revertPatch() {
    const auto current = context();
    if (!current.custom) {
        setCurrentProgram(current.program);
        return;
    }
    patchBanks_.refresh();
    const auto patches = patchBanks_.manager().query({});
    const auto saved = std::ranges::find(patches, current.presetName, &suite::PatchRecord::name);
    if (saved != patches.end()) importPatchFile(saved->sourceFile);
}

void OpenSmackerProcessor::mutatePatch(float amount) {
    auto next = context();
    next.edited = true;
    loadPreset("Mutate", next, [&] {
        const auto isLocked = [this](const juce::String& id) { return routing_.isLocked(id); };
        const auto isSkipped = [](const juce::String& id) { return presets::isPlayingSetup(id) || id == params::kOutput || id == params::kFreeze; };
        suite::PatchBankManager::mutateApvtsParameters(parameters, amount, isLocked, isSkipped);
    });
}

bool OpenSmackerProcessor::loadPatch(const suite::PatchRecord& patch) {
    if (patch.bankId != "factory") return importPatchFile(patch.sourceFile);
    setCurrentProgram(patch.slotIndex);
    return true;
}

bool OpenSmackerProcessor::importPatchFile(const juce::File& file) {
    if (file.hasFileExtension("zip")) return patchBanks_.importPack(file);
    juce::MemoryBlock sound;
    juce::String innerName;
    const bool isFxp = file.hasFileExtension("fxp");
    if (isFxp && !suite::PatchBankManager::readFxpChunk(file, innerName, sound)) return false;
    if (!isFxp && !file.loadFileAsData(sound)) return false;
    return applySound(sound, file.getFileNameWithoutExtension());
}

bool OpenSmackerProcessor::savePatch(const juce::String& name) {
    if (!patchBanks_.save(name, captureSound())) return false;
    setUserPreset(name);
    return true;
}

bool OpenSmackerProcessor::exportPatchPack(const juce::File& pack) { return patchBanks_.exportPack(pack, presetName(), captureSound()); }

void OpenSmackerProcessor::selectAbSlot(int slot) {
    const int next = slot == 0 ? 0 : 1;
    if (next == ab_.active()) return;
    const auto current = captureSound();
    juce::MemoryBlock sound;
    {
        const juce::ScopedLock lock(stateLock_);
        ab_.setSlot(ab_.active(), current);
        ab_.setActive(next);
        sound = ab_.slot(next);
    }
    loadSound(state::read(sound.getData(), sound.getSize()), false);
    history_.selectHistory(next);
    updateHostDisplay(ChangeDetails{}.withProgramChanged(true).withNonParameterStateChanged(true));
}

void OpenSmackerProcessor::copyAbSlot(bool aToB) {
    const int from = aToB ? 0 : 1;
    const int to = 1 - from;
    const auto current = captureSound();
    juce::MemoryBlock sound;
    {
        const juce::ScopedLock lock(stateLock_);
        ab_.setSlot(ab_.active(), current);
        sound = ab_.slot(from);
        ab_.setSlot(to, sound);
    }
    if (ab_.active() == to) loadSound(state::read(sound.getData(), sound.getSize()), false);
    history_.clearHistory(to);
    updateHostDisplay(ChangeDetails{}.withProgramChanged(true).withNonParameterStateChanged(true));
}

suite::ExtendedSettings OpenSmackerProcessor::extendedSettings() const {
    const juce::ScopedLock lock(stateLock_);
    return extendedSettings_;
}

void OpenSmackerProcessor::storeExtendedSettings(const suite::ExtendedSettings& next) {
    {
        const juce::ScopedLock lock(stateLock_);
        extendedSettings_ = next;
        rtSettings_.publish(next.rt);
    }
    setLatencySamples(next.rt.zeroLatencyMode ? 0 : core::SmackEngine::kLatencySamples);
}

void OpenSmackerProcessor::applyExtendedSettings(const suite::ExtendedSettings& next) {
    storeExtendedSettings(next);
    updateHostDisplay(ChangeDetails{}.withNonParameterStateChanged(true));
}

void OpenSmackerProcessor::runPendingWork() {
    if (const auto program = midiInput_.takeProgram()) {
        routing_.clearPerformance();
        setCurrentProgram(*program);
    }
    juce::String id;
    while (routing_.popAction(id)) {
        auto* editor = dynamic_cast<OpenSmackerEditor*>(getActiveEditor());
        if (editor != nullptr && editor->performMidiAction(id)) continue;
        if (id == "panic") triggerPanic();
        if (id == "nextPreset") setCurrentProgram((getCurrentProgram() + 1) % getNumPrograms());
        if (id == "prevPreset") setCurrentProgram((getCurrentProgram() + getNumPrograms() - 1) % getNumPrograms());
        if (id == "undo") undo();
        if (id == "redo") redo();
        if (id == "abA") selectAbSlot(0);
        if (id == "abB") selectAbSlot(1);
        if (id == "copyAtoB") copyAbSlot(true);
        if (id == "copyBtoA") copyAbSlot(false);
        if (id != "dragHit") continue;
        const auto file = renderHitToTemporaryWav();
        if (file.existsAsFile()) file.revealToUser();
    }
    updateFrozenHit();
}

std::array<std::vector<float>, 2> CurrentHit::render() const {
    const juce::ScopedNoDenormals noDenormals;
    return core::renderHit(settings, transport, strike, OpenSmackerProcessor::kExportRate);
}

CurrentHit OpenSmackerProcessor::currentHit() const {
    const auto stems = std::static_pointer_cast<const core::FrozenHit>(context().attachment);
    const int root = static_cast<int>(routing_.displayValue(params::kRootNote));
    return { .stems = stems,
             .settings = engineSettings(extendedSettings().rt, stems.get()),
             .transport = { .bpm = bpm_.load(), .ppq = 0.0, .beatsPerBar = beatsPerBar_.load(), .isPlaying = true },
             .strike = { .note = midiInput_.lastNote().value_or(root), .velocity = midiInput_.lastVelocity() } };
}

juce::File OpenSmackerProcessor::renderHitToTemporaryWav() const {
    const auto current = currentHit();
    const auto hit = current.render();
    if (hit[0].empty()) return {};
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("openSmacker-hits");
    const auto oldest = juce::Time::getCurrentTime() - juce::RelativeTime::hours(12.0);
    std::ranges::for_each(folder.findChildFiles(juce::File::findFiles, false, "openSmacker-*.wav"), [&oldest](const juce::File& file) {
        if (file.getLastModificationTime() < oldest) file.deleteFile();
    });
    const auto note = params::noteName(current.strike.note).replaceCharacter('#', 's');
    const auto file = folder.getChildFile("openSmacker-" + note + "-" + juce::String(juce::Time::currentTimeMillis()) + ".wav");
    folder.createDirectory();
    if (file.existsAsFile()) file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    const auto options = juce::AudioFormatWriterOptions{}.withSampleRate(kExportRate).withNumChannels(2).withBitsPerSample(24);
    const auto writer = juce::WavAudioFormat().createWriterFor(stream, options);
    const std::array<const float*, 2> channels{ hit[0].data(), hit[1].data() };
    if (writer == nullptr || !writer->writeFromFloatArrays(channels.data(), 2, static_cast<int>(hit[0].size()))) return {};
    return file;
}

void OpenSmackerProcessor::setEditorSize(int width, int height) noexcept {
    editorWidth_.store(width);
    editorHeight_.store(height);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new OpenSmackerProcessor(); }
