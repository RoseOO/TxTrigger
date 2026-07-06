// MOD-IO I²C relay controller
// Manages the authoritative relay bitmap and all I²C communication
// with the Olimex MOD-IO relay board.
//
// Only the `applyRelayBitmap()` function should change the relay state.
// All callers must go through this function.
#pragma once
#include <Arduino.h>

// ── Public state ───────────────────────────────────────────────────────

extern uint8_t relayBitmap;   // Authoritative relay state

// ── Lifecycle ──────────────────────────────────────────────────────────

// Initialise I²C bus. Call once at startup.
bool relayInit();

// Force all relays off. Returns true on success.
// Called at boot and during fail-safe events.
bool relayAllOff();

// ── Core relay control ─────────────────────────────────────────────────

// Apply a new relay bitmap (0x00-0x0F).
// Only updates `relayBitmap` on success.
// Retries I2C_MAX_RETRIES times with I2C_RETRY_DELAY_MS delay.
// Returns true on success.
bool applyRelayBitmap(uint8_t newBitmap);

// ── State queries ──────────────────────────────────────────────────────

uint8_t relayGetBitmap();
bool relayIsOn(uint8_t relayNum);  // relayNum = 1..4
