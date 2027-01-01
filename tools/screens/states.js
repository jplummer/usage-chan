// Device states docs/sim/screens.html leaves out: the other end of each range,
// and the longest text each slot can be handed. Runs inside that page and uses
// its helpers, so a screen drawn there and here is the same screen.
// Ids start with X so they never collide with the D numbers used in notes.
(() => {
  const LONG = 'Our Very Long Home Network Name!';          // 32, the WiFi limit
  const WIDE = 'WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW';          // and its widest
  // Reasons Claude can send, as far as known; the longest is the point.
  const LONGEST_REASON = 'org_service_zero_credit_limit';
  const list = [
    // Connecting, in motion and with long names
    ['Joining, long name', (g, T) => STORY.joining(g, T, LONG)],
    ['Joining, widest name', (g, T) => STORY.joining(g, T, WIDE)],
    ['Join failed, long name', (g, T) => STORY.wifiFailed(g, T, 'STEP 1 OF 2', LONG)],
    ['Joined, widest name', (g, T) => STORY.wifiJoined(g, T, 'STEP 1 OF 2', 'Look at your phone for the next step.', WIDE)],
    // Keypad and lockout
    ['Keypad, all four digits', (g, T) => SCREENS.pin(g, T, { entered: 4, pressed: -1 })],
    ['Keypad, finger on backspace', (g, T) => SCREENS.pin(g, T, { entered: 1, pressed: 10 })],
    ['Holding to reset, fifth miss', lock(5, 80, 4900)],
    // Menu
    ['Menu, dimmest', (g, T) => SCREENS.menu(g, T, { highlight: -1, brightness: 0 })],
    ['Menu, finger on the row', (g, T) => SCREENS.menu(g, T, { highlight: 0, brightness: 4 })],
    // Dashboard: both ends of both bars
    ['Nothing used', dash({ h5: 0, e5: 0, d7: 0, e7: 0, reset5: 'in 4h 59m', reset7: 'in 6d 23h' })],
    ['Both used up', dash({ h5: 100, e5: 1, d7: 100, e7: 1, reset5: 'resetting', reset7: 'resetting' })],
    ['7-day well ahead, at the top', dash({ d7: 40, e7: 0.02, sevenBinds: true, reset7: 'in 6d 20h' })],
    ['Clock times', dash({ reset5: '12:59pm', reset7: 'Wed 12pm' })],
    // Extra usage, late in the window, where the diamond nears the mark
    ['Paying, late in the window', dash({ h5: 100, e5: 0.93, reset5: 'in 21m', overage: extra('allowed', 0.6) })],
    ['Blocked, late in the window', dash({ h5: 100, e5: 0.93, reset5: 'in 21m', overage: extra('rejected', 0, 'out_of_credits') })],
    ['7-day paying, late', dash({ d7: 100, e7: 0.93, reset7: 'in 11h 45m', sevenBinds: true, overage: extra('allowed', 0.6) })],
    ['7-day blocked, late', dash({ d7: 100, e7: 0.93, reset7: 'in 11h 45m', sevenBinds: true, overage: extra('rejected', 0, 'out_of_credits') })],
    ['Blocked, longest reason', five(extra('rejected', 0, LONGEST_REASON))],
    ['Extra usage, all left', five(extra('allowed', 1))],
    ['Extra usage, unknown status', five(extra('something_new', 0.5))],
    ['Extra usage, clock times', dash({ h5: 100, e5: 0.8, reset5: '12:59pm', reset7: 'Wed 12pm', overage: { ...extra('allowed', 0.6), resetTxt: 'Mar 30' } })],
    ['7-day extra usage, clock times', dash({ d7: 100, e7: 0.8, reset5: '12:59pm', reset7: 'Wed 12pm', sevenBinds: true, overage: { ...extra('allowed', 0.6), resetTxt: 'Mar 30' } })],
    // Control column
    ['Signal, two bands', dash({ rssi: -65 })],
    ['Signal, one band', dash({ rssi: -80 })],
    ['No link yet, before the veil', dash({ rssi: 0 })],
    ['Refreshing over a good reading', dash({ fetching: true, spinPhase: 5 })],
    ['Counting down after a failure', dash({ refreshFailing: true, pollFrac: 0.7 })],
    ['Just refreshed', dash({ pollFrac: 0 })],
    // Veil with no reading behind it, and over the busiest screen
    ['No network, nothing read yet', dash({ ok: false, smoke: 'wifi', rssi: 0, ageTxt: null })],
    ['Claude not answering, blocked', dash({ h5: 100, e5: 0.8, overage: extra('rejected', 0, 'out_of_credits'), smoke: 'api', refreshFailing: true, ageTxt: '120h' })],
  ];
  return list.map(([title, draw], i) => ({ id: 'X' + (i + 1), title, draw }));
})()
