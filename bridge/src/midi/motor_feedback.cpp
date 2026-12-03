// BrassCue - GPL-3.0.
#include "motor_feedback.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace brasscue {
namespace {
constexpr std::uint64_t kEchoMs = 350;
constexpr std::uint64_t kPhysicalHoldMs = 550;
bool near(unsigned a, unsigned b) {
    return std::abs(int(a) - int(b)) <= 2;
}
bool toward(unsigned previous, unsigned value, unsigned target) {
    return (previous < value && value < target) || (previous > value && value > target);
}
unsigned motor_position(const ExecutorMapping &map, float percent) {
    const auto fraction =
        std::clamp((percent - float(map.minimum)) / float(map.maximum - map.minimum), 0.f, 1.f);
    const auto base = static_cast<unsigned>(std::lround(127.f * fraction));
    return map.invert ? 127u - base : base;
}
std::optional<bool> led_state(const ExecutorObservation &state) {
    if (state.assignment == AssignmentState::Empty)
        return false;
    return state.playback;
}
bool motor(const ExecutorMapping &map) {
    return map.control.kind == MidiKind::Cc;
}
} // namespace

void MotorFeedback::configure(const std::vector<ExecutorMapping> &maps) {
    validate_mappings(maps);
    disarm();
    slots_.clear();
    for (const auto &map : maps)
        if (map.feedback)
            slots_.push_back(Slot{map, {}, {}, {}, {}, 0, 0, 0, {}});
    error_.clear();
}
void MotorFeedback::arm(bool motors, bool leds, const Ma3Feedback &feedback, std::uint64_t now) {
    if ((!motors && !leds) || !feedback.fresh(now))
        throw std::logic_error("Select a feedback mode and wait for a fresh MA3 snapshot");
    bool valid_motor = false, valid_led = false;
    for (const auto &slot : slots_) {
        const auto &map = slot.map;
        const auto *state = feedback.find(map.target, now);
        if (!state)
            continue;
        if (motor(map))
            valid_motor |= state->master.has_value();
        else
            valid_led |= led_state(*state).has_value();
    }
    if ((motors && !valid_motor) || (leds && !valid_led))
        throw std::logic_error("Each enabled mode needs a mapped executor with current MA3 state");
    // Preserve positions and physical hold timers collected while disarmed.
    generation_ = feedback.generation();
    epoch_ = feedback.epoch();
    invalidate_outputs();
    motors_ = motors;
    leds_ = leds;
    error_.clear();
}
void MotorFeedback::interrupt(std::string reason) {
    disarm();
    error_ = std::move(reason);
}
void MotorFeedback::disarm() {
    motors_ = leds_ = false;
    invalidate_outputs();
}
void MotorFeedback::invalidate_outputs() {
    for (auto &slot : slots_) {
        slot.sent.reset();
        slot.object.clear();
    }
}
bool MotorFeedback::input(const MidiEvent &event, std::uint64_t now) {
    if (event.value > 127)
        return false;
    for (auto &slot : slots_) {
        const auto &binding = *slot.map.feedback;
        const MidiControl output{slot.map.control.kind, binding.channel, binding.number};
        const bool same_input = event.control == slot.map.control;
        const bool same_output = event.control == output;
        if (!same_input && !same_output)
            continue;
        if (!motor(slot.map)) {
            // Suppress LED Note-On echoes. A Note-Off must still be able to release a held key.
            return same_output && event.value && slot.target == event.value &&
                   now >= slot.command_time && now - slot.command_time <= 100;
        }
        const auto previous = slot.observed;
        slot.observed = event.value;
        if (slot.target && now >= slot.command_time && now - slot.command_time <= kEchoMs &&
            (near(event.value, *slot.target) ||
             (previous &&
              (*previous == event.value || toward(*previous, event.value, *slot.target))) ||
             (!previous && now - slot.command_time < 120)))
            return true;
        slot.target.reset();
        slot.sent.reset();
        slot.local_time = now;
        slot.inhibit_until = now + kPhysicalHoldMs;
        return false;
    }
    return false;
}
void MotorFeedback::tick(const Ma3Feedback &feedback, std::uint64_t now, const Send &send) {
    if (!active())
        return;
    if (feedback.timed_out(now) || (!generation_.empty() && generation_ != feedback.generation())) {
        disarm();
        error_ = "MA3 feedback lost or restarted. Outputs disarmed";
        return;
    }
    if (epoch_ != feedback.epoch()) {
        epoch_ = feedback.epoch();
        invalidate_outputs();
    }
    if (!feedback.fresh(now))
        return;
    try {
        unsigned budget = 12;
        for (auto &slot : slots_) {
            if (!budget)
                break;
            const bool is_motor = motor(slot.map);
            if (is_motor ? !motors_ : !leds_)
                continue;
            const auto *state = feedback.find(slot.map.target, now);
            const auto led = state ? led_state(*state) : std::nullopt;
            if (!state || (is_motor ? !state->master.has_value() : !led.has_value())) {
                slot.sent.reset(); // Unknown positions or LEDs result in no MIDI output.
                continue;
            }
            if (slot.object != state->object) {
                slot.sent.reset();
                slot.object = state->object;
            }
            const auto &binding = *slot.map.feedback;
            unsigned value;
            if (is_motor) {
                if (now < slot.inhibit_until ||
                    (slot.inhibit_until && *feedback.last_valid() <= slot.local_time) ||
                    (slot.target && now - slot.command_time <= kEchoMs))
                    continue;
                value = motor_position(slot.map, *state->master);
                if (slot.observed && *slot.observed == value) {
                    slot.sent = value;
                    continue;
                }
            } else {
                value = *led ? binding.on : binding.off;
            }
            if (slot.sent == value)
                continue;
            send_position(slot, value, now, send);
            --budget;
        }
    } catch (const std::exception &error) {
        disarm();
        error_ = error.what();
    }
}
const char *MotorFeedback::diagnostic_block(const MidiControl &control, std::uint64_t now) const {
    if (active())
        return "Disarm live feedback first";
    for (const auto &slot : slots_) {
        if (slot.map.control == control && is_motor_mode(slot.map.mode)) {
            if (now < slot.inhibit_until)
                return "Wait for physical fader movement to settle";
            if (settling(now))
                return "Wait for the last motor command to settle";
            return nullptr;
        }
    }
    return "Select a configured motor binding";
}

