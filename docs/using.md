# Living with Usage-Chan

*Living document. Updated whenever behaviour or configuration changes — if this drifts from what the device does, that is a bug in the document. Last checked against the firmware on 2026-09-22.*

The device is meant to be glanced at, not operated. Most days you should not touch it. This covers the times you do.

## What is on screen

Two columns that fill from the bottom, and three circles down the right-hand side.

**Fill is what's left.** Each bar empties downward as you spend, so its bottom edge is exhaustion. Both bars keep the same height in every state, so the screen doesn't twitch at the moment it has something to say.

**The columns never trade places.** The five-hour window is always the wide bar on the right, with the headline beside it. The seven-day window is always the thin bar on the left, with a small `69% left` under its title. The server names the binding limit in every response, and that window's title lights up: white for the five-hour window, and the bar's own color for the seven-day one. The seven-day bar is divided into sevenths – a scale for reading the diamond, not days of the week, because the window doesn't start at midnight.

**The diamond is your pace** – where an even burn would have you right now. A word beside it says how far off you are: `well behind`, `a bit behind`, `on pace`, `a bit ahead`, or `well ahead`. Behind is dim, however little remains; ahead takes the warning colors, and the bar's fill color follows the same reading. There's no "you are at 60%" warning, because being at 60% with time to spare is fine and being at 60% early is not.

**Every row holds one kind of fact.** The headline is always what's left of the five-hour window (`62% left`), and the reset time for each window always sits at the bottom of its column. When a bar turns orange or red because you're ahead of pace, its amount takes the same color, so the words read as belonging to that bar.

**Extra usage turns the bar into a vessel.** When your plan bills past the quota, the binding window's bar draws an outline holding whatever the extra-usage allowance has left, with a mark inside the bottom of the bar: `$` while you're paying, a red X when you're blocked. That window's amount is replaced by `paying`, `near cap`, or `blocked`, and its footnote shows when the allowance resets. A blocked five-hour bar gives the reason under the headline when the server sends one; the seven-day column has no room for it. There's no diamond or pace word on this bar: once you're paying, what matters is how much is left.

**The circles are menu, signal, and refresh.** The menu circle opens the menu; tapping anywhere else on the dashboard does nothing. The signal circle is WiFi strength. The refresh circle is a ring that fills clockwise as the next fetch comes due, and it turns into a spinner while one is in flight. A failed fetch shows an X in the warning color for five seconds, then the countdown returns in the same color and stays that way until a fetch succeeds.

> The utilization figures come straight from Anthropic; so does the answer to
> which window is binding. If they disagree with `claude /usage`, believe
> `claude /usage` and please open an issue.

**Reset times show as durations until a timezone is set.** `tzMin` defaults to 0, which is a legitimate offset rather than a marker for "unknown", so a wall clock would silently render seven or eight hours wrong. Once one is set, the five-hour reset shows a time (`3:40pm`), the seven-day one a day and hour (`Wed 3pm`), and the extra-usage one a date (`Jan 31`), all local. Extra usage resets at midnight UTC on the 1st, so in the Americas that's the last day of the month before. Nothing can choose a timezone yet — that arrives with the menu, and the clocks light up then.

## The controls

The board's physical buttons are reset (which reboots the chip without firmware seeing it) and soft power (not wired to anything yet), so everything happens on the panel. Two input styles coexist:

**The dashboard has one button.** Tap the menu button at the top right to open the menu. An X takes its place while the menu is open; tap it, or anywhere outside the row, to close.

The menu has one row, Brightness: five dots at the right end, tap one. Refresh interval, Network, and Control panel rows used to sit under it and did nothing, so they are gone until they do something. The version is in the menu header.

The row is 46 pixels tall because 34-pixel rows were too small to hit reliably — this panel is around 160 px/inch, so that is about 5.4mm against the 7mm a fingertip wants. It starts 56 pixels down so that the X keeps the same touch zone the menu button has.

**PIN entry is a keypad.** Ten keys in the usual phone layout, with backspace at bottom right. Four dots fill as digits land and no digit is ever shown; the fourth digit submits, so there's no confirm key. A wrong PIN locks entry for five seconds, and the lockout doubles with each failure, up to about 21 minutes after the ninth. Ten wrong PINs wipe the stored credentials. From the third miss the lockout screen offers a factory reset, and from the fifth it counts down the tries left before the wipe.

**Factory reset is on the lockout screen:** get the PIN wrong three times, then hold the button on the lockout screen for five seconds. A red countdown and progress bar replace the clock as you hold. Let go before it finishes and nothing happens.

Brightness is chosen from five dots, the live one filled, and the choice survives a reboot. There is no off. Earlier firmware had one, and because brightness is persisted, a device that stored it booted dark forever with no visible way back: indistinguishable from broken hardware. The lowest dot is dim, not dark.

Brightness starts at the middle dot, and setup does not ask about it.

