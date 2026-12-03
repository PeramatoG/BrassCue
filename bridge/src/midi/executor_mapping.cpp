// BrassCue - GPL-3.0.
#include "executor_mapping.hpp"
#include "../osc/ma3_osc.hpp"
#include <algorithm>
#include <array>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace brasscue {
namespace {
constexpr std::array names{"Disabled",        "Fader OSC",         "Fader command",
                           "Go+ on press",    "Key press/release", "Encoder directional",
                           "Encoder percent", "Select MA3 page"};
bool note_mode(ExecutorMode mode) {
    return mode == ExecutorMode::Go || mode == ExecutorMode::Key || mode == ExecutorMode::Page;
}
bool command_mode(ExecutorMode mode) {
    return mode == ExecutorMode::Go || mode == ExecutorMode::FaderCommand ||
           mode == ExecutorMode::Page;
}
std::string target_number(const ExecutorTarget &target) {
    return std::to_string(target.page) + "." + std::to_string(target.executor);
}
std::string address_for(const ExecutorMapping &map, std::string_view prefix) {
    if (command_mode(map.mode))
        return ma3_command_address(prefix);
    std::string path;
    if (!prefix.empty())
        path = "/" + std::string(prefix);
    if (map.target.pool)
        path += "/DataPool" + std::to_string(map.target.pool);
    path += "/Page" + std::to_string(map.target.page) + "/";
    path += map.mode == ExecutorMode::Key     ? "Key"
            : map.mode == ExecutorMode::Fader ? "Fader"
                                              : "Encoder";
    return path + std::to_string(map.target.executor);
}
} // namespace
const char *executor_mode_name(ExecutorMode mode) {
    return names.at(static_cast<unsigned>(mode));
}
bool is_motor_mode(ExecutorMode mode) {
    return mode == ExecutorMode::Fader || mode == ExecutorMode::FaderCommand;
}
bool supports_feedback(ExecutorMode mode) {
    return is_motor_mode(mode) || mode == ExecutorMode::Go || mode == ExecutorMode::Key;
}
bool supports_executor_mode(MidiKind input, ExecutorMode mode) {
    if (static_cast<unsigned>(mode) >= names.size())
        return false;
    if (mode == ExecutorMode::Disabled)
        return true;
    if (input == MidiKind::Note)
        return note_mode(mode);
    if (input == MidiKind::PitchBend)
        return is_motor_mode(mode);
    return input == MidiKind::Cc && !note_mode(mode);
}
const char *mapping_validation_error(const std::vector<ExecutorMapping> &mappings) {
    if (mappings.size() > kMaxExecutorMappings)
        return "At most 64 executor assignments are supported";
    unsigned motors = 0;
    for (std::size_t i = 0; i < mappings.size(); ++i) {
        const auto &m = mappings[i];
        if (!valid_midi_control(m.control) || static_cast<unsigned>(m.mode) >= names.size())
            return "Invalid MIDI control or executor mode";
        if (m.target.pool > 9999 || m.target.page > 9999 ||
            (m.mode == ExecutorMode::Page && !m.target.page) || !m.target.executor ||
            m.target.executor > 9999)
            return "Invalid page, data pool or executor number";
        if (m.minimum > m.maximum || m.maximum > 100 || !m.sensitivity || m.sensitivity > 100)
            return "Invalid fader range or encoder sensitivity";
        if (!supports_executor_mode(m.control.kind, m.mode))
            return "Use Note for buttons, CC for encoders, and CC or Pitch Bend for faders";
        if (m.mode == ExecutorMode::Key && !m.target.pool)
            return "Held MA3 keys require an explicit data pool";
        if (command_mode(m.mode) && m.target.pool)
            return "Command modes use the selected MA3 data pool";
        if (m.feedback) {
            const bool motor = is_motor_mode(m.mode);
            const auto &out = *m.feedback;
            if (!supports_feedback(m.mode) || !valid_midi_control(out.control()) ||
                (motor ? out.kind == MidiKind::Note : out.kind != MidiKind::Note) ||
                out.off > 127 || out.on > 127 || (!motor && (!out.on || out.off == out.on)) ||
                (motor && (m.minimum == m.maximum || ++motors > 9)))
                return "Invalid feedback assignment or more than nine motors";
            if (out.touch) {
                if (!motor || out.touch->kind != MidiKind::Note || !valid_midi_control(*out.touch))
                    return "Motor touch sensors require a valid MIDI Note";
                for (std::size_t j = 0; j < mappings.size(); ++j) {
                    const auto &other = mappings[j];
                    if ((other.mode != ExecutorMode::Disabled && *out.touch == other.control) ||
                        (other.feedback && (*out.touch == other.feedback->control() ||
                                            (i != j && out.touch == other.feedback->touch))))
                        return "A touch sensor must have a dedicated MIDI Note";
                }
            }
        }
        for (std::size_t j = 0; j < i; ++j) {
            const auto &other = mappings[j];
            if (m.feedback && other.feedback && m.feedback->control() == other.feedback->control())
                return "Each MIDI feedback output may be assigned only once";
            const auto overlaps = [](const ExecutorMapping &binding, const ExecutorMapping &input) {
                return binding.feedback && input.mode != ExecutorMode::Disabled &&
                       binding.feedback->control() == input.control;
            };
            if (overlaps(m, other) || overlaps(other, m))
                return "Feedback output overlaps another routed MIDI input";
            if (other.control == m.control)
                return "Each MIDI control may be assigned only once";
            if (m.mode == ExecutorMode::Key && other.mode == ExecutorMode::Key &&
                m.target.pool == other.target.pool && m.target.executor == other.target.executor &&
                (!m.target.page || !other.target.page || m.target.page == other.target.page))
                return "Each MA3 key may be held by only one MIDI control";
        }
    }
    return nullptr;
}

