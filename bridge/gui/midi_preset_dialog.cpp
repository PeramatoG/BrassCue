// BrassCue - GPL-3.0.
#include "midi_preset_dialog.hpp"
#include "dark_theme.hpp"
#include "editor_buttons.hpp"
#include <algorithm>

namespace {
using namespace brasscue;
class PresetDialog final : public wxDialog {
  public:
    PresetDialog(wxWindow *parent, const std::vector<ExecutorMapping> &mappings)
        : wxDialog(parent, wxID_ANY, "MIDI device presets"), mappings_(mappings) {
        auto *root = new wxBoxSizer(wxVERTICAL);
        root->Add(new wxStaticText(this, wxID_ANY, "Device preset"), 0, wxLEFT | wxTOP,
                  FromDIP(10));
        device_ = new wxChoice(this, wxID_ANY);
        device_->SetName("midi-preset-device");
        for (const auto &preset : surface_presets())
            device_->Append(wxString::FromUTF8(preset.name.data(), preset.name.size()));
        device_->SetSelection(0);
        root->Add(device_, 0, wxEXPAND | wxALL, FromDIP(10));
        root->Add(new wxStaticText(this, wxID_ANY, "Physical control"), 0, wxLEFT, FromDIP(10));
        control_ = new wxChoice(this, wxID_ANY);
        control_->SetName("midi-preset-control");
        root->Add(control_, 0, wxEXPAND | wxALL, FromDIP(10));
        details_ =
            new wxStaticText(this, wxID_ANY, "", wxDefaultPosition, FromDIP(wxSize(460, 92)));
        root->Add(details_, 0, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(10));
        root->Add(EditorButtons(*this), 0, wxEXPAND | wxALL, FromDIP(10));
        FindWindow(wxID_OK)->SetLabel("Use control");
        Bind(wxEVT_CHOICE, [this](wxCommandEvent &) { Populate(); }, device_->GetId());
        Bind(wxEVT_CHOICE, [this](wxCommandEvent &) { Update(); }, control_->GetId());
        Bind(
            wxEVT_BUTTON,
            [this](wxCommandEvent &) {
                if (const auto *control = Selected();
                    control && !Conflict(*control) && mappings_.size() < kMaxExecutorMappings) {
                    selected_ = *control;
                    EndModal(wxID_OK);
                }
            },
            wxID_OK);
        SetSizer(root);
        Populate();
        ApplyDarkTheme(*this);
        Fit();
        CentreOnParent();
    }
    std::optional<PresetControl> selected() const {
        return selected_;
    }

  private:
    const SurfacePreset &Preset() const {
        return surface_presets()[device_->GetSelection()];
    }
    void Populate() {
        control_->Clear();
        for (const auto &entry : Preset().controls)
            control_->Append(
                wxString::FromUTF8(entry.label + " | " + describe_control(entry.input)));
        control_->SetSelection(0);
        Update();
    }
    const PresetControl *Selected() const {
        const auto index = control_->GetSelection();
        return index == wxNOT_FOUND ? nullptr : &Preset().controls[index];
    }
    bool Conflict(const PresetControl &control) const {
        return std::any_of(mappings_.begin(), mappings_.end(), [&](const auto &map) {
            return map.control == control.input ||
                   (map.feedback && map.feedback->control() == control.input);
        });
    }
    void Update() {
        const auto *control = Selected();
        if (!control)
            return;
        const bool conflict = Conflict(*control);
        const bool full = mappings_.size() >= kMaxExecutorMappings;
        std::string text =
            conflict ? "This MIDI identity is already assigned."
            : full   ? "The assignment list is full."
                     : "Verify the input with MIDI Learn. Choose the MA3 target in the editor.";
        if (control->motor_candidate)
            text += "\nMotor candidate: " + describe_control(*control->motor_candidate) +
                    ". Verify on hardware.";
        if (control->touch_reference)
            text += "\nMackie touch reference: " + describe_control(*control->touch_reference) +
                    ". Verify before enabling.";
        details_->SetLabel(wxString::FromUTF8(text));
        details_->Wrap(FromDIP(460));
        FindWindow(wxID_OK)->Enable(!conflict && !full);
    }
    const std::vector<ExecutorMapping> &mappings_;
    wxChoice *device_, *control_;
    wxStaticText *details_;
    std::optional<PresetControl> selected_;
};
} // namespace

std::optional<brasscue::PresetControl>
SelectPresetControl(wxWindow *parent, const std::vector<brasscue::ExecutorMapping> &mappings) {
    PresetDialog dialog(parent, mappings);
    return dialog.ShowModal() == wxID_OK ? dialog.selected() : std::nullopt;
}
