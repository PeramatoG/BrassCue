// BrassCue - GPL-3.0. Simulated MIDI driving an independent loopback OSC peer.
#include "../src/midi/ma3_runtime.hpp"
#include "check.hpp"
#include <cmath>
#include <limits>
#include <stdexcept>
#include <thread>

using namespace brasscue;
namespace {
constexpr MidiControl fader{MidiKind::Cc, 1, 40};
constexpr MidiControl encoder{MidiKind::Cc, 1, 16};
constexpr MidiControl button{MidiKind::Note, 1, 32};
constexpr MidiControl go{MidiKind::Note, 1, 39};
using Mode = ExecutorMode;

template <class Action> void rejects(Action action) {
    try {
        action();
    } catch (const std::exception &) {
        return;
    }
    CHECK(false);
}
MidiEvent event(MidiControl control, unsigned value) {
    return {control, value, OscTime{}};
}
void decoder() {
    const unsigned char cc[]{0xbf, 40, 127};
    const auto decoded = decode_midi(cc, sizeof(cc), OscTime{});
    CHECK(decoded && decoded->control == MidiControl{MidiKind::Cc, 16, 40} &&
          decoded->value == 127);
    const unsigned char down[]{0x90, 32, 127}, zero[]{0x90, 32, 0}, up[]{0x80, 32, 64};
    CHECK(decode_midi(down, 3, OscTime{})->value == 127);
    CHECK(decode_midi(zero, 3, OscTime{})->value == 0);
    CHECK(decode_midi(up, 3, OscTime{})->value == 0);
    const unsigned char invalid[]{0x90, 128, 0}, other[]{0xe0, 40, 0};
    CHECK(!decode_midi(down, 2, OscTime{}) && !decode_midi(down, 4, OscTime{}));
    CHECK(!decode_midi(invalid, 3, OscTime{}) && !decode_midi(other, 3, OscTime{}));
    CHECK(!decode_midi(nullptr, 3, OscTime{}));
    for (unsigned i = 1; i <= 7; ++i) {
        CHECK(platform_relative(i) == int(i));
        CHECK(platform_relative(64 + i) == -int(i));
    }
    for (unsigned value : {0, 8, 63, 64, 72, 127, 500})
        CHECK(!platform_relative(value));
}

const std::vector<ExecutorMapping> mappings{
    {fader, Mode::Fader, {2, 1, 201}},
    {encoder, Mode::Directional, {0, 7, 203}},
    {button, Mode::Key, {1, 6, 105}},
    {go, Mode::Go, {0, 2, 106}},
    {{MidiKind::Cc, 3, 17}, Mode::Percent, {0, 1, 205}, true, 0, 100, 4},
    {{MidiKind::Cc, 1, 41}, Mode::FaderCommand, {0, 3, 206}, true, 10, 90},
    {{MidiKind::Cc, 1, 42}, Mode::Disabled, {0, 1, 208}},
};

void mapping() {
    const auto encoded = serialize_executor_preferences({"Platform \"M+\"", mappings});
    const auto loaded = parse_executor_preferences(encoded);
    CHECK(loaded.input == "Platform \"M+\"");
    CHECK(serialize_executor_preferences(loaded) == encoded);
    CHECK(parse_executor_preferences("1 \"\"").mappings.empty());
    rejects([&] { serialize_executor_preferences({std::string("x\0y", 3), mappings}); });
    rejects([] { parse_executor_preferences("1 \"\" 0 1 32"); });
    rejects([] { parse_executor_preferences("0 \"Platform\""); });
    auto invalid = mappings;
    invalid[1].target.page = 10000;
    rejects([&] { validate_mappings(invalid); });
    invalid = mappings;
    invalid[1].target.executor = 10000;
    rejects([&] { validate_mappings(invalid); });
    invalid = mappings;
    invalid[2].target.pool = 0;
    rejects([&] { validate_mappings(invalid); });
    invalid = mappings;
    invalid[0].control = invalid[1].control;
    rejects([&] { validate_mappings(invalid); });

    ExecutorRouter router;
    std::vector<OscMessage> sent;
    const auto send = [&](const OscMessage &message) { sent.push_back(message); };
    rejects([&] { router.arm("gma3"); });
    router.configure(mappings);
    router.input(event(button, 127), send);
    CHECK(sent.empty());
    router.arm("gma3");
    CHECK(sent.empty());
    router.input(event({MidiKind::Cc, 1, 42}, 127), send);
    router.input(event({MidiKind::Cc, 2, 40}, 127), send);
    for (unsigned i = 1; i <= 127; ++i)
        router.input(event(fader, i), send);
    CHECK(sent.empty());
    router.flush(send);
    CHECK(sent.size() == 1 && sent.back().address == "/gma3/DataPool2/Page1/Fader201");
    CHECK(sent.back().arguments == std::vector<OscArgument>{100.f});
    router.input(event(fader, 175), send);
    router.flush(send);
    CHECK(sent.size() == 1);
    router.input(event(fader, 0), send);
    router.flush(send);
    CHECK(sent.back().arguments == std::vector<OscArgument>{0.f});
    router.input(event(fader, 64), send);
    router.flush(send);
    CHECK(std::abs(std::get<float>(sent.back().arguments.front()) - 6400.f / 127.f) < 0.001f);
    router.input(event({MidiKind::Cc, 1, 41}, 127), send);
    router.flush(send);
    CHECK(sent.back().address == "/gma3/cmd");
    CHECK(sent.back().arguments ==
          std::vector<OscArgument>{std::string("FaderMaster Page 3.206 At 10")});

    sent.clear();
    router.input(event(encoder, 7), send);
    router.input(event(encoder, 7), send);
    router.input(event(encoder, 67), send);
    router.input(event({MidiKind::Cc, 3, 17}, 67), send);
    router.input(event(encoder, 64), send);
    router.flush(send);
    CHECK(sent.size() == 16);
    for (unsigned i = 0; i < 16; ++i) {
        CHECK(sent[i].address == "/gma3/Page7/Encoder203");
        CHECK(sent[i].arguments == std::vector<OscArgument>{std::int32_t(i < 14 ? 1 : -1)});
    }
    router.flush(send);
    CHECK(sent.size() == 18);
    CHECK(sent[16].arguments == std::vector<OscArgument>{std::int32_t(-1)});
    CHECK(sent[17].arguments == std::vector<OscArgument>{12.f});

    sent.clear();
    router.input(event(go, 127), send);
    router.input(event(go, 127), send);
    router.input(event(go, 0), send);
    CHECK(sent.size() == 1 && sent.back().address == "/gma3/cmd");
    CHECK(sent.back().arguments == std::vector<OscArgument>{std::string("Go+ Page 2.106")});
    router.input(event(button, 127), send);
    router.input(event(button, 0), send);
    CHECK(sent[1].arguments == std::vector<OscArgument>{std::int32_t(1)});
    CHECK(sent[2].arguments == std::vector<OscArgument>{std::int32_t(0)});
    router.input(event(button, 127), send);
    router.input(event(fader, 100), send);
    CHECK(router.disarm(send));
    CHECK(sent.back().address == "/gma3/DataPool1/Page6/Key105");
    CHECK(sent.back().arguments == std::vector<OscArgument>{std::int32_t(0)});
    CHECK(sent.size() == 5);
    router.arm("");
    router.flush(send);
    CHECK(sent.size() == 5);
    router.input(event(button, 0), send);
    CHECK(sent.size() == 5);
    router.input(event(button, 127), send);
    CHECK(!router.disarm([](const OscMessage &) { throw std::runtime_error("send failed"); }));
    CHECK(!router.active());
}

OscMessage receive(OscTransport &peer) {
    for (unsigned tries = 0; tries < 200; ++tries) {
        if (const auto packet = peer.receive()) {
            CHECK(packet->message);
            return *packet->message;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    CHECK(false);
    return {};
}
void loopback() {
    OscTransport peer, listener;
    const OscEndpoint loopback{"127.0.0.1", 0};
    peer.start(std::nullopt, loopback);
    listener.start(std::nullopt, loopback);
    const Ma3OscSettings settings{*peer.local_endpoint(), *listener.local_endpoint(), "gma3"};
    listener.stop();
    {
        Ma3Runtime runtime;
        CHECK(!runtime.osc().listening());
        runtime.configure(mappings);
        rejects([&] { runtime.arm(); });
        runtime.start(settings);
        runtime.input(event(fader, 127));
        runtime.tick();
        CHECK(!peer.receive());
        runtime.arm();
        runtime.input(event(fader, 64));
        runtime.input(event(fader, 127));
        runtime.tick();
        CHECK(receive(peer).arguments == std::vector<OscArgument>{100.f});
        runtime.begin_learn();
        runtime.input(event(button, 0));
        CHECK(runtime.learning());
        runtime.input(event(button, 127));
        CHECK(!runtime.learning() && runtime.take_learned() == button);
        runtime.input(event(fader, 0));
        runtime.tick();
        CHECK(!runtime.router().active() && !peer.receive());
        runtime.arm();
        runtime.input(event(button, 127));
        CHECK(receive(peer).address == "/gma3/DataPool1/Page6/Key105");
        runtime.stop();
        CHECK(receive(peer).arguments == std::vector<OscArgument>{std::int32_t(0)});
        CHECK(!runtime.osc().listening() && !runtime.router().active());
        runtime.start(settings);
        runtime.arm();
        runtime.input(event(button, 127));
        CHECK(receive(peer).arguments == std::vector<OscArgument>{std::int32_t(1)});
        for (unsigned i = 0; i < 129; ++i)
            runtime.input(event(encoder, 7));
        CHECK(!runtime.router().active());
        CHECK(receive(peer).arguments == std::vector<OscArgument>{std::int32_t(0)});
        runtime.tick();
        CHECK(!peer.receive());
        runtime.start(settings);
        runtime.arm();
        runtime.input(event(button, 127));
        CHECK(receive(peer).arguments == std::vector<OscArgument>{std::int32_t(1)});
    }
    CHECK(receive(peer).arguments == std::vector<OscArgument>{std::int32_t(0)});
    listener.start(std::nullopt, settings.local);
}
} // namespace

int main() {
    decoder();
    mapping();
    loopback();
}
