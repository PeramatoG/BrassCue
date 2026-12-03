// BrassCue - GPL-3.0. Exercise the real wx editor with fake MIDI ports.
#include "../gui/feedback_dialog.hpp"
#include "../gui/midi_dialog.hpp"
#include "../src/midi/surface_runtime.hpp"
#include "check.hpp"
#include <wx/evtloop.h>
#include <wx/spinctrl.h>
#include <wx/wx.h>

namespace {
using namespace brasscue;
constexpr MidiControl motor{MidiKind::Cc, 1, 40};
constexpr MidiControl second{MidiKind::Cc, 1, 41};
constexpr MidiControl led{MidiKind::Note, 1, 20};

struct FakeMidi : MidiDevice {
    MidiPorts ports() override {
        return {{"Input"}, {"Output"}, {}};
    }
    void open(const std::string &) override {
        input = true;
    }
    void close() noexcept override {
        input = false;
    }
    bool open() const override {
        return input;
    }
    bool present() const override {
        return input && !input_lost;
    }
    void open_output(const std::string &) override {
        output = true;
    }
    void close_output() noexcept override {
        output = false;
    }
    bool output_open() const override {
        return output;
    }
    bool output_present() const override {
        return output && !output_lost;
    }
    MidiBatch drain(bool discard) override {
        auto result = std::exchange(batch, {});
        return discard ? MidiBatch{} : result;
    }
    void send(const MotorFeedback::Packet &packet) override {
        if (fail)
            throw std::runtime_error("Simulated MIDI error");
        sent.push_back(packet);
    }
    bool input = false, output = false, fail = false;
    bool input_lost = false, output_lost = false;
    MidiBatch batch;
    std::vector<MotorFeedback::Packet> sent;
};

wxDialog *modal(const wxString &title) {
    for (auto *window : wxTopLevelWindows) {
        auto *dialog = wxDynamicCast(window, wxDialog);
        if (dialog && dialog->IsModal() && dialog->GetTitle() == title)
            return dialog;
    }
    CHECK(false);
    return nullptr;
}
wxButton *button(wxWindow *window, const wxString &label) {
    auto *result = wxDynamicCast(wxWindow::FindWindowByLabel(label, window), wxButton);
    if (!result)
        std::cerr << "Missing button: " << label << '\n';
    CHECK(result);
    return result;
}
void click(wxWindow *control) {
    CHECK(control && control->IsEnabled());
    wxCommandEvent event(wxEVT_BUTTON, control->GetId());
    event.SetEventObject(control);
    control->ProcessWindowEvent(event);
}
void select(wxListBox &list, int row) {
    list.SetSelection(row);
    wxCommandEvent event(wxEVT_LISTBOX, list.GetId());
    event.SetInt(row);
    list.ProcessWindowEvent(event);
}
void choose(wxChoice &choice, int row) {
    choice.SetSelection(row);
    wxCommandEvent event(wxEVT_CHOICE, choice.GetId());
    event.SetEventObject(&choice);
    event.SetInt(row);
    choice.ProcessWindowEvent(event);
}
template <class Edit> void edit(wxWindow *parent, const wxString &title, Edit action) {
    wxTheApp->CallAfter([&] { action(modal(title)); });
    click(button(parent, "Feedback binding..."));
}
void checked(wxDialog *dialog, const char *label, bool check) {
    auto *value = wxDynamicCast(wxWindow::FindWindowByLabel(label, dialog), wxCheckBox);
    CHECK(value);
    value->SetValue(check);
    wxCommandEvent event(wxEVT_CHECKBOX, value->GetId());
    value->ProcessWindowEvent(event);
}
void enabled(wxDialog *dialog, bool check) {
    checked(dialog, "Enable this verified MIDI output", check);
}
void number(wxWindow *dialog, const char *name, int value) {
    auto *spin = wxDynamicCast(wxWindow::FindWindowByName(name, dialog), wxSpinCtrl);
    CHECK(spin && spin->IsEnabled());
    spin->SetValue(value);
}
bool reject(const std::function<void()> &action) {
    try {
        action();
    } catch (const std::exception &) {
        return true;
    }
    return false;
}

void wait_for_presentation() {
    wxEventLoop loop;
    wxEvtHandler handler;
    wxTimer timer(&handler);
    handler.Bind(wxEVT_TIMER, [&](wxTimerEvent &) { loop.Exit(); }, timer.GetId());
    CHECK(timer.StartOnce(350));
    loop.Run();
}

class FeedbackTestApp final : public wxApp {
  public:
    bool OnInit() override {
        wxSetAssertHandler([](const wxString &file, int line, const wxString &,
                              const wxString &condition, const wxString &message) {
            std::cerr << file << ':' << line << ' ' << condition << ' ' << message << '\n';
            std::exit(EXIT_FAILURE);
        });
        CallAfter([this] { Run(); });
        return true;
    }

