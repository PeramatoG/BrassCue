// BrassCue - GPL-3.0. One OSC listener shared by routing and the diagnostics view.
#include "ma3_runtime.hpp"
#include <stdexcept>

namespace brasscue {
Ma3Runtime::~Ma3Runtime() {
    stop();
}
void Ma3Runtime::start(Ma3OscSettings settings) {
    stop();
    validate_ma3_settings(settings);
    session_.start(settings);
    settings_ = std::move(settings);
    error_.clear();
}
void Ma3Runtime::stop() noexcept {
    disarm();
    session_.stop();
}
void Ma3Runtime::send(const OscMessage &message) {
    session_.send(message);
    append("TX", settings_.destination, *session_.last_sent(), message);
}
void Ma3Runtime::command(std::string text) {
    const auto message = session_.send_command(std::move(text));
    append("TX", settings_.destination, *session_.last_sent(), message);
}
void Ma3Runtime::arm() {
    if (!session_.sending())
        throw std::logic_error("Enable OSC before arming executor control");
    cancel_learn();
    router_.arm(settings_.prefix);
    error_.clear();
}
void Ma3Runtime::disarm() noexcept {
    if (!router_.disarm(route_))
        error_ = "One or more MA3 key releases could not be sent locally";
}
void Ma3Runtime::configure(std::vector<ExecutorMapping> mappings) {
    validate_mappings(mappings);
    disarm();
    router_.configure(std::move(mappings));
    configured_ = true;
}
void Ma3Runtime::begin_learn() {
    disarm();
    cancel_learn();
    learning_ = true;
}
void Ma3Runtime::input(const MidiEvent &event) {
    if (!valid_midi_control(event.control))
        return;
    if (learning_) {
        if (event.control.kind == MidiKind::Cc || event.value) {
            learned_ = event.control;
            learning_ = false;
        }
        return;
    }
    try {
        router_.input(event, route_);
    } catch (const std::exception &error) {
        error_ = error.what();
        disarm();
    }
}
void Ma3Runtime::tick() {
    if (!session_.listening())
        return;
    try {
        router_.flush(route_);
    } catch (const std::exception &error) {
        error_ = error.what();
        disarm();
    }
    try {
        session_.poll([this](const OscMessage &message, const OscEndpoint &peer, OscTime time) {
            append("RX", peer, time, message);
        });
    } catch (const std::exception &error) {
        error_ = error.what();
        stop();
    }
}
void Ma3Runtime::append(const char *direction, const OscEndpoint &peer, OscTime time,
                        const OscMessage &message) {
    auto body = describe_osc(message);
    if (body.size() > 900)
        body = body.substr(0, 900) + " ...";
    log_.push_back(describe_osc_time(time) + " " + direction + " " + describe_endpoint(peer) +
                   "  " + body + "\n");
    if (log_.size() > 100)
        log_.pop_front();
    ++log_revision_;
}
std::string Ma3Runtime::log() const {
    std::string text;
    for (const auto &line : log_)
        text += line;
    return text;
}
} // namespace brasscue
