// BrassCue - GPL-3.0. Deterministic integration across control, BC1 and output.
#include "../src/controller_session.hpp"
#include "../src/output_session.hpp"
#include "../src/serial_session.hpp"
#include "check.hpp"
#include <vector>

namespace {
void check_control_inputs() {
    using namespace brasscue;
    ControllerSession panel, device;
    Bc1Input bc1;
    auto profile = panel.profile();
    profile.buttons[1].mode = ButtonMode::Flash;
    panel.configure(profile);
    device.configure(profile);
    CHECK(panel.apply(SetEncoder{3, 197}, 0));
    CHECK(device.apply(SetEncoder{3, 197}, 0));
    CHECK(panel.state().rgbw[3] == 197);

    // The panel and Windows serial loop submit the same commands after input decoding.
    const auto apply_both = [&](const ControlInput &command, const char *line, std::uint64_t now) {
        Bc1Record record;
        CHECK(parse_device_message(line, record));
        const auto input = bc1.control(record);
        CHECK(input && device.apply(*input, now));
        CHECK(panel.apply(command, now));
        CHECK(device.state().rgbw == panel.state().rgbw);
        CHECK(device.fader_value() == panel.fader_value());
        CHECK(device.button_selected(1, now) == panel.button_selected(1, now));
        CHECK(device.engine().render(now) == panel.engine().render(now));
    };
    apply_both(SetFader{42}, "BC1 GM 42", 1);
    CHECK(device.state().master == 42 && bc1.physical_fader() == 42);
    apply_both(EncoderDelta{0, 1}, "BC1 ENC 0 1", 2);
    CHECK(device.state().rgbw[0] == 1);
    apply_both(EncoderDelta{3, -1}, "BC1 ENC 3 -1", 3);
    CHECK(device.state().rgbw[3] == 196);
    apply_both(ButtonEdge{1, true}, "BC1 BTN 1 1", 4);
    apply_both(ButtonEdge{1, true}, "BC1 BTN 1 1", 5);
    CHECK(device.state().master == 128 && bc1.physical_fader() == 42);
    apply_both(ButtonEdge{1, false}, "BC1 BTN 1 0", 6);
    CHECK(device.state().master == 42 && !device.button_selected(1, 6));

    Bc1Input ignored(true);
    Bc1Record record;
    CHECK(!ignored.physical_fader());
    CHECK(parse_device_message("BC1 GM 224", record));
    CHECK(!ignored.control(record) && ignored.physical_fader() == 224);
    CHECK(!bc1.control(Bc1Ready{}) && !bc1.control(Bc1StateAck{}));

    profile.fader.grandmaster = false;
    profile.fader.assignments = {{{2, 1}, 255}};
    panel.configure(profile);
    device.configure(profile);
    apply_both(SetFader{73}, "BC1 GM 73", 7);
    CHECK(device.state().master == 255 && device.engine().render(7).at(2)[0] == 73);

    ControllerSession fading;
    profile.buttons[1].fade_in_ms = 1000;
    profile.fader.grandmaster = true;
    fading.configure(profile);
    CHECK(fading.apply(SetFader{42}, 10));
    CHECK(fading.apply(ButtonEdge{1, true}, 10));
    CHECK(!fading.apply(SetEncoder{4, 200}, 510));
    CHECK(!fading.apply(SetEncoder{0, 256}, 510));
    CHECK(!fading.apply(SetFader{-1}, 510));
    CHECK(!fading.apply(SetFader{256}, 510));
    CHECK(!fading.apply(EncoderDelta{4, 1}, 510));
    CHECK(!fading.apply(EncoderDelta{0, -256}, 510));
    CHECK(!fading.apply(EncoderDelta{0, 256}, 510));
    CHECK(!fading.apply(ButtonEdge{3, true}, 510));
    CHECK(fading.state().master == 42 && fading.state().rgbw[0] == 0);
    fading.advance(510);
    CHECK(fading.state().master == 85);
}
} // namespace

