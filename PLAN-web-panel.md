# Porting the LAN settings panel

*Written before the code, so the reasoning stays fixed while I build. Where implementation proved the plan wrong, the plan is amended in place and the amendment says so.*

## What this is

A PIN-gated control panel served over the home WiFi at `http://<devicename>.local` or the device's IP. It comes from claude-usage-stick's `panel.cpp` / `panel_html.h` (MIT, © 2026 oauramos), which this project dropped when it reduced to the single-screen path.

The reason to do it now is one feature: **replacing the stored API token without a factory reset**. A `claude setup-token` token lasts a year. Without this the device dies in a year with no recourse but a reflash. Everything else the panel carries is worth having, and none of it is worth the port on its own.

## What I am porting

From upstream's `panel.cpp`, in the order they matter:

| Endpoint | What it does |
|---|---|
| `POST /api/login` | PIN in, session cookie out. Also unlocks the device if it is sitting on the PIN screen |
| `POST /api/token` | Replace the stored token. Re-encrypts, swaps live, probes the API for a verdict |
| `GET /api/state` | Everything the page renders: usage, device facts, current settings |
| `POST /api/settings` | Brightness, refresh interval, timezone, device name, screen flip |
| `POST /api/refresh` | Pull the next poll forward |
| `GET /api/wifi/scan`, `POST /api/wifi` | Switch networks; reboots |
| `POST /api/reset` | Factory reset, armed by typing `ERASE` |
| `POST /api/logout` | Drop the session |

Plus mDNS, so `http://<devicename>.local` resolves, and the single-threaded handler contract that makes all of it safe on one Arduino task.

The page itself is ported from upstream's `web/panel/panel.html` — its CSS, its serialized-fetch queue, its login overlay, its toast helper. I kept the shape and threw out the cards that describe hardware this project does not have.

## What I am cutting, and why

**The carousel card.** `ui_mode`, `dwell_s`, `scr_mask`, `mdl_mask` — four settings for screens that do not exist here. `settings.h` still declares the fields (attribution.md explains why: a clean diff against upstream costs a few bytes of NVS), but nothing reads them, so a control for them would be a control for nothing.

**The 7-day history chart** and `GET /api/history`. There is no `history.cpp` in this project. The week strip is parked in `plan.md` as too fragile to build accidentally, and porting the chart would build the back half of it accidentally.

**The Anthropic news list** and `GET /api/news`. No `news.cpp` here, and the feed fetch is a second network path this project has not decided it wants.

**The model mascot row** and the Clawd bitmap. `g_models` does not exist; service status is an open stub with its own design waiting in `design-decisions.md`, and faking four green mascots from nothing would be a new lie on a list that already has enough.

**`PANEL_DEBUG` / seed-history.** Debug route for the chart I am not porting.

**The `DUST_UI` ifdef.** This project has one board. `config.h` already says so.

**`codename: "Dust"`.** That is upstream's release name, not ours.

## How the token replacement path works, end to end

This is the part that has to be right, so it gets the most room.

1. The page collects a new token and the 4-digit PIN. Both go in one JSON POST to `/api/token`. A valid session cookie is required *and* is not sufficient — the PIN is asked for again, because a borrowed cookie must not be able to rotate the token.
2. The handler rejects a token shorter than 10 or longer than 255 characters (`g_token` is 256 with the terminator; `EncryptedBlob.ciphertext` is 512, so the token is not the binding limit — `g_token` is) and a PIN that is not exactly four digits.
3. It re-authenticates by decrypting the *current* blob with the submitted PIN. The PIN is stored nowhere, so a successful GCM tag check is the only oracle that the PIN is right. The decrypted plaintext is thrown away immediately.
4. A wrong PIN here counts against the same web throttle as a failed login, returns 403, and changes nothing.
5. `encryptToken(newToken, pin, blob)` produces a fresh blob: new random IV, salt re-read from the chip MAC, 10 000-round KDF. The PIN buffer is zeroed the moment encryption returns.
6. The new blob is written to NVS under `"blob"` and copied into `g_settings.blob`. **The persistent state changes here and only here.** If the probe later fails, the new token is still the stored one — which is correct, because the user asked for this token, and a device holding a token it was told to stop using is worse than one holding a token that does not work.
7. The live swap is deferred, not done in the handler. See the next section for why.
8. Once the swap lands, the panel queues a refresh through the existing fetcher. The page watches the fetch attempt counter in `/api/state`, and when it moves it reports the verdict: verified, or the fetcher's own error string (`auth_failed`, `no_usage_h_200`, and so on — the same strings the dashboard shows).

