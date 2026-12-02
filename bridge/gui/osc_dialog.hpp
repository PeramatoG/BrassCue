// BrassCue - GPL-3.0. Standalone OSC diagnostics and application preferences.
#pragma once
class wxWindow;
class wxConfigBase;
namespace brasscue {
class Ma3Runtime;
}
void ShowOscDiagnostics(wxWindow *parent, brasscue::Ma3Runtime &runtime,
                        wxConfigBase *preferences = nullptr);