  private:
    void PitchWorkflow(wxWindow *frame) {
        const MidiControl bend{MidiKind::PitchBend, 2, 0}, touch{MidiKind::Note, 1, 104};
        auto fake = std::make_unique<FakeMidi>();
        auto &device = *fake;
        SurfaceRuntime surface(std::move(fake));
        surface.configure({{motor, ExecutorMode::Fader, {1, 1, 201}}});
        surface.connect("Input");
        surface.connect_output("Output");
        const auto maps = [&]() -> const auto & { return surface.ma3().router().mappings(); };
        CallAfter([&] {
            auto *window = modal("MIDI executor control");
            auto *kind = wxDynamicCast(window->FindWindowByName("midi-input-kind"), wxChoice);
            auto *number_field =
                wxDynamicCast(window->FindWindowByName("midi-input-number"), wxSpinCtrl);
            auto *actions =
                wxDynamicCast(window->FindWindowByName("midi-executor-action"), wxChoice);
            CHECK(kind && number_field && actions);
            click(button(window, "Learn fader"));
            device.batch.events = {{touch, 127, {}}, {bend, 8193, {}}};
            surface.tick(feedback_clock());
            wait_for_presentation();
            CHECK(kind->GetStringSelection() == "Pitch Bend" && !number_field->IsEnabled());
            CHECK(actions->GetCount() == 3 && actions->SetStringSelection("Fader OSC"));
            click(button(window, "Apply assignment"));
            CHECK(maps().size() == 2 && maps()[1].control == bend && !maps()[1].feedback);

            CallAfter([&] {
                auto *preset = modal("MIDI device presets");
                auto *devices =
                    wxDynamicCast(preset->FindWindowByName("midi-preset-device"), wxChoice);
                auto *controls =
                    wxDynamicCast(preset->FindWindowByName("midi-preset-control"), wxChoice);
                auto *ok = preset->FindWindow(wxID_OK);
                CHECK(devices && controls && ok);
                choose(*devices, 1);
                CHECK(!ok->IsEnabled()); // User Define Fader 1 is already mapped to CC40.
                choose(*devices, 0);
                choose(*controls, 1);
                CHECK(!ok->IsEnabled()); // Mackie Fader 2 is already mapped via Learn.
                choose(*controls, 8);
                CHECK(ok->IsEnabled());
                click(ok);
            });
            click(button(window, "Device presets..."));
            CHECK(maps().size() == 2 && actions->SetStringSelection("Fader OSC"));
            click(button(window, "Apply assignment"));
            CHECK(maps().size() == 3 &&
                  maps()[2].control == MidiControl{MidiKind::PitchBend, 9, 0} &&
                  !maps()[2].feedback);

            wxListBox *list = nullptr;
            for (auto *child : window->GetChildren())
                if (auto *candidate = wxDynamicCast(child, wxListBox))
                    list = candidate;
            CHECK(list);
            select(*list, 0);
            edit(window, "MIDI motor binding", [&](wxDialog *dialog) {
                enabled(dialog, true);
                auto *protocol =
                    wxDynamicCast(dialog->FindWindowByName("feedback-protocol"), wxChoice);
                CHECK(protocol && protocol->GetSelection() == 0);
                choose(*protocol, 1);
                CHECK(!dialog->FindWindowByName("feedback-number")->IsEnabled());
                checked(dialog, "Enable touch protection", true);
                click(button(dialog, "Learn touch sensor"));
                device.batch.events = {{bend, 1, {}}, {touch, 127, {}}};
                surface.tick(feedback_clock());
                wait_for_presentation();
                CHECK(
                    wxDynamicCast(dialog->FindWindowByName("touch-note"), wxSpinCtrl)->GetValue() ==
                    104);
                click(dialog->FindWindow(wxID_OK));
            });
            CHECK(maps()[0].feedback && maps()[0].feedback->kind == MidiKind::PitchBend &&
                  maps()[0].feedback->touch == touch);
            edit(window, "MIDI motor binding", [&](wxDialog *dialog) {
                auto *protocol =
                    wxDynamicCast(dialog->FindWindowByName("feedback-protocol"), wxChoice);
                choose(*protocol, 0);
                CHECK(dialog->FindWindowByName("feedback-number")->IsEnabled());
                checked(dialog, "Enable touch protection", false);
                click(dialog->FindWindow(wxID_CANCEL));
            });
            CHECK(maps()[0].feedback->kind == MidiKind::PitchBend &&
                  maps()[0].feedback->touch == touch);
            CHECK(device.sent.empty() && !surface.ma3().osc().sending());
            click(button(window, "Close"));
        });
        ShowMidiExecutorControl(frame, surface);

        CallAfter([&] {
            auto *diagnostic = modal("MIDI motor diagnostics");
            auto *position =
                wxDynamicCast(diagnostic->FindWindowByName("diagnostic-position"), wxSpinCtrl);
            auto *status =
                wxDynamicCast(diagnostic->FindWindowByName("diagnostic-status"), wxStaticText);
            auto *send = button(diagnostic, "Send position");
            CHECK(position && position->GetMax() == 16383 && position->GetValue() == 8192);
            click(button(diagnostic, "Arm diagnostic"));
            CHECK(!send->IsEnabled() && status->GetLabel().Contains("Awaiting touch release"));
            device.batch.events = {{touch, 127, {}}};
            surface.tick(feedback_clock());
            wait_for_presentation();
            CHECK(!send->IsEnabled() && status->GetLabel().Contains("Fader touched"));
            device.batch.events = {{touch, 0, {}}};
            surface.tick(feedback_clock());
            wait_for_presentation();
            wait_for_presentation();
            CHECK(send->IsEnabled());
            for (const auto &preset : std::vector<std::pair<const char *, int>>{
                     {"0%", 0}, {"25%", 4096}, {"75%", 12287}, {"100%", 16383}, {"50%", 8192}}) {
                click(button(diagnostic, preset.first));
                CHECK(position->GetValue() == preset.second && device.sent.empty());
            }
            click(send);
            CHECK(device.sent == std::vector<MotorFeedback::Packet>{{0xe0, 0, 64}});
            CHECK(status->GetLabel().Contains("E0 00 40"));
            device.batch.events = {{motor, 64, {}}};
            surface.tick(feedback_clock());
            wait_for_presentation();
            CHECK(status->GetLabel().Contains("MIDI input observed: 64"));
            click(button(diagnostic, "Close"));
        });
        ShowMotorDiagnostics(frame, surface);
        CHECK(!surface.motor_diagnostic_active() && device.sent.size() == 1 &&
              !surface.ma3().router().active() && !surface.ma3().osc().sending());
        const auto now = feedback_clock() + 1000;
        CHECK(!surface.arm_motor_diagnostic(motor, now));
        device.output_lost = true;
        surface.tick(now + 1000);
        CHECK(!surface.motor_diagnostic_active() && !surface.output_connected());
        device.output_lost = false;
        surface.connect_output("Output");
        CHECK(!surface.arm_motor_diagnostic(motor, now + 1100));
        device.input_lost = true;
        surface.tick(now + 1200);
        CHECK(!surface.motor_diagnostic_active() && !surface.connected() &&
              surface.motor_feedback().touch_state(motor) == TouchState::Unknown &&
              device.sent.size() == 1);
    }

