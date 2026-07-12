#include "network_client.h"
#include "config.h"
#include "protocol.h"
#include "usb_hid_relay.h"
#include "web_server.h"
#include <WiFi.h>
#include <WiFiClient.h>
#include <ESPmDNS.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <Adafruit_NeoPixel.h>

// ── Public state ───────────────────────────────────────────────────────

uint8_t desiredRelayBitmap   = 0x00;
uint8_t confirmedRelayBitmap = 0x00;
bool    tcpConnected         = false;
bool    handshakeComplete    = false;
char    remoteAddrStr[16]    = {0};
uint16_t remotePort          = REMOTE_PORT;
uint32_t totRemaining         = 0;
bool     totInfinite          = (TOT_SECONDS == 0);
uint32_t totSetSecs           = TOT_SECONDS;

// ── Internal state ─────────────────────────────────────────────────────

static WiFiClient tcpClient;
static QueueHandle_t eventQueue = nullptr;
static uint32_t lastHeartbeatMs = 0;
static uint32_t lastReconnectMs = 0;
static bool networkReady = false;

// TOT state used by both heartbeat and LED
static bool totWasCountingDown = false;
static bool totExpired         = false;
static uint32_t totExpiredMs   = 0;

// ── Forward declarations ───────────────────────────────────────────────

static bool connectToRemote();
static void disconnectRemote();
static bool performHandshake();
static bool sendLine(const char* line, size_t len);
static bool readLine(char* buf, size_t bufSize, uint32_t timeoutMs);
static void processQueue();
static void checkHeartbeat();

// ── Queue interface ────────────────────────────────────────────────────

bool networkPushEvent(RelayEventType type, uint8_t relay, uint8_t state)
{
    if (!eventQueue) return false;
    RelayEvent ev;
    ev.type  = type;
    ev.relay = relay;
    ev.state = state;
    BaseType_t ret = xQueueSend(eventQueue, &ev, 0);
    return (ret == pdTRUE);
}

// ── State accessors ────────────────────────────────────────────────────

bool networkIsConnected()       { return tcpConnected && handshakeComplete; }
uint8_t networkGetDesiredBitmap()  { return desiredRelayBitmap; }
uint8_t networkGetConfirmedBitmap() { return confirmedRelayBitmap; }
const char* networkGetRemoteAddr() { return remoteAddrStr; }
uint32_t networkGetTotRemaining() { return totRemaining; }
bool networkIsTotInfinite()       { return totInfinite; }
uint32_t networkGetTotSet()       { return totSetSecs; }

void networkSendTot(uint32_t seconds)
{
    totSetSecs = seconds;
    totInfinite = (seconds == 0);
    totExpired = false;  // reset any pending expiry flash
    totWasCountingDown = false;
    if (!tcpConnected || !tcpClient.connected()) return;
    char cmd[MAX_COMMAND_LENGTH + 1];
    int len = protocolBuildTot(cmd, sizeof(cmd), seconds);
    sendLine(cmd, len);
    char resp[MAX_RESPONSE_LENGTH + 1];
    if (readLine(resp, sizeof(resp), 1000)) {
        protocolParseTot(resp, &totRemaining, &totInfinite);
    }
    if (seconds > 0 && confirmedRelayBitmap) {
        totRemaining = seconds;
    }
}

// ── Wi-Fi connection ───────────────────────────────────────────────────

static NetStateLocal wifiState = NETL_OFF;
static DNSServer dnsServer;
static char apSSID[32] = "SDR-Local";
static char apPass[32] = "sdlocal1";
static const char MESH_SSID[] = "SDR-Mesh";
static const char MESH_PASS[] = "sdrmesh1";

NetStateLocal networkGetWiFiState() { return wifiState; }
const char* networkGetAPSSID() { return apSSID; }

void networkSaveWiFi(const char* ssid, const char* pass)
{
    Preferences prefs;
    prefs.begin("sdrbridge", false);
    prefs.putString("wifi_ssid", ssid);
    prefs.putString("wifi_pass", pass);
    prefs.end();
    if (SERIAL_DEBUG) Serial.printf("WiFi saved: %s\n", ssid);
    delay(100);
    ESP.restart();
}

bool networkLoadWiFi(char* ssid, size_t ssidLen, char* pass, size_t passLen)
{
    Preferences prefs;
    prefs.begin("sdrbridge", true);
    String s = prefs.getString("wifi_ssid", "");
    String p = prefs.getString("wifi_pass", "");
    prefs.end();
    if (s.length() == 0) return false;
    strncpy(ssid, s.c_str(), ssidLen - 1);
    strncpy(pass, p.c_str(), passLen - 1);
    return true;
}

