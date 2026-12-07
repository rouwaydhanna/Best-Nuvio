#include "protetor.h"
#include "protetor_kb.h"
#include "ajustes.h"
#include "artehero.h"
#include "catalogo.h"
#include "gfx.h"
#include "home.h"
#include "layout.h"
#include "anim.h"
#include "tex_cache.h"
#include "text.h"
#include "trailer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>
#if !defined(__APPLE__) && !defined(__EMSCRIPTEN__)
#include <pthread.h>
#include <unistd.h>
#define PROT_WEBOS 1
#endif

// How long a picture fades into the next one, and how long a key is ignored
// right after "Show screensaver now" (the OK that asked for it is still
// bouncing, and the Magic Remote moves when it is pressed).
#define PROT_SURDO_MS     700u
// A picture that has not arrived this long after its turn is skipped.
#define PROT_PACIENCIA_MS 12000u
#define PROT_MAX 160

typedef struct {
  char imdb[64];
  char arte[512];
  char logo[512];
  char titulo[160];
  char meta[96];
  // Ken Burns: zoom and pan at the start and end of the picture's time.
  float z0, z1, px0, py0, px1, py1;
  // Where the text block sits for this picture (OLED: it never stays put).
  float dx, dy;
} Slide;

static Slide  lista[PROT_MAX];
static int    n;
static int    atual = -1, anterior = -1;
static Uint32 desdeAtual;           // when `atual` started to show (logic clock)
// MOTION CLOCK, separate from the logic one: high resolution, in ms. Each
// picture keeps ITS OWN start, so the outgoing one carries on exactly where it
// was during the crossfade instead of being recomputed from the new one's.
static double inicioAtual, inicioAnterior;
static Uint32 trocaPedida;          // when `atual`'s time ran out (0 = not yet)
static int    ativo;
static float  alfa;                 // 0..1 of the whole layer
static Uint32 ultimaAtividade;
static Uint32 ligouEm;
static Uint32 esperaDesde;         // waiting for the first picture
static int    forcado;              // opened from Settings: ignores the idle rule once
static char   pedidoAbrir[64];
static float  relX = 0.5f, relY = 0.5f, relAlfa = 1.0f;
static char   relHora[16], relData[96];   // shown text, frozen while it moves
static int    relMinuto = -1;
static int    minutoAtual(void);
static void   lerHora(void);
static int    relMudando;

// cat_item() wraps around for circular lists; here an index out of range is
// simply nothing (same helper as home.c's).
static const CatItem *cat_item_exato(int i) {
  if (i < 0 || i >= cat_n()) return NULL;
  return cat_item(i);
}

static float aleat(float lo, float hi) {
  return lo + (hi - lo) * (float)rand() / (float)RAND_MAX;
}

int protetor_ativo(void) { return ativo; }

static double relogioMs(void) {
  static double freq;
  if (freq <= 0.0) freq = (double)SDL_GetPerformanceFrequency();
  return (double)SDL_GetPerformanceCounter() * 1000.0 / freq;
}

// 1 once the screensaver hides the app completely: fully faded in and a
// picture (or the black clock screen) on top. The app then skips drawing the
// screens underneath, which nobody can see; drawing them cost the TV's GPU
// several full-screen layers per frame and made the slow zoom stutter.
int protetor_cobre(void) {
  if (!ativo || alfa < 0.995f) return 0;
  if (n <= 0 || atual < 0) return 1;              // black clock screen
  return desdeAtual != 0;                         // a picture is showing
}

const char *protetor_pediu_abrir(void) {
  static char b[64];
  if (!pedidoAbrir[0]) return NULL;
  snprintf(b, sizeof b, "%s", pedidoAbrir);
  pedidoAbrir[0] = 0;
  return b;
}

