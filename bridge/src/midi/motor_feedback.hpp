// BrassCue - GPL-3.0. Motor/LED output policy, independent of the MIDI backend.
#pragma once
#include "ma3_feedback.hpp"
#include <array>

namespace brasscue {
class MotorFeedback {
  public:
    using Send = std::function<void(const std::array<unsigned char, 3> &)>;
    void arm(bool motors, bool leds, const std::vector<ExecutorMapping> &maps,
             const Ma3Feedback &feedback, std::uint64_t now);
    void disarm();
    void configure(const std::vector<ExecutorMapping> &maps);
    bool active() const {
        return motors_ || leds_;
    }
    bool motors() const {
        return motors_;
    }
    bool leds() const {
        return leds_;
    }
    bool settling(std::uint64_t now) const {
        return last_motor_time_ && now < *last_motor_time_ + 350;
    }
    bool input(const MidiEvent &event, std::uint64_t now); // true means motor echo
    void tick(const Ma3Feedback &feedback, std::uint64_t now, const Send &send);
    std::optional<unsigned> last_motor(const MidiControl &control) const;
    const std::string &error() const {
        return error_;
    }

  private:
    struct Slot {
        ExecutorMapping map;
        std::optional<unsigned> sent, observed, target, last_command;
        std::uint64_t command_time = 0, inhibit_until = 0, local_time = 0;
        std::string object;
    };
    void invalidate_outputs();
    std::vector<Slot> slots_;
    std::uint64_t epoch_ = 0;
    std::optional<std::uint64_t> last_motor_time_;
    std::string generation_, error_;
    bool motors_ = false, leds_ = false;
};
} // namespace brasscue
