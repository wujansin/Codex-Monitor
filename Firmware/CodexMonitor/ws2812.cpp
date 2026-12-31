#include "ws2812.h"

#include "config.h"
#include "protocol.h"

#include <Adafruit_NeoPixel.h>

struct Rgb {
    uint8_t r;
    uint8_t g;
    uint8_t b;
};

struct LedEffect {
    uint8_t effect;
    Rgb color;
    uint8_t brightness;
    uint8_t speed;
    uint8_t repeat;
    uint32_t step_ms;
    uint16_t step;
    uint8_t cycles;
    bool manual;
};

static Adafruit_NeoPixel strip(WS2812_COUNT, WS2812_PIN,
                               NEO_GRB + NEO_KHZ800);
static Rgb logical_pixels[WS2812_COUNT];
static Rgb last_output[WS2812_COUNT];
static LedEffect current_effect;
static uint8_t global_brightness_effective = LED_MAX_BRIGHTNESS;
static uint32_t effect_started_ms = 0;
static uint32_t last_update_ms = 0;
static bool enabled = true;
static bool initialized = false;
static bool output_valid = false;

static uint8_t scale8(uint8_t value, uint16_t scale)
{
    return (uint8_t)(((uint16_t)value * scale + 127u) / 255u);
}

static uint32_t effect_step_ms(uint8_t speed)
{
    uint32_t requested = (uint32_t)speed * 10u;
    return requested < 40u ? 40u : requested;
}

static Rgb rainbow_color(uint8_t position)
{
    Rgb color;
    uint8_t region = position / 43u;
    uint8_t remainder = (uint8_t)((position - region * 43u) * 6u);
    uint8_t inverse = (uint8_t)(255u - remainder);
    switch (region) {
    case 0: color.r = 255; color.g = remainder; color.b = 0; break;
    case 1: color.r = inverse; color.g = 255; color.b = 0; break;
    case 2: color.r = 0; color.g = 255; color.b = remainder; break;
    case 3: color.r = 0; color.g = inverse; color.b = 255; break;
    case 4: color.r = remainder; color.g = 0; color.b = 255; break;
    default: color.r = 255; color.g = 0; color.b = inverse; break;
    }
    return color;
}

static void set_output(const Rgb *pixels, uint8_t brightness)
{
    uint8_t i;
    bool changed = !output_valid;
    for (i = 0; i < WS2812_COUNT; ++i) {
        Rgb scaled;
        scaled.r = scale8(pixels[i].r, brightness);
        scaled.g = scale8(pixels[i].g, brightness);
        scaled.b = scale8(pixels[i].b, brightness);
        if (!output_valid || scaled.r != last_output[i].r ||
            scaled.g != last_output[i].g || scaled.b != last_output[i].b) {
            changed = true;
        }
        last_output[i] = scaled;
        strip.setPixelColor(i, scaled.r, scaled.g, scaled.b);
    }
    if (changed && enabled) strip.show();
    output_valid = true;
}

static void set_all_off(void)
{
    Rgb off[WS2812_COUNT] = {};
    set_output(off, 255u);
}

static void state_effect(uint8_t state, LedEffect *effect)
{
    effect->effect = EFFECT_OFF;
    effect->color = { 0, 0, 0 };
    effect->brightness = LED_MAX_BRIGHTNESS;
    effect->speed = 5;
    effect->repeat = 0;
    switch (state) {
    case STATE_DISCONNECTED:
        effect->effect = EFFECT_BLINK; effect->color = { 255, 0, 0 }; effect->speed = 50; break;
    case STATE_READY:
        effect->effect = EFFECT_SOLID; effect->color = { 0, 0, 255 }; break;
    case STATE_THINKING:
        effect->effect = EFFECT_BREATHING; effect->color = { 128, 0, 255 }; effect->speed = 0; break;
    case STATE_CODING:
        effect->effect = EFFECT_CHASE; effect->color = { 0, 255, 0 }; effect->speed = 20; break;
    case STATE_TESTING:
        effect->effect = EFFECT_CHASE; effect->color = { 0, 255, 255 }; effect->speed = 10; break;
    case STATE_WAIT_APPROVAL:
        effect->effect = EFFECT_BLINK; effect->color = { 255, 200, 0 }; effect->speed = 30; break;
    case STATE_COMPLETED:
        effect->effect = EFFECT_SOLID; effect->color = { 0, 255, 0 }; break;
    case STATE_ERROR:
        effect->effect = EFFECT_BLINK; effect->color = { 255, 0, 0 }; effect->speed = 15; break;
    case STATE_ABORTED:
        effect->effect = EFFECT_SOLID; effect->color = { 255, 160, 0 }; break;
    default:
        break;
    }
    effect->step_ms = effect_step_ms(effect->speed);
    if (effect->effect == EFFECT_SOLID || effect->effect == EFFECT_OFF) {
        effect->step_ms = 0;
    }
    effect->step = 0;
    effect->cycles = 0;
    effect->manual = false;
}

