// BrassCue - GPL-3.0. Decoded channel voice events from a MIDI input.
#pragma once
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace brasscue {
enum class MidiKind { Cc, Note };
struct MidiControl {
    MidiKind kind = MidiKind::Cc;
    unsigned channel = 1;
    unsigned number = 0;
    bool operator==(const MidiControl &other) const {
        return kind == other.kind && channel == other.channel && number == other.number;
    }
};
struct MidiEvent {
    MidiControl control;
    unsigned value; // Note releases are normalized to 0.
    std::chrono::system_clock::time_point time;
};
std::optional<MidiEvent> decode_midi(const unsigned char *bytes, std::size_t size,
                                     std::chrono::system_clock::time_point time);
bool valid_midi_control(const MidiControl &control);
int platform_relative(unsigned value);
std::string describe_control(const MidiControl &control);
} // namespace brasscue
