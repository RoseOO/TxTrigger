// TCP server that accepts one client connection, receives relay commands,
// and orchestrates relay control with fail-safe behaviour.
//
// Fail-safe conditions:
//   - Client disconnects → force all relays off
//   - Heartbeat timeout (FAILSAFE_TIMEOUT_MS) → force all relays off
//   - Network link lost → force all relays off
#pragma once
#include <Arduino.h>

// ── Public state ───────────────────────────────────────────────────────

extern bool clientConnected;
extern char clientAddrStr[16];
extern bool webOverrideActive;

// ── Task entry point ───────────────────────────────────────────────────

// Main TCP server task
void tcpServerTask(void* pvParameters);

// ── Fail-safe check ────────────────────────────────────────────────────

// Returns true if the system is in a safe state (relays off when needed)
// This is called by the fail-safe watchdog task.
bool failsafeCheck();

// Resets the heartbeat/activity timestamp (call when valid command received)
void failsafeActivity();

// Let web UI controls override fail-safe (no TCP client needed)
void webOverrideSet(bool active);

// Push a TOT update to the connected client (called from web UI)
void tcpNotifyTot(uint32_t seconds);

// Push current relay state to the connected client
void tcpNotifyState();

// ── Time-Out Timer (TOT) ────────────────────────────────────────────────

extern uint32_t totRemaining;   // remaining seconds on TOT, 0 = inactive/infinite
extern uint32_t totSetSeconds;  // configured TOT seconds
void totReset();                // reset TOT to configured value (call when relays turned ON)
void totStop();                 // stop TOT (call when all relays OFF)
uint32_t totGetRemaining();
void totSetSecondsVal(uint32_t sec);
