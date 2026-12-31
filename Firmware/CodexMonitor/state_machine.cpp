#include "state_machine.h"

#include "buzzer.h"
#include "config.h"
#include "oled.h"
#include "protocol.h"
#include "usb_hid.h"
#include "ws2812.h"

static uint8_t current_state = STATE_DISCONNECTED;
static bool link_up = false;
static bool configured_before = false;
static uint32_t last_host_ms = 0;
static bool startup_led_wait = true;
static uint32_t startup_configured_ms = 0;

static void go_disconnected(uint32_t now_ms)
{
    current_state = STATE_DISCONNECTED;
    link_up = false;
    last_host_ms = now_ms;
    buzzer_cancel();
    ws2812_apply_state(STATE_DISCONNECTED, true);
    oled_set_state(STATE_DISCONNECTED);
    oled_set_detail(NULL, 0);
    oled_set_time(NULL, 0);
    oled_set_link(false);
}

void state_machine_init(void)
{
    current_state = STATE_DISCONNECTED;
    link_up = false;
    configured_before = false;
    startup_led_wait = true;
    last_host_ms = millis();
    oled_set_state(current_state);
    oled_set_link(false);
    oled_set_mute(buzzer_is_muted());
    ws2812_apply_state(current_state, true);
    buzzer_cancel();
}

void state_machine_note_valid_command(uint32_t now_ms)
{
    startup_led_wait = false;
    link_up = true;
    last_host_ms = now_ms;
    oled_set_link(true);
}

bool state_machine_set_state(uint8_t state)
{
    bool from_manual;
    if (state > STATE_ABORTED) return false;
    from_manual = ws2812_is_manual();
    if (current_state == state) {
        if (from_manual) ws2812_apply_state(state, true);
        oled_set_cleared(false);
        return true;
    }
    current_state = state;
    buzzer_cancel();
    ws2812_apply_state(state, true);
    oled_set_state(state);
    oled_set_cleared(false);
    if (state == STATE_WAIT_APPROVAL) buzzer_start_pattern(BEEP_DOUBLE, true);
    else if (state == STATE_COMPLETED) buzzer_start_pattern(BEEP_SHORT, true);
    else if (state == STATE_ERROR) buzzer_start_pattern(BEEP_LONG, true);
    return true;
}

bool state_machine_set_text(uint8_t line, const uint8_t *text, uint8_t length)
{
    if (line == 0) oled_set_detail(text, length);
    else if (line == 1) oled_set_time(text, length);
    else return false;
    oled_set_cleared(false);
    return true;
}

void state_machine_clear_display(void)
{
    oled_set_detail(NULL, 0);
    oled_set_time(NULL, 0);
    oled_set_cleared(true);
}

void state_machine_set_contrast(uint8_t contrast)
{
    oled_set_contrast(contrast);
}

void state_machine_set_mute(bool muted)
{
    buzzer_set_mute(muted);
    oled_set_mute(muted);
}

void state_machine_process(uint32_t now_ms)
{
    bool configured = usb_hid_is_configured();
    bool suspended = usb_hid_is_suspended();
    if (!configured) {
        if (configured_before) go_disconnected(now_ms);
        configured_before = false;
        ws2812_set_enabled(false);
        buzzer_cancel();
        return;
    }
    if (!configured_before) startup_configured_ms = now_ms;
    configured_before = true;
    if (suspended) {
        ws2812_set_enabled(false);
        buzzer_cancel();
        return;
    }
    if (startup_led_wait &&
        (uint32_t)(now_ms - startup_configured_ms) >= STARTUP_LED_WAIT_MS) {
        startup_led_wait = false;
    }
    ws2812_set_enabled(!startup_led_wait);
    if (link_up && (uint32_t)(now_ms - last_host_ms) > HEARTBEAT_TIMEOUT_MS) {
        go_disconnected(now_ms);
    }
}

uint8_t state_machine_get_state(void)
{
    return current_state;
}

bool state_machine_get_link_up(void)
{
    return link_up;
}
