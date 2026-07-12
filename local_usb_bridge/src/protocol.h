// Protocol message definitions shared between local bridge and remote controller
#pragma once
#include <Arduino.h>

// ── Command strings ────────────────────────────────────────────────────

#define CMD_HELLO  "HELLO"
#define CMD_SET    "SET"
#define CMD_ALL    "ALL"
#define CMD_STATE  "STATE?"
#define CMD_PING   "PING"
#define CMD_PONG   "PONG"
#define CMD_BITMAP "BITMAP"
#define CMD_OK     "OK"

// ── Response strings ───────────────────────────────────────────────────

#define RSP_OK              "OK"
#define RSP_ERR_CMD         "ERR INVALID_COMMAND"
#define RSP_ERR_RELAY       "ERR INVALID_RELAY"
#define RSP_ERR_I2C         "ERR I2C"
#define RSP_ERR_BUSY        "ERR BUSY"
#define RSP_PONG            "PONG"

// ── Protocol constants ─────────────────────────────────────────────────

#define PROTOCOL_VERSION      1
#define MAX_COMMAND_LENGTH    64
#define MAX_RESPONSE_LENGTH   64

// ── Message buffer ─────────────────────────────────────────────────────

struct ProtocolMessage {
    char buffer[MAX_COMMAND_LENGTH + 1];
    size_t length;
};

// ── Build command strings ──────────────────────────────────────────────

// Build "HELLO SDRRELAY <version>\n"
// Returns number of bytes written (excluding null terminator)
int protocolBuildHello(char* out, size_t outSize);

// Build "SET <relay> <state>\n"
int protocolBuildSet(char* out, size_t outSize, uint8_t relay, uint8_t state);

// Build "ALL <state>\n"
int protocolBuildAll(char* out, size_t outSize, uint8_t state);

// Build "BITMAP <hex>\n"
int protocolBuildBitmap(char* out, size_t outSize, uint8_t bitmap);

// Build "PING\n"
int protocolBuildPing(char* out, size_t outSize);

// Build "STATE?\n"
int protocolBuildStateQuery(char* out, size_t outSize);

// Build "TOT <seconds>\n" or "TOT INF\n"
int protocolBuildTot(char* out, size_t outSize, uint32_t seconds);

// Build "TOT?\n"
int protocolBuildTotQuery(char* out, size_t outSize);

// Parse "TOT <remaining>\n" or "TOT INF\n"
bool protocolParseTot(const char* line, uint32_t* remaining, bool* infinite);

// Parse "TOT <remaining> <configured>\n" or "TOT INF <configured>\n"
bool protocolParseTotCfg(const char* line, uint32_t* remaining, bool* infinite, uint32_t* configured);

// ── Parse response strings ─────────────────────────────────────────────

// Returns true if the line is "OK"
bool protocolIsOk(const char* line);

// Returns true if the line starts with "STATE "
// If stateOut is not null and the parse succeeds, *stateOut receives the four-bit bitmap
// The STATE string format is: "STATE XXXX" or "STATE XXXX <totRemaining> <totSet>"
// Optional totRemainingOut and totSetOut receive TOT values if present
bool protocolParseState(const char* line, uint8_t* stateOut);
bool protocolParseStateEx(const char* line, uint8_t* stateOut, uint32_t* totRemainingOut, uint32_t* totSetOut);

// Returns true if the line starts with "PONG"
bool protocolIsPong(const char* line);

// Returns true if the line starts with "ERR "
bool protocolIsError(const char* line);
