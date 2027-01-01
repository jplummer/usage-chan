// Device screens for the two-step setup, drawn here first. src/ui.cpp has
// ported all of them except checking(), which waits on the token check.
// Needs lgfx.js, screens.js and qr.js.
(function () {
  const TL = 0, TC = 1, MC = 5;
  const AP = 'UsageChan-A3F2', PASS = 'K7M2QRST';
  const HOST = 'usage-chan.local', IP = '192.168.1.47';

  function text(g, s, x, y, font, color, bg, datum) {
    g.setFont(font); g.setTextDatum(datum); g.setTextColor(color, bg);
    g.drawString(s, x, y);
  }

  // ui.cpp's setupHeadline: the largest of three sizes that fits. A network
  // name can be 32 characters.
  function headline(g, T, s, y, color, datum = TC, big = false) {
    g.setFont(T.title);
    if (!big || g.textWidth(s) > 320 - 16) g.setFont(T.stat);
    if (g.textWidth(s) > 320 - 16) g.setFont(T.small);
    text(g, s, 160, y, g.font, color, T.bg, datum);
  }

  // Step 1. The white runs to the top, left and bottom edges, so the panel's
  // own edge does part of the framing. 29 modules at 6px is 174, which leaves
  // 16px of white at the sides: under the four modules the QR spec asks for,
  // so scan it on the device before trusting it.
  function join(g, T, title = 'STEP 1 OF 2') {
    g.fillScreen(T.bg);
    g.fillRect(0, 0, 206, 240, 0xFFFFFF);
    window.QR.drawQR(g, `WIFI:T:WPA;S:${AP};P:${PASS};;`, 16, 33, 174, false);
    text(g, title, 212, 10, T.small, T.accent, T.bg, TL);
    text(g, "Scan with your", 212, 34, T.small, T.text, T.bg, TL);
    text(g, "phone's Camera", 212, 50, T.small, T.text, T.bg, TL);
    text(g, "app. Tap Join", 212, 66, T.small, T.text, T.bg, TL);
    text(g, "once.", 212, 82, T.small, T.text, T.bg, TL);
    text(g, "Keep the camera", 212, 104, T.small, T.text, T.bg, TL);
    text(g, "here for a", 212, 120, T.small, T.text, T.bg, TL);
    text(g, "second code.", 212, 136, T.small, T.text, T.bg, TL);
    text(g, "or join", 212, 160, T.small, T.dim, T.bg, TL);
    text(g, AP, 212, 176, T.small, T.text, T.bg, TL);
    text(g, 'password', 212, 200, T.small, T.dim, T.bg, TL);
    text(g, PASS, 212, 216, T.small, T.text, T.bg, TL);
  }

  // As soon as the phone joins. The captive portal can't be relied on, and the
  // camera is still aimed here. The white panel changes sides so the second
  // code doesn't look like the first.
  function openPage(g, T) {
    g.fillScreen(T.bg);
    g.fillRect(114, 0, 206, 240, 0xFFFFFF);
    window.QR.drawQR(g, 'http://10.10.10.1', 129, 32, 175, false);
    text(g, 'CONNECTED', 8, 10, T.small, T.accent, T.bg, TL);
    text(g, "Now scan this", 8, 44, T.small, T.text, T.bg, TL);
    text(g, "to open the", 8, 62, T.small, T.text, T.bg, TL);
    text(g, "setup page.", 8, 80, T.small, T.text, T.bg, TL);
    text(g, "or open", 8, 134, T.small, T.dim, T.bg, TL);
    text(g, "10.10.10.1", 8, 152, T.small, T.text, T.bg, TL);
  }

  // Once the page has loaded.
  function joined(g, T, title = 'STEP 1 OF 2') {
    g.fillScreen(T.bg);
    text(g, title, 160, 12, T.small, T.accent, T.bg, TC);
    text(g, 'The setup page is open', 160, 76, T.stat, T.text, T.bg, TC);
    text(g, 'On your phone, enter the details', 160, 108, T.small, T.text, T.bg, TC);
    text(g, 'for your WiFi network.', 160, 126, T.small, T.text, T.bg, TC);
    text(g, 'No page? Open 10.10.10.1', 160, 206, T.small, T.dim, T.bg, TC);
  }

  // uiConnecting() in the firmware, which has no step line.
  function joining(g, T, ssid = 'HomeNet') {
    g.fillScreen(T.bg);
    text(g, 'connecting to', 160, 92, T.small, T.dim, T.bg, MC);
    headline(g, T, ssid, 120, T.text, MC, true);
    text(g, '..', 160, 156, T.small, T.accent, T.bg, MC);
  }

  // Until the phone has read the good news.
  function wifiJoined(g, T, title = 'STEP 1 OF 2', next = 'Look at your phone for the next step.', ssid = 'HomeNet') {
    g.fillScreen(T.bg);
    text(g, title, 160, 12, T.small, T.accent, T.bg, TC);
    text(g, 'Usage-Chan has joined', 160, 62, T.stat, T.text, T.bg, TC);
    headline(g, T, ssid, 90, T.text);
    text(g, next, 160, 126, T.small, T.text, T.bg, TC);
  }

  // Laid out like join().
  function address(g, T) {
    g.fillScreen(T.bg);
    g.fillRect(0, 0, 203, 240, 0xFFFFFF);
    window.QR.drawQR(g, `http://${HOST}`, 14, 32, 175, false);
    text(g, 'STEP 2 OF 2', 208, 10, T.small, T.accent, T.bg, TL);
    text(g, 'Usage-Chan is', 208, 36, T.small, T.text, T.bg, TL);
    text(g, 'on your WiFi.', 208, 52, T.small, T.text, T.bg, TL);
    text(g, 'Wherever your', 208, 80, T.small, T.text, T.bg, TL);
    text(g, 'token is, open', 208, 96, T.small, T.text, T.bg, TL);
    text(g, 'http://', 208, 120, T.small, T.text, T.bg, TL);
    text(g, HOST, 208, 136, T.small, T.text, T.bg, TL);
    text(g, 'or http://', 208, 164, T.small, T.dim, T.bg, TL);
    text(g, IP, 208, 180, T.small, T.text, T.bg, TL);
  }

  // Once the page is open, repeating the address would look out of date.
  function waiting(g, T) {
    g.fillScreen(T.bg);
    text(g, 'STEP 2 OF 2', 160, 12, T.small, T.accent, T.bg, TC);
    text(g, 'Waiting for your token', 160, 76, T.stat, T.text, T.bg, TC);
    text(g, 'Paste it into the page you opened.', 160, 108, T.small, T.text, T.bg, TC);
    text(g, `http://${HOST}`, 160, 206, T.small, T.dim, T.bg, TC);
  }

  function checking(g, T) {
    g.fillScreen(T.bg);
    text(g, 'STEP 2 OF 2', 160, 12, T.small, T.accent, T.bg, TC);
    text(g, 'Checking token', 160, 112, T.title, T.text, T.bg, MC);
    text(g, '..', 160, 150, T.small, T.accent, T.bg, MC);
  }

  function wifiFailed(g, T, title = 'STEP 1 OF 2', ssid = 'HomeNet') {
    g.fillScreen(T.bg);
    text(g, title, 160, 12, T.small, T.accent, T.bg, TC);
    text(g, "Usage-Chan couldn't join", 160, 62, T.stat, T.crit, T.bg, TC);
    headline(g, T, ssid, 90, T.crit);
    text(g, 'Your phone shows why. Try again there.', 160, 126, T.small, T.text, T.bg, TC);
    text(g, 'No page? Open 10.10.10.1', 160, 206, T.small, T.dim, T.bg, TC);
  }

  // Only the WiFi step runs, so it isn't numbered.
  const rejoin = (g, T) => join(g, T, 'RECONNECT WIFI');

  window.STORY = { join, rejoin, openPage, joined, joining, wifiJoined, address, waiting, checking, wifiFailed };
})();
