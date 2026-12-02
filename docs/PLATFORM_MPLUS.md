# Platform M+ executor control

BrassCue uses RtMidi to read the iCON Platform M+ in **iMap User Define** mode.
On MIDI channel 1, the existing setup uses CC40 for fader 1 (absolute 0–127)
and CC16–23 for the eight rotary encoders. Their push buttons use notes
32–39. MIDI Learn reports the channel and note from the current iMap setup. Encoder values 1–7 are clockwise and
65–71 are counterclockwise, with the magnitude representing acceleration.
Note On at velocity zero is a release. Use MIDI Learn to identify additional
faders and buttons for your iMap configuration.

## Setup

1. Follow the [verified OSC loopback setup](MA3_OSC.md) on grandMA3 onPC 2.4.2.2
   with a disposable showfile. Enable OSC explicitly in BrassCue, then close
   the OSC diagnostics dialog. The application keeps its listener and sender.
2. Open **Tools → MIDI executor control**, refresh ports if needed, select
   the Platform M+ input, and click **Connect MIDI**. Move a fader or turn an
   encoder to verify the channel, message type, number and value in the MIDI
   log. Keep the output disconnected for input-only operation. See the [feedback setup](MA3_FEEDBACK.md) to enable and test MIDI output.
3. For each assignment click **New**, then enter its channel/type/number or
   click **MIDI Learn** and move or press the control. Set the action, page
   and executor, then click **Apply assignment**. **Save preferences** retains
   the input name and assignments. Connection and arming are always explicit.
4. Click **Arm executor control**. Closing this dialog keeps the live session.
   Editing an assignment, learning, disconnecting MIDI or disabling OSC
   disarms routing. Re-arm explicitly after a change.

### Assignment modes

| Mode | Input | MA3 output |
| --- | --- | --- |
| Fader OSC | Absolute CC | Float 0–100 by default at `/gma3/Page1/Fader201` |
| Fader command | Absolute CC | `FaderMaster Page 1.201 At 50` via `/gma3/cmd`, rounded to a whole percent |
| Go+ on press | Note | `Go+ Page 1.201` via `/gma3/cmd`; repeated down and release generate no additional command |
| Key press/release | Note | Integer 1/0 at `/gma3/DataPool1/Page1/Key201` |
| Encoder directional | Platform M+ relative CC | Ordered repetitions of integer +1 or −1 at `/gma3/Page1/Encoder201` |
| Encoder percent | Platform M+ relative CC | Signed float detents × sensitivity at the same encoder address, clamped to ±100 |
| Disabled | CC or Note | Assignment kept without sending |

Use MA3's default OSC address names and a **FaderRange** of **100** for the
defaults above. Fader minimum and maximum select the output span. Inversion
reverses a fader or encoder. A positive data pool adds `/DataPoolN` to direct
OSC paths. Pool 0 follows MA3's selected pool. Held keys require an explicit
pool so changing MA3's selected pool during a hold cannot redirect its release.
The command modes use MA3's selected pool.

For **Encoder directional**, assign **EncoderLeft** and **EncoderRight** in
MA3. For **Encoder percent**, assign the general **Encoder** function and
leave EncoderLeft/Right unassigned. MA3 prioritizes directional assignments
when present. BrassCue preserves direction and acceleration. Faders retain
their latest pending value and suppress duplicate wire values. Directional
sends are bounded per tick. Overload disarms routing and clears pending
movement rather than replaying stale actions.

The connection uses a uniquely named MIDI input. Identical names are ambiguous
and rejected on Windows. Device loss disarms control and releases tracked
keys best effort while OSC is available. If Windows reports the port busy,
close competing MIDI applications and refresh the list. MA3 and BrassCue can
communicate solely over OSC for this setup.

### Manual acceptance on hardware

1. Map fader 1 (CC40) to a test executor. Check zero, midpoint and full level.
   Try the command fallback if a direct fader message is unsuitable for the
   show configuration.
2. Learn a note button, assign **Go+ on press**, and check one playback advance
   per press. Separately test a **Key press/release** assignment, including
   MIDI disconnect with the key held.
3. Map encoder 1 (CC16). Turn both ways, then turn faster and reverse
   direction. Check the MA3 behavior matches the configured encoder mode.
4. Close OSC diagnostics while controlling the executor. Reopen it and verify
   the listener remains active and the TX log includes mapped messages.
   Check the RGBW simulator and Art-Net controls remain independent.
5. Restart BrassCue. Confirm assignments are saved and OSC, MIDI and executor
   routing remain inactive until explicitly enabled. Motors and LEDs should
   remain under their existing device behavior throughout the test.

Automated tests use decoded MIDI fixtures and loopback UDP. Physical control,
MA3 executor behavior, and Platform M+ port selection on the user's Windows
installation require the manual procedure. The existing onPC OSC round trip
was verified separately by the user.

## Build dependency

The GUI build uses MIT-licensed RtMidi 6.0.0. For classic Windows vcpkg use
`vcpkg install rtmidi:x64-windows-static-md --classic` along with the existing
wxWidgets packages. Without an installed package, CMake builds the single
RtMidi source from a checksum-pinned archive. Linux GUI builds need ALSA
headers (`libasound2-dev` on Debian/Ubuntu). An offline build can supply the
unpacked source through `FETCHCONTENT_SOURCE_DIR_RTMIDI`. Headless executor
tests exercise the same mapping and OSC runtime without RtMidi or wxWidgets.

[MA3 2.4 OSC advanced examples](https://help.malighting.com/grandMA3/2.4/HTML/osc_advanced_examples.html) · [RtMidi](https://github.com/thestk/rtmidi)
