// BrassCue - GPL-3.0. RtMidi callback lifetime and bounded handoff.
#pragma once
#include "midi_event.hpp"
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

  private:
    struct Connection;
    std::unique_ptr<Connection> connection_;
};
} // namespace brasscue
