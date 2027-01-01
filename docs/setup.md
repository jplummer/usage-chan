# Setting up Usage-Chan

*Living document. Updated whenever the setup flow changes — if this drifts from what the device does, that is a bug in the document. Last checked against firmware 0.1.0.*

Setup happens once. It takes about five minutes, and four of those are waiting for things to reboot.

## Before you start

**Copy your token to the clipboard first.** This is the awkward part of the current flow and the reason it is called out here rather than buried in step 3. Setting up the device means joining a WiFi network it creates, which drops you off the internet — so anything you still need to look up is out of reach until you are finished.

On your Mac:

```bash
claude setup-token
```

That prints a token beginning `sk-ant-oat01-`. It is good for a year. Copy it.

> **Known rough edge.** We intend to remove this step by asking for the token
> *after* the device is on your home network, so you never have to prepare
> anything in advance. See `plan.md`, phase 1.5, track C. Until then, copy
> first — the device screen and the portal both say so, but neither can hand
> you a token once you have left the internet.

You will also invent a **4-digit PIN** during setup. It is the encryption key for the token, it is never stored anywhere, and the device asks for it at every boot. Forgetting it means a factory reset and a fresh token.

## 1. Flash the firmware

See [`flashing.md`](flashing.md), which covers what gets written and what it overwrites. Short version:

```bash
~/.local/bin/pio run -t upload
```

**There is no over-the-air update.** Every firmware change means a USB-C cable. Settings survive a reflash — NVS sits between the written regions and is not touched — so updating an already-configured device does not mean setting it up again.

## 2. Join the device's network

On first boot the device has no configuration, so it creates its own WiFi network and puts two QR codes on screen.

**Point a phone camera at the left one.** It carries the network and its password, and both iOS and Android offer to join from it, so there is nothing to read and nothing to type. Once you are on, scan the right one to open the portal — or let the captive portal open by itself, which it usually does.

Underneath each code is what it contains, for a camera that will not read a WiFi code or a laptop with no camera at all:

- **Network:** `UsageChan-XXXX`, where XXXX comes from the device's MAC address
- **Password:** eight characters, different for every device
- **Portal:** **http://192.168.4.1**

The screen also repeats the warning above: this network has no internet, so have the token before you join.

## 3. Fill in the form

| Field | Notes |
|---|---|
| SSID | Your home network. **2.4 GHz only** — the ESP32 has no 5 GHz radio |
| Password | Leave empty for an open network |
| OAuth token | The `sk-ant-oat01-` string you copied |
| Encryption PIN | Exactly four digits |
| Refresh interval | Default 5 minutes. See "Why five minutes" in [`using.md`](using.md). A device provisioned before the floor moved falls back to this default rather than keeping a stale value |
| Device name | Cosmetic today; will become the device's `.local` hostname when the LAN panel lands. Defaults to Usage-Chan |

Brightness used to be on this form and is not any more. It wrote a setting the firmware ignores, and the device has a five-dot brightness control in its menu that you adjust while looking at the screen you are adjusting.

## 3a. Let it test what you typed

The button says **Test these details**, and it checks two things before anything is written to flash: that it can join your network with the password you gave, and that Anthropic accepts your token. Each gets its own line, so a failure names which one is wrong.

**Your phone may drop off the device's network for a few seconds during the test, and rejoin on its own.** The station and the access point share one radio and therefore one channel, so joining your network on a different channel takes the setup network with it. The page survives this — nothing you typed is lost, and it catches up as soon as the phone is back. Keep it open. If this opened as a captive-portal pop-up rather than a browser tab, tap "Open in Browser" first, because a sheet can close on its own.

When both check out, a **Save & reboot device** button appears. Some answers are neither yes nor no — a rate-limited test, an account that publishes no usage headers, a network the device joined but could not get out of — and those offer **Save anyway** with the reason spelled out. A rate limit in particular is not a verdict on your token.

The test is an offer. **Skip the test and save now** is under the button in every state, and does exactly what this page did before the test existed.

Submit. The device encrypts the token with your PIN, writes both to flash, and reboots.

## 4. Enter the PIN

The device asks for the PIN at every boot, including this one.

There are no physical buttons for this. The bottom 36 pixels of the touchscreen are three buttons, labelled on screen:

- **Left third** — advance the current digit
- **Middle third** — confirm and move to the next digit

Four digits, then it connects, syncs the clock, and fetches.

If NTP is slow the boot continues anyway and keeps retrying in the background, so a stubborn network delays the countdowns rather than wedging the device.

> **Known rough edge.** Worst case this is 36 taps. The LAN panel will let you
> type the PIN in a browser instead, which also unlocks the device.

## 5. Check it

One bar with a diamond on it, a seven-day line underneath, and a status line. Cross-check the numbers against `claude /usage` on your Mac, or OpenUsage if you run it. [`using.md`](using.md) explains what the diamond means.

## When setup goes wrong

| What you see | What it means |
|---|---|
| Black screen, backlight on | Library version problem, not your fault. See [`display-notes.md`](display-notes.md) |
| Nothing on the serial monitor | CoreS3 uses native USB, so the port only appears once firmware runs. An empty monitor means it did not get that far — re-run the upload and watch for an esptool error |
| Upload dies at "Changing baud rate" | A stale `upload_speed` on a native-USB board. Nothing was written; reset and see [`flashing.md`](flashing.md) |
| "WIFI FAILED", then the setup network reappears | Wrong password, or a 5 GHz network. The device falls back to a WiFi-only portal that keeps your token |
| `no data: auth_failed` | Token rejected. Most likely expired — tokens last a year |
| `no data: no_usage_h_200` | Authenticated fine, but this plan does not publish usage headers. Real on Enterprise and API-billed accounts |
| Wrong PIN | Lockout doubles from 60s. **Ten wrong attempts wipes the credentials** |

## Starting over

Hold the **bottom-left and bottom-middle** of the screen for two seconds during boot. That wipes stored settings — WiFi, token, preferences — and returns you to step 2. The firmware is untouched.
