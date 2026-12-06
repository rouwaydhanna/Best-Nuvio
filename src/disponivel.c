// Stream availability on Home cards. See disponivel.h.
#include "disponivel.h"
#include "fontecache.h"
#include "streams.h"
#include "badges.h"
#include "debrid.h"
#include "addons.h"
#include "ajustes.h"
#include "gfx.h"
#include "text.h"
#include "layout.h"
#include "idioma.h"
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// HOW LONG AN ANSWER HOLDS. Found sources rarely disappear, so 6 h. "None"
// is what changes on release day, so it is asked again after 30 min. No addon
// answering at all is the network, not the title: 2 min, and nothing is drawn.
#define DISP_VALE_TEM_MS   (6u * 3600u * 1000u)
#define DISP_VALE_SEM_MS   (30u * 60u * 1000u)
#define DISP_VALE_FALHA_MS (2u * 60u * 1000u)
#define DISP_MAX 256
// Threads per lookup: the real search uses ADD_FIOS; a background check asks
// fewer addons at once so it never competes much with what is on screen.
#define DISP_FIOS 3

typedef struct {
  char id[80];
  DispInfo info;      // estado DISP_NADA = failed (no addon answered)
  Uint32 em;          // when it was stored
  int usado;
} Entrada;

static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static Entrada cache[DISP_MAX];
static int proxima;               // ring: the oldest entry is replaced
static int ocupado;               // a lookup thread is running
static volatile int cancelar;
static char buscando[80];         // id of the lookup in progress

static char focoId[80];
static Uint32 focoDesde, focoUltimo;

void disp_id(const CatItem *ci, char *dst, size_t n) {
  int t, e;
  if (!n) return;
  dst[0] = 0;
  if (!ci || !ci->imdb[0]) return;
  if (!strcmp(ci->tipo, "movie")) { snprintf(dst, n, "%s", cat_id_fonte(ci)); return; }
  if (strcmp(ci->tipo, "series")) return;
  t = ci->temporadaFonte > 0 ? ci->temporadaFonte : ci->temporada > 0 ? ci->temporada : 1;
  e = ci->episodio > 0 ? ci->episodio : 1;
  snprintf(dst, n, "%s:%d:%d", cat_id_fonte(ci), t, e);
}

// --- cinema rips ---------------------------------------------------------------
// A movie still in theaters often HAS sources: camera recordings. Those are not
// "out on a streaming platform", which is the question Roro asked, so they do
// not count as available and get their own gray "CAM" pill.
static int palavra(const char *t, const char *w, int caixa) {
  size_t n = strlen(w);
  const char *p;
  for (p = t; *p; p++) {
    if (caixa ? strncmp(p, w, n) : strncasecmp(p, w, n)) continue;
    if (p > t && isalnum((unsigned char)p[-1])) continue;
    if (isalnum((unsigned char)p[n])) continue;
    return 1;
  }
  return 0;
}

int disp_texto_cam(const char *t) {
  static const char *longas[] = { "HDCAM", "CAMRIP", "CAM-RIP", "TELESYNC", "HDTS",
                                  "TELECINE", "HDTC", "HD-TS", "HD-CAM" };
  static const char *curtas[] = { "CAM", "TS", "TC" };   // upper case only
  size_t i;
  if (!t || !*t) return 0;
  for (i = 0; i < sizeof longas / sizeof *longas; i++) if (palavra(t, longas[i], 0)) return 1;
  for (i = 0; i < sizeof curtas / sizeof *curtas; i++) if (palavra(t, curtas[i], 1)) return 1;
  return 0;
}

static int ehCam(const Stream *s) {
  return disp_texto_cam(s->rotulo) || disp_texto_cam(s->titulo) ||
         disp_texto_cam(s->descricao) || disp_texto_cam(s->arquivo);
}

static const char *servicoDe(uint64_t m) {
  static const struct { const char *id, *nome; } t[] = {
    { "p-netflix", "Netflix" }, { "p-prime", "Prime Video" }, { "p-appletv", "Apple TV+" },
    { "p-disney", "Disney+" }, { "p-max", "Max" }, { "p-hulu", "Hulu" },
    { "p-peacock", "Peacock" }, { "p-paramount", "Paramount+" }, { "p-crave", "Crave" },
    { "p-crunchyroll", "Crunchyroll" },
  };
  size_t i;
  for (i = 0; i < sizeof t / sizeof *t; i++) if (badges_tem(m, t[i].id)) return t[i].nome;
  return "";
}

