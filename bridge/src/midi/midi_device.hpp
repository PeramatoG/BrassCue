// BrassCue - GPL-3.0. RtMidi callback lifetime and bounded handoff.
#pragma once
#include "midi_event.hpp"
#include <array>
#include <memory>
#include <vector>

namespace brasscue {
struct MidiPorts {
    std::vector<std::string> inputs, outputs;
    std::string output_error;
};
struct MidiBatch {
    std::vector<MidiEvent> events;
    bool overflow = false;
};
class MidiDevice {
  public:
    MidiDevice();
    ~MidiDevice();
    static MidiPorts ports();
    void open(const std::string &name);
    void close() noexcept;
    bool open() const {
        return bool(connection_);
    }
    bool present() const;
    MidiBatch drain(bool discard = false);
    void open_output(const std::string &name);
    void close_output() noexcept;
    bool output_present() const;
    bool output_open() const {
        return bool(output_);
    }
    void send(const std::array<unsigned char, 3> &packet);

  private:
    struct Connection;
    std::unique_ptr<Connection> connection_;
    struct Output;
    std::unique_ptr<Output> output_;
};
} // namespace brasscue
