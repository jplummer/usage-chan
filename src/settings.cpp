/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 oauramos
 *
 * Vendored from claude-usage-stick (github.com/oauramos/claude-usage-stick).
 * Modified: an out-of-range poll_sec now falls back to DEFAULT_POLL_SEC rather
 * than clamping to the nearest bound. See the comment at the change. The
 * timezone also gained a POSIX rule string alongside upstream's fixed minute
 * offset, so the device changes over for daylight saving on its own.
 *
 * See docs/attribution.md.
 */
#include "settings.h"
#include "config.h"
#include <Arduino.h>
#include <Preferences.h>
#include <time.h>

static Preferences prefs;

bool settingsIsProvisioned() {
    prefs.begin(NVS_NAMESPACE, true);
    bool p = prefs.getBool("provisioned", false);
    prefs.end();
    return p;
}

void settingsLoad(Settings& s) {
    memset(&s, 0, sizeof(s));
    prefs.begin(NVS_NAMESPACE, true);
    prefs.getString("ssid", s.ssid, sizeof(s.ssid));
    prefs.getString("wifipass", s.wifipass, sizeof(s.wifipass));
    s.hasBlob    = prefs.getBytes("blob", &s.blob, sizeof(s.blob)) == sizeof(s.blob);
    // Out of range means STALE, not "near the bound". A device provisioned when
    // the floor was 30s holds a 60 that clamping would turn into today's floor
    // of 120 — a value nobody chose, quietly two and a half times more eager
    // than the current default. A value written against a schema that no longer
    // exists is not information; fall back to the default rather than pretend
    // the nearest legal number was the intent.
    int32_t storedPoll = prefs.getInt("poll_sec", DEFAULT_POLL_SEC);
    s.pollSec = (storedPoll < MIN_POLL_SEC || storedPoll > MAX_POLL_SEC)
                    ? DEFAULT_POLL_SEC
                    : storedPoll;
    // "brightness" (i32, 0..3, 0 = off) is the old schema and is ignored. The
    // five-dot scale lives under "bright5"; out of range is stale, not near.
    uint8_t storedBright = prefs.getUChar("bright5", DEFAULT_BRIGHTNESS);
    s.brightness = storedBright >= BRIGHTNESS_LEVELS ? DEFAULT_BRIGHTNESS : storedBright;
    prefs.getString("dev_name", s.devName, sizeof(s.devName));
    s.tzMin      = constrain(prefs.getInt("tz_min", 0), -840, 840);
    s.tzSet      = prefs.getUChar("tz_set", 0) ? 1 : 0;
    prefs.getString("tz_rule", s.tzRule, sizeof(s.tzRule));
    // A stored rule that no longer parses is not information. Drop it and let
    // the tzMin fallback take over rather than handing garbage to setenv.
    if (s.tzRule[0] && !tzRuleValid(s.tzRule)) s.tzRule[0] = '\0';
    s.flip       = prefs.getUChar("flip", 0) ? 1 : 0;
    s.uiMode     = constrain(prefs.getUChar("ui_mode", 0), 0, 2);
    s.dwellS     = prefs.getUChar("dwell_s", 10);
    if (s.dwellS != 5 && s.dwellS != 10 && s.dwellS != 15 && s.dwellS != 30) s.dwellS = 10;
    s.scrMask    = prefs.getUChar("scr_mask", 0x07) & 0x0F;
    if (s.scrMask == 0) s.scrMask = 0x01;   // carousel can never be empty
    s.mdlMask    = prefs.getUChar("mdl_mask", 0x0F) & 0x0F;
    prefs.end();
}

void settingsPutInt(const char* key, int32_t v) {
    prefs.begin(NVS_NAMESPACE, false);
    prefs.putInt(key, v);
    prefs.end();
}

void settingsPutU8(const char* key, uint8_t v) {
    prefs.begin(NVS_NAMESPACE, false);
    prefs.putUChar(key, v);
    prefs.end();
}

void settingsPutStr(const char* key, const char* v) {
    prefs.begin(NVS_NAMESPACE, false);
    prefs.putString(key, v);
    prefs.end();
}

void settingsPutBlob(const char* key, const void* data, size_t len) {
    prefs.begin(NVS_NAMESPACE, false);
    prefs.putBytes(key, data, len);
    prefs.end();
}

void settingsWipeAll() {
    prefs.begin(NVS_NAMESPACE, false);
    prefs.clear();
    prefs.end();
}

void settingsApplyTZ(int32_t tzMin) {
    int32_t m = -tzMin;   // POSIX sign inversion
    char tz[16];
    snprintf(tz, sizeof(tz), "GMT%c%ld:%02ld",
             (m < 0) ? '-' : '+', labs((long)m) / 60, labs((long)m) % 60);
    setenv("TZ", tz, 1);
    tzset();
}

// The POSIX TZ grammar uses letters and digits for zone names and offsets,
// '+'/'-'/':' inside an offset, ',' and '.' and '/' between the two changeover
// rules, and '<' '>' around a numeric zone name. Nothing else belongs, and
// this value arrives from the network, so anything else is refused rather than
// passed to setenv.
bool tzRuleValid(const char* posixTz) {
    if (!posixTz || !posixTz[0]) return false;
    size_t n = strlen(posixTz);
    // Three characters is the shortest legal rule ("UTC"), and the bound is the
    // storage this project gives it.
    if (n < 3 || n >= 40) return false;
    for (const char* p = posixTz; *p; p++) {
        char c = *p;
        bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                  (c >= '0' && c <= '9') ||
                  c == '+' || c == '-' || c == ':' || c == ',' ||
                  c == '.' || c == '/' || c == '<' || c == '>';
        if (!ok) return false;
    }
    return true;
}

bool settingsApplyTZRule(const char* posixTz) {
    if (!tzRuleValid(posixTz)) return false;
    // Verbatim. The rule is a function newlib evaluates per timestamp, not an
    // offset it stores, which is the whole reason this exists: localtime_r()
    // applies the March and November changeovers on its own, forever, with no
    // network call and no second write to flash.
    setenv("TZ", posixTz, 1);
    tzset();
    return true;
}

void settingsApplyTimezone(const Settings& s) {
    // The rule wins whenever there is one. An offset is right half the year in
    // any zone that observes daylight saving, and there is no version of
    // "right half the year" that a clock on a desk should be.
    if (s.tzRule[0] && settingsApplyTZRule(s.tzRule)) return;
    settingsApplyTZ(s.tzMin);
}

void slugifyHostname(const char* devName, char* out, size_t outLen) {
    size_t n = 0;
    bool dash = true;   // suppresses a leading dash
    for (const char* p = devName; *p && n + 1 < outLen; p++) {
        char c = *p;
        if (c >= 'A' && c <= 'Z') c += 32;
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            out[n++] = c;
            dash = false;
        } else if (!dash) {
            out[n++] = '-';
            dash = true;
        }
    }
    while (n > 0 && out[n - 1] == '-') n--;
    out[n] = '\0';
    if (n == 0 || strcmp(out, "claude-monitor") == 0) {
        strlcpy(out, "claude-usage-stick", outLen);
    }
}