### Why the probe is not inline, and what I did instead

Upstream probes inline: `fetchUsage(g_token, g_usage)` straight from the handler, with a comment sanctioning it because "the user asked for a verdict". That is safe upstream because upstream fetches on the loop task too.

It is not safe here. This project moved fetching to a worker pinned to core 0 precisely so the render loop never blocks — `fetcher.h` spends a paragraph on it. An inline probe would (a) freeze touch and the spinner for up to 15 seconds, undoing that work, and (b) run a second TLS session concurrently with the worker's, both reading `g_token`, both writing `g_usage`, with nothing holding the mutex.

So the handler does not touch `g_token` at all. It stashes the new plaintext in a pending buffer, raises `PANEL_ACT_TOKEN`, and returns `202` immediately with the current attempt count. `loop()` drains the action, and — only when `fetcherBusy()` is false, which is the only time the worker is not reading `g_token` — copies the pending buffer into `g_token`, zeroes the pending buffer, and calls `requestRefresh()`. If the worker is mid-fetch the action stays raised and is retried on the next pass, which costs at most one fetch's duration.

The page polls `/api/state` until `fetch_attempts` exceeds the number it was handed, then reads `usage.ok` and `usage.error`. That is a slower verdict than upstream's — a few seconds rather than one — and it is the same verdict, arrived at through the one code path this device already trusts.

I made this call without him. The alternative was upstream's inline probe, which is fifteen fewer lines and reuses nothing. I rejected it because it reintroduces exactly the blocking that `fetcher.cpp` exists to remove, and because a data race on a decrypted API token is not a thing to leave in for tidiness.

## The handler contract, inherited and kept

Upstream's rules, which I am keeping verbatim in the header of `panel.cpp` because they are load-bearing:

1. Handlers run inside `handleClient()`, in whatever stack frame called `panelService()`. They never draw to the LCD and never call `panelService()` again.
2. Fast work — NVS writes, `halSetBrightness`, crypto — is fine inline. Tens of milliseconds.
3. Slow or control-flow-destructive work is deferred through action flags and drained by `loop()`: refresh, token swap, screen flip, reboot, factory reset. Reboot and reset wait ~400 ms so the HTTP response flushes before the device goes away.
4. A web unlock is a flag plus a token handoff. The screen transition happens when the boot phase's stack unwinds, never from inside a handler.

Upstream had a fourth exception sanctioning the inline probe. I removed it, because I removed the inline probe.

## Timezone — retiring a stub

`plan.md` lists reset times shown as durations as a stub, and the open question "how does a timezone get onto the device?" has been sitting unanswered between Track A and the panel.

The machinery is all there already and none of it needs changing:

- `Settings.tzMin` is minutes east of UTC, `-840..840`, stored as i32 under `tz_min`.
- `Settings.tzSet` is the u8 flag under `tz_set` that this project added, and `settings.h` says exactly why: `tzMin` defaults to 0, which is a real offset (UTC), so it cannot double as a marker for "unknown".
- `settingsApplyTZ(tzMin)` sets the process `TZ`, inverting the POSIX sign so callers think in normal GMT± terms.
- `uiSetTimezoneKnown(bool)` gates the wall clock in `ui.cpp`.

So the panel's timezone control does four things in order: constrain, `settingsApplyTZ`, persist `tz_min`, then persist `tz_set = 1` and call `uiSetTimezoneKnown(true)`. Setting the zone from the panel is what flips the gate, and from then on the device draws wall clocks instead of durations.

`main.cpp` already calls `settingsApplyTZ(g_settings.tzMin)` at boot and `uiSetTimezoneKnown(g_settings.tzSet != 0)` before that, so a device that has been given a zone keeps it across reboots with no further change.

**AMENDED 2026-09-21 — the fixed offset was the wrong call, and is replaced.**

What I originally wrote: `settingsApplyTZ` builds a fixed `GMT±H:MM` string with no daylight rules, and it lives in vendored `settings.cpp`, which `docs/attribution.md` says is kept minimally diverged on purpose. So I took the fixed offset and put a line on the page saying to change it when the clocks do.

