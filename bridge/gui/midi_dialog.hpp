// BrassCue - GPL-3.0. Platform MIDI diagnostic and assignment editor.
#pragma once
class wxWindow;
namespace brasscue {
class SurfaceRuntime;
}
void ShowMidiExecutorControl(wxWindow *parent, brasscue::SurfaceRuntime &runtime);
