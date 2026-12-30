/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 oauramos
 *
 * Vendored from claude-usage-stick (github.com/oauramos/claude-usage-stick).
 * Modified, substantially:
 *
 *   - The carousel, 7-day history and news endpoints are gone, along with the
 *     model-mascot block in /api/state. None of those subsystems exist here.
 *   - Brightness is the 0..4 "bright5" scale this project uses, not upstream's
 *     0..3 "brightness" key, which settings.cpp calls an abandoned schema.
 *   - Timezone also writes tz_set and calls uiSetTimezoneKnown(), which is what
 *     retires the "reset times are durations" stub in plan.md.
 *   - The token probe is DEFERRED rather than run inline. Upstream calls
 *     fetchUsage() from the handler; here fetching lives on a worker task
 *     pinned to core 0, so an inline probe would both block the render loop
 *     for up to 15s and race the worker over g_token and g_usage.
 *   - /api/state reports the fetcher's attempt count, which is how the page
 *     waits for that deferred verdict.
 *   - Cache-Control: no-store on the API, X-Frame-Options/nosniff on the page.
 *
 * See docs/attribution.md and PLAN-web-panel.md.
 */
#include "panel.h"

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <ArduinoJson.h>
#include <time.h>
#include "config.h"
#include "crypto.h"
#include "settings.h"
#include "app_state.h"
#include "api.h"
#include "fetcher.h"
#include "hal.h"
#include "ui.h"
#include "panel_html.h"

// ── Handler rules (single-threaded reentrancy contract) ──────────────────
// Handlers execute inside handleClient(), in whichever stack frame called
// panelService(): loop(), the PIN-entry poll loop, or the lockout countdown.
// 1. Never draw to the LCD, never call panelService() (recursion).
// 2. Fast NVS writes, halSetBrightness and crypto (~tens of ms) are fine.
// 3. Slow or control-flow-destructive work — refresh, token swap, flip,
//    reboot, factory reset — is deferred via s_actions and drained by loop().
//    Upstream sanctioned one exception here, an inline API probe in
//    /api/token. It is not sanctioned in this project: see the file header.
// 4. A web unlock is a flag+token handoff; the screen transition happens when
//    the boot phase's stack unwinds, never from inside a handler.

static WebServer s_server(80);
static char      s_hostname[33] = "usage-chan";

// Sessions: random 128-bit ids in RAM only — a reboot logs everyone out.
static const uint32_t SESSION_TTL_MS = 24UL * 3600UL * 1000UL;
struct Session {
    uint8_t  id[16];
    uint32_t lastSeenMs;
    bool     used;
};
static Session s_sessions[4];

// Web login throttle. RAM-only by design: persisting it would let an attacker
// DoS the owner, and every guess already pays the ~10k-round KDF. Web failures
// NEVER wipe the device — the 10-attempt wipe stays exclusive to the buttons,
// because otherwise anyone on the LAN could destroy the credentials on purpose.
static uint8_t  s_fails       = 0;
static uint32_t s_lockUntilMs = 0;

static bool     s_unlockPending = false;
static uint8_t  s_actions       = 0;
static uint32_t s_notBeforeMs   = 0;   // gate for REBOOT/FACTORY_RESET

// The new token, encrypted and persisted already, waiting for a moment when the
// fetch worker is not reading g_token. Plaintext, so it is zeroed on handover.
static char     s_pendingToken[256] = {0};

// ── small helpers ────────────────────────────────────────────────────────
static void sendJson(int code, const JsonDocument& d) {
    String out;
    serializeJson(d, out);
    // Nothing here is worth a browser keeping. /api/state carries usage numbers
    // and settings, and a shared machine holding a cached copy is a small leak
    // for no gain — the page refetches every five seconds anyway.
    s_server.sendHeader("Cache-Control", "no-store");
    s_server.send(code, "application/json", out);
}

static void sendErr(int code, const char* err) {
    JsonDocument d;
    d["error"] = err;
    sendJson(code, d);
}