// --- the TV's own screensaver (webOS) ---------------------------------------
//
// tvpower asks every few minutes ("timestamp") whether the foreground app
// minds the TV's screensaver starting; an app answers ack:false to hold it off
// (the same subscription Kodi's OSScreenSaverWebOS uses). Unanswered, the TV
// goes ahead. We hold it off only while our own screensaver is enabled, so ours
// is the one that shows; Off keeps the TV's.
//
// Through luna-send-pub in a thread, like plugins.c's ping: no LS2 handle of
// our own, and if this firmware refuses the public bus the log says so and
// nothing else changes.
#ifdef PROT_WEBOS
static void *fioTv(void *u) {
  const char *bin = "/usr/bin/luna-send-pub";
  char linha[1024];
  int logadas = 0;
  FILE *f;
  (void)u;
  if (access(bin, X_OK) != 0) return NULL;
  f = popen("/usr/bin/luna-send-pub -i "
            "luna://com.webos.service.tvpower/power/registerScreenSaverRequest "
            "'{\"subscribe\":true,\"clientName\":\"bestnuvio\"}' 2>&1", "r");
  if (!f) { printf("[protetor] luna-send-pub nao abriu\n"); fflush(stdout); return NULL; }
  while (fgets(linha, sizeof linha, f)) {
    const char *ts = strstr(linha, "\"timestamp\"");
    if (logadas < 6) {
      logadas++;
      printf("[protetor] tvpower: %.300s", linha);
      if (!strchr(linha, '\n')) printf("\n");
      fflush(stdout);
    }
    if (ts) {
      char valor[64] = "", cmd[512];
      const char *p = strchr(ts + 11, ':');
      size_t k = 0;
      if (!p) continue;
      p++;
      while (*p == ' ') p++;
      while (*p && *p != ',' && *p != '}' && *p != '\n' && k + 1 < sizeof valor) {
        if (*p == '\'' || *p == '\\') break;   // never let it break the shell quoting
        valor[k++] = *p++;
      }
      valor[k] = 0;
      if (!valor[0]) continue;
      // ack:false = "not now". Only when ours is enabled.
      snprintf(cmd, sizeof cmd,
               "/usr/bin/luna-send-pub -n 1 "
               "luna://com.webos.service.tvpower/power/responseScreenSaverRequest "
               "'{\"clientName\":\"bestnuvio\",\"ack\":%s,\"timestamp\":%s}' >/dev/null 2>&1",
               ajustes_protetor_minutos() > 0 ? "false" : "true", valor);
      printf("[protetor] tvpower pediu o protetor da TV: %s\n",
             ajustes_protetor_minutos() > 0 ? "segura (o nosso esta ligado)" : "deixa");
      fflush(stdout);
      if (system(cmd) != 0) { /* the log above already says what was asked */ }
    }
  }
  pclose(f);
  printf("[protetor] assinatura do tvpower terminou\n");
  fflush(stdout);
  return NULL;
}
#endif

void protetor_iniciar(void) {
  ultimaAtividade = SDL_GetTicks();
  srand((unsigned)time(NULL));
#ifdef PROT_WEBOS
  { pthread_t t;
    if (pthread_create(&t, NULL, fioTv, NULL) == 0) pthread_detach(t); }
#endif
}

// --- what to show --------------------------------------------------------------

static const char *arteDe(const CatItem *c) {
  const char *u = artehero_url_escolhida(c);
  if (u && u[0]) return u;
  u = artehero_url_destaque(c, ajustes_hero_fonte(), ajustes_hero_arte_diferente());
  if (u && u[0]) return u;
  u = artehero_url(c);
  if (u && u[0]) return u;
  return c->backdrop[0] ? c->backdrop : NULL;
}

static int jaTem(const char *imdb) {
  int i;
  for (i = 0; i < n; i++) if (!strcmp(lista[i].imdb, imdb)) return 1;
  return 0;
}

