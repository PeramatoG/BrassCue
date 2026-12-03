// BrassCue - GPL-3.0.
#include "ma3_feedback.hpp"
#include <algorithm>
#include <cmath>

namespace brasscue {
namespace {
constexpr std::size_t kMaxRows = 32;
constexpr std::uint64_t kTimeoutMs = 1500;
enum class Kind { Snapshot, Delta, Alive, Stop };
struct Frame {
    Kind kind;
    std::string generation;
    int serial = 0;
    Ma3Page page{};
    int count = 0, index = 0;
    std::optional<ExecutorObservation> observation;
};
bool equal_target(const ExecutorTarget &a, const ExecutorTarget &b) {
    return a.pool == b.pool && a.page == b.page && a.executor == b.executor;
}
bool valid_generation(const std::string &text) {
    return text.size() == 17 && text[10] == '-' &&
           std::all_of(text.begin(), text.begin() + 10,
                       [](char c) { return c >= '0' && c <= '9'; }) &&
           std::all_of(text.begin() + 11, text.end(), [](char c) { return c >= '0' && c <= '9'; });
}
struct Arguments {
    const std::vector<OscArgument> &values;
    size_t cursor = 0;
    bool valid = true;

    template <class T> T read() {
        if (cursor < values.size())
            if (const auto *value = std::get_if<T>(&values[cursor++]))
                return *value;
        valid = false;
        return {};
    }
    unsigned id() {
        const auto value = read<std::int32_t>();
        if (value < 1 || value > 9999)
            valid = false;
        return static_cast<unsigned>(value);
    }
};
std::optional<Frame> decode(const OscMessage &message, std::string_view prefix) {
    const auto root =
        (prefix.empty() ? std::string{} : "/" + std::string(prefix)) + "/brasscue/ma3/feedback/v1/";
    if (message.address.compare(0, root.size(), root) != 0)
        return std::nullopt;
    const auto path = std::string_view(message.address).substr(root.size());
    Frame frame{};
    if (path == "snapshot")
        frame.kind = Kind::Snapshot;
    else if (path == "delta")
        frame.kind = Kind::Delta;
    else if (path == "alive")
        frame.kind = Kind::Alive;
    else if (path == "stop")
        frame.kind = Kind::Stop;
    else
        return std::nullopt;
    Arguments args{message.arguments};
    frame.generation = args.read<std::string>();
    frame.serial = args.read<std::int32_t>();
    frame.page = {args.id(), args.id()};
    if (!valid_generation(frame.generation) || frame.serial <= 0)
        return std::nullopt;
    if (frame.kind == Kind::Snapshot) {
        frame.count = args.read<std::int32_t>();
        frame.index = args.read<std::int32_t>();
        if (frame.count < 0 || frame.count > int(kMaxRows) ||
            (frame.count ? frame.index < 1 || frame.index > frame.count : frame.index != 0))
            return std::nullopt;
    }
    if (frame.kind == Kind::Delta || frame.count) {
        ExecutorObservation row{
            {args.id(), args.id(), args.id()}, AssignmentState::Unavailable, {}, {}, {}};
        const auto status = args.read<std::int32_t>();
        auto token = args.read<std::string>();
        if (token == "-")
            token.clear();
        const auto level = args.read<float>();
        const auto playing = args.read<std::int32_t>();
        row.object = args.read<std::string>();
        if (row.object == "-")
            row.object.clear();
        if (status < 0 || status > 2 || playing < -1 || playing > 1 || row.object.size() > 96 ||
            !std::isfinite(level) || (!token.empty() && token != "FaderMaster") ||
            (token.empty() ? level != -1.f : (level < 0.f || level > 100.f)) ||
            (status != 2 && (!token.empty() || !row.object.empty() || playing != -1)) ||
            (status == 2 && row.object.empty()))
            return std::nullopt;
        row.assignment = static_cast<AssignmentState>(status);
        if (!token.empty())
            row.master = level;
        if (playing != -1)
            row.playback = playing == 1;
        frame.observation = std::move(row);
    }
    return args.valid && args.cursor == args.values.size() ? std::optional{std::move(frame)}
                                                           : std::nullopt;
}
} // namespace

std::uint64_t feedback_clock() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}
void Ma3Feedback::resync() {
    fence_ = std::max({fence_, sequence_, pending_sequence_, announced_});
    pending_sequence_ = 0;
    pending_.clear();
    states_.clear();
    synced_ = false;
    ++epoch_;
}
void Ma3Feedback::reset() {
    resync();
    // Keep the last generation/sequence fence across reconnect and explicit resync.
    last_valid_.reset();
}
bool Ma3Feedback::timed_out(std::uint64_t now) const {
    return stopped_ || !last_valid_ || now < *last_valid_ || now - *last_valid_ > kTimeoutMs;
}
bool Ma3Feedback::fresh(std::uint64_t now) const {
    return synced_ && !timed_out(now);
}
std::optional<Ma3Page> Ma3Feedback::page(std::uint64_t now) const {
    return fresh(now) ? std::optional{page_} : std::nullopt;
}
const ExecutorObservation *Ma3Feedback::find(ExecutorTarget target, std::uint64_t now) const {
    if (!fresh(now))
        return nullptr;
    if (!target.pool)
        target.pool = page_.pool;
    if (!target.page)
        target.page = page_.page;
    const auto entry = std::find_if(states_.begin(), states_.end(), [&](const auto &row) {
        return equal_target(row.target, target);
    });
    return entry == states_.end() ? nullptr : &*entry;
}

