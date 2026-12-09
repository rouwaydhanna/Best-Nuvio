// Bootstrap: window, GL context, loop and telemetry. All the UI lives in the modules.
#include <SDL2/SDL.h>
#include "legpref.h"
#include "legmemo.h"
#include "fila.h"
#include "restricao.h"
#include "sdlcompat.h"
#include <SDL2/SDL_image.h>
#include "gl_compat.h"
#include "app_id.h"
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/heap.h>
#include <malloc.h>
#endif
// Targets WITHOUT webOS. The Mac already skipped these parts through an ifndef __APPLE__;
// the Tizen target (WASM) needs to skip exactly the same ones. Naming the condition
// avoids having to remember two symbols at each point - without this the first
// build for the browser still tried to open libwayland-client.so.0.
#if defined(__APPLE__) || defined(__EMSCRIPTEN__) || defined(__ANDROID__)
#define NV_SEM_WEBOS 1
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifndef NV_SEM_WEBOS
#include <signal.h>
#endif
#include <unistd.h>   // dup2 (stderr on the same descriptor as the log)
#include "gfx.h"
#include "text.h"
#include "marco.h"
#include "rede.h"
#include "tex_cache.h"
#include "webp.h"
#include "cachearte.h"
#include "artehero.h"
#include "arteescolha.h"
#include "artereserva.h"
#include "trailerapple.h"
#include "home.h"
#include "homeestado.h"
#include "text.h"
#include "detail.h"
#include "dados.h"
#include "nuvem.h"
#include "sessao.h"
#include "perfis.h"
#include "sync.h"
#include "traktauth.h"
#include "simklauth.h"
#include "app.h"
#include "registro.h"
#include "avisos.h"
#include "video.h"
#include "addons.h"
#include "ajustes.h"
#include "corviva.h"
#include "catalogo.h"
#include "descoberta.h"
#include "trakt.h"
#include "player.h"
#include "trailer.h"
#include "ponteiro.h"
#include "gif.h"
#ifndef NV_SEM_WEBOS
#include <dlfcn.h>

static void aoSinalTerminar(int sig) {
  (void)sig;
  // Async-signal-safe trace: tells a system kill (SIGTERM from webOS) apart
  // from a crash in the report shown on the next launch (falha.c).
  { static const char m[] = "[main] SIGTERM recebido: o sistema pediu para fechar\n";
    (void)!write(1, m, sizeof m - 1); }
  trailer_fechar();
  video_encerrar();
  fflush(stdout);
  _exit(0);
}
#include <SDL2/SDL_syswm.h>
#endif
#include "layout.h"
#include "sono.h"
#include "protetor.h"
#include "falha.h"
#ifdef __ANDROID__
#include <SDL2/SDL_system.h>
#endif

// PROCESS RSS, in MB, read from /proc/self/statm. It is the number that answers
// "can the texture budget go up?" — the 96 MB cap was chosen
// with 2019's memory in mind and was never checked against what the
// process really occupies on the TV (the LG has 2.2 GB and 860 MB free). Zero
// where there is no /proc (Emscripten has its own [mem]).
static double rssMB(void) {
#ifdef __EMSCRIPTEN__
  return 0.0;
#else
  FILE *f = fopen("/proc/self/statm", "r");
  long paginas = 0, res = 0;
  if (!f) return 0.0;
  if (fscanf(f, "%ld %ld", &paginas, &res) != 2) res = 0;
  fclose(f);
  return (double)res * 4096.0 / 1048576.0;
#endif
}

// The TV's MemAvailable in MB (/proc/meminfo); 0 where there is none. Next
// to rss in the telemetry: a system kill under memory pressure shows up as
// this number falling before the app disappears.
static double livreMB(void) {
#ifdef __EMSCRIPTEN__
  return 0.0;
#else
  FILE *f = fopen("/proc/meminfo", "r");
  char l[128]; long v = 0;
  if (!f) return 0.0;
  while (fgets(l, sizeof l, f)) if (!strncmp(l, "MemAvailable:", 13)) { v = atol(l + 13); break; }
  fclose(f);
  return v / 1024.0;
#endif
}

// Screen capture on demand. The TV's framebuffer cannot be read even as
// root ("Operation not permitted") and LG's capture service answers an error,
// so the only way to see what the app draws is for the app to photograph itself.
// Without this, every visual adjustment depends on someone pointing a phone at the TV.
//
// Protocol: someone creates /tmp/nuvio-shot-req; on the next frame the app writes
// /tmp/nuvio-shot.png and deletes the request.
// Keys injected by file, to check the UI without someone on the sofa with the
// remote: write "down", "ok", "back"... to /tmp/nuvio-key and the app processes it
// as if it came from the D-pad. One key per line, the file is consumed.
static SDL_Keycode codigoDaTecla(const char *nome) {
  if (!strcmp(nome, "up"))    return SDLK_UP;
  if (!strcmp(nome, "down"))  return SDLK_DOWN;
  if (!strcmp(nome, "left"))  return SDLK_LEFT;
  if (!strcmp(nome, "right")) return SDLK_RIGHT;
  if (!strcmp(nome, "ok"))    return SDLK_RETURN;
  if (!strcmp(nome, "back"))  return SDLK_AC_BACK;
  // "log" opens/closes the log panel on screen. Without this, exercising the panel
  // required a TV remote's red key — and on the Mac it does not exist.
  if (!strcmp(nome, "log"))   return SDLK_F9;
  // "azul" opens the Salvos panel, for the same reason as "log" right above: the
  // real key is the remote's BLUE one (NV_SCANCODE_BLUE, 489), and it
  // does not exist on any keyboard. app.c already accepts S as its equivalent; and
  // it is that S that comes out of here, so the path exercised is the same.
  if (!strcmp(nome, "azul"))  return SDLK_s;
  // "zero" cycles the aspect mode in the player (the remote's 0 key).
  if (!strcmp(nome, "zero"))  return SDLK_0;
  return 0;
}

// The file is CONSUMED by truncating, never deleting: /tmp has the sticky bit and the
// files are created by root, so the app (uid 5410) cannot remove them.
// While that was not noticed, each request was reprocessed on every frame —
// a single "down" key became hundreds and focus ran to the end of the page.
static void consome(const char *caminho) {
  FILE *f = fopen(caminho, "w");
  if (f) fclose(f);
}

// Is the request NEW? Guards against the file that cannot be consumed.
//
// `consome` empties by opening with "w" instead of deleting, precisely because of the
// /tmp sticky bit. But that also fails when the file belongs to ANOTHER
// user: a request created over ssh as root stays 644, and the app (uid 5152) can
// neither delete nor truncate it. The request then holds forever.
//
// MEASURED on the owner's TV, and I was the one who caused it: a /tmp/nuvio-shot-req forgotten
// as root made the app capture the whole screen (glReadPixels of 1920x1080 plus
// 8 MB written) ON EVERY FRAME for hours — `aux` went from 0.0 to 100.7 ms and the
// app dropped from 60 to 9 fps. The symptom that arrived was "the interface is sluggish".
//
// Comparing the modification date solves it without depending on writing: a request that
// has not changed since the last time it was served is not a new request.
// The date is only consulted when the consumption FAILS, and not always: it has
// a resolution of one second, and two key bursts in the same second would be
// treated as the same. On the normal path (the app's own file) the consumption
// works and none of this comes into play.
static int pedidoNovo(const char *caminho, time_t *bloqueado) {
  struct stat st;
#ifdef __EMSCRIPTEN__
  // THERE IS NO /tmp/nuvio-* ON TIZEN — nobody injects a key or requests a capture
  // by file there — and each failing stat costs an Emscripten FS.ErrnoError
  // (Error with captured stack + ERRNO_CODES scan), on the main thread,
  // three times per frame. MEASURED in Chrome with the Tizen build: 8.3% of the
  // main thread in ErrnoError, more than all of the WASM together (20/09, #72).
  (void)caminho; (void)bloqueado; (void)st;
  return 0;
#else
  if (stat(caminho, &st) != 0 || st.st_size <= 0) return 0;
  // Request that was already served and cannot be emptied: ignore it until it
  // changes. Without this it holds forever and the work is redone per frame.
  if (*bloqueado && st.st_mtime == *bloqueado) return 0;
  *bloqueado = 0;
  return 1;
#endif
}

// Empties and checks. Returns 0 when it did NOT succeed — different owner, sticky
// bit — and in that case marks the request to be ignored until the date changes.
static int consomeOuBloqueia(const char *caminho, time_t *bloqueado) {
  struct stat st;
  consome(caminho);
  if (stat(caminho, &st) == 0 && st.st_size > 0) {
    *bloqueado = st.st_mtime;
    printf("[main] %s nao pode ser consumido (dono diferente); ignorando\n",
           caminho);
    fflush(stdout);
    return 0;
  }
  return 1;
}
// stat() and not fopen+fseek: this probe runs for THREE files on EVERY
// frame, and each fopen pays for a FILE allocation and two extra syscalls just to
// find out the size. stat answers the same question with one syscall.
static long tamanhoDe(const char *caminho) {
  struct stat st;
  if (stat(caminho, &st) != 0) return -1;
  return (long)st.st_size;
}

