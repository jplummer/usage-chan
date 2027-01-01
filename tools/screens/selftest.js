// Plants one fault of each kind and confirms checks.js catches it, and that a
// clean screen passes. Run from the repo root: node tools/screens/selftest.js
'use strict';
const fs = require('fs');
const path = require('path');
globalThis.window = globalThis;
globalThis.atob = s => Buffer.from(s, 'base64').toString('binary');
// Only blit() needs a page, and nothing here looks at the picture.
globalThis.document = { createElement: () => ({ toDataURL: () => ',' }) };
const sim = path.resolve(__dirname, '../../docs/sim');
for (const f of [path.join(sim, 'fonts.js'), path.join(sim, 'lgfx.js'), path.join(__dirname, 'checks.js')])
  (0, eval)(fs.readFileSync(f, 'utf8'));
LGFX.prototype.blit = () => {};

const BG = 0x14110F, CARD = 0x241F1B, INK = 0xE8E3DD;
const text = (g, s, x, y, fg = INK, bg = BG) => { g.setFont('Font2'); g.setTextDatum(LGFX.TL); g.setTextColor(fg, bg); g.drawString(s, x, y); };
const box = (g, name, x, y, w, h, c = INK) => { g.part(name); g.fillRect(x, y, w, h, c); g.part(); };
const cases = [
  ['clean screen', null, g => { text(g, 'hello', 20, 20); box(g, 'box', 20, 60, 20, 20); }],
  ['ring on bare screen', null, g => { g.part('ring'); g.drawCircle(60, 60, 7, INK); g.part(); }],
  ['text off the right', 'clipped', g => text(g, 'hello', 300, 20)],
  ['text off the bottom', 'clipped', g => text(g, 'gypsy', 20, 232)],
  ['mark off the left', 'clipped', g => box(g, 'box', -3, 20, 20, 20)],
  ['two strings', 'overlap', g => { text(g, 'hello', 20, 20); text(g, 'hello', 30, 26); }],
  ['two marks', 'overlap', g => { box(g, 'a', 20, 20, 20, 20); box(g, 'b', 35, 35, 20, 20, 0xD9A441); }],
  ['text over a card edge', 'overlap', g => { g.fillRect(0, 0, 30, 60, CARD); text(g, 'hello', 20, 20); }],
  ['text box rubs out a mark', 'overlap', g => { box(g, 'box', 20, 20, 30, 3); text(g, 'a', 20, 20); }],
  ['mark past its bar', 'overlap', g => { g.fillRect(20, 20, 20, 60, 0x5FA672); box(g, 'box', 24, 30, 20, 10); }],
  ['text tight in a card', 'crowded', g => { g.fillRect(20, 20, 200, 18, CARD); text(g, 'hello', 60, 21, INK, CARD); }],
  ['faint text', 'contrast', g => text(g, 'hello', 20, 20, 0x6A635D)],
  ['faint mark', 'contrast', g => box(g, 'box', 20, 20, 20, 20, 0x4A4540)],
];
let bad = 0;
for (const [name, want, draw] of cases) {
  const { problems } = SCREENCHECK.run(g => { g.fillScreen(BG); draw(g); });
  const ok = want ? problems.some(p => p[0] === want) : problems.length === 0;
  if (!ok) bad++;
  console.log(`${ok ? 'ok  ' : 'FAIL'} ${name}: ${problems.map(p => p.join(' ')).join('; ') || 'no problems'}`);
}
process.exit(bad ? 1 : 0);