static bool hexToBytes(const char* hex, uint8_t* out, size_t n) {
    for (size_t i = 0; i < n * 2; i++) {
        char c = hex[i];
        uint8_t v;
        if (c >= '0' && c <= '9') v = c - '0';
        else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
        else return false;
        if (i & 1) out[i / 2] |= v; else out[i / 2] = v << 4;
    }
    return true;
}

static Session* findSession() {
    String cookie = s_server.header("Cookie");
    int at = cookie.indexOf("sid=");
    if (at < 0 || cookie.length() < at + 4 + 32) return nullptr;
    uint8_t want[16];
    if (!hexToBytes(cookie.c_str() + at + 4, want, sizeof(want))) return nullptr;
    for (auto& s : s_sessions) {
        if (!s.used || memcmp(s.id, want, sizeof(want)) != 0) continue;
        if (millis() - s.lastSeenMs > SESSION_TTL_MS) { s.used = false; return nullptr; }
        s.lastSeenMs = millis();
        return &s;
    }
    return nullptr;
}

static Session* requireAuth() {
    Session* s = findSession();
    if (!s) sendErr(401, "auth");
    return s;
}

// CSRF: cookies are SameSite=Strict AND state-changing posts must be JSON —
// a cross-origin HTML form can produce neither, and a cross-origin fetch with
// that content type asks for a preflight this server does not answer.
static bool requireJsonBody(JsonDocument& doc) {
    if (s_server.header("Content-Type").indexOf("application/json") < 0) {
        sendErr(400, "json_required");
        return false;
    }
    if (deserializeJson(doc, s_server.arg("plain"))) {
        sendErr(400, "bad_json");
        return false;
    }
    return true;
}

static bool pinValid(const char* pin) {
    if (strlen(pin) != 4) return false;
    for (int i = 0; i < 4; i++)
        if (!isDigit(pin[i])) return false;
    return true;
}

static void throttleFail() {
    if (++s_fails >= 5) {
        uint32_t backoffS = 60UL << (s_fails - 5);
        if (backoffS > 300) backoffS = 300;
        s_lockUntilMs = millis() + backoffS * 1000UL;
    }
}

static bool throttled(uint32_t& retryS) {
    if (s_fails < 5 || (int32_t)(s_lockUntilMs - millis()) <= 0) return false;
    retryS = (s_lockUntilMs - millis()) / 1000 + 1;
    return true;
}

// ── routes ───────────────────────────────────────────────────────────────
static void handleRoot() {
    // This page carries an "erase everything" button. It is never framed, and
    // its content type is never worth guessing at.
    s_server.sendHeader("X-Frame-Options", "DENY");
    s_server.sendHeader("X-Content-Type-Options", "nosniff");
    if (s_server.header("If-None-Match") == PANEL_HTML_ETAG) {
        s_server.send(304, "text/html", "");
        return;
    }
    s_server.sendHeader("Content-Encoding", "gzip");
    s_server.sendHeader("ETag", PANEL_HTML_ETAG);
    s_server.sendHeader("Cache-Control", "no-cache");
    s_server.send_P(200, "text/html", (PGM_P)PANEL_HTML_GZ, PANEL_HTML_GZ_LEN);
}