That traded a clock that is wrong half the year against a tidy diff, and the tidy diff is not worth it. A desk object whose whole job is telling you when a window resets cannot be an hour out from March to November and call that a rendering detail. The owner came back on it; he is right, and the rest of this section is what replaced it.

**The device now stores a POSIX TZ rule string.** `Settings` gains `char tzRule[40]` under a new NVS key `tz_rule`, holding something like `PST8PDT,M3.2.0,M11.1.0`. newlib evaluates a rule per timestamp inside `localtime_r`, so the changeover happens by itself, forever, with no network call and no second write to flash. `settingsApplyTZRule()` sets it verbatim after validating the character set; `settingsApplyTimezone(const Settings&)` is the single entry point callers use.

**Which wins when both are set: the rule, always.** `tzMin` is kept and still written, so a device that gets downgraded to firmware without rule support still has a usable zone, and so a device provisioned by the captive portal still works. But a stored rule is preferred whenever it parses, because an offset is right half the year in any zone that observes daylight saving and there is no version of "right half the year" a clock should be. A stored rule that fails validation on load is dropped rather than handed to `setenv`, and the offset takes over.

**The browser picks the zone.** The page reads `Intl.DateTimeFormat().resolvedOptions().timeZone`, gets `America/Los_Angeles`, and preselects it, so the owner confirms instead of hunting. Below that is the full list of zones we have rules for, and below that the old fixed-offset list at 15-minute steps (which is what it takes to reach `+5:45` and `+12:45`) for anywhere outside the table. Nothing is a dead end: an unknown zone is still one selection away from a correct fixed offset.

**The rules are generated and verified, not typed.** `tools/tzrules.py` reads the POSIX footer out of each zone's system IANA zoneinfo file and writes the table into `panel.html` between markers. Then it proves each one: it compares the wall clock the rule produces against the wall clock the IANA database produces, every six hours from 2028 to 2031, which crosses six changeovers in both hemispheres. `--check` verifies without writing. 81 zones, 39 of which observe daylight saving.

Three things the verification caught that I would otherwise have shipped:

1. **Angle-bracket zone names.** The tz database writes some abbreviations as `<-03>`. Nothing on the device or the panel ever displays an abbreviation — only hours, minutes and a weekday — so the generator rewrites them to plain letters, and the verification then runs against the rewritten string. That removes the one corner of the POSIX grammar where newlib support was worth not depending on.

2. **`America/Vancouver` really is `MST7` now, and I nearly "fixed" it.** Its footer reads `MST7` and Edmonton's reads `CST6`, which looked like corruption — Vancouver is Pacific, not Mountain. I substituted Los Angeles' rule, and the verifier failed it at the November boundary. Checking against an independently installed `tzdata` 2026.4 showed the footers are right: British Columbia and Alberta have moved to permanent standard offset, so Vancouver is `-7` year round with no changeover. My substitution was the bug and it is reverted. The general lesson is now in the script's comments: **a POSIX footer describes only the period after the file's last transition**, which is why verification runs from 2028 rather than from today.

3. **`Africa/Casablanca` is left out entirely.** Morocco suspends DST for Ramadan, which moves about eleven days a year. A POSIX string carries exactly two changeovers on a fixed weekday pattern and cannot express that. Handing it a rule that is right most of the year is worse than leaving it off the list, so it falls through to manual selection. `UNEXPRESSIBLE` in the script records the zone and the reason.

**The C path is verified too, separately.** `setenv` → `tzset` → `localtime_r`, plus the offset arithmetic `panel.cpp` does, compiled natively and made to scan 2027 an hour at a time printing every changeover it finds. Los Angeles and New York flip on 14 March and 7 November, London and Berlin on 28 March and 31 October, Sydney on 3 October and 4 April, Auckland on 26 September and 4 April, Kolkata never. All correct, including the zones whose local date differs from the UTC date, which is what exercises the day-correction branch. The honest caveat: that is macOS libc, not newlib. The `Mm.w.d/h` grammar is POSIX and ESP-IDF documents supporting it, but the only real proof is the device.

