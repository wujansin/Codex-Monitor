#ifndef CODEX_MONITOR_PROTOCOL_H
#define CODEX_MONITOR_PROTOCOL_H

#include "config.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum CodexCommand {
    CODEX_CMD_GET_VERSION = 0x01,
    CODEX_CMD_SET_STATE = 0x02,
    CODEX_CMD_SET_TEXT = 0x03,
    CODEX_CMD_SET_LED_RGB = 0x04,
    CODEX_CMD_SET_BUZZER = 0x05,
    CODEX_CMD_GET_STATUS = 0x06,
    CODEX_CMD_CLEAR_DISPLAY = 0x07,
    CODEX_CMD_SET_LED_BRIGHTNESS = 0x08,
    CODEX_CMD_HEARTBEAT = 0x09,
    CODEX_CMD_SET_LED_EFFECT = 0x0A,
    CODEX_CMD_SET_LED_ALL = 0x0B,
    CODEX_CMD_SET_OLED_CONTRAST = 0x0C,
    CODEX_CMD_SET_MUTE = 0x0D,
    CODEX_CMD_RESPONSE = 0x80
};

enum CodexState {
    CODEX_STATE_DISCONNECTED = 0x00,
    CODEX_STATE_READY = 0x01,
    CODEX_STATE_THINKING = 0x02,
    CODEX_STATE_CODING = 0x03,
    CODEX_STATE_TESTING = 0x04,
    CODEX_STATE_WAIT_APPROVAL = 0x05,
    CODEX_STATE_COMPLETED = 0x06,
    CODEX_STATE_ERROR = 0x07,
    CODEX_STATE_ABORTED = 0x08
};

enum CodexLedEffect {
    CODEX_EFFECT_OFF = 0,
    CODEX_EFFECT_SOLID = 1,
    CODEX_EFFECT_BLINK = 2,
    CODEX_EFFECT_BREATHING = 3,
    CODEX_EFFECT_CHASE = 4,
    CODEX_EFFECT_RAINBOW = 5,
    CODEX_EFFECT_ALTERNATE = 6
};

enum CodexBuzzerPattern {
    CODEX_BEEP_OFF = 0,
    CODEX_BEEP_SHORT = 1,
    CODEX_BEEP_DOUBLE = 2,
    CODEX_BEEP_LONG = 3
};

enum CodexStatus {
    CODEX_STATUS_OK = 0x00,
    CODEX_STATUS_ERR_UNKNOWN_CMD = 0x01,
    CODEX_STATUS_ERR_BAD_LENGTH = 0x02,
    CODEX_STATUS_ERR_BAD_XOR = 0x03,
    CODEX_STATUS_ERR_BAD_PARAM = 0x04,
    CODEX_STATUS_ERR_BUSY = 0x05,
    CODEX_STATUS_ERR_INTERNAL = 0x06
};

typedef struct CodexPacket {
    uint8_t bytes[CODEX_REPORT_SIZE];
} CodexPacket;

typedef struct CodexResponse {
    uint8_t original_command;
    uint8_t status;
    uint8_t result[CODEX_REPORT_DATA_SIZE - 2u];
    uint8_t result_length;
} CodexResponse;

uint8_t protocol_xor63(const uint8_t *bytes);
bool protocol_make_request(uint8_t command, uint8_t sequence,
                           const uint8_t *data, uint8_t data_length,
                           CodexPacket *out_packet);
bool protocol_make_set_text(uint8_t sequence, uint8_t line,
                            const char *ascii_text, CodexPacket *out_packet,
                            uint8_t *out_text_length);
bool protocol_validate_packet(const uint8_t *bytes, size_t length,
                              uint8_t *out_error_status);
bool protocol_build_response(uint8_t sequence, uint8_t original_command,
                             uint8_t status, const uint8_t *result,
                             uint8_t result_length, CodexPacket *out_packet);
bool protocol_decode_response(const uint8_t *bytes, size_t length,
                              uint8_t expected_sequence,
                              uint8_t expected_command,
                              CodexResponse *out_response);

const char *protocol_command_name(uint8_t command);
const char *protocol_state_name(uint8_t state);
const char *protocol_effect_name(uint8_t effect);
const char *protocol_status_name(uint8_t status);

#endif