static void handleLogin() {
    JsonDocument body;
    if (!requireJsonBody(body)) return;

    uint32_t retryS;
    if (throttled(retryS)) {
        s_server.sendHeader("Retry-After", String(retryS));
        JsonDocument d;
        d["error"]   = "throttled";
        d["retry_s"] = retryS;
        sendJson(429, d);
        return;
    }

    char pin[8];
    strlcpy(pin, body["pin"] | "", sizeof(pin));
    char tmp[256];
    // Verification IS a decrypt attempt — the PIN is never stored anywhere,
    // so the GCM tag is the only oracle (crypto.cpp).
    bool ok = pinValid(pin) && g_settings.hasBlob &&
              decryptToken(g_settings.blob, pin, tmp, sizeof(tmp));
    memset(pin, 0, sizeof(pin));

    if (!ok) {
        memset(tmp, 0, sizeof(tmp));
        throttleFail();
        sendErr(401, "auth");
        return;
    }
    s_fails = 0;

    // Handing the token over is only correct while the device is still locked:
    // once it is unlocked the running token is the live one, and overwriting it
    // from a handler could land while the fetch worker is reading it.
    bool wasLocked = !g_unlocked;
    if (wasLocked) {
        strlcpy(g_token, tmp, sizeof(g_token));
        s_unlockPending = true;   // boot phase consumes on unwind
    }
    memset(tmp, 0, sizeof(tmp));

    // Mint a session, evicting the stalest slot when all four are taken.
    Session* sess = nullptr;
    for (auto& s : s_sessions)
        if (!s.used) { sess = &s; break; }
    if (!sess) {
        sess = &s_sessions[0];
        for (auto& s : s_sessions)
            if (s.lastSeenMs < sess->lastSeenMs) sess = &s;
    }
    esp_fill_random(sess->id, sizeof(sess->id));
    sess->lastSeenMs = millis();
    sess->used = true;

    char sid[33];
    for (int i = 0; i < 16; i++) sprintf(sid + i * 2, "%02x", sess->id[i]);
    s_server.sendHeader("Set-Cookie",
        String("sid=") + sid + "; Path=/; HttpOnly; SameSite=Strict; Max-Age=86400");

    JsonDocument d;
    d["ok"] = true;
    d["unlocked_device"] = wasLocked;
    sendJson(200, d);
}

static void handleLogout() {
    Session* s = requireAuth();
    if (!s) return;
    s->used = false;
    s_server.sendHeader("Set-Cookie", "sid=; Path=/; HttpOnly; Max-Age=0");
    JsonDocument d;
    d["ok"] = true;
    sendJson(200, d);
}

static void handleState() {
    if (!requireAuth()) return;
    JsonDocument d;
    d["fw"]        = FW_VERSION;
    d["hostname"]  = s_hostname;
    d["ip"]        = WiFi.localIP().toString();
    d["rssi"]      = WiFi.isConnected() ? WiFi.RSSI() : 0;
    // Internal SRAM only for both — that's the scarce pool worth watching;
    // mixing the PSRAM-inclusive counters made min > free.
    d["heap_free"] = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    d["heap_min"]  = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
    d["uptime_s"]  = millis() / 1000;
    d["locked"]    = !g_unlocked;
    d["now"]       = (uint32_t)time(nullptr);
    d["tz_set"]    = g_settings.tzSet != 0;
    // What the stored rule actually resolves to right now. A rule is only
    // trustworthy if you can see it working, and "UTC-7, daylight saving in
    // effect" is the one line that proves the changeover will happen without
    // waiting until November to find out.
    // Only once the clock is real: an offset computed against an epoch near
    // zero is arithmetic, not information.
    {
        time_t nowT = time(nullptr);
        if (nowT >= 1700000000) {
            // newlib here does not carry tm_gmtoff, so the offset is the
            // difference between the same instant rendered local and rendered
            // UTC. The day correction handles the cases where the two land on
            // different dates, including across a year boundary.
            struct tm lt, gt;
            localtime_r(&nowT, &lt);
            gmtime_r(&nowT, &gt);
            int offMin = (lt.tm_hour - gt.tm_hour) * 60 + (lt.tm_min - gt.tm_min);
            int dayDiff = lt.tm_yday - gt.tm_yday;
            if (dayDiff == 1 || dayDiff < -1)       offMin += 1440;
            else if (dayDiff == -1 || dayDiff > 1)  offMin -= 1440;
            d["tz_offset_min"] = offMin;
            d["tz_dst"]        = lt.tm_isdst > 0;
        }
    }

    // The page waits on this to decide whether a replaced token worked. It
    // moves once per completed fetch, success or failure.
    d["fetch_attempts"] = fetcherAttemptCount();
    d["fetching"]       = fetcherBusy();

    JsonObject u = d["usage"].to<JsonObject>();
    u["ok"]       = g_usage.ok;
    u["error"]    = fetcherLastError();
    u["h5"]       = g_usage.h5;
    u["d7"]       = g_usage.d7;
    u["h5_reset"] = g_usage.h5ResetEpoch;
    u["d7_reset"] = g_usage.d7ResetEpoch;
    u["claim"]    = g_usage.claim;
    u["age_s"]    = fetcherAgeSec();

    // Extra usage, when the account is past the wall. Absent headers mean the
    // account is not there, which is a different thing from a zero allowance.
    if (g_usage.overageActive) {
        JsonObject o = d["overage"].to<JsonObject>();
        o["status"] = g_usage.overageStatus;
        o["util"]   = g_usage.overageUtil;
        o["reset"]  = g_usage.overageResetEpoch;
    }

    JsonObject c = d["settings"].to<JsonObject>();
    c["brightness"] = g_settings.brightness;
    c["poll_sec"]   = g_settings.pollSec;
    c["tz_min"]     = g_settings.tzMin;
    c["tz_rule"]    = g_settings.tzRule;
    c["dev_name"]   = g_settings.devName;
    c["flip"]       = g_settings.flip;
    c["ssid"]       = g_settings.ssid;

    sendJson(200, d);
}