static void juntar(const CatItem *c) {
  Slide *s;
  const char *a;
  if (!c || n >= PROT_MAX || !c->imdb[0] || jaTem(c->imdb)) return;
  if (c->tipo[0] && strcmp(c->tipo, "movie") && strcmp(c->tipo, "series")) return;  // TV channels
  a = arteDe(c);
  if (!a || !a[0]) return;
  s = &lista[n++];
  memset(s, 0, sizeof *s);
  snprintf(s->imdb, sizeof s->imdb, "%s", c->imdb);
  snprintf(s->arte, sizeof s->arte, "%s", a);
  if (c->logo[0]) {
    const char *l = artehero_url_logo_larg(c->logo, 560.0f);
    if (l) snprintf(s->logo, sizeof s->logo, "%s", l);
  }
  snprintf(s->titulo, sizeof s->titulo, "%s", c->titulo);
  // "2019 · Drama": the year from the meta line, then the first genre.
  if (c->meta[0] >= '0' && c->meta[0] <= '9') snprintf(s->meta, sizeof s->meta, "%.4s", c->meta);
  if (c->genero[0]) {
    char g[96];
    const char *ini = c->genero, *sep = strstr(ini, " · ");
    // "Programa de TV · Drama · ..." / "Movie · Drama": skip the type word
    if (sep && (!strncmp(ini, "Programa", 8) || !strncmp(ini, "Filme", 5) ||
                !strncmp(ini, "Movie", 5) || !strncmp(ini, "TV", 2) || !strncmp(ini, "Series", 6)))
      ini = sep + 3;
    sep = strstr(ini, " · ");
    snprintf(g, sizeof g, "%.*s", sep ? (int)(sep - ini) : (int)strlen(ini), ini);
    if (g[0]) {
      size_t k = strlen(s->meta);
      snprintf(s->meta + k, sizeof s->meta - k, "%s%s", k ? " · " : "", g);
    }
  }
}

static int fileiraCw(void) {
  int r, nf = cat_n_fileiras();
  for (r = 0; r < nf; r++) {
    const CatFileira *f = cat_fileira(r);
    if (f && !strcmp(f->chave, "continue_watching")) return r;
  }
  return -1;
}

static void juntarFileira(int r) {
  const CatFileira *f = cat_fileira(r);
  int i;
  if (!f) return;
  for (i = 0; i < f->n; i++) juntar(cat_item_exato(f->ini + i));
}

static void juntarLista(void) {
  int i, total = cat_n();
  for (i = 0; i < total; i++) {
    const CatItem *c = cat_item_exato(i);
    if (c && (c->naLista || c->naColecao)) juntar(c);
  }
}

static void juntarHome(void) {
  int r, nf = cat_n_fileiras();
  for (r = 0; r < nf; r++) juntarFileira(r);
}

static void embaralhar(int de) {
  int i;
  for (i = n - 1; i > de; i--) {
    int j = de + rand() % (i - de + 1);
    Slide t = lista[i]; lista[i] = lista[j]; lista[j] = t;
  }
}

// z1/px1/py1 are where the motion would END if a picture stayed forever
// (protetor_kb_passo never gets past 1): any value in between still covers
// the screen, because zoom >= 1 and |pan| <= 1. A picture on time travels 70%
// of the way.
static void sortear(Slide *s) {
  int sentido = rand() % 4;
  s->z0 = aleat(1.03f, 1.06f);
  s->z1 = aleat(1.18f, 1.24f);
  if (rand() % 2) { float t = s->z0; s->z0 = s->z1; s->z1 = t; }   // some zoom out
  s->px0 = aleat(-0.7f, 0.7f); s->py0 = aleat(-0.6f, 0.6f);
  s->px1 = (sentido & 1) ? -s->px0 : aleat(-0.9f, 0.9f);
  s->py1 = (sentido & 2) ? -s->py0 : aleat(-0.7f, 0.7f);
  s->dx = aleat(-36.0f, 36.0f);
  s->dy = aleat(-24.0f, 12.0f);
}

