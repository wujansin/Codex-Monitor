#include "protocol.h"

#include <ctype.h>
#include <string.h>

uint8_t protocol_xor63(const uint8_t *bytes)
{
    uint8_t value = 0;
    size_t i;
    if (bytes == NULL) {
        return 0;
    }
    for (i = 0; i < CODEX_REPORT_XOR_OFFSET; ++i) {
        value ^= bytes[i];
    }
    return value;
}

bool protocol_make_request(uint8_t command, uint8_t sequence,
                           const uint8_t *data, uint8_t data_length,
                           CodexPacket *out_packet)
{
    if (out_packet == NULL || data_length > CODEX_REPORT_DATA_SIZE ||
        (data_length > 0 && data == NULL)) {
        return false;
    }

    memset(out_packet->bytes, 0, sizeof(out_packet->bytes));
    out_packet->bytes[0] = command;
    out_packet->bytes[1] = sequence;
    out_packet->bytes[2] = data_length;
    if (data_length > 0) {
        memcpy(&out_packet->bytes[3], data, data_length);
    }
    out_packet->bytes[CODEX_REPORT_XOR_OFFSET] = protocol_xor63(out_packet->bytes);
    return true;
}

bool protocol_make_set_text(uint8_t sequence, uint8_t line,
                            const char *ascii_text, CodexPacket *out_packet,
                            uint8_t *out_text_length)
{
    uint8_t data[CODEX_REPORT_DATA_SIZE];
    size_t length = 0;

    if (ascii_text == NULL || out_packet == NULL || line > 1u) {
        return false;
    }
    data[0] = line;
    while (ascii_text[length] != '\0' && length < CODEX_TEXT_MAX) {
        unsigned char ch = (unsigned char)ascii_text[length];
        data[length + 1u] = (uint8_t)(isprint(ch) && ch < 0x80u ? ch : '?');
        ++length;
    }
    if (!protocol_make_request(CODEX_CMD_SET_TEXT, sequence, data,
                               (uint8_t)(length + 1u), out_packet)) {
        return false;
    }
    if (out_text_length != NULL) {
        *out_text_length = (uint8_t)length;
    }
    return true;
}

bool protocol_validate_packet(const uint8_t *bytes, size_t length,
                              uint8_t *out_error_status)
{
    uint8_t status = CODEX_STATUS_OK;
    if (bytes == NULL || length != CODEX_REPORT_SIZE) {
        status = CODEX_STATUS_ERR_BAD_LENGTH;
    } else if (bytes[2] > CODEX_REPORT_DATA_SIZE) {
        status = CODEX_STATUS_ERR_BAD_LENGTH;
    } else if (bytes[CODEX_REPORT_XOR_OFFSET] != protocol_xor63(bytes)) {
        status = CODEX_STATUS_ERR_BAD_XOR;
    }
    if (out_error_status != NULL) {
        *out_error_status = status;
    }
    return status == CODEX_STATUS_OK;
}

bool protocol_build_response(uint8_t sequence, uint8_t original_command,
                             uint8_t status, const uint8_t *result,
                             uint8_t result_length, CodexPacket *out_packet)
{
    uint8_t data[CODEX_REPORT_DATA_SIZE];
    if (out_packet == NULL || result_length > CODEX_REPORT_DATA_SIZE - 2u ||
        (result_length > 0 && result == NULL)) {
        return false;
    }
    data[0] = original_command;
    data[1] = status;
    if (result_length > 0) {
        memcpy(&data[2], result, result_length);
    }
    return protocol_make_request(CODEX_CMD_RESPONSE, sequence, data,
                                 (uint8_t)(result_length + 2u), out_packet);
}

