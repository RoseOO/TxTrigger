#include "tcp_server.h"
#include "config.h"
#include "protocol.h"
#include "relay_controller.h"
#include "web_server.h"
#include <WiFi.h>
#include <WiFiClient.h>
#include <WiFiServer.h>
#include <ETH.h>

// ── Public state ───────────────────────────────────────────────────────

bool clientConnected = false;
char clientAddrStr[16] = {0};
bool webOverrideActive = false;

// ── Internal state ─────────────────────────────────────────────────────

static WiFiServer tcpServer(TCP_PORT);
static WiFiClient activeClient;
static uint32_t lastActivityMs = 0;
static bool failsafeTriggered = false;
static bool hadClient = false;

// ── Time-Out Timer (TOT) state ──────────────────────────────────────

uint32_t totRemaining  = 0;      // seconds remaining, 0 = idle/infinite
uint32_t totSetSeconds = TOT_SECONDS; // configured timeout
static uint32_t totLastTick = 0;

void totReset() { if (totSetSeconds > 0) totRemaining = totSetSeconds; }
void totStop()  { totRemaining = 0; }
uint32_t totGetRemaining() { return totRemaining; }
void totSetSecondsVal(uint32_t sec) { totSetSeconds = sec; totRemaining = 0; }

// ── Fail-safe tracking ─────────────────────────────────────────────────

void failsafeActivity()
{
    lastActivityMs = millis();
}

void webOverrideSet(bool active)
{
    webOverrideActive = active;
    if (active) {
        failsafeActivity();
        hadClient = false;
    }
}

bool failsafeCheck()
{
    if (!clientConnected || !activeClient.connected()) {
        if (hadClient) {
            return false;
        }
        return webOverrideActive;
    }

    if (strcmp(NETWORK_TYPE, "ethernet") == 0) {
        if (!ETH.linkUp()) {
            return false;
        }
    } else {
        if (WiFi.status() != WL_CONNECTED) {
            return false;
        }
    }

    if (millis() - lastActivityMs > FAILSAFE_TIMEOUT_MS) {
        if (SERIAL_DEBUG && !failsafeTriggered) {
            Serial.println("FAILSAFE: heartbeat timeout — forcing all relays off");
        }
        return false;
    }

    return true;
}

// ── Process a single client ────────────────────────────────────────────

