// BrassCue - GPL-3.0. Manual commands after a source maps its controls to the controller.
#pragma once
#include <cstddef>
#include <variant>

namespace brasscue {
struct SetEncoder {
    std::size_t index;
    int value; // 0..255
};
struct EncoderDelta {
    std::size_t index;
    int steps; // Signed steps in the controller's 8-bit scale
};
struct SetFader {
    int value; // 0..255, interpreted using the active profile's fader role
};
struct ButtonEdge {
    std::size_t index;
    bool down;
};
using ControlInput = std::variant<SetEncoder, EncoderDelta, SetFader, ButtonEdge>;
} // namespace brasscue
