#include "protocol.h"

int protocolBuildHello(char* out, size_t outSize)
{
    return snprintf(out, outSize, "HELLO SDRRELAY %d\n", PROTOCOL_VERSION);
}

int protocolBuildSet(char* out, size_t outSize, uint8_t relay, uint8_t state)
{
    return snprintf(out, outSize, "SET %u %u\n", relay, state);
}

int protocolBuildAll(char* out, size_t outSize, uint8_t state)
{
    return snprintf(out, outSize, "ALL %u\n", state);
}

int protocolBuildBitmap(char* out, size_t outSize, uint8_t bitmap)
{
    return snprintf(out, outSize, "BITMAP %02X\n", bitmap & 0x0F);
}

int protocolBuildPing(char* out, size_t outSize)
{
    return snprintf(out, outSize, "PING\n");
}

int protocolBuildStateQuery(char* out, size_t outSize)
{
    return snprintf(out, outSize, "STATE?\n");
}

// ── Response parsing ───────────────────────────────────────────────────

static bool startsWith(const char* str, const char* prefix)
{
    return strncmp(str, prefix, strlen(prefix)) == 0;
}

bool protocolIsOk(const char* line)
{
    return startsWith(line, RSP_OK);
}

bool protocolParseState(const char* line, uint8_t* stateOut)
{
    return protocolParseStateEx(line, stateOut, nullptr, nullptr);
}

bool protocolParseStateEx(const char* line, uint8_t* stateOut, uint32_t* totRemainingOut, uint32_t* totSetOut)
{
    if (!startsWith(line, "STATE ")) return false;
    if (strlen(line) < 10) return false;

    const char* hex = line + 6;
    for (int i = 0; i < 4; i++) {
        char c = hex[i];
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f'))) {
            return false;
        }
    }

    if (stateOut) {
        unsigned int val = 0;
        for (int i = 0; i < 4; i++) {
            char c = hex[i];
            uint8_t nibble = (c >= '0' && c <= '9') ? (c - '0') :
                             (c >= 'A' && c <= 'F') ? (c - 'A' + 10) :
                             (c - 'a' + 10);
            val = (val << 1) | (nibble & 0x01);
        }
        *stateOut = (uint8_t)val;
    }

    if (totRemainingOut || totSetOut) {
        const char* p = hex + 4;
        while (*p == ' ') p++;
        if (*p) {
            char* end;
            long remaining = strtol(p, &end, 10);
            if (end != p && totRemainingOut) *totRemainingOut = (uint32_t)remaining;
            p = end;
            while (*p == ' ') p++;
            if (*p) {
                long totset = strtol(p, &end, 10);
                if (end != p && totSetOut) *totSetOut = (uint32_t)totset;
            }
        }
    }

    return true;
}

bool protocolIsPong(const char* line)
{
    return startsWith(line, RSP_PONG);
}

bool protocolIsError(const char* line)
{
    return startsWith(line, "ERR ");
}

int protocolBuildTot(char* out, size_t outSize, uint32_t seconds)
{
    if (seconds == 0)
        return snprintf(out, outSize, "TOT INF\n");
    else
        return snprintf(out, outSize, "TOT %u\n", seconds);
}

int protocolBuildTotQuery(char* out, size_t outSize)
{
    return snprintf(out, outSize, "TOT?\n");
}

bool protocolParseTot(const char* line, uint32_t* remaining, bool* infinite)
{
    if (!startsWith(line, "TOT ")) return false;
    const char* p = line + 4;
    if (strncmp(p, "INF", 3) == 0) {
        if (infinite) *infinite = true;
        if (remaining) *remaining = 0;
        return true;
    }
    if (infinite) *infinite = false;
    char* end;
    long val = strtol(p, &end, 10);
    if (end == p || val < 0) return false;
    if (remaining) *remaining = (uint32_t)val;
    return true;
}

bool protocolParseTotCfg(const char* line, uint32_t* remaining, bool* infinite, uint32_t* configured)
{
    if (!startsWith(line, "TOT ")) return false;
    const char* p = line + 4;
    if (strncmp(p, "INF", 3) == 0) {
        if (infinite) *infinite = true;
        if (remaining) *remaining = 0;
        p += 3;
    } else {
        if (infinite) *infinite = false;
        char* end;
        long val = strtol(p, &end, 10);
        if (end == p || val < 0) return false;
        if (remaining) *remaining = (uint32_t)val;
        p = end;
    }
    while (*p == ' ') p++;
    if (*p) {
        char* end;
        long val = strtol(p, &end, 10);
        if (end != p && val >= 0 && configured) {
            *configured = (uint32_t)val;
        }
    }
    return true;
}
