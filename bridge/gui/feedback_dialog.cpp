// BrassCue - GPL-3.0. Explicit hardware arming and recent MA3 observations.
#include "feedback_dialog.hpp"
#include "../src/midi/surface_runtime.hpp"
#include "dark_theme.hpp"
#include <wx/spinctrl.h>

namespace {
using namespace brasscue;
class Monitor final : public wxDialog {
  public:
    Monitor(wxWindow *parent, SurfaceRuntime &runtime)
        : wxDialog(parent, wxID_ANY, "MA3 feedback", wxDefaultPosition, wxDefaultSize,
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
          runtime_(runtime), timer_(this) {
        auto *root = new wxBoxSizer(wxVERTICAL);
        status_ = new wxStaticText(this, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                                   wxST_ELLIPSIZE_END);
        root->Add(status_, 0, wxEXPAND | wxALL, FromDIP(10));
        auto *buttons = new wxBoxSizer(wxHORIZONTAL);
        Add(buttons, "Arm motors",
            [&] { runtime_.arm_feedback(true, runtime_.motor_feedback().leds()); });
        Add(buttons, "Arm LEDs",
            [&] { runtime_.arm_feedback(runtime_.motor_feedback().motors(), true); });
        Add(buttons, "Disarm outputs", [&] { runtime_.disarm_feedback(); });
        Add(buttons, "Resync", [&] { runtime_.resync_feedback(); });
        root->Add(buttons, 0, wxLEFT | wxRIGHT, FromDIP(10));
        rows_ = new wxTextCtrl(this, wxID_ANY, "", wxDefaultPosition, FromDIP(wxSize(560, 210)),
                               wxTE_READONLY | wxTE_MULTILINE | wxTE_DONTWRAP);
        root->Add(rows_, 1, wxEXPAND | wxALL, FromDIP(10));
        root->Add(new wxButton(this, wxID_CANCEL, "Close"), 0, wxALIGN_RIGHT | wxBOTTOM | wxRIGHT,
                  FromDIP(10));
        SetSizer(root);
        ApplyDarkTheme(*this);
        Update();
        Fit();
        SetMinSize(GetSize());
        Bind(wxEVT_TIMER, [this](wxTimerEvent &) { Update(); }, timer_.GetId());
        timer_.Start(125);
    }

  private:
    template <class Action> void Add(wxBoxSizer *row, const char *label, Action action) {
        auto *button = new wxButton(this, wxID_ANY, label);
        button->Bind(wxEVT_BUTTON, [this, action](wxCommandEvent &) {
            notice_.clear();
            try {
                action();
            } catch (const std::exception &error) {
                notice_ = error.what();
            }
            Update();
        });
        row->Add(button, 0, wxRIGHT, FromDIP(6));
    }
    void Update() {
        const auto now = feedback_clock();
        const auto &ma3 = runtime_.ma3();
        const auto &feedback = ma3.feedback();
        const auto &motors = runtime_.motor_feedback();
        const auto page = ma3.waiting_for_page() ? std::nullopt : feedback.page(now);
        std::string status =
            page ? "MA3 pool " + std::to_string(page->pool) + ", page " + std::to_string(page->page)
                 : "MA3 state unavailable or stale";
        status += runtime_.output_connected() ? " | MIDI output: " + runtime_.output_device()
                                              : " | MIDI output disconnected";
        status += motors.motors() ? "\nMotors armed" : "\nMotors disarmed";
        status += motors.leds() ? " | LEDs armed" : " | LEDs disarmed";
        if (ma3.last_feedback_time())
            status += " | Last feedback " + describe_osc_time(*ma3.last_feedback_time());
        const auto &error = !notice_.empty()
                                ? notice_
                                : (!motors.error().empty() ? motors.error() : runtime_.error());
        status += "\n" + error;
        const auto text = wxString::FromUTF8(status);
        if (text != status_->GetLabel()) {
            status_->SetLabel(text);
            status_->SetToolTip(text);
            Layout();
        }

        wxString rows;
        for (const auto &map : ma3.router().mappings()) {
            if (!map.feedback)
                continue;
            const auto &binding = *map.feedback;
            auto resolved = map.target;
            if (page) {
                if (!resolved.page)
                    resolved.page = page->page;
                if (!resolved.pool)
                    resolved.pool = page->pool;
            }
            rows += wxString::FromUTF8(describe_control(map.control));
            rows +=
                wxString::Format(" -> MIDI %u/%u  |  Pool %u Page %u Exec %u", binding.channel,
                                 binding.number, resolved.pool, resolved.page, resolved.executor);
            const auto *state = page ? feedback.find(map.target, now) : nullptr;
            if (state && state->assignment == AssignmentState::Empty)
                rows += " | Empty executor";
            if (map.control.kind == MidiKind::Cc) {
                if (state && state->master)
                    rows += wxString::Format(" | MA3 %.1f%%", double(*state->master));
                else
                    rows += " | MA3 level unknown";
                if (const auto value = motors.last_motor(map.control))
                    rows += wxString::Format(" | Motor %u", *value);
            } else {
                rows += state && state->assignment == AssignmentState::Empty ? " | LED off"
                        : !state || !state->playback                         ? " | LED unknown"
                        : *state->playback                                   ? " | Playback active"
                                                                             : " | Playback off";
            }
            rows += "\n";
        }
        if (rows != rows_->GetValue())
            rows_->ChangeValue(rows);
    }
    SurfaceRuntime &runtime_;
    wxTimer timer_;
    wxStaticText *status_;
    wxTextCtrl *rows_;
    std::string notice_;
};
} // namespace

bool EditFeedbackBinding(wxWindow *parent, brasscue::ExecutorMapping &mapping) {
    using namespace brasscue;
    const bool is_motor =
        mapping.mode == ExecutorMode::Fader || mapping.mode == ExecutorMode::FaderCommand;
    if (!is_motor && mapping.mode != ExecutorMode::Key && mapping.mode != ExecutorMode::Go)
        throw std::invalid_argument("Select a fader or executor button assignment");
    wxDialog dialog(parent, wxID_ANY, is_motor ? "MIDI motor binding" : "MIDI LED binding");
    const auto values =
        mapping.feedback.value_or(FeedbackOutput{mapping.control.channel, mapping.control.number});
    auto *box = new wxBoxSizer(wxVERTICAL);
    auto *enabled = new wxCheckBox(&dialog, wxID_ANY, "Enable this verified MIDI output");
    enabled->SetValue(mapping.feedback.has_value());
    box->Add(enabled, 0, wxALL, dialog.FromDIP(10));
    auto *fields = new wxFlexGridSizer(2, dialog.FromDIP(5), dialog.FromDIP(10));
    const auto field = [&](const char *name, int min, int max, int value) {
        fields->Add(new wxStaticText(&dialog, wxID_ANY, name), 0, wxALIGN_CENTER_VERTICAL);
        auto *spin = new wxSpinCtrl(&dialog, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                                    wxSP_ARROW_KEYS, min, max, value);
        fields->Add(spin, 1, wxEXPAND);
        return spin;
    };
    auto *channel = field("MIDI channel", 1, 16, values.channel);
    auto *number = field(is_motor ? "Motor CC" : "LED note", 0, 127, values.number);
    auto *off = is_motor ? nullptr : field("Verified off velocity", 0, 127, values.off);
    auto *on = is_motor ? nullptr : field("Verified active velocity", 1, 127, values.on);
    box->Add(fields, 0, wxALL, dialog.FromDIP(10));
    box->Add(dialog.CreateSeparatedButtonSizer(wxOK | wxCANCEL), 0, wxEXPAND | wxALL,
             dialog.FromDIP(10));
    dialog.SetSizerAndFit(box);
    ApplyDarkTheme(dialog);
    if (dialog.ShowModal() != wxID_OK)
        return false;
    mapping.feedback = enabled->GetValue()
                           ? std::optional{FeedbackOutput{unsigned(channel->GetValue()),
                                                          unsigned(number->GetValue()),
                                                          off ? unsigned(off->GetValue()) : 0u,
                                                          on ? unsigned(on->GetValue()) : 127u}}
                           : std::nullopt;
    return true;
}
void ShowFeedbackMonitor(wxWindow *parent, brasscue::SurfaceRuntime &runtime) {
    Monitor dialog(parent, runtime);
    dialog.ShowModal();
}
