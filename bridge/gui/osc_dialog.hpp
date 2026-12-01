// BrassCue - GPL-3.0. Standalone OSC diagnostics and application preferences.
#pragma once
class wxWindow;
class wxConfigBase;
void ShowOscDiagnostics(wxWindow *parent, wxConfigBase *preferences = nullptr);
