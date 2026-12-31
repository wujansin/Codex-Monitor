#include "oled.h"

#include "config.h"
#include "oled_zh.h"
#include "protocol.h"

#include <U8g2lib.h>
#include <avr/pgmspace.h>
#include <stdio.h>
#include <string.h>

static U8G2_SSD1306_128X64_NONAME_1_HW_I2C display(U8G2_R0, U8X8_PIN_NONE);
static char detail_text[TEXT_MAX + 1u];
static char time_text[TEXT_MAX + 1u];
static uint8_t current_state = STATE_DISCONNECTED;
static bool link_up = false;
static bool muted = false;
static bool cleared = false;
static bool dirty = true;
static bool initialized = false;
static uint32_t last_second = 0xFFFFFFFFUL;

static void copy_text(char *destination, uint8_t capacity,
                      const uint8_t *source, uint8_t length)
{
    uint8_t i;
    if (destination == NULL || capacity == 0) return;
    if (source == NULL) {
        destination[0] = '\0';
        return;
    }
    if (length >= capacity) length = (uint8_t)(capacity - 1u);
    for (i = 0; i < length; ++i) {
        uint8_t value = source[i];
        destination[i] = (value >= 0x20u && value <= 0x7Eu) ? (char)value : '?';
    }
    destination[length] = '\0';
}

void oled_init(void)
{
    detail_text[0] = '\0';
    time_text[0] = '\0';
    display.setI2CAddress((uint8_t)(OLED_I2C_ADDR << 1));
    display.begin();
    display.setFont(u8g2_font_6x10_tf);
    initialized = true;
    dirty = true;
}

void oled_set_state(uint8_t state)
{
    if (state <= STATE_ABORTED && current_state != state) {
        current_state = state;
        dirty = true;
    }
}

void oled_set_detail(const uint8_t *text, uint8_t length)
{
    char before[sizeof(detail_text)];
    strcpy(before, detail_text);
    copy_text(detail_text, sizeof(detail_text), text, length);
    if (strcmp(before, detail_text) != 0) dirty = true;
}

void oled_set_time(const uint8_t *text, uint8_t length)
{
    char before[sizeof(time_text)];
    strcpy(before, time_text);
    copy_text(time_text, sizeof(time_text), text, length);
    if (strcmp(before, time_text) != 0) dirty = true;
}

void oled_set_link(bool value)
{
    if (link_up != value) {
        link_up = value;
        dirty = true;
    }
}

void oled_set_mute(bool value)
{
    if (muted != value) {
        muted = value;
        dirty = true;
    }
}

void oled_set_cleared(bool value)
{
    if (cleared != value) {
        cleared = value;
        dirty = true;
    }
}

void oled_set_contrast(uint8_t contrast)
{
    if (initialized) {
        display.setContrast(contrast);
        dirty = true;
    }
}

void oled_update(uint32_t now_ms)
{
    char link_text[24];
    uint8_t state = current_state <= STATE_ABORTED ? current_state : (uint8_t)STATE_DISCONNECTED;
    uint32_t second = now_ms / 1000UL;
    if (!initialized || (!dirty && second == last_second)) return;
    last_second = second;
    if (cleared) {
        display.clearDisplay();
        dirty = false;
        return;
    }
    snprintf(link_text, sizeof(link_text), "USB: %s  MUTE: %s",
             link_up ? "ON" : "OFF", muted ? "ON" : "OFF");
    display.firstPage();
    do {
        display.clearBuffer();
        display.drawStr(0, 10, "CODEX MONITOR  V1.1.2");
        display.drawHLine(0, 13, 128);
        for (uint8_t i = 0; i < OLED_ZH_MAX_CHARS; ++i) {
            uint8_t glyph = pgm_read_byte(&oled_zh_states[state][i]);
            if (glyph == 255u) break;
            display.drawXBMP(i * OLED_ZH_ADVANCE, 15, OLED_ZH_SIZE, OLED_ZH_SIZE,
                             oled_zh_glyphs[glyph]);
        }
        display.setFont(u8g2_font_6x10_tf);
        display.drawStr(0, 46, detail_text);
        display.drawStr(0, 56, time_text);
        display.setFont(u8g2_font_5x8_tf);
        display.drawStr(0, 64, link_text);
        display.setFont(u8g2_font_6x10_tf);
    } while (display.nextPage());
    dirty = false;
}