void ws2812_init(void)
{
    uint8_t i;
    strip.begin();
    strip.show();
    for (i = 0; i < WS2812_COUNT; ++i) {
        logical_pixels[i] = { 0, 0, 0 };
        last_output[i] = { 0, 0, 0 };
    }
    current_effect = {};
    current_effect.effect = EFFECT_OFF;
    global_brightness_effective = LED_MAX_BRIGHTNESS;
    output_valid = false;
    enabled = true;
    initialized = true;
}

void ws2812_set_enabled(bool value)
{
    if (!initialized) return;
    if (!value && enabled) {
        enabled = false;
        strip.clear();
        strip.show();
        output_valid = false;
    } else if (value && !enabled) {
        enabled = true;
        output_valid = false;
    }
}

void ws2812_apply_state(uint8_t state, bool reset_timer)
{
    bool was_manual = current_effect.manual;
    if (!was_manual && !reset_timer && current_effect.effect != EFFECT_OFF) return;
    state_effect(state, &current_effect);
    (void)was_manual;
    effect_started_ms = millis();
    current_effect.step = 0;
    current_effect.cycles = 0;
    output_valid = false;
}

void ws2812_set_manual_rgb(uint8_t index, uint8_t red, uint8_t green,
                           uint8_t blue)
{
    uint8_t i;
    if (index >= WS2812_COUNT) return;
    if (!current_effect.manual) {
        for (i = 0; i < WS2812_COUNT; ++i) logical_pixels[i] = current_effect.color;
    }
    logical_pixels[index] = { red, green, blue };
    current_effect.effect = EFFECT_SOLID;
    current_effect.color = { 0, 0, 0 };
    current_effect.brightness = LED_MAX_BRIGHTNESS;
    current_effect.speed = 0;
    current_effect.repeat = 0;
    current_effect.step_ms = 0;
    current_effect.step = 0;
    current_effect.cycles = 0;
    current_effect.manual = true;
    effect_started_ms = millis();
    output_valid = false;
}

void ws2812_set_manual_all(const uint8_t *rgb, uint8_t pixel_count)
{
    uint8_t i;
    if (rgb == NULL || pixel_count > WS2812_COUNT) return;
    for (i = 0; i < WS2812_COUNT; ++i) {
        if (i < pixel_count) {
            logical_pixels[i] = { rgb[i * 3u], rgb[i * 3u + 1u], rgb[i * 3u + 2u] };
        } else {
            logical_pixels[i] = { 0, 0, 0 };
        }
    }
    current_effect.effect = EFFECT_SOLID;
    current_effect.brightness = LED_MAX_BRIGHTNESS;
    current_effect.repeat = 0;
    current_effect.step_ms = 0;
    current_effect.step = 0;
    current_effect.manual = true;
    effect_started_ms = millis();
    output_valid = false;
}

void ws2812_set_manual_effect(uint8_t effect, uint8_t red, uint8_t green,
                              uint8_t blue, uint8_t brightness,
                              uint8_t speed, uint8_t repeat)
{
    uint8_t i;
    current_effect.effect = effect;
    current_effect.color = { red, green, blue };
    current_effect.brightness = brightness;
    current_effect.speed = speed;
    current_effect.repeat = (effect == EFFECT_SOLID || effect == EFFECT_OFF) ? 0u : repeat;
    current_effect.step_ms = (effect == EFFECT_SOLID || effect == EFFECT_OFF) ?
                             0u : effect_step_ms(speed);
    current_effect.step = 0;
    current_effect.cycles = 0;
    current_effect.manual = true;
    if (effect == EFFECT_SOLID) {
        for (i = 0; i < WS2812_COUNT; ++i) {
            logical_pixels[i] = { red, green, blue };
        }
    }
    effect_started_ms = millis();
    output_valid = false;
}

