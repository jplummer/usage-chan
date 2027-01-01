// Do the simulator and the firmware agree on their numbers? Compares every
// named constant that both define, the setup screens' text positions, and the
// wording of everything else ui.cpp draws.
// The pictures only speak for the device while this passes.
//     node tools/screens/match.js
'use strict';
const fs = require('fs');
const path = require('path');
const root = path.resolve(__dirname, '../..');
const read = f => fs.readFileSync(path.join(root, f), 'utf8').replace(/\/\/.*$/gm, '');

const calc = (expr, names) => {
  const filled = expr.replace(/(\d)(?:UL|L|u|f)\b/g, "$1").replace(/[A-Za-z_]\w*/g, n => n in names ? names[n] : 'NaN');
  return /^[\d\s.+\-*/()NaN]+$/.test(filled) ? Function(`return (${filled})`)() : NaN;
};
// `NAME = expr` pairs out of const and constexpr statements.
function constants(src, start) {
  const out = { SCREEN_W: 320, SCREEN_H: 240 };
  for (const [, body] of src.matchAll(start))
    for (const part of body.split(','))  {
      const m = part.match(/^\s*([A-Z][A-Z0-9_]+)\s*=\s*([^={}'"\[]+)$/);
      if (m) { const v = calc(m[2].trim(), out); if (!Number.isNaN(v)) out[m[1]] = v; }
    }
  return out;
}
const fw = constants(read('src/ui.cpp'), /static constexpr (?:int|float|uint32_t|unsigned long)\s+([^;]+);/g);
const sim = constants(read('docs/sim/screens.js'), /const\s+([^;]+);/g);
const shared = Object.keys(fw).filter(n => n in sim && !n.startsWith('SCREEN_'));
let bad = 0;
for (const n of shared) if (Math.abs(fw[n] - sim[n]) > 1e-6) { bad++; console.log(`FAIL ${n}: firmware ${fw[n]}, simulator ${sim[n]}`); }

const texts = (src, re) => new Set([...src.matchAll(re)].map(m => `${m[2]} at ${m[3]},${m[4]}`));
const a = texts(read('src/ui.cpp'), /setupText\((")([^"]+)",\s*(\d+),\s*(\d+)/g);
const b = texts(read('docs/sim/storyboard-screens.js'), /text\(g, (['"])(.+?)\1,\s*(\d+),\s*(\d+)/g);
for (const t of a) if (!b.has(t)) { bad++; console.log(`FAIL firmware draws ${t}, the simulator doesn't`); }
// Every other string ui.cpp holds has to turn up in the simulator, in one
// statement, with anything in place of its %s and %d. Logs, screen names, and
// header values like seven_day aren't drawn.
const NOT_IN_SIM = ['USAGE-CHAN', 'Sun', 'Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat',
  'Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', 'Jul', 'Aug', 'Sep', 'Oct', 'Nov', 'Dec']; // the simulator is handed finished reset times
const drawn = read('src/ui.cpp').replace(/^\s*#.*$/gm, '').replace(/(?:Serial\.\w+|flush)\([^;]*;/g, '');
const simText = ['docs/sim/screens.js', 'docs/sim/storyboard-screens.js', 'docs/sim/screens.html', 'tools/screens/states.js']
  .map(read).join('\n').replace(/\\'/g, "'");
const words = [...new Set([...drawn.matchAll(/"((?:[^"\\\n]|\\.)*)"/g)].map(m => m[1]))]
  .filter(w => /[A-Za-z]{3}/.test(w.replace(/%[-+.\d]*l*[a-z]/g, '')) && !/^\w+_\w+$/.test(w) && !NOT_IN_SIM.includes(w));
for (const w of words) {
  const parts = w.split(/%[-+.\d]*l*[a-z%]/).map(p => p.trim().replace(/[.*+?^${}()|[\]\\]/g, '\\$&')).filter(Boolean);
  if (!new RegExp(parts.join('[^;\\n]{0,80}?')).test(simText)) { bad++; console.log(`FAIL firmware says "${w}", the simulator doesn't`); }
}
if (shared.length < 20 || a.size < 10) { bad++; console.log(`FAIL found too little to compare: ${shared.length} numbers, ${a.size} strings`); }
console.log(`${shared.length} numbers and ${a.size + words.length} strings compared, ${bad} differ`);
process.exitCode = bad ? 1 : 0;
