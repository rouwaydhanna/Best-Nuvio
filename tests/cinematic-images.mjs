// The cinematic art is GENERATED, not drawn here. This test exists to prevent
// one thing only: someone replacing an approved image with a hand-made
// approximation and nobody noticing.
//
// The art SHIPPED in the package is JPEG (the PNG cost 145 MB). Each pair's
// original PNG stays in the generation directory, and it is what carries the
// proof: the registry stores the sha256 of the source PNG AND of the derived
// JPEG. Checking only the JPEG would prove nothing, because whoever replaced
// the art would also write the new hash.
import fs from 'node:fs';
import assert from 'node:assert/strict';
import crypto from 'node:crypto';

const sha = f => crypto.createHash('sha256').update(fs.readFileSync(f)).digest('hex');

// JPEG dimensions: scan the markers up to a SOF. There's no fixed offset as in
// PNG — metadata segments (EXIF, quantization) come before and vary.
function jpegDims(buf) {
  let i = 2;
  while (i < buf.length) {
    if (buf[i] !== 0xFF) { i++; continue; }
    const m = buf[i + 1];
    if (m >= 0xC0 && m <= 0xCF && m !== 0xC4 && m !== 0xC8 && m !== 0xCC)
      return { height: buf.readUInt16BE(i + 5), width: buf.readUInt16BE(i + 7) };
    i += 2 + buf.readUInt16BE(i + 2);
  }
  throw new Error('JPEG without SOF marker');
}

const jobs = JSON.parse(fs.readFileSync('assets/cinematic/prompts.json', 'utf8'));
const records = fs.existsSync('assets/cinematic/provenance.jsonl')
  ? fs.readFileSync('assets/cinematic/provenance.jsonl', 'utf8').trim().split('\n').filter(Boolean).map(JSON.parse)
  : [];
const partial = process.argv.includes('--partial');

let checked = 0, pairs = 0;
const hashes = new Set();
for (const j of jobs) {
  if (!fs.existsSync(j.output)) { assert.ok(partial, `Falta ${j.title} ${j.variant}`); continue; }
  const r = records.findLast(r => r.id === j.id && r.variant === j.variant);
  assert.ok(r, `Sem proveniencia de geracao: ${j.output}`);

  // The package's JPEG matches the registry...
  assert.equal(sha(j.output), r.sha256Jpeg, 'Don’t replace the generated art with approximations');
  // ...and the registry matches the original PNG, which this repo doesn't carry.
  // Without this line the test would only prove the file hasn't changed since
  // the last `git add`, which isn't the question.
  if (fs.existsSync(r.source)) assert.equal(sha(r.source), r.sha256, `Original divergiu: ${r.source}`);

  assert.ok(!hashes.has(r.sha256Jpeg), 'Home e detalhe usam artes distintas');
  hashes.add(r.sha256Jpeg);

  const d = jpegDims(fs.readFileSync(j.output));
  assert.equal(d.width, r.jpegWidth);
  assert.equal(d.height, r.jpegHeight);
  assert.ok(d.width >= 1900 && d.width / d.height >= 2.7 && d.width / d.height <= 3.3);

  if (j.variant === 'home' && fs.existsSync(j.output.replace('-home.jpg', '-detail.jpg'))) pairs++;
  checked++;
}
console.log(`cinematic images: ${partial ? 'PARCIAL' : 'PASS'} (${checked}/${jobs.length} imagens, ${pairs}/${jobs.length / 2} pares completos)`);
