// Recommendations between friends — see the long note in recomenda.h for why
// the service is our own and why "realtime" here is polling.
//
// WHAT THIS FILE KEEPS ON DISK, and why not just the id: `recomendacoes.txt`
// carries title, poster, who sent it and the phrase. The Social tab needs to
// draw on the FIRST frame of startup, before there is a catalog and before the
// network answers — exactly the reason salvos.c stores title and poster
// instead of a list of bare ids (see the note in salvos.h). The cursor and the
// ETag stay in `recomendacoes-cursor.txt`: without persisting the ETag, the
// first poll after each startup would download the whole list just to find out
// that nothing changed.
//
// WHAT IT DOESN'T KEEP: token. The identity is built on each cycle from
// trakt.c or from sessao.c and goes only in the request header.
#include "imdbep.h"
#include "recomenda.h"
#include "dados.h"
#include "rede.h"
#include "js.h"
#include "trakt.h"
#include "sessao.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "anim.h"
#include "layout.h"
#include "idioma.h"
#include "ajustes.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// EMPTY IS THE DEFAULT, and not an oversight: tools/env.sh only emits
// -DNV_REC_URL when NUVIO_REC_URL exists in local.properties, and the owner
// publishes builds without it. See recomenda_ativo().
#ifndef NV_REC_URL
#define NV_REC_URL ""
#endif

#define REC_ARQ        "recomendacoes.txt"
#define REC_ARQ_CURSOR "recomendacoes-cursor.txt"
#define REC_ARQ_CARTAO "recomendacoes-cartao.txt"
// Who I am to the service: stable id and pairing code. Separate from the other
// two because it has another lifetime — the list and the cursor change on every
// cycle, this changes once in the account's life.
#define REC_ARQ_EU     "recomendacoes-eu.txt"
// THE ANSWER ABOUT APPEARING TO OTHERS, in its OWN file and not in a column of
// `recomendacoes-eu.txt`. The two have the same lifetime, but not the same
// owner: `eu` is returned by the server and rewritten on every startup, this
// is a choice of the PERSON and only they write it. One more field in the
// server's file would be one line of code less and one more chance for their
// answer to be overwritten by a network response.
#define REC_ARQ_APARECER "recomendacoes-aparecer.txt"

#define REC_INTERVALO_MS  60000u   // polling with the app open
#define REC_ESPERA_MS      2000u   // no identity yet: try again soon
#define REC_CONTATOS_MS  600000u   // the contact list changes slowly
#define REC_TEMPO_REDE       12    // segundos por requisicao

// Opening card, with the same feel as atualizacao.c's.
// WIDE AND WITH THE SMALLER POSTER, and the measure came out of the first
// capture: with 1120 width and a 260 poster, the text column was left with 704px
// and "Um Sonho de Liberdade" (The Shawshank Redemption) came out cut to "Um
// Sonho de...". The title is the only piece of data the person needs to read
// from here — if it doesn't fit, the card is no use.
#define RC_W        1280.0f
#define RC_H         470.0f
#define RC_X        ((NV_TELA_W - RC_W) * 0.5f)
#define RC_Y        ((NV_TELA_H - RC_H) * 0.5f)
#define RC_PAD        56.0f
#define RC_POSTER_W  220.0f
#define RC_POSTER_H  330.0f
#define RC_ABRIR_MS  280.0f
#define RC_FECHAR_MS 160.0f
// Disc for the sender's photo, on the card. 56 is the smallest where the
// INITIAL still reads at 3 m — the same calculation that PS_AV_MIN does in
// perfilsel.c, except that there the disc is the whole screen and here it
// shares the row with the name.
#define RC_AVATAR     56.0f
#define RC_AVATAR_GAP 18.0f

// REC_SELO_H and REC_SELO_GAP live in recomenda.h: whoever draws needs them
// to position the row of badges.
// The yellow IMDb mark, in the same proportion as detail.c's badge (60x30)
// reduced to fit the panel's 568px column. The measures live in
// recomenda.h — see the comment there.

// The ready-made templates. The FINAL TEXT goes through i18n at drawing time,
// like everything else; what travels to the server is the INDEX, not the
// phrase — that way the same recommendation arrives in Portuguese on one TV
// and in English on the other.
static const char *MODELOS[REC_MODELOS] = {
  "Assiste isso hoje",
  "Melhor do ano",
  "Confia em mim",
  "Você vai chorar",
  "Dá pra ver junto?",
  "Terminei, sua vez"
};

// --- ESTADO, TODO ATRAS DO MUTEX ---------------------------------------------
static SDL_mutex *mtx;
static SDL_Thread *fio;
static int fioLigado, fioParar;

static RecItem    itens[REC_MAX];
static int        nItens;
static RecContato contatos[REC_CONTATOS_MAX];
static int        nContatos;
static long long  cursor;
static char       etagRec[96];
static int        registrado;
static char       meuId[96];
static char       meuCodigo[16];

// APPEARING TO OTHER PEOPLE. `aparecer` is one of the three REC_APARECER_*;
// `aparecerPendente` is -1 when there is nothing to tell the server, or 0/1 to
// send. They are two fields and not one because "their answer" and "what is
// left to notify" have different lifetimes: the answer is final on disk the
// instant they press OK, the notice can take three network cycles.
static int aparecer;
static int aparecerPendente = -1;

static RecSugestao sugestoes[REC_SUGESTOES_MAX];
static int         nSugestoes;
// One at a time, like `removerId` and for the same reason: it is always an OK
// on a screen that waits for the answer.
static char        sugAdicionar[96];
// Asks for the suggestions list out of schedule (when opening the Social tab).
// Otherwise it follows the contacts' clock — see REC_CONTATOS_MS.
static int         pedirSugestoes;

// CONTACT REQUESTS. There are three and none is a queue: linking by code,
// removing someone and rescanning Trakt happen one at a time, triggered by an
// OK on a screen that waits for the answer. A vector here would be unused
// structure — the same calculation that the note on the send `fila` already
// makes.
static char vincCodigo[16];
static char vincNome[64];
static int  vincEstado;
static char removerId[96];
static int  pedirTrakt, traktEstado, traktAchados;

// Send queue: ONE at a time, on purpose. The flow is "I pick friend, I pick
// phrase, I confirm" — there is no way for the owner to trigger two before
// seeing the first one's result, and a real queue would be unused structure.
static struct {
  char imdb[24], tipo[8], titulo[160], poster[512], ano[16];
  char para[96], texto[72];
  int  modelo;
  int  nota;                  // hundredths, like CatItem's `nota`
  int  cheia;
} fila;
static int envioEstado;
// Ids to confirm as seen on the server. Fits an entire poll (the server
// returns at most 50 at a time).
static long long vistoFila[REC_MAX];
static int       nVistoFila;

static int      pedidoAgora;
static Uint32   proximoMs, contatosMs;

// GENERATION, incremented by recomenda_esquecer. A cycle that was already in
// the air when someone logged out would come back with the list of whoever left
// and WRITE it back to disk — erasing everything and seeing it reappear seconds
// later is the worst kind of defect, because whoever saw it can't reproduce it.
// The thread reads the generation before the request and throws the response
// away if it changed.
static unsigned geracao;

// Opening card (only the main thread touches this).
static int   cartaoAberto, cartaoMostrado;
static float cartaoEntrada;
static RecItem cartaoItem;
static char  pedido[24];
static int   temPedido;

int recomenda_ativo(void) { return NV_REC_URL[0] != 0; }
int recomenda_aberta(void) { return cartaoAberto; }

const char *recomenda_modelo(int i) {
  return (i >= 0 && i < REC_MODELOS) ? MODELOS[i] : NULL;
}

const char *recomenda_pediu_abrir(void) {
  if (!temPedido) return NULL;
  temPedido = 0;
  return pedido;
}

// --- FILE --------------------------------------------------------------------
//
// One line per recommendation, fields separated by TAB and the TITLE LAST —
// the same format and the same reason as salvos.c: TAB because a movie title
// has ";" and "|" and never a tab, and the last field doesn't need a separator
// after it. A field that is missing on reading becomes empty and the line stays
// valid, so that a future version with more columns doesn't invalidate the file
// of whoever already uses the app.
//
// v1: id criado visto modelo tipo ano de deNome imdb poster texto | titulo
// v2: ... os mesmos, mais NOTA e DEAVATAR                          | titulo
//
// THE NEW COLUMNS GO BEFORE THE TITLE because the title is the only field that
// can contain anything and so it is read as "the rest of the line".
//
// WHAT DECIDES THE VERSION IS THE TAB COUNT OF THE LINE ITSELF, and not the
// header "# nuvio recomendacoes vN". There are 11 tabs in v1 and 13 in v2,
// always — an empty field still spends its separator, and semTab guarantees no
// VALUE contains a tab. By the header, a file truncated at the first line (or
// copied without it) would be read with the wrong offset and the title would
// become the rating; by the count, each line explains itself. The header is
// still written as v2, for whoever opens the file with their eyes.
#define REC_TABS_V1 11
#define REC_TABS_V2 13

static int contaTabs(const char *s) {
  int n = 0;
  for (; *s; s++) if (*s == '\t') n++;
  return n;
}

// Strips TAB and line breaks from what came from the network. The server
// already limits size and free text to a-z0-9, but the display NAME comes from
// Trakt and Supabase without this cleaning — a name with a tab would split the
// line in two.
static void semTab(char *s) {
  for (; *s; s++) if (*s == '\t' || *s == '\n' || *s == '\r') *s = ' ';
}

static char *campo(char **p) {
  char *ini = *p, *t;
  if (!ini) return (char *)"";
  t = strchr(ini, '\t');
  if (t) { *t = 0; *p = t + 1; } else { *p = NULL; }
  return ini;
}