static bool connectWiFi()
{
    char ssid[33] = {0};
    char pass[65] = {0};
    if (networkLoadWiFi(ssid, sizeof(ssid), pass, sizeof(pass))) {
        if (SERIAL_DEBUG) Serial.printf("Connecting to saved WiFi: %s\n", ssid);
    } else {
        strncpy(ssid, WIFI_SSID, sizeof(ssid) - 1);
        strncpy(pass, WIFI_PASSWORD, sizeof(pass) - 1);
        if (SERIAL_DEBUG) Serial.printf("Connecting to default WiFi: %s\n", ssid);
    }

    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid, pass);

    uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED) {
        if (millis() - start > 15000) {
            if (SERIAL_DEBUG) Serial.println("Wi-Fi connection timed out");
            return false;
        }
        delay(500);
    }

    wifiState = NETL_WIFI;
    if (SERIAL_DEBUG) {
        Serial.print("Wi-Fi connected. IP: ");
        Serial.println(WiFi.localIP());
    }
    return true;
}

static void startAPMode()
{
    if (SERIAL_DEBUG) Serial.printf("Starting config AP '%s'...\n", apSSID);
    WiFi.mode(WIFI_AP);
    WiFi.softAP(apSSID, apPass, 1, 0, 1);
    dnsServer.start(53, "*", WiFi.softAPIP());
    wifiState = NETL_AP;
    if (SERIAL_DEBUG) {
        Serial.printf("AP '%s' started. IP: %s\n",
                      apSSID, WiFi.softAPIP().toString().c_str());
    }
}

void networkStartMesh()
{
    strcpy(apSSID, MESH_SSID);
    strcpy(apPass, MESH_PASS);
    WiFi.disconnect(true);
    delay(200);
    startAPMode();
}

void networkJoinMesh()
{
    Preferences prefs;
    prefs.begin("sdrbridge", false);
    prefs.putString("wifi_ssid", MESH_SSID);
    prefs.putString("wifi_pass", MESH_PASS);
    prefs.putString("remote_ip", "192.168.4.1");
    prefs.end();
    if (SERIAL_DEBUG) Serial.printf("Joining mesh '%s', restarting...\n", MESH_SSID);
    delay(100);
    ESP.restart();
}

// ── mDNS discovery ─────────────────────────────────────────────────────

static bool discoverRemote()
{
    if (!USE_MDNS_DISCOVERY) return true; // use configured IP

    if (SERIAL_DEBUG) Serial.printf("Discovering remote via mDNS: %s._%s.local\n",
                                    MDNS_SERVICE_NAME, MDNS_SERVICE_PROTO);

    int n = MDNS.queryService(MDNS_SERVICE_NAME, MDNS_SERVICE_PROTO);
    if (n == 0) {
        if (SERIAL_DEBUG) Serial.println("mDNS: no service found");
        return false;
    }

    // Use the first discovered host
    IPAddress addr = MDNS.IP(0);
    uint16_t  port = MDNS.port(0);
    if (addr == INADDR_NONE || port == 0) {
        if (SERIAL_DEBUG) Serial.println("mDNS: invalid address/port from response");
        return false;
    }

    REMOTE_IP   = addr;
    REMOTE_PORT = port;

    snprintf(remoteAddrStr, sizeof(remoteAddrStr), "%s:%u", addr.toString().c_str(), port);
    remotePort = port;

    if (SERIAL_DEBUG) {
        Serial.printf("mDNS discovered remote at %s:%u\n", addr.toString().c_str(), port);
    }
    return true;
}

// ── Connection management ──────────────────────────────────────────────

