// Protocol definitions shared between local bridge and remote controller
#pragma once
#include <Arduino.h>

#define CMD_HELLO  "HELLO"
#define CMD_SET    "SET"
#define CMD_ALL    "ALL"
#define CMD_STATE  "STATE?"
#define CMD_PING   "PING"
#define CMD_PONG   "PONG"
#define CMD_BITMAP "BITMAP"
#define CMD_TOT    "TOT"
#define CMD_TOTQ   "TOT?"
#define CMD_OK     "OK"

#define RSP_OK              "OK"
#define RSP_ERR_CMD         "ERR INVALID_COMMAND"
#define RSP_ERR_RELAY       "ERR INVALID_RELAY"
#define RSP_ERR_I2C         "ERR I2C"
#define RSP_ERR_BUSY        "ERR BUSY"
#define RSP_PONG            "PONG"

#define PROTOCOL_VERSION      1
#define MAX_COMMAND_LENGTH    64
#define MAX_RESPONSE_LENGTH   64

// ── Parse incoming commands ────────────────────────────────────────────

enum ProtocolCmd {
    PCMD_HELLO,
    PCMD_SET,
    PCMD_ALL,
    PCMD_STATE,
    PCMD_PING,
    PCMD_BITMAP,
    PCMD_TOT,
    PCMD_TOTQ,
    PCMD_UNKNOWN,
};

// Parsed command with parameters
struct ParsedCommand {
    ProtocolCmd cmd;
    uint8_t  param1;
    uint8_t  param2;
    uint32_t totVal;   // timeout seconds for PCMD_TOT
    bool valid;
};

// Parse a null-terminated input line.  Handles \r\n stripping.
// Returns a ParsedCommand with valid=true on success.
ParsedCommand protocolParseLine(const char* line);

// ── Build response strings ─────────────────────────────────────────────

// Build "STATE XXXX\n" from a four-bit bitmap
// Format: R4 R3 R2 R1
int protocolBuildState(char* out, size_t outSize, uint8_t bitmap);

// Build "OK\n"
int protocolBuildOk(char* out, size_t outSize);

// Build "PONG\n"
int protocolBuildPong(char* out, size_t outSize);

// Build "ERR <message>\n"
int protocolBuildError(char* out, size_t outSize, const char* errMsg);

// Build "TOT <remaining> <configured>\n" or "TOT INF <configured>\n"
int protocolBuildTot(char* out, size_t outSize, uint32_t remaining, bool infinite, uint32_t configured);
