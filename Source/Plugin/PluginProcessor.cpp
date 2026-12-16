#include "PluginProcessor.h"
#include "../suite/MidiCcSpans.h"
#include "Parameters.h"
#include "PluginEditor.h"
#include "PresetStore.h"
#include "Presets.h"

OpenSmackerProcessor::OpenSmackerProcessor()
    : AudioProcessor(BusesProperties()
          .withOutput("Output", juce::AudioChannelSet::stereo(), true)
          .withOutput("Body", juce::AudioChannelSet::stereo(), false)
          .withOutput("Wires", juce::AudioChannelSet::stereo(), false)
          .withOutput("Transient", juce::AudioChannelSet::stereo(), false)),
      parameters(*this, nullptr, "PARAMETERS", opensmacker::params::createParameterLayout()) {
    for (auto* param : getParameters()) {
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(param))
            paramLocks_.emplace(ranged->getParameterID().toStdString(), false);
    }
    (void)suite::StandaloneAudioBridge::instance();
    userBanksRoot_ = presetStore().presetsDirectory().getSiblingFile("UserBanks");
    midiCc.setLockCallbacks(
        [this](const juce::String& id) { return isParamLocked(id); },
        [this](const juce::String& id, bool locked) { setParamLocked(id, locked); });
    if (wrapperType != wrapperType_Undefined) {
        extSettings_.loadDefaults("openSmacker");
        patchManager_.loadDatabase();
    }
    rtSettings_.publish(extSettings_.rt);
    setCurrentProgram(0);
    rebuildPatchManagerBanks();
    ab_.arm(copySoundState(true));
    undo_ = std::make_unique<suite::ParameterUndo>(
        *this,
        [this] { return copySoundState(false); },
        [this](const juce::ValueTree& tree) { applySoundState(tree, false); });
    std::ranges::for_each(getParameters(), [this](juce::AudioProcessorParameter* parameter) { parameter->addListener(this); });
    lastSession_.initialize();
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr) startTimerHz(30);
}

OpenSmackerProcessor::~OpenSmackerProcessor() {
    stopTimer();
    lastSession_.shutdown();
    std::ranges::for_each(getParameters(), [this](juce::AudioProcessorParameter* parameter) { parameter->removeListener(this); });
}

void OpenSmackerProcessor::timerCallback() {
    servicePendingMidiProgram();
    const auto preset = midiCc.overrideFor(opensmacker::params::kPreset);
    const int index = preset ? static_cast<int>(*preset) : -1;
    if (index >= 0 && index != lastMidiPreset_ && index != getCurrentProgram())
        setCurrentProgram(index);
    lastMidiPreset_ = index;
}

void OpenSmackerProcessor::triggerPanic() noexcept {
    panicPending_.store(true, std::memory_order_release);
}

void OpenSmackerProcessor::servicePendingMidiProgram() {
    const int prog = pendingMidiProgram_.exchange(-1, std::memory_order_acq_rel);
    if (prog >= 0 && prog < getNumPrograms())
        setCurrentProgram(prog);
}

void OpenSmackerProcessor::applyExtendedSettings(const suite::ExtendedSettings& next) {
    extSettings_ = next;
    rtSettings_.publish(extSettings_.rt);
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
    lastSession_.markDirty();
}

void OpenSmackerProcessor::rebuildPatchManagerBanks() {
    std::vector<suite::BankRecord> banks;
    suite::BankRecord factory;
    factory.id = "factory";
    factory.name = "Factory";
    factory.kind = suite::BankKind::Factory;
    factory.readOnly = true;
    factory.originalIndex = 0;
    const auto& presets = opensmacker::presets::factoryPresets();
    for (int i = 0; i < static_cast<int>(presets.size()); ++i) {
        suite::PatchRecord rec;
        rec.uri = "factory::" + juce::String(i);
        rec.bankId = factory.id;
        rec.bankIndex = 0;
        rec.slotIndex = i;
        const juce::String fullName(presets[static_cast<size_t>(i)].name);
        rec.name = fullName;
        rec.nativeCategory = fullName.upToFirstOccurrenceOf(" / ", false, false);
        rec.stdCategory = "Percussion/Drum";
        rec.readOnly = true;
        rec.contentHash = suite::fnv1a64(fullName.toRawUTF8(), static_cast<size_t>(fullName.getNumBytesAsUTF8()));
        factory.patches.push_back(std::move(rec));
    }
    banks.push_back(std::move(factory));

    auto scanUserBank = [&](const juce::String& bankId, const juce::String& bankName, const juce::File& folder, int idx) {
        suite::BankRecord bank;
        bank.id = bankId;
        bank.name = bankName;
        bank.kind = suite::BankKind::User;
        bank.readOnly = false;
        bank.originalIndex = idx;
        bank.folderPath = folder;
        if (folder.isDirectory()) {
            auto files = folder.findChildFiles(juce::File::findFiles, false, "*.xml;*.fxp");
            files.sort();
            int slot = 0;
            for (const auto& f : files) {
                suite::PatchRecord rec;
                rec.uri = bankId + "::" + f.getFileNameWithoutExtension();
                rec.bankId = bankId;
                rec.bankIndex = idx;
                rec.slotIndex = slot++;
                rec.name = f.getFileNameWithoutExtension();
                rec.nativeCategory = bankName;
                rec.stdCategory = "Percussion/Drum";
                rec.readOnly = false;
                rec.sourceFile = f;
                juce::MemoryBlock bytes;
                if (f.loadFileAsData(bytes) && bytes.getSize() > 0)
                    rec.contentHash = suite::fnv1a64(bytes.getData(), bytes.getSize());
                bank.patches.push_back(std::move(rec));
            }
        }
        banks.push_back(std::move(bank));
    };

    scanUserBank("user_default", "User Presets", presetStore().presetsDirectory(), 1);
    if (userBanksRoot_.isDirectory()) {
        int idx = 2;
        for (const auto& sub : userBanksRoot_.findChildFiles(juce::File::findDirectories, false))
            scanUserBank("user_" + sub.getFileName(), sub.getFileName(), sub, idx++);
    }
    patchManager_.setBanks(std::move(banks));
}