MotorFeedback::Packet MotorFeedback::send_diagnostic(const MidiControl &control, unsigned value,
                                                     std::uint64_t now, const Send &send) {
    if (value > 127)
        throw std::invalid_argument("Motor position must be within 0–127");
    if (const auto *error = diagnostic_block(control, now))
        throw std::logic_error(error);
    for (auto &slot : slots_)
        if (slot.map.control == control)
            return send_position(slot, value, now, send);
    throw std::logic_error("Motor binding is unavailable");
}

MotorFeedback::Packet MotorFeedback::send_position(Slot &slot, unsigned value, std::uint64_t now,
                                                   const Send &send) {
    const auto &binding = *slot.map.feedback;
    const bool is_motor = motor(slot.map);
    const unsigned status = (is_motor ? 0xb0u : (value ? 0x90u : 0x80u)) + binding.channel - 1;
    const Packet packet{static_cast<unsigned char>(status),
                        static_cast<unsigned char>(binding.number),
                        static_cast<unsigned char>(value)};
    slot.target = value;
    slot.command_time = now;
    if (is_motor)
        last_motor_time_ = now;
    send(packet);
    slot.sent = value;
    if (is_motor)
        slot.last_command = value;
    return packet;
}

std::optional<unsigned> MotorFeedback::last_motor(const MidiControl &control) const {
    for (const auto &slot : slots_)
        if (motor(slot.map) && slot.map.control == control)
            return slot.last_command;
    return std::nullopt;
}
} // namespace brasscue
