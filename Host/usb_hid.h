#ifndef CODEX_MONITOR_USB_HID_H
#define CODEX_MONITOR_USB_HID_H

#include "protocol.h"

#include <stdint.h>
#include <stdio.h>

typedef struct HostHidFilter {
    uint16_t vid;
    uint16_t pid;
    uint16_t usage_page;
    uint16_t usage;
    const char *path;
} HostHidFilter;

typedef struct HostHidDevice {
    void *handle;
} HostHidDevice;

int host_hid_init(void);
void host_hid_exit(void);
int host_hid_list(const HostHidFilter *filter, FILE *out);
int host_hid_open(HostHidDevice *device, const HostHidFilter *filter);
int host_hid_request(HostHidDevice *device, const CodexPacket *request,
                     CodexPacket *response, int timeout_ms);
void host_hid_close(HostHidDevice *device);
const char *host_hid_last_error(void);

#endif
