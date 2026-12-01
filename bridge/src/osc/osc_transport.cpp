// BrassCue - GPL-3.0.
#include "osc_transport.hpp"
#include "../network_config.hpp"
#include <array>
#include <charconv>
#ifdef _WIN32
#include <winsock2.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace brasscue {
namespace {
#ifdef _WIN32
using Handle = SOCKET;
using AddressLength = int;
constexpr auto kInvalidSocket = INVALID_SOCKET;
constexpr int kOversized = WSAEMSGSIZE;
int socket_error() {
    return WSAGetLastError();
}
bool no_datagram(int error) {
    return error == WSAEWOULDBLOCK;
}
#else
using Handle = int;
using AddressLength = socklen_t;
constexpr auto kInvalidSocket = -1;
constexpr int kOversized = EMSGSIZE;
int socket_error() {
    return errno;
}
bool no_datagram(int error) {
    return error == EAGAIN || error == EWOULDBLOCK || error == EINTR;
}
#endif
std::runtime_error io_error(const std::string &operation, int code) {
    return std::runtime_error(operation + " (socket error " + std::to_string(code) + ")");
}

class SocketRuntime {
  public:
    SocketRuntime() {
#ifdef _WIN32
        WSADATA data{};
        if (const int error = WSAStartup(MAKEWORD(2, 2), &data))
            throw io_error("Unable to initialize OSC networking", error);
#endif
    }
    ~SocketRuntime() {
#ifdef _WIN32
        WSACleanup();
#endif
    }
};

class DatagramSocket {
  public:
    DatagramSocket() = default;
    DatagramSocket(const DatagramSocket &) = delete;
    DatagramSocket &operator=(const DatagramSocket &) = delete;
    ~DatagramSocket() {
        if (handle == kInvalidSocket)
            return;
#ifdef _WIN32
        closesocket(handle);
#else
        close(handle);
#endif
    }
    void open() {
        handle = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (handle == kInvalidSocket)
            throw io_error("Unable to create OSC UDP socket", socket_error());
#ifdef _WIN32
        unsigned long nonblocking = 1;
        if (ioctlsocket(handle, FIONBIO, &nonblocking) != 0)
#else
        const int flags = fcntl(handle, F_GETFL);
        if (flags < 0 || fcntl(handle, F_SETFL, flags | O_NONBLOCK) < 0)
#endif
            throw io_error("Unable to configure nonblocking OSC socket", socket_error());
    }
    void bind(const sockaddr_in &address, const OscEndpoint &endpoint) {
#ifdef _WIN32
        const int exclusive = 1;
        if (setsockopt(handle, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                       reinterpret_cast<const char *>(&exclusive), sizeof(exclusive)) != 0)
            throw io_error("Unable to configure exclusive OSC listening", socket_error());
#endif
        if (::bind(handle, reinterpret_cast<const sockaddr *>(&address), sizeof(address)) != 0) {
            const int error = socket_error();
            throw io_error("Unable to listen on OSC endpoint " + describe_endpoint(endpoint) +
                               ". Check the local IP and whether the port is in use",
                           error);
        }
    }
    Handle handle = kInvalidSocket;
};

sockaddr_in socket_address(const OscEndpoint &endpoint) {
    validate_target(endpoint.ip, false);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(endpoint.port);
    address.sin_addr.s_addr = htonl(ipv4_number(endpoint.ip));
    return address;
}
OscEndpoint endpoint_from(const sockaddr_in &address) {
    return {ipv4_text(ntohl(address.sin_addr.s_addr)), ntohs(address.sin_port)};
}
} // namespace

std::string describe_endpoint(const OscEndpoint &endpoint) {
    return endpoint.ip + ":" + std::to_string(endpoint.port);
}
std::uint16_t parse_osc_port(std::string_view text) {
    unsigned result = 0;
    if (!text.empty()) {
        const auto end = text.data() + text.size();
        const auto parsed = std::from_chars(text.data(), end, result);
        if (parsed.ec == std::errc{} && parsed.ptr == end && result && result <= 65535)
            return static_cast<std::uint16_t>(result);
    }
    throw std::invalid_argument("OSC port must be in 1..65535");
}
void validate_osc_endpoint(const OscEndpoint &endpoint) {
    validate_target(endpoint.ip, false);
    if (!endpoint.port)
        throw std::invalid_argument("OSC port must be in 1..65535");
}

struct OscTransport::Sockets {
    SocketRuntime runtime;
    DatagramSocket tx, rx;
    sockaddr_in destination{};
};

OscTransport::OscTransport() = default;
OscTransport::~OscTransport() = default;

void OscTransport::start(std::optional<OscEndpoint> destination, std::optional<OscEndpoint> local) {
    stop();
    if (!destination && !local)
        throw std::invalid_argument("Select at least one OSC endpoint");
    auto next = std::make_unique<Sockets>();
    if (destination) {
        validate_osc_endpoint(*destination);
        next->destination = socket_address(*destination);
        next->tx.open();
    }
    if (local) {
        next->rx.open();
        next->rx.bind(socket_address(*local), *local);
    }
    sockets_ = std::move(next);
}
void OscTransport::stop() {
    sockets_.reset();
}
bool OscTransport::sending() const {
    return sockets_ && sockets_->tx.handle != kInvalidSocket;
}
bool OscTransport::listening() const {
    return sockets_ && sockets_->rx.handle != kInvalidSocket;
}
std::optional<OscEndpoint> OscTransport::local_endpoint() const {
    if (!listening())
        return std::nullopt;
    sockaddr_in address{};
    AddressLength length = sizeof(address);
    if (getsockname(sockets_->rx.handle, reinterpret_cast<sockaddr *>(&address), &length) != 0)
        throw io_error("Unable to inspect OSC listen endpoint", socket_error());
    return endpoint_from(address);
}
void OscTransport::send(const OscMessage &message) {
    if (!sending())
        throw std::logic_error("OSC sending is disabled");
    const auto packet = encode_osc(message);
    const auto size = static_cast<int>(packet.size());
    const auto sent = sendto(sockets_->tx.handle, packet.data(), size, 0,
                             reinterpret_cast<const sockaddr *>(&sockets_->destination),
                             sizeof(sockets_->destination));
    if (sent != size)
        throw io_error("Unable to send OSC datagram", socket_error());
}
std::optional<OscDatagram> OscTransport::receive() {
    if (!listening())
        return std::nullopt;
    // The extra byte detects truncation on systems that return the copied length.
    std::array<char, kMaxOscPacket + 1> buffer;
    sockaddr_in sender{};
    AddressLength length = sizeof(sender);
    const auto size = recvfrom(sockets_->rx.handle, buffer.data(), static_cast<int>(buffer.size()),
                               0, reinterpret_cast<sockaddr *>(&sender), &length);
    if (size < 0) {
        const int error = socket_error();
        if (no_datagram(error))
            return std::nullopt;
        if (error == kOversized)
            return OscDatagram{{}, std::nullopt};
        throw io_error("Unable to receive OSC datagram", error);
    }
    return OscDatagram{endpoint_from(sender),
                       decode_osc({buffer.data(), static_cast<std::size_t>(size)})};
}
} // namespace brasscue
