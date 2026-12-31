#include "usb_hid.h"

#include "config.h"
#include "protocol.h"

#if defined(USBCON)
#include <HID.h>
#include <PluggableUSB.h>

typedef struct __attribute__((packed)) CodexHidInterfaceDescriptor {
    InterfaceDescriptor hid;
    HIDDescDescriptor desc;
    EndpointDescriptor in;
    EndpointDescriptor out;
} CodexHidInterfaceDescriptor;

static const uint8_t codex_hid_report_descriptor[] PROGMEM = {
    0x06, lowByte(HID_USAGE_PAGE), highByte(HID_USAGE_PAGE), // Usage Page
    0x09, lowByte(HID_USAGE),      // Usage
    0xA1, 0x01,                   // Collection (Application)
    0x75, 0x08,                   // Report Size (8 bits)
    0x95, HID_REPORT_SIZE,        // Report Count (64 bytes)
    0x15, 0x00,                   // Logical Minimum (0)
    0x26, 0xFF, 0x00,             // Logical Maximum (255)
    0x09, 0x01,                   // Usage (input payload)
    0x81, 0x02,                   // Input (Data, Variable, Absolute)
    0x09, 0x02,                   // Usage (output payload)
    0x91, 0x02,                   // Output (Data, Variable, Absolute)
    0xC0                          // End Collection
};

class CodexRawHidModule : public PluggableUSBModule {
public:
    CodexRawHidModule(void) : PluggableUSBModule(2, 1, endpoint_type),
                              protocol(HID_REPORT_PROTOCOL), idle(0) {
        endpoint_type[0] = EP_TYPE_INTERRUPT_IN;
        endpoint_type[1] = EP_TYPE_INTERRUPT_OUT;
        PluggableUSB().plug(this);
    }

    bool read_report(uint8_t *report) {
        uint8_t available;
        int count;
        if (report == NULL || !USBDevice.configured() || USBDevice.isSuspended()) {
            return false;
        }
        available = USB_Available((uint8_t)(pluggedEndpoint + 1u));
        if (available == 0) {
            return false;
        }
        count = USB_Recv((uint8_t)(pluggedEndpoint + 1u), report, HID_REPORT_SIZE);
        return count == HID_REPORT_SIZE;
    }

    bool write_report(const uint8_t *report) {
        int sent;
        if (report == NULL || !USBDevice.configured() || USBDevice.isSuspended()) {
            return false;
        }
        sent = USB_Send((uint8_t)(pluggedEndpoint | TRANSFER_RELEASE),
                        report, HID_REPORT_SIZE);
        return sent == HID_REPORT_SIZE;
    }

protected:
    int getInterface(uint8_t *interface_count) override {
        CodexHidInterfaceDescriptor descriptor = {
            D_INTERFACE(pluggedInterface, 2, USB_DEVICE_CLASS_HUMAN_INTERFACE,
                        HID_SUBCLASS_NONE, HID_PROTOCOL_NONE),
            D_HIDREPORT(sizeof(codex_hid_report_descriptor)),
            D_ENDPOINT(USB_ENDPOINT_IN(pluggedEndpoint), USB_ENDPOINT_TYPE_INTERRUPT,
                       USB_EP_SIZE, 0x0A),
            D_ENDPOINT(USB_ENDPOINT_OUT(pluggedEndpoint + 1u), USB_ENDPOINT_TYPE_INTERRUPT,
                       USB_EP_SIZE, 0x0A)
        };
        *interface_count += 1;
        return USB_SendControl(0, &descriptor, sizeof(descriptor));
    }

    int getDescriptor(USBSetup &setup) override {
        if (setup.bmRequestType != REQUEST_DEVICETOHOST_STANDARD_INTERFACE ||
            setup.wValueH != HID_REPORT_DESCRIPTOR_TYPE ||
            setup.wIndex != pluggedInterface) {
            return 0;
        }
        protocol = HID_REPORT_PROTOCOL;
        return USB_SendControl(TRANSFER_PGM, codex_hid_report_descriptor,
                               sizeof(codex_hid_report_descriptor));
    }

    bool setup(USBSetup &setup) override {
        if (setup.wIndex != pluggedInterface) {
            return false;
        }
        if (setup.bmRequestType == REQUEST_DEVICETOHOST_CLASS_INTERFACE) {
            if (setup.bRequest == HID_GET_PROTOCOL) {
                return USB_SendControl(0, &protocol, 1) == 1;
            }
            if (setup.bRequest == HID_GET_IDLE) {
                return USB_SendControl(0, &idle, 1) == 1;
            }
        }
        if (setup.bmRequestType == REQUEST_HOSTTODEVICE_CLASS_INTERFACE) {
            if (setup.bRequest == HID_SET_PROTOCOL) {
                protocol = setup.wValueL;
                return true;
            }
            if (setup.bRequest == HID_SET_IDLE) {
                idle = setup.wValueH;
                return true;
            }
        }
        return false;
    }

private:
    uint8_t endpoint_type[2];
    uint8_t protocol;
    uint8_t idle;
};

static CodexRawHidModule codex_raw_hid;
static bool hid_session_configured = false;

void usb_hid_begin(void)
{
    /* The PluggableUSB module is registered before setup(). */
}

void usb_hid_process(void)
{
    uint8_t report[HID_REPORT_SIZE];
    bool configured = USBDevice.configured();
    if (!configured) {
        if (hid_session_configured) protocol_reset_session();
        hid_session_configured = false;
        return;
    }
    if (!hid_session_configured) {
        protocol_reset_session();
        hid_session_configured = true;
    }
    if (codex_raw_hid.read_report(report)) {
        protocol_process_report(report);
    }
}

bool usb_hid_send_report(const uint8_t *report)
{
    return codex_raw_hid.write_report(report);
}

bool usb_hid_is_configured(void)
{
    return USBDevice.configured();
}

bool usb_hid_is_suspended(void)
{
    return USBDevice.isSuspended();
}

void usb_hid_reset_session(void)
{
    protocol_reset_session();
    hid_session_configured = false;
}

#else

void usb_hid_begin(void) {}
void usb_hid_process(void) {}
bool usb_hid_send_report(const uint8_t *report) { (void)report; return false; }
bool usb_hid_is_configured(void) { return false; }
bool usb_hid_is_suspended(void) { return false; }
void usb_hid_reset_session(void) {}

#endif
