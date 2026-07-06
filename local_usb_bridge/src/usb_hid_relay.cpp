#include "usb_hid_relay.h"
#include "config.h"

bool parseHidCommandByte(uint8_t cmdByte, RelayEvent& outEvent)
{
    // Supported relay on commands (1-4 only)
    if (cmdByte == CMD_RELAY1_ON) {
        outEvent.type  = EVENT_SET_RELAY;
        outEvent.relay = 1;
        outEvent.state = 1;
        return true;
    }
    if (cmdByte == CMD_RELAY2_ON) {
        outEvent.type  = EVENT_SET_RELAY;
        outEvent.relay = 2;
        outEvent.state = 1;
        return true;
    }
    if (cmdByte == CMD_RELAY3_ON) {
        outEvent.type  = EVENT_SET_RELAY;
        outEvent.relay = 3;
        outEvent.state = 1;
        return true;
    }
    if (cmdByte == CMD_RELAY4_ON) {
        outEvent.type  = EVENT_SET_RELAY;
        outEvent.relay = 4;
        outEvent.state = 1;
        return true;
    }

    // Supported relay off commands (1-4 only)
    if (cmdByte == CMD_RELAY1_OFF) {
        outEvent.type  = EVENT_SET_RELAY;
        outEvent.relay = 1;
        outEvent.state = 0;
        return true;
    }
    if (cmdByte == CMD_RELAY2_OFF) {
        outEvent.type  = EVENT_SET_RELAY;
        outEvent.relay = 2;
        outEvent.state = 0;
        return true;
    }
    if (cmdByte == CMD_RELAY3_OFF) {
        outEvent.type  = EVENT_SET_RELAY;
        outEvent.relay = 3;
        outEvent.state = 0;
        return true;
    }
    if (cmdByte == CMD_RELAY4_OFF) {
        outEvent.type  = EVENT_SET_RELAY;
        outEvent.relay = 4;
        outEvent.state = 0;
        return true;
    }

    // All on / all off
    if (cmdByte == CMD_ALL_ON) {
        outEvent.type  = EVENT_ALL;
        outEvent.state = 1;
        return true;
    }
    if (cmdByte == CMD_ALL_OFF) {
        outEvent.type  = EVENT_ALL;
        outEvent.state = 0;
        return true;
    }

    // Relay numbers 5-8 are not implemented; log and ignore
    if (cmdByte == CMD_RELAY5_ON || cmdByte == CMD_RELAY5_OFF ||
        cmdByte == CMD_RELAY6_ON || cmdByte == CMD_RELAY6_OFF ||
        cmdByte == CMD_RELAY7_ON || cmdByte == CMD_RELAY7_OFF ||
        cmdByte == CMD_RELAY8_ON || cmdByte == CMD_RELAY8_OFF) {
        if (SERIAL_DEBUG) {
            Serial.printf("Unsupported relay command: 0x%02X (relays 5-8 not available)\n", cmdByte);
        }
        return false;
    }

    // Unknown command byte
    if (SERIAL_DEBUG) {
        Serial.printf("Unknown HID command byte: 0x%02X\n", cmdByte);
    }
    return false;
}
