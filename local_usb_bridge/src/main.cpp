// SDR Console USB HID to LAN Relay Bridge — Minimal V-USB
#include <Arduino.h>
#include "config.h"
#include "usb_hid_relay.h"
#include "network_client.h"
#include "protocol.h"
#include "web_server.h"

#include "USB.h"
#include "USBHID.h"

// Custom HID device: 8-byte Feature report, no Report ID, vendor usage page
class VUsbRelay : public USBHIDDevice {
public:
    typedef void (*DataCb)(const uint8_t*, uint16_t);
    VUsbRelay(DataCb cb) : _cb(cb) {}

    uint16_t _onGetDescriptor(uint8_t* buf) override {
        memcpy(buf, HID_REPORT_DESCRIPTOR, sizeof(HID_REPORT_DESCRIPTOR));
        return sizeof(HID_REPORT_DESCRIPTOR);
    }
    uint16_t _onGetFeature(uint8_t, uint8_t* buf, uint16_t len) override {
        memset(buf, 0, len);
        // dcttech: relay bitmap at byte 7 (matching reference firmware)
        if (len > 7) buf[7] = networkGetConfirmedBitmap();
        return len;
    }
    void _onSetFeature(uint8_t rid, const uint8_t* buf, uint16_t len) override {
        // no Report ID — data starts at buf[0]
        Serial.printf("!!! SET rid=%u len=%u:", rid, len);
        for (uint16_t i = 0; i < len && i < 9; i++) Serial.printf(" %02X", buf[i]);
        Serial.println();
        if (len >= 2) {
            uint8_t cmd = buf[0];      // 0xFF=ON, 0xFD=OFF
            uint8_t relay = buf[1];    // relay number 1-8
            if ((cmd == 0xFF || cmd == 0xFD) && relay >= 1 && relay <= 8) {
                bool on = (cmd == 0xFF);
                networkPushEvent(EVENT_SET_RELAY, relay, on ? 1 : 0);
                char tmp[64];
                snprintf(tmp, sizeof(tmp), "CMD  Relay %u %s", relay, on?"ON":"OFF");
                webServerLogHidCommand(tmp);
            }
        }
    }
    void _onOutput(uint8_t rid, const uint8_t* buf, uint16_t len) override {
        Serial.printf("!!! OUT rid=%02X len=%u:", rid, len);
        for (uint16_t i = 0; i < len && i < 8; i++) Serial.printf(" %02X", buf[i]);
        Serial.println();
        // dcttech Output reports: [0x00, 0xFF/0x00, relay, 0*6]
        if (len >= 3 && buf[0] == 0x00 && buf[2] >= 1 && buf[2] <= 8) {
            bool on = (buf[1] == 0xFF);
            networkPushEvent(EVENT_SET_RELAY, buf[2], on ? 1 : 0);
            char tmp[64];
            snprintf(tmp, sizeof(tmp), "CMD  Relay %u %s", buf[2], on?"ON":"OFF");
            webServerLogHidCommand(tmp);
        }
    }

    bool begin() {
        _hid = new USBHID();
        if (!_hid) return false;
        _hid->addDevice(this, sizeof(HID_REPORT_DESCRIPTOR));
        _hid->begin();
        return true;
    }
    void sendInputReport(uint8_t bm) {
        if (_hid) { uint8_t r[8] = {bm,0,0,0,0,0,0,0}; _hid->SendReport(1, r, 8); }
    }
private:
    DataCb _cb;
    USBHID* _hid = nullptr;
};

static VUsbRelay* relay = nullptr;
static bool usbMnt = false;

void sendHidStateToHost(uint8_t bm) { /* no Input report in descriptor */ }

static void onFeatureData(const uint8_t* data, uint16_t len)
{
    if (!usbMnt) { usbMnt = true; networkSetUsbMounted(true); }
    char hex[96]; int pos = snprintf(hex, sizeof(hex), "FEAT [%u]:", len);
    for (uint16_t i = 0; i < len && i < 16; i++) pos += snprintf(hex+pos, sizeof(hex)-pos, " %02X", data[i]);
    webServerLogHidCommand(hex);

    if (len < 2) return;

    // dcttech protocol: byte[0]=cmd (0xFF=ON, 0xFD=OFF), byte[1]=relay (1-8)
    uint8_t cmdByte   = data[0];
    uint8_t relayNum  = data[1];

    char buf[64];
    if (cmdByte == 0xFF && relayNum >= 1 && relayNum <= 8) {
        snprintf(buf, sizeof(buf), "CMD  Relay %u ON", relayNum);
        webServerLogHidCommand(buf);
        networkPushEvent(EVENT_SET_RELAY, relayNum, 1);
    } else if (cmdByte == 0xFD && relayNum >= 1 && relayNum <= 8) {
        snprintf(buf, sizeof(buf), "CMD  Relay %u OFF", relayNum);
        webServerLogHidCommand(buf);
        networkPushEvent(EVENT_SET_RELAY, relayNum, 0);
    } else {
        snprintf(buf, sizeof(buf), "CMD  Unknown cmd=%02X relay=%u", cmdByte, relayNum);
        webServerLogHidCommand(buf);
    }
}

static bool initUsbHid()
{
    USB.VID(USB_DEVICE_VID);
    USB.PID(USB_DEVICE_PID);
    USB.productName(USB_DEVICE_PRODUCT);
    USB.manufacturerName(USB_DEVICE_MFR);
    USB.serialNumber(USB_DEVICE_SERIAL);

    relay = new VUsbRelay(onFeatureData);
    if (!relay || !relay->begin()) { Serial.println("FATAL: HID init"); return false; }
    USB.begin();
    Serial.printf("USB HID %04X:%04X started\n", USB_DEVICE_VID, USB_DEVICE_PID);
    return true;
}

void setup()
{
    Serial.begin(115200);
    delay(500);
    Serial.println("\n=== SDR USB HID Bridge ===");
    if (!initUsbHid()) { while(1) delay(1000); }

    networkLedBoot();
    xTaskCreatePinnedToCore(networkTask, "Net", 8192, nullptr, 2, nullptr, 1);
    webServerInit(); webServerStart();
    Serial.println("Ready");
}

void loop()
{
    delay(100);
}
