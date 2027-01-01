# Flashing

This has been run on hardware and worked on the first upload. Read it anyway before flashing a second device.

## What is about to be written

A build produces four artifacts, and `make flash` writes all four:

| Offset | Artifact | Size | What it is |
|---|---|---|---|
| `0x0000` | `bootloader.bin` | ~15 KB | ESP32-S3 second-stage bootloader |
| `0x8000` | `partitions.bin` | 3 KB | The partition table, from `default_16MB.csv` |
| `0xe000` | `boot_app0.bin` | 8 KB | OTA selector, points at the first app slot |
| `0x10000` | `firmware.bin` | ~1.19 MB | Usage-Chan |

The app is 18% of its 6.5 MB slot, so a face and a servo driver in phase 2 fit without touching the partition table.

## What is about to be erased

**Everything already on the device.** A Stack-Chan ships with M5Stack's own firmware in flash, and this overwrites it. It also overwrites the partition table, which means any data that firmware kept — calibration, settings, its own NVS — goes with it.

Two things follow from that:

- **Back the stock firmware up first if you might want it back.** The command is
below: a 16 MB read, about two minutes. It is the only way to get the shipped image again if M5Stack ever stops publishing it. *Skipped on this device by choice* — if M5Stack drops support the stock firmware isn't much use anyway, and none of it was compelling enough to keep the unit in a drawer for.
- **Servos are unpowered under this firmware.** `hal.cpp` sets
`cfg.output_power = false` and never touches the PY32 expander that gates the servo rail, so the neck goes limp and stays limp. It does not fight, and nothing is being driven against a stop. Position it by hand if you like.

Nothing here writes eFuses, changes flash encryption, or touches secure boot. All of those are one-way; none is involved.

## Back up the stock firmware first

Plug in over USB-C and find the port:

```bash
ls /dev/cu.usbmodem*
```

CoreS3 uses native USB, so it appears as `usbmodem`, not `usbserial`. Read the whole chip — substitute the port you found:

```bash
~/.local/bin/pio pkg exec -p tool-esptoolpy -- esptool.py --chip esp32s3 --port /dev/cu.usbmodem101 --baud 1500000 read_flash 0x0 0x1000000 stock-stackchan-backup.bin
```

`pio pkg exec` runs esptool inside PlatformIO's own environment. Calling `esptool.py` directly with the system `python3` fails on a missing `serial` module, because pyserial lives in PlatformIO's virtualenv, not yours.

Keep that file somewhere other than this repo — it is 16 MB and `.gitignore` does not cover it. To restore it later:

```bash
~/.local/bin/pio pkg exec -p tool-esptoolpy -- esptool.py --chip esp32s3 --port /dev/cu.usbmodem101 --baud 1500000 write_flash 0x0 stock-stackchan-backup.bin
```

## Flash

Run these from the repo root. They wrap `pio`, which pipx installed in `~/.local/bin`; `make` on its own lists them all.

Compile without writing anything, to confirm the toolchain is fine:

```bash
make build
```

Then upload:

```bash
make flash
```

Leave the device alone until you see `SUCCESS`, about 20 seconds.

To have the device checked as well, use `make flash-check` instead. It asks before flashing, then asks the device over USB whether it came up: the new build is running, it hasn't crashed or restarted, something is drawn, and the backlight stays on at all five brightness levels. It can't see the panel, so look at it too. `python3 scripts/flash_check.py --check-only` does the check without flashing, but opening the port may restart the device.

CoreS3 resets into download mode on its own; no button holding. If it does not, hold the power button on the left side for about 5 seconds to force a reset and retry.

### Three upload failures this board actually has

The symptoms look like broken hardware and are not. The first two were hit on the first real flash and are fixed in `platformio.ini`. The third needs the reset button.

#### Dies right after "Stub running..."

```
Stub running...
A fatal error occurred: Unable to verify flash chip connection
                        (No serial data received.).
```

esptool normally uploads a small flasher "stub" into RAM and hands control to it. On this board the stub takes over the ESP32-S3's native USB peripheral, and esptool 4.5.1 does not reliably survive that handover — the stub starts and is never heard from again.

`--no-stub` skips it and talks to the ROM bootloader instead, which is already running and cannot fail to hand over. `scripts/no_stub.py` adds the flag, and `platformio.ini` loads it as a **post** script — `builder/main.py` sets `UPLOADERFLAGS` with `env.Replace()`, so a `pre:` script's contribution is discarded.

That script also strips `-z`. esptool disables compression under `--no-stub` by default, but only when the flag was not set explicitly, and PlatformIO sets it explicitly. Removing it lets esptool's own default apply.

It is not slow. A 1.19MB image writes in about 11 seconds at ~890 kbit/s.

