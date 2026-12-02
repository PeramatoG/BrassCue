// BrassCue - GPL-3.0. Executor assignments independent of MIDI and UDP transport.
#pragma once
#include "../osc/osc_message.hpp"
#include "midi_event.hpp"
#include <deque>
#include <functional>

namespace brasscue {
enum class ExecutorMode { Disabled, Fader, FaderCommand, Go, Key, Directional, Percent };
struct ExecutorTarget {
    unsigned pool = 0; // 0 selects MA3's active data pool.
    unsigned page = 1;
    unsigned executor = 201;
};
struct ExecutorMapping {
    MidiControl control;
    ExecutorMode mode = ExecutorMode::Disabled;
    ExecutorTarget target;
    bool invert = false;
    unsigned minimum = 0, maximum = 100;
    unsigned sensitivity = 2; // Percent per detent in Percent mode.
};
inline constexpr std::size_t kMaxExecutorMappings = 64;
void validate_mappings(const std::vector<ExecutorMapping> &mappings);
const char *executor_mode_name(ExecutorMode mode);
struct ExecutorPreferences {
    std::string input;
    std::vector<ExecutorMapping> mappings;
};
std::string serialize_executor_preferences(const ExecutorPreferences &preferences);
ExecutorPreferences parse_executor_preferences(std::string_view text);

class ExecutorRouter {
  public:
    using Send = std::function<void(const OscMessage &)>;
    void configure(std::vector<ExecutorMapping> mappings);
    void arm(std::string_view prefix);
    // Outstanding key releases are attempted once even if a send fails.
    bool disarm(const Send &send) noexcept;
    bool active() const {
        return active_;
    }
    void input(const MidiEvent &event, const Send &send);
    void flush(const Send &send);
    const std::vector<ExecutorMapping> &mappings() const {
        return mappings_;
    }

  private:
    struct ControlState {
        std::string address;
        std::optional<unsigned> pending, last;
        bool pressed = false;
    };
    struct Turn {
        std::size_t index;
        float value;
        unsigned repeats;
    };
    void send_fader(std::size_t index, unsigned raw, const Send &send);
    std::vector<ExecutorMapping> mappings_;
    std::vector<ControlState> states_;
    std::deque<Turn> turns_;
    std::size_t next_fader_ = 0;
    bool active_ = false;
};
} // namespace brasscue
