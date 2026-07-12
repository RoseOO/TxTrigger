#pragma once
#include <Arduino.h>

enum NetState {
    NET_ETH,     // Ethernet active
    NET_WIFI,    // WiFi STA active
    NET_AP,      // AP mode (config portal)
    NET_ETH_AP,  // Ethernet + AP mesh
    NET_OFF      // No network
};

NetState networkGetState();
const char* networkGetSSID();
IPAddress networkGetIP();

// Call once in setup(). Returns true if any network is up.
bool networkManagerInit();

// Call in loop() for DNS captive portal
void networkManagerLoop();

// Save WiFi credentials and reconnect
void networkSaveWiFi(const char* ssid, const char* pass);

// Load saved WiFi credentials. Returns true if found.
bool networkLoadWiFi(char* ssid, size_t ssidLen, char* pass, size_t passLen);

// Force restart into AP mode for config
void networkStartAP();

// Mesh mode: host direct WiFi network
void networkStartMesh();

// Join an existing mesh as a client
void networkJoinMesh();

// Check if mesh AP is active
bool networkMeshActive();