void validate_mappings(const std::vector<ExecutorMapping> &mappings) {
    if (const auto *error = mapping_validation_error(mappings))
        throw std::invalid_argument(error);
}

std::string serialize_executor_preferences(const ExecutorPreferences &preferences) {
    validate_mappings(preferences.mappings);
    for (const auto *name : {&preferences.input, &preferences.output})
        if (name->size() > 256 || name->find_first_of("\r\n\0", 0, 3) != std::string::npos)
            throw std::invalid_argument("Invalid MIDI port name");
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "3 " << std::quoted(preferences.input) << ' ' << std::quoted(preferences.output);
    for (const auto &m : preferences.mappings) {
        out << ' ' << static_cast<unsigned>(m.control.kind) << ' ' << m.control.channel << ' '
            << m.control.number << ' ' << static_cast<unsigned>(m.mode) << ' ' << m.target.pool
            << ' ' << m.target.page << ' ' << m.target.executor << ' ' << m.invert << ' '
            << m.minimum << ' ' << m.maximum << ' ' << m.sensitivity << ' ' << bool(m.feedback);
        if (m.feedback) {
            out << ' ' << m.feedback->channel << ' ' << m.feedback->number << ' ' << m.feedback->off
                << ' ' << m.feedback->on << ' ' << static_cast<unsigned>(m.feedback->kind) << ' '
                << bool(m.feedback->touch);
            if (const auto &touch = m.feedback->touch)
                out << ' ' << touch->channel << ' ' << touch->number;
        }
    }
    return out.str();
}
ExecutorPreferences parse_executor_preferences(std::string_view text) {
    if (text.size() > 8192)
        throw std::invalid_argument("Executor preferences exceed size limit");
    std::istringstream input{std::string(text)};
    input.imbue(std::locale::classic());
    unsigned version = 0;
    ExecutorPreferences prefs;
    if (!(input >> version >> std::quoted(prefs.input)) || version < 1 || version > 3)
        throw std::invalid_argument("Invalid executor preferences version");
    if (version >= 2 && !(input >> std::quoted(prefs.output)))
        throw std::invalid_argument("Missing MIDI output preference");
    while (input >> std::ws && input.peek() != std::char_traits<char>::eof()) {
        ExecutorMapping m;
        unsigned kind = 0, mode = 0;
        if (!(input >> kind >> m.control.channel >> m.control.number >> mode >> m.target.pool >>
              m.target.page >> m.target.executor >> m.invert >> m.minimum >> m.maximum >>
              m.sensitivity) ||
            prefs.mappings.size() == kMaxExecutorMappings || kind > (version == 3 ? 2u : 1u) ||
            mode >= names.size())
            throw std::invalid_argument("Invalid executor assignment record");
        m.control.kind = static_cast<MidiKind>(kind);
        m.mode = static_cast<ExecutorMode>(mode);
        if (version >= 2) {
            bool feedback = false;
            if (!(input >> feedback))
                throw std::invalid_argument("Missing MIDI feedback flag");
            if (feedback) {
                FeedbackOutput binding;
                if (!(input >> binding.channel >> binding.number >> binding.off >> binding.on))
                    throw std::invalid_argument("Invalid MIDI feedback record");
                binding.kind = is_motor_mode(m.mode) ? MidiKind::Cc : MidiKind::Note;
                if (version == 3) {
                    unsigned output_kind = 0;
                    bool touch = false;
                    if (!(input >> output_kind >> touch) || output_kind > 2)
                        throw std::invalid_argument("Invalid MIDI feedback type or touch flag");
                    binding.kind = static_cast<MidiKind>(output_kind);
                    if (touch) {
                        MidiControl sensor{MidiKind::Note};
                        if (!(input >> sensor.channel >> sensor.number))
                            throw std::invalid_argument("Invalid MIDI touch sensor record");
                        binding.touch = sensor;
                    }
                }
                m.feedback = binding;
            }
        }
        prefs.mappings.push_back(m);
    }
    (void)serialize_executor_preferences(prefs);
    return prefs;
}

