// Serves the real provisioning portal HTML -- extracted live from
// src/provision.cpp, so it can never go stale -- against a fake device, so
// every outcome of the credential test can be looked at in a browser without
// flashing anything or having a wrong password to hand.
//
//   node tools/portal-mock.js            # both check out
//   node tools/portal-mock.js token-bad  # 401
//   node tools/portal-mock.js drop       # the phone falls off the AP mid-test
//   node tools/portal-mock.js --list
//
// Then open http://localhost:8781 and press the button. PORT= moves it; 8080
// is deliberately not the default, since an Eleventy dev server lives there.
//
// The timings copy the device's: a scan of a couple of seconds, a join of
// four, then a TLS round trip. The `drop` case is the one worth watching --
// it stops answering for six seconds in the middle, the way the real thing
// does when the access point follows the station to another channel.
const http = require('http');
const fs = require('fs');
const path = require('path');

const SRC = path.join(__dirname, '..', 'src', 'provision.cpp');
const PORT = +(process.env.PORT || 8781);
const PENDING = 0, OK = 1, BAD = 2, UNKNOWN = 3, SKIPPED = 4;

const SCENARIOS = {
  'ok':            { token: OK,      msg: 'Token accepted. Five-hour window 34% used, seven-day 31%.' },
  'token-bad':     { token: BAD,     msg: 'Token rejected (HTTP 401). Run claude setup-token again and paste the new one.' },
  'token-429':     { token: UNKNOWN, msg: 'Anthropic rate-limited the test (HTTP 429). That is not a verdict on the token. Wait a minute and test again, or save anyway.' },
  'no-headers':    { token: UNKNOWN, msg: 'Token accepted, but this account publishes no usage headers, so the device will have nothing to show. Known on Enterprise and API-billed accounts.' },
  'unreachable':   { token: UNKNOWN, msg: 'No verdict: could not reach api.anthropic.com (http_-1). The network joined, so this is the path out, not the token.' },
  'wifi-notfound': { wifiFail: 2000, wifiMsg: 'No network called "Plummer" is in range. Check the spelling -- and note this radio is 2.4 GHz only, so a 5 GHz-only network never appears.' },
  'wifi-badpass':  { wifiFail: 7000, wifiMsg: '"Plummer" refused the password.' },
  'reconfig':      { token: SKIPPED, msg: 'Not tested: the stored token is being kept, and it cannot be read without the PIN.', reconfig: true },
  'drop':          { token: OK,      msg: 'Token accepted. Five-hour window 34% used, seven-day 31%.', blackout: [3000, 9000] },
  'stall':         { stall: true },
};

const name = (process.argv[2] || 'ok').replace(/^--/, '');
if (name === 'list' || !SCENARIOS[name]) {
  if (name !== 'list') console.error('unknown scenario: ' + name + '\n');
  console.log('scenarios:\n  ' + Object.keys(SCENARIOS).join('\n  '));
  process.exit(name === 'list' ? 0 : 2);
}
const S = SCENARIOS[name];

function portalHtml() {
  const src = fs.readFileSync(SRC, 'utf8');
  const m = src.match(/R"rawhtml\(([\s\S]*?)\)rawhtml"/);
  if (!m) throw new Error('could not find SETUP_HTML in ' + SRC);
  return m[1];
}

let started = 0;

function status() {
  const t = started ? Date.now() - started : 0;
  const hop = t > 2000;
  if (!started) return { phase: 0, busy: false, hop: false, wifi: PENDING, token: PENDING, wifiMsg: '', tokenMsg: '' };
  if (S.stall) return { phase: 1, busy: true, hop, wifi: PENDING, token: PENDING, wifiMsg: 'Looking for the network...', tokenMsg: 'Waiting for the network.' };

  if (S.wifiFail) {
    if (t < 2000) return { phase: 1, busy: true, hop: false, wifi: PENDING, token: PENDING, wifiMsg: 'Looking for the network...', tokenMsg: 'Waiting for the network.' };
    if (t < S.wifiFail) return { phase: 2, busy: true, hop, wifi: PENDING, token: PENDING, wifiMsg: 'Found it on channel 6, -52 dBm. Joining...', tokenMsg: 'Waiting for the network.' };
    return { phase: 4, busy: false, hop: false, wifi: BAD, token: SKIPPED, wifiMsg: S.wifiMsg, tokenMsg: 'Not tested: the token test needs the network first.' };
  }

  if (t < 2000) return { phase: 1, busy: true, hop: false, wifi: PENDING, token: PENDING, wifiMsg: 'Looking for the network...', tokenMsg: 'Waiting for the network.' };
  if (t < 7000) return { phase: 2, busy: true, hop, wifi: PENDING, token: PENDING, wifiMsg: 'Found it on channel 6, -52 dBm. Joining...', tokenMsg: 'Waiting for the network.' };
  const joined = 'Joined "Plummer" -- -54 dBm, channel 6, address 10.0.0.42.';
  if (t < 11000) return { phase: 3, busy: true, hop: false, wifi: OK, token: PENDING, wifiMsg: joined, tokenMsg: 'Asking Anthropic...' };
  return { phase: 4, busy: false, hop: false, wifi: OK, token: S.token, wifiMsg: joined, tokenMsg: S.msg };
}

http.createServer((req, res) => {
  const url = req.url.split('?')[0];
  const blacked = S.blackout && started &&
                  Date.now() - started > S.blackout[0] && Date.now() - started < S.blackout[1];

  if (url === '/verify-status' && blacked) { req.socket.destroy(); return; }   // off the air

  if (url === '/') {
    res.writeHead(200, { 'Content-Type': 'text/html' });
    res.end(portalHtml());
  } else if (url === '/portal-info') {
    res.writeHead(200, { 'Content-Type': 'application/json' });
    res.end(JSON.stringify({ reconfig: !!S.reconfig }));
  } else if (url === '/verify' && req.method === 'POST') {
    req.resume();
    started = Date.now();
    console.log(`[mock] test started (${name})`);
    res.writeHead(200, { 'Content-Type': 'text/plain' });
    res.end('started');
  } else if (url === '/verify-status') {
    res.writeHead(200, { 'Content-Type': 'application/json' });
    res.end(JSON.stringify(status()));
  } else if (url === '/provision' && req.method === 'POST') {
    req.resume();
    console.log('[mock] saved and "rebooting"');
    res.writeHead(200, { 'Content-Type': 'text/plain' });
    res.end('OK');
  } else {
    res.writeHead(404); res.end();
  }
}).listen(PORT, () => console.log(`portal mock on http://localhost:${PORT}  (scenario: ${name})`));
