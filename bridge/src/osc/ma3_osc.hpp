// BrassCue - GPL-3.0. MA3 command addresses and diagnostic receive dispatch.
#pragma once
#include "osc_transport.hpp"
#include <chrono>
#include <functional>

namespace brasscue {
struct Ma3OscSettings {
    OscEndpoint destination{"127.0.0.1", 8000};
    OscEndpoint local{"127.0.0.1", 8001};
    std::string prefix = "gma3";
};
std::string ma3_command_address(std::string_view prefix);
void validate_ma3_settings(const Ma3OscSettings &settings);
using OscTime = std::chrono::system_clock::time_point;
std::string describe_osc_time(OscTime time);

class Ma3OscSession {
  public:
    void start(const Ma3OscSettings &settings, bool send = true, bool listen = true);
    void stop();
    bool sending() const;
    bool listening() const;
    void send(const OscMessage &message);
    OscMessage send_command(std::string command);
    // Drain at most 32 datagrams, including malformed packets, per call.
    void poll(const std::function<void(const OscMessage &, const OscEndpoint &, OscTime)> &handler,
              std::string_view address = {});
    std::optional<OscTime> last_received() const {
        return last_received_;
    }
    std::optional<OscTime> last_sent() const {
        return last_sent_;
    }
    std::size_t invalid_received() const {
        return invalid_received_;
    }

  private:
    OscTransport transport_;
    std::string command_address_;
    std::optional<OscTime> last_received_, last_sent_;
    std::size_t invalid_received_ = 0;
};
} // namespace brasscue
