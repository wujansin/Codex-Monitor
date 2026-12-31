#include "buzzer.h"
#include "oled.h"
#include "protocol.h"
#include "state_machine.h"
#include "usb_hid.h"
#include "ws2812.h"

static uint32_t board_led_started_ms;
static bool board_led_finished = false;

static void board_led_start(void)
{
    digitalWrite(LED_BUILTIN, LOW);
    pinMode(LED_BUILTIN, OUTPUT);
    board_led_started_ms = millis();
    board_led_finished = false;
}

static void board_led_update(uint32_t now_ms)
{
    if (board_led_finished) return;
    uint32_t elapsed = (uint32_t)(now_ms - board_led_started_ms);
    if (elapsed >= 600u) {
        digitalWrite(LED_BUILTIN, LOW);
        board_led_finished = true;
    } else {
        digitalWrite(LED_BUILTIN, (elapsed / 150u == 0u || elapsed / 150u == 2u) ? HIGH : LOW);
    }
}

void setup()
{
    /* LOW Active: latch HIGH before enabling D8 as an output. */
    buzzer_init();
    usb_hid_begin();
    oled_init();
    ws2812_init();
    state_machine_init();
    protocol_init();
    board_led_start();
}

void loop()
{
    uint32_t now;
    usb_hid_process();
    /* HID processing can update last_host_ms. Sample time afterwards. */
    now = millis();
    board_led_update(now);
    state_machine_process(now);
    buzzer_update(now);
    ws2812_update(now);
    oled_update(now);
}