bool OpenSmackerProcessor::loadPatchRecord(const suite::PatchRecord& rec) {
    if (rec.bankId == "factory") {
        if (rec.slotIndex < 0 || rec.slotIndex >= getNumPrograms())
            return false;
        setCurrentProgram(rec.slotIndex);
        lastLoadedState_ = copySoundState(false);
        patchManager_.recordRecent(rec.uri);
        return true;
    }
    if (rec.bankId == "user_default" && loadUserPreset(rec.name)) {
        lastLoadedState_ = copySoundState(false);
        patchManager_.recordRecent(rec.uri);
        return true;
    }
    if (!rec.sourceFile.existsAsFile())
        return false;
    const bool ok = importPatchFile(rec.sourceFile);
    if (ok)
        patchManager_.recordRecent(rec.uri);
    return ok;
}

bool OpenSmackerProcessor::saveCurrentPatchToUserBank(const juce::String& name, const juce::String& bankId) {
    const auto clean = suite::PresetStore::cleanName(name);
    if (clean.isEmpty())
        return false;
    if (bankId.isEmpty() || bankId == "user_default") {
        const bool ok = saveUserPreset(clean);
        if (ok) {
            lastLoadedState_ = copySoundState(false);
            rebuildPatchManagerBanks();
        }
        return ok;
    }
    juce::File folder = presetStore().presetsDirectory();
    for (const auto& b : patchManager_.banks()) {
        if (!b.readOnly && b.id == bankId && b.folderPath != juce::File()) {
            folder = b.folderPath;
            break;
        }
    }
    if (!folder.createDirectory())
        return false;
    auto xml = copySoundState(true).createXml();
    if (xml == nullptr || !xml->writeTo(folder.getChildFile(clean + ".xml")))
        return false;
    parameters.state.setProperty("presetName", clean, nullptr);
    presetEdited_.store(false);
    lastLoadedState_ = copySoundState(false);
    rebuildPatchManagerBanks();
    return true;
}

void OpenSmackerProcessor::revertToSavedPatch() {
    if (lastLoadedState_.isValid()) {
        applySoundState(lastLoadedState_, false);
        presetEdited_.store(false);
        updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
        lastSession_.markDirty();
        return;
    }
    setCurrentProgram(currentProgram_.load());
}

void OpenSmackerProcessor::initPatch() {
    setCurrentProgram(0);
    lastLoadedState_ = copySoundState(false);
}

void OpenSmackerProcessor::mutateCurrentPatch(float amount) {
    suite::PatchBankManager::mutateApvtsParameters(
        parameters,
        amount,
        [this](const juce::String& id) { return isParamLocked(id); },
        [](const juce::String& id) {
            return id == opensmacker::params::kOutputGain
                || id == opensmacker::params::kLimiterEnabled
                || id == opensmacker::params::kLimiterCeiling
                || id == opensmacker::params::kPreset
                || id == opensmacker::params::kLockIn;
        },
        static_cast<uint32_t>(juce::Time::getHighResolutionTicks()));
    presetEdited_.store(true);
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
    lastSession_.markDirty();
}

void OpenSmackerProcessor::copyPatchToClipboard() {
    clipboardState_ = copySoundState(false);
}

bool OpenSmackerProcessor::pastePatchFromClipboard() {
    if (!clipboardState_.isValid())
        return false;
    if (auto xml = clipboardState_.createXml())
        return loadUserPresetXml(presetName().isNotEmpty() ? presetName() : "Pasted Patch", xml->toString());
    return false;
}

bool OpenSmackerProcessor::importPatchFile(const juce::File& file) {
    if (!file.existsAsFile())
        return false;
    const auto ext = file.getFileExtension().toLowerCase();
    if (ext == ".zip") {
        const auto dest = userBanksRoot_.getChildFile(file.getFileNameWithoutExtension());
        std::vector<juce::File> extracted;
        if (!suite::PatchBankManager::extractZipToFolder(file, dest, extracted))
            return false;
        rebuildPatchManagerBanks();
        return true;
    }
    if (ext == ".fxp") {
        juce::MemoryBlock chunk;
        juce::String patchName;
        if (!suite::PatchBankManager::readFxpChunk(file, patchName, chunk))
            return false;
        std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(chunk.getData(), static_cast<int>(chunk.getSize())));
        if (xml == nullptr)
            xml = juce::XmlDocument::parse(chunk.toString());
        if (xml == nullptr)
            return false;
        const bool ok = loadUserPresetXml(patchName.isNotEmpty() ? patchName : file.getFileNameWithoutExtension(),
                                          xml->toString());
        if (ok)
            lastLoadedState_ = copySoundState(false);
        return ok;
    }
    auto xml = juce::XmlDocument::parse(file);
    if (xml == nullptr) {
        juce::MemoryBlock bytes;
        if (file.loadFileAsData(bytes) && bytes.getSize() > 0)
            xml = getXmlFromBinary(bytes.getData(), static_cast<int>(bytes.getSize()));
    }
    if (xml == nullptr)
        return false;
    const bool ok = loadUserPresetXml(file.getFileNameWithoutExtension(), xml->toString());
    if (ok)
        lastLoadedState_ = copySoundState(false);
    return ok;
}

bool OpenSmackerProcessor::exportPatchPackZip(const juce::File& destZip) {
    std::vector<juce::File> files;
    for (const auto& b : patchManager_.banks()) {
        if (b.readOnly)
            continue;
        for (const auto& p : b.patches)
            if (p.sourceFile.existsAsFile())
                files.push_back(p.sourceFile);
    }
    if (patchManager_.databaseFile().existsAsFile())
        files.push_back(patchManager_.databaseFile());
    if (files.empty()) {
        const auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory)
                             .getChildFile("openSmacker-export-" + juce::String(juce::Time::currentTimeMillis()) + ".fxp");
        juce::MemoryBlock bin;
        if (auto xml = copySoundState(false).createXml())
            copyXmlToBinary(*xml, bin);
        suite::PatchBankManager::writeFxpChunk(tmp, 0x4F736D6Bu /* Osmk */, presetName(), bin);
        files.push_back(tmp);
        const bool ok = suite::PatchBankManager::exportFilesToZip(destZip, files);
        tmp.deleteFile();
        return ok;
    }
    return suite::PatchBankManager::exportFilesToZip(destZip, files);
}