static void handleClient(WiFiClient& client)
{
    static char lineBuf[MAX_COMMAND_LENGTH + 1];
    static size_t lineIdx = 0;

    while (client.available() > 0) {
        char c = client.read();

        if (c == '\n') {
            // Strip trailing \r
            if (lineIdx > 0 && lineBuf[lineIdx - 1] == '\r') {
                lineIdx--;
            }
            lineBuf[lineIdx] = '\0';

            if (lineIdx > 0) {
                // Update activity timestamp for any received data
                failsafeActivity();

                if (SERIAL_DEBUG) {
                    Serial.printf("RX: %s\n", lineBuf);
                }
                webLog("RX", lineBuf);

                // Parse the command
                ParsedCommand cmd = protocolParseLine(lineBuf);

                if (!cmd.valid) {
                    // Determine the specific error
                    const char* err = RSP_ERR_CMD;
                    // Refine: check for relay number out of range on SET
                    if (cmd.cmd == PCMD_SET) {
                        err = RSP_ERR_RELAY;
                    }
                    char resp[MAX_RESPONSE_LENGTH + 1];
                    int len = protocolBuildError(resp, sizeof(resp), err);
                    client.write((const uint8_t*)resp, len);
                } else {
                    char resp[MAX_RESPONSE_LENGTH + 1];
                    int len = 0;

                    switch (cmd.cmd) {
                    case PCMD_HELLO: {
                        len = protocolBuildOk(resp, sizeof(resp));
                        break;
                    }
                    case PCMD_SET: {
                        uint8_t relay = cmd.param1;
                        uint8_t state = cmd.param2;
                        uint8_t newBitmap = relayBitmap;

                        if (state) {
                            newBitmap |= (1 << (relay - 1));
                        } else {
                            newBitmap &= ~(1 << (relay - 1));
                        }

                        if (applyRelayBitmap(newBitmap)) {
                            len = protocolBuildState(resp, sizeof(resp), relayBitmap);
                        } else {
                            len = protocolBuildError(resp, sizeof(resp), "I2C");
                        }
                        break;
                    }
                    case PCMD_ALL: {
                        uint8_t newBitmap = cmd.param1 ? 0x0F : 0x00;
                        if (applyRelayBitmap(newBitmap)) {
                            len = protocolBuildState(resp, sizeof(resp), relayBitmap);
                        } else {
                            len = protocolBuildError(resp, sizeof(resp), "I2C");
                        }
                        break;
                    }
                    case PCMD_STATE: {
                        len = protocolBuildState(resp, sizeof(resp), relayBitmap);
                        break;
                    }
                    case PCMD_PING: {
                        len = protocolBuildPong(resp, sizeof(resp));
                        break;
                    }
                    case PCMD_BITMAP: {
                        uint8_t newBitmap = cmd.param1 & 0x0F;
                        if (applyRelayBitmap(newBitmap)) {
                            len = protocolBuildState(resp, sizeof(resp), relayBitmap);
                            // Start/stop TOT based on relay state
                            if (newBitmap) totReset(); else totStop();
                        } else {
                            len = protocolBuildError(resp, sizeof(resp), "I2C");
                        }
                        break;
                    }
                    case PCMD_TOT: {
                        totSetSecondsVal(cmd.totVal);
                        len = protocolBuildTot(resp, sizeof(resp), totRemaining, totSetSeconds == 0, totSetSeconds);
                        break;
                    }
                    case PCMD_TOTQ: {
                        len = protocolBuildTot(resp, sizeof(resp), totRemaining, totSetSeconds == 0, totSetSeconds);
                        break;
                    }
                    default: {
                        len = protocolBuildError(resp, sizeof(resp), "INVALID_COMMAND");
                        break;
                    }
                    }

                    client.write((const uint8_t*)resp, len);
                    if (SERIAL_DEBUG) {
                        resp[len] = '\0';
                        Serial.printf("TX: %s", resp);
                    }
                    webLog("TX", resp);
                }
            }

            lineIdx = 0;
        } else if (lineIdx < MAX_COMMAND_LENGTH - 1) {
            lineBuf[lineIdx++] = c;
        }
        // Silently discard bytes beyond MAX_COMMAND_LENGTH
    }
}

// ── Disconnect client (with fail-safe relay off) ───────────────────────

static void disconnectClient()
{
    if (SERIAL_DEBUG) Serial.println("Client disconnected — forcing all relays off");
    relayAllOff();
    activeClient.stop();
    clientConnected = false;
    clientAddrStr[0] = '\0';
}

// ── LED indicators ─────────────────────────────────────────────────────

static void updateLeds()
{
    if (!clientConnected) {
        // Slow flash: waiting for client
        static uint32_t lastToggle = 0;
        if (millis() - lastToggle >= 1000) {
            lastToggle = millis();
            static bool state = false;
            state = !state;
            digitalWrite(LED_PIN_STATUS, state ? HIGH : LOW);
        }
        digitalWrite(LED_PIN_ACTIVITY, LOW);
    } else if (failsafeTriggered) {
        // Fast flash: heartbeat timeout or I²C error
        static uint32_t lastToggle = 0;
        if (millis() - lastToggle >= 200) {
            lastToggle = millis();
            static bool state = false;
            state = !state;
            digitalWrite(LED_PIN_STATUS, state ? HIGH : LOW);
            digitalWrite(LED_PIN_ACTIVITY, state ? HIGH : LOW);
        }
    } else {
        // Solid: client connected and healthy
        digitalWrite(LED_PIN_STATUS, HIGH);
        digitalWrite(LED_PIN_ACTIVITY, LOW);
    }
}

// ── TCP server task ────────────────────────────────────────────────────

