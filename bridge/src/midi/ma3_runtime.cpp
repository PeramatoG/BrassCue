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
    ++connection_revision_;
    disarm();
    session_.stop();
    feedback_.reset();
    requested_page_.reset();
    last_feedback_time_.reset();
    router_.set_page(0, settings_.prefix, route_);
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
    resync();
    configured_ = true;
}
void Ma3Runtime::begin_learn(MidiLearn filter) {
    disarm();
    cancel_learn();
    learn_filter_ = filter;
    learning_ = true;
}
void Ma3Runtime::input(const MidiEvent &event) {
    if (!valid_midi_control(event.control) || event.value > midi_max(event.control.kind))
        return;
    if (learning_) {
        const bool note = event.control.kind == MidiKind::Note;
        if (note ? event.value && learn_filter_ != MidiLearn::Absolute
                 : learn_filter_ != MidiLearn::Touch) {
            learned_ = event;
            learning_ = false;
        }
        return;
    }
    try {
        router_.input(event, route_);
        if (const auto page = router_.take_page_request()) {
            requested_page_ = page;
            resync();
        }
    } catch (const std::exception &error) {
        error_ = error.what();
        disarm();
    }
}
void Ma3Runtime::resync() {
    feedback_.resync();
    if (!router_.set_page(0, settings_.prefix, route_))
        error_ = "One or more MA3 key releases could not be sent locally";
}
void Ma3Runtime::tick() {
    receive(feedback_clock());
    flush();
}
void Ma3Runtime::receive(std::uint64_t now) {
    if (!session_.listening())
        return;
    try {
        session_.poll([&](const OscMessage &message, const OscEndpoint &peer, OscTime time) {
            if (peer.ip == settings_.destination.ip &&
                feedback_.receive(message, settings_.prefix, now) && feedback_.fresh(now))
                last_feedback_time_ = time;
            append("RX", peer, time, message);
        });
        auto page = feedback_.page(now);
        if (requested_page_ && page && page->page == *requested_page_)
            requested_page_.reset();
        if (requested_page_)
            page.reset();
        if (!router_.set_page(page ? page->page : 0, settings_.prefix, route_,
                              page ? page->pool : 0))
            error_ = "One or more MA3 key releases could not be sent locally";
    } catch (const std::exception &error) {
        error_ = error.what();
        stop();
    }
}
void Ma3Runtime::flush() {
    if (!session_.listening())
        return;
    try {
        router_.flush(route_);
    } catch (const std::exception &error) {
        error_ = error.what();
        disarm();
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