bool OpenSmackerProcessor::createUserPatchBank(const juce::String& name) {
    const auto clean = suite::PresetStore::cleanName(name);
    if (clean.isEmpty() || !userBanksRoot_.createDirectory())
        return false;
    if (!userBanksRoot_.getChildFile(clean).createDirectory())
        return false;
    rebuildPatchManagerBanks();
    return true;
}

bool OpenSmackerProcessor::renameUserPatchBank(const juce::String& bankId, const juce::String& newName) {
    const auto clean = suite::PresetStore::cleanName(newName);
    if (clean.isEmpty() || bankId == "factory" || bankId == "user_default")
        return false;
    for (const auto& b : patchManager_.banks()) {
        if (b.id != bankId || b.readOnly || !b.folderPath.isDirectory())
            continue;
        const auto target = b.folderPath.getSiblingFile(clean);
        if (target.exists() || !b.folderPath.moveFileTo(target))
            return false;
        rebuildPatchManagerBanks();
        return true;
    }
    return false;
}

bool OpenSmackerProcessor::duplicateUserPatchBank(const juce::String& bankId) {
    if (bankId == "factory")
        return false;
    for (const auto& b : patchManager_.banks()) {
        if (b.id != bankId || !b.folderPath.isDirectory())
            continue;
        if (!userBanksRoot_.createDirectory())
            return false;
        const auto target = userBanksRoot_.getNonexistentChildFile(b.name + " Copy", "");
        if (!b.folderPath.copyDirectoryTo(target))
            return false;
        rebuildPatchManagerBanks();
        return true;
    }
    return false;
}

bool OpenSmackerProcessor::deleteUserPatchBank(const juce::String& bankId) {
    if (bankId == "factory" || bankId == "user_default")
        return false;
    for (const auto& b : patchManager_.banks()) {
        if (b.id != bankId || b.readOnly || !b.folderPath.isDirectory())
            continue;
        if (!b.folderPath.deleteRecursively())
            return false;
        rebuildPatchManagerBanks();
        return true;
    }
    return false;
}

void OpenSmackerProcessor::parameterValueChanged(int, float) {
    presetEdited_.store(true, std::memory_order_relaxed);
}

opensmacker::core::EngineSettings OpenSmackerProcessor::currentSettings(const MidiCcMapping* mapping) const {
    auto settings = opensmacker::params::readSettings(parameters, mapping);
    const int model = synthModel_.load(std::memory_order_relaxed);
    settings.synth.articulatedModes = model >= 1;
    settings.synth.shapedEngine = model >= 2;
    return settings;
}

bool OpenSmackerProcessor::frozenHitPlays() const noexcept {
    return displayLockedIn.load() && midiCc.valueFor(opensmacker::params::kAmpEnabled) < 0.5f;
}

bool OpenSmackerProcessor::isParamLocked(const juce::String& paramId) const noexcept {
    const auto it = paramLocks_.find(paramId.toStdString());
    return it != paramLocks_.end() && it->second.load(std::memory_order_relaxed);
}

void OpenSmackerProcessor::setParamLocked(const juce::String& paramId, bool locked) {
    if (const auto it = paramLocks_.find(paramId.toStdString()); it != paramLocks_.end())
        it->second.store(locked, std::memory_order_relaxed);
}

void OpenSmackerProcessor::unlockAllParams() {
    for (auto& [id, locked] : paramLocks_)
        locked.store(false, std::memory_order_relaxed);
}

bool OpenSmackerProcessor::hasLockedParams() const noexcept {
    return std::ranges::any_of(paramLocks_, [](const auto& entry) {
        return entry.second.load(std::memory_order_relaxed);
    });
}

void OpenSmackerProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    engine_.prepare(sampleRate);
    sampleRate_ = sampleRate;
    monoScratchR_.assign(static_cast<std::size_t>(std::max(samplesPerBlock, 4096)), 0.0f);
    const auto capacity = static_cast<size_t>(std::max(256, samplesPerBlock * 4));
    midiTriggers_.reserve(capacity);
    midiNoteOffs_.reserve(capacity);
    midiCcEvents_.reserve(capacity);
    midiPressureEvents_.reserve(capacity);
}

