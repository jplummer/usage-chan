/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Jon Plummer
 *
 * Hardware abstraction for the Stack-Chan (CoreS3). Keeps the same function
 * names as claude-usage-stick's hal.h so the vendored files and main.cpp read
 * the same way, but there is only one board behind it.
 */
#pragma once
#include <stdint.h>
#include <M5Unified.h>

// M5.Display is the real panel. ui.cpp draws into a PSRAM sprite and pushes it
// here in one go, so nothing flickers mid-frame.
#define lcd M5.Display

void halInit();
void halUpdate();

// A / B / C are the left, middle and right thirds of the bottom touch strip.
// See TOUCH_BTN_H in config.h for why the strip has to exist at all.
bool halBtnAWasPressed();
bool halBtnBWasPressed();
bool halBtnCWasPressed();
bool halBtnAIsPressed();
bool halBtnBIsPressed();

int  halBatPercent();

// 1 = on power, 0 = running on the battery, -1 = the PMIC would not say.
// Tri-state for the same reason halBatPercent() returns -1: a caller that
// cannot tell should hide the claim rather than pick one. A bool would be
// worse than useless here — M5Unified's is_charging_t is an enum whose third
// value, charge_unknown, is 2, so casting it to bool reports "on power"
// exactly when the answer is not known.
int  halIsCharging();
// 0..BRIGHTNESS_LEVELS-1, mapped to panel 32/64/110/175/255. There is no off:
// the lowest level is dim, because a stored "off" once booted a device dark
// with no visible way back.
void halSetBrightness(uint8_t level);
