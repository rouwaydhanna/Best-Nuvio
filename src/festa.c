// Watch party follower. See festa.h for why it polls.
#include "festa.h"
#include "js.h"
#include "jsw.h"
#ifndef FESTA_SO_NUCLEO
#include "sessao.h"
#include "dados.h"
#include "perfis.h"
#endif
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define FESTA_COD_N      6
#define SEEK_LIMITE_MS   1500
#define PAUSADO_TOL_MS   500

// ---------------------------------------------------------------- pure rules
int festa_normalizar(const char *in, char *dst, unsigned tam) {
  unsigned n = 0;
  if (!tam) return 0;
  for (; in && *in; in++) {
    char c = *in;
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    if (!strchr(FESTA_ALFABETO, c) || !c) continue;
    if (n + 1 < tam) dst[n++] = c;
  }
  dst[n] = 0;
  return n == FESTA_COD_N;
}

long long festa_posicao_esperada(const FestaPlay *p, long long agoraMs, long long durMs) {
  long long pos;
  if (p->pausado) pos = p->posMs;
  else {
    long long dt = agoraMs - p->at;
    if (dt < 0) dt = 0;
    pos = p->posMs + (long long)((double)dt * (p->rate > 0 ? p->rate : 1.0));
  }
  if (pos < 0) pos = 0;
  if (durMs > 0 && pos > durMs) pos = durMs;
  return pos;
}

int festa_precisa_buscar(long long localMs, long long esperadoMs, int pausado) {
  long long d = localMs - esperadoMs;
  if (d < 0) d = -d;
  return d > (pausado ? PAUSADO_TOL_MS : SEEK_LIMITE_MS);
}

static int lerBool(const char *ini, const char *chave) {
  char b[8];
  return js_bruto(ini, NULL, chave, b, sizeof b) && !strncmp(b, "true", 4);
}

int festa_ler_snapshot(const char *json, FestaSnap *s) {
  static char party[16384], media[8192], play[1024];
  memset(s, 0, sizeof *s);
  if (!json) return 0;
  while (*json == ' ' || *json == '\n' || *json == '\r' || *json == '\t') json++;
  js_texto_raiz(json, "error", s->erro, sizeof s->erro);
  js_texto_raiz(json, "member_id", s->membro, sizeof s->membro);
  s->servidorMs = (long long)js_num(json, NULL, "server_time_ms", 0);
  { const char *m = js_array(json, NULL, "members");
    for (; m; m = js_prox(js_fim(m))) if (*m == '{') s->membros++; }
  if (!js_bruto(json, NULL, "party", party, sizeof party) || party[0] != '{')
    return 1;
  js_texto_raiz_em(party, NULL, "id", s->id, sizeof s->id);
  js_texto_raiz_em(party, NULL, "code", s->codigo, sizeof s->codigo);
  if (js_bruto(party, NULL, "media", media, sizeof media) && media[0] == '{') {
    FestaMidia *md = &s->midia;
    js_texto_raiz_em(media, NULL, "meta_id", md->metaId, sizeof md->metaId);
    js_texto_raiz_em(media, NULL, "meta_type", md->metaTipo, sizeof md->metaTipo);
    js_texto_raiz_em(media, NULL, "title", md->titulo, sizeof md->titulo);
    md->temporada = (int)js_num(media, NULL, "season", 0);
    md->episodio  = (int)js_num(media, NULL, "episode", 0);
    s->temMidia = md->metaId[0] != 0;
  }
  if (js_bruto(party, NULL, "playback", play, sizeof play) && play[0] == '{') {
    FestaPlay *p = &s->play;
    p->seq   = (long long)js_num(play, NULL, "seq", -1);
    p->posMs = (long long)js_num(play, NULL, "position_ms", -1);
    p->at    = (long long)js_num(play, NULL, "at", -1);
    p->rate  = js_num(play, NULL, "rate", 1);
    if (p->rate <= 0) p->rate = 1;
    p->pausado = lerBool(play, "paused") || lerBool(play, "waiting");
    p->valido = p->seq >= 0 && p->posMs >= 0 && p->at > 0;
  }
  return 1;
}

