# MA3 executor feedback and Platform M+ motors

BrassCue continues to use one OSC session and one explicitly opened MIDI input
and output. The Lua publisher provides executor coordinates and state on
grandMA3 onPC 2.4.2.2. Native MA3 playback OSC identifies playback objects, which
may be assigned to different executor positions across pages. Keep the Lua
stream as the authority for BrassCue motor/LED feedback.

## Install and configure

1. Use a disposable MA3 show with the [existing loopback setup](MA3_OSC.md).
   Retain separate IN/OUT rows, Preferred IP `127.0.0.0/24`, ports 8000/8001
   and prefix `gma3`. Enable ordinary OSC output for the OUT row.
2. Add a Lua component to a plugin in the MA3 plugin pool and import
   [BrassCueFeedback.lua](../plugins/grandma3/BrassCueFeedback.lua). Set
   `OSC_ROW` to the number of the OUT row. The plugin sends the bare address
   and MA3 adds the configured prefix. Keep the same prefix in BrassCue.
3. Set `WATCH` to the assignments you want to monitor. The starter watches
   executor 201 on the selected pool/current executor page. Set an explicit
   pool/page for fixed routes. For motor rows, set `master = true` and assign
   the executor's MA3 fader function to **Master**. The plugin publishes a
   fader level only when it can identify that function and read the value.
   Test one motor before adding watch entries. The publisher supports up to 32
   distinct watched coordinates.
4. Run the plugin. Invoke it again to stop the existing loop or use MA3's
   plugin stop control. A forced stop is detected by the receiver timeout.
   The plugin uses one in-memory run guard and leaves show objects untouched.
