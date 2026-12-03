// BrassCue - GPL-3.0. Decoded channel voice events from a MIDI input.
#pragma once
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace brasscue {
enum class MidiKind { Cc, Note, PitchBend };
using MidiPacket = std::array<unsigned char, 3>;
struct MidiControl {
    MidiKind kind = MidiKind::Cc;
    unsigned channel = 1;
    unsigned number = 0; // Canonical zero for Pitch Bend, which has no number.
    bool operator==(const MidiControl &other) const {
        return kind == other.kind && channel == other.channel && number == other.number;
    }
};
struct MidiEvent {
    MidiControl control;
    unsigned value; // Note releases are normalized to 0.
    std::chrono::system_clock::time_point time;
    std::optional<MidiPacket> bytes;
};
std::optional<MidiEvent> decode_midi(const unsigned char *bytes, std::size_t size,
                                     std::chrono::system_clock::time_point time);
bool valid_midi_control(const MidiControl &control);
std::optional<MidiPacket> encode_midi(const MidiControl &control, unsigned value);
constexpr unsigned midi_max(MidiKind kind) {
    return kind == MidiKind::PitchBend ? 16383u : 127u;
}
unsigned scale_midi_position(unsigned value, unsigned from_max, unsigned to_max);
double midi_fraction(unsigned value, MidiKind kind);
int platform_relative(unsigned value);
std::string describe_control(const MidiControl &control);
std::string describe_midi_packet(const MidiPacket &packet);
} // namespace brasscue
