#ifndef CODEX_MONITOR_FIRMWARE_OLED_H
#define CODEX_MONITOR_FIRMWARE_OLED_H

#include <Arduino.h>

void oled_init(void);
void oled_update(uint32_t now_ms);
void oled_set_state(uint8_t state);
void oled_set_detail(const uint8_t *text, uint8_t length);
void oled_set_time(const uint8_t *text, uint8_t length);
void oled_set_link(bool link_up);
void oled_set_mute(bool muted);
void oled_set_cleared(bool cleared);
void oled_set_contrast(uint8_t contrast);

#endif
