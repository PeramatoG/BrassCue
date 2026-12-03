// BrassCue - GPL-3.0. Transport only. The callback never touches OSC or widgets.
#include "midi_device.hpp"
#include "midi_channel_only.hpp"
#if __has_include(<rtmidi/RtMidi.h>)
#include <rtmidi/RtMidi.h>
#else
#include <RtMidi.h>
#endif
#include <algorithm>
#include <array>
#include <atomic>
#include <mutex>
#include <stdexcept>

namespace brasscue {
namespace {
// WinMM appends the port index to each name in the supported RtMidi build.
template <class Device>
std::string port_identity(Device &input, const std::string &name, unsigned index) {
    if (input.getCurrentApi() == RtMidi::WINDOWS_MM) {
        const auto suffix = " " + std::to_string(index);
        if (name.size() > suffix.size() &&
            name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0)
            return name.substr(0, name.size() - suffix.size());
    }
    return name;
}
template <class Midi> std::vector<std::string> names(Midi &device) {
    std::vector<std::string> result;
    const auto count = device.getPortCount();
    result.reserve(count);
    for (unsigned i = 0; i < count; ++i)
        result.push_back(device.getPortName(i));
    return result;
}
template <class Device>
std::vector<std::string> port_identities(Device &input, const std::vector<std::string> &raw) {
    std::vector<std::string> result;
    result.reserve(raw.size());
    for (unsigned i = 0; i < raw.size(); ++i)
        result.push_back(port_identity(input, raw[i], i));
    return result;
}
} // namespace

struct MidiDevice::Connection {
    std::mutex mutex;
    std::array<MidiEvent, 256> queue{};
    std::size_t next = 0, available = 0;
    bool overflow = false;
    std::string name, raw_name;
    RtMidiIn input; // Destroyed first, before callback state.

    static void callback(double, std::vector<unsigned char> *bytes, void *context) {
        auto &self = *static_cast<Connection *>(context);
        const auto event =
            decode_midi(bytes->data(), bytes->size(), std::chrono::system_clock::now());
        if (!event)
            return;
        std::lock_guard<std::mutex> lock(self.mutex);
        if (self.overflow)
            return;
        if (self.available == self.queue.size()) {
            self.overflow = true;
            self.next = self.available = 0;
            return;
        }
        self.queue[(self.next + self.available) % self.queue.size()] = *event;
        ++self.available;
    }
};
struct MidiDevice::Output {
    std::atomic<bool> failed{false};
    std::string name, raw_name;
    RtMidiOut port;

    static void error(RtMidiError::Type, const std::string &, void *context) {
        static_cast<Output *>(context)->failed = true;
    }
};
MidiDevice::MidiDevice() = default;
MidiDevice::~MidiDevice() = default;
MidiPorts MidiDevice::ports() {
    RtMidiIn input;
    MidiPorts result{port_identities(input, names(input)), {}, {}};
    try {
        RtMidiOut output;
        result.outputs = port_identities(output, names(output));
    } catch (const RtMidiError &error) {
        result.output_error = error.what();
    }
    return result;
}
void MidiDevice::open(const std::string &name) {
    close();
    if (name.empty())
        throw std::invalid_argument("Select an available MIDI input");
    auto next = std::make_unique<Connection>();
    const auto raw = names(next->input);
    const auto available = port_identities(next->input, raw);
    const auto port = std::find(available.begin(), available.end(), name);
    if (port == available.end() || std::count(available.begin(), available.end(), name) != 1)
        throw std::runtime_error("MIDI input is unavailable or its name is ambiguous");
    const auto index = static_cast<unsigned>(port - available.begin());
    next->name = name;
    next->raw_name = raw[index];
    configure_channel_only_input(next->input, next->input.getCurrentApi() == RtMidi::WINDOWS_MM);
    next->input.setCallback(&Connection::callback, next.get());
    next->input.openPort(index, "BrassCue MIDI");
    if (!next->input.isPortOpen() || names(next->input) != raw)
        throw std::runtime_error("MIDI ports changed during connection. Refresh the device list");
    connection_ = std::move(next);
}
void MidiDevice::close() noexcept {
    // RtMidi joins or stops its callback in the input destructor.
    connection_.reset();
}
bool MidiDevice::present() const {
    if (!connection_ || !connection_->input.isPortOpen())
        return false;
    const auto raw = names(connection_->input);
    const auto available = port_identities(connection_->input, raw);
    return std::count(available.begin(), available.end(), connection_->name) == 1 &&
           std::find(raw.begin(), raw.end(), connection_->raw_name) != raw.end();
}
MidiBatch MidiDevice::drain(bool discard) {
    MidiBatch batch;
    if (!connection_)
        return batch;
    auto &source = *connection_;
    batch.events.reserve(kMidiDrainLimit);
    std::lock_guard<std::mutex> lock(source.mutex);
    batch.overflow = source.overflow;
    source.overflow = false;
    if (discard || batch.overflow) {
        source.next = source.available = 0;
        return batch;
    }
    const auto count = std::min<std::size_t>(source.available, kMidiDrainLimit);
    for (std::size_t i = 0; i < count; ++i)
        batch.events.push_back(source.queue[(source.next + i) % source.queue.size()]);
    source.next = (source.next + count) % source.queue.size();
    source.available -= count;
    return batch;
}
void MidiDevice::open_output(const std::string &name) {
    close_output();
    if (name.empty())
        throw std::invalid_argument("Select an available MIDI output");
    auto next = std::make_unique<Output>();
    const auto raw = names(next->port);
    const auto available = port_identities(next->port, raw);
    const auto port = std::find(available.begin(), available.end(), name);
    if (port == available.end() || std::count(available.begin(), available.end(), name) != 1)
        throw std::runtime_error("MIDI output is unavailable or its name is ambiguous");
    const auto index = static_cast<unsigned>(port - available.begin());
    next->name = name;
    next->raw_name = raw[index];
    next->port.openPort(index, "BrassCue MIDI feedback");
    if (!next->port.isPortOpen() || names(next->port) != raw)
        throw std::runtime_error("MIDI outputs changed during connection. Refresh the device list");
    next->port.setErrorCallback(&Output::error, next.get());
    output_ = std::move(next);
}
void MidiDevice::close_output() noexcept {
    output_.reset();
}
bool MidiDevice::output_present() const {
    if (!output_ || !output_->port.isPortOpen())
        return false;
    const auto raw = names(output_->port);
    const auto available = port_identities(output_->port, raw);
    return std::count(available.begin(), available.end(), output_->name) == 1 &&
           std::find(raw.begin(), raw.end(), output_->raw_name) != raw.end();
}
void MidiDevice::send(const std::array<unsigned char, 3> &packet) {
    if (!output_open())
        throw std::logic_error("Connect a MIDI output first");
    output_->port.sendMessage(packet.data(), packet.size());
    if (output_->failed.exchange(false))
        throw std::runtime_error("MIDI output rejected a feedback packet. Outputs disarmed");
}
} // namespace brasscue
