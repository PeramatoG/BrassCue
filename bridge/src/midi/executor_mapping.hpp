// BrassCue - GPL-3.0. Executor assignments independent of MIDI and UDP transport.
#pragma once
#include "../osc/osc_message.hpp"
#include "midi_event.hpp"
#include <deque>
#include <functional>

namespace brasscue {
enum class ExecutorMode { Disabled, Fader, FaderCommand, Go, Key, Directional, Percent, Page };
struct ExecutorTarget {
    unsigned pool = 0; // 0 selects MA3's active data pool.
    unsigned page = 1; // 0 follows a fresh MA3 page observation.
    unsigned executor = 201;
};
struct FeedbackOutput {
    unsigned channel = 1, number = 0;
    unsigned off = 0, on = 127; // Explicit device values for a configured Note LED.
    MidiKind kind = MidiKind::Cc;
    std::optional<MidiControl> touch; // Note On (nonzero) presses, Note Off or zero releases.
    MidiControl control() const {
        return {kind, channel, number};
    }
    bool operator==(const FeedbackOutput &other) const {
        return control() == other.control() && off == other.off && on == other.on &&
               touch == other.touch;
    }
};
struct ExecutorMapping {
    MidiControl control;
    ExecutorMode mode = ExecutorMode::Disabled;
    ExecutorTarget target;
    bool invert = false;
    unsigned minimum = 0, maximum = 100;
    unsigned sensitivity = 2; // Percent per detent in Percent mode.
    std::optional<FeedbackOutput> feedback;
};
inline constexpr std::size_t kMaxExecutorMappings = 64;
bool supports_feedback(ExecutorMode mode);
bool is_motor_mode(ExecutorMode mode);
bool supports_executor_mode(MidiKind input, ExecutorMode mode);
const char *mapping_validation_error(const std::vector<ExecutorMapping> &mappings);
void validate_mappings(const std::vector<ExecutorMapping> &mappings);
const char *executor_mode_name(ExecutorMode mode);
struct ExecutorPreferences {
    std::string input;
    std::vector<ExecutorMapping> mappings;
    std::string output;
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
    bool set_page(unsigned page, std::string_view prefix, const Send &send, unsigned pool = 0);
    std::optional<unsigned> take_page_request();
    unsigned effective_page(const ExecutorMapping &map) const;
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
    unsigned page_ = 0, pool_ = 0;
    std::optional<unsigned> page_request_;
    bool active_ = false;
};
} // namespace brasscue