// Call with the mutex HELD.
static void gravar(void) {
  // 1400 AND NOT 1000 since v2: poster (512) + deAvatar (256) + title (160) +
  // de (96) + deNome (64) + the rest already pass 1100 bytes on a full line, and
  // with the old cap the last line would come out cut in the middle of a URL.
  size_t cap = (size_t)REC_MAX * 1400u + 64u;
  char *buf = (char *)malloc(cap);
  size_t k = 0;
  int i;
  if (!buf) return;
  k += (size_t)snprintf(buf + k, cap - k, "# nuvio recomendacoes v2\n");
  for (i = 0; i < nItens && k + 1 < cap; i++)
    k += (size_t)snprintf(buf + k, cap - k,
                          "%lld\t%lld\t%d\t%d\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t"
                          "%d\t%s\t%s\n",
                          itens[i].id, itens[i].criado, itens[i].visto,
                          itens[i].modelo, itens[i].tipo, itens[i].ano,
                          itens[i].de, itens[i].deNome, itens[i].imdb,
                          itens[i].poster, itens[i].texto,
                          itens[i].nota, itens[i].deAvatar, itens[i].titulo);
  dados_gravar(REC_ARQ, buf);
  free(buf);
}

// Call with the mutex HELD. The ETag goes along with the cursor because the two
// only make sense as a pair: an ETag stored with the wrong cursor asks for a
// 304 for a different question than the one that was asked.
static void gravarCursor(void) {
  char s[160];
  snprintf(s, sizeof s, "%lld\t%s\n", cursor, etagRec);
  dados_gravar(REC_ARQ_CURSOR, s);
}

// Call with the mutex HELD.
static void gravarEu(void) {
  char t[160];
  snprintf(t, sizeof t, "%s\t%s\n", meuId, meuCodigo);
  dados_gravar(REC_ARQ_EU, t);
}

// Call with the mutex HELD. `dados_gravar` and not `dados_gravar_leve`: this is
// an answer from the PERSON and not re-obtainable data. Losing the poster list
// costs a download; losing a "no" costs asking again someone who had already
// answered — and a consent question that reappears teaches people to answer
// without reading.
static void gravarAparecer(void) {
  char s[32];
  snprintf(s, sizeof s, "%d\n", aparecer);
  dados_gravar(REC_ARQ_APARECER, s);
}

void recomenda_iniciar(void) {
  char *b, *linha, *prox;
  if (!recomenda_ativo()) return;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  nItens = 0;
  b = dados_ler(REC_ARQ);
  for (linha = b; linha && *linha && nItens < REC_MAX; linha = prox) {
    char *p, *fim = strchr(linha, '\n');
    RecItem *r;
    int tabs;
    prox = fim ? fim + 1 : NULL;
    if (fim) *fim = 0;
    if (linha[0] == '#' || !linha[0]) continue;
    // BEFORE campo(), which swaps each TAB for a terminator.
    tabs = contaTabs(linha);
    p = linha;
    r = &itens[nItens];
    memset(r, 0, sizeof *r);
    r->id     = atoll(campo(&p));
    r->criado = atoll(campo(&p));
    r->visto  = atoi(campo(&p));
    r->modelo = atoi(campo(&p));
    snprintf(r->tipo,   sizeof r->tipo,   "%s", campo(&p));
    snprintf(r->ano,    sizeof r->ano,    "%s", campo(&p));
    snprintf(r->de,     sizeof r->de,     "%s", campo(&p));
    snprintf(r->deNome, sizeof r->deNome, "%s", campo(&p));
    snprintf(r->imdb,   sizeof r->imdb,   "%s", campo(&p));
    snprintf(r->poster, sizeof r->poster, "%s", campo(&p));
    snprintf(r->texto,  sizeof r->texto,  "%s", campo(&p));
    // v1 DOESN'T HAVE THESE TWO, and it is not a corrupted file: it is the cache
    // written by the version installed today on the owner's TV. Without this
    // detour, his title would be read as the rating and the list would open with
    // four rows without a name.
    if (tabs >= REC_TABS_V2) {
      r->nota = atoi(campo(&p));
      snprintf(r->deAvatar, sizeof r->deAvatar, "%s", campo(&p));
    }
    snprintf(r->titulo, sizeof r->titulo, "%s", p ? p : "");
    if (r->id <= 0 || strncmp(r->imdb, "tt", 2)) continue;   // linha inutil
    nItens++;
  }
  free(b);
  b = dados_ler(REC_ARQ_CURSOR);
  if (b) {
    char *p = b, *fimLinha = strchr(b, '\n');
    if (fimLinha) *fimLinha = 0;
    cursor = atoll(campo(&p));
    snprintf(etagRec, sizeof etagRec, "%s", p ? p : "");
    free(b);
  }
  // THE CODE COMES FROM DISK BEFORE THE NETWORK. `registrado` stays 0 on
  // purpose: the cycle still calls /v1/eu (it is what updates the person's
  // `visto` on the server). What this block avoids is the friends screen opening
  // with the code field blank for a second or two every time the TV turns on.
  b = dados_ler(REC_ARQ_EU);
  if (b) {
    char *p = b, *fimLinha = strchr(b, '\n');
    if (fimLinha) *fimLinha = 0;
    snprintf(meuId, sizeof meuId, "%s", campo(&p));
    snprintf(meuCodigo, sizeof meuCodigo, "%s", p ? p : "");
    free(b);
  }
  // THE ANSWER ABOUT APPEARING COMES FROM DISK AND NOT FROM THE NETWORK, and that
  // is why it is read here and not in the first cycle: the Social tab can open in
  // the first second, and a "not asked" state for lack of a server answer would
  // show the consent screen again to someone who already answered.
  aparecer = REC_APARECER_NAO_PERGUNTADO;
  b = dados_ler(REC_ARQ_APARECER);
  if (b) {
    int v = atoi(b);
    if (v == REC_APARECER_NAO || v == REC_APARECER_SIM) aparecer = v;
    free(b);
  }
  printf("[recomenda] %d na lista local, cursor %lld, aparecer %d\n",
         nItens, cursor, aparecer);
  fflush(stdout);
  SDL_UnlockMutex(mtx);
}

int recomenda_n(void) {
  int n;
  if (!recomenda_ativo() || !mtx) return 0;
  SDL_LockMutex(mtx); n = nItens; SDL_UnlockMutex(mtx);
  return n;
}

int recomenda_n_novas(void) {
  int i, n = 0;
  if (!recomenda_ativo() || !mtx) return 0;
  SDL_LockMutex(mtx);
  for (i = 0; i < nItens; i++) if (!itens[i].visto) n++;
  SDL_UnlockMutex(mtx);
  return n;
}

int recomenda_item(int i, RecItem *saida) {
  int ok = 0;
  if (!recomenda_ativo() || !mtx || !saida) return 0;
  SDL_LockMutex(mtx);
  if (i >= 0 && i < nItens) { *saida = itens[i]; ok = 1; }
  SDL_UnlockMutex(mtx);
  return ok;
}

int recomenda_contatos(RecContato *saida, int max) {
  int i, n;
  if (!recomenda_ativo() || !mtx || !saida || max < 1) return 0;
  SDL_LockMutex(mtx);
  n = nContatos < max ? nContatos : max;
  for (i = 0; i < n; i++) saida[i] = contatos[i];
  SDL_UnlockMutex(mtx);
  return n;
}

int recomenda_aparecer(void) {
  int v;
  // WITHOUT THE SERVICE THERE IS NO QUESTION. A package without NUVIO_REC_URL has
  // no Social tab, and returning "not asked" here would make the consent screen
  // exist in an app where it can't lead anywhere.
  if (!recomenda_ativo() || !mtx) return REC_APARECER_NAO;
  SDL_LockMutex(mtx); v = aparecer; SDL_UnlockMutex(mtx);
  return v;
}

void recomenda_responder_aparecer(int sim) {
  if (!recomenda_ativo()) return;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  aparecer = sim ? REC_APARECER_SIM : REC_APARECER_NAO;
  aparecerPendente = sim ? 1 : 0;
  gravarAparecer();
  SDL_UnlockMutex(mtx);
  // ASKS FOR A CYCLE NOW because a "yes" only counts once the server knows, and
  // its visible effect (the suggestions) comes in the same cycle.
  recomenda_pedir_agora();
}

int recomenda_n_sugestoes(void) {
  int n;
  if (!recomenda_ativo() || !mtx) return 0;
  SDL_LockMutex(mtx); n = nSugestoes; SDL_UnlockMutex(mtx);
  return n;
}

int recomenda_sugestao(int i, RecSugestao *saida) {
  int ok = 0;
  if (!recomenda_ativo() || !mtx || !saida) return 0;
  SDL_LockMutex(mtx);
  if (i >= 0 && i < nSugestoes) { *saida = sugestoes[i]; ok = 1; }
  SDL_UnlockMutex(mtx);
  return ok;
}

int recomenda_adicionar_sugerido(const char *id) {
  if (!recomenda_ativo() || !id || !id[0]) return 0;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  if (sugAdicionar[0]) { SDL_UnlockMutex(mtx); return 0; }
  snprintf(sugAdicionar, sizeof sugAdicionar, "%s", id);
  // REMOVES FROM THE LOCAL LIST AT ONCE, as recomenda_remover_contato does with
  // the removed contact and for the same reason: without this the name stays
  // suggested for up to 200 ms, which is plenty of time for a second OK to send
  // the same request.
  { int i, k = 0;
    for (i = 0; i < nSugestoes; i++)
      if (strcmp(sugestoes[i].id, id)) sugestoes[k++] = sugestoes[i];
    nSugestoes = k; }
  SDL_UnlockMutex(mtx);
  recomenda_pedir_agora();
  return 1;
}

