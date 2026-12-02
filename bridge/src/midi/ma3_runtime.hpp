// BrassCue - GPL-3.0. Shared application OSC session and executor routing.
#pragma once
#include "../osc/ma3_osc.hpp"
#include "executor_mapping.hpp"
#include <utility>

namespace brasscue {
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
    void begin_learn();
    void cancel_learn() {
        learning_ = false;
        learned_.reset();
    }
    bool learning() const {
        return learning_;
    }
    std::optional<MidiControl> take_learned() {
        return std::exchange(learned_, std::nullopt);
    }
    bool configured() const {
        return configured_;
    }
    void input(const MidiEvent &event);
    void tick();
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
    const ExecutorRouter::Send route_ = [this](const OscMessage &message) { send(message); };
    std::deque<std::string> log_;
    std::string error_;
    std::uint64_t log_revision_ = 0;
    std::optional<MidiControl> learned_;
    bool learning_ = false, configured_ = false;
};
} // namespace brasscue