static void montar(void) {
  int fonte = ajustes_protetor_fonte(), cw = fileiraCw(), i;
  n = 0;
  if (fonte == PROTETOR_SO_RELOGIO) return;
  if (fonte == PROTETOR_MISTURA) {
    // Mix: what is being watched and what was saved come first (shuffled
    // among themselves), then the Home rows (shuffled), so the first pictures
    // are the person's own.
    if (cw >= 0) juntarFileira(cw);
    juntarLista();
    embaralhar(0);
    { int ja = n; juntarHome(); embaralhar(ja); }
  } else if (fonte == PROTETOR_CONTINUAR) {
    if (cw >= 0) juntarFileira(cw);
    embaralhar(0);
  } else if (fonte == PROTETOR_LISTA) {
    juntarLista();
    embaralhar(0);
  } else {
    juntarHome();
    embaralhar(0);
  }
  // An empty choice (nothing saved yet) falls back to the Home rows rather
  // than a black screen.
  if (!n) { juntarHome(); embaralhar(0); }
  // No catalog at all (first start offline, or the preview): the Home's own
  // bundled backdrops, without names.
  if (!n && cat_n() == 0) {
    const char *a;
    for (i = 0; n < PROT_MAX && (a = home_arte(i)) != NULL; i++) {
      memset(&lista[n], 0, sizeof lista[n]);
      snprintf(lista[n].arte, sizeof lista[n].arte, "%s", a);
      n++;
    }
    embaralhar(0);
  }
  for (i = 0; i < n; i++) sortear(&lista[i]);
  printf("[protetor] %d imagens (fonte %d, %d min, %d s cada)\n", n, fonte,
         ajustes_protetor_minutos(), ajustes_protetor_troca_s());
  fflush(stdout);
}

static void ligar(Uint32 agora, int peloAjuste) {
  if (ativo) return;
  ativo = 1;
  forcado = peloAjuste;
  ligouEm = agora;
  montar();
  atual = n ? 0 : -1;
  anterior = -1;
  desdeAtual = 0;
  esperaDesde = 0;
  trocaPedida = 0;
  inicioAtual = inicioAnterior = 0.0;
  relX = 0.5f; relY = 0.5f; relAlfa = 1.0f; relMudando = 0;
  lerHora();
  // A background trailer (hero, poster, title page) ends here; their own
  // "ready" checks read protetor_ativo and do not start another.
  if (trailer_aberto() && !trailer_cheia()) trailer_fechar();
  printf("[protetor] ligou (%s)\n", peloAjuste ? "pelos ajustes" : "ocioso");
  fflush(stdout);
}

static void desligar(Uint32 agora) {
  if (!ativo) return;
  ativo = 0;
  forcado = 0;
  ultimaAtividade = agora;
  printf("[protetor] desligou\n");
  fflush(stdout);
}

void protetor_mostrar(void) { ligar(SDL_GetTicks(), 1); }

int protetor_evento(const SDL_Event *e) {
  Uint32 agora = SDL_GetTicks();
  int entrada;
  if (!e) return 0;
  entrada = e->type == SDL_KEYDOWN || e->type == SDL_KEYUP ||
            e->type == SDL_MOUSEMOTION || e->type == SDL_MOUSEBUTTONDOWN ||
            e->type == SDL_MOUSEBUTTONUP || e->type == SDL_MOUSEWHEEL ||
            e->type == SDL_CONTROLLERBUTTONDOWN || e->type == SDL_JOYBUTTONDOWN ||
            e->type == SDL_TEXTINPUT;
  if (!entrada) return 0;
  if (!ativo) { ultimaAtividade = agora; return 0; }
  // Just opened from Settings: the OK that asked is still in flight.
  if (agora - ligouEm < PROT_SURDO_MS) return 1;
  if (e->type == SDL_KEYDOWN) {
    SDL_Keycode k = e->key.keysym.sym;
    if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && atual >= 0 && atual < n &&
        lista[atual].imdb[0] && alfa > 0.5f)
      snprintf(pedidoAbrir, sizeof pedidoAbrir, "%s", lista[atual].imdb);
    desligar(agora);
    return 1;
  }
  if (e->type == SDL_MOUSEBUTTONDOWN || e->type == SDL_MOUSEWHEEL) { desligar(agora); return 1; }
  if (e->type == SDL_MOUSEMOTION) {
    // The Magic Remote reports tiny jitters while lying still; a real move wakes.
    int d = abs(e->motion.xrel) + abs(e->motion.yrel);
    if (d >= 6) desligar(agora);
    return 1;
  }
  return 1;   // key ups and the rest: swallowed while it is up
}

