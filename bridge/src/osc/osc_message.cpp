// BrassCue - GPL-3.0. Bound the supported OSC wire format before decoding with oscpack.
#include "osc_message.hpp"
#include <array>
#include <charconv>
#include <iomanip>
#include <limits>
#include <locale>
#include <osc/OscOutboundPacketStream.h>
#include <osc/OscReceivedElements.h>
#include <sstream>
#include <stdexcept>
#include <type_traits>

namespace brasscue {
namespace {
std::optional<std::string_view> read_string(std::string_view &remaining) {
    const auto length = remaining.find('\0');
    if (length == remaining.npos)
        return std::nullopt;
    const auto padded = (length + 4) & ~std::size_t(3);
    if (padded > remaining.size())
        return std::nullopt;
    for (char c : remaining.substr(length, padded - length))
        if (c)
            return std::nullopt;
    const auto value = remaining.substr(0, length);
    remaining.remove_prefix(padded);
    return value;
}

bool valid_packet(std::string_view packet) {
    if (packet.empty() || packet.size() > kMaxOscPacket || packet.size() % 4)
        return false;
    const auto address = read_string(packet);
    if (!address || !valid_osc_address(*address))
        return false;
    const auto tags = read_string(packet);
    if (!tags || tags->empty() || tags->front() != ',' || tags->size() > kMaxOscArguments + 1)
        return false;
    for (char tag : tags->substr(1)) {
        switch (tag) {
        case 'T':
        case 'F':
            break;
        case 'i':
        case 'f':
            if (packet.size() < 4)
                return false;
            packet.remove_prefix(4);
            break;
        case 's':
            if (!read_string(packet))
                return false;
            break;
        default:
            return false;
        }
    }
    return packet.empty();
}

template <class Number> Number parse_number(std::string_view text) {
    Number result{};
    if (text.empty())
        throw std::invalid_argument("Missing OSC numeric argument");
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, result);
    if (parsed.ec != std::errc{} || parsed.ptr != end)
        throw std::invalid_argument("Invalid OSC numeric argument");
    return result;
}

void show_string(std::ostream &out, const std::string &value) {
    constexpr char hex[] = "0123456789abcdef";
    out << '"';
    for (unsigned char c : value) {
        if (c == '"' || c == '\\')
            out << '\\' << static_cast<char>(c);
        else if (c < 32 || c >= 127)
            out << "\\x" << hex[c >> 4] << hex[c & 15];
        else
            out << static_cast<char>(c);
    }
    out << '"';
}
} // namespace

bool valid_osc_address(std::string_view address) {
    if (address.empty() || address.size() >= kMaxOscPacket || address.front() != '/' ||
        address.back() == '/' || address.find("//") != address.npos)
        return false;
    for (unsigned char c : address)
        if (c <= 32 || c >= 127 || std::string_view("#*,?[]{}").find(c) != address.npos)
            return false;
    return true;
}

std::vector<char> encode_osc(const OscMessage &message) {
    if (!valid_osc_address(message.address) || message.arguments.size() > kMaxOscArguments)
        throw std::invalid_argument("Invalid OSC address or too many arguments");
    alignas(4) std::array<char, kMaxOscPacket> bytes{};
    osc::OutboundPacketStream stream(bytes.data(), bytes.size());
    try {
        stream << osc::BeginMessage(message.address.c_str());
        for (const auto &argument : message.arguments)
            std::visit(
                [&](const auto &value) {
                    using Value = std::decay_t<decltype(value)>;
                    if constexpr (std::is_same_v<Value, std::string>) {
                        if (value.size() >= kMaxOscPacket || value.find('\0') != value.npos)
                            throw std::invalid_argument("Invalid or oversized OSC string");
                        stream << value.c_str();
                    } else if constexpr (std::is_same_v<Value, std::int32_t>) {
                        stream << static_cast<osc::int32>(value);
                    } else {
                        stream << value;
                    }
                },
                argument);
        stream << osc::EndMessage;
    } catch (const osc::Exception &) {
        throw std::invalid_argument("OSC message exceeds the packet size limit");
    }
    return {stream.Data(), stream.Data() + stream.Size()};
}

std::optional<OscMessage> decode_osc(std::string_view packet) {
    if (!valid_packet(packet))
        return std::nullopt;
    // oscpack accesses numeric fields through aligned pointers on some architectures.
    alignas(4) std::array<char, kMaxOscPacket> aligned;
    packet.copy(aligned.data(), packet.size());
    try {
        const osc::ReceivedMessage decoded(osc::ReceivedPacket(aligned.data(), packet.size()));
        OscMessage result{decoded.AddressPattern(), {}};
        for (auto it = decoded.ArgumentsBegin(); it != decoded.ArgumentsEnd(); ++it) {
            const auto &arg = *it;
            switch (arg.TypeTag()) {
            case 's':
                result.arguments.emplace_back(arg.AsString());
                break;
            case 'i':
                result.arguments.emplace_back(static_cast<std::int32_t>(arg.AsInt32()));
                break;
            case 'f':
                result.arguments.emplace_back(arg.AsFloat());
                break;
            default:
                result.arguments.emplace_back(arg.AsBool());
                break;
            }
        }
        return result;
    } catch (const osc::Exception &) {
        return std::nullopt;
    }
}

OscArgument parse_osc_argument(std::string_view text) {
    if (text == "T" || text == "F")
        return text == "T";
    if (text.size() >= 2 && text[1] == ':') {
        switch (text.front()) {
        case 's':
            return std::string(text.substr(2));
        case 'i':
            return parse_number<std::int32_t>(text.substr(2));
        case 'f':
            return parse_number<float>(text.substr(2));
        }
    }
    throw std::invalid_argument("Use s:text, i:123, f:0.5, T or F for each OSC argument");
}

std::string describe_osc(const OscMessage &message) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(std::numeric_limits<float>::max_digits10) << message.address;
    for (const auto &arg : message.arguments)
        std::visit(
            [&](const auto &value) {
                using Value = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<Value, std::string>) {
                    out << " s:";
                    show_string(out, value);
                } else if constexpr (std::is_same_v<Value, std::int32_t>) {
                    out << " i:" << value;
                } else if constexpr (std::is_same_v<Value, float>) {
                    out << " f:" << value;
                } else {
                    out << (value ? " T:true" : " F:false");
                }
            },
            arg);
    return out.str();
}
} // namespace brasscue
