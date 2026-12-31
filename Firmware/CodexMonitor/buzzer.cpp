#include "buzzer.h"

#include "config.h"
#include "protocol.h"

enum BuzzerPhase {
    BUZZER_IDLE = 0,
    BUZZER_SHORT_ON,
    BUZZER_DOUBLE_GAP,
    BUZZER_DOUBLE_ON,
    BUZZER_LONG_ON
};

static BuzzerPhase phase = BUZZER_IDLE;
static uint32_t phase_started_ms = 0;
static bool muted = false;
static bool output_on = false;
static bool double_pattern = false;

static void buzzer_write(bool on)
{
    output_on = on;
    /* LOW is the only active level required by the hardware specification. */
    digitalWrite(BUZZER_PIN, on ? BUZZER_ON : BUZZER_OFF);
}

void buzzer_init(void)
{
    /* Set the latch before switching to OUTPUT to avoid a reset-time low pulse. */
    digitalWrite(BUZZER_PIN, BUZZER_OFF);
    pinMode(BUZZER_PIN, OUTPUT);
    phase = BUZZER_IDLE;
    muted = false;
    output_on = false;
}

void buzzer_cancel(void)
{
    phase = BUZZER_IDLE;
    double_pattern = false;
    buzzer_write(false);
}

void buzzer_start_pattern(uint8_t pattern, bool automatic)
{
    if (pattern == BEEP_OFF || (automatic && muted) || (!automatic && muted)) {
        buzzer_cancel();
        return;
    }
    phase_started_ms = millis();
    if (pattern == BEEP_SHORT) {
        phase = BUZZER_SHORT_ON;
        double_pattern = false;
        buzzer_write(true);
    } else if (pattern == BEEP_DOUBLE) {
        phase = BUZZER_SHORT_ON;
        double_pattern = true;
        buzzer_write(true);
    } else if (pattern == BEEP_LONG) {
        phase = BUZZER_LONG_ON;
        double_pattern = false;
        buzzer_write(true);
    } else {
        buzzer_cancel();
    }
}

void buzzer_set_mute(bool value)
{
    muted = value;
    if (muted) {
        buzzer_cancel();
    }
}

void buzzer_update(uint32_t now_ms)
{
    uint32_t elapsed = (uint32_t)(now_ms - phase_started_ms);
    if (phase == BUZZER_IDLE) {
        return;
    }
    if (phase == BUZZER_SHORT_ON) {
        if (elapsed >= 100u) {
            /* A double beep has a gap after its first short tone. */
            if (double_pattern) {
                phase = BUZZER_DOUBLE_GAP;
                phase_started_ms = now_ms;
                buzzer_write(false);
            } else {
                phase = BUZZER_IDLE;
                buzzer_write(false);
            }
        }
    } else if (phase == BUZZER_DOUBLE_GAP) {
        if (elapsed >= 100u) {
            phase = BUZZER_DOUBLE_ON;
            phase_started_ms = now_ms;
            buzzer_write(true);
        }
    } else if (phase == BUZZER_DOUBLE_ON) {
        if (elapsed >= 100u) {
            phase = BUZZER_IDLE;
            double_pattern = false;
            buzzer_write(false);
        }
    } else if (phase == BUZZER_LONG_ON) {
        if (elapsed >= 500u) {
            phase = BUZZER_IDLE;
            double_pattern = false;
            buzzer_write(false);
        }
    }
}

bool buzzer_is_muted(void)
{
    return muted;
}

bool buzzer_is_on(void)
{
    return output_on;
}
