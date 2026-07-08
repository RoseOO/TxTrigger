// SDR Console USB HID to LAN Relay Bridge — Minimal V-USB
#include <Arduino.h>
#include "config.h"
#include "usb_hid_relay.h"
#include "network_client.h"
#include "protocol.h"
#include "web_server.h"

#include "USB.h"
#include "USBHID.h"

static bool usbMnt = false;
static bool usbLockout = false;
static uint32_t bootTime = 0;

void sendHidStateToHost(uint8_t) { /* no Input report in descriptor */ }

// Custom HID device implementing dcttech relay protocol
class VUsbRelay : public USBHIDDevice {
public:
    uint16_t _onGetDescriptor(uint8_t* buf) override {
        memcpy(buf, HID_REPORT_DESCRIPTOR, sizeof(HID_REPORT_DESCRIPTOR));
        return sizeof(HID_REPORT_DESCRIPTOR);
    }
    uint16_t _onGetFeature(uint8_t, uint8_t* buf, uint16_t len) override {
        if (usbLockout) return 0;  // refuse all I/O during lockout
        if (!usbMnt) { usbMnt = true; networkSetUsbMounted(true); }
        memset(buf, 0, len);
        if (len > 1) buf[1] = 'A';
        if (len > 2) buf[2] = '0';
        if (len > 3) buf[3] = '0';
        if (len > 4) buf[4] = '0';
        if (len > 5) buf[5] = '1';
        if (len > 7) buf[7] = networkGetDesiredBitmap();
        return len;
    }
    void _onSetFeature(uint8_t rid, const uint8_t* buf, uint16_t len) override {
        if (usbLockout) return;
        if (!usbMnt) { usbMnt = true; networkSetUsbMounted(true); }
        if (len >= 2) {
            uint8_t cmd = buf[0];
            uint8_t relay = buf[1];
            if ((cmd == 0xFF || cmd == 0xFD) && relay >= 1 && relay <= 8) {
                bool on = (cmd == 0xFF);
                if (on) desiredRelayBitmap |=  (1 << (relay - 1));
                else    desiredRelayBitmap &= ~(1 << (relay - 1));
                networkPushEvent(EVENT_SET_RELAY, relay, on ? 1 : 0);
                char tmp[64];
                snprintf(tmp, sizeof(tmp), "CMD  Relay %u %s", relay, on?"ON":"OFF");
                webServerLogHidCommand(tmp);
            }
        }
    }
    void _onOutput(uint8_t rid, const uint8_t* buf, uint16_t len) override {
        if (usbLockout) return;
        if (!usbMnt) { usbMnt = true; networkSetUsbMounted(true); }
        if (len >= 3 && buf[0] == 0x00 && buf[2] >= 1 && buf[2] <= 8) {
            bool on = (buf[1] == 0xFF);
            if (on) desiredRelayBitmap |=  (1 << (buf[2] - 1));
            else    desiredRelayBitmap &= ~(1 << (buf[2] - 1));
            networkPushEvent(EVENT_SET_RELAY, buf[2], on ? 1 : 0);
        }
    }

    bool begin() {
        _hid = new USBHID();
        if (!_hid) return false;
        _hid->addDevice(this, sizeof(HID_REPORT_DESCRIPTOR));
        _hid->begin();
        return true;
    }
private:
    USBHID* _hid = nullptr;
};

static VUsbRelay* relay = nullptr;

static bool initUsbHid()
{
    USB.VID(USB_DEVICE_VID);
    USB.PID(USB_DEVICE_PID);
    USB.productName(USB_DEVICE_PRODUCT);
    USB.manufacturerName(USB_DEVICE_MFR);
    USB.serialNumber(USB_DEVICE_SERIAL);

    relay = new VUsbRelay();
    if (!relay || !relay->begin()) { if (SERIAL_DEBUG) Serial.println("FATAL: HID init"); return false; }
    USB.begin();
    if (SERIAL_DEBUG) Serial.printf("USB HID %04X:%04X started\n", USB_DEVICE_VID, USB_DEVICE_PID);
    usbMnt = true;
    networkSetUsbMounted(true);
    return true;
}

void setup()
{
    Serial.begin(115200);
    bootTime = millis();
    if (SERIAL_DEBUG) {
        delay(500);
        Serial.println("\n=== SDR USB HID Bridge ===");
    }
    if (!initUsbHid()) { while(1) delay(1000); }

    networkLedBoot();
    xTaskCreatePinnedToCore(networkTask, "Net", 8192, nullptr, 2, nullptr, 1);
    webServerInit(); webServerStart();
    if (SERIAL_DEBUG) Serial.println("Ready");
}

void loop()
{
    delay(500);
}

// ── USB disconnect fail-safe — lockout until manual reset ───────────

extern "C" void tud_umount_cb(void)
{
    if (millis() - bootTime < 5000) return;
    if (usbLockout) return;

    desiredRelayBitmap = 0x00;
    networkPushEvent(EVENT_ALL, 0, 0);
    usbMnt = false;
    if (ENABLE_USB_LOCKOUT) {
        usbLockout = true;
        networkSetUsbLockedOut(true);
    }
    networkSetUsbMounted(false);
    webServerLogHidCommand(ENABLE_USB_LOCKOUT ? "!!! USB DISCONNECTED — lockout, relays off" : "!!! USB DISCONNECTED — relays off");
}

// Called from web UI reset button
void resetUsbLockout()
{
    usbLockout = false;
    networkSetUsbLockedOut(false);
    usbMnt = true;
    networkSetUsbMounted(true);
    webServerLogHidCommand("Lockout cleared — device reset");
}

bool isUsbLockedOut() { return usbLockout; }
