// BrassCue - GPL-3.0. Edit a draft binding and validate before accepting it.
#include "../src/midi/surface_runtime.hpp"
#include "dark_theme.hpp"
#include "editor_buttons.hpp"
#include "feedback_dialog.hpp"
#include "midi_spin.hpp"
#include <exception>

namespace {
using namespace brasscue;

class BindingDialog final : public wxDialog {
  public:
    BindingDialog(wxWindow *parent, std::vector<ExecutorMapping> &mappings, std::size_t selected,
                  SurfaceRuntime &runtime)
        : wxDialog(parent, wxID_ANY,
                   is_motor_mode(mappings[selected].mode) ? "MIDI motor binding"
                                                          : "MIDI LED binding"),
          mappings_(mappings), selected_(selected), motor_(is_motor_mode(mappings[selected].mode)),
          runtime_(runtime), timer_(this) {
        const auto &mapping = mappings[selected];
        const auto values = mapping.feedback.value_or(FeedbackOutput{
            mapping.control.channel, mapping.control.number, 0, 127, mapping.control.kind});
        auto *root = new wxBoxSizer(wxVERTICAL);
        enabled_ = new wxCheckBox(this, wxID_ANY, "Enable this verified MIDI output");
        enabled_->SetValue(mapping.feedback.has_value());
        root->Add(enabled_, 0, wxALL, FromDIP(10));

        wxLogDebug("Feedback binding: initializing numeric controls");
        auto *fields = new wxFlexGridSizer(2, FromDIP(5), FromDIP(10));
        fields->AddGrowableCol(1);
        if (motor_) {
            fields->Add(new wxStaticText(this, wxID_ANY, "Output message type"), 0,
                        wxALIGN_CENTER_VERTICAL);
            protocol_ = new wxChoice(this, wxID_ANY);
            protocol_->SetName("feedback-protocol");
            protocol_->Append("Control Change");
            protocol_->Append("Pitch Bend");
            protocol_->SetSelection(values.kind == MidiKind::PitchBend ? 1 : 0);
            fields->Add(protocol_, 0, wxEXPAND);
            protocol_->Bind(wxEVT_CHOICE, [this](wxCommandEvent &) { UpdateFields(); });
        }
        channel_ = Field(fields, "MIDI channel", "feedback-channel", 1, 16, values.channel);
        number_ = Field(fields, motor_ ? "Motor CC" : "LED note", "feedback-number", 0, 127,
                        values.number);
        if (!motor_) {
            off_ = Field(fields, "Verified off velocity", "feedback-off", 0, 127, values.off);
            on_ = Field(fields, "Verified active velocity", "feedback-on", 1, 127, values.on);
        }
        root->Add(fields, 0, wxEXPAND | wxALL, FromDIP(10));
        if (motor_)
            TouchFields(*root, values.touch);
        error_ = new wxStaticText(this, wxID_ANY, "");
        error_->SetName("feedback-error");
        root->Add(error_, 0, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(10));
        root->Add(EditorButtons(*this), 0, wxEXPAND | wxALL, FromDIP(10));

        Bind(wxEVT_CHECKBOX, [this](wxCommandEvent &) { UpdateFields(); }, enabled_->GetId());
        Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { Accept(); }, wxID_OK);
        UpdateFields();
        SetSizer(root);
        wxLogDebug("Feedback binding: applying theme and fitting layout");
        ApplyDarkTheme(*this);
        Fit();
        SetMinSize(GetSize());
        CentreOnParent();
        enabled_->SetFocus();
        if (motor_)
            timer_.Start(125);
    }
    ~BindingDialog() override {
        if (capture_pending_)
            runtime_.ma3().cancel_learn();
    }

