/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Jon Plummer
 *
 * The flow is drawn in docs/sim/storyboard.html. tools/setup-test/ is where the
 * risky parts were tried on hardware first.
 *
 * The device has one radio. When it joins the home network its own network
 * moves to that router's channel, and the phone can drop off for a moment. So
 * the page never waits on one long request: it asks for the state once a second
 * and shrugs off the requests that fail.
 */
#include "wifi_setup.h"
#include "config.h"
#include "settings.h"
#include "ui.h"
#include "hal.h"
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>

static const int      MAX_NETS        = 16;
static const int      JOIN_TRIES      = 4;
static const uint32_t JOIN_TIMEOUT_MS = 12000;
// One failure proves nothing: on 2026-09-24 a correct password drew reason 202
// and then 2 before it worked. A wrong one fails the handshake (15 or 204)
// every time, so two of those are enough to say so.
static const int      BAD_PASSWORD_AT = 2;
static const uint32_t PHONE_GONE_MS   = 5000;    // longer than a channel move
static const uint32_t VERDICT_WAIT_MS = 20000;   // for the page to collect good news

enum State { IDLE, JOINING, JOINED, FAILED };

static WebServer s_web(80);
static DNSServer s_dns;
static char      s_apName[24], s_apPass[9];
static bool      s_reconnect = false;

static String    s_nets[MAX_NETS];
static int       s_netCount = 0;

static State     s_state = IDLE;
static String    s_ssid, s_pass, s_problem;
static int       s_tries = 0, s_badPassword = 0;
static uint32_t  s_tryStartMs = 0, s_joinedMs = 0;
static bool      s_problemIsName = false;   // else it's about the password
static bool      s_verdictSeen = false, s_pageOpen = false;

// Written by the WiFi task.
static volatile bool s_tryFailed = false, s_gotIp = false;
static volatile int  s_reason = 0;

