// BrassCue REV04 - unified bench firmware, BC1 protocol.
#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <TM1637Display.h>
#include "input_logic.hpp"

namespace {
struct EncoderPins { uint8_t a; uint8_t b; };

constexpr EncoderPins kEncoderPins[4] = {
    {2, 3}, {4, 5}, {6, 7}, {8, 12}
};
constexpr uint8_t kButtonPins[3] = {A3, A4, A5};
constexpr uint8_t kGrandmasterPin = A0;
constexpr uint8_t kGmDeadband = 2;
constexpr uint8_t kTftRows = 1;
// Use the library's default timing, verified in the standalone bench sketch.
TM1637Display digits(A1, A2);
Adafruit_ST7735 tft(10, 9, -1); // Hardware SPI; shared Arduino RESET.

brasscue::QuadratureEncoder encoders[4];
brasscue::ButtonDebouncer buttons[3];
brasscue::GrandmasterFilter grandmaster;
uint8_t last_master = 255;
bool first_master = true;
uint32_t last_fader_poll = 0;
char rx_line[64]{};
uint8_t rx_length = 0;
bool rx_overflow = false;
uint8_t host_rgbw[4] = {0, 0, 0, 0};
uint8_t host_master = 255;
bool have_host_state = false;
int16_t shown_percent = -1;
uint32_t last_digits_update = 0;
uint16_t painted_color = ST77XX_BLACK;
uint16_t frame_color = ST77XX_BLACK;
uint8_t next_row = 128;

uint8_t add_white(uint8_t channel, uint8_t white) {
    const uint16_t sum = uint16_t(channel) + white;
    return sum > 255u ? 255u : uint8_t(sum);
}

uint16_t target_color() {
    // Approximate RGBW on an RGB-only panel; independent of GM.
    return tft.color565(add_white(host_rgbw[0], host_rgbw[3]),
                        add_white(host_rgbw[1], host_rgbw[3]),
                        add_white(host_rgbw[2], host_rgbw[3]));
}

uint8_t gm_percent() {
    if (host_master == 255) return 100;
    const uint8_t p = uint8_t((uint16_t(host_master) * 100u + 127u) / 255u);
    return p > 99 ? 99 : p;
}

void update_digits(uint32_t now) {
    if (!have_host_state || uint32_t(now - last_digits_update) < 50u) return;
    const uint8_t percent = gm_percent();
    if (shown_percent == percent) return;
    uint8_t segments[4] = {0, 0, 0, 0};
    if (percent == 100) {
        segments[1] = digits.encodeDigit(1);
        segments[2] = digits.encodeDigit(0);
        segments[3] = digits.encodeDigit(0);
    } else {
        segments[1] = digits.encodeDigit(percent / 10);
        segments[2] = digits.encodeDigit(percent % 10);
    }
    digits.setSegments(segments);
    shown_percent = percent;
    last_digits_update = now;
}

void update_tft() {
    if (!have_host_state) return;
    // Finish each paint, then coalesce to the latest color. No framebuffer.
    if (next_row == 128) {
        const uint16_t desired = target_color();
        if (desired == painted_color) return;
        frame_color = desired;
        next_row = 0;
    }
    tft.fillRect(0, next_row, 128, kTftRows, frame_color);
    next_row += kTftRows;
    if (next_row == 128) painted_color = frame_color;
}

void report_encoder(uint8_t index, int8_t delta) {
    Serial.print(F("BC1 ENC "));
    Serial.print(index);
    Serial.print(' ');
    Serial.println(delta);
}

void report_button(uint8_t index, int8_t delta) {
    Serial.print(F("BC1 BTN "));
    Serial.print(index);
    Serial.print(delta > 0 ? F(" 1") : F(" 0"));
    Serial.println();
}
}

bool parse_decimal(const char*& ptr, uint8_t& out) {
    if (*ptr < '0' || *ptr > '9') return false;
    uint16_t value = 0;
    while (*ptr >= '0' && *ptr <= '9') {
        value = uint16_t(value * 10u + uint8_t(*ptr - '0'));
        if (value > 255u) return false;
        ++ptr;
    }
    out = uint8_t(value);
    return true;
}