// Deferred KEYUP of a held key.
static Uint32 soltarEm = 0;
static SDL_Keycode soltarTecla = 0;

// Deferred BUTTONUP of a "clicar:x,y:hold".
static Uint32 soltarMouseEm = 0;
static SDL_Event soltarMouse;

static void teclasInjetadas(void (*entregar)(const SDL_Event *)) {
  if (soltarMouseEm && SDL_GetTicks() >= soltarMouseEm) {
    soltarMouseEm = 0;
    ponteiro_evento(&soltarMouse, entregar);
  }
  if (soltarEm && SDL_GetTicks() >= soltarEm) {
    SDL_Event up; SDL_zero(up);
    up.type = SDL_KEYUP; up.key.keysym.sym = soltarTecla;
    entregar(&up);
    soltarEm = 0;
  }
  static time_t bloqueadoKey;
  if (!pedidoNovo("/tmp/nuvio-key", &bloqueadoKey)) return;
  FILE *f = fopen("/tmp/nuvio-key", "r");
  if (!f) return;
  char linha[32];
  while (fgets(linha, sizeof linha, f)) {
    char *fim = linha + strlen(linha);
    while (fim > linha && (fim[-1] == '\n' || fim[-1] == '\r' || fim[-1] == ' ')) *--fim = 0;
    // "ok:hold" simulates the long press: its KEYUP is scheduled for after
    // the threshold, instead of coming along with it. Without this nothing that depends on
    // holding the button can be exercised from here.
    int segurar = 0;
    char *dp = strchr(linha, ':');
    if (dp && !strcmp(dp + 1, "hold")) { *dp = 0; segurar = 1; }
    // "abrir:tt0121955" opens the title directly (app.c). Test door, like
    // "guia".
    if (dp && !strncmp(linha, "abrir:", 6)) { app_abrir_titulo(dp + 1); continue; }
    // "mover:960,540" and "clicar:960,540" (and "clicar:960,540:hold") play the
    // role of the Magic Remote (issue #99), in window coordinates — which on the
    // TV are the layout's. They go through ponteiro_evento like a real mouse
    // event, so the hit-test is the same as the remote's.
    if (dp && (!strncmp(linha, "mover:", 6) || !strncmp(linha, "clicar:", 7))) {
      int mx = 0, my = 0, clicar = linha[0] == 'c';
      if (sscanf(dp + 1, "%d,%d", &mx, &my) == 2) {
        SDL_Event m; SDL_zero(m);
        m.type = SDL_MOUSEMOTION; m.motion.x = mx; m.motion.y = my;
        ponteiro_evento(&m, entregar);
        if (clicar) {
          SDL_zero(m);
          m.type = SDL_MOUSEBUTTONDOWN; m.button.button = SDL_BUTTON_LEFT;
          m.button.x = mx; m.button.y = my;
          ponteiro_evento(&m, entregar);
          m.type = SDL_MOUSEBUTTONUP;
          if (strstr(dp + 1, ":hold")) { soltarMouseEm = SDL_GetTicks() + NV_HOLD_MS + 120; soltarMouse = m; }
          else ponteiro_evento(&m, entregar);
        }
      }
      continue;
    }

    SDL_Keycode k = codigoDaTecla(linha);
    if (!k) continue;
    SDL_Event e; SDL_zero(e);
    e.type = SDL_KEYDOWN; e.key.keysym.sym = k;
    entregar(&e);

    // The KEYUP pair exists because part of the interface only decides when the key
    // goes UP — the short tap versus OK's long press, for example. Sending
    // only the KEYDOWN left those actions mute.
    if (segurar) { soltarEm = SDL_GetTicks() + NV_HOLD_MS + 120; soltarTecla = k; }
    else { e.type = SDL_KEYUP; entregar(&e); }
  }
  fclose(f);
  consomeOuBloqueia("/tmp/nuvio-key", &bloqueadoKey);
}

// Size of the buffer the capture reads from. Defined at startup, together with the
// viewport.
static int capW = (int)NV_TELA_W, capH = (int)NV_TELA_H;

// Same protocol as the other tools: write a URL to /tmp/nuvio-video and the
// app plays it. It is the only way to test playback without someone on the sofa — and the
// video cannot be checked by capture, because it lives on another plane.
static void videoSeSolicitado(void) {
  static time_t bloqueado;
  char url[1024];
  FILE *f;
  if (!pedidoNovo("/tmp/nuvio-video", &bloqueado)) return;
  f = fopen("/tmp/nuvio-video", "r");
  if (!f) return;
  if (fgets(url, sizeof url, f)) {
    char *fim = url + strlen(url);
    while (fim > url && (fim[-1] == '\n' || fim[-1] == '\r')) *--fim = 0;
    printf("[video] pedido: %s\n", url);
    fflush(stdout);
    if (url[0] == '-') video_parar();
    else { video_tocar(url); video_janela(0, 0, 1920, 1080); }
  }
  fclose(f);
  consomeOuBloqueia("/tmp/nuvio-video", &bloqueado);
}

static void capturaSeSolicitado(void) {
  static time_t bloqueado;
  if (!pedidoNovo("/tmp/nuvio-shot-req", &bloqueado)) return;
  consomeOuBloqueia("/tmp/nuvio-shot-req", &bloqueado);

  // Reads the whole DRAWABLE, not a fixed 1920x1080: on a retina screen the buffer is bigger
  // than the window, and reading the window size captures only a quarter of the image.
  int w = capW, h = capH;
  size_t n = (size_t)w * h * 4;
  unsigned char *px = malloc(n);
  if (!px) return;
  glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);

  // BMP written by hand, in ONE fwrite. SDL_SaveBMP converts pixel by pixel when
  // the masks do not match the native format, and on this CPU that takes seconds:
  // the file was incomplete when I went to read it. Here the only conversion is the
  // R<->B swap, done in the buffer itself.
  for (size_t i = 0; i < n; i += 4) { unsigned char t2 = px[i]; px[i] = px[i+2]; px[i+2] = t2; }

  unsigned int tam = 54 + (unsigned int)n;
  unsigned char cab[54] = {0};
  cab[0] = 'B'; cab[1] = 'M';
  cab[2] = tam & 255; cab[3] = (tam >> 8) & 255; cab[4] = (tam >> 16) & 255; cab[5] = (tam >> 24) & 255;
  cab[10] = 54; cab[14] = 40;
  cab[18] = w & 255; cab[19] = (w >> 8) & 255;
  // POSITIVE height = rows from bottom to top, which is exactly the order
  // in which glReadPixels returns them. So there is no inversion to do.
  cab[22] = h & 255; cab[23] = (h >> 8) & 255;
  cab[26] = 1; cab[28] = 32;
  cab[34] = n & 255; cab[35] = (n >> 8) & 255; cab[36] = (n >> 16) & 255; cab[37] = (n >> 24) & 255;

  // writes to a temporary and only then renames: whoever reads never gets a half file
  FILE *f = fopen("/tmp/.nuvio-shot.tmp", "wb");
  if (f) {
    fwrite(cab, 1, 54, f);
    fwrite(px, 1, n, f);
    fclose(f);
    rename("/tmp/.nuvio-shot.tmp", "/tmp/nuvio-shot.bmp");
    printf("captura: /tmp/nuvio-shot.bmp (%u bytes)\n", tam);
  }
  free(px);
}

#ifdef __EMSCRIPTEN__
// Yields control to the browser once per frame, WAITING FOR THE rAF.
//
// The first version used emscripten_sleep(0), which becomes setTimeout(0). MEASURED
// in Chrome: 0.5 FPS, with the app itself reporting "pior=0.0ms" — the drawing work
// cost zero and the whole time was waiting. Reason: setTimeout in a background
// tab is throttled to one call per second, and even in the foreground it has
// no relation at all to vsync.
//
// requestAnimationFrame is the only clock the browser's compositor
// respects. EM_ASYNC_JS suspends the C function (via ASYNCIFY) until the promise
// resolves, so main's `while` remains the app's loop — no splitting
// the frame body into a callback.
EM_ASYNC_JS(void, nv_ceder_quadro, (), {
  await new Promise(function (r) { requestAnimationFrame(r); });
});
#endif

