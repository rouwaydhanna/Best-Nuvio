// Separate Tizen harness for the known ASS fixture.
// Reuses video_tizen.c, subtitle.c and player.c, without account or catalog.
#ifdef __EMSCRIPTEN__

#include <emscripten.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdatomic.h>
#include <string.h>
#include <strings.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include "../src/catalog.h"
#include "../src/gl_compat.h"
#include "../src/gfx.h"
#include "../src/text.h"
#include "../src/tex_cache.h"
#include "../src/sdlcompat.h"

#include "../src/video.h"
#include "../src/player.h"
#include "../src/subtitle.h"
#include "../src/mkv.h"

enum { PHASE_NONE, PHASE_EXTERNAL, PHASE_EXTERNAL_PAUSED, PHASE_EMBEDDING,
       PHASE_EMBEDDED, PHASE_EMBEDDED_NO_TEXT, PHASE_DONE, PHASE_ERROR };

static char urlVideo[1400], urlAss[1400];
static volatile int phase, probeTracks, probeAss;
static volatile int probeTrackNumber, errorProbe;
static _Atomic int probeReady;
static char probeCodec[24], state[1200];
static pthread_t threadProbe;
static int threadProbeLive;
static int diagnosticsReady;
static Uint32 embeddingAt;

static void copy(char *dst, size_t size, const char *src) {
  if (!dst || !size) return;
  snprintf(dst, size, "%s", src ? src : "");
}

static void *probeHeader(void *arg) {
  MkvTrack tracks[MKV_MAX_TRACKS];
  int n, i;
  (void)arg;
  memset(tracks, 0, sizeof tracks);
  n = mkv_tracks(urlVideo, tracks, MKV_MAX_TRACKS);
  probeTracks = n; probeAss = 0; probeTrackNumber = 0; probeCodec[0] = 0;
  for (i = 0; i < n; i++) {
    if (tracks[i].kind != 17) continue;
    if (!strcasecmp(tracks[i].codec, "S_TEXT/ASS") ||
        !strcasecmp(tracks[i].codec, "S_TEXT/SSA")) {
      probeAss = 1; probeTrackNumber = tracks[i].number;
      copy(probeCodec, sizeof probeCodec, tracks[i].codec); break;
    }
  }
  if (!probeAss) for (i = 0; i < n; i++) if (tracks[i].kind == 17) {
    probeTrackNumber = tracks[i].number;
    copy(probeCodec, sizeof probeCodec, tracks[i].codec); break;
  }
  // The fields above belong to the worker. The release publishes all of them before
  // the screen state does its first acquire; that way the capture doesn't observe a
  // half-set codec while the Range header is being read.
  atomic_store_explicit(&probeReady, 1, memory_order_release);
  printf("[ASS-DIAG] cabecalho: faixas=%d ass=%d track=%d codec=%s\n",
         n, probeAss, probeTrackNumber,
         probeCodec[0] ? probeCodec : "desconhecido");
  fflush(stdout);
  return NULL;
}

static int cuesLive(void) {
  SubtitleCue cues[SUBTITLE_SIMULTANEOUS];
  return subtitle_cues(video_pos(), 0, cues, SUBTITLE_SIMULTANEOUS);
}

static const char *phaseName(void) {
  switch (phase) {
    case PHASE_EXTERNAL:   return "externa-ass-gl";
    case PHASE_EXTERNAL_PAUSED: return "externa-ass-gl-pausada";
    case PHASE_EMBEDDING: return "reabrindo-para-embedded";
    case PHASE_EMBEDDED:  return "embedded-text-avplay";
    case PHASE_EMBEDDED_NO_TEXT: return "embedded-text-nao-exposta";
    case PHASE_DONE: return "concluida";
    case PHASE_ERROR:      return "erro";
    default:             return "iniciando";
  }
}

EMSCRIPTEN_KEEPALIVE
int nv_tizen_ass_ready(void) { return diagnosticsReady; }

EMSCRIPTEN_KEEPALIVE
int nv_tizen_ass_prepared(void) {
  return phase == PHASE_EXTERNAL && video_ready();
}

