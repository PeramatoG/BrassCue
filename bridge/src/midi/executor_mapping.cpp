// BrassCue - GPL-3.0.
#include "executor_mapping.hpp"
#include "../osc/ma3_osc.hpp"
#include <algorithm>
#include <array>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace brasscue {
namespace {
constexpr std::array names{"Disabled",       "Fader OSC",         "Fader command",
                           "Go+ on press",   "Key press/release", "Encoder directional",
                           "Encoder percent"};
bool note_mode(ExecutorMode mode) {
    return mode == ExecutorMode::Go || mode == ExecutorMode::Key;
}
bool command_mode(ExecutorMode mode) {
    return mode == ExecutorMode::Go || mode == ExecutorMode::FaderCommand;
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
void validate_mappings(const std::vector<ExecutorMapping> &mappings) {
    if (mappings.size() > kMaxExecutorMappings)
        throw std::invalid_argument("At most 64 executor assignments are supported");
    for (std::size_t i = 0; i < mappings.size(); ++i) {
        const auto &m = mappings[i];
        if (!valid_midi_control(m.control) || static_cast<unsigned>(m.mode) >= names.size())
            throw std::invalid_argument("Invalid MIDI control or executor mode");
        if (m.target.pool > 9999 || !m.target.page || m.target.page > 9999 || !m.target.executor ||
            m.target.executor > 9999)
            throw std::invalid_argument("Page and executor must be 1–9999, pool 0–9999");
        if (m.minimum > m.maximum || m.maximum > 100 || !m.sensitivity || m.sensitivity > 100)
            throw std::invalid_argument("Invalid fader range or encoder sensitivity");
        if (m.mode != ExecutorMode::Disabled &&
            note_mode(m.mode) != (m.control.kind == MidiKind::Note))
            throw std::invalid_argument(
                "Button modes use Note input and fader/encoder modes use CC");
        if (m.mode == ExecutorMode::Key && !m.target.pool)
            throw std::invalid_argument("Held MA3 keys require an explicit data pool");
        if (command_mode(m.mode) && m.target.pool)
            throw std::invalid_argument("Command modes use the selected MA3 data pool");
        for (std::size_t j = 0; j < i; ++j) {
            const auto &other = mappings[j];
            if (other.control == m.control)
                throw std::invalid_argument("Each MIDI control may be assigned only once");
            if (m.mode == ExecutorMode::Key && other.mode == ExecutorMode::Key &&
                address_for(m, {}) == address_for(other, {}))
                throw std::invalid_argument("Each MA3 key may be held by only one MIDI control");
        }
    }
}

std::string serialize_executor_preferences(const ExecutorPreferences &preferences) {
    validate_mappings(preferences.mappings);
    if (preferences.input.size() > 256 ||
        preferences.input.find_first_of("\r\n\0", 0, 3) != std::string::npos)
        throw std::invalid_argument("Invalid MIDI input name");
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "1 " << std::quoted(preferences.input);
    for (const auto &m : preferences.mappings)
        out << ' ' << static_cast<unsigned>(m.control.kind) << ' ' << m.control.channel << ' '
            << m.control.number << ' ' << static_cast<unsigned>(m.mode) << ' ' << m.target.pool
            << ' ' << m.target.page << ' ' << m.target.executor << ' ' << m.invert << ' '
            << m.minimum << ' ' << m.maximum << ' ' << m.sensitivity;
    return out.str();
}
ExecutorPreferences parse_executor_preferences(std::string_view text) {
    if (text.size() > 8192)
        throw std::invalid_argument("Executor preferences exceed size limit");
    std::istringstream input{std::string(text)};
    input.imbue(std::locale::classic());
    unsigned version = 0;
    ExecutorPreferences prefs;
    if (!(input >> version >> std::quoted(prefs.input)) || version != 1)
        throw std::invalid_argument("Invalid executor preferences version");
    while (input >> std::ws && input.peek() != std::char_traits<char>::eof()) {
        ExecutorMapping m;
        unsigned kind = 0, mode = 0;
        if (!(input >> kind >> m.control.channel >> m.control.number >> mode >> m.target.pool >>
              m.target.page >> m.target.executor >> m.invert >> m.minimum >> m.maximum >>
              m.sensitivity) ||
            prefs.mappings.size() == kMaxExecutorMappings || kind > 1 || mode >= names.size())
            throw std::invalid_argument("Invalid executor assignment record");
        m.control.kind = static_cast<MidiKind>(kind);
        m.mode = static_cast<ExecutorMode>(mode);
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
    for (std::size_t i = 0; i < mappings_.size(); ++i)
        if (mappings_[i].mode != ExecutorMode::Disabled)
            states_[i].address = address_for(mappings_[i], prefix);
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
    if (mode == ExecutorMode::Fader || mode == ExecutorMode::FaderCommand) {
        state.pending = std::min(event.value, 127u);
    } else if (note_mode(mode)) {
        const bool down = event.value != 0;
        if (state.pressed == down)
            return;
        if (mode == ExecutorMode::Key) {
            // Track a press before sending so error recovery can still attempt its release.
            if (down)
                state.pressed = true;
            send({state.address, {std::int32_t(down)}});
        } else if (down)
            send({state.address, {"Go+ Page " + target_number(found->target)}});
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
    const auto position = m.invert ? 127 - raw : raw;
    const auto numerator = m.minimum * 127 + position * (m.maximum - m.minimum);
    // Deduplication compares the actual wire value, including rounded command percentages.
    const auto wire_value =
        m.mode == ExecutorMode::FaderCommand ? (numerator + 63) / 127 : numerator;
    if (state.last == wire_value)
        return;
    if (m.mode == ExecutorMode::FaderCommand)
        send({state.address,
              {"FaderMaster Page " + target_number(m.target) + " At " +
               std::to_string(wire_value)}});
    else
        send({state.address, {static_cast<float>(wire_value) / 127.f}});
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
} // namespace brasscue
