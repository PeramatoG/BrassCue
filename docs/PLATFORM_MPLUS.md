# Platform M+ executor control

BrassCue supports Control Change, Note On/Off, and Pitch Bend. The existing
**iMap User Define** setup uses CC40–48 for faders, CC16–23 for encoders and
notes 32–39 for encoder push buttons on channel 1. Verify the controls and
channel on your unit with MIDI Learn. Encoder values 1–7 are clockwise and
65–71 are counterclockwise, with the magnitude representing acceleration.
Note On at velocity zero is a release. The observed **MCP / Mackie**
configuration uses unsigned Pitch Bend for fader position on channels 1–9.

## Setup

1. Follow the [verified OSC loopback setup](MA3_OSC.md) on grandMA3 onPC 2.4.2.2
   with a disposable showfile. Enable OSC explicitly in BrassCue, then close
   the OSC diagnostics dialog. The application keeps its listener and sender.
2. Open **Tools → MIDI executor control**, refresh ports if needed, select
   the Platform M+ input, and click **Connect MIDI**. Move a fader or turn an
   encoder to verify the channel, message type, number and value in the MIDI
   log. Keep the output disconnected for input-only operation. See the [feedback setup](MA3_FEEDBACK.md) to enable and test MIDI output.
3. For each assignment click **New**, then enter its type, channel and, for
   CC/Note, number. Use **Learn fader** for absolute CC or Pitch Bend so a
   touch Note cannot capture the fader assignment. **MIDI Learn** also accepts
   buttons and relative CC encoders. Pitch Bend displays the full input value
   and disables the number field. Set the action, page and executor, then
   click **Apply assignment**. **Save preferences** remembers both port names
   and the assignments. Connection and arming are always explicit.
4. Click **Arm executor control**. Closing this dialog keeps the live session.
   Editing an assignment, learning, disconnecting MIDI or disabling OSC
   disarms routing. Re-arm explicitly after a change.

### Assignment modes

| Mode | Input | MA3 output |
| --- | --- | --- |
| Fader OSC | Absolute CC or Pitch Bend | Float 0–100 by default at `/gma3/Page1/Fader201` |
| Fader command | Absolute CC or Pitch Bend | `FaderMaster Page 1.201 At 50` via `/gma3/cmd`, rounded to a whole percent |
| Go+ on press | Note | `Go+ Page 1.201` via `/gma3/cmd`; repeated down and release generate no additional command |
| Key press/release | Note | Integer 1/0 at `/gma3/DataPool1/Page1/Key201` |
| Encoder directional | Platform M+ relative CC | Ordered repetitions of integer +1 or −1 at `/gma3/Page1/Encoder201` |
| Encoder percent | Platform M+ relative CC | Signed float detents × sensitivity at the same encoder address, clamped to ±100 |
| Disabled | CC, Note or Pitch Bend | Assignment kept without sending |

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

### Device presets

Open **Device presets…**, choose the **Mackie** or **User Define (CC)** preset,
then select a physical control and click **Use control**. This fills the input
fields of a new draft assignment. An input already assigned or reserved as
an output is shown as a conflict. Choose an executor action and target in
the editor before clicking **Apply assignment**.

The Mackie preset provides Pitch Bend inputs and candidate motor outputs on
channels 1–8 for faders 1–8, and channel 9 for the master. Both presets offer
encoder inputs CC16–23 on channel 1. The User Define preset provides fader
inputs CC40–48 on channel 1. Learn any Note buttons you wish to add. The
presets leave motor and touch bindings unset, and output arming is explicit.
In User Define you can independently select CC or Pitch Bend for motor
output. Conventional Mackie touch uses Note 104–112 on channel 1. These
are protocol reference values pending verification on the Platform M+.

Preferences v3 records independent output types, Pitch Bend input and optional
touch Notes. Loading v1 keeps the original input assignments. Loading v2 also
keeps motor outputs as CC and LEDs as Note, including their channel, number
and velocity. Saving writes v3. Ports, OSC and armed states require explicit
activation after restart.

