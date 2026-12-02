// BrassCue - GPL-3.0. Exercise explicit OSC activation and preferences through the dialog.
#include "../gui/midi_dialog.hpp"
#include "../gui/osc_dialog.hpp"
#include "../src/midi/surface_runtime.hpp"
#include "check.hpp"
#include <stdexcept>
#include <wx/fileconf.h>
#include <wx/filename.h>
#include <wx/wx.h>

namespace {
wxDialog *dialog(const wxString &title = "OSC diagnostics") {
    for (auto *window : wxTopLevelWindows)
        if (auto *candidate = wxDynamicCast(window, wxDialog))
            if (candidate->IsModal() && candidate->GetTitle() == title)
                return candidate;
    CHECK(false);
    return nullptr;
}
wxButton *button(wxDialog *window, const wxString &label) {
    auto *result = wxDynamicCast(wxWindow::FindWindowByLabel(label, window), wxButton);
    CHECK(result);
    return result;
}
void click(wxButton *control) {
    CHECK(control->IsEnabled());
    wxCommandEvent event(wxEVT_BUTTON, control->GetId());
    event.SetEventObject(control);
    control->ProcessWindowEvent(event);
}
} // namespace

class OscTestApp final : public wxApp {
  public:
    bool OnInit() override {
        CallAfter([this] { Run(); });
        return true;
    }

  private:
    void Run() {
        using namespace brasscue;
        auto *frame = new wxFrame(nullptr, wxID_ANY, "OSC test");
        frame->Show();
        const auto file = wxFileName::CreateTempFileName("brasscue-osc");
        CHECK(!file.empty());
        const auto scope = wxCONFIG_USE_LOCAL_FILE;
        OscTransport peer, port_reservation;
        peer.start(std::nullopt, OscEndpoint{"127.0.0.1", 0});
        port_reservation.start(std::nullopt, OscEndpoint{"127.0.0.1", 0});
        const auto listen_address = *port_reservation.local_endpoint();
        port_reservation.stop();
        SurfaceRuntime surface;
        auto &runtime = surface.ma3();
        CHECK(!surface.connected() && !runtime.osc().listening());
        bool device_required = false;
        try {
            surface.arm();
        } catch (const std::logic_error &) {
            device_required = true;
        }
        CHECK(device_required);
        {
            wxFileConfig preferences("BrassCue OSC test", "", file, "", scope);
            const auto draft = wxString::Format("127.0.0.1 %u 127.0.0.1 %u \"stage\"",
                                                unsigned(peer.local_endpoint()->port),
                                                unsigned(listen_address.port));
            CHECK(preferences.Write("/Osc/Settings", draft));
            CallAfter([&] {
                auto *window = dialog();
                CHECK(!button(window, "Send OSC message")->IsEnabled());
                CHECK(!peer.receive());
                click(button(window, "Save settings"));
                click(button(window, "Enable OSC"));
                CHECK(!peer.receive());
                click(button(window, "Send OSC message"));
                auto received = peer.receive();
                for (int attempt = 0; !received && attempt < 100; ++attempt) {
                    wxMilliSleep(2);
                    received = peer.receive();
                }
                CHECK(received && received->message);
                CHECK(received->message->address == "/brasscue/diagnostic");
                CHECK(received->message->arguments ==
                      std::vector<OscArgument>{std::string("BrassCue test")});
                click(button(window, "Close"));
            });
            ShowOscDiagnostics(frame, runtime, &preferences);
            CHECK(preferences.Read("/Osc/Settings", "") == draft);
        }
        // The same app retains its listener when the diagnostic observer closes.
        CHECK(runtime.osc().listening());
        OscTransport feedback;
        feedback.start(listen_address, std::nullopt);
        feedback.send({"/feedback", {true}});
        for (int attempt = 0; !runtime.osc().last_received() && attempt < 100; ++attempt) {
            runtime.tick();
            wxMilliSleep(2);
        }
        CHECK(runtime.log().find("/feedback") != std::string::npos);
        {
            wxFileConfig reopened("BrassCue OSC test", "", file, "", scope);
            CHECK(reopened.Read("/Osc/Settings", "").Contains("\"stage\""));
            CallAfter([] {
                auto *window = dialog();
                CHECK(button(window, "Send MA3 command")->IsEnabled());
                click(button(window, "Disable OSC"));
                CHECK(!button(window, "Send MA3 command")->IsEnabled());
                click(button(window, "Close"));
            });
            ShowOscDiagnostics(frame, runtime, &reopened);
        }
        CHECK(!runtime.osc().listening());
        port_reservation.start(std::nullopt, listen_address);
        CHECK(wxRemoveFile(file));
        CallAfter([&] {
            auto *window = dialog("MIDI executor control");
            CHECK(!button(window, "Arm executor control")->IsEnabled());
            CHECK(!button(window, "MIDI Learn")->IsEnabled());
            CHECK(!surface.connected() && !runtime.osc().listening());
            click(button(window, "Close"));
        });
        ShowMidiExecutorControl(frame, surface);
        CHECK(!surface.connected() && !runtime.osc().listening());
        frame->Destroy();
    }
};
wxIMPLEMENT_APP(OscTestApp);
