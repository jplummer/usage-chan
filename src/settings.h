/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 oauramos
 *
 * Vendored from claude-usage-stick (github.com/oauramos/claude-usage-stick).
 * Modified: Settings gains a tzSet flag. tzMin defaults to 0, which is a real
 * offset (UTC) rather than a marker for "unknown", so it cannot double as one.
 * Settings also gains tzRule, a POSIX TZ string that carries daylight-saving
 * rules, and settingsApplyTimezone() to choose between the two.
 *
 * See docs/attribution.md.
 */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "crypto.h"

// All NVS access lives here (namespace "claude", NVS_NAMESPACE in config.h).
// v1/v2 keys keep their original Preferences types — poll_sec and brightness
// are i32 — because writing a different type to an existing key fails with
// ESP_ERR_NVS_TYPE_MISMATCH. New keys added in v3 use u8/i32 as noted.
struct Settings {
    char          ssid[33];
    char          wifipass[65];
    EncryptedBlob blob;
    bool          hasBlob;
    int32_t       pollSec;      // i32, 30..300
    uint8_t       brightness;   // u8 under "bright5", 0..4. The i32 "brightness"
                                // key (0..3, 0 = off) is an abandoned schema
    char          devName[33];
    int32_t       tzMin;        // i32, minutes east of UTC, -840..840
    uint8_t       tzSet;        // u8, whether a zone was ever chosen. 0 is a
                                // legitimate offset (UTC), so tzMin cannot
                                // double as "unknown" — and rendering a wall
                                // clock in the wrong zone is worse than not
                                // rendering one
    char          tzRule[40];   // POSIX TZ string under "tz_rule", e.g.
                                // "PST8PDT,M3.2.0,M11.1.0". Empty means none
                                // stored, and tzMin is used instead. This is
                                // the one that survives a clock change: newlib
                                // evaluates the rule per timestamp, so the
                                // device turns itself over in March and
                                // November with no network call and no write.
                                // Longest rule in the panel's table is 30
                                // characters ("ACST-9:30ACDT,M10.1.0,M4.1.0/3")
    uint8_t       flip;         // u8, persisted 180° screen rotation
    uint8_t       uiMode;       // u8, 0=static (dash) 1=carousel 2=clock
    uint8_t       dwellS;       // u8, carousel dwell: 5/10/15/30 s
    uint8_t       scrMask;      // u8, carousel screen set (bit per Screen)
    uint8_t       mdlMask;      // u8, which model mascots render (bit per model)
};

bool settingsIsProvisioned();
void settingsLoad(Settings& s);
void settingsPutInt(const char* key, int32_t v);
void settingsPutU8(const char* key, uint8_t v);
void settingsPutStr(const char* key, const char* v);
void settingsPutBlob(const char* key, const void* data, size_t len);
void settingsWipeAll();

// Sets the process TZ from an east-of-UTC minute offset. POSIX inverts the
// sign (TZ=GMT-3 means UTC+3); the inversion happens here so callers think in
// normal GMT± terms. Fixed offset only, no DST rules.
void settingsApplyTZ(int32_t tzMin);

// Sets the process TZ from a POSIX rule string verbatim. Rejects anything
// outside the POSIX TZ grammar's character set rather than handing it to
// setenv, because this value arrives over the network.
bool settingsApplyTZRule(const char* posixTz);

// The one callers should use. Prefers tzRule when there is one, because only a
// rule survives a daylight-saving change; falls back to the tzMin offset for a
// device provisioned before rules existed. Does nothing either way until a
// zone has actually been chosen — see tzSet.
void settingsApplyTimezone(const Settings& s);

// Whether a string is a plausible POSIX TZ rule: non-empty, short enough to
// store, and built only from the characters the grammar uses. Exposed so the
// web panel can reject a bad value with a 400 rather than storing it and
// finding out at the next reboot.
bool tzRuleValid(const char* posixTz);

// Device name → mDNS/DHCP hostname: lowercase [a-z0-9-], symbol runs collapsed
// to one dash. Empty or the portal default ("Claude Monitor") falls back to
// "claude-usage-stick".
void slugifyHostname(const char* devName, char* out, size_t outLen);
