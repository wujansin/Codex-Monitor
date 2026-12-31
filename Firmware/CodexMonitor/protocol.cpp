#include "protocol.h"

#include "buzzer.h"
#include "state_machine.h"
#include "usb_hid.h"
#include "ws2812.h"

#include <string.h>

static uint8_t cached_request[HID_REPORT_SIZE];
static uint8_t cached_response[HID_REPORT_SIZE];
static bool cache_valid = false;
static bool cache_was_valid_command = false;
static bool previous_configured = false;

uint8_t protocol_xor63(const uint8_t *packet)
{
    uint8_t value = 0;
    uint8_t i;
    if (packet == NULL) return 0;
    for (i = 0; i < 63u; ++i) value ^= packet[i];
    return value;
}

static void make_response(uint8_t sequence, uint8_t command, uint8_t status,
                          const uint8_t *result, uint8_t result_length,
                          uint8_t *response)
{
    uint8_t i;
    memset(response, 0, HID_REPORT_SIZE);
    response[0] = CMD_RESPONSE;
    response[1] = sequence;
    response[2] = (uint8_t)(2u + result_length);
    response[3] = command;
    response[4] = status;
    if (result != NULL) {
        for (i = 0; i < result_length; ++i) response[5u + i] = result[i];
    }
    response[63] = protocol_xor63(response);
}

static bool valid_text(const uint8_t *text, uint8_t length)
{
    uint8_t i;
    for (i = 0; i < length; ++i) {
        if (text[i] < 0x20u || text[i] > 0x7Eu) return false;
    }
    return true;
}

static uint8_t dispatch(const uint8_t *packet, uint8_t *result,
                        uint8_t *result_length)
{
    uint8_t command = packet[0];
    uint8_t length = packet[2];
    const uint8_t *data = &packet[3];
    *result_length = 0;
    switch (command) {
    case CMD_GET_VERSION:
        if (length != 0) return STATUS_ERR_BAD_LENGTH;
        result[0] = PROTOCOL_MAJOR; result[1] = PROTOCOL_MINOR;
        result[2] = FIRMWARE_MAJOR; result[3] = FIRMWARE_MINOR;
        result[4] = FIRMWARE_PATCH; result[5] = WS2812_COUNT;
        *result_length = 6;
        return STATUS_OK;
    case CMD_SET_STATE:
        if (length != 1) return STATUS_ERR_BAD_LENGTH;
        if (!state_machine_set_state(data[0])) return STATUS_ERR_BAD_PARAM;
        return STATUS_OK;
    case CMD_SET_TEXT:
        if (length < 1 || length > 60u) return STATUS_ERR_BAD_LENGTH;
        if (data[0] > 1u || !valid_text(&data[1], (uint8_t)(length - 1u))) {
            return STATUS_ERR_BAD_PARAM;
        }
        if (!state_machine_set_text(data[0], &data[1], (uint8_t)(length - 1u))) {
            return STATUS_ERR_INTERNAL;
        }
        return STATUS_OK;
    case CMD_SET_LED_RGB:
        if (length != 4u) return STATUS_ERR_BAD_LENGTH;
        if (data[0] >= WS2812_COUNT) return STATUS_ERR_BAD_PARAM;
        ws2812_set_manual_rgb(data[0], data[1], data[2], data[3]);
        return STATUS_OK;
    case CMD_SET_BUZZER:
        if (length != 1u) return STATUS_ERR_BAD_LENGTH;
        if (data[0] > BEEP_LONG) return STATUS_ERR_BAD_PARAM;
        buzzer_start_pattern(data[0], false);
        return STATUS_OK;
    case CMD_GET_STATUS:
        if (length != 0) return STATUS_ERR_BAD_LENGTH;
        result[0] = state_machine_get_state();
        result[1] = state_machine_get_link_up() ? 1u : 0u;
        result[2] = buzzer_is_muted() ? 1u : 0u;
        result[3] = ws2812_get_brightness_effective();
        result[4] = ws2812_get_effect();
        result[5] = buzzer_is_on() ? 1u : 0u;
        *result_length = 6;
        return STATUS_OK;
    case CMD_CLEAR_DISPLAY:
        if (length != 0) return STATUS_ERR_BAD_LENGTH;
        state_machine_clear_display();
        return STATUS_OK;
    case CMD_SET_LED_BRIGHTNESS:
        if (length != 1u) return STATUS_ERR_BAD_LENGTH;
        ws2812_set_global_brightness(data[0]);
        result[0] = ws2812_get_brightness_effective();
        *result_length = 1;
        return STATUS_OK;
    case CMD_HEARTBEAT:
        if (length != 0) return STATUS_ERR_BAD_LENGTH;
        result[0] = state_machine_get_state();
        *result_length = 1;
        return STATUS_OK;
    case CMD_SET_LED_EFFECT:
        if (length != 7u) return STATUS_ERR_BAD_LENGTH;
        if (data[0] > EFFECT_ALTERNATE) return STATUS_ERR_BAD_PARAM;
        ws2812_set_manual_effect(data[0], data[1], data[2], data[3], data[4],
                                 data[5], data[6]);
        return STATUS_OK;
    case CMD_SET_LED_ALL:
        /* Accept the original three-pixel payload and the eight-pixel payload. */
        if (length != 9u && length != WS2812_COUNT * 3u) return STATUS_ERR_BAD_LENGTH;
        ws2812_set_manual_all(data, (uint8_t)(length / 3u));
        return STATUS_OK;
    case CMD_SET_OLED_CONTRAST:
        if (length != 1u) return STATUS_ERR_BAD_LENGTH;
        state_machine_set_contrast(data[0]);
        return STATUS_OK;
    case CMD_SET_MUTE:
        if (length != 1u) return STATUS_ERR_BAD_LENGTH;
        if (data[0] > 1u) return STATUS_ERR_BAD_PARAM;
        state_machine_set_mute(data[0] != 0);
        return STATUS_OK;
    default:
        return STATUS_ERR_UNKNOWN_CMD;
    }
}

