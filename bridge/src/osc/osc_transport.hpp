// BrassCue - GPL-3.0. Independent nonblocking UDP endpoints for OSC.
#pragma once
#include "osc_message.hpp"
#include <memory>

namespace brasscue {
struct OscEndpoint {
    std::string ip;
    std::uint16_t port = 0;
};
std::uint16_t parse_osc_port(std::string_view text);
void validate_osc_endpoint(const OscEndpoint &endpoint);
std::string describe_endpoint(const OscEndpoint &endpoint);

struct OscDatagram {
    OscEndpoint peer;
    std::optional<OscMessage> message;
};
class OscTransport {
  public:
    OscTransport();
    ~OscTransport();
    // An explicitly supplied local port of zero requests an OS-assigned test endpoint.
    void start(std::optional<OscEndpoint> destination, std::optional<OscEndpoint> local);
    void stop();
    bool sending() const;
    bool listening() const;
    std::optional<OscEndpoint> local_endpoint() const;
    void send(const OscMessage &message);
    std::optional<OscDatagram> receive();

  private:
    struct Sockets;
    std::unique_ptr<Sockets> sockets_;
};
} // namespace brasscue
