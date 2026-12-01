// BrassCue - GPL-3.0. Standalone OSC messages and supported argument types.
#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace brasscue {
inline constexpr std::size_t kMaxOscPacket = 4096;
inline constexpr std::size_t kMaxOscArguments = 64;
using OscArgument = std::variant<std::string, std::int32_t, float, bool>;
struct OscMessage {
    std::string address;
    std::vector<OscArgument> arguments;
};
bool valid_osc_address(std::string_view address);
std::vector<char> encode_osc(const OscMessage &message);
std::optional<OscMessage> decode_osc(std::string_view packet);
// Diagnostic input uses s:text, i:123, f:0.5, T or F.
OscArgument parse_osc_argument(std::string_view text);
std::string describe_osc(const OscMessage &message);
} // namespace brasscue
