// BrassCue - GPL-3.0.
#include "motor_feedback.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace brasscue {
namespace {
constexpr std::uint64_t kEchoMs = 350;
constexpr std::uint64_t kPhysicalHoldMs = 550;
bool near(double a, double b) {
    // Some devices quantize even Pitch Bend reports to roughly seven effective bits.
    return std::abs(a - b) <= 2.0 / 127;
}
bool toward(double previous, double value, double target) {
    return (previous < value && value < target) || (previous > value && value > target);
}
unsigned motor_position(const ExecutorMapping &map, float percent) {
    const auto fraction =
        std::clamp((percent - float(map.minimum)) / float(map.maximum - map.minimum), 0.f, 1.f);
    const auto maximum = midi_max(map.feedback->kind);
    const auto base = static_cast<unsigned>(std::lround(double(maximum) * fraction));
    return map.invert ? maximum - base : base;
}
std::optional<bool> led_state(const ExecutorObservation &state) {
    if (state.assignment == AssignmentState::Empty)
        return false;
    return state.playback;
}
} // namespace

const char *describe_touch(TouchState state) {
    switch (state) {
    case TouchState::Unknown:
        return "Awaiting touch release";
    case TouchState::Released:
        return "Touch released";
    case TouchState::Touched:
        return "Fader touched";
    default:
        return "Touch sensor unconfigured";
    }
}

void MotorFeedback::configure(const std::vector<ExecutorMapping> &maps) {
    validate_mappings(maps);
    disarm();
    slots_.clear();
    for (const auto &map : maps) {
        if (!map.feedback)
            continue;
        Slot slot{};
        slot.map = map;
        if (map.feedback->touch)
            slot.touch = TouchState::Unknown;
        slots_.push_back(std::move(slot));
    }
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
        if (is_motor_mode(map.mode))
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
    if (!valid_midi_control(event.control) || event.value > midi_max(event.control.kind))
        return false;
    for (auto &slot : slots_) {
        const auto &binding = *slot.map.feedback;
        if (binding.touch && *binding.touch == event.control) {
            const auto next = event.value ? TouchState::Touched : TouchState::Released;
            if (next != slot.touch) {
                slot.touch = next;
                slot.sent.reset();
                if (next == TouchState::Released) {
                    slot.released_at = now;
                    slot.inhibit_until = now + kPhysicalHoldMs;
                }
            }
            return true;
        }
        const bool same_input = event.control == slot.map.control;
        const bool same_output = event.control == binding.control();
        if (!same_input && !same_output)
            continue;
        if (!is_motor_mode(slot.map.mode)) {
            // Suppress LED Note-On echoes. A Note-Off must still be able to release a held key.
            return same_output && event.value && slot.target == event.value &&
                   now >= slot.command_time && now - slot.command_time <= 100;
        }
        if (!same_input) {
            // A mixed-protocol output echo is not a physical input observation.
            return true;
        }
        const auto previous = slot.observed ? std::optional{slot.observed->value} : std::nullopt;
        slot.observed = Observation{event.value, ++input_revision_};
        const auto current = midi_fraction(event.value, event.control.kind);
        const auto target = slot.target ? midi_fraction(*slot.target, binding.kind) : 0.;
        if (slot.touch != TouchState::Touched && slot.target && now >= slot.command_time &&
            now - slot.command_time <= kEchoMs &&
            (near(current, target) ||
             (previous &&
              (*previous == event.value ||
               toward(midi_fraction(*previous, event.control.kind), current, target))) ||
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
void MotorFeedback::forget_input() {
    for (auto &slot : slots_) {
        slot.observed.reset();
        if (slot.map.feedback->touch) {
            slot.touch = TouchState::Unknown;
            slot.released_at.reset();
        }
    }
}
TouchState MotorFeedback::touch_state(const MidiControl &control) const {
    for (const auto &slot : slots_)
        if (slot.map.control == control)
            return slot.touch;
    return TouchState::Unconfigured;
}
bool MotorFeedback::is_touch_sensor(const MidiControl &control) const {
    return std::any_of(slots_.begin(), slots_.end(), [&](const auto &slot) {
        return slot.map.feedback->touch && *slot.map.feedback->touch == control;
    });
}
std::optional<MotorFeedback::Observation>
MotorFeedback::observation(const MidiControl &control) const {
    for (const auto &slot : slots_)
        if (slot.map.control == control)
            return slot.observed;
    return std::nullopt;
}
void MotorFeedback::tick(const Ma3Feedback &feedback, std::uint64_t now, const Send &send,
                         bool output_allowed) {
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
    if (!output_allowed || !feedback.fresh(now))
        return;
    try {
        unsigned budget = 12;
        for (auto &slot : slots_) {
            if (!budget)
                break;
            const bool is_motor = is_motor_mode(slot.map.mode);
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
                if (slot.touch == TouchState::Touched || slot.touch == TouchState::Unknown ||
                    (slot.released_at &&
                     state->observed_at <= std::max(*slot.released_at, slot.local_time)) ||
                    now < slot.inhibit_until ||
                    (slot.inhibit_until && *feedback.last_valid() <= slot.local_time) ||
                    (slot.target && now - slot.command_time <= kEchoMs))
                    continue;
                value = motor_position(slot.map, *state->master);
                if (slot.observed &&
                    slot.observed->value == scale_midi_position(value, midi_max(binding.kind),
                                                                midi_max(slot.map.control.kind))) {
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
            if (slot.touch == TouchState::Touched || slot.touch == TouchState::Unknown)
                return describe_touch(slot.touch);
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
    if (const auto *error = diagnostic_block(control, now))
        throw std::logic_error(error);
    for (auto &slot : slots_)
        if (slot.map.control == control) {
            if (value > midi_max(slot.map.feedback->kind))
                throw std::invalid_argument("Motor position exceeds this MIDI output's range");
            return send_position(slot, value, now, send);
        }
    throw std::logic_error("Motor binding is unavailable");
}

MotorFeedback::Packet MotorFeedback::send_position(Slot &slot, unsigned value, std::uint64_t now,
                                                   const Send &send) {
    const auto &binding = *slot.map.feedback;
    const bool is_motor = is_motor_mode(slot.map.mode);
    const auto packet = encode_midi(binding.control(), value);
    if (!packet)
        throw std::logic_error("Invalid MIDI feedback packet");
    slot.target = value;
    slot.command_time = now;
    if (is_motor)
        last_motor_time_ = now;
    send(*packet);
    slot.sent = value;
    if (is_motor)
        slot.last_command = value;
    return *packet;
}

std::optional<unsigned> MotorFeedback::last_motor(const MidiControl &control) const {
    for (const auto &slot : slots_)
        if (is_motor_mode(slot.map.mode) && slot.map.control == control)
            return slot.last_command;
    return std::nullopt;
}
} // namespace brasscue
