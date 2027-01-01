/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 oauramos
 *
 * Vendored from claude-usage-stick (github.com/oauramos/claude-usage-stick).
 * Modified: the refresh-interval options were 30/60/120/300 with 60 selected,
 * which both contradicted DEFAULT_POLL_SEC and polled far harder than these
 * endpoints tolerate. Now 120/300/600/900 with 300 selected. The page is also
 * re-titled and re-credited (it is no longer upstream's page unmodified), it
 * opens with a warning to copy the token before joining the setup network, and
 * the brightness select is gone -- it wrote the NVS key `brightness`, which
 * settings.cpp documents as the old schema and ignores.
 *
 * See docs/attribution.md.
 */
#include "provision.h"
#include "crypto.h"
#include "ui.h"
#include "config.h"
#include "api.h"
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>

static WebServer  webServer(80);
static DNSServer  dnsServer;
static Preferences prefs;
static const byte DNS_PORT = 53;
static bool       s_reconfig = false;

static const char SETUP_HTML[] PROGMEM = R"rawhtml(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1">
<title>Usage-Chan Setup</title>
<style>
  :root{--bg:#191919;--card:#252525;--border:#3a3a3a;--text:#e0e0e0;
        --dim:#888;--accent:#e8733a;--cyan:#f0a050;--red:#f66}
  *{box-sizing:border-box;margin:0;font-family:system-ui,-apple-system,sans-serif}
  body{background:var(--bg);color:var(--text);padding:8px;min-height:100vh}
  .card{background:var(--card);border:1px solid var(--border);border-radius:12px;
        padding:14px 18px;max-width:420px;margin:0 auto}
  h1{color:var(--accent);font-size:1.4em;margin-bottom:2px}
  .sub{color:var(--dim);font-size:.85em;margin-bottom:12px}
  .field{margin-bottom:10px}
  label{display:block;font-size:.85em;color:var(--dim);margin-bottom:4px}
  input,select{width:100%;padding:8px 10px;border:1px solid var(--border);
               border-radius:8px;background:var(--bg);color:var(--text);font-size:1em;outline:0}
  input:focus{border-color:var(--cyan)}
  input[type=password]{font-family:monospace;letter-spacing:1px}
  .pin-input{width:160px;text-align:center;letter-spacing:10px;font-size:1.5em}
  .row{display:flex;gap:12px}
  .row .field{flex:1}
  .hint{font-size:.75em;color:var(--dim);margin-top:4px}
  .first{border:1px solid var(--accent);border-radius:8px;padding:8px 10px;
         margin-bottom:12px;font-size:.85em;line-height:1.35}
  .first b{color:var(--accent)}
  .check{margin-top:12px;border:1px solid var(--border);border-radius:8px;padding:10px 12px;
         font-size:.85em;line-height:1.4;display:none}
  .check.on{display:block}
  .check .step{display:flex;gap:8px;margin-bottom:6px}
  .check .step:last-child{margin-bottom:0}
  .check .mark{flex:0 0 1.2em;font-weight:700}
  .m-run{color:var(--cyan)} .m-ok{color:#4f4} .m-bad{color:var(--red)} .m-huh{color:var(--cyan)}
  .m-skip{color:var(--dim)}
  .hop{color:var(--dim);font-size:.95em;margin-top:8px}
  .alt{margin-top:10px;text-align:center;font-size:.8em}
  .alt a{color:var(--dim);text-decoration:underline;cursor:pointer}
  button.ghost{background:transparent;border:1px solid var(--border);color:var(--text)}
  .warn{font-size:.8em;color:var(--red);margin-top:2px}
  button{margin-top:12px;width:100%;padding:10px;border:none;border-radius:8px;
         background:var(--accent);color:var(--bg);font-weight:700;font-size:1em;cursor:pointer}
  button:active{opacity:.8}
  button:disabled{opacity:.5;cursor:wait}
  #status{margin-top:8px;font-size:.9em;text-align:center;min-height:1.2em}
  .ok{color:#4f4} .err{color:var(--red)}
  .divider{border-top:1px solid var(--border);margin:12px 0 10px}
  .section-label{font-size:.75em;color:var(--dim);text-transform:uppercase;
                 letter-spacing:1px;margin-bottom:10px}
  .footer{margin-top:14px;text-align:center;font-size:.75em;color:var(--dim)}
  .footer a{color:var(--cyan);text-decoration:none}
</style>
</head>
<body>
<div class="card">
  <h1>Usage-Chan</h1>
  <p class="sub">One-time setup. Token is AES-256 encrypted on device only.</p>

  <div class="first" id="first"><b>Copy your Claude token before you join this
  network.</b> There is no internet on this side of it, so if you don't have the
  token yet, rejoin your usual WiFi, run <code>claude setup-token</code>, and
  come back.</div>

  <form id="f">
    <div class="section-label">WiFi Network (2.4 GHz only)</div>
    <div class="field">
      <label for="ssid">SSID</label>
      <input id="ssid" name="ssid" required maxlength="32" autocomplete="off"
             placeholder="Your WiFi network name">
    </div>
    <div class="field">
      <label for="wifipass">Password</label>
      <input id="wifipass" name="wifipass" type="password" maxlength="64"
             autocomplete="off" placeholder="Leave empty for open network">
    </div>

    <div class="divider"></div>
    <div class="section-label">Claude Credentials</div>

    <div class="field">
      <label for="token">OAuth Token</label>
      <input id="token" name="token" type="password" required maxlength="256"
             autocomplete="off" placeholder="sk-ant-oat01-...">
      <div class="hint">Run <code>claude setup-token</code> in terminal to generate (valid 1 year)</div>
    </div>
    <div class="field">
      <label for="pin">Encryption PIN</label>
      <input id="pin" name="pin" type="password" required class="pin-input"
             pattern="\d{4}" minlength="4" maxlength="4" inputmode="numeric"
             autocomplete="off" placeholder="····">
      <div class="hint">Exactly 4 digits. You'll enter this on device buttons at each boot.</div>
      <div class="warn">PIN is never stored anywhere. Forget it = factory reset.</div>
    </div>

    <div id="prefs">
    <div class="divider"></div>
    <div class="section-label">Preferences</div>

    <div class="field">
      <label for="poll_sec">Refresh interval</label>
      <select id="poll_sec" name="poll_sec">
        <option value="120">2 min</option>
        <option value="300" selected>5 min</option>
        <option value="600">10 min</option>
        <option value="900">15 min</option>
      </select>
      <div class="hint">Every refresh is an API call that spends a sliver of
        the budget it reports.</div>
    </div>

    <div class="field">
      <label for="device_name">Device name (header label)</label>
      <input id="device_name" name="device_name" maxlength="32"
             placeholder="Usage-Chan" autocomplete="off">
    </div>
    </div>

    <button type="submit" id="btn">Test these details</button>

    <div class="check" id="check">
      <div class="step"><span class="mark" id="wm">·</span><span id="wt">Waiting.</span></div>
      <div class="step"><span class="mark" id="tm">·</span><span id="tt">Waiting.</span></div>
      <div class="hop" id="hop"></div>
    </div>

    <button type="button" id="save" style="display:none">Save &amp; reboot device</button>
    <div class="alt"><a id="skip">skip the test and save now</a></div>
    <div id="status"></div>
  </form>
  <div class="footer">Usage-Chan · based on
    <a href="https://github.com/oauramos/claude-usage-stick">claude-usage-stick</a>
    by <a href="https://github.com/oauramos">@oauramos</a></div>
</div>

<script>
const $=id=>document.getElementById(id);
const f=$('f'),btn=$('btn'),st=$('status'),save=$('save'),chk=$('check');
const body=()=>new URLSearchParams(new FormData(f));
const MARK=['·','✓','✗','?','–'],CLS=['m-run','m-ok','m-bad','m-huh','m-skip'];

// Writing to flash and rebooting: what this page did before there was a test,
// and still what it does when the test is skipped or cannot reach a verdict.
async function commit(){
  btn.disabled=save.disabled=true;st.className='';st.textContent='Encrypting and saving...';
  try{
    const r=await fetch('/provision',{method:'POST',
      headers:{'Content-Type':'application/x-www-form-urlencoded'},body:body()});
    if(r.ok){st.className='ok';st.textContent='Saved! Device rebooting now...';}
    else{st.className='err';st.textContent='Error: '+await r.text();btn.disabled=save.disabled=false;}
  }catch(x){st.className='ok';st.textContent='Device rebooting (connection closed).';}
}
save.addEventListener('click',commit);
$('skip').addEventListener('click',commit);

function paint(s){
  const wm=$('wm'),tm=$('tm');
  wm.textContent=MARK[s.wifi];wm.className='mark '+CLS[s.wifi];
  tm.textContent=MARK[s.token];tm.className='mark '+CLS[s.token];
  if(s.wifiMsg)$('wt').textContent=s.wifiMsg;
  if(s.tokenMsg)$('tt').textContent=s.tokenMsg;
  // Said once, before it happens, because it is the one moment this page can
  // go quiet: station and access point share a radio, so joining a network on
  // another channel takes this one with it.
  $('hop').textContent=(s.hop&&s.busy)
    ?'Your phone may drop off this network for a few seconds and rejoin. Keep this page open; it will catch up on its own.':'';
}

// Poll rather than wait on the reply, because the join being reported on is
// the thing most likely to have cut the asker off mid-sentence. A failed fetch
// is a dropped poll, not an answer, so it is counted and ignored.
async function poll(){
  let misses=0;
  for(let i=0;i<180;i++){
    await new Promise(r=>setTimeout(r,1000));
    let s;
    try{s=await(await fetch('/verify-status',{cache:'no-store'})).json();misses=0;}
    catch(x){misses++;
      st.className='';st.textContent=misses>2?'Waiting for your phone to rejoin '+location.hostname+'...':'';
      continue;}
    paint(s);
    if(s.phase===4&&!s.busy){
      st.textContent='';
      // A skipped token is a pass on the reconnect path, where the stored one
      // is being kept and there is no plaintext to test. It can only be
      // skipped alongside a failed network otherwise, and that fails on wifi.
      const good=s.wifi===1&&(s.token===1||s.token===4);
      const blocked=s.wifi===2||s.token===2;
      if(good){st.className='ok';st.textContent=s.token===1?'Both check out.':'The network checks out.';}
      else if(blocked){st.className='err';st.textContent='Fix the field above and test again.';}
      else{st.className='';st.textContent='No verdict on one of them. Saving anyway is fine — the device will report the same thing on screen.';}
      save.style.display=blocked?'none':'block';
      save.textContent=good?'Save & reboot device':'Save anyway & reboot';
      save.className=good?'':'ghost';
      btn.disabled=false;btn.textContent='Test again';
      return;
    }
  }
  st.className='err';st.textContent='The test stopped answering. Save anyway, or reload this page and try again.';
  save.style.display='block';save.textContent='Save anyway & reboot';save.className='ghost';
  btn.disabled=false;
}

f.addEventListener('submit',async(e)=>{
  e.preventDefault();
  if(!f.reportValidity())return;
  btn.disabled=true;btn.textContent='Testing...';save.style.display='none';
  st.className='';st.textContent='';
  chk.className='check on';
  $('wt').textContent='Waiting.';$('tt').textContent='Waiting.';
  paint({wifi:0,token:0,hop:false,busy:true});
  try{
    const r=await fetch('/verify',{method:'POST',
      headers:{'Content-Type':'application/x-www-form-urlencoded'},body:body()});
    if(!r.ok){st.className='err';st.textContent='Error: '+await r.text();btn.disabled=false;btn.textContent='Test these details';return;}
  }catch(x){st.className='err';st.textContent='Could not start the test.';btn.disabled=false;btn.textContent='Test these details';return;}
  poll();
});
fetch('/portal-info').then(r=>r.json()).then(i=>{
  if(!i.reconfig)return;
  document.querySelector('h1').textContent='Reconnect WiFi';
  document.querySelector('.sub').textContent='Update the WiFi details below. Token, PIN and preferences are kept unless you enter new credentials.';
  // The token is already stored on a reconnect, so the warning about copying
  // one has nothing to warn about.
  document.getElementById('first').style.display='none';
  document.getElementById('token').required=false;
  document.getElementById('pin').required=false;
  document.getElementById('prefs').style.display='none';
}).catch(()=>{});
</script>
</body>
</html>)rawhtml";

// ── Verifying what was typed, before it is saved ──────────
// Today's flow stores whatever you typed, says OK and reboots. A wrong WiFi
// password or a dead token is discovered after that reboot, on a different
// screen, with the form gone -- so the whole thing gets retyped. This tests
// both and answers on the page you typed them into.
//
// The obstacle is that while the portal is up the device is an access point
// with no route anywhere, so it cannot reach Anthropic to test anything. The
// way through is AP+STA: the ESP32 runs both interfaces, the access point
// keeps serving the phone while the station joins the network being tested.
//
// The cost of that is a real one and the design is shaped around it. Station
// and access point share one radio and therefore one channel, so the moment
// the station joins a network on a different channel the access point moves
// with it, and the phone connected to the access point is dropped. It comes
// back on its own -- same SSID, same password, same BSSID, so the phone
// re-associates within a few seconds -- but anything in flight dies.
//
// So nothing is delivered in the reply to the request that started the test.
// The verdict is computed by a worker and parked in RAM; the page asks for it
// once a second and keeps asking through failures until it arrives. A dropped
// connection loses a poll, not the answer. The page itself survives because a
// WiFi drop does not reload it: the DOM and everything typed into it stay put,
// and only the fetches fail.
//
// Two consequences worth stating. The failing cases -- wrong SSID, wrong
// password -- never move the radio at all, because the station never
// associates, so the case where a person most needs the page is the case where
// nothing can disturb it. And the scan that runs first does hop channels for a
// second or two, which is the one disturbance the failing cases do pay; it
// buys the difference between "no such network" and "that password is wrong",
// which is worth a missed beacon.
//
// The worker is a task on core 0 with its own 16KB stack, the same shape and
// for the same reason as fetcher.cpp: mbedTLS wants that stack for a
// handshake, and a TLS session that ran on the portal's task would freeze the
// access point for up to fifteen seconds. The service loop below is not
// touched -- the handlers only read a small published struct.
enum : uint8_t { VP_IDLE = 0, VP_SCAN, VP_JOIN, VP_PROBE, VP_DONE };
enum : uint8_t { VV_PENDING = 0, VV_OK, VV_BAD, VV_UNKNOWN, VV_SKIPPED };

static constexpr uint32_t   VERIFY_STACK = 16384;
static constexpr UBaseType_t VERIFY_PRIO = 1;    // below the portal's task
static constexpr BaseType_t VERIFY_CORE  = 0;    // the portal runs on core 1

static TaskHandle_t      s_vTask  = nullptr;
static SemaphoreHandle_t s_vMutex = nullptr;
static volatile bool     s_vBusy  = false;

// Published verdict. Only ever written inside s_vMutex.
static uint8_t s_vPhase   = VP_IDLE;
static uint8_t s_vWifi    = VV_PENDING;
static uint8_t s_vToken   = VV_PENDING;
static char    s_vWifiMsg[128]  = {0};
static char    s_vTokenMsg[160] = {0};
static bool    s_vHop     = false;   // the join is expected to move the AP

// What to test. Written by the handler before the worker is woken, read only
// by the worker, so the handshake through xTaskNotifyGive is the ordering.
static char s_vSsid[33]  = {0};
static char s_vPass[65]  = {0};
static char s_vToken_[257] = {0};

// The reason the radio gives for a refused join. Captured from the event
// because WiFi.status() flattens "no such network" and "wrong password" into
// the same WL_DISCONNECTED, and those are the two answers worth telling apart.
static volatile uint8_t s_vDiscReason = 0;

static void onStaDisconnected(WiFiEvent_t, WiFiEventInfo_t info) {
    s_vDiscReason = info.wifi_sta_disconnected.reason;
}

static void vPublish(uint8_t phase, uint8_t wifi, const char* wifiMsg,
                     uint8_t token, const char* tokenMsg) {
    xSemaphoreTake(s_vMutex, portMAX_DELAY);
    s_vPhase = phase;
    if (wifi  != 0xFF) s_vWifi  = wifi;
    if (token != 0xFF) s_vToken = token;
    if (wifiMsg)  strlcpy(s_vWifiMsg,  wifiMsg,  sizeof(s_vWifiMsg));
    if (tokenMsg) strlcpy(s_vTokenMsg, tokenMsg, sizeof(s_vTokenMsg));
    xSemaphoreGive(s_vMutex);
}

// Maps fetchUsage's outcome onto a verdict about the token specifically.
// The distinction that matters most: a 429 is the endpoint refusing to answer,
// not the token being wrong, and reporting it as a bad token would send
// someone off to reissue a token that was fine. plan.md records two earlier
// attempts to test a token that came back 429 rather than an auth verdict.
static void verdictFromFetch(const UsageData& u) {
    char msg[160];
    if (u.ok) {
        snprintf(msg, sizeof(msg),
                 "Token accepted. Five-hour window %d%% used, seven-day %d%%.",
                 (int)(u.h5 + 0.5f), (int)(u.d7 + 0.5f));
        vPublish(VP_DONE, 0xFF, nullptr, VV_OK, msg);
        return;
    }
    // fetchUsage reports itself as a string. "auth_failed" is its own name for
    // a 401; everything else that reached the server arrives as
    // "no_usage_h_<code>", and the code is the whole verdict.
    int code = 0;
    if (sscanf(u.error, "no_usage_h_%d", &code) != 1) code = 0;

    if (strcmp(u.error, "auth_failed") == 0) {
        vPublish(VP_DONE, 0xFF, nullptr, VV_BAD,
                 "Token rejected (HTTP 401). Run claude setup-token again and paste the new one.");
    } else if (code == 429) {
        vPublish(VP_DONE, 0xFF, nullptr, VV_UNKNOWN,
                 "Anthropic rate-limited the test (HTTP 429). That is not a verdict on the token. "
                 "Wait a minute and test again, or save anyway.");
    } else if (code == 200) {
        // The token works. The account does not publish what this device
        // exists to display, which is a different problem and a worse one to
        // discover after a reboot.
        vPublish(VP_DONE, 0xFF, nullptr, VV_UNKNOWN,
                 "Token accepted, but this account publishes no usage headers, so the device will "
                 "have nothing to show. Known on Enterprise and API-billed accounts.");
    } else if (code == 403) {
        snprintf(msg, sizeof(msg), "Token refused (HTTP 403). It may lack the scope this call needs.");
        vPublish(VP_DONE, 0xFF, nullptr, VV_BAD, msg);
    } else if (code) {
        snprintf(msg, sizeof(msg), "No verdict: Anthropic answered HTTP %d with no usage headers.", code);
        vPublish(VP_DONE, 0xFF, nullptr, VV_UNKNOWN, msg);
    } else {
        snprintf(msg, sizeof(msg),
                 "No verdict: could not reach api.anthropic.com (%s). The network joined, so this is "
                 "the path out, not the token.", u.error);
        vPublish(VP_DONE, 0xFF, nullptr, VV_UNKNOWN, msg);
    }
}

static void verifyTask(void*) {
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        s_vBusy = true;

        char msg[128];

        // 1. Is the network even in range? A scan answers that without the
        // ambiguity a failed join carries, and gives the channel, which is
        // what says whether the access point is about to move.
        vPublish(VP_SCAN, VV_PENDING, "Looking for the network...", 0xFF, nullptr);
        int apChan = WiFi.channel();          // the channel the portal is on
        int found = -1, foundChan = 0, foundRssi = 0;
        int n = WiFi.scanNetworks();
        if (n < 0) {
            // A scan already in flight, or the driver refusing one. Saying
            // "not in range" here would blame the network for the radio.
            vPublish(VP_DONE, VV_UNKNOWN, "The radio would not scan just now. Test again in a moment.",
                     VV_SKIPPED, "Not tested: the token test needs the network first.");
            s_vBusy = false;
            continue;
        }
        for (int i = 0; i < n; i++) {
            if (WiFi.SSID(i) == s_vSsid) { found = i; foundChan = WiFi.channel(i); foundRssi = WiFi.RSSI(i); break; }
        }
        WiFi.scanDelete();

        if (found < 0) {
            snprintf(msg, sizeof(msg),
                     "No network called \"%s\" is in range. Check the spelling -- and note this radio "
                     "is 2.4 GHz only, so a 5 GHz-only network never appears.", s_vSsid);
            vPublish(VP_DONE, VV_BAD, msg, VV_SKIPPED,
                     "Not tested: the token test needs the network first.");
            s_vBusy = false;
            continue;
        }

        xSemaphoreTake(s_vMutex, portMAX_DELAY);
        s_vHop = (foundChan != apChan);
        xSemaphoreGive(s_vMutex);

        // 2. Join it. This is the step that can move the access point.
        snprintf(msg, sizeof(msg), "Found it on channel %d, %d dBm. Joining...", foundChan, foundRssi);
        vPublish(VP_JOIN, VV_PENDING, msg, 0xFF, nullptr);

        s_vDiscReason = 0;
        WiFi.begin(s_vSsid, s_vPass);
        uint32_t t0 = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - t0 < WIFI_CONNECT_TIMEOUT_S * 1000UL)
            vTaskDelay(pdMS_TO_TICKS(200));

        if (WiFi.status() != WL_CONNECTED) {
            const uint8_t why = s_vDiscReason;
            if (why == WIFI_REASON_AUTH_FAIL || why == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT ||
                why == WIFI_REASON_HANDSHAKE_TIMEOUT)
                snprintf(msg, sizeof(msg), "\"%s\" refused the password.", s_vSsid);
            else if (why == WIFI_REASON_NO_AP_FOUND)
                snprintf(msg, sizeof(msg), "\"%s\" stopped answering during the join.", s_vSsid);
            else
                snprintf(msg, sizeof(msg), "Could not join \"%s\" in %ds (radio reason %u).",
                         s_vSsid, WIFI_CONNECT_TIMEOUT_S, why);
            WiFi.disconnect(false, true);
            vPublish(VP_DONE, VV_BAD, msg, VV_SKIPPED,
                     "Not tested: the token test needs the network first.");
            s_vBusy = false;
            continue;
        }

        snprintf(msg, sizeof(msg), "Joined \"%s\" -- %d dBm, channel %d, address %s.",
                 s_vSsid, (int)WiFi.RSSI(), WiFi.channel(), WiFi.localIP().toString().c_str());
        vPublish(VP_PROBE, VV_OK, msg, 0xFF, nullptr);

        // 3. The token. An empty one is the reconnect case, where the stored
        // blob is being kept and there is no plaintext to test.
        if (s_vToken_[0] == '\0') {
            vPublish(VP_DONE, 0xFF, nullptr, VV_SKIPPED,
                     "Not tested: the stored token is being kept, and it cannot be read without the PIN.");
        } else {
            vPublish(VP_PROBE, 0xFF, nullptr, VV_PENDING, "Asking Anthropic...");
            UsageData u{};
            u.ok = false;
            fetchUsage(s_vToken_, u);
            verdictFromFetch(u);
        }

        // The station stays joined on purpose. Dropping it would move the
        // access point back a second time and drop the phone a second time,
        // for no gain: nothing else needs the radio until the reboot.
        s_vBusy = false;
    }
}

static void verifyBegin() {
    if (s_vTask) return;
    s_vMutex = xSemaphoreCreateMutex();
    WiFi.onEvent(onStaDisconnected, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
    xTaskCreatePinnedToCore(verifyTask, "verify", VERIFY_STACK, nullptr,
                            VERIFY_PRIO, &s_vTask, VERIFY_CORE);
}

static void handleRoot() {
    webServer.send(200, "text/html", FPSTR(SETUP_HTML));
}

static void handleProvision() {
    String ssid       = webServer.arg("ssid");
    String wifipass   = webServer.arg("wifipass");
    String token      = webServer.arg("token");
    String pin        = webServer.arg("pin");
    String pollStr    = webServer.arg("poll_sec");
    String nameStr    = webServer.arg("device_name");

    // Device-side PIN entry is exactly 4 digits (enterPin in main.cpp) — anything
    // else would encrypt a token that can never be unlocked.
    bool pinOk = pin.length() == 4;
    for (size_t i = 0; pinOk && i < 4; i++) pinOk = isDigit(pin[i]);

    // Reconfigure mode: token + PIN both empty means "keep the stored blob".
    bool keepBlob = s_reconfig && token.isEmpty() && pin.isEmpty();
    if (ssid.isEmpty() || (!keepBlob && (token.isEmpty() || !pinOk))) {
        webServer.send(400, "text/plain", s_reconfig
            ? "SSID is required. To replace the token, fill in both token and a 4-digit PIN; leave both empty to keep the stored one."
            : "Missing fields, or PIN is not exactly 4 digits.");
        return;
    }

    EncryptedBlob blob;
    if (!keepBlob && !encryptToken(token.c_str(), pin.c_str(), blob)) {
        webServer.send(500, "text/plain", "Encryption failed.");
        return;
    }

    prefs.begin(NVS_NAMESPACE, false);
    prefs.putString("ssid", ssid);
    prefs.putString("wifipass", wifipass);
    if (!keepBlob) prefs.putBytes("blob", &blob, sizeof(blob));
    if (!s_reconfig) {
        // First-run setup records the preferences too; the reconfigure portal
        // hides that section and leaves them untouched.
        int pollSec = pollStr.isEmpty() ? DEFAULT_POLL_SEC : constrain(pollStr.toInt(), MIN_POLL_SEC, MAX_POLL_SEC);
        // No brightness written: the old 0-3 `brightness` key is ignored by
        // settings.cpp, and the live one (`bright5`) belongs to the on-device
        // control, where you can see the screen you are setting.
        if (nameStr.isEmpty()) nameStr = "Usage-Chan";
        prefs.putInt("poll_sec", pollSec);
        prefs.putString("dev_name", nameStr);
    }
    prefs.putBool("provisioned", true);
    prefs.end();

    webServer.send(200, "text/plain", "OK");
    delay(1500);
    ESP.restart();
}

// Starts a test and returns straight away. Nothing is written to NVS here --
// this handler only parks what was typed in RAM and wakes the worker, so a
// test that goes wrong costs nothing and can simply be run again.
static void handleVerify() {
    verifyBegin();   // idempotent; the mutex has to exist before vPublish
    if (s_vBusy) { webServer.send(409, "text/plain", "A test is already running."); return; }

    String ssid  = webServer.arg("ssid");
    String pass  = webServer.arg("wifipass");
    String token = webServer.arg("token");
    if (ssid.isEmpty()) { webServer.send(400, "text/plain", "SSID is required."); return; }

    strlcpy(s_vSsid,   ssid.c_str(),  sizeof(s_vSsid));
    strlcpy(s_vPass,   pass.c_str(),  sizeof(s_vPass));
    strlcpy(s_vToken_, token.c_str(), sizeof(s_vToken_));

    vPublish(VP_SCAN, VV_PENDING, "Starting...", VV_PENDING, "Waiting for the network.");
    xSemaphoreTake(s_vMutex, portMAX_DELAY);
    s_vHop = false;
    xSemaphoreGive(s_vMutex);

    xTaskNotifyGive(s_vTask);
    webServer.send(200, "text/plain", "started");
}

// JSON small enough to build by hand. The page asks for this once a second and
// keeps asking through failures, because the join it is reporting on is the
// thing most likely to have knocked the asker off the air for a moment.
static void handleVerifyStatus() {
    char body[512];
    if (!s_vMutex) { webServer.send(200, "application/json", "{\"phase\":0,\"busy\":false}"); return; }
    xSemaphoreTake(s_vMutex, portMAX_DELAY);
    // Quotes and backslashes are the only JSON-hostile characters that can
    // reach these strings, and both come from an SSID the user typed.
    auto esc = [](const char* in, char* out, size_t n) {
        size_t o = 0;
        for (const char* p = in; *p && o + 2 < n; p++) {
            if (*p == '"' || *p == '\\') out[o++] = '\\';
            out[o++] = *p;
        }
        out[o] = '\0';
    };
    char w[160], t[200];
    esc(s_vWifiMsg, w, sizeof(w));
    esc(s_vTokenMsg, t, sizeof(t));
    snprintf(body, sizeof(body),
             "{\"phase\":%u,\"busy\":%s,\"hop\":%s,\"wifi\":%u,\"token\":%u,"
             "\"wifiMsg\":\"%s\",\"tokenMsg\":\"%s\"}",
             s_vPhase, s_vBusy ? "true" : "false", s_vHop ? "true" : "false",
             s_vWifi, s_vToken, w, t);
    xSemaphoreGive(s_vMutex);
    webServer.send(200, "application/json", body);
}

static void handlePortalInfo() {
    webServer.send(200, "application/json",
                   s_reconfig ? "{\"reconfig\":true}" : "{\"reconfig\":false}");
}

static void handleNotFound() {
    webServer.sendHeader("Location", "http://192.168.4.1/", true);
    webServer.send(302, "text/plain", "");
}

void runProvisioningPortal(const char* apName, const char* apPass, bool reconfigure) {
    s_reconfig = reconfigure;
    // AP+STA, so the portal can test the credentials it is being given without
    // the person having to leave the page. The station stays idle until a test
    // asks for it -- and on the reconfigure path it arrives here mid-retry
    // against a network that just failed, which would fight the test, so the
    // stored attempt is dropped and auto-reconnect turned off first.
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(false, true);
    WiFi.mode(WIFI_AP_STA);
    WiFi.softAP(apName, apPass);
    delay(100);

    dnsServer.start(DNS_PORT, "*", WiFi.softAPIP());

    verifyBegin();

    webServer.on("/", HTTP_GET, handleRoot);
    webServer.on("/provision", HTTP_POST, handleProvision);
    webServer.on("/verify", HTTP_POST, handleVerify);
    webServer.on("/verify-status", HTTP_GET, handleVerifyStatus);
    webServer.on("/portal-info", HTTP_GET, handlePortalInfo);
    webServer.onNotFound(handleNotFound);
    webServer.begin();

    uiSetupScreen(apName, apPass, reconfigure);

    while (true) {
        dnsServer.processNextRequest();
        webServer.handleClient();
        delay(2);
    }
}