static void handleSettings() {
    if (!requireAuth()) return;
    JsonDocument body;
    if (!requireJsonBody(body)) return;

    JsonDocument d;
    JsonObject applied = d["applied"].to<JsonObject>();

    if (body["brightness"].is<int>()) {
        // 0..4 on the "bright5" scale. The old 0..3 "brightness" key, where 0
        // meant off, is a different schema and settings.cpp ignores it.
        g_settings.brightness = constrain(body["brightness"].as<int>(), 0, BRIGHTNESS_LEVELS - 1);
        halSetBrightness(g_settings.brightness);   // ledcWrite — safe in a handler
        settingsPutU8("bright5", g_settings.brightness);
        applied["brightness"] = g_settings.brightness;
    }
    if (body["poll_sec"].is<int>()) {
        g_settings.pollSec = constrain(body["poll_sec"].as<int>(), MIN_POLL_SEC, MAX_POLL_SEC);
        settingsPutInt("poll_sec", g_settings.pollSec);
        applied["poll_sec"] = g_settings.pollSec;
    }
    // Timezone. A rule and an offset can arrive together — the page sends both
    // so a downgraded firmware still has something usable — and the rule is
    // applied last because it is the one that wins.
    bool tzChanged = false;
    if (body["tz_min"].is<int>()) {
        g_settings.tzMin = constrain(body["tz_min"].as<int>(), -840, 840);
        settingsPutInt("tz_min", g_settings.tzMin);
        applied["tz_min"] = g_settings.tzMin;
        tzChanged = true;
    }
    if (body["tz_rule"].is<const char*>()) {
        const char* rule = body["tz_rule"] | "";
        // An empty string is how the page says "plain fixed offset, no rule" —
        // it clears the stored rule rather than being rejected as malformed.
        if (rule[0] && !tzRuleValid(rule)) {
            sendErr(400, "bad_tz_rule");
            return;
        }
        strlcpy(g_settings.tzRule, rule, sizeof(g_settings.tzRule));
        settingsPutStr("tz_rule", g_settings.tzRule);
        applied["tz_rule"] = g_settings.tzRule;
        tzChanged = true;
    }
    if (tzChanged) {
        // Setting a zone is what retires the "reset times are durations" stub.
        // tz_set is a separate flag because 0 is a legitimate offset (UTC) and
        // so cannot double as a marker for "never chosen" — see settings.h.
        settingsApplyTimezone(g_settings);
        g_settings.tzSet = 1;
        settingsPutU8("tz_set", 1);
        uiSetTimezoneKnown(true);                  // stores a flag; next tick draws it
        s_actions |= PANEL_ACT_REDRAW;
    }
    if (body["dev_name"].is<const char*>()) {
        strlcpy(g_settings.devName, body["dev_name"] | "", sizeof(g_settings.devName));
        settingsPutStr("dev_name", g_settings.devName);
        uiSetHeaderLabel(g_settings.devName);      // stores a string; next tick draws it
        applied["dev_name"] = g_settings.devName;
        d["hostname_pending_reboot"] = true;       // mDNS rename applies next boot
    }
    if (!body["flip"].isNull()) {
        g_settings.flip = (body["flip"].as<String>() == "toggle")
                              ? !g_settings.flip
                              : (body["flip"].as<int>() ? 1 : 0);
        settingsPutU8("flip", g_settings.flip);
        s_actions |= PANEL_ACT_FLIP;               // rotation + redraw happen in loop()
        applied["flip"] = g_settings.flip;
    }

    sendJson(200, d);
}

