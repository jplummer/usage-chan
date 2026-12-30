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

  // Step 1. The white runs to the top, left and bottom edges, so the panel's
  // own edge does part of the framing. 29 modules at 6px is 174, which leaves
  // 16px of white at the sides: under the four modules the QR spec asks for,
  // so scan it on the device before trusting it.
  function join(g, T, title = 'STEP 1 OF 2') {
    g.fillScreen(T.bg);
    g.fillRect(0, 0, 206, 240, 0xFFFFFF);
    window.QR.drawQR(g, `WIFI:T:WPA;S:${AP};P:${PASS};;`, 16, 33, 174, false);
    text(g, title, 212, 10, T.small, T.accent, T.bg, TL);
    text(g, "Scan with your", 212, 36, T.small, T.text, T.bg, TL);
    text(g, "phone's Camera", 212, 52, T.small, T.text, T.bg, TL);
    text(g, "app. Tap Join", 212, 68, T.small, T.text, T.bg, TL);
    text(g, "once.", 212, 84, T.small, T.text, T.bg, TL);
    text(g, "Keep the camera", 212, 108, T.small, T.text, T.bg, TL);
    text(g, "here for a", 212, 124, T.small, T.text, T.bg, TL);
    text(g, "second code.", 212, 140, T.small, T.text, T.bg, TL);
    text(g, "or join", 212, 158, T.small, T.dim, T.bg, TL);
    text(g, AP, 212, 174, T.small, T.text, T.bg, TL);
    text(g, 'password', 212, 196, T.small, T.dim, T.bg, TL);
    text(g, PASS, 212, 212, T.small, T.text, T.bg, TL);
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
    text(g, 'Phone connected', 160, 76, T.stat, T.text, T.bg, TC);
    text(g, 'Pick your WiFi network on the phone', 160, 108, T.small, T.dim, T.bg, TC);
    text(g, 'No page? Open 10.10.10.1', 160, 206, T.small, T.dim, T.bg, TC);
  }

  function joining(g, T) {
    g.fillScreen(T.bg);
    text(g, 'STEP 1 OF 2', 160, 12, T.small, T.accent, T.bg, TC);
    text(g, 'connecting to', 160, 92, T.small, T.dim, T.bg, MC);
    text(g, 'HomeNet', 160, 120, T.title, T.text, T.bg, MC);
    text(g, '..', 160, 156, T.small, T.accent, T.bg, MC);
  }

  // Until the phone has read the good news.
  function wifiJoined(g, T) {
    g.fillScreen(T.bg);
    text(g, 'CONNECTED', 160, 12, T.small, T.accent, T.bg, TC);
    text(g, 'HomeNet', 160, 100, T.title, T.text, T.bg, TC);
  }

  function address(g, T) {
    g.fillScreen(T.bg);
    text(g, 'STEP 2 OF 2', 160, 12, T.small, T.accent, T.bg, TC);
    text(g, 'On HomeNet. Now open', 160, 38, T.small, T.dim, T.bg, TC);
    text(g, HOST, 160, 58, T.stat, T.text, T.bg, TC);
    text(g, `or ${IP}`, 160, 88, T.small, T.dim, T.bg, TC);
    g.fillRect(96, 112, 128, 128, 0xFFFFFF);
    window.QR.drawQR(g, `http://${HOST}`, 110, 126, 100, false);
  }

  // Once the page is open, repeating the address would look out of date.
  function waiting(g, T) {
    g.fillScreen(T.bg);
    text(g, 'STEP 2 OF 2', 160, 12, T.small, T.accent, T.bg, TC);
    text(g, 'Waiting for your token', 160, 76, T.stat, T.text, T.bg, TC);
    text(g, 'Paste it into the page you opened', 160, 108, T.small, T.dim, T.bg, TC);
    text(g, HOST, 160, 206, T.small, T.dim, T.bg, TC);
  }

  function checking(g, T) {
    g.fillScreen(T.bg);
    text(g, 'STEP 2 OF 2', 160, 12, T.small, T.accent, T.bg, TC);
    text(g, 'Checking token', 160, 112, T.title, T.text, T.bg, MC);
    text(g, '..', 160, 150, T.small, T.accent, T.bg, MC);
  }

  function wifiFailed(g, T, title = 'STEP 1 OF 2') {
    g.fillScreen(T.bg);
    text(g, title, 160, 12, T.small, T.accent, T.bg, TC);
    text(g, "Couldn't join HomeNet", 160, 76, T.stat, T.crit, T.bg, TC);
    text(g, 'Your phone says why', 160, 108, T.small, T.text, T.bg, TC);
    text(g, 'No page? Open 10.10.10.1', 160, 206, T.small, T.dim, T.bg, TC);
  }

  // Only the WiFi step runs, so it isn't numbered.
  const rejoin = (g, T) => join(g, T, 'RECONNECT WIFI');

  window.STORY = { join, rejoin, openPage, joined, joining, wifiJoined, address, waiting, checking, wifiFailed };
})();