int main() {
    using namespace brasscue;
    check_control_inputs();
    ControllerSession session;
    auto legacy=session.profile();
    const std::array<std::uint8_t,3> room{{255,128,0}};
    for(std::size_t i=0;i<3;++i){legacy.buttons[i].action=ButtonActionKind::DmxCue;legacy.buttons[i].controls.clear();legacy.buttons[i].assignments={{{1,5},room[i]}};}
    session.configure(legacy);
    session.encoder(0, 255);
    session.fader(128);
    CHECK(session.engine().render(0)[1][0] == 128);
    auto p = session.profile();
    p.fader.assignments = {{{2, 512}, 200}};
    session.configure(p);
    CHECK(!session.engine().render(0).count(2)); // GM ignores its patch completely.
    p.fader.grandmaster = false;
    session.configure(p);
    CHECK(session.engine().render(0)[1][0] == 255 && session.engine().render(0)[2][511] == 100);
    session.button(0, true, 0);
    session.button(0, true, 0);
    CHECK(session.engine().render(0)[1][4] == 255);
    session.button(0, false, 0);
    session.button(1, true, 0);
    CHECK(session.engine().render(0)[1][4] == 128);
    session.button(1, false, 0);
    session.button(2, true, 0);
    CHECK(session.engine().render(0)[1][4] == 0 && session.engine().render(0)[1][0] == 255);
    session.button(2, false, 0);
    session.button(2, true, 0);
    CHECK(std::string(session.engine().button_status(2, 0)) == "OFF");
    p.buttons[0].fade_in_ms = 1000;
    p.buttons[0].fade_out_ms = 1000;
    p.buttons[1].fade_in_ms = 1000;
    p.buttons[1].fade_out_ms = 1000;
    session.configure(p);
    session.button(0, true, 100);
    CHECK(session.engine().render(100)[1][4] == 0);
    CHECK(session.engine().render(600)[1][4] == 128);
    session.button(0, false, 600);
    session.button(0, true, 600); // reverse from midpoint
    CHECK(session.engine().render(600)[1][4] == 128);
    CHECK(session.engine().render(1100)[1][4] == 64);
    session.configure(p);
    session.button(0, true, 0);
    session.button(0, false, 1000);
    session.button(1, true, 1000);
    CHECK(session.engine().render(1500)[1][4] == 128); // outgoing HTP envelope
    CHECK(session.engine().render(2000)[1][4] == 128);
    session.button(1, false, 2000);
    session.button(2, true, 2000);
    CHECK(session.engine().render(2500)[1][4] == 64 && session.engine().render(3000)[1][4] == 0);
    p.buttons[1].kill = false;
    p.buttons[0].fade_in_ms = 0;
    p.buttons[0].fade_out_ms = 0;
    session.configure(p);
    session.button(0, true, 0);
    session.button(1, true, 0);
    CHECK(session.engine().render(1000)[1][4] == 255); // HTP, coexistence
    p.buttons[0].mode = ButtonMode::Flash;
    session.configure(p);
    CHECK(session.apply(ButtonEdge{0, true}, 0));
    CHECK(session.engine().render(0)[1][4] == 255);
    session.release_all(10);
    CHECK(session.engine().render(10)[1][4] == 0);
    p.encoders[0] = {{{32768, 512}, 128}};
    session.configure(p);
    session.encoder(0, 128);
    auto bytes = session.engine().packet(32768, 0);
    CHECK(bytes[14] == 255 && bytes[15] == 127 && bytes[529] == 64);
    OutputSession output;
    std::vector<std::array<std::uint8_t, kPacketBytes>> sent;
    auto send = [&](const auto &packet) { sent.push_back(packet); };
    output.update(session.engine().render(0), send);
    sent.clear();
    p.encoders[0] = {{{2, 1}, 255}};
    session.configure(p);
    output.update(session.engine().render(0), send);
    bool cleared = false;
    for (const auto &packet : sent)
        if (packet[14] == 255 && packet[15] == 127) {
            cleared = true;
            for (std::size_t i = 18; i < packet.size(); ++i)
                CHECK(packet[i] == 0);
        }
    CHECK(cleared);
    CHECK(!output.enabled());
    for (const auto &ip : {"invalid", "256.0.0.1"}) {
        bool failed = false;
        try {
            UdpTarget target(ip);
        } catch (const std::exception &) {
            failed = true;
        }
        CHECK(failed);
    }
    BoundedSerialLine line;
    std::string record;
    for (char c : std::string(81, 'x'))
        CHECK(!line.feed(c, record));
    CHECK(!line.feed('\n', record));
    for (char c : std::string("BC1 READY"))
        CHECK(!line.feed(c, record));
    CHECK(line.feed('\n', record) && record == "BC1 READY");
    SerialHandshake handshake(100);
    CHECK(!handshake.hello_due(2599));
    CHECK(handshake.hello_due(2600));
    CHECK(!handshake.hello_due(2700));
    CHECK(handshake.ready(2800));
    CHECK(!handshake.ready(2801));
    CHECK(handshake.ready(4000));
    CHECK(handshake.connected());
}
