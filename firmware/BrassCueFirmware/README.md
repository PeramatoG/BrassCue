# BrassCue REV04 firmware

Experimental unified firmware for the classic Arduino Uno (ATmega328P), with the individually bench-tested REV04 wiring. No change to BC1 wire protocol or PC-side software is required for the CLI test.

## Upload with Arduino IDE

1. Check out the firmware branch locally. Keep `BrassCueFirmware.ino` and `input_logic.hpp` together in the folder named `BrassCueFirmware`.
2. Install the Arduino AVR Boards core and the Arduino libraries TM1637 (Avishay Orpaz), Adafruit GFX Library, Adafruit ST7735 and ST7789 Library, and Adafruit BusIO. SPI is included with the AVR core.
3. Close the CLI and Serial Monitor. Open only `BrassCueFirmware.ino` in Arduino IDE; the header is included automatically. Select Arduino Uno and the actual COM port.
4. Verify, record flash and SRAM usage, then Upload. No separate upload of the header is needed. If upload fails with the TFT attached, disconnect USB before isolating J08 and retrying. Reconnect only with power removed.
5. Close Serial Monitor and run `brasscue-bridge.exe --port COM3` (replace COM3 if needed). Do not specify --target during bench testing.

## REV04 signals

| Device | Pins |
| --- | --- |
| GM | A0 |
| R/G/B/W encoders | D2/D3, D4/D5, D6/D7, D8/D12 |
| Buttons | A3/A4/A5 |
| TM1637 | CLK A1, DIO A2 |
| ST7735 | SCK D13, MOSI D11, CS D10, DC D9, RST shared Uno RESET |
| USB serial | D0/D1 reserved |

Use the verified 5 V-compatible display modules only. Check common ground and combined current budget. The TFT is write-only; D12 remains a pull-up encoder input.

## Bench acceptance

- The TM1637 briefly displays 8888 at startup using the library's default timing, then clears. Both displays subsequently reflect received BC1 STATE (TFT backlight can remain lit). Check encoder responsiveness during TM1637 updates; the default timing is slower than the initial experimental timing.
- GM covers 00–99 on the central digits; 100 uses the last three digits. The display follows the software master, including button presets. The physical GM report has a two-unit deadband and explicit endpoint reporting.
- TFT shows an additive, saturated RGB approximation of raw RGBW, independent of GM. It paints one row per loop without a framebuffer.
- Verify all input directions, button press/release, endpoints, stationary fader stability, rapid encoder operation during display updates, reset and USB reconnect. Check combined supply and memory usage. No production-readiness claim until these checks pass.
- Existing CLI does not implement fader pickup or automatic reconnection. Keep network output disabled during validation. No GUI COM integration in this branch.
- The display update is driven by the host; without a new host state after disconnect, the last displayed state can remain visible.

This firmware has not yet been compiled for AVR or validated with all peripherals operating simultaneously.
