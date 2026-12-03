// BrassCue - GPL-3.0.
#include "midi_event.hpp"
#include <algorithm>

namespace brasscue {
std::optional<MidiEvent> decode_midi(const unsigned char *bytes, std::size_t size,
                                     std::chrono::system_clock::time_point time) {
    if (size != 3 || !bytes || bytes[1] > 127 || bytes[2] > 127)
        return std::nullopt;
    const unsigned channel = (bytes[0] & 15u) + 1;
    const MidiPacket packet{bytes[0], bytes[1], bytes[2]};
    switch (bytes[0] & 0xf0u) {
    case 0xb0:
        return MidiEvent{{MidiKind::Cc, channel, bytes[1]}, bytes[2], time, packet};
    case 0x90:
        return MidiEvent{{MidiKind::Note, channel, bytes[1]}, bytes[2], time, packet};
    case 0x80:
        return MidiEvent{{MidiKind::Note, channel, bytes[1]}, 0, time, packet};
    case 0xe0:
        return MidiEvent{{MidiKind::PitchBend, channel, 0},
                         unsigned(bytes[1]) | (unsigned(bytes[2]) << 7),
                         time,
                         packet};
    default:
        return std::nullopt;
    }
}
bool valid_midi_control(const MidiControl &control) {
    return control.channel >= 1 && control.channel <= 16 &&
           (control.kind == MidiKind::PitchBend
                ? control.number == 0
                : (control.kind == MidiKind::Cc || control.kind == MidiKind::Note) &&
                      control.number <= 127);
}
std::optional<MidiPacket> encode_midi(const MidiControl &control, unsigned value) {
    if (!valid_midi_control(control) || value > midi_max(control.kind))
        return std::nullopt;
    const auto channel = control.channel - 1;
    if (control.kind == MidiKind::PitchBend)
        return MidiPacket{static_cast<unsigned char>(0xe0u | channel),
                          static_cast<unsigned char>(value & 0x7fu),
                          static_cast<unsigned char>(value >> 7)};
    const auto status = control.kind == MidiKind::Cc ? 0xb0u : (value ? 0x90u : 0x80u);
    return MidiPacket{static_cast<unsigned char>(status | channel),
                      static_cast<unsigned char>(control.number),
                      static_cast<unsigned char>(value)};
}
unsigned scale_midi_position(unsigned value, unsigned from_max, unsigned to_max) {
    return static_cast<unsigned>(
        (std::uint64_t(std::min(value, from_max)) * to_max + from_max / 2) / from_max);
}
double midi_fraction(unsigned value, MidiKind kind) {
    return double(std::min(value, midi_max(kind))) / midi_max(kind);
}
int platform_relative(unsigned value) {
    if (value >= 1 && value <= 7)
        return int(value);
    if (value >= 65 && value <= 71)
        return -int(value - 64);
    return 0;
}
std::string describe_control(const MidiControl &control) {
    auto label = "Ch " + std::to_string(control.channel);
    if (control.kind == MidiKind::PitchBend)
        return label + " Pitch Bend";
    return label + (control.kind == MidiKind::Cc ? " CC " : " Note ") +
           std::to_string(control.number);
}
std::string describe_midi_packet(const MidiPacket &packet) {
    constexpr char digits[] = "0123456789ABCDEF";
    std::string result = "00 00 00";
    for (std::size_t i = 0; i < packet.size(); ++i) {
        result[i * 3] = digits[packet[i] >> 4];
        result[i * 3 + 1] = digits[packet[i] & 15];
    }
    return result;
}
} // namespace brasscue
