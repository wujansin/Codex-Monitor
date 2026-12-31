#ifndef CODEX_MONITOR_FIRMWARE_WS2812_H
#define CODEX_MONITOR_FIRMWARE_WS2812_H

#include <Arduino.h>

void ws2812_init(void);
void ws2812_set_enabled(bool enabled);
void ws2812_update(uint32_t now_ms);
void ws2812_apply_state(uint8_t state, bool reset_timer);
void ws2812_set_manual_rgb(uint8_t index, uint8_t red, uint8_t green,
                           uint8_t blue);
void ws2812_set_manual_all(const uint8_t *rgb, uint8_t pixel_count);
void ws2812_set_manual_effect(uint8_t effect, uint8_t red, uint8_t green,
                              uint8_t blue, uint8_t brightness,
                              uint8_t speed, uint8_t repeat);
void ws2812_set_global_brightness(uint8_t requested);
uint8_t ws2812_get_brightness_effective(void);
uint8_t ws2812_get_effect(void);
bool ws2812_is_manual(void);

#endif
