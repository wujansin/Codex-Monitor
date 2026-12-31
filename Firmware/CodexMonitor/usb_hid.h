#ifndef CODEX_MONITOR_FIRMWARE_USB_HID_H
#define CODEX_MONITOR_FIRMWARE_USB_HID_H

#include <Arduino.h>

void usb_hid_begin(void);
void usb_hid_process(void);
bool usb_hid_send_report(const uint8_t *report);
bool usb_hid_is_configured(void);
bool usb_hid_is_suspended(void);
void usb_hid_reset_session(void);

#endif
