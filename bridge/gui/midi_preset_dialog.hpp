// BrassCue - GPL-3.0.
#pragma once
#include "../src/midi/executor_mapping.hpp"
#include "../src/midi/surface_presets.hpp"
class wxWindow;

std::optional<brasscue::PresetControl>
SelectPresetControl(wxWindow *parent, const std::vector<brasscue::ExecutorMapping> &mappings);