  private:
    void TouchFields(wxBoxSizer &root, const std::optional<MidiControl> &touch) {
        auto *box = new wxStaticBoxSizer(wxVERTICAL, this, "Optional touch sensor");
        auto *parent = box->GetStaticBox();
        touch_ = new wxCheckBox(parent, wxID_ANY, "Enable touch protection");
        touch_->SetValue(touch.has_value());
        box->Add(touch_, 0, wxALL, FromDIP(6));
        auto *fields = new wxFlexGridSizer(2, FromDIP(5), FromDIP(10));
        fields->AddGrowableCol(1);
        touch_channel_ = Field(fields, "Touch MIDI channel", "touch-channel", 1, 16,
                               touch ? touch->channel : 1, parent);
        touch_number_ =
            Field(fields, "Touch note", "touch-note", 0, 127, touch ? touch->number : 0, parent);
        box->Add(fields, 0, wxEXPAND | wxALL, FromDIP(6));
        learn_ = new wxButton(parent, wxID_ANY, "Learn touch sensor");
        box->Add(learn_, 0, wxALL, FromDIP(6));
        root.Add(box, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(10));
        touch_->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent &) { UpdateFields(); });
        learn_->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) {
            try {
                runtime_.learn(MidiLearn::Touch);
                capture_pending_ = true;
                Report(
                    "Touch the fader to learn its Note. This disarms live routing and feedback.");
            } catch (const std::exception &error) {
                Reject(error.what());
            }
        });
        Bind(
            wxEVT_TIMER,
            [this](wxTimerEvent &) {
                if (capture_pending_) {
                    if (const auto learned = runtime_.ma3().take_learned()) {
                        touch_channel_->SetValue(learned->control.channel);
                        touch_number_->SetValue(learned->control.number);
                        Report("Touch Note captured. Confirm by pressing and releasing the fader.");
                        capture_pending_ = false;
                    } else if (!runtime_.ma3().learning_touch()) {
                        capture_pending_ = false;
                        Report("Touch learning stopped. Check the MIDI input.");
                    }
                }
                learn_->Enable(touch_->IsEnabled() && touch_->GetValue() && runtime_.connected());
            },
            timer_.GetId());
    }
    wxSpinCtrl *Field(wxFlexGridSizer *grid, const char *label, const char *name, int min, int max,
                      int value, wxWindow *parent = nullptr) {
        parent = parent ? parent : this;
        grid->Add(new wxStaticText(parent, wxID_ANY, label), 0, wxALIGN_CENTER_VERTICAL);
        auto *spin = new wxSpinCtrl(parent, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                                    wxSP_ARROW_KEYS, min, max, value, name);
        grid->Add(spin, 0, wxEXPAND);
        return spin;
    }
    void UpdateFields() {
        const bool enabled = enabled_->GetValue();
        for (auto *spin : {channel_, off_, on_})
            if (spin)
                spin->Enable(enabled);
        number_->Enable(enabled && (!motor_ || protocol_->GetSelection() == 0));
        if (!motor_)
            return;
        protocol_->Enable(enabled);
        touch_->Enable(enabled);
        const bool touch = enabled && touch_->GetValue();
        touch_channel_->Enable(touch);
        touch_number_->Enable(touch);
        learn_->Enable(touch && runtime_.connected());
        if (!touch && capture_pending_) {
            runtime_.ma3().cancel_learn();
            capture_pending_ = false;
            Report("");
        }
    }
    void Report(const char *message) {
        error_->SetLabel(wxString::FromUTF8(message));
        if (GetSizer())
            Fit();
    }
    void Reject(const char *error) {
        wxLogDebug("Feedback binding: rejected candidate: %s", wxString::FromUTF8(error));
        Report(error);
    }
    void Accept() {
        auto candidate = mappings_;
        auto &binding = candidate[selected_].feedback;
        if (enabled_->GetValue()) {
            FeedbackOutput value;
            value.kind = !motor_                          ? MidiKind::Note
                         : protocol_->GetSelection() == 1 ? MidiKind::PitchBend
                                                          : MidiKind::Cc;
            if (!ReadUnsignedSpin(*channel_, value.channel) ||
                (value.kind != MidiKind::PitchBend && !ReadUnsignedSpin(*number_, value.number)) ||
                (!motor_ &&
                 (!ReadUnsignedSpin(*off_, value.off) || !ReadUnsignedSpin(*on_, value.on)))) {
                Reject("Enter MIDI channel 1–16 and values in the displayed ranges.");
                return;
            }
            if (motor_ && touch_->GetValue()) {
                MidiControl sensor{MidiKind::Note};
                if (capture_pending_ || !ReadUnsignedSpin(*touch_channel_, sensor.channel) ||
                    !ReadUnsignedSpin(*touch_number_, sensor.number)) {
                    Reject("Finish learning or enter a valid touch MIDI channel and note.");
                    return;
                }
                value.touch = sensor;
            }
            binding = value;
        } else {
            binding.reset();
        }

        if (const auto *error = mapping_validation_error(candidate)) {
            Reject(error);
            return;
        }
        mappings_[selected_].feedback = binding;
        EndModal(wxID_OK);
    }

    std::vector<ExecutorMapping> &mappings_;
    std::size_t selected_;
    bool motor_;
    SurfaceRuntime &runtime_;
    wxTimer timer_;
    bool capture_pending_ = false;
    wxCheckBox *enabled_;
    wxChoice *protocol_ = nullptr;
    wxCheckBox *touch_ = nullptr;
    wxButton *learn_ = nullptr;
    wxSpinCtrl *touch_channel_ = nullptr, *touch_number_ = nullptr;
    wxSpinCtrl *channel_, *number_, *off_ = nullptr, *on_ = nullptr;
    wxStaticText *error_;
};
} // namespace

bool EditFeedbackBinding(wxWindow *parent, std::vector<brasscue::ExecutorMapping> &mappings,
                         std::size_t selected, brasscue::SurfaceRuntime &runtime) {
    using namespace brasscue;
    if (selected >= mappings.size() || !supports_feedback(mappings[selected].mode) ||
        mapping_validation_error(mappings))
        return false;
    wxLogDebug("Feedback binding: constructing editor");
    BindingDialog dialog(parent, mappings, selected, runtime);
    wxLogDebug("Feedback binding: entering modal editor");
    const auto result = dialog.ShowModal();
    wxLogDebug("Feedback binding: modal editor returned %d", result);
    return result == wxID_OK;
}
