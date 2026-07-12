// TCP client that connects to the remote relay controller
// Performs HELLO handshake, sends relay commands, receives responses,
// sends heartbeats, and handles reconnection with fail-safe behaviour.
#pragma once
#include <Arduino.h>
#include "usb_hid_relay.h"

// ── Public state (readable by other modules) ───────────────────────────

extern uint8_t desiredRelayBitmap;
extern uint8_t confirmedRelayBitmap;
extern bool    tcpConnected;
extern bool    handshakeComplete;
extern char    remoteAddrStr[16];
extern uint16_t remotePort;

// ── Task entry points ──────────────────────────────────────────────────

// Main network task: connect, handshake, send commands, receive responses, heartbeat
void networkTask(void* pvParameters);

// ── Queue interface ────────────────────────────────────────────────────

// Push a relay event from the USB task into the network task queue
// Non-blocking; returns false if the queue is full
bool networkPushEvent(RelayEventType type, uint8_t relay, uint8_t state);

// ── Web-accessible state ───────────────────────────────────────────────

bool networkIsConnected();
uint8_t networkGetDesiredBitmap();
uint8_t networkGetConfirmedBitmap();
const char* networkGetRemoteAddr();
uint32_t networkGetTotRemaining();
bool networkIsTotInfinite();
uint32_t networkGetTotSet();

// Send a TOT command to the remote
void networkSendTot(uint32_t seconds);

// ── WiFi management ─────────────────────────────────────────────────────

enum NetStateLocal { NETL_WIFI, NETL_AP, NETL_OFF };
NetStateLocal networkGetWiFiState();
const char* networkGetAPSSID();
void networkSaveWiFi(const char* ssid, const char* pass);
bool networkLoadWiFi(char* ssid, size_t ssidLen, char* pass, size_t passLen);
void networkStartMesh();
void networkJoinMesh();

// ── LED status ─────────────────────────────────────────────────────────

// Call from setup() to show boot state before network task starts
void networkLedBoot();
void networkLedInit();

// Call when USB HID enumerates / disconnects so the LED can reflect USB state
void networkSetUsbMounted(bool mounted);
void networkSetUsbLockedOut(bool locked);