static bool connectToRemote()
{
    IPAddress targetIP = REMOTE_IP;

    Preferences prefs;
    prefs.begin("sdrbridge", true);
    String saved = prefs.getString("remote_ip", "");
    if (saved.length() > 0) {
        IPAddress parsed;
        if (parsed.fromString(saved)) {
            targetIP = parsed;
        }
    }
    prefs.end();

    if (!USE_MDNS_DISCOVERY) {
        snprintf(remoteAddrStr, sizeof(remoteAddrStr), "%s:%u",
                 targetIP.toString().c_str(), REMOTE_PORT);
        remotePort = REMOTE_PORT;
    }

    if (SERIAL_DEBUG) {
        Serial.printf("Connecting to remote at %s:%u\n",
                      targetIP.toString().c_str(), remotePort);
    }

    if (!tcpClient.connect(targetIP, remotePort)) {
        if (SERIAL_DEBUG) Serial.println("TCP connection failed");
        return false;
    }

    tcpClient.setNoDelay(true);
    tcpClient.setTimeout(500);
    tcpConnected = true;

    if (!performHandshake()) {
        disconnectRemote();
        return false;
    }

    // ── Fail-safe: send ALL 0 on fresh connection ──
    // The remote already clears relays on disconnect, but we explicitly
    // confirm the all-off state for safety.
    char cmd[MAX_COMMAND_LENGTH + 1];
    char resp[MAX_RESPONSE_LENGTH + 1];
    int len = protocolBuildAll(cmd, sizeof(cmd), 0);
    sendLine(cmd, len);
    readLine(resp, sizeof(resp), 500); // drain ALL response

    // Query remote TOT so local UI matches what remote is configured with
    len = protocolBuildTotQuery(cmd, sizeof(cmd));
    sendLine(cmd, len);
    if (readLine(resp, sizeof(resp), 1000)) {
        uint32_t configured = 0;
        if (protocolParseTotCfg(resp, &totRemaining, &totInfinite, &configured)) {
            if (configured > 0 || totInfinite) {
                totSetSecs = configured;
            }
        }
    }

    if (SERIAL_DEBUG) Serial.println("Remote handshake successful");
    return true;
}

static void disconnectRemote()
{
    // ── Fail-safe: clear desired bitmap on disconnect ──
    // Prevents stale relay-on commands from being queued across disconnects
    // unless RESTORE_ON_RECONNECT is explicitly true
    if (!RESTORE_ON_RECONNECT) {
        desiredRelayBitmap = 0x00;
    }

    tcpClient.stop();
    tcpConnected = false;
    handshakeComplete = false;
}

static bool performHandshake()
{
    char cmd[MAX_COMMAND_LENGTH + 1];
    int len = protocolBuildHello(cmd, sizeof(cmd));
    if (!sendLine(cmd, len)) return false;

    char resp[MAX_RESPONSE_LENGTH + 1];
    if (!readLine(resp, sizeof(resp), 3000)) {
        if (SERIAL_DEBUG) Serial.println("Handshake: no response");
        return false;
    }

    if (!protocolIsOk(resp)) {
        if (SERIAL_DEBUG) {
            Serial.printf("Handshake: unexpected response: %s\n", resp);
        }
        return false;
    }

    handshakeComplete = true;
    return true;
}

// ── Line-based I/O ─────────────────────────────────────────────────────

static bool sendLine(const char* line, size_t len)
{
    if (!tcpClient.connected()) return false;
    size_t written = tcpClient.write((const uint8_t*)line, len);
    tcpClient.flush();
    return (written == len);
}

static bool readLine(char* buf, size_t bufSize, uint32_t timeoutMs)
{
    if (!tcpClient.connected()) return false;

    uint32_t start = millis();
    size_t idx = 0;

    while (idx < bufSize - 1) {
        if (millis() - start > timeoutMs) {
            buf[idx] = '\0';
            return (idx > 0);
        }

        int avail = tcpClient.available();
        if (avail > 0) {
            char c = tcpClient.read();
            if (c == '\n') {
                // Strip optional trailing \r
                if (idx > 0 && buf[idx - 1] == '\r') idx--;
                buf[idx] = '\0';
                return true;
            }
            buf[idx++] = c;
        } else {
            delay(1);
        }
    }
    buf[idx] = '\0';
    return true;
}

// ── Queue processing ───────────────────────────────────────────────────

static void processQueue()
{
    RelayEvent ev;
    bool changed = false;

    // Drain all queued events, accumulating the desired bitmap
    while (xQueueReceive(eventQueue, &ev, 0) == pdTRUE) {
        changed = true;
        if (ev.type == EVENT_ALL) {
            desiredRelayBitmap = ev.state ? 0x0F : 0x00;
        } else {
            if (ev.state) desiredRelayBitmap |=  (1 << (ev.relay - 1));
            else          desiredRelayBitmap &= ~(1 << (ev.relay - 1));
        }
    }

    if (!changed) return;

    char cmd[MAX_COMMAND_LENGTH + 1];
    int len = protocolBuildBitmap(cmd, sizeof(cmd), desiredRelayBitmap);

    if (SERIAL_DEBUG) {
        Serial.printf("Sending: %s", cmd);
    }

    sendLine(cmd, len);

    // Read response
    char resp[MAX_RESPONSE_LENGTH + 1];
    if (readLine(resp, sizeof(resp), 1000)) {
        webServerLogRemoteResponse(resp);
        if (protocolParseState(resp, &confirmedRelayBitmap)) {
            if (SERIAL_DEBUG) {
                Serial.printf("Remote state confirmed: %s", resp);
            }
        } else if (protocolParseTotCfg(resp, &totRemaining, &totInfinite, &totSetSecs)) {
            // TOT response from remote
        } else if (protocolIsError(resp)) {
            if (SERIAL_DEBUG) {
                Serial.printf("Remote error: %s", resp);
            }
        }
    }
}

