#include "discovery.h"
#include "config.h"
#include <ESPmDNS.h>

bool discoveryInit()
{
    if (!MDNS.begin(MDNS_HOSTNAME)) {
        if (SERIAL_DEBUG) {
            Serial.println("mDNS: failed to start responder");
        }
        return false;
    }

    // Advertise the TCP relay service so the local bridge can discover it
    MDNS.addService(MDNS_SERVICE_TYPE, MDNS_SERVICE_PROTO, TCP_PORT);

    if (SERIAL_DEBUG) {
        Serial.printf("mDNS: advertising %s._%s.local:%u\n",
                      MDNS_SERVICE_TYPE, MDNS_SERVICE_PROTO, TCP_PORT);
    }
    return true;
}

void discoveryUpdate()
{
    // mDNS is handled by the ESP-IDF background task; no explicit polling needed
}
