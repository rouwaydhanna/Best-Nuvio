#!/usr/bin/env node
// Static contract of the diagnostic app. It does not replace the capture on the
// emulator; it avoids accidentally packaging the production package id or an
// AVPlay fake.
const fs = require('fs');
const path = require('path');

const root = path.resolve(__dirname, '..');
const read = (p) => fs.readFileSync(path.join(root, p), 'utf8');
const ok = (condition, message) => {
  if (!condition) throw new Error(message);
  console.log(`PASS ${message}`);
};

const config = read('tools/tizen-ass-config.xml');
const shell = read('tools/tizen-ass-shell.html');
const source = read('tools/test-tizen-ass.c');
const build = read('tools/test-tizen-ass.sh');
const server = read('tools/tizen-ass-server.py');

ok(config.includes('package="NuvioASS01"'), 'package diagnóstico de 10 caracteres');
ok(!config.includes('NuvioTV002'), 'diagnostic config doesn’t reuse the production package');
ok(shell.includes('application/avplayer'), 'shell usa objeto AVPlay real');
ok(shell.includes('@ASS_VIDEO_URL@') && shell.includes('@ASS_TEXT_URL@'), 'shell has URLs only as placeholders');
ok(source.includes('video_start') && source.includes('video_pump'), 'harness chama ciclo AVPlay real');
ok(source.includes('nv_tizen_ass_prepared') && shell.includes('nv_tizen_ass_prepared'), 'timers aguardam prepare real do AVPlay');
ok(source.includes('subtitle_load') && source.includes('subtitle_disable'), 'harness exercises external and embedded subtitles separately');
ok(source.includes('nv_tizen_ass_hold_external') && shell.includes('nv_tizen_ass_hold_external'), 'external window paused for the capture');
ok(shell.includes('assHoldExternal') && shell.includes('20000'), 'capture waits for the ASS parser before pausing');
ok(shell.includes('emulator.klog') && shell.includes('ASS_CONTROL_URL') && build.includes('/controle'), 'persistent log and explicit control of the second opening');
ok(source.includes('mkv_tracks') && source.includes('S_TEXT/ASS'), 'harness identifies the ASS codec in the Matroska header');
ok(source.includes('video_choose_subtitle(0)'), 'harness selects the TEXT track without manual UI');
ok(source.includes('player_update'), 'harness keeps the production overlay active');
ok(build.includes('NUVIO_TIZEN_EXTRA_SOURCES') && build.includes('NUVIO_TIZEN_CONFIG'), 'build injects only diagnostic font and configuration');
ok(server.includes('Access-Control-Allow-Origin') && server.includes('Range'), 'servidor fixture fornece CORS e Range');
ok(!source.includes('fake') && !shell.includes('fake-avplay'), 'harness doesn’t use fake AVPlay');
console.log('tizen-ass-harness: PASS');
