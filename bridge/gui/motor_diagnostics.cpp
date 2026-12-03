// BrassCue - GPL-3.0. One-position MIDI output diagnostic with no MA3 dependency.
#include "../src/midi/surface_runtime.hpp"
#include "dark_theme.hpp"
#include "feedback_dialog.hpp"
#include "midi_spin.hpp"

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
            const auto out = map.feedback->control();
            bindings_.push_back({map.control, out});
            binding_->Append(wxString::FromUTF8(describe_control(map.control)) + " -> " +
                             wxString::FromUTF8(describe_control(out)));
        }
        if (!bindings_.empty())
            binding_->SetSelection(0);
        root->Add(binding_, 0, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(10));
        auto *values = new wxBoxSizer(wxHORIZONTAL);
        position_ = new wxSpinCtrl(this, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                                   wxSP_ARROW_KEYS, 0, 127, 64, "diagnostic-position");
        values->Add(position_, 0, wxRIGHT, FromDIP(6));
        for (const unsigned percent : {0u, 25u, 50u, 75u, 100u}) {
            auto *preset = new wxButton(this, wxID_ANY, wxString::Format("%u%%", percent));
            preset->Bind(wxEVT_BUTTON, [this, percent](wxCommandEvent &) {
                if (const auto *binding = Selected()) {
                    position_->SetValue(
                        scale_midi_position(percent, 100, midi_max(binding->output.kind)));
                    Update();
                }
            });
            values->Add(preset, 0, wxRIGHT, FromDIP(6));
        }
        root->Add(values, 0, wxALL, FromDIP(10));
        requested_ = new wxStaticText(this, wxID_ANY, "");
        root->Add(requested_, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(10));
        auto *buttons = new wxBoxSizer(wxHORIZONTAL);
        arm_ = new wxButton(this, wxID_ANY, "Arm diagnostic");
        send_ = new wxButton(this, wxID_ANY, "Send position");
        buttons->Add(arm_, 0, wxRIGHT, FromDIP(6));
        buttons->Add(send_, 0, wxRIGHT, FromDIP(6));
        buttons->Add(new wxButton(this, wxID_CANCEL, "Close"));
        root->Add(buttons, 0, wxLEFT | wxRIGHT, FromDIP(10));
        status_ =
            new wxStaticText(this, wxID_ANY, "", wxDefaultPosition, FromDIP(wxSize(490, 112)));
        status_->SetName("diagnostic-status");
        root->Add(status_, 0, wxEXPAND | wxALL, FromDIP(10));

        SetSizer(root);
        ApplyDarkTheme(*this);
        Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { Arm(); }, arm_->GetId());
        Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { Send(); }, send_->GetId());
        Bind(wxEVT_CHOICE, [this](wxCommandEvent &) { SelectRange(); }, binding_->GetId());
        Bind(wxEVT_TIMER, [this](wxTimerEvent &) { Update(); }, timer_.GetId());
        SelectRange();
        Fit();
        CentreOnParent();
        timer_.Start(125);
    }
    ~DiagnosticDialog() override {
        runtime_.end_motor_diagnostic();
    }

  private:
    struct Binding {
        MidiControl input, output;
    };
    const Binding *Selected() const {
        const auto index = binding_->GetSelection();
        return index >= 0 && static_cast<std::size_t>(index) < bindings_.size() ? &bindings_[index]
                                                                                : nullptr;
    }
    void SelectRange() {
        if (const auto *binding = Selected()) {
            const auto maximum = midi_max(binding->output.kind);
            position_->SetRange(0, maximum);
            position_->SetValue(scale_midi_position(50, 100, maximum));
        }
        position_->Enable(Selected() != nullptr);
        notice_.clear();
        sent_after_.reset();
        Update();
    }
    void Arm() {
        notice_.clear();
        if (runtime_.motor_diagnostic_active()) {
            runtime_.end_motor_diagnostic();
        } else {
            if (const auto *binding = Selected()) {
                try {
                    if (const auto *error =
                            runtime_.arm_motor_diagnostic(binding->input, feedback_clock()))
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
        const auto *binding = Selected();
        unsigned value = 0;
        if (!binding || !ReadUnsignedSpin(*position_, value)) {
            notice_ = "Enter a position in the displayed raw range.";
            Update();
            return;
        }
        if (const auto *error = runtime_.motor_diagnostic_block(now)) {
            notice_ = wxString::FromUTF8(error);
        } else {
            try {
                const auto bytes = runtime_.send_motor_diagnostic(value, now);
                const auto observed = runtime_.motor_feedback().observation(binding->input);
                sent_after_ = observed ? observed->revision : 0;
                notice_ = "Sent locally: " + wxString::FromUTF8(describe_midi_packet(bytes)) +
                          ". Verify physical movement by sight.";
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
        const auto *binding = Selected();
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
        auto text = state;
        if (binding) {
            const auto kind = binding->output.kind;
            const unsigned maximum = midi_max(kind);
            unsigned raw = 0;
            auto requested =
                wxString::Format("%u-bit range 0-%u", maximum == 127 ? 7u : 14u, maximum);
            if (ReadUnsignedSpin(*position_, raw))
                requested +=
                    wxString::Format(" | Requested: %.2f%%", midi_fraction(raw, kind) * 100);
            if (requested_->GetLabel() != requested)
                requested_->SetLabel(requested);
            const auto &motors = runtime_.motor_feedback();
            text += "\n" + wxString::FromUTF8(describe_touch(motors.touch_state(binding->input)));
            if (sent_after_) {
                const auto observed = motors.observation(binding->input);
                if (observed && observed->revision > *sent_after_)
                    text +=
                        wxString::Format("\nMIDI input observed: %u (%.2f%%)", observed->value,
                                         midi_fraction(observed->value, binding->input.kind) * 100);
                else
                    text += "\nAwaiting MIDI input after send";
            }
        }
        if (!notice_.empty())
            text += "\n" + notice_;
        if (!runtime_.error().empty())
            text += "\n" + wxString::FromUTF8(runtime_.error());
        else if (!runtime_.connected())
            text += "\nConnect a MIDI input for motion and echo detection";
        else if (armed && blocked)
            text += "\n" + wxString::FromUTF8(blocked);
        if (status_->GetLabel() != text) {
            status_->SetLabel(text);
            status_->SetToolTip(text);
        }
    }

    SurfaceRuntime &runtime_;
    wxTimer timer_;
    std::vector<Binding> bindings_;
    std::optional<std::uint64_t> sent_after_;
    wxChoice *binding_;
    wxSpinCtrl *position_;
    wxStaticText *endpoint_, *requested_, *status_;
    wxButton *arm_, *send_;
    wxString notice_;
};
} // namespace

void ShowMotorDiagnostics(wxWindow *parent, brasscue::SurfaceRuntime &runtime) {
    DiagnosticDialog dialog(parent, runtime);
    dialog.ShowModal();
}