const char *recomenda_meu_codigo(void) {
  // STATIC AND COPIED, and not a pointer to `meuCodigo`: the network thread
  // rewrites that vector when /v1/eu answers, and whoever draws would hold a
  // pointer to memory that changes underneath it. It is 16 bytes.
  static char copia[16];
  if (!recomenda_ativo() || !mtx) return "";
  SDL_LockMutex(mtx);
  snprintf(copia, sizeof copia, "%s", meuCodigo);
  SDL_UnlockMutex(mtx);
  return copia;
}

int recomenda_vincular(const char *codigo) {
  char limpo[16];
  size_t k = 0;
  if (!recomenda_ativo() || !codigo) return 0;
  // THE CLEANING IS HERE, and not on the server: the TV's keyboard only delivers
  // a-z0-9, but a code dictated over the phone arrives with a space in the middle
  // and with the capital letter of someone who read it from a photo. Exactly six
  // characters or nothing — that way the 400 of "codigo invalido" (invalid code)
  // never leaves the device.
  for (; *codigo && k + 1 < sizeof limpo; codigo++) {
    char c = *codigo;
    if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) limpo[k++] = c;
  }
  limpo[k] = 0;
  if (k != 6) return 0;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  if (vincCodigo[0] || vincEstado == REC_VINC_INDO) { SDL_UnlockMutex(mtx); return 0; }
  snprintf(vincCodigo, sizeof vincCodigo, "%s", limpo);
  vincNome[0] = 0;
  vincEstado = REC_VINC_INDO;
  SDL_UnlockMutex(mtx);
  recomenda_pedir_agora();
  return 1;
}

int recomenda_vinculo_estado(void) {
  int e;
  if (!mtx) return REC_VINC_NADA;
  SDL_LockMutex(mtx); e = vincEstado; SDL_UnlockMutex(mtx);
  return e;
}

const char *recomenda_vinculo_nome(void) {
  static char copia[64];
  if (!mtx) return "";
  SDL_LockMutex(mtx);
  snprintf(copia, sizeof copia, "%s", vincNome);
  SDL_UnlockMutex(mtx);
  return copia;
}

void recomenda_vinculo_limpar(void) {
  if (!mtx) return;
  SDL_LockMutex(mtx);
  if (vincEstado != REC_VINC_INDO) { vincEstado = REC_VINC_NADA; vincNome[0] = 0; }
  SDL_UnlockMutex(mtx);
}

int recomenda_procurar_trakt(void) {
  if (!recomenda_ativo()) return 0;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  if (traktEstado == REC_TRAKT_INDO) { SDL_UnlockMutex(mtx); return 0; }
  pedirTrakt = 1;
  traktEstado = REC_TRAKT_INDO;
  traktAchados = 0;
  SDL_UnlockMutex(mtx);
  recomenda_pedir_agora();
  return 1;
}

int recomenda_trakt_estado(void) {
  int e;
  if (!mtx) return REC_TRAKT_NADA;
  SDL_LockMutex(mtx); e = traktEstado; SDL_UnlockMutex(mtx);
  return e;
}

int recomenda_trakt_achados(void) {
  int n;
  if (!mtx) return 0;
  SDL_LockMutex(mtx); n = traktAchados; SDL_UnlockMutex(mtx);
  return n;
}

void recomenda_trakt_limpar(void) {
  if (!mtx) return;
  SDL_LockMutex(mtx);
  if (traktEstado != REC_TRAKT_INDO) traktEstado = REC_TRAKT_NADA;
  SDL_UnlockMutex(mtx);
}

int recomenda_remover_contato(const char *id) {
  if (!recomenda_ativo() || !id || !id[0]) return 0;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  if (removerId[0]) { SDL_UnlockMutex(mtx); return 0; }
  snprintf(removerId, sizeof removerId, "%s", id);
  // REMOVES FROM THE LOCAL LIST AT ONCE. The server's confirmation arrives on the
  // next cycle and the list is reread after it; without this the removed name
  // stays on screen for up to 200 ms, which is enough time for the person to
  // press OK again and send the same removal twice.
  { int i, k = 0;
    for (i = 0; i < nContatos; i++)
      if (strcmp(contatos[i].id, id)) contatos[k++] = contatos[i];
    nContatos = k; }
  SDL_UnlockMutex(mtx);
  recomenda_pedir_agora();
  return 1;
}

void recomenda_marcar_vistas(void) {
  int i, mudou = 0;
  if (!recomenda_ativo() || !mtx) return;
  SDL_LockMutex(mtx);
  for (i = 0; i < nItens; i++) {
    if (itens[i].visto) continue;
    itens[i].visto = 1;
    mudou = 1;
    if (nVistoFila < REC_MAX) vistoFila[nVistoFila++] = itens[i].id;
  }
  if (mudou) { gravar(); pedidoAgora = 1; }
  SDL_UnlockMutex(mtx);
}

int recomenda_envio_estado(void) {
  int e;
  if (!mtx) return REC_ENVIO_NADA;
  SDL_LockMutex(mtx); e = envioEstado; SDL_UnlockMutex(mtx);
  return e;
}

void recomenda_envio_limpar(void) {
  if (!mtx) return;
  SDL_LockMutex(mtx);
  if (envioEstado != REC_ENVIO_INDO) envioEstado = REC_ENVIO_NADA;
  SDL_UnlockMutex(mtx);
}

void recomenda_esquecer(void) {
  if (!mtx) { dados_apagar(REC_ARQ); dados_apagar(REC_ARQ_CURSOR);
              dados_apagar(REC_ARQ_CARTAO); dados_apagar(REC_ARQ_EU);
              dados_apagar(REC_ARQ_APARECER); return; }
  SDL_LockMutex(mtx);
  geracao++;
  nItens = 0;
  nContatos = 0;
  nSugestoes = 0;
  sugAdicionar[0] = 0;
  pedirSugestoes = 0;
  // THE ANSWER GOES BACK TO "NOT ASKED", and not to "no". Whoever logs in later
  // answered nothing, and inheriting the "no" of whoever left would hide the
  // question from someone who never saw it. Inheriting the "yes" would be worse
  // still. The server keeps the answer PER IDENTITY, so the one who left keeps
  // theirs, and the one who logs in has theirs reread at the first registration.
  aparecer = REC_APARECER_NAO_PERGUNTADO;
  aparecerPendente = -1;
  nVistoFila = 0;
  cursor = 0;
  etagRec[0] = 0;
  meuId[0] = 0;
  meuCodigo[0] = 0;
  registrado = 0;
  fila.cheia = 0;
  envioEstado = REC_ENVIO_NADA;
  // THE CONTACT REQUESTS ALSO DIE HERE. A link-by-code in the air when someone
  // logs out would come back linking the WRONG person — the header's identity
  // is already that of the next account.
  vincCodigo[0] = 0; vincNome[0] = 0; vincEstado = REC_VINC_NADA;
  removerId[0] = 0;
  pedirTrakt = 0; traktEstado = REC_TRAKT_NADA; traktAchados = 0;
  SDL_UnlockMutex(mtx);
  dados_apagar(REC_ARQ);
  dados_apagar(REC_ARQ_CURSOR);
  dados_apagar(REC_ARQ_CARTAO);
  dados_apagar(REC_ARQ_EU);
  dados_apagar(REC_ARQ_APARECER);
  cartaoAberto = 0;
  cartaoMostrado = 0;
}

// --- NETWORK -----------------------------------------------------------------
//
// Everything from here down runs ON THE THREAD, with one annotated exception.
// The mutex is taken only to read the identity and to publish the result —
// never during the request, otherwise the drawing would freeze for the length of
// the network time.

// Thread buffers. STATIC and not on the stack because the Supabase token is up
// to 3000 characters and a thread's stack on webOS is no place for that; only
// the network thread touches them, and there is only one.
static char fioAut[3200];
static char fioVia[32];
static char fioUrl[600];

// Builds the two headers that EVERY route of the service requires. Preference
// for Trakt when both exist: it is the only identity that already has a ready
// friends list (users/me/following), so it becomes contacts without the owner
// typing any code. 0 when there is no identity — and "there is none" is a
// normal state, not an error: the app may be in the first second of startup.
static int identidade(const char **cab) {
  const char *tcab[4];
  char chave[160];
  if (trakt_ativo() && trakt_cabecalhos(tcab, fioAut, sizeof fioAut,
                                        chave, sizeof chave)) {
    snprintf(fioVia, sizeof fioVia, "X-Nuvio-Auth: trakt");
  } else if (sessao_token()[0]) {
    snprintf(fioAut, sizeof fioAut, "Authorization: Bearer %s", sessao_token());
    snprintf(fioVia, sizeof fioVia, "X-Nuvio-Auth: nuvio");
  } else {
    return 0;
  }
  cab[0] = fioAut;
  cab[1] = fioVia;
  cab[2] = NULL;
  return 1;
}

static void url(const char *caminho) {
  snprintf(fioUrl, sizeof fioUrl, "%s%s", NV_REC_URL, caminho);
}

// Escapes into a JSON string. Only what's necessary: quotes, backslash and the
// control characters. A complete generator would be more code than the whole
// app uses.
static void jsonEsc(char *dst, size_t tam, const char *s) {
  size_t k = 0;
  if (!s) s = "";
  for (; *s && k + 7 < tam; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"' || c == '\\') { dst[k++] = '\\'; dst[k++] = (char)c; }
    else if (c < 0x20)         { k += (size_t)snprintf(dst + k, tam - k, "\\u%04x", c); }
    else                        dst[k++] = (char)c;
  }
  dst[k] = 0;
}

