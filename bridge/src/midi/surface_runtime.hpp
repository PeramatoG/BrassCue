// BrassCue - GPL-3.0. Application-side Platform M+ lifecycle and MIDI Learn.
#pragma once
#include "ma3_runtime.hpp"
#include "midi_device.hpp"

namespace brasscue {
class SurfaceRuntime {
  public:
    void connect(std::string name);
    void disconnect() noexcept;
    void stop() noexcept;
    void arm();
    void learn();
    void tick(std::uint64_t now);
    bool connected() const {
        return device_.open();
    }
    Ma3Runtime &ma3() {
        return ma3_;
    }
    const std::string &device() const {
        return name_;
    }
    const std::string &error() const {
        return error_;
    }
    std::uint64_t log_revision() const {
        return log_revision_;
    }
    std::string log() const;

  private:
    void event(const MidiEvent &event);
    Ma3Runtime ma3_;
    MidiDevice device_;
    std::string name_, error_;
    std::deque<std::string> log_;
    std::uint64_t log_revision_ = 0, next_presence_check_ = 0;
};
} // namespace brasscue
