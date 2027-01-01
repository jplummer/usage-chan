# Setup screens — plan

Written before the code, so the reasoning stays put while the build happens. Scope is every screen a person sees while setting this device up: `uiSetupScreen`, `uiConnecting`, `uiBootProgress`, the lockout and error interstitials, and the provisioning portal HTML in `src/provision.cpp`. Track B of Phase 1.5 in `plan.md`.

## What is wrong today

The setup screen shows an SSID and an 8-character password in 18pt bold, then an IP address. Every one of those is a thing you read off a 320x240 panel and type into a phone. Joining that network takes the phone off the internet, and nothing anywhere says so, which is why `plan.md` calls that the worst moment in the flow: you arrive at the portal, it asks for a token, and the page that issues the token is now unreachable.

The portal itself still says it is claude-usage-stick, in the `<title>`, the `<h1>` and the footer. It offers a brightness choice that writes the NVS key `brightness`, which `settings.cpp` documents as the old schema and ignores — the live key is `bright5`. And it defaults the device name to "Claude Monitor", which `slugifyHostname` then special-cases into the hostname `claude-usage-stick`.

## What I am changing

### 1. The setup screen becomes two QR codes

`LGFXBase::qrcode(const char*, int32_t x, int32_t y, int32_t w, uint8_t version, bool margin)` — signature read from `.pio/libdeps/stackchan/M5GFX/src/lgfx/v1/LGFXBase.hpp:920`, implementation at `LGFXBase.cpp:2683`. It is a member of `LGFXBase`, so it works on the PSRAM sprite. It fills the `w × w` box white and draws black modules, growing the version until the string fits.

Left code carries `WIFI:T:WPA;S:<apName>;P:<apPass>;;`. iOS and Android camera apps join a network from that. Right code carries `http://192.168.4.1`.

Geometry, worked out rather than guessed:

- The WiFi string is 40 bytes for our credentials (`UsageChan-` + 4 hex, 8-character password). Version 3 at ECC-L holds 53 bytes, so it is 29 modules across. Version 2 holds 32 and will not do.
- `http://192.168.4.1` is 18 bytes. Version 1 holds 17, so it is version 2, 25 modules.
- I pass those versions explicitly rather than letting the loop start at 1. It pins the module count, so the drawn size is a number I can lay out against instead of a thing that changes if a string changes. The loop still grows from there if a string ever gets longer.
- `w = 88` gives both codes a module thickness of 3. The 29-module code lands at 87px with a 0px internal offset; the 25-module code lands at 75px with a 6px offset.
- `margin = false`. Passing `margin = true` makes the library shrink the modules to fit a quiet zone inside `w`, which would take thickness down to 2. Instead I fill a white 112×112 rect myself and draw the code inset 12px, so the quiet zone is 4 modules on the tight code and 6 on the other, which is what the spec asks for.

Layout, 320×240:

```
 y=4    SETUP / RECONNECT WIFI            accent
 y=24   Copy your Claude token first.     warn      first run only
 y=42   This network has no internet.     dim       first run only
 y=24   Your token and PIN are kept.      dim       reconfigure only, one line at y=33
 y=64   1  join this wifi    2  then open dim
 y=84   two 112x112 white boxes at x=28 and x=180, QR inset 12px
 y=198  UsageChan-A3F2       http://192.168.4.1     accent
 y=216  K7M2QRST                                    text
```

Every string is measured against the device's own glyph data, not estimated: widest is 187px ("Copy your Claude token first.") in a 320px screen, and the widest thing under a 112px box is the URL at 120px, which overhangs 4px each side into a 40px gutter. Box centres are 84 and 236, symmetric about 160.

The SSID and password stay on screen in Font2. The QR is the path for a phone with a camera; the text is the path for everything else. They no longer need 18pt bold, because the large type existed to be read and typed, and that step is what the QR deletes.

**The token warning goes on the device screen too**, not just the portal. `plan.md` only asks for it in the portal, but the portal is on the far side of the network switch — by the time you read it there you are already offline. The screen is the only surface that can warn you before you join. It stays the portal's first line as well, for the person who gets there from a laptop that never left the internet, or who comes back later.