void handle_command(const char* line) {
    if (strcmp(line, "BC1 HELLO") == 0) {
        Serial.println(F("BC1 READY"));
        return;
    }
    if (strncmp(line, "BC1 STATE ", 10) != 0) return;
    const char* p = line + 10;
    uint8_t fields[5];
    for (uint8_t i = 0; i < 5; ++i) {
        if (!parse_decimal(p, fields[i])) return;
        if (i != 4) {
            if (*p != ' ') return;
            ++p;
        }
    }
    if (*p != '\0') return;
    for (uint8_t i = 0; i < 4; ++i) host_rgbw[i] = fields[i];
    host_master = fields[4];
    have_host_state = true;
    // Acknowledge acceptance of a complete, valid state, not completion of painting.
    Serial.println(F("BC1 ACK STATE"));
}

void poll_serial() {
    // Bound per-loop work so encoder scan is not starved by UART traffic.
    for (uint8_t i = 0; i < 24 && Serial.available() > 0; ++i) {
        const char ch = char(Serial.read());
        if (ch == '\r') continue;
        if (ch == '\n') {
            if (!rx_overflow && rx_length > 0) {
                rx_line[rx_length] = '\0';
                handle_command(rx_line);
            }
            rx_length = 0;
            rx_overflow = false;
        } else if (!rx_overflow) {
            if (ch < 32 || ch > 126 || rx_length >= sizeof(rx_line) - 1) {
                rx_length = 0;
                rx_overflow = true;
            } else {
                rx_line[rx_length++] = ch;
            }
        }
    }
}

void setup() {
    // Complete blocking display initialization before announcing READY.
    Serial.begin(115200);
    tft.initR(INITR_144GREENTAB);
    tft.setRotation(0);
    tft.fillScreen(ST77XX_BLACK);
    // Brief visual self-test before READY, independent of host STATE.
    digits.setBrightness(2);
    const uint8_t test_segments[4] = {0x7F, 0x7F, 0x7F, 0x7F};
    digits.setSegments(test_segments);
    delay(500);
    digits.clear();
    // D12 is the white encoder input; TFT is write-only.
    // Configure the input pull-ups after hardware SPI initialization.
    for (uint8_t i = 0; i < 4; ++i) {
        pinMode(kEncoderPins[i].a, INPUT_PULLUP);
        pinMode(kEncoderPins[i].b, INPUT_PULLUP);
        (void)encoders[i].sample(digitalRead(kEncoderPins[i].a) == HIGH,
                                 digitalRead(kEncoderPins[i].b) == HIGH);
    }
    for (uint8_t i = 0; i < 3; ++i) {
        pinMode(kButtonPins[i], INPUT_PULLUP);
        (void)buttons[i].sample(digitalRead(kButtonPins[i]) == LOW, millis());
    }
    pinMode(kGrandmasterPin, INPUT);
    Serial.println(F("BC1 READY"));
}

void poll_inputs() {
    for (uint8_t i = 0; i < 4; ++i) {
        const int8_t delta = encoders[i].sample(digitalRead(kEncoderPins[i].a) == HIGH,
                                                  digitalRead(kEncoderPins[i].b) == HIGH);
        if (delta != 0) report_encoder(i, delta);
    }

    const uint32_t now = millis();
    for (uint8_t i = 0; i < 3; ++i) {
        const int8_t delta = buttons[i].sample(digitalRead(kButtonPins[i]) == LOW, now);
        if (delta != 0) report_button(i, delta);
    }

    if (uint32_t(now - last_fader_poll) >= 5u) {
        last_fader_poll = now;
        const uint8_t master = grandmaster.sample(analogRead(kGrandmasterPin));
        const int16_t difference = int16_t(master) - int16_t(last_master);
        const bool endpoint = (master == 0 || master == 255) && master != last_master;
        if (first_master || endpoint || difference >= kGmDeadband ||
            difference <= -int16_t(kGmDeadband)) {
            Serial.print(F("BC1 GM "));
            Serial.println(master);
            last_master = master;
            first_master = false;
        }
    }
}

void loop() {
    poll_inputs();
    poll_serial();
    poll_inputs();
    update_digits(millis());
    poll_inputs();
    update_tft();
}
