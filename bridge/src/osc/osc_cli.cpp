// BrassCue - GPL-3.0. Headless MA3 OSC diagnostics.
#include "ma3_osc.hpp"
#include <iostream>
#include <stdexcept>
#include <thread>

int main(int argc, char **argv) {
    using namespace brasscue;
    const auto usage = [] {
        std::cout << "brasscue-osc send IPv4 port /address [s:text i:123 f:0.5 T F ...]\n"
                     "brasscue-osc cmd IPv4 port prefix \"MA3 command\"\n"
                     "brasscue-osc listen IPv4 port [/exact/address]\n";
    };
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        usage();
        return 0;
    }
    try {
        const std::string_view mode = argc > 1 ? argv[1] : "";
        Ma3OscSettings settings;
        Ma3OscSession session;
        if (mode == "listen" && (argc == 4 || argc == 5)) {
            settings.local = {argv[2], parse_osc_port(argv[3])};
            const std::string_view address = argc == 5 ? argv[4] : "";
            if (argc == 5 && !valid_osc_address(address))
                throw std::invalid_argument("Invalid OSC filter address");
            session.start(settings, false, true);
            std::cout << "OSC listening on " << describe_endpoint(settings.local) << std::endl;
            std::size_t invalid = 0;
            for (;;) {
                session.poll(
                    [](const OscMessage &message, const OscEndpoint &peer, OscTime time) {
                        std::cout << describe_osc_time(time) << " RX " << describe_endpoint(peer)
                                  << "  " << describe_osc(message) << std::endl;
                    },
                    address);
                if (invalid != session.invalid_received()) {
                    invalid = session.invalid_received();
                    std::cerr << "Invalid OSC datagrams: " << invalid << '\n';
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
        }
        if ((mode == "send" && argc >= 5) || (mode == "cmd" && argc == 6)) {
            settings.destination = {argv[2], parse_osc_port(argv[3])};
            if (mode == "cmd")
                settings.prefix = argv[4];
            session.start(settings, true, false);
            OscMessage message;
            if (mode == "cmd") {
                message = session.send_command(argv[5]);
            } else {
                if (static_cast<std::size_t>(argc - 5) > kMaxOscArguments)
                    throw std::invalid_argument("Too many OSC arguments");
                message.address = argv[4];
                for (int i = 5; i < argc; ++i)
                    message.arguments.push_back(parse_osc_argument(argv[i]));
                session.send(message);
            }
            std::cout << describe_osc_time(*session.last_sent()) << " TX "
                      << describe_endpoint(settings.destination) << "  " << describe_osc(message)
                      << " (sent locally)\n";
            return 0;
        }
        usage();
        return 2;
    } catch (const std::exception &error) {
        std::cerr << "OSC: " << error.what() << '\n';
        return 1;
    }
}