**Both codes are on screen at once**, rather than the portal code appearing once a phone has joined. The device can see `WiFi.softAPgetStationNum()`, but acting on it means polling inside `runProvisioningPortal`'s service loop, and that loop is off limits — another agent is putting a service pump in it and the owner is wiring that at merge. Numbering the two codes 1 and 2 costs nothing and keeps me out of that loop. If the sequenced version turns out to be worth it, it is a small change on top of this one once the pump lands.

### 2. The portal

- First line of the card, above everything: one sentence saying to copy the token before joining this network. Kept as a styled callout so it is not read as body text.
- `<title>` and `<h1>` become Usage-Chan. Footer becomes "Based on claude-usage-stick by @oauramos" with the link kept. The claim changes; the credit does not.
- The brightness field goes. Not honoured. Two reasons: the plan's own on-device/web split lists brightness under the on-device menu, and the device already has a live five-dot brightness control you adjust while looking at the screen. Choosing a brightness in a web form before you have ever seen the panel is guessing. The dead `prefs.putInt("brightness", ...)` write goes with it. Refresh interval takes the full row width.
- Device name default and placeholder become "Usage-Chan". Side effect worth having: `slugifyHostname` special-cases the old default into the hostname `claude-usage-stick`, and a default of "Usage-Chan" slugs to `usage-chan` and never reaches that branch. The uppercased name also matches `ui.cpp`'s own `USAGE-CHAN` default header.
- `docs/attribution.md` currently says the portal "still serves upstream's setup page, still credited to @oauramos in its footer, which is correct — that page is his work." That stops being true with this change, so the file is corrected in the same pass. Facts have one owner.

### 3. The simulator

`docs/sim/screens.js` is a line-for-line port of `src/ui.cpp` and both change together. That needs a `qrcode()` in `docs/sim/lgfx.js`.

**The sim's QR is geometry-exact and pattern-fake.** It transcribes `LGFXBase::qrcode`'s own drawing loop — the version-growing rule, the capacity table, `thickness`, `lineLength`, `offset`, the white fills — so the box, the module count, the module size and the placement are the numbers the panel will draw. What it does not do is encode the string: the modules come from finder patterns plus a deterministic hash of the string, so it reads as a QR code and is not one.

The alternative was porting `lgfx_qrcode.c`, 892 lines of Reed-Solomon, mask scoring and format bits, into JavaScript. Versions 1 to 4 at ECC-L are all single-block, so it is maybe 250 lines rather than 892, and it would let the owner scan his laptop screen and test the payload without flashing. I decided against it: a subtly wrong encoder produces a sim that disagrees with the device in a way nobody can see, which is worse than a stub that says what it is. Checking that the payload actually scans is a device check, or a paste into any QR generator. If the sim ever needs to be scannable, the note in `lgfx.js` says what it would take.

This is the one place the sim is deliberately not pixel-exact, and it is called out in `lgfx.js`, in `screens.js`, and in `docs/sim/README.md`.

### 4. A page to look at them on

`lookfeel.html` shows the interstitials in a row of five small cells against a candidate face — good for judging type, too small to judge a layout with two QR codes in it. I add a `setup.html` that draws the whole setup path at 2x: boot, setup first-run, setup reconfigure, setup with an open network, connecting, lockout, error, with the AP name, password and progress editable. That is the page the owner opens to see this work.

## What I am not changing

- The blocking service loops in `provision.cpp` and `main.cpp`. Untouched, including the sequenced-QR idea that would need them.
- The dashboard, the smoke overlay, the menu, the control column.
- `uiConnecting`, `uiBootProgress`, `uiLockoutStatic`, `uiLockoutTick`, `uiError` — I read them looking for something plainly wrong and found nothing. They are terse, they fit, and the copy says what is happening. Changing them for the sake of having changed them is not an improvement.
- The PIN screen. Reworked yesterday, out of scope.
- `settings.cpp`'s `slugifyHostname` fallback to `claude-usage-stick`. It is a vendored file, Track C is likely in it, and changing the portal's default name stops that branch firing for new devices. Reported rather than edited.
- The portal's refresh-interval options. Already corrected upstream-of-me and documented in the file header.

