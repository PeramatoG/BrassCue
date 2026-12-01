# grandMA3 OSC diagnostics

Open **Tools → OSC diagnostics** in BrassCue. The dialog owns the OSC session.
Click **Save settings** to retain the destination IPv4/port, listening IPv4/port
and prefix in BrassCue's application preferences. Opening or reopening the
dialog starts with OSC disabled. **Enable OSC** opens the UDP endpoints and
**Disable OSC** releases them so settings can be edited. Closing the dialog
also releases both sockets. Art-Net has its own controls and lifetime.

The display reports listening and sending availability, the last local send and
last valid receive, and the number of rejected datagrams. The log shows UTC time,
TX or RX direction, the destination or sender, OSC address, and argument types
and values. It retains the latest 100 messages and abbreviates long log entries.
A local send confirms only that the operating system accepted a UDP datagram.
Use the MA3 command line or System Monitor to confirm MA3 processed it.

Use an explicit OSC address and enter one argument per line. Use `s:hello`
(or `s:` for an empty string), `i:-42`, `f:0.5`, `T` or `F`. Leave the
argument field empty for zero arguments. The ordinary send button uses the exact
address. The MA3 command button sends one string to `/<prefix>/cmd`, or
`/cmd` when the prefix is empty. The prefix is a single address segment.
The receiver accepts concrete OSC addresses and standalone packets with up to
64 arguments and 4096 bytes. It drops bundles, unsupported types and malformed
packets. Received strings are displayed as diagnostic data.

## grandMA3 onPC 2.4.2.2 loopback procedure

Use a disposable showfile. In **Menu → In & Out → OSC**, add separate incoming
and outgoing rows. Set **Mode** to **UDP** on both rows. For a fresh list the
rows below are 1 and 2. Use the actual outgoing row number when invoking
`SendOSC`.

| Setting | Row 1, incoming to MA3 | Row 2, outgoing to BrassCue |
| --- | --- | --- |
| Destination IP | `127.0.0.1` | `127.0.0.1` |
| Port | `8000` | `8001` |
| Prefix | `gma3` | `gma3` |
| Receive | Yes | No |
| Receive Command | Yes | No |
| Send | No | Yes |
| Send Command | No | No |

Enable global **Enable Input** and **Enable Output**. Set **Interface** and
**Preferred IP** to the options appropriate for localhost in the installed
version. Use **EchoInput** and **EchoOutput** for System Monitor visibility.
**Send Command** forwards ordinary command-line activity independently of
manual `SendOSC`. Leave it off for this diagnostic to avoid extra traffic.

Use destination `127.0.0.1:8000`, listener `127.0.0.1:8001` and prefix
`gma3` in BrassCue. Close any previous receiver for port 8001 before enabling.
BrassCue binds its listener exclusively and lets the OS assign a separate
source port to the sending socket. If Windows reports a port conflict, check
which process owns each port, including MA3. Keep MA3's receive and send rows
separate. If the interface change appears unapplied, try reactivating global
OSC Input and Output or restarting onPC, then recheck the port owners. MA
Lighting documents the interface and row settings. The exact Windows loopback
binding behavior of onPC 2.4.2.2 remains to be verified on an installation.

1. **BrassCue to MA3.** Enter `Echo "BrassCue OSC test"` in **MA3 command**
   and click **Send MA3 command**. Check Command Line History or System
   Monitor in MA3 for the echoed text. This command changes no show data.
2. **MA3 to BrassCue.** In MA3, run
   `SendOSC 2 "/brasscue/diagnostic,s,MA3 loopback test"`.
   MA3 adds the configured row prefix. In BrassCue, check for RX at
   `/gma3/brasscue/diagnostic`, the string `MA3 loopback test`, a timestamp
   and the local sender endpoint. The actual MA3 source port is part of the test.
3. **Both directions.** Leave the same BrassCue session enabled and repeat
   both sends. Check that each manual send produces the expected TX/RX entry,
   the interface remains responsive, and both endpoints can be reopened after
   disabling OSC.

Reference [MA3 2.4 OSC setup](https://help.malighting.com/grandMA3/2.4/HTML/remote_inputs_osc.html),
[SendOSC](https://help.malighting.com/grandMA3/2.4/HTML/keyword_sendosc.html),
[Echo](https://help.malighting.com/grandMA3/2.4/HTML/keyword_echo.html)
and [Interfaces and IP](https://help.malighting.com/grandMA3/2.4/HTML/network_interface.html).

## Headless diagnostics

The `brasscue-osc` executable builds without wxWidgets. Example loopback
commands (run the listener in a separate terminal and stop it with Ctrl+C).

```text
brasscue-osc listen 127.0.0.1 8001 /brasscue/diagnostic
brasscue-osc send 127.0.0.1 8001 /brasscue/diagnostic s:hello i:3 f:0.25 T F
brasscue-osc cmd 127.0.0.1 8000 gma3 'Echo "BrassCue OSC test"'
```

The last example uses POSIX shell quoting. In Windows, use the quoting rules
of the shell in use, or enter the unescaped command in the dialog.

## Dependency and validation

The OSC codec uses MIT-licensed oscpack 1.1.0, which provides the binary
encoding and supported argument types. BrassCue validates packet sizes, string
padding, addresses and allowed tags before calling the decoder. CMake prefers
installed oscpack (on Windows, `vcpkg install oscpack:x64-windows-static-md --classic`).
Without an installed package, CMake fetches the same hash-pinned release and
builds only its codec sources. For offline builds, supply an extracted copy
with `FETCHCONTENT_SOURCE_DIR_OSCPACK`.

Automated tests exercise byte layout, malformed and oversized packets, both
loopback directions, source and destination ports, port conflicts, lifecycle,
MA3 command addressing and receive filtering. They use independent datagram
fixtures and require no MA3 installation. The manual onPC procedure above is
pending.

[oscpack vcpkg package](https://vcpkg.io/en/package/oscpack.html)
