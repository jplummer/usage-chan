// Renders one simulator screen headlessly and writes a PNG, so a screen can be
// checked from a terminal without a browser. Same code path as the sim pages:
// fonts.js, lgfx.js and screens.js are loaded into a stub window.
//
//   node tools/render-screen.js setup out.png '{"apName":"UsageChan-A3F2"}'
//
// The browser pages are still the place to judge a screen. This exists so an
// unattended build can prove a screen draws at all, and so a rendered frame can
// be looked at without a running server.
const fs = require('fs');
const path = require('path');
const zlib = require('zlib');

const SIM = path.join(__dirname, '..', 'docs', 'sim');
// The sim scripts hang their exports off `window` and then read them as bare
// globals, which is free in a browser and has to be arranged here.
global.window = global;
global.atob = (s) => Buffer.from(s, 'base64').toString('binary');
for (const f of ['fonts.js', 'lgfx.js', 'icons.js', 'screens.js'])
  (0, eval)(fs.readFileSync(path.join(SIM, f), 'utf8'));
const { LGFX, SCREENS } = global;

const [name, out, json] = process.argv.slice(2);
if (!name || !out) { console.error('usage: render-screen.js <screen> <out.png> [stateJson]'); process.exit(2); }
const fn = SCREENS[name];
if (!fn) { console.error('no screen named ' + name); process.exit(2); }

const g = new LGFX();
fn(g, SCREENS.SHIPPED, json ? JSON.parse(json) : {});

// Minimal PNG writer: one filter-0 scanline per row, one IDAT.
function png(px, w, h) {
  const raw = Buffer.alloc((w * 3 + 1) * h);
  for (let y = 0, o = 0; y < h; y++) {
    raw[o++] = 0;
    for (let x = 0; x < w; x++) {
      const c = px[y * w + x];
      raw[o++] = c >> 16; raw[o++] = (c >> 8) & 0xff; raw[o++] = c & 0xff;
    }
  }
  const chunk = (type, data) => {
    const len = Buffer.alloc(4); len.writeUInt32BE(data.length);
    const body = Buffer.concat([Buffer.from(type), data]);
    const crc = Buffer.alloc(4); crc.writeUInt32BE(crc32(body) >>> 0);
    return Buffer.concat([len, body, crc]);
  };
  const ihdr = Buffer.alloc(13);
  ihdr.writeUInt32BE(w, 0); ihdr.writeUInt32BE(h, 4);
  ihdr[8] = 8; ihdr[9] = 2;
  return Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]),
    chunk('IHDR', ihdr), chunk('IDAT', zlib.deflateSync(raw)), chunk('IEND', Buffer.alloc(0))]);
}
let TBL = null;
function crc32(buf) {
  if (!TBL) {
    TBL = new Int32Array(256);
    for (let n = 0; n < 256; n++) {
      let c = n;
      for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
      TBL[n] = c;
    }
  }
  let c = -1;
  for (let i = 0; i < buf.length; i++) c = TBL[(c ^ buf[i]) & 0xff] ^ (c >>> 8);
  return c ^ -1;
}

fs.writeFileSync(out, png(g.px, g.w, g.h));
console.log(`${name} -> ${out} (${g.w}x${g.h})`);
