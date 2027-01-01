/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 oauramos
 *
 * Vendored from claude-usage-stick (github.com/oauramos/claude-usage-stick).
 * Modified: the refresh-interval options were 30/60/120/300 with 60 selected,
 * which both contradicted DEFAULT_POLL_SEC and polled far harder than these
 * endpoints tolerate. The page no longer asks for an interval or a device
 * name; settings.cpp supplies the defaults. A saved form is replaced by what happens next on the device, and a dropped connection no
 * longer reports success. WiFi details moved to wifi_setup.cpp, so this page
 * is served on the home network, with the internet working.
 *
 * See docs/attribution.md.
 */
#include "provision.h"
#include "crypto.h"
#include "ui.h"
#include "hal.h"
#include "config.h"
#include "wifi_setup.h"
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>

static WebServer  webServer(80);
static Preferences prefs;
static bool       s_pageOpen = false;

static const char SETUP_HTML[] PROGMEM = R"rawhtml(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Usage-Chan setup</title>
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
  .hint{font-size:.75em;color:var(--dim);margin-top:4px}
  .cmd{display:block;font-family:ui-monospace,Menlo,monospace;font-size:1.15em;color:var(--text);
       background:var(--bg);border:1px solid var(--border);border-radius:8px;padding:8px 10px;margin:8px 0;
       -webkit-user-select:all;user-select:all}
  .err{color:var(--red);font-size:.9em;margin-top:4px}
  .err:empty{display:none}
  #top:not(:empty){border:1px solid var(--red);border-radius:8px;padding:8px 10px;margin:0 0 12px}
  [aria-invalid]{border-color:var(--red)!important;outline:1px solid var(--red)}
  button{margin-top:12px;width:100%;padding:10px;border:none;border-radius:8px;
         background:var(--accent);color:var(--bg);font-weight:700;font-size:1em;cursor:pointer}
  button:active{opacity:.8}
  button:disabled{opacity:.5;cursor:wait}
  #status{margin-top:8px;font-size:.9em;text-align:center;min-height:1.2em}
  .divider{border-top:1px solid var(--border);margin:12px 0 10px}
  .section-label{font-size:.75em;color:var(--dim);text-transform:uppercase;
                 letter-spacing:1px;margin-bottom:10px}
  #done ol{margin:0 0 14px;padding-left:22px}
  #done li{margin-bottom:10px;line-height:1.4}
  .footer{margin-top:14px;text-align:center;font-size:.75em;color:var(--dim)}
  .footer a{color:var(--cyan);text-decoration:none}
</style>
</head>
<body>
<div class="card">
  <h1>Connect your Claude account</h1>
  <div class="sub">Run this command in a terminal: <code class="cmd">claude setup-token</code>
    Then paste the result here.</div>

  <form id="f" novalidate>
    <div class="err" id="top" role="alert"></div>
    <div class="field">
      <label for="token">Token</label>
      <input id="token" name="token" type="password" required maxlength="400" aria-describedby="token-err"
             autocomplete="off" placeholder="sk-ant-oat01-...">
      <div class="err" id="token-err" role="alert"></div>
      <div class="hint">It lasts a year.</div>
    </div>
    <div class="field">
      <label for="pin">Choose a 4-digit PIN</label>
      <input id="pin" name="pin" type="text" required class="pin-input" aria-describedby="pin-err"
             pattern="[0-9]{4}" minlength="4" maxlength="4" inputmode="numeric"
             autocomplete="off" placeholder="····">
      <div class="err" id="pin-err" role="alert"></div>
      <div class="hint">The PIN encrypts your token on the device. You'll enter it each time the device restarts.
        The PIN itself is never saved, so if you forget it you'll need to set up again.</div>
    </div>

    <button type="submit" id="btn">Save token</button>
    <div id="status" role="status"></div>
  </form>

  <div id="done" hidden>
    <ol>
      <li>Wait a few seconds for the keypad to appear.</li>
      <li>Enter your 4-digit PIN on the device.</li>
      <li>It will show your Claude usage.</li>
      <li>You can close this page.</li>
    </ol>
  </div>
  <div class="footer">Based on
    <a href="https://github.com/oauramos/claude-usage-stick">claude-usage-stick</a> by @oauramos</div>
</div>

