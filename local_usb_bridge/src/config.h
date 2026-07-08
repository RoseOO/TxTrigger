#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>
#include <IPAddress.h>

// ── Network Configuration ──────────────────────────────────────────────

// Wi-Fi credentials (used when Wi-Fi transport is active)
static const char* const WIFI_SSID     = "IOT";
static const char* const WIFI_PASSWORD = "iloveiot!";

// Remote controller address (overridden by mDNS if discovery is enabled)
// Default fallback when mDNS discovery fails
static IPAddress REMOTE_IP(192, 168, 1, 50);
static uint16_t  REMOTE_PORT = 7373;

// Use mDNS to discover the remote controller automatically
// The remote advertises itself as "sdrrelay" via mDNS
static bool USE_MDNS_DISCOVERY = true;
static const char* MDNS_SERVICE_NAME = "sdrrelay";
static const char* MDNS_SERVICE_PROTO = "tcp";

// ── USB HID Configuration ──────────────────────────────────────────────

// Renamed to avoid collision with pins_arduino.h #defines (USB_VID/USB_PID)
static const uint16_t USB_DEVICE_VID  = 0x16C0;
static const uint16_t USB_DEVICE_PID  = 0x05DF;
static const char*    USB_DEVICE_MFR  = "www.obdev.at";
static const char*    USB_DEVICE_PRODUCT = "USBRelay4";
static const char*    USB_DEVICE_SERIAL_DEFAULT = "A0001";

static bool USB_CUSTOM_SERIAL = false;
static const char* USB_DEVICE_SERIAL = USB_DEVICE_SERIAL_DEFAULT;

// ── Protocol Configuration ─────────────────────────────────────────────

static uint32_t HEARTBEAT_INTERVAL_MS  = 1000;
static uint32_t RECONNECT_INTERVAL_MS  = 1000;
static uint32_t COMMAND_QUEUE_SIZE     = 16;

// ── Time-Out Timer (TOT) ──────────────────────────────────────────────

// Maximum seconds relays can stay ON. Sent to remote on connect.
// Remote enforces the countdown and shuts off relays when expired.
// 0 = infinite (no timeout).  Stored persistently via ESP32 Preferences.
static uint32_t TOT_SECONDS = 300;

// ── Fail-safe Behaviour ────────────────────────────────────────────────

// If true, restore the last desired relay bitmap after reconnection
static bool RESTORE_ON_RECONNECT = false;

// If true, USB disconnect triggers lockout (relays off, manual reset required)
static bool ENABLE_USB_LOCKOUT = true;

// ── Debug Configuration ────────────────────────────────────────────────

// Enable serial debug output
static bool SERIAL_DEBUG = false;

// ── LED Pin Configuration ──────────────────────────────────────────────

static int RGB_LED_PIN    = 48;
static int RGB_LED_COUNT  = 1;

// ── Relay Names (shown in web UI) ─────────────────────────────────────

static const char* RELAY_NAMES[] = {
    "Relay 1 (PTT AMP)",
    "Relay 2 (LNA)",
    "Relay 3 (Spare)",
    "Relay 4 (Spare)",
};

// ── Web Server Configuration ───────────────────────────────────────────

static uint16_t WEB_SERVER_PORT = 80;

#endif // CONFIG_H
