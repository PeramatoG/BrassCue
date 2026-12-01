// BrassCue - GPL-3.0.
#include "osc_dialog.hpp"
#include "../src/osc/ma3_osc.hpp"
#include "dark_theme.hpp"
#include <deque>
#include <iomanip>
#include <sstream>
#include <wx/config.h>

namespace {
using namespace brasscue;

class OscDialog final : public wxDialog {
  public:
    OscDialog(wxWindow *parent, wxConfigBase &preferences)
        : wxDialog(parent, wxID_ANY, "OSC diagnostics", wxDefaultPosition, wxDefaultSize,
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
          timer_(this), preferences_(preferences) {
        auto *root = new wxBoxSizer(wxVERTICAL);
        auto *fields = new wxFlexGridSizer(2, FromDIP(6), FromDIP(10));
        fields->AddGrowableCol(1);
        const auto saved = ReadSettings();
        destination_ = Field(fields, "Destination IPv4", wxString::FromUTF8(saved.destination.ip));
        destination_port_ = Field(fields, "Destination UDP port",
                                  wxString::Format("%u", unsigned(saved.destination.port)));
        local_ = Field(fields, "Listen IPv4", wxString::FromUTF8(saved.local.ip));
        local_port_ =
            Field(fields, "Listen UDP port", wxString::Format("%u", unsigned(saved.local.port)));
        prefix_ = Field(fields, "MA3 OSC prefix", wxString::FromUTF8(saved.prefix));
        root->Add(fields, 0, wxEXPAND | wxALL, FromDIP(12));

        auto *connection = new wxBoxSizer(wxHORIZONTAL);
        enable_ = Button(connection, "Enable OSC", [this] { Toggle(); });
        save_ = Button(connection, "Save settings", [this] { Save(); });
        root->Add(connection, 0, wxLEFT | wxRIGHT, FromDIP(12));

        status_ = new wxStaticText(this, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                                   wxST_ELLIPSIZE_END);
        root->Add(status_, 0, wxEXPAND | wxALL, FromDIP(12));

        auto *message = new wxFlexGridSizer(2, FromDIP(6), FromDIP(10));
        message->AddGrowableCol(1);
        address_ = Field(message, "OSC address", "/brasscue/diagnostic");
        arguments_ = Field(message, "Arguments, one per line", "s:BrassCue test", wxTE_MULTILINE);
        arguments_->SetToolTip("Use s:text, i:123, f:0.5, T or F");
        arguments_->SetMinSize(FromDIP(wxSize(-1, 62)));
        command_ = Field(message, "MA3 command", "");
        root->Add(message, 0, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(12));
        auto *send = new wxBoxSizer(wxHORIZONTAL);
        send_ = Button(send, "Send OSC message", [this] { Send(false); });
        send_cmd_ = Button(send, "Send MA3 command", [this] { Send(true); });
        root->Add(send, 0, wxTOP | wxLEFT | wxRIGHT, FromDIP(12));

        log_ = new wxTextCtrl(this, wxID_ANY, "", wxDefaultPosition, FromDIP(wxSize(560, 180)),
                              wxTE_READONLY | wxTE_MULTILINE | wxTE_DONTWRAP);
        root->Add(log_, 1, wxEXPAND | wxALL, FromDIP(12));
        auto *close = new wxButton(this, wxID_CANCEL, "Close");
        root->Add(close, 0, wxALIGN_RIGHT | wxBOTTOM | wxRIGHT, FromDIP(12));
        SetSizer(root);
        ApplyDarkTheme(*this);
        Bind(wxEVT_TIMER, [this](wxTimerEvent &) { Poll(); }, timer_.GetId());
        UpdateControls();
        Fit();
        SetMinSize(GetSize());
    }

  private:
    wxTextCtrl *Field(wxFlexGridSizer *grid, const wxString &label, const wxString &value,
                      long style = 0) {
        grid->Add(new wxStaticText(this, wxID_ANY, label), 0, wxALIGN_CENTER_VERTICAL);
        auto *field =
            new wxTextCtrl(this, wxID_ANY, value, wxDefaultPosition, wxDefaultSize, style);
        grid->Add(field, 1, wxEXPAND);
        return field;
    }
    template <class Action>
    wxButton *Button(wxBoxSizer *row, const wxString &label, Action action) {
        auto *button = new wxButton(this, wxID_ANY, label);
        button->Bind(wxEVT_BUTTON, [action](wxCommandEvent &) { action(); });
        row->Add(button, 0, wxRIGHT, FromDIP(8));
        return button;
    }
    Ma3OscSettings ReadSettings() {
        const auto saved = preferences_.Read("/Osc/Settings", "");
        if (saved.empty())
            return {};
        try {
            std::istringstream input(saved.utf8_string());
            Ma3OscSettings result;
            std::string destination_port, local_port, extra;
            if (!(input >> result.destination.ip >> destination_port >> result.local.ip >>
                  local_port >> std::quoted(result.prefix)) ||
                (input >> extra))
                throw std::invalid_argument("Invalid OSC settings record");
            result.destination.port = parse_osc_port(destination_port);
            result.local.port = parse_osc_port(local_port);
            validate_ma3_settings(result);
            return result;
        } catch (const std::exception &) {
            notice_ = "Saved OSC settings are invalid. Loaded loopback defaults";
            return {};
        }
    }
    Ma3OscSettings Settings() const {
        return {{destination_->GetValue().utf8_string(),
                 parse_osc_port(destination_port_->GetValue().utf8_string())},
                {local_->GetValue().utf8_string(),
                 parse_osc_port(local_port_->GetValue().utf8_string())},
                prefix_->GetValue().utf8_string()};
    }
    void Save() {
        try {
            const auto draft = Settings();
            validate_ma3_settings(draft);
            std::ostringstream record;
            record << draft.destination.ip << ' ' << draft.destination.port << ' ' << draft.local.ip
                   << ' ' << draft.local.port << ' ' << std::quoted(draft.prefix);
            if (!preferences_.Write("/Osc/Settings", wxString::FromUTF8(record.str())) ||
                !preferences_.Flush())
                throw std::runtime_error("Unable to save OSC settings");
            notice_ = "Settings saved";
        } catch (const std::exception &error) {
            notice_ = error.what();
        }
        UpdateControls();
    }
    void Toggle() {
        notice_.clear();
        if (session_.listening()) {
            timer_.Stop();
            session_.stop();
        } else {
            try {
                settings_ = Settings();
                session_.start(settings_);
                if (!timer_.Start(100)) {
                    session_.stop();
                    throw std::runtime_error("Unable to start OSC receive timer");
                }
            } catch (const std::exception &error) {
                notice_ = error.what();
            }
        }
        UpdateControls();
    }
    void Send(bool command) {
        notice_.clear();
        try {
            OscMessage message;
            if (command) {
                message = session_.send_command(command_->GetValue().utf8_string());
            } else {
                message.address = address_->GetValue().utf8_string();
                std::istringstream lines(arguments_->GetValue().utf8_string());
                std::string line;
                while (std::getline(lines, line)) {
                    if (message.arguments.size() == kMaxOscArguments)
                        throw std::invalid_argument("Too many OSC arguments");
                    message.arguments.push_back(parse_osc_argument(line));
                }
                session_.send(message);
            }
            Append("TX", settings_.destination, *session_.last_sent(), message);
            RefreshLog();
        } catch (const std::exception &error) {
            notice_ = error.what();
        }
        RefreshStatus();
    }
    void Poll() {
        try {
            bool changed = false;
            session_.poll([&](const OscMessage &message, const OscEndpoint &peer, OscTime time) {
                Append("RX", peer, time, message);
                changed = true;
            });
            if (changed)
                RefreshLog();
            RefreshStatus();
        } catch (const std::exception &error) {
            timer_.Stop();
            session_.stop();
            notice_ = error.what();
            UpdateControls();
        }
    }
    void Append(const char *direction, const OscEndpoint &peer, OscTime time,
                const OscMessage &message) {
        auto body = describe_osc(message);
        if (body.size() > 900)
            body = body.substr(0, 900) + " ...";
        lines_.push_back(describe_osc_time(time) + " " + direction + " " + describe_endpoint(peer) +
                         "  " + body + "\n");
        if (lines_.size() > 100)
            lines_.pop_front();
    }
    void RefreshLog() {
        std::string text;
        for (const auto &line : lines_)
            text += line;
        log_->ChangeValue(wxString::FromUTF8(text));
        log_->ShowPosition(log_->GetLastPosition());
    }
    void RefreshStatus() {
        std::string text = session_.listening() ? "Listening | Sending enabled" : "OSC disabled";
        text += session_.last_sent() ? "\nLast local TX " + describe_osc_time(*session_.last_sent())
                                     : "\nLast local TX —";
        text += session_.last_received()
                    ? " | Last valid RX " + describe_osc_time(*session_.last_received())
                    : " | Last valid RX —";
        if (session_.invalid_received())
            text += " | Invalid RX " + std::to_string(session_.invalid_received());
        if (!notice_.empty())
            text = notice_ + "\n" + text;
        else
            text = "\n" + text;
        const auto label = wxString::FromUTF8(text);
        if (status_->GetLabel() != label) {
            status_->SetLabel(label);
            status_->SetToolTip(label);
            Layout();
        }
    }
    void UpdateControls() {
        const bool active = session_.listening();
        enable_->SetLabel(active ? "Disable OSC" : "Enable OSC");
        for (auto *field : {destination_, destination_port_, local_, local_port_, prefix_})
            field->Enable(!active);
        save_->Enable(!active);
        send_->Enable(session_.sending());
        send_cmd_->Enable(session_.sending());
        RefreshStatus();
    }

    Ma3OscSession session_;
    Ma3OscSettings settings_;
    wxTimer timer_;
    wxConfigBase &preferences_;
    std::deque<std::string> lines_;
    std::string notice_;
    wxTextCtrl *destination_, *destination_port_, *local_, *local_port_, *prefix_;
    wxTextCtrl *address_, *arguments_, *command_, *log_;
    wxStaticText *status_;
    wxButton *enable_, *save_, *send_, *send_cmd_;
};
} // namespace

void ShowOscDiagnostics(wxWindow *parent, wxConfigBase *preferences) {
    wxConfig app_preferences("BrassCue");
    OscDialog dialog(parent, preferences ? *preferences : app_preferences);
    dialog.ShowModal();
}