void protetor_atualizar(float dt, Uint32 agora, int bloqueado) {
  int min = ajustes_protetor_minutos();
  int trocaMs = ajustes_protetor_troca_s() * 1000;
  if (bloqueado) {
    ultimaAtividade = agora;   // the idle time counts from when playback ends
    if (ativo) desligar(agora);
  } else if (!ativo && min > 0 && agora - ultimaAtividade >= (Uint32)min * 60000u) {
    ligar(agora, 0);
  }
  // Turned off in Settings while it was up from idle
  if (ativo && !forcado && min <= 0) desligar(agora);

  alfa = anim_mola(alfa, ativo ? 1.0f : 0.0f, dt, ativo ? 2.2f : 14.0f);
  if (!ativo && alfa < 0.004f) { alfa = 0.0f; return; }
  if (!ativo) return;

  if (n > 0 && atual >= 0) {
    Slide *s = &lista[atual];
    GLuint t = tex_obter_hero(s->arte);
    if (!t) {
      // The first picture, or one that failed: try the next.
      if (!esperaDesde) esperaDesde = agora;
      if (tex_falhou(s->arte) || (desdeAtual == 0 && agora - esperaDesde > PROT_PACIENCIA_MS)) {
        if (n > 1) { atual = (atual + 1) % n; esperaDesde = agora; }
      }
      // Nothing arrived at all (offline?): the wandering clock on black
      // instead of a still clock on black.
      if (!desdeAtual && agora - ligouEm > 3u * PROT_PACIENCIA_MS) {
        printf("[protetor] nenhuma imagem chegou; so o relogio\n");
        fflush(stdout);
        n = 0; atual = -1;
      }
    } else if (!desdeAtual) {
      desdeAtual = agora;
      inicioAtual = relogioMs();
      esperaDesde = 0;
    }
    if (desdeAtual && n > 1) {
      int prox = (atual + 1) % n;
      Slide *p = &lista[prox];
      // preload the next one halfway through this one
      if (agora - desdeAtual >= (Uint32)trocaMs / 2) {
        GLuint tp = tex_obter_hero(p->arte);
        if (agora - desdeAtual >= (Uint32)trocaMs) {
          if (!trocaPedida) trocaPedida = agora;
          if (tp) {
            anterior = atual;
            atual = prox;
            desdeAtual = agora;
            inicioAnterior = inicioAtual;
            inicioAtual = relogioMs();
            trocaPedida = 0;
          } else if (tex_falhou(p->arte) || agora - trocaPedida > PROT_PACIENCIA_MS) {
            // skip the one that does not come; keep showing this one
            // (failed for good: dropped; just slow: moved to the end of the line)
            Slide tmp = lista[prox];
            int k, falhou = tex_falhou(tmp.arte);
            for (k = prox; k + 1 < n; k++) lista[k] = lista[k + 1];
            lista[n - 1] = tmp;
            if (prox < atual) atual--;
            if (anterior == prox) anterior = -1;
            else if (anterior > prox) anterior--;
            if (falhou) n--;
            if (atual >= n) atual = 0;
            trocaPedida = agora;
          }
        }
      }
    }
  }
  // THE CLOCK MOVES once a minute (OLED), in both modes: fade out, jump,
  // fade in. Never a slow slide: text crawling by fractions of a pixel
  // shimmers, and two clocks crossfading read as a double image.
  {
    // It moves when the minute turns, the moment its digits change anyway;
    // the new time appears in the new place (the text is frozen meanwhile).
    if (!relMudando && minutoAtual() != relMinuto) relMudando = 1;
    if (relMudando) {
      relAlfa -= dt * 3.0f;
      if (relAlfa <= 0.0f) {
        relAlfa = 0.0f;
        relX = aleat(0.25f, 0.75f);
        relY = aleat(0.25f, 0.75f);
        relMudando = 0;
        lerHora();
      }
    } else if (relAlfa < 1.0f) {
      relAlfa += dt * 2.0f;
      if (relAlfa > 1.0f) relAlfa = 1.0f;
    }
  }
}

