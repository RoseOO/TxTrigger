#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>
#include <IPAddress.h>

// ── Network Configuration ──────────────────────────────────────────────

// Network transport type: "ethernet" or "wifi"
static const char* NETWORK_TYPE = "ethernet";

// Wi-Fi credentials (used when NETWORK_TYPE is "wifi")
static const char* const WIFI_SSID     = "YourSSID";
static const char* const WIFI_PASSWORD = "YourPassword";

// Use DHCP (true) or static IP (false)
static bool USE_DHCP = true;

// Static IP configuration (only used when USE_DHCP is false)
static IPAddress STATIC_IP(192, 168, 1, 50);
static IPAddress STATIC_GATEWAY(192, 168, 1, 1);
static IPAddress STATIC_SUBNET(255, 255, 255, 0);
static IPAddress STATIC_DNS(192, 168, 1, 1);

// TCP server port
static uint16_t TCP_PORT = 7373;

// Maximum number of simultaneous TCP clients (only one is active;
// additional clients are rejected unless explicit multi-client is enabled)
static int MAX_TCP_CLIENTS = 1;

// ── I2C / MOD-IO Configuration ────────────────────────────────────────

static uint8_t MOD_IO_ADDRESS            = 0x58;
static uint8_t MOD_IO_SET_RELAYS_COMMAND = 0x10;

// I2C pins for Olimex ESP32-POE-ISO UEXT: GPIO13=SDA(Pin6), GPIO16=SCL(Pin5)
static int I2C_SDA_PIN = 13;
static int I2C_SCL_PIN = 16;

// Retry on I2C failure
static int I2C_MAX_RETRIES     = 3;
static int I2C_RETRY_DELAY_MS  = 20;

// ── Fail-safe Configuration ────────────────────────────────────────────

// Watchdog timeout for receiving any valid message or heartbeat (ms)
static uint32_t FAILSAFE_TIMEOUT_MS = 3000;

// Interval at which the fail-safe task checks conditions (ms)
static uint32_t FAILSAFE_CHECK_INTERVAL_MS = 1000;

// ── Time-Out Timer (TOT) ──────────────────────────────────────────────

// Maximum seconds relays can stay ON. 0 = infinite.
static uint32_t TOT_SECONDS = 300;

// ── Debug Configuration ────────────────────────────────────────────────

// Serial debug output — set to false to silence
static bool SERIAL_DEBUG = false;

// ── LED Pin Configuration ──────────────────────────────────────────────

// Olimex ESP32-POE: LED1 = GPIO 4, LED2 = GPIO 5
// Adjust for your board
static int LED_PIN_STATUS  = 4;
static int LED_PIN_ACTIVITY = 5;

// ── Relay Names (shown in web UI) ─────────────────────────────────────

static const char* RELAY_NAMES[] = {
    "Relay 1 (PTT AMP)",
    "Relay 2 (LNA)",
    "Relay 3 (Spare)",
    "Relay 4 (Spare)",
};

// ── Web Server Configuration ───────────────────────────────────────────

static uint16_t WEB_SERVER_PORT = 80;

// ── mDNS Configuration ─────────────────────────────────────────────────

// Advertise as "sdrrelay" so the local bridge can find this device
static const char* MDNS_HOSTNAME      = "sdrrelay";
static const char* MDNS_SERVICE_TYPE  = "sdrrelay";
static const char* MDNS_SERVICE_PROTO = "tcp";

#endif // CONFIG_H
