// USB HID Relay descriptor and command handling
// Emulates the Ucreatefun USB HID relay device: VID 0x0519, PID 0x2018
//
// The HID report descriptor defines a vendor-defined output report.
// The host sends eight-byte output reports; the first byte carries the command.

#pragma once
#include <Arduino.h>

// ── HID Report Descriptor ──────────────────────────────────────────────

// Vendor-defined Usage Page 0xFF00, Usage 0x01, Output report, 8 bytes, no Report ID
static const uint8_t HID_REPORT_DESCRIPTOR[] = {
    0x06, 0x00, 0xFF,       // Usage Page (Vendor Defined 0xFF00)
    0x09, 0x01,             // Usage (Vendor Defined 1)
    0xA1, 0x01,             // Collection (Application)
    0x09, 0x01,             //   Usage (Vendor Defined 1)
    0x15, 0x00,             //   Logical Minimum (0)
    0x26, 0xFF, 0x00,       //   Logical Maximum (255)
    0x75, 0x08,             //   Report Size (8)
    0x95, 0x08,             //   Report Count (8)
    0x91, 0x02,             //   Output (Data, Variable, Absolute)  — 8 bytes, no Report ID
    0xC0,                   // End Collection
};

// ── HID Command Definitions ────────────────────────────────────────────

const uint8_t CMD_RELAY1_OFF = 0x01;
const uint8_t CMD_RELAY2_OFF = 0x02;
const uint8_t CMD_RELAY3_OFF = 0x03;
const uint8_t CMD_RELAY4_OFF = 0x04;
const uint8_t CMD_RELAY5_OFF = 0x05;
const uint8_t CMD_RELAY6_OFF = 0x06;
const uint8_t CMD_RELAY7_OFF = 0x07;
const uint8_t CMD_RELAY8_OFF = 0x08;
const uint8_t CMD_ALL_OFF    = 0x09;

const uint8_t CMD_RELAY1_ON  = 0xF1;
const uint8_t CMD_RELAY2_ON  = 0xF2;
const uint8_t CMD_RELAY3_ON  = 0xF3;
const uint8_t CMD_RELAY4_ON  = 0xF4;
const uint8_t CMD_RELAY5_ON  = 0xF5;
const uint8_t CMD_RELAY6_ON  = 0xF6;
const uint8_t CMD_RELAY7_ON  = 0xF7;
const uint8_t CMD_RELAY8_ON  = 0xF8;
const uint8_t CMD_ALL_ON     = 0xF9;

// ── Internal event passed to network task ──────────────────────────────

enum RelayEventType {
    EVENT_SET_RELAY,
    EVENT_ALL,
};

struct RelayEvent {
    RelayEventType type;
    uint8_t relay;      // 1-4 for SET, ignored for ALL
    uint8_t state;      // 0 or 1
};

// ── Helper: parse a single command byte into a relay event ─────────────

// Returns true if the command was successfully parsed.
// Sets outEvent.  Returns false for unsupported relay numbers (5-8) or unknown commands.
bool parseHidCommandByte(uint8_t cmdByte, RelayEvent& outEvent);