bool protocol_decode_response(const uint8_t *bytes, size_t length,
                              uint8_t expected_sequence,
                              uint8_t expected_command,
                              CodexResponse *out_response)
{
    uint8_t status;
    uint8_t data_length;
    if (out_response == NULL || !protocol_validate_packet(bytes, length, &status) ||
        bytes[0] != CODEX_CMD_RESPONSE || bytes[1] != expected_sequence) {
        return false;
    }
    data_length = bytes[2];
    if (data_length < 2u || bytes[3] != expected_command) {
        return false;
    }
    out_response->original_command = bytes[3];
    out_response->status = bytes[4];
    out_response->result_length = (uint8_t)(data_length - 2u);
    if (out_response->result_length > 0) {
        memcpy(out_response->result, &bytes[5], out_response->result_length);
    }
    return true;
}

const char *protocol_command_name(uint8_t command)
{
    switch (command) {
    case CODEX_CMD_GET_VERSION: return "GET_VERSION";
    case CODEX_CMD_SET_STATE: return "SET_STATE";
    case CODEX_CMD_SET_TEXT: return "SET_TEXT";
    case CODEX_CMD_SET_LED_RGB: return "SET_LED_RGB";
    case CODEX_CMD_SET_BUZZER: return "SET_BUZZER";
    case CODEX_CMD_GET_STATUS: return "GET_STATUS";
    case CODEX_CMD_CLEAR_DISPLAY: return "CLEAR_DISPLAY";
    case CODEX_CMD_SET_LED_BRIGHTNESS: return "SET_LED_BRIGHTNESS";
    case CODEX_CMD_HEARTBEAT: return "HEARTBEAT";
    case CODEX_CMD_SET_LED_EFFECT: return "SET_LED_EFFECT";
    case CODEX_CMD_SET_LED_ALL: return "SET_LED_ALL";
    case CODEX_CMD_SET_OLED_CONTRAST: return "SET_OLED_CONTRAST";
    case CODEX_CMD_SET_MUTE: return "SET_MUTE";
    case CODEX_CMD_RESPONSE: return "RESPONSE";
    default: return "UNKNOWN";
    }
}

const char *protocol_state_name(uint8_t state)
{
    switch (state) {
    case CODEX_STATE_DISCONNECTED: return "DISCONNECTED";
    case CODEX_STATE_READY: return "READY";
    case CODEX_STATE_THINKING: return "THINKING";
    case CODEX_STATE_CODING: return "CODING";
    case CODEX_STATE_TESTING: return "TESTING";
    case CODEX_STATE_WAIT_APPROVAL: return "WAIT_APPROVAL";
    case CODEX_STATE_COMPLETED: return "COMPLETED";
    case CODEX_STATE_ERROR: return "ERROR";
    case CODEX_STATE_ABORTED: return "ABORTED";
    default: return "UNKNOWN";
    }
}

const char *protocol_effect_name(uint8_t effect)
{
    switch (effect) {
    case CODEX_EFFECT_OFF: return "OFF";
    case CODEX_EFFECT_SOLID: return "SOLID";
    case CODEX_EFFECT_BLINK: return "BLINK";
    case CODEX_EFFECT_BREATHING: return "BREATHING";
    case CODEX_EFFECT_CHASE: return "CHASE";
    case CODEX_EFFECT_RAINBOW: return "RAINBOW";
    case CODEX_EFFECT_ALTERNATE: return "ALTERNATE";
    default: return "UNKNOWN";
    }
}

const char *protocol_status_name(uint8_t status)
{
    switch (status) {
    case CODEX_STATUS_OK: return "OK";
    case CODEX_STATUS_ERR_UNKNOWN_CMD: return "ERR_UNKNOWN_CMD";
    case CODEX_STATUS_ERR_BAD_LENGTH: return "ERR_BAD_LENGTH";
    case CODEX_STATUS_ERR_BAD_XOR: return "ERR_BAD_XOR";
    case CODEX_STATUS_ERR_BAD_PARAM: return "ERR_BAD_PARAM";
    case CODEX_STATUS_ERR_BUSY: return "ERR_BUSY";
    case CODEX_STATUS_ERR_INTERNAL: return "ERR_INTERNAL";
    default: return "UNKNOWN_STATUS";
    }
}
