// THE SPEED TEST END TO END against tests/throughput.sh's local server: two addons (one
// answers sources, the other 404), the choice of candidates (a torrent without a
// link, a notice link and a non-cached source are left out), different hosts
// (127.0.0.1 and localhost), the result, the report WITHOUT url or host, and
// Back in the middle.
//
// It includes the .c to reach the static state (same technique as diagnostico_fluxo).
#include "../src/diagnostics.c"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static void wait_(Uint32 maxMs) {
  Uint32 t0 = SDL_GetTicks();
  while (atomic_load(&vz.state) == 1 && SDL_GetTicks() - t0 < maxMs) {
    SDL_Delay(30);
    diagnostics_update(0.016f, SDL_GetTicks());
  }
  diagnostics_update(0.016f, SDL_GetTicks());
}

int main(int argc, char **argv) {
  char dir[] = "/tmp/nuvio-vazao-fluxo-XXXXXX", url[200];
  int port;
  Uint32 t0;
  assert(argc > 1);
  port = atoi(argv[1]);
  assert(mkdtemp(dir));
  setenv("NUVIO_DADOS", dir, 1);
  assert(SDL_Init(SDL_INIT_TIMER) == 0);
  data_start(dir);
  net_prepare();
  snprintf(url, sizeof url, "http://127.0.0.1:%d/addon/manifest.json", port);
  assert(addons_add("Local", url));
  snprintf(url, sizeof url, "http://127.0.0.1:%d/sem-fontes/manifest.json", port);
  assert(addons_add("Vazio", url));
  diagnostics_start();
  d.intro = 0;

  // 1. From the goal screen's button: down + OK.
  { SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = SDL_KEYDOWN;
    e.key.keysym.sym = SDLK_DOWN; diagnostics_event(&e);
    e.key.keysym.sym = SDLK_RETURN; diagnostics_event(&e); }
  assert(vz.is_open && atomic_load(&vz.state) == 1);
  wait_(40000);
  assert(atomic_load(&vz.state) == 2);
  assert(vz.addon[0].measured && vz.addon[0].ok && vz.addon[0].sources == 6);
  assert(vz.addon[1].measured && !vz.addon[1].ok && vz.addon[1].http == 404);
  // 6 sources: 3 measurable (4K, 1080p on localhost, 720p), torrent, notice and
  // non-cached left out. The first 3 of the automatic's order remain.
  assert(vz.addon[0].candidates == 3 && vz.nCand == 3);
  { int k;
    for (k = 0; k < vz.nCand; k++)
      assert(!strstr(vz.cand[k].url, "slate") && !strstr(vz.cand[k].url, "d.mkv"));
    assert(!vz.failures[VR_NOTICE]); }
  assert(vz.result == VR_OK);
  // Different hosts: 127.0.0.1 and localhost; the 720p (same host as the 4K) does not.
  assert(atomic_load(&vz.nSource) == 2);
  assert(vz.summary.medianKbps > 6000 && vz.summary.medianKbps < 10000);
  assert(vz.summary.greatKbps < vz.summary.maxKbps);
  puts("ok  addons medidos, candidatas filtradas, 2 hosts, ~8 Mbps");

  // 2. Relatorio: so numeros.
  atomic_store(&d.state, 2);
  buildReport();
  assert(strstr(d.report, "vazao=v1\nvazao_resultado=ok\n"));
  assert(strstr(d.report, "vazao_fonte=2|"));
  assert(strstr(d.report, "vazao_addon=2|ms="));
  assert(!strstr(d.report, "127.0.0.1") && !strstr(d.report, "localhost") &&
         !strstr(d.report, "/lento") && !strstr(d.report, "Local"));
  puts("ok  report with throughput and no url, host or name");
  atomic_store(&d.state, 0);

  // 3. OK again, and Back in the middle: cancels without waiting for the window.
  { SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = SDL_KEYDOWN;
    e.key.keysym.sym = SDLK_RETURN; diagnostics_event(&e);
    assert(atomic_load(&vz.state) == 1);
    SDL_Delay(1500);
    t0 = SDL_GetTicks();
    e.key.keysym.sym = SDLK_ESCAPE; diagnostics_event(&e);
    wait_(15000);
    assert(atomic_load(&vz.state) == 3 && vz.result == VR_CANCELLED);
    assert(SDL_GetTicks() - t0 < 3000);
    assert(vz.is_open);
    diagnostics_event(&e);           // Back again closes the result
    assert(!vz.is_open && !diagnostics_wants_quit()); }
  puts("ok  Voltar cancela o teste em curso; Voltar de novo fecha");

  // 4. THE SETTINGS SHORTCUT: opens straight onto the test (without presentation or
  // goal, even with the presentation never seen), measures for real, and the
  // result's Back leaves the screen instead of falling to the goal choice.
  diagnostics_open_speed();
  diagnostics_start();
  assert(!d.intro && vz.is_open && atomic_load(&vz.state) == 1);
  assert(!diagnostics_wants_quit());
  wait_(40000);
  assert(atomic_load(&vz.state) == 2 && vz.result == VR_OK);
  { SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = SDL_KEYDOWN;
    e.key.keysym.sym = SDLK_ESCAPE; diagnostics_event(&e); }
  assert(!vz.is_open && diagnostics_wants_quit());
  // The next opening, through the diagnostic, is the normal one.
  diagnostics_start();
  assert(!vz.is_open && !soSpeed && !diagnostics_wants_quit());
  puts("ok  shortcut opens straight into the test; Back from the result leaves the screen");

  diagnostics_end();
  return 0;
}
