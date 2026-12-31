#ifndef CODEX_MONITOR_FIRMWARE_BUZZER_H
#define CODEX_MONITOR_FIRMWARE_BUZZER_H

#include <Arduino.h>

void buzzer_init(void);
void buzzer_update(uint32_t now_ms);
void buzzer_cancel(void);
void buzzer_start_pattern(uint8_t pattern, bool automatic);
void buzzer_start_startup(void);
void buzzer_state_changed(uint8_t state);
void buzzer_set_mute(bool muted);
bool buzzer_is_muted(void);
bool buzzer_is_on(void);

#endif
