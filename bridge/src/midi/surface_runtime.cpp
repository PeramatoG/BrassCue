// BrassCue - GPL-3.0.
#include "surface_runtime.hpp"
#include <stdexcept>

namespace brasscue {
void SurfaceRuntime::connect(std::string name) {
    disconnect();
    device_.open(name);
    name_ = std::move(name);
    error_.clear();
    next_presence_check_ = 0;
}
void SurfaceRuntime::disconnect() noexcept {
    ma3_.disarm();
    disconnect_output();
    device_.close();
    name_.clear();
    ma3_.cancel_learn();
}
void SurfaceRuntime::stop() noexcept {
    disconnect();
    ma3_.stop();
}
void SurfaceRuntime::arm() {
    if (!connected())
        throw std::logic_error("Connect a MIDI input before arming executor control");
    if (motors_.settling(feedback_clock()))
        throw std::logic_error("Wait for the last motor movement before arming executor control");
    ma3_.cancel_learn();
    device_.drain(true);
    ma3_.arm();
    error_.clear();
}
void SurfaceRuntime::learn() {
    if (!connected())
        throw std::logic_error("Connect a MIDI input before using MIDI Learn");
    motors_.disarm();
    if (motors_.settling(feedback_clock()))
        throw std::logic_error("Wait for the last motor movement before learning MIDI");
    device_.drain(true);
    ma3_.begin_learn();
}
void SurfaceRuntime::tick(std::uint64_t now) {
    if ((connected() || output_connected()) && now >= next_presence_check_) {
        next_presence_check_ = now + 1000;
        try {
            if (connected() && !device_.present()) {
                disconnect();
                error_ = "MIDI input disconnected. Refresh and reconnect explicitly";
            } else if (output_connected() && !device_.output_present()) {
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
    const auto batch = device_.drain();
    if (batch.overflow) {
        motors_.disarm();
        ma3_.disarm();
        ma3_.cancel_learn();
        error_ = "MIDI event queue overflow. Executor control disarmed";
    }
    for (const auto &message : batch.events)
        event(message, now);
    ma3_.flush();
    if (!ma3_.waiting_for_page() || ma3_.feedback().timed_out(now))
        motors_.tick(ma3_.feedback(), now, [this](const auto &packet) { device_.send(packet); });
}
void SurfaceRuntime::configure(std::vector<ExecutorMapping> mappings) {
    validate_mappings(mappings);
    motors_.configure(mappings);
    ma3_.configure(std::move(mappings));
}
void SurfaceRuntime::connect_output(std::string name) {
    disconnect_output();
    device_.open_output(name);
    output_name_ = std::move(name);
    next_presence_check_ = 0;
    error_.clear();
}
void SurfaceRuntime::disconnect_output() noexcept {
    motors_.disarm();
    device_.close_output();
    output_name_.clear();
}
void SurfaceRuntime::arm_feedback(bool motors, bool leds) {
    if (!output_connected() || !device_.output_present())
        throw std::logic_error("Connect a current MIDI output before arming feedback");
    if (motors && (!connected() || !device_.present()))
        throw std::logic_error("Motor feedback requires a current MIDI input to detect motion");
    if (ma3_.learning() || ma3_.waiting_for_page())
        throw std::logic_error("Finish MIDI Learn or wait for MA3 to confirm the new page");
    motors_.arm(motors, leds, ma3_.feedback(), feedback_clock());
    armed_osc_revision_ = ma3_.connection_revision();
}
void SurfaceRuntime::event(const MidiEvent &event, std::uint64_t now) {
    auto detail = describe_control(event.control);
    if (event.control.kind == MidiKind::Note)
        detail += event.value ? " Down " : " Up ";
    else
        detail += " Value ";
    log_.push_back(describe_osc_time(event.time) + " " + detail + std::to_string(event.value) +
                   "\n");
    if (log_.size() > 100)
        log_.pop_front();
    ++log_revision_;
    if (!motors_.input(event, now))
        ma3_.input(event);
}
std::string SurfaceRuntime::log() const {
    std::string result;
    for (const auto &line : log_)
        result += line;
    return result;
}
} // namespace brasscue