EMSCRIPTEN_KEEPALIVE
int nv_tizen_ass_start(const char *video, const char *ass) {
  if (!video || !*video || !ass || !*ass) return 0;
  copy(urlVideo, sizeof urlVideo, video);
  copy(urlAss, sizeof urlAss, ass);
  phase = PHASE_EXTERNAL;
  atomic_store_explicit(&probeReady, 0, memory_order_relaxed);
  probeTracks = probeAss = errorProbe = 0;
  probeTrackNumber = 0; probeCodec[0] = 0;
  video_start();
  video_window(0, 0, 1920, 1080);
  player_open(0, urlVideo);
  // player_open clears the previous session; this is the production route of the
  // external overlay, with real download and parser.
  subtitle_load(urlAss);
  if (!threadProbeLive && pthread_create(&threadProbe, NULL, probeHeader, NULL) == 0)
    threadProbeLive = 1;
  else
    errorProbe = 1;
  printf("[ASS-DIAG] fase externa ASS/SSA: parser GL solicitado\n");
  fflush(stdout);
  return 1;
}

EMSCRIPTEN_KEEPALIVE
int nv_tizen_ass_seek(int seconds) {
  if (seconds < 0) seconds = 0;
  video_fetch((double)seconds);
  printf("[ASS-DIAG] seek solicitado: %ds\n", seconds);
  fflush(stdout);
  return 1;
}

EMSCRIPTEN_KEEPALIVE
int nv_tizen_ass_embedded(void) {
  if (!urlVideo[0] || (phase != PHASE_EXTERNAL && phase != PHASE_EXTERNAL_PAUSED)) return 0;
  phase = PHASE_EMBEDDING;
  embeddingAt = SDL_GetTicks();
  subtitle_disable();
  if (!video_play(urlVideo)) { phase = PHASE_ERROR; return 0; }
  video_window(0, 0, 1920, 1080);
  printf("[ASS-DIAG] fase embedded: overlay GL desligado; fonte reaberta\n");
  fflush(stdout);
  return 1;
}

EMSCRIPTEN_KEEPALIVE
int nv_tizen_ass_hold_external(void) {
  if (phase != PHASE_EXTERNAL) return 0;
  video_pause(1);
  phase = PHASE_EXTERNAL_PAUSED;
  printf("[ASS-DIAG] externa pausada em %.3fs; quadro reservado para captura\n", video_pos());
  fflush(stdout);
  return 1;
}

EMSCRIPTEN_KEEPALIVE
int nv_tizen_ass_pump(void) {
  video_pump();
  if (phase == PHASE_EMBEDDING && video_ready()) {
    int n = video_n_subtitle();
    if (n > 0) {
      // The ordinal becomes an absolute index in video_tizen.c; it is not assumed that
      // the Matroska TrackEntry number is what the firmware expects.
      video_choose_subtitle(0);
      phase = PHASE_EMBEDDED;
      printf("[ASS-DIAG] embedded TEXT selecionada: ordinal=0 total=%d codec=%s\n",
             n, probeCodec[0] ? probeCodec : "cabecalho-pendente");
      fflush(stdout);
    } else if (embeddingAt && SDL_GetTicks() - embeddingAt > 5000) {
      // The MKV header already confirmed S_TEXT/ASS; this phase only records
      // that getTotalTrackInfo did not expose TEXT in this AVPlay session. It does not become
      // proof of a firmware limitation without an independent query.
      phase = PHASE_EMBEDDED_NO_TEXT;
      video_pause(1);
      printf("[ASS-DIAG] embedded TEXT não exposta por getTotalTrackInfo; sessão pausada\n");
      fflush(stdout);
    }
  }
  // A separate package has no session. This pump keeps player.c alive
  // even when app_update returns early on the login screen.
  player_update(1.0f / 60.0f, SDL_GetTicks());
  if (phase == PHASE_EMBEDDED && video_finished()) phase = PHASE_DONE;
  return 1;
}

