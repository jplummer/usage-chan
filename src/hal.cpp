/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Jon Plummer
 */
#include "hal.h"
#include "config.h"
#include <Arduino.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include "ui.h"

void halInit() {
    auto cfg = M5.config();

    // Everything below is deliberate, not boilerplate. Defaults are noted where
    // they differ, because the wrong value here is a silent failure, not a
    // compile error.
    cfg.clear_display  = true;
    cfg.output_power   = false;  // don't power the Grove/bus rail; nothing is attached
    cfg.internal_imu   = false;  // no tilt features in phase 1
    cfg.internal_rtc   = true;   // used for the reset countdowns after the NTP sync
    cfg.internal_spk   = false;  // phase 3 (voice) turns this on; it costs I2S setup
    cfg.internal_mic   = false;  // ditto
    cfg.external_speaker.module_display = false;

    M5.begin(cfg);

    // The whole display story for this board lives in docs/display-notes.md.
    // Short version: M5.begin() IS sufficient, but only on M5GFX >= 0.2.27,
    // which is pinned in platformio.ini. Older versions send ILI9342C init
    // commands to what is actually an ILI9342E panel and you get a lit but
    // blank screen. Nothing extra is needed here — no manual AW9523 reset.
    // The log line below is the cheap way to confirm the board was identified;
    // it should read "M5StackChan" on a Stack-Chan and "M5StackCoreS3" on a
    // bare CoreS3. Either one renders fine.
    // M5Unified exposes the detected board only as an enum, so name the three
    // values this project can legitimately see and report the raw number for
    // anything else. Anything else means autodetect went somewhere unexpected
    // and the panel config is not to be trusted.
    const char* boardName;
    switch (M5.getBoard()) {
        case m5gfx::board_t::board_M5StackChan:     boardName = "M5StackChan";     break;
        case m5gfx::board_t::board_M5StackCoreS3:   boardName = "M5StackCoreS3";   break;
        case m5gfx::board_t::board_M5StackCoreS3SE: boardName = "M5StackCoreS3SE"; break;
        default:                                    boardName = "UNEXPECTED";      break;
    }
    Serial.printf("[HAL] board=%s (%d) panel=%dx%d\n",
                  boardName, (int)M5.getBoard(), lcd.width(), lcd.height());

    // The board's two physical buttons are not BtnA/BtnB. Reset (underneath)
    // pulls the chip's EN line and firmware never sees it; power (side) arrives
    // as M5.BtnPWR through the AXP2101. M5Unified synthesises BtnA/B/C from
    // touches in a strip at the bottom of the panel instead — but the strip's
    // height defaults to zero, which places it at y >= 240, one pixel past the
    // last row of a 240-pixel display. Without this call the buttons are real
    // objects that never fire, which looks exactly like broken touch.
    M5.setTouchButtonHeight(TOUCH_BTN_H);

    halSetBrightness(DEFAULT_BRIGHTNESS);
}

void halUpdate() {
    M5.update();
    halAnswerUsb();
}

bool halBtnAWasPressed() { return M5.BtnA.wasPressed(); }
bool halBtnBWasPressed() { return M5.BtnB.wasPressed(); }
bool halBtnCWasPressed() { return M5.BtnC.wasPressed(); }
bool halBtnAIsPressed()  { return M5.BtnA.isPressed(); }
bool halBtnBIsPressed()  { return M5.BtnB.isPressed(); }

int halBatPercent() {
    // AXP2101 reports the gauge directly; -1 means it could not be read, and
    // the UI hides the battery readout rather than drawing a lie.
    int p = M5.Power.getBatteryLevel();
    return (p < 0 || p > 100) ? -1 : p;
}

// Five levels, spread roughly evenly in perceived brightness rather than in
// PWM value. None of them is off: this is a desk device for working hours, and
// a screen you cannot see is a screen that is not doing its job. The old table
// had a 0 that cut the backlight, and because brightness is persisted a device
// that stored it booted dark forever, indistinguishable from broken hardware.
// The lowest level here is dim, not dark: 16 was too dim to read in a lit room.
static constexpr uint8_t LEVELS[BRIGHTNESS_LEVELS] = {32, 64, 110, 175, 255};
static_assert(LEVELS[0] >= 32, "the lowest brightness has to stay readable");
static uint8_t s_level = DEFAULT_BRIGHTNESS;

void halSetBrightness(uint8_t level) {
    s_level = level >= BRIGHTNESS_LEVELS ? BRIGHTNESS_LEVELS - 1 : level;
    lcd.setBrightness(LEVELS[s_level]);
}

// The backlight runs from the power chip's DLDO1 output, so the chip can say
// what the screen is really getting: register 0x90 bit 7 is on or off, and
// 0x99 is the voltage, 500mV plus 100mV a step.
static void readBacklight(bool& on, int& mv) {
    on = M5.In_I2C.readRegister8(0x34, 0x90, 400000) & 0x80;
    mv = 500 + 100 * (M5.In_I2C.readRegister8(0x34, 0x99, 400000) & 0x1F);
}

static const char* resetReason() {
    switch (esp_reset_reason()) {
        case ESP_RST_POWERON:  return "power-on";
        case ESP_RST_EXT:      return "reset-pin";
        case ESP_RST_SW:       return "restart";
        case ESP_RST_PANIC:    return "CRASH";
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT:      return "WATCHDOG";
        case ESP_RST_BROWNOUT: return "BROWNOUT";
        default:               return "other";
    }
}

void halAnswerUsb() {
    bool on; int mv;
    while (Serial.available()) {
        switch (Serial.read()) {
            case '?': {
                char build[9];
                esp_ota_get_app_elf_sha256(build, sizeof(build));
                readBacklight(on, mv);
                Serial.printf("[HEALTH] up=%lu reset=%s build=%s board=%d screen=%s lit=%d sprite=%d level=%d on=%d mv=%d ram=%u ramlow=%u psram=%u psramfree=%u\n",
                              millis(), resetReason(), build, (int)M5.getBoard(), uiScreenName(), uiLitPercent(),
                              uiHasSprite() ? 1 : 0, s_level, on ? 1 : 0, mv,
                              ESP.getFreeHeap(), ESP.getMinFreeHeap(), ESP.getPsramSize(), ESP.getFreePsram());
                break;
            }
            case 'b': {
                const uint8_t before = s_level;
                // One past the end too: an out-of-range level must not go dark.
                for (int i = 0; i <= BRIGHTNESS_LEVELS; i++) {
                    halSetBrightness(i);
                    delay(200);
                    readBacklight(on, mv);
                    Serial.printf("[BRIGHT] asked=%d on=%d mv=%d\n", i, on ? 1 : 0, mv);
                }
                halSetBrightness(before);
                Serial.printf("[BRIGHT] done level=%d\n", s_level);
                break;
            }
        }
    }
}
