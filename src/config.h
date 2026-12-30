/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Jon Plummer
 *
 * Rewritten for usage-chan. The claude-usage-stick original carried per-board
 * #ifdef blocks for eight displays; one board needs none of that.
 */
#pragma once

#define FW_VERSION              "0.1.0"

// ── Polling ──────────────────────────────────────────────
// Every poll is a real (if tiny) API call, so it counts against the very budget
// being displayed. Two independent reasons the floor is where it is:
//
//   Over-sampling. The 5-hour window is 300 minutes, so even at a burn rate
//   that would exhaust it, whole-percent utilization moves once every three
//   minutes. Polling faster cannot show anything the last poll didn't. The
//   7-day window moves 1% per 100 minutes. Countdowns need no polling at all —
//   they are computed locally from the stored reset epoch, which is why the
//   screen can redraw every second between fetches.
//
//   The server's temper. Anthropic's usage surfaces rate-limit hard; the
//   most-used desktop client polls on a fixed 5-minute cadence with no setting
//   to change it, and locks itself out for 5 minutes after a 429. Its own copy
//   warns that manual refreshes make things worse.
//
// 300s default. The old 120 was contradicted by the setup portal, which shipped
// 60s selected — so provisioned devices ran at 1,440 calls a day. Raising the
// floor to 120 also repairs those devices on next boot, since settingsLoad()
// clamps whatever is already in NVS.
#define DEFAULT_POLL_SEC        300
#define MIN_POLL_SEC            120
#define MAX_POLL_SEC            900

// ── Security ─────────────────────────────────────────────
#define MAX_PIN_ATTEMPTS        10
#define LOCKOUT_BASE_SEC        5        // doubles each failure
#define LOCKOUT_RESET_AT        3        // failures before the screen offers a factory reset
#define RESET_HOLD_MS           5000     // how long its button must be held
#define RESET_HOLD_GRACE_MS     200      // a dropped touch reading shorter than this is not a release
#define LOCKOUT_WIPE_NOTE_AT    5        // failures before it warns about the wipe
#define KDF_ROUNDS              10000

// ── Display ──────────────────────────────────────────────
// 320x240 IPS. Rotation 1 is M5GFX's default for this panel (landscape, USB-C
// on the right) and is what Panel_M5StackCoreS3's constructor already sets.
#define SCREEN_W                320
#define SCREEN_H                240

// CoreS3 has physical buttons, just not A/B/C ones: reset underneath (wired to
// the chip's EN line, invisible to firmware) and soft power on the side (which
// arrives as M5.BtnPWR through the PMIC, not as BtnA). So M5Unified synthesises
// BtnA/B/C from a strip along the bottom of the touch panel instead, and only
// if we give that strip a height. It defaults to 0, which puts the strip at y>=240: off-screen, so the
// buttons never fire. This is the height of that strip in pixels, and also the
// height of the on-screen hint row that shows the user where to press.
#define TOUCH_BTN_H             36

// Five levels, none of them off, chosen from a row of dots in the menu. Stored
// under its own NVS key ("bright5") because the old 0..3 scale, where 0 meant
// off, is a different schema; an old value is not information about this one.
#define BRIGHTNESS_LEVELS       5
#define DEFAULT_BRIGHTNESS      2        // the middle dot

// ── Network ──────────────────────────────────────────────
#define WIFI_CONNECT_TIMEOUT_S  20
// The device's own address while it runs its setup network. Not the usual
// 192.168.4.1, because some home routers hand out 192.168.4.x, and the device
// is on both networks at once while it tries the home one.
#define SETUP_AP_IP             "10.10.10.1"
#define DEVICE_HOST             "usage-chan"   // .local, on the home network
#define API_TIMEOUT_MS          15000
#define MESSAGES_ENDPOINT       "https://api.anthropic.com/v1/messages"
#define ANTHROPIC_VERSION       "2023-06-01"
#define PROBE_MODEL             "claude-haiku-4-5-20251001"

// ── NVS ──────────────────────────────────────────────────
// Same namespace string as claude-usage-stick, so settings.cpp and
// provision.cpp keep working unmodified.
#define NVS_NAMESPACE           "claude"
