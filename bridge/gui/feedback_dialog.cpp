// BrassCue - GPL-3.0. Explicit hardware arming and recent MA3 observations.
#include "feedback_dialog.hpp"
#include "../src/midi/surface_runtime.hpp"
#include "dark_theme.hpp"
#include <stdexcept>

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
        Add(buttons, "Motor diagnostics...", [&] { ShowMotorDiagnostics(this, runtime_); });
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
            rows += " -> " + wxString::FromUTF8(describe_control(binding.control()));
            rows += wxString::Format("  |  Pool %u Page %u Exec %u", resolved.pool, resolved.page,
                                     resolved.executor);
            const auto *state = page ? feedback.find(map.target, now) : nullptr;
            if (state && state->assignment == AssignmentState::Empty)
                rows += " | Empty executor";
            if (is_motor_mode(map.mode)) {
                if (state && state->master)
                    rows += wxString::Format(" | MA3 %.1f%%", double(*state->master));
                else
                    rows += " | MA3 level unknown";
                if (const auto value = motors.last_motor(map.control))
                    rows += wxString::Format(" | Motor %u", *value);
                if (binding.touch)
                    rows +=
                        " | " + wxString::FromUTF8(describe_touch(motors.touch_state(map.control)));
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

void ShowFeedbackMonitor(wxWindow *parent, brasscue::SurfaceRuntime &runtime) {
    Monitor dialog(parent, runtime);
    dialog.ShowModal();
}
