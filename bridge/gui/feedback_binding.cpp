// BrassCue - GPL-3.0. Edit a draft binding and validate before accepting it.
#include "dark_theme.hpp"
#include "editor_buttons.hpp"
#include "feedback_dialog.hpp"
#include <wx/spinctrl.h>

namespace {
using namespace brasscue;

class BindingDialog final : public wxDialog {
  public:
    BindingDialog(wxWindow *parent, std::vector<ExecutorMapping> &mappings, std::size_t selected)
        : wxDialog(parent, wxID_ANY,
                   is_motor_mode(mappings[selected].mode) ? "MIDI motor binding"
                                                          : "MIDI LED binding"),
          mappings_(mappings), selected_(selected), motor_(is_motor_mode(mappings[selected].mode)) {
        const auto &mapping = mappings[selected];
        const auto values = mapping.feedback.value_or(
            FeedbackOutput{mapping.control.channel, mapping.control.number});
        auto *root = new wxBoxSizer(wxVERTICAL);
        enabled_ = new wxCheckBox(this, wxID_ANY, "Enable this verified MIDI output");
        enabled_->SetValue(mapping.feedback.has_value());
        root->Add(enabled_, 0, wxALL, FromDIP(10));

        wxLogDebug("Feedback binding: initializing numeric controls");
        auto *fields = new wxFlexGridSizer(2, FromDIP(5), FromDIP(10));
        fields->AddGrowableCol(1);
        channel_ = Field(fields, "MIDI channel", "feedback-channel", 1, 16, values.channel);
        number_ = Field(fields, motor_ ? "Motor CC" : "LED note", "feedback-number", 0, 127,
                        values.number);
        if (!motor_) {
            off_ = Field(fields, "Verified off velocity", "feedback-off", 0, 127, values.off);
            on_ = Field(fields, "Verified active velocity", "feedback-on", 1, 127, values.on);
        }
        root->Add(fields, 0, wxEXPAND | wxALL, FromDIP(10));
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
    }

  private:
    wxSpinCtrl *Field(wxFlexGridSizer *grid, const char *label, const char *name, int min, int max,
                      int value) {
        grid->Add(new wxStaticText(this, wxID_ANY, label), 0, wxALIGN_CENTER_VERTICAL);
        auto *spin = new wxSpinCtrl(this, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                                    wxSP_ARROW_KEYS, min, max, value, name);
        grid->Add(spin, 0, wxEXPAND);
        return spin;
    }
    static bool Read(const wxSpinCtrl &spin, unsigned &value) {
        const auto text = spin.GetTextValue();
        unsigned long parsed = 0;
        if (text.empty() || text.find_first_not_of("0123456789") != wxString::npos ||
            !text.ToULong(&parsed) || parsed < static_cast<unsigned>(spin.GetMin()) ||
            parsed > static_cast<unsigned>(spin.GetMax()))
            return false;
        value = static_cast<unsigned>(parsed);
        return true;
    }
    void UpdateFields() {
        for (auto *spin : {channel_, number_, off_, on_})
            if (spin)
                spin->Enable(enabled_->GetValue());
    }
    void Reject(const char *error) {
        wxLogDebug("Feedback binding: rejected candidate: %s", wxString::FromUTF8(error));
        error_->SetLabel(wxString::FromUTF8(error));
        Fit();
    }
    void Accept() {
        auto candidate = mappings_;
        auto &binding = candidate[selected_].feedback;
        if (enabled_->GetValue()) {
            FeedbackOutput value;
            if (!Read(*channel_, value.channel) || !Read(*number_, value.number) ||
                (!motor_ && (!Read(*off_, value.off) || !Read(*on_, value.on)))) {
                Reject("Enter MIDI channel 1–16 and values in the displayed ranges.");
                return;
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
    wxCheckBox *enabled_;
    wxSpinCtrl *channel_, *number_, *off_ = nullptr, *on_ = nullptr;
    wxStaticText *error_;
};
} // namespace

bool EditFeedbackBinding(wxWindow *parent, std::vector<brasscue::ExecutorMapping> &mappings,
                         std::size_t selected) {
    using namespace brasscue;
    if (selected >= mappings.size() || !supports_feedback(mappings[selected].mode) ||
        mapping_validation_error(mappings))
        return false;
    wxLogDebug("Feedback binding: constructing editor");
    BindingDialog dialog(parent, mappings, selected);
    wxLogDebug("Feedback binding: entering modal editor");
    const auto result = dialog.ShowModal();
    wxLogDebug("Feedback binding: modal editor returned %d", result);
    return result == wxID_OK;
}
