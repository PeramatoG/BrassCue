// BrassCue - GPL-3.0. Byte-level OSC and loopback diagnostics tests.
#include "../src/osc/ma3_osc.hpp"
#include "check.hpp"
#include <limits>
#include <stdexcept>
#include <thread>

using namespace brasscue;
using namespace std::chrono_literals;

namespace {
template <class Action> void rejects(Action action) {
    try {
        action();
    } catch (const std::exception &) {
        return;
    }
    CHECK(false);
}
template <class Poll> void until(Poll poll) {
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while (!poll()) {
        CHECK(std::chrono::steady_clock::now() < deadline);
        std::this_thread::sleep_for(2ms);
    }
}
std::string_view view(const std::vector<char> &bytes) {
    return {bytes.data(), bytes.size()};
}
void codec() {
    const OscMessage message{
        "/a", {std::string("abc"), std::int32_t(-2), 1.0f, true, false, std::string()}};
    const auto bytes = encode_osc(message);
    const char expected[] = "/a\0\0,sifTFs\0abc\0\xff\xff\xff\xfe\x3f\x80\0\0\0\0\0\0";
    CHECK(view(bytes) == std::string_view(expected, sizeof(expected) - 1));
    const auto decoded = decode_osc(view(bytes));
    CHECK(decoded && decoded->address == message.address &&
          decoded->arguments == message.arguments);
    for (std::size_t length = 0; length < bytes.size(); ++length)
        CHECK(!decode_osc(view(bytes).substr(0, length)));
    const std::string bundle("#bundle\0\0\0\0\0\0\0\0\1", 16);
    CHECK(!decode_osc(bundle));
    CHECK(!decode_osc(std::string(kMaxOscPacket + 4, '\0')));
    CHECK(!decode_osc(std::string_view("/a\0\0", 4)));
    for (std::size_t index : {3, 5, 11, 27}) {
        auto malformed = bytes;
        malformed[index] = 'b';
        CHECK(!decode_osc(view(malformed)));
    }
    auto trailing = bytes;
    trailing.resize(trailing.size() + 4);
    CHECK(!decode_osc(view(trailing)));
    CHECK(decode_osc(view(encode_osc({"/zero", {}})))->arguments.empty());
    for (const auto *address : {"missing", "/", "/foo//bar", "/foo/", "/f oo", "/f*"})
        rejects([&] { encode_osc({address, {}}); });
    rejects([] { encode_osc({"/x", {std::string("a\0b", 3)}}); });
    rejects([] { encode_osc({"/x", {std::string(kMaxOscPacket, 'a')}}); });
    rejects([] { encode_osc({"/x", std::vector<OscArgument>(kMaxOscArguments + 1, true)}); });
    const auto max_packet = encode_osc({"/x", {std::string(kMaxOscPacket - 9, 'a')}});
    CHECK(max_packet.size() == kMaxOscPacket && decode_osc(view(max_packet)));
    CHECK(parse_osc_argument("s:") == OscArgument{std::string()});
    CHECK(parse_osc_argument("i:-2147483648") ==
          OscArgument{std::numeric_limits<std::int32_t>::min()});
    CHECK(parse_osc_argument("f:-0.125") == OscArgument{-0.125f});
    CHECK(parse_osc_argument("T") == OscArgument{true});
    CHECK(parse_osc_argument("F") == OscArgument{false});
    rejects([] { parse_osc_argument("i:12junk"); });
    rejects([] { parse_osc_argument("i:2147483648"); });
    rejects([] { parse_osc_argument("f:"); });
    rejects([] { parse_osc_port("0"); });
    rejects([] { parse_osc_port("65536"); });
    CHECK(parse_osc_port("65535") == 65535);
}
void loopback() {
    OscTransport first, second;
    const OscEndpoint ephemeral{"127.0.0.1", 0};
    first.start(std::nullopt, ephemeral);
    second.start(std::nullopt, ephemeral);
    const auto first_address = *first.local_endpoint();
    const auto second_address = *second.local_endpoint();
    CHECK(first_address.port != second_address.port);

    Ma3OscSettings settings{first_address, second_address, "gma3"};
    Ma3OscSession adapter;
    CHECK(!adapter.sending() && !adapter.listening());
    rejects([&] { adapter.send_command("Echo \"disabled\""); });
    rejects([&] { adapter.start(settings); }); // second already holds the listen port
    CHECK(!adapter.sending() && !adapter.listening());
    second.stop();
    adapter.start(settings);
    CHECK(adapter.sending() && adapter.listening() && !adapter.last_sent());
    CHECK(!first.receive()); // Connecting/enabling must not emit anything.
    const std::string echo = "Echo \"BrassCue test\"";
    adapter.send_command(echo);
    std::optional<OscDatagram> received;
    until([&] { return bool(received = first.receive()); });
    CHECK(received->peer.ip == "127.0.0.1" && received->peer.port != second_address.port);
    CHECK(received->message && received->message->address == "/gma3/cmd");
    CHECK(received->message->arguments == std::vector<OscArgument>{echo});
    CHECK(adapter.last_sent() && !adapter.last_received());

    OscTransport transmitter;
    transmitter.start(second_address, std::nullopt);
    transmitter.send({"/other", {std::int32_t(4)}});
    transmitter.send({"/gma3/diagnostic", {true}});
    unsigned deliveries = 0;
    until([&] {
        adapter.poll(
            [&](const OscMessage &message, const OscEndpoint &peer, OscTime time) {
                CHECK(message.address == "/gma3/diagnostic");
                CHECK(message.arguments == std::vector<OscArgument>{true});
                CHECK(peer.ip == "127.0.0.1" && peer.port != 0 && adapter.last_received() == time);
                ++deliveries;
            },
            "/gma3/diagnostic");
        return deliveries != 0;
    });
    CHECK(deliveries == 1 && !first.receive()); // Feedback is never sent back.
    settings.prefix = "another";
    adapter.start(settings);
    CHECK(!adapter.last_received() && !adapter.last_sent());
    adapter.send_command(echo);
    until([&] { return bool(received = first.receive()); });
    CHECK(received->message && received->message->address == "/another/cmd");
    CHECK(ma3_command_address("") == "/cmd");
    rejects([] { ma3_command_address("not/a/segment"); });

    adapter.stop();
    CHECK(!adapter.listening() && !adapter.sending());
    second.start(std::nullopt, second_address);
    second.stop();
    adapter.start(settings);
    settings.destination.ip.clear();
    rejects([&] { adapter.start(settings); });
    CHECK(!adapter.listening() && !adapter.sending());
    settings.destination.ip = "224.1.1.1";
    rejects([&] { adapter.start(settings); });
    settings.destination = second_address;
    settings.local = first_address;
    first.stop();
    {
        Ma3OscSession active;
        active.start(settings);
        CHECK(active.listening());
    }
    first.start(std::nullopt, first_address);
    CHECK(first.listening()); // Destruction released the endpoint.
}
} // namespace

int main() {
    codec();
    loopback();
}