// POST /v1/eu. Creates the person on the first call from each TV and returns
// the stable id. Without it no other route has anyone to answer.
static int registrar(const char **cab) {
  char *r;
  char id[96] = "", codigo[16] = "";
  int st = 0, desc = 0;
  url("/v1/eu");
  r = rede_postar_st(fioUrl, REC_TEMPO_REDE, cab, "", &st);
  if (r && st >= 200 && st < 300) {
    // WHAT THE SERVER KEPT ABOUT APPEARING. It is the authority per IDENTITY,
    // and this device may be the second one of the same person.
    desc = (int)js_num(r, r + strlen(r), "descobrivel", 0.0) ? 1 : 0;
    js_texto_raiz(r, "id", id, sizeof id);
    // THE CODE ALWAYS COMES IN THIS RESPONSE and the client ignored it. It was the
    // only place where it exists: there is no route to ask "what is my code?"
    // afterwards, because /v1/eu already is that.
    js_texto_raiz(r, "codigo", codigo, sizeof codigo);
  }
  free(r);
  if (!id[0]) {
    printf("[recomenda] /v1/eu nao respondeu (HTTP %d)\n", st);
    fflush(stdout);
    return 0;
  }
  SDL_LockMutex(mtx);
  snprintf(meuId, sizeof meuId, "%s", id);
  if (codigo[0]) snprintf(meuCodigo, sizeof meuCodigo, "%s", codigo);
  registrado = 1;
  gravarEu();
  // ONE-WAY RECONCILIATION, and the direction matters.
  //
  // If this device never asked and the server already says 1, the person
  // answered YES on another TV: adopting that is the right answer, and it is the
  // only path through which `aparecer` becomes YES without someone pressing OK
  // here. The opposite does NOT hold: server at 0 with this device at "not
  // asked" stays "not asked", because 0 is also the state of someone who never
  // answered anything and adopting it as "no" would erase the question without
  // it having been asked.
  //
  // When this device HAS an answer and the server disagrees, the one here rules
  // — it is newer by construction: it was either given on this TV, or came from
  // an earlier /v1/eu.
  if (aparecer == REC_APARECER_NAO_PERGUNTADO) {
    if (desc) { aparecer = REC_APARECER_SIM; gravarAparecer(); }
  } else if (desc != (aparecer == REC_APARECER_SIM)) {
    aparecerPendente = (aparecer == REC_APARECER_SIM) ? 1 : 0;
  }
  SDL_UnlockMutex(mtx);
  printf("[recomenda] registrado como %s, codigo %s, descobrivel %d\n",
         id, codigo[0] ? codigo : "?", desc);
  fflush(stdout);
  return 1;
}

// Builds `{"slugs":[...]}` with whoever the owner follows on Trakt, and returns
// how many went in. 0 when Trakt isn't linked or the list came back empty — and
// in that case `corpo` is left with a valid `{}`, because the two routes that
// use it accept a body without slugs (the suggestions one still has the
// friend-of-friend branch).
//
// THE LIST IS CACHED BY REC_CONTATOS_MS. It is now requested by TWO routes
// (suggestions and the manual Trakt link), and the Social tab asks for a cycle
// every time it opens: without the cache, opening and closing the panel three
// times would cost three downloads of `users/me/following` from Trakt, which has
// a request limit per application — not per device.
static char     fioSlugs[6000];
static int      fioSlugsN;
static Uint32   fioSlugsMs;
static int      fioSlugsTem;

static int corpoSlugsTrakt(char *corpo, size_t tam) {
  const char *tcab[4];
  char aut[3200], chave[160], *lista;
  const char *p;
  size_t k;
  int n = 0;
  if (fioSlugsTem && (Sint32)(SDL_GetTicks() - fioSlugsMs) < 0) {
    snprintf(corpo, tam, "%s", fioSlugs);
    return fioSlugsN;
  }
  snprintf(corpo, tam, "{}");
  if (!trakt_ativo()) return 0;
  if (!trakt_cabecalhos(tcab, aut, sizeof aut, chave, sizeof chave)) return 0;
  lista = rede_baixar_com("https://api.trakt.tv/users/me/following", 10, tcab);
  if (!lista) return 0;
  k = (size_t)snprintf(corpo, tam, "{\"slugs\":[");
  p = strchr(lista, '[');
  p = p ? p + 1 : NULL;
  while (p && *p && n < 200 && k + 80 < tam) {
    const char *f, *u;
    char slug[96] = "";
    while (*p && (unsigned char)*p <= ' ') p++;
    if (*p != '{') break;
    f = js_fim(p);
    u = strstr(p, "\"user\"");
    if (u && u < f) {
      const char *ui = strchr(u, '{');
      if (ui) js_texto(ui, js_fim(ui), "slug", slug, sizeof slug);
    }
    if (slug[0]) {
      char esc[128];
      jsonEsc(esc, sizeof esc, slug);
      k += (size_t)snprintf(corpo + k, tam - k, "%s\"%s\"", n ? "," : "", esc);
      n++;
    }
    p = js_prox(f);
  }
  free(lista);
  snprintf(corpo + k, tam - k, "]}");
  if (!n) { snprintf(corpo, tam, "{}"); return 0; }
  snprintf(fioSlugs, sizeof fioSlugs, "%s", corpo);
  fioSlugsN = n;
  fioSlugsTem = 1;
  fioSlugsMs = SDL_GetTicks() + REC_CONTATOS_MS;
  return n;
}

// POST /v1/contatos/trakt with the slugs of whoever the owner follows.
//
// ONLY VIA THE "PROCURAR AMIGOS DO TRAKT" (Search Trakt friends) BUTTON, and no
// longer in the first cycle. See the long note in ciclo().
static int vincularTrakt(const char **cab) {
  char corpo[6000];
  int n = corpoSlugsTrakt(corpo, sizeof corpo);
  if (!n) return 0;
  url("/v1/contatos/trakt");
  { int st = 0, vinculados = 0;
    char *r = rede_postar_st(fioUrl, REC_TEMPO_REDE, cab, corpo, &st);
    // HOW MANY OF THEM ALREADY USE THE SERVICE, which is the only answer that
    // matters to the screen: "2 followed offered" is the client's work, "0
    // linked" is what the person needs to read to understand why the list is
    // still empty.
    if (r && st >= 200 && st < 300)
      vinculados = (int)js_num(r, r + strlen(r), "vinculados", 0.0);
    printf("[recomenda] %d seguidos do Trakt oferecidos, %d vinculados (HTTP %d)\n",
           n, vinculados, st);
    fflush(stdout);
    free(r);
    return vinculados; }
}

static void lerContatos(const char **cab) {
  char *r;
  const char *p;
  RecContato novos[REC_CONTATOS_MAX];
  int n = 0, st = 0;
  url("/v1/contatos");
  r = rede_baixar_st(fioUrl, REC_TEMPO_REDE, cab, &st);
  if (!r || st < 200 || st >= 300) { free(r); return; }
  p = js_array(r, NULL, "contatos");
  while (p && *p == '{' && n < REC_CONTATOS_MAX) {
    const char *f = js_fim(p);
    memset(&novos[n], 0, sizeof novos[n]);
    js_texto(p, f, "id",     novos[n].id,     sizeof novos[n].id);
    js_texto(p, f, "nome",   novos[n].nome,   sizeof novos[n].nome);
    js_texto(p, f, "avatar", novos[n].avatar, sizeof novos[n].avatar);
    js_texto(p, f, "origem", novos[n].origem, sizeof novos[n].origem);
    semTab(novos[n].nome);
    // A contact without a name is not a broken contact: whoever never filled in
    // the profile on Trakt shows up with just the slug, and the slug is what the
    // owner recognizes.
    if (!novos[n].nome[0] && novos[n].id[0]) {
      const char *dp = strchr(novos[n].id, ':');
      snprintf(novos[n].nome, sizeof novos[n].nome, "%s", dp ? dp + 1 : novos[n].id);
    }
    if (novos[n].id[0]) n++;
    p = js_prox(f);
  }
  free(r);
  SDL_LockMutex(mtx);
  memcpy(contatos, novos, sizeof(RecContato) * (size_t)n);
  nContatos = n;
  SDL_UnlockMutex(mtx);
}

// POST /v1/descobrivel. Only goes out when there is an answer to give:
// `aparecerPendente` is -1 in the common case and the whole cycle costs one
// integer test.
//
// A FAILURE DOESN'T UNDO THE ANSWER ON DISK, and that is why the pending one IS
// only cleared with the server confirming. With the network down, the choice
// stays saved here and the notice goes out on the next cycle; the person isn't
// asked again and also doesn't end up with the screen saying "yes" while the
// server thinks "no".
static void enviarAparecer(const char **cab) {
  char corpo[48];
  char *r;
  int quer, st = 0;
  SDL_LockMutex(mtx);
  quer = aparecerPendente;
  SDL_UnlockMutex(mtx);
  if (quer < 0) return;
  snprintf(corpo, sizeof corpo, "{\"descobrivel\":%d}", quer ? 1 : 0);
  url("/v1/descobrivel");
  r = rede_postar_st(fioUrl, REC_TEMPO_REDE, cab, corpo, &st);
  printf("[recomenda] aparecer=%d HTTP %d\n", quer, st);
  fflush(stdout);
  free(r);
  if (st >= 200 && st < 300) {
    SDL_LockMutex(mtx);
    // ONLY CLEARS IF NOBODY CHANGED THEIR MIND IN THE MEANTIME. The person may
    // have pressed the switch again while this request was in the air; clearing
    // blindly would lose the second answer, which is the one that counts.
    if (aparecerPendente == quer) aparecerPendente = -1;
    SDL_UnlockMutex(mtx);
  }
}

