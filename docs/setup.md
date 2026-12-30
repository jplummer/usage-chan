# Setting up Usage-Chan

*Living document. Updated whenever the setup flow changes — if this drifts from what the device does, that is a bug in the document. Last checked against firmware 0.1.0.*

Setup happens once. It takes about five minutes, and four of those are waiting for things to reboot.

## Before you start

You need your home WiFi password, a phone, and whichever computer or phone can give you a Claude token. The token comes second, once the device is on your WiFi, so there's nothing to copy in advance.

You will invent a **4-digit PIN** during setup. It is the encryption key for the token, it is never stored anywhere, and the device asks for it at every boot. Forgetting it means a factory reset and a fresh token.

## 1. Flash the firmware

See [`flashing.md`](flashing.md), which covers what gets written and what it overwrites. Short version:

```bash
make flash
```

**There is no over-the-air update.** Every firmware change means a USB-C cable. Settings survive a reflash — NVS sits between the written regions and is not touched — so updating an already-configured device does not mean setting it up again.

## 2. Put the device on your WiFi

The device opens its own WiFi network and shows a code for joining it.

1. Scan the code with your phone's Camera app and tap Join once. Other scanner apps can try to join twice, and the phone then reports a failure even though it's connected.
2. Keep the camera there. As soon as the phone joins, the device shows a second code, which opens the setup page. The phone may open that page by itself first, and either is fine.
3. Pick your network, enter its password, and tap Connect. Keep the page open while the device tries it. A wrong password is reported on the page after about seven seconds, and you can try again.

From a computer or an older phone, join `UsageChan-XXXX` with the password shown beside the code, then open **http://10.10.10.1**.

**2.4 GHz only.** The device has no 5 GHz radio, so a 5 GHz network won't be in the list.

If the phone goes back to your own WiFi partway through, the device shows the first code again.

## 3. Give it your token

The device now shows an address on your home network, **http://usage-chan.local**, with its IP address below in case the name doesn't work. Open it on whichever computer or phone has your token: type it on a computer, including the `http://`, or scan the code with a phone. You're on your own WiFi, so the internet works as usual.

```bash
claude setup-token
```

That prints a token beginning `sk-ant-oat01-`. It's good for a year.

| Field | Notes |
|---|---|
| Token | The string you copied. Line breaks picked up from the terminal are removed |
| PIN | Exactly four digits. It encrypts the token, and is never saved itself |

Save. The device encrypts the token with your PIN, writes the encrypted token to flash, and reboots. It doesn't check the token with Claude first; a bad one shows up as `API not answering` on the dashboard.

The page isn't encrypted, so the token crosses your home network in the clear, once. On an open network, anyone nearby could read it.

If the power goes out between steps 2 and 3, the device comes back at step 3.

## 4. Enter the PIN

The device asks for the PIN at every boot, including this one.

The screen shows a keypad. Tap four digits; four dots fill as they land, and the fourth digit submits, so there's no confirm key. Backspace is at bottom right. Then it connects, syncs the clock, and fetches.

If NTP is slow the boot continues anyway and keeps retrying in the background, so a stubborn network delays the countdowns rather than wedging the device.

## 5. Check it

Two columns filling from the bottom – a wide one for the window that binds, usually the five-hour – with a diamond and a pace word on each, and three circles down the right. Cross-check the numbers against `claude /usage` on your Mac, or OpenUsage if you run it. [`using.md`](using.md) explains what the diamond means.

## When setup goes wrong

| What you see | What it means |
|---|---|
| Black screen, backlight on | Library version problem, not your fault. See [`display-notes.md`](display-notes.md) |
| Nothing on the serial monitor | CoreS3 uses native USB, so the port only appears once firmware runs. An empty monitor means it did not get that far — re-run the upload and watch for an esptool error |
| Upload dies at "Changing baud rate" | A stale `upload_speed` on a native-USB board. Nothing was written; reset and see [`flashing.md`](flashing.md) |
| "Couldn't join" your network | The setup page says why. Usually a wrong password, or a network that is only 5 GHz |
| "RECONNECT WIFI" | The saved network didn't answer for 20 seconds at boot. Same as step 2. Your token and PIN are kept |
| `usage-chan.local` won't open | Type the `http://` too, because `https` doesn't work. If it still won't open, use the IP address below it, and check that you're on the same network as the device |
| `API not answering` over the dashboard | Three fetches failed in a row. The serial log's `[FETCH]` line says why: `auth_failed` is a rejected token, most likely expired (tokens last a year); `no_usage_h_200` means this plan publishes no usage headers, expected on Enterprise and API-billed accounts |
| Wrong PIN | Lockout starts at 5s and doubles with each failure. **Ten wrong attempts wipes the credentials** |

## Starting over

Get the PIN wrong three times, on purpose if you know it, then hold **Hold to erase and reset** on the lockout screen for five seconds. A countdown runs above the button as you hold; let go to cancel. Getting there takes about 15 seconds of lockouts. That wipes stored settings — WiFi, token, preferences — and returns you to step 2. The firmware is untouched.

With the device plugged into a computer that has this repo, `make erase` does the same thing without the wrong PINs. It asks before erasing anything.