// ── Heartbeat ──────────────────────────────────────────────────────────

static void checkHeartbeat()
{
    if (millis() - lastHeartbeatMs >= HEARTBEAT_INTERVAL_MS) {
        lastHeartbeatMs = millis();

        char cmd[MAX_COMMAND_LENGTH + 1];
        int len = protocolBuildPing(cmd, sizeof(cmd));

        if (sendLine(cmd, len)) {
            // Read all buffered responses, then request authoritative state
            char resp[MAX_RESPONSE_LENGTH + 1];
            uint32_t readStart = millis();
            while (millis() - readStart < 300) {
                if (readLine(resp, sizeof(resp), 50)) {
                    readStart = millis();
                    if (protocolParseStateEx(resp, &confirmedRelayBitmap, nullptr, &totSetSecs)) {
                        if (SERIAL_DEBUG) Serial.printf("State push: %s", resp);
                        totInfinite = (totSetSecs == 0);
                    } else if (protocolParseTotCfg(resp, &totRemaining, &totInfinite, &totSetSecs)) {
                        if (SERIAL_DEBUG) Serial.printf("TOT: %s", resp);
                    }
                }
            }
            // Always sync state from remote (authoritative)
            len = protocolBuildStateQuery(cmd, sizeof(cmd));
            if (sendLine(cmd, len)) {
                if (readLine(resp, sizeof(resp), 500)) {
                    uint32_t remoteTotSet = 0;
                    if (protocolParseStateEx(resp, &confirmedRelayBitmap,
                                            nullptr, &remoteTotSet)) {
                        if (desiredRelayBitmap != confirmedRelayBitmap) {
                            desiredRelayBitmap = confirmedRelayBitmap;
                            if (SERIAL_DEBUG) Serial.printf("Synced: %s", resp);
                        }
                        if (remoteTotSet > 0) totSetSecs = remoteTotSet;
                        totInfinite = (totSetSecs == 0);
                    }
                }
            }
        } else {
            if (SERIAL_DEBUG) Serial.println("Heartbeat send failed, disconnecting");
            disconnectRemote();
        }
    }
}

// ── RGB LED (WS2812 NeoPixel) status ────────────────────────────────────

#define LED_RED     pixels.Color(255, 0, 0)
#define LED_GREEN   pixels.Color(0, 255, 0)
#define LED_AMBER   pixels.Color(255, 32, 0)
#define LED_OFF     pixels.Color(0, 0, 0)

static Adafruit_NeoPixel pixels(RGB_LED_COUNT, RGB_LED_PIN, NEO_GRB + NEO_KHZ800);
static uint32_t lastLedColor = 0xFFFFFFFF;  // force first update
static bool     usbMounted  = false;
static bool     usbLockedOut = false;
static uint32_t lastLedFlashMs = 0;
static bool     ledPhase = false;

void networkLedBoot()
{
    pixels.begin();
    pixels.setBrightness(64);
    pixels.fill(LED_GREEN);
    pixels.show();
    lastLedColor = LED_GREEN;
    delay(200);
    pixels.fill(LED_OFF);
    pixels.show();
    lastLedColor = LED_OFF;
    if (SERIAL_DEBUG) Serial.printf("NeoPixel init on GPIO %d\n", RGB_LED_PIN);
}

void networkLedInit()
{
    lastLedColor = 0xFFFFFFFF; // force setLed on first cycle
}

void networkSetUsbMounted(bool mounted)
{
    usbMounted = mounted;
}

void networkSetUsbLockedOut(bool locked)
{
    usbLockedOut = locked;
}

static void setLed(uint32_t color)
{
    if (color != lastLedColor) {
        lastLedColor = color;
        pixels.fill(color);
        pixels.show();
    }
}

