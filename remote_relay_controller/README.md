# SDR Console Remote Relay Controller

ESP32 TCP server that receives relay commands over the LAN and drives an
Olimex MOD-IO four-relay board over I²C.

## Hardware

| Component              | Notes                                     |
|------------------------|-------------------------------------------|
| ESP32                  | Any ESP32 with LAN connectivity           |
| Olimex MOD-IO          | I²C relay board, address 0x58             |
| Ethernet PHY / Wi-Fi   | Wired preferred for production            |

**Preferred boards:**
- Olimex ESP32-POE (LAN8710 Ethernet)
- ESP32 + LAN8720 ETH PHY
- ESP32 + W5500 SPI Ethernet
- Any ESP32 with Wi-Fi (development only)

## How It Works

```text
Local USB Bridge → TCP/LAN → ESP32 → I²C → MOD-IO 4-Relay Board
```

1. Listens for TCP connections on port 7373
2. Receives newline-terminated text commands
3. Parses and validates each command
4. Writes the relay bitmap to the MOD-IO over I²C
5. Reports relay state back to the client

## Features

- **Fail-safe** — forces all relays off on boot, disconnect, heartbeat timeout,
  and network link loss
- **mDNS advertising** — advertises as `sdrrelay._tcp.local` for auto-discovery
- **Web interface** — `http://<controller-ip>` shows relay status, client info,
  and manual relay controls
- **I²C retry** — up to 3 attempts with 20ms delay on write failure
- **Configurable** via `src/config.h`

## MOD-IO I²C Protocol

```
I²C address:  0x58
Set relays:   write [0x10, bitmap]
```

Relay bitmap (4 bits):

| Bit | Relay | Example: 0x05 = relays 1 and 3 on |
|-----|-------|-----------------------------------|
| 0   | 1     | PTT                              |
| 1   | 2     | Amplifier enable                 |
| 2   | 3     | Spare                            |
| 3   | 4     | Spare                            |

## Flashing (PlatformIO)

```bash
cd remote_relay_controller

# Olimex ESP32-POE (built-in LAN8710):
pio run -e olimex-esp32-poe -t upload

# Generic ESP32 dev board:
pio run -e esp32dev -t upload

# See platformio.ini for all defined environments
```

Monitor serial output:

```bash
pio device monitor -b 115200
```

### SPI Ethernet (W5500)

If using a W5500 module, modify the `initEthernet()` function in `src/main.cpp`:

```cpp
ETH.begin(5, 17, 16, 18);  // CS, RST, MOSI, MISO, SCLK for your wiring
```

### Wi-Fi

To use Wi-Fi instead of Ethernet, edit `src/config.h`:

```cpp
const char* NETWORK_TYPE = "wifi";
const char* const WIFI_SSID     = "YourSSID";
const char* const WIFI_PASSWORD = "YourPassword";
```

## Configuration

Edit `src/config.h` before flashing:

```cpp
// Network
const char* NETWORK_TYPE   = "ethernet";  // "ethernet" or "wifi"
bool USE_DHCP               = true;

// TCP server
uint16_t TCP_PORT           = 7373;

// MOD-IO I²C
uint8_t MOD_IO_ADDRESS      = 0x58;
int I2C_SDA_PIN             = 21;
int I2C_SCL_PIN             = 22;

// Fail-safe
uint32_t FAILSAFE_TIMEOUT_MS = 3000;  // heartbeat timeout
```

## TCP Protocol

The remote ESP32 accepts newline-terminated commands (accepts both `\n` and `\r\n`).

### Commands

| Command          | Description            | Response          |
|------------------|------------------------|-------------------|
| `HELLO SDRRELAY N` | Handshake (N=protocol version) | `OK` |
| `SET R S`        | Set relay R (1-4) to S (0/1) | `STATE XXXX` |
| `ALL S`          | Set all relays to S (0/1) | `STATE XXXX` |
| `STATE?`         | Query current state        | `STATE XXXX` |
| `PING`           | Heartbeat                  | `PONG` |
| `BITMAP XX`      | Set full bitmap (hex 00-0F) | `STATE XXXX` |

### STATE Format

`STATE R4 R3 R2 R1` — each digit is 0 or 1.

| Response     | Relays On     |
|--------------|---------------|
| `STATE 0000` | None          |
| `STATE 0001` | Relay 1       |
| `STATE 0010` | Relay 2       |
| `STATE 0101` | Relays 1 & 3  |
| `STATE 1111` | All           |

### Error Responses

| Response              | Condition                 |
|-----------------------|---------------------------|
| `ERR INVALID_COMMAND` | Unknown/malformed command |
| `ERR INVALID_RELAY`   | SET with relay not 1-4    |
| `ERR I2C`             | I²C write failed          |
| `ERR BUSY`            | Client already connected  |

### Testing with netcat

```bash
nc 192.168.1.50 7373
HELLO SDRRELAY 1     → OK
STATE?               → STATE 0000
SET 1 1              → STATE 0001
SET 1 0              → STATE 0000
ALL 1                → STATE 1111
ALL 0                → STATE 0000
PING                 → PONG
BITMAP 05            → STATE 0101
```

## Web Interface

Navigate to `http://<controller-ip>` to see:
- IP address, client connection status, relay bitmap
- Fail-safe status indicator
- Per-relay status (ON/OFF with labels)
- Manual All-On / All-Off buttons
- Individual relay ON/OFF buttons

## Fail-safe Behaviour

| Condition             | Action                        |
|-----------------------|-------------------------------|
| Boot                  | Force all relays off (0x00)   |
| TCP disconnect        | Force all relays off          |
| Heartbeat timeout     | Force all relays off          |
| Ethernet link loss    | Force all relays off          |
| I²C write failure     | Emergency force off, log ERR  |

The timeout is configurable via `FAILSAFE_TIMEOUT_MS` (default: 3000ms).

## Tasks

| Task       | Core | Description                                   |
|------------|------|-----------------------------------------------|
| loopTask   | 0    | Default Arduino loop (idle)                   |
| TcpServer  | 1    | TCP accept, command parsing, relay control    |

The fail-safe watchdog runs inline in the TcpServer task every 100ms.

## Dependencies

- **Platform**: Espressif 32 (PlatformIO)
- **Framework**: Arduino
- **Libraries**: ESPAsyncWebServer, AsyncTCP (auto-installed via platformio.ini)
- **Ethernet**: Built into ESP32 Arduino core for supported PHYs

## Before Connecting a Transmitter

1. Test relay behaviour with LEDs or a multimeter
2. Confirm all relays release on disconnect
3. Confirm all relays release on heartbeat timeout (disconnect PING)
4. Confirm all relays release on remote reboot
5. Confirm relays do NOT turn back on after reconnection without a new HID command
6. Test with `nc` before using SDR Console
7. Verify relay numbering matches your wiring