bool OpenSmackerProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    if (layouts.getMainInputChannelSet() != juce::AudioChannelSet::disabled()) {
        return false;
    }
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;
    for (int bus = 1; bus < layouts.outputBuses.size(); ++bus) {
        const auto channels = layouts.getChannelSet(false, bus);
        if (channels != juce::AudioChannelSet::disabled() && channels != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

void OpenSmackerProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    const int totalBufCh = buffer.getNumChannels();
    if (numSamples <= 0 || totalBufCh <= 0) {
        return;
    }

    for (int ch = 0; ch < totalBufCh; ++ch) {
        buffer.clear(ch, 0, numSamples);
    }

    // Bounds-checked directly against buffer.getNumChannels() so mono/partial buffers never read OOB.
    const int bus0Ch = getChannelCountOfBus(false, 0);
    const int mainCh = std::min(totalBufCh, std::max(1, bus0Ch));
    const bool isMonoMain = (mainCh < 2);

    opensmacker::core::Transport transport;
    bool hostTimeline = false;
    if (auto* playHead = getPlayHead()) {
        if (auto posOpt = playHead->getPosition()) {
            hostTimeline = wrapperType != wrapperType_Standalone;
            if (posOpt->getBpm()) {
                transport.bpm = *posOpt->getBpm();
                displayBpm.store(static_cast<float>(transport.bpm));
            }
            if (posOpt->getPpqPosition()) {
                transport.ppqPosition = *posOpt->getPpqPosition();
            }
            if (posOpt->getTimeSignature()) {
                transport.beatsPerBar = static_cast<double>(posOpt->getTimeSignature()->numerator);
                displayBeatsPerBar.store(static_cast<float>(transport.beatsPerBar));
            }
            transport.isPlaying = posOpt->getIsPlaying();
        }
    }

    int chOff = bus0Ch;
    const auto safeStereoBusOffset = [&](int busIdx) -> int {
        if (busIdx >= getBusCount(false)) return -1;
        const int busCh = getChannelCountOfBus(false, busIdx);
        const int off = chOff;
        chOff += busCh;
        if (getBus(false, busIdx)->isEnabled() && busCh >= 2 && off >= 0 && off + 2 <= totalBufCh)
            return off;
        return -1;
    };
    const int bodyCh = safeStereoBusOffset(1);
    const int wireCh = safeStereoBusOffset(2);
    const int transientCh = safeStereoBusOffset(3);

    const auto rt = rtSettings_.read();
    if (panicPending_.exchange(false, std::memory_order_acq_rel)) {
        engine_.panic();
        midiCc.clearPerformance();
        pitchBendNorm_ = 0.0f;
    }

    const double beatsPerSample = std::clamp(std::isfinite(transport.bpm) ? transport.bpm : 138.0, 20.0, 400.0) / (60.0 * sampleRate_);
    auto nextMidi = midi.cbegin();
    bool audition = auditionPending_.exchange(false);
    float blockPeak = 0.0f;
    const auto renderSpan = [&](int start, int length) {
        auto position = transport;
        if (start != 0 && position.ppqPosition) *position.ppqPosition += start * beatsPerSample;
        const auto append = []<typename Event>(std::vector<Event>& events, const Event& value) {
            if (events.size() < events.capacity())
                events.push_back(value);
        };
        midiTriggers_.clear();
        midiNoteOffs_.clear();
        midiCcEvents_.clear();
        midiPressureEvents_.clear();

        for (; nextMidi != midi.cend(); ++nextMidi) {
            const auto meta = *nextMidi;
            if (meta.samplePosition >= start + length) break;
            if (meta.numBytes > 3) continue;
            const int offset = std::max(0, meta.samplePosition - start);
            const auto msg = meta.getMessage();
            const bool channelMatches = rt.midiChannelFilter == 0 || msg.getChannel() == rt.midiChannelFilter;
            if (msg.isController()) {
                const int ccNum = msg.getControllerNumber();
                const int ccVal = msg.getControllerValue();
                if (ccNum == 120 || ccNum == 123) {
                    append(midiCcEvents_, {
                        .sampleOffset = offset,
                        .controller = ccNum,
                        .value = ccVal,
                        .channel = msg.getChannel()
                    });
                    continue;
                }
                if (!channelMatches)
                    continue;
                if (ccNum < 120 && midiCc.isLearning())
                    midiCc.applyCc(ccNum, ccVal);
                if (ccNum == 121) {
                    midiCc.clearPerformance();
                    pitchBendNorm_ = 0.0f;
                    append(midiCcEvents_, {
                        .sampleOffset = offset,
                        .controller = ccNum,
                        .value = ccVal,
                        .channel = msg.getChannel()
                    });
                    continue;
                }
                if ((ccNum == 0 || ccNum == 32) && !midiCc.hasMapping(ccNum)) {
                    if (ccNum == 0) bankMsb_ = ccVal;
                    else bankLsb_ = ccVal;
                }
                if (ccNum == 64 && !midiCc.hasMapping(64)) {
                    append(midiCcEvents_, {
                        .sampleOffset = offset,
                        .controller = 64,
                        .value = rt.sustainInverted ? (127 - ccVal) : ccVal,
                        .channel = msg.getChannel()
                    });
                    continue;
                }
                append(midiCcEvents_, {
                    .sampleOffset = offset,
                    .controller = ccNum,
                    .value = ccVal,
                    .channel = msg.getChannel()
                });
                // Hosts send CC 120 and up on stop, so Learn skips them.
                if (ccNum < 120) {
                    displayLastController.store(ccNum);
                    displayControllerCount.fetch_add(1);
                }
                continue;
            }
            if (!channelMatches)
                continue;
            if (msg.isNoteOn()) {
                const float vel = suite::shapeCurve01(msg.getFloatVelocity(), rt.velocityCurve);
                const int noteNum = suite::applyScaleLock(msg.getNoteNumber(), rt.scaleLockRoot,
                                                          static_cast<suite::ScaleLockType>(rt.scaleLockType));
                displayLastNoteOn.store(noteNum);
                displayNoteOnCount.fetch_add(1);
                append(midiTriggers_, {
                    .sampleOffset = offset,
                    .noteNumber = noteNum,
                    .velocity = vel,
                    .audition = false,
                    .channel = msg.getChannel()
                });
            } else if (msg.isNoteOff()) {
                const int noteNum = suite::applyScaleLock(msg.getNoteNumber(), rt.scaleLockRoot,
                                                          static_cast<suite::ScaleLockType>(rt.scaleLockType));
                append(midiNoteOffs_, {
                    .sampleOffset = offset,
                    .noteNumber = noteNum,
                    .channel = msg.getChannel()
                });
            } else if (msg.isPitchWheel()) {
                pitchBendNorm_ = static_cast<float>(msg.getPitchWheelValue() - 8192) / 8192.0f;
            } else if (msg.isProgramChange()) {
                if (!rt.ignoreProgramChange) {
                    const int target = msg.getProgramChangeNumber();
                    if (target >= 0 && target < getNumPrograms()) {
                        pendingMidiProgram_.store(target, std::memory_order_release);
                        midiCc.clearPerformance();
                    }
                }
            } else if (msg.isChannelPressure()) {
                const float shaped = suite::shapeCurve01(static_cast<float>(msg.getChannelPressureValue()) / 127.0f,
                                                         rt.aftertouchCurve);
                append(midiPressureEvents_, {
                    .sampleOffset = offset,
                    .channel = msg.getChannel(),
                    .noteNumber = -1,
                    .value = std::clamp(static_cast<int>(std::lround(shaped * 127.0f)), 0, 127),
                    .polyphonic = false
                });
            } else if (msg.isAftertouch()) {
                const float shaped = suite::shapeCurve01(static_cast<float>(msg.getAfterTouchValue()) / 127.0f,
                                                         rt.aftertouchCurve);
                append(midiPressureEvents_, {
                    .sampleOffset = offset,
                    .channel = msg.getChannel(),
                    .noteNumber = msg.getNoteNumber(),
                    .value = std::clamp(static_cast<int>(std::lround(shaped * 127.0f)), 0, 127),
                    .polyphonic = true
                });
            }
        }

        if (audition) {
            audition = false;
            append(midiTriggers_, {
                .sampleOffset = 0,
                .noteNumber = 69, // A4
                .velocity = 1.0f,
                .audition = true,
                .channel = 1
            });
        }

        opensmacker::core::LayerOutputChannels layerOutputs;
        if (bodyCh >= 0) {
            layerOutputs.bodyLeft = buffer.getWritePointer(bodyCh, start);
            layerOutputs.bodyRight = buffer.getWritePointer(bodyCh + 1, start);
        }
        if (wireCh >= 0) {
            layerOutputs.wireLeft = buffer.getWritePointer(wireCh, start);
            layerOutputs.wireRight = buffer.getWritePointer(wireCh + 1, start);
        }
        if (transientCh >= 0) {
            layerOutputs.transientLeft = buffer.getWritePointer(transientCh, start);
            layerOutputs.transientRight = buffer.getWritePointer(transientCh + 1, start);
        }
        auto settings = currentSettings(&midiCc);
        const float pbRange = rt.pitchBendRangeOverride > 0 ? static_cast<float>(rt.pitchBendRangeOverride) : 2.0f;
        settings.synth.pitchBendSemitones = pitchBendNorm_ * pbRange;
        if (std::abs(rt.masterTuneA4Hz - 440.0) > 0.001 || std::abs(rt.masterTuneCents) > 0.001)
            settings.synth.fineCents += static_cast<float>(1200.0 * std::log2(rt.masterTuneA4Hz / 440.0) + rt.masterTuneCents);
        if (isMonoMain) {
            if (static_cast<std::size_t>(length) <= monoScratchR_.size()) {
                std::fill_n(monoScratchR_.data(), static_cast<std::size_t>(length), 0.0f);
                float* channelPointers[2] = { buffer.getWritePointer(0, start), monoScratchR_.data() };
                engine_.process(settings, position, midiTriggers_, channelPointers, 2, length,
                    midiCcEvents_, midiPressureEvents_, layerOutputs, midiNoteOffs_);
                float* outL = buffer.getWritePointer(0, start);
                for (int i = 0; i < length; ++i)
                    outL[i] = 0.5f * (outL[i] + monoScratchR_[static_cast<std::size_t>(i)]);
                blockPeak = std::max(blockPeak, engine_.currentPeak());
            }
        } else {
            float* channelPointers[2] = { buffer.getWritePointer(0, start), buffer.getWritePointer(1, start) };
            engine_.process(settings, position, midiTriggers_, channelPointers, 2, length,
                midiCcEvents_, midiPressureEvents_, layerOutputs, midiNoteOffs_);
            blockPeak = std::max(blockPeak, engine_.currentPeak());
        }
    };
    const int monoMaxSpan = isMonoMain ? static_cast<int>(monoScratchR_.size()) : 0;
    renderMidiCcSpans(midi, numSamples, midiCc, [&](int spanStart, int spanLen) {
        if (monoMaxSpan > 0 && spanLen > monoMaxSpan) {
            int pos = 0;
            while (pos < spanLen) {
                const int chunk = std::min(spanLen - pos, monoMaxSpan);
                renderSpan(spanStart + pos, chunk);
                pos += chunk;
            }
            return;
        }
        renderSpan(spanStart, spanLen);
    });

    auto& audioBridge = suite::StandaloneAudioBridge::instance();
    float* outL = buffer.getWritePointer(0);
    float* outR = isMonoMain ? nullptr : buffer.getWritePointer(1);
    audioBridge.mixMetronomeIfEnabled(outL, outR, numSamples, sampleRate_);
    const float* tapPtrs[2] = { buffer.getReadPointer(0), isMonoMain ? buffer.getReadPointer(0) : buffer.getReadPointer(1) };
    audioBridge.tapAudioBlock(tapPtrs, isMonoMain ? 1 : 2, numSamples);

    const auto& hit = engine_.lastTrigger();
    displayLastNote.store(hit.audition ? kAuditionNote : hit.note, std::memory_order_relaxed);
    displayLastVoice.store(hit.voice, std::memory_order_relaxed);
    displayVelocity.store(hit.velocity, std::memory_order_relaxed);

    // Keeps the highest peak until the editor exchanges it.
    float shownPeak = displayPeak.load(std::memory_order_relaxed);
    while (blockPeak > shownPeak && !displayPeak.compare_exchange_weak(shownPeak, blockPeak, std::memory_order_relaxed)) {
    }
    float beatPhase = -1.0f;
    if (hostTimeline) beatPhase = transport.isPlaying ? engine_.currentBeatPhase() : 1.0f;
    displayBeatPhase.store(beatPhase, std::memory_order_relaxed);
    displaySmackProgress.store(engine_.currentSmackProgress());
    displayTriggerCount.store(engine_.triggerSerial());
    displayLockedIn.store(engine_.isSmackLocked());
}

float OpenSmackerProcessor::animationBeatPhase(double seconds) const noexcept {
    const float hostPhase = displayBeatPhase.load(std::memory_order_relaxed);
    if (hostPhase >= 0.0f) return hostPhase;
    const auto beats = seconds * displayBpm.load(std::memory_order_relaxed) / 60.0;
    return static_cast<float>(beats - std::floor(beats));
}

double OpenSmackerProcessor::getTailLengthSeconds() const {
    if (midiCc.valueFor(opensmacker::params::kAmpEnabled) < 0.5f)
        return 0.0;

    const float releaseMs = midiCc.valueFor(opensmacker::params::kAmpRelease);
    const float reverbMix = midiCc.valueFor(opensmacker::params::kReverbMix);
    const float reverbGate = midiCc.valueFor(opensmacker::params::kReverbGate);
    const float reverbDecay = midiCc.valueFor(opensmacker::params::kReverbDecay);
    const float echoMix = midiCc.valueFor(opensmacker::params::kEchoMix);
    const double reverbTail = reverbMix > 0.001f
        ? std::max(reverbGate, std::min(reverbDecay * 0.60f, 900.0f)) * 0.001 : 0.0;
    const double echoTail = echoMix > 0.001f ? 0.9 : 0.0;
    return std::clamp(static_cast<double>(releaseMs) * 0.001 + std::max(reverbTail, echoTail), 0.0, 23.0);
}

juce::AudioProcessorEditor* OpenSmackerProcessor::createEditor() {
    return new OpenSmackerEditor(*this);
}

int OpenSmackerProcessor::getNumPrograms() {
    return static_cast<int>(opensmacker::presets::factoryPresets().size());
}

const juce::String OpenSmackerProcessor::getProgramName(int index) {
    const auto& presets = opensmacker::presets::factoryPresets();
    if (index >= 0 && index < static_cast<int>(presets.size())) {
        return presets[static_cast<size_t>(index)].name;
    }
    return {};
}

void OpenSmackerProcessor::setCurrentProgram(int index) {
    const auto& presets = opensmacker::presets::factoryPresets();
    if (index >= 0 && index < static_cast<int>(presets.size())) {
        currentProgram_ = index;
        synthModel_.store(2);
        opensmacker::presets::apply(presets[static_cast<size_t>(index)], parameters,
                                    [this](const juce::String& id) {
                                        if (isParamLocked(id)) return true;
                                        return extSettings_.rt.lockMasterSection
                                            && (id == opensmacker::params::kOutputGain
                                                || id == opensmacker::params::kLimiterEnabled
                                                || id == opensmacker::params::kLimiterCeiling);
                                    });
        if (!isParamLocked(opensmacker::params::kPreset)) {
            if (auto* param = parameters.getParameter(opensmacker::params::kPreset)) {
                param->setValueNotifyingHost(param->convertTo0to1(static_cast<float>(index)));
            }
        }
        parameters.state.setProperty("presetName", juce::String(presets[static_cast<size_t>(index)].name), nullptr);
        presetEdited_.store(false);
        updateHostDisplay(ChangeDetails().withProgramChanged(true).withNonParameterStateChanged(true));
        lastSession_.markDirty();
    }
}

juce::ValueTree OpenSmackerProcessor::copySoundState(bool includeWav) {
    auto state = parameters.copyState();
    state.setProperty("factoryBank", 2, nullptr);
    state.setProperty("synthModel", synthModel_.load(std::memory_order_relaxed), nullptr);
    state.setProperty("presetEdited", presetEdited_.load(), nullptr);
    juce::StringArray lockedParamIds;
    for (const auto& [id, locked] : paramLocks_) {
        if (locked.load(std::memory_order_relaxed))
            lockedParamIds.add(juce::String(id));
    }
    if (lockedParamIds.isEmpty())
        state.removeProperty("locked_params", nullptr);
    else
        state.setProperty("locked_params", lockedParamIds.joinIntoString(","), nullptr);
    state.removeProperty("locked_wav", nullptr);
    state.removeProperty("locked_wav_bank", nullptr);
    state.removeProperty("abSlot0", nullptr);
    state.removeProperty("abSlot1", nullptr);
    state.removeProperty("abActive", nullptr);
    state.removeProperty("editorWidth", nullptr);
    state.removeProperty("editorHeight", nullptr);
    if (includeWav && parameters.getRawParameterValue(opensmacker::params::kLockIn)->load() > 0.5f
        && engine_.isSmackLocked()) {
        const auto wavBank = engine_.wavCache().toBankWavBytes();
        if (!wavBank.empty())
            state.setProperty("locked_wav_bank", juce::MemoryBlock(wavBank.data(), wavBank.size()).toBase64Encoding(), nullptr);
    }
    return state;
}

void OpenSmackerProcessor::applySoundState(const juce::ValueTree& incoming, bool restoreWav) {
    if (!incoming.isValid() || !incoming.hasType(parameters.state.getType()))
        return;
    auto state = incoming.createCopy();
    state.removeChild(state.getChildWithName("MidiCcMappings"), nullptr);
    state.removeChild(state.getChildWithName("OpenAMExtendedSettings"), nullptr);
    const auto currentSchema = parameters.copyState();
    for (int i = 0; i < currentSchema.getNumChildren(); ++i) {
        const auto child = currentSchema.getChild(i);
        const auto id = child.getProperty("id").toString();
        if (id.isEmpty() || state.getChildWithProperty("id", id).isValid())
            continue;
        auto missing = child.createCopy();
        if (auto* param = parameters.getParameter(id))
            missing.setProperty("value", param->convertFrom0to1(param->getDefaultValue()), nullptr);
        state.addChild(missing, -1, nullptr);
    }
    // Earlier builds played every custom sound on the legacy model.
    const int bank = int(state.getProperty("factoryBank", 0));
    const bool legacySound = bank != 2 || bool(state.getProperty("customSound", false));
    const int savedModel = int(state.getProperty("synthModel", 1));
    synthModel_.store(legacySound ? 0 : savedModel, std::memory_order_relaxed);
    const bool edited = bool(state.getProperty("presetEdited", false));

    const bool hadWav = state.hasProperty("locked_wav_bank") || state.hasProperty("locked_wav");
    const auto wavProperty = state.hasProperty("locked_wav_bank") ? state.getProperty("locked_wav_bank").toString()
                                                                  : state.getProperty("locked_wav").toString();
    state.removeProperty("locked_wav", nullptr);
    state.removeProperty("locked_wav_bank", nullptr);
    state.removeProperty("abSlot0", nullptr);
    state.removeProperty("abSlot1", nullptr);
    state.removeProperty("abActive", nullptr);
    state.removeProperty("editorWidth", nullptr);
    state.removeProperty("editorHeight", nullptr);
    state.removeProperty("customSound", nullptr);
    state.removeProperty("presetEdited", nullptr);

    parameters.replaceState(state);
    presetEdited_.store(edited);
    const auto lockedProp = state.getProperty("locked_params").toString();
    juce::StringArray lockedIds;
    if (lockedProp.isNotEmpty())
        lockedIds.addTokens(lockedProp, ",", "");
    for (auto& [id, locked] : paramLocks_)
        locked.store(lockedIds.contains(juce::String(id)), std::memory_order_relaxed);
    if (const auto* preset = parameters.getRawParameterValue(opensmacker::params::kPreset))
        currentProgram_ = juce::jlimit(0, std::max(0, getNumPrograms() - 1), static_cast<int>(*preset));
    if (!legacySound && !state.hasProperty("presetName"))
        parameters.state.setProperty("presetName", getProgramName(currentProgram_), nullptr);

    if (!restoreWav)
        return;
    if (hadWav) {
        constexpr int kMaxBase64Chars = static_cast<int>((opensmacker::core::SmackWavCache::kMaxWavBytes / 3u + 1u) * 4u + 1024u);
        bool restored = false;
        if (wavProperty.length() <= kMaxBase64Chars) {
            juce::MemoryBlock block;
            if (block.fromBase64Encoding(wavProperty) && block.getSize() <= opensmacker::core::SmackWavCache::kMaxWavBytes) {
                const auto* bytePtr = static_cast<const uint8_t*>(block.getData());
                std::vector<uint8_t> wavBytes(bytePtr, bytePtr + block.getSize());
                restored = engine_.restoreLockedWav(wavBytes, currentSettings().synth.voiceMode);
            }
        }
        displayLockedIn.store(restored);
    } else {
        engine_.unlockSmack();
        displayLockedIn.store(false);
    }
}

void OpenSmackerProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = copySoundState(true);
    ab_.writeProperties(state);
    state.setProperty("editorWidth", editorWidth_.load(), nullptr);
    state.setProperty("editorHeight", editorHeight_.load(), nullptr);
    midiCc.writeState(state);
    if (auto extXml = extSettings_.toXml()) {
        if (auto prev = state.getChildWithName("OpenAMExtendedSettings"); prev.isValid())
            state.removeChild(prev, nullptr);
        state.appendChild(juce::ValueTree::fromXml(*extXml), nullptr);
    }
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void OpenSmackerProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (lastSession_.shouldIgnoreIncomingState())
        return;
    std::unique_ptr<juce::XmlElement> xmlState(getXmlFromBinary(data, sizeInBytes));
    if (xmlState == nullptr || !xmlState->hasTagName(parameters.state.getType()))
        return;
    {
        auto suppressDirty = lastSession_.suppressMarkingDirty();
        const bool prevLock = extSettings_.rt.lockMasterSection;
        const float prevDb = extSettings_.rt.masterVolumeDb;
        const int prevLimMode = extSettings_.rt.limiterMode;
        const float prevLimCeil = extSettings_.rt.limiterCeilingDb;
        const float prevOut = (prevLock && parameters.getParameter(opensmacker::params::kOutputGain))
            ? parameters.getParameter(opensmacker::params::kOutputGain)->getValue() : 0.0f;
        const float prevLimOn = (prevLock && parameters.getParameter(opensmacker::params::kLimiterEnabled))
            ? parameters.getParameter(opensmacker::params::kLimiterEnabled)->getValue() : 0.0f;
        const float prevCeil = (prevLock && parameters.getParameter(opensmacker::params::kLimiterCeiling))
            ? parameters.getParameter(opensmacker::params::kLimiterCeiling)->getValue() : 0.0f;

        auto state = juce::ValueTree::fromXml(*xmlState);
        if (state.hasProperty("editorWidth"))
            editorWidth_.store(juce::jlimit(suite::kMinEditorWidth, suite::kMaxEditorWidth, int(state.getProperty("editorWidth"))));
        if (state.hasProperty("editorHeight"))
            editorHeight_.store(juce::jlimit(suite::kMinEditorHeight, suite::kMaxEditorHeight, int(state.getProperty("editorHeight"))));
        const bool hadAb = ab_.readProperties(state);
        midiCc.restoreState(state);
        if (auto extTree = state.getChildWithName("OpenAMExtendedSettings"); extTree.isValid()) {
            if (auto extXml = extTree.createXml()) {
                suite::ExtendedSettings restored;
                restored.fromXml(extXml.get());
                if (prevLock) {
                    restored.rt.lockMasterSection = true;
                    restored.rt.masterVolumeDb = prevDb;
                    restored.rt.limiterMode = prevLimMode;
                    restored.rt.limiterCeilingDb = prevLimCeil;
                }
                extSettings_ = restored;
                rtSettings_.publish(extSettings_.rt);
            }
        }
        applySoundState(state, true);
        if (prevLock) {
            if (auto* p = parameters.getParameter(opensmacker::params::kOutputGain)) p->setValueNotifyingHost(prevOut);
            if (auto* p = parameters.getParameter(opensmacker::params::kLimiterEnabled)) p->setValueNotifyingHost(prevLimOn);
            if (auto* p = parameters.getParameter(opensmacker::params::kLimiterCeiling)) p->setValueNotifyingHost(prevCeil);
        }
        if (!hadAb)
            ab_.arm(copySoundState(true));
        if (undo_ != nullptr)
            undo_->resetHistory(ab_.active());
        if (auto* editor = getActiveEditor()) {
            const int width = editorWidth_.load();
            const int height = editorHeight_.load();
            if (auto* mm = juce::MessageManager::getInstanceWithoutCreating(); mm != nullptr && mm->isThisTheMessageThread()) {
                editor->setSize(width, height);
            } else {
                juce::Component::SafePointer<juce::AudioProcessorEditor> safeEditor(editor);
                juce::MessageManager::callAsync([safeEditor, width, height]() mutable {
                    if (safeEditor != nullptr)
                        safeEditor->setSize(width, height);
                });
            }
        }
    }
    lastSession_.onExternalStateRestored();
}

