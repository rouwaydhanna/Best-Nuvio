// TIZEN PLAYER TEST TRIGGER. It doesn't go into any production build:
// src/*.c doesn't reach tools/, and only the test line in tools/teste-avplay.sh
// adds this file.
//
// WHY IT EXISTS. video_tizen.c had never been EXECUTED — there is no Samsung
// TV on this bench and webapis.avplay doesn't exist in Chrome. Compiling and
// linking prove nothing about the ORDER of the calls or about the arguments, which
// is exactly where AVPlay is demanding: Samsung documents
// open -> setDisplayRect -> prepareAsync -> play, and setDisplayRect wants
// coordinates in the 1920x1080 space.
//
// What THIS test proves: that the app emits that sequence, with those arguments,
// against the tools/fake-avplay.js double. What it does NOT prove, and there is no way to
// prove here: that the video decodes, that the hardware plane shows up behind
// the page, and that the real file's container/codec is accepted.
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <stdio.h>
#include "../src/video.h"

EMSCRIPTEN_KEEPALIVE
void nv_teste_avplay(void) {
  printf("[TESTE] --- inicio ---\n");

  printf("[TESTE] video_iniciar -> %d\n", video_iniciar());

  // The window BEFORE playing: it is what video.h dictates and what makes
  // setDisplayRect come out with the right rectangle instead of full screen by default.
  video_janela(0, 0, 1920, 1080);

  // An MKV remux with HEVC, which is the typical shape of a debrid link — and
  // exactly the case the research flagged as a container risk.
  printf("[TESTE] video_tocar -> %d\n",
         video_tocar("https://exemplo.invalido/filme.2160p.remux.mkv"));

  printf("[TESTE] --- disparado; o resto sai pelo bombear ---\n");
  fflush(stdout);
}

// Second phase, called after the double's prepareAsync answered: exercises
// what only makes sense with the player already ready.
EMSCRIPTEN_KEEPALIVE
void nv_teste_avplay_fase2(void) {
  printf("[TESTE] --- fase 2 ---\n");
  printf("[TESTE] pronto=%d tocando=%d dur=%.0f\n",
         video_pronto(), video_tocando(), video_duracao());
  printf("[TESTE] faixas: audio=%d legenda=%d\n",
         video_n_audio(), video_n_legenda());
  video_buscar(120.0);          // amortecido por SEEK_REPOUSO_MS
  video_pausar(1);
  video_janela(480, 270, 960, 540);   // step back, the same path as credits mode
  fflush(stdout);
}

// Third phase: THE ZOOM MODES.
//
// AVPlay has no SOURCE rectangle — only setDisplayRect. video_janela_fonte
// emulates the crop by inflating the destination and shifting the origin to NEGATIVE, and the
// original defect was that the old path (video_janela) CLAMPED that
// negative to zero and undid the crop, leaving every aspect mode
// drawing the same rectangle. It is the report "zoom doesn't work on Tizen".
//
// Here go the source crops that aplicarAspecto produces for a 1920x1080
// screen with a 1920x1080 frame, and what is checked in the double's log is
// setDisplayRect: it MUST come out with negative x/y and a size larger than the screen.
// The targets are in player.c's comment:
//   1.15 -> -144,-81  2208x1242
//   1.34 -> -326,-184 2573x1447
//   1.55 -> -528,-297 2976x1674
EMSCRIPTEN_KEEPALIVE
void nv_teste_avplay_zoom(void) {
  // THE CROP COMES FROM THE REAL FRAME, not from hardcoded numbers: a 4K remux has
  // a 3840x2160 frame and a 1080p one has 1920x1080, and the crop is a FRACTION of the
  // frame. Hardcoding the numbers for 1920 and measuring against a 3840 frame measures
  // the test's arithmetic, not the app's — which is what happened on the first round.
  static const float ESCALA[] = { 1.00f, 1.15f, 1.34f, 1.55f };
  static const char *NOME[] = { "Original", "Zoom leve", "Zoom cinema", "Zoom ultra" };
  int i, qw = video_largura(), qh = video_altura();
  printf("[TESTE] --- fase 3: modos de zoom ---\n");
  printf("[TESTE] quadro %dx%d; alvos de player.c (tela 1920x1080):\n", qw, qh);
  printf("[TESTE]   1.15 -> -144,-81 2208x1242 | 1.34 -> -326,-184 2573x1447 |"
         " 1.55 -> -528,-297 2976x1674\n");
  for (i = 0; i < 4; i++) {
    int sw = (int)(qw / ESCALA[i] + 0.5f), sh = (int)(qh / ESCALA[i] + 0.5f);
    int sx = (qw - sw) / 2, sy = (qh - sh) / 2;
    printf("[TESTE] %s (%.2fx): fonte %d,%d %dx%d\n", NOME[i], ESCALA[i],
           sx, sy, sw, sh);
    video_janela_fonte(sx, sy, sw, sh, 0, 0, 1920, 1080);
  }
  fflush(stdout);
}

// Manual trigger for tests that don't run the app's loop. app_atualizar
// now pumps before the login/profiles/transitions returns.
EMSCRIPTEN_KEEPALIVE
void nv_teste_bombear(void) { video_bombear(); }

EMSCRIPTEN_KEEPALIVE
void nv_teste_avplay_fim(void) {
  printf("[TESTE] --- fim ---\n");
  video_parar();
  fflush(stdout);
}
#endif
