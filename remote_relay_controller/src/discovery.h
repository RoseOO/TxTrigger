// mDNS discovery advertiser
// Advertises the remote relay controller as "sdrrelay" so the local
// USB bridge can find it automatically without hardcoding the IP.
#pragma once

// Start mDNS advertising. Call after Wi-Fi/Ethernet is connected.
// Advertises hostname MDNS_HOSTNAME and the TCP service.
bool discoveryInit();

// Update mDNS (should be called periodically or handled internally)
void discoveryUpdate();
