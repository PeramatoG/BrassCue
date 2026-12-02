// BrassCue - GPL-3.0. Application-side Platform M+ lifecycle and MIDI Learn.
#pragma once
#include "ma3_runtime.hpp"
#include "midi_device.hpp"
#include "motor_feedback.hpp"

namespace brasscue {
class SurfaceRuntime {
  public:
    void connect(std::string name);
    void disconnect() noexcept;
    void stop() noexcept;
    void arm();
    void learn();
    void tick(std::uint64_t now);
    void configure(std::vector<ExecutorMapping> mappings);
    void connect_output(std::string name);
    void disconnect_output() noexcept;
    void arm_feedback(bool motors, bool leds);
    void disarm_feedback() {
        motors_.disarm();
    }
    void resync_feedback() {
        ma3_.resync();
    }
    bool output_connected() const {
        return device_.output_open();
    }
    const std::string &output_device() const {
        return output_name_;
    }
    const MotorFeedback &motor_feedback() const {
        return motors_;
    }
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
    void event(const MidiEvent &event, std::uint64_t now);
    Ma3Runtime ma3_;
    MidiDevice device_;
    MotorFeedback motors_;
    std::string name_, output_name_, error_;
    std::deque<std::string> log_;
    std::uint64_t log_revision_ = 0, next_presence_check_ = 0, armed_osc_revision_ = 0;
};
} // namespace brasscue
