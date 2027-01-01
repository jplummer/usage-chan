# Usage-Chan

A Stack-Chan that shows how much of your Claude rate-limit budget is left.

It sits on a desk, polls `api.anthropic.com` every five minutes, and answers one question: *can I start this now, or should I wait?* No host computer, no org API key, no Mac daemon relaying over Bluetooth. The device does it alone.

The dashboard is two columns that fill from the bottom. The fill is what's left, and the bottom edge is the end of your quota. The wide column is the five-hour window and the thin column beside it is the seven-day one. A diamond marks where an even burn would have you right now, and a word beside it says how far off you are, from `well behind` to `well ahead`. Behind pace is calm however little remains; ahead of pace is worth knowing.

No face and no servo yet. `plan.md` has the phases, and `docs/design-decisions.md` has the reasoning — including the behavioural research that argued against several things this device used to do.

## Hardware

An M5Stack CoreS3 — ESP32-S3, 16MB flash, 8MB PSRAM, 320x240 IPS touch — which is the standard Stack-Chan core. It works on a bare CoreS3 too; the servos, LEDs and touch pads that make a CoreS3 a Stack-Chan go unused in phase 1.

The two physical buttons are reset and soft power, neither of which is a general-purpose input, so everything happens on the touchscreen: taps on the dashboard, and a keypad for the PIN. [`docs/hardware-notes.md`](docs/hardware-notes.md) has the rest of the face, including what the three Grove connectors are.

## How the numbers get here

One POST to `/v1/messages` with `max_tokens: 1`, authenticated with a Claude Code OAuth token. The answer is in the response headers, not the body:

```
anthropic-ratelimit-unified-5h-utilization
anthropic-ratelimit-unified-5h-reset
anthropic-ratelimit-unified-7d-utilization
anthropic-ratelimit-unified-7d-reset
```

This is undocumented. It is not a published contract, and it can change without notice, though it has held steady across every project that has tried it. When fetches keep failing, the dashboard veils the last reading and says so – `no network` or `API error`, with the reading's age – rather than passing old bars off as current.

Each poll is itself an API call, so the monitor spends a sliver of the budget it reports on. Five minutes is the default interval.

## Setup

1. Build and flash. See [`docs/flashing.md`](docs/flashing.md), which covers what lands on the device and what it overwrites.

2. **WiFi, on your phone.** Scan the code on the device with your phone's Camera app to join its network, then scan the second code to open the setup page. Pick your WiFi and enter its password.

3. **Token, in a normal browser.** The device shows an address on your home network, `http://usage-chan.local`. Open it on the computer where you use Claude Code, run this, and paste the result. It's good for a year. Choose a 4-digit PIN on the same page.

   ```bash
   claude setup-token
   ```

The full walk-through is [`docs/setup.md`](docs/setup.md).

The token never goes into the source, into a build flag, or over a cable. It is typed into that page once and stored AES-256-GCM encrypted in flash.

4. The device reboots and asks for the PIN. It asks at every boot: the PIN is
the decryption key and is not stored anywhere, so forgetting it means a factory reset and a fresh token.

## Using it

**Tap the menu button** at the top right of the dashboard to open the menu; tap its X, or anywhere outside the row, to close.

**The PIN screen is a keypad.** Four dots fill as you type, no digit is ever shown, and the fourth digit submits, so there's no confirm key. A wrong PIN locks entry for five seconds, doubling with each failure; ten wrong PINs wipe the stored credentials.

**Factory reset:** get the PIN wrong three times, then hold the button on the lockout screen for five seconds. A countdown runs above the button as you hold; let go to cancel.

[`docs/using.md`](docs/using.md) covers everything on the screen and what to do when something is wrong.

## Layout

```
src/
  main.cpp          boot order, PIN loop, WiFi, poll timer
  hal.cpp/.h        CoreS3 bring-up, touch buttons, battery, brightness
  ui.cpp/.h         every screen, drawn into a PSRAM sprite
  wifi_setup.*      step 1 of setup: the device's own network, joining yours
  config.h          constants
  api.*             ─┐
  crypto.*           │  vendored from claude-usage-stick, MIT, unmodified
  provision.*        │  except for an added SPDX header
  settings.*         │
  certs.*            │
  app_state.h       ─┘
docs/
  setup.md          first-time setup, start to finish
  using.md          living with it: controls, config, failure states
  design-decisions.md  what this is for, and why it isn't other things
  data-inventory.md what the device can and cannot ever know
  display-notes.md  why the screen is black on old library versions
  hardware-notes.md buttons, Grove ports, what's actually on the face
  flashing.md       what gets written to the device, and how
  attribution.md    which file came from where
```

## Build commands

Run these from the repo root. `make` on its own lists them.

```bash
make build        # compile only; the device isn't touched
make flash        # compile and flash the device
make flash-check  # the same, then confirm a clean boot and a lit screen
make flash-test   # flash the test build, which cycles canned readings
make erase        # erase the token, PIN, and WiFi, to start setup over (asks first)
make watch        # show the serial log (Ctrl-C to quit)
make sim          # serve the screen simulator (Ctrl-C to quit)
```

Quit `make watch` before flashing or erasing, since it holds the serial port. Both commands check for that and say so.

## Two things worth knowing before you build

**The M5GFX version is load-bearing.** Anything older than 0.2.27 gives you a lit backlight and no pixels on this board, and M5Unified will happily resolve one of those if you let it. `platformio.ini` pins M5GFX separately for that reason. The full story, including why the AW9523 reset everyone reaches for is a red herring, is in [`docs/display-notes.md`](docs/display-notes.md).

**It runs, and the numbers are right.** Flashed to a real Stack-Chan, connects, draws live bars, and agrees with openUsage reading the same account from a Mac. The M5GFX version pin is doing its job.

It is also a weekend hobby project by someone who does this for fun. There is no support, and the API behaviour it depends on is undocumented and could stop working without warning.

## License

MIT, same as everything it's built on. See [`LICENSE`](LICENSE) and [`docs/attribution.md`](docs/attribution.md).

Standing on: **claude-usage-stick** by [@oauramos](https://github.com/oauramos) for the whole approach — direct HTTPS from an ESP32, PIN-encrypted token in flash, captive-portal setup — and M5Stack's **M5GFX** and **M5Unified** for the board support.
