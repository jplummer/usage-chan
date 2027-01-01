// Renders every simulator screen in a headless browser, saves a PNG of each,
// and checks the device's own screens. Run from the repo root:
//
//     node tools/screens/run.js <name>            e.g. before, after
//     node tools/screens/run.js --sheet before after
//
// Output goes to build/screens/<name>/. Exits 1 if a check fails. Needs no
// packages: it talks to a Chromium already on this Mac over its debug port.
'use strict';
const fs = require('fs');
const os = require('os');
const path = require('path');
const { spawn } = require('child_process');
const { pathToFileURL } = require('url');

const root = path.resolve(__dirname, '../..');
const outRoot = path.join(root, 'build/screens');
// SIM_DIR renders another copy of the simulator, such as an older commit's.
const simDir = process.env.SIM_DIR || path.join(root, 'docs/sim');

function findBrowser() {
  if (process.env.CHROME) return process.env.CHROME;
  const cache = path.join(os.homedir(), 'Library/Caches/ms-playwright');
  const shells = fs.existsSync(cache) ? fs.readdirSync(cache).filter(d => d.startsWith('chromium_headless_shell-')).sort().reverse() : [];
  const found = shells.map(d => path.join(cache, d, 'chrome-headless-shell-mac-arm64/chrome-headless-shell'))
    .concat('/Applications/Google Chrome.app/Contents/MacOS/Google Chrome').find(p => fs.existsSync(p));
  if (!found) throw new Error('No Chrome found. Set CHROME to its path.');
  return found;
}

async function openBrowser() {
  const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'usage-chan-screens-'));
  const proc = spawn(findBrowser(), ['--headless', '--remote-debugging-port=0', '--no-first-run',
    '--hide-scrollbars', `--user-data-dir=${profile}`, 'about:blank'], { stdio: ['ignore', 'ignore', 'pipe'] });
  const close = async () => {
    const gone = new Promise(done => proc.exitCode !== null ? done() : proc.once('exit', done));
    proc.kill(); await gone;
    fs.rmSync(profile, { recursive: true, force: true, maxRetries: 5, retryDelay: 100 });
  };
  try {
    const url = await new Promise((yes, no) => {
      let log = '';
      const timer = setTimeout(() => no(new Error('The browser did not start:\n' + log)), 20000);
      proc.stderr.on('data', d => { log += d; const m = log.match(/ws:\/\/\S+/); if (m) { clearTimeout(timer); yes(m[0]); } });
      proc.once('exit', code => { clearTimeout(timer); no(new Error(`The browser quit (${code}):\n` + log)); });
    });
    const ws = new WebSocket(url), waiting = new Map();
    let id = 0;
    await new Promise((yes, no) => { ws.onopen = yes; ws.onerror = () => no(new Error('Could not reach the browser')); });
    ws.onmessage = e => {
      const m = JSON.parse(e.data), w = waiting.get(m.id);
      if (!w) return;
      waiting.delete(m.id);
      m.error ? w.no(new Error(m.error.message)) : w.yes(m.result);
    };
    const call = (method, params = {}, sessionId) => new Promise((yes, no) => {
      waiting.set(++id, { yes, no });
      ws.send(JSON.stringify({ id, method, params, sessionId }));
    });
    return { call, close };
  } catch (e) { await close(); throw e; }
}

async function openPage(browser, file, width = 1280) {
  const { targetId } = await browser.call('Target.createTarget', { url: 'about:blank' });
  const { sessionId } = await browser.call('Target.attachToTarget', { targetId, flatten: true });
  const send = (m, p) => browser.call(m, p, sessionId);
  await send('Emulation.setDeviceMetricsOverride', { width, height: 1000, deviceScaleFactor: 1, mobile: false });
  const run = async expression => {
    const r = await send('Runtime.evaluate', { expression, returnByValue: true, awaitPromise: true });
    if (r.exceptionDetails) throw new Error(r.exceptionDetails.exception?.description || r.exceptionDetails.text);
    return r.result.value;
  };
  await send('Page.navigate', { url: pathToFileURL(file).href });
  for (let i = 0; ; i++) {
    if (await run(`document.readyState === 'complete' && location.protocol === 'file:'`)) break;
    if (i > 200) throw new Error(file + ' did not load');
    await new Promise(r => setTimeout(r, 50));
  }
  return { send, run };
}

async function screenshot(page, selector, file) {
  const box = await page.run(`(() => { const r = document.querySelector(${JSON.stringify(selector)}).getBoundingClientRect();
    return { x: r.x + scrollX, y: r.y + scrollY, width: r.width, height: r.height }; })()`);
  const { data } = await page.send('Page.captureScreenshot', { format: 'png', captureBeyondViewport: true, clip: { ...box, scale: 1 } });
  fs.writeFileSync(file, Buffer.from(data, 'base64'));
}

const slug = s => s.toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-|-$/g, '');

