#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>

// ── Network Configuration ──────────────────────────────────────────────

// Network transport type: "ethernet" or "wifi"
const char* NETWORK_TYPE = "ethernet";

// Wi-Fi credentials (used when NETWORK_TYPE is "wifi")
const char* const WIFI_SSID     = "YourSSID";
const char* const WIFI_PASSWORD = "YourPassword";

// Use DHCP (true) or static IP (false)
bool USE_DHCP = true;

// Static IP configuration (only used when USE_DHCP is false)
IPAddress STATIC_IP(192, 168, 1, 50);
IPAddress STATIC_GATEWAY(192, 168, 1, 1);
IPAddress STATIC_SUBNET(255, 255, 255, 0);
IPAddress STATIC_DNS(192, 168, 1, 1);

// TCP server port
uint16_t TCP_PORT = 7373;

// Maximum number of simultaneous TCP clients (only one is active;
// additional clients are rejected unless explicit multi-client is enabled)
int MAX_TCP_CLIENTS = 1;

// ── I²C / MOD-IO Configuration ────────────────────────────────────────

uint8_t MOD_IO_ADDRESS            = 0x58;
uint8_t MOD_IO_SET_RELAYS_COMMAND = 0x10;

// I²C pins (default for ESP32: SDA=21, SCL=22)
int I2C_SDA_PIN = 21;
int I2C_SCL_PIN = 22;

// Retry on I²C failure
int I2C_MAX_RETRIES     = 3;
int I2C_RETRY_DELAY_MS  = 20;

// ── Fail-safe Configuration ────────────────────────────────────────────

// Watchdog timeout for receiving any valid message or heartbeat (ms)
uint32_t FAILSAFE_TIMEOUT_MS = 3000;

// Interval at which the fail-safe task checks conditions (ms)
uint32_t FAILSAFE_CHECK_INTERVAL_MS = 100;

// ── Debug Configuration ────────────────────────────────────────────────

bool SERIAL_DEBUG = true;

// ── LED Pin Configuration ──────────────────────────────────────────────

// Olimex ESP32-POE: LED1 = GPIO 4, LED2 = GPIO 5
// Adjust for your board
int LED_PIN_STATUS  = 4;
int LED_PIN_ACTIVITY = 5;

// ── Web Server Configuration ───────────────────────────────────────────

uint16_t WEB_SERVER_PORT = 80;

// ── mDNS Configuration ─────────────────────────────────────────────────

// Advertise as "sdrrelay" so the local bridge can find this device
const char* MDNS_HOSTNAME      = "sdrrelay";
const char* MDNS_SERVICE_TYPE  = "sdrrelay";
const char* MDNS_SERVICE_PROTO = "tcp";

#endif // CONFIG_H
