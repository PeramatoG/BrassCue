// BrassCue - GPL-3.0. WinMM RtMidi uses no SysEx headers for our channel-only input.
#pragma once
namespace brasscue {
template <class Input> void configure_channel_only_input(Input &input, bool winmm) {
    // Ignore SysEx, timing and active sensing. Pitch Bend is channel voice data.
    input.ignoreTypes(true, true, true);
    // RtMidi 6.0.0 iterates bufferCount for allocation and teardown. Zero skips the
    // unprepare path that can throw from its noexcept destructor after a driver failure.
    if (winmm)
        input.setBufferSize(1024, 0);
}
} // namespace brasscue
