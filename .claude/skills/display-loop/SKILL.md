---
name: display-loop
description: Use when changing what the Stack-Chan's screen shows – layout, text, color, icons, brightness, or a new screen or state in src/ui.cpp or docs/sim – or when checking a display change before or after flashing, or chasing a black screen.
---

# Display loop

Draw every screen in the simulator, check the pictures by script and by eye, fix, repeat, then flash and ask the device whether it came up. The scripts catch what can be measured. They miss things on every pass, so looking is a step of its own.

## The loop

1. **Shoot before you edit:** `node tools/screens/run.js before`. If you've already edited, shoot the old simulator: export `docs/sim` from the last commit to a scratch folder and run with `SIM_DIR=<folder>`.
2. **Change firmware and simulator together:** `src/ui.cpp`, and its port in `docs/sim/screens.js` or `storyboard-screens.js`. Grep `README.md` and `docs/` for anything that describes the screen, and correct that too. A new state needs a line in `tools/screens/states.js`, or nothing will draw it. Include the worst case: longest string, empty, full, last minute of a window.
3. **Check:** `make check-screens NAME=after`. It runs four things:

   | Script | Proves |
   |---|---|
   | `match.js` | The simulator and firmware share their numbers and wording. If this fails, the pictures don't speak for the device |
   | `selftest.js` | Each check still catches a planted fault |
   | `verify-icons.js` | Icons match their sources |
   | `run.js` | Every screen: clipped, overlap, crowded, contrast at full and at the dimmest level |

4. **Look at every picture.** `tools/screens/look.sh after` tiles them nine to a sheet in `build/screens/after/look/`. Open every sheet, including the phone pages. The order, left to right and down, is in `look/device.txt` and `look/page.txt`. It needs ffmpeg. Look for what the scripts can't judge: uneven spacing, a word that no longer lines up with its mark, something that reads as the wrong thing.
5. **When your eye finds a fault the checks missed,** add a check to `checks.js` and a planted fault to `selftest.js`, and see it fail on the old pictures before you fix the screen.
6. **Repeat from 2 until the checks pass and the sheets look right.** If the same check fails on the same screen three times, stop and ask Jon, with the picture and what you tried.
7. **Contact sheet:** `node tools/screens/run.js --sheet before after` writes `build/screens/contact-sheet.html` and `.png`.
8. **Build all three versions:** `pio run -e stackchan -e stackchan-test -e setup-test`.
9. **Ask Jon before flashing, every time.** A yes covers one flash. Then `python3 scripts/flash_check.py --yes`. It uses the `--no-stub` upload and passes only if the new build is running, hasn't crashed or restarted, has something drawn, and keeps the backlight on at all five levels. If the flash or the check fails, stop and report it; don't flash again.
10. **Report:** the contact sheet, what the checks found, what you found by eye, and the design decisions that are Jon's.

## Fix or ask

Fix it: clipped, covered, or cramped things, contrast under the line, simulator and firmware disagreeing.

Ask: wording Jon hasn't given you, what a mark means, changing a theme color or a brightness level, loosening a threshold, adding an exemption to a check. Never loosen a check to get a pass.

## What a pass doesn't prove

- The dimmest-level contrast rests on assumed light levels at the top of `checks.js`. Nobody has measured the panel, but Jon looked at the dimmest level on the device and could read it, so the 3:1 floor stands.
- `match.js` compares constants, setup text positions, and wording, not drawing logic. It can't tell which screen a phrase is on. Read both versions side by side when logic changes.
- `flash_check.py` reads the backlight's supply and the picture in memory. Only a person can see the panel.

## Traps

- Opening the serial port can restart the device, which puts it back at the PIN keypad. `--check-only` opens it too, so ask first.
- Don't rely on boot messages. The script caught them on its first run, but other readers have missed them, because the port changes hands during startup. The verdict rests on questions asked once the device is up (`halAnswerUsb()` in `src/hal.cpp`).
- A loop in the firmware that doesn't call `halUpdate()` has to call `halAnswerUsb()`, or the check reads as a dead device.
- Brightness 0 turns the backlight off completely. Keep the lowest level at 32 or more.