static void resumir(const Stream *l, int n, DispInfo *o) {
  int i, cams = 0;
  memset(o, 0, sizeof *o);
  for (i = 0; i < n; i++) {
    const Stream *s = &l[i];
    uint64_t m = s->badges;
    // Same rule as the source list: a torrent without a url only plays with a
    // debrid service (streams.c stream_definir_lista).
    if (!s->url[0] && !debrid_ativo()) continue;
    if (ehCam(s)) { cams++; continue; }
    o->fontes++;
    if (s->altura > o->altura) o->altura = s->altura;
    if (s->dolbyVision || badges_tem(m, "v-dv") || badges_tem(m, "a-atmos-dv") ||
        badges_tem(m, "a-truehd-dv") || badges_tem(m, "a-dd-dv")) o->dv = 1;
    if (badges_fonte_hdr(m)) o->hdr = 1;
    if (!o->servico[0]) snprintf(o->servico, sizeof o->servico, "%s", servicoDe(m));
  }
  o->estado = o->fontes ? DISP_TEM : cams ? DISP_SO_CAM : DISP_SEM;
}

// --- cache -----------------------------------------------------------------------
static Entrada *achar(const char *id) {
  int i;
  for (i = 0; i < DISP_MAX; i++)
    if (cache[i].usado && !strcmp(cache[i].id, id)) return &cache[i];
  return NULL;
}

static Uint32 validade(const Entrada *e) {
  return e->info.estado == DISP_TEM ? DISP_VALE_TEM_MS
       : e->info.estado == DISP_NADA ? DISP_VALE_FALHA_MS : DISP_VALE_SEM_MS;
}

static void guardar(const char *id, const DispInfo *info) {
  Entrada *e = achar(id);
  if (!e) { e = &cache[proxima]; proxima = (proxima + 1) % DISP_MAX; }
  memset(e, 0, sizeof *e);
  snprintf(e->id, sizeof e->id, "%s", id);
  e->info = *info;
  e->em = SDL_GetTicks();
  e->usado = 1;
}

// --- the lookup thread -------------------------------------------------------
typedef struct { char id[80], tipo[8]; } Pedido;

static int foiCancelado(void *u) { (void)u; return cancelar; }

static void *fio(void *u) {
  Pedido *p = u;
  Stream *l = NULL;
  int responderam = 0, n;
  DispInfo info;
  n = addons_consultar_contando(p->id, p->tipo, DISP_FIOS, foiCancelado, NULL, &l, &responderam);
  pthread_mutex_lock(&trava);
  if (n >= 0 && !cancelar) {
    if (n == 0 && responderam == 0) memset(&info, 0, sizeof info);   // network, not title
    else resumir(l, n, &info);
    guardar(p->id, &info);
    printf("[disponivel] %s: %d fontes, %d reais, melhor %dp%s (%d addons responderam)\n",
           p->id, n, info.fontes, info.altura,
           info.estado == DISP_SO_CAM ? ", so CAM" : "", responderam);
  } else {
    printf("[disponivel] %s: cedeu a busca real\n", p->id);
  }
  ocupado = 0;
  buscando[0] = 0;
  pthread_mutex_unlock(&trava);
  fflush(stdout);
  free(l);
  free(p);
  return NULL;
}

void disp_ceder(void) {
  pthread_mutex_lock(&trava);
  if (ocupado) cancelar = 1;
  pthread_mutex_unlock(&trava);
}

void disp_foco(const CatItem *ci, Uint32 agora) {
  char id[80];
  Entrada *e;
  Pedido *p;
  pthread_t t;
  pthread_attr_t at;
  if (!ajustes_disponibilidade()) return;
  disp_id(ci, id, sizeof id);
  if (!id[0]) return;
  // A new card, or the same card after the focus was somewhere else: the
  // dwell starts now. Scrolling past a row asks nothing.
  if (strcmp(id, focoId) || agora - focoUltimo > 250u) {
    snprintf(focoId, sizeof focoId, "%s", id);
    focoDesde = agora;
  }
  focoUltimo = agora;
  if (agora - focoDesde < DISP_ESPERA_MS) return;
  if (addons_ocupado() || addons_n() <= 0) return;
  pthread_mutex_lock(&trava);
  e = achar(id);
  if (ocupado || (e && SDL_GetTicks() - e->em < validade(e))) {
    pthread_mutex_unlock(&trava); return;
  }
  p = calloc(1, sizeof *p);
  if (!p) { pthread_mutex_unlock(&trava); return; }
  snprintf(p->id, sizeof p->id, "%s", id);
  snprintf(p->tipo, sizeof p->tipo, "%s", ci->tipo);
  ocupado = 1; cancelar = 0;
  snprintf(buscando, sizeof buscando, "%s", id);
  pthread_attr_init(&at);
  pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
  if (pthread_create(&t, &at, fio, p) != 0) { ocupado = 0; buscando[0] = 0; free(p); }
  pthread_attr_destroy(&at);
  pthread_mutex_unlock(&trava);
}

