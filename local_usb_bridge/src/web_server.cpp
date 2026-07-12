#include "web_server.h"
#include "config.h"
#include "network_client.h"
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <Preferences.h>

static Preferences prefs;

extern bool isUsbLockedOut();

static AsyncWebServer server(WEB_SERVER_PORT);

// ── HID command log (circular buffer) ──────────────────────────────────

#define LOG_SIZE 50
static char hidLog[LOG_SIZE][96];
static int logHead = 0;
static int logCount = 0;

void webServerLogHidCommand(const char* cmd) {
    snprintf(hidLog[logHead], sizeof(hidLog[0]), "HID  %s", cmd);
    logHead = (logHead + 1) % LOG_SIZE;
    if (logCount < LOG_SIZE) logCount++;
}

void webServerLogRemoteResponse(const char* resp) {
    snprintf(hidLog[logHead], sizeof(hidLog[0]), "TCP  %s", resp);
    logHead = (logHead + 1) % LOG_SIZE;
    if (logCount < LOG_SIZE) logCount++;
}

// ── HTML page (inline to avoid SPIFFS dependency) ─────────────────────

static const char HTML_HEAD[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>SDR Relay Bridge</title>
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
  .btn-cmd{background:#30363d;color:#c9d1d9}
  .actions{display:flex;gap:8px;margin-top:12px}
  .actions button{flex:1}
  .footer{color:#484f58;font-size:.8em;margin-top:auto;padding:16px}
  .refresh{text-align:center}
  .refresh a{color:#58a6ff}
  .log{background:#0d1117;border:1px solid #21262d;border-radius:4px;padding:10px;max-height:200px;overflow-y:auto;font-family:monospace;font-size:.8em;margin-top:8px}
  .log div{padding:2px 0;border-bottom:1px solid #161b22}
  .log .hid{color:#58a6ff}
  .log .tcp{color:#3fb950}
  .log .err{color:#f85149}
</style>
</head>
<body>
<div class="card">
  <h1>SDR Relay Bridge</h1>
  <h2>USB HID → TCP Bridge</h2>
  <div class="status"><span class="label">Remote</span><span class="value" id="addr">--</span></div>
  <div class="status"><span class="label">TCP</span><span class="value" id="tcp">--</span></div>
  <div class="status"><span class="label">Handshake</span><span class="value" id="hs">--</span></div>
  <div class="status"><span class="label">Desired</span><span class="value" id="desired">0000</span></div>
  <div class="status"><span class="label">Confirmed</span><span class="value" id="confirmed">0000</span></div>
  <div class="status"><span class="label">Lockout</span><span class="value" id="lockout">--</span></div>
  <div class="status"><span class="label">TOT</span><span class="value" id="tot">--</span></div>
  <div class="status">
    <span class="label">Set TOT (s)</span>
    <input id="totIn" type="number" min="0" value="300" style="width:80px;background:#21262d;color:#c9d1d9;border:1px solid #30363d;border-radius:4px;padding:4px">
    <button class="btn-cmd" onclick="setTot()">Set</button>
  </div>
</div>
<div class="card">
  <h2>Relay State</h2>
  <div class="relay-grid" id="relays"></div>
</div>
<div class="card">
  <h2>Relay Controls</h2>
  <div class="relay-grid" id="controls"></div>
</div>
<div class="card">
  <h2>Master</h2>
  <div class="actions">
    <button class="btn-on" onclick="cmd('ALLON')">All Relays On</button>
    <button class="btn-off" onclick="cmd('ALLOFF')">All Relays Off</button>
  </div>
</div>
<div class="card">
  <h2>Debug Log</h2>
  <div class="log" id="log"><div>No commands yet</div></div>
</div>
<div class="card" id="resetCard" style="display:none">
  <h2 style="color:#f85149">USB Disconnected — Locked Out</h2>
  <p style="color:#8b949e">Relays forced off. Reconnect USB and click reset.</p>
  <button class="btn-off" onclick="resetLockout()" style="width:100%">Reset ESP32</button>
</div>
<div class="footer refresh">
  <span id="uptime">--</span> &middot; <a href="javascript:location.reload()">Refresh</a> &middot; <a href="/wifi">WiFi Setup</a>
</div>
<script>
function state(){
  fetch('/api/state').then(r=>r.json()).then(d=>{
    document.getElementById('addr').textContent = d.remote;
    let tc = document.getElementById('tcp');
    tc.textContent = d.tcpConnected ? 'Connected' : 'Disconnected';
    tc.className = 'value ' + (d.tcpConnected ? 'on' : 'off');
    let hs = document.getElementById('hs');
    hs.textContent = d.handshake ? 'OK' : 'Not established';
    hs.className = 'value ' + (d.handshake ? 'on' : 'warn');
    document.getElementById('desired').textContent =
      (d.desired&8?'1':'0')+(d.desired&4?'1':'0')+(d.desired&2?'1':'0')+(d.desired&1?'1':'0');
    document.getElementById('confirmed').textContent = 
      (d.confirmed&8?'1':'0')+(d.confirmed&4?'1':'0')+(d.confirmed&2?'1':'0')+(d.confirmed&1?'1':'0');
    document.getElementById('lockout').textContent = d.lockout?'LOCKED':'OK';
    document.getElementById('lockout').className = 'value '+(d.lockout?'off':'on');
    document.getElementById('resetCard').style.display = d.lockout?'block':'none';
    let totEl = document.getElementById('tot');
    if(d.totInfinite && d.totSet==0){ totEl.textContent = 'INF'; totEl.className = 'value on'; }
    else if(d.totRemaining>0){ totEl.textContent = d.totRemaining+'s / '+d.totSet+'s'; totEl.className = 'value '+(d.totRemaining>10?'on':'off'); }
    else { totEl.textContent = '0s / '+d.totSet+'s'; totEl.className = 'value on'; }
    document.getElementById('uptime').textContent = d.uptime + 's';
    let r = document.getElementById('relays');
    r.innerHTML = d.relays.map((st,i)=>{
      return '<div class="relay-row"><span class="name">'+d.names[i]+'</span><span class="state '+(st?'on':'off')+'">'+(st?'ON':'OFF')+'</span></div>';
    }).join('');
    let c = document.getElementById('controls');
    c.innerHTML = d.relays.map((st,i)=>{
      let n = i+1;
      return '<div class="relay-row"><span class="name">'+d.names[i]+'</span><div style="display:flex;gap:4px"><button class="btn-on" onclick="cmd(\'R'+n+'ON\')">ON</button><button class="btn-off" onclick="cmd(\'R'+n+'OFF\')">OFF</button></div></div>';
    }).join('');
  });
}
function cmd(c){
  fetch('/api/cmd?c='+c).then(r=>r.text()).then(t=>{
    if(t==='OK') state();
  });
}
function setTot(){
  let v = document.getElementById('totIn').value;
  fetch('/api/tot?v='+v).then(r=>r.text()).then(state());
}
function resetLockout(){
  if(confirm('Reset ESP32? Relays will stay off.')){
    fetch('/api/reset').then(()=>{document.body.innerHTML='<h1 style=color:#58a6ff>Resetting...</h1>'});
  }
}
function fetchLog(){
  fetch('/api/log').then(r=>r.text()).then(t=>{
    document.getElementById('log').innerHTML = t || '<div>No commands yet</div>';
  });
}
setInterval(state,2000);
setInterval(fetchLog,2000);
state();
fetchLog();
</script>
</body>
</html>
)rawliteral";

// ── API endpoint data ─────────────────────────────────────────────────

static unsigned long startTime = 0;

static String buildStateJson()
{
    uint8_t desired  = networkGetDesiredBitmap();
    uint8_t confirmed = networkGetConfirmedBitmap();
    bool tc = networkIsConnected();
    bool hs = handshakeComplete;

    String json = "{";
    json += "\"remote\":\"" + String(networkGetRemoteAddr()) + "\",";
    json += "\"tcpConnected\":" + String(tc ? "true" : "false") + ",";
    json += "\"handshake\":"   + String(hs ? "true" : "false") + ",";
    json += "\"desired\":"     + String(desired) + ",";
    json += "\"confirmed\":"   + String(confirmed) + ",";
    json += "\"lockout\":"    + String(isUsbLockedOut() ? "true" : "false") + ",";
    json += "\"totSet\":"     + String(networkGetTotSet()) + ",";
    json += "\"totRemaining\":" + String(networkGetTotRemaining()) + ",";
    json += "\"totInfinite\":" + String(networkIsTotInfinite() ? "true" : "false") + ",";
    json += "\"uptime\":"      + String((millis() - startTime) / 1000) + ",";
    json += "\"names\":[";
    for (int i = 0; i < 4; i++) {
        json += "\"" + String(RELAY_NAMES[i]) + "\"";
        if (i < 3) json += ",";
    }
    json += "],";
    json += "\"relays\":[";
    for (int i = 0; i < 4; i++) {
        json += String((confirmed >> i) & 1);
        if (i < 3) json += ",";
    }
    json += "]}";
    return json;
}

// ── Initialise ─────────────────────────────────────────────────────────

void webServerInit()
{
    startTime = millis();

    // Main status page
    server.on("/", HTTP_GET, [](AsyncWebServerRequest* request) {
        request->send(200, "text/html", HTML_HEAD);
    });

    // JSON state API
    server.on("/api/state", HTTP_GET, [](AsyncWebServerRequest* request) {
        request->send(200, "application/json", buildStateJson());
    });

    // Manual relay control API — use query parameter to avoid regex dependency
    server.on("/api/cmd", HTTP_GET, [](AsyncWebServerRequest* request) {
        String cmd;
        if (request->hasParam("c")) {
            cmd = request->getParam("c")->value();
        }

        bool ok = false;

        if (cmd == "ALLON") {
            ok = networkPushEvent(EVENT_ALL, 0, 1);
        } else if (cmd == "ALLOFF") {
            ok = networkPushEvent(EVENT_ALL, 0, 0);
        } else if (cmd == "R1ON") {
            ok = networkPushEvent(EVENT_SET_RELAY, 1, 1);
        } else if (cmd == "R1OFF") {
            ok = networkPushEvent(EVENT_SET_RELAY, 1, 0);
        } else if (cmd == "R2ON") {
            ok = networkPushEvent(EVENT_SET_RELAY, 2, 1);
        } else if (cmd == "R2OFF") {
            ok = networkPushEvent(EVENT_SET_RELAY, 2, 0);
        } else if (cmd == "R3ON") {
            ok = networkPushEvent(EVENT_SET_RELAY, 3, 1);
        } else if (cmd == "R3OFF") {
            ok = networkPushEvent(EVENT_SET_RELAY, 3, 0);
        } else if (cmd == "R4ON") {
            ok = networkPushEvent(EVENT_SET_RELAY, 4, 1);
        } else if (cmd == "R4OFF") {
            ok = networkPushEvent(EVENT_SET_RELAY, 4, 0);
        } else {
            request->send(400, "text/plain", "ERR UNKNOWN_CMD");
            return;
        }

        if (ok) {
            char buf[64];
            snprintf(buf, sizeof(buf), "WEB  %s", cmd.c_str());
            webServerLogHidCommand(buf);
            request->send(200, "text/plain", "OK");
        } else {
            request->send(503, "text/plain", "ERR QUEUE_FULL");
        }
    });

    // Reset ESP32
    server.on("/api/reset", HTTP_GET, [](AsyncWebServerRequest* request) {
        request->send(200, "text/plain", "Resetting...");
        delay(100);
        ESP.restart();
    });

    // TOT set
    server.on("/api/tot", HTTP_GET, [](AsyncWebServerRequest* request) {
        if (request->hasParam("v")) {
            int v = request->getParam("v")->value().toInt();
            if (v >= 0) {
                prefs.putUInt("tot_sec", (uint32_t)v);
                networkSendTot((uint32_t)v);
                request->send(200, "text/plain", "OK");
                return;
            }
        }
        request->send(400, "text/plain", "ERR");
    });

    // Debug log API
    server.on("/api/log", HTTP_GET, [](AsyncWebServerRequest* request) {
        String html;
        for (int i = 0; i < logCount; i++) {
            int idx = (logHead - logCount + i + LOG_SIZE) % LOG_SIZE;
            const char* entry = hidLog[idx];
            char cls[4] = "tcp";
            if (strncmp(entry, "HID", 3) == 0) strcpy(cls, "hid");
            else if (strncmp(entry, "ERR", 3) == 0 || strncmp(entry, "TCP  ERR", 8) == 0)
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

        NetStateLocal st = networkGetWiFiState();
        String stateStr = (st == NETL_WIFI) ? "WiFi Connected" : "AP Mode (Config)";
        String apInfo;
        IPAddress ip = (st == NETL_WIFI) ? WiFi.localIP() : WiFi.softAPIP();
        if (st == NETL_WIFI) {
            apInfo = "<p style='color:#8b949e;font-size:.85em;margin:12px 0'>IP: " + ip.toString() + "</p>";
        } else {
            const char* apName = networkGetAPSSID();
            bool isMesh = (strstr(apName, "Mesh") != nullptr);
            apInfo = "<div style='background:#1a2a3a;padding:10px;border-radius:6px;margin:12px 0'>"
                "<p style='color:#58a6ff;font-weight:bold'>AP: " + String(apName) + "</p>"
                "<p style='color:#8b949e;font-size:.85em'>Password: " + String(isMesh ? "sdrmesh1" : "sdlocal1") + "</p>"
                "<p style='color:#8b949e;font-size:.85em'>Open: http://" + ip.toString() + "</p>"
                "</div>";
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
            ".sep{border-top:1px solid #30363d;margin:16px 0}"
            "a{color:#58a6ff}"
            "</style></head><body><div class='card'>"
            "<h1>SDR Bridge - Network</h1>"
            "<p>Status: <span style='font-weight:bold;color:#3fb950'>" + stateStr + "</span></p>"
            + apInfo
            + "<div class='sep'></div>"
            + "<h2>Connect to WiFi Network</h2>"
            + "<form action='/api/wifi' method='POST'>"
            "<label>SSID</label><input name='ssid' value='" + String(ssid) + "' placeholder='Network name' required>"
            "<label>Password</label><input name='pass' type='password' value='" + String(pass) + "' placeholder='Leave blank for open network'>"
            "<button class='btn btn-save' type='submit'>Save & Connect</button>"
            "</form>"
            + "<div class='sep'></div>"
            + "<h2>Mesh Mode</h2>"
            "<p style='font-size:.8em;color:#8b949e;margin-bottom:8px'>Direct connection to the remote controller.</p>"
            "<a href='/api/mesh' class='btn btn-mesh'>Start Mesh (Host SDR-Mesh)</a>"
            "<p style='font-size:.75em;color:#8b949e;margin:8px 0'>Hosts network for remote to join.</p>"
            "<a href='/api/meshjoin' class='btn btn-join' style='margin-top:4px'>Join Mesh (Connect to SDR-Mesh)</a>"
            "<p style='font-size:.75em;color:#8b949e;margin:8px 0'>Connects to mesh hosted by remote.</p>"
            "<div class='sep'></div>"
            "<a href='/' style='color:#8b949e;font-size:.85em'>&larr; Back to Control</a>"
            "</div></body></html>";
        request->send(200, "text/html", html);
    });

    server.on("/api/wifi", HTTP_POST, [](AsyncWebServerRequest* request) {
        String ssid, pass;
        if (request->hasParam("ssid", true)) ssid = request->getParam("ssid", true)->value();
        if (request->hasParam("pass", true)) pass = request->getParam("pass", true)->value();
        if (ssid.length() == 0) {
            request->send(400, "text/plain", "SSID required");
            return;
        }
        networkSaveWiFi(ssid.c_str(), pass.c_str());
        request->send(200, "text/html",
            "<!DOCTYPE html><html><head><meta charset='UTF-8'><meta http-equiv='refresh' content='3;url=/wifi'></head>"
            "<body style='font-family:system-ui,sans-serif;background:#0d1117;color:#c9d1d9;display:flex;align-items:center;justify-content:center;height:100vh'>"
            "<div style='text-align:center'><p>WiFi saved. Restarting...</p></div>"
            "</body></html>");
    });

    // Mesh mode
    server.on("/api/mesh", HTTP_GET, [](AsyncWebServerRequest* request) {
        networkStartMesh();
        request->send(200, "text/html",
            "<!DOCTYPE html><html><head><meta charset='UTF-8'><meta http-equiv='refresh' content='5;url=/wifi'></head>"
            "<body style='font-family:system-ui,sans-serif;background:#0d1117;color:#c9d1d9;display:flex;align-items:center;justify-content:center;height:100vh'>"
            "<div style='text-align:center'><p style='color:#3fb950;font-weight:bold'>Mesh Started</p><p>SSID: SDR-Mesh</p><p>Password: sdrmesh1</p><p style='color:#8b949e;font-size:.85em;margin-top:12px'>Connect the other device to this network.</p></div>"
            "</body></html>");
    });

    // Join mesh
    server.on("/api/meshjoin", HTTP_GET, [](AsyncWebServerRequest* request) {
        networkJoinMesh();
        request->send(200, "text/html",
            "<!DOCTYPE html><html><head><meta charset='UTF-8'><meta http-equiv='refresh' content='3;url=/wifi'></head>"
            "<body style='font-family:system-ui,sans-serif;background:#0d1117;color:#c9d1d9;display:flex;align-items:center;justify-content:center;height:100vh'>"
            "<div style='text-align:center'><p style='color:#3fb950;font-weight:bold'>Joining Mesh</p><p>Connecting to SDR-Mesh with password sdrmesh1.</p><p style='color:#8b949e;font-size:.85em;margin-top:12px'>Restarting...</p></div>"
            "</body></html>");
    });

    // Not found handler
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
