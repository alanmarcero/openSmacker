#include "Displays.h"

#include "Parameters.h"
#include "Theme.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <future>
#include <ranges>
#include <span>

namespace opensmacker::ui {
namespace {

// Another thread renders the hit, because a long tail takes longer than a frame.
class Waveform final : public juce::Component {
public:
    Waveform() {
        setComponentID("waveform");
        setInterceptsMouseClicks(false, false);
    }

    void show(const CurrentHit& hit) {
        if (render_.valid()) {
            if (render_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
            sides_ = render_.get();
            repaint();
        }
        if (rendered_ == hit) return;
        rendered_ = hit;
        render_ = std::async(std::launch::async, [hit] { return hit.render(); });
    }

    void paint(juce::Graphics& g) override {
        const size_t length = sides_[0].size();
        if (length == 0) return;
        auto area = getLocalBounds();
        const auto scale = area.removeFromBottom(18);
        const auto plot = area.toFloat();
        const double lengthMs = 1000.0 * static_cast<double>(length) / OpenSmackerProcessor::kExportRate;

        constexpr int kMaxMarks = 6;
        constexpr std::array kSteps{ 10, 20, 50, 100, 200, 500, 1000, 2000 };
        // The last step fits every hit.
        const int step = *std::ranges::find_if(kSteps.begin(), kSteps.end() - 1, [lengthMs](int candidate) { return lengthMs / candidate <= kMaxMarks; });
        g.setFont(juce::FontOptions(kLabelFont));
        std::ranges::for_each(std::views::iota(0, static_cast<int>(lengthMs) / step + 1), [&](int index) {
            const float x = static_cast<float>(index * step / lengthMs) * plot.getWidth();
            g.setColour(theme::kCyan.withAlpha(0.18f));
            g.fillRect(x, 0.0f, 1.0f, plot.getHeight());
            // Leave room for the length.
            if (x > plot.getWidth() - 70.0f) return;
            g.setColour(theme::kText);
            g.drawText(juce::String(index * step), scale.withX(juce::roundToInt(x)), juce::Justification::bottomLeft);
        });
        g.setColour(theme::kText);
        g.drawText(juce::String(juce::roundToInt(lengthMs)) + " ms", scale, juce::Justification::bottomRight);

        // Each column spans its lowest to its highest sample, because one point would miss the peaks of noise.
        g.setColour(theme::kCyan);
        const float middle = plot.getCentreY();
        const auto columns = static_cast<size_t>(getWidth());
        std::ranges::for_each(std::views::iota(size_t{ 0 }, columns), [&](size_t column) {
            const size_t first = length * column / columns;
            // One sample of the next column joins the two.
            const size_t count = std::min(length, length * (column + 1) / columns + 1) - first;
            const auto [lowLeft, highLeft] = std::ranges::minmax(std::span(sides_[0]).subspan(first, count));
            const auto [lowRight, highRight] = std::ranges::minmax(std::span(sides_[1]).subspan(first, count));
            const float top = middle - std::min(1.0f, std::max(highLeft, highRight)) * middle;
            const float bottom = middle - std::max(-1.0f, std::min(lowLeft, lowRight)) * middle;
            g.fillRect(static_cast<float>(column), top - 0.7f, 1.0f, bottom - top + 1.4f);
        });
    }

private:
    std::optional<CurrentHit> rendered_;
    std::array<std::vector<float>, 2> sides_;
    // Its destructor waits for the thread.
    std::future<std::array<std::vector<float>, 2>> render_;
};

class Stage final : public Cell {
public:
    Stage(OpenSmackerProcessor& processor, const ControlSpec& pads) : processor_(processor), pads_(makeDrumPads(processor, pads)) {
        noteName_.setComponentID("noteName");
        noteName_.setFont(juce::FontOptions(32.0f, juce::Font::bold));
        noteHz_.setComponentID("noteHz");
        kind_.setComponentID("hitKind");
        std::ranges::for_each(std::array<juce::Component*, 6>{ &noteTitle_, &noteName_, &noteHz_, pads_.get(), &kind_, &waveform_ },
                              [this](juce::Component* child) { addAndMakeVisible(child); });
    }

    void refresh() override {
        pads_->refresh();
        const auto hit = processor_.currentHit();
        const bool isFrozen = hit.stems != nullptr;
        const char* const unfrozen = hit.settings.holdNotes ? "Held note" : "One-shot";
        kind_.setText(isFrozen ? "Frozen hit" : unfrozen, juce::dontSendNotification);
        noteName_.setText(params::noteName(hit.strike.note), juce::dontSendNotification);
        noteHz_.setText(params::formatHz(static_cast<float>(core::trackedFrequencyHz(hit.strike.note, hit.settings))), juce::dontSendNotification);
        // A frozen hit plays every key at the same pitch.
        noteHz_.setVisible(!isFrozen);
        waveform_.show(hit);
    }

    void paint(juce::Graphics& g) override {
        g.setColour(theme::kSteel);
        g.fillRoundedRectangle(getLocalBounds().toFloat(), theme::kCardCorner);
    }

    void resized() override {
        auto area = getLocalBounds().reduced(16, 4);
        auto note = area.removeFromLeft(88);
        noteTitle_.setBounds(note.removeFromTop(kTitleRow));
        noteName_.setBounds(note.removeFromTop(38));
        noteHz_.setBounds(note.removeFromTop(20));
        area.removeFromLeft(12);
        pads_->setBounds(area.removeFromLeft(152));
        area.removeFromLeft(20);
        kind_.setBounds(area.removeFromTop(kTitleRow));
        waveform_.setBounds(area);
    }

private:
    static constexpr int kTitleRow = 18;

