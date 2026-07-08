#include "web_server.h"
#include "config.h"
#include "relay_controller.h"
#include "tcp_server.h"
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <Preferences.h>

static AsyncWebServer server(WEB_SERVER_PORT);
static unsigned long startTime = 0;
static Preferences prefs;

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
</style>
</head>
<body>
<div class="card">
  <h1>SDR Relay Controller</h1>
  <h2>Remote Relay Controller — MOD-IO</h2>
  <div class="status"><span class="label">IP Address</span><span class="value" id="ip">--</span></div>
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
  <div class="relay-grid" id="direct"></div>
</div>
<div class="footer refresh">
  <span id="uptime">--</span> &middot; <a href="javascript:location.reload()">Refresh</a>
</div>
<script>
function state(){
  fetch('/api/state').then(r=>r.json()).then(d=>{
    document.getElementById('ip').textContent = d.ip;
    document.getElementById('client').textContent = d.clientAddr||'None';
    document.getElementById('client').className = 'value '+(d.clientConnected?'on':'off');
    document.getElementById('stateBits').textContent =
      (d.bitmap&8?'1':'0')+(d.bitmap&4?'1':'0')+(d.bitmap&2?'1':'0')+(d.bitmap&1?'1':'0');
    document.getElementById('failsafe').textContent = d.failsafe?'OK':'TRIGGERED';
    document.getElementById('failsafe').className = 'value '+(d.failsafe?'on':'off');
    let totEl = document.getElementById('tot');
    if(d.totSet==0){ totEl.textContent = 'INF'; totEl.className = 'value on'; }
    else { totEl.textContent = d.totRemaining+'s'; totEl.className = 'value '+(d.totRemaining>10?'on':'off'); }
    document.getElementById('uptime').textContent = d.uptime+'s';
    let names = ['Relay 1 (PTT)','Relay 2 (AMP)','Relay 3 (Spare)','Relay 4 (Spare)'];
    let r = document.getElementById('relays');
    r.innerHTML = d.relays.map((st,i)=>{
      return '<div class="relay-row"><span class="name">'+names[i]+'</span><span class="state '+(st?'on':'off')+'">'+(st?'ON':'OFF')+'</span></div>';
    }).join('');
    let rd = document.getElementById('direct');
    rd.innerHTML = d.relays.map((st,i)=>{
      return '<div class="relay-row"><span class="name">'+names[i]+'</span><div class="toggle-group"><button class="btn-on" onclick="ctrl(\'R'+(i+1)+'ON\')">ON</button><button class="btn-off" onclick="ctrl(\'R'+(i+1)+'OFF\')">OFF</button></div></div>';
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
</script>
</body>
</html>
)rawliteral";

static String buildStateJson()
{
    uint8_t bm = relayGetBitmap();
    String json = "{";
    json += "\"ip\":\"" + WiFi.localIP().toString() + "\",";
    json += "\"clientConnected\":" + String(clientConnected ? "true" : "false") + ",";
    json += "\"clientAddr\":\"" + String(clientAddrStr) + "\",";
    json += "\"bitmap\":" + String(bm) + ",";
    json += "\"failsafe\":" + String(failsafeCheck() ? "true" : "false") + ",";
    json += "\"totSet\":" + String(totSetSeconds) + ",";
    json += "\"totRemaining\":" + String(totRemaining) + ",";
    json += "\"uptime\":" + String((millis() - startTime) / 1000) + ",";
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
        failsafeActivity();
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
                request->send(200, "text/plain", "OK"); return;
            }
        }
        request->send(400, "text/plain", "ERR");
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
