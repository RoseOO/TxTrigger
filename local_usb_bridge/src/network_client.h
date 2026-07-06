// TCP client that connects to the remote relay controller
// Performs HELLO handshake, sends relay commands, receives responses,
// sends heartbeats, and handles reconnection with fail-safe behaviour.
#pragma once
#include <Arduino.h>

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