int main(int argc, char **argv) {
  // Without the app's identity, webOS's SDL registers the surface as "(null)" and
  // the compositor does NOT show the window — the app runs at 60fps drawing for
  // nobody. Measured: "Invalid appId specified OR Unsupported Application Type".
#ifndef NV_SEM_WEBOS
  setenv("APPID", NV_APP_ID, 0);
  setenv("LS2_APPID", NV_APP_ID, 0);
  setenv("SDL_VIDEODRIVER", "wayland", 0);
#endif
  // Launched by the SAM, stdout and stderr go to /dev/null — all the telemetry
  // (FPS, textures, keys) was being silently discarded. A log in a file
  // is the only way to read anything from a native app in normal execution.
  //
  // THE PATH COMES FROM registro.c and is not written here. It is the same file that
  // the on-screen log panel reads when it opens; with the name repeated on both sides,
  // changing one and forgetting the other would give an empty panel with no clue as to
  // why. NULL = this build redirects nothing (the Mac, where the log goes
  // to the terminal, and the Tizen target, where there is no useful file) — which is
  // exactly what the old #ifndef NV_SEM_WEBOS already did.
#ifndef NV_SEM_WEBOS
  signal(SIGTERM, aoSinalTerminar);
#endif
  { const char *log = registro_arquivo();
    // THE PREVIOUS SESSION'S LOG SURVIVES ONE ROUND: renamed before the new one
    // truncates the file. It is what "Enviar registro" sends when the previous
    // session died without saying goodbye (avisos.h). It costs one rename; the file
    // belongs to the app itself, so /tmp's sticky bit does not get in the way.
    //
    // stderr is the SAME descriptor as stdout (dup2), not a second freopen. With
    // "w" on one and "a" on the other, each had its own offset: stdout
    // wrote over what stderr had just appended. Measured on the C9 on
    // 23/09: no stderr line survived in the file (the libass diagnostic,
    // "[legenda] libass: ...", never showed up) and ~1600 lines were left
    // empty — the leftovers of the overwritten texts.
    if (log) { rename(log, "/tmp/nuvio-anterior.log");
               if (freopen(log, "w", stdout)) { fflush(stderr); dup2(fileno(stdout), fileno(stderr)); } } }
  setvbuf(stdout, NULL, _IOLBF, 0);
  if (!getenv("XDG_RUNTIME_DIR")) setenv("XDG_RUNTIME_DIR", "/tmp/xdg", 1);

  // The SAM launches the app passing the launch JSON as argv[1], so we only treat
  // argv[1] as a path when it is NOT JSON.
  char dirBuf[512];
  const char *dirArte = NULL;
  if (argc > 1 && argv[1][0] != '{') dirArte = argv[1];
  if (!dirArte) {
    char *base = SDL_GetBasePath();
    if (base) { snprintf(dirBuf, sizeof dirBuf, "%sart", base); SDL_free(base); dirArte = dirBuf; }
    else dirArte = "/tmp/art";
  }
#ifdef __ANDROID__
  // The APK package is read-only. Session, cache and settings stay in the app's
  // private sandbox, which survives restarts without asking for storage permission.
  { const char *privado = SDL_AndroidGetInternalStoragePath();
    if (privado && *privado) setenv("NUVIO_DADOS", privado, 1); }
#endif

  // The webOS compositor swallows BACK and opens the apps bar — unless the
  // surface declares that the app wants the key. Whoever makes that declaration is the
  // LG SDL's Wayland backend, through this hint, and it is only read at window
  // CREATION: setting it afterwards does not help.
  //
  // With the hint on, Back arrives as webOS's own scancode (482), and
  // not as SDLK_AC_BACK nor as the 461 of web apps. That is why the
  // log of all SDL events showed nothing: the key was never
  // delivered, and the code it uses was not the one I was looking for either.
  SDL_SetHint("SDL_WEBOS_ACCESS_POLICY_KEYS_BACK", "true");

#ifdef __EMSCRIPTEN__
  // SDL_Delay NEVER via emscripten_sleep. With -sASYNCIFY SDL2 swaps
  // SDL_Delay for emscripten_sleep, which only exists on the main thread; our
  // SDL_Delay calls are all in worker threads (descoberta, streams,
  // recomenda, atualizacao) and, with ASYNCIFY_ONLY (tizen.sh), one of them aborts
  // the worker with "invalid state: 1". With the hint at 0 SDL_Delay becomes the
  // pthreads' nanosleep, which is what was always wanted there. The frame loop
  // does not use SDL_Delay: it yields through the rAF (nv_ceder_quadro).
  SDL_SetHint(SDL_HINT_EMSCRIPTEN_ASYNCIFY, "0");
#endif
  if (SDL_Init(SDL_INIT_VIDEO) != 0) { printf("SDL_Init: %s\n", SDL_GetError()); return 1; }
  IMG_Init(IMG_INIT_JPG | IMG_INIT_PNG);
  // Before any thread: see nv_blindar_formatos in sdlcompat.h (issue #65).
  nv_blindar_formatos();

#ifdef __APPLE__
  // Compatibility profile: it is the only one on macOS that still accepts GLSL 1.20 and
  // the fixed functions that GLES2 has as core.
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_COMPATIBILITY);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
  Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_ALLOW_HIGHDPI;
#else
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  // Alpha channel in the framebuffer. Without it the surface has no way of becoming
  // transparent, and the device's video plane — which sits BEHIND the window and
  // only shows through the alpha — could never be revealed.
  SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
  // And 8 bits per color, requested and not inherited: SDL's default is 3/3/2 minimum,
  // and an EGL that lists RGB565 before 8888 would deliver 32 levels per channel —
  // a step of 8/255, which no dither hides. On the C9 EGL already gave 8888
  // (log: "framebuffer R8 G8 B8 A8"); the request is for the other LGs.
  SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
#ifdef __EMSCRIPTEN__
  // The TV's browser already delivers the page fullscreen; asking for FULLSCREEN
  // here would require a user gesture and would fail silently.
  Uint32 flags = SDL_WINDOW_OPENGL;
#else
  Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN;
#endif
#endif
  // 4K IS NOT POSSIBLE ON THIS DEVICE — MEASURED, not assumed.
  //
  // The TV is 4K, and the idea (the owner's) was to render at 3840x2160 and draw everything
  // at double: the text would stop being rasterized at 1080p and upscaled by the
  // panel, which is the blur that shows up next to the web app.
  //
  // Both paths were tried, on the TV, with the app's own frame counter
  // writing to /tmp/nuvio-fps.txt:
  //   1. SDL_CreateWindow with 3840x2160  -> drawable=1920x1080
  //   2. appinfo.json "resolution": "3840x2160" -> drawable=1920x1080
  // The webOS 4.10 compositor fixes the native app's surface at 1080p and
  // silently ignores both requests. There is nothing to optimize here: the way out
  // would be the panel receiving 1080p and upscaling, which is what already happens.
  //
  // Baseline for future comparison, measured on this screen (home, no scrolling):
  //   drawable=1920x1080 FPS=50.0 pior=21ms janks=0
  //
  // txt_iniciar keeps receiving the drawable's scale: on the device it is 1 and
  // changes nothing, on the Mac (retina) it is 2 and the preview stops lying.
  // MEASUREMENT BUILD, TURNED ON ONLY BY A COMPILE FLAG (issue #28).
  //
  // The measurement above is from 2019, on a C9. The reporter has a 2024 B4, with a
  // much newer compositor, and there is none of those here to test. Instead of
  // guessing or embedding a setting nobody knows works, this flag
  // exists: `NUVIO_EXTRA_CFLAGS=-DNV_PEDIR_4K bash tools/arm.sh --ipk`
  // generates an .ipk that REQUESTS 3840x2160 and prints what it received on the
  // `janela=... drawable=...` line that already exists right below.
  //
  // If the drawable comes back 3840x2160, the rest of the app already follows: txt_iniciar and
  // tex_escala receive dw/NV_TELA_W, which is the same path through which the preview
  // on the Mac (retina) draws at 2x. If it comes back 1920x1080, the answer is the same as the
  // C9's and there is nothing to do on this side.
  int pedeW, pedeH;

  // THE DATA BEFORE THE WINDOW, and only because of this choice.
  //
  // dados_iniciar used to sit near app_iniciar, well after here. But the surface
  // size is decided NOW, once, and there is no way to resize it
  // afterwards — so the setting needs to be readable beforehand. It does not depend on
  // SDL: it touches getenv/fopen/mkdir, and on Emscripten it mounts the IDBFS. `dirArte`
  // has been resolved since the top of main.
  dados_iniciar(dirArte);
  #ifdef NV_LEVE
  printf("[leve] build de diagnostico: pool de fios 12, sem canal de avisos, sem recomendacoes, sem sync periodico, sem GIF de foco\n");
