// Draws one screen while recording what each piece of it covers, then checks
// it. Runs inside docs/sim/screens.html; tools/screens/run.js loads it there.
//
// Every string is an element. Anything else is an element when screens.js
// names it with g.part(). The rest (bars, cards, keys, the white behind a QR
// code) is a surface: elements may sit on it.
(function () {
  'use strict';
  const W = 320, H = 240;

  // ── Brightness ──────────────────────────────────────────
  // A dimmer backlight doesn't change the picture's own contrast. What lowers
  // it is room light bouncing off the glass, which stays the same while the
  // picture gets darker. WCAG's 0.05 is that bounce for a display whose white
  // is about 80 nits, so about 4 nits.
  //
  // These two are ASSUMPTIONS. Nobody has measured this panel. Put a light
  // meter on a white screen at the first and last brightness dots to replace
  // them.
  // Checked by eye on the device, 2026-12-31: at the dimmest level Jon could
  // read the weakest text the 3:1 floor lets through.
  const ROOM_NITS = 4;
  const WHITE_NITS = { full: 500, dimmest: 50 };

  // Small text has to pass WCAG AA (4.5) at the usual 0.05, and everything has
  // to keep 3:1 at the dimmest level.
  const MIN = { smallText: 4.5, largeText: 3, mark: 3, dimmest: 3 };
  const MIN_PADDING = 5;    // px between a string and the edge of its card
  const LARGE_FONTS = ['FreeSansBold12pt7b', 'FreeSansBold18pt7b', 'FreeSansBold24pt7b'];

  const channel = v => { v /= 255; return v <= 0.04045 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4; };
  const lum = c => 0.2126 * channel(c >> 16) + 0.7152 * channel((c >> 8) & 255) + 0.0722 * channel(c & 255);
  function contrast(a, b, flare) {
    const x = lum(a) + flare, y = lum(b) + flare;
    return Math.max(x, y) / Math.min(x, y);
  }
  const hex = c => '#' + c.toString(16).padStart(6, '0').toUpperCase();

  const grow = (box, x, y) => {
    if (x < box[0]) box[0] = x; if (y < box[1]) box[1] = y;
    if (x > box[2]) box[2] = x; if (y > box[3]) box[3] = y;
  };
  const top = map => [...map].sort((a, b) => b[1] - a[1])[0];

  class Recorder extends LGFX {
    constructor() {
      super(W, H);
      this.els = [];          // what the checks look at
      this.veiled = [];       // covered by the smoke veil on purpose
      this.owner = new Int32Array(W * H).fill(-1);
      this.cur = null;
      this.problems = [];
      this.scratch = new LGFX(W * 3, H * 3);
    }
    _start(name, kind, extra) {
      const el = { id: this.els.length + this.veiled.length, name, kind,
                   box: [1e9, 1e9, -1e9, -1e9], ink: [], under: new Map(), ...extra };
      this.els.push(el);
      return el;
    }
    part(name) { this.cur = name ? this._start(name, 'mark') : null; }

    fillScreen(c) { super.fillScreen(c); this.ground = this.px[0]; }

    // `was` is the pixel's color before this paint.
    _touch(x, y, c, was) {
      const on = x >= 0 && y >= 0 && x < W && y < H;
      if (this.cur) {
        // What was there before the mark's first paint, halo included.
        const i = y * W + x;
        if (on && !this.cur.under.has(i)) this.cur.under.set(i, was);
        grow(this.cur.box, x, y);
        if (on) this.cur.ink.push(y * W + x);
      }
      if (on) this.owner[y * W + x] = this.cur ? this.cur.id : -1;
    }
    drawPixel(x, y, c) {
      const was = this.px[y * W + x];
      super.drawPixel(x, y, c); this._touch(x, y, c, was);
    }
    fillRect(x, y, w, h, c) {
      const was = this.cur ? this.px.slice() : null;
      super.fillRect(x, y, w, h, c);
      if (this._inText) return;
      if (w < 0) { x += w + 1; w = -w; }
      if (h < 0) { y += h + 1; h = -h; }
      for (let yy = y; yy < y + h; yy++) for (let xx = x; xx < x + w; xx++) this._touch(xx, yy, c, was && was[yy * W + xx]);
    }
    fillRectAlpha(...a) {
      super.fillRectAlpha(...a);
      this.veiled.push(...this.els); this.els = [];
      this.owner.fill(-1);
    }

    drawString(s, x, y, name = this.font) {
      s = String(s);
      // Ink, drawn again on a canvas with room around it, so pixels that fall
      // off the panel still count.
      const t = this.scratch;
      t.px.fill(0); t.setTextDatum(this.datum); t.setTextColor(0xffffff); t.font = name;
      t.drawString(s, x + W, y + H, name);
      const ink = [], box = [1e9, 1e9, -1e9, -1e9];
      for (let i = 0; i < t.px.length; i++) if (t.px[i]) {
        const px = i % t.w - W, py = ((i / t.w) | 0) - H;
        ink.push([px, py]); grow(box, px, py);
      }
      const before = this.px.slice();
      this._inText = true;
      const r = super.drawString(s, x, y, name);
      this._inText = false;
      if (!ink.length) return r;

      if (this.cur) {                       // a glyph inside a named mark
        for (const [px, py] of ink) this._touch(px, py, this.fg, before[py * W + px]);
        return r;
      }
      const el = this._start(`"${s}"`, 'text', { font: name, fg: null, box });
      const under = new Map();
      for (const [px, py] of ink) if (px >= 0 && py >= 0 && px < W && py < H) {
        const i = py * W + px;
        el.ink.push(i); this.owner[i] = el.id; el.fg = this.px[i];
        under.set(before[i], (under.get(before[i]) || 0) + 1);
      }
      if (under.size) {
        el.bg = top(under)[0];
        if (under.size > 1) this.problems.push(['overlap', el.name, 'is drawn across an edge: the background changes underneath it']);
      }
      // The box a string paints behind itself can rub out a neighbor.
      const rubbed = new Map();
      for (let i = 0; i < before.length; i++)
        if (before[i] !== this.px[i] && this.owner[i] >= 0 && this.owner[i] !== el.id)
          rubbed.set(this.owner[i], (rubbed.get(this.owner[i]) || 0) + 1);
      for (const [id, n] of rubbed) {
        const other = this.els.find(e => e.id === id);
        if (other) this.problems.push(['overlap', el.name, `rubs out ${n} pixels of ${other.name}`]);
      }
      return r;
    }
  }

  function check(rec) {
    const out = rec.problems.slice(), notes = [];
    const live = rec.els.filter(e => e.ink.length || e.box[0] < 1e9);

    for (const e of live) {
      const [l, t, r, b] = e.box;
      if (l < 0 || t < 0 || r >= W || b >= H) {
        const off = [l < 0 && `${-l}px off the left`, r >= W && `${r - W + 1}px off the right`,
                     t < 0 && `${-t}px off the top`, b >= H && `${b - H + 1}px off the bottom`].filter(Boolean);
        out.push(['clipped', e.name, off.join(', ')]);
      } else if (e.kind === 'text' && (l < 2 || r > W - 3)) notes.push(`${e.name} is ${Math.min(l, W - 1 - r)}px from the side`);
    }

    for (let i = 0; i < live.length; i++) for (let j = i + 1; j < live.length; j++) {
      const a = live[i], b = live[j], A = a.box, B = b.box;
      const gapX = Math.max(A[0], B[0]) - Math.min(A[2], B[2]) - 1;
      const gapY = Math.max(A[1], B[1]) - Math.min(A[3], B[3]) - 1;
      if (gapX < 0 && gapY < 0) out.push(['overlap', a.name, `overlaps ${b.name} by ${-gapX}x${-gapY}px`]);
      else if (gapX < 4 && gapY < 0) notes.push(`${a.name} is ${gapX}px beside ${b.name}`);
    }

    for (const e of live) {
      // A mark that starts on a bar should stay on it. Ones drawn on bare
      // screen, like the menu icon, never touch a surface.
      // A lone row doesn't count: the 7-day bar's dividers are bare-colored too.
      const isBare = i => e.under.get(i) === rec.ground;
      const onBar = [...e.under.keys()].filter(isBare).length < e.under.size / 2;
      const bare = [...e.under.keys()].filter(i => isBare(i) && (isBare(i - W) || isBare(i + W))).length;
      if (e.kind === 'mark' && onBar && bare > 0)
        out.push(['overlap', e.name, `spills ${bare} pixels past the edge of what it sits on`]);
      // Padding: walk out from a string until its background ends.
      if (e.kind !== 'text' || e.bg === undefined || e.bg === rec.ground) continue;
      const [l, t, r, b] = e.box;
      const clear = (dx, dy, from, to) => {
        for (let n = 1; n <= MIN_PADDING; n++) for (let k = from; k <= to; k++) {
          const x = dx ? (dx > 0 ? r + n : l - n) : k, y = dy ? (dy > 0 ? b + n : t - n) : k;
          const i = y * W + x;
          if (x < 0 || y < 0 || x >= W || y >= H || (rec.px[i] !== e.bg && rec.owner[i] === -1)) return n - 1;
        }
        return MIN_PADDING;
      };
      const pad = { left: clear(-1, 0, t, b), right: clear(1, 0, t, b), top: clear(0, -1, l, r), bottom: clear(0, 1, l, r) };
      for (const side in pad) if (pad[side] < MIN_PADDING)
        out.push(['crowded', e.name, `has ${pad[side]}px of padding at the ${side}, needs ${MIN_PADDING}`]);
    }

    const flare = { normal: 0.05, dimmest: ROOM_NITS / WHITE_NITS.dimmest };
    const pairs = [];
    for (const e of live) {
      if (e.name === 'QR code') continue;
      let fg = e.fg, bg = e.bg, min = MIN.mark;
      if (e.kind === 'text') {
        if (bg === undefined) continue;
        min = LARGE_FONTS.includes(e.font) ? MIN.largeText : MIN.smallText;
      } else {
        // A mark's ink is its commonest color; its ground is the commonest
        // color next to that ink.
        const seen = new Map(), mine = new Set(e.ink);
        for (const i of mine) if (rec.owner[i] === e.id) seen.set(rec.px[i], (seen.get(rec.px[i]) || 0) + 1);
        if (!seen.size) { out.push(['overlap', e.name, 'is completely covered']); continue; }
        fg = top(seen)[0];
        const near = new Map();
        for (const i of mine) if (rec.px[i] === fg)
          for (const k of [i - 1, i + 1, i - W, i + W])
            if (k >= 0 && k < W * H && rec.px[k] !== fg) near.set(rec.px[k], (near.get(rec.px[k]) || 0) + 1);
        if (!near.size) { out.push(['contrast', e.name, 'blends into what it sits on']); continue; }
        bg = top(near)[0];
      }
      const normal = contrast(fg, bg, flare.normal), dim = contrast(fg, bg, flare.dimmest);
      pairs.push({ name: e.name, fg: hex(fg), bg: hex(bg), normal: +normal.toFixed(2), dimmest: +dim.toFixed(2) });
      if (normal < min) out.push(['contrast', e.name, `${hex(fg)} on ${hex(bg)} is ${normal.toFixed(2)}, needs ${min}`]);
      if (dim < MIN.dimmest) out.push(['contrast', e.name, `${hex(fg)} on ${hex(bg)} is ${dim.toFixed(2)} at the dimmest level, needs ${MIN.dimmest}`]);
    }
    const unique = [...new Map(out.map(p => [p.join('|'), p])).values()];
    return { problems: unique, notes: [...new Set(notes)], pairs };
  }

  window.SCREENCHECK = {
    run(draw, theme) {
      const rec = new Recorder();
      draw(rec, theme);
      const plain = new LGFX();           // recording must not change a pixel
      draw(plain, theme);
      const result = check(rec);
      if (plain.px.some((c, i) => c !== rec.px[i])) result.problems.push(['checker', 'recorder', 'drew something different from the simulator']);
      const c = document.createElement('canvas');
      plain.blit(c, 2);
      return { ...result, png: c.toDataURL('image/png').split(',')[1] };
    },
  };
})();