EMSCRIPTEN_KEEPALIVE
const char *nv_tizen_ass_state(void) {
  int ready = atomic_load_explicit(&probeReady, memory_order_acquire);
  int nCue = (phase == PHASE_EXTERNAL || phase == PHASE_EXTERNAL_PAUSED) ? cuesLive() : 0;
  int nTracks = ready ? probeTracks : 0;
  int hasAss = ready ? probeAss : 0;
  const char *codec = ready && probeCodec[0] ? probeCodec : "desconhecido";
  snprintf(state, sizeof state,
           "fase=%s\navplay=%s pronto=%d tocando=%d\npos=%.3f dur=%.3f\n"
           "faixas-text=%d embedded=%d\nexterna-cues=%d\n"
           "mkv-faixas=%d codec=%s\nsonda=%s\n",
           phaseName(), video_active() ? "ativo" : "inativo",
           video_ready(), video_playing(), video_pos(), video_duration(),
           video_n_subtitle(), phase == PHASE_EMBEDDED, nCue,
           nTracks, codec,
           ready ? (hasAss ? "S_TEXT/ASS confirmado" : "sem ASS") :
                         (errorProbe ? "falhou" : "em andamento"));
  return state;
}

EMSCRIPTEN_KEEPALIVE
int nv_tizen_ass_pause(void) {
  video_pause(1);
  if (phase == PHASE_EMBEDDED) {
    phase = PHASE_DONE;
    printf("[ASS-DIAG] ciclo concluído; embedded TEXT selecionada; frame mantido para captura\n");
  } else if (phase == PHASE_EMBEDDED_NO_TEXT) {
    printf("[ASS-DIAG] ciclo concluído sem confirmação embedded; frame mantido para captura\n");
  } else {
    phase = PHASE_ERROR;
    printf("[ASS-DIAG] ciclo inconclusivo; frame mantido para captura\n");
  }
  fflush(stdout);
  return 1;
}

// The production app draws the login screen before player_draw(); that is
// correct for NuvioTV002, but would hide the overlay in the diagnostic package without
// a session. This entrypoint has its own SDL/GL loop and calls the same
// production player_draw after each AVPlay pump.
EM_ASYNC_JS(void, nv_tizen_ass_frame, (), {
  await new Promise(function (resolve) { requestAnimationFrame(resolve); });
});

int main(int argc, char **argv) {
  SDL_Window *window;
  SDL_GLContext context;
  int dw = 1920, dh = 1080;
  CatItem item;
  (void)argc; (void)argv;

  SDL_SetHint(SDL_HINT_EMSCRIPTEN_ASYNCIFY, "0");
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
    printf("[ASS-DIAG] SDL_Init falhou: %s\n", SDL_GetError()); return 1;
  }
  IMG_Init(IMG_INIT_JPG | IMG_INIT_PNG);
  nv_shield_formats();
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
  SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
  window = SDL_CreateWindow("Nuvio ASS Diagnostic", SDL_WINDOWPOS_UNDEFINED,
                            SDL_WINDOWPOS_UNDEFINED, 1920, 1080,
                            SDL_WINDOW_OPENGL);
  if (!window) {
    printf("[ASS-DIAG] janela falhou: %s\n", SDL_GetError()); return 1;
  }
  context = SDL_GL_CreateContext(window);
  if (!context) {
    printf("[ASS-DIAG] contexto GL falhou: %s\n", SDL_GetError()); return 1;
  }
  SDL_GL_SetSwapInterval(1);
  SDL_GL_GetDrawableSize(window, &dw, &dh);
  glViewport(0, 0, dw, dh);
  gfx_size_target(dw, dh);
  if (!gfx_start()) {
    printf("[ASS-DIAG] gfx_iniciar falhou\n"); return 1;
  }
  if (!txt_start("/app", (float)dw / 1920.0f)) {
    printf("[ASS-DIAG] txt_iniciar falhou\n"); return 1;
  }
  tex_scale((float)dw / 1920.0f);
  tex_start(64);
  gfx_icons_dir("/app/art");
  player_dir("/nuvio-ass-diagnostic");
  memset(&item, 0, sizeof item);
  snprintf(item.kind, sizeof item.kind, "movie");
  snprintf(item.title_text, sizeof item.title_text, "Fixture ASS / AVPlay");
  cat_set(&item, 1);
  player_open(0, NULL);
  player_error_source();
  player_clear_error_source();
  diagnosticsReady = 1;
  printf("[ASS-DIAG] runtime pronto; aguardando fixture\n"); fflush(stdout);

  for (;;) {
    Uint32 now = SDL_GetTicks();
    SDL_PumpEvents();
    txt_new_frame();
    tex_new_frame();
    tex_pump(6);
    nv_tizen_ass_pump();
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    player_draw(now);
    SDL_GL_SwapWindow(window);
    nv_tizen_ass_frame();
  }
}

#endif