#endif
  avisos_iniciar();   // reads the previous session's mark and writes this one's
  falha_instalar();   // crash signals -> falha.txt (needs dados_iniciar's dir)
  falha_iniciar(avisos_crash_detectado());
  // AND THE SETTINGS RIGHT BEHIND IT, for the same reason: ajustes_4k() reads `valor[]`, which
  // only leaves the default after this call. Without it the option existed on screen,
  // wrote to the file and had no effect at all — the worst kind of setting.
  //
  // The usual call, down below, STAYS: it runs after addons_carregar
  // and is the one that establishes the language and the mirror of the row limit. Rereading the
  // same file twice is cheap and leaves that block intact.
  ajustes_dir(dados_dir()[0] ? dados_dir() : dirArte);
  // SAME FOLDER AS ajustes_dir right above, and for the same reason: without this
  // art/player.txt (subtitle style, aspect) wrote to the ART folder, not the
  // DATA one — and only the data one survives the TV killing the process (issue
  // #42, "Settings are not getting saved").
  player_dir(dados_dir()[0] ? dados_dir() : dirArte);

  // 4K ONLY WHERE THE TV ALLOWS IT, AND ONLY IF ASKED.
  //
  // Measured at the two extremes: a 2019 C9 (webOS 4.10) IGNORES the request
  // silently and returns 1920x1080, both through SDL_CreateWindow and through
  // `resolution` in appinfo.json; a 2024 B4 GRANTS it — the reporter of #28
  // measured `drawable=3840x2160` and said the fluidity did not change, with the
  // interface already drawn at four times the pixels.
  //
  // That is why it is a setting and not the default: where the TV grants it, quadrupling the
  // fill is the decision of whoever is watching, not mine. Where it does not
  // grant it, turning it on does no harm at all — it goes back to 1080p and the log says so.
  //
  // NV_PEDIR_4K still exists for the measurement build, which needs to request
  // without depending on a saved setting.
  { int quer4k = ajustes_4k();
#ifdef NV_PEDIR_4K
    quer4k = 1;
    printf("[4k] build de medicao: pedindo 3840x2160\n");
#endif
    pedeW = quer4k ? 3840 : (int)NV_TELA_W;
    pedeH = quer4k ? 2160 : (int)NV_TELA_H;
    if (quer4k) { printf("[4k] pedindo %dx%d — a linha `janela=` abaixo diz o "
                         "que a TV concedeu\n", pedeW, pedeH); fflush(stdout); } }
  SDL_Window *win;
  win = SDL_CreateWindow("Best Nuvio", SDL_WINDOWPOS_CENTERED,
                                     SDL_WINDOWPOS_CENTERED,
                                     pedeW, pedeH, flags);
  if (!win) { printf("janela: %s\n", SDL_GetError()); return 1; }
  // SYSTEM CURSOR ON IN webOS, OFF IN THE REST (issue #99).
  //
  // On webOS SDL_ShowCursor(SDL_DISABLE) DOES NOT ONLY HIDE the Magic
  // Remote's arrow: LG's SDL (the C9's 2.0.5-webos) stops delivering SDL_MOUSEMOTION and
  // SDL_MOUSEBUTTON. MEASURED on the C9 on 23/09 injecting the pointer into the remote's
  // evdev: off, what arrived were the 484 (cursor appeared), the window's ENTER and
  // the wheel — and no motion; on, MOUSEMOTION in 1920x1080 coordinates
  // and MOUSEBUTTONDOWN/UP button 1 on click. That is why here it stays on, and the
  // arrow drawn is the system's own (ponteiro.c does not draw another).
  // On the Mac the system cursor stays hidden and the app draws its own.
#ifdef NV_SEM_WEBOS
  SDL_ShowCursor(SDL_DISABLE);
#else
  SDL_ShowCursor(SDL_ENABLE);
#endif
#ifndef NV_SEM_WEBOS
  // Declares the surface NON-opaque. By default the compositor treats the window as
  // opaque and discards the whole alpha channel — the gfx_furo hole would exist in the
  // framebuffer and still nothing would show up behind it.
  //
  // Two traps measured on this device, both silent:
  // 1. the SDL here writes an SDL_SysWMinfo BIGGER than the header declares, so the
  //    struct goes in a roomy buffer and not in a variable of the "right" size;
  // 2. `version` has to come from SDL_GetVersion(); filled in by hand, SDL
  //    refuses silently and the only clue is the black screen.
  {
    static char infoBuf[512];
    SDL_SysWMinfo *info = (SDL_SysWMinfo *)infoBuf;
    SDL_GetVersion(&info->version);
    if (SDL_GetWindowWMInfo(win, info)) {
      // The SDK's SDL_config.h comes with SDL_VIDEO_DRIVER_WAYLAND turned off, so
      // the info.wl field does not even exist in the header — but the device's SDL IS wayland.
      // Reading by offset avoids depending on a header that describes another
      // compilation: version takes 3 bytes (aligned to 4), subsystem comes at 4, and
      // the union starts at 8. For wayland it is {display, surface, ...}.
      int sub = *(int *)(infoBuf + 4);
      void **campos = (void **)(infoBuf + 8);
      void *sup = campos[1];
      void *wl = dlopen("libwayland-client.so.0", RTLD_NOW);
      void (*marshal)(void *, unsigned, ...) =
          wl ? (void (*)(void *, unsigned, ...))dlsym(wl, "wl_proxy_marshal") : NULL;
      printf("syswm sub=%d display=%p surface=%p\n", sub, campos[0], sup);
      // Opcode 4 of wl_surface is set_opaque_region; NULL = "nothing is opaque".
      // No commit on purpose: the commit comes from the next SwapWindow.
      if (marshal && sup && sub == 6 /* SDL_SYSWM_WAYLAND */) { marshal(sup, 4, NULL); printf("superficie nao-opaca\n"); }
      else printf("sem wayland: video nao vai aparecer\n");
    }
  }
#endif
  SDL_GLContext ctx = SDL_GL_CreateContext(win);
  // The Magic Remote cursor is drawn by the app (ponteiro.c). After the
  // context: its startup log reads the current window.
  ponteiro_iniciar();
#ifdef __APPLE__
  // No vsync on the Mac. Homebrew's SDL2 became a layer over SDL3
  // (sdl2-compat), and in it SwapWindow gets stuck waiting for a vsync signal
  // that never arrives when the window is not in the foreground — the app hangs on the
  // first frame. On the device SDL2 is the real one and vsync stays on,
  // which is what keeps the 60fps stable there.
  SDL_GL_SetSwapInterval(0);
#else
  SDL_GL_SetSwapInterval(1);