const char *festa_erro_texto(const char *c) {
  if (!c || !c[0]) return "";
  if (!strcmp(c, "party_not_found")) return "Sala não encontrada";
  if (!strcmp(c, "party_full"))      return "A sala está cheia";
  if (!strcmp(c, "removed") || !strcmp(c, "not_member")) return "Você saiu da sala";
  if (!strcmp(c, "party_ended"))     return "A sala foi encerrada";
  if (!strcmp(c, "rate_limited"))    return "Muitas tentativas, espere um pouco";
  if (!strcmp(c, "unavailable"))     return "Assistir junto indisponível";
  if (!strcmp(c, "login"))           return "Entre na sua conta primeiro";
  if (!strcmp(c, "codigo"))          return "Código precisa de 6 letras ou números";
  return "Sem conexão com a sala";
}

#ifndef FESTA_SO_NUCLEO
// ---------------------------------------------------------------- state
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static FestaEstado estado;
static unsigned    geracao;       // bumps on every join/leave: old threads stop
static char        codigo[16], codigoFmt[16], erroCod[32], festaId[64];
static int         membros;
static FestaMidia  midia;
static int         temMidia;
static unsigned    versaoMidia;
static char        chaveMidia[128];
static FestaPlay   playback;
static long long   offsetMs;      // server - local
static long long   melhorRtt = -1;

