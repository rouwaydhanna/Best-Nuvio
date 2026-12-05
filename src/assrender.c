#include "assrender.h"

#include <pthread.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#include <time.h>
#include <unistd.h>

#include <dirent.h>
#include <sys/stat.h>

/* THE SYSTEM FONTS FOLDER IS NOT JUST FONTS. On C9, /usr/share/fonts
 * contains firmware tables (arib_mrg_v5-10.bin and similar) next to the .ttf
 * files. ass_set_fonts_dir handed EVERYTHING to libass as an in-memory font,
 * and each file that is not a font became "[libass] Error opening memory font"
 * in the log — besides being read whole into memory for nothing. Here the
 * folder is read by the app, with the same criterion as libass (regular file,
 * no leading dot, not descending into subfolders), but only passes what has a
 * TrueType/OpenType signature: 00 01 00 00, "OTTO", "true", "typ1" or the
 * "ttcf" collection. */
int assrender_bytes_sao_fonte(const void *dados, size_t n) {
  const unsigned char *p = (const unsigned char *)dados;
  if (!p || n < 4) return 0;
  return (p[0] == 0 && p[1] == 1 && p[2] == 0 && p[3] == 0) ||
         !memcmp(p, "OTTO", 4) || !memcmp(p, "true", 4) ||
         !memcmp(p, "typ1", 4) || !memcmp(p, "ttcf", 4);
}