static void updateLed()
{
    bool anyRelayOn = (confirmedRelayBitmap != 0x00);

    // Local TOT countdown — start when relays ON, stop/reset when all OFF
    static bool wasRelayOn = false;
    static uint32_t lastTotTick = 0;
    if (!anyRelayOn && wasRelayOn) {
        // All relays turned OFF — stop and reset TOT
        // But first: was this a TOT expiry? (local countdown was running)
        if (totWasCountingDown) {
            totExpired = true;
            totExpiredMs = millis();
        }
        totRemaining = 0;
        totWasCountingDown = false;
    }
    if (anyRelayOn && !wasRelayOn && totSetSecs > 0) {
        // Relays just turned ON — start TOT countdown
        totRemaining = totSetSecs;
        totInfinite = false;
        lastTotTick = millis();
    }
    wasRelayOn = anyRelayOn;
    if (anyRelayOn && totRemaining > 0 && !totInfinite && millis() - lastTotTick >= 1000) {
        lastTotTick = millis();
        totRemaining--;
        totWasCountingDown = true;
    }

    // TOT expiry flash: rapidly flash green for 2 seconds
    if (totExpired) {
        if (millis() - totExpiredMs < 2000) {
            if (millis() - lastLedFlashMs >= 150) {
                lastLedFlashMs = millis();
                ledPhase = !ledPhase;
                setLed(ledPhase ? LED_GREEN : LED_OFF);
            }
        } else {
            totExpired = false;
            ledPhase = false;
            lastLedColor = 0xFFFFFFFF; // force update
        }
        return;
    }

    if (usbLockedOut) {
        // USB disconnect lockout — flash red/amber
        if (millis() - lastLedFlashMs >= 300) {
            lastLedFlashMs = millis();
            ledPhase = !ledPhase;
            setLed(ledPhase ? LED_RED : LED_AMBER);
        }
    } else if (!usbMounted) {
        setLed(LED_AMBER);          // waiting for USB host
    } else if (!networkReady) {
        setLed(LED_AMBER);          // booting / Wi-Fi connecting
    } else if (!tcpConnected || !handshakeComplete) {
        setLed(LED_AMBER);          // TCP connecting / comms lost
    } else if (anyRelayOn) {
        setLed(LED_RED);            // relays active
    } else {
        setLed(LED_GREEN);          // connected, all off
    }
}

// ── Main network task ──────────────────────────────────────────────────

void networkTask(void* pvParameters)
{
    // Create event queue
    eventQueue = xQueueCreate(COMMAND_QUEUE_SIZE, sizeof(RelayEvent));
    if (!eventQueue) {
        if (SERIAL_DEBUG) Serial.println("FATAL: could not create event queue");
        vTaskDelete(nullptr);
        return;
    }

    // Configure LED
    networkLedInit();

    // Connect Wi-Fi
    if (!connectWiFi()) {
        if (SERIAL_DEBUG) Serial.println("WiFi failed, starting AP mode...");
        startAPMode();
        networkReady = true; // web UI is accessible via AP
    } else {
        networkReady = true;

        // Start mDNS for discovery
        if (USE_MDNS_DISCOVERY) {
            if (!MDNS.begin("sdrbridge-local")) {
                if (SERIAL_DEBUG) Serial.println("mDNS responder start failed");
            }
        }

        // Try mDNS discovery; fall back to configured IP
        if (USE_MDNS_DISCOVERY) {
            if (!discoverRemote()) {
                if (SERIAL_DEBUG) {
                    Serial.printf("mDNS discovery failed, using configured IP: %s\n",
                                  REMOTE_IP.toString().c_str());
                }
                snprintf(remoteAddrStr, sizeof(remoteAddrStr), "%s:%u",
                         REMOTE_IP.toString().c_str(), REMOTE_PORT);
                remotePort = REMOTE_PORT;
            }
        }
    }

    // Set up initial timestamps
    lastHeartbeatMs = millis();
    lastReconnectMs = 0;   // force immediate connect attempt

    while (true) {
        if (wifiState == NETL_AP) {
            dnsServer.processNextRequest();
        } else {
            updateLed();

            if (!tcpConnected) {
                if (millis() - lastReconnectMs >= RECONNECT_INTERVAL_MS) {
                    lastReconnectMs = millis();

                    if (USE_MDNS_DISCOVERY) {
                        discoverRemote();
                    }

                    if (connectToRemote()) {
                        if (SERIAL_DEBUG) Serial.println("Connected to remote");
                        lastHeartbeatMs = millis();

                        RelayEvent discard;
                        while (xQueueReceive(eventQueue, &discard, 0) == pdTRUE) { }
                    }
                }
            } else {
                processQueue();
                checkHeartbeat();

                if (!tcpClient.connected()) {
                    if (SERIAL_DEBUG) Serial.println("TCP connection lost");
                    disconnectRemote();
                }
            }
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