void ExecutorRouter::configure(std::vector<ExecutorMapping> mappings) {
    if (active_)
        throw std::logic_error("Disarm executor control before editing assignments");
    validate_mappings(mappings);
    mappings_ = std::move(mappings);
}
void ExecutorRouter::arm(std::string_view prefix) {
    if (active_)
        return;
    if (std::none_of(mappings_.begin(), mappings_.end(),
                     [](auto &m) { return m.mode != ExecutorMode::Disabled; }))
        throw std::logic_error("Assign at least one active executor control");
    ma3_command_address(prefix);
    states_.assign(mappings_.size(), {});
    for (std::size_t i = 0; i < mappings_.size(); ++i) {
        auto map = mappings_[i];
        map.target.page = effective_page(map);
        if (!mappings_[i].target.page && !map.target.pool && !command_mode(map.mode))
            map.target.pool = pool_;
        if (map.target.page && map.mode != ExecutorMode::Disabled)
            states_[i].address = address_for(map, prefix);
    }
    active_ = true;
}
bool ExecutorRouter::disarm(const Send &send) noexcept {
    bool delivered = true;
    active_ = false;
    for (std::size_t i = 0; i < states_.size(); ++i)
        if (states_[i].pressed && mappings_[i].mode == ExecutorMode::Key)
            try {
                send({states_[i].address, {std::int32_t(0)}});
            } catch (const std::exception &) {
                delivered = false;
            }
    states_.clear();
    turns_.clear();
    next_fader_ = 0;
    return delivered;
}
void ExecutorRouter::input(const MidiEvent &event, const Send &send) {
    if (!active_)
        return;
    const auto found = std::find_if(mappings_.begin(), mappings_.end(),
                                    [&](auto &m) { return m.control == event.control; });
    if (found == mappings_.end() || found->mode == ExecutorMode::Disabled)
        return;
    const auto index = static_cast<std::size_t>(found - mappings_.begin());
    auto &state = states_[index];
    const auto mode = found->mode;
    if (state.address.empty())
        return;
    if (mode == ExecutorMode::Fader || mode == ExecutorMode::FaderCommand) {
        state.pending = std::min(event.value, midi_max(event.control.kind));
    } else if (note_mode(mode)) {
        const bool down = event.value != 0;
        if (state.pressed == down)
            return;
        if (mode == ExecutorMode::Key) {
            // Track a press before sending so error recovery can still attempt its release.
            if (down)
                state.pressed = true;
            send({state.address, {std::int32_t(down)}});
        } else if (down) {
            auto target = found->target;
            target.page = effective_page(*found);
            if (mode == ExecutorMode::Page) {
                send({state.address, {"Page " + std::to_string(target.page)}});
                page_request_ = target.page;
            } else {
                send({state.address, {"Go+ Page " + target_number(target)}});
            }
        }
        state.pressed = down;
    } else if (const auto steps = platform_relative(event.value)) {
        if (turns_.size() == 128)
            throw std::runtime_error("Encoder input exceeded the output backlog limit");
        const auto delta = found->invert ? -steps : steps;
        if (mode == ExecutorMode::Directional)
            turns_.push_back({index, delta > 0 ? 1.f : -1.f, unsigned(std::abs(delta))});
        else
            turns_.push_back(
                {index, float(std::clamp(delta * int(found->sensitivity), -100, 100)), 1});
    }
}
void ExecutorRouter::send_fader(std::size_t index, unsigned raw, const Send &send) {
    const auto &m = mappings_[index];
    auto &state = states_[index];
    const auto maximum = midi_max(m.control.kind);
    const auto position = m.invert ? maximum - raw : raw;
    const auto numerator = m.minimum * maximum + position * (m.maximum - m.minimum);
    // Deduplication compares the actual wire value, including rounded command percentages.
    const auto wire_value =
        m.mode == ExecutorMode::FaderCommand ? (numerator + maximum / 2) / maximum : numerator;
    if (state.last == wire_value)
        return;
    auto target = m.target;
    target.page = effective_page(m);
    if (m.mode == ExecutorMode::FaderCommand)
        send({state.address,
              {"FaderMaster Page " + target_number(target) + " At " + std::to_string(wire_value)}});
    else
        send({state.address, {static_cast<float>(wire_value) / static_cast<float>(maximum)}});
    state.last = wire_value;
}
void ExecutorRouter::flush(const Send &send) {
    if (!active_)
        return;
    for (std::size_t inspected = 0, sent = 0; inspected < states_.size() && sent < 16;
         ++inspected) {
        const auto index = next_fader_;
        next_fader_ = (next_fader_ + 1) % states_.size();
        if (const auto value = states_[index].pending) {
            send_fader(index, *value, send);
            states_[index].pending.reset();
            ++sent;
        }
    }
    for (unsigned budget = 0; budget < 16 && !turns_.empty(); ++budget) {
        auto &turn = turns_.front();
        const auto &state = states_[turn.index];
        if (mappings_[turn.index].mode == ExecutorMode::Directional)
            send({state.address, {static_cast<std::int32_t>(turn.value)}});
        else
            send({state.address, {turn.value}});
        if (!--turn.repeats)
            turns_.pop_front();
    }
}
unsigned ExecutorRouter::effective_page(const ExecutorMapping &map) const {
    return map.target.page ? map.target.page : page_;
}
bool ExecutorRouter::set_page(unsigned page, std::string_view prefix, const Send &send,
                              unsigned pool) {
    if (page_ == page && pool_ == pool)
        return true;
    const bool armed = active_;
    const bool released = disarm(send);
    page_ = page;
    pool_ = pool;
    if (armed && released)
        arm(prefix);
    return released;
}
std::optional<unsigned> ExecutorRouter::take_page_request() {
    return std::exchange(page_request_, std::nullopt);
}
} // namespace brasscue