## Questions I had to answer alone

**Should the portal's brightness field be honoured or dropped?** Dropped — see above. Honouring it is about six lines (five options, `putUChar("bright5", ...)`), so if the owner disagrees it is cheap to reverse.

**Should the device screen carry the token warning, when the plan only asks for it in the portal?** Yes. The portal is past the point where the warning helps.

**Both QR codes at once, or the portal one after the phone joins?** Both at once, because the sequenced version needs the forbidden loop.

**Is a fake QR pattern in the simulator acceptable, given that a disagreement between `screens.js` and `ui.cpp` is supposed to be a finding?** Yes, when it is declared. The disagreement rule exists so layout drift gets caught, and every number that decides layout agrees. The module bits decide nothing about the design and cannot be checked in a browser anyway.

**Does the setup screen still need the SSID and password in text?** Yes. Not every camera reads WiFi QR codes, and a code that fails to scan with no fallback leaves you stranded with no way in.

## Second pass: the portal verifies what you typed

Added to the brief after the first pass was built. The owner's words: *"I'd like to check the token and confirm or deny it without leaving where it's entered; that's polite."* Today `handleProvision()` stores whatever it is given, says OK and reboots, so a wrong WiFi password or a dead token is discovered after that reboot, on a different screen, with the form gone.

### Is AP+STA sound on this hardware?

I worked this through before building, because the answer decides the shape.

The ESP32-S3 has one 2.4 GHz radio and one MAC that time-slices between the station and the access point. They cannot be on different channels. Espressif's own driver documentation says it plainly: in AP+STA the softAP's channel is changed to match the station's, and stations connected to the softAP may be disconnected as a result. So the moment the station joins a network on a channel other than the portal's, the portal moves, and the phone attached to it is dropped.

What happens next is the part that decides whether this is shippable. The AP comes back immediately on the new channel with the same SSID, the same password and the same BSSID, so the phone re-associates on its own within a few seconds — it is the network it just joined, and phones retry a remembered network aggressively. **The page is not reloaded by that.** A WiFi drop kills in-flight sockets; it does not touch the document. Everything typed into the form is still in the DOM when the phone comes back. Only requests die.

That is the whole design constraint, and it rules out exactly one thing: delivering the verdict in the response to the request that started the test. So nothing is delivered that way.

- `POST /verify` parks the typed values in RAM, wakes a worker, and returns immediately. It writes nothing to flash.
- The worker computes the verdict and publishes it to a struct that lives until reboot.
- The page asks `GET /verify-status` once a second and **keeps asking through failures**, counting misses rather than giving up. A dropped connection costs one poll.
- The page says, before the join, that the phone may drop off for a few seconds and rejoin, and to keep the page open.
- After three consecutive misses it says it is waiting for the phone to rejoin, so a quiet gap reads as expected rather than broken.
- There is a 180-second ceiling, after which it offers "Save anyway" rather than spinning forever.

Two properties make this better than it sounds. **The failing cases never move the radio at all** — a wrong SSID fails at the scan and a wrong password fails at association, so in both the station never joins, the AP never moves, and the page is never disturbed. The case where somebody most needs the page to work is the case where nothing can break it. And **the station stays joined after the test**: disconnecting would move the AP back and drop the phone a second time for no gain.

I verified the drop behaviour by building `tools/portal-mock.js`, whose `drop` scenario stops answering for six seconds in the middle of a test. The page recovers and lands on the verdict.

### Verifying WiFi separately, and how

A mistyped password is at least as common as a bad token and costs the same reboot, so both are tested and reported on their own line.

The worker scans before it joins. A scan costs a second or two of channel hopping, which is the one disturbance a failing case pays — and it buys the difference between *no such network* and *that password is wrong*, which is the difference between two entirely different fixes. It also reads the network's channel, which is what tells the page whether the AP is about to move.

The join itself uses the disconnect reason from the radio, not `WiFi.status()`, because status flattens "no AP found" and "auth failed" into the same `WL_DISCONNECTED`. `WIFI_REASON_AUTH_FAIL`, `WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT` and `WIFI_REASON_HANDSHAKE_TIMEOUT` all mean the password; `WIFI_REASON_NO_AP_FOUND` after a successful scan means it went away mid-join.

