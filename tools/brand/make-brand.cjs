#!/usr/bin/env node
// Generates everything Roroflix shows as its brand, from the drawings in
// looks.js (the same file the design page used):
//
//   node tools/brand/make-brand.cjs [palette] [sound] [look]
//
// palette: an id from PALETTES in looks.js (default eclipse, the one the app uses).
// sound, look: eyes (default). The app draws only the eyes look; see opening.c.
//
// deploy/app/icon.png (80), icon-large.png (130), splash.png (first frame of
// the opening, so the launch picture and the app's first frame are the same),
// deploy/app/art/marcas/roroflix.png (name on sign-in and the profile page),
// deploy/app/art/opening/letters.png, eyes.png + sound.wav, deploy/app/tizen/icon.png,
// homebrew/icon.png, and src/opening_art.h (where each letter goes).
// Also sets title, vendor and iconColor in appinfo.json. Never the id: the TV
// would install a second app next to the old one.
//
// Needs Playwright (Chromium) and python3 with numpy + scipy for the sound.
const fs = require('fs'), path = require('path'), { execFileSync } = require('child_process');
const { chromium } = require('playwright');
const root = path.resolve(__dirname, '../..'), at = p => path.join(root, p);
const [palette = 'eclipse', sound = 'eyes', look = 'eyes'] = process.argv.slice(2);