async function shoot(browser, name) {
  const out = path.join(outRoot, name);
  fs.rmSync(out, { recursive: true, force: true });
  fs.mkdirSync(out, { recursive: true });
  const page = await openPage(browser, path.join(simDir, 'screens.html'));
  await page.run(fs.readFileSync(path.join(__dirname, 'checks.js'), 'utf8'));
  // Same numbering as the page: D1, D2... unless a screen carries its own id.
  const count = await page.run(`window.SHOTS = (() => {
    const n = {}, shots = [];
    for (const part of PARTS) for (const [title, , what, fixed] of part.s) {
      if (!fixed) n[part.k] = (n[part.k] || 0) + 1;
      shots.push({ id: fixed || part.k + n[part.k], title, draw: typeof what === 'function' ? what : null });
    }
    return shots.concat(${fs.readFileSync(path.join(__dirname, 'states.js'), 'utf8').replace(/^\/\/.*\n/gm, '')});
  })(), SHOTS.length`);

  const report = [];
  await new Promise(r => setTimeout(r, 1200));   // the setup pages settle at 500ms
  for (let i = 0; i < count; i++) {
    const shot = await page.run(`(() => { const s = SHOTS[${i}];
      return { id: s.id, title: s.title, ...(s.draw ? SCREENCHECK.run(s.draw, T) : {}) }; })()`);
    const file = `${shot.id}-${slug(shot.title)}.png`;
    if (shot.png) fs.writeFileSync(path.join(out, file), Buffer.from(shot.png, 'base64'));
    else {
      await screenshot(page, `#${shot.id} iframe`, path.join(out, file));
      // The phone pages get one check: nothing wider than the page.
      const wide = await page.run(`(() => { const d = document.querySelector('#${shot.id} iframe').contentDocument.documentElement; return d.scrollWidth - d.clientWidth; })()`);
      shot.problems = wide > 0 ? [['clipped', 'page', `${wide}px wider than the phone`]] : [];
      shot.notes = []; shot.pairs = [];
    }
    delete shot.png;
    report.push({ ...shot, file });
  }
  fs.writeFileSync(path.join(out, 'report.json'), JSON.stringify(report, null, 1));
  return report;
}

// Every screen whose picture changed, before beside after, then the rest.
async function sheet(browser, a, b) {
  const read = n => JSON.parse(fs.readFileSync(path.join(outRoot, n, 'report.json'), 'utf8'));
  const A = new Map(read(a).map(r => [r.id, r])), B = read(b);
  const bytes = (n, f) => fs.readFileSync(path.join(outRoot, n, f));
  const esc = s => s.replace(/[&<>]/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;' })[c]);
  const why = r => r.problems.map(p => `<li>${esc(`${p[0]}: ${p[1]} ${p[2]}`)}</li>`).join('');
  const changed = [], same = [];
  for (const r of B) {
    const old = A.get(r.id);
    (old && bytes(a, old.file).equals(bytes(b, r.file)) ? same : changed).push([old, r]);
  }
  const img = (n, r) => r ? `<img src="${n}/${r.file}">` : '<p>new</p>';
  const html = `<!doctype html><meta charset="utf-8"><title>Usage-Chan screens, ${a} and ${b}</title><style>
    body{margin:0;padding:24px;background:#fff;color:#222;font:15px/1.4 system-ui}h1{margin:0 0 4px}h2{margin:28px 0 10px}
    .pair{display:grid;grid-template-columns:repeat(2,1fr);gap:12px;border-top:1px solid #ccc;padding:12px 0}
    .pairs{display:grid;grid-template-columns:repeat(2,1fr);column-gap:32px}.pair h3{grid-column:1/-1;margin:0}
    .all{display:grid;grid-template-columns:repeat(6,1fr);gap:12px}img{width:100%;display:block}figure{margin:0}
    figcaption{font-size:13px}ul{margin:6px 0;padding-left:18px;font-size:13px}</style>
    <h1>Usage-Chan screens</h1><div>${changed.length} changed, ${same.length} unchanged. Left is ${a}, right is ${b}.</div>
    <h2>Changed</h2><div class="pairs">${changed.map(([o, r]) => `<div class="pair"><h3>${r.id} ${esc(r.title)}</h3>
      <div>${img(a, o)}<ul>${o ? why(o) : ''}</ul></div><div>${img(b, r)}<ul>${why(r)}</ul></div></div>`).join('')}</div>
    <h2>Unchanged</h2><div class="all">${same.map(([, r]) => `<figure>${img(b, r)}<figcaption>${r.id} ${esc(r.title)}</figcaption></figure>`).join('')}</div>`;
  const file = path.join(outRoot, 'contact-sheet.html');
  fs.writeFileSync(file, html);
  const page = await openPage(browser, file, 1600);
  await screenshot(page, 'html', path.join(outRoot, 'contact-sheet.png'));
  console.log(`${changed.length} changed, ${same.length} unchanged\n${path.join(outRoot, 'contact-sheet.png')}`);
}

(async () => {
  const args = process.argv.slice(2);
  const names = args.filter(n => n !== '--sheet');
  if (!names.length || names.some(n => !/^[\w-]+$/.test(n)) || (args[0] === '--sheet' && names.length !== 2)) {
    console.error('usage: node tools/screens/run.js <name>\n       node tools/screens/run.js --sheet <before> <after>');
    process.exit(2);
  }
  const browser = await openBrowser();
  try {
    if (args[0] === '--sheet') return await sheet(browser, ...names);
    const report = await shoot(browser, names[0]);
    let bad = 0;
    for (const r of report) for (const p of r.problems) { bad++; console.log(`FAIL ${p[0].padEnd(8)} ${r.id.padEnd(4)} ${p[1]} ${p[2]}`); }
    for (const r of report) for (const n of r.notes) console.log(`note          ${r.id.padEnd(4)} ${n}`);
    console.log(`\n${report.length} screens, ${bad} problems. Pictures: ${path.join(outRoot, names[0])}`);
    process.exitCode = bad ? 1 : 0;
  } finally { await browser.close(); }
})().catch(e => { console.error(e.message); process.exit(2); });