**A device with a rule but no clock needs nothing extra.** This was worth checking rather than assuming. A POSIX rule is a function evaluated per timestamp, not an offset captured at the moment it is applied, so applying it before NTP answers costs nothing — which is why `main.cpp` still applies it right after `clockBegin()`. And `ui.cpp`'s `fmtReset()` already refuses to render any wall clock while `time(nullptr)` is below its sane-epoch floor, independently of the timezone gate. So the two failure modes are already separated: no clock means no wall clock at all, and no zone means durations. Nothing was added for this.

**Proof it is working, on the page.** `/api/state` reports `tz_offset_min` and `tz_dst`, computed by subtracting the same instant rendered as UTC from the same instant rendered local — newlib here does not carry `tm_gmtoff`. The panel shows "Device clock is on GMT-7:00, daylight saving in effect." A rule you cannot see working is a promise about next March; that line makes it a fact about now.

## Security

This endpoint holds an API token and a factory reset, so this section is longer than it looks like it needs to be.

**Kept from upstream, unchanged, because it is already right:**

- Sessions are 128-bit random ids in RAM only. A reboot logs everyone out. Four slots, stalest evicted.
- Cookies are `HttpOnly; SameSite=Strict; Path=/`, and every state-changing POST must carry `Content-Type: application/json`. A cross-origin HTML form can produce neither, and a cross-origin `fetch` with that content type triggers a preflight the device does not answer. That is the whole CSRF story and it holds.
- The web login throttle is RAM-only and separate from the device's. Five failures start a backoff that doubles to a 300-second ceiling. **Web failures never wipe the device.** The ten-attempt credential wipe in `main.cpp` stays exclusive to the touchscreen, because otherwise anyone on the LAN could destroy the device's credentials by guessing badly on purpose. This is the single most important line in the port and I have not touched it.
- The stored token is write-only. There is no endpoint that reads it back, and `/api/state` does not include it.
- Every guess pays the 10 000-round KDF whether or not it is throttled.

**What I changed or added:**

- **Nothing logs the token.** Upstream did not either; I checked every `Serial.printf` I wrote and there is no token, no PIN, and no decrypted plaintext in any of them.
- **`Cache-Control: no-store` on every API response.** Upstream sent no cache headers on `/api/*`. A shared browser holding a cached `/api/state` is a small leak, and the fix is one line.
- **`X-Frame-Options: DENY` and `X-Content-Type-Options: nosniff` on the page.** This panel has an "erase everything" button on it. Clickjacking from a page on the same LAN is not exotic, and framing is not something this page ever needs.
- **The pending-token buffer is zeroed after the swap**, not left sitting in RAM as a second copy of the plaintext.

**What I am not fixing, and the user should know:**

- **It is plain HTTP.** The PIN and the token cross the LAN in cleartext. TLS on the device means either a self-signed certificate — a browser warning on every visit, which trains the wrong reflex — or a real certificate for a `.local` name, which is not a thing. This is a home network and the threat model is a housemate, not a nation state, but it is a real limitation and it is stated on the page rather than buried here.
- **Session ids are compared with `memcmp`**, which is not constant-time. Against 128 random bits over a LAN, the timing channel is not the weak link.

## What still has to happen in `main.cpp`, and where

I am told not to touch the blocking boot wait loops or `provision.cpp`, because a second agent is reworking the setup screens in those files tonight and the owner wires the pump himself at merge. So `loop()` gets the pump and the action drain, and everything else is written down here.

**Placed by me:**

- `#include "panel.h"` with the other includes.
- `panelBegin(host)` in `setup()`, immediately after the NTP wait block and before `apiDumpOverageCapture()`. Not inside any wait loop.
- `panelService()` plus the action drain at the top of `loop()`, right after `halUpdate()`.

**Left for him, each one a single call inside a loop I must not edit:**

1. **`enterPin()`**, in the `while (n < 4)` loop, next to `halUpdate()`:
   ```c
   panelService();
   if (panelUnlockPending()) return;   // web login already filled g_token
   ```
   `enterPin` returns `void` here, so this needs a `bool` return like upstream's, or a flag the caller checks. Upstream returns `false` on a web unlock and `unlockPhase` treats that as success.