// POST /v1/sugestoes. The body carries the Trakt slugs (cached) and nothing
// else — the friend-of-friend branch is a server JOIN over the contacts table,
// which this device doesn't have and won't have.
static void lerSugestoes(const char **cab) {
  char corpo[6000];
  char *r;
  const char *p;
  RecSugestao novos[REC_SUGESTOES_MAX];
  unsigned ger;
  int n = 0, st = 0;
  SDL_LockMutex(mtx);
  ger = geracao;
  SDL_UnlockMutex(mtx);
  corpoSlugsTrakt(corpo, sizeof corpo);
  url("/v1/sugestoes");
  r = rede_postar_st(fioUrl, REC_TEMPO_REDE, cab, corpo, &st);
  if (!r || st < 200 || st >= 300) { free(r); return; }
  p = js_array(r, NULL, "sugestoes");
  while (p && *p == '{' && n < REC_SUGESTOES_MAX) {
    const char *f = js_fim(p);
    memset(&novos[n], 0, sizeof novos[n]);
    js_texto(p, f, "id",      novos[n].id,      sizeof novos[n].id);
    js_texto(p, f, "nome",    novos[n].nome,    sizeof novos[n].nome);
    js_texto(p, f, "avatar",  novos[n].avatar,  sizeof novos[n].avatar);
    js_texto(p, f, "origem",  novos[n].origem,  sizeof novos[n].origem);
    js_texto(p, f, "viaNome", novos[n].viaNome, sizeof novos[n].viaNome);
    semTab(novos[n].nome);
    semTab(novos[n].viaNome);
    // Without a name, the slug. Same rule as lerContatos: whoever never filled in
    // the profile on Trakt shows up with just the slug, and the slug is what is
    // recognized.
    if (!novos[n].nome[0] && novos[n].id[0]) {
      const char *dp = strchr(novos[n].id, ':');
      snprintf(novos[n].nome, sizeof novos[n].nome, "%s", dp ? dp + 1 : novos[n].id);
    }
    if (novos[n].id[0]) n++;
    p = js_prox(f);
  }
  free(r);
  SDL_LockMutex(mtx);
  // Logged out while this was in the air: another person's suggestion on the
  // screen of whoever just logged in would be the worst kind of leak of this
  // feature.
  if (ger == geracao) {
    memcpy(sugestoes, novos, sizeof(RecSugestao) * (size_t)n);
    nSugestoes = n;
  }
  SDL_UnlockMutex(mtx);
}

// POST /v1/contatos/sugerido. Returns 1 when it linked — the caller rereads the
// contacts list afterwards.
static int adicionarSugerido(const char **cab, const char *id) {
  char corpo[6200], slugs[6000], esc[120];
  char *r;
  int st = 0, ok;
  jsonEsc(esc, sizeof esc, id);
  // THE SLUGS GO ALONG because the server RECALCULATES the suggestions before
  // linking, and without them the Trakt branch doesn't exist in that
  // recalculation — someone followed on Trakt would be refused with a 403 at the
  // moment of adding, after having appeared on screen. The friend-of-friend
  // branch needs nothing.
  corpoSlugsTrakt(slugs, sizeof slugs);
  { const char *interno = strchr(slugs, '[');
    if (interno) {
      const char *fim = strrchr(slugs, ']');
      size_t tam = fim && fim > interno ? (size_t)(fim - interno + 1) : 0;
      snprintf(corpo, sizeof corpo, "{\"id\":\"%s\",\"slugs\":%.*s}",
               esc, (int)tam, interno);
    } else {
      snprintf(corpo, sizeof corpo, "{\"id\":\"%s\"}", esc);
    } }
  url("/v1/contatos/sugerido");
  r = rede_postar_st(fioUrl, REC_TEMPO_REDE, cab, corpo, &st);
  ok = r && st >= 200 && st < 300 && strstr(r, "\"ok\"") != NULL;
  printf("[recomenda] adicionar sugerido HTTP %d%s\n", st, ok ? "" : " -- falhou");
  fflush(stdout);
  free(r);
  return ok;
}

// Inserts `r` at the right position by DESCENDING id. Call with the mutex HELD.
//
// IT IS NOT "ALWAYS AT THE TOP", and the difference shows on the first read:
// the server returns the page in DESCENDING order (ORDER BY r.id DESC), so
// stacking each item at the top would deliver the page inverted — the oldest
// recommendation on top, which is exactly the row nobody wants to see first.
//
// A duplicate (same id) doesn't go in twice: the cursor avoids the common case,
// but an old disk cache with the cursor zeroed doesn't.
static int inserir(const RecItem *r) {
  int i, k;
  for (i = 0; i < nItens; i++) if (itens[i].id == r->id) return 0;
  for (k = 0; k < nItens && itens[k].id > r->id; k++) { }
  // List full and the newcomer is older than all: it doesn't go in. The one that
  // drops off the bottom when it goes in is always the oldest, and not the last
  // read.
  if (k >= REC_MAX) return 0;
  if (nItens < REC_MAX) nItens++;
  if (k < nItens - 1)
    memmove(&itens[k + 1], &itens[k],
            sizeof(RecItem) * (size_t)(nItens - 1 - k));
  itens[k] = *r;
  return 1;
}

// Reads ONE item from the JSON. Separate from lerRecs because it is the only
// part the test can exercise without a network — see tests/recomenda.c.
static void lerItem(const char *p, const char *f, RecItem *r) {
  memset(r, 0, sizeof *r);
  r->id     = (long long)js_num(p, f, "id", 0.0);
  r->criado = (long long)js_num(p, f, "criado", 0.0);
  r->modelo = (int)js_num(p, f, "modelo", 0.0);
  r->nota   = (int)js_num(p, f, "nota", 0.0);
  r->visto  = (int)js_num(p, f, "visto", 0.0);
  // OUT OF RANGE BECOMES 0 and not a badge with "25,5": the server already
  // refuses, but the disk cache may have come from a future version, and drawing
  // garbage is worse than not drawing.
  if (r->nota < 0 || r->nota > 100) r->nota = 0;
  js_texto(p, f, "de",     r->de,     sizeof r->de);
  js_texto(p, f, "deNome", r->deNome, sizeof r->deNome);
  js_texto(p, f, "deAvatar", r->deAvatar, sizeof r->deAvatar);
  js_texto(p, f, "imdb",   r->imdb,   sizeof r->imdb);
  js_texto(p, f, "tipo",   r->tipo,   sizeof r->tipo);
  js_texto(p, f, "titulo", r->titulo, sizeof r->titulo);
  js_texto(p, f, "poster", r->poster, sizeof r->poster);
  js_texto(p, f, "ano",    r->ano,    sizeof r->ano);
  js_texto(p, f, "texto",  r->texto,  sizeof r->texto);
  semTab(r->deNome);
  semTab(r->deAvatar);
  semTab(r->titulo);
  semTab(r->texto);
  if (!r->tipo[0]) snprintf(r->tipo, sizeof r->tipo, "movie");
  if (!r->deNome[0] && r->de[0]) {
    const char *dp = strchr(r->de, ':');
    snprintf(r->deNome, sizeof r->deNome, "%s", dp ? dp + 1 : r->de);
  }
}

// GET /v1/rec?desde=<cursor>, with If-None-Match. Returns 1 when it talked to
// the server (including on the 304, which is the NORMAL response and not a
// failure).
static int lerRecs(const char **cab) {
  const char *cabs[4];
  char cabEtag[160];
  char etagNovo[96] = "";
  char *r;
  const char *p;
  long long desde;
  unsigned ger;
  int st = 0, novos = 0;

  SDL_LockMutex(mtx);
  ger = geracao;
  desde = cursor;
  cabs[0] = cab[0]; cabs[1] = cab[1]; cabs[2] = NULL; cabs[3] = NULL;
  if (etagRec[0]) {
    snprintf(cabEtag, sizeof cabEtag, "If-None-Match: %s", etagRec);
    cabs[2] = cabEtag;
  }
  SDL_UnlockMutex(mtx);

  // BUILT IN TWO STEPS, and not in a single snprintf. "desde" is the name of the
  // parameter the server expects, and also a word in Portuguese: in a single
  // format the i18n sweep (tools/varredura-i18n.py) flags this URL as an
  // untranslated phrase. Separating the fixed text from the number removes the
  // false positive without inventing a parameter name that the server doesn't
  // know.
  url("/v1/rec?desde=");
  { size_t k = strlen(fioUrl);
    snprintf(fioUrl + k, sizeof fioUrl - k, "%lld", desde); }
  r = rede_baixar_etag(fioUrl, REC_TEMPO_REDE, cabs, &st,
                       etagNovo, sizeof etagNovo);
  // 304: nothing changed since last time, and it is the common case. No body, no
  // work, and the stored ETag remains valid.
  if (st == 304) { free(r); return 1; }
  if (!r || st < 200 || st >= 300) {
    free(r);
    return st != 0;
  }
  p = js_array(r, NULL, "itens");
  while (p && *p == '{') {
    const char *f = js_fim(p);
    RecItem it;
    lerItem(p, f, &it);
    if (it.id > 0 && it.imdb[0]) {
      SDL_LockMutex(mtx);
      if (ger == geracao) {
        if (inserir(&it)) novos++;
        if (it.id > cursor) cursor = it.id;
      }
      SDL_UnlockMutex(mtx);
    }
    p = js_prox(f);
  }
  SDL_LockMutex(mtx);
  // Logged out while this was in the air: nothing that came back is this
  // person's, and saving would undo the logout.
  if (ger != geracao) { SDL_UnlockMutex(mtx); free(r); return 1; }
  snprintf(etagRec, sizeof etagRec, "%s", etagNovo);
  if (novos) gravar();
  gravarCursor();
  SDL_UnlockMutex(mtx);
  free(r);
  if (novos) {
    printf("[recomenda] %d nova(s); cursor %lld\n", novos, cursor);
    fflush(stdout);
  }
  return 1;
}

