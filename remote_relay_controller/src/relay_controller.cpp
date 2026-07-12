#include "relay_controller.h"
#include "config.h"
#include "tcp_server.h"
#include <Wire.h>

uint8_t relayBitmap = 0x00;

// ── I²C initialisation ─────────────────────────────────────────────────

bool relayInit()
{
    Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
    Wire.setClock(100000); // 100 kHz standard mode

    if (SERIAL_DEBUG) {
        Serial.printf("I²C initialised: SDA=%d, SCL=%d\n", I2C_SDA_PIN, I2C_SCL_PIN);

        // Scan for I2C devices to help diagnose wiring
        Serial.println("I²C scan:");
        Wire.setTimeOut(100);
        for (uint8_t addr = 1; addr < 127; addr++) {
            Wire.beginTransmission(addr);
            uint8_t result = Wire.endTransmission();
            if (result == 0) {
                Serial.printf("  Device found at 0x%02X\n", addr);
            }
        }
        Serial.println("I²C scan complete.");
    }

    // Probe the MOD-IO to confirm it is present
    Wire.beginTransmission(MOD_IO_ADDRESS);
    uint8_t result = Wire.endTransmission();

    if (result == 0) {
        if (SERIAL_DEBUG) {
            Serial.printf("MOD-IO detected at I²C address 0x%02X\n", MOD_IO_ADDRESS);
        }
    } else {
        if (SERIAL_DEBUG) {
            Serial.printf("MOD-IO NOT detected at 0x%02X (I²C error %u)\n",
                          MOD_IO_ADDRESS, result);
        }
        // Continue anyway — may be a transient issue
    }
    return true;
}

// ── Force all relays off ───────────────────────────────────────────────

bool relayAllOff()
{
    return applyRelayBitmap(0x00);
}

// ── Apply relay bitmap ─────────────────────────────────────────────────

bool applyRelayBitmap(uint8_t newBitmap)
{
    newBitmap &= 0x0F; // Only four relays

    bool success = false;
    for (int attempt = 0; attempt < I2C_MAX_RETRIES; attempt++) {
        Wire.beginTransmission(MOD_IO_ADDRESS);
        Wire.write(MOD_IO_SET_RELAYS_COMMAND);
        Wire.write(newBitmap);
        uint8_t result = Wire.endTransmission();

        if (result == 0) {
            success = true;
            break;
        }

        if (SERIAL_DEBUG && attempt < I2C_MAX_RETRIES - 1) {
            Serial.printf("I²C write attempt %d failed (error %u), retrying...\n",
                          attempt + 1, result);
        }
        delay(I2C_RETRY_DELAY_MS);
    }

    if (!success) {
        if (SERIAL_DEBUG) {
            Serial.printf("I²C write FAILED after %d attempts\n", I2C_MAX_RETRIES);
        }
        // Emergency: try once more to force off
        Wire.beginTransmission(MOD_IO_ADDRESS);
        Wire.write(MOD_IO_SET_RELAYS_COMMAND);
        Wire.write(0x00);
        Wire.endTransmission();
        return false;
    }

    relayBitmap = newBitmap;

    tcpNotifyState();

    if (SERIAL_DEBUG) {
        Serial.printf("Relay bitmap applied: %c%c%c%c (R4 R3 R2 R1)\n",
                      (relayBitmap & 0x08) ? '1' : '0',
                      (relayBitmap & 0x04) ? '1' : '0',
                      (relayBitmap & 0x02) ? '1' : '0',
                      (relayBitmap & 0x01) ? '1' : '0');
    }
    return true;
}

// ── State queries ──────────────────────────────────────────────────────

uint8_t relayGetBitmap()
{
    return relayBitmap;
}

bool relayIsOn(uint8_t relayNum)
{
    if (relayNum < 1 || relayNum > 4) return false;
    return (relayBitmap >> (relayNum - 1)) & 0x01;
}
