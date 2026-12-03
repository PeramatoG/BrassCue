// BrassCue - GPL-3.0.
#pragma once
#include "../src/midi/executor_mapping.hpp"
class wxWindow;
namespace brasscue {
class SurfaceRuntime;
}
bool EditFeedbackBinding(wxWindow *parent, std::vector<brasscue::ExecutorMapping> &mappings,
                         std::size_t selected, brasscue::SurfaceRuntime &runtime);
void ShowMotorDiagnostics(wxWindow *parent, brasscue::SurfaceRuntime &runtime);
void ShowFeedbackMonitor(wxWindow *parent, brasscue::SurfaceRuntime &runtime);
