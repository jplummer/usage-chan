/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Jon Plummer
 *
 * Hardware test for the two-step setup in docs/sim/storyboard.html. It is a
 * separate firmware (`make setup-test`), and answers two questions:
 *
 *   1. Does the WiFi QR code scan with less white around it than the spec asks?
 *   2. When the device joins the home network its access point moves to that
 *      network's channel. Does the captive portal page survive the drop?
 *
 * It never opens the NVS namespace the real firmware uses, so the token and
 * settings are untouched. Nothing typed into the page is stored or logged.
 * Results show on the screen and in the serial log. `make flash` goes back.
 */
#include <M5Unified.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>

static const int      MAX_NETS       = 12;
static const int      JOIN_TRIES     = 4;
// A wrong password fails the handshake (reasons 15 and 204) every time. The
// false alarm seen 2026-09-24 was 202 then 2, so those only cause a retry.
static const int      BAD_PASSWORD_AT = 2;
static const uint32_t JOIN_TIMEOUT_MS = 12000;

enum State { WAITING, JOINING, JOINED, FAILED };

static WebServer web(80);
static DNSServer dns;
static char      apName[24], apPass[9];
static int       apChannel = 1;

static String nets[MAX_NETS];
static int    netChannel[MAX_NETS];
static int    netCount = 0;

static State    state = WAITING;
static String   joinSsid, joinPass;
static int      joinChannel = 0, tries = 0;
static uint32_t tryStartMs = 0;

// Counted from the moment Connect is tapped, because that is when the access
// point may move.
static int      pageLoads = 0, reloads = 0;
static uint32_t lastPollMs = 0, longestGapMs = 0;
static volatile int phoneJoins = 0, phoneDrops = 0, lastReason = 0;
static volatile bool joinFailed = false;
static volatile uint32_t phoneJoinMs = 0;
static uint32_t pageAfterMs = 0, joinStartMs = 0, verdictMs = 0;
static int      badPassword = 0;
static bool     portalChecked = false;   // the phone asked whether this is a portal
static uint32_t portalCheckMs = 0;
static bool     portalSheet = false;     // the page opened in the portal, not a browser
static int      dropsBefore = 0;
static bool     verdictSeen = false;

