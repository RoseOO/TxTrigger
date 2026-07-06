# SDR Console USB HID to TCP Relay Bridge

Local ESP32-S2/S3 USB HID bridge that emulates a Ucreatefun USB HID relay,
receives relay commands from SDR Console, and forwards them over TCP to a
remote ESP32 relay controller.

## Hardware

- **ESP32-S3** (preferred) or **ESP32-S2** with native USB support
- Wi-Fi or Ethernet for LAN connectivity

**Do not use original ESP32 or ESP32-C3.** They lack native configurable USB HID.

## USB HID Emulation

| Field        | Value            |
|--------------|------------------|
| VID          | 0x0519           |
| PID          | 0x2018           |
| Manufacturer | Ucreatefun.com   |
| Product      | HIDRelay         |
| Serial       | A0001 (default)  |

Windows and SDR Console detect this as a supported USB HID relay device.

## How It Works

```text
SDR Console → USB HID → Local ESP32 → TCP/LAN → Remote ESP32 → I²C → MOD-IO Relays
```

1. SDR Console sends USB HID output reports (e.g., 0xF1 = relay 1 on)
2. Local ESP32 parses the HID command, pushes an event into a FreeRTOS queue
3. Network task sends the relay command over TCP to the remote ESP32
4. Remote ESP32 drives the MOD-IO relay board over I²C

## Features

- **mDNS auto-discovery** — finds the remote controller automatically on the LAN
  (`sdrrelay.local`)
- **Web interface** — status page at `http://<bridge-ip>` with relay state,
  connection status, and manual relay controls
- **Fail-safe behaviour** — no stale relay-on after disconnect or network outage
- **Persistent TCP connection** — single connection with heartbeat (1 Hz PING/PONG)
- **Configurable** via `src/config.h`


## Flashing (PlatformIO)

```bash
cd local_usb_bridge

# For ESP32-S3:
pio run -e esp32-s3-devkitc-1 -t upload

# For ESP32-S2:
pio run -e esp32-s2-saola-1 -t upload
```

Monitor serial output:

```bash
pio device monitor -b 115200
```

## Configuration

Edit `src/config.h` before flashing:

```cpp
// Wi-Fi credentials
const char* const WIFI_SSID     = "YourSSID";
const char* const WIFI_PASSWORD = "YourPassword";

// Fallback IP if mDNS discovery fails
IPAddress REMOTE_IP(192, 168, 1, 50);
uint16_t  REMOTE_PORT = 7373;

// Enable/disable mDNS auto-discovery
bool USE_MDNS_DISCOVERY = true;
```

## Web Interface

Navigate to `http://<bridge-ip>` in a browser to see:
- TCP connection status
- Desired vs confirmed relay state
- Manual All-On / All-Off buttons
- Per-relay status display (Relay 1 = PTT, Relay 2 = Amplifier, etc.)

## Protocol

TCP commands sent to the remote controller:

| Command         | Example    | Response     |
|-----------------|------------|--------------|
| HELLO           | `HELLO SDRRELAY 1` | `OK` |
| BITMAP          | `BITMAP 05`| `STATE 0101` |
| PING            | `PING`     | `PONG`       |

All messages are newline-terminated. See the remote controller README for the
full protocol specification.

## Tasks

| Task         | Core | Description                              |
|--------------|------|------------------------------------------|
| loopTask     | 0    | Default Arduino loop (idle)              |
| NetworkTask  | 1    | TCP client, heartbeat, reconnection      |

USB HID output reports are handled via TinyUSB callback (runs in USB task context,
which pushes events onto a FreeRTOS queue consumed by the NetworkTask).

## LED Status

| Pattern     | Meaning                      |
|-------------|------------------------------|
| Slow flash  | Network unavailable          |
| Fast flash  | Connecting to remote         |
| Solid       | Connected and healthy        |

## Dependencies

- **Platform**: Espressif 32 (PlatformIO)
- **Framework**: Arduino
- **Libraries**: ESPAsyncWebServer, AsyncTCP (auto-installed via platformio.ini)
- **USB stack**: TinyUSB (built into ESP32 Arduino core for S2/S3)
