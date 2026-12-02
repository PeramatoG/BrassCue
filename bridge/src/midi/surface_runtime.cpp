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
    ma3_.cancel_learn();
    device_.drain(true);
    ma3_.arm();
    error_.clear();
}
void SurfaceRuntime::learn() {
    if (!connected())
        throw std::logic_error("Connect a MIDI input before using MIDI Learn");
    device_.drain(true);
    ma3_.begin_learn();
}
void SurfaceRuntime::tick(std::uint64_t now) {
    if (connected() && now >= next_presence_check_) {
        next_presence_check_ = now + 1000;
        try {
            if (!device_.present()) {
                disconnect();
                error_ = "MIDI input disconnected. Refresh and reconnect explicitly";
            }
        } catch (const std::exception &error) {
            disconnect();
            error_ = error.what();
        }
    }
    const auto batch = device_.drain();
    if (batch.overflow) {
        ma3_.disarm();
        ma3_.cancel_learn();
        error_ = "MIDI event queue overflow. Executor control disarmed";
    }
    for (const auto &message : batch.events)
        event(message);
    ma3_.tick();
}
void SurfaceRuntime::event(const MidiEvent &event) {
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
    ma3_.input(event);
}
std::string SurfaceRuntime::log() const {
    std::string result;
    for (const auto &line : log_)
        result += line;
    return result;
}
} // namespace brasscue
