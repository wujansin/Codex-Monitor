#ifndef CODEX_MONITOR_FIRMWARE_PROTOCOL_H
#define CODEX_MONITOR_FIRMWARE_PROTOCOL_H

#include "config.h"

#include <Arduino.h>

enum CodexCommand {
    CMD_GET_VERSION = 0x01,
    CMD_SET_STATE = 0x02,
    CMD_SET_TEXT = 0x03,
    CMD_SET_LED_RGB = 0x04,
    CMD_SET_BUZZER = 0x05,
    CMD_GET_STATUS = 0x06,
    CMD_CLEAR_DISPLAY = 0x07,
    CMD_SET_LED_BRIGHTNESS = 0x08,
    CMD_HEARTBEAT = 0x09,
    CMD_SET_LED_EFFECT = 0x0A,
    CMD_SET_LED_ALL = 0x0B,
    CMD_SET_OLED_CONTRAST = 0x0C,
    CMD_SET_MUTE = 0x0D,
    CMD_RESPONSE = 0x80
};

enum CodexState {
    STATE_DISCONNECTED = 0x00,
    STATE_READY = 0x01,
    STATE_THINKING = 0x02,
    STATE_CODING = 0x03,
    STATE_TESTING = 0x04,
    STATE_WAIT_APPROVAL = 0x05,
    STATE_COMPLETED = 0x06,
    STATE_ERROR = 0x07,
    STATE_ABORTED = 0x08
};

enum CodexEffect {
    EFFECT_OFF = 0,
    EFFECT_SOLID = 1,
    EFFECT_BLINK = 2,
    EFFECT_BREATHING = 3,
    EFFECT_CHASE = 4,
    EFFECT_RAINBOW = 5,
    EFFECT_ALTERNATE = 6
};

enum CodexBuzzerPattern {
    BEEP_OFF = 0,
    BEEP_SHORT = 1,
    BEEP_DOUBLE = 2,
    BEEP_LONG = 3
};

enum CodexStatus {
    STATUS_OK = 0x00,
    STATUS_ERR_UNKNOWN_CMD = 0x01,
    STATUS_ERR_BAD_LENGTH = 0x02,
    STATUS_ERR_BAD_XOR = 0x03,
    STATUS_ERR_BAD_PARAM = 0x04,
    STATUS_ERR_BUSY = 0x05,
    STATUS_ERR_INTERNAL = 0x06
};

uint8_t protocol_xor63(const uint8_t *packet);
void protocol_init(void);
void protocol_reset_session(void);
void protocol_process_report(const uint8_t *packet);

#endif
