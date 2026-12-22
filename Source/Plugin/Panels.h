#pragma once

#include "Controls.h"

#include <memory>
#include <vector>

namespace opensmacker::ui {

// A row of height 0 shares the height that the others leave.
class Page final : public juce::Component {
public:
    Page(int essentialHeight, int advancedHeight) : essentialHeight_(essentialHeight), advancedHeight_(advancedHeight) {}

    template <typename... Cells>
    void addRow(int height, std::unique_ptr<Cells>... cells) {
        rows_.push_back({ height, {} });
        (addToLastRow(std::move(cells)), ...);
    }
    void refresh();
    void setAdvanced(bool isAdvanced);
    [[nodiscard]] int minimumHeight() const noexcept { return isAdvanced_ ? advancedHeight_ : essentialHeight_; }
    void resized() override;

private:
    struct Row {
        int height;
        std::vector<Cell*> cells;
    };
    void addToLastRow(std::unique_ptr<Cell> cell);

    int essentialHeight_;
    int advancedHeight_;
    bool isAdvanced_ = false;
    std::vector<std::unique_ptr<Cell>> cells_;
    std::vector<Row> rows_;
};

[[nodiscard]] std::unique_ptr<Page> makeHitPage(OpenSmackerProcessor& processor);
[[nodiscard]] std::unique_ptr<Page> makePerformPage(OpenSmackerProcessor& processor);
[[nodiscard]] std::unique_ptr<Page> makeEffectsPage(OpenSmackerProcessor& processor);

} // namespace opensmacker::ui