static void enviarFila(const char **cab) {
  char corpo[2200];
  char t[400], po[1100], ti[64], an[48], pa[260], tx[200];
  char *r;
  int st = 0, ok;
  SDL_LockMutex(mtx);
  if (!fila.cheia) { SDL_UnlockMutex(mtx); return; }
  jsonEsc(t,  sizeof t,  fila.titulo);
  jsonEsc(po, sizeof po, fila.poster);
  jsonEsc(ti, sizeof ti, fila.tipo);
  jsonEsc(an, sizeof an, fila.ano);
  jsonEsc(pa, sizeof pa, fila.para);
  jsonEsc(tx, sizeof tx, fila.texto);
  snprintf(corpo, sizeof corpo,
           "{\"para\":\"%s\",\"imdb\":\"%s\",\"tipo\":\"%s\",\"titulo\":\"%s\","
           "\"poster\":\"%s\",\"ano\":\"%s\",\"modelo\":%d,\"nota\":%d,"
           "\"texto\":\"%s\"}",
           pa, fila.imdb, ti, t, po, an, fila.modelo, fila.nota, tx);
  fila.cheia = 0;
  envioEstado = REC_ENVIO_INDO;
  SDL_UnlockMutex(mtx);

  url("/v1/rec");
  r = rede_postar_st(fioUrl, REC_TEMPO_REDE, cab, corpo, &st);
  ok = r && st >= 200 && st < 300 && strstr(r, "\"ok\"");
  printf("[recomenda] envio HTTP %d%s\n", st, ok ? "" : " -- falhou");
  fflush(stdout);
  free(r);
  SDL_LockMutex(mtx);
  envioEstado = ok ? REC_ENVIO_OK : REC_ENVIO_FALHA;
  SDL_UnlockMutex(mtx);
}

// THE THREE CONTACT REQUESTS, in a single cycle: link by code, remove someone
// and rescan the Trakt follows.
//
// THE LIST IS REREAD AFTER EACH ONE, and not patched up here: the server is the
// one who knows the name of whoever joined and their origin, and a copy built
// from memory would diverge from the real list at the first name difference.
// It costs one GET that only happens when someone pressed OK on a friends
// screen.
static void tratarContatos(const char **cab) {
  char codigo[16], remover[96], sugerido[96];
  int querTrakt, mudou = 0;

  SDL_LockMutex(mtx);
  snprintf(codigo,   sizeof codigo,   "%s", vincCodigo);   vincCodigo[0] = 0;
  snprintf(remover,  sizeof remover,  "%s", removerId);    removerId[0] = 0;
  snprintf(sugerido, sizeof sugerido, "%s", sugAdicionar); sugAdicionar[0] = 0;
  querTrakt = pedirTrakt; pedirTrakt = 0;
  SDL_UnlockMutex(mtx);

  // ADDING A SUGGESTION USES THE SAME STATE AS "LINK BY CODE"
  // (REC_VINC_*), and not a similar pair of enums: the two actions end the same
  // way for whoever is looking — "so-and-so became a contact" or "it didn't
  // work" — and two state machines for one phrase would diverge at the first
  // fix, as the drawing of the template phrase diverged before rec_frase.
  if (sugerido[0]) {
    int ok = adicionarSugerido(cab, sugerido);
    SDL_LockMutex(mtx);
    vincEstado = ok ? REC_VINC_OK : REC_VINC_FALHA;
    vincNome[0] = 0;
    // REREADS THE SUGGESTIONS IN THE SAME CYCLE, and not ten minutes from now.
    // Whoever came in as a contact has to leave the suggested list, and whoever
    // the server refused (the person revoked between the screen and the OK) has
    // to leave too.
    pedirSugestoes = 1;
    SDL_UnlockMutex(mtx);
    mudou = 1;
  }

  if (codigo[0]) {
    char corpo[64], nome[64] = "", *r;
    int st = 0, estado;
    snprintf(corpo, sizeof corpo, "{\"codigo\":\"%s\"}", codigo);
    url("/v1/contatos");
    r = rede_postar_st(fioUrl, REC_TEMPO_REDE, cab, corpo, &st);
    if (st >= 200 && st < 300 && r) {
      // "nome" only exists inside "contato" in this response, so the first
      // occurrence is the right one.
      js_texto(r, r + strlen(r), "nome", nome, sizeof nome);
      estado = REC_VINC_OK;
      mudou = 1;
    } else if (st == 404) {
      estado = REC_VINC_NAO_ACHOU;
    } else if (st == 400) {
      // THE SERVER GIVES 400 FOR TWO CASES and the body is the only way to tell them
      // apart: "codigo invalido" (invalid code; recomenda_vincular already
      // prevents it from leaving here) and "esse codigo e seu" (that code is
      // yours). Saying "codigo nao encontrado" (code not found) to someone who
      // typed their own code sends the person to check something that is right.
      estado = (r && strstr(r, "seu")) ? REC_VINC_EU_MESMO : REC_VINC_FALHA;
    } else {
      estado = REC_VINC_FALHA;
    }
    printf("[recomenda] vincular por codigo HTTP %d\n", st);
    fflush(stdout);
    free(r);
    SDL_LockMutex(mtx);
    vincEstado = estado;
    snprintf(vincNome, sizeof vincNome, "%s", nome);
    SDL_UnlockMutex(mtx);
  }

  if (remover[0]) {
    char corpo[160], esc[120];
    int st = 0;
    jsonEsc(esc, sizeof esc, remover);
    snprintf(corpo, sizeof corpo, "{\"id\":\"%s\"}", esc);
    url("/v1/contatos/remover");
    free(rede_postar_st(fioUrl, REC_TEMPO_REDE, cab, corpo, &st));
    printf("[recomenda] remover contato HTTP %d\n", st);
    fflush(stdout);
    mudou = 1;
  }

  if (querTrakt) {
    int achados = 0, estado;
    if (!trakt_ativo()) {
      // WITHOUT TRAKT THERE IS NOTHING TO SEARCH, and this is not a failure: whoever
      // logged in with only a Nuvio account has no follows list anywhere. The
      // screen says that instead of spinning forever.
      estado = REC_TRAKT_SEM_CONTA;
    } else {
      achados = vincularTrakt(cab);
      estado = REC_TRAKT_PRONTO;
      mudou = 1;
    }
    SDL_LockMutex(mtx);
    traktEstado = estado;
    traktAchados = achados;
    SDL_UnlockMutex(mtx);
  }

  if (mudou) lerContatos(cab);
}

// POST /v1/rec/visto. The badge already went away locally when the tab opened;
// this is only so the person's OTHER devices agree. Failing here undoes
// nothing — the local mark is what rules on screen.
static void confirmarVistas(const char **cab) {
  char corpo[900];
  size_t k;
  int i, n;
  long long copia[REC_MAX];
  SDL_LockMutex(mtx);
  n = nVistoFila;
  for (i = 0; i < n; i++) copia[i] = vistoFila[i];
  nVistoFila = 0;
  SDL_UnlockMutex(mtx);
  if (n < 1) return;
  k = (size_t)snprintf(corpo, sizeof corpo, "{\"ids\":[");
  for (i = 0; i < n && k + 24 < sizeof corpo; i++)
    k += (size_t)snprintf(corpo + k, sizeof corpo - k, "%s%lld",
                          i ? "," : "", copia[i]);
  snprintf(corpo + k, sizeof corpo - k, "]}");
  url("/v1/rec/visto");
  free(rede_postar_st(fioUrl, REC_TEMPO_REDE, cab, corpo, NULL));
}

// A complete cycle. 1 when it talked to the server (or tried); 0 when there
// wasn't even an identity to try with, which is the case in the first second of
// startup.
static int ciclo(void) {
  const char *cab[3];
  int reg, querSug;
  if (!identidade(cab)) return 0;
  SDL_LockMutex(mtx);
  reg = registrado;
  SDL_UnlockMutex(mtx);
  if (!reg) {
    if (!registrar(cab)) return 1;   // server down; try again on the next one
    // THE AUTOMATIC LINK OF THE TRAKT FOLLOWS LEFT HERE, and the swap is
    // deliberate. It turned into a contact, without anyone pressing anything,
    // every person the owner follows on Trakt who also uses the service — on both
    // sides, and at every app startup. The request that originated this change
    // says "mostrar os que instalaram o app ... e adicionar como amigo" (show
    // those who installed the app ... and add as a friend): showing and adding are
    // two steps, and the second belongs to whoever is looking.
    //
    // WHAT DIDN'T CHANGE: the /v1/contatos/trakt route still exists and still
    // links at once — it is the "procurar amigos do Trakt" (search Trakt friends)
    // button on the friends screen, which is an action that someone takes. What
    // ceased to exist is the silent sweep at startup. Reverting is putting one
    // line back here.
    lerContatos(cab);
    lerSugestoes(cab);
    contatosMs = SDL_GetTicks() + REC_CONTATOS_MS;
  } else if ((Sint32)(SDL_GetTicks() - contatosMs) >= 0) {
    lerContatos(cab);
    lerSugestoes(cab);
    contatosMs = SDL_GetTicks() + REC_CONTATOS_MS;
  }
  enviarAparecer(cab);
  enviarFila(cab);
  tratarContatos(cab);
  confirmarVistas(cab);
  SDL_LockMutex(mtx);
  querSug = pedirSugestoes; pedirSugestoes = 0;
  SDL_UnlockMutex(mtx);
  // OUTSIDE THE TEN-MINUTE CLOCK only when someone asked: opening the Social tab
  // or accepting a suggestion. The 60 s polling does NOT ask for suggestions —
  // the list of people the person may know doesn't change minute by minute, and
  // each request costs a JOIN on the server and, on the Trakt branch, a cache
  // read.
  if (querSug) lerSugestoes(cab);
  lerRecs(cab);
  return 1;
}