    void Run() {
        auto *frame = new wxFrame(nullptr, wxID_ANY, "Feedback tests");
        frame->Show();
        auto fake = std::make_unique<FakeMidi>();
        auto &device = *fake;
        SurfaceRuntime surface(std::move(fake));
        surface.configure({
            {motor, ExecutorMode::Fader, {1, 1, 201}},
            {second, ExecutorMode::FaderCommand, {0, 1, 202}},
            {led, ExecutorMode::Key, {1, 1, 203}},
            {{MidiKind::Cc, 1, 16}, ExecutorMode::Directional, {1, 1, 204}},
        });
        auto &ma3 = surface.ma3();
        const auto maps = [&]() -> const auto & { return ma3.router().mappings(); };
        CallAfter([&] {
            auto *window = modal("MIDI executor control");
            wxListBox *list = nullptr;
            for (auto *child : window->GetChildren())
                if (auto *candidate = wxDynamicCast(child, wxListBox))
                    list = candidate;
            CHECK(list && list->GetCount() == 4);
            auto *binding = button(window, "Feedback binding...");
            CHECK(!binding->IsEnabled());
            // A stale event may name an index even when no row remains selected.
            wxCommandEvent invalid(wxEVT_LISTBOX, list->GetId());
            invalid.SetInt(999);
            list->ProcessWindowEvent(invalid);
            CHECK(!binding->IsEnabled());
            select(*list, 3);
            CHECK(!binding->IsEnabled());
            select(*list, 0);
            CHECK(binding->IsEnabled());

            auto *connect = button(window, "Connect MIDI");
            edit(window, "MIDI motor binding", [&](wxDialog *dialog) {
                enabled(dialog, true);
                number(dialog, "feedback-number", 43);
                // The runtime remains callable while the parent presentation timer is paused.
                surface.connect("Input");
                wait_for_presentation();
                CHECK(connect->GetLabel() == "Connect MIDI");
                click(dialog->FindWindow(wxID_CANCEL));
            });
            CHECK(!maps()[0].feedback && device.input);
            wait_for_presentation();
            CHECK(connect->GetLabel() == "Disconnect MIDI");
            surface.disconnect();
            wait_for_presentation();
            CHECK(connect->GetLabel() == "Connect MIDI");

            for (int i = 0; i < 2; ++i)
                edit(window, "MIDI motor binding", [&](wxDialog *dialog) {
                    enabled(dialog, true);
                    number(dialog, "feedback-number", 43 + i);
                    click(dialog->FindWindow(wxID_OK));
                });
            CHECK(maps()[0].feedback && maps()[0].feedback->number == 44);
            select(*list, 1);
            edit(window, "MIDI motor binding", [&](wxDialog *dialog) {
                enabled(dialog, true);
                number(dialog, "feedback-number", 44);
                click(dialog->FindWindow(wxID_OK));
                CHECK(dialog->IsModal());
                auto *error = wxDynamicCast(wxWindow::FindWindowByName("feedback-error", dialog),
                                            wxStaticText);
                CHECK(error && error->GetLabel().Contains("only once"));
                click(dialog->FindWindow(wxID_CANCEL));
            });
            CHECK(maps()[0].feedback->number == 44 && !maps()[1].feedback);
            select(*list, 2);
            edit(window, "MIDI LED binding", [&](wxDialog *dialog) {
                enabled(dialog, true);
                number(dialog, "feedback-on", 55);
                click(dialog->FindWindow(wxID_OK));
            });
            CHECK(maps()[2].feedback && maps()[2].feedback->on == 55);
            edit(window, "MIDI LED binding", [&](wxDialog *dialog) {
                enabled(dialog, false);
                click(dialog->FindWindow(wxID_OK));
            });
            CHECK(!maps()[2].feedback);

            CallAfter([&] {
                auto *monitor = modal("MA3 feedback");
                CallAfter([&] {
                    auto *diagnostic = modal("MIDI motor diagnostics");
                    CHECK(!button(diagnostic, "Arm diagnostic")->IsEnabled());
                    CHECK(!button(diagnostic, "Send position")->IsEnabled());
                    click(button(diagnostic, "Close"));
                });
                click(button(monitor, "Motor diagnostics..."));
                click(button(monitor, "Close"));
            });
            click(button(window, "Feedback monitor..."));
            CHECK(device.sent.empty() && !ma3.osc().sending());
            click(button(window, "Close"));
        });
        ShowMidiExecutorControl(frame, surface);

        CHECK(surface.arm_motor_diagnostic(motor, 1000));
        surface.connect("Input");
        surface.connect_output("Output");
        OscTransport peer, listener;
        peer.start(std::nullopt, OscEndpoint{"127.0.0.1", 0});
        listener.start(std::nullopt, OscEndpoint{"127.0.0.1", 0});
        const auto local = *listener.local_endpoint();
        listener.stop();
        ma3.start({*peer.local_endpoint(), local, "gma3"});
        surface.arm();
        CallAfter([&] {
            auto *diagnostic = modal("MIDI motor diagnostics");
            CHECK(device.sent.empty());
            click(button(diagnostic, "Arm diagnostic"));
            CHECK(surface.motor_diagnostic_active() && !ma3.router().active() &&
                  device.sent.empty());
            click(button(diagnostic, "100%"));
            CHECK(device.sent.empty());
            click(button(diagnostic, "Send position"));
            CHECK(device.sent == std::vector<MotorFeedback::Packet>{{0xB0, 44, 127}});
            auto *status = wxDynamicCast(
                wxWindow::FindWindowByName("diagnostic-status", diagnostic), wxStaticText);
            CHECK(status && status->GetLabel().Contains("B0 2C 7F"));
            device.batch.events.push_back({motor, 127, {}});
            surface.tick(feedback_clock());
            CHECK(!peer.receive());
            click(button(diagnostic, "Disarm diagnostic"));
            CHECK(!surface.motor_diagnostic_active());
            click(button(diagnostic, "Close"));
        });
        ShowMotorDiagnostics(frame, surface);

        const auto now = feedback_clock() + 1000;
        CHECK(!surface.arm_motor_diagnostic(motor, now));
        CHECK(reject([&] { surface.arm_feedback(true, false); }));
        CHECK(reject([&] { surface.arm(); }));
        device.batch.events.push_back({motor, 30, {}});
        CHECK(reject([&] { surface.send_motor_diagnostic(64, now + 5); }));
        CHECK(device.sent.size() == 1 && surface.motor_diagnostic_active());
        device.fail = true;
        CHECK(reject([&] { surface.send_motor_diagnostic(64, now + 700); }));
        CHECK(!surface.motor_diagnostic_active());
        CHECK(!surface.arm_motor_diagnostic(motor, now + 900));
        surface.tick(now + 31000);
        CHECK(!surface.motor_diagnostic_active());
        CHECK(!surface.arm_motor_diagnostic(motor, now + 32000));
        surface.disconnect();
        CHECK(!surface.motor_diagnostic_active() && !surface.output_connected());
        CHECK(device.sent.size() == 1 && !peer.receive() && !ma3.router().active());
        PitchWorkflow(frame);
        frame->Destroy();
    }
};
} // namespace
wxIMPLEMENT_APP(FeedbackTestApp);