static void handleRefresh() {
    if (!requireAuth()) return;
    JsonDocument body;
    if (!requireJsonBody(body)) return;
    s_actions |= PANEL_ACT_REFRESH;
    JsonDocument d;
    d["queued"] = true;
    d["fetch_attempts"] = fetcherAttemptCount();
    sendJson(202, d);
}

// Replace the stored token. The highest-value endpoint here: setup-token
// tokens last a year, and without this the device simply stops working one day
// with no recourse but a reflash.
static void handleToken() {
    if (!requireAuth()) return;
    JsonDocument body;
    if (!requireJsonBody(body)) return;

    uint32_t retryS;
    if (throttled(retryS)) {
        s_server.sendHeader("Retry-After", String(retryS));
        sendErr(429, "throttled");
        return;
    }

    const char* token = body["token"] | "";
    char pin[8];
    strlcpy(pin, body["pin"] | "", sizeof(pin));
    // g_token is the binding limit, not the 512-byte ciphertext field: a token
    // that will not fit in RAM cannot be used even though it would encrypt.
    if (strlen(token) < 10 || strlen(token) >= sizeof(g_token) || !pinValid(pin)) {
        memset(pin, 0, sizeof(pin));
        sendErr(400, "bad_request");
        return;
    }

    // Re-authenticate the sensitive op: the PIN must still decrypt the current
    // blob. A session cookie alone can't rotate the token.
    char tmp[256];
    bool pinOk = g_settings.hasBlob && decryptToken(g_settings.blob, pin, tmp, sizeof(tmp));
    memset(tmp, 0, sizeof(tmp));
    if (!pinOk) {
        throttleFail();
        memset(pin, 0, sizeof(pin));
        sendErr(403, "wrong_pin");
        return;
    }
    s_fails = 0;

    EncryptedBlob nb;
    bool enc = encryptToken(token, pin, nb);
    memset(pin, 0, sizeof(pin));
    if (!enc) {
        sendErr(500, "encrypt_failed");
        return;
    }

    // The stored blob changes here and only here. If the probe later fails the
    // new token is still the stored one, which is right: the user asked for
    // this token, and a device quietly holding one it was told to stop using
    // would be a worse surprise than one holding a token that does not work.
    settingsPutBlob("blob", &nb, sizeof(nb));
    g_settings.blob    = nb;
    g_settings.hasBlob = true;

    // Deferred, not inline. The fetch worker on core 0 reads g_token while it
    // is busy; loop() does the swap at a moment when it is not, then asks for
    // a poll. The page waits for fetch_attempts to move and reads the verdict.
    strlcpy(s_pendingToken, token, sizeof(s_pendingToken));
    s_actions |= PANEL_ACT_TOKEN;

    JsonDocument d;
    d["saved"]          = true;
    d["probe"]          = "queued";
    d["fetch_attempts"] = fetcherAttemptCount();
    sendJson(202, d);
}

static void handleWifiScan() {
    if (!requireAuth()) return;
    int n = WiFi.scanComplete();
    if (n == WIFI_SCAN_RUNNING) {
        JsonDocument d;
        d["scanning"] = true;
        sendJson(202, d);
        return;
    }
    if (n < 0) {   // not started (or failed) — kick an async scan and report back
        WiFi.scanNetworks(true);
        JsonDocument d;
        d["scanning"] = true;
        sendJson(202, d);
        return;
    }
    JsonDocument d;
    JsonArray arr = d["networks"].to<JsonArray>();
    for (int i = 0; i < n && i < 20; i++) {
        JsonObject o = arr.add<JsonObject>();
        o["ssid"]   = WiFi.SSID(i);
        o["rssi"]   = WiFi.RSSI(i);
        o["secure"] = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
    }
    WiFi.scanDelete();
    sendJson(200, d);
}