> **If your screen is dark and the device seems alive**, it is from firmware
> before the fix. Flash the current firmware, which comes up visible.

> **Changed.** Refresh-now used to be a button. It is not currently reachable —
> the poll runs on its own five-minute schedule and the menu has no row for it. Given
> that Anthropic's usage surfaces rate-limit hard and manual refreshes make that
> worse, this is not urgent to restore.

## Configuration

Everything is set once, during setup. **There is currently no way to change a setting without a factory reset**, apart from brightness. That is the largest gap in the product today and the LAN settings panel is the fix — see `plan.md`.

| Setting | Range | Changeable now? |
|---|---|---|
| Brightness | five dots | Yes, in the menu |
| Refresh interval | 5 min | No. A device set up with older firmware keeps the interval chosen then, if it is between 2 and 15 minutes |
| WiFi credentials | | Only when the saved network fails at boot, which reopens WiFi setup and keeps the token |
| Token | | No. Factory reset only |
| PIN | | No. Factory reset only |

## Why five minutes

Two independent reasons, and they agree.

**It cannot show you more.** The 5-hour window is 300 minutes long. Even at a burn rate that would exhaust the whole thing, a whole-percent number moves once every three minutes. The 7-day window moves 1% per 100 minutes. Polling faster measures noise. The countdowns don't need polling at all — they are computed locally from a stored reset time, which is why the screen updates every second between fetches.

**The server does not like it.** Anthropic's usage surfaces rate-limit hard. The most widely used desktop client polls on a fixed five-minute cadence with no setting to change it, locks itself out for five minutes after a 429, and warns users in its own interface that manual refreshes make things worse.

Every poll is also a real API call, so the monitor spends a sliver of the budget it reports on. Not much — a `max_tokens: 1` call is roughly ten tokens — but the device is part of the measurement, which is a reason to sample politely.

Earlier firmware shipped a 60-second default by accident: `config.h` said 120 but the setup portal had 60 pre-selected, and the portal won. Devices set up before the fix made 1,440 calls a day.

**Flashing the new firmware repairs them**, and your token, PIN and WiFi survive it. A stored interval outside the current range is treated as stale — a value written against a schema that no longer exists is not information — so it falls back to the default rather than clamping to the nearest legal number, which would have left a device at 2 minutes that nobody chose. There is no over-the-air update, so this means a USB-C cable. Getting all the way to 300s needs a re-provision, which today means a factory reset.

## When something is wrong

The device is deliberately loud about not knowing things, rather than showing a confident stale number, and it says so in proportion to how much it doesn't know.

**One failed fetch changes almost nothing.** The numbers stay in plain view – they were true when they arrived and are still worth reading. The refresh circle shows an X for five seconds, then counts down to the next attempt, both in the warning color, until a fetch succeeds.

**Two conditions veil the screen**, because they can't get better on their own: WiFi down for more than 10 seconds, or three failed fetches in a row with WiFi up. A dimming layer goes over the dashboard with a panel on top saying `no network` or `API error`, and how old the readings behind it are. The numbers stay visible through it, and the menu still works.

| What you see | Meaning | What to do |
|---|---|---|
| Refresh X, then a warning-colored countdown | A fetch failed; the next one is scheduled | Nothing, unless it persists |
| `no network` veil | WiFi down for more than 10 seconds | Check WiFi |
| `API error` veil | Three failed fetches in a row with WiFi up | Usually transient. If it lasts, the token may have expired – see below |
| `--` as the headline | No data at all this session | Wait for the first fetch, then check WiFi and token |
| No reset time on a bar | No reset time yet, or the clock hasn't synced | Should resolve within a minute of boot. NTP retries with backoff |

**The screen doesn't say why a fetch failed yet.** The reason goes to the serial log as a `[FETCH]` line. `auth_failed` means the token was rejected, usually because it expired: re-run `claude setup-token`, factory reset, and set up again. `no_usage_h_200` means the plan publishes no usage headers, which is expected on Enterprise and API-billed accounts. `http_-1` is a network or TLS failure. Showing the reason on the device belongs in the menu.

A fetch takes about **2.7 seconds**, measured on hardware, and runs on the second core, so the screen stays live throughout, including touch.

## Things it deliberately does not show

Not oversights — these are decisions, recorded in `docs/design-decisions.md`.

**Dollars, and token counts per day.** Not available to a standalone device at any price. Those figures are computed by reading Claude Code's session logs on your Mac and multiplying by a pricing table; no Anthropic endpoint has them. Desktop tools that show them are reading `~/.claude/projects/**/*.jsonl`.

**Context window fullness for the chat you are in.** A real need, and outside what any device off your machine can see.

**A face, expressions, or servo movement.** Phase 2. The functional device comes first.

## Getting back to a clean state

Get the PIN wrong three times, then hold **Hold to erase and reset** on the lockout screen for five seconds. Wipes WiFi credentials, the encrypted token, and preferences. The firmware stays. You will need your token again.
