// Static contract of the Stalker source jobs. The network details stay outside
// the test; here we avoid regressions in the cycles that lost the handle or
// applied a stale response during integration.
const assert = require('node:assert/strict');
const fs = require('node:fs');

const app = fs.readFileSync('src/app.c', 'utf8');
const stalker = fs.readFileSync('src/stalker.c', 'utf8');
const updateStart = app.indexOf('void app_update(float dt, Uint32 agora)');
const updateEnd = app.indexOf('void app_draw(Uint32 agora)', updateStart);
const update = app.slice(updateStart, updateEnd);
const touchStart = app.indexOf('static void playChannel');
const touchEnd = app.indexOf('// A home carregou?', touchStart);
const touch = app.slice(touchStart, touchEnd);
assert.ok(updateStart >= 0 && updateEnd > updateStart, 'app_update range');
assert.ok(touchStart >= 0 && touchEnd > touchStart, 'playChannel range');

function check(name, condition) {
  assert.ok(condition, name);
  console.log(`ok ${name}`);
}

check('job tem estado single-flight atomico', /FJOB_IDLE, FJOB_RUNNING, FJOB_DONE/.test(app));
check('troca de canal invalida geracao e pendencia',
  /novaGeracaoFonte\(\);[\s\S]*limparFontePendente\(\);/.test(touch));
check('app uses requestSourceJob for addon and channel',
  /pedirFonteJob\(FJOB_CANAL/.test(update) && /pedirFonteJob\(FJOB_ADDON/.test(update));
check('doesn’t create a worker directly outside the scheduler',
  (app.match(/pthread_create\(&fioFonte/g) || []).length === 1);
check('join do worker no update ocorre somente apos DONE',
  /atomic_load_explicit\(&job->estado, memory_order_acquire\) != FJOB_DONE\)[\s\S]*?return;[\s\S]*?pthread_join\(fioFonte/.test(app));
check('update doesn’t do a blocking join', !/pthread_join\(fioFonte/.test(update));
check('Stalker reply validates generation, id and session',
  /geracao == fontePedidoGeracao/.test(app) && /mesmoId/.test(app) && /!player_quer_sair\(\)/.test(app));
check('portal and MAC don’t use global copies',
  !/portalCopia|macCopia/.test(stalker) && /char portalLocal\[256\], macLocal\[32\]/.test(stalker));
check('pedido HTTP recebe contexto local',
  /static char \*pedir\(const char \*portalLocal, const char \*macLocal/.test(stalker) &&
  /pedir\(portalLocal, macLocal, route, tok, consulta\)/.test(stalker));

console.log('stalker-contract: tudo ok');