int assrender_ler_pasta_fontes(const char *dir,
                               void (*cb)(const char *nome, const void *dados,
                                          size_t tam, void *u),
                               void *u, int *ignorados) {
  DIR *d;
  struct dirent *e;
  int lidas = 0, fora = 0;
  if (ignorados) *ignorados = 0;
  if (!dir || !*dir || !(d = opendir(dir))) return 0;
  while ((e = readdir(d)) != NULL) {
    char caminho[1024];
    struct stat st;
    unsigned char cab[4];
    FILE *f;
    char *buf;
    if (e->d_name[0] == '.') continue;
    snprintf(caminho, sizeof caminho, "%s/%s", dir, e->d_name);
    if (stat(caminho, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 4 ||
        (unsigned long long)st.st_size > (unsigned long long)INT_MAX) continue;
    f = fopen(caminho, "rb");
    if (!f) continue;
    if (fread(cab, 1, 4, f) != 4 || !assrender_bytes_sao_fonte(cab, 4)) {
      fclose(f); fora++; continue;
    }
    buf = malloc((size_t)st.st_size);
    if (buf && fseek(f, 0, SEEK_SET) == 0 &&
        fread(buf, 1, (size_t)st.st_size, f) == (size_t)st.st_size) {
      if (cb) cb(e->d_name, buf, (size_t)st.st_size, u);
      lidas++;
    }
    free(buf);
    fclose(f);
  }
  closedir(d);
  if (ignorados) *ignorados = fora;
  return lidas;
}

#ifdef NV_ASS_LIBASS
#include <SDL2/SDL.h>
#include <ass/ass.h>
#include "gfx.h"

#define ASS_TEX_INICIAL 64

typedef struct {
  GLuint tex;
  int w, h;
} AssTex;

typedef struct {
  int x, y, w, h, stride, type;
  unsigned color;
  unsigned char *bitmap;
} AssCpuImage;

typedef struct {
  AssCpuImage *images;
  int count;
  unsigned generation, serial;
  size_t bytes;
  long long ms;          // instant (video clock) that this frame shows
  long long inicioMax;   // largest Start of the live events in ms; -1 no event
  float ox, oy;          // corner of the video area on screen when it was rendered
} AssCpuFrame;

static pthread_mutex_t assTrava = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t assFilaTrava = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t assFilaCond = PTHREAD_COND_INITIALIZER;
static pthread_t assWorker;
static int assWorkerCriado, assTrackAtivo, assWorkerParar, assPedidoPendente;
static int assProntoValido, assAtualValido;
static double assPedidoMs;
static unsigned assPedidoGeracao, assPedidoSerial, assSerial;
static unsigned assEpoch;
static AssCpuFrame assPronto, assAtual;
static double assUltimoPedidoMs;
static unsigned assUltimoPedidoGeracao;
static int assTemUltimoPedido;
static int assEventos, assFontes, assResolucaoFonte;
static long long assCoberturaIni, assCoberturaFim;
static ASS_Library *assLib;
static ASS_Renderer *assRenderer;
static ASS_Track *assTrack;
static unsigned assTrackGeracao;
static AssTex *assTex;
static int assTexCap;
static int assTexResetar;
static int assFrameW, assFrameH;
/* VIDEO AREA. libass drew on a fixed 1920x1080 frame, as if the video took up
 * the whole screen: on a 4:3 a sign at \pos(64,48) landed at x=195, INSIDE the
 * black bar (the video starts at x=240); on a 2.39:1 it landed on the top bar
 * and 33 % larger. libass's frame is now the rectangle in which the video
 * appears, and the storage is the size of the decoded frame — what mpv does and
 * what the web app's ass.js does with "video_height" resampling.
 * The graphics thread REQUESTS (layPed*, under assFilaTrava) and the worker
 * APPLIES before the next render (layApl*, under assTrava): the graphics thread
 * never waits for an ass_render_frame to change the layout. */
static float layPedX, layPedY;
static int layPedW = 1920, layPedH = 1080, layPedVW = 1920, layPedVH = 1080;
static double layPedEscala = 1.0;
static int layAplW, layAplH, layAplVW, layAplVH;
static double layAplEscala;
static unsigned assGeracao;
static int assCorAtiva, assCorR, assCorG, assCorB;
static int assNegrito, assSombra = 1;
static int assCorDialogo = 0xffffff, assFundoDialogo, assPosDialogo = 5;
static unsigned long long assUltimoRenderUs;
static size_t assBytesQuadro;
/* Frame PUBLISHED last (epoch + generation): with libass's `changed` at zero,
 * the new frame is identical to it and does not need to be copied, published
 * or resent to the GPU. */
static unsigned assProduzidoEpoch, assProduzidoGeracao;
static int assProduziu;
/* Texture: serial of the frame whose images are in the textures and the color
 * used. Resending everything every frame (what used to be done) costs the RGBA
 * conversion of all glyphs 60 times per second. */
static unsigned assTexSerial;
static int assTexCorChave = -1;
/* Measurements (#92): the owner sees "late and flickering"; the log needs to
 * say by how much. */
static struct {
  long quadros, trocas, renders, iguais, piscas, vaziosPisca, falas;
  unsigned long long renderSomaUs, renderMaxUs;
  long long atrasoSoma, atrasoMax;
  int textoAnterior, vazios;
  long long ultimoTextoMs, ultimoInicioLogado;
  double ultimoRelatorio;
} assMed;
static pthread_mutex_t assDiagTrava = PTHREAD_MUTEX_INITIALIZER;
static char assDiag[160] = "libass pronto";

static void ass_diag(const char *s) {
  pthread_mutex_lock(&assDiagTrava);
  snprintf(assDiag, sizeof assDiag, "%s", s ? s : "");
  pthread_mutex_unlock(&assDiagTrava);
}

static void ass_mensagem(int nivel, const char *fmt, va_list args, void *dados) {
  char linha[768];
  (void)dados;
  vsnprintf(linha, sizeof linha, fmt, args);
  if (strstr(linha, "fontselect:")) assResolucaoFonte++;
  /* Only up to MSGL_INFO (4), the same cut as libass's default callback (which
   * stops at 5). Levels 6-7 are per-frame and per-glyph debugging. */
  if (nivel > 4) return;
  fprintf(stderr, "[libass] %s\n", linha);
}

/* ATTACHED FONTS ALREADY DELIVERED TO libass (#92, crash on C9 on 22/09/2026).
 *
 * libass does NOT accept emptying the font list and going on rendering.
 * ass_start_frame stores how many fonts it has already passed to the fontselect
 * (num_emfonts) and, when the library changes size, asserts that it only GREW:
 *   assert(library->num_fontdata > num_emfonts)
 * ass_clear_fonts zeroes num_fontdata and leaves num_emfonts as it was; the next
 * attached font (or none) leaves the count smaller, and the following frame
 * ABORTS the app. MEASURED: tests/ass_fontes.sh reproduces it with Homebrew's
 * libass 0.17.5, and C9's log dies at "ass_render.c:3069: ass_start_frame:
 * Assertion" right after the SECOND delivery from mkvass — which is what called
 * assrender_limpar_fontes on every batch.
 *
 * The remedy "clear and call ass_set_fonts again" zeroes the count, but the new
 * fontselect rereads the fonts folder: on C9 that is /usr/share/fonts, 106 MB
 * and 29 files loaded into memory — on every mkvass batch and every track
 * switch. So the list ONLY GROWS: each font enters once (name + size + content
 * sample) and stays for the next tracks. Only when the accumulated total passes
 * the ceiling is the library restarted entirely, with ass_set_fonts right after
 * ass_clear_fonts — the expensive part stays in the rare case. */
typedef struct { char nome[96]; size_t tam; unsigned long long amostra; } AssFonteVista;
#define ASS_FONTES_MAX 192
#define ASS_FONTES_TETO_BYTES (96u * 1024u * 1024u)
static AssFonteVista assFontesVistas[ASS_FONTES_MAX];
static int assNFontesVistas;
static size_t assBytesFontesVistas;
static char assFallbackFont[768];

static unsigned long long ass_amostra_fonte(const unsigned char *p, size_t n) {
  unsigned long long h = 1469598103934665603ULL;
  size_t i, pedaco = n < 65536u ? n : 65536u;
  for (i = 0; i < pedaco; i++) { h ^= p[i]; h *= 1099511628211ULL; }
  for (i = n - pedaco; i < n; i++) { h ^= p[i]; h *= 1099511628211ULL; }
  return h;
}

/* System fonts folder, read by assrender_ler_pasta_fontes instead of
 * ass_set_fonts_dir. Kept because ass_clear_fonts (attached-fonts ceiling)
 * removes these together, and they need to come back before the next
 * ass_set_fonts. */
static char assPastaFontes[640];
static char assPastaFontesApp[640];
static void ass_fonte_da_pasta(const char *nome, const void *dados, size_t tam, void *u) {
  (void)u;
  ass_add_font(assLib, nome, (const char *)dados, (int)tam);
}
static void ass_carregar_pasta_locked(void) {
  int ignorados = 0, lidas;
  if (!assLib) return;
  if (assPastaFontesApp[0])
    assrender_ler_pasta_fontes(assPastaFontesApp, ass_fonte_da_pasta, NULL, NULL);
  if (!assPastaFontes[0] || !strcmp(assPastaFontesApp, assPastaFontes)) return;
  lidas = assrender_ler_pasta_fontes(assPastaFontes, ass_fonte_da_pasta, NULL, &ignorados);
  fprintf(stderr, "[libass] pasta %s: %d fonte(s); %d arquivo(s) que nao sao fonte ignorado(s)\n",
          assPastaFontes, lidas, ignorados);
}

static void ass_aplicar_fontes_locked(void) {
  if (!assRenderer) return;
  ass_set_fonts(assRenderer, assFallbackFont[0] ? assFallbackFont : NULL, "Netflix Sans",
                ASS_FONTPROVIDER_AUTODETECT, NULL, 1);
}

static void ass_aplicar_estilo_locked(void) {
  ASS_Style estilo = {0};
  int resX = assTrack && assTrack->PlayResX > 0 ? assTrack->PlayResX : 1920;
  int resY = assTrack && assTrack->PlayResY > 0 ? assTrack->PlayResY : 1080;
  int r = (assCorDialogo >> 16) & 255;
  int g = (assCorDialogo >> 8) & 255;
  int b = assCorDialogo & 255;
  int fundoAlpha = assFundoDialogo == 4 ? 0 : 255 - assFundoDialogo * 64;
  if (!assRenderer) return;
  // libass applies these fields only to events that look like dialogue. The
  // base of 48 px at 1080p is the same as the SRT overlay; the ASS units follow
  // the file's PlayRes. Positioned signs and drawings keep their events.
  estilo.FontName = assNegrito ? "Netflix Sans Med" : "Netflix Sans";
  estilo.FontSize = 48.0 * resY / 1080.0;
  estilo.ScaleX = estilo.ScaleY = 1.0;
  estilo.Spacing = 0.0;
  estilo.PrimaryColour = estilo.SecondaryColour =
      ((unsigned)r << 24) | ((unsigned)g << 16) | ((unsigned)b << 8);
  estilo.OutlineColour = 0x00000000u;
  estilo.BackColour = (unsigned)fundoAlpha;
  // Do not zero Italic/Underline/StrikeOut: that erased the file's emphasis.
  estilo.BorderStyle = assFundoDialogo ? 3 : 1;
  estilo.Outline = 0.0;
  estilo.Shadow = assSombra ? 2.0 : 0.0;
  estilo.Alignment = 2;
  estilo.MarginL = estilo.MarginR = (int)lround(60.0 * resX / 1920.0);
  estilo.MarginV = (int)lround((0.08 + (assPosDialogo - 5) * 0.004) * resY);
  ass_set_selective_style_override(assRenderer, &estilo);
  ass_set_selective_style_override_enabled(assRenderer,
      ASS_OVERRIDE_BIT_FONT_NAME | ASS_OVERRIDE_BIT_FONT_SIZE_FIELDS |
      ASS_OVERRIDE_BIT_COLORS | ASS_OVERRIDE_BIT_BORDER | ASS_OVERRIDE_BIT_ALIGNMENT |
      ASS_OVERRIDE_BIT_MARGINS);
}

static void ass_iniciar_locked(void) {
  char fontDir[640] = "";
  char fallbackFont[768] = "";
  struct timespec t0, t1;
  if (assLib) return;
  clock_gettime(CLOCK_MONOTONIC, &t0);
  assLib = ass_library_init();
  if (!assLib) { ass_diag("libass: falha ao iniciar biblioteca"); return; }
  ass_set_message_cb(assLib, ass_mensagem, NULL);
  ass_set_extract_fonts(assLib, 1);
  assRenderer = ass_renderer_init(assLib);
  if (!assRenderer) {
    ass_library_done(assLib); assLib = NULL;
    ass_diag("libass: falha ao iniciar renderer"); return;
  }
  ass_set_shaper(assRenderer, ASS_SHAPING_COMPLEX);
  /* Attached fonts still have priority. The platform folder helps libass resolve
   * installed families; Netflix Sans stays in the package. */
#ifdef __EMSCRIPTEN__
  snprintf(fontDir, sizeof fontDir, "%s", "/usr/share/fonts");
  snprintf(assPastaFontesApp, sizeof assPastaFontesApp, "%s", "/app/fonts");
  snprintf(fallbackFont, sizeof fallbackFont, "%s", "/app/fonts/NetflixSans-Regular.otf");
  if (access(fontDir, R_OK) != 0) snprintf(fontDir, sizeof fontDir, "%s", "/app/fonts");
#else
  {
    char *base = SDL_GetBasePath();
    if (base) {
      snprintf(fontDir, sizeof fontDir, "%sfonts", base);
      snprintf(fallbackFont, sizeof fallbackFont, "%sfonts/NetflixSans-Regular.otf", base);
      SDL_free(base);
    }
    if (access(fontDir, R_OK) != 0)
      snprintf(fontDir, sizeof fontDir, "%s", "deploy/app/fonts");
    snprintf(assPastaFontesApp, sizeof assPastaFontesApp, "%s", fontDir);
    if (access(fallbackFont, R_OK) != 0)
      snprintf(fallbackFont, sizeof fallbackFont, "%s", "deploy/app/fonts/NetflixSans-Regular.otf");
    if (access("/usr/share/fonts", R_OK) == 0)
      snprintf(fontDir, sizeof fontDir, "%s", "/usr/share/fonts");
    if (access(fallbackFont, R_OK) != 0 && access("/usr/share/fonts/LG_Display-Regular.ttf", R_OK) == 0)
      snprintf(fallbackFont, sizeof fallbackFont, "%s", "/usr/share/fonts/LG_Display-Regular.ttf");
    if (access(fallbackFont, R_OK) != 0 && access("/usr/share/fonts/DroidSans.ttf", R_OK) == 0)
      snprintf(fallbackFont, sizeof fallbackFont, "%s", "/usr/share/fonts/DroidSans.ttf");
  }
#endif
  snprintf(assPastaFontes, sizeof assPastaFontes, "%s", fontDir);
  ass_carregar_pasta_locked();
  snprintf(assFallbackFont, sizeof assFallbackFont, "%s", fallbackFont);
  ass_aplicar_fontes_locked();
  ass_aplicar_estilo_locked();
  assNFontesVistas = 0; assBytesFontesVistas = 0;
  ass_set_cache_limits(assRenderer, 0, 32);
  assFrameW = 1920; assFrameH = 1080;
  ass_set_frame_size(assRenderer, assFrameW, assFrameH);
  ass_set_storage_size(assRenderer, assFrameW, assFrameH);
  ass_set_font_scale(assRenderer, 1.0);
  layAplW = layAplVW = assFrameW; layAplH = layAplVH = assFrameH; layAplEscala = 1.0;
  clock_gettime(CLOCK_MONOTONIC, &t1);
  /* Once per session; on C9 the folder has 106 MB of fonts. */
  printf("[ass] libass iniciado em %ld ms (fontes de %s)\n",
         (long)((t1.tv_sec - t0.tv_sec) * 1000L + (t1.tv_nsec - t0.tv_nsec) / 1000000L),
         fontDir[0] ? fontDir : "-");
  fflush(stdout);
}

static void ass_frame_liberar(AssCpuFrame *frame) {
  int i;
  for (i = 0; i < frame->count; i++) free(frame->images[i].bitmap);
  free(frame->images);
  memset(frame, 0, sizeof *frame);
}

static int ass_frame_copiar(ASS_Image *im, AssCpuFrame *out) {
  ASS_Image *p;
  int n = 0, i = 0;
  size_t total = 0;
  memset(out, 0, sizeof *out);
  for (p = im; p; p = p->next) {
    if (p->bitmap && p->w > 0 && p->h > 0 && p->stride >= p->w) n++;
    if (n > 4096) return 0;
  }
  if (n) {
    out->images = calloc((size_t)n, sizeof *out->images);
    if (!out->images) return 0;
    out->count = n;
  }
  for (p = im; p; p = p->next) {
    AssCpuImage *dst;
    size_t bytes;
    int y;
    if (!p->bitmap || p->w <= 0 || p->h <= 0 || p->stride < p->w) continue;
    bytes = (size_t)p->w * (size_t)p->h;
    /* Keeps each frame's CPU snapshot under 16 MiB. The current frame and the
     * ready one may coexist for a moment, so the total ceiling is 32 MiB. */
    if (bytes > 16u * 1024u * 1024u - total) {
      ass_frame_liberar(out); return 0;
    }
    dst = &out->images[i];
    dst->bitmap = malloc(bytes);
    if (!dst->bitmap) { ass_frame_liberar(out); return 0; }
    dst->x = p->dst_x; dst->y = p->dst_y;
    dst->w = p->w; dst->h = p->h; dst->stride = p->w;
    dst->type = p->type; dst->color = p->color;
    for (y = 0; y < p->h; y++)
      memcpy(dst->bitmap + (size_t)y * (size_t)p->w,
             p->bitmap + (size_t)y * (size_t)p->stride, (size_t)p->w);
    total += bytes; i++;
  }
  out->count = i; out->bytes = total;
  return 1;
}

static void *ass_worker_loop(void *unused) {
  (void)unused;
  for (;;) {
    AssCpuFrame frame;
    unsigned generation, serial, epoch;
    double ms, esc;
    float ox, oy;
    int lw, lh, vw, vh;
    struct timespec a, b;
    ASS_Image *images = NULL;
    int changed = 0, pronto = 0, igual = 0;
    memset(&frame, 0, sizeof frame);
    pthread_mutex_lock(&assFilaTrava);
    while (!assWorkerParar && !assPedidoPendente)
      pthread_cond_wait(&assFilaCond, &assFilaTrava);
    if (assWorkerParar) { pthread_mutex_unlock(&assFilaTrava); break; }
    generation = assPedidoGeracao; serial = assPedidoSerial; epoch = assEpoch; ms = assPedidoMs;
    ox = layPedX; oy = layPedY; lw = layPedW; lh = layPedH;
    vw = layPedVW; vh = layPedVH; esc = layPedEscala;
    assPedidoPendente = 0;
    pthread_mutex_unlock(&assFilaTrava);

    clock_gettime(CLOCK_MONOTONIC, &a);
    pthread_mutex_lock(&assTrava);
    if (generation == __atomic_load_n(&assGeracao, __ATOMIC_ACQUIRE) &&
        generation == assTrackGeracao &&
        assTrack && assRenderer) {
      long long t = (long long)llround(ms);
      if (lw != layAplW || lh != layAplH) {
        ass_set_frame_size(assRenderer, lw, lh);
        assFrameW = layAplW = lw; assFrameH = layAplH = lh;
      }
      if (vw != layAplVW || vh != layAplVH) {
        ass_set_storage_size(assRenderer, vw, vh);
        layAplVW = vw; layAplVH = vh;
      }
      if (esc != layAplEscala) {
        ass_set_font_scale(assRenderer, esc);
        layAplEscala = esc;
      }
      images = ass_render_frame(assRenderer, assTrack, t, &changed);
      /* Same as the published one: nothing to do, the frame on screen is still right. */
      pthread_mutex_lock(&assFilaTrava);
      igual = !changed && assProduziu && assProduzidoEpoch == epoch &&
              assProduzidoGeracao == generation && epoch == assEpoch;
      pthread_mutex_unlock(&assFilaTrava);
      if (!igual) {
        pronto = ass_frame_copiar(images, &frame);
        frame.ms = t; frame.inicioMax = -1;
        frame.ox = ox; frame.oy = oy;
        { int i;
          for (i = 0; i < assTrack->n_events; i++) {
            long long ini = assTrack->events[i].Start;
            if (ini <= t && ini + assTrack->events[i].Duration > t && ini > frame.inicioMax)
              frame.inicioMax = ini;
          } }
      }
    }
    pthread_mutex_unlock(&assTrava);
    clock_gettime(CLOCK_MONOTONIC, &b);

    pthread_mutex_lock(&assFilaTrava);
    { unsigned long long us = (unsigned long long)((b.tv_sec - a.tv_sec) * 1000000ll +
                              (b.tv_nsec - a.tv_nsec) / 1000ll);
      assMed.renders++; assMed.renderSomaUs += us;
      if (us > assMed.renderMaxUs) assMed.renderMaxUs = us;
      if (igual) assMed.iguais++;
      assUltimoRenderUs = us; }
    /* WITHOUT the old "fabs(assPedidoMs - ms) <= 50": with the interpolated clock
     * the request moves 16 ms per frame, and a render of over 50 ms on C9 threw
     * away EVERY frame — the subtitle never appeared. A frame 30 ms behind is
     * better than none; the next request is already queued. */
    if (pronto && !assWorkerParar && epoch == assEpoch &&
        generation == __atomic_load_n(&assGeracao, __ATOMIC_ACQUIRE) &&
        generation == assPedidoGeracao) {
      ass_frame_liberar(&assPronto);
      frame.generation = generation; frame.serial = serial;
      assPronto = frame; memset(&frame, 0, sizeof frame);
      assProntoValido = 1;
      assProduziu = 1; assProduzidoEpoch = epoch; assProduzidoGeracao = generation;
      assBytesQuadro = assPronto.bytes;
    }
    ass_frame_liberar(&frame);
    pthread_mutex_unlock(&assFilaTrava);
  }
  return NULL;
}

static int ass_worker_iniciar(void) {
  int ok = 1;
  pthread_mutex_lock(&assFilaTrava);
  if (!assWorkerCriado) {
    assWorkerParar = 0;
    if (pthread_create(&assWorker, NULL, ass_worker_loop, NULL) == 0) {
      pthread_detach(assWorker);
      __atomic_store_n(&assWorkerCriado, 1, __ATOMIC_RELEASE);
    } else ok = 0;
  }
  pthread_mutex_unlock(&assFilaTrava);
  return ok;
}

static void ass_apagar_texturas_locked(void) {
  int i;
  for (i = 0; i < assTexCap; i++) {
    if (assTex[i].tex) {
      gfx_tex_esquecer(assTex[i].tex);
      glDeleteTextures(1, &assTex[i].tex);
      assTex[i].tex = 0;
    }
    assTex[i].w = assTex[i].h = 0;
  }
  free(assTex); assTex = NULL; assTexCap = 0;
  assTexSerial = 0;
}

static int ass_reservar_texturas_locked(int slot) {
  int nc, i;
  AssTex *nv;
  if (slot < assTexCap) return 1;
  nc = assTexCap ? assTexCap : ASS_TEX_INICIAL;
  while (nc <= slot) {
    if (nc > 4096) { nc = slot + 1; break; }
    nc *= 2;
  }
  nv = realloc(assTex, (size_t)nc * sizeof *nv);
  if (!nv) return 0;
  for (i = assTexCap; i < nc; i++) { nv[i].tex = 0; nv[i].w = nv[i].h = 0; }
  assTex = nv; assTexCap = nc;
  return 1;
}

static GLuint ass_textura_locked(int slot, const AssCpuImage *im) {
  int x, y;
  unsigned char *rgba;
  unsigned color = im->color;
  unsigned r = (color >> 24) & 255u;
  unsigned g = (color >> 16) & 255u;
  unsigned b = (color >> 8) & 255u;
  unsigned opacidade = 255u - (color & 255u);
  size_t bytes = (size_t)im->w * (size_t)im->h * 4u;

  if (assCorAtiva && im->type == IMAGE_TYPE_CHARACTER) {
    r = (unsigned)assCorR; g = (unsigned)assCorG; b = (unsigned)assCorB;
  }

  if (slot < 0 || !im->bitmap || !im->w || !im->h ||
      !ass_reservar_texturas_locked(slot)) return 0;
  if (!assTex[slot].tex) glGenTextures(1, &assTex[slot].tex);
  rgba = (unsigned char *)malloc(bytes);
  if (!rgba) return 0;
  for (y = 0; y < im->h; y++) {
    const unsigned char *src = im->bitmap + (size_t)y * (size_t)im->stride;
    for (x = 0; x < im->w; x++) {
      unsigned a = ((unsigned)src[x] * opacidade + 127u) / 255u;
      unsigned char *dst = rgba + ((size_t)y * (size_t)im->w + (size_t)x) * 4u;
      dst[0] = (unsigned char)r;
      dst[1] = (unsigned char)g;
      dst[2] = (unsigned char)b;
      dst[3] = (unsigned char)a;
    }
  }
  glBindTexture(GL_TEXTURE_2D, assTex[slot].tex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, im->w, im->h, 0,
               GL_RGBA, GL_UNSIGNED_BYTE, rgba);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gfx_tex_esquecer(0);
  free(rgba);
  assTex[slot].w = im->w; assTex[slot].h = im->h;
  return assTex[slot].tex;
}

static int ass_carregar(const char *corpo, size_t tamanho, unsigned geracao, int manter) {
  ASS_Track *track;
  char *copia;
  if (!corpo || !tamanho) return 0;
  pthread_mutex_lock(&assTrava);
  if (geracao != __atomic_load_n(&assGeracao, __ATOMIC_ACQUIRE)) {
    pthread_mutex_unlock(&assTrava); return 0;
  }
  ass_iniciar_locked();
  if (!assLib || !assRenderer) { pthread_mutex_unlock(&assTrava); return 0; }
  copia = (char *)malloc(tamanho + 1u);
  if (!copia) { ass_diag("libass: memoria insuficiente para documento"); pthread_mutex_unlock(&assTrava); return 0; }
  memcpy(copia, corpo, tamanho); copia[tamanho] = 0;
  track = ass_read_memory(assLib, copia, tamanho, "UTF-8");
  free(copia);
  if (!track || track->n_events <= 0) {
    if (track) ass_free_track(track);
    ass_diag("libass: documento ASS invalido ou incompleto");
    pthread_mutex_unlock(&assTrava); return 0;
  }
  if (geracao != __atomic_load_n(&assGeracao, __ATOMIC_ACQUIRE)) {
    ass_free_track(track);
    pthread_mutex_unlock(&assTrava); return 0;
  }
  if (assTrack) ass_free_track(assTrack);
  assTrack = track;
  ass_aplicar_estilo_locked();
  assEventos = track->n_events;
  assResolucaoFonte = 0;
  assCoberturaIni = LLONG_MAX; assCoberturaFim = LLONG_MIN;
  { int i;
    for (i = 0; i < track->n_events; i++) {
      long long ini = track->events[i].Start;
      long long fim = ini + track->events[i].Duration;
      if (ini < assCoberturaIni) assCoberturaIni = ini;
      if (fim > assCoberturaFim) assCoberturaFim = fim;
    } }
  __atomic_store_n(&assTrackGeracao, geracao, __ATOMIC_RELEASE);
  __atomic_store_n(&assTrackAtivo, 1, __ATOMIC_RELEASE);
  ass_diag("libass: ASS completo ativo");
  pthread_mutex_unlock(&assTrava);
  if (!ass_worker_iniciar()) {
    pthread_mutex_lock(&assTrava);
    if (assTrack == track) { ass_free_track(assTrack); assTrack = NULL; }
    assEventos = 0;
    __atomic_store_n(&assTrackAtivo, 0, __ATOMIC_RELEASE);
    ass_diag("libass: worker de render indisponivel");
    pthread_mutex_unlock(&assTrava);
    return 0;
  }
  pthread_mutex_lock(&assFilaTrava);
  if (manter) {
    /* Same track, more events (mkvass delivered a batch). The frame on screen
     * CONTINUES: erasing here was the other "flicker", one per harvested batch.
     * Only the request is redone, so the worker sees the new document even when
     * paused. */
    assTemUltimoPedido = 0;
  } else {
    assPedidoPendente = 0; ++assEpoch; ++assSerial; assPedidoSerial = assSerial;
    ass_frame_liberar(&assPronto); assProntoValido = 0;
    ass_frame_liberar(&assAtual); assAtualValido = 0;
    assTemUltimoPedido = 0; assUltimoRenderUs = 0; assBytesQuadro = 0;
    assTexResetar = 1;
  }
  pthread_mutex_unlock(&assFilaTrava);
  return 1;
}

int assrender_carregar(const char *corpo, size_t tamanho, unsigned geracao) {
  return ass_carregar(corpo, tamanho, geracao, 0);
}

int assrender_atualizar(const char *corpo, size_t tamanho, unsigned geracao) {
  int mesma;
  pthread_mutex_lock(&assTrava);
  mesma = assTrack && assTrackGeracao == geracao;
  pthread_mutex_unlock(&assTrava);
  return ass_carregar(corpo, tamanho, geracao, mesma);
}

void assrender_limpar(void) {
  pthread_mutex_lock(&assTrava);
  if (assTrack) { ass_free_track(assTrack); assTrack = NULL; }
  assEventos = 0;
  assCoberturaIni = assCoberturaFim = 0;
  __atomic_store_n(&assTrackGeracao, 0, __ATOMIC_RELEASE);
  __atomic_store_n(&assTrackAtivo, 0, __ATOMIC_RELEASE);
  ass_diag("libass: sem faixa");
  pthread_mutex_unlock(&assTrava);
  pthread_mutex_lock(&assFilaTrava);
  assPedidoPendente = 0; ++assEpoch; ++assSerial; assPedidoSerial = assSerial;
  ass_frame_liberar(&assPronto); assProntoValido = 0;
  ass_frame_liberar(&assAtual); assAtualValido = 0;
  assTemUltimoPedido = 0; assUltimoRenderUs = 0; assBytesQuadro = 0;
  assTexResetar = 1;
  pthread_mutex_unlock(&assFilaTrava);
}

void assrender_limpar_fontes(void) {
  pthread_mutex_lock(&assTrava);
  if (assTrack) { ass_free_track(assTrack); assTrack = NULL; }
  assEventos = 0; assFontes = 0; assResolucaoFonte = 0;
  assCoberturaIni = assCoberturaFim = 0;
  __atomic_store_n(&assTrackGeracao, 0, __ATOMIC_RELEASE);
  __atomic_store_n(&assTrackAtivo, 0, __ATOMIC_RELEASE);
  /* WITHOUT ass_clear_fonts: see the note on assFontesVistas. The previous
   * track's fonts stay in the library; they are only used if the next one asks
   * for the same name. assFontes (diagnostics) goes back to counting this
   * track's. */
  pthread_mutex_unlock(&assTrava);
  pthread_mutex_lock(&assFilaTrava);
  assPedidoPendente = 0; ++assEpoch; ++assSerial; assPedidoSerial = assSerial;
  ass_frame_liberar(&assPronto); assProntoValido = 0;
  ass_frame_liberar(&assAtual); assAtualValido = 0;
  assTemUltimoPedido = 0; assUltimoRenderUs = 0; assBytesQuadro = 0;
  assTexResetar = 1;
  pthread_mutex_unlock(&assFilaTrava);
}

int assrender_adicionar_fonte(const char *nome, const void *dados, size_t tamanho) {
  if (!nome || !*nome || !dados || !tamanho || tamanho > (size_t)INT_MAX) return 0;
  pthread_mutex_lock(&assTrava);
  ass_iniciar_locked();
  if (assLib) {
    unsigned long long am = ass_amostra_fonte((const unsigned char *)dados, tamanho);
    int i, visto = 0;
    for (i = 0; i < assNFontesVistas; i++)
      if (assFontesVistas[i].tam == tamanho && assFontesVistas[i].amostra == am &&
          !strncmp(assFontesVistas[i].nome, nome, sizeof assFontesVistas[i].nome - 1)) { visto = 1; break; }
    if (!visto) {
      /* CEILING: episodes in sequence with DIFFERENT fonts would make the list
       * grow endlessly. Past it, everything restarts — and only then
       * ass_set_fonts right after ass_clear_fonts, which is the pair that
       * keeps ass_start_frame's count consistent. No track is being drawn with
       * an old font: adding a font only happens before loading the document. */
      if (assNFontesVistas >= ASS_FONTES_MAX ||
          assBytesFontesVistas + tamanho > ASS_FONTES_TETO_BYTES) {
        ass_clear_fonts(assLib);
        ass_carregar_pasta_locked();
        ass_aplicar_fontes_locked();
        assNFontesVistas = 0; assBytesFontesVistas = 0;
      }
      ass_add_font(assLib, nome, (const char *)dados, (int)tamanho);
      { AssFonteVista *v = &assFontesVistas[assNFontesVistas++];
        snprintf(v->nome, sizeof v->nome, "%s", nome);
        v->tam = tamanho; v->amostra = am; }
      assBytesFontesVistas += tamanho;
    }
    assFontes++;
  }
  { int ok = assLib != NULL; pthread_mutex_unlock(&assTrava); return ok; }
}

void assrender_definir_layout(float x, float y, float w, float h,
                              int videoW, int videoH, double escalaFonte) {
  int lw = (int)lroundf(w), lh = (int)lroundf(h);
  if (lw < 16 || lh < 16) return;
  if (videoW < 2 || videoH < 2) { videoW = lw; videoH = lh; }
  if (!(escalaFonte > 0.1 && escalaFonte < 4.0)) escalaFonte = 1.0;
  pthread_mutex_lock(&assFilaTrava);
  if (lw != layPedW || lh != layPedH || videoW != layPedVW || videoH != layPedVH ||
      escalaFonte != layPedEscala || fabsf(x - layPedX) > 0.5f || fabsf(y - layPedY) > 0.5f) {
    layPedX = x; layPedY = y; layPedW = lw; layPedH = lh;
    layPedVW = videoW; layPedVH = videoH; layPedEscala = escalaFonte;
    /* The frame on screen stays until the new one arrives (no flicker), but
     * nothing rendered with the old layout may be published after this, and the
     * next draw asks for a render even with the video paused. */
    ++assEpoch;
    assTemUltimoPedido = 0;
  }
  pthread_mutex_unlock(&assFilaTrava);
}

void assrender_definir_cor(int enabled, int r, int g, int b) {
  pthread_mutex_lock(&assFilaTrava);
  assCorAtiva = !!enabled;
  assCorR = r < 0 ? 0 : r > 255 ? 255 : r;
  assCorG = g < 0 ? 0 : g > 255 ? 255 : g;
  assCorB = b < 0 ? 0 : b > 255 ? 255 : b;
  pthread_mutex_unlock(&assFilaTrava);
}

void assrender_definir_estilo(int negrito, int sombra, int corRgb,
                              int fundo, int posicao) {
  negrito = !!negrito; sombra = !!sombra;
  corRgb &= 0xffffff;
  if (fundo < 0) fundo = 0; if (fundo > 4) fundo = 4;
  if (posicao < -20) posicao = -20; if (posicao > 50) posicao = 50;
  pthread_mutex_lock(&assTrava);
  if (assNegrito == negrito && assSombra == sombra &&
      assCorDialogo == corRgb && assFundoDialogo == fundo &&
      assPosDialogo == posicao) {
    pthread_mutex_unlock(&assTrava); return;
  }
  assNegrito = negrito; assSombra = sombra;
  assCorDialogo = corRgb; assFundoDialogo = fundo; assPosDialogo = posicao;
  ass_aplicar_estilo_locked();
  pthread_mutex_unlock(&assTrava);
  pthread_mutex_lock(&assFilaTrava);
  ++assEpoch;
  assTemUltimoPedido = 0;
  pthread_mutex_unlock(&assFilaTrava);
}

void assrender_aplicar_invalidacao(void) {
  pthread_mutex_lock(&assFilaTrava);
  if (assTexResetar) {
    assTexResetar = 0;
    ass_apagar_texturas_locked();
  }
  pthread_mutex_unlock(&assFilaTrava);
}

static double ass_mono(void) {
  struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
  return (double)ts.tv_sec + ts.tv_nsec / 1e9;
}

/* Measurements per drawn frame, under assFilaTrava. `agora` is the video's
 * clock in ms (the same one that was requested from libass). */
static void ass_medir_locked(long long agora, int temTexto, long long inicioMax) {
  double m = ass_mono();
  assMed.quadros++;
  if (temTexto) {
    if (!assMed.textoAnterior && assMed.ultimoTextoMs &&
        agora - assMed.ultimoTextoMs < 300 && agora >= assMed.ultimoTextoMs) {
      /* Text -> empty -> text in under 300 ms: that is the "flicker". A line of
       * dialogue that ends and another that starts do not go through here,
       * unless the file itself has that gap (rare: fansubs glue the lines). */
      assMed.piscas++; assMed.vaziosPisca += assMed.vazios;
    }
    if (inicioMax >= 0 && inicioMax > assMed.ultimoInicioLogado) {
      long long atraso = agora - inicioMax;
      assMed.ultimoInicioLogado = inicioMax;
      assMed.falas++; assMed.atrasoSoma += atraso;
      if (atraso > assMed.atrasoMax) assMed.atrasoMax = atraso;
      /* One line per line of dialogue that comes in: the event's Start, when it
       * appeared on the video's clock, and the difference. It is the measure of
       * "late". */
      printf("[ass] fala %lld.%03lld apareceu em %lld.%03lld (%+lld ms)\n",
             inicioMax / 1000, inicioMax % 1000, agora / 1000, agora % 1000, atraso);
    }
    assMed.ultimoTextoMs = agora; assMed.vazios = 0;
  } else assMed.vazios++;
  assMed.textoAnterior = temTexto;
  if (m - assMed.ultimoRelatorio >= 10.0) {
    if (assMed.ultimoRelatorio > 0)
      printf("[ass] 10s: quadros=%ld trocas=%ld renders=%ld iguais=%ld render medio=%.1fms max=%.1fms "
             "piscas=%ld (vazios=%ld) falas=%ld atraso medio=%lldms max=%lldms eventos=%d\n",
             assMed.quadros, assMed.trocas, assMed.renders, assMed.iguais,
             assMed.renders ? assMed.renderSomaUs / 1000.0 / assMed.renders : 0.0,
             assMed.renderMaxUs / 1000.0, assMed.piscas, assMed.vaziosPisca, assMed.falas,
             assMed.falas ? assMed.atrasoSoma / assMed.falas : 0, assMed.atrasoMax, assEventos);
    fflush(stdout);
    assMed.quadros = assMed.trocas = assMed.renders = assMed.iguais = 0;
    assMed.piscas = assMed.vaziosPisca = assMed.falas = 0;
    assMed.renderSomaUs = assMed.renderMaxUs = 0;
    assMed.atrasoSoma = 0; assMed.atrasoMax = 0;
    assMed.ultimoRelatorio = m;
  }
}

int assrender_desenhar(double posSeg, int atrasoMs, float alpha,
                       float x, float y, float w, float h) {
  unsigned generation;
  int i, n = 0, reset, corChave, reenviar;
  long long agora;
  (void)w; (void)h;
  if (alpha <= 0.001f) return 0;
  generation = __atomic_load_n(&assGeracao, __ATOMIC_ACQUIRE);
  agora = (long long)llround(posSeg * 1000.0) + (long long)atrasoMs;
  pthread_mutex_lock(&assFilaTrava);
  if (!assWorkerCriado) { pthread_mutex_unlock(&assFilaTrava); return 0; }
  /* A real JUMP (seek): the old frame shows another scene and goes away. IT WAS
   * 200 ms — and C9's currentTime moves 197..247 ms per event, 77 % above 200
   * (log from 23/09): the subtitle was erased on every event and flickered 2-4
   * times per second. With the interpolated clock the step is one frame; 1.5 s
   * only catches jumps. Otherwise the current frame stays until the next one is
   * ready. */
  if (assTemUltimoPedido && assUltimoPedidoGeracao == generation &&
      fabs((double)agora - assUltimoPedidoMs) > 1500.0) {
    ass_frame_liberar(&assPronto); assProntoValido = 0;
    ass_frame_liberar(&assAtual); assAtualValido = 0;
    ++assEpoch;
    ++assSerial;
  }
  if (!assTemUltimoPedido || assUltimoPedidoGeracao != generation ||
      fabs((double)agora - assUltimoPedidoMs) >= 5.0) {
    assUltimoPedidoMs = (double)agora;
    assUltimoPedidoGeracao = generation;
    assTemUltimoPedido = 1;
    assPedidoMs = (double)agora;
    assPedidoGeracao = generation;
    assPedidoSerial = ++assSerial;
    assPedidoPendente = 1;
    pthread_cond_signal(&assFilaCond);
  }

  if (assAtualValido && assAtual.generation != generation) {
    ass_frame_liberar(&assAtual); assAtualValido = 0;
  }
  if (assProntoValido) {
    if (assPronto.generation == generation) {
      ass_frame_liberar(&assAtual);
      assAtual = assPronto; memset(&assPronto, 0, sizeof assPronto);
      assAtualValido = 1;
      assMed.trocas++;
    } else ass_frame_liberar(&assPronto);
    assProntoValido = 0;
  }
  reset = assTexResetar; assTexResetar = 0;
  if (reset) ass_apagar_texturas_locked();
  if (!assAtualValido) {
    ass_medir_locked(agora, 0, -1);
    pthread_mutex_unlock(&assFilaTrava); return 0;
  }
  corChave = assCorAtiva ? (int)(((unsigned)assCorR << 16) | ((unsigned)assCorG << 8) | (unsigned)assCorB) : -1;
  reenviar = assAtual.serial != assTexSerial || corChave != assTexCorChave;
  for (i = 0; i < assAtual.count; i++) {
    const AssCpuImage *im = &assAtual.images[i];
    GLuint tex = reenviar ? ass_textura_locked(i, im)
                          : (i < assTexCap ? assTex[i].tex : 0);
    if (!tex) continue;
    /* libass works in the same coordinate system as the file: the point
     * (0,0) is the top-left corner. The texture holds only the glyph's box
     * and can be composited directly by the text shader. */
    gfx_tex_aspect_atual = 0.0f;
    gfx_rect((GfxRect){ x + assAtual.ox + (float)im->x, y + assAtual.oy + (float)im->y,
                        (float)im->w, (float)im->h }, tex, GFX_TEXTO,
             0, 0, 0, 0, 1, 1, 1, alpha);
  }
  if (reenviar) { assTexSerial = assAtual.serial; assTexCorChave = corChave; }
  gfx_tex_aspect_atual = 0.0f;
  n = assAtual.count;
  ass_medir_locked(agora, n > 0, assAtual.inicioMax);
  pthread_mutex_unlock(&assFilaTrava);
  return n;
}

/* SYNCHRONOUS frame, with no GL and no worker: only for test and diagnostics
 * (tests/ass_fontes.sh). It goes through the same ass_render_frame — and it is
 * there, in ass_start_frame, that the assertion that brought down C9 lives. */
int assrender_quadro_cpu(double posSeg) {
  int n = -1, mudou = 0;
  pthread_mutex_lock(&assTrava);
  if (assTrack && assRenderer) {
    ASS_Image *im = ass_render_frame(assRenderer, assTrack, (long long)llround(posSeg * 1000.0), &mudou);
    for (n = 0; im; im = im->next) n++;
  }
  pthread_mutex_unlock(&assTrava);
  return n;
}

int assrender_ativo(void) {
  unsigned geracao = __atomic_load_n(&assGeracao, __ATOMIC_ACQUIRE);
  int ativo = __atomic_load_n(&assTrackAtivo, __ATOMIC_ACQUIRE) &&
              __atomic_load_n(&assTrackGeracao, __ATOMIC_ACQUIRE) == geracao &&
              __atomic_load_n(&assWorkerCriado, __ATOMIC_ACQUIRE);
  return ativo;
}

const char *assrender_diagnostico(void) {
  static char texto[256];
  char base[sizeof assDiag];
  unsigned long long renderUs;
  size_t memoria;
  int eventos, fontes, resolucoes;
  long long coberturaIni, coberturaFim;
  pthread_mutex_lock(&assDiagTrava);
  snprintf(base, sizeof base, "%s", assDiag);
  pthread_mutex_unlock(&assDiagTrava);
  pthread_mutex_lock(&assFilaTrava);
  renderUs = assUltimoRenderUs; memoria = assBytesQuadro;
  pthread_mutex_unlock(&assFilaTrava);
  pthread_mutex_lock(&assTrava);
  eventos = assEventos; fontes = assFontes; resolucoes = assResolucaoFonte;
  coberturaIni = assCoberturaIni; coberturaFim = assCoberturaFim;
  pthread_mutex_unlock(&assTrava);
  snprintf(texto, sizeof texto,
           "%s; eventos=%d fontes=%d fontselect=%d cobertura=%lld-%lldms render=%lluus quadro=%zuB",
           base, eventos, fontes, resolucoes,
           coberturaIni == LLONG_MAX ? 0 : coberturaIni,
           coberturaFim == LLONG_MIN ? 0 : coberturaFim, renderUs, memoria);
  return texto;
}

static void *ass_preaquecer_fio(void *u) {
  (void)u;
  pthread_mutex_lock(&assTrava);
  ass_iniciar_locked();
  pthread_mutex_unlock(&assTrava);
  return NULL;
}

void assrender_preaquecer(void) {
  static int pedido;
  pthread_t t;
  if (__atomic_exchange_n(&pedido, 1, __ATOMIC_ACQ_REL)) return;
  if (pthread_create(&t, NULL, ass_preaquecer_fio, NULL) == 0) pthread_detach(t);
  else __atomic_store_n(&pedido, 0, __ATOMIC_RELEASE);
}

void assrender_geracao(unsigned geracao) {
  __atomic_store_n(&assGeracao, geracao, __ATOMIC_RELEASE);
  pthread_mutex_lock(&assFilaTrava);
  assPedidoPendente = 0; ++assEpoch; ++assSerial; assPedidoSerial = assSerial;
  ass_frame_liberar(&assPronto); assProntoValido = 0;
  ass_frame_liberar(&assAtual); assAtualValido = 0;
  assTemUltimoPedido = 0; assUltimoRenderUs = 0; assBytesQuadro = 0;
  assTexResetar = 1;
  pthread_mutex_unlock(&assFilaTrava);
}

#else

static char assDiag[96] = "libass: backend nao compilado";
static unsigned assGeracao;

int assrender_carregar(const char *corpo, size_t tamanho, unsigned geracao) { (void)corpo; (void)tamanho; (void)geracao; return 0; }
int assrender_atualizar(const char *corpo, size_t tamanho, unsigned geracao) { (void)corpo; (void)tamanho; (void)geracao; return 0; }
void assrender_limpar(void) { assGeracao++; }
void assrender_limpar_fontes(void) {}
int assrender_adicionar_fonte(const char *nome, const void *dados, size_t tamanho) {
  (void)nome; (void)dados; (void)tamanho; return 0;
}
void assrender_definir_cor(int enabled, int r, int g, int b) {
  (void)enabled; (void)r; (void)g; (void)b;
}
void assrender_definir_estilo(int negrito, int sombra, int corRgb,
                              int fundo, int posicao) {
  (void)negrito; (void)sombra; (void)corRgb; (void)fundo; (void)posicao;
}
void assrender_aplicar_invalidacao(void) {}
int assrender_desenhar(double posSeg, int atrasoMs, float alpha,
                       float x, float y, float w, float h) {
  (void)posSeg; (void)atrasoMs; (void)alpha; (void)x; (void)y; (void)w; (void)h; return 0;
}
void assrender_definir_layout(float x, float y, float w, float h,
                              int videoW, int videoH, double escalaFonte) {
  (void)x; (void)y; (void)w; (void)h; (void)videoW; (void)videoH; (void)escalaFonte;
}
int assrender_ativo(void) { return 0; }
int assrender_quadro_cpu(double posSeg) { (void)posSeg; return -1; }
const char *assrender_diagnostico(void) { return assDiag; }
void assrender_geracao(unsigned geracao) { assGeracao = geracao; }
void assrender_preaquecer(void) {}

#endif
