// BrassCue - GPL-3.0. See LICENSE for terms and warranty disclaimer.
#pragma once

// Version 1 ASCII messages from the Arduino; strict parsing for noisy UART input.
#include "bridge_core.hpp"
#include "control_input.hpp"
#include <sstream>
#include <string>

namespace brasscue {

struct Bc1Ready {};
struct Bc1StateAck {};
using Bc1Record = std::variant<Bc1Ready, Bc1StateAck, ControlInput>;

inline bool decimal(const std::string &token, int maximum, int &value) {
    if (token.empty())
        return false;
    int n = 0;
    for (unsigned char c : token) {
        if (c < '0' || c > '9')
            return false;
        const int digit = int(c - '0');
        if (digit > maximum || n > (maximum - digit) / 10)
            return false;
        n = n * 10 + int(c - '0');
    }
    value = n;
    return true;
}

inline bool parse_device_message(const std::string &line, Bc1Record &record) {
    if (line.size() > 80)
        return false;
    std::istringstream in(line);
    std::string prefix, kind, a, b, extra;
    if (!(in >> prefix >> kind) || prefix != "BC1")
        return false;

    if (kind == "READY" && !(in >> a)) {
        record = Bc1Ready{};
        return true;
    }
    if (kind == "ACK" && (in >> a) && a == "STATE" && !(in >> b)) {
        record = Bc1StateAck{};
        return true;
    }
    if (kind == "GM" && (in >> a) && !(in >> b)) {
        int value = 0;
        if (!decimal(a, 255, value))
            return false;
        record = ControlInput{SetFader{value}};
        return true;
    }
    if ((kind == "ENC" || kind == "BTN") && (in >> a >> b) && !(in >> extra)) {
        int index = 0, value = 0;
        if (!decimal(a, kind == "ENC" ? 3 : 2, index))
            return false;
        if (kind == "ENC") {
            if (b == "1")
                value = 1;
            else if (b == "-1")
                value = -1;
            else
                return false;
            record = ControlInput{EncoderDelta{static_cast<std::size_t>(index), value}};
        } else {
            if (!decimal(b, 1, value))
                return false;
            record = ControlInput{ButtonEdge{static_cast<std::size_t>(index), value != 0}};
        }
        return true;
    }
    return false;
}

inline std::string serialize_state(const State &state) {
    std::ostringstream out;
    out << "BC1 STATE";
    for (auto component : state.rgbw)
        out << ' ' << static_cast<unsigned>(component);
    out << ' ' << static_cast<unsigned>(state.master) << '\n';
    return out.str();
}

} // namespace brasscue
