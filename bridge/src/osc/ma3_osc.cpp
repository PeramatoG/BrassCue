// BrassCue - GPL-3.0. Commands are explicitly sent and received messages are observations.
#include "ma3_osc.hpp"
#include <ctime>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace brasscue {
std::string ma3_command_address(std::string_view prefix) {
    if (prefix.empty())
        return "/cmd";
    if (prefix.size() > 128 || prefix.find('/') != prefix.npos)
        throw std::invalid_argument("OSC prefix must be a single address segment or empty");
    const auto address = "/" + std::string(prefix) + "/cmd";
    if (!valid_osc_address(address))
        throw std::invalid_argument("Invalid OSC prefix");
    return address;
}
void validate_ma3_settings(const Ma3OscSettings &settings) {
    validate_osc_endpoint(settings.destination);
    validate_osc_endpoint(settings.local);
    ma3_command_address(settings.prefix);
}
std::string describe_osc_time(OscTime time) {
    const auto seconds = std::chrono::system_clock::to_time_t(time);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &seconds);
#else
    gmtime_r(&seconds, &utc);
#endif
    std::ostringstream out;
    out << std::put_time(&utc, "%Y-%m-%d %H:%M:%S") << "Z";
    return out.str();
}
void Ma3OscSession::start(const Ma3OscSettings &settings, bool send, bool listen) {
    stop();
    last_received_.reset();
    last_sent_.reset();
    invalid_received_ = 0;
    command_address_ = ma3_command_address(settings.prefix);
    if (listen)
        validate_osc_endpoint(settings.local);
    transport_.start(send ? std::optional{settings.destination} : std::nullopt,
                     listen ? std::optional{settings.local} : std::nullopt);
}
void Ma3OscSession::stop() {
    transport_.stop();
}
bool Ma3OscSession::sending() const {
    return transport_.sending();
}
bool Ma3OscSession::listening() const {
    return transport_.listening();
}
void Ma3OscSession::send(const OscMessage &message) {
    transport_.send(message);
    last_sent_ = std::chrono::system_clock::now();
}
OscMessage Ma3OscSession::send_command(std::string command) {
    if (command.empty())
        throw std::invalid_argument("Enter a grandMA3 command");
    OscMessage message{command_address_, {std::move(command)}};
    send(message);
    return message;
}
void Ma3OscSession::poll(
    const std::function<void(const OscMessage &, const OscEndpoint &, OscTime)> &handler,
    std::string_view address) {
    for (unsigned i = 0; i < 32; ++i) {
        const auto datagram = transport_.receive();
        if (!datagram)
            break;
        if (!datagram->message) {
            ++invalid_received_;
            continue;
        }
        last_received_ = std::chrono::system_clock::now();
        if (address.empty() || address == datagram->message->address)
            handler(*datagram->message, datagram->peer, *last_received_);
    }
}
} // namespace brasscue