#endif
  // The buffer's REAL size matters more than the requested size: this TV is 4K, and
  // if the compositor delivers a 3840x2160 surface each full-screen layer
  // costs four times what the 1080p calculation says.
  int dw = 0, dh = 0, jw = 0, jh = 0;
  SDL_GL_GetDrawableSize(win, &dw, &dh);
  SDL_GetWindowSize(win, &jw, &jh);
  printf("GPU: %s | %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));
  printf("janela=%dx%d drawable=%dx%d\n", jw, jh, dw, dh);
  // Requesting SDL_GL_ALPHA_SIZE does not guarantee receiving it: EGL picks the closest
  // config and may deliver 0 bits of alpha silently. With 0 here, the surface hole
  // is impossible and the video plane will NEVER show up, no matter how
  // right the ACB side is.
  { int a = -1, r = -1, g = -1, b = -1;
    SDL_GL_GetAttribute(SDL_GL_ALPHA_SIZE, &a);
    SDL_GL_GetAttribute(SDL_GL_RED_SIZE, &r);
    SDL_GL_GetAttribute(SDL_GL_GREEN_SIZE, &g);
    SDL_GL_GetAttribute(SDL_GL_BLUE_SIZE, &b);
    printf("framebuffer R%d G%d B%d A%d%s\n", r, g, b, a,
           a > 0 ? "" : "  <<< SEM ALPHA: video nao tem como aparecer");
    // What GL says about the ENABLED target, and not what SDL read from the EGL config: they are
    // different sources, and only this one sees a drawable that the driver downgraded.
    { GLint br = -1, bg = -1, bb = -1, ba = -1;
      glGetIntegerv(GL_RED_BITS, &br);   glGetIntegerv(GL_GREEN_BITS, &bg);
      glGetIntegerv(GL_BLUE_BITS, &bb);  glGetIntegerv(GL_ALPHA_BITS, &ba);
      printf("framebuffer GL R%d G%d B%d A%d%s\n", br, bg, bb, ba,
             (br > 0 && br < 8) ? "  <<< MENOS DE 8 BITS: degrade vai sair em faixas" : ""); } }

  // FINE STARTUP MILESTONES. On the Samsung TV the log stopped exactly at the line
  // "framebuffer ..." above and nothing else came out — no error, no exception. Between
  // that printf and the next there were four steps, all trivial, and guessing
  // which would cost a trip to the TV per attempt. These milestones cost one line
  // each and answer on the first try.
  printf("[arranque] viewport\n"); fflush(stdout);

  // On a retina screen the drawable is bigger than the window; without adjusting the viewport, the
  // drawing takes up a quarter of the screen.
  SDL_GL_GetDrawableSize(win, &dw, &dh);
  glViewport(0, 0, dw, dh);
  gfx_tamanho_alvo(dw, dh);
  capW = dw; capH = dh;

  // The milestones' clock starts HERE and not at the top of main: what comes before is
  // argument parsing and SDL_Init, which do not depend on anything of ours.
  printf("[arranque] marco_iniciar\n"); fflush(stdout);
  marco_iniciar();
  printf("[arranque] rede_preparar\n"); fflush(stdout);
  // BEFORE tex_iniciar and app_iniciar, which are what create the network threads.
  rede_preparar();
  printf("[arranque] gfx_iniciar (compila os shaders)\n"); fflush(stdout);
  marco("gfx_iniciar");
  if (!gfx_iniciar()) { printf("[arranque] gfx_iniciar FALHOU\n"); fflush(stdout); return 1; }
  printf("[arranque] gfx_iniciar ok\n"); fflush(stdout);
#ifdef __EMSCRIPTEN__
  // STARTUP YIELDS TO THE BROWSER AT TWO POINTS (24/09/2026). From the top of main
  // to the first frame it was a SINGLE main-thread task: 1.0 to 3.4 s in
  // the Samsung logs (`[t] ... primeiro quadro na tela` = 1067, 1455,
  // 2561, 3253, 3448 ms; `longtask-max=2755`/`4325 ms` in the first report).
  // Most of it is shader compilation (gfx_iniciar: 0.7 to 2.0 s on the 1 GB
  // TV) and the rest is app_iniciar + assembling the first frame. Yielding one
  // rAF here and after app_iniciar does not shorten any of that; it splits the task
  // into three, and the browser (and the page watchdog that stops responding, if the TV has
  // one) sees the page breathe in the middle. The canvas has nothing drawn yet.
  nv_ceder_quadro();
#endif
  // fonts/ sits next to art/: drops the last component of the art path
  char dirRec[512];
  snprintf(dirRec, sizeof dirRec, "%s", dirArte);
  char *barra = strrchr(dirRec, '/');
  if (barra) *barra = 0;
  txt_definir_fonte_app(ajustes_fonte_app());
  txt_iniciar(dirRec, (float)dw / NV_TELA_W);
  // The SAME scale goes to the texture cache: it is what decides each art's decode
  // cap from the width at which the card draws it.
  // Without this every card decoded with the single cap of 640 and the cache hit the
  // budget at ~40 textures.
  tex_escala((float)dw / NV_TELA_W);
  marco("fontes+tex prontos");
  // 192 slots, not 96. The slot cap only makes sense together with the size of
  // each texture: with the single cap of 640 each cost 2.4 MB and 96 slots already
  // blew the 96 MB budget (measured: `texturas=40 pend=32 92.3MB` with the
  // home scrolling — the cache evicted what was still on screen). With the cap
  // per use the same art costs ~500 KB on the TV, and 192 slots fit comfortably.
  //
  // This also doubles the cap on items IN FLIGHT, which is nMax/3 in slotLivre: the
  // row that comes onto the screen requests everything at once instead of requesting gradually.
#ifdef __EMSCRIPTEN__
  // THE BROWSER'S DECODER IS BORN HERE, and not on the first request: creating a
  // Worker and a channel is main-thread work, and on the first request it could already
  // be stuck in a long task (see the direct channel in webp.c).
  navegador_iniciar();
#endif
  tex_iniciar(192);
  // THE ART POLICY ASKS THE CACHE what has already failed: that is how it knows how to
  // move from metahub (1920, cheap) to TMDB's fallback without requesting twice
  // the same art that does not exist. See artehero.h.
  artehero_definir_falhou(tex_falhou);
  // "Destaque com outra arte" checks that the other art is not the SAME file
  // as the card's (same real url or same bytes) — artereserva.h.
  artehero_definir_igual(arte_mesma_imagem);
  artehero_definir_resolvida(arte_fonte_resolvida);
  // The art chosen by hand (#142): read from disk on the first lookup.
  artehero_definir_escolha(arteesc_fundo, arteesc_logo);
  // The featured item's "Apple TV" source: the key art that the trailer search brings.
  arte_fonte_definir_apple(trailerapple_arte);
  // The account comes BEFORE the UI: app_iniciar decides between opening on the home and opening on the
  // login, and to decide it needs to know whether there is a saved session. (dados_iniciar
  // already ran up there, before the window — see the 4K note.)
  nuvem_configurar(dirArte);
  sessao_iniciar();
  perfis_carregar_ativo();
  // Links made ON THIS TV. They come before trakt_carregar (which reads the package's
  // file) so the user's link beats the file of whoever built it — and in a
  // distributable package that file does not even exist.
  // PER PROFILE: the saved profile's, which perfis_carregar_ativo just read.
  // If the picker screen switches the profile, app.c calls traktauth_trocar_perfil.
  traktauth_carregar_perfil(perfis_ativo());
  simklauth_carregar_perfil(perfis_ativo());
  restricao_carregar(perfis_ativo());
  fila_carregar(perfis_ativo());
  legpref_carregar(perfis_ativo());
  legmemo_carregar(perfis_ativo());
  ajustes_sincronizar_classificacao();
  if (!app_iniciar(dirArte)) return 1;
  protetor_iniciar();
  // Live color: the last scene's palette comes back BEFORE the first frame, so
  // whoever uses the dynamic theme already opens the app in the last title's color.
  corviva_carregar();
#ifdef __EMSCRIPTEN__
  nv_ceder_quadro();   // the second point: see the note right after gfx_iniciar
#endif
  // Progress is USER data: it leaves the package folder, which is the same for
  // everyone who uses the device, and goes to the installation folder.
  if (dados_dir()[0]) cat_dir_gravacao(dados_dir());

  // TWO FOLDERS, not one.
  //
  // `dirArte` is the PACKAGE: read-only by definition. On webOS that was theoretical
  // (the installed .ipk is writable in developer mode) and that is why everything fit in
  // a single variable. On the Tizen target it stopped being so: the .wgt is truly
  // read-only, and in today's build /app/art comes from --preload-file, that is MEMFS,
  // which is ERASED on every reload. Writing there does not fail — and it is the worst of both
  // worlds, because it vanishes without an error.
  //
  // `dirDados` is the folder discovered by dados_iniciar: /nuvio (IDBFS) on Tizen,
  // ~/.nuvio or /media/developer/temp/nuvio on the others. When none works,
  // dados_iniciar itself already chose dirArte as a last resort and the two
  // coincide again — which is exactly today's behavior.
  const char *dirDados = dados_dir()[0] ? dados_dir() : dirArte;

  // The addons configuration lives alongside the art. If absent, the app goes on with the
  // sample list — it is never left with nothing to show. addons.c looks at the
  // writable folder first: the ACCOUNT's list is stored there and survives a reload.
  addons_carregar(dirArte);
  // Settings are also the USER's, not the package's.
  ajustes_dir(dirDados);
  // The persisted structure can only be compared after loading the configuration.
  homeestado_iniciar();
  { // Native keeps compressed art in the writable folder, subject to LRU pruning.
    // Tizen initializes here the separate IndexedDB for images, read on demand;
    // the IDBFS folder remains available for the legacy GIF path.
    char c[600];
    snprintf(c, sizeof c, "%s/cache", dirDados);
    tex_cache_dir(c); }
  // The interface icons come from art/icones (the web app's SVGs rasterized).
  gfx_icones_dir(dirArte);
  // Network catalog. The package's one is already loaded and stays on screen until the
  // response arrives — opening empty while searching would be worse than showing
  // yesterday's for two seconds.
  trakt_carregar(dirArte);
  desc_tmdb(dirArte);
  desc_iniciar();
  // LAYOUT RESOLUTION, and not half: the snapshot is the still background behind the
  // Salvos panel (app.c), and the left of it is a 1120 px strip of the home
  // at 42 % brightness — at half, the rows' text blurred at the instant
  // the copy replaced the drawn home. RGB, ~6 MB.
  gfx_snap_iniciar((int)NV_TELA_W, (int)NV_TELA_H);
  // Tiny target on purpose: it is it stretched that becomes the background blur.
  // 480x270: with the two-pass gaussian, what matters is not the target being
  // tiny (that is what produced blocks when stretching) but the blur being
  // real. Stretched 4x, no texel edge shows.
  gfx_borrao_iniciar(480, 270);

  Uint32 ultRelato = SDL_GetTicks();
  double txtMsQuadro = 0, piorTxtMs = 0;
  int    txtNQuadro = 0, piorTxtN = 0;
  int quadros = 0, janks = 0; double pior = 0;

  // PER-PHASE TELEMETRY. The worst frame cost 22ms on a 20ms target and there
  // was no way to know WHERE. The clocks are CPU ones (SDL_GetPerformanceCounter)
  // and there is NO glFinish anywhere: glFinish hides the jank, because it
  // spreads the GPU cost equally over all frames instead of letting
  // the delay show up where it is born. Here, `des` is the cost of SUBMITTING
  // the drawing (CPU) and `swap` absorbs the vsync wait PLUS what the GPU still
  // owed — a GPU-heavy frame shows up as a big swap, a CPU-heavy frame
  // shows up in the phase that caused it.
  double perFreq = (double)SDL_GetPerformanceFrequency();
  Uint64 ultQuadro = SDL_GetPerformanceCounter();
  double fEv=0, fBomb=0, fUpd=0, fDes=0, fSwap=0, fAux=0, fClr=0;
  int fUplN=0, pUplN=0; long fUplB=0, pUplB=0;
  double pEv=0, pBomb=0, pUpd=0, pDes=0, pSwap=0, pAux=0, pClr=0;
  // Inside `des`: how much is GL traversal and how much is cache lookup.
  double fFill=0, pFill=0; int fNCheio=0, pNCheio=0;
  double fGfxMs=0, fTexMs=0, fOutMs=0; int fNRect=0, fNProg=0, fNBind=0, fNBusca=0, fNOut=0;
  double pGfxMs=0, pTexMs=0, pOutMs=0; int pNRect=0, pNProg=0, pNBind=0, pNBusca=0, pNOut=0;
#define NV_T0() (SDL_GetPerformanceCounter())
#define NV_DT(a) ((SDL_GetPerformanceCounter() - (a)) * 1000.0 / perFreq)

#ifdef __EMSCRIPTEN__
  // WHOSE THE LONG TASK IS (23/09/2026). The [navegador] says the main
  // thread stopped for 1 to 31 s (Samsung 1.4.1), but not whether it was OUR frame
  // or what runs between two frames (proxied pthread calls, IDBFS,
  // shell timers, the browser itself). With FPS below 7 not even the
  // [quadro] showed up (the `quadros > 20` below), and that was exactly when
  // the tasks were biggest. c-max: the longest stretch of C without yielding (from the return of
  // nv_ceder_quadro to the next call: a whole browser task is
  // ours). fora-max: the longest wait inside nv_ceder_quadro (what the
  // browser did in the middle). longtask-max ~ fora-max with a small c-max = it is not
  // loop code.
  Uint64 fimCeder = SDL_GetPerformanceCounter();
  double cMaxMs = 0, foraMaxMs = 0;
#endif
  while (!app_quer_sair()) {
    SDL_Event e;
    Uint64 tEv = NV_T0();
    // CATALOG FRAME TURNOVER, before any screen touches cat_item():
    // here no item pointer from the previous frame is still in hand, so
    // the blocks swapped out during it can die. See cat_quadro.
    cat_quadro();
    // While the detail exists it keeps the whole keyboard: the home
    // is still drawn underneath, but must not react to the D-pad.
    while (SDL_PollEvent(&e)) {
      ponteiro_diag(&e);
      if (e.type == SDL_WINDOWEVENT) {
        // Last sign of life in the session mark (avisos_sinal): it is what says,
        // on the next opening, whether the session that "did not say goodbye" had gone
        // to the background before dying.
        const char *ev = NULL;
        switch (e.window.event) {
          case SDL_WINDOWEVENT_HIDDEN:       ev = "oculto"; break;
          case SDL_WINDOWEVENT_SHOWN:        ev = "visivel"; break;
          case SDL_WINDOWEVENT_MINIMIZED:    ev = "minimizado"; break;
          case SDL_WINDOWEVENT_FOCUS_LOST:   ev = "foco-perdido"; break;
          case SDL_WINDOWEVENT_FOCUS_GAINED: ev = "foco-voltou"; break;
          default: break;
        }
        if (ev) avisos_sinal(ev, (float)rssMB());
        // In the log too: "the app went to the LG home screen" may be the
        // system HIDING the app (then closing it in the background), and the
        // order of these lines against the trailer's says which.
        if (ev) { printf("[janela] %s (rss=%.0fMB)\n", ev, rssMB()); fflush(stdout); }
        if (e.window.event == SDL_WINDOWEVENT_HIDDEN || e.window.event == SDL_WINDOWEVENT_MINIMIZED) falha_visivel(0);
        if (e.window.event == SDL_WINDOWEVENT_SHOWN || e.window.event == SDL_WINDOWEVENT_RESTORED ||
            e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) falha_visivel(1);
        // To the background: a trailer muted through the TV's mute must not
        // leave the TV silent for the next app (trailer_fechar unmutes).
        if ((e.window.event == SDL_WINDOWEVENT_HIDDEN || e.window.event == SDL_WINDOWEVENT_MINIMIZED) &&
            trailer_aberto())
          trailer_fechar();
        continue;
      }
      // POINTER (Magic Remote, issue #99): mouse, wheel and webOS's 484/485
      // cursor notices live there; what it translates into a key reaches
      // app_evento as if it came from the D-pad.
      // SCREENSAVER: every input counts as activity, and with it up the key
      // that wakes it is swallowed (protetor.h).
      if (protetor_evento(&e)) continue;
      if (ponteiro_evento(&e, app_evento)) continue;
      // webOS's BACK arrives with its own scancode (482), not as AC_BACK, and
      // with KEYDOWN and KEYUP almost together — only the KEYDOWN counts. This had
      // already been solved once and broke again when I cleaned up the old patches:
      // the handling went out with them.
#ifdef __EMSCRIPTEN__
      // TIZEN: the Samsung remote's Return is keyCode 10009 (XF86Back), which
      // does not exist in SDL's table. tizen-shell.html translates it to Escape, and
      // HERE Escape becomes AC_BACK — the same code webOS delivers.
      //
      // Normalize at the single point, and not screen by screen, because the defect
      // appeared exactly where that was missing: the filmography only handled
      // AC_BACK (detail.c), so on Tizen back did not go back from there. Fixing only
      // that screen would leave the next one with the same trap. Checked beforehand:
      // no screen of the app handles ESCAPE without also handling AC_BACK, so the
      // conversion takes nothing from anyone.
      if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE)
        e.key.keysym.sym = SDLK_AC_BACK;
#endif
      // UNKNOWN KEY, ONE LINE EACH, ONLY ONCE.
      //
      // This app learned by hand which scancode is each remote key: Back
      // is 482, the colored ones are 486-489 (RED, GREEN, YELLOW, BLUE in
      // SDL_webOS.h). Finding that out required reading the SDK header, and the keys
      // the firmware ACTUALLY delivers are not yet proven on the device —
      // Back needed its own hint so as not to be swallowed by the
      // compositor and there is no equivalent hint for the colored ones.
      //
      // With this line, pressing a key and reading the log answers the question, instead
      // of requiring an instrumented build on purpose. Each scancode comes out
      // ONCE per session: a TV remote repeats the key by itself and a log
      // per event would drown out the rest.
      if (e.type == SDL_KEYDOWN) sono_tecla();   // "Still watching?" counts from here
      if (e.type == SDL_KEYDOWN) {
        static unsigned char visto[512];
        SDL_Scancode sc = e.key.keysym.scancode;
        if (sc < 512 && !visto[sc]) {
          visto[sc] = 1;
          printf("[tecla] scancode=%d sym=%d (%s)\n", (int)sc,
                 (int)e.key.keysym.sym, SDL_GetKeyName(e.key.keysym.sym));
          fflush(stdout);
        }
      }
      if (e.type == SDL_KEYDOWN && e.key.keysym.scancode == NV_SCANCODE_BACK) {
        SDL_Event back; SDL_zero(back);
        back.type = SDL_KEYDOWN;
        back.key.keysym.sym = SDLK_AC_BACK;
        app_evento(&back);
        continue;
      }
      app_evento(&e);
    }
    teclasInjetadas(app_evento);
    fEv = NV_DT(tEv);

    Uint32 agora = SDL_GetTicks();
    // dt COMES FROM THE HIGH-RESOLUTION CLOCK, not from SDL_GetTicks.
    //
    // SDL_GetTicks counts in WHOLE MILLISECONDS. On the Mac the app runs without vsync
    // at ~1300 fps, so almost every frame lasts less than 1 ms and the subtraction gave
    // ZERO — and the floor `if (dt <= 0) dt = 1/60` delivered SYNTHETIC 16.7 ms for
    // a frame of 0.8 ms of real clock. Every animation advanced ~20x faster
    // than the clock: measured, a 330 ms fade ended in 92 ms.
    //
    // On the TV vsync hid the defect (real dt, always >= 20 ms), but the practical
    // effect was worse than a Mac bug: ANY animation calibration made
    // on the preview chased a number the TV would never reproduce, and the
    // worst-frame measurement on the Mac also came out distorted.
    //
    // The clamp stays, but only as a CAP: coming back from suspend delivers a dt of
    // several seconds and an animation would jump. The floor no longer exists —
    // a short frame has to be a short dt.
    Uint64 cQuadro = SDL_GetPerformanceCounter();
    double dtms = (double)(cQuadro - ultQuadro) * 1000.0 / perFreq;
    ultQuadro = cQuadro;
    if (dtms < 0.0) dtms = 0.0;
    // THE CAP BELONGS TO THE ANIMATION, NOT TO THE MEASUREMENT, and confusing the two blinded
    // the diagnosis of issue #33. `dtms` was clamped to 100 ms BEFORE becoming
    // `pior`, so every frame of 100 ms and up became exactly
    // "pior=100.0ms". The reporter's log had that line three times and it did not
    // mean "one hundred milliseconds": it meant "one hundred or more, I do not know how
    // much". With FPS=9.6 in the same window — 104 ms on average — there were frames
    // far above that, and the number that existed to reveal it hid it.
    //
    // The cap stays where it always needed to be: coming back from suspend delivers
    // a dt of several seconds and the animation would jump.
    double dtAnim = dtms > 100.0 ? 100.0 : dtms;
    float dt = (float)(dtAnim / 1000.0);
    // A frame longer than 1 s counts as the worst EVEN within the first 20 of the window:
    // at 0.1 FPS the whole window holds 1 frame, and the worst used to come out as 0.0.
    if (quadros > 20 || dtms > 1000.0) {
      if (dtms > pior) { pior = dtms; piorTxtMs = txtMsQuadro; piorTxtN = txtNQuadro;
                         pEv=fEv; pBomb=fBomb; pUpd=fUpd; pDes=fDes; pSwap=fSwap; pAux=fAux; pClr=fClr;
                         pUplN=fUplN; pUplB=fUplB;
                         pGfxMs=fGfxMs; pTexMs=fTexMs; pNRect=fNRect; pNProg=fNProg;
                         pNBind=fNBind; pNBusca=fNBusca; pOutMs=fOutMs; pNOut=fNOut; pFill=fFill; pNCheio=fNCheio; }
      if (dtms > 33.0) janks++;
    }
    // resets the counters for the frame that starts now; what was measured above
    // belongs to the previous frame, which is the one that just cost dtms
    txtMsQuadro = txt_ms; txtNQuadro = txt_rasterizadas;
    txt_ms = 0.0; txt_rasterizadas = 0;

    // THREE per frame. The limit of 1 dated from when ALL art was decoded
    // with the single cap of 640: each glTexImage2D cost ~2 MB and two in the same
    // frame went past 20 ms, showing up as a stutter when entering a row.
    //
    // That argument fell along with the single cap: now each art is decoded
    // at the width it is drawn (tex_obter_larg), and on the TV a poster comes out
    // at ~500 KB instead of 2.4 MB. Three small uploads add up to less than the ONE
    // big upload from before, and the row entering the screen no longer shows up
    // in pieces.
    Uint64 t0 = NV_T0();
    tex_upl_n = 0; tex_upl_bytes = 0;
    tex_bombear(3);
    fBomb = NV_DT(t0);
    fUplN = tex_upl_n; fUplB = tex_upl_bytes;
    t0 = NV_T0();
    app_atualizar(dt, agora);
    // LIVE COLOR: ONCE per frame, before drawing. Consumes the request that the
    // previous frame's drawing made (corviva_definir) and advances the transition; this
    // frame's drawing only reads the result (ajustes_acento, NV_COR_FUNDO_*).
    corviva_quadro(dt, ajustes_cor_viva(), ajustes_cor_logo(),
                   ajustes_animacoes_reduzidas());
    fUpd = NV_DT(t0);

    // SCISSOR OFF BEFORE THE CLEAR. glClear respects the scissor test: if
    // any screen ends the frame with a scissor active, the next clear
    // clears ONLY that rectangle and the rest of the screen keeps the previous frame.
    // Today all callers balance recorte/sem_recorte, but that is an
    // invariant nobody checks — and the symptom would be precisely a strip
    // with stale content, hard to trace back to the cause. One call per frame.
    t0 = NV_T0();
    gfx_novo_quadro();
    tex_novo_quadro();
    gfx_sem_recorte();
    gfx_ambiente_preparar();
    glClearColor(NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    // "Immersive dynamics": the art's light UNDER every screen, right after the
    // clear — it is what the hero and detail ramps let show through when
    // they fade out in alpha (uVaza). One full-screen pass with 4 lights; in the
    // other themes the strength is 0 and this draws nothing.
    if (!protetor_cobre()) gfx_ambiente(1.0f);
    fClr = NV_DT(t0);
    t0 = NV_T0();
    txt_novo_quadro();
    ponteiro_quadro(agora);
    app_desenhar(agora);
    ponteiro_desenhar();
    // A GIF NOBODY DREW for 1.5 s is dropped from memory (profiles screen
    // closed, focus off the poster). See gif_ocioso in gif.h.
    gif_ocioso();
    fDes = NV_DT(t0);
    fGfxMs = gfx_ms_rect; fTexMs = tex_ms_busca;
    fNRect = gfx_n_rect; fNProg = gfx_n_prog; fNBind = gfx_n_bind; fNBusca = tex_n_busca;
    fOutMs = gfx_ms_outros; fNOut = gfx_n_outros;
    fFill = gfx_fill; fNCheio = gfx_n_cheio;
    t0 = NV_T0();
    videoSeSolicitado();
    capturaSeSolicitado();
    fAux = NV_DT(t0);
    t0 = NV_T0();
    SDL_GL_SwapWindow(win);
#ifdef __APPLE__
    // The local preview does not use vsync because the Mac's SDL may block when the
    // window loses focus. Without an alternative limit it runs at over 1000
    // frames/s and eats CPU without improving Lab navigation.
    SDL_Delay(16);
#endif
#ifdef __EMSCRIPTEN__
    { Uint64 c0 = SDL_GetPerformanceCounter();
      double c = (double)(c0 - fimCeder) * 1000.0 / perFreq, fora;
      if (c > cMaxMs) cMaxMs = c;
      nv_ceder_quadro();
      fimCeder = SDL_GetPerformanceCounter();
      fora = (double)(fimCeder - c0) * 1000.0 / perFreq;
      if (fora > foraMaxMs) foraMaxMs = fora; }
    // Gives IDBFS the chance to flush. Almost every frame this is
    // reading two flags and a return: whether and when to flush is decided by
    // the policy in dados.c, because flushing on every write was what
    // produced the 100 ms spikes.
    dados_sincronizar();
#endif
    fSwap = NV_DT(t0);
    // FIRST PIXEL. It is the number that answers "how long until the TV shows
    // something", which no frame metric provided.
    //
    // Its OWN flag and not `if (!quadros)`: `quadros` resets at every 3 s
    // report, so that would stamp "first frame" three times a minute.
    { static int jaCarimbou;
      if (!jaCarimbou) { jaCarimbou = 1; marco("primeiro quadro na tela");
#ifdef __EMSCRIPTEN__
        // Arrived: resets the failed-startup counter (tizen-shell.html).
        EM_ASM({ try { localStorage.setItem('nv-boot-falhas', '0'); } catch (e) {} });
#endif
      } }
    quadros++;

    if (agora - ultRelato >= 3000) {
      int itens, pend, quentes; long bytes, bytesQ;
      NvCacheArteStats cacheArteStats;
      tex_estatisticas(&itens, &pend, &bytes, &quentes, &bytesQ);
      memset(&cacheArteStats, 0, sizeof cacheArteStats);
      cachearte_estatisticas_pedir();
      cachearte_estatisticas(&cacheArteStats);
      // `idbfs=N/X.Xms` is the flush to IndexedDB: how many, and the SYNCHRONOUS cost
      // of the worst. Without these two numbers there is no way to tell "the spike is gone" from
      // "the spike changed phase" — that flush is what produced the 100 ms.
      //
      // `tela=Q/XMB` is the HOT set of the texture cache — what was
      // drawn in the last two frames — and `tex-despejos=N(q=M)` is how many
      // textures the cache threw out, and how many of those were on screen. Both
      // numbers were missing: `despejos=` was always the TEXT cache, and the
      // LG log from 16/09 showed the texture cache pinned at 95.9 of 96 MB without
      // saying whether it was churning. If `tela` exceeds the budget, no queue
      // tuning fixes it — it is the cap.
      printf("FPS=%.1f pior=%.1fms janks=%d | pior-quadro: texto %.1fms em %d linhas"
             " | gpu-cache=%d %.1fMB tela=%d/%.1fMB fila-tex=%d tex-despejos=%d(q=%d)"
             " | despejos=%d | cache-arte=%ld/%ldB hit=%ld miss=%ld grav=%ld err=%ld essenciais=%ld/%ld"
             " | fs-backend=%s idbfs=%s sync=%s ok=%d err=%d pend=%d custo=%d/%.1fms recovery=%d"
             " | cache-disco=%.1fMB | rss=%.0fMB livre=%.0fMB%s\n",
             quadros * 1000.0 / (double)(agora - ultRelato), pior, janks,
             piorTxtMs, piorTxtN, itens, bytes / 1048576.0,
             quentes, bytesQ / 1048576.0, pend, tex_despejos, tex_despejos_quentes,
             txt_despejos,
             cacheArteStats.itens, cacheArteStats.bytes,
             cacheArteStats.hits, cacheArteStats.misses, cacheArteStats.gravacoes, cacheArteStats.falhas,
             cacheArteStats.essenciais, cacheArteStats.essenciais_esperados,
             dados_persistente() ? "on" : "off",
#ifdef __EMSCRIPTEN__
             dados_persistente() ? "mounted" : "unmounted",
#else
             "native",
#endif
             dados_sync_pendente() ? "pending" : (dados_sync_em_recuo() ? "retry" : "idle"),
             dados_sync_sucessos, dados_sync_falhas, dados_sync_pendente(),
             dados_desc_n, dados_desc_ms, dados_modo_recuperacao(),
             tex_cache_disco_bytes() / 1048576.0,
             rssMB(), livreMB(),
             dados_persistente() ? "" : "  <<< SEM PERSISTENCIA");
      avisos_sinal(NULL, (float)rssMB());   // beat: at most 1 every 60 s
      corviva_gravar_se_preciso(0);          // corviva.txt: at most 1 every 20 s
      dados_sync_sucessos = 0;
      dados_sync_falhas = 0;
#ifdef __EMSCRIPTEN__
      // Linear heap, not the process's total RAM: GPU and JS memory are left out.
      // uordblks includes pthread stacks and data allocated by malloc.
      { struct mallinfo mi = mallinfo();
        printf("[mem] WASM=%.1f MiB malloc=%.1f MiB livre-no-heap=%.1f MiB\n",
               emscripten_get_heap_size() / 1048576.0,
               mi.uordblks / 1048576.0, mi.fordblks / 1048576.0); }
      // THE BROWSER, seen from outside the WASM (20/09/2026, #72, records 10 and
      // 11): a `swap` of 3-11 s with pend=0 and `[hero] app parado` for 27 s
      // say the main thread was outside our code — but not whether
      // the TV's runtime stopped or whether it is something we still do. This
      // separates that: JS heap (performance.memory), the biggest gap between two rAF
      // measured by our own JS loop (tizen-shell.html), how many went
      // past 500 ms, and whether the page was hidden.
      { int jsMB = 0, jsLimMB = 0, rafMax = 0, rafLentos = 0, escondida = 0;
        jsMB = EM_ASM_INT({ try { return (performance.memory.usedJSHeapSize / 1048576) | 0; } catch (e) { return -1; } });
        jsLimMB = EM_ASM_INT({ try { return (performance.memory.jsHeapSizeLimit / 1048576) | 0; } catch (e) { return -1; } });
        rafMax = EM_ASM_INT({ var r = window.__nvRaf; if (!r) return -1; var m = r.max | 0; r.max = 0; return m; });
        rafLentos = EM_ASM_INT({ var r = window.__nvRaf; if (!r) return -1; var n = r.lentos | 0; r.lentos = 0; return n; });
        escondida = EM_ASM_INT({ return document.hidden ? 1 : 0; });
        { static char quem[64];
          int longMax, longN, longSoma;
          longMax  = EM_ASM_INT({ var L = window.__nvLong; return L ? (L.max | 0) : -1; });
          longN    = EM_ASM_INT({ var L = window.__nvLong; return L ? (L.n | 0) : -1; });
          longSoma = EM_ASM_INT({ var L = window.__nvLong; return L ? (L.soma | 0) : -1; });
          EM_ASM({ var L = window.__nvLong; if (!L) return;
                   var q = L.quem || "-"; var i = 0;
                   for (; i < q.length && i < 62; i++) HEAPU8[$0 + i] = q.charCodeAt(i) & 127;
                   HEAPU8[$0 + i] = 0;
                   L.max = 0; L.n = 0; L.soma = 0; L.quem = ""; }, quem);
          printf("[navegador] js=%d/%d MiB raf-max=%d ms raf-lentos=%d escondida=%d"
                 " longtask-max=%d ms n=%d soma=%d ms quem=%s c-max=%d ms fora-max=%d ms\n",
                 jsMB, jsLimMB, rafMax, rafLentos, escondida, longMax, longN, longSoma, quem,
                 (int)cMaxMs, (int)foraMaxMs);
          cMaxMs = 0; foraMaxMs = 0; } }
#endif
      // THE WORST FRAME'S BREAKDOWN, ON SCREEN AND NOT JUST IN THE FILE.
      //
      // It already existed, but only in /tmp/nuvio-fps.txt — and whoever reports performance
      // on the Samsung sees the app's own log panel, never that file. The
      // result was #33: three lines of "pior=100.0ms" with NOTHING
      // saying which phase the time was spent in, and two candidate causes with
      // different fixes. It only prints when the frame went past jank, so as not to
      // double the log in normal use.
      //
      // `bomb` is the texture upload to the GPU; `upl` says whether it was ONE
      // big art or many small ones, which is the difference between splitting the upload and
      // reducing the budget.
      if (pior > 33.0) {
        printf("[quadro] pior=%.1fms | ev=%.1f bomb=%.1f(%d tex, %.1fMB)"
               " upd=%.1f clr=%.1f des=%.1f aux=%.1f swap=%.1f\n",
               pior, pEv, pBomb, pUplN, pUplB / 1048576.0,
               pUpd, pClr, pDes, pAux, pSwap);
      }
      fflush(stdout);
      // The SAME line goes to a file. On the device the standard output of the app
      // launched by applicationManager goes nowhere that can be
      // read, and running the binary by hand does not work (without the app's identity the
      // compositor refuses the surface and it dies silently). Without this there is
      // no way to MEASURE frames on the device — only to look and guess.
      { FILE *fp = fopen("/tmp/nuvio-fps.txt", "w");
        if (fp) {
          fprintf(fp, "drawable=%dx%d FPS=%.1f pior=%.1fms janks=%d"
                  " texto=%.1fms/%d texturas=%d %.1fMB"
                  " | pior: ev=%.1f bomb=%.1f upd=%.1f clr=%.1f des=%.1f aux=%.1f swap=%.1f"
                  " | des: gfx=%.1f/%d(p%d,b%d) tex=%.2f/%d out=%.1f/%d fill=%.2fx(cheias=%d)"
                  " | despejos=%d\n",
                  dw, dh,
                  quadros * 1000.0 / (double)(agora - ultRelato), pior, janks,
                  piorTxtMs, piorTxtN, itens, bytes / 1048576.0,
                  pEv, pBomb, pUpd, pClr, pDes, pAux, pSwap,
                  pGfxMs, pNRect, pNProg, pNBind, pTexMs, pNBusca, pOutMs, pNOut, pFill, pNCheio,
                  txt_despejos);
          fclose(fp);
        } }
      quadros = 0; ultRelato = agora; pior = 0; janks = 0; piorTxtMs = 0; piorTxtN = 0;
      txt_despejos = 0;
      tex_despejos = 0; tex_despejos_quentes = 0;
      dados_desc_zerar();
      pEv=pBomb=pUpd=pDes=pSwap=pAux=pClr=0;
      pUplN=0; pUplB=0;
      pGfxMs=pTexMs=pOutMs=0; pNRect=pNProg=pNBind=pNBusca=pNOut=0; pFill=0; pNCheio=0;
    }
  }

  gfx_borrao_encerrar();
  gfx_snap_encerrar();
  app_encerrar();
  corviva_gravar_se_preciso(1);
  tex_encerrar();
  txt_encerrar();
  gfx_encerrar();
  SDL_GL_DeleteContext(ctx);
  SDL_DestroyWindow(win);
  IMG_Quit();
  SDL_Quit();
  printf("fim\n");
#ifdef __EMSCRIPTEN__
  // ACTUALLY EXIT ON TIZEN. Here the frame loop has ended and main returns,
  // but with EXIT_RUNTIME=0 the page STAYS up — with the canvas frozen on the
  // last frame and nothing responding. From the couch this is indistinguishable from
  // a hang, and it was literally the report: "on Tizen, Back on the home hangs;
  // on LG it closes the app".
  //
  // The .wgt closes through Tizen's own API. Outside it (bench Chrome) the
  // object does not exist, and the catch leaves the page as it was — which there is the
  // useful behavior.
  //
  // AND NOT RIGHT AWAY (issue #120): what app_encerrar wrote or erased (the live
  // session marker, the seen notices) is still only in MEMFS. dados.c flushes
  // to IndexedDB and closes in the callback.
  dados_descarregar_e_sair();
#endif
  return 0;
}