It is, however, chatty. The ROM writes in 1KB blocks where the stub uses larger ones, and esptool rewrites its progress line in place only when stdout is a TTY — which it is not, under PlatformIO. So 1.19MB used to print about **1,170 lines of `Writing at 0x...`**. `scripts/upload_filter.py` runs esptool and collapses those into one updating line.

The spinner goes to `/dev/tty` rather than stdout, because PlatformIO pipes the filter's stdout for the same reason it pipes esptool's — writing there would reproduce the problem one layer up. With no controlling terminal, as in CI, it prints every 10% instead. Files under 30 blocks stay silent: the bootloader and partition table finish in a tenth of a second, and their `Wrote N bytes` line already says so.

#### Dies at "Changing baud rate"

```
Stub running...
Changing baud rate to 1500000
A fatal error occurred: No serial data received.
```

**Nothing was written.** That failure happens after the stub loads into RAM and before any flash write, so the device still holds its previous firmware. Reset or power-cycle and it comes back.

The cause is a stale `upload_speed`. CoreS3 uses the ESP32-S3's **native USB** — its port is `/dev/cu.usbmodem*`, not `usbserial`, because there is no UART bridge chip. On native USB CDC the baud rate is fiction: no UART exists to clock it, so the number is something both ends agree to ignore while data moves at USB speed anyway. Asking esptool to renegotiate to 1.5 Mbaud asks the device to do something meaningless, and it does not answer afterwards.

**Deleting `upload_speed` does not fix this.** PlatformIO then falls back to the board definition, and `boards/m5stack-cores3.json` carries `"speed": 921600` — so the renegotiation still happens, just to a different number.

`platformio.ini` therefore states `upload_speed = 115200` explicitly. That exact value works because it is esptool's own `ESP_ROM_BAUD`, and the renegotiation is guarded by `if args.baud > initial_baud:` — an equal value skips `change_baud()` altogether rather than performing a harmless-looking no-op.

It costs no upload time, and this is now measured rather than argued: the image transfers at about **890 kbit/s** while nominally set to 115200 baud — roughly 7.7× what that rate could physically carry. The number is ignored, and the link runs at USB speed.

#### Dies at "Device not configured", then a black screen

```
Took 1.15s to erase flash block
A serial exception error occurred: Could not configure port: (6, 'Device not configured')
```

The Mac lost the USB connection while the app was being written. The old app is already erased by then, so the screen stays black until a flash finishes. Stored settings are in an area the flash skips.

Flashing again on its own failed three times running on 2026-12-29, through a dock and plugged straight into the Mac. This worked on the first try:

1. Hold the reset button on the bottom edge for about three seconds, until a green light comes on inside, then let go. That is download mode, and the screen stays black.
2. Run `make flash` and leave the device alone until `SUCCESS`.
3. If the screen is still black, tap reset once.

*The cause is inference, not proof.* The likely one is a watchdog timer restarting the chip partway through. The ESP32-S3 has two, and esptool 4.5.1's connect code turns off only one. A working app would normally keep the other quiet, and a half-written one can't.

Watch it boot:

```bash
make watch
```

## What a good first boot looks like

This is what actually happened, not a prediction.

```
[Autodetect] board_M5StackChan
[HAL] board=M5StackChan (27) panel=320x240
```

Then the boot screen, then — because NVS is empty — the setup screen with an AP name and password. That is the device working.

If the screen is black but the backlight is on, that is the failure [`display-notes.md`](display-notes.md) is about; go read its diagnosis order rather than guessing.

If the serial log is silent, `ARDUINO_USB_CDC_ON_BOOT=1` means the port only appears once the firmware is running, so an empty monitor means it did not get that far. Re-run the upload and watch for an esptool error.

## Test mode

Some states can't be produced on demand, extra usage most of all. The `stackchan-test` build draws canned readings on the dashboard in place of the real ones and steps to the next every six seconds: plenty left, low, nearly out, seven-day binding, then paying, near cap, and blocked on each window. Everything else runs as usual, including WiFi and the PIN.

```
make flash-test
```

Each state's name is written to the serial log as it appears (`[TEST] 5/9 5-hour paying`). The states are a table in `testUsage()` in `src/main.cpp`. Run `make flash` to go back; stored settings and the token are untouched.

## Getting back

Two ways out, in increasing severity:

- **Wrong PIN, or want to re-provision.** Get the PIN wrong three times, then hold the button on the lockout screen for five seconds. That wipes NVS — WiFi credentials, encrypted token, preferences — and returns you to the setup portal. Flash is untouched.
- **Want the Stack-Chan back.** Restore the backup with the `write_flash`
command above, or reflash M5Stack's published image.