// --- drawing -------------------------------------------------------------------

static int desenharSlide(const Slide *s, double inicio, double agoraMs, int trocaMs, float a) {
  GLuint t;
  float kb[6], p;
  GfxRect r;
  if (a <= 0.004f || inicio <= 0.0) return 0;
  t = tex_obter_hero(s->arte);
  if (!t) return 0;
  if (ajustes_animacoes_reduzidas()) {
    kb[0] = kb[1] = 1.0f; kb[2] = kb[3] = kb[4] = kb[5] = 0.0f;
  } else {
    kb[0] = s->z0; kb[1] = s->z1; kb[2] = s->px0; kb[3] = s->px1;
    kb[4] = s->py0; kb[5] = s->py1;
  }
  p = protetor_kb_passo(agoraMs - inicio, trocaMs);
  protetor_kb_rect(kb, p, tex_aspecto(s->arte), &r.x, &r.y, &r.w, &r.h);
#ifdef NV_PROTETOR_RASTRO
  printf("[kb] %.3f %s %.4f %.4f %.4f %.4f %.3f\n", agoraMs, s->arte, r.x, r.y, r.w, r.h, a);
#endif
  gfx_tex_aspect_atual = 0.0f;
  gfx_rect(r, t, GFX_SNAP, 0, 0.0f, 0.0f, 0.0f, 0, 0, 0, a);
  return 1;
}