(async () => {
  const b = await chromium.launch(), p = await b.newPage();
  await p.setContent('<body></body>');
  for (const f of ['glyphs.js', 'looks.js']) await p.addScriptTag({ path: path.join(__dirname, f) });
  const out = await p.evaluate(([look, palette]) => {
    const L = LOOKS.find(l => l.id === look); if (!L) throw new Error('no look ' + look);
    PAL = PALETTES.find(P => P.id === palette); if (!PAL) throw new Error('no palette ' + palette + ' (' + PALETTES.map(P => P.id).join(', ') + ')');
    if (PAL.id === 'film') throw new Error('film takes its colors from Home at run time: opening.c cannot draw it yet');
    const png = (w, h, f) => { const k = document.createElement('canvas'); k.width = w; k.height = h; f(k.getContext('2d')); return k.toDataURL('image/png').split(',')[1] };
    const icon = n => png(n, n, c => { c.scale(n / 100, n / 100); L.icon(c) });
    const r = { tile: L.tile.replace(/^#(.)(.)(.)$/, '#$1$1$2$2$3$3'), files: {
      'deploy/app/icon.png': icon(80), 'deploy/app/icon-large.png': icon(130),
      'homebrew/icon.png': icon(130), 'deploy/app/tizen/icon.png': icon(512),
      'deploy/app/splash.png': png(W, H, c => L.frame(c, 0)),
      // 1085x344 is the box login.c and profile_picker.c place
      'deploy/app/art/marcas/roroflix.png': png(1085, 344, c => L.word(c, 542, 172, 1040, { hole: '#08090c' })) } };
    if (look === 'eyes') {
      // Every letter in its own cell of one strip, at twice the size it is seen
      // (sharp on a 4K surface), plus the closed lid.
      const [x, y, s] = eyesAt(960, 540, 1180), g = GLYPHS.fred, word = 'roroflix', q = 2 * s, pad = 24, H0 = Math.ceil(900 * q), cells = [];
      let X = 0;
      for (const ch of 'rflix') { const w = Math.ceil((g[ch][1] + 2 * pad) * q); cells.push([ch, X, w]); X += w + 4 }
      { const w = cells[3][2]; cells.push(['dot', X, w]); X += w + 4 }                // its own cell: it can have its own color
      const lw = Math.ceil(190 * 2.4 * 2), lx = X; X += lw;
      r.files['deploy/app/art/opening/letters.png'] = png(X, H0, c => {
        for (const [ch, cx] of cells) { c.save(); c.translate(cx + pad * q, 820 * q); c.scale(q, q); c.fillStyle = PAL.inkAt ? PAL.inkAt(c, EY.x[ch === 'dot' ? 6 : word.lastIndexOf(ch)]) : ch === 'dot' ? PAL.dot : PAL.ink; ch === 'dot' ? tri(c, g.i[1] / 2 + 8, -640, 84) : c.fill(g[ch][0]); c.restore() }
        c.save(); c.translate(lx + lw / 2, H0 / 2); lid(c, 0, 0, 380, 1, '#fff'); c.restore() });
      const n = v => (+v.toFixed(5)).toString().replace(/^(-?\d+)$/, '$1.0') + 'f', rows = [];
      const row = (ch, i, adv) => { const [, cx, w] = cells.find(c => c[0] === ch);
        rows.push(`  { ${i}, ${n(x + (EY.x[i] + adv / 2) * s)}, ${n(-(adv / 2 + pad) * s)}, ${n(w / 2)}, ${n(cx / X)}, ${n(w / X)} },   // ${ch}`) };
      [...word].forEach((ch, i) => { if (ch !== 'o') row(ch, i, g[ch][1]); if (ch === 'i') row('dot', i, g.i[1]) });
      const rgb = h => (h.length === 4 ? [...h.slice(1)].map(v => v + v) : h.match(/\w\w/g)).map(v => +(parseInt(v, 16) / 255).toFixed(4)),
        col = h => `{ ${rgb(h).map(n).join(', ')} }`, glsl = h => `"vec3(${rgb(h).map(v => v.toFixed(4)).join(',')})"`;
      const haloGl = () => { const [a, b, c] = PAL.halo.map(([k, v, o]) => [k.toFixed(3), `vec4(${v.split(',').map(x => (x / 255).toFixed(4)).join(',')},${o.toFixed(3)})`]);
        return `"(k<${b[0]}?mix(${a[1]},${b[1]},k/${b[0]}):mix(${b[1]},${c[1]},(k-${b[0]})/${(c[0] - b[0]).toFixed(3)}))"` };
      r.files['deploy/app/art/opening/eyes.png'] = png(1024, 784, c => {
        const cell = (x, f) => { c.save(); c.translate(x, 256); c.scale(254, 254); f(c); c.restore() };
        cell(256, c => PAL.ball ? PAL.ball(c, 0) : unit(c, PAL.e[0]));
        cell(768, c => PAL.iris ? PAL.iris(c) : PAL.ball ? PAL.ball(c, 1) : unit(c, PAL.e[1]));
        if (PAL.back) { c.translate(0, 514); c.beginPath(); c.rect(0, 0, 480, 270); c.clip(); ground(c, 480, 270) } });
      r.h = `// Generated by tools/brand/make-brand.cjs from looks.js. Do not edit.
// Palette "${PAL.name}". Stage pixels (1920x1080). A letter grows from the middle of its baseline.
#ifndef NV_OPENING_ART_H
#define NV_OPENING_ART_H
#define OP_BASE_Y   ${n(y)}   // baseline of the word
#define OP_CELL_UP  ${n(-820 * s)}  // top of a cell, from the baseline
#define OP_CELL_H   ${n(H0 / 2)}
#define OP_EYE_R    ${n(EY.R * s)}
#define OP_EYE_Y    ${n(y + EY.cy * s)}
#define OP_EYE_X0   ${n(x + EY.x[1] * s)}
#define OP_EYE_X1   ${n(x + EY.x[3] * s)}
#define OP_LID_U    ${n(lx / X)}   // the closed lid's cell, drawn for a radius of 190
#define OP_LID_UW   ${n(lw / X)}
#define OP_LID_W    ${n(lw / 2)}
#define OP_GROUND   ${col(PAL.g)}
#define OP_PUPIL    ${col(PAL.p)}
#define OP_PUPIL_GL ${glsl(PAL.p)}
#define OP_SIGN_GL  ${glsl(PAL.s)}   // the play sign in the pupil
#define OP_LIDS     { ${col(PAL.e[0])}, ${col(PAL.e[1])} }
// Fractions of the eye's radius: pupil, iris (0 = none), the play sign's scale
// and how far the pupil may travel. eyes.png: ball, iris, and the ground below.
#define OP_PUPIL_R  ${n(PAL.pr ?? .52)}
#define OP_IRIS_R   ${n(PAL.ir || 0)}
#define OP_SIGN_U   ${n(PAL.hu || PAL.pr || .52)}
#define OP_REACH    ${n(PAL.halo ? .98 : .86)}
#define OP_BACK     ${PAL.back ? 1 : 0}   // 1 = the ground is a picture
#define OP_HALO     ${PAL.halo ? 1 : 0}   // light around the eyes: k 0..1 from 0.9 to 1.75 radii
#define OP_HALO_GL  ${PAL.halo ? haloGl() : '"vec4(0.0)"'}
#define OP_LETTERS_N 7
static const struct { int order; float x, left, w, u, uw; } OP_LETTERS[OP_LETTERS_N] = {
${rows.join('\n')}
};
#endif
`;
    }
    return r;
  }, [look, palette]);
  await b.close();
  for (const [f, d] of Object.entries(out.files)) { fs.mkdirSync(path.dirname(at(f)), { recursive: true }); fs.writeFileSync(at(f), Buffer.from(d, 'base64')); }
  if (out.h) fs.writeFileSync(at('src/opening_art.h'), out.h);
  const a = at('deploy/app/appinfo.json');
  fs.writeFileSync(a, fs.readFileSync(a, 'utf8').replace(/("title": )"[^"]*"/, '$1"Roroflix"').replace(/("vendor": )"[^"]*"/, '$1"Roroflix"').replace(/("iconColor": )"[^"]*"/, `$1"${out.tile}"`));
  const tmp = fs.mkdtempSync('/tmp/roro-snd-');
  execFileSync('python3', [path.join(__dirname, 'sounds.py'), tmp], { stdio: 'inherit' });
  fs.mkdirSync(at('deploy/app/art/opening'), { recursive: true });
  fs.copyFileSync(path.join(tmp, sound + '.wav'), at('deploy/app/art/opening/sound.wav'));
  console.log(`look ${look}, palette ${palette}, sound ${sound}: ${Object.keys(out.files).length} pictures, sound.wav, appinfo.json`);
})().catch(e => { console.error(e); process.exit(1) });
