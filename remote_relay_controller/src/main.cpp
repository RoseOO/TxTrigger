// SDR Console Remote Relay Controller
//
// Accepts TCP relay commands from the local USB bridge and drives
// an Olimex MOD-IO four-relay board over I²C.
//
// Fail-safe: forces all relays off on boot, on TCP disconnect,
// on heartbeat timeout, and on network link loss.
//
// Advertises itself via mDNS so the local bridge can discover it.
//
// Tasks:
//   TCP server task — accepts one client, parses commands, drives relays
//   Web server       — status page and manual relay control (AsyncWebServer)

#include <Arduino.h>
#include "config.h"
#include "relay_controller.h"
#include "tcp_server.h"
#include "protocol.h"
#include "web_server.h"
#include "discovery.h"
#include <ETH.h>
#include <WiFi.h>
#include <cstring>

// ── Network initialisation ─────────────────────────────────────────────

static bool initEthernet()
{
    if (SERIAL_DEBUG) Serial.println("Initialising Ethernet...");

    if (!USE_DHCP) {
        if (!ETH.config(STATIC_IP, STATIC_GATEWAY, STATIC_SUBNET, STATIC_DNS)) {
            if (SERIAL_DEBUG) Serial.println("Static IP configuration failed");
            return false;
        }
        if (SERIAL_DEBUG) {
            Serial.printf("Static IP: %s\n", STATIC_IP.toString().c_str());
        }
    }

    // Default Olimex ESP32-POE (LAN8710): ETH.begin() with default pin config
    // For SPI Ethernet (W5500/etc.), adjust CS pin: ETH.begin(SPI_CS, ...)
    if (!ETH.begin()) {
        if (SERIAL_DEBUG) Serial.println("Ethernet initialisation failed");
        return false;
    }

    uint32_t start = millis();
    while (!ETH.linkUp()) {
        if (millis() - start > 15000) {
            if (SERIAL_DEBUG) Serial.println("Ethernet link timeout");
            return false;
        }
        delay(250);
    }

    if (SERIAL_DEBUG) {
        Serial.printf("Ethernet link up. IP: %s\n", ETH.localIP().toString().c_str());
    }
    return true;
}

static bool initWiFi()
{
    // Wi-Fi credentials — set these in config.h or define WIFI_SSID/WIFI_PASSWORD
    const char* ssid     = WIFI_SSID;
    const char* password = WIFI_PASSWORD;

    if (SERIAL_DEBUG) Serial.println("Connecting to Wi-Fi...");
    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid, password);

    uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED) {
        if (millis() - start > 30000) {
            if (SERIAL_DEBUG) Serial.println("Wi-Fi connection timeout");
            return false;
        }
        delay(500);
    }

    if (SERIAL_DEBUG) {
        Serial.printf("Wi-Fi connected. IP: %s\n", WiFi.localIP().toString().c_str());
    }
    return true;
}

static bool initNetwork()
{
    if (strcmp(NETWORK_TYPE, "ethernet") == 0) {
        return initEthernet();
    } else {
        return initWiFi();
    }
}

// ── Entry Point ────────────────────────────────────────────────────────

void setup()
{
    Serial.begin(115200);
    delay(500);

    if (SERIAL_DEBUG) {
        Serial.println();
        Serial.println("========================================");
        Serial.println("  SDR Console Remote Relay Controller");
        Serial.println("========================================");
    }

    // 1. Initialise I²C and force all relays off BEFORE network is up
    if (!relayInit()) {
        if (SERIAL_DEBUG) Serial.println("WARNING: I²C init failed");
    }

    if (!relayAllOff()) {
        if (SERIAL_DEBUG) Serial.println("WARNING: initial relay off failed");
    }

    if (SERIAL_DEBUG) Serial.println("All relays forced off (boot safe state)");

    // 2. Initialise network
    if (!initNetwork()) {
        if (SERIAL_DEBUG) Serial.println("FATAL: network init failed");
        while (1) { delay(1000); }
    }

    // 3. Start mDNS advertising so the local bridge can find us
    discoveryInit();

    // 4. Start TCP server task
    xTaskCreatePinnedToCore(
        tcpServerTask,
        "TcpServer",
        8192,
        nullptr,
        2,
        nullptr,
        1
    );

    // 5. Web status page
    webServerInit();
    webServerStart();

    if (SERIAL_DEBUG) {
        Serial.println("Ready — accepting TCP relay commands");
        Serial.printf("mDNS:  %s.local\n", MDNS_HOSTNAME);
        Serial.printf("TCP:   port %u\n", TCP_PORT);
        Serial.printf("Web:   port %u\n", WEB_SERVER_PORT);
    }
}

void loop()
{
    delay(1000);
}
