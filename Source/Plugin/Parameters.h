#pragma once

#include "SmackEngine.h"
#include "suite/EqNotes.h"

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include <utility>
#include <vector>

namespace opensmacker::params {

inline constexpr const char* kVoiceMode = "voice_mode";
inline constexpr const char* kRootNote = "root_note";
inline constexpr const char* kKeyTracking = "key_tracking";
inline constexpr const char* kSweepOctaves = "sweep_octaves";
inline constexpr const char* kSweepMs = "sweep_ms";
inline constexpr const char* kSweepShape = "sweep_shape";
inline constexpr const char* kSnapOctaves = "snap_octaves";
inline constexpr const char* kSnapMs = "snap_ms";

inline constexpr const char* kBodyCharacter = "body_character";
inline constexpr const char* kBodyRing = "tone_q";
inline constexpr const char* kBodyDecay = "body_decay_ms";
inline constexpr const char* kBodyShape = "tone_shape";
inline constexpr const char* kBodyScoop = "body_scoop";
inline constexpr const char* kBodyLevel = "tone_level";
inline constexpr const char* kBodyHighPass = "body_hpf";
inline constexpr const char* kBodyLowPass = "body_lpf";
inline constexpr const char* kPreShift = "pre_shift_ms";

inline constexpr const char* kWireType = "noise_type";
inline constexpr const char* kWireAttack = "noise_attack";
inline constexpr const char* kWireHold = "noise_hold";
inline constexpr const char* kWireDecay = "wire_decay_ms";
inline constexpr const char* kWireShape = "noise_shape";
inline constexpr const char* kWireTension = "wire_tension";
inline constexpr const char* kWireWidth = "noise_stereo_width";
inline constexpr const char* kWireLevel = "noise_level";
inline constexpr const char* kWireHighPass = "noise_hpf";
inline constexpr const char* kWireLowPass = "noise_lpf";

inline constexpr const char* kClickType = "click_type";
inline constexpr const char* kClickLevel = "click_level";
inline constexpr const char* kClickHz = "click_hz";
inline constexpr const char* kClickMs = "click_ms";
inline constexpr const char* kClickPunch = "click_punch";
inline constexpr const char* kClickHighPass = "transient_hpf";
inline constexpr const char* kClickLowPass = "transient_lpf";

inline constexpr const char* kAmpEnabled = "amp_enabled";
inline constexpr const char* kMonoMode = "mono_mode";
inline constexpr const char* kAmpAttack = "amp_attack_ms";
inline constexpr const char* kAmpDecay = "amp_decay_ms";
inline constexpr const char* kAmpSustain = "amp_sustain";
inline constexpr const char* kAmpRelease = "amp_release_ms";
inline constexpr const char* kFreeze = "lock_in";

inline constexpr const char* kFlamStrokes = "pre_bursts";
inline constexpr const char* kFlamSpacing = "pre_spread";
inline constexpr const char* kFlamDecay = "pre_decay";
inline constexpr const char* kFlamHumanize = "pre_jitter";
inline constexpr const char* kFlamWidth = "flam_spread";
inline constexpr const char* kFlamLevel = "pre_level";

inline constexpr const char* kRollEnabled = "roll_enabled";
inline constexpr const char* kRollRate = "roll_subdivision";
inline constexpr const char* kRollProbability = "roll_probability";
inline constexpr const char* kRollVelocity = "roll_velocity";
inline constexpr const char* kRollAccent = "roll_accent_velocity";
inline constexpr const char* kRollAccentEvery = "roll_accent_every";

inline constexpr const char* kBodyVelocity = "body_velocity_depth";
inline constexpr const char* kWireVelocity = "wire_velocity_depth";
inline constexpr const char* kClickVelocity = "transient_velocity_depth";
inline constexpr const char* kBodyPressure = "body_aftertouch_depth";
inline constexpr const char* kWirePressure = "wire_aftertouch_depth";
inline constexpr const char* kClickPressure = "transient_aftertouch_depth";

inline constexpr const char* kClockSync = "clock_sync";
inline constexpr const char* kTempoBpm = "tempo_bpm";
inline constexpr const char* kTimeSignature = "time_sig";

inline constexpr const char* kReverseEnabled = "reverse_on";
inline constexpr const char* kReverseMode = "reverse_mode";
inline constexpr const char* kReverseMix = "reverse_mix";
inline constexpr const char* kDistType = "dist_type";
inline constexpr const char* kDistDrive = "dist_drive";
inline constexpr const char* kDistTone = "dist_tone";
inline constexpr const char* kDistMix = "dist_mix";
inline constexpr const char* kCompThresh = "comp_thresh";
inline constexpr const char* kCompRatio = "comp_ratio";
inline constexpr const char* kCompAttack = "comp_attack";
inline constexpr const char* kCompRelease = "comp_release";
inline constexpr const char* kCompMakeup = "comp_makeup";
inline constexpr const char* kCompMix = "comp_mix";
inline constexpr const char* kEchoMix = "echo_mix";
inline constexpr const char* kReverbSize = "reverb_size";
inline constexpr const char* kReverbDecay = "reverb_decay";
inline constexpr const char* kReverbDamp = "reverb_damp";
inline constexpr const char* kReverbGate = "reverb_gate_ms";
inline constexpr const char* kReverbMix = "reverb_mix";

inline constexpr const char* kStereoWidth = "stereo_width";
inline constexpr const char* kEqLowFreq = "eq_low_freq";
inline constexpr const char* kEqLowDb = "eq_low_db";
inline constexpr const char* kEqMidFreq = "eq_mid_freq";
inline constexpr const char* kEqMidDb = "eq_mid_db";
inline constexpr const char* kEqHighFreq = "eq_high_freq";
inline constexpr const char* kEqHighDb = "eq_high_db";
inline constexpr const char* kOutput = "output_db";
inline constexpr const char* kLimiterEnabled = "limiter_enabled";
inline constexpr const char* kCeiling = "ceiling_db";
inline constexpr const char* kMidiVolume = "midi_volume";
inline constexpr const char* kMidiExpression = "midi_expression";
inline constexpr const char* kMidiBrightness = "midi_brightness";

inline constexpr std::array<std::pair<int, int>, 9> kTimeSignatures{
    { { 4, 4 }, { 3, 4 }, { 2, 4 }, { 5, 4 }, { 6, 4 }, { 6, 8 }, { 7, 8 }, { 9, 8 }, { 12, 8 } }
};

struct Binding {
    const char* id;
    void (*apply)(core::EngineSettings& settings, float value);
};

[[nodiscard]] juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
[[nodiscard]] const std::vector<Binding>& engineBindings();
[[nodiscard]] double beatsPerBarForSignature(int index) noexcept;
[[nodiscard]] juce::String noteName(int midiNote);
[[nodiscard]] juce::String formatHz(float hz);

} // namespace opensmacker::params
