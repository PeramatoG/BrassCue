// BrassCue - GPL-3.0. Edit assignments and monitor the application-owned MIDI session.
#include "midi_dialog.hpp"
#include "../src/midi/surface_runtime.hpp"
#include "dark_theme.hpp"
#include "feedback_dialog.hpp"
#include "midi_preset_dialog.hpp"
#include <algorithm>
#include <stdexcept>
#include <wx/config.h>
#include <wx/spinctrl.h>

namespace {
using namespace brasscue;

class PausePresentation {
  public:
    explicit PausePresentation(wxTimer &timer)
        : timer_(timer), interval_(timer.IsRunning() ? timer.GetInterval() : 0) {
        if (interval_)
            timer_.Stop();
    }
    ~PausePresentation() {
        if (interval_)
            timer_.Start(interval_);
    }

  private:
    wxTimer &timer_;
    int interval_;
};

class MidiDialog final : public wxDialog {
  public:
    MidiDialog(wxWindow *parent, SurfaceRuntime &runtime)
        : wxDialog(parent, wxID_ANY, "MIDI executor control", wxDefaultPosition, wxDefaultSize,
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
          runtime_(runtime), preferences_("BrassCue"), timer_(this) {
        auto *root = new wxBoxSizer(wxVERTICAL);
        auto *ports = new wxFlexGridSizer(2, FromDIP(6), FromDIP(8));
        ports->AddGrowableCol(1);
        input_ = Choice(ports, "MIDI input");
        output_ = Choice(ports, "MIDI output");
        root->Add(ports, 0, wxEXPAND | wxALL, FromDIP(10));

        auto *controls = new wxBoxSizer(wxHORIZONTAL);
        AddButton(controls, "Refresh ports", [this] { RefreshPorts(); });
        connect_ = AddButton(controls, "Connect MIDI", [this] { Connect(); });
        arm_ = AddButton(controls, "Arm executor control", [this] {
            if (runtime_.ma3().router().active())
                runtime_.ma3().disarm();
            else
                runtime_.arm();
        });
        output_connect_ = AddButton(controls, "Connect MIDI output", [this] {
            if (runtime_.output_connected())
                runtime_.disconnect_output();
            else
                runtime_.connect_output(SelectedOutput());
        });
        root->Add(controls, 0, wxLEFT | wxRIGHT, FromDIP(10));

        status_ = new wxStaticText(this, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                                   wxST_ELLIPSIZE_END);
        root->Add(status_, 0, wxEXPAND | wxALL, FromDIP(10));

        auto *body = new wxBoxSizer(wxHORIZONTAL);
        auto *list = new wxBoxSizer(wxVERTICAL);
        list->Add(new wxStaticText(this, wxID_ANY, "Assignments"), 0, wxBOTTOM, FromDIP(5));
        list_ = new wxListBox(this, wxID_ANY, wxDefaultPosition, FromDIP(wxSize(325, 200)));
        list->Add(list_, 1, wxEXPAND);
        list_->Bind(wxEVT_LISTBOX, [this](wxCommandEvent &) {
            if (const auto index = SelectedIndex())
                LoadAssignment(Mappings()[*index]);
            UpdateBindingButton();
        });
        body->Add(list, 1, wxEXPAND | wxRIGHT, FromDIP(12));

        auto *form = new wxFlexGridSizer(2, FromDIP(5), FromDIP(10));
        form->AddGrowableCol(1);
        kind_ = Choice(form, "MIDI type");
        kind_->Append("Control Change");
        kind_->Append("Note");
        kind_->Append("Pitch Bend");
        kind_->SetName("midi-input-kind");
        channel_ = Spin(form, "MIDI channel", 1, 16);
        number_ = Spin(form, "CC or note number", 0, 127);
        number_->SetName("midi-input-number");
        mode_ = Choice(form, "Executor action");
        mode_->SetName("midi-executor-action");
        kind_->Bind(wxEVT_CHOICE, [this](wxCommandEvent &) { UpdateModes(CurrentMode()); });
        pool_ = Spin(form, "Data pool (0 = selected)", 0, 9999);
        page_ = Spin(form, "Page (0 = follow MA3)", 0, 9999);
        executor_ = Spin(form, "Executor", 1, 9999);
        minimum_ = Spin(form, "Fader minimum", 0, 100);
        maximum_ = Spin(form, "Fader maximum", 0, 100);
        sensitivity_ = Spin(form, "Encoder percent per detent", 1, 100);
        invert_ = new wxCheckBox(this, wxID_ANY, "Invert fader / encoder");
        form->AddSpacer(1);
        form->Add(invert_);
        body->Add(form, 0, wxEXPAND);
        root->Add(body, 1, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(10));
        LoadAssignment({});

        auto *editing = new wxBoxSizer(wxHORIZONTAL);
        AddButton(editing, "New", [this] {
            list_->SetSelection(wxNOT_FOUND);
            LoadAssignment({});
        });
        learn_ = AddButton(editing, "MIDI Learn", [this] { Learn(MidiLearn::Any); });
        learn_fader_ = AddButton(editing, "Learn fader", [this] { Learn(MidiLearn::Absolute); });
        AddButton(editing, "Apply assignment", [this] { Apply(); });
        remove_ = AddButton(editing, "Remove", [this] { Remove(); });
        AddButton(editing, "Save preferences", [this] { Save(); });
        root->Add(editing, 0, wxEXPAND | wxALL, FromDIP(10));
        auto *feedback = new wxBoxSizer(wxHORIZONTAL);
        binding_ = AddButton(feedback, "Feedback binding...", [this] { BindFeedback(); });
        AddButton(feedback, "Feedback monitor...", [this] { ShowFeedbackMonitor(this, runtime_); });
        AddButton(feedback, "Device presets...", [this] {
            if (const auto control = SelectPresetControl(this, Mappings())) {
                list_->SetSelection(wxNOT_FOUND);
                LoadAssignment({});
                LoadControl(control->input);
                notice_ = "Preset input loaded. Choose an executor action and target, then apply.";
            }
        });
        root->Add(feedback, 0, wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(10));

        root->Add(new wxStaticText(this, wxID_ANY, "Recent MIDI input"), 0, wxLEFT | wxRIGHT,
                  FromDIP(10));
        log_ = new wxTextCtrl(this, wxID_ANY, "", wxDefaultPosition, FromDIP(wxSize(500, 94)),
                              wxTE_READONLY | wxTE_MULTILINE | wxTE_DONTWRAP);
        root->Add(log_, 0, wxEXPAND | wxALL, FromDIP(10));
        auto *close = new wxButton(this, wxID_CANCEL, "Close");
        root->Add(close, 0, wxALIGN_RIGHT | wxBOTTOM | wxRIGHT, FromDIP(10));

        SetSizer(root);
        ApplyDarkTheme(*this);
        ReadPreferences();
        try {
            RefreshPorts();
        } catch (const std::exception &error) {
            notice_ = error.what();
        }
        Populate();
        Tick();
        Fit();
        SetMinSize(GetSize());
        Bind(
            wxEVT_TIMER,
            [this](wxTimerEvent &) {
                if (timer_.IsRunning())
                    Tick();
            },
            timer_.GetId());
        timer_.Start(125);
    }
    ~MidiDialog() override {
        runtime_.ma3().cancel_learn();
    }

  private:
    wxChoice *Choice(wxFlexGridSizer *grid, const wxString &label) {
        grid->Add(new wxStaticText(this, wxID_ANY, label), 0, wxALIGN_CENTER_VERTICAL);
        auto *choice = new wxChoice(this, wxID_ANY);
        grid->Add(choice, 0, wxEXPAND);
        return choice;
    }
    wxSpinCtrl *Spin(wxFlexGridSizer *grid, const wxString &label, int low, int high) {
        grid->Add(new wxStaticText(this, wxID_ANY, label), 0, wxALIGN_CENTER_VERTICAL);
        auto *spin = new wxSpinCtrl(this, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                                    wxSP_ARROW_KEYS, low, high, low);
        grid->Add(spin, 0, wxEXPAND);
        return spin;
    }
    template <class Action> wxButton *AddButton(wxBoxSizer *row, const char *label, Action action) {
        auto *button = new wxButton(this, wxID_ANY, label);
        button->Bind(wxEVT_BUTTON, [this, action](wxCommandEvent &) {
            notice_.clear();
            try {
                action();
            } catch (const std::exception &error) {
                notice_ = error.what();
            }
            Tick();
        });
        row->Add(button, 0, wxRIGHT, FromDIP(6));
        return button;
    }
    const std::vector<ExecutorMapping> &Mappings() const {
        return runtime_.ma3().router().mappings();
    }
    void ReadPreferences() {
        try {
            const auto saved = preferences_.Read("/Executor/Settings", "");
            if (saved.empty())
                return;
            auto prefs = parse_executor_preferences(saved.utf8_string());
            preferred_ = std::move(prefs.input);
            preferred_output_ = std::move(prefs.output);
            if (!runtime_.ma3().configured())
                runtime_.configure(std::move(prefs.mappings));
        } catch (const std::exception &error) {
            notice_ = error.what();
        }
    }
    void Save() {
        const auto record = serialize_executor_preferences(
            {SelectedInput().empty() ? preferred_ : SelectedInput(), Mappings(),
             SelectedOutput().empty() ? preferred_output_ : SelectedOutput()});
        if (!preferences_.Write("/Executor/Settings", wxString::FromUTF8(record)) ||
            !preferences_.Flush())
            throw std::runtime_error("Unable to save executor preferences");
        if (!SelectedInput().empty())
            preferred_ = SelectedInput();
        if (!SelectedOutput().empty())
            preferred_output_ = SelectedOutput();
        notice_ = "Preferences saved";
    }
    std::string SelectedInput() const {
        const int index = input_->GetSelection();
        return index == wxNOT_FOUND ? std::string{} : inputs_.at(static_cast<unsigned>(index));
    }
    std::string SelectedOutput() const {
        const int index = output_->GetSelection();
        return index == wxNOT_FOUND ? std::string{} : outputs_.at(static_cast<unsigned>(index));
    }
    void RefreshPorts() {
        const auto selected = runtime_.connected() ? runtime_.device() : SelectedInput();
        const auto selected_output =
            runtime_.output_connected() ? runtime_.output_device() : SelectedOutput();
        auto ports = runtime_.ports();
        inputs_ = std::move(ports.inputs);
        outputs_ = std::move(ports.outputs);
        input_->Clear();
        output_->Clear();
        for (const auto &name : inputs_)
            input_->Append(wxString::FromUTF8(name));
        for (const auto &name : outputs_)
            output_->Append(wxString::FromUTF8(name));
        const auto &wanted_output = selected_output.empty() ? preferred_output_ : selected_output;
        const auto found_output = std::find(outputs_.begin(), outputs_.end(), wanted_output);
        if (found_output != outputs_.end() &&
            std::count(outputs_.begin(), outputs_.end(), wanted_output) == 1)
            output_->SetSelection(static_cast<int>(found_output - outputs_.begin()));
        const auto &wanted = selected.empty() ? preferred_ : selected;
        const auto found = std::find(inputs_.begin(), inputs_.end(), wanted);
        if (found != inputs_.end() && std::count(inputs_.begin(), inputs_.end(), wanted) == 1)
            input_->SetSelection(static_cast<int>(found - inputs_.begin()));
        if (!wanted.empty() && input_->GetSelection() == wxNOT_FOUND)
            notice_ = "Saved MIDI input is unavailable or ambiguous. Select an input explicitly";
        if (!ports.output_error.empty())
            notice_ = ports.output_error;
    }
    void Connect() {
        if (runtime_.connected())
            runtime_.disconnect();
        else
            runtime_.connect(SelectedInput());
    }
    void Learn(MidiLearn filter) {
        const auto &ma3 = runtime_.ma3();
        if (ma3.learning() && ma3.learning_absolute() == (filter == MidiLearn::Absolute))
            runtime_.ma3().cancel_learn();
        else
            runtime_.learn(filter);
    }
    MidiKind InputKind() const {
        return static_cast<MidiKind>(kind_->GetSelection());
    }
    ExecutorMode CurrentMode() const {
        const auto selected = mode_->GetSelection();
        return selected == wxNOT_FOUND ? ExecutorMode::Disabled : actions_[selected];
    }
    void UpdateModes(ExecutorMode preferred) {
        number_->Enable(InputKind() != MidiKind::PitchBend);
        mode_->Clear();
        actions_.clear();
        for (unsigned i = 0; i <= static_cast<unsigned>(ExecutorMode::Page); ++i) {
            const auto action = static_cast<ExecutorMode>(i);
            if (supports_executor_mode(InputKind(), action)) {
                actions_.push_back(action);
                mode_->Append(executor_mode_name(action));
            }
        }
        auto found = std::find(actions_.begin(), actions_.end(), preferred);
        mode_->SetSelection(found == actions_.end() ? 0
                                                    : static_cast<int>(found - actions_.begin()));
    }
    void LoadControl(const MidiControl &control) {
        kind_->SetSelection(static_cast<int>(control.kind));
        channel_->SetValue(control.channel);
        number_->SetValue(control.number);
        UpdateModes(CurrentMode());
    }
    void LoadAssignment(const ExecutorMapping &entry) {
        LoadControl(entry.control);
        UpdateModes(entry.mode);
        pool_->SetValue(entry.target.pool);
        page_->SetValue(entry.target.page);
        executor_->SetValue(entry.target.executor);
        minimum_->SetValue(entry.minimum);
        maximum_->SetValue(entry.maximum);
        sensitivity_->SetValue(entry.sensitivity);
        invert_->SetValue(entry.invert);
    }
    std::optional<std::size_t> SelectedIndex() const {
        const auto selected = list_->GetSelection();
        if (selected < 0 || static_cast<std::size_t>(selected) >= Mappings().size() ||
            static_cast<unsigned>(selected) >= list_->GetCount())
            return std::nullopt;
        return static_cast<std::size_t>(selected);
    }
    bool CanEditFeedback() const {
        const auto index = SelectedIndex();
        if (!index)
            return false;
        const auto &map = Mappings()[*index];
        return supports_feedback(map.mode) &&
               (!is_motor_mode(map.mode) || map.minimum < map.maximum);
    }
    void UpdateBindingButton() {
        binding_->Enable(CanEditFeedback());
        remove_->Enable(SelectedIndex().has_value());
    }
    void BindFeedback() {
        if (!CanEditFeedback()) {
            notice_ = "Select a supported fader or button assignment";
            return;
        }
        const auto selected = *SelectedIndex();
        const auto original = Mappings();
        auto maps = original;
        PausePresentation paused(timer_);
        wxLogDebug("Feedback binding: selected assignment %zu", selected);
        if (!EditFeedbackBinding(this, maps, selected, runtime_) ||
            maps[selected].feedback == original[selected].feedback)
            return;
        if (SelectedIndex() != selected || serialize_executor_preferences({"", Mappings(), ""}) !=
                                               serialize_executor_preferences({"", original, ""})) {
            notice_ = "Assignments changed during editing. Reopen the binding editor";
            return;
        }
        wxLogDebug("Feedback binding: committing assignment %zu", selected);
        runtime_.configure(std::move(maps));
        Populate(static_cast<int>(selected));
    }
    void Populate(int selected = wxNOT_FOUND) {
        list_->Clear();
        for (const auto &entry : Mappings())
            list_->Append(wxString::FromUTF8(
                describe_control(entry.control) + " | " + executor_mode_name(entry.mode) + " | " +
                (entry.target.page ? std::to_string(entry.target.page) : "Follow") + "." +
                std::to_string(entry.target.executor) + (entry.feedback ? " | Feedback" : "")));
        list_->SetSelection(selected);
    }
    void Apply() {
        ExecutorMapping entry{
            {InputKind(), unsigned(channel_->GetValue()),
             InputKind() == MidiKind::PitchBend ? 0u : unsigned(number_->GetValue())},
            CurrentMode(),
            {unsigned(pool_->GetValue()), unsigned(page_->GetValue()),
             unsigned(executor_->GetValue())},
            invert_->GetValue(),
            unsigned(minimum_->GetValue()),
            unsigned(maximum_->GetValue()),
            unsigned(sensitivity_->GetValue())};
        auto assignments = Mappings();
        auto selected = list_->GetSelection();
        if (!SelectedIndex()) {
            selected = static_cast<int>(assignments.size());
            assignments.push_back(entry);
        } else {
            auto &previous = assignments.at(static_cast<unsigned>(selected));
            if ((is_motor_mode(previous.mode) && is_motor_mode(entry.mode)) ||
                (supports_feedback(previous.mode) && supports_feedback(entry.mode) &&
                 previous.control.kind == MidiKind::Note && entry.control.kind == MidiKind::Note))
                entry.feedback = previous.feedback;
            previous = entry;
        }
        if (const auto *error = mapping_validation_error(assignments)) {
            notice_ = error;
            return;
        }
        runtime_.configure(std::move(assignments));
        Populate(selected);
    }
    void Remove() {
        const auto selected = SelectedIndex();
        if (!selected)
            return;
        auto assignments = Mappings();
        assignments.erase(assignments.begin() + *selected);
        runtime_.configure(std::move(assignments));
        Populate();
        LoadAssignment({});
    }
    void Tick() {
        if (const auto learned = runtime_.ma3().take_learned()) {
            LoadControl(learned->control);
            notice_ = "Learned " + describe_control(learned->control) + " | Value " +
                      std::to_string(learned->value);
        }
        if (revision_ != runtime_.log_revision()) {
            revision_ = runtime_.log_revision();
            log_->ChangeValue(wxString::FromUTF8(runtime_.log()));
            log_->ShowPosition(log_->GetLastPosition());
        }
        const auto &ma3 = runtime_.ma3();
        const bool connected = runtime_.connected(), armed = ma3.router().active();
        const bool osc = ma3.osc().listening();
        SetLabel(connect_, connected ? "Disconnect MIDI" : "Connect MIDI");
        SetLabel(arm_, armed ? "Disarm executor control" : "Arm executor control");
        SetLabel(learn_,
                 ma3.learning() && !ma3.learning_absolute() ? "Cancel Learn" : "MIDI Learn");
        SetLabel(learn_fader_, ma3.learning_absolute() ? "Cancel fader learn" : "Learn fader");
        input_->Enable(!connected);
        output_->Enable(!runtime_.output_connected());
        SetLabel(output_connect_,
                 runtime_.output_connected() ? "Disconnect MIDI output" : "Connect MIDI output");
        learn_->Enable(connected);
        learn_fader_->Enable(connected);
        arm_->Enable(connected && osc);
        UpdateBindingButton();
        auto status = (connected ? "MIDI: " + runtime_.device() : "MIDI disconnected") +
                      std::string(osc ? " | OSC listening / sending" : " | OSC disabled") +
                      (armed ? " | Executor control armed" : " | Executor control inactive");
        if (ma3.learning())
            status += ma3.learning_absolute() ? "\nMove the fader to learn CC or Pitch Bend"
                                              : "\nMove a control or press a button to learn it";
        else {
            const auto &notice = !notice_.empty()
                                     ? notice_
                                     : (!runtime_.error().empty() ? runtime_.error() : ma3.error());
            status += "\n" + notice;
        }
        const auto label = wxString::FromUTF8(status);
        if (status_->GetLabel() != label) {
            status_->SetLabel(label);
            status_->SetToolTip(label);
            Layout();
        }
    }
    static void SetLabel(wxButton *button, const wxString &label) {
        if (button->GetLabel() != label)
            button->SetLabel(label);
    }

    SurfaceRuntime &runtime_;
    wxConfig preferences_;
    wxTimer timer_;
    std::vector<std::string> inputs_, outputs_;
    std::vector<ExecutorMode> actions_;
    std::string preferred_, preferred_output_, notice_;
    std::uint64_t revision_ = 0;
    wxChoice *input_, *output_, *kind_, *mode_;
    wxSpinCtrl *channel_, *number_, *pool_, *page_, *executor_, *minimum_, *maximum_, *sensitivity_;
    wxCheckBox *invert_;
    wxListBox *list_;
    wxTextCtrl *log_;
    wxStaticText *status_;
    wxButton *connect_, *output_connect_, *arm_, *learn_, *learn_fader_, *remove_, *binding_;
};
} // namespace

void ShowMidiExecutorControl(wxWindow *parent, brasscue::SurfaceRuntime &runtime) {
    MidiDialog dialog(parent, runtime);
    dialog.ShowModal();
}