static const char PAGE_TOP[] PROGMEM = R"html(<!DOCTYPE html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Setup test</title><style>
*{box-sizing:border-box}body{font:16px/1.45 system-ui,sans-serif;margin:0;padding:18px;background:#191919;color:#eee}
h1{font-size:1.3em;margin:0 0 12px}label{display:block;margin:12px 0 4px;color:#bbb}
select,input,button{width:100%;font:inherit;padding:10px;border-radius:8px;border:1px solid #555;background:#252525;color:#eee}
button{margin-top:16px;background:#e8733a;color:#191919;font-weight:700;border:0}button:disabled{opacity:.5}
#out{margin-top:16px;white-space:pre-line}</style></head><body><h1>Setup test</h1>
<form id="f"><label for="n">Your WiFi</label><select id="n" name="n">)html";

static const char PAGE_END[] PROGMEM = R"html(</select>
<label for="p">Password</label><input id="p" name="p" type="password" autocomplete="off">
<button id="b">Connect</button></form><div id="out" role="status"></div><script>
const out=document.getElementById('out'),b=document.getElementById('b');
let misses=0,total=0;
async function ask(url,opt){
  const c=new AbortController(),t=setTimeout(()=>c.abort(),2500);
  try{const r=await fetch(url,{...opt,signal:c.signal,cache:'no-store'});return await r.text();}
  finally{clearTimeout(t);}
}
async function poll(){
  try{
    const s=await ask('/status');misses=0;
    if(s=='joined'){out.textContent='Connected. This page survived.\nMissed checks: '+total+'\nNow look at the device.';ask('/seen').catch(()=>{});return;}
    if(s=='failed'){out.textContent='That WiFi refused the password. This page survived.\nMissed checks: '+total+'\nYou can try again.';ask('/seen').catch(()=>{});b.disabled=false;return;}
    out.textContent='Connecting. Keep this page open.';
  }catch(e){misses++;total++;out.textContent='Lost the device for a moment. Waiting for it to come back ('+misses+').';}
  setTimeout(poll,1000);
}
document.getElementById('f').onsubmit=async e=>{
  e.preventDefault();b.disabled=true;misses=total=0;out.textContent='Connecting. Keep this page open.';
  try{await ask('/join',{method:'POST',body:new URLSearchParams(new FormData(e.target))});}catch(x){}
  setTimeout(poll,500);
};
</script></body></html>)html";

static String escapeHtml(const String& in) {
    String out;
    for (size_t i = 0; i < in.length(); i++) {
        const char c = in[i];
        if      (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else               out += c;
    }
    return out;
}

// ── Screens ───────────────────────────────────────────────
static void line(const String& s, int x, int y, uint32_t color) {
    M5.Display.setFont(&fonts::Font2);
    M5.Display.setTextDatum(top_left);
    M5.Display.setTextColor(M5.Display.color888(color >> 16, (color >> 8) & 255, color & 255));
    M5.Display.drawString(s, x, y);
}

// Same geometry as join() in docs/sim/storyboard-screens.js.
static void drawJoin() {
    auto& d = M5.Display;
    d.fillScreen(TFT_BLACK);
    d.fillRect(0, 0, 206, 240, TFT_WHITE);
    char wifi[64];
    snprintf(wifi, sizeof(wifi), "WIFI:T:WPA;S:%s;P:%s;;", apName, apPass);
    d.qrcode(wifi, 16, 33, 174, 3, false);
    line("SETUP TEST", 212, 10, 0xD97757);
    line("Scan with your", 212, 36, 0xE8E3DD);
    line("phone's Camera", 212, 52, 0xE8E3DD);
    line("app. Tap Join", 212, 68, 0xE8E3DD);
    line("once.", 212, 84, 0xE8E3DD);
    line("Keep the camera", 212, 108, 0xE8E3DD);
    line("here for a", 212, 124, 0xE8E3DD);
    line("second code.", 212, 140, 0xE8E3DD);
    line("or join", 212, 158, 0x8A817A);
    line(apName,     212, 174, 0xE8E3DD);
    line("password", 212, 196, 0x8A817A);
    line(apPass,     212, 212, 0xE8E3DD);
}

// As soon as the phone joins. The captive portal can't be relied on: on an
// iPhone with Camera open it stayed away in one run and opened by itself in the
// next. The camera is still aimed here, so give it the page; either can win. The white panel changes sides so the
// second code doesn't look like the first.
static void drawOpenPage() {
    auto& d = M5.Display;
    d.fillScreen(TFT_BLACK);
    d.fillRect(114, 0, 206, 240, TFT_WHITE);
    d.qrcode("http://192.168.4.1", 129, 32, 175, 2, false);
    line("CONNECTED", 8, 10, 0xD97757);
    line("Now scan this", 8, 44, 0xE8E3DD);
    line("to open the", 8, 62, 0xE8E3DD);
    line("setup page.", 8, 80, 0xE8E3DD);
    line("or open", 8, 134, 0x8A817A);
    line("192.168.4.1", 8, 152, 0xE8E3DD);
}

static void drawResults() {
    auto& d = M5.Display;
    d.fillScreen(TFT_BLACK);
    const bool done = state == JOINED || state == FAILED;
    line("SETUP TEST", 12, 8, 0xD97757);
    line(state == WAITING ? "Phone connected. Use the page." :
         state == JOINING ? "Joining, try " + String(tries) + " of " + String(JOIN_TRIES) :
         state == JOINED  ? "Joined your WiFi" : "WiFi refused, reason " + String((int)lastReason),
         12, 32, 0xE8E3DD);
    if (state != WAITING) {
        line("Channel: " + String(apChannel) + " to " + String(joinChannel) +
             (apChannel == joinChannel ? " (no move, weak test)" : ""), 12, 62, 0x8A817A);
        line("Phone dropped: " + String(phoneDrops - dropsBefore) + " times", 12, 84, 0xE8E3DD);
        line("Page reloaded: " + String(reloads) + " times", 12, 106, 0xE8E3DD);
        line("Longest silence: " + String(longestGapMs / 1000.0f, 1) + "s", 12, 128, 0xE8E3DD);
    }
    line(String("Opened in ") + (portalSheet ? "captive portal" : "browser") + ", phone checked: " +
         (portalChecked ? String(portalCheckMs / 1000.0f, 1) + "s" : String("never")), 12, 146, 0x8A817A);
    line("Page opened after " + String(pageAfterMs / 1000.0f, 1) + "s" +
         (done ? ", answer took " + String(verdictMs / 1000.0f, 1) + "s" : ""), 12, 188, 0x8A817A);
    if (done) {
        const bool survived = verdictSeen && reloads == 0;
        line(survived ? "PAGE SURVIVED" : verdictSeen ? "PAGE CAME BACK AFTER A RELOAD" : "Waiting for the page...",
             12, 164, survived ? 0x5FA672 : 0xD9A441);
        line("Press reset to run it again", 12, 212, 0x8A817A);
    }
}

// ── Joining ───────────────────────────────────────────────
static void startTry() {
    tries++;
    tryStartMs = millis();
    joinFailed = false;
    Serial.printf("[TEST] try %d, channel %d to %d\n", tries, apChannel, joinChannel);
    WiFi.disconnect(false);
    WiFi.begin(joinSsid.c_str(), joinPass.c_str());
}

static void finish(State s) {
    state = s;
    verdictMs = millis() - joinStartMs;
    if (s == FAILED) WiFi.disconnect(false);
    Serial.printf("[TEST] %s drops=%d reloads=%d gap=%lums reason=%d\n",
                  s == JOINED ? "joined" : "failed", phoneDrops - dropsBefore, reloads,
                  (unsigned long)longestGapMs, (int)lastReason);
}

// ── Pages ─────────────────────────────────────────────────
static void notePortalCheck() {
    if (!portalChecked) { portalChecked = true; portalCheckMs = millis() - phoneJoinMs; }
    Serial.printf("[TEST] request %s%s agent=%s\n", web.hostHeader().c_str(), web.uri().c_str(),
                  web.header("User-Agent").c_str());
}

static void handleRoot() {
    const String agent = web.header("User-Agent");
    // iOS's own check follows the redirect here. It isn't a page anyone sees.
    if (agent.indexOf("CaptiveNetworkSupport") >= 0) {
        notePortalCheck();
        web.send(200, "text/html", "<html><body>Setup</body></html>");
        return;
    }
    if (pageLoads++ == 0) {
        pageAfterMs = millis() - phoneJoinMs;
        portalSheet = agent.indexOf("Safari/") < 0;
    }
    if (state != WAITING) reloads++;
    String html = FPSTR(PAGE_TOP);
    for (int i = 0; i < netCount; i++)
        html += "<option value=\"" + String(i) + "\">" + escapeHtml(nets[i]) + "</option>";
    html += FPSTR(PAGE_END);
    web.send(200, "text/html", html);
}

static void handleJoin() {
    const int i = web.arg("n").toInt();
    if (i < 0 || i >= netCount || state == JOINING) { web.send(400, "text/plain", "bad"); return; }
    joinSsid = nets[i]; joinPass = web.arg("p"); joinChannel = netChannel[i];
    badPassword = 0; joinStartMs = millis();
    tries = 0; reloads = 0; longestGapMs = 0; verdictSeen = false;
    lastReason = 0; dropsBefore = phoneDrops; lastPollMs = millis();
    state = JOINING;
    web.send(200, "text/plain", "ok");
    delay(100);          // let the answer leave before the radio moves
    startTry();
}

static void handleStatus() {
    const uint32_t now = millis();
    if (state != WAITING && !verdictSeen && now - lastPollMs > longestGapMs) longestGapMs = now - lastPollMs;
    lastPollMs = now;
    web.send(200, "text/plain", state == JOINED ? "joined" : state == FAILED ? "failed" : "joining");
}

void setup() {
    Serial.begin(115200);
    auto cfg = M5.config();
    cfg.output_power = false;
    M5.begin(cfg);
    M5.Display.setBrightness(110);
    M5.Display.fillScreen(TFT_BLACK);
    line("Looking for WiFi networks...", 12, 110, 0xE8E3DD);

    WiFi.persistent(false);
    WiFi.setAutoReconnect(false);
    WiFi.mode(WIFI_AP_STA);

    int used[3] = {0, 0, 0};                    // networks near channels 1, 6, 11
    const int found = WiFi.scanNetworks();
    for (int i = 0; i < found; i++) {
        const int ch = WiFi.channel(i);
        used[ch <= 3 ? 0 : ch <= 8 ? 1 : 2]++;
        bool known = WiFi.SSID(i).isEmpty();
        for (int j = 0; j < netCount && !known; j++) known = nets[j] == WiFi.SSID(i);
        if (!known && netCount < MAX_NETS) { nets[netCount] = WiFi.SSID(i); netChannel[netCount++] = ch; }
    }
    WiFi.scanDelete();
    // The quietest channel is the one a home network is least likely to share,
    // and the test only means something if the access point has to move.
    const int quiet = used[0] <= used[1] && used[0] <= used[2] ? 0 : used[1] <= used[2] ? 1 : 2;
    apChannel = 1 + quiet * 5;

    uint8_t mac[6], rnd[8];
    esp_efuse_mac_get_default(mac);
    snprintf(apName, sizeof(apName), "UsageTest-%02X%02X", mac[4], mac[5]);
    static const char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    esp_fill_random(rnd, sizeof(rnd));
    for (int i = 0; i < 8; i++) apPass[i] = alphabet[rnd[i] % (sizeof(alphabet) - 1)];
    apPass[8] = '\0';

    WiFi.onEvent([](WiFiEvent_t e, WiFiEventInfo_t info) {
        if (e == ARDUINO_EVENT_WIFI_AP_STACONNECTED) {
            if (phoneJoins++ == 0) phoneJoinMs = millis();
        }
        else if (e == ARDUINO_EVENT_WIFI_AP_STADISCONNECTED) phoneDrops++;
        else if (e == ARDUINO_EVENT_WIFI_STA_DISCONNECTED && state == JOINING) {
            const int reason = info.wifi_sta_disconnected.reason;
            if (reason == WIFI_REASON_ASSOC_LEAVE) return;   // our own disconnect
            lastReason = reason;
            joinFailed = true;
        }
    });
    WiFi.softAP(apName, apPass, apChannel);
    delay(100);
    dns.start(53, "*", WiFi.softAPIP());
    web.on("/", HTTP_GET, handleRoot);
    web.on("/join", HTTP_POST, handleJoin);
    web.on("/status", HTTP_GET, handleStatus);
    web.on("/seen", HTTP_GET, []() { verdictSeen = true; web.send(200, "text/plain", "ok"); });
    static const char* keep[] = {"User-Agent"};
    web.collectHeaders(keep, 1);
    web.onNotFound([]() {
        notePortalCheck();
        web.sendHeader("Location", "http://192.168.4.1/", true);
        web.send(302, "text/plain", "");
    });
    web.begin();
    Serial.printf("[TEST] ap=%s channel=%d networks=%d\n", apName, apChannel, netCount);
    drawJoin();
}

void loop() {
    dns.processNextRequest();
    web.handleClient();

    if (state == JOINING) {
        if (WiFi.status() == WL_CONNECTED) finish(JOINED);
        else if (joinFailed || millis() - tryStartMs > JOIN_TIMEOUT_MS) {
            const int r = lastReason;
            if (joinFailed && (r == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT || r == WIFI_REASON_HANDSHAKE_TIMEOUT)) badPassword++;
            if (badPassword >= BAD_PASSWORD_AT || tries >= JOIN_TRIES) finish(FAILED); else startTry();
        }
    }

    // Redraw only when something on the results screen has changed.
    static String shown;
    static int    waitScreen = 0;        // 0 WiFi code, 1 page code
    static uint32_t lastPhoneMs = 0;
    if (pageLoads == 0) {
        const uint32_t now = millis();
        if (WiFi.softAPgetStationNum() > 0) lastPhoneMs = now;
        int want = waitScreen;
        if (phoneJoins > 0) want = 1;
        // The phone left without opening a page, so offer the WiFi code again.
        if (waitScreen && now - lastPhoneMs > 5000) { want = 0; phoneJoins = 0; }
        if (want != waitScreen) {
            waitScreen = want;
            if (want == 0) drawJoin(); else drawOpenPage();
        }
    } else {
        const String now = String(state) + "," + tries + "," + phoneDrops + "," + reloads + "," +
                           longestGapMs / 500 + "," + verdictSeen;
        if (now != shown) { shown = now; drawResults(); }
    }
    delay(2);
}
