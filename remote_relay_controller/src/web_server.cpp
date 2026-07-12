#include "web_server.h"
#include "config.h"
#include "relay_controller.h"
#include "tcp_server.h"
#include "network_manager.h"
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <Preferences.h>

static AsyncWebServer server(WEB_SERVER_PORT);
static unsigned long startTime = 0;
static Preferences prefs;

// ── Debug log (circular buffer) ─────────────────────────────────────────

#define REMOTE_LOG_SIZE 50
static char remoteLog[REMOTE_LOG_SIZE][96];
static int remoteLogHead = 0;
static int remoteLogCount = 0;

void webLog(const char* tag, const char* msg)
{
    snprintf(remoteLog[remoteLogHead], sizeof(remoteLog[0]), "%-4s %s", tag, msg);
    remoteLogHead = (remoteLogHead + 1) % REMOTE_LOG_SIZE;
    if (remoteLogCount < REMOTE_LOG_SIZE) remoteLogCount++;
}

static const char HTML_HEAD[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>SDR Relay Controller</title>
<style>
  *{box-sizing:border-box;margin:0;padding:0}
  body{font-family:system-ui,sans-serif;background:#0d1117;color:#c9d1d9;min-height:100vh;display:flex;flex-direction:column;align-items:center;padding:20px}
  .card{background:#161b22;border:1px solid #30363d;border-radius:8px;padding:24px;margin:12px 0;width:100%;max-width:480px}
  h1{color:#58a6ff;font-size:1.4em;margin-bottom:8px}
  h2{color:#8b949e;font-size:1em;margin-bottom:16px}
  .status{display:flex;justify-content:space-between;padding:6px 0;border-bottom:1px solid #21262d}
  .status .label{color:#8b949e}
  .status .value{font-weight:bold}
  .on{color:#3fb950}.off{color:#f85149}.warn{color:#d29922}
  .relay-grid{display:grid;grid-template-columns:1fr 1fr;gap:8px;margin:16px 0}
  .relay-row{display:flex;align-items:center;justify-content:space-between;background:#21262d;border-radius:6px;padding:10px 14px}
  .relay-row .name{font-weight:bold}
  .relay-row .state{padding:4px 10px;border-radius:4px;font-size:0.9em;font-weight:bold}
  button{border:none;border-radius:6px;padding:8px 16px;font-weight:bold;cursor:pointer;transition:opacity .2s}
  button:hover{opacity:.8}
  button:disabled{opacity:.4;cursor:not-allowed}
  .btn-on{background:#238636;color:#fff}
  .btn-off{background:#da3633;color:#fff}
  .actions{display:flex;gap:8px;margin-top:12px}
  .actions button{flex:1}
  .footer{color:#484f58;font-size:.8em;margin-top:auto;padding:16px}
  .refresh{text-align:center}
  .refresh a{color:#58a6ff}
  .toggle-group{display:flex;gap:4px}
  .toggle-group button{padding:4px 8px;font-size:.85em;flex:1}
  .log{background:#0d1117;border:1px solid #21262d;border-radius:4px;padding:10px;max-height:200px;overflow-y:auto;font-family:monospace;font-size:.8em;margin-top:8px}
  .log div{padding:2px 0;border-bottom:1px solid #161b22}
  .log .hid{color:#58a6ff}
  .log .tcp{color:#3fb950}
  .log .err{color:#f85149}
</style>
</head>
<body>
<div class="card">
  <h1>SDR Relay Controller</h1>
  <h2>Remote Relay Controller — MOD-IO</h2>
  <div class="status"><span class="label">Client</span><span class="value" id="client">--</span></div>
  <div class="status"><span class="label">mDNS</span><span class="value" id="mdns">sdrrelay.local</span></div>
  <div class="status"><span class="label">Relay State</span><span class="value" id="stateBits">0000</span></div>
  <div class="status"><span class="label">Fail-safe</span><span class="value" id="failsafe">OK</span></div>
  <div class="status"><span class="label">TOT</span><span class="value" id="tot">--</span></div>
  <div class="status">
    <span class="label">Set TOT (s)</span>
    <input id="totIn" type="number" min="0" value="300" style="width:80px;background:#21262d;color:#c9d1d9;border:1px solid #30363d;border-radius:4px;padding:4px">
    <button class="btn-cmd" onclick="setTot()">Set</button>
  </div>
</div>
<div class="card">
  <h2>Relays</h2>
  <div class="relay-grid" id="relays"></div>
  <div class="actions">
    <button class="btn-on" onclick="ctrl('ALLON')">All On</button>
    <button class="btn-off" onclick="ctrl('ALLOFF')">All Off</button>
  </div>
</div>
<div class="card">
  <h2>Direct Relay Control</h2>
  <div class="relay-grid" id="direct">  </div>
</div>
<div class="card">
  <h2>Debug Log</h2>
  <div class="log" id="log"><div>No commands yet</div></div>
</div>
<div class="footer refresh">
  <span id="uptime">--</span> &middot; <a href="javascript:location.reload()">Refresh</a> &middot; <a href="/wifi">WiFi Setup</a>
</div>
<script>
function state(){
  fetch('/api/state').then(r=>r.json()).then(d=>{
    document.getElementById('client').textContent = d.clientAddr||'None';
    document.getElementById('client').className = 'value '+(d.clientConnected?'on':'off');
    document.getElementById('stateBits').textContent =
      (d.bitmap&8?'1':'0')+(d.bitmap&4?'1':'0')+(d.bitmap&2?'1':'0')+(d.bitmap&1?'1':'0');
    document.getElementById('failsafe').textContent = d.failsafe?'OK':'TRIGGERED';
    document.getElementById('failsafe').className = 'value '+(d.failsafe?'on':'off');
    let totEl = document.getElementById('tot');
    if(d.totSet==0){ totEl.textContent = 'INF'; totEl.className = 'value on'; }
    else if(d.totRemaining>0){ totEl.textContent = d.totRemaining+'s / '+d.totSet+'s'; totEl.className = 'value '+(d.totRemaining>10?'on':'off'); }
    else { totEl.textContent = '0s / '+d.totSet+'s'; totEl.className = 'value on'; }
    document.getElementById('uptime').textContent = d.uptime+'s';
    let r = document.getElementById('relays');
    r.innerHTML = d.relays.map((st,i)=>{
      return '<div class="relay-row"><span class="name">'+d.names[i]+'</span><span class="state '+(st?'on':'off')+'">'+(st?'ON':'OFF')+'</span></div>';
    }).join('');
    let rd = document.getElementById('direct');
    rd.innerHTML = d.relays.map((st,i)=>{
      return '<div class="relay-row"><span class="name">'+d.names[i]+'</span><div class="toggle-group"><button class="btn-on" onclick="ctrl(\'R'+(i+1)+'ON\')">ON</button><button class="btn-off" onclick="ctrl(\'R'+(i+1)+'OFF\')">OFF</button></div></div>';
    }).join('');
  });
}
function setTot(){
  let v = document.getElementById('totIn').value;
  fetch('/api/tot?v='+v).then(r=>r.text()).then(state);
}
function ctrl(c){
  fetch('/api/cmd?c='+c).then(r=>r.text()).then(t=>{
    if(t==='OK') state();
  });
}
setInterval(state,2000);
state();
function fetchLog(){
  fetch('/api/log').then(r=>r.text()).then(t=>{
    document.getElementById('log').innerHTML = t || '<div>No commands yet</div>';
  });
}
setInterval(fetchLog,2000);
fetchLog();
</script>
</body>
</html>
)rawliteral";

static String buildStateJson()
{
    uint8_t bm = relayGetBitmap();
    String json = "{";
    json += "\"clientConnected\":" + String(clientConnected ? "true" : "false") + ",";
    json += "\"clientAddr\":\"" + String(clientAddrStr) + "\",";
    json += "\"bitmap\":" + String(bm) + ",";
    json += "\"failsafe\":" + String(failsafeCheck() ? "true" : "false") + ",";
    json += "\"totSet\":" + String(totSetSeconds) + ",";
    json += "\"totRemaining\":" + String(totRemaining) + ",";
    json += "\"uptime\":" + String((millis() - startTime) / 1000) + ",";
    json += "\"names\":[";
    for (int i = 0; i < 4; i++) {
        json += "\"" + String(RELAY_NAMES[i]) + "\"";
        if (i < 3) json += ",";
    }
    json += "],";
    json += "\"relays\":[";
    for (int i = 0; i < 4; i++) {
        json += String((bm >> i) & 1);
        if (i < 3) json += ",";
    }
    json += "]}";
    return json;
}

static void handleRelayCmd(const String& cmd, AsyncWebServerRequest* request)
{
    uint8_t newBitmap = relayGetBitmap();

    if (cmd == "ALLON") {
        newBitmap = 0x0F;
    } else if (cmd == "ALLOFF") {
        newBitmap = 0x00;
    } else if (cmd == "R1ON")  { newBitmap |= 0x01; }
    else if (cmd == "R1OFF") { newBitmap &= ~0x01; }
    else if (cmd == "R2ON")  { newBitmap |= 0x02; }
    else if (cmd == "R2OFF") { newBitmap &= ~0x02; }
    else if (cmd == "R3ON")  { newBitmap |= 0x04; }
    else if (cmd == "R3OFF") { newBitmap &= ~0x04; }
    else if (cmd == "R4ON")  { newBitmap |= 0x08; }
    else if (cmd == "R4OFF") { newBitmap &= ~0x08; }
    else {
        request->send(400, "text/plain", "ERR UNKNOWN_CMD");
        return;
    }

    if (applyRelayBitmap(newBitmap)) {
        if (newBitmap && !clientConnected) {
            webOverrideSet(true);
            totReset();
        } else if (!newBitmap) {
            webOverrideSet(false);
            totStop();
        }
        failsafeActivity();
        tcpNotifyState();
        request->send(200, "text/plain", "OK");
    } else {
        request->send(500, "text/plain", "ERR I2C");
    }
}

void webServerInit()
{
    startTime = millis();

    // Load persisted TOT
    prefs.begin("sdrrelay", false);
    uint32_t saved = prefs.getUInt("tot_sec", 0xFFFFFFFF);
    if (saved != 0xFFFFFFFF) {
        totSetSecondsVal(saved);
    }

    server.on("/", HTTP_GET, [](AsyncWebServerRequest* request) {
        request->send(200, "text/html", HTML_HEAD);
    });

    server.on("/api/state", HTTP_GET, [](AsyncWebServerRequest* request) {
        request->send(200, "application/json", buildStateJson());
    });

    server.on("/api/cmd", HTTP_GET, [](AsyncWebServerRequest* request) {
        String cmd;
        if (request->hasParam("c")) {
            cmd = request->getParam("c")->value();
        }
        handleRelayCmd(cmd, request);
    });

    // TOT: set timeout seconds
    server.on("/api/tot", HTTP_GET, [](AsyncWebServerRequest* request) {
        if (request->hasParam("v")) {
            int v = request->getParam("v")->value().toInt();
            if (v >= 0) {
                totSetSecondsVal((uint32_t)v);
                prefs.putUInt("tot_sec", (uint32_t)v);
                tcpNotifyTot((uint32_t)v);
                request->send(200, "text/plain", "OK"); return;
            }
        }
        request->send(400, "text/plain", "ERR");
    });

    // Debug log API
    server.on("/api/log", HTTP_GET, [](AsyncWebServerRequest* request) {
        String html;
        for (int i = 0; i < remoteLogCount; i++) {
            int idx = (remoteLogHead - remoteLogCount + i + REMOTE_LOG_SIZE) % REMOTE_LOG_SIZE;
            const char* entry = remoteLog[idx];
            char cls[4] = "tcp";
            if (strncmp(entry, "RX", 2) == 0) strcpy(cls, "hid");
            else if (strncmp(entry, "ERR", 3) == 0 || strncmp(entry, "FS", 2) == 0)
                strcpy(cls, "err");
            html += "<div class='" + String(cls) + "'>" + String(entry) + "</div>";
        }
        if (html.length() == 0) html = "<div>No commands yet</div>";
        request->send(200, "text/html", html);
    });

    // WiFi config page
    server.on("/wifi", HTTP_GET, [](AsyncWebServerRequest* request) {
        char ssid[33] = {0}, pass[65] = {0};
        networkLoadWiFi(ssid, sizeof(ssid), pass, sizeof(pass));

        NetState st = networkGetState();
        String stateStr;
        switch (st) {
        case NET_ETH:     stateStr = "Ethernet"; break;
        case NET_ETH_AP:  stateStr = "Ethernet + Mesh AP active"; break;
        case NET_WIFI:    stateStr = "WiFi STA"; break;
        case NET_AP:      stateStr = "AP Mode (Config)"; break;
        default:          stateStr = "Offline"; break;
        }

        String apInfo;
        if (st == NET_AP || st == NET_ETH_AP) {
            apInfo = "<div style='background:#1a2a3a;padding:10px;border-radius:6px;margin:12px 0'>"
                "<p style='color:#58a6ff;font-weight:bold'>AP: " + String(networkGetSSID()) + "</p>"
                "<p style='color:#8b949e;font-size:.85em'>Password: " + String(st == NET_ETH_AP ? "sdrmesh1" : "sdremote1") + "</p>"
                "<p style='color:#8b949e;font-size:.85em'>Open: http://" + networkGetIP().toString() + "</p>"
                "</div>";
        } else {
            apInfo = "<p style='color:#8b949e;font-size:.85em;margin:12px 0'>IP: " + networkGetIP().toString() + "</p>";
        }

        String html = "<!DOCTYPE html><html><head><meta charset='UTF-8'><meta name='viewport' content='width=device-width,initial-scale=1'><title>Network Setup</title><style>"
            "*{box-sizing:border-box;margin:0;padding:0}"
            "body{font-family:system-ui,sans-serif;background:#0d1117;color:#c9d1d9;display:flex;flex-direction:column;align-items:center;padding:20px;min-height:100vh}"
            ".card{background:#161b22;border:1px solid #30363d;border-radius:8px;padding:24px;margin:12px 0;width:100%;max-width:400px}"
            "h1{color:#58a6ff;font-size:1.1em;margin-bottom:8px}"
            "h2{color:#8b949e;font-size:.9em;margin-bottom:16px}"
            "label{display:block;color:#8b949e;margin:12px 0 4px;font-size:.85em}"
            "input{width:100%;padding:8px 10px;border-radius:6px;border:1px solid #30363d;background:#0d1117;color:#c9d1d9}"
            ".btn{display:block;width:100%;padding:10px;margin-top:12px;border-radius:6px;border:0;font-weight:bold;cursor:pointer;text-align:center;text-decoration:none}"
            ".btn-save{background:#238636;color:#fff}"
            ".btn-mesh{background:#d29922;color:#000}"
            ".btn-join{background:#1a5fb4;color:#fff}"
            ".btn-back{background:#30363d;color:#c9d1d9}"
            ".sep{border-top:1px solid #30363d;margin:16px 0}"
            ".badge{display:inline-block;padding:2px 8px;border-radius:99px;font-size:.75em;font-weight:bold}"
            ".eth{background:#1a3a2a;color:#3fb950}"
            ".wifi{background:#1a2a3a;color:#58a6ff}" 
            ".ap{background:#3a2a1a;color:#d29922}"
            "a{color:#58a6ff}"
            "</style></head><body><div class='card'>"
            "<h1>SDR Remote - Network</h1>"
            "<p>Status: <span style='font-weight:bold;color:#3fb950'>" + stateStr + "</span></p>"
            + apInfo
            + "<div class='sep'></div>"
            + "<h2>Connect to WiFi Network</h2>"
            + "<form action='/api/wifi' method='POST'>"
            "<label>SSID</label><input name='ssid' value='" + String(ssid) + "' placeholder='Network name' required>"
            "<label>Password</label><input name='pass' type='password' value='" + String(pass) + "' placeholder='Leave blank for open network'>"
            "<button class='btn btn-save' type='submit'>Save & Connect</button>"
            "</form>"
            + (st == NET_AP ? "<form action='/api/wifi' method='POST' style='margin-top:8px'><button class='btn btn-back' type='submit'>Restart (try again)</button></form>" : "")
            + "<div class='sep'></div>"
            + "<h2>Mesh Mode</h2>"
            "<p style='font-size:.8em;color:#8b949e;margin-bottom:8px'>Direct device-to-device connection. No router needed.</p>"
            "<a href='/api/mesh' class='btn btn-mesh'>Start Mesh (Host SDR-Mesh)</a>"
            "<p style='font-size:.75em;color:#8b949e;margin:8px 0'>Hosts network 'SDR-Mesh' for the other device to join. Works alongside Ethernet.</p>"
            "<a href='/api/meshjoin' class='btn btn-join' style='margin-top:4px'>Join Mesh (Connect to SDR-Mesh)</a>"
            "<p style='font-size:.75em;color:#8b949e;margin:8px 0'>Connects to the mesh hosted by the other device.</p>"
            "<div class='sep'></div>"
            "<a href='/' style='color:#8b949e;font-size:.85em'>&larr; Back to Control</a>"
            "</div></body></html>";
        request->send(200, "text/html", html);
    });

    // Save WiFi config
    server.on("/api/wifi", HTTP_POST, [](AsyncWebServerRequest* request) {
        String ssid, pass;
        if (request->hasParam("ssid", true)) ssid = request->getParam("ssid", true)->value();
        if (request->hasParam("pass", true)) pass = request->getParam("pass", true)->value();
        if (ssid.length() == 0) {
            // Restart without saving (user wants to retry)
            request->send(200, "text/html",
                "<!DOCTYPE html><html><head><meta charset='UTF-8'><meta http-equiv='refresh' content='3;url=/wifi'></head>"
                "<body style='font-family:system-ui,sans-serif;background:#0d1117;color:#c9d1d9;display:flex;align-items:center;justify-content:center;height:100vh'>"
                "<div style='text-align:center'><p>Restarting...</p></div></body></html>");
            delay(100);
            ESP.restart();
            return;
        }
        networkSaveWiFi(ssid.c_str(), pass.c_str());
        request->send(200, "text/html",
            "<!DOCTYPE html><html><head><meta charset='UTF-8'><meta http-equiv='refresh' content='3;url=/'></head>"
            "<body style='font-family:system-ui,sans-serif;background:#0d1117;color:#c9d1d9;display:flex;align-items:center;justify-content:center;height:100vh'>"
            "<div style='text-align:center'><p>WiFi saved. Restarting...</p><p style='color:#8b949e;font-size:.85em'>Reconnect to network if needed.</p></div>"
            "</body></html>");
    });

    // Network status
    server.on("/api/netstatus", HTTP_GET, [](AsyncWebServerRequest* request) {
        String json = "{\"state\":";
        switch (networkGetState()) {
        case NET_ETH:  json += "\"eth\""; break;
        case NET_WIFI: json += "\"wifi\""; break;
        case NET_AP:   json += "\"ap\""; break;
        default:       json += "\"off\""; break;
        }
        json += ",\"ssid\":\"" + String(networkGetSSID()) + "\"}";
        request->send(200, "application/json", json);
    });

    // Mesh mode: start AP with "SDR-Mesh"
    server.on("/api/mesh", HTTP_GET, [](AsyncWebServerRequest* request) {
        networkStartMesh();
        request->send(200, "text/html",
            "<!DOCTYPE html><html><head><meta charset='UTF-8'><meta http-equiv='refresh' content='5;url=/wifi'></head>"
            "<body style='font-family:system-ui,sans-serif;background:#0d1117;color:#c9d1d9;display:flex;align-items:center;justify-content:center;height:100vh'>"
            "<div style='text-align:center'><p style='color:#3fb950;font-weight:bold'>Mesh Started</p><p>SSID: SDR-Mesh</p><p>Password: sdrmesh1</p><p style='color:#8b949e;font-size:.85em;margin-top:12px'>Connect the other device to this network.</p></div>"
            "</body></html>");
    });

    // Join mesh as client
    server.on("/api/meshjoin", HTTP_GET, [](AsyncWebServerRequest* request) {
        networkJoinMesh();
        request->send(200, "text/html",
            "<!DOCTYPE html><html><head><meta charset='UTF-8'><meta http-equiv='refresh' content='3;url=/wifi'></head>"
            "<body style='font-family:system-ui,sans-serif;background:#0d1117;color:#c9d1d9;display:flex;align-items:center;justify-content:center;height:100vh'>"
            "<div style='text-align:center'><p style='color:#3fb950;font-weight:bold'>Joining Mesh</p><p>Connecting to SDR-Mesh.</p><p style='color:#8b949e;font-size:.85em;margin-top:12px'>Restarting...</p></div>"
            "</body></html>");
    });

    server.onNotFound([](AsyncWebServerRequest* request) {
        request->send(404, "text/plain", "Not found");
    });
}

void webServerStart()
{
    server.begin();
    if (SERIAL_DEBUG) {
        Serial.printf("Web server started on port %u\n", WEB_SERVER_PORT);
    }
}