2. **The lockout countdown** in `unlockPhase()`, the `for (int s = lockSec; s > 0; s--)` loop. Upstream slices its one-second `delay(1000)` into fifty 20 ms slices and pumps in each, so the panel stays reachable through an hour-long lockout. That is deliberate: the device lockout governs the touchscreen only, and the web login keeps its own separate throttle.

3. **`connectWiFi()`**, in the `while (WiFi.status() != WL_CONNECTED)` loop. Moot until the boot order changes — see below — but it is where the call goes.

4. **The NTP wait** in `setup()`, the `for (int i = 0; i < 30 && !clockValid(); i++)` loop. This one is already after WiFi, so the panel is live and a visitor gets a dead socket for three seconds without it.

**And one reorder, which is the reason web unlock does not work yet.**

This project's `setup()` runs `unlockPhase()` *before* `connectWiFi()`. The panel cannot exist before WiFi, and the device is never locked after WiFi, so the headline feature — type the PIN in a browser instead of tapping the screen — is inert until the boot order changes.

Upstream hit this and reordered: on the board with a panel it connects WiFi first, then asks for the PIN, with the comment *"WiFi before the PIN on this board: the creds need no PIN, and the device's LAN address is already known (and shown) while it sits locked."* That reasoning transfers exactly. The WiFi credentials are stored unencrypted; only the token needs the PIN.

The reorder wanted in `setup()`:

```
settingsLoad → halSetBrightness → uiSetHeaderLabel → uiSetTimezoneKnown
→ WiFi.setHostname(host)      ← new, must precede WiFi.begin to land in the DHCP lease
→ connectWiFi                 ← moved up
→ clockBegin / settingsApplyTZ / NTP wait
→ panelBegin(host)            ← already placed, just moves with the block
→ unlockPhase                 ← moved down
→ apiDumpOverageCapture / fetcherBegin / requestRefresh
```

Everything on the web-unlock path is built and tested for compilation; it is `panelUnlockPending()` returning true into a `g_unlocked` that was already true. One reorder turns it on.

I also did not add `WiFi.setHostname()`, for the same merge reason. Without it mDNS still answers on `<devicename>.local` — `MDNS.begin()` does its own naming — but the DHCP lease shows up on the router as `espressif` rather than the device name.

## Flip, and an honesty note

`PANEL_ACT_FLIP` persists `flip` and calls `M5.Display.setRotation(flip ? 3 : 1)` from the action drain in `loop()`. `ui.cpp` has no rotation handling at all and I am not allowed to add any, so this rides on `pushSprite(0, 0)` honouring the display rotation and on M5Unified transforming touch coordinates to match.

Both are true as far as I can read the libraries and **neither is tested on hardware**, because I have no device. If the panel flips and the touch targets do not, that is where to look. Boot-time application is also missing: nothing calls `setRotation` during `setup()`, so a flipped device comes back upright after a reboot until one line is added after `halInit()`.

## Previewing without a device

The page lives at `web/panel/panel.html` and is the source of truth. `web/panel/build.py` gzips it into `src/panel_html.h` as a PROGMEM array, deterministically (mtime 0, level 9) with a content-derived ETag, and refuses to build if the page ever references an external font, script, style or image — the device serves this on a LAN that may have no internet.

`web/panel/preview.py` serves that same file on `localhost:8088` with every `/api/*` route faked, so the page can be opened in a desktop browser and clicked through. It reads `panel.html` from disk on every request, so it cannot drift from what gets flashed: there is one file, and both scripts read it.

## A charging accessor for the HAL

Added alongside the panel work, unrelated to it, and deliberately stopping short of drawing anything.

`hal.cpp` had `halBatPercent()` and no way to ask whether the device is on power. `halIsCharging()` fills that in, and returns an `int`, not a `bool`: **1** on power, **0** on the battery, **-1** when the PMIC would not say. That matches how `halBatPercent()` returns -1 for an unreadable gauge, and it exists because M5Unified's `isCharging()` returns `is_charging_t`, whose three values are `is_discharging = 0`, `is_charging = 1` and `charge_unknown = 2`. A `bool` cast reports "yes, on power" exactly when the answer is not known, so the wrapper switches on the enum instead of casting it.

**Nothing draws with it.** The battery readout on the status panel and the low-battery warning on the main view are both being designed elsewhere; this is the accessor those screens will call, and the UI half is not done.

## Cost

Reported in the handback, measured rather than estimated.
