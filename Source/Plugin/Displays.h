#pragma once

#include "Controls.h"

namespace opensmacker::ui {

// The note, the drum pads and the waveform of the last hit.
[[nodiscard]] std::unique_ptr<Cell> makeStage(OpenSmackerProcessor& processor, const ControlSpec& pads);
[[nodiscard]] std::unique_ptr<Cell> makePeakMeter(OpenSmackerProcessor& processor);

} // namespace opensmacker::ui
