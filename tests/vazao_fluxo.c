// THE SPEED TEST END TO END against tests/vazao.sh's local server: two addons (one
// answers sources, the other 404), the choice of candidates (a torrent without a
// link, a notice link and a non-cached source are left out), different hosts
// (127.0.0.1 and localhost), the result, the report WITHOUT url or host, and
// Back in the middle.
//
// It includes the .c to reach the static state (same technique as diagnostico_fluxo).
#include "../src/diagnostico.c"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static void esperar(Uint32 maxMs) {
  Uint32 t0 = SDL_GetTicks();
  while (atomic_load(&vz.estado) == 1 && SDL_GetTicks() - t0 < maxMs) {
    SDL_Delay(30);
    diagnostico_atualizar(0.016f, SDL_GetTicks());
  }
  diagnostico_atualizar(0.016f, SDL_GetTicks());
}

int main(int argc, char **argv) {
  char dir[] = "/tmp/nuvio-vazao-fluxo-XXXXXX", url[200];
  int porta;
  Uint32 t0;
  assert(argc > 1);
  porta = atoi(argv[1]);
  assert(mkdtemp(dir));
  setenv("NUVIO_DADOS", dir, 1);
  assert(SDL_Init(SDL_INIT_TIMER) == 0);
  dados_iniciar(dir);
  rede_preparar();
  snprintf(url, sizeof url, "http://127.0.0.1:%d/addon/manifest.json", porta);
  assert(addons_adicionar("Local", url));
  snprintf(url, sizeof url, "http://127.0.0.1:%d/sem-fontes/manifest.json", porta);
  assert(addons_adicionar("Vazio", url));
  diagnostico_iniciar();
  d.intro = 0;

  // 1. From the goal screen's button: down + OK.
  { SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = SDL_KEYDOWN;
    e.key.keysym.sym = SDLK_DOWN; diagnostico_evento(&e);
    e.key.keysym.sym = SDLK_RETURN; diagnostico_evento(&e); }
  assert(vz.aberto && atomic_load(&vz.estado) == 1);
  esperar(40000);
  assert(atomic_load(&vz.estado) == 2);
  assert(vz.addon[0].medido && vz.addon[0].ok && vz.addon[0].fontes == 6);
  assert(vz.addon[1].medido && !vz.addon[1].ok && vz.addon[1].http == 404);
  // 6 sources: 3 measurable (4K, 1080p on localhost, 720p), torrent, notice and
  // non-cached left out. The first 3 of the automatic's order remain.
  assert(vz.addon[0].candidatas == 3 && vz.nCand == 3);
  { int k;
    for (k = 0; k < vz.nCand; k++)
      assert(!strstr(vz.cand[k].url, "slate") && !strstr(vz.cand[k].url, "d.mkv"));
    assert(!vz.falhas[VR_AVISO]); }
  assert(vz.resultado == VR_OK);
  // Different hosts: 127.0.0.1 and localhost; the 720p (same host as the 4K) does not.
  assert(atomic_load(&vz.nFonte) == 2);
  assert(vz.resumo.medianaKbps > 6000 && vz.resumo.medianaKbps < 10000);
  assert(vz.resumo.otimoKbps < vz.resumo.maximoKbps);
  puts("ok  addons medidos, candidatas filtradas, 2 hosts, ~8 Mbps");

  // 2. Relatorio: so numeros.
  atomic_store(&d.estado, 2);
  montarRelatorio();
  assert(strstr(d.relatorio, "vazao=v1\nvazao_resultado=ok\n"));
  assert(strstr(d.relatorio, "vazao_fonte=2|"));
  assert(strstr(d.relatorio, "vazao_addon=2|ms="));
  assert(!strstr(d.relatorio, "127.0.0.1") && !strstr(d.relatorio, "localhost") &&
         !strstr(d.relatorio, "/lento") && !strstr(d.relatorio, "Local"));
  puts("ok  relatorio com a vazao e sem url, host ou nome");
  atomic_store(&d.estado, 0);

  // 3. OK again, and Back in the middle: cancels without waiting for the window.
  { SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = SDL_KEYDOWN;
    e.key.keysym.sym = SDLK_RETURN; diagnostico_evento(&e);
    assert(atomic_load(&vz.estado) == 1);
    SDL_Delay(1500);
    t0 = SDL_GetTicks();
    e.key.keysym.sym = SDLK_ESCAPE; diagnostico_evento(&e);
    esperar(15000);
    assert(atomic_load(&vz.estado) == 3 && vz.resultado == VR_CANCELADO);
    assert(SDL_GetTicks() - t0 < 3000);
    assert(vz.aberto);
    diagnostico_evento(&e);           // Back again closes the result
    assert(!vz.aberto && !diagnostico_quer_sair()); }
  puts("ok  Voltar cancela o teste em curso; Voltar de novo fecha");

  // 4. THE SETTINGS SHORTCUT: opens straight onto the test (without presentation or
  // goal, even with the presentation never seen), measures for real, and the
  // result's Back leaves the screen instead of falling to the goal choice.
  diagnostico_abrir_velocidade();
  diagnostico_iniciar();
  assert(!d.intro && vz.aberto && atomic_load(&vz.estado) == 1);
  assert(!diagnostico_quer_sair());
  esperar(40000);
  assert(atomic_load(&vz.estado) == 2 && vz.resultado == VR_OK);
  { SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = SDL_KEYDOWN;
    e.key.keysym.sym = SDLK_ESCAPE; diagnostico_evento(&e); }
  assert(!vz.aberto && diagnostico_quer_sair());
  // The next opening, through the diagnostic, is the normal one.
  diagnostico_iniciar();
  assert(!vz.aberto && !soVelocidade && !diagnostico_quer_sair());
  puts("ok  atalho abre direto no teste; Voltar do resultado sai da tela");

  diagnostico_encerrar();
  return 0;
}