### Every outcome, and what the page does

| Outcome | WiFi line | Token line | What the page offers |
|---|---|---|---|
| Both good | ✓ joined, dBm, channel, IP | ✓ accepted, with the actual 5h and 7d percentages | **Save & reboot** |
| SSID not in range | ✗ not in range, check spelling, 2.4 GHz only | – not tested | Fix and test again; the skip link still saves |
| Password refused | ✗ refused the password | – not tested | Fix and test again; the skip link still saves |
| Token 401 | ✓ | ✗ rejected, run `claude setup-token` again | Fix and test again; the skip link still saves |
| Token 403 | ✓ | ✗ refused, may lack the scope | Same |
| **429** | ✓ | ? rate-limited, **explicitly not a verdict on the token** | **Save anyway** |
| 200 with no usage headers | ✓ | ? token works, but this account publishes nothing to display | **Save anyway** |
| Cannot reach the API | ✓ | ? names the network path, not the token | **Save anyway** |
| Reconnect, token kept | ✓ | – cannot be read without the PIN | **Save & reboot** |
| Radio refused to scan | ? would not scan, try again | – not tested | **Save anyway** |
| No answer in 180s | whatever it last said | — | **Save anyway** |

The 429 row is the one the brief singled out and the one I was most careful with. `fetchUsage` reports itself as a string, so the code is parsed out of `no_usage_h_<code>` and 429 gets its own verdict that says in words that it is not an answer about the token. A rate limit must never send someone off to reissue a token that was fine.

The 200-with-no-headers row is not in the brief and I added it. The token works; the account does not publish what this device exists to display. That is a worse thing to find out after a reboot than a bad token, because nothing looks broken.

### Keeping today's behaviour

`POST /provision` is untouched and still does exactly what it did. A **skip the test and save now** link under the button posts straight to it, always available, in every state including a failed test. The test is an offer, not a gate.

### Not blocking the portal

A TLS handshake wants a lot of stack and a POST to Anthropic can take fifteen seconds. Running that on the portal's task would freeze the access point and the DNS catch-all for the whole of it, so the worker is a FreeRTOS task pinned to core 0 with a 16KB stack — the same shape and the same reason as `fetcher.cpp`, whose comment records that mbedTLS running short of stack reboots rather than erroring. `fetcherBegin()` is never reached on the provisioning path, so this is the only extra task. **The portal's service loop is not touched**: the handlers only read a published struct behind a mutex. That keeps me out of the loop the LAN panel's pump is going into.

The page is never silent while this runs. It shows what the worker is doing — looking for the network, found it on channel N, joining, joined, asking Anthropic — because a fifteen-second wait with nothing on screen is indistinguishable from a hang.

### What I decided without him, second pass

**Test, then save, as two taps rather than one.** The button says "Test these details"; a verdict reveals "Save & reboot device". Auto-saving on a green verdict would be one tap, but the point of the change is that you get to see the answer. Two taps, nothing surprising.

**The success line quotes the real numbers** — "Five-hour window 34% used, seven-day 31%" — rather than saying "verified". It is proof rather than a claim, and it is the first sight of the thing the device is for.

**A failed WiFi or token hides "Save anyway" but keeps the skip link.** Saving a password the device just watched get refused guarantees a reboot into the reconfigure portal. Anyone who insists can still use the link.

**`WiFi.setAutoReconnect(false)` and a `disconnect(erase)` at portal start.** The reconfigure path arrives here mid-retry against a network that just failed, and that retry would fight the test.

### Amendment to the first pass

`runProvisioningPortal` now starts the radio in `WIFI_AP_STA` rather than `WIFI_AP`. That is a change to portal setup, not to the service loop, which remains untouched.

## Amendments made during the build

*(Filled in below if implementation taught me the plan was wrong. Nothing yet.)*

- The right-hand code is version 2 as planned, but `lgfx_qrcode_initText` picks its own version when the one passed is too small, so passing an explicit version is a floor, not a fixed choice. The comments in both files say so rather than claiming the size is nailed down.
