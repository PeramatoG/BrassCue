// BrassCue - GPL-3.0.
#include "midi_event.hpp"

namespace brasscue {
std::optional<MidiEvent> decode_midi(const unsigned char *bytes, std::size_t size,
                                     std::chrono::system_clock::time_point time) {
    if (size != 3 || !bytes || bytes[1] > 127 || bytes[2] > 127)
        return std::nullopt;
    const unsigned channel = (bytes[0] & 15u) + 1;
    switch (bytes[0] & 0xf0u) {
    case 0xb0:
        return MidiEvent{MidiControl{MidiKind::Cc, channel, bytes[1]}, bytes[2], time};
    case 0x90:
        return MidiEvent{MidiControl{MidiKind::Note, channel, bytes[1]}, bytes[2], time};
    case 0x80:
        return MidiEvent{MidiControl{MidiKind::Note, channel, bytes[1]}, 0, time};
    default:
        return std::nullopt;
    }
}
bool valid_midi_control(const MidiControl &control) {
    return (control.kind == MidiKind::Cc || control.kind == MidiKind::Note) &&
           control.channel >= 1 && control.channel <= 16 && control.number <= 127;
}
int platform_relative(unsigned value) {
    if (value >= 1 && value <= 7)
        return int(value);
    if (value >= 65 && value <= 71)
        return -int(value - 64);
    return 0;
}
std::string describe_control(const MidiControl &control) {
    return "Ch " + std::to_string(control.channel) +
           (control.kind == MidiKind::Cc ? " CC " : " Note ") + std::to_string(control.number);
}
} // namespace brasscue