bool OpenSmackerProcessor::undo() {
    return undo_ != nullptr && undo_->undo();
}

bool OpenSmackerProcessor::redo() {
    return undo_ != nullptr && undo_->redo();
}

bool OpenSmackerProcessor::canUndo() { return undo_ != nullptr && undo_->canUndo(); }

bool OpenSmackerProcessor::canRedo() const { return undo_ != nullptr && undo_->canRedo(); }

void OpenSmackerProcessor::selectAbSlot(int slot) {
    ab_.select(slot,
               [this] { return copySoundState(true); },
               [this, slot](const juce::ValueTree& tree) {
                   if (undo_ != nullptr)
                       undo_->switchSlot(slot, [this, &tree] { applySoundState(tree, true); });
                   else
                       applySoundState(tree, true);
               });
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
    lastSession_.markDirty();
}

void OpenSmackerProcessor::copyAbSlot(int from, int to) {
    ab_.copy(from, to,
             [this] { return copySoundState(true); },
             [this](const juce::ValueTree& tree) {
                 if (undo_ != nullptr)
                     undo_->suppressDuring([this, &tree] { applySoundState(tree, true); });
                 else
                     applySoundState(tree, true);
             });
    if (undo_ != nullptr)
        undo_->clearSlot(to);
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
    lastSession_.markDirty();
}