5. In BrassCue, enable OSC and open **Tools → MIDI executor control**. Connect
   the Platform M+ input and output explicitly. Apply a **Fader OSC** or
   **Fader command** assignment using the input learned from the hardware.
   In **Feedback binding…**, check **Enable this verified MIDI output** and
   choose the output type, channel and, for Control Change, CC number.
   Verify one motor in the standalone diagnostic before arming live feedback.
   The [Platform M+ hardware procedure](PLATFORM_MPLUS.md#motor-hardware-acceptance)
   gives three separate input/output configurations and expected bytes.
6. Set page 0 on an assignment to follow MA3's reported page. A mapped
   **Select MA3 page** note sends `Page N` with `N` above zero. The bridge
   waits for a new snapshot of that page before using follow routes or moving
   motors. For fixed routes, use the matching `WATCH` entry. **Save
   preferences** retains the ports and bindings. Activation is always explicit.
7. Open **Feedback monitor…** and wait for a fresh MA3 page and the mapped
   level. **Arm motors** and **Arm LEDs** are independent opt-ins. **Disarm
   outputs** stops new output immediately. The main **Tools → Disarm MIDI
   feedback** action also works with the diagnostics closed. **Resync** invalidates the current
   state and waits for the next scheduled snapshot. Arm executor control in
   the parent dialog too for physical controls to change MA3.

A fader maps the raw input span to the assignment's minimum and maximum with
optional inversion. The motor applies the inverse mapping to the MA3 level
and quantizes to the chosen output range. Control Change is 0–127. Pitch
Bend is an unsigned absolute 0–16383, identified by channel with no message
number. Either input type can drive either motor output type. Direct OSC
preserves the input resolution. Command-based faders round to whole percent.
Identical output positions are suppressed.

The motor echo filter compares normalized positions for 350 ms after a send.
Its tolerance is approximately two CC steps (1.6% of travel), including on
devices that quantize Pitch Bend to fewer effective steps. Mixed CC/Pitch
Bend packets received on the configured output identity are kept out of
executor routing. On the fader's input identity, opposing movement clears
the echo window and pauses feedback for at least 550 ms. Without usable touch
notes, deliberate movement in the motor's direction and delayed or
nonmonotonic hardware echoes can be difficult to classify. Test those cases
on the actual surface before using live motor feedback.

Use **Enable touch protection** and enter a verified Note channel and number,
or use **Learn touch sensor** to capture a Note press. Verify both transitions.
Nonzero Note On presses. Note Off or zero-velocity Note On releases. A touch
Note must be dedicated to one fader. With touch active, BrassCue blocks new
commands to that motor and passes fader movement to armed executor routing.
Release requires the movement settling interval and a newer authoritative row
for the mapped executor. A heartbeat alone does not refresh that row. The next
periodic snapshot can qualify if the level did not change.

After connecting MIDI input or editing mappings, a configured sensor starts
with unknown state. Press and release it before testing. A lost release keeps
the motor inhibited until a valid release arrives. A MIDI input overrun also
invalidates touch state. Device or OSC interruption, publisher timeout or
restart, and MIDI output failure require explicit rearming. Disarming stops
new sends; any movement already accepted by the hardware is controlled by the
device. Page changes wait for coherent state and preserve touch protection.

LED bindings use explicitly supplied note, channel and velocity values.
Verify them with the hardware before arming. Known active/off playback drives
the chosen velocities. A confirmed empty executor uses the off velocity.
Unavailable playback leaves the LED untouched and the monitor reports unknown. There is no default LED mapping.

On timeout, plugin restart, output failure or port loss, feedback disarms.
A page or mapping change discards stale state before a fresh snapshot can
drive output. Editing bindings disarms both executor and feedback routing.
Art-Net and local RGBW remain independent.

## OSC contract

With row prefix `gma3`, addresses start with
`/gma3/brasscue/ma3/feedback/v1/`. The base plugin path omits `gma3`. The bridge
accepts feedback from the configured MA3 destination IPv4, regardless of
the source UDP port. Source matching relies on the configured peer IP. Use
loopback or a trusted network.

Each datagram is an individual OSC message. The common header is
`siii`: generation, positive sequence, current pool, current page.
Generation uses ten epoch-second digits, a hyphen and six counter digits.
Pool, page and executor IDs are integers from 1 through 9999.

| Suffix | Body after common header | Meaning |
| --- | --- | --- |
| `snapshot` | `ii` count/index, then one row | Atomic full state, 1-based row index. An empty snapshot uses count and index zero with no row. |
| `delta` | one row | Updates an existing row at the next sequence. |
| `alive` | empty | Confirms latest sequence and page if unchanged. |
| `stop` | empty | Ends the generation at a new sequence. |

A row is `iiiisfis`: target pool, page, executor, assignment, fader token,
float level, playback, object identity. Assignment is 0 unavailable, 1 empty
or 2 assigned. Token is `FaderMaster` with level 0–100, or `-` with level
−1 when unavailable. Playback is −1 unknown, 0 off, 1 active. Object identity
is an opaque string up to 96 bytes, or `-` when unassigned/unavailable.
An assigned executor may have unknown fader or playback state.

Rows for one snapshot share a sequence and may arrive out of order. The
bridge publishes them together when all arrive. Old sequences and inactive
generations cannot restore earlier state. A detected gap pauses output until
the next full snapshot. The publisher samples at approximately 13 Hz, sends
only changed rows between full snapshots, confirms unchanged state about
every 450 ms, and takes a full snapshot about every 3 seconds. Snapshots and
deltas have per-tick send limits. The receiver considers a 1.5-second
feedback gap stale. Absolute levels are never synthesized from a missing row.

## Controlled hardware acceptance

Start from one binding for fader 1 and keep the physical travel clear. Open
both MIDI ports, establish OSC, run the plugin and check that the monitor
shows a valid MA3 level before arming.

1. In MA3, set the mapped executor to its minimum, midpoint and maximum.
   With a 0–100 span and no inversion, expect 0, 64 and 127 for CC, or 0,
   8192 and 16383 for Pitch Bend.
2. Move the physical fader slowly and then rapidly. Verify MA3 responds and
   the motor echo does not generate another executor movement. Check the
   behaviour when the operator reverses during motor travel.
3. Change the MA3 page with the console, then with a mapped page note.
   Check the output waits for the correct page and compare fixed with
   follow-page bindings. Test an empty executor and a reassigned executor.
4. Stop the plugin, remove MIDI output, then separately unplug MIDI input.
   Check that outputs disarm, the app remains operational, and reconnecting
   requires deliberate selection and arming. Restart the plugin, use
   **Resync**, and check the new level before arming again.
5. Verify the setup restarts with all outputs inactive. Test any verified LED
   mapping separately. Expand to additional motors only after fader 1 passes.

Automated tests use fake MIDI output, loopback OSC and Lua test doubles.
The MA3 Lua API, playback semantics, onPC packet generation and motor behavior
on physical hardware remain to be verified with this PR.

Technical references were reviewed for executor handles, playback calls,
page resolution and delta publishing. The implementation uses original code.
[MA3 OSC guide](https://help.malighting.com/grandMA3/2.4/HTML/remote_inputs_osc.html) ·
[SendOSC](https://help.malighting.com/grandMA3/2.4/HTML/keyword_sendosc.html) ·
[MA3_osc_full_feedback](https://github.com/LuigiPaolo/MA3_osc_full_feedback) ·
[EvoFaderWing](https://github.com/stagehandshawn/EvoFaderWing) ·
[open-gma3-deck](https://github.com/Hano009/open-gma3-deck) ·
[pam-osc](https://github.com/xxpasixx/pam-osc)

## Test one motor without grandMA3

In **MIDI executor control**, connect the input and output and select a fader
assignment. **Feedback binding…** opens the editor for supported fader and button
assignments. Select the motor output type and channel there, with a CC number
for Control Change. In **Feedback monitor… → Motor diagnostics…**, select the
binding and check the output device, message identity and value range. Keep
the fader travel clear and start with OSC disabled.

Click **Arm diagnostic**. BrassCue disarms live motor and LED feedback, releases
any held executor keys and pauses MIDI-to-MA3 routing. The diagnostic expires
after 30 seconds. Enter a raw position within the displayed range, or use the
0%, 25%, 50%, 75% or 100% buttons to fill the field. The percentage shown is
the requested position before each explicit **Send position**. The on-screen
hex bytes confirm local MIDI transmission. The input observation is shown
separately because the device may echo messages over MIDI. Watch the physical
fader to verify movement. Recent movement or a motor send temporarily blocks
another send. A touched or unknown configured sensor blocks any send.
Closing or disarming the diagnostic leaves live feedback disarmed.

If the send control stays disabled, check that both MIDI ports are current,
the selected binding is enabled, and the fader has settled. If a verified
touch sensor is configured, press and release the fader and check the MIDI
input log. A send error disarms the diagnostic. If the bytes look correct
and the motor stays still, record the device mode, output name, exact bytes
and any incoming MIDI. A local send provides no evidence of a firmware issue
or a required handshake.

If Visual Studio reports a first-chance exception while opening the binding
editor, note whether the editor still opens and whether Cancel and Save
complete. In Debug builds, the **Feedback binding** messages identify the last
application stage. Capture the throwing module and call stack if execution stops.
