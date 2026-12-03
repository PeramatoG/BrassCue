// BrassCue - GPL-3.0.
#include "surface_runtime.hpp"
#include <algorithm>
#include <stdexcept>

namespace brasscue {
namespace {
constexpr std::uint64_t kDiagnosticMs = 30000;
}
SurfaceRuntime::SurfaceRuntime(std::unique_ptr<MidiDevice> device) : device_(std::move(device)) {}

void SurfaceRuntime::connect(std::string name) {
    disconnect();
    device_->open(name);
    name_ = std::move(name);
    error_.clear();
    next_presence_check_ = 0;
}
void SurfaceRuntime::disconnect() noexcept {
    ma3_.disarm();
    disconnect_output();
    device_->close();
    motors_.forget_input();
    name_.clear();
    ma3_.cancel_learn();
}
void SurfaceRuntime::stop() noexcept {
    disconnect();
    ma3_.stop();
}
void SurfaceRuntime::arm() {
    if (motor_diagnostic_active())
        throw std::logic_error("End motor diagnostics before arming executor control");
    if (!connected())
        throw std::logic_error("Connect a MIDI input before arming executor control");
    if (motors_.settling(feedback_clock()))
        throw std::logic_error("Wait for the last motor movement before arming executor control");
    ma3_.cancel_learn();
    if (!drain_motion(feedback_clock()))
        throw std::runtime_error("MIDI input backlog. Wait and arm executor control again");
    ma3_.arm();
    error_.clear();
}
void SurfaceRuntime::learn(MidiLearn filter) {
    if (motor_diagnostic_active())
        throw std::logic_error("End motor diagnostics before learning MIDI");
    if (!connected())
        throw std::logic_error("Connect a MIDI input before using MIDI Learn");
    motors_.disarm();
    if (motors_.settling(feedback_clock()))
        throw std::logic_error("Wait for the last motor movement before learning MIDI");
    if (!drain_motion(feedback_clock()))
        throw std::runtime_error("MIDI input backlog. Wait and start MIDI Learn again");
    ma3_.begin_learn(filter);
}
void SurfaceRuntime::tick(std::uint64_t now) {
    // Observe queued diagnostic input without routing it when the mode expires.
    if (diagnostic_ && now >= diagnostic_->deadline) {
        drain_motion(now);
        end_motor_diagnostic();
    }
    if ((connected() || output_connected()) && now >= next_presence_check_) {
        next_presence_check_ = now + 1000;
        try {
            if (connected() && !device_->present()) {
                disconnect();
                error_ = "MIDI input disconnected. Refresh and reconnect explicitly";
            } else if (output_connected() && !device_->output_present()) {
                disconnect_output();
                error_ = "MIDI output disconnected. Refresh and reconnect explicitly";
            }
        } catch (const std::exception &error) {
            disconnect();
            error_ = error.what();
        }
    }
    if (motors_.active() &&
        (armed_osc_revision_ != ma3_.connection_revision() || ma3_.feedback().timed_out(now)))
        motors_.interrupt("OSC or MA3 feedback interrupted. Outputs disarmed");
    ma3_.receive(now);
    const auto batch = device_->drain();
    if (batch.overflow) {
        disarm_feedback();
        motors_.forget_input();
        ma3_.disarm();
        ma3_.cancel_learn();
        error_ = "MIDI event queue overflow. Executor control disarmed";
    } else {
        for (const auto &message : batch.events)
            event(message, now);
    }
    ma3_.flush();
    motors_.tick(
        ma3_.feedback(), now, [this](const auto &packet) { device_->send(packet); },
        !ma3_.waiting_for_page() && batch.events.size() < kMidiDrainLimit);
}
void SurfaceRuntime::configure(std::vector<ExecutorMapping> mappings) {
    validate_mappings(mappings);
    end_motor_diagnostic();
    motors_.configure(mappings);
    ma3_.configure(std::move(mappings));
}
void SurfaceRuntime::connect_output(std::string name) {
    disconnect_output();
    device_->open_output(name);
    output_name_ = std::move(name);
    next_presence_check_ = 0;
    error_.clear();
}
void SurfaceRuntime::disconnect_output() noexcept {
    disarm_feedback();
    device_->close_output();
    output_name_.clear();
}
void SurfaceRuntime::arm_feedback(bool motors, bool leds) {
    if (motor_diagnostic_active())
        throw std::logic_error("End motor diagnostics before arming live feedback");
    if (!output_connected() || !device_->output_present())
        throw std::logic_error("Connect a current MIDI output before arming feedback");
    if (motors && (!connected() || !device_->present()))
        throw std::logic_error("Motor feedback requires a current MIDI input to detect motion");
    if (ma3_.learning() || ma3_.waiting_for_page())
        throw std::logic_error("Finish MIDI Learn or wait for MA3 to confirm the new page");
    if (motors && motors_.settling(feedback_clock()))
        throw std::logic_error("Wait for the last motor movement before arming live feedback");
    motors_.arm(motors, leds, ma3_.feedback(), feedback_clock());
    armed_osc_revision_ = ma3_.connection_revision();
}
void SurfaceRuntime::disarm_feedback() {
    end_motor_diagnostic();
    motors_.disarm();
}
const char *SurfaceRuntime::arm_motor_diagnostic(const MidiControl &control, std::uint64_t now) {
    if (diagnostic_)
        return "End the current motor diagnostic first";
    if (!connected() || !output_connected() || !device_->present() || !device_->output_present())
        return "Connect a current MIDI input and output";
    const auto &maps = ma3_.router().mappings();
    const auto binding = std::find_if(maps.begin(), maps.end(), [&](const auto &map) {
        return map.control == control && map.feedback && is_motor_mode(map.mode);
    });
    if (binding == maps.end())
        return "Select a configured motor binding";
    ma3_.disarm();
    ma3_.cancel_learn();
    motors_.disarm();
    diagnostic_ = Diagnostic{control, now + kDiagnosticMs};
    return nullptr;
}
const char *SurfaceRuntime::motor_diagnostic_block(std::uint64_t now) const {
    if (!diagnostic_ || now >= diagnostic_->deadline)
        return "Arm the diagnostic to send a position";
    if (!connected() || !output_connected())
        return "Connect a current MIDI input and output";
    return motors_.diagnostic_block(diagnostic_->control, now);
}
MotorFeedback::Packet SurfaceRuntime::send_motor_diagnostic(unsigned value, std::uint64_t now) {
    if (!diagnostic_ || now >= diagnostic_->deadline)
        throw std::logic_error("Arm the diagnostic to send a position");
    // Handle the latest physical movement before considering the manual write.
    if (!drain_motion(now)) {
        end_motor_diagnostic();
        throw std::runtime_error("MIDI input backlog. Motor diagnostic disarmed");
    }
    if (const auto *error = motor_diagnostic_block(now))
        throw std::logic_error(error);
    try {
        if (!device_->present() || !device_->output_present())
            throw std::runtime_error("MIDI port unavailable. Motor diagnostic disarmed");
        return motors_.send_diagnostic(diagnostic_->control, value, now,
                                       [this](const auto &packet) { device_->send(packet); });
    } catch (const std::exception &) {
        end_motor_diagnostic();
        throw;
    }
}
bool SurfaceRuntime::drain_motion(std::uint64_t now) {
    const auto batch = device_->drain();
    if (batch.overflow || batch.events.size() >= kMidiDrainLimit) {
        disarm_feedback();
        motors_.forget_input();
        ma3_.disarm();
        ma3_.cancel_learn();
        return false;
    }
    for (const auto &message : batch.events)
        event(message, now, false);
    return true;
}
void SurfaceRuntime::event(const MidiEvent &event, std::uint64_t now, bool route) {
    auto detail = describe_control(event.control);
    const bool note = event.control.kind == MidiKind::Note;
    const bool touch = note && motors_.is_touch_sensor(event.control);
    if (note)
        detail += touch ? (event.value ? " Touch press " : " Touch release ")
                        : (event.value ? " Down " : " Up ");
    else
        detail += " Value ";
    detail += std::to_string(event.value);
    const auto &mappings = ma3_.router().mappings();
    const bool absolute = event.control.kind == MidiKind::PitchBend ||
                          (event.control.kind == MidiKind::Cc &&
                           (ma3_.learning_absolute() ||
                            std::any_of(mappings.begin(), mappings.end(), [&](const auto &map) {
                                return is_motor_mode(map.mode) && map.control == event.control;
                            })));
    if (absolute) {
        const auto tenths = scale_midi_position(event.value, midi_max(event.control.kind), 1000);
        detail += " (" + std::to_string(tenths / 10) + "." + std::to_string(tenths % 10) + "%)";
    }
    if (event.bytes)
        detail += " [" + describe_midi_packet(*event.bytes) + "]";
    log_.push_back(describe_osc_time(event.time) + " " + detail + "\n");
    if (log_.size() > 100)
        log_.pop_front();
    ++log_revision_;
    const bool consumed = motors_.input(event, now);
    if (route && !motor_diagnostic_active() && (!consumed || (touch && ma3_.learning_touch())))
        ma3_.input(event);
}
std::string SurfaceRuntime::log() const {
    std::string result;
    for (const auto &line : log_)
        result += line;
    return result;
}
} // namespace brasscue
