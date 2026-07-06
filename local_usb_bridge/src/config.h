#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>
#include <IPAddress.h>

// ── Network Configuration ──────────────────────────────────────────────

// Wi-Fi credentials (used when Wi-Fi transport is active)
const char* const WIFI_SSID     = "YourSSID";
const char* const WIFI_PASSWORD = "YourPassword";

// Remote controller address (overridden by mDNS if discovery is enabled)
// Default fallback when mDNS discovery fails
IPAddress REMOTE_IP(192, 168, 1, 50);
uint16_t  REMOTE_PORT = 7373;

// Use mDNS to discover the remote controller automatically
// The remote advertises itself as "sdrrelay" via mDNS
bool USE_MDNS_DISCOVERY = true;
const char* MDNS_SERVICE_NAME = "sdrrelay";
const char* MDNS_SERVICE_PROTO = "tcp";

// ── USB HID Configuration ──────────────────────────────────────────────

const uint16_t USB_VID  = 0x0519;
const uint16_t USB_PID  = 0x2018;
const char*    USB_MFR  = "Ucreatefun.com";
const char*    USB_PRODUCT = "HIDRelay";
const char*    USB_SERIAL_DEFAULT = "A0001";

bool USB_CUSTOM_SERIAL = false;
const char* USB_SERIAL = USB_SERIAL_DEFAULT;

// ── Protocol Configuration ─────────────────────────────────────────────

uint32_t HEARTBEAT_INTERVAL_MS  = 1000;
uint32_t RECONNECT_INTERVAL_MS  = 1000;
uint32_t COMMAND_QUEUE_SIZE     = 16;

// ── Fail-safe Behaviour ────────────────────────────────────────────────

// If true, restore the last desired relay bitmap after reconnection
// DEFAULT: false — requires a new HID command before any relay turns on
bool RESTORE_ON_RECONNECT = false;

// ── Debug Configuration ────────────────────────────────────────────────

// Enable serial debug output
bool SERIAL_DEBUG = true;

// ── LED Pin Configuration ──────────────────────────────────────────────

// Built-in LED pin (varies by board; adjust as needed)
// ESP32-S3-DevKitC-1: GPIO 48 for RGB LED (use the red channel), or GPIO 38 for Neopixel
// ESP32-S2-Saola-1: GPIO 15
int LED_PIN = 15;

// ── Web Server Configuration ───────────────────────────────────────────

uint16_t WEB_SERVER_PORT = 80;

#endif // CONFIG_H
