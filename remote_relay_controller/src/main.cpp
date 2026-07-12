#include <Arduino.h>
#include "config.h"
#include "relay_controller.h"
#include "tcp_server.h"
#include "protocol.h"
#include "web_server.h"
#include "discovery.h"
#include "network_manager.h"
#include <cstring>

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

    if (!relayInit()) {
        if (SERIAL_DEBUG) Serial.println("WARNING: I2C init failed");
    }

    if (!relayAllOff()) {
        if (SERIAL_DEBUG) Serial.println("WARNING: initial relay off failed");
    }

    if (SERIAL_DEBUG) Serial.println("All relays forced off (boot safe state)");

    networkManagerInit();

    discoveryInit();

    xTaskCreatePinnedToCore(
        tcpServerTask,
        "TcpServer",
        8192,
        nullptr,
        2,
        nullptr,
        1
    );

    webServerInit();
    webServerStart();

    if (SERIAL_DEBUG) {
        Serial.println("Ready - accepting TCP relay commands");
        Serial.printf("mDNS:  %s.local\n", MDNS_HOSTNAME);
        Serial.printf("TCP:   port %u\n", TCP_PORT);
        Serial.printf("Web:   port %u\n", WEB_SERVER_PORT);
    }
}

void loop()
{
    networkManagerLoop();
    delay(100);
}
