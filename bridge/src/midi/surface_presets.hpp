// BrassCue - GPL-3.0. Optional control identities, independent of MA3 targets.
#pragma once
#include "midi_event.hpp"
#include <string_view>
#include <vector>

namespace brasscue {
struct PresetControl {
    std::string label;
    MidiControl input;
    std::optional<MidiControl> motor_candidate, touch_reference;
};
struct SurfacePreset {
    std::string_view name;
    std::vector<PresetControl> controls;
};
const std::vector<SurfacePreset> &surface_presets();
} // namespace brasscue