int disp_info(const CatItem *ci, DispInfo *out) {
  char id[80];
  Entrada *e;
  DispInfo vazio;
  memset(&vazio, 0, sizeof vazio);
  if (out) *out = vazio;
  disp_id(ci, id, sizeof id);
  if (!id[0]) return DISP_NADA;
  pthread_mutex_lock(&trava);
  e = achar(id);
  if (e && out) *out = e->info;
  else if (!e && ocupado && !strcmp(buscando, id) && out) out->estado = DISP_BUSCANDO;
  { int r = e ? e->info.estado : (ocupado && !strcmp(buscando, id)) ? DISP_BUSCANDO : DISP_NADA;
    pthread_mutex_unlock(&trava);
    return r; }
}

// --- drawing ---------------------------------------------------------------------
// Smaller than the Sources sheet pills (32 px): these sit on the art.
#define DISP_H    26.0f
#define DISP_PADX 9.0f
#define DISP_GAP  6.0f

static float pilula(float x, float y, const char *txt, unsigned cor, int escuro, float a) {
  int c = escuro ? 18 : 248;
  TxtLinha l = txt_linha(TXT_COND_MINI, txt, c, c, c, 255);
  float w = (float)l.w + DISP_PADX * 2.0f;
  float r = ((cor >> 16) & 255) / 255.0f, g = ((cor >> 8) & 255) / 255.0f, b = (cor & 255) / 255.0f;
  gfx_cor((GfxRect){ x, y + 2.0f, w, DISP_H }, NV_RAIO_PILL, 0, 0, 0, 0.30f * a);
  gfx_cor((GfxRect){ x, y, w, DISP_H }, NV_RAIO_PILL, r, g, b, 0.94f * a);
  txt_desenhar_alpha(l, x + DISP_PADX, y + (DISP_H - (float)l.h) * 0.5f, a);
  return w;
}

static float pilulaLargura(const char *txt) {
  TxtLinha l = txt_linha(TXT_COND_MINI, txt, 0, 0, 0, 255);
  return (float)l.w + DISP_PADX * 2.0f;
}

static unsigned corServico(const char *s) {
  if (!strcmp(s, "Netflix")) return 0xE50914u;
  if (!strcmp(s, "Prime Video")) return 0x00A8E1u;
  if (!strcmp(s, "Disney+")) return 0x113CCFu;
  if (!strcmp(s, "Max")) return 0x5822B4u;
  if (!strcmp(s, "Hulu")) return 0x1CE783u;
  if (!strcmp(s, "Paramount+")) return 0x0064FFu;
  if (!strcmp(s, "Crunchyroll")) return 0xF47521u;
  if (!strcmp(s, "Crave")) return 0x1A3D6Du;
  return 0x2B2B2Eu;
}

void disp_desenhar(const CatItem *ci, float x, float y, float maxW, float foco, Uint32 agora) {
  DispInfo d;
  float px, lim;
  const char *res = NULL;
  unsigned cor = 0;
  int escuro = 0;
  if (!ajustes_disponibilidade()) return;
  disp_info(ci, &d);
  px = x + 12.0f; y += 12.0f; lim = x + maxW - 12.0f;
  switch (d.estado) {
    case DISP_BUSCANDO: {
      // Only on the card being checked: three dots that breathe.
      char pts[4] = "...";
      int k = (int)((agora / 300u) % 3u) + 1;
      pts[k] = 0;
      if (foco > 0.5f) pilula(px, y, pts, 0x30343Cu, 0, 0.85f * foco);
      return;
    }
    case DISP_SEM:
      pilula(px, y, i18n("Sem fontes"), 0x30343Cu, 0, 0.92f);
      return;
    case DISP_SO_CAM:
      pilula(px, y, "CAM", 0x5A606Cu, 0, 0.92f);
      return;
    case DISP_TEM: break;
    default: return;
  }
  if (d.altura >= 2160) { res = "4K"; cor = 0xE8A317u; escuro = 1; }
  else if (d.altura >= 1440) { res = "1440p"; cor = 0x2F6FEDu; }
  else if (d.altura >= 1080) { res = "1080p"; cor = 0x2F6FEDu; }
  else if (d.altura >= 720) { res = "720p"; cor = 0x2E9E5Bu; }
  else if (d.altura > 0) { res = "SD"; cor = 0x5A606Cu; }
  else { res = i18n("Disponível"); cor = 0x2E9E5Bu; }
  px += pilula(px, y, res, cor, escuro, 1.0f) + DISP_GAP;
  if (foco < 0.5f) return;
  if (d.dv && px + pilulaLargura("DV") <= lim)
    px += pilula(px, y, "DV", 0x7B3FE4u, 0, foco) + DISP_GAP;
  else if (d.hdr && px + pilulaLargura("HDR") <= lim)
    px += pilula(px, y, "HDR", 0xF08A24u, 1, foco) + DISP_GAP;
  if (d.servico[0] && px + pilulaLargura(d.servico) <= lim)
    pilula(px, y, d.servico, corServico(d.servico),
           !strcmp(d.servico, "Hulu") || !strcmp(d.servico, "Prime Video"), foco);
}