<script>
const $=i=>document.getElementById(i);
// Under the field it's about ('token' or 'pin'), or above the form if neither.
function bad(field,msg){
  $(field?field+'-err':'top').textContent=msg;
  if(field)$(field).setAttribute('aria-invalid','true');
}
function clearErrors(){
  for(const i of ['top','token-err','pin-err'])$(i).textContent='';
  for(const i of ['token','pin'])$(i).removeAttribute('aria-invalid');
}
function showFirst(){
  const f=document.querySelector('[aria-invalid]');
  if(f)f.focus();else scrollTo(0,0);
}
$('f').addEventListener('submit',async(e)=>{
  e.preventDefault();clearErrors();
  // A token copied from a terminal can carry line breaks.
  const tk=$('token'),btn=$('btn'),st=$('status');
  tk.value=tk.value.replace(/\s+/g,'');
  if(!tk.value)bad('token','Paste your token here.');
  if(!/^[0-9]{4}$/.test($('pin').value))bad('pin','The PIN has to be exactly 4 digits.');
  if(document.querySelector('[aria-invalid]')){showFirst();return;}
  btn.disabled=true;st.textContent='Encrypting and saving...';
  try{
    const r=await fetch('/provision',{method:'POST',
      headers:{'Content-Type':'application/x-www-form-urlencoded'},
      body:new URLSearchParams(new FormData(e.target))});
    if(r.ok){showDone();return;}
    // The device names the field first, as in "pin:The PIN has to be..."
    const m=(await r.text()).match(/^(?:(token|pin):)?([^]*)$/);
    bad(m[1],m[2]);
  }catch(x){
    // The answer never arrived, so it may or may not have saved. Keep the form.
    bad('','Lost the connection to the device. If its screen asks for your PIN, setup worked. If not, save again.');
  }
  btn.disabled=false;st.textContent='';showFirst();
});
function showDone(){
  const h=document.querySelector('h1');
  document.getElementById('f').hidden=true;
  document.getElementById('done').hidden=false;
  h.textContent='Saved. Now look at the device';
  document.querySelector('.sub').textContent='It\'s restarting.';
  h.tabIndex=-1;h.style.outline='none';h.focus();
  scrollTo(0,0);
}
</script>
</body>
</html>)rawhtml";

static void handleRoot() {
    // A phone still on the setup network may ask for this by itself. Only a
    // visit over the home network means someone has found the address.
    if (webServer.client().localIP() == WiFi.localIP()) s_pageOpen = true;
    webServer.send(200, "text/html", FPSTR(SETUP_HTML));
}

static void handleProvision() {
    String token      = webServer.arg("token");
    String pin        = webServer.arg("pin");

    // Device-side PIN entry is exactly 4 digits (enterPin in main.cpp) — anything
    // else would encrypt a token that can never be unlocked.
    bool pinOk = pin.length() == 4;
    for (size_t i = 0; pinOk && i < 4; i++) pinOk = isDigit(pin[i]);

    if (token.isEmpty() || token.length() > 255) {
        webServer.send(400, "text/plain", "token:That doesn't look like a token. Copy it again and paste the whole thing.");
        return;
    }
    if (!pinOk) {
        webServer.send(400, "text/plain", "pin:The PIN has to be exactly 4 digits.");
        return;
    }

    EncryptedBlob blob;
    if (!encryptToken(token.c_str(), pin.c_str(), blob)) {
        webServer.send(500, "text/plain", "The device couldn't encrypt the token, so nothing was saved. Try again.");
        return;
    }

    prefs.begin(NVS_NAMESPACE, false);
    prefs.putBytes("blob", &blob, sizeof(blob));
    prefs.putBool("provisioned", true);
    prefs.end();

    webServer.send(200, "text/plain", "OK");
    delay(1500);
    ESP.restart();
}

static void handleNotFound() {
    webServer.send(404, "text/plain", "Not found");
}

void runTokenPortal() {
    const bool named = MDNS.begin(DEVICE_HOST);
    if (named) MDNS.addService("http", "tcp", 80);
    const String ip = WiFi.localIP().toString();
    const String host = named ? String(DEVICE_HOST ".local") : ip;

    webServer.on("/", HTTP_GET, handleRoot);
    webServer.on("/provision", HTTP_POST, handleProvision);
    webServer.onNotFound(handleNotFound);
    webServer.begin();
    uiSetupAddress(host.c_str(), ip.c_str());

    // The phone may still be reading the last page of step 1. Leave the setup
    // network up until it goes, or for a minute.
    const uint32_t startMs = millis();
    bool apUp = true, shownWaiting = false;
    while (true) {
        halAnswerUsb();
        webServer.handleClient();
        const uint32_t up = millis() - startMs;
        if (apUp && (up > 60000 || (up > 3000 && WiFi.softAPgetStationNum() == 0))) {
            apUp = false;
            wifiSetupEnd();
        }
        if (s_pageOpen && !shownWaiting) {
            shownWaiting = true;
            uiSetupWaiting(host.c_str());
        }
        delay(2);
    }
}
