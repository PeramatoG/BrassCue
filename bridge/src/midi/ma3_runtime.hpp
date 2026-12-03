// BrassCue - GPL-3.0. Shared application OSC session and executor routing.
#pragma once
#include "../osc/ma3_osc.hpp"
#include "ma3_feedback.hpp"
#include <utility>

namespace brasscue {
enum class MidiLearn { Any, Absolute, Touch };
class Ma3Runtime {
  public:
    ~Ma3Runtime();
    void start(Ma3OscSettings settings);
    void stop() noexcept;
    void send(const OscMessage &message);
    void command(std::string text);
    void arm();
    void disarm() noexcept;
    void configure(std::vector<ExecutorMapping> mappings);
    void begin_learn(MidiLearn filter = MidiLearn::Any);
    void cancel_learn() {
        learning_ = false;
        learned_.reset();
    }
    bool learning() const {
        return learning_;
    }
    bool learning_touch() const {
        return learning_ && learn_filter_ == MidiLearn::Touch;
    }
    bool learning_absolute() const {
        return learning_ && learn_filter_ == MidiLearn::Absolute;
    }
    std::optional<MidiEvent> take_learned() {
        return std::exchange(learned_, std::nullopt);
    }
    bool configured() const {
        return configured_;
    }
    void input(const MidiEvent &event);
    void tick();
    void receive(std::uint64_t now);
    void flush();
    void resync();
    std::uint64_t connection_revision() const {
        return connection_revision_;
    }
    const Ma3Feedback &feedback() const {
        return feedback_;
    }
    bool waiting_for_page() const {
        return requested_page_.has_value();
    }
    std::optional<OscTime> last_feedback_time() const {
        return last_feedback_time_;
    }
    const Ma3OscSession &osc() const {
        return session_;
    }
    const Ma3OscSettings &settings() const {
        return settings_;
    }
    const ExecutorRouter &router() const {
        return router_;
    }
    const std::string &error() const {
        return error_;
    }
    std::uint64_t log_revision() const {
        return log_revision_;
    }
    std::string log() const;

  private:
    void append(const char *direction, const OscEndpoint &peer, OscTime time,
                const OscMessage &message);
    Ma3OscSession session_;
    Ma3OscSettings settings_;
    ExecutorRouter router_;
    Ma3Feedback feedback_;
    std::optional<unsigned> requested_page_;
    std::optional<OscTime> last_feedback_time_;
    const ExecutorRouter::Send route_ = [this](const OscMessage &message) { send(message); };
    std::deque<std::string> log_;
    std::string error_;
    std::uint64_t log_revision_ = 0, connection_revision_ = 0;
    std::optional<MidiEvent> learned_;
    MidiLearn learn_filter_ = MidiLearn::Any;
    bool learning_ = false, configured_ = false;
};
} // namespace brasscue