void ws2812_set_global_brightness(uint8_t requested)
{
    global_brightness_effective = requested > LED_MAX_BRIGHTNESS ? LED_MAX_BRIGHTNESS : requested;
    output_valid = false;
}

static uint8_t effect_factor(void)
{
    uint16_t phase = current_effect.step % 50u;
    return (uint8_t)(phase < 25u ? phase * 255u / 24u :
                     (49u - phase) * 255u / 24u);
}

void ws2812_update(uint32_t now_ms)
{
    Rgb frame[WS2812_COUNT];
    uint8_t brightness;
    uint32_t elapsed;
    uint16_t step_count;
    uint8_t i;
    if (!initialized || !enabled) return;
    if ((uint32_t)(now_ms - last_update_ms) < 40u && output_valid) return;
    last_update_ms = now_ms;
    elapsed = (uint32_t)(now_ms - effect_started_ms);
    if (current_effect.step_ms > 0) {
        uint16_t next_step = (uint16_t)(elapsed / current_effect.step_ms);
        if (next_step != current_effect.step) {
            current_effect.step = next_step;
            step_count = current_effect.effect == EFFECT_CHASE ? WS2812_COUNT :
                         (current_effect.effect == EFFECT_BLINK ? 2u :
                          (current_effect.effect == EFFECT_BREATHING ? 50u :
                           (current_effect.effect == EFFECT_ALTERNATE ? 2u : 256u)));
            if (step_count > 0 && current_effect.repeat > 0 &&
                current_effect.step >= step_count) {
                current_effect.cycles = (uint8_t)(current_effect.step / step_count);
                if (current_effect.cycles >= current_effect.repeat) {
                    set_all_off();
                    return;
                }
                current_effect.step = (uint16_t)(current_effect.step % step_count);
            } else if (step_count > 0) {
                current_effect.step = (uint16_t)(current_effect.step % step_count);
            }
        }
    }
    for (i = 0; i < WS2812_COUNT; ++i) frame[i] = { 0, 0, 0 };
    brightness = global_brightness_effective < current_effect.brightness ?
                 global_brightness_effective : current_effect.brightness;
    switch (current_effect.effect) {
    case EFFECT_OFF:
        break;
    case EFFECT_SOLID:
        for (i = 0; i < WS2812_COUNT; ++i) {
            frame[i] = current_effect.manual ? logical_pixels[i] : current_effect.color;
        }
        break;
    case EFFECT_BLINK:
        if ((current_effect.step & 1u) == 0u) {
            for (i = 0; i < WS2812_COUNT; ++i) frame[i] = current_effect.color;
        }
        break;
    case EFFECT_BREATHING:
        for (i = 0; i < WS2812_COUNT; ++i) {
            uint8_t factor = effect_factor();
            frame[i].r = scale8(current_effect.color.r, factor);
            frame[i].g = scale8(current_effect.color.g, factor);
            frame[i].b = scale8(current_effect.color.b, factor);
        }
        break;
    case EFFECT_CHASE:
        frame[current_effect.step % WS2812_COUNT] = current_effect.color;
        break;
    case EFFECT_RAINBOW:
        for (i = 0; i < WS2812_COUNT; ++i) frame[i] = rainbow_color((uint8_t)(current_effect.step + (uint16_t)i * 256u / WS2812_COUNT));
        break;
    case EFFECT_ALTERNATE:
        for (i = 0; i < WS2812_COUNT; ++i) {
            if ((i & 1u) == (current_effect.step & 1u)) frame[i] = current_effect.color;
        }
        break;
    default:
        break;
    }
    set_output(frame, brightness);
}

uint8_t ws2812_get_brightness_effective(void)
{
    return global_brightness_effective;
}

uint8_t ws2812_get_effect(void)
{
    return current_effect.effect;
}

bool ws2812_is_manual(void)
{
    return current_effect.manual;
}
