#include "buzzer.h"
#include "config.h"
#include "protocol.h"

#include <assert.h>
#include <stdio.h>

static unsigned long clock_ms = 0;
static uint8_t pin_level = HIGH;

unsigned long millis(void) { return clock_ms; }

void digitalWrite(uint8_t pin, uint8_t value)
{
    assert(pin == BUZZER_PIN);
    pin_level = value;
}

void pinMode(uint8_t pin, uint8_t mode)
{
    assert(pin == BUZZER_PIN && mode == OUTPUT);
}

static void advance(unsigned long time, uint8_t expected)
{
    clock_ms = time;
    buzzer_update((uint32_t)time);
    assert(pin_level == expected);
    assert(buzzer_is_on() == (expected == LOW));
}

int main()
{
    buzzer_init();
    assert(pin_level == HIGH);
    buzzer_start_startup();
    assert(pin_level == LOW);
    clock_ms = 50;
    buzzer_state_changed(STATE_CODING);
    advance(100, HIGH);
    advance(200, LOW);
    clock_ms = 250;
    buzzer_state_changed(STATE_COMPLETED);
    advance(300, LOW);
    advance(799, LOW);
    clock_ms = 799;
    buzzer_state_changed(STATE_THINKING);
    advance(800, HIGH);
    clock_ms = 1000;
    buzzer_state_changed(STATE_COMPLETED);
    assert(pin_level == LOW);
    advance(1499, LOW);
    advance(1500, HIGH);
    buzzer_start_startup();
    buzzer_set_mute(true);
    assert(pin_level == HIGH && !buzzer_is_on());
    advance(1800, HIGH);
    puts("test_buzzer: PASS");
    return 0;
}
