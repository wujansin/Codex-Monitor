#ifndef CODEX_QUIET_USB_LEDS_H
#define CODEX_QUIET_USB_LEDS_H

/* Force-include when compiling the Arduino Micro core. The core normally
   pulses RX/TX LEDs on USB traffic, including the HID heartbeat. */
#include <Arduino.h>
#if defined(ARDUINO_AVR_MICRO)
#undef TXLED0
#undef TXLED1
#undef RXLED0
#undef RXLED1
#undef TX_RX_LED_INIT
#define TXLED0 ((void)0)
#define TXLED1 ((void)0)
#define RXLED0 ((void)0)
#define RXLED1 ((void)0)
/* Micro RX/TX LEDs are active HIGH. Set both output latches LOW. */
#define TX_RX_LED_INIT ((PORTD &= (uint8_t)~_BV(PORTD5)), \
                        (PORTB &= (uint8_t)~_BV(PORTB0)), \
                        (DDRD |= _BV(DDD5)), (DDRB |= _BV(DDB0)))
#endif

#endif