void OpenSmackerProcessor::setEditorSize(int width, int height) noexcept {
    const int w = juce::jlimit(suite::kMinEditorWidth, suite::kMaxEditorWidth, width);
    const int h = juce::jlimit(suite::kMinEditorHeight, suite::kMaxEditorHeight, height);
    const int prevW = editorWidth_.exchange(w);
    const int prevH = editorHeight_.exchange(h);
    if (getActiveEditor() != nullptr && (prevW != w || prevH != h))
        lastSession_.markDirty();
}

void OpenSmackerProcessor::setPresetDocumentsRoot(juce::File documentsRoot) {
    presetDocumentsRoot_ = std::move(documentsRoot);
}

suite::PresetStore OpenSmackerProcessor::presetStore() const {
    return suite::PresetStore("openSmacker", presetDocumentsRoot_);
}

bool OpenSmackerProcessor::saveUserPreset(const juce::String& name) {
    const auto clean = suite::PresetStore::cleanName(name);
    if (clean.isEmpty() || !presetStore().saveUserPreset(clean, currentPresetXml()))
        return false;
    parameters.state.setProperty("presetName", clean, nullptr);
    presetEdited_.store(false);
    return true;
}

bool OpenSmackerProcessor::renameUserPreset(const juce::String& oldName, const juce::String& newName) {
    return presetStore().renameUserPreset(oldName, newName);
}