static const char *SEMANA_EN[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
static const char *MES_EN[] = { "January", "February", "March", "April", "May", "June", "July",
                                "August", "September", "October", "November", "December" };
static const char *SEMANA_PT[] = { "domingo", "segunda-feira", "terça-feira", "quarta-feira",
                                   "quinta-feira", "sexta-feira", "sábado" };
static const char *MES_PT[] = { "janeiro", "fevereiro", "março", "abril", "maio", "junho", "julho",
                                "agosto", "setembro", "outubro", "novembro", "dezembro" };

// European order: "Sunday 6 December" / "domingo, 6 de dezembro"; 24-hour clock.
static void horaData(char *hora, size_t nh, char *data, size_t nd) {
  time_t t = time(NULL);
  struct tm lt;
  localtime_r(&t, &lt);
  strftime(hora, nh, "%H:%M", &lt);
  if (ajustes_idioma_ingles())
    snprintf(data, nd, "%s %d %s", SEMANA_EN[lt.tm_wday % 7], lt.tm_mday, MES_EN[lt.tm_mon % 12]);
  else
    snprintf(data, nd, "%s, %d de %s", SEMANA_PT[lt.tm_wday % 7], lt.tm_mday, MES_PT[lt.tm_mon % 12]);
}

static int minutoAtual(void) {
  time_t t = time(NULL);
  struct tm lt;
  localtime_r(&t, &lt);
  return lt.tm_yday * 1440 + lt.tm_hour * 60 + lt.tm_min;
}

static void lerHora(void) {
  horaData(relHora, sizeof relHora, relData, sizeof relData);
  relMinuto = minutoAtual();
}

static void desenharRelogio(float xDir, float yBase, float a, int alinharCentro) {
  int modo = ajustes_protetor_relogio();
  TxtLinha lh, ld;
  float x;
  if (modo == PROTETOR_RELOGIO_NAO || a <= 0.004f || !relHora[0]) return;
  lh = txt_linha(TXT_TITULO1, relHora, 255, 255, 255, 255);
  if (modo == PROTETOR_RELOGIO_DATA) {
    ld = txt_linha(TXT_CALLOUT, relData, 236, 238, 244, 255);
    x = roundf(alinharCentro ? xDir - ld.w * 0.5f : xDir - ld.w);
    txt_desenhar_alpha(ld, x, yBase - ld.h, a * 0.86f);
    yBase -= ld.h + 2.0f;
  }
  x = roundf(alinharCentro ? xDir - lh.w * 0.5f : xDir - lh.w);
  txt_desenhar_alpha(lh, x, yBase - lh.h, a);
}

// Title block of one picture, at whole pixels (text sampled at fractional
// positions softens and shimmers).
static void desenharInfo(const Slide *s, float ta) {
  float xb = roundf(96.0f + s->dx), y = roundf(NV_TELA_H - 84.0f + s->dy);
  if (!ajustes_protetor_info() || ta <= 0.004f) return;
  if (s->meta[0]) {
    TxtLinha lm = txt_linha(TXT_HERO_META, s->meta, 226, 228, 234, 255);
    y -= lm.h;
    txt_desenhar_alpha(lm, xb, y, ta * 0.9f);
    y -= 14.0f;
  }
  { GLuint lg = s->logo[0] ? tex_obter_larg_qualquer(s->logo, 560.0f) : 0;
    if (lg) {
      float ar = tex_aspecto(s->logo), lw = 460.0f, lhh;
      if (ar <= 0.0f) ar = 3.0f;
      lhh = lw / ar;
      if (lhh > 130.0f) { lhh = 130.0f; lw = lhh * ar; }
      y -= roundf(lhh);
      gfx_rect((GfxRect){ xb, y, roundf(lw), roundf(lhh) }, lg,
               tex_marca_escura(s->logo) ? GFX_MARCA : GFX_TEXTO,
               0, 0, 0, 0, 1, 1, 1, ta);
    } else if (s->titulo[0]) {
      TxtLinha lt = txt_linha_corta(TXT_TITULO2, s->titulo, 255, 255, 255, 255, 1000.0f);
      y -= lt.h;
      txt_desenhar_alpha(lt, xb, y, ta);
    } }
}

void protetor_desenhar(Uint32 agora) {
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  int trocaMs = ajustes_protetor_troca_s() * 1000;
  float a = alfa;
  double ms = relogioMs();
  (void)agora;
  if (a <= 0.004f) return;

  if (n > 0 && atual >= 0 && atual < n) {
    const Slide *s = &lista[atual];
    const Slide *ant = anterior >= 0 && anterior < n ? &lista[anterior] : NULL;
    float f = inicioAtual > 0.0 ? (float)((ms - inicioAtual) / PROTETOR_FADE_MS) : 0.0f;
    int cobre;
    if (f < 0.0f) f = 0.0f;
    if (f > 1.0f) f = 1.0f;
    f = f * f * (3.0f - 2.0f * f);   // crossfade, not motion: eased is right here
    // The black base only where no opaque picture covers the screen: once
    // one does, it would be a full-screen layer drawn for nothing.
    cobre = a >= 0.995f && tex_obter_hero(s->arte) &&
            (f >= 1.0f || (ant && tex_obter_hero(ant->arte)));
    if (!cobre) gfx_cor(tela, 0, 0.0f, 0.0f, 0.0f, a);
    if (ant && f < 1.0f) desenharSlide(ant, inicioAnterior, ms, trocaMs, a);
    desenharSlide(s, inicioAtual, ms, trocaMs, a * f);

    // Legibility: a soft dark ramp at the bottom, where the text sits.
    { GfxRect baixo = { 0, NV_TELA_H * 0.45f, NV_TELA_W, NV_TELA_H * 0.55f };
      gfx_rect(baixo, 0, GFX_VEU_BAIXO, 0, 0, 0, 0, 0, 0, 0, 0.82f * a); }

    // Each picture's name crossfades with it, each in its own place.
    if (ant && f < 1.0f) desenharInfo(ant, a * (1.0f - f));
    desenharInfo(s, a * f);
    desenharRelogio(roundf(NV_TELA_W - 96.0f + (relX - 0.5f) * 120.0f),
                    roundf(NV_TELA_H - 84.0f + (relY - 0.5f) * 60.0f), a * relAlfa, 0);
  } else {
    // Clock only, on black, wandering.
    gfx_cor(tela, 0, 0.0f, 0.0f, 0.0f, a);
    desenharRelogio(roundf(NV_TELA_W * relX), roundf(NV_TELA_H * relY + 60.0f), a * relAlfa, 1);
  }
}
