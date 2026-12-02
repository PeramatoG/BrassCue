// BrassCue - GPL-3.0.
#pragma once
#include "../src/midi/executor_mapping.hpp"
class wxWindow;
namespace brasscue {
class SurfaceRuntime;
}
bool EditFeedbackBinding(wxWindow *parent, brasscue::ExecutorMapping &mapping);
void ShowFeedbackMonitor(wxWindow *parent, brasscue::SurfaceRuntime &runtime);
