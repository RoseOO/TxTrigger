#include "network_client.h"
#include "config.h"
#include "protocol.h"
#include "usb_hid_relay.h"
#include "web_server.h"
#include <WiFi.h>

// Trigger HID input report to host (defined in main.cpp)
extern void sendHidStateToHost(uint8_t bitmap);
#include <WiFiClient.h>
#include <ESPmDNS.h>
#include <Adafruit_NeoPixel.h>

// ── Public state ───────────────────────────────────────────────────────

uint8_t desiredRelayBitmap   = 0x00;
uint8_t confirmedRelayBitmap = 0x00;
bool    tcpConnected         = false;
bool    handshakeComplete    = false;
char    remoteAddrStr[16]    = {0};
uint16_t remotePort          = REMOTE_PORT;

// ── Internal state ─────────────────────────────────────────────────────

static WiFiClient tcpClient;
static QueueHandle_t eventQueue = nullptr;
static uint32_t lastHeartbeatMs = 0;
static uint32_t lastReconnectMs = 0;
static bool networkReady = false;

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

// ── Wi-Fi connection ───────────────────────────────────────────────────

static bool connectWiFi()
{
    if (SERIAL_DEBUG) Serial.println("Connecting to Wi-Fi...");
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED) {
        if (millis() - start > 30000) {
            if (SERIAL_DEBUG) Serial.println("Wi-Fi connection timed out");
            return false;
        }
        delay(500);
    }

    if (SERIAL_DEBUG) {
        Serial.print("Wi-Fi connected. IP: ");
        Serial.println(WiFi.localIP());
    }
    return true;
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
    if (!USE_MDNS_DISCOVERY) {
        snprintf(remoteAddrStr, sizeof(remoteAddrStr), "%s:%u",
                 REMOTE_IP.toString().c_str(), REMOTE_PORT);
        remotePort = REMOTE_PORT;
    }

    if (SERIAL_DEBUG) {
        Serial.printf("Connecting to remote at %s:%u\n",
                      REMOTE_IP.toString().c_str(), remotePort);
    }

    if (!tcpClient.connect(REMOTE_IP, remotePort)) {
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
    int len = protocolBuildAll(cmd, sizeof(cmd), 0);
    sendLine(cmd, len);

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
    while (xQueueReceive(eventQueue, &ev, 0) == pdTRUE) {
        char cmd[MAX_COMMAND_LENGTH + 1];
        int len = 0;

        if (ev.type == EVENT_ALL) {
            desiredRelayBitmap = ev.state ? 0x0F : 0x00;
            len = protocolBuildBitmap(cmd, sizeof(cmd), desiredRelayBitmap);
        } else {
            // Update desired bitmap
            if (ev.state) {
                desiredRelayBitmap |=  (1 << (ev.relay - 1));
            } else {
                desiredRelayBitmap &= ~(1 << (ev.relay - 1));
            }
            len = protocolBuildBitmap(cmd, sizeof(cmd), desiredRelayBitmap);
        }

        if (SERIAL_DEBUG) {
            Serial.printf("Sending: %s", cmd);
        }

        sendLine(cmd, len);

        // Read response
        char resp[MAX_RESPONSE_LENGTH + 1];
        if (readLine(resp, sizeof(resp), 1000)) {
            webServerLogRemoteResponse(resp);
            uint8_t oldBm = confirmedRelayBitmap;
            if (protocolParseState(resp, &confirmedRelayBitmap)) {
                if (confirmedRelayBitmap != oldBm) {
                    sendHidStateToHost(confirmedRelayBitmap);
                }
                if (SERIAL_DEBUG) {
                    Serial.printf("Remote state confirmed: %s", resp);
                }
            } else if (protocolIsError(resp)) {
                if (SERIAL_DEBUG) {
                    Serial.printf("Remote error: %s", resp);
                }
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
            char resp[MAX_RESPONSE_LENGTH + 1];
            if (readLine(resp, sizeof(resp), 1000)) {
                if (!protocolIsPong(resp) && SERIAL_DEBUG) {
                    Serial.printf("Heartbeat unexpected response: %s", resp);
                }
            }
        } else {
            // Send failed — connection lost
            if (SERIAL_DEBUG) Serial.println("Heartbeat send failed, disconnecting");
            disconnectRemote();
        }
    }
}

// ── RGB LED (WS2812 NeoPixel) status ────────────────────────────────────

// Colour helpers: NeoPixel uses RGB byte order (see RGB_LED_ORDER in config.h)
#define LED_RED     pixels.Color(255, 0, 0)
#define LED_GREEN   pixels.Color(0, 255, 0)
#define LED_AMBER   pixels.Color(255, 64, 0)
#define LED_MAGENTA pixels.Color(255, 0, 128)
#define LED_OFF     pixels.Color(0, 0, 0)

static Adafruit_NeoPixel pixels(RGB_LED_COUNT, RGB_LED_PIN, NEO_GRB + NEO_KHZ800);
static uint32_t lastLedMs   = 0;
static uint32_t ledInterval = 1000;
static bool     ledPhase    = false;
static bool     usbMounted  = false;

void networkLedBoot()
{
    pixels.begin();
    pixels.setBrightness(64);
    // Quick test flash: red for 200ms so you can confirm the NeoPixel is wired correctly
    pixels.fill(LED_RED);
    pixels.show();
    delay(200);
    pixels.fill(LED_OFF);
    pixels.show();

    if (SERIAL_DEBUG) {
        Serial.printf("NeoPixel init on GPIO %d\n", RGB_LED_PIN);
    }
}

void networkLedInit()
{
    lastLedMs = millis();
}

void networkSetUsbMounted(bool mounted)
{
    usbMounted = mounted;
}

static void setLed(uint32_t color)
{
    pixels.fill(color);
    pixels.show();
}

static void updateLed()
{
    uint32_t now = millis();
    bool anyRelayOn = (confirmedRelayBitmap != 0x00);

    if (!usbMounted) {
        // USB HID not enumerated yet — rapid alternating amber/magenta
        ledInterval = 120;
        if (now - lastLedMs >= ledInterval) {
            lastLedMs = now;
            ledPhase = !ledPhase;
            setLed(ledPhase ? LED_MAGENTA : LED_OFF);
        }
    } else if (!networkReady) {
        // Booting / Wi-Fi connecting: slow flashing amber
        ledInterval = 1000;
        if (now - lastLedMs >= ledInterval) {
            lastLedMs = now;
            ledPhase = !ledPhase;
            setLed(ledPhase ? LED_AMBER : LED_OFF);
        }
    } else if (!tcpConnected || !handshakeComplete) {
        // TCP connecting / handshake pending: fast flashing amber
        ledInterval = 200;
        if (now - lastLedMs >= ledInterval) {
            lastLedMs = now;
            ledPhase = !ledPhase;
            setLed(ledPhase ? LED_AMBER : LED_OFF);
        }
    } else if (anyRelayOn) {
        // Connected, at least one relay ON: flashing red (PTT active alert)
        ledInterval = 500;
        if (now - lastLedMs >= ledInterval) {
            lastLedMs = now;
            ledPhase = !ledPhase;
            setLed(ledPhase ? LED_RED : LED_OFF);
        }
    } else {
        // Connected, all relays OFF: solid green
        setLed(LED_GREEN);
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
        if (SERIAL_DEBUG) Serial.println("FATAL: Wi-Fi connection failed");
        vTaskDelete(nullptr);
        return;
    }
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

    // Set up initial timestamps
    lastHeartbeatMs = millis();
    lastReconnectMs = 0;   // force immediate connect attempt

    while (true) {
        updateLed();

        if (!tcpConnected) {
            // Wait for reconnect interval
            if (millis() - lastReconnectMs >= RECONNECT_INTERVAL_MS) {
                lastReconnectMs = millis();

                // Re-run mDNS discovery on each reconnect attempt
                if (USE_MDNS_DISCOVERY) {
                    discoverRemote();
                }

                if (connectToRemote()) {
                    if (SERIAL_DEBUG) Serial.println("Connected to remote");
                    lastHeartbeatMs = millis();

                    // On fresh connection, drain stale events from the queue
                    // (they may reference an old desired state)
                    RelayEvent discard;
                    while (xQueueReceive(eventQueue, &discard, 0) == pdTRUE) { }
                }
            }
        } else {
            // Connected: process commands and heartbeat
            processQueue();
            checkHeartbeat();

            // Check if connection is still alive
            if (!tcpClient.connected()) {
                if (SERIAL_DEBUG) Serial.println("TCP connection lost");
                disconnectRemote();
            }
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
