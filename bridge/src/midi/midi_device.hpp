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
inline constexpr std::size_t kMidiDrainLimit = 64;
class MidiDevice {
  public:
    MidiDevice();
    virtual ~MidiDevice();
    virtual MidiPorts ports();
    virtual void open(const std::string &name);
    virtual void close() noexcept;
    virtual bool open() const {
        return bool(connection_);
    }
    virtual bool present() const;
    virtual MidiBatch drain(bool discard = false);
    virtual void open_output(const std::string &name);
    virtual void close_output() noexcept;
    virtual bool output_present() const;
    virtual bool output_open() const {
        return bool(output_);
    }
    virtual void send(const std::array<unsigned char, 3> &packet);

  private:
    struct Connection;
    std::unique_ptr<Connection> connection_;
    struct Output;
    std::unique_ptr<Output> output_;
};
} // namespace brasscue