// ── The page ──────────────────────────────────────────────
// The password is a plain text field on purpose. In a password field, iOS
// offers to make up a new password, and ignores autocomplete="off".
static const char PAGE_TOP[] PROGMEM = R"html(<!DOCTYPE html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Usage-Chan setup</title><style>
*{box-sizing:border-box;font-family:system-ui,-apple-system,sans-serif}[hidden]{display:none!important}
body{margin:0;padding:20px;background:#191919;color:#e0e0e0;line-height:1.45}main{max-width:420px;margin:0 auto}
h1{font-size:1.35em;margin:0 0 14px;color:#e8733a;outline:0}label{display:block;margin:14px 0 4px;color:#aaa;font-size:.9em}
select,input,button{width:100%;font-size:1em;padding:11px;border-radius:8px;border:1px solid #555;background:#252525;color:#e0e0e0}
button{margin-top:18px;background:#e8733a;color:#191919;font-weight:700;border:0}button:disabled{opacity:.5}
.err{color:#f88;margin:6px 0 0}.err:empty{display:none}[aria-invalid]{border-color:#f88;outline:1px solid #f88}.addr{font-size:1.2em;font-weight:700;margin:10px 0}.hint{color:#aaa;font-size:.9em}
</style></head><body><main><h1 id="h" tabindex="-1">Connect to your WiFi</h1>
<form id="f"><label for="n">Network</label><select id="n" name="n" aria-describedby="en">)html";

static const char PAGE_MID[] PROGMEM = R"html(<option value="">Other network</option></select>
<div id="o" hidden><label for="s">Network name</label><input id="s" name="s" aria-describedby="en" maxlength="32" autocomplete="off" autocapitalize="none" autocorrect="off" value=")html";

static const char PAGE_END[] PROGMEM = R"html("></div>
<p class="err" id="en" role="alert"></p>
<label for="p">Password</label><input id="p" name="p" aria-describedby="ep" type="text" maxlength="63" autocomplete="off" autocapitalize="none" autocorrect="off" spellcheck="false">
<p class="err" id="ep" role="alert"></p>
<p class="hint">Leave the password empty for an open network. Only 2.4 GHz networks work.</p>
<button id="b">Connect</button></form>
<div id="w" role="status" hidden><p id="wt"></p></div>
<div id="d" hidden><div id="next"><p>Next, use the computer or phone that has your Claude token.</p>
<p><b>On a computer</b>, open this address. Type the http:// too.</p>
<p class="addr">http://usage-chan.local</p><p class="hint">Or http://<span id="ip"></span>. Both are on the device's screen.</p>
<p><b>On a phone</b>, close this page, then scan the code on the device's screen.</p>
<p class="hint">Your phone goes back to your own WiFi by itself.</p></div>
<p id="bye">You can close this page. Your phone goes back to your own WiFi by itself.</p></div>
</main><script>
const $=i=>document.getElementById(i);let name='',misses=0;
function other(){$('o').hidden=$('n').value!=='';}
$('n').onchange=other;other();
// Puts the message under the field it's about: 'n' for the network, 'p' for the password.
function bad(f,msg){
  for(const i of ['n','s','p'])$(i).removeAttribute('aria-invalid');
  $('en').textContent=$('ep').textContent='';
  if(!msg)return;
  if(f==='n'&&!$('n').value)f='s';
  $(f).setAttribute('aria-invalid','true');$(f==='p'?'ep':'en').textContent=msg;$(f).focus();
}
function show(part,title){for(const i of ['f','w','d'])$(i).hidden=i!==part;$('h').textContent=title;}
async function ask(url,opt){
  const c=new AbortController(),t=setTimeout(()=>c.abort(),2500);
  try{const r=await fetch(url,{...opt,signal:c.signal,cache:'no-store'});return await r.json();}
  finally{clearTimeout(t);}
}
function joining(){show('w','Connecting to '+name);$('wt').textContent='This can take a few seconds. Keep this page open.';}
async function poll(){
  try{
    const s=await ask('/status');misses=0;name=s.ssid||name;
    if(s.state==='joined'){
      show('d','Connected to '+name);$('ip').textContent=s.ip;$('next').hidden=s.reconnect;$('bye').hidden=!s.reconnect;$('h').focus();
      for(let i=0;i<3;i++){try{await ask('/seen');break;}catch(e){}}
      return;
    }
    if(s.state!=='joining'){
      show('f','Connect to your WiFi');$('b').disabled=false;bad(s.field,s.problem);
      if(s.problem){ask('/seen').catch(()=>{});}
      return;
    }
    joining();
  }catch(e){
    misses++;
    $('wt').textContent=misses<15?'Waiting for the device to come back. Keep this page open.'
      :'The page lost touch with the device. Look at its screen for what to do next.';
  }
  setTimeout(poll,1000);
}
$('f').onsubmit=async e=>{
  e.preventDefault();bad();
  const q=$('n').value||$('s').value;
  if(!q){bad('n','Enter the name of your network.');return;}
  const n=$('p').value.length;
  if(n>0&&n<8){bad('p','WiFi passwords have at least 8 characters.');return;}
  $('b').disabled=true;name=q;misses=0;joining();
  try{await ask('/join',{method:'POST',body:new URLSearchParams({ssid:q,pass:$('p').value})});}catch(x){}
  setTimeout(poll,500);
};
ask('/status').then(s=>{if(s.state!=='idle')poll();}).catch(()=>{});
</script></body></html>)html";

static String escapeHtml(const String& in) {
    String out;
    for (size_t i = 0; i < in.length(); i++) {
        const char c = in[i];
        if      (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else if (c == '"') out += "&quot;";
        else               out += c;
    }
    return out;
}

static String escapeJson(const String& in) {
    String out;
    for (size_t i = 0; i < in.length(); i++) {
        const char c = in[i];
        if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else if ((uint8_t)c < 0x20) out += ' ';
        else out += c;
    }
    return out;
}

static void handleRoot() {
    // iOS checks for a portal by asking for one of its own pages, and follows
    // the redirect here. Nobody is looking at that copy, so it doesn't count
    // as the page being open.
    if (s_web.header("User-Agent").indexOf("CaptiveNetworkSupport") >= 0) {
        s_web.send(200, "text/html", "<html><body>Usage-Chan setup</body></html>");
        return;
    }
    s_pageOpen = true;
    String html = FPSTR(PAGE_TOP);
    bool listed = s_ssid.isEmpty();
    for (int i = 0; i < s_netCount; i++) {
        const String n = escapeHtml(s_nets[i]);
        const bool chosen = s_nets[i] == s_ssid;
        listed = listed || chosen;
        html += "<option value=\"" + n + "\"" + (chosen ? " selected" : "") + ">" + n + "</option>";
    }
    String rest = FPSTR(PAGE_MID);
    if (!listed) {
        rest.replace("<option value=\"\">", "<option value=\"\" selected>");
        rest += escapeHtml(s_ssid);
    }
    html += rest;
    html += FPSTR(PAGE_END);
    s_web.sendHeader("Cache-Control", "no-store");
    s_web.send(200, "text/html", html);
}

// ── Joining ───────────────────────────────────────────────
static void startTry() {
    s_tries++;
    s_tryStartMs = millis();
    s_tryFailed = false;
    s_gotIp = false;
    s_reason = 0;
    WiFi.disconnect(false);
    WiFi.begin(s_ssid.c_str(), s_pass.isEmpty() ? nullptr : s_pass.c_str());
}

static void handleJoin() {
    const String ssid = s_web.arg("ssid"), pass = s_web.arg("pass");
    const bool badPass = !pass.isEmpty() && (pass.length() < 8 || pass.length() > 63);
    if (ssid.isEmpty() || ssid.length() > 32 || badPass || s_state == JOINING || s_state == JOINED) {
        s_web.send(400, "application/json", "{}");
        return;
    }
    s_ssid = ssid;
    s_pass = pass;
    s_problem = "";
    s_tries = s_badPassword = 0;
    s_verdictSeen = false;
    s_state = JOINING;
    s_web.send(200, "application/json", "{}");
    delay(100);          // let the answer leave before the radio moves
    startTry();
}

static void handleStatus() {
    static const char* const names[] = { "idle", "joining", "joined", "failed" };
    s_web.send(200, "application/json",
        String("{\"state\":\"") + names[s_state] + "\",\"ssid\":\"" + escapeJson(s_ssid) +
        "\",\"problem\":\"" + escapeJson(s_problem) + "\",\"field\":\"" + (s_problemIsName ? "n" : "p") + "\",\"ip\":\"" + WiFi.localIP().toString() +
        "\",\"reconnect\":" + (s_reconnect ? "true" : "false") + "}");
}

static void giveUp() {
    // Say only what the radio can tell apart.
    s_problemIsName = false;
    if (s_badPassword >= BAD_PASSWORD_AT)
        s_problem = s_ssid + " didn't accept that password.";
    else if (s_reason == WIFI_REASON_NO_AP_FOUND) {
        // The scan can't hear 5 GHz, so a listed network that can't be found
        // has gone away. Only a typed one can be misspelled or 5 GHz.
        bool listed = false;
        for (int i = 0; i < s_netCount && !listed; i++) listed = s_nets[i] == s_ssid;
        s_problemIsName = true;
        s_problem = "The device can't find " + s_ssid + (listed
            ? ". Move it closer to your router and try again."
            : ". Check the spelling, and that it's a 2.4 GHz network.");
    } else
        s_problem = "The device couldn't join " + s_ssid + ". Check the password and try again.";
    s_state = FAILED;
    WiFi.disconnect(false);
    Serial.printf("[SETUP] join failed after %d tries, reason %d\n", s_tries, (int)s_reason);
}

static void joinTick() {
    if (s_gotIp && WiFi.status() == WL_CONNECTED) {
        s_state = JOINED;
        s_joinedMs = millis();
        settingsPutStr("ssid", s_ssid.c_str());
        settingsPutStr("wifipass", s_pass.c_str());
        Serial.printf("[SETUP] joined on try %d\n", s_tries);
        return;
    }
    if (!s_tryFailed && millis() - s_tryStartMs <= JOIN_TIMEOUT_MS) return;
    if (s_tryFailed && (s_reason == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT ||
                        s_reason == WIFI_REASON_HANDSHAKE_TIMEOUT)) s_badPassword++;
    if (s_badPassword >= BAD_PASSWORD_AT || s_tries >= JOIN_TRIES) giveUp();
    else startTry();
}

static void onWifiEvent(WiFiEvent_t e, WiFiEventInfo_t info) {
    if (e == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
        s_gotIp = true;
    } else if (e == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
        const int reason = info.wifi_sta_disconnected.reason;
        if (reason == WIFI_REASON_ASSOC_LEAVE) return;   // our own disconnect
        s_reason = reason;
        s_tryFailed = true;
    }
}

// ── Setting up and tearing down ───────────────────────────
static void makeApCreds() {
    uint8_t mac[6], rnd[8];
    esp_efuse_mac_get_default(mac);
    snprintf(s_apName, sizeof(s_apName), "UsageChan-%02X%02X", mac[4], mac[5]);
    static const char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    esp_fill_random(rnd, sizeof(rnd));
    for (int i = 0; i < 8; i++) s_apPass[i] = alphabet[rnd[i] % (sizeof(alphabet) - 1)];
    s_apPass[8] = '\0';
}

// Fills the list, strongest first, and returns the channel to open on. The
// chosen or strongest network is the likeliest one to be joined, and starting
// on its channel means the phone may not have to move at all.
static int scanNetworks() {
    int channel = 0;
    s_netCount = 0;
    const int found = WiFi.scanNetworks();
    for (int i = 0; i < found; i++) {
        const String name = WiFi.SSID(i);
        if (name.isEmpty()) continue;
        if (channel == 0) channel = WiFi.channel(i);
        bool known = false;
        for (int j = 0; j < s_netCount && !known; j++) known = s_nets[j] == name;
        if (known) continue;
        if (name == s_ssid) channel = WiFi.channel(i);
        if (s_netCount < MAX_NETS) s_nets[s_netCount++] = name;
    }
    WiFi.scanDelete();
    return channel >= 1 && channel <= 11 ? channel : 1;
}

void wifiSetupEnd() {
    if (WiFi.getMode() & WIFI_MODE_AP) WiFi.softAPdisconnect(true);
}

enum View { V_NONE, V_JOIN, V_OPEN_PAGE, V_PICK, V_JOINING, V_FAILED, V_JOINED };

void runWifiSetup(bool reconnect) {
    s_reconnect = reconnect;
    Settings saved;
    settingsLoad(saved);
    s_ssid = saved.ssid;       // offered as the choice, never the password
    s_state = IDLE;
    s_problem = "";
    s_pageOpen = false;
    makeApCreds();

    uiBootProgress(50, "Looking for WiFi...");
    WiFi.persistent(false);
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(false);
    WiFi.mode(WIFI_AP_STA);
    const int channel = scanNetworks();
    const wifi_event_id_t events = WiFi.onEvent(onWifiEvent);

    IPAddress ip;
    ip.fromString(SETUP_AP_IP);
    WiFi.softAPConfig(ip, ip, IPAddress(255, 255, 255, 0));
    WiFi.softAP(s_apName, s_apPass, channel);
    delay(100);
    s_dns.start(53, "*", WiFi.softAPIP());

    static const char* const keep[] = { "User-Agent" };
    s_web.collectHeaders(const_cast<const char**>(keep), 1);
    s_web.on("/", HTTP_GET, handleRoot);
    s_web.on("/join", HTTP_POST, handleJoin);
    s_web.on("/status", HTTP_GET, handleStatus);
    s_web.on("/seen", HTTP_GET, []() { s_verdictSeen = true; s_web.send(200, "application/json", "{}"); });
    s_web.onNotFound([]() {
        s_web.sendHeader("Location", "http://" SETUP_AP_IP "/", true);
        s_web.send(302, "text/plain", "");
    });
    s_web.begin();

    View     shown = V_NONE;
    bool     phoneHere = false;
    uint32_t phoneMs = 0, dotsMs = 0;
    int      dots = 0;
    while (true) {
        halAnswerUsb();
        s_dns.processNextRequest();
        s_web.handleClient();
        if (s_state == JOINING) joinTick();

        const uint32_t now = millis();
        if (s_state == JOINED && (s_verdictSeen || now - s_joinedMs > VERDICT_WAIT_MS)) break;

        if (WiFi.softAPgetStationNum() > 0) { phoneHere = true; phoneMs = now; }
        else if (phoneHere && s_state != JOINING && now - phoneMs > PHONE_GONE_MS) {
            // Leaving the page can send a phone back to its own WiFi. Start over
            // from the first code. An answer nobody has read is kept for the
            // next time the page opens.
            phoneHere = false;
            s_pageOpen = false;
            if (s_state == FAILED && s_verdictSeen) { s_state = IDLE; s_problem = ""; }
        }

        const View want = s_state == JOINING ? V_JOINING
                        : s_state == JOINED  ? V_JOINED
                        : !phoneHere         ? V_JOIN
                        : !s_pageOpen        ? V_OPEN_PAGE
                        : s_state == FAILED  ? V_FAILED : V_PICK;
        if (want != shown || (want == V_JOINING && now - dotsMs >= 500)) {
            shown = want;
            dotsMs = now;
            switch (want) {
                case V_JOIN:      uiSetupJoin(s_apName, s_apPass, reconnect); break;
                case V_OPEN_PAGE: uiSetupOpenPage(); break;
                case V_PICK:      uiSetupPickWifi(reconnect); break;
                case V_JOINING:   uiConnecting(s_ssid.c_str(), dots++); break;
                case V_FAILED:    uiSetupWifiFailed(s_ssid.c_str(), reconnect); break;
                case V_JOINED:    uiSetupWifiJoined(s_ssid.c_str(), reconnect); break;
                default: break;
            }
        }
        delay(2);
    }

    // Let the last answer leave before the server goes away.
    for (int i = 0; i < 100; i++) { s_web.handleClient(); delay(5); }
    s_web.stop();
    s_dns.stop();
    WiFi.removeEvent(events);
    WiFi.setAutoReconnect(true);
    s_pass = "";
}
