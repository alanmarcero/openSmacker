#include "Panels.h"

#include "Displays.h"
#include "Parameters.h"
#include "Theme.h"
#include "suite/EqNotes.h"

#include <algorithm>
#include <array>
#include <numeric>
#include <ranges>

namespace opensmacker::ui {
namespace {

using Routing = const ParameterRouting&;

constexpr int kCardGap = 8;
constexpr int kControlGap = 4;
constexpr bool kAdvanced = true;

enum class Header { top, side, compact };
// The room around the controls, in the order of Header.
const std::array<juce::BorderSize<int>, 3> kInsets{ { { 43, 0, 4, 0 }, { 8, 136, 8, 0 }, { 22, 0, 2, 0 } } };

struct CardSpec {
    const char* title;
    juce::Colour accent;
    std::vector<std::vector<ControlSpec>> rows;
    Header header = Header::top;
    // The essential view hides the card while this is false.
    bool (*isUseful)(Routing routing) = nullptr;
};

// The essential view puts all controls of a card on one line.
class Card final : public Cell {
public:
    Card(OpenSmackerProcessor& processor, CardSpec spec)
        : routing_(processor.routing()), spec_(std::move(spec)), inset_(kInsets[static_cast<size_t>(spec_.header)]) {
        setComponentID(spec_.title);
        std::ranges::for_each(spec_.rows, [&](const std::vector<ControlSpec>& row) {
            rows_.emplace_back();
            std::ranges::for_each(row, [&](const ControlSpec& control) { addToLastRow(makeControl(processor, control, spec_.accent)); });
        });
    }

    void addToLastRow(std::unique_ptr<Cell> cell) {
        addAndMakeVisible(*cell);
        rows_.back().push_back(cell.get());
        cells_.push_back(std::move(cell));
    }

    void refresh() override {
        setVisible(isAdvanced_ || spec_.isUseful == nullptr || spec_.isUseful(routing_));
        std::ranges::for_each(cells_, [](const auto& cell) { cell->refresh(); });
    }

    void setAdvanced(bool isAdvanced) override {
        isAdvanced_ = isAdvanced;
        std::ranges::for_each(cells_, [isAdvanced](const auto& cell) { cell->setAdvanced(isAdvanced); });
        std::vector<Cell*> line;
        std::ranges::for_each(rows_, [&line](const auto& row) { std::ranges::copy(row, std::back_inserter(line)); });
        lines_ = { line };
        if (isAdvanced || spec_.header == Header::compact) lines_ = rows_;
        resized();
    }

    [[nodiscard]] Width width() const override {
        if (spec_.header == Header::compact) return { 192, 0.0f };
        const auto addShare = [](float sum, const Cell* cell) { return sum + static_cast<float>(cell->isVisible()) * cell->width().share; };
        const float share = std::accumulate(lines_.begin(), lines_.end(), 0.0f, [&addShare](float widest, const auto& line) {
            return std::max(widest, std::accumulate(line.begin(), line.end(), 0.0f, addShare));
        });
        return { 2 * kPadding + inset_.getLeft(), share };
    }

    void paint(juce::Graphics& g) override {
        g.setColour(theme::kSteel);
        g.fillRoundedRectangle(getLocalBounds().toFloat(), theme::kCardCorner);
        g.setColour(theme::kText);
        if (spec_.header == Header::compact) {
            g.setFont(juce::FontOptions(kLabelFont, juce::Font::bold));
            g.drawText(spec_.title, 10, 4, getWidth() - 20, 18, juce::Justification::centredLeft);
            return;
        }
        g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
        g.drawText(spec_.title, 33, 5, getWidth() - 48, 38, juce::Justification::centredLeft);
        g.setColour(spec_.accent);
        g.fillEllipse(15.0f, 21.0f, 7.0f, 7.0f);
    }

    void resized() override {
        if (lines_.empty()) return;
        auto area = inset_.subtractedFrom(getLocalBounds()).reduced(kPadding, 0);
        const int count = static_cast<int>(lines_.size());
        const int gaps = kControlGap * (count - 1);
        const int height = std::min(kMaxLineHeight, (area.getHeight() - gaps) / count);
        area = area.withSizeKeepingCentre(area.getWidth(), count * height + gaps);
        std::ranges::for_each(lines_, [&](const auto& line) {
            layoutRow(area.removeFromTop(height), line, kControlGap);
            area.removeFromTop(kControlGap);
        });
    }

private:
    static constexpr int kPadding = 8;
    // Keeps a title next to its dial in a high window.
    static constexpr int kMaxLineHeight = 123;

