// BrassCue - GPL-3.0. One-position MIDI output diagnostic with no MA3 dependency.
#include "../src/midi/surface_runtime.hpp"
#include "dark_theme.hpp"
#include "feedback_dialog.hpp"
#include <wx/spinctrl.h>

namespace {
using namespace brasscue;

class DiagnosticDialog final : public wxDialog {
  public:
    DiagnosticDialog(wxWindow *parent, SurfaceRuntime &runtime)
        : wxDialog(parent, wxID_ANY, "MIDI motor diagnostics"), runtime_(runtime), timer_(this) {
        auto *root = new wxBoxSizer(wxVERTICAL);
        endpoint_ = new wxStaticText(this, wxID_ANY, "");
        root->Add(endpoint_, 0, wxEXPAND | wxALL, FromDIP(10));
        binding_ = new wxChoice(this, wxID_ANY);
        binding_->SetName("diagnostic-binding");
        for (const auto &map : runtime_.ma3().router().mappings()) {
            if (!map.feedback || !is_motor_mode(map.mode))
                continue;
            const auto &out = *map.feedback;
            bindings_.push_back(map.control);
            binding_->Append(wxString::FromUTF8(describe_control(map.control)) +
                             wxString::Format(" -> channel %u, CC %u", out.channel, out.number));
        }
        if (!bindings_.empty())
            binding_->SetSelection(0);
        root->Add(binding_, 0, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(10));
        auto *values = new wxBoxSizer(wxHORIZONTAL);
        position_ = new wxSpinCtrl(this, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                                   wxSP_ARROW_KEYS, 0, 127, 64, "diagnostic-position");
        values->Add(position_, 0, wxRIGHT, FromDIP(6));
        for (const int value : {0, 64, 127}) {
            auto *preset = new wxButton(this, wxID_ANY, wxString::Format("%d", value));
            preset->Bind(wxEVT_BUTTON,
                         [this, value](wxCommandEvent &) { position_->SetValue(value); });
            values->Add(preset, 0, wxRIGHT, FromDIP(6));
        }
        root->Add(values, 0, wxALL, FromDIP(10));
        auto *buttons = new wxBoxSizer(wxHORIZONTAL);
        arm_ = new wxButton(this, wxID_ANY, "Arm diagnostic");
        send_ = new wxButton(this, wxID_ANY, "Send position");
        buttons->Add(arm_, 0, wxRIGHT, FromDIP(6));
        buttons->Add(send_, 0, wxRIGHT, FromDIP(6));
        buttons->Add(new wxButton(this, wxID_CANCEL, "Close"));
        root->Add(buttons, 0, wxLEFT | wxRIGHT, FromDIP(10));
        status_ = new wxStaticText(this, wxID_ANY, "", wxDefaultPosition, FromDIP(wxSize(425, 52)));
        status_->SetName("diagnostic-status");
        root->Add(status_, 0, wxEXPAND | wxALL, FromDIP(10));

        SetSizer(root);
        ApplyDarkTheme(*this);
        Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { Arm(); }, arm_->GetId());
        Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { Send(); }, send_->GetId());
        Bind(wxEVT_TIMER, [this](wxTimerEvent &) { Update(); }, timer_.GetId());
        Update();
        Fit();
        CentreOnParent();
        timer_.Start(125);
    }
    ~DiagnosticDialog() override {
        runtime_.end_motor_diagnostic();
    }

  private:
    void Arm() {
        notice_.clear();
        if (runtime_.motor_diagnostic_active()) {
            runtime_.end_motor_diagnostic();
        } else {
            const auto index = binding_->GetSelection();
            if (index >= 0 && static_cast<std::size_t>(index) < bindings_.size()) {
                try {
                    if (const auto *error =
                            runtime_.arm_motor_diagnostic(bindings_[index], feedback_clock()))
                        notice_ = wxString::FromUTF8(error);
                } catch (const std::exception &error) {
                    notice_ = wxString::FromUTF8(error.what());
                    wxLogDebug("Motor diagnostic: arming failed: %s", notice_);
                }
            }
        }
        Update();
    }
    void Send() {
        const auto now = feedback_clock();
        if (const auto *error = runtime_.motor_diagnostic_block(now)) {
            notice_ = wxString::FromUTF8(error);
        } else {
            try {
                const auto bytes = runtime_.send_motor_diagnostic(position_->GetValue(), now);
                notice_ =
                    wxString::Format("Sent locally: %02X %02X %02X. Check the physical fader.",
                                     unsigned(bytes[0]), unsigned(bytes[1]), unsigned(bytes[2]));
            } catch (const std::exception &error) {
                notice_ = wxString::FromUTF8(error.what());
                wxLogDebug("Motor diagnostic: send failed: %s", notice_);
            }
        }
        Update();
    }
    void Update() {
        const bool armed = runtime_.motor_diagnostic_active();
        const auto *blocked = runtime_.motor_diagnostic_block(feedback_clock());
        const wxString label = armed ? "Disarm diagnostic" : "Arm diagnostic";
        if (arm_->GetLabel() != label)
            arm_->SetLabel(label);
        arm_->Enable(armed || (runtime_.connected() && runtime_.output_connected() &&
                               binding_->GetSelection() != wxNOT_FOUND));
        binding_->Enable(!armed);
        send_->Enable(!blocked);
        const auto endpoint = runtime_.output_connected()
                                  ? "Output: " + wxString::FromUTF8(runtime_.output_device())
                                  : wxString("MIDI output disconnected");
        if (endpoint_->GetLabel() != endpoint)
            endpoint_->SetLabel(endpoint);
        const auto state = armed ? wxString("Diagnostic armed for up to 30 seconds")
                                 : wxString("Diagnostic disarmed");
        const auto detail = !runtime_.connected() && notice_.empty()
                                ? wxString("Connect a MIDI input for motion and echo detection")
                            : !notice_.empty()          ? notice_
                            : !runtime_.error().empty() ? wxString::FromUTF8(runtime_.error())
                            : blocked                   ? wxString::FromUTF8(blocked)
                                                        : wxString();
        const auto text = state + "\n" + detail;
        if (status_->GetLabel() != text) {
            status_->SetLabel(text);
            status_->SetToolTip(text);
        }
    }

    SurfaceRuntime &runtime_;
    wxTimer timer_;
    std::vector<MidiControl> bindings_;
    wxChoice *binding_;
    wxSpinCtrl *position_;
    wxStaticText *endpoint_, *status_;
    wxButton *arm_, *send_;
    wxString notice_;
};
} // namespace

void ShowMotorDiagnostics(wxWindow *parent, brasscue::SurfaceRuntime &runtime) {
    DiagnosticDialog dialog(parent, runtime);
    dialog.ShowModal();
}