bool OpenSmackerProcessor::deleteUserPreset(const juce::String& name) {
    return presetStore().deleteUserPreset(name);
}

juce::String OpenSmackerProcessor::currentPresetXml() {
    if (auto xml = copySoundState(true).createXml())
        return xml->toString();
    return {};
}

bool OpenSmackerProcessor::loadUserPresetXml(const juce::String& name, const juce::String& xml) {
    if (auto parsed = juce::parseXML(xml)) {
        auto tree = juce::ValueTree::fromXml(*parsed);
        if (!tree.isValid())
            return false;
        std::vector<std::pair<juce::String, float>> lockedValues;
        for (const auto& [id, locked] : paramLocks_) {
            if (!locked.load(std::memory_order_relaxed))
                continue;
            const juce::String paramId(id);
            if (auto* param = parameters.getParameter(paramId))
                lockedValues.emplace_back(paramId, param->getValue());
        }
        const bool lockMaster = extSettings_.rt.lockMasterSection;
        const float prevOut = (lockMaster && parameters.getParameter(opensmacker::params::kOutputGain))
            ? parameters.getParameter(opensmacker::params::kOutputGain)->getValue() : 0.0f;
        const float prevLimOn = (lockMaster && parameters.getParameter(opensmacker::params::kLimiterEnabled))
            ? parameters.getParameter(opensmacker::params::kLimiterEnabled)->getValue() : 0.0f;
        const float prevCeil = (lockMaster && parameters.getParameter(opensmacker::params::kLimiterCeiling))
            ? parameters.getParameter(opensmacker::params::kLimiterCeiling)->getValue() : 0.0f;
        applySoundState(tree, true);
        unlockAllParams();
        for (const auto& [paramId, normValue] : lockedValues) {
            setParamLocked(paramId, true);
            if (auto* param = parameters.getParameter(paramId))
                param->setValueNotifyingHost(normValue);
        }
        if (lockMaster) {
            if (auto* p = parameters.getParameter(opensmacker::params::kOutputGain)) p->setValueNotifyingHost(prevOut);
            if (auto* p = parameters.getParameter(opensmacker::params::kLimiterEnabled)) p->setValueNotifyingHost(prevLimOn);
            if (auto* p = parameters.getParameter(opensmacker::params::kLimiterCeiling)) p->setValueNotifyingHost(prevCeil);
        }
        parameters.state.setProperty("presetName", name, nullptr);
        presetEdited_.store(false);
        updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
        lastSession_.markDirty();
        return true;
    }
    return false;
}

