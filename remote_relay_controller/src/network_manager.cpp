#include "network_manager.h"
#include "config.h"
#include <ETH.h>
#include <WiFi.h>
#include <Preferences.h>
#include <DNSServer.h>

static NetState netState = NET_OFF;
static DNSServer dnsServer;
static bool ethReady = false;
static bool meshAPActive = false;
static char apSSID[32] = "SDR-Remote";
static char apPass[32] = "sdremote1";
static const char MESH_SSID[] = "SDR-Mesh";
static const char MESH_PASS[] = "sdrmesh1";

static void onEthEvent(WiFiEvent_t event)
{
    switch (event) {
    case ARDUINO_EVENT_ETH_START:
        ETH.setHostname("sdrrelay");
        break;
    case ARDUINO_EVENT_ETH_GOT_IP:
        ethReady = true;
        if (!meshAPActive) netState = NET_ETH;
        else netState = NET_ETH_AP;
        if (SERIAL_DEBUG) {
            Serial.printf("Ethernet got IP: %s\n", ETH.localIP().toString().c_str());
        }
        break;
    case ARDUINO_EVENT_ETH_DISCONNECTED:
    case ARDUINO_EVENT_ETH_STOP:
        ethReady = false;
        break;
    default:
        break;
    }
}

static bool initEthernet()
{
    if (SERIAL_DEBUG) Serial.println("Initialising Ethernet...");

    pinMode(ETH_PHY_POWER, OUTPUT);
    digitalWrite(ETH_PHY_POWER, HIGH);
    delay(100);

    WiFi.onEvent(onEthEvent);

    if (!ETH.begin(ETH_PHY_ADDR, ETH_PHY_POWER, ETH_PHY_MDC, ETH_PHY_MDIO,
                    ETH_PHY_TYPE, ETH_CLK_MODE)) {
        if (SERIAL_DEBUG) Serial.println("Ethernet begin failed");
        return false;
    }

    uint32_t start = millis();
    while (!ethReady && millis() - start < 8000) {
        delay(100);
    }

    if (!ethReady) {
        if (SERIAL_DEBUG) Serial.println("Ethernet not ready after 8s");
        return false;
    }

    if (SERIAL_DEBUG) {
        Serial.printf("Ethernet OK. IP: %s\n", ETH.localIP().toString().c_str());
    }
    return true;
}

static void startMeshAP()
{
    if (SERIAL_DEBUG) Serial.println("Starting mesh AP alongside Ethernet...");
    WiFi.mode(WIFI_AP);
    WiFi.softAP(MESH_SSID, MESH_PASS, 1, 0, 1);
    meshAPActive = true;
    netState = NET_ETH_AP;
    if (SERIAL_DEBUG) {
        Serial.printf("Mesh AP '%s' active. IP: %s\n",
                      MESH_SSID, WiFi.softAPIP().toString().c_str());
    }
}

static bool initWiFiSTA()
{
    char ssid[33] = {0};
    char pass[65] = {0};
    if (!networkLoadWiFi(ssid, sizeof(ssid), pass, sizeof(pass))) {
        if (SERIAL_DEBUG) Serial.println("No saved WiFi credentials");
        return false;
    }

    if (SERIAL_DEBUG) Serial.printf("Connecting to WiFi: %s\n", ssid);
    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid, pass);

    uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED) {
        if (millis() - start > 15000) {
            if (SERIAL_DEBUG) Serial.println("WiFi connect timeout");
            return false;
        }
        delay(500);
    }

    netState = NET_WIFI;
    if (SERIAL_DEBUG) {
        Serial.printf("WiFi OK. IP: %s\n", WiFi.localIP().toString().c_str());
    }
    return true;
}

static void initAPMode()
{
    if (SERIAL_DEBUG) Serial.printf("Starting config AP '%s'...\n", apSSID);
    WiFi.mode(WIFI_AP);
    WiFi.softAP(apSSID, apPass, 1, 0, 1);
    dnsServer.start(53, "*", WiFi.softAPIP());
    netState = NET_AP;
    if (SERIAL_DEBUG) {
        Serial.printf("AP '%s' started. IP: %s\n",
                      apSSID, WiFi.softAPIP().toString().c_str());
    }
}

NetState networkGetState() { return netState; }
const char* networkGetSSID() { return meshAPActive ? MESH_SSID : apSSID; }
bool networkMeshActive() { return meshAPActive; }

IPAddress networkGetIP()
{
    if (netState == NET_ETH || netState == NET_ETH_AP) return ETH.localIP();
    if (netState == NET_WIFI) return WiFi.localIP();
    if (netState == NET_AP) return WiFi.softAPIP();
    return IPAddress(0, 0, 0, 0);
}

bool networkManagerInit()
{
    // Check if mesh join was requested (saved in Preferences)
    Preferences prefs;
    prefs.begin("sdrrelay", true);
    bool wantMesh = prefs.getBool("mesh_ap", false);
    prefs.end();

    if (strcmp(NETWORK_TYPE, "ethernet") == 0) {
        if (initEthernet()) {
            // Ethernet is up. If mesh was requested, also start mesh AP
            if (wantMesh) {
                startMeshAP();
            }
            return true;
        }
        if (SERIAL_DEBUG) Serial.println("Ethernet failed, trying WiFi...");
    }

    if (initWiFiSTA()) return true;
    if (SERIAL_DEBUG) Serial.println("WiFi STA failed, starting AP...");

    initAPMode();
    return true;
}

void networkManagerLoop()
{
    if (netState == NET_AP) {
        dnsServer.processNextRequest();
    }
}

void networkSaveWiFi(const char* ssid, const char* pass)
{
    Preferences prefs;
    prefs.begin("sdrrelay", false);
    prefs.putString("wifi_ssid", ssid);
    prefs.putString("wifi_pass", pass);
    prefs.putBool("mesh_ap", false);
    prefs.end();

    if (SERIAL_DEBUG) Serial.printf("WiFi config saved: %s\n", ssid);
    delay(100);
    ESP.restart();
}

bool networkLoadWiFi(char* ssid, size_t ssidLen, char* pass, size_t passLen)
{
    Preferences prefs;
    prefs.begin("sdrrelay", true);
    String s = prefs.getString("wifi_ssid", "");
    String p = prefs.getString("wifi_pass", "");
    prefs.end();

    if (s.length() == 0) return false;
    strncpy(ssid, s.c_str(), ssidLen - 1);
    strncpy(pass, p.c_str(), passLen - 1);
    return true;
}

void networkStartAP()
{
    WiFi.disconnect(true);
    delay(200);
    initAPMode();
}

void networkStartMesh()
{
    if (ethReady) {
        // Ethernet is up, start mesh AP alongside it
        startMeshAP();
        // Save preference so mesh AP persists across reboots
        Preferences prefs;
        prefs.begin("sdrrelay", false);
        prefs.putBool("mesh_ap", true);
        prefs.end();
    } else {
        // No Ethernet, fall back to WiFi AP-only mesh
        strcpy(apSSID, MESH_SSID);
        strcpy(apPass, MESH_PASS);
        WiFi.disconnect(true);
        delay(200);
        initAPMode();
    }
}

void networkJoinMesh()
{
    Preferences prefs;
    prefs.begin("sdrrelay", false);
    prefs.putString("wifi_ssid", MESH_SSID);
    prefs.putString("wifi_pass", MESH_PASS);
    prefs.putBool("mesh_ap", false);
    prefs.end();
    if (SERIAL_DEBUG) Serial.printf("Joining mesh '%s', restarting...\n", MESH_SSID);
    delay(100);
    ESP.restart();
}