## Motor hardware acceptance

Test each configuration separately on fader 1 with all live output disarmed.
The reported CC-only test used Platform M+ firmware V2.19, iMap V2.19 and
MCP / User Define. BrassCue sent `B0 28 40` locally and the motor stayed
still. The cause remains unconfirmed. The bytes below are protocol
expectations. No Platform M+ motor or touch result has been verified for this
change. No firmware update is required for these procedures.

| Test | Surface mode | Verify input | Configure output | Expected hex at 0% / 25% / 50% / 75% / 100% |
| --- | --- | --- | --- | --- |
| A | MCP / User Define | Ch 1 CC40, raw 0–127 | Control Change, Ch 1, CC40 | `B0 28 00` / `B0 28 20` / `B0 28 40` / `B0 28 5F` / `B0 28 7F` |
| B | MCP / User Define | Ch 1 CC40, raw 0–127 | Pitch Bend, Ch 1 | `E0 00 00` / `E0 00 20` / `E0 00 40` / `E0 7F 5F` / `E0 7F 7F` |
| C | Factory MCP / Mackie | Ch 1 Pitch Bend, raw 0–16383 | Pitch Bend, Ch 1 | `E0 00 00` / `E0 00 20` / `E0 00 40` / `E0 7F 5F` / `E0 7F 7F` |

1. Select the corresponding mode on the controller. For A and B, use the
   existing iMap configuration with Fader 1 set to channel 1, CC40. Close
   iMap before opening BrassCue's MIDI ports. Keep OSC and the Lua publisher
   off for the standalone test.
2. Open **Tools → MIDI executor control**, select the controller input and
   click **Connect MIDI**. Move fader 1 through its range. Confirm the type,
   channel and raw position in **Recent MIDI input**. Click **New** and
   **Learn fader**, then move it again. Create or edit one **Fader OSC**
   assignment for an executor in a disposable show and apply it. Edit that
   assignment between tests if the input identity is unchanged.
3. Open **Feedback binding…** and select the output in the table for the
   current test. Leave touch protection unchecked during the first motor
   isolation test. Connect the controller's dedicated output using **Connect
   MIDI output**. Keep the fader travel clear.
4. Open **Feedback monitor… → Motor diagnostics…**, select the binding and
   verify the output device, channel and resolution. Click **Arm diagnostic**.
   Select 25% and click **Send position**. Compare the displayed hex with
   the table and watch the fader. Give it time to settle, then repeat at 75%
   and, if it moves as expected, at the other positions. Each move requires
   a send. Record the bytes, observed MIDI input and actual physical
   response separately. Disarm and close the diagnostic when finished.
5. Touch and release the fader without moving it. In **Recent MIDI input**,
   look for a consistent Note press and release. A conventional Mackie
   fader-1 press starts with `90 68` and a nonzero velocity. A release
   can be `80 68 vv` or `90 68 00`. Confirm the actual channel and note
   before enabling touch. In the binding editor enable touch protection
   and use **Learn touch sensor** or enter the verified Note. Apply, then
   press and release once to establish the state. Repeat the diagnostic and
   check that Send is disabled while touching the fader. If either Note
   transition is absent, leave touch protection unset.
6. Only after the standalone motor moves, follow the
   [MA3 feedback setup](MA3_FEEDBACK.md#install-and-configure). Confirm the MA3
   row and level, then explicitly arm feedback and executor control.
   Verify that moving the fader by hand updates the executor and that
   motor travel does not generate an unintended OSC update. With verified
   touch protection, change the target while touching and check that motion
   resumes only after release, settling and a fresh executor observation.
   If the standalone fader does not move, retain that test's mode, port and
   hex evidence for diagnosis before proceeding with live feedback.

### Input-only acceptance on hardware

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