static long long agoraLocal(void) {
  struct timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

// Offset sample from one round trip: the server read its clock somewhere in
// the middle. The sample with the shortest trip is the most precise one; a
// slightly worse one is still taken so a drifting TV clock is followed.
static void amostraRelogio(long long servidor, long long t0, long long t1) {
  long long rtt = t1 - t0;
  if (servidor <= 0 || rtt < 0) return;
  pthread_mutex_lock(&mu);
  if (melhorRtt < 0 || rtt <= melhorRtt + 40) {
    offsetMs = servidor - (t0 + rtt / 2);
    if (melhorRtt < 0 || rtt < melhorRtt) melhorRtt = rtt;
  }
  pthread_mutex_unlock(&mu);
}

long long festa_agora_servidor(void) {
  long long o;
  pthread_mutex_lock(&mu); o = offsetMs; pthread_mutex_unlock(&mu);
  return agoraLocal() + o;
}

static int vivo(unsigned g) {
  int v;
  pthread_mutex_lock(&mu); v = g == geracao; pthread_mutex_unlock(&mu);
  return v;
}

static void falhar(unsigned g, const char *cod) {
  pthread_mutex_lock(&mu);
  if (g == geracao) {
    estado = FESTA_ERRO;
    snprintf(erroCod, sizeof erroCod, "%s", cod);
    codigoFmt[0] = 0; temMidia = 0; playback.valido = 0;
  }
  pthread_mutex_unlock(&mu);
}

static void aplicar(unsigned g, const FestaSnap *s) {
  char chave[128];
  pthread_mutex_lock(&mu);
  if (g != geracao) { pthread_mutex_unlock(&mu); return; }
  estado = FESTA_DENTRO;
  erroCod[0] = 0;
  if (s->id[0]) snprintf(festaId, sizeof festaId, "%s", s->id);
  if (s->codigo[0] && strlen(s->codigo) == FESTA_COD_N)
    snprintf(codigoFmt, sizeof codigoFmt, "%.3s %.3s", s->codigo, s->codigo + 3);
  if (s->membros) membros = s->membros;
  if (s->temMidia) {
    snprintf(chave, sizeof chave, "%s|%d|%d", s->midia.metaId,
             s->midia.temporada, s->midia.episodio);
    if (!temMidia || strcmp(chave, chaveMidia)) {
      snprintf(chaveMidia, sizeof chaveMidia, "%s", chave);
      versaoMidia++;
    }
    midia = s->midia; temMidia = 1;
  }
  // An older write never replaces a newer one (PartySync.isNewer).
  if (s->play.valido && (!playback.valido || s->play.seq >= playback.seq))
    playback = s->play;
  pthread_mutex_unlock(&mu);
}

static void dormir(unsigned g, int ms) {
  for (; ms > 0 && vivo(g); ms -= 100) usleep(100 * 1000);
}

static char *rpc(const char *f, const char *corpo, int *st, long long *t0, long long *t1) {
  char *r;
  *t0 = agoraLocal();
  r = sessao_rpc(f, corpo, st);
  *t1 = agoraLocal();
  return r;
}

typedef struct { unsigned g; char cod[16]; } Pedido;

static char *corpoEntrar(const char *cod, int comPerfil) {
  Jsw w; char *out; const ContaPerfil *pf = perfis_item_ativo();
  jsw_iniciar(&w);
  jsw_obj_ini(&w);
  jsw_cs(&w, "p_code", cod);
  jsw_cs(&w, "p_device_id", dados_cliente_id());
  jsw_cs(&w, "p_display_name", pf && pf->nome[0] ? pf->nome : "TV");
  jsw_chave(&w, "p_avatar_url");
  if (pf && pf->avatarUrl[0]) jsw_str(&w, pf->avatarUrl); else jsw_nulo(&w);
  jsw_chave(&w, "p_avatar_color");
  if (pf && pf->corHex[0]) jsw_str(&w, pf->corHex); else jsw_nulo(&w);
  if (comPerfil) jsw_ci(&w, "p_profile_index", perfis_ativo());
  jsw_obj_fim(&w);
  out = jsw_texto_final(&w) ? strdup(jsw_texto_final(&w)) : NULL;
  jsw_livre(&w);
  return out;
}

static void *rodar(void *arg) {
  Pedido *pd = arg;
  unsigned g = pd->g;
  int st = 0, i;
  long long t0, t1;
  FestaSnap s;
  char *r = NULL, *corpo;

  // Join. The profile index is newer on the server; like the web client,
  // retry without it when the server refuses the extra argument.
  corpo = corpoEntrar(pd->cod, 1);
  if (corpo) r = rpc("watch_party_join", corpo, &st, &t0, &t1);
  free(corpo);
  if (!r || st >= 400) {
    free(r); r = NULL;
    corpo = corpoEntrar(pd->cod, 0);
    if (corpo) r = rpc("watch_party_join", corpo, &st, &t0, &t1);
    free(corpo);
  }
  free(pd);
  if (!r || st >= 400 || !festa_ler_snapshot(r, &s)) {
    printf("festa: entrar falhou (status %d)\n", st);
    free(r); falhar(g, "rede"); return NULL;
  }
  free(r);
  if (s.erro[0] || !s.id[0]) { falhar(g, s.erro[0] ? s.erro : "party_not_found"); return NULL; }
  amostraRelogio(s.servidorMs, t0, t1);
  aplicar(g, &s);
  printf("festa: entrou na sala %s (%d membros)\n", s.codigo, s.membros);

  // A few clock samples up front, like refineClock in the web client.
  for (i = 0; i < 4 && vivo(g); i++) {
    r = rpc("watch_party_clock", "{}", &st, &t0, &t1);
    if (r && st < 400) amostraRelogio((long long)atof(r), t0, t1);
    free(r);
    usleep(300 * 1000);
  }

  while (vivo(g)) {
    char corpoHb[200];
    int espera = 2500;
    snprintf(corpoHb, sizeof corpoHb, "{\"p_party_id\":\"%s\",\"p_device_id\":\"%s\"}",
             s.id, dados_cliente_id());
    r = rpc("watch_party_heartbeat", corpoHb, &st, &t0, &t1);
    if (r && st < 400 && festa_ler_snapshot(r, &s)) {
      FestaSnap lido = s;
      if (lido.erro[0] && strcmp(lido.erro, "rate_limited")) {
        free(r); falhar(g, lido.erro); return NULL;
      }
      if (!strcmp(lido.erro, "rate_limited")) espera = 10000;
      else {
        amostraRelogio(lido.servidorMs, t0, t1);
        aplicar(g, &lido);
      }
      // keep the id for the next call even if the snapshot came without it
      if (!s.id[0]) snprintf(s.id, sizeof s.id, "%s", festaId);
    } else {
      espera = 6000;   // network hiccup: keep trying, the party may still be on
      if (!s.id[0]) snprintf(s.id, sizeof s.id, "%s", festaId);
    }
    free(r);
    dormir(g, espera);
  }
  return NULL;
}

static void *rodarSaida(void *arg) {
  char *corpo = arg;
  int st = 0;
  char *r = sessao_rpc("watch_party_leave", corpo, &st);
  printf("festa: saiu (status %d)\n", st);
  free(r); free(corpo);
  return NULL;
}

void festa_entrar(const char *cod) {
  pthread_t t;
  Pedido *pd;
  char n[16];
  if (!festa_normalizar(cod, n, sizeof n)) {
    pthread_mutex_lock(&mu);
    estado = FESTA_ERRO; snprintf(erroCod, sizeof erroCod, "codigo");
    pthread_mutex_unlock(&mu);
    return;
  }
  if (festa_estado() == FESTA_DENTRO) festa_sair();
  if (!sessao_logada()) {
    pthread_mutex_lock(&mu);
    estado = FESTA_ERRO; snprintf(erroCod, sizeof erroCod, "login");
    pthread_mutex_unlock(&mu);
    return;
  }
  pd = calloc(1, sizeof *pd);
  if (!pd) return;
  pthread_mutex_lock(&mu);
  pd->g = ++geracao;
  estado = FESTA_ENTRANDO;
  erroCod[0] = codigoFmt[0] = festaId[0] = 0;
  snprintf(codigo, sizeof codigo, "%s", n);
  snprintf(pd->cod, sizeof pd->cod, "%s", n);
  temMidia = 0; playback.valido = 0; membros = 0; melhorRtt = -1;
  pthread_mutex_unlock(&mu);
  if (pthread_create(&t, NULL, rodar, pd)) { free(pd); falhar(geracao, "rede"); return; }
  pthread_detach(t);
}

void festa_sair(void) {
  char *corpo = NULL;
  pthread_t t;
  pthread_mutex_lock(&mu);
  geracao++;
  if (estado == FESTA_DENTRO && festaId[0]) {
    corpo = malloc(200);
    if (corpo) snprintf(corpo, 200, "{\"p_party_id\":\"%s\",\"p_device_id\":\"%s\"}",
                        festaId, dados_cliente_id());
  }
  estado = FESTA_FORA;
  erroCod[0] = codigoFmt[0] = festaId[0] = 0;
  temMidia = 0; playback.valido = 0; membros = 0;
  pthread_mutex_unlock(&mu);
  if (corpo) {
    if (pthread_create(&t, NULL, rodarSaida, corpo)) free(corpo);
    else pthread_detach(t);
  }
}

FestaEstado festa_estado(void) {
  FestaEstado e;
  pthread_mutex_lock(&mu); e = estado; pthread_mutex_unlock(&mu);
  return e;
}
const char *festa_codigo(void) {
  static char b[16];
  pthread_mutex_lock(&mu); snprintf(b, sizeof b, "%s", codigoFmt); pthread_mutex_unlock(&mu);
  return b;
}
int festa_membros(void) {
  int n;
  pthread_mutex_lock(&mu); n = membros; pthread_mutex_unlock(&mu);
  return n;
}
const char *festa_erro(void) {
  const char *t;
  pthread_mutex_lock(&mu);
  t = estado == FESTA_ERRO ? festa_erro_texto(erroCod) : "";
  pthread_mutex_unlock(&mu);
  return t;
}
int festa_midia(FestaMidia *m, unsigned *versao) {
  int t;
  pthread_mutex_lock(&mu);
  t = estado == FESTA_DENTRO && temMidia;
  if (t && m) *m = midia;
  if (versao) *versao = versaoMidia;
  pthread_mutex_unlock(&mu);
  return t;
}
int festa_playback(FestaPlay *p) {
  int t;
  pthread_mutex_lock(&mu);
  t = estado == FESTA_DENTRO && playback.valido;
  if (t) *p = playback;
  pthread_mutex_unlock(&mu);
  return t;
}
#endif