static int fioLaco(void *arg) {
  (void)arg;
  while (!fioParar) {
    Uint32 agora = SDL_GetTicks();
    int agir;
    SDL_LockMutex(mtx);
    agir = pedidoAgora || (Sint32)(agora - proximoMs) >= 0;
    pedidoAgora = 0;
    SDL_UnlockMutex(mtx);
    if (agir) {
      int falou = ciclo();
      proximoMs = SDL_GetTicks() + (falou ? REC_INTERVALO_MS : REC_ESPERA_MS);
    }
    // 200 ms is the granularity of reaction to a send or to the tab opening. With
    // polling at 60 s, the loop wakes up 300 times to make one request — and each
    // wake-up is an integer read behind the mutex.
    SDL_Delay(200);
  }
  return 0;
}

void recomenda_verificar(void) {
  if (!recomenda_ativo()) return;
  if (!mtx) mtx = SDL_CreateMutex();
  // LEAVING EARLY IS THE POINT OF THIS FUNCTION, and not a micro-optimization.
  // app.c calls it in the `homePronta` block, which runs once PER FRAME; marking
  // `pedidoAgora` here would make the thread run a cycle every 200 ms — 300 times
  // the agreed polling, against the same server, from all the TVs.
  if (fioLigado) return;
  fioLigado = 1;
  SDL_LockMutex(mtx);
  pedidoAgora = 1;
  SDL_UnlockMutex(mtx);
  fio = SDL_CreateThread(fioLaco, "nv-recomenda", NULL);
  if (fio) SDL_DetachThread(fio);
  else {
    fioLigado = 0;
    printf("[recomenda] sem fio para falar com o servico\n");
    fflush(stdout);
  }
}

void recomenda_pedir_agora(void) {
  if (!recomenda_ativo()) return;
  recomenda_verificar();            // ensures the thread is up
  if (!mtx) return;
  SDL_LockMutex(mtx);
  pedidoAgora = 1;
  // THE SUGGESTIONS FOLLOW THE MANUAL REQUEST, and not the 60 s polling. Whoever
  // calls this function is always an action by someone in the room — opening the
  // Social tab, linking someone, answering the consent question — and after any
  // of them the suggested list may have changed. The periodic polling still
  // doesn't ask for any of that.
  pedirSugestoes = 1;
  SDL_UnlockMutex(mtx);
}

int recomenda_enviar(const CatItem *ci, const char *paraId, int modelo,
                     const char *texto) {
  if (!recomenda_ativo() || !ci || !ci->imdb[0] || !paraId || !paraId[0])
    return 0;
  if (modelo != -1 && (modelo < 0 || modelo >= REC_MODELOS)) return 0;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  if (fila.cheia || envioEstado == REC_ENVIO_INDO) { SDL_UnlockMutex(mtx); return 0; }
  memset(&fila, 0, sizeof fila);
  snprintf(fila.imdb,   sizeof fila.imdb,   "%s", ci->imdb);
  snprintf(fila.tipo,   sizeof fila.tipo,   "%s", ci->tipo[0] ? ci->tipo : "movie");
  snprintf(fila.titulo, sizeof fila.titulo, "%s", ci->titulo);
  snprintf(fila.poster, sizeof fila.poster, "%s", ci->poster);
  // THE YEAR IS THE FIRST FOUR DIGITS OF META. CatItem has no year field — it
  // keeps "2022 · 3 temporadas" in `meta` — and sending the whole line would
  // fill the server's `ano` column with text that nobody reads.
  { int i, k = 0;
    for (i = 0; ci->meta[i] && k < 4; i++)
      if (ci->meta[i] >= '0' && ci->meta[i] <= '9') fila.ano[k++] = ci->meta[i];
      else if (k) break;
    fila.ano[k] = 0;
    if (k != 4) fila.ano[0] = 0; }
  // THE RATING COMES FROM HERE, from the CatItem of whoever SENDS, and not from
  // the catalog of whoever receives: the recommended title may not exist in the
  // friend's catalog — and that is precisely the case where a recommendation is
  // useful. The unit is CatItem's (hundredths, 83 = 8.3); out of range becomes 0
  // and the badge goes away.
  fila.nota = (ci->nota >= 0 && ci->nota <= 100) ? ci->nota : 0;
  snprintf(fila.para,  sizeof fila.para,  "%s", paraId);
  snprintf(fila.texto, sizeof fila.texto, "%s", texto ? texto : "");
  fila.modelo = modelo;
  fila.cheia = 1;
  envioEstado = REC_ENVIO_INDO;
  SDL_UnlockMutex(mtx);
  recomenda_pedir_agora();
  return 1;
}

// --- CARTAO DE ABERTURA ------------------------------------------------------

void recomenda_mostrar_se_houver(void) {
  char *visto;
  long long ultimo = 0;
  int i, achou = -1;
  if (!recomenda_ativo() || !mtx) return;
  if (cartaoMostrado || cartaoAberto) return;
  SDL_LockMutex(mtx);
  for (i = 0; i < nItens; i++)
    if (!itens[i].visto) { achou = i; break; }   // the list already comes newest first
  if (achou >= 0) cartaoItem = itens[achou];
  SDL_UnlockMutex(mtx);
  if (achou < 0) return;
  cartaoMostrado = 1;
  // ONCE PER RECOMMENDATION. The mark keeps the highest id already announced; a
  // recommendation older than it never opens a card again.
  visto = dados_ler(REC_ARQ_CARTAO);
  if (visto) { ultimo = atoll(visto); free(visto); }
  if (cartaoItem.id <= ultimo) return;
  { char s[48];
    snprintf(s, sizeof s, "%lld\n", cartaoItem.id);
    dados_gravar(REC_ARQ_CARTAO, s); }
  cartaoAberto = 1;
}

void recomenda_evento(const SDL_Event *e) {
  SDL_Keycode k;
  if (!cartaoAberto || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    cartaoAberto = 0;
    snprintf(pedido, sizeof pedido, "%s", cartaoItem.imdb);
    temPedido = 1;
    recomenda_marcar_vistas();
    return;
  }
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    // CLOSING IS NOT READING. The badge stays on the tab; whoever dismissed the
    // card didn't say they had seen the recommendation, they said they don't want
    // to decide now.
    cartaoAberto = 0;
  }
}

void recomenda_atualizar(float dt, Uint32 agora) {
  (void)agora;
  if (!cartaoAberto && cartaoEntrada < 0.002f) { cartaoEntrada = 0.0f; return; }
  cartaoEntrada = anim_rampa(cartaoEntrada, cartaoAberto ? 1.0f : 0.0f, dt,
                             cartaoAberto ? RC_ABRIR_MS : RC_FECHAR_MS);
}

// "há 2 h" (2 h ago). THE WHOLE PHRASE goes through i18n as a FORMAT, not
// assembled from pieces: "há" and "atrás" (ago) swap places in the translation
// (same rule as salvospainel.c).
void rec_quando_texto(char *dst, size_t tam, long long quandoS) {
  long long d = (long long)time(NULL) - quandoS;
  if (quandoS <= 0) { dst[0] = 0; return; }
  if (d < 0) d = 0;
  // "agora mesmo" (right now) and not "agora" (now): a key of ONE common word is a
  // real risk in this system, because the table's key is Portuguese itself and
  // any dynamic text identical to it would also be translated (see the note in
  // idioma.h). Two words make the collision unlikely.
  if (d < 90)          snprintf(dst, tam, "%s", i18n("agora mesmo"));
  else if (d < 5400)   snprintf(dst, tam, i18n("há %d min"), (int)(d / 60));
  else if (d < 172800) snprintf(dst, tam, i18n("há %d h"),   (int)(d / 3600));
  else                 snprintf(dst, tam, i18n("há %d dias"), (int)(d / 86400));
}

// "Segue no Trakt" (Follows on Trakt) / "Amigo de Gustavo" (Friend of Gustavo).
// THE WHOLE PHRASE goes through i18n as a FORMAT, and not assembled from "Amigo
// de" + name: in English the preposition and the order change, and the table's
// key is always a whole string.
void rec_sugestao_origem(char *dst, size_t tam, const RecSugestao *s) {
  if (!dst || tam < 2) return;
  dst[0] = 0;
  if (!s) return;
  if (!strcmp(s->origem, "trakt")) {
    // "VOCE SEGUE" (YOU FOLLOW), with the subject. `users/me/following` is whoever
    // the owner follows, and not whoever follows them — "Segue no Trakt" alone
    // reads as the opposite, and the phrase exists precisely for the person to
    // decide whether they know the suggested one.
    snprintf(dst, tam, "%s", i18n("Você segue no Trakt"));
    return;
  }
  // WITHOUT THE INTERMEDIARY'S NAME there is still something to say, and saying
  // it matters: the phrase is the only thing on the row that explains why a
  // stranger is being suggested. Empty happens when whoever makes the bridge
  // never filled in their profile.
  if (s->viaNome[0]) snprintf(dst, tam, i18n("Amigo de %s"), s->viaNome);
  else               snprintf(dst, tam, "%s", i18n("Amigo de um contato seu"));
}

// Recommendation phrase: the translated template, or the free text as it came.
const char *rec_frase(const RecItem *r) {
  if (!r) return "";
  if (r->modelo >= 0 && r->modelo < REC_MODELOS) return i18n(MODELOS[r->modelo]);
  return r->texto;
}

// --- THE THREE MARKS OF THE ROW ----------------------------------------------

