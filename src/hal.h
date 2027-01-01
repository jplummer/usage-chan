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
// 0..BRIGHTNESS_LEVELS-1, mapped to panel 32/64/110/175/255. There is no off:
// the lowest level is dim, because a stored "off" once booted a device dark
// with no visible way back.
void halSetBrightness(uint8_t level);

// Answers one-letter questions sent over USB, and says nothing unasked:
//   ?  one [HEALTH] line: uptime, why it last restarted, which build, board, the screen on
//      show and whether it has anything lit on it, the backlight, and free
//      memory: main now, main at its lowest, PSRAM in all, PSRAM free
//   b  steps through every brightness level, one [BRIGHT] line each, then goes
//      back to the one in use. Nothing is saved.
// scripts/flash_check.py asks both after a flash. halUpdate() calls this; a
// loop that doesn't call halUpdate() has to call it itself.
void halAnswerUsb();