    void visibilityChanged() override {
        if (auto* page = getParentComponent()) page->resized();
    }

    const ParameterRouting& routing_;
    CardSpec spec_;
    juce::BorderSize<int> inset_;
    bool isAdvanced_ = false;
    std::vector<std::unique_ptr<Cell>> cells_;
    std::vector<std::vector<Cell*>> rows_;
    // The rows of the current view.
    std::vector<std::vector<Cell*>> lines_;
};

using core::kSilentLevel;

const Rule kNotFrozen{ [](Routing r) { return r.displayValue(params::kFreeze) < 0.5f; }, "Turn off Freeze to use this." };
// Grace strokes and swells are one-shots even with Hold on.
const Rule kOneShot{ [](Routing r) {
    return r.displayValue(params::kAmpEnabled) < 0.5f || r.displayValue(params::kFlamStrokes) > 1.0f
        || r.displayValue(params::kReverseEnabled) > 0.5f || r.displayValue(params::kReverseMode) > 0.5f;
}, "Turn off Hold MIDI notes to use this." };
const Rule kHeld{ [](Routing r) { return r.displayValue(params::kAmpEnabled) > 0.5f; }, "Turn on Hold MIDI notes to use this." };
const Rule kHasDive{ [](Routing r) { return r.displayValue(params::kSweepOctaves) > kSilentLevel; }, "Raise Dive range above 0 oct to use this." };
const Rule kHasSnap{ [](Routing r) { return r.displayValue(params::kSnapOctaves) > kSilentLevel; }, "Raise Snap range above 0 oct to use this." };
const Rule kHasBody{ [](Routing r) { return r.displayValue(params::kBodyLevel) > kSilentLevel; }, "Raise the Body level above 0% to use this." };
const Rule kHasWires{ [](Routing r) { return r.displayValue(params::kWireLevel) > kSilentLevel; }, "Raise the Wires level above 0% to use this." };
const Rule kHasTransient{ [](Routing r) { return r.displayValue(params::kClickLevel) > kSilentLevel; }, "Raise the Transient level above 0% to use this." };
const Rule kHasLimiter{ [](Routing r) { return r.displayValue(params::kLimiterEnabled) > 0.5f; }, "Turn on Limiter to use this." };
const Rule kHasFlam{ [](Routing r) { return r.displayValue(params::kFlamStrokes) > 1.0f; }, "Raise Strokes above 1 to use this." };
const Rule kHasRoll{ [](Routing r) { return r.displayValue(params::kRollEnabled) > 0.5f; }, "Turn on Roll to use this." };
const Rule kHasSoftHits{ [](Routing r) { return r.displayValue(params::kRollAccentEvery) > 1.0f; }, "Raise Accent every above 1 to use this." };
const Rule kPicksMode{ [](Routing r) { return r.displayValue(params::kReverseEnabled) < 0.5f; }, "Turn off Reverse MIDI to pick a mode." };
const Rule kHasReverse{ [](Routing r) { return r.displayValue(params::kReverseEnabled) > 0.5f || r.displayValue(params::kReverseMode) > 0.5f; },
                        "Turn on Reverse MIDI or pick a sync mode to use this." };
const Rule kHasDrive{ [](Routing r) { return r.displayValue(params::kDistDrive) > kSilentLevel; }, "Raise Drive above 0% to use this." };
const Rule kHasDriveMix{ [](Routing r) { return r.displayValue(params::kDistMix) > kSilentLevel; }, "Raise Mix above 0% to use this." };
const Rule kHasCompressor{ [](Routing r) { return r.displayValue(params::kCompMix) > kSilentLevel; }, "Raise Mix above 0% to use this." };
const Rule kHasReverb{ [](Routing r) { return r.displayValue(params::kReverbMix) > kSilentLevel; }, "Raise Mix above 0% to use this." };

} // namespace

void Page::addToLastRow(std::unique_ptr<Cell> cell) {
    addAndMakeVisible(*cell);
    cell->setAdvanced(isAdvanced_);
    rows_.back().cells.push_back(cell.get());
    cells_.push_back(std::move(cell));
}

void Page::refresh() {
    std::ranges::for_each(cells_, [](const auto& cell) { cell->refresh(); });
}

void Page::setAdvanced(bool isAdvanced) {
    isAdvanced_ = isAdvanced;
    std::ranges::for_each(cells_, [isAdvanced](const auto& cell) { cell->setAdvanced(isAdvanced); });
    refresh();
    resized();
}

void Page::resized() {
    const auto own = [](int sum, const Row& row) { return sum + row.height; };
    const int gaps = kCardGap * (static_cast<int>(rows_.size()) - 1);
    const int left = getHeight() - gaps - std::accumulate(rows_.begin(), rows_.end(), 0, own);
    const auto sharing = static_cast<int>(std::ranges::count(rows_, 0, &Row::height));
    const int shared = left / std::max(1, sharing);
    auto area = getLocalBounds();
    std::ranges::for_each(rows_, [&](const Row& row) {
        layoutRow(area.removeFromTop(row.height > 0 ? row.height : shared), row.cells, kCardGap);
        area.removeFromTop(kCardGap);
    });
}

std::unique_ptr<Page> makeHitPage(OpenSmackerProcessor& processor) {
    const auto card = [&processor](CardSpec spec) { return std::make_unique<Card>(processor, std::move(spec)); };
    auto page = std::make_unique<Page>(544, 840);

    page->addRow(108,
        makeStage(processor, { params::kVoiceMode, "Drum", "Choose the drum. It sets the partials of the body.", { kNotFrozen } }),
        card({ "MIDI playback", theme::kCyan, {
            { { params::kAmpEnabled, "Hold MIDI notes", "Let a note ring until its key goes up, with the MIDI envelope.", { kNotFrozen } } },
            { { params::kMonoMode, "Mono", "Let each hit stop the one before it." },
              { params::kFreeze, "Freeze", "Keep this hit as it is and play it on every key." } } }, Header::compact }));

    page->addRow(0,
        card({ "Pitch dive", theme::kCyan, {
            { { params::kRootNote, "Root", "The pitch of C3, the key that Audition and Roll play.", { kNotFrozen } },
              { params::kKeyTracking, "Tracking", "How far the pitch follows the keys, counted from C3. 0% plays every key at Root.", { kNotFrozen } },
              { params::kSweepOctaves, "Dive range", "How far above the note the hit starts.", { kNotFrozen } },
              { params::kSweepMs, "Dive time", "Time until the pitch reaches the note.", { kNotFrozen, kHasDive } } },
            { { params::kSweepShape, "Dive curve", "Higher values drop faster at the start.", { kNotFrozen, kHasDive }, kAdvanced },
              { params::kSnapOctaves, "Snap range", "A second, faster dive on top, for a harder attack.", { kNotFrozen }, kAdvanced },
              { params::kSnapMs, "Snap time", "Length of the fast dive.", { kNotFrozen, kHasSnap }, kAdvanced } } } }),
        card({ "Body", theme::kMint, {
            { { params::kBodyLevel, "Level", "Level of the drum head. At 0% it still moves loose snare wires." },
              { params::kBodyRing, "Ring", "How long the overtones of the drum ring.", { kNotFrozen, kOneShot, kHasBody } } },
            { { params::kBodyCharacter, "Shell", "Choose the resonator of the drum body.", { kNotFrozen, kHasBody }, kAdvanced },
              { params::kBodyScoop, "Box cut", "Carve low-mid boxiness out of the drum body.", { kNotFrozen, kHasBody }, kAdvanced } },
            { { params::kBodyHighPass, "High pass", "Cut the body below this frequency.", { kHasBody }, kAdvanced },
              { params::kBodyLowPass, "Low pass", "Cut the body above this frequency.", { kHasBody }, kAdvanced } } } }),
        card({ "Wires", theme::kCyan, {
            { { params::kWireType, "Source", "Choose what sizzles below the head.", { kNotFrozen, kHasWires } },
              { params::kWireLevel, "Level", "Level of the wires." },
              { params::kWireTension, "Tension", "Tighter wires sound higher and rattle less.", { kNotFrozen, kHasWires } },
              { params::kWireWidth, "Width", "Spread the wires between left and right.", { kNotFrozen, kHasWires } } },
            { { params::kWireAttack, "Attack", "Fade the wires in.", { kNotFrozen, kOneShot, kHasWires }, kAdvanced },
              { params::kWireHold, "Hold", "Time before the wires start to fade.", { kNotFrozen, kOneShot, kHasWires }, kAdvanced },
              { params::kWireHighPass, "High pass", "Cut the wires below this frequency.", { kHasWires }, kAdvanced },
              { params::kWireLowPass, "Low pass", "Cut the wires above this frequency.", { kHasWires }, kAdvanced } } } }));

    page->addRow(0,
        card({ "Transient", theme::kAmber, {
            { { params::kClickType, "Source", "Choose what strikes the drum.", { kNotFrozen, kHasTransient } },
              { params::kClickLevel, "Level", "Level of the strike." },
              { params::kClickHz, "Tone", "Pitch of the strike.", { kNotFrozen, kHasTransient } },
              { params::kClickMs, "Length", "Length of the strike.", { kNotFrozen, kHasTransient } },
              { params::kClickPunch, "Punch", "Boost the first milliseconds of the whole hit.", { kNotFrozen } } },
            { { params::kClickHighPass, "High pass", "Cut the strike below this frequency.", { kHasTransient }, kAdvanced },
              { params::kClickLowPass, "Low pass", "Cut the strike above this frequency.", { kHasTransient }, kAdvanced } } } }),
        card({ "Tail", theme::kMint, {
            { { params::kBodyDecay, "Body decay", "Time until the drum head is silent.", { kNotFrozen, kOneShot } },
              { params::kBodyShape, "Body curve", "Higher values fade faster at the start.", { kNotFrozen, kOneShot } },
              { params::kPreShift, "Pre-shift", "Pull wire air in before the main strike lands.", { kNotFrozen, kOneShot }, kAdvanced } },
            { { params::kWireDecay, "Wire decay", "Time until the wires are silent.", { kNotFrozen, kOneShot, kHasWires }, false, theme::kCyan },
              { params::kWireShape, "Wire curve", "Higher values fade faster at the start.", { kNotFrozen, kOneShot, kHasWires }, false, theme::kCyan } } },
            Header::top, [](Routing r) { return r.displayValue(params::kAmpEnabled) < 0.5f; } }),
        card({ "MIDI envelope", theme::kCyan, {
            { { params::kAmpAttack, "Attack", "Time from the key to full level.", { kNotFrozen, kHeld } },
              { params::kAmpDecay, "Decay", "Time from full level to Sustain.", { kNotFrozen, kHeld } } },
            { { params::kAmpSustain, "Sustain", "Level while the key is down.", { kNotFrozen, kHeld } },
              { params::kAmpRelease, "Release", "Time to silence after the key goes up.", { kNotFrozen, kHeld } } } },
            Header::top, [](Routing r) { return r.displayValue(params::kAmpEnabled) > 0.5f; } }));

    auto output = card({ "Output", theme::kMint, {
        { { .id = params::kEqLowDb, .title = "Low EQ", .tip = suite::eq::kLowTip, .noteId = params::kEqLowFreq },
          { .id = params::kEqMidDb, .title = "Mid EQ", .tip = suite::eq::kMidTip, .noteId = params::kEqMidFreq },
          { .id = params::kEqHighDb, .title = "High EQ", .tip = suite::eq::kHighTip, .noteId = params::kEqHighFreq },
          { params::kStereoWidth, "Width", "0% is mono. Above 100% only the range above 250 Hz gets wider." },
          { params::kOutput, "Output", "Level before the limiter." },
          { params::kCeiling, "Ceiling", "The highest peak that leaves the plugin.", { kHasLimiter } },
          { params::kLimiterEnabled, "Limiter", "Hold every peak below Ceiling." } } } });
    output->addToLastRow(makePeakMeter(processor));
    page->addRow(148, std::move(output));
    return page;
}

std::unique_ptr<Page> makePerformPage(OpenSmackerProcessor& processor) {
    const auto card = [&processor](CardSpec spec) { return std::make_unique<Card>(processor, std::move(spec)); };
    auto page = std::make_unique<Page>(528, 528);

    page->addRow(0, card({ "Flam", theme::kAmber, {
        { { params::kFlamStrokes, "Strokes", "Strokes for each note. The last one is the full hit." },
          { params::kFlamSpacing, "Spacing", "Time between the strokes.", { kHasFlam } },
          { params::kFlamLevel, "Level", "Level of the strokes before the full hit.", { kHasFlam } },
          { params::kFlamDecay, "Decay", "Length of the strokes before the full hit.", { kHasFlam }, kAdvanced },
          { params::kFlamHumanize, "Humanize", "Vary the time of each stroke.", { kHasFlam }, kAdvanced },
          { params::kFlamWidth, "Width", "Move the strokes between left and right.", { kHasFlam }, kAdvanced } } }, Header::side }));

    page->addRow(0, card({ "Roll", theme::kAmber, {
        { { params::kRollEnabled, "Roll", "Play Root in time while the host runs." },
          { params::kRollRate, "Rate", "Note length of each step.", { kHasRoll } },
          { params::kRollVelocity, "Velocity", "Velocity of the hits between the accents.", { kHasRoll, kHasSoftHits } },
          { params::kRollAccent, "Accent", "Velocity of the accents.", { kHasRoll } },
          { params::kRollAccentEvery, "Accent every", "Steps from one accent to the next.", { kHasRoll }, kAdvanced },
          { params::kRollProbability, "Probability", "Chance that a step plays.", { kHasRoll }, kAdvanced } } }, Header::side }));

    page->addRow(0,
        card({ "Velocity", theme::kMint, {
            { { params::kBodyVelocity, "Body", "How much velocity changes the level of the body.", { kHasBody } },
              { params::kWireVelocity, "Wire", "How much velocity changes the level of the wires.", { kHasWires }, false, theme::kCyan },
              { params::kClickVelocity, "Transient", "How much velocity changes the level of the transient.", { kHasTransient }, false, theme::kAmber } } }, Header::side }),
        card({ "Pressure", theme::kMint, {
            { { params::kBodyPressure, "Body", "How much aftertouch raises the body.", { kHasBody } },
              { params::kWirePressure, "Wire", "How much aftertouch raises the wires.", { kHasWires }, false, theme::kCyan },
              { params::kClickPressure, "Transient", "How much aftertouch raises the transient.", { kHasTransient }, false, theme::kAmber } } }, Header::side }));

    page->addRow(0,
        card({ "Clock", theme::kMint, {
            { { params::kClockSync, "Host sync", "Follow the tempo and beat of the host. Without a host, Tempo counts." },
              { params::kTempoBpm, "Tempo", "Tempo while Host sync is off or there is no host." },
              { params::kTimeSignature, "Time signature", "Bar length. With Host sync on, 4/4 takes the bar length of the host." } } }, Header::side }),
        card({ "MIDI", theme::kMint, {
            { { params::kMidiVolume, "Volume", "Scales the output together with CC 7." },
              { params::kMidiExpression, "Expression", "Scales the output together with CC 11." },
              { params::kMidiBrightness, "Brightness", "Lower values darken the output, together with CC 74." } } }, Header::side }));
    return page;
}

std::unique_ptr<Page> makeEffectsPage(OpenSmackerProcessor& processor) {
    const auto card = [&processor](CardSpec spec) { return std::make_unique<Card>(processor, std::move(spec)); };
    auto page = std::make_unique<Page>(528, 528);

    page->addRow(0, card({ "Reverse", theme::kAmber, {
        { { params::kReverseEnabled, "Reverse MIDI", "Turn every hit into a swell that ends on the next beat. CC 20 does the same." },
          { params::kReverseMode, "Sync mode", "Choose where the swell ends.", { kPicksMode } },
          { params::kReverseMix, "Mix", "Level of the swell against the plain hit.", { kHasReverse } } } }, Header::side }));

    page->addRow(0, card({ "Drive", theme::kAmber, {
        { { params::kDistType, "Type", "Choose the kind of distortion.", { kHasDriveMix, kHasDrive } },
          { params::kDistDrive, "Drive", "How hard the hit is pushed.", { kHasDriveMix } },
          { params::kDistTone, "Tone", "Darken or brighten the distortion.", { kHasDriveMix, kHasDrive }, kAdvanced },
          { params::kDistMix, "Mix", "Level of the distortion against the clean hit." } } }, Header::side }));

    page->addRow(0, card({ "Compressor", theme::kMint, {
        { { params::kCompThresh, "Threshold", "Level where the compressor starts to work.", { kHasCompressor } },
          { params::kCompRatio, "Ratio", "How much the compressor holds back above Threshold.", { kHasCompressor } },
          { params::kCompAttack, "Attack", "Time until the compressor reacts.", { kHasCompressor }, kAdvanced },
          { params::kCompRelease, "Release", "Time until the compressor lets go.", { kHasCompressor }, kAdvanced },
          { params::kCompMakeup, "Makeup", "Level after the compressor.", { kHasCompressor }, kAdvanced },
          { params::kCompMix, "Mix", "Level of the compressed hit against the plain one." } } }, Header::side }));

    page->addRow(0,
        card({ "Echo", theme::kCyan, {
            { { params::kEchoMix, "Mix", "Level of the echo. It repeats every 3/8 of a beat and swaps sides." } } }, Header::side }),
        card({ "Reverb", theme::kCyan, {
            { { params::kReverbSize, "Size", "Size of the room.", { kHasReverb } },
              { params::kReverbDecay, "Decay", "Time until the room is silent.", { kHasReverb } },
              { params::kReverbDamp, "Damp", "How fast the high end of the room fades.", { kHasReverb }, kAdvanced },
              { params::kReverbGate, "Gate", "Close the reverb this long after each hit. 0 ms keeps it open.", { kHasReverb }, kAdvanced },
              { params::kReverbMix, "Mix", "Level of the reverb." } } }, Header::side }));
    return page;
}

} // namespace opensmacker::ui