    OpenSmackerProcessor& processor_;
    Title noteTitle_{ "MIDI note", juce::Justification::centredLeft };
    Title noteName_{ {}, juce::Justification::centredLeft };
    Title noteHz_{ {}, juce::Justification::centredLeft };
    std::unique_ptr<Cell> pads_;
    Title kind_{ {}, juce::Justification::centredLeft };
    Waveform waveform_;
};

class PeakMeter final : public Cell, public juce::SettableTooltipClient {
public:
    explicit PeakMeter(OpenSmackerProcessor& processor) : processor_(processor) {
        setTitle("Output peak");
        setTooltip("Peak after the limiter. The number holds the highest peak for 1 s and stays amber after a peak above 0 dB. Click to clear it.");
        readout_.setComponentID("peak");
        readout_.setFont(juce::FontOptions(14.0f, juce::Font::bold));
        std::ranges::for_each(std::array{ &title_, &readout_ }, [this](Title* label) {
            label->setInterceptsMouseClicks(false, false);
            addAndMakeVisible(label);
        });
    }

    [[nodiscard]] Width width() const override { return { 0, 1.1f }; }

    void refresh() override {
        const float peakDb = juce::Decibels::gainToDecibels(processor_.displayPeak.exchange(0.0f), kSilenceDb);
        levelDb_ = std::max(peakDb, levelDb_ - kFallDb);
        --holdRefreshes_;
        if (peakDb >= heldDb_ || holdRefreshes_ <= 0) {
            heldDb_ = peakDb;
            holdRefreshes_ = kHoldRefreshes;
        }
        if (peakDb > 0.0f) readout_.setColour(juce::Label::textColourId, theme::kAmber);
        readout_.setText(juce::Decibels::toString(heldDb_, 1, kSilenceDb, true, "-inf"), juce::dontSendNotification);
        const auto& routing = processor_.routing();
        const std::array shown{ levelDb_, heldDb_, routing.displayValue(params::kLimiterEnabled), routing.displayValue(params::kCeiling) };
        if (std::exchange(shown_, shown) != shown) repaint();
    }

    void mouseDown(const juce::MouseEvent& event) override {
        if (event.mods.isPopupMenu() || event.mods.isAltDown()) return;
        readout_.removeColour(juce::Label::textColourId);
    }

    void resized() override {
        auto area = getLocalBounds().reduced(4, 6);
        title_.setBounds(area.removeFromTop(16));
        readout_.setBounds(area.removeFromTop(20));
    }

    void paint(juce::Graphics& g) override {
        const auto bar = getLocalBounds().reduced(4, 0).withY(45).withHeight(14).toFloat();
        const auto xAt = [&bar](float db) { return juce::jmap(std::clamp(db, kFloorDb, 0.0f), kFloorDb, 0.0f, bar.getX(), bar.getRight()); };
        g.setColour(theme::kInk);
        g.fillRoundedRectangle(bar, 4.0f);
        g.setColour(theme::kMint);
        g.fillRoundedRectangle(bar.withRight(xAt(levelDb_)), 4.0f);
        g.setColour(theme::kText);
        if (heldDb_ > kFloorDb) g.fillRect(bar.withX(xAt(heldDb_) - 1.0f).withWidth(2.0f));
        const auto& routing = processor_.routing();
        if (routing.displayValue(params::kLimiterEnabled) >= 0.5f) {
            g.setColour(theme::kCyan);
            g.fillRect(bar.withX(xAt(routing.displayValue(params::kCeiling)) - 1.0f).withWidth(2.0f).expanded(0.0f, 3.0f));
        }

        g.setColour(theme::kTextDim);
        g.setFont(juce::FontOptions(12.0f));
        std::ranges::for_each(std::array{ -24.0f, -12.0f, 0.0f }, [&](float db) {
            const auto label = juce::Rectangle<float>(30.0f, 15.0f).withCentre({ std::min(xAt(db), bar.getRight() - 4.0f), bar.getBottom() + 14.0f });
            g.fillRect(xAt(db) - 0.5f, bar.getBottom() + 3.0f, 1.0f, 3.0f);
            g.drawText(juce::String(juce::roundToInt(db)), label, juce::Justification::centred);
        });
    }

private:
    static constexpr float kFloorDb = -36.0f;
    static constexpr float kSilenceDb = -100.0f;
    static constexpr float kFallDb = 1.5f;
    // One second at the rate of the editor.
    static constexpr int kHoldRefreshes = 30;

    OpenSmackerProcessor& processor_;
    Title title_{ "Output peak" };
    Title readout_{ "-inf dB" };
    float levelDb_ = kSilenceDb;
    float heldDb_ = kSilenceDb;
    int holdRefreshes_ = 0;
    // What the bar drew last.
    std::array<float, 4> shown_{};
};

} // namespace

std::unique_ptr<Cell> makeStage(OpenSmackerProcessor& processor, const ControlSpec& pads) { return std::make_unique<Stage>(processor, pads); }

std::unique_ptr<Cell> makePeakMeter(OpenSmackerProcessor& processor) { return std::make_unique<PeakMeter>(processor); }

} // namespace opensmacker::ui
