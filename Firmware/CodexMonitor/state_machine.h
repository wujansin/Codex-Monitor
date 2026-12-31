#ifndef CODEX_MONITOR_FIRMWARE_STATE_MACHINE_H
#define CODEX_MONITOR_FIRMWARE_STATE_MACHINE_H

#include <Arduino.h>

void state_machine_init(void);
void state_machine_process(uint32_t now_ms);
void state_machine_note_valid_command(uint32_t now_ms);
bool state_machine_set_state(uint8_t state);
bool state_machine_set_text(uint8_t line, const uint8_t *text, uint8_t length);
void state_machine_clear_display(void);
void state_machine_set_contrast(uint8_t contrast);
void state_machine_set_mute(bool muted);
uint8_t state_machine_get_state(void);
bool state_machine_get_link_up(void);

#endif