// First CHARACTER, and not first byte: "Álvaro" has two bytes in the first
// letter and cutting at the byte produces an invalid glyph. Copied from
// perfilsel.c on purpose — there it is static, and exporting a function from a
// profile screen to a network module would be the wrong dependency.
static void recInicial(const char *nome, char *dst, size_t tam) {
  size_t z = 1;
  if (tam < 5) { if (tam) dst[0] = 0; return; }
  if (!nome || !nome[0]) { dst[0] = '?'; dst[1] = 0; return; }
  while (z < 4 && (nome[z] & 0xc0) == 0x80) z++;
  memcpy(dst, nome, z);
  dst[z] = 0;
}

// THE DISC COLOR COMES FROM THE ID, and not from chance nor the device's accent.
//
// perfilsel.c uses the color that the ACCOUNT stores for each profile; a contact
// of this service has no color at all on the server, and inventing a new one on
// every frame would make the same friend change color between two rows. A hash of
// the stable id solves both: the color is always the same for the same person,
// and two different people almost always land on different discs.
//
// The six colors are those of the accent palette that ajustes.c already offers,
// and not a new rainbow: they were already chosen to have contrast against the
// background's #0D0D0D and for the white letter to read on top.
static void recCorDoId(const char *id, float *r, float *g, float *b) {
  static const float PALETA[6][3] = {
    { 0.180f, 0.490f, 0.910f },   // azul
    { 0.400f, 0.733f, 0.416f },   // verde
    { 0.855f, 0.420f, 0.290f },   // coral
    { 0.560f, 0.420f, 0.850f },   // violeta
    { 0.910f, 0.650f, 0.200f },   // ambar
    { 0.180f, 0.680f, 0.700f },   // turquesa
  };
  unsigned h = 2166136261u;       // FNV-1a: eight lines fewer than an md5 and
  const char *p = id ? id : "";   // with the only property that matters here
  for (; *p; p++) { h ^= (unsigned char)*p; h *= 16777619u; }
  h %= 6u;
  *r = PALETA[h][0]; *g = PALETA[h][1]; *b = PALETA[h][2];
}

void rec_avatar(GfxRect a, const char *url, const char *nome, const char *id,
                float alfa) {
  GLuint foto = (url && url[0]) ? tex_obter_larg(url, a.w) : 0;
  // DARK SOCKET UNDERNEATH ALWAYS, like perfilsel.c: while the photo doesn't
  // arrive from the network, its place is a disc and not a hole with the panel's
  // background showing — and a round hole reads as a defect.
  gfx_rect(a, 0, GFX_DISCO, 0, 0, 0, 0, 0.09f, 0.09f, 0.10f, alfa);
  if (foto) {
    gfx_tex_aspect_atual = tex_aspecto(url);
    gfx_rect(a, foto, GFX_AVATAR, 0, 0, 0, 0, 1, 1, 1, alfa);
    gfx_tex_aspect_atual = 0.0f;
    return;
  }
  { float cr, cg, cb;
    char ini[8];
    TxtLinha l;
    recCorDoId(id && id[0] ? id : nome, &cr, &cg, &cb);
    gfx_rect(a, 0, GFX_DISCO, 0, 0, 0, 0, cr, cg, cb, alfa);
    recInicial(nome, ini, sizeof ini);
    l = txt_linha(a.w >= 48.0f ? TXT_CALLOUT : TXT_CAPTION2, ini, 255, 255, 255, 255);
    txt_desenhar_alpha(l, a.x + (a.w - l.w) * 0.5f, a.y + (a.h - l.h) * 0.5f, alfa); }
}

float rec_selo_tipo(float x, float y, const char *tipo, int escuro, float alfa) {
  // "Série" and "Filme" ARE ALREADY TABLE KEYS — the same ones metaTexto uses in
  // the Salvos tab. Reusing them is what makes the Social tab and the Salvos tab
  // say "Série" with the same word in any language.
  //
  // THE DRAWING IS THAT OF THE SINGLE TABLE (badges.h, 21/09/2026): neutral on
  // the panel, and the SOBRE_REALCE variant when the row is in focus — the
  // focus's light pill swallowed a white fill at 0.10, so `escuro` switches the
  // style and not just the color.
  int serie = tipo && !strncmp(tipo, "series", 6);
  return badge_desenhar(x, y, serie ? "Série" : "Filme",
                        escuro ? BADGE_SOBRE_REALCE : BADGE_NEUTRO, alfa);
}

float rec_selo_imdb(float x, float y, int nota, int escuro, float alfa) {
  // The brand from the single table: yellow #F5C518 and black "IMDb" everywhere
  // (home, Continue card, detail, here). The decimal separator by language
  // lives inside badge_imdb.
  return badge_imdb(x, y, nota, escuro, alfa);
}

void recomenda_desenhar(Uint32 agora) {
  float a, dy, x, y;
  char buf[320];
  (void)agora;
  if (cartaoEntrada < 0.002f) return;
  a = anim_suave(cartaoEntrada);
  dy = (1.0f - a) * 36.0f;

  gfx_cor((GfxRect){ 0, 0, NV_TELA_W, NV_TELA_H }, 0.0f, 0, 0, 0,
          0.72f * cartaoEntrada);
  { GfxRect c = { RC_X, RC_Y + dy, RC_W, RC_H };
    gfx_cor(c, 0.030f, 0.075f, 0.078f, 0.088f, 0.98f * a); }
  gfx_recorte(RC_X, RC_Y + dy, RC_W, RC_H);

  { GfxRect p = { RC_X + RC_PAD, RC_Y + dy + (RC_H - RC_POSTER_H) * 0.5f,
                  RC_POSTER_W, RC_POSTER_H };
    GLuint tex = cartaoItem.poster[0] ? tex_obter(cartaoItem.poster) : 0;
    if (tex) {
      gfx_tex_aspect_atual = tex_aspecto(cartaoItem.poster);
      gfx_rect(p, tex, GFX_CARD, 0.0f, 0.0f, 0.0f, 0.06f, 0, 0, 0, a);
      gfx_tex_aspect_atual = 0.0f;
    } else {
      gfx_cor(p, 0.06f, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G,
              NV_COR_ESQUELETO_B, a);
    } }

  x = RC_X + RC_PAD + RC_POSTER_W + 44.0f;
  y = RC_Y + dy + 66.0f;
  { TxtLinha t = txt_linha(TXT_CAPTION2, i18n("RECOMENDAÇÃO DE UM AMIGO"),
                           150, 154, 165, 255);
    txt_desenhar_alpha(t, x, y, a * 0.92f); y += t.h + 14.0f; }
  // THE FACE OF WHOEVER SENT IT NEXT TO THE NAME. It was only the name, and a
  // name alone on a card that appears at startup doesn't say who it is from until
  // the person READS — the photo says it before. Without a photo (Nuvio account)
  // the disc carries the initial, exactly as perfilsel.c does with a profile
  // without a photo.
  { GfxRect av = { x, y + 2.0f, RC_AVATAR, RC_AVATAR };
    float tx2 = x + RC_AVATAR + RC_AVATAR_GAP;
    rec_avatar(av, cartaoItem.deAvatar, cartaoItem.deNome, cartaoItem.de, a);
    // Whole format in i18n: in English the name comes before the verb and after the
    // object, and a phrase patched together here would come out in the wrong
    // order.
    snprintf(buf, sizeof buf, i18n("%s te recomendou"), cartaoItem.deNome);
    { TxtLinha t = txt_linha_corta(TXT_CALLOUT, buf, 200, 204, 214, 255,
                                   RC_W - (tx2 - RC_X) - RC_PAD);
      txt_desenhar_alpha(t, tx2, y + (RC_AVATAR - t.h) * 0.5f, a * 0.95f); }
    y += RC_AVATAR + 14.0f; }
  { TxtLinha t = txt_linha_corta(TXT_TITULO2, cartaoItem.titulo, 246, 247, 252,
                                 255, RC_W - (x - RC_X) - RC_PAD);
    txt_desenhar_alpha(t, x, y, a); y += t.h + 16.0f; }
  { const char *frase = rec_frase(&cartaoItem);
    if (frase[0]) {
      snprintf(buf, sizeof buf, "\xe2\x80\x9c%s\xe2\x80\x9d", frase);
      y += txt_bloco(TXT_BODY, buf, 214, 218, 228, x, y,
                     RC_W - (x - RC_X) - RC_PAD, 38.0f, a * 0.96f, 2) + 16.0f;
    } }
  // MOVIE OR SERIES, THE RATING AND THE WHEN, ON THE SAME LINE. They are the
  // three things you glance at and none of them deserves a row of its own —
  // together they cost the same 30px that the "há 2 h" alone used to cost.
  { float sx = x;
    sx += rec_selo_tipo(sx, y, cartaoItem.tipo, 0, a * 0.95f) + REC_SELO_GAP;
    { int ni = imdbep_nota_titulo(cartaoItem.imdb);
      float w = rec_selo_imdb(sx, y, ni > 0 ? ni : cartaoItem.nota, 0, a * 0.95f);
      if (w > 0.0f) sx += w + REC_SELO_GAP + 6.0f; }
    rec_quando_texto(buf, sizeof buf, cartaoItem.criado);
    if (buf[0]) {
      TxtLinha t = txt_linha(TXT_CAPTION, buf, 150, 154, 165, 255);
      txt_desenhar_alpha(t, sx, y + (REC_SELO_H - t.h) * 0.5f, a * 0.85f);
    } }

  y = RC_Y + dy + RC_H - 70.0f;
  { TxtLinha t = txt_linha(TXT_CAPTION2, i18n("OK para abrir"), 200, 204, 214, 255);
    txt_desenhar_alpha(t, x, y, a * 0.9f); }
  { TxtLinha t = txt_linha(TXT_CAPTION2, i18n("Voltar para depois"),
                           150, 154, 165, 255);
    txt_desenhar_alpha(t, RC_X + RC_W - RC_PAD - t.w, y, a * 0.85f); }
  gfx_sem_recorte();
}
