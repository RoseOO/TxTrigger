#include "protocol.h"
#include "tcp_server.h"
#include <cstring>
#include <cstdlib>
#include <cctype>

// ── Helper: skip whitespace ────────────────────────────────────────────

static const char* skipSpace(const char* p)
{
    while (*p && isspace((unsigned char)*p)) p++;
    return p;
}

// ── Helper: starts with ────────────────────────────────────────────────

static bool startsWith(const char* str, const char* prefix)
{
    return strncmp(str, prefix, strlen(prefix)) == 0;
}

// ── Parse incoming line ────────────────────────────────────────────────

ParsedCommand protocolParseLine(const char* line)
{
    ParsedCommand result;
    result.cmd   = PCMD_UNKNOWN;
    result.param1 = 0;
    result.param2 = 0;
    result.valid = false;

    if (!line) return result;

    // Skip leading whitespace
    line = skipSpace(line);

    // Reject empty lines
    if (*line == '\0') return result;

    // Reject lines that are too long
    if (strlen(line) > MAX_COMMAND_LENGTH) return result;

    // Check every character is printable or space
    for (const char* p = line; *p; p++) {
        unsigned char c = *p;
        if (c < 0x20 && c != '\r' && c != '\n') return result;
    }

    // ── HELLO SDRRELAY <version> ──────────────────────────────
    if (startsWith(line, CMD_HELLO)) {
        const char* p = line + strlen(CMD_HELLO);
        p = skipSpace(p);
        if (!startsWith(p, "SDRRELAY")) return result;
        p += strlen("SDRRELAY");
        p = skipSpace(p);
        char* end;
        long ver = strtol(p, &end, 10);
        if (end == p || ver < 1 || ver > 255) return result;
        result.cmd   = PCMD_HELLO;
        result.param1 = (uint8_t)ver;
        result.valid = true;
        return result;
    }

    // ── SET <relay> <state> ───────────────────────────────────
    if (startsWith(line, CMD_SET)) {
        const char* p = line + strlen(CMD_SET);
        p = skipSpace(p);
        char* end;
        long relay = strtol(p, &end, 10);
        if (end == p || relay < 1 || relay > 4) {
            // Special: SET with bad relay number
            result.cmd = PCMD_SET;
            result.param1 = (uint8_t)relay;
            result.valid = false;
            return result;
        }
        p = skipSpace(end);
        char* end2;
        long state = strtol(p, &end2, 10);
        if (end2 == p || (state != 0 && state != 1)) {
            result.cmd = PCMD_SET;
            result.valid = false;
            return result;
        }
        // Check nothing follows
        p = skipSpace(end2);
        if (*p != '\0') {
            result.cmd = PCMD_SET;
            result.valid = false;
            return result;
        }
        result.cmd   = PCMD_SET;
        result.param1 = (uint8_t)relay;
        result.param2 = (uint8_t)state;
        result.valid = true;
        return result;
    }

    // ── ALL <state> ────────────────────────────────────────────
    if (startsWith(line, CMD_ALL)) {
        const char* p = line + strlen(CMD_ALL);
        p = skipSpace(p);
        char* end;
        long state = strtol(p, &end, 10);
        if (end == p || (state != 0 && state != 1)) return result;
        p = skipSpace(end);
        if (*p != '\0') return result;
        result.cmd   = PCMD_ALL;
        result.param1 = (uint8_t)state;
        result.valid = true;
        return result;
    }

    // ── STATE? ─────────────────────────────────────────────────
    if (startsWith(line, CMD_STATE)) {
        const char* p = line + strlen(CMD_STATE);
        p = skipSpace(p);
        if (*p != '\0') return result;
        result.cmd   = PCMD_STATE;
        result.valid = true;
        return result;
    }

    // ── PING ───────────────────────────────────────────────────
    if (startsWith(line, CMD_PING)) {
        const char* p = line + strlen(CMD_PING);
        p = skipSpace(p);
        if (*p != '\0') return result;
        result.cmd   = PCMD_PING;
        result.valid = true;
        return result;
    }

    // ── BITMAP <hex> ───────────────────────────────────────────
    if (startsWith(line, CMD_BITMAP)) {
        const char* p = line + strlen(CMD_BITMAP);
        p = skipSpace(p);
        // Must be exactly 2 hex characters
        if (strlen(p) != 2) return result;
        char hex[3] = {p[0], p[1], '\0'};
        for (int i = 0; i < 2; i++) {
            if (!isxdigit((unsigned char)hex[i])) return result;
        }
        char* end;
        long val = strtol(hex, &end, 16);
        if (end != hex + 2) return result;
        if (val < 0 || val > 0x0F) return result;
        result.cmd   = PCMD_BITMAP;
        result.param1 = (uint8_t)val;
        result.valid = true;
        return result;
    }

    // ── TOT <seconds> ────────────────────────────────────────────
    if (startsWith(line, CMD_TOT " ")) {
        const char* p = line + strlen(CMD_TOT);
        p = skipSpace(p);
        // "TOT INF" or "TOT 0" = infinite
        if (strcasecmp(p, "INF") == 0 || strcmp(p, "0") == 0) {
            result.cmd    = PCMD_TOT;
            result.totVal = 0;
            result.valid  = true;
            return result;
        }
        char* end;
        long val = strtol(p, &end, 10);
        if (end == p || val < 0) return result;
        result.cmd    = PCMD_TOT;
        result.totVal = (uint32_t)val;
        result.valid  = true;
        return result;
    }

    // ── TOT? ─────────────────────────────────────────────────────
    if (startsWith(line, CMD_TOTQ)) {
        const char* p = line + strlen(CMD_TOTQ);
        p = skipSpace(p);
        if (*p != '\0') return result;
        result.cmd   = PCMD_TOTQ;
        result.valid = true;
        return result;
    }

    return result;
}

// ── Build responses ────────────────────────────────────────────────────

int protocolBuildState(char* out, size_t outSize, uint8_t bitmap)
{
    bitmap &= 0x0F;
    return snprintf(out, outSize, "STATE %c%c%c%c %u %u\n",
                    (bitmap & 0x08) ? '1' : '0',
                    (bitmap & 0x04) ? '1' : '0',
                    (bitmap & 0x02) ? '1' : '0',
                    (bitmap & 0x01) ? '1' : '0',
                    totRemaining,
                    totSetSeconds);
}

int protocolBuildOk(char* out, size_t outSize)
{
    return snprintf(out, outSize, "OK\n");
}

int protocolBuildPong(char* out, size_t outSize)
{
    return snprintf(out, outSize, "PONG\n");
}

int protocolBuildError(char* out, size_t outSize, const char* errMsg)
{
    return snprintf(out, outSize, "ERR %s\n", errMsg ? errMsg : "UNKNOWN");
}

int protocolBuildTot(char* out, size_t outSize, uint32_t remaining, bool infinite, uint32_t configured)
{
    if (infinite)
        return snprintf(out, outSize, "TOT INF %u\n", configured);
    else
        return snprintf(out, outSize, "TOT %u %u\n", remaining, configured);
}