static void handleWifiSet() {
    if (!requireAuth()) return;
    JsonDocument body;
    if (!requireJsonBody(body)) return;
    const char* ssid = body["ssid"] | "";
    const char* pass = body["pass"] | "";
    if (!ssid[0] || strlen(ssid) > 32 || strlen(pass) > 64) {
        sendErr(400, "bad_request");
        return;
    }
    strlcpy(g_settings.ssid, ssid, sizeof(g_settings.ssid));
    strlcpy(g_settings.wifipass, pass, sizeof(g_settings.wifipass));
    settingsPutStr("ssid", g_settings.ssid);
    settingsPutStr("wifipass", g_settings.wifipass);
    s_actions |= PANEL_ACT_REBOOT;
    s_notBeforeMs = millis() + 400;   // let the response flush first
    JsonDocument d;
    d["rebooting"] = true;
    sendJson(200, d);
}

static void handleReset() {
    if (!requireAuth()) return;
    JsonDocument body;
    if (!requireJsonBody(body)) return;
    if (strcmp(body["confirm"] | "", "ERASE") != 0) {
        sendErr(400, "confirm_required");
        return;
    }
    s_actions |= PANEL_ACT_FACTORY_RESET;
    s_notBeforeMs = millis() + 400;
    JsonDocument d;
    d["erasing"] = true;
    sendJson(200, d);
}

static void handleNotFound() {
    sendErr(404, "not_found");
}

// ── public API ───────────────────────────────────────────────────────────
void panelBegin(const char* hostname) {
    strlcpy(s_hostname, hostname, sizeof(s_hostname));

    MDNS.begin(s_hostname);
    MDNS.addService("http", "tcp", 80);

    // WebServer only exposes headers listed here — Cookie carries the session.
    static const char* headerKeys[] = {"Cookie", "If-None-Match", "Content-Type"};
    s_server.collectHeaders(headerKeys, 3);

    s_server.on("/", HTTP_GET, handleRoot);
    s_server.on("/api/login", HTTP_POST, handleLogin);
    s_server.on("/api/logout", HTTP_POST, handleLogout);
    s_server.on("/api/state", HTTP_GET, handleState);
    s_server.on("/api/settings", HTTP_POST, handleSettings);
    s_server.on("/api/refresh", HTTP_POST, handleRefresh);
    s_server.on("/api/token", HTTP_POST, handleToken);
    s_server.on("/api/wifi/scan", HTTP_GET, handleWifiScan);
    s_server.on("/api/wifi", HTTP_POST, handleWifiSet);
    s_server.on("/api/reset", HTTP_POST, handleReset);
    s_server.onNotFound(handleNotFound);
    s_server.begin();

    Serial.printf("[PANEL] http://%s.local  http://%s\n",
                  s_hostname, WiFi.localIP().toString().c_str());
}

void panelService() {
    s_server.handleClient();
}

bool panelUnlockPending() { return s_unlockPending; }
void panelConsumeUnlock() { s_unlockPending = false; }

uint8_t panelTakeAction() {
    uint8_t due = s_actions & (PANEL_ACT_REFRESH | PANEL_ACT_REDRAW | PANEL_ACT_FLIP);

    // The token swap waits for a quiet worker. It is the one action whose
    // timing is a correctness question rather than a politeness one: g_token is
    // read by the fetch task, so it may only be written while that task is
    // idle. Holding the flag costs at most one fetch's duration.
    if ((s_actions & PANEL_ACT_TOKEN) && !fetcherBusy()) due |= PANEL_ACT_TOKEN;

    uint8_t gated = s_actions & (PANEL_ACT_REBOOT | PANEL_ACT_FACTORY_RESET);
    if (gated && (int32_t)(millis() - s_notBeforeMs) >= 0) due |= gated;
    s_actions &= ~due;
    return due;
}

bool panelTakePendingToken(char* out, size_t outLen) {
    if (!s_pendingToken[0]) return false;
    strlcpy(out, s_pendingToken, outLen);
    memset(s_pendingToken, 0, sizeof(s_pendingToken));
    return true;
}
