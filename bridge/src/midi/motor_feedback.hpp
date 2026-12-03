// BrassCue - GPL-3.0. Motor/LED output policy, independent of the MIDI backend.
#pragma once
#include "ma3_feedback.hpp"
#include <array>

namespace brasscue {
class MotorFeedback {
  public:
    using Packet = std::array<unsigned char, 3>;
    using Send = std::function<void(const Packet &)>;
    void arm(bool motors, bool leds, const Ma3Feedback &feedback, std::uint64_t now);
    void interrupt(std::string reason);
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
    const char *diagnostic_block(const MidiControl &control, std::uint64_t now) const;
    Packet send_diagnostic(const MidiControl &control, unsigned value, std::uint64_t now,
                           const Send &send);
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
    Packet send_position(Slot &slot, unsigned value, std::uint64_t now, const Send &send);
    void invalidate_outputs();
    std::vector<Slot> slots_;
    std::uint64_t epoch_ = 0;
    std::optional<std::uint64_t> last_motor_time_;
    std::string generation_, error_;
    bool motors_ = false, leds_ = false;
};
} // namespace brasscue
