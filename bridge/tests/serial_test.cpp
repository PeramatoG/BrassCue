// BrassCue - GPL-3.0. See LICENSE for terms and warranty disclaimer.
#include "../src/serial_protocol.hpp"
#include <iostream>

namespace {
int failures = 0;
void expect(bool condition, const char *name) {
    if (!condition) {
        std::cerr << "FAILED: " << name << '\n';
        ++failures;
    }
}
} // namespace

int main() {
    using namespace brasscue;
    Bc1Record record;
    expect(parse_device_message("BC1 READY", record) && std::holds_alternative<Bc1Ready>(record),
           "ready");
    expect(parse_device_message("BC1 ACK STATE", record) &&
               std::holds_alternative<Bc1StateAck>(record),
           "ack");
    expect(!parse_device_message("GM 57", record), "old diagnostics rejected");
    expect(!parse_device_message("BC2 READY", record), "unknown protocol version");
    expect(!parse_device_message("BC1 ENC 4 1", record), "encoder invalid index");
    expect(!parse_device_message("BC1 ENC 0 9", record), "encoder invalid delta");
    expect(!parse_device_message("BC1 BTN 3 1", record), "button invalid index");
    expect(!parse_device_message("BC1 BTN 0 2", record), "button invalid edge");
    expect(!parse_device_message("BC1 GM -1", record), "negative gm");
    expect(!parse_device_message("BC1 GM 256", record), "overflow gm");
    expect(!parse_device_message("BC1 GM 1 garbage", record), "extra fields");
    expect(!parse_device_message(std::string(200, 'x'), record), "long message");
    const State state{{1, 0, 0, 255}, 42};
    expect(serialize_state(state) == "BC1 STATE 1 0 0 255 42\n", "serialize state");
    if (failures == 0)
        std::cout << "BrassCue serial protocol tests passed\n";
    return failures ? 1 : 0;
}