bool OpenSmackerProcessor::loadUserPreset(const juce::String& name) {
    const auto xml = presetStore().loadUserPreset(name);
    return xml.isNotEmpty() && loadUserPresetXml(name, xml);
}

std::vector<uint8_t> OpenSmackerProcessor::exportHitWav() const {
    if (engine_.isSmackLocked()) {
        auto locked = engine_.wavCache().toWavBytes();
        if (!locked.empty())
            return locked;
    }
    opensmacker::core::SmackEngine offline;
    const double rate = getSampleRate() > 8000.0 ? getSampleRate() : 48000.0;
    offline.prepare(rate);
    auto settings = currentSettings(&midiCc);
    settings.lockIn = true;
    settings.synth.fullAdsrEnabled = false;
    offline.renderLockedHitOffline(settings);
    return offline.wavCache().toWavBytes();
}

juce::File OpenSmackerProcessor::createHitWavFile() const {
    const auto bytes = exportHitWav();
    if (bytes.empty())
        return {};
    auto directory = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("Alan Marcero")
                         .getChildFile("openSmacker");
    directory.createDirectory();
    auto file = directory.getNonexistentChildFile("openSmacker-hit", ".wav", false);
    if (!file.replaceWithData(bytes.data(), bytes.size()))
        return {};
    return file;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new OpenSmackerProcessor();
}
