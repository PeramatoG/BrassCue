// BrassCue - GPL-3.0. Versioned, ordered MA3 observations.
#pragma once
#include "executor_mapping.hpp"
#include <cstdint>

namespace brasscue {
enum class AssignmentState { Unavailable, Empty, Assigned };
struct ExecutorObservation {
    ExecutorTarget target;
    AssignmentState assignment;
    std::optional<float> master;
    std::optional<bool> playback;
    std::string object;
    std::uint64_t observed_at = 0;
};
struct Ma3Page {
    unsigned pool, page;
    bool operator==(const Ma3Page &other) const {
        return pool == other.pool && page == other.page;
    }
    bool operator!=(const Ma3Page &other) const {
        return !(*this == other);
    }
};
class Ma3Feedback {
  public:
    // The sender IP is checked by Ma3Runtime. Invalid packets leave state untouched.
    bool receive(const OscMessage &message, std::string_view prefix, std::uint64_t now);
    void resync();
    void reset();
    bool fresh(std::uint64_t now) const;
    bool timed_out(std::uint64_t now) const;
    std::optional<Ma3Page> page(std::uint64_t now) const;
    const ExecutorObservation *find(ExecutorTarget target, std::uint64_t now) const;
    std::optional<std::uint64_t> last_valid() const {
        return last_valid_;
    }
    const std::string &generation() const {
        return generation_;
    }
    std::uint64_t epoch() const {
        return epoch_;
    }

  private:
    std::string generation_;
    int sequence_ = 0, fence_ = 0, announced_ = 0;
    Ma3Page page_{};
    std::optional<std::uint64_t> last_valid_;
    int pending_sequence_ = 0;
    Ma3Page pending_page_{};
    std::vector<std::optional<ExecutorObservation>> pending_;
    std::vector<ExecutorObservation> states_;
    std::uint64_t epoch_ = 0; // A page/session/manual resync invalidates motor deduplication.
    bool synced_ = false, stopped_ = false;
};
std::uint64_t feedback_clock();
} // namespace brasscue
