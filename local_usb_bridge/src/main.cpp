// SDR Console USB HID to LAN Relay Bridge — Local ESP32-S2/S3
//
// Emulates a Ucreatefun USB HID relay device (VID 0x0519, PID 0x2018),
// receives HID output reports from SDR Console, translates relay commands
// and forwards them over TCP to a remote ESP32 relay controller.
//
// Tasks:
//   USB task    — handles HID reports via callback, pushes events to queue
//   Network task — TCP client, heartbeat, reconnection, protocol handling
//   Web server  — status page and manual control (AsyncWebServer on port 80)

#include <Arduino.h>
#include "config.h"
#include "usb_hid_relay.h"
#include "network_client.h"
#include "protocol.h"
#include "web_server.h"

// ── USB HID support (ESP32-S2/S3 only — native USB hardware) ──────────

#if (defined(ARDUINO_USB_MODE) && ARDUINO_USB_MODE == 1) || \
    defined(CONFIG_IDF_TARGET_ESP32S2) || defined(CONFIG_IDF_TARGET_ESP32S3)

#include "USB.h"
#include "USBHID.h"

USBHID hidDevice;
static bool usbMounted = false;

// ── HID Output Report Callback ─────────────────────────────────────────

// Called by the TinyUSB stack when the host sends an output report.
// Must NOT block — we parse the command and push an event onto the
// FreeRTOS queue for processing by the network task.
static void onHidOutputReport(uint8_t reportId, const uint8_t* data, uint16_t len)
{
    if (len == 0) return;

    // The HID descriptor specifies 8-byte reports with no Report ID.
    // Some USB stacks prepend a zero Report ID byte — handle both cases.
    uint8_t cmdByte;
    if (len >= 2 && data[0] == 0x00) {
        // Zero report ID prefix
        cmdByte = data[1];
    } else {
        cmdByte = data[0];
    }

    RelayEvent ev;
    if (parseHidCommandByte(cmdByte, ev)) {
        if (SERIAL_DEBUG) {
            if (ev.type == EVENT_ALL) {
                Serial.printf("HID command: ALL %s\n", ev.state ? "ON" : "OFF");
            } else {
                Serial.printf("HID command: Relay %u %s\n",
                              ev.relay, ev.state ? "ON" : "OFF");
            }
        }

        if (!networkPushEvent(ev.type, ev.relay, ev.state)) {
            if (SERIAL_DEBUG) Serial.println("HID: queue full, event dropped");
        }
    }
}

// ── USB initialisation ─────────────────────────────────────────────────

static bool initUsbHid()
{
    // Configure USB HID device
    hidDevice.begin();
    hidDevice.vid(USB_VID);
    hidDevice.pid(USB_PID);
    hidDevice.manufacturerName(USB_MFR);
    hidDevice.productName(USB_PRODUCT);
    hidDevice.serialNumber(USB_SERIAL);

    // Set up HID descriptor
    hidDevice.reportDescriptor((const uint8_t*)HID_REPORT_DESCRIPTOR,
                               sizeof(HID_REPORT_DESCRIPTOR));

    // Register output report callback
    hidDevice.onOutput(onHidOutputReport);

    // Start USB
    USB.begin();

    if (SERIAL_DEBUG) {
        Serial.printf("USB HID device started: %04X:%04X\n", USB_VID, USB_PID);
    }
    return true;
}

#else
#error "This firmware requires an ESP32-S2 or ESP32-S3 with native USB support."
#endif

// ── Entry Point ────────────────────────────────────────────────────────

void setup()
{
    Serial.begin(115200);
    delay(500);

    if (SERIAL_DEBUG) {
        Serial.println();
        Serial.println("========================================");
        Serial.println("  SDR Console USB HID Relay Bridge");
        Serial.println("========================================");
        Serial.printf("  USB VID:PID = %04X:%04X\n", USB_VID, USB_PID);
    }

    // Initialise USB HID
    if (!initUsbHid()) {
        if (SERIAL_DEBUG) Serial.println("FATAL: USB HID initialisation failed");
        while (1) { delay(1000); }
    }

    // Start the network task (TCP client, heartbeat, etc.)
    // Core 1, stack 8 KB, priority 2
    xTaskCreatePinnedToCore(
        networkTask,
        "NetworkTask",
        8192,
        nullptr,
        2,
        nullptr,
        1
    );

    // Initialise web server
    webServerInit();
    webServerStart();

    if (SERIAL_DEBUG) Serial.println("Bridge ready — awaiting HID commands");
}

void loop()
{
    delay(1000);
}