bool Ma3Feedback::receive(const OscMessage &message, std::string_view prefix, std::uint64_t now) {
    auto packet = decode(message, prefix);
    if (!packet || packet->generation < generation_)
        return false;
    const auto seq = packet->serial;
    if (packet->generation != generation_) {
        resync();
        generation_ = packet->generation;
        stopped_ = false;
        sequence_ = fence_ = announced_ = 0;
        last_valid_.reset();
    }
    if (stopped_ || seq <= fence_ || seq < sequence_ || seq < announced_)
        return false;
    if (packet->observation)
        packet->observation->observed_at = now;
    if (packet->kind == Kind::Stop && seq > sequence_) {
        resync();
        fence_ = seq;
        stopped_ = true;
        return true;
    }
    if (packet->kind == Kind::Alive) {
        if (synced_ && seq == sequence_ && packet->page == page_) {
            if (timed_out(now)) {
                resync(); // A fresh frame is needed after a communication interruption.
                return false;
            }
            last_valid_ = now;
            return true;
        }
        if (seq > sequence_)
            announced_ = seq;
        if (synced_ && (seq > sequence_ || packet->page != page_)) {
            synced_ = false; // A delta or snapshot is missing.
            ++epoch_;
        }
        return false;
    }
    if (packet->kind == Kind::Delta) {
        if (!fresh(now) || seq <= sequence_ || seq < pending_sequence_)
            return false;
        if (seq - sequence_ != 1 || packet->page != page_) {
            resync();
            fence_ = seq;
            return false;
        }
        const auto found = std::find_if(states_.begin(), states_.end(), [&](const auto &row) {
            return equal_target(row.target, packet->observation->target);
        });
        if (found == states_.end()) {
            resync();
            fence_ = seq;
            return false;
        }
        *found = std::move(*packet->observation);
        sequence_ = seq;
        last_valid_ = now;
        return true;
    }
    if (seq <= sequence_ || seq < pending_sequence_)
        return false;
    if (pending_sequence_ != seq) {
        if (synced_ && packet->page != page_) {
            synced_ = false;
            ++epoch_;
        }
        pending_sequence_ = seq;
        pending_page_ = packet->page;
        pending_.assign(static_cast<std::size_t>(packet->count), std::nullopt);
    }
    if (pending_page_ != packet->page || pending_.size() != static_cast<std::size_t>(packet->count))
        return false;
    if (packet->count) {
        auto &slot = pending_[packet->index - 1];
        if (slot)
            return false;
        for (const auto &item : pending_)
            if (item && equal_target(item->target, packet->observation->target)) {
                resync();
                return false;
            }
        slot = std::move(packet->observation);
    }
    if (std::all_of(pending_.begin(), pending_.end(), [](const auto &row) { return bool(row); })) {
        if (!synced_ || page_ != pending_page_)
            ++epoch_;
        states_.clear();
        for (auto &row : pending_)
            states_.push_back(std::move(*row));
        pending_.clear();
        pending_sequence_ = 0;
        sequence_ = seq;
        page_ = pending_page_;
        synced_ = true;
        last_valid_ = now;
    }
    return true;
}
} // namespace brasscue
