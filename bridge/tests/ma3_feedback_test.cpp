// BrassCue - GPL-3.0. No hardware: decoded OSC frames and captured MIDI bytes.
#include "../src/midi/ma3_runtime.hpp"
#include "../src/midi/midi_channel_only.hpp"
#include "../src/midi/motor_feedback.hpp"
#include "check.hpp"
#include <limits>
#include <stdexcept>
#include <thread>

using namespace brasscue;
namespace {
constexpr MidiControl fader{MidiKind::Cc, 1, 40};
constexpr MidiControl key{MidiKind::Note, 1, 32};
const std::string first = "1760000000-000001", next = "1760000000-000002";
using Packet = std::array<unsigned char, 3>;
OscMessage frame(std::string path, int serial, int page = 1, const std::string &gen = first) {
    return {"/gma3/brasscue/ma3/feedback/v1/" + path,
            {gen, std::int32_t(serial), std::int32_t(1), std::int32_t(page)}};
}
OscMessage row(std::string kind, int serial, int page, int executor, float value, int playback = -1,
               int status = 2, int count = 1, int index = 1, int target_page = 0,
               const std::string &gen = first, const std::string &object = "s42") {
    auto packet = frame(kind, serial, page, gen);
    if (kind == "snapshot") {
        packet.arguments.emplace_back(std::int32_t(count));
        packet.arguments.emplace_back(std::int32_t(index));
        if (!count)
            return packet;
    }
    const std::vector<OscArgument> record{std::int32_t(1),
                                          std::int32_t(target_page ? target_page : page),
                                          std::int32_t(executor),
                                          std::int32_t(status),
                                          std::string(value < 0.f ? "-" : "FaderMaster"),
                                          value,
                                          std::int32_t(playback),
                                          status == 2 ? object : std::string("-")};
    packet.arguments.insert(packet.arguments.end(), record.begin(), record.end());
    return packet;
}
template <class Action> void rejects(Action action) {
    try {
        action();
    } catch (const std::exception &) {
        return;
    }
    CHECK(false);
}
bool wire(Ma3Feedback &feedback, const OscMessage &packet, std::uint64_t clock) {
    const auto bytes = encode_osc(packet);
    const auto parsed = decode_osc({bytes.data(), bytes.size()});
    CHECK(parsed);
    return feedback.receive(*parsed, "gma3", clock);
}
const std::vector<ExecutorMapping> mappings{
    {fader, ExecutorMode::Fader, {1, 0, 201}, false, 0, 100, 2, FeedbackOutput{1, 40}},
    {key,
     ExecutorMode::Key,
     {1, 1, 201},
     false,
     0,
     100,
     2,
     FeedbackOutput{1, 32, 0, 100, MidiKind::Note}},
};

void protocol() {
    Ma3Feedback feedback;
    CHECK(wire(feedback, row("snapshot", 1, 1, 202, -1, -1, 1, 2, 2), 100));
    CHECK(!feedback.fresh(100));
    CHECK(!wire(feedback, row("snapshot", 1, 1, 202, -1, -1, 1, 2, 2), 101));
    CHECK(wire(feedback, row("snapshot", 1, 1, 201, 50, 0, 2, 2, 1), 102));
    CHECK(feedback.fresh(103) && feedback.find({1, 0, 201}, 103)->master == 50.f);
    CHECK(feedback.find({1, 1, 202}, 103)->assignment == AssignmentState::Empty);
    CHECK(!feedback.find({1, 0, 202}, 103)->master);
    auto invalid = row("delta", 2, 1, 201, 100);
    invalid.address.replace(invalid.address.find("/v1/"), 4, "/v2/");
    CHECK(!wire(feedback, invalid, 109));
    invalid = row("delta", 2, 1, 201, 100);
    invalid.arguments.back() = std::int32_t(25);
    CHECK(!wire(feedback, invalid, 110));
    CHECK(!wire(feedback, row("delta", 2, 1, 201, std::numeric_limits<float>::quiet_NaN()), 112));
    CHECK(!wire(feedback, row("delta", 2, 1, 201, 101), 113));
    CHECK(!wire(feedback, row("delta", 2, 1, 201, 80, 0, 0), 114));
    CHECK(wire(feedback, row("delta", 2, 1, 201, 100, 1), 116));
    CHECK(feedback.find({1, 0, 201}, 116)->playback == true);
    CHECK(!wire(feedback, row("delta", 1, 1, 201, 0), 117));
    CHECK(!wire(feedback, frame("alive", 4, 2), 118)); // missing update or new page
    CHECK(!feedback.fresh(118));
    CHECK(!wire(feedback, row("snapshot", 3, 1, 201, 10), 119));
    CHECK(wire(feedback, row("snapshot", 4, 2, 201, 0), 120));
    CHECK(feedback.page(120)->page == 2 && !feedback.find({1, 1, 201}, 120));
    CHECK(feedback.find({0, 0, 201}, 120)->master == 0.f);
    CHECK(wire(feedback, frame("alive", 4, 2), 500));
    feedback.resync();
    CHECK(!wire(feedback, row("snapshot", 4, 2, 201, 50), 501));
    CHECK(wire(feedback, row("snapshot", 5, 2, 201, -1, -1, 0), 502));
    CHECK(feedback.find({0, 0, 201}, 502)->assignment == AssignmentState::Unavailable);
    CHECK(!feedback.find({0, 0, 201}, 502)->master);
    CHECK(wire(feedback, frame("stop", 6, 2), 503));
    CHECK(!feedback.fresh(503) && feedback.timed_out(503));
    CHECK(!wire(feedback, row("snapshot", 7, 2, 201, 80), 504));
    CHECK(wire(feedback, row("snapshot", 1, 1, 201, 80, -1, 2, 1, 1, 0, next), 510));
    CHECK(!wire(feedback, row("snapshot", 8, 2, 201, 80), 511));
    CHECK(feedback.fresh(510) && !feedback.fresh(2011));
}

void motor() {
    Ma3Feedback feedback;
    MotorFeedback runtime;
    runtime.configure(mappings);
    std::vector<Packet> sent;
    const auto sink = [&](const Packet &bytes) { sent.push_back(bytes); };
    rejects([&] { runtime.arm(true, false, feedback, 100); });
    CHECK(wire(feedback, row("snapshot", 1, 1, 201, 0, 0), 100));
    runtime.tick(feedback, 100, sink);
    CHECK(sent.empty());
    runtime.arm(true, true, feedback, 100);
    runtime.tick(feedback, 100, sink);
    CHECK(sent == std::vector<Packet>{{0xb0, 40, 0}, {0x80, 32, 0}});
    CHECK(runtime.input({fader, 1, {}}, 105));
    runtime.tick(feedback, 120, sink);
    CHECK(sent.size() == 2);
    CHECK(wire(feedback, row("delta", 2, 1, 201, 50, 1), 460));
    runtime.tick(feedback, 460, sink);
    CHECK(sent[2] == Packet{0xb0, 40, 64} && sent[3] == Packet{0x90, 32, 100});
    CHECK(runtime.input({key, 100, {}}, 465));
    CHECK(!runtime.input({key, 0, {}}, 466));
    CHECK(runtime.input({fader, 20, {}}, 480)); // monotonic echo
    CHECK(runtime.input({fader, 39, {}}, 500));
    CHECK(!runtime.input({fader, 25, {}}, 520)); // moving away is physical
    CHECK(!runtime.input({fader, 12, {}}, 540));
    CHECK(wire(feedback, row("delta", 3, 1, 201, 70, 1), 560));
    CHECK(wire(feedback, row("delta", 4, 1, 201, 100, 1), 700));
    runtime.tick(feedback, 1000, sink);
    CHECK(sent.size() == 4); // no movement during operator hold
    runtime.tick(feedback, 1100, sink);
    CHECK(sent.back() == Packet{0xb0, 40, 127});
    const auto count = sent.size();
    CHECK(wire(feedback, row("snapshot", 5, 2, 201, 50, -1, 2, 2, 1), 1200));
    runtime.tick(feedback, 1200, sink);
    CHECK(sent.size() == count);
    CHECK(wire(feedback, row("snapshot", 5, 2, 201, -1, -1, 1, 2, 2, 1), 1201));
    runtime.tick(feedback, 1500, sink);
    CHECK(sent[count] == Packet{0xb0, 40, 64} && sent.back() == Packet{0x80, 32, 0});
    runtime.disarm();
    CHECK(runtime.input({fader, 65, {}}, 1505)); // in-flight echo after disarm
    const auto disabled_count = sent.size();
    runtime.tick(feedback, 1650, sink);
    CHECK(sent.size() == disabled_count);
    runtime.arm(true, false, feedback, 1650);
    CHECK(wire(feedback, row("delta", 6, 2, 201, 0), 1870));
    runtime.tick(feedback, 1870,
                 [](const Packet &) { throw std::runtime_error("MIDI unavailable"); });
    CHECK(!runtime.active() && runtime.error() == "MIDI unavailable");
    runtime.arm(true, false, feedback, 1880);
    CHECK(wire(feedback, frame("stop", 7, 2), 1900));
    runtime.tick(feedback, 1900, sink);
    CHECK(!runtime.active());
    CHECK(wire(feedback, row("snapshot", 1, 2, 201, 60, -1, 2, 1, 1, 0, next), 1950));
    runtime.arm(true, false, feedback, 1950);
    runtime.tick(feedback, 3451, sink);
    CHECK(!runtime.active());
}

void mixed_resolution() {
    const MidiControl bend{MidiKind::PitchBend, 9, 0};
    MotorFeedback runtime;
    Ma3Feedback feedback;
    auto map = mappings.front();
    map.feedback = FeedbackOutput{9, 0, 0, 127, MidiKind::PitchBend};
    runtime.configure({map});
    std::vector<Packet> sent;
    const auto sink = [&](const Packet &bytes) { sent.push_back(bytes); };
    CHECK(!runtime.input({fader, 5, {}}, 100));
    CHECK(wire(feedback, row("snapshot", 1, 1, 201, 50), 700));
    runtime.arm(true, false, feedback, 700);
    runtime.tick(feedback, 700, sink);
    CHECK(sent == std::vector<Packet>{{0xe8, 0, 64}});
    CHECK(runtime.input({bend, 8192, {}}, 715));
    CHECK(runtime.observation(fader)->value == 5);
    CHECK(runtime.input({fader, 40, {}}, 720));
    CHECK(runtime.input({fader, 65, {}}, 740));
    CHECK(!runtime.input({fader, 30, {}}, 760));
    CHECK(runtime.observation(fader)->value == 30);
    runtime.disarm();

    map.control = bend;
    map.feedback = FeedbackOutput{1, 40};
    runtime.configure({map});
    CHECK(!runtime.input({bend, 16000, {}}, 1100));
    const auto packet = runtime.send_diagnostic(bend, 64, 1700, sink);
    CHECK(packet == Packet{0xb0, 40, 64});
    CHECK(runtime.input({fader, 64, {}}, 1701));
    CHECK(runtime.input({bend, 12288, {}}, 1710));
    CHECK(runtime.input({bend, 8192, {}}, 1720));
    CHECK(!runtime.input({bend, 5000, {}}, 2060)); // Outside the command echo window.
    rejects([&] { runtime.send_diagnostic(bend, 128, 2700, sink); });
    CHECK(!runtime.diagnostic_block(bend, 2700));
}

void touch_protection() {
    const MidiControl bend{MidiKind::PitchBend, 1, 0}, touch{MidiKind::Note, 1, 104};
    auto map = mappings.front();
    map.control = bend;
    map.feedback = FeedbackOutput{1, 0, 0, 127, MidiKind::PitchBend, touch};
    MotorFeedback runtime;
    Ma3Feedback feedback;
    runtime.configure({map});
    std::vector<Packet> sent;
    const auto sink = [&](const Packet &bytes) { sent.push_back(bytes); };
    CHECK(runtime.touch_state(bend) == TouchState::Unknown);
    CHECK(runtime.diagnostic_block(bend, 100));
    CHECK(wire(feedback, row("snapshot", 1, 1, 201, 100), 100));
    runtime.arm(true, false, feedback, 100);
    runtime.tick(feedback, 100, sink);
    CHECK(sent.empty());
    CHECK(runtime.input({touch, 127, {}}, 110));
    CHECK(!runtime.input({bend, 8192, {}}, 120));
    CHECK(wire(feedback, row("delta", 2, 1, 201, 50), 150));
    runtime.tick(feedback, 150, sink);
    CHECK(sent.empty());
    CHECK(wire(feedback, row("snapshot", 3, 2, 201, 25), 700));
    runtime.tick(feedback, 700, sink);
    CHECK(sent.empty() && runtime.touch_state(bend) == TouchState::Touched);
    CHECK(runtime.input({touch, 0, {}}, 800));
    CHECK(wire(feedback, frame("alive", 3, 2), 1370));
    runtime.tick(feedback, 1370, sink);
    CHECK(sent.empty()); // An alive packet does not refresh the target row.
    CHECK(wire(feedback, row("delta", 4, 2, 201, 75), 1380));
    runtime.tick(feedback, 1380, sink);
    CHECK(sent == std::vector<Packet>{{0xe0, 0x7f, 0x5f}});
    CHECK(runtime.input({touch, 1, {}}, 1390));
    CHECK(!runtime.input({bend, 12287, {}}, 1391)); // A matching target is deliberate during touch.
    CHECK(wire(feedback, row("delta", 5, 2, 201, 15), 1400));
    runtime.tick(feedback, 1970, sink);
    CHECK(sent.size() == 1); // A lost release never times out into movement.
    runtime.disarm();
    CHECK(runtime.diagnostic_block(bend, 2200));
    CHECK(runtime.input({touch, 0, {}}, 2210));
    CHECK(runtime.diagnostic_block(bend, 2500));
    CHECK(!runtime.diagnostic_block(bend, 2760)); // Diagnostics only require local input.
    CHECK(runtime.send_diagnostic(bend, 16383, 2760, sink) == Packet{0xe0, 127, 127});
    runtime.forget_input();
    CHECK(runtime.touch_state(bend) == TouchState::Unknown && runtime.diagnostic_block(bend, 3500));
    runtime.tick(feedback, 3500, sink);
    CHECK(!runtime.active() && sent.size() == 2);
}

void configuration() {
    ExecutorRouter router;
    std::vector<OscMessage> sends;
    const auto sink = [&](const OscMessage &message) { sends.push_back(message); };
    auto routes = mappings;
    routes.push_back({{MidiKind::Note, 1, 90}, ExecutorMode::Page, {0, 3, 201}});
    router.configure(routes);
    router.arm("gma3");
    router.input({fader, 100, {}}, sink);
    router.flush(sink);
    CHECK(sends.empty());
    CHECK(router.set_page(2, "gma3", sink));
    router.input({fader, 100, {}}, sink);
    router.flush(sink);
    CHECK(sends.back().address == "/gma3/DataPool1/Page2/Fader201");
    router.input({{MidiKind::Note, 1, 90}, 127, {}}, sink);
    CHECK(sends.back().arguments == std::vector<OscArgument>{std::string("Page 3")});
    CHECK(router.take_page_request() == 3);
    const auto record = serialize_executor_preferences({"in", routes, "out"});
    CHECK(parse_executor_preferences(record).output == "out");
    auto legacy = parse_executor_preferences("1 \"Platform\" 0 1 40 1 0 1 201 0 0 100 2");
    CHECK(legacy.mappings.size() == 1 && !legacy.mappings[0].feedback && legacy.output.empty());
    CHECK(serialize_executor_preferences(parse_executor_preferences(record)) == record);
}

void loopback() {
    OscTransport remote, reserve, publisher;
    const OscEndpoint loopback{"127.0.0.1", 0};
    remote.start(std::nullopt, loopback);
    reserve.start(std::nullopt, loopback);
    const Ma3OscSettings settings{*remote.local_endpoint(), *reserve.local_endpoint(), "gma3"};
    reserve.stop();
    publisher.start(settings.local, std::nullopt);
    Ma3Runtime bridge;
    auto routes = mappings;
    const MidiControl page_key{MidiKind::Note, 1, 90};
    routes.push_back({page_key, ExecutorMode::Page, {0, 3, 201}});
    bridge.configure(routes);
    bridge.start(settings);
    bridge.arm();
    bridge.input({fader, 40, {}});
    bridge.flush();
    CHECK(!remote.receive());
    const auto packet = [&](const OscMessage &message, std::uint64_t time) {
        publisher.send(message);
        const auto revision = bridge.log_revision();
        for (int attempt = 0; attempt < 200 && bridge.log_revision() == revision; ++attempt) {
            bridge.receive(time);
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        CHECK(bridge.log_revision() != revision);
    };
    const auto next_command = [&] {
        for (int attempt = 0; attempt < 200; ++attempt) {
            if (const auto datagram = remote.receive()) {
                CHECK(datagram->message);
                return *datagram->message;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        CHECK(false);
        return OscMessage{};
    };
    packet(row("snapshot", 1, 1, 201, 60), 100);
    CHECK(bridge.feedback().fresh(101) && !remote.receive());
    bridge.input({page_key, 127, {}});
    CHECK(next_command().arguments == std::vector<OscArgument>{std::string("Page 3")});
    CHECK(bridge.waiting_for_page() && !bridge.feedback().fresh(101));
    packet(row("snapshot", 2, 1, 201, 90), 110);
    bridge.input({fader, 90, {}});
    bridge.flush();
    CHECK(bridge.waiting_for_page() && !remote.receive());
    packet(row("snapshot", 3, 3, 201, 10), 120);
    CHECK(!bridge.waiting_for_page() && !remote.receive());
    bridge.input({fader, 127, {}});
    bridge.flush();
    CHECK(next_command().address == "/gma3/DataPool1/Page3/Fader201");
    const auto revision = bridge.connection_revision();
    bridge.stop();
    CHECK(bridge.connection_revision() != revision && !bridge.feedback().fresh(121));
}

void no_winmm_sysex() {
    struct FakeInput {
        unsigned headers = 4;
        bool filtered = false;
        void ignoreTypes(bool sysex, bool timing, bool sensing) {
            filtered = sysex && timing && sensing;
        }
        void setBufferSize(unsigned, unsigned count) {
            headers = count;
        }
        void close_with_invalid_handle() {
            if (headers)
                throw std::runtime_error("WinMM MIDIHDR unprepare failed");
        }
    };
    FakeInput ordinary, winmm;
    configure_channel_only_input(ordinary, false);
    CHECK(ordinary.filtered && ordinary.headers == 4);
    rejects([&] { ordinary.close_with_invalid_handle(); });
    configure_channel_only_input(winmm, true);
    CHECK(winmm.filtered && winmm.headers == 0);
    winmm.close_with_invalid_handle();
}
} // namespace
int main() {
    protocol();
    motor();
    mixed_resolution();
    touch_protection();
    configuration();
    loopback();
    no_winmm_sysex();
}
