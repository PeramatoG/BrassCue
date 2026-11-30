// BrassCue - GPL-3.0. BC1 connection input, startup timing and bounded receive framing.
#pragma once
#include "serial_protocol.hpp"
#include <optional>

namespace brasscue {
class Bc1Input {
  public:
    explicit Bc1Input(bool ignore_gm = false) : ignore_gm_(ignore_gm) {}

    std::optional<ControlInput> control(const Bc1Record &record) {
        const auto *input = std::get_if<ControlInput>(&record);
        if (!input)
            return std::nullopt;
        if (const auto *fader = std::get_if<SetFader>(input)) {
            if (fader->value < 0 || fader->value > 255)
                return std::nullopt;
            physical_fader_ = static_cast<std::uint8_t>(fader->value);
            if (ignore_gm_)
                return std::nullopt;
        }
        return *input;
    }
    std::optional<std::uint8_t> physical_fader() const {
        return physical_fader_;
    }

  private:
    bool ignore_gm_;
    std::optional<std::uint8_t> physical_fader_;
};

class BoundedSerialLine {
  public:
    bool feed(char c, std::string &output) {
        if (c == '\r')
            return false;
        if (c == '\n') {
            const bool complete = !overflow_ && !buffer_.empty();
            if (complete)
                output = buffer_;
            buffer_.clear();
            overflow_ = false;
            return complete;
        }
        if (!overflow_) {
            if (c < 32 || c > 126 || buffer_.size() >= 80) {
                buffer_.clear();
                overflow_ = true;
            } else
                buffer_ += c;
        }
        return false;
    }

  private:
    std::string buffer_;
    bool overflow_ = false;
};
class SerialHandshake {
  public:
    explicit SerialHandshake(std::uint64_t startup) : startup_(startup) {}
    bool hello_due(std::uint64_t now) {
        if (!ready_ && !hello_sent_ && now >= startup_ && now - startup_ >= 2500) {
            hello_sent_ = true;
            return true;
        }
        return false;
    }
    bool ready(std::uint64_t now) {
        if (ready_ && now >= last_ready_ && now - last_ready_ < 1000)
            return false;
        ready_ = true;
        last_ready_ = now;
        return true;
    }
    bool connected() const {
        return ready_;
    }

  private:
    std::uint64_t startup_, last_ready_ = 0;
    bool hello_sent_ = false, ready_ = false;
};
} // namespace brasscue