void tcpServerTask(void* pvParameters)
{
    pinMode(LED_PIN_STATUS, OUTPUT);
    pinMode(LED_PIN_ACTIVITY, OUTPUT);
    digitalWrite(LED_PIN_STATUS, LOW);
    digitalWrite(LED_PIN_ACTIVITY, LOW);

    tcpServer.begin(TCP_PORT);
    tcpServer.setNoDelay(true);

    if (SERIAL_DEBUG) {
        Serial.printf("TCP server listening on port %u\n", TCP_PORT);
    }

    failsafeActivity();
    failsafeTriggered = false;

    while (true) {
        updateLeds();

        // Accept new client if none is active
        if (!clientConnected) {
            WiFiClient newClient = tcpServer.accept();
            if (newClient) {
                if (MAX_TCP_CLIENTS == 1) {
                    // Only one client allowed; we have none, so accept
                    activeClient = newClient;
                    activeClient.setNoDelay(true);
                    activeClient.setTimeout(500);
                    clientConnected = true;
                    hadClient = true;
                    webOverrideActive = false;
                    failsafeActivity();
                    failsafeTriggered = false;

                    IPAddress addr = activeClient.remoteIP();
                    snprintf(clientAddrStr, sizeof(clientAddrStr), "%s",
                             addr.toString().c_str());

                    if (SERIAL_DEBUG) {
                        Serial.printf("Client connected: %s\n", clientAddrStr);
                    }
                } else {
                    // Multi-client mode not implemented; reject
                    char err[MAX_RESPONSE_LENGTH + 1];
                    int len = protocolBuildError(err, sizeof(err), "BUSY");
                    newClient.write((const uint8_t*)err, len);
                    newClient.stop();
                }
            }
        }

        // Handle active client
        if (clientConnected) {
            if (activeClient.connected()) {
                handleClient(activeClient);
            } else {
                disconnectClient();
            }
        }

        // Fail-safe check (relays off if conditions violated)
        if (!failsafeCheck()) {
            if (clientConnected) {
                // Dead client: TCP hasn't detected disconnect yet.
                // Force-close so a new client can connect.
                if (SERIAL_DEBUG) {
                    Serial.println("FAILSAFE: disconnecting stale client");
                }
                webLog("FS", "Disc stale client");
                disconnectClient();
            }
            if (!failsafeTriggered) {
                relayAllOff();
                failsafeTriggered = true;
                if (SERIAL_DEBUG) {
                    Serial.println("FAILSAFE: force all relays off");
                }
                webLog("FS", "Force relays off");
            }
        } else {
            failsafeTriggered = false;
        }

        // Time-Out Timer countdown
        if (totRemaining > 0) {
            uint32_t now = millis();
            if (now - totLastTick >= 1000) {
                totLastTick = now;
                totRemaining--;
                if (totRemaining == 0) {
                    if (SERIAL_DEBUG) Serial.println("TOT expired — forcing relays off");
                    relayAllOff();
                    if (clientConnected && activeClient.connected()) {
                        char buf[64]; int len;
                        len = protocolBuildTot(buf, sizeof(buf), 0, false, totSetSeconds);
                        activeClient.write((const uint8_t*)buf, len);
                        len = protocolBuildState(buf, sizeof(buf), relayBitmap);
                        activeClient.write((const uint8_t*)buf, len);
                    }
                }
            }
        }

        vTaskDelay(pdMS_TO_TICKS(FAILSAFE_CHECK_INTERVAL_MS));
    }
}

void tcpNotifyTot(uint32_t seconds)
{
    totSetSecondsVal(seconds);
    if (clientConnected && activeClient.connected()) {
        char buf[64];
        int len = protocolBuildTot(buf, sizeof(buf), totRemaining, totSetSeconds == 0, totSetSeconds);
        activeClient.write((const uint8_t*)buf, len);
    }
}

void tcpNotifyState()
{
    if (clientConnected && activeClient.connected()) {
        char buf[64];
        int len = protocolBuildState(buf, sizeof(buf), relayBitmap);
        activeClient.write((const uint8_t*)buf, len);
    }
}
