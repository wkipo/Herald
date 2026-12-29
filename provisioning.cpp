#include "provisioning.h"
#include <memory>
#include "entity_icons.h"
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <DNSServer.h>
#include <ArduinoJson.h>
#include <lvgl.h>
#include "setup_routes.h"

static DNSServer      dnsServer;
static AsyncWebServer webServer(80);
static const AppConfig *prefill = nullptr;
static lv_obj_t       *setupScreen = nullptr;
static volatile bool   rebootPending = false;
static unsigned long   rebootAt = 0;
static bool            isBackgroundMode = false;

// ── Param helpers (work with any ESPAsyncWebServer fork) ─────────

static String getParam(AsyncWebServerRequest *r, const char *name) {
  if (r->hasParam(name, true)) return r->getParam(name, true)->value();
  if (r->hasParam(name))       return r->getParam(name)->value();
  return String();
}

static bool hasParam(AsyncWebServerRequest *r, const char *name) {
  return r->hasParam(name, true) || r->hasParam(name);
}

// ── HTML head with CSS + JavaScript (PROGMEM) ────────────────────
static const char PAGE_HEAD[] PROGMEM = R"rawlit(<!DOCTYPE html><html><head>
<meta charset="UTF-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Herald settings</title><style>
*{box-sizing:border-box}
body{font-family:-apple-system,system-ui,sans-serif;background:#1E1E32;color:#E0E0F0;margin:0;padding:16px}
h1{color:#FF8C20;text-align:center;font-size:1.4em}
h2{color:#B0B0D8;font-size:1em;margin-top:20px;border-bottom:1px solid #3C3C5A;padding-bottom:4px}
h3{color:#FF8C20;font-size:.95em;margin-top:16px}
form{max-width:560px;margin:0 auto}
label{display:block;margin-top:10px;color:#B0B0D8;font-size:.85em}
input,textarea,select{width:100%;padding:10px;margin-top:3px;border:1px solid #3C3C5A;
  border-radius:8px;background:#252540;color:#FFF;font-size:1em}
textarea{height:80px;resize:vertical}
select{appearance:auto}
button[type=submit]{display:block;width:100%;padding:14px;margin-top:24px;border:none;
  border-radius:10px;background:#FF8C20;color:#FFF;font-size:1.1em;cursor:pointer}
button[type=submit]:hover{background:#FFAA40}
.hint{color:#8888A8;font-size:.78em;margin-top:2px}
.room-section{border:1px solid #3C3C5A;border-radius:10px;padding:12px;margin-top:12px;background:#20203A}
.entity-row{display:flex;gap:6px;align-items:end;flex-wrap:wrap}
.entity-row>div{flex:1;min-width:120px}
.entity-row>div:nth-child(3){flex:0 0 80px;min-width:80px}
.entity-row>div:nth-child(4){flex:0 0 80px;min-width:80px}
.cb-row{display:flex;align-items:center;gap:8px;margin-top:10px}
.cb-row input[type=checkbox]{width:auto;margin:0}
.cb-row label{margin:0;display:inline}
.hidden{display:none}
.scan-btn{display:inline-block;width:auto;padding:8px 16px;margin-top:6px;
  font-size:.9em;background:#3C3C6A;border-radius:8px;color:#E0E0F0;cursor:pointer;border:none}
.scan-btn:hover{background:#5050A0}
.scan-btn:disabled{opacity:.5;cursor:default}
.wifi-item{padding:10px;margin:4px 0;background:#2A2A48;border-radius:6px;cursor:pointer;
  display:flex;justify-content:space-between;align-items:center}
.wifi-item:hover{background:#3A3A58}
.wifi-info{color:#8888A8;font-size:.85em}
.reset-btn{display:block;width:100%;padding:14px;margin-top:12px;border:none;
  border-radius:10px;background:#882020;color:#FFF;font-size:1em;cursor:pointer}
.reset-btn:hover{background:#AA3030}
.ip-info{text-align:center;color:#8888A8;font-size:.85em;margin-bottom:4px}
@media(max-width:480px){
  body{padding:10px}
  .entity-row{flex-direction:column}
  .entity-row>div,.entity-row>div:nth-child(3),.entity-row>div:nth-child(4){flex:1 1 100%;min-width:100%}
}
.hint{color:#bec6d9;font-size:.86em;margin-top:6px}
#updates{max-width:560px;margin:24px auto}
#updates a{color:#ffcb86}
[hidden]{display:none!important}
progress{width:100%;accent-color:#ffb057}
body{max-width:820px;margin:auto}
input[type=checkbox]{width:auto}
section,.room-section{border-radius:14px}
nav{display:flex;flex-wrap:wrap;justify-content:center;gap:8px;margin:12px auto 22px}
nav a,#updates a{color:#ffd39e;text-underline-offset:3px}
nav a{background:#30304d;padding:8px 11px;text-decoration:none;border-radius:7px;font-size:.88rem}
nav a:hover{background:#454567}
#updates,#backup{background:#25253c;padding:16px}
#updates h2,#backup h2{margin-top:0}
form button[type=submit]{position:sticky;bottom:8px;z-index:2}
#climate~label input[type=number]{font-variant-numeric:tabular-nums}
input:focus,select:focus,button:focus-visible{outline:2px solid #ffbf78}
</style>
<script>
function updateRooms(){
  var n=parseInt(document.getElementById('room_cnt').value);
  for(var i=0;i<4;i++){
    var el=document.getElementById('room_'+i);
    if(!el) continue;
    var vis=(i<n);
    el.style.display=vis?'block':'none';
    var nm=document.getElementById('r'+i+'_name');
    if(nm) nm.required=vis;
    var inputs=el.querySelectorAll('input,select,textarea');
    for(var j=0;j<inputs.length;j++) inputs[j].disabled=!vis;
  }
  var sel=document.getElementById('local_room');
  var old=sel.value;
  sel.innerHTML='';
  for(var i=0;i<n;i++){
    var o=document.createElement('option');
    o.value=i;
    var nm=document.getElementById('r'+i+'_name');
    o.text='Room '+(i+1)+(nm&&nm.value?' ('+nm.value+')':'');
    sel.appendChild(o);
  }
  if(old<n) sel.value=old;
}
function updateThermo(r){
  var ch=document.getElementById('r'+r+'_thermo').checked;
  var el=document.getElementById('r'+r+'_th_row');
  if(el) el.style.display=ch?'block':'none';
  updateEntityMax(r);
}
function updateEntityMax(r){
  var ch=document.getElementById('r'+r+'_thermo').checked;
  var sel=document.getElementById('r'+r+'_ecnt');
  var max=ch?4:8;
  if(parseInt(sel.value)>max) sel.value=max;
  for(var i=0;i<sel.options.length;i++){
    sel.options[i].disabled=(parseInt(sel.options[i].value)>max);
  }
  updateEntities(r);
}
function updateType(r,e){
  var tp=document.getElementById('r'+r+'e'+e+'_tp').value;
  var dm=document.getElementById('r'+r+'e'+e+'_dm_row');
  if(dm) dm.style.display=(tp==='0')?'inline-flex':'none';
}
function updateEntities(r){
  var n=parseInt(document.getElementById('r'+r+'_ecnt').value);
  for(var i=0;i<8;i++){
    var el=document.getElementById('r'+r+'_e'+i);
    if(el) el.style.display=(i<n)?'flex':'none';
    updateType(r,i);
  }
}
function scanWifi(){
  var btn=document.getElementById('scan_btn');
  btn.textContent='Scanning...';btn.disabled=true;
  fetch('/scan').then(function(r){return r.json()}).then(function(data){
    if(data.status==='scanning'){setTimeout(scanWifi,800);return;}
    var list=document.getElementById('wifi_list');list.innerHTML='';
    if(data.length===0){list.innerHTML='<div style="color:#8888A8;padding:8px">No networks found</div>';}
    else{data.sort(function(a,b){return b.rssi-a.rssi});
    var seen={};
    data.forEach(function(net){
      if(!net.ssid||seen[net.ssid]) return;seen[net.ssid]=1;
      var d=document.createElement('div');d.className='wifi-item';
      var nm=document.createElement('span');nm.textContent=net.ssid;
      var info=document.createElement('span');info.className='wifi-info';
      info.textContent=net.rssi+' dBm'+(net.open?' (open)':'');
      d.appendChild(nm);d.appendChild(info);
      d.onclick=function(){document.getElementById('ssid_input').value=net.ssid;list.innerHTML='';};
      list.appendChild(d);
    });}
    var btn=document.getElementById('scan_btn');
    btn.textContent='Scan WiFi';btn.disabled=false;
  }).catch(function(){
    var btn=document.getElementById('scan_btn');
    btn.textContent='Scan WiFi';btn.disabled=false;
  });
}
function factoryReset(){
  if(confirm('Factory Reset?\n\nThis will erase ALL settings and reboot into setup mode.')){
    fetch('/reset',{method:'POST'}).then(function(){
      document.body.innerHTML='<div style="text-align:center;margin-top:40vh"><h1 style="color:#FF4010">Factory Reset</h1><p>Rebooting into setup mode...</p></div>';
    });
  }
}
</script>
</head><body>)rawlit";

static const char PAGE_TAIL[] PROGMEM = R"rawlit(</body></html>)rawlit";

// ── Helpers ──────────────────────────────────────────────────────

static String htmlEsc(const char *s) {
  String o = s;
  o.replace("&", "&amp;");
  o.replace("<", "&lt;");
  o.replace(">", "&gt;");
  o.replace("\"", "&quot;");
  o.replace("'", "&#39;");
  return o;
}

static String jsonEsc(const String &s) {
  String o;
  o.reserve(s.length() + 4);
  for (unsigned int i = 0; i < s.length(); i++) {
    char c = s.charAt(i);
    if (c == '"') o += "\\\"";
    else if (c == '\\') o += "\\\\";
    else if (c >= 0x20) o += c;
  }
  return o;
}

static void inputField(String &html, const char *label, const char *name,
                       const char *value, const char *type, bool required,
                       const char *placeholder = nullptr,
                       const char *id = nullptr) {
  html += F("<label>");
  html += label;
  if (required) html += F(" *");
  html += F("</label><input type=\"");
  html += type;
  html += F("\" name=\"");
  html += name;
  html += F("\" value=\"");
  html += htmlEsc(value);
  html += '"';
  if (id) { html += F(" id=\""); html += id; html += '"'; }
  if (required) html += F(" required");
  if (placeholder) { html += F(" placeholder=\""); html += placeholder; html += '"'; }
  html += '>';
}

static void selectField(String &html, const char *label, const char *name,
                        const char *id, int value, int min_val, int max_val,
                        const char *onchange = nullptr) {
  html += F("<label>");
  html += label;
  html += F("</label><select name=\"");
  html += name;
  html += F("\" id=\"");
  html += id;
  html += '"';
  if (onchange) { html += F(" onchange=\""); html += onchange; html += '"'; }
  html += '>';
  for (int i = min_val; i <= max_val; i++) {
    html += F("<option value=\"");
    html += String(i);
    html += '"';
    if (i == value) html += F(" selected");
    html += '>';
    html += String(i);
    html += F("</option>");
  }
  html += F("</select>");
}

// ── Generate room section HTML ───────────────────────────────────
static void buildRoomSection(String &html, uint8_t r, const RoomConfig *rc,
                             uint8_t room_count) {
  char buf[32], id[16], name[16];

  snprintf(buf, sizeof(buf), "room_%d", r);
  html += F("<div class=\"room-section\" id=\"");
  html += buf;
  html += F("\" style=\"display:");
  html += (r < room_count) ? "block" : "none";
  html += F("\">");

  snprintf(buf, sizeof(buf), "Room %d", r + 1);
  html += F("<h3>");
  html += buf;
  html += F("</h3>");

  // Room name
  snprintf(name, sizeof(name), "r%d_name", r);
  snprintf(id, sizeof(id), "r%d_name", r);
  html += F("<label>Room Name *</label><input type=\"text\" name=\"");
  html += name;
  html += F("\" id=\"");
  html += id;
  html += F("\" value=\"");
  html += htmlEsc(rc->name);
  html += F("\" placeholder=\"Living Room\" onchange=\"updateRooms()\">");

  // Has thermostat checkbox
  snprintf(name, sizeof(name), "r%d_thermo", r);
  snprintf(buf, sizeof(buf), "updateThermo(%d)", r);
  html += F("<div class=\"cb-row\"><input type=\"checkbox\" name=\"");
  html += name;
  html += F("\" id=\"");
  html += name;
  html += F("\" value=\"1\"");
  if (rc->has_thermostat) html += F(" checked");
  html += F(" onchange=\"");
  html += buf;
  html += F("\"><label>Use Thermostat</label></div>");

  // Thermostat entity ID
  snprintf(id, sizeof(id), "r%d_th_row", r);
  html += F("<div id=\"");
  html += id;
  html += F("\" style=\"display:");
  html += rc->has_thermostat ? "block" : "none";
  html += F("\">");
  snprintf(name, sizeof(name), "r%d_th_id", r);
  inputField(html, "Thermostat Entity ID", name, rc->thermostat_id, "text", false,
             "climate.living_room");
  html += F("</div>");

  // Temp & Humidity sensors
  snprintf(name, sizeof(name), "r%d_temp", r);
  inputField(html, "Temperature Sensor", name, rc->temp_sensor_id, "text", false,
             "sensor.temperature");
  snprintf(name, sizeof(name), "r%d_humid", r);
  inputField(html, "Humidity Sensor", name, rc->humid_sensor_id, "text", false,
             "sensor.humidity");

  // Entity count
  snprintf(name, sizeof(name), "r%d_ecnt", r);
  snprintf(id, sizeof(id), "r%d_ecnt", r);
  snprintf(buf, sizeof(buf), "updateEntities(%d)", r);
  selectField(html, "Number of Entities", name, id,
              rc->entity_count > 0 ? rc->entity_count : 1, 1, MAX_ENTITIES, buf);

  // Entity rows
  for (uint8_t e = 0; e < MAX_ENTITIES; e++) {
    const EntityConfig *ent = &rc->entities[e];
    bool visible = (e < rc->entity_count) || (rc->entity_count == 0 && e == 0);

    snprintf(id, sizeof(id), "r%d_e%d", r, e);
    html += F("<div class=\"entity-row\" id=\"");
    html += id;
    html += F("\" style=\"display:");
    html += visible ? "flex" : "none";
    html += F("\">");

    // Display name
    html += F("<div>");
    snprintf(name, sizeof(name), "r%de%d_nm", r, e);
    snprintf(buf, sizeof(buf), "Entity %d", e + 1);
    inputField(html, "Name", name, ent->display_name, "text", false, buf);
    html += F("</div>");

    // Entity ID
    html += F("<div>");
    snprintf(name, sizeof(name), "r%de%d_id", r, e);
    inputField(html, "Entity ID", name, ent->entity_id, "text", false,
               "light.xxx / switch.xxx");
    html += F("</div>");

    // Type dropdown
    html += F("<div>");
    snprintf(name, sizeof(name), "r%de%d_tp", r, e);
    snprintf(id, sizeof(id), "r%de%d_tp", r, e);
    snprintf(buf, sizeof(buf), "updateType(%d,%d)", r, e);
    html += F("<label>Type</label><select name=\"");
    html += name;
    html += F("\" id=\"");
    html += id;
    html += F("\" onchange=\"");
    html += buf;
    html += F("\">");
    html += F("<option value=\"0\"");
    if (ent->type == ENTITY_LIGHT) html += F(" selected");
    html += F(">Light</option>");
    html += F("<option value=\"1\"");
    if (ent->type == ENTITY_SWITCH) html += F(" selected");
    html += F(">Switch</option>");
    html += F("<option value=\"2\"");
    if (ent->type == ENTITY_BUTTON) html += F(" selected");
    html += F(">Button</option>");
    html += F("</select>");
    html += F("</div>");

    // Icon dropdown
    html += F("<div>");
    snprintf(name, sizeof(name), "r%de%d_ic", r, e);
    html += F("<label>Icon</label><select name=\"");
    html += name;
    html += F("\">");
    {
      static const char *icon_names[] = {
        "None","Standing Lamp","Chandelier","Deco Lights","Amplifier",
        "Television","Power Socket","EV Station","Ceiling","Stereo",
        "Christmas Tree",
      };
      for (int ic = 0; ic < ICON_COUNT; ic++) {
        html += F("<option value=\"");
        html += String(ic);
        html += '"';
        if (ent->icon == ic) html += F(" selected");
        html += '>';
        html += icon_names[ic];
        html += F("</option>");
      }
    }
    html += F("</select>");
    html += F("</div>");

    // Dimmable checkbox
    snprintf(name, sizeof(name), "r%de%d_dm", r, e);
    snprintf(id, sizeof(id), "r%de%d_dm_row", r, e);
    html += F("<div class=\"cb-row\" id=\"");
    html += id;
    html += F("\" style=\"display:");
    html += (ent->type == ENTITY_LIGHT) ? "inline-flex" : "none";
    html += F("\"><input type=\"checkbox\" name=\"");
    html += name;
    html += F("\" value=\"1\"");
    if (ent->dimmable) html += F(" checked");
    html += F("><label>Dimmable</label></div>");

    html += F("</div>"); // entity-row
  }

  html += F("</div>"); // room-section
}

// ── Backup / Restore handlers ───────────────────────────────────

static bool makeBackup(String &json) {
  JsonDocument doc;
  doc["auto_update_checks"] = prefill->auto_update_checks;
  doc["temp_step"] = prefill->temp_step;
  doc["eco_temp"] = prefill->eco_temp;
  doc["comfort_temp"] = prefill->comfort_temp;
  doc["wifi_ssid"]   = prefill->wifi_ssid;
  doc["wifi_pass"]   = prefill->wifi_pass;
  doc["ha_url"]      = prefill->ha_url;
  doc["ha_token"]    = prefill->ha_token;
  doc["room_count"]  = prefill->room_count;
  doc["local_room"]  = prefill->local_room;

  JsonArray rooms = doc.createNestedArray("rooms");
  for (uint8_t r = 0; r < prefill->room_count; r++) {
    const RoomConfig *rc = &prefill->rooms[r];
    JsonObject room = rooms.createNestedObject();
    room["name"]           = rc->name;
    room["has_thermostat"] = rc->has_thermostat;
    room["thermostat_id"]  = rc->thermostat_id;
    room["temp_sensor_id"] = rc->temp_sensor_id;
    room["humid_sensor_id"]= rc->humid_sensor_id;
    room["entity_count"]   = rc->entity_count;

    JsonArray entities = room.createNestedArray("entities");
    for (uint8_t e = 0; e < rc->entity_count; e++) {
      const EntityConfig *ent = &rc->entities[e];
      JsonObject entity = entities.createNestedObject();
      entity["display_name"] = ent->display_name;
      entity["entity_id"]    = ent->entity_id;
      entity["type"]         = (int)ent->type;
      entity["dimmable"]     = (int)ent->dimmable;
      entity["icon"]         = (int)ent->icon;
    }
  }

  if (doc.overflowed() || measureJson(doc) > 16000) return false;
  return serializeJson(doc, json) == measureJson(doc);
}

static bool restoreConfig(const String &body) {
  JsonDocument doc;
  if (deserializeJson(doc, body) || !doc["encrypted"].isNull() ||
      !doc["room_count"].is<int>() || doc["room_count"].as<int>() < 1 ||
      doc["room_count"].as<int>() > MAX_ROOMS ||
      !doc["rooms"].is<JsonArray>() || doc["rooms"].size() != doc["room_count"].as<size_t>())
    return false;

  // A partial import must never silently truncate a password or access token.
  auto fits = [](JsonVariantConst value, size_t capacity) {
    JsonString text = value.as<JsonString>();
    return text && text.size() < capacity && text.size() == strlen(text.c_str());
  };
  if (!fits(doc["wifi_ssid"], sizeof(prefill->wifi_ssid)) ||
      !fits(doc["wifi_pass"], sizeof(prefill->wifi_pass)) ||
      !fits(doc["ha_url"], sizeof(prefill->ha_url)) ||
      !fits(doc["ha_token"], sizeof(prefill->ha_token))) return false;
  std::unique_ptr<AppConfig> buffer(new (std::nothrow) AppConfig);
  if (!buffer) return false;
  AppConfig &cfg = *buffer;
  config_defaults(&cfg);
  cfg.auto_update_checks = doc["auto_update_checks"] | true;
  cfg.temp_step = doc["temp_step"] | 0.5f;
  cfg.eco_temp = doc["eco_temp"] | 18.0f;
  cfg.comfort_temp = doc["comfort_temp"] | 22.0f;
  if (!validPreferences(cfg)) return false;
  strlcpy(cfg.wifi_ssid, doc["wifi_ssid"] | "", sizeof(cfg.wifi_ssid));
  strlcpy(cfg.wifi_pass, doc["wifi_pass"] | "", sizeof(cfg.wifi_pass));
  strlcpy(cfg.ha_url,    doc["ha_url"]    | "", sizeof(cfg.ha_url));
  strlcpy(cfg.ha_token,  doc["ha_token"]  | "", sizeof(cfg.ha_token));
  cfg.room_count = constrain(doc["room_count"] | 1, 1, MAX_ROOMS);
  if (!doc["local_room"].is<uint8_t>() || doc["local_room"].as<int>() >= cfg.room_count) return false;
  cfg.local_room = doc["local_room"].as<uint8_t>();

  JsonArray rooms = doc["rooms"];
  for (uint8_t r = 0; r < cfg.room_count && r < rooms.size(); r++) {
    JsonObject robj = rooms[r];
    if (!robj["entities"].is<JsonArray>() || !robj["name"].is<const char *>()) return false;
    RoomConfig *room = &cfg.rooms[r];

    strlcpy(room->name,           robj["name"]           | "", sizeof(room->name));
    room->has_thermostat =        robj["has_thermostat"]  | false;
    strlcpy(room->thermostat_id,  robj["thermostat_id"]   | "", sizeof(room->thermostat_id));
    strlcpy(room->temp_sensor_id, robj["temp_sensor_id"]  | "", sizeof(room->temp_sensor_id));
    strlcpy(room->humid_sensor_id,robj["humid_sensor_id"] | "", sizeof(room->humid_sensor_id));

    int max_ent = room->has_thermostat ? 4 : MAX_ENTITIES;
    room->entity_count = constrain(robj["entity_count"] | 0, 0, max_ent);

    JsonArray entities = robj["entities"];
    if (!robj["entity_count"].is<int>() || robj["entity_count"].as<int>() != room->entity_count ||
        entities.size() != room->entity_count) return false;
    for (uint8_t e = 0; e < room->entity_count && e < entities.size(); e++) {
      JsonObject eobj = entities[e];
      EntityConfig *ent = &room->entities[e];
      if (!fits(eobj["entity_id"], sizeof(ent->entity_id)) ||
          !fits(eobj["display_name"], sizeof(ent->display_name)) ||
          !eobj["type"].is<uint8_t>() || eobj["type"].as<int>() > 2) return false;

      strlcpy(ent->display_name, eobj["display_name"] | "", sizeof(ent->display_name));
      strlcpy(ent->entity_id,    eobj["entity_id"]    | "", sizeof(ent->entity_id));
      int tp = eobj["type"] | 0;
      ent->type = (tp == 2) ? ENTITY_BUTTON : (tp == 1) ? ENTITY_SWITCH : ENTITY_LIGHT;
      ent->dimmable = eobj["dimmable"] | 0;
      ent->icon = constrain(eobj["icon"] | 0, 0, ICON_COUNT - 1);
    }
  }

  return config_is_valid(&cfg) && config_save(&cfg);
}

#include "setup_transfer.h"

// ── Route handlers ───────────────────────────────────────────────

static void handleRoot(AsyncWebServerRequest *request) {
  String html;

  // AP mode: WiFi-only form
  if (!isBackgroundMode) {
    html.reserve(2048);
    html += FPSTR(PAGE_HEAD);
    html += F("<h1>WiFi Setup</h1>");
    html += F("<form method=\"POST\" action=\"/save\" autocomplete=\"off\">");
    html += F("<label>SSID *</label>");
    html += F("<input type=\"text\" maxlength=\"32\" name=\"ssid\" id=\"ssid_input\" value=\"");
    html += htmlEsc(prefill->wifi_ssid);
    html += F("\" required placeholder=\"Enter or scan for WiFi\">");
    html += F("<button type=\"button\" class=\"scan-btn\" id=\"scan_btn\" onclick=\"scanWifi()\">Scan WiFi</button>");
    html += F("<div id=\"wifi_list\"></div>");
    inputField(html, "Password", "pass", "", "password", false, "Leave blank to keep saved password");
    html += F("<button type=\"submit\">Save &amp; Connect</button>");
    html += F("</form>");
    html += FPSTR(PAGE_TAIL);
    request->send(200, "text/html", html);
    return;
  }

  // Background mode: full settings form
  if (!html.reserve(80000)) return request->send(503, "text/plain", "Insufficient setup memory.");
  html += FPSTR(PAGE_HEAD);

  // Header with IP info
  html += F("<div class=\"ip-info\">");
  html += WiFi.localIP().toString();
  html += F("</div>");
  html += F("<h1>Herald settings</h1><nav><a href='#rooms'>Rooms</a>"
            "<a href='#climate'>Thermostat</a><a href='#schedule'>Updates</a>"
            "<a href='#backup'>Backup</a><a href='#network'>Network</a></nav>");
  html += F("<form method=\"POST\" action=\"/save\" autocomplete=\"off\">");

  html += F("<h2 id='rooms'>Rooms</h2>");

  uint8_t rc = prefill->room_count;
  if (rc < 1) rc = 1;

  selectField(html, "Number of Rooms", "room_cnt", "room_cnt", rc, 1, MAX_ROOMS,
              "updateRooms()");

  // Controller room selector
  html += F("<label>Controller Location</label>");
  html += F("<select name=\"local_room\" id=\"local_room\">");
  for (uint8_t i = 0; i < rc; i++) {
    html += F("<option value=\"");
    html += String(i);
    html += '"';
    if (i == prefill->local_room) html += F(" selected");
    html += F(">Room ");
    html += String(i + 1);
    if (strlen(prefill->rooms[i].name) > 0) {
      html += F(" (");
      html += htmlEsc(prefill->rooms[i].name);
      html += ')';
    }
    html += F("</option>");
  }
  html += F("</select>");
  html += F("<div class=\"hint\">Room where this controller is located (for screensaver sensors)</div>");

  for (uint8_t r = 0; r < MAX_ROOMS; r++) {
    buildRoomSection(html, r, &prefill->rooms[r], rc);
  }

  // updateThermo also clamps the entity count and refreshes the tile rows.
  html += F("<script>updateRooms();for(let i=0;i<");
  html += String(MAX_ROOMS);
  html += F(";i++)updateThermo(i);");
  html += F("</script>");

  appendPreferences(html, *prefill);

  html += F("<script src='/preview.js'></script>");

  // Network credentials are write-only.
  html += F("<h2 id='network'>Wi-Fi</h2>");
  html += F("<label>SSID *</label>");
  html += F("<input type=\"text\" maxlength=\"32\" name=\"ssid\" id=\"ssid_input\" value=\"");
  html += htmlEsc(prefill->wifi_ssid);
  html += F("\" required placeholder=\"Enter or scan for WiFi\">");
  html += F("<button type=\"button\" class=\"scan-btn\" id=\"scan_btn\" onclick=\"scanWifi()\">Scan WiFi</button>");
  html += F("<div id=\"wifi_list\"></div>");
  inputField(html, "Password", "pass", "", "password", false, "Leave blank to keep saved password");

  html += F("<label class='cb-row'><input type='checkbox' name='open_wifi'>Open Wi-Fi network (clear password)</label>");
  html += F("<h2>Home Assistant</h2>");
  inputField(html, "URL", "ha_url", prefill->ha_url, "text", true, "http://192.168.1.20:8123");
  inputField(html, "Long-lived access token", "ha_token", "", "password",
             !prefill->ha_token[0], "Leave blank to keep the token for the same URL");
  html += F("<p class='hint'>Use a trusted network for HTTP setup. Enter a new password for a different network.</p>");
  html += F("<button type=\"submit\">Save &amp; Reboot</button>");
  html += F("</form>");

  html += FPSTR(SETUP_CONTROLS);
  html += FPSTR(BACKUP_CONTROLS);

  // Factory reset button
  html += F("<div style=\"max-width:560px;margin:0 auto\">");
  html += F("<button type=\"button\" class=\"reset-btn\" onclick=\"factoryReset()\">Factory Reset</button>");
  html += F("</div>");

  html += FPSTR(PAGE_TAIL);
  if (!html.endsWith("</body></html>")) return request->send(503, "text/plain", "Not enough memory to load setup.");
  auto *page = request->beginResponse(200, "text/html", html);
  page->addHeader("Cache-Control", "no-store");
  page->addHeader("X-Frame-Options", "DENY");
  request->send(page);
}

static void handleSave(AsyncWebServerRequest *request) {
  if (setupBusy() || updating()) return request->send(409, "text/plain", "Operation in progress.");
  if (!request->hasParam("ssid", true) || !request->hasParam("pass", true) ||
      getParam(request, "ssid").length() == 0 || getParam(request, "ssid").length() >= sizeof(prefill->wifi_ssid) ||
      getParam(request, "pass").length() >= sizeof(prefill->wifi_pass) ||
      getParam(request, "ha_url").length() >= sizeof(prefill->ha_url) ||
      getParam(request, "ha_token").length() >= sizeof(prefill->ha_token))
    return request->send(400, "text/plain", "Check SSID, password, URL and token lengths.");
  std::unique_ptr<AppConfig> buffer(new (std::nothrow) AppConfig);
  if (!buffer) return request->send(503, "text/plain", "Insufficient memory.");
  AppConfig &cfg = *buffer;
  // AP mode: save WiFi credentials only
  if (!isBackgroundMode) {
    cfg = *prefill;
    strlcpy(cfg.wifi_ssid, getParam(request, "ssid").c_str(), sizeof(cfg.wifi_ssid));
    strlcpy(cfg.wifi_pass, getParam(request, "pass").c_str(), sizeof(cfg.wifi_pass));
    if (!cfg.wifi_pass[0] && !strcmp(cfg.wifi_ssid, prefill->wifi_ssid))
      strlcpy(cfg.wifi_pass, prefill->wifi_pass, sizeof(cfg.wifi_pass));
    if (!cfg.room_count) cfg.room_count = 1;
    if (!config_save(&cfg)) {
      request->send(500, "text/plain", "Wi-Fi settings could not be saved.");
      return;
    }

    request->send(200, "text/html",
      "<!DOCTYPE html><html><head><meta charset='UTF-8'>"
      "<meta name='viewport' content='width=device-width,initial-scale=1'>"
      "<style>body{background:#1E1E32;color:#E0E0F0;font-family:sans-serif;"
      "display:flex;justify-content:center;align-items:center;height:100vh;margin:0}"
      "h1{color:#3DAA5C}</style></head><body>"
      "<div style='text-align:center'><h1>WiFi Saved!</h1>"
      "<p>Connecting and rebooting...</p>"
      "<p style='color:#8888A8;font-size:.9em'>After reboot, open the device's IP<br>"
      "in your browser to complete setup.</p></div></body></html>");

    rebootAt = millis() + 3000;
    rebootPending = true;
    Serial.println("[provision] WiFi saved, rebooting...");
    return;
  }

  // Background mode: save full configuration
  config_defaults(&cfg);
  cfg.auto_update_checks = request->hasParam("auto_update_checks", true);
  cfg.temp_step = getParam(request, "temp_step").toFloat();
  cfg.eco_temp = getParam(request, "eco_temp").toFloat();
  cfg.comfort_temp = getParam(request, "comfort_temp").toFloat();
  if (!validPreferences(cfg)) {
    request->send(400, "text/plain", "Check the temperature step and presets (5 to 30 C).");
    return;
  }

  strlcpy(cfg.wifi_ssid, getParam(request, "ssid").c_str(), sizeof(cfg.wifi_ssid));
  strlcpy(cfg.wifi_pass, getParam(request, "pass").c_str(), sizeof(cfg.wifi_pass));
  strlcpy(cfg.ha_url,    getParam(request, "ha_url").c_str(), sizeof(cfg.ha_url));
  strlcpy(cfg.ha_token,  getParam(request, "ha_token").c_str(), sizeof(cfg.ha_token));

  if (!cfg.wifi_pass[0] && !hasParam(request, "open_wifi") &&
      strcmp(cfg.wifi_ssid, prefill->wifi_ssid))
    return request->send(400, "text/plain", "Enter the password for the new network or choose Open Wi-Fi.");
  if (!cfg.wifi_pass[0] && !hasParam(request, "open_wifi"))
    strlcpy(cfg.wifi_pass, prefill->wifi_pass, sizeof(cfg.wifi_pass));
  if (hasParam(request, "open_wifi")) cfg.wifi_pass[0] = 0;

  // Strip trailing slash from HA URL
  size_t len = strlen(cfg.ha_url);
  while (len > 0 && cfg.ha_url[len - 1] == '/') cfg.ha_url[--len] = '\0';

  // Trim whitespace from token
  String token = cfg.ha_token;
  token.trim();
  strlcpy(cfg.ha_token, token.c_str(), sizeof(cfg.ha_token));

  if (!cfg.ha_token[0] && !strcmp(cfg.ha_url, prefill->ha_url))
    strlcpy(cfg.ha_token, prefill->ha_token, sizeof(cfg.ha_token));
  if (!cfg.ha_token[0]) {
    request->send(400, "text/plain", "Enter a new access token for this Home Assistant URL.");
    return;
  }

  cfg.room_count = constrain(getParam(request, "room_cnt").toInt(), 1, MAX_ROOMS);
  cfg.local_room = constrain(getParam(request, "local_room").toInt(), 0, cfg.room_count - 1);

  char key[16];
  for (uint8_t r = 0; r < cfg.room_count; r++) {
    RoomConfig *room = &cfg.rooms[r];

    snprintf(key, sizeof(key), "r%d_name", r);
    strlcpy(room->name, getParam(request, key).c_str(), sizeof(room->name));

    snprintf(key, sizeof(key), "r%d_thermo", r);
    room->has_thermostat = hasParam(request, key);

    snprintf(key, sizeof(key), "r%d_th_id", r);
    strlcpy(room->thermostat_id, getParam(request, key).c_str(), sizeof(room->thermostat_id));

    snprintf(key, sizeof(key), "r%d_temp", r);
    strlcpy(room->temp_sensor_id, getParam(request, key).c_str(), sizeof(room->temp_sensor_id));

    snprintf(key, sizeof(key), "r%d_humid", r);
    strlcpy(room->humid_sensor_id, getParam(request, key).c_str(), sizeof(room->humid_sensor_id));

    snprintf(key, sizeof(key), "r%d_ecnt", r);
    int ecnt = getParam(request, key).toInt();
    int max_ent = room->has_thermostat ? 4 : MAX_ENTITIES;
    room->entity_count = constrain(ecnt, 0, max_ent);

    for (uint8_t e = 0; e < room->entity_count; e++) {
      EntityConfig *ent = &room->entities[e];

      snprintf(key, sizeof(key), "r%de%d_nm", r, e);
      strlcpy(ent->display_name, getParam(request, key).c_str(), sizeof(ent->display_name));

      snprintf(key, sizeof(key), "r%de%d_id", r, e);
      strlcpy(ent->entity_id, getParam(request, key).c_str(), sizeof(ent->entity_id));

      snprintf(key, sizeof(key), "r%de%d_tp", r, e);
      int tp = getParam(request, key).toInt();
      ent->type = (tp == 2) ? ENTITY_BUTTON : (tp == 1) ? ENTITY_SWITCH : ENTITY_LIGHT;

      snprintf(key, sizeof(key), "r%de%d_dm", r, e);
      ent->dimmable = hasParam(request, key) ? 1 : 0;

      snprintf(key, sizeof(key), "r%de%d_ic", r, e);
      ent->icon = constrain(getParam(request, key).toInt(), 0, ICON_COUNT - 1);
    }
  }

  if (!config_is_valid(&cfg) || !config_save(&cfg)) {
    request->send(400, "text/plain", "Check room settings and available storage.");
    return;
  }

  request->send(200, "text/html",
    "<!DOCTYPE html><html><head><meta charset='UTF-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<style>body{background:#1E1E32;color:#E0E0F0;font-family:sans-serif;"
    "display:flex;justify-content:center;align-items:center;height:100vh;margin:0}"
    "h1{color:#3DAA5C}</style></head><body>"
    "<div style='text-align:center'><h1>Configuration Saved!</h1>"
    "<p>Rebooting in 3 seconds...</p></div></body></html>");

  rebootAt = millis() + 3000;
  rebootPending = true;
  Serial.println("[settings] Config saved, rebooting soon...");
}

static void handleScan(AsyncWebServerRequest *request) {
  int result = WiFi.scanComplete();

  if (result == WIFI_SCAN_FAILED) {
    // No scan running — start one asynchronously
    WiFi.scanNetworks(true);
    request->send(200, "application/json", "{\"status\":\"scanning\"}");
    return;
  }

  if (result == WIFI_SCAN_RUNNING) {
    request->send(200, "application/json", "{\"status\":\"scanning\"}");
    return;
  }

  // Scan complete — return results
  String json;
  json.reserve(512);
  json += '[';
  for (int i = 0; i < result; i++) {
    if (i > 0) json += ',';
    json += F("{\"ssid\":\"");
    json += jsonEsc(WiFi.SSID(i));
    json += F("\",\"rssi\":");
    json += String(WiFi.RSSI(i));
    json += F(",\"open\":");
    json += (WiFi.encryptionType(i) == WIFI_AUTH_OPEN) ? "true" : "false";
    json += '}';
  }
  json += ']';
  WiFi.scanDelete();
  request->send(200, "application/json", json);
}

static void handleReset(AsyncWebServerRequest *request) {
  if (setupBusy() || updating()) return request->send(409, "text/plain", "Operation in progress.");
  request->send(200, "text/html",
    "<!DOCTYPE html><html><head><meta charset='UTF-8'>"
    "<style>body{background:#1E1E32;color:#E0E0F0;font-family:sans-serif;"
    "display:flex;justify-content:center;align-items:center;height:100vh;margin:0}"
    "h1{color:#FF4010}</style></head><body>"
    "<div style='text-align:center'><h1>Factory Reset</h1>"
    "<p>Rebooting into setup mode...</p></div></body></html>");

  config_clear();
  rebootAt = millis() + 2000;
  rebootPending = true;
  Serial.println("[settings] Factory reset requested, rebooting...");
}

static void handleRedirect(AsyncWebServerRequest *request) {
  request->redirect("http://192.168.4.1/");
}

// ── LVGL setup screen ────────────────────────────────────────────

static void createSetupScreen() {
  setupScreen = lv_obj_create(NULL);
  lv_obj_clear_flag(setupScreen, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_color(setupScreen, lv_color_hex(0x1E1E32), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(setupScreen, 255, LV_PART_MAIN);

  lv_obj_t *card = lv_obj_create(setupScreen);
  lv_obj_set_size(card, 400, 280);
  lv_obj_align(card, LV_ALIGN_CENTER, 0, 0);
  lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_radius(card, 14, LV_PART_MAIN);
  lv_obj_set_style_bg_color(card, lv_color_hex(0x252540), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(card, 255, LV_PART_MAIN);
  lv_obj_set_style_border_color(card, lv_color_hex(0x3C3C5A), LV_PART_MAIN);
  lv_obj_set_style_border_width(card, 1, LV_PART_MAIN);
  lv_obj_set_style_pad_all(card, 0, LV_PART_MAIN);
  lv_obj_set_style_shadow_width(card, 0, LV_PART_MAIN);

  lv_obj_t *title = lv_label_create(card);
  lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 16);
  lv_label_set_text(title, "Setup Mode");
  lv_obj_set_style_text_font(title, &lv_font_montserrat_48, LV_PART_MAIN);
  lv_obj_set_style_text_color(title, lv_color_hex(0xFF8C20), LV_PART_MAIN);

  lv_obj_t *wifiLbl = lv_label_create(card);
  lv_obj_align(wifiLbl, LV_ALIGN_TOP_MID, 0, 82);
  lv_label_set_text(wifiLbl, "Connect to WiFi:");
  lv_obj_set_style_text_font(wifiLbl, &lv_font_montserrat_20, LV_PART_MAIN);
  lv_obj_set_style_text_color(wifiLbl, lv_color_hex(0xB0B0D8), LV_PART_MAIN);

  lv_obj_t *apName = lv_label_create(card);
  lv_obj_align(apName, LV_ALIGN_TOP_MID, 0, 108);
  lv_label_set_text(apName, "Thermostat-Setup");
  lv_obj_set_style_text_font(apName, &lv_font_montserrat_20, LV_PART_MAIN);
  lv_obj_set_style_text_color(apName, lv_color_hex(0xFFFFFF), LV_PART_MAIN);

  lv_obj_t *passLbl = lv_label_create(card);
  lv_obj_align(passLbl, LV_ALIGN_TOP_MID, 0, 138);
  lv_label_set_text_fmt(passLbl, "Password: %s", setupCode);
  lv_obj_set_style_text_font(passLbl, &lv_font_montserrat_20, LV_PART_MAIN);
  lv_obj_set_style_text_color(passLbl, lv_color_hex(0xB0B0D8), LV_PART_MAIN);

  lv_obj_t *urlLbl = lv_label_create(card);
  lv_obj_align(urlLbl, LV_ALIGN_TOP_MID, 0, 174);
  lv_label_set_text(urlLbl, "Then open in browser:");
  lv_obj_set_style_text_font(urlLbl, &lv_font_montserrat_20, LV_PART_MAIN);
  lv_obj_set_style_text_color(urlLbl, lv_color_hex(0xB0B0D8), LV_PART_MAIN);

  lv_obj_t *urlVal = lv_label_create(card);
  lv_obj_align(urlVal, LV_ALIGN_TOP_MID, 0, 200);
  lv_label_set_text(urlVal, "http://192.168.4.1");
  lv_obj_set_style_text_font(urlVal, &lv_font_montserrat_20, LV_PART_MAIN);
  lv_obj_set_style_text_color(urlVal, lv_color_hex(0xFF8C20), LV_PART_MAIN);

  lv_obj_t *hint = lv_label_create(card);
  lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -10);
  lv_label_set_text(hint, "Hold BOOT 3s at startup to factory reset");
  lv_obj_set_style_text_color(hint, lv_color_hex(0x585878), LV_PART_MAIN);

  lv_disp_load_scr(setupScreen);
}

// ── Public API — Provisioning (AP mode) ──────────────────────────

void provision_start(const AppConfig *cfg) {
  prefill = cfg;
  isBackgroundMode = false;
  rebootPending = false;

  WiFi.mode(WIFI_AP);
  snprintf(setupCode, sizeof(setupCode), "%08lx%04lx", (unsigned long)esp_random(),
           (unsigned long)(esp_random() & 0xffff));
  WiFi.softAP("Thermostat-Setup", setupCode);
  delay(100);
  Serial.printf("[provision] AP started — SSID: Thermostat-Setup  IP: %s\n",
                WiFi.softAPIP().toString().c_str());

  dnsServer.start(53, "*", WiFi.softAPIP());

  webServer.on("/", HTTP_GET, handleRoot);
  webServer.on("/save", HTTP_POST, handleSave);
  webServer.on("/scan", HTTP_GET, handleScan);


  webServer.on("/generate_204", HTTP_GET, handleRedirect);
  webServer.on("/hotspot-detect.html", HTTP_GET, handleRedirect);
  webServer.on("/connecttest.txt", HTTP_GET, handleRedirect);
  webServer.onNotFound(handleRedirect);
  webServer.begin();
  Serial.println("[provision] Async web server started on port 80");

  createSetupScreen();
}

void provision_loop() {
  dnsServer.processNextRequest();

  if (rebootPending && (int32_t)(millis() - rebootAt) >= 0) {
    Serial.println("[provision] Rebooting...");
    provision_stop();
    ESP.restart();
  }
}

void provision_stop() {
  webServer.end();
  dnsServer.stop();
  WiFi.softAPdisconnect(true);
  if (setupScreen) {
    lv_obj_del(setupScreen);
    setupScreen = nullptr;
  }
}

// ── Public API — Background settings server (STA mode) ──────────

void settings_server_start(AppConfig *cfg) {
  prefill = cfg;
  isBackgroundMode = true;
  snprintf(setupCode, sizeof(setupCode), "%08lu", (unsigned long)(esp_random() % 100000000));
  webServer.addMiddleware([](AsyncWebServerRequest *request, ArMiddlewareNext next) {
    if (!request->authenticate("herald", setupCode, "Herald")) {
      request->requestAuthentication("Herald", true);
      return;
    }
    if (request->method() == HTTP_POST &&
        request->header("Origin") != "http://" + request->host() &&
        request->header("X-Herald") != "setup") {
      request->send(403, "text/plain", "Open the settings page on the display's IP.");
      return;
    }
    next();
  });
  webServer.on("/preview.js", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send(200, "application/javascript", (const uint8_t *)SETUP_PREVIEW, sizeof(SETUP_PREVIEW)-1);
  });
  webServer.on("/ota/status", HTTP_GET, firmwareStatus);
  webServer.on("/ota/check", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (!request->hasParam("version", true) || setupBusy() || !otaCheckVersion(getParam(request, "version").c_str()))
      return request->send(409, "text/plain", "Busy or invalid version. Use v1.2.3 or leave blank.");
    firmwareStatus(request);
  });
  webServer.on("/ota/install", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (!request->hasParam("version", true) || setupBusy() || !otaInstallVersion(getParam(request, "version").c_str()))
      return request->send(409, "text/plain", "Check the selected version again.");
    firmwareStatus(request);
  });
  webServer.on("/backup", HTTP_POST, queueTransfer, nullptr, transferBody);
  webServer.on("/restore", HTTP_POST, queueTransfer, nullptr, transferBody);
  webServer.on("/transfer", HTTP_GET, transferResult);
  rebootPending = false;

  webServer.on("/", HTTP_GET, handleRoot);
  webServer.on("/save", HTTP_POST, handleSave);
  webServer.on("/scan", HTTP_GET, handleScan);
  webServer.on("/reset", HTTP_POST, handleReset);

  webServer.begin();
  Serial.printf("[settings] Async web server started — http://%s/\n",
                WiFi.localIP().toString().c_str());
}

void settings_server_loop() {
  processTransfer();
  if (rebootPending && (int32_t)(millis() - rebootAt) >= 0) {
    Serial.println("[settings] Rebooting...");
    webServer.end();
    ESP.restart();
  }
}