void protocol_reset_session(void)
{
    cache_valid = false;
    cache_was_valid_command = false;
    previous_configured = false;
}

void protocol_init(void)
{
    protocol_reset_session();
}

void protocol_process_report(const uint8_t *packet)
{
    uint8_t response[HID_REPORT_SIZE];
    uint8_t result[HID_REPORT_SIZE - 5u];
    uint8_t result_length = 0;
    uint8_t status;
    uint32_t now = millis();
    bool configured = usb_hid_is_configured();
    if (!configured) {
        cache_valid = false;
        previous_configured = false;
        return;
    }
    if (!previous_configured) {
        cache_valid = false;
        previous_configured = true;
    }
    if (packet == NULL) return;
    if (cache_valid && memcmp(packet, cached_request, HID_REPORT_SIZE) == 0) {
        if (cache_was_valid_command) state_machine_note_valid_command(now);
        (void)usb_hid_send_report(cached_response);
        return;
    }
    if (packet[2] > 60u) {
        make_response(packet[1], packet[0], STATUS_ERR_BAD_LENGTH, NULL, 0, response);
        (void)usb_hid_send_report(response);
        return;
    }
    if (packet[63] != protocol_xor63(packet)) {
        make_response(packet[1], packet[0], STATUS_ERR_BAD_XOR, NULL, 0, response);
        (void)usb_hid_send_report(response);
        return;
    }
    status = dispatch(packet, result, &result_length);
    if (status == STATUS_OK) state_machine_note_valid_command(now);
    make_response(packet[1], packet[0], status, result, result_length, response);
    if (status == STATUS_OK) {
        memcpy(cached_request, packet, HID_REPORT_SIZE);
        memcpy(cached_response, response, HID_REPORT_SIZE);
        cache_valid = true;
        cache_was_valid_command = true;
    } else {
        cache_valid = false;
        cache_was_valid_command = false;
    }
    (void)usb_hid_send_report(response);
}
