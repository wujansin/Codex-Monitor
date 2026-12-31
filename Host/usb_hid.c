#include "usb_hid.h"

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#ifndef CODEX_HAVE_HIDAPI
#define CODEX_HAVE_HIDAPI 0
#endif

#if CODEX_HAVE_HIDAPI
#if defined(__has_include)
#if __has_include(<hidapi/hidapi.h>)
#include <hidapi/hidapi.h>
#else
#include <hidapi.h>
#endif
#else
#include <hidapi/hidapi.h>
#endif
#endif

static char last_error[256] = "HIDAPI is not enabled in this build";

#if CODEX_HAVE_HIDAPI
static void set_hid_error(hid_device *handle, const char *fallback)
{
    const wchar_t *wide_error = handle == NULL ? NULL : hid_error(handle);
    size_t converted;
    if (wide_error != NULL && wide_error[0] != L'\0') {
        converted = wcstombs(last_error, wide_error, sizeof(last_error) - 1u);
        if (converted != (size_t)-1) {
            last_error[converted] = '\0';
            return;
        }
    }
    strncpy(last_error, fallback, sizeof(last_error) - 1u);
    last_error[sizeof(last_error) - 1u] = '\0';
}
#endif

const char *host_hid_last_error(void)
{
    return last_error;
}

int host_hid_init(void)
{
#if CODEX_HAVE_HIDAPI
    if (hid_init() != 0) {
        strncpy(last_error, "hid_init failed", sizeof(last_error) - 1u);
        last_error[sizeof(last_error) - 1u] = '\0';
        return -1;
    }
    return 0;
#else
    return -1;
#endif
}

void host_hid_exit(void)
{
#if CODEX_HAVE_HIDAPI
    (void)hid_exit();
#endif
}

#if CODEX_HAVE_HIDAPI
static int matches(const struct hid_device_info *info,
                   const HostHidFilter *filter)
{
    if (filter == NULL || info == NULL) {
        return 0;
    }
    if (filter->path != NULL && strcmp(filter->path, info->path) != 0) {
        return 0;
    }
    if (filter->vid != 0 && filter->vid != info->vendor_id) {
        return 0;
    }
    if (filter->pid != 0 && filter->pid != info->product_id) {
        return 0;
    }
    if (filter->usage_page != 0 && filter->usage_page != info->usage_page) {
        return 0;
    }
    if (filter->usage != 0 && filter->usage != info->usage) {
        return 0;
    }
    return 1;
}
#endif

int host_hid_list(const HostHidFilter *filter, FILE *out)
{
#if CODEX_HAVE_HIDAPI
    struct hid_device_info *all;
    struct hid_device_info *info;
    int count = 0;
    if (out == NULL) {
        out = stdout;
    }
    all = hid_enumerate(filter == NULL ? 0 : filter->vid,
                        filter == NULL ? 0 : filter->pid);
    for (info = all; info != NULL; info = info->next) {
        if (filter != NULL && !matches(info, filter)) {
            continue;
        }
        fprintf(out, "vid=0x%04X pid=0x%04X usage_page=0x%04X usage=0x%04X interface=%d path=%s",
                info->vendor_id, info->product_id, info->usage_page,
                info->usage, info->interface_number,
                info->path == NULL ? "" : info->path);
        if (info->serial_number != NULL) {
            fprintf(out, " serial=%ls", info->serial_number);
        }
        fputc('\n', out);
        ++count;
    }
    hid_free_enumeration(all);
    return count;
#else
    (void)filter;
    (void)out;
    return -1;
#endif
}

int host_hid_open(HostHidDevice *device, const HostHidFilter *filter)
{
#if CODEX_HAVE_HIDAPI
    struct hid_device_info *all;
    struct hid_device_info *info;
    hid_device *handle = NULL;
    if (device == NULL || filter == NULL) {
        return -1;
    }
    device->handle = NULL;
    all = hid_enumerate(filter->vid, filter->pid);
    for (info = all; info != NULL; info = info->next) {
        if (matches(info, filter)) {
            handle = hid_open_path(info->path);
            if (handle != NULL) {
                break;
            }
        }
    }
    hid_free_enumeration(all);
    if (handle == NULL) {
        strncpy(last_error, "Codex Monitor HID interface not found or could not be opened",
                sizeof(last_error) - 1u);
        last_error[sizeof(last_error) - 1u] = '\0';
        return -1;
    }
    device->handle = handle;
    (void)hid_set_nonblocking(handle, 0);
    return 0;
#else
    (void)device;
    (void)filter;
    return -1;
#endif
}

int host_hid_request(HostHidDevice *device, const CodexPacket *request,
                     CodexPacket *response, int timeout_ms)
{
#if CODEX_HAVE_HIDAPI
    unsigned char write_buffer[CODEX_REPORT_SIZE + 1u];
    unsigned char read_buffer[CODEX_REPORT_SIZE + 1u];
    int attempt;
    if (device == NULL || device->handle == NULL || request == NULL ||
        response == NULL) {
        return -1;
    }
    memset(write_buffer, 0, sizeof(write_buffer));
    memcpy(&write_buffer[1], request->bytes, CODEX_REPORT_SIZE);
    for (attempt = 0; attempt < 2; ++attempt) {
        int written = hid_write((hid_device *)device->handle, write_buffer,
                                sizeof(write_buffer));
        int received;
        if (written != (int)sizeof(write_buffer)) {
            set_hid_error((hid_device *)device->handle,
                          written < 0 ? "hid_write failed" :
                          "short HID output report");
            if (attempt == 0) continue;
            return -1;
        }
        memset(read_buffer, 0, sizeof(read_buffer));
        received = hid_read_timeout((hid_device *)device->handle, read_buffer,
                                    sizeof(read_buffer), timeout_ms);
        if (received == 0) {
            if (attempt == 0) continue;
            strncpy(last_error, "HID response timeout", sizeof(last_error) - 1u);
            last_error[sizeof(last_error) - 1u] = '\0';
            return -1;
        }
        if (received < 0) {
            set_hid_error((hid_device *)device->handle,
                          "hid_read_timeout failed");
            return -1;
        }
        if (received == (int)CODEX_REPORT_SIZE) {
            memcpy(response->bytes, read_buffer, CODEX_REPORT_SIZE);
        } else if (received == (int)(CODEX_REPORT_SIZE + 1u) &&
                   read_buffer[0] == 0u) {
            memcpy(response->bytes, &read_buffer[1], CODEX_REPORT_SIZE);
        } else {
            strncpy(last_error, "unexpected HID input report length",
                    sizeof(last_error) - 1u);
            last_error[sizeof(last_error) - 1u] = '\0';
            if (attempt == 0) continue;
            return -1;
        }
        if (response->bytes[0] != CODEX_CMD_RESPONSE ||
            response->bytes[1] != request->bytes[1] ||
            response->bytes[3] != request->bytes[0]) {
            strncpy(last_error, "HID response sequence or command mismatch",
                    sizeof(last_error) - 1u);
            last_error[sizeof(last_error) - 1u] = '\0';
            if (attempt == 0) continue;
            return -1;
        }
        return 0;
    }
    return -1;
#else
    (void)device;
    (void)request;
    (void)response;
    (void)timeout_ms;
    return -1;
#endif
}

void host_hid_close(HostHidDevice *device)
{
#if CODEX_HAVE_HIDAPI
    if (device != NULL && device->handle != NULL) {
        hid_close((hid_device *)device->handle);
        device->handle = NULL;
    }
#else
    if (device != NULL) {
        device->handle = NULL;
    }
#endif
}
