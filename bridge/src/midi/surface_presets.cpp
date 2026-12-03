// BrassCue - GPL-3.0.
#include "surface_presets.hpp"

namespace brasscue {
const std::vector<SurfacePreset> &surface_presets() {
    static const auto presets = [] {
        SurfacePreset mackie{"iCON Platform M+ - Mackie", {}};
        SurfacePreset custom{"iCON Platform M+ - User Define (CC)", {}};
        for (unsigned i = 0; i < 9; ++i) {
            const auto label =
                i == 8 ? std::string("Master fader") : "Fader " + std::to_string(i + 1);
            const MidiControl bend{MidiKind::PitchBend, i + 1, 0};
            const MidiControl cc{MidiKind::Cc, 1, 40 + i};
            mackie.controls.push_back({label, bend, bend, MidiControl{MidiKind::Note, 1, 104 + i}});
            custom.controls.push_back({label, cc, {}, {}});
        }
        for (unsigned i = 0; i < 8; ++i) {
            const PresetControl encoder{
                "Encoder " + std::to_string(i + 1), {MidiKind::Cc, 1, 16 + i}, {}, {}};
            mackie.controls.push_back(encoder);
            custom.controls.push_back(encoder);
        }
        return std::vector{mackie, custom};
    }();
    return presets;
}
} // namespace brasscue
