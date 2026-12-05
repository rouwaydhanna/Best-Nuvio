#include "streams.h"
#include "idioma.h"
#include "badges.h"
#include <pthread.h>
#include "rede.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "ajustes.h"   /* ajustes_qualidade: the "Maximum quality" ceiling */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "addons.h"
#include "marco.h"
#include "debrid.h"
#include "fonteauto.h"
#include "video.h"
#include "botoes.h"
#include "ponteiro.h"
#include "tex_cache.h"

#define FOLHA_W       1030.0f
#define FOLHA_LINHA   238.0f
#define FOLHA_TOPO    260.0f
#define FOLHA_AUDIO_W  88.0f
#define FOLHA_AUDIO_N   8
#define FOLHA_AUDIO_BAR 6.0f
#define FOLHA_AUDIO_GAP 5.0f
// Channel 0..255 saturated: the secondary inks add a step to the channel, and
// over a dark highlight the main one is already 255.
#define C8(v) ((v)>255?255:(v))

static Stream *lista;
static int n = 0;
#define AUTO_EXCL_MAX 32
static int automaticasExcluidas[AUTO_EXCL_MAX];
static int nAutomaticasExcluidas;
static pthread_mutex_t autoExclTrava = PTHREAD_MUTEX_INITIALIZER;
// Lock between the list and the verification threads (see Lote, below): the list swap
// and the threads' reads/writes in `lista[]` go through it.
static pthread_mutex_t verTrava = PTHREAD_MUTEX_INITIALIZER;
// Goes up with each new list, under verTrava. The verification compares before storing the
// resolved url: an index from one list is not valid in the next (see verificarUma).
static unsigned listaGeracao;
static int atual = -1, recarregar;
static char contexto[320];
static char tituloTela[160], logoTela[512], fundoTela[512];
// THE LIST'S TARGET — issue #101. See the long note in streams.h: `alvoPedido` is
// the stamp of the next request and `alvoLista` that of the list that is in memory.
// 64 is the same size app.c uses to build "tt1234567:99:99" and for
// the stalker/xtream channel ids, which are the largest that pass through here.
static char alvoPedido[64], alvoLista[64];
void stream_definir_alvo(const char *id) {
  snprintf(alvoPedido, sizeof alvoPedido, "%s", id ? id : "");
}
int stream_lista_do_alvo(const char *id) {
  if (!id || !*id || !alvoLista[0] || n < 1) return 0;
  return !strcmp(alvoLista, id);
}
void stream_definir_atual(int i) { atual = i >= 0 && i < n ? i : -1; }
int stream_atual(void) { return atual; }

// THE SOURCE THE PERSON HAD ALREADY CHOSEN for this title, when it exists
// in this list. Who finds it is fontepref.c (the equality rule lives there);
// here it is only an index that goes IN FRONT of the verification queue.
//
// Why a stored index and not a parameter of stream_primeira_boa: the
// verification runs on its own thread, fired by app.c with the list already ready,
// and adding a parameter would force the thread to carry the title id — which it
// does not have and should not need to have.
static int preferida = -1;
void stream_preferir(int i) { preferida = (i >= 0 && i < n) ? i : -1; }
int stream_preferida(void) { return preferida; }
static int automaticaExcluidaSemTrava(int indice) {
  int i;
  for (i = 0; i < nAutomaticasExcluidas; i++)
    if (automaticasExcluidas[i] == indice) return 1;
  return 0;
}
static int automaticaExcluida(int indice) {
  int resultado;
  pthread_mutex_lock(&autoExclTrava);
  resultado = automaticaExcluidaSemTrava(indice);
  pthread_mutex_unlock(&autoExclTrava);
  return resultado;
}
int stream_automatico_excluir(int indice) {
  int resultado = 0;
  pthread_mutex_lock(&autoExclTrava);
  if (indice >= 0 && indice < n && !automaticaExcluidaSemTrava(indice) &&
      nAutomaticasExcluidas < AUTO_EXCL_MAX) {
    automaticasExcluidas[nAutomaticasExcluidas++] = indice;
    resultado = 1;
  }
  pthread_mutex_unlock(&autoExclTrava);
  return resultado;
}
void stream_folha_contexto(const char *s) { snprintf(contexto, sizeof contexto, "%s", s ? s : ""); }
void stream_folha_identidade(const CatItem *item) {
  snprintf(tituloTela, sizeof tituloTela, "%s", item ? item->titulo : "");
  snprintf(logoTela, sizeof logoTela, "%s", item ? item->logo : "");
  snprintf(fundoTela, sizeof fundoTela, "%s", item ? item->backdrop : "");
}
int stream_folha_recarregar(void) { int r = recarregar; recarregar = 0; return r; }

static int aberta = 0, foco = 0, escolha = -1;
static float anim = 0.0f, rolagem = 0.0f;
// Speed of the 2nd-order scroll spring (anim_mola2): soft start
// and exponential tail, the SAME curve the home measures. The 1st-order one that was
// here started at max speed and the first frame already jumped 12%.
static float velRol = 0.0f;
// Highlight row, in ITEM units (2.4 = between the third and fourth). The
// highlight slides between rows instead of jumping: with a hard jump the sheet
// seemed to swap content on every key, and on a D-pad it is the highlight's continuity
// that says "still the same list, you just moved".


static const char *containerDa(const Stream *s) {
  if (s->mp4 || strstr(s->url, ".mp4") || strstr(s->rotulo, ".mp4")) return "MP4";
  if (strstr(s->url, ".mkv") || strstr(s->arquivo, ".mkv") || strstr(s->descricao, ".mkv")) return "MKV";
  if (strstr(s->url, ".m3u8") || strstr(s->rotulo, "HLS")) return "HLS";
  // THE KEY GOES THROUGH i18n HERE, and not in the caller. The other three returns
  // are acronyms identical in both languages (MP4, MKV, HLS) and have nothing to
  // translate; only this one is a word. It stayed raw because the caller builds the line
  // with snprintf and the i18n sweep does not cover function return values —
  // it showed up in the screenshot of the English album, with "ARQUIVO" in the middle of "Sources",
  // "Reload" and "Automatic pick".
  return i18n("ARQUIVO");
}

static Uint32 recebidaEm;
// Torrents the last list threw away for lack of debrid: with 0 in the list and
// this > 0, the cause of the empty sheet is "missing debrid account", not "the addons
// have none" (1.3.12: "145 torrents without debrid discarded" and an empty sheet).
static int descartadosSemDebrid;

Uint32 stream_idade_ms(void) {
  return recebidaEm ? SDL_GetTicks() - recebidaEm : 0xFFFFFFFFu;
}

void stream_definir_lista(const Stream *l, int qtd) {
  int i, k = 0;
  recebidaEm = SDL_GetTicks();
  Stream *nova = l && qtd > 0 ? malloc(sizeof(Stream) * (size_t)qtd) : NULL;
  if (l && qtd > 0 && !nova) return;
  // A torrent without url only stays if there is debrid to resolve it; otherwise it would be
  // a row that never plays (the web's shouldListStream).
  for (i = 0; i < qtd && nova; i++)
    if (l[i].url[0] || debrid_ativo()) nova[k++] = l[i];
  if (nova && qtd - k) printf("[fonte] %d torrents sem debrid descartados\n", qtd - k);
  descartadosSemDebrid = nova ? qtd - k : 0;
  pthread_mutex_lock(&verTrava);
  free(lista); lista = nova; n = nova ? k : 0; atual = -1;
  listaGeracao++;
  pthread_mutex_unlock(&verTrava);
  pthread_mutex_lock(&autoExclTrava);
  nAutomaticasExcluidas = 0;
  pthread_mutex_unlock(&autoExclTrava);
  // NEW LIST, OLD INDEX IS NOT VALID. The preferred one is a position in the
  // PREVIOUS list; kept, it would point to another source on the next episode —
  // the kind of defect that plays the wrong thing with no error in the log.
  preferida = -1;
  foco = 0;
  // THE LIST INHERITS THE REQUEST'S STAMP (issue #101). Whoever publishes is addons.c,
  // which only knows ITS target — and its own may already be stale when the
  // response arrives. The stamp comes from whoever asked, in app.c, and it is what lets
  // any consumer ask "is this list for the episode I want?".
  snprintf(alvoLista, sizeof alvoLista, "%s", alvoPedido);
}

void stream_invalidar(const char *porque) {
  if (n > 0) {
    printf("[fonte] %d fontes de %s descartadas: %s\n", n,
           alvoLista[0] ? alvoLista : "(sem alvo)", porque ? porque : "");
    fflush(stdout);
  }
  stream_definir_lista(NULL, 0);
  alvoLista[0] = 0;
}

int stream_n(void) {
  return n;
}

const Stream *stream_item(int i) {
  return i >= 0 && i < n ? &lista[i] : NULL;
}

// Score for the owner's rule, strongest to weakest:
//   MP4 4K Dolby Vision  >  4K Dolby Vision (any container)
//   >  4K  >  Dolby Vision  >  resolution  >  order of arrival
//
// Summing weights instead of comparing field by field keeps the rule in one place and
// readable: changing the preference means touching a number, not rewriting a chain
// of ifs where the order of the comparisons becomes the hidden rule.
// QUALITY CEILING CHOSEN IN SETTINGS, which until now was worth nothing.
//
// "Maximum quality" (Automatic / 4K / 1080p / 720p) was saved, synced
// with the account and read by NOBODY: `ajustes_qualidade()` had no consumer in
// source selection. Whoever set 1080p kept opening the 4K source — even
// on a live channel, where 4K is first in the addon's list and, on a connection
// that cannot sustain it, it is precisely the one that is slow or does not even open.
//
// Returns 0 for "no ceiling".
static int alturaMax(void) {
  const char *q = ajustes_qualidade();
  if (!q || !q[0]) return 0;
  if (!strcmp(q, "4K"))    return 2160;
  if (!strcmp(q, "1080p")) return 1080;
  if (!strcmp(q, "720p"))  return 720;
  return 0;                                  // "Automatica"
}

// 1 when the source fits the ceiling. A source WITHOUT a declared height fits: most
// channels state no resolution at all, and refusing what is unknown would leave the
// person with no source because of a field the addon did not fill in.
static int cabeNoTeto(const Stream *s) {
  int teto = alturaMax();
  return !teto || !s->altura || s->altura <= teto;
}

static long pontos(const Stream *s) {
  long p = 0;
  // DOLBY VISION ONLY SCORES IN MP4 — and this is measurement, not theory.
  //
  // Recorded on the owner's device (LG C9, webOS 4.10) playing an MKV that the addon
  // announced as DV:
  //   pipeline hdr: HDR10 (source DV=1)
  // THE TV DOWNGRADED to HDR10. It is the behavior already reported for Matroska —
  // webOS triggers native DV in MP4 and falls back to HDR10 in MKV — now confirmed
  // here instead of quoted.
  //
  // What this means in practice: in a profile 5 the base layer is NOT
  // HDR10-compatible (it is IPT-PQ), so decoding it as HDR10 produces
  // exactly the washed-out colors the owner reported. Preferring the DV version in
  // MKV was deliberately choosing the file that looks WORSE on this TV.
  //
  // There is no way to fix the decoding through the URI path: Kodi only
  // solves it by discarding the enhancement layer and rewriting the RPU, which requires
  // demuxing and feeding the pipeline by buffer — another project, already logged in
  // video.c. What IS within reach is to stop rewarding the source that does not work.
  if (s->mp4 && s->altura >= 2160 && s->dolbyVision) p += 100000;
  if (s->altura >= 2160)                             p +=  20000;
  if (s->mp4 && s->dolbyVision)                      p +=  10000;
  // MP4 AHEAD WITHIN THE SAME RESOLUTION BAND, at the owner's request (19/09):
  // on the LG, MP4 is the container that really plays Dolby Vision and the one that chokes the pipeline
  // least; between an MP4 and an MKV of the same height, the MP4. It stays
  // BELOW the 4K band (20000) on purpose: a 1080p MP4 does not jump
  // ahead of a 4K MKV — trading resolution for container is another decision.
  // Does not apply on Tizen: there AVPlay reads MKV without that downgrade.
#ifndef __EMSCRIPTEN__
  if (s->mp4)                                        p +=   5000;
#endif
  if (s->dolbyAtmos)                                 p +=   2000;
  p += s->altura;
  // ABOVE THE CEILING goes to the end of the queue, and not out of it: the ceiling is
  // a preference, not a filter. A list that only has 4K and with a 1080p ceiling
  // must keep playing — in 4K, with a log line saying why.
  if (!cabeNoTeto(s)) p -= 1000000;
  // NOT CACHED ON THE DEBRID goes after the cached ones, and also does not leave
  // the queue: the automatic mode prefers what PLAYS NOW. Record 1163 (1.3.12,
  // AIOStreams+TorBox): the verification accepted "⏳ FHD", the AIOStreams link
  // tells TorBox to download and returns an 8 s warning clip — which the
  // verification cannot distinguish from a movie. With the addon's own mark,
  // the cached one from the same list comes first. Smaller than the ceiling (1000000):
  // a cached one above the ceiling still loses to an uncached one within it,
  // as it already lost to any source within it.
  if (s->foraCache) p -= 500000;
  return p;
}

long stream_pontos(const Stream *s) { return s ? pontos(s) : 0; }
int  stream_cabe_no_teto(const Stream *s) { return s ? cabeNoTeto(s) : 1; }

// Warning address, not content address. These two were MEASURED on the device:
// AIOStreams sends to slate.m3u8/slate.mp4 ("This playback link couldn't be
// verified") when the link expired, and Debridio to downloading.mp4 when the
// file is not yet cached on Real-Debrid. Both are valid ~120s MP4s that PLAY
// NORMALLY — there is no error to detect, only the address.
static int enderecoDeAviso(const char *u) {
  return strstr(u, "downloading.mp4") || strstr(u, "/slate") ||
         strstr(u, "slate.mp4") || strstr(u, "slate.m3u8") ? 1 : 0;
}

// AN HLS PLAYLIST WITH NOT A SINGLE SEGMENT is a DEAD source, and it passed the
// verification.
//
// MEASURED on the LG, a FrostView channel the owner reported as "no longer plays": the
// proxy returns HTTP 200, `application/vnd.apple.mpegurl`, 98 bytes:
//     #EXTM3U
//     #EXT-X-VERSION:3
//     #EXT-X-TARGETDURATION:2
//     #EXT-X-MEDIA-SEQUENCE:0
//     #EXT-X-PLAYLIST-TYPE:LIVE
// Header and nothing else — no #EXTINF, no .ts, no variant. The
// origin (praia13.com) answers 522, meaning the channel went down and the proxy started
// serving a skeleton. rede_url_final only asks "does the URL resolve?", and it resolves:
// the source was marked OK, went to the pipeline, and webOS answered
// `errorCode 100 "Playing error"` — which is the symptom with no clue at all.
// Another channel from the same addon returns 1585 bytes and plays, so this separates
// a dead source from a live one on the same server.
//
// Only for .m3u8: the cost is a GET of a few KB on the source that was already going to be used, and
// it only happens for the candidate that got this far. MP4 is still judged by the
// address, as before.
static int playlistVazia(const char *url, const char *cabecalhos) {
  char *corpo;
  const char *vetor[8];
  char copia[512];
  long n = 0;
  int vazia, status = 0, nc = 0;
  if (!strstr(url, ".m3u8") && !strstr(url, "m3u8")) return 0;
  // The headers the addon required (behaviorHints.proxyHeaders). Without them a
  // CDN that checks Referer returns 403 — measured: 403 without, 200 with.
  if (cabecalhos && *cabecalhos) {
    char *l, *ctx = NULL;
    snprintf(copia, sizeof copia, "%s", cabecalhos);
    for (l = strtok_r(copia, "\n", &ctx); l && nc < 7; l = strtok_r(NULL, "\n", &ctx))
      vetor[nc++] = l;
  }
  vetor[nc] = NULL;
  corpo = rede_baixar_st(url, 8, nc ? vetor : NULL, &status);
  if (corpo) n = (long)strlen(corpo);
  if (!corpo) return 0;    // did not download: not proof of empty, let it through
  // A NON-2xx STATUS IS NOT AN EMPTY PLAYLIST — IT IS A REFUSAL, AND THE BODY IS THE
  // ERROR PAGE.
  //
  // This branch is the defect from the 17/09 report on the Samsung target. There the request
  // goes out through XHR, and the browser FORBIDS setting Referer, Origin and User-Agent:
  // the headers above are silently ignored and the CDN answers 403. The body of the
  // 403 (4.5 KB of HTML) came back as if it were the playlist, had no
  // #EXTINF, and the channel was marked "offline" BEFORE AVPlay tried —
  // and AVPlay is the one that actually knows how to send headers on the TV. The screen said "could
  // not open the source" without ever having tried to open it.
  //
  // Letting it through is right: this function exists to discard a provably
  // dead channel, and 403 does not prove that.
  if (status && (status < 200 || status >= 300)) {
    printf("[fonte] playlist respondeu HTTP %d, nao julgo (pode ser cabecalho que o player manda)\n",
           status);
    free(corpo);
    return 0;
  }
  // One segment (#EXTINF) or one variant (#EXT-X-STREAM-INF) is enough. The master
  // list only has variants; the media list only has segments.
  vazia = !strstr(corpo, "#EXTINF") && !strstr(corpo, "#EXT-X-STREAM-INF");
  if (vazia)
    printf("[fonte] playlist sem segmento (%ld B)\n", n);
  free(corpo);
  return vazia;
}

// VERIFYING THE CANDIDATES: IN SERIES, AND ONLY UP TO THE FIRST ONE THAT WORKS — #130.
//
// HISTORY, so nobody undoes this for speed. Up to 1.4.3 this was a
// batch of 4 threads over up to 8 candidates (+ the preferred one). The selection rule was
// the same ("the highest score that resolves"), except the 4 threads left TOGETHER
// and each, on finishing, took the next in the queue while the first still
// had no answer. With the first being a slow torrent on TorBox (cache,
// createtorrent, up to 3 looks at mylist, requestdl), the other three threads
// went through 4, 5, 6... Result on the #130 reporter's dashboard: SIX
// Lioness files loaded for ONE playback — and each one counts against the service's
// monthly quota.
//
// Checking a debrid candidate is not just asking. The GET with Range that
// rede_url_final does on the AIOStreams playback link is what makes
// AIOStreams add the torrent to the account; an infoHash with no url goes through
// debrid_resolver, which does createtorrent/addMagnet. In both cases the person's
// account gains a file.
//
// WHAT THE SERIES COSTS IN TIME: nothing, when the first one works — the batch also
// waited for the verdict of the FIRST IN ORDER before deciding (issue #61). Only
// when there are failures ahead of it do they start adding up instead of overlapping, and
// the typical failure (not cached, warning, 4xx) answers in seconds.
//
// The queue is built by fonteauto.c: in "First in list" mode it has ONE
// candidate, and no other URL is touched.
#define VER_MAX  16

// The list can be swapped by stream_definir_lista while a candidate is
// checked outside the lock. The generation says whether the index is still from the same list;
// without it, the resolved url of one episode would end up on the same-numbered row
// of the next episode.
typedef struct { unsigned geracao; int abortou; } Conferencia;

static int verificarUma(int i, Conferencia *c) {
  char fim[900], url[4096], cab[512];
  int fileIdx, ok = 0;
  char infoHash[48];
  pthread_mutex_lock(&verTrava);
  // Copy of what it needs, under the lock: outside it `lista[]` can be swapped.
  // List swapped from under us: the candidate no longer exists, and nothing after it
  // is worth checking — stopping here is what avoids touching a URL for nothing.
  if (listaGeracao != c->geracao || i >= n) {
    c->abortou = 1;
    pthread_mutex_unlock(&verTrava);
    return 0;
  }
  snprintf(url, sizeof url, "%s", lista[i].url);
  snprintf(cab, sizeof cab, "%s", lista[i].cabecalhos);
  snprintf(infoHash, sizeof infoHash, "%s", lista[i].infoHash);
  fileIdx = lista[i].fileIdx;
  pthread_mutex_unlock(&verTrava);

  if (!url[0] && infoHash[0]) {
    // Link fresh out of unrestrict: does not need the second trip below.
    if (debrid_resolver(infoHash, fileIdx, url, sizeof url)) {
      pthread_mutex_lock(&verTrava);
      if (listaGeracao == c->geracao && i < n) {
        snprintf(lista[i].url, sizeof lista[i].url, "%s", url);
        ok = 1;
      } else c->abortou = 1;
      pthread_mutex_unlock(&verTrava);
    } else printf("[fonte] %d torrent nao resolveu no debrid\n", i);
  } else if (!url[0]) {
    ok = 0;
  } else if (!rede_url_final(url, 10, fim, sizeof fim)) {
    printf("[fonte] %d nao resolveu\n", i);
  } else if (enderecoDeAviso(fim)) {
    printf("[fonte] %d e aviso (%.60s)\n", i, fim);
  } else if (playlistVazia(fim, cab)) {
    printf("[fonte] %d tem playlist vazia (canal fora do ar)\n", i);
  } else ok = 1;
  return ok;
}

// fonteauto_primeira does not know about a swapped list: after an
// aborted check, the following candidates "fail" without touching the network.
static int verificarOuParar(int i, void *u) {
  Conferencia *c = u;
  return c->abortou ? 0 : verificarUma(i, c);
}
// A candidate that did not work leaves THIS list's queue: the next pick (the
// resend from tentarProximaFonteVOD in app.c) does not check it again —
// it would be one more file on the debrid dashboard for a source already known to be bad.
static void falhouUma(int i, void *u) {
  Conferencia *c = u;
  if (!c->abortou) stream_automatico_excluir(i);
}

unsigned stream_lista_geracao(void) {
  unsigned g;
  pthread_mutex_lock(&verTrava);
  g = listaGeracao;
  pthread_mutex_unlock(&verTrava);
  return g;
}

int stream_resolver_escolhida(int i, unsigned geracao, char *url, unsigned nu,
                              char *servico, unsigned ns, int *pct) {
  char infoHash[48];
  int fileIdx, r;
  if (url && nu) url[0] = 0;
  if (!url || !nu) return 0;
  pthread_mutex_lock(&verTrava);
  if (listaGeracao != geracao || i < 0 || i >= n) {
    pthread_mutex_unlock(&verTrava);
    return -1;
  }
  // Already resolved (by the automatic mode, or by an earlier choice from this list):
  // it is the ready url, no trip to the network.
  if (lista[i].url[0]) {
    snprintf(url, nu, "%s", lista[i].url);
    pthread_mutex_unlock(&verTrava);
    return 1;
  }
  snprintf(infoHash, sizeof infoHash, "%s", lista[i].infoHash);
  fileIdx = lista[i].fileIdx;
  pthread_mutex_unlock(&verTrava);
  if (!infoHash[0]) return 0;

  r = debrid_resolver_escolhido(infoHash, fileIdx, url, nu, servico, ns, pct);
  if (r == 1) {
    pthread_mutex_lock(&verTrava);
    if (listaGeracao == geracao && i < n)
      snprintf(lista[i].url, sizeof lista[i].url, "%s", url);
    else r = -1;
    pthread_mutex_unlock(&verTrava);
    if (r < 0) url[0] = 0;
  } else if (r == DEBRID_BAIXANDO) {
    printf("[fonte] %d torrent escolhido esta baixando no %s (%d%%)\n", i,
           servico && servico[0] ? servico : "debrid", pct ? *pct : -1);
  } else {
    printf("[fonte] %d torrent escolhido nao resolveu no debrid\n", i);
  }
  return r;
}

int stream_primeira_boa(int tentativas) {
  int fila[VER_MAX], nf, q, tocadas = 0, escolhida, total, pref;
  int modo = ajustes_fonte_primeira() ? FONTEAUTO_PRIMEIRA : FONTEAUTO_MELHOR;
  long *pts;
  unsigned char *acima, *excl;
  Conferencia c = { 0, 0 };
  tentativas = fonteauto_tentativas(modo, tentativas);
  pthread_mutex_lock(&verTrava);
  total = n;
  pref = preferida;
  c.geracao = listaGeracao;
  if (total < 1) { pthread_mutex_unlock(&verTrava); return -1; }
  if (tentativas > total) tentativas = total;
  if (tentativas > VER_MAX) tentativas = VER_MAX;
  pts = malloc(sizeof *pts * (size_t)total);
  acima = calloc((size_t)total, 1);
  excl = calloc((size_t)total, 1);
  if (!pts || !acima || !excl) {
    pthread_mutex_unlock(&verTrava);
    free(pts); free(acima); free(excl);
    return -1;
  }
  for (q = 0; q < total; q++) {
    pts[q] = pontos(&lista[q]);
    acima[q] = (unsigned char)!cabeNoTeto(&lista[q]);
    excl[q] = (unsigned char)automaticaExcluida(q);
  }
  pthread_mutex_unlock(&verTrava);
  nf = fonteauto_fila(modo, total, pref, pts, acima, excl, tentativas, fila);
  free(pts); free(acima); free(excl);
  if (nf < 1) return -1;

  marco("fonte: verificacao inicio");
  escolhida = fonteauto_primeira(fila, nf, verificarOuParar, falhouUma, &c, &tocadas);
  if (c.abortou) escolhida = -1;
  marco(escolhida >= 0 ? "fonte: verificacao ok" : "fonte: verificacao sem resultado");
  printf("[fonte] verificacao (%s): %d de %d candidata(s) conferida(s)%s\n",
         modo == FONTEAUTO_PRIMEIRA ? "primeira da lista" : "melhor fonte",
         tocadas, nf, c.abortou ? ", lista trocada no meio" : "");
  if (escolhida >= 0) printf("[fonte] %d ok\n", escolhida);
  return escolhida;
}

// THE FIRST CHANNEL SOURCE THAT IS ALIVE, checked in parallel and by
// PLAYLIST, not by pipeline.
//
// MEASURED on the LG, a FrostView channel with six dead candidates: the channel went
// STRAIGHT to the first in the list and app.c's watchdog gave 12 s to each one
// before moving to the next — 12, 24, 36, 48, 60 s in the log, almost two
// minutes until playing. And the deadline cannot be short: 12 s is what a LIVE channel
// takes to open on a heavy 4K.
//
// The cheap part here is that a dead source gives itself away in HALF A SECOND: the proxy
// answers 200 with a 98-byte playlist, header and no segment (see
// playlistVazia). So, instead of waiting for the pipeline to fail, we ask for the
// playlist — the candidates in parallel, and the first live one goes to the player.
//
// LIST ORDER, and not score: for a live channel the addon already sends
// FHD/HD/SD sorted, and that order is its ranking. (The movie path, in
// stream_primeira_boa, still goes by score.)
//
// Does NOT call rede_url_final: the channel link goes through neither debrid nor
// an expiry redirect, and that call costs another request with a 10 s
// timeout. Here the only request is the playlist's own, with 5 s.
// 8 threads and not 4: the whole check must fit in a single round, otherwise the
// second batch takes another CANAL_PRAZO_S. They are requests of a few KB.
#define CANAL_FIOS   8
// 3 s. MEASURED on the LG: a live channel returns the playlist in 0.5 s; the proxy that
// hung does not return in 5, 12 or 30 (curl from the device itself: `http=000`,
// zero bytes). Waiting longer only postpones the inevitable — and this deadline counts IN FULL in the
// time the person spends staring at the black screen when the channel is down.
#define CANAL_PRAZO_S 3
static int canalProx, canalN;
// Class of each candidate: 0 = not checked yet, 1 = ALIVE (playlist with
// segment), 2 = DEAD (answered without segment), 3 = MUTE (did not answer),
// 4 = UNCERTAIN (answered with a large body that is not a playlist — see fioCanal).
static unsigned char *canalClasse;
static int classeEscolhida;
// THE WHOLE QUEUE, and not just the first. MEASURED on the C9 on 25/09 (HBO Mundi,
// FrostView, 7 sources): the probe gave 2 "dead" (the 4K among them) and 5 mute,
// chose 1 and the watchdog followed `canalFonteIdx + 1` — 1, 2, 3... and 0,
// which was the ONLY one that opened (11.8 s until loadCompleted, picked by hand
// in the sheet), never got in. Now the probe leaves the order of attempts ready
// and the watchdog walks through it; the dead one goes to the end, but it goes.
#define CANAL_ORDEM_MAX 64
static int canalOrdem[CANAL_ORDEM_MAX], canalOrdemN;
static unsigned char canalOrdemClasse[CANAL_ORDEM_MAX];
static unsigned canalOrdemGeracao;
static int canalInformativa;
static pthread_mutex_t canalTrava = PTHREAD_MUTEX_INITIALIZER;

// Above this, a response without a segment is UNCERTAIN, not dead (see fioCanal).
#define CANAL_MORTA_MAX_B 4096

// Only the body's TYPE, for the log — never the content: a channel playlist carries
// the provider's user and password in the segment urls.
static const char *tipoCorpo(const char *c) {
  if (strstr(c, "#EXTM3U")) return "m3u";
  if (strstr(c, "<MPD") || strstr(c, "<mpd")) return "mpd";
  if (strstr(c, "<html") || strstr(c, "<HTML") || strstr(c, "<!DOCTYPE") ||
      strstr(c, "<!doctype")) return "html";
  if (c[0] == '{' || c[0] == '[') return "json";
  return "outro";
}

static void *fioCanal(void *u) {
  (void)u;
  for (;;) {
    int meu;
    char *corpo;
    long n = 0;
    pthread_mutex_lock(&canalTrava);
    if (canalProx >= canalN) { pthread_mutex_unlock(&canalTrava); return NULL; }
    meu = canalProx++;
    pthread_mutex_unlock(&canalTrava);
    if (!lista[meu].url[0]) { canalClasse[meu] = 2; continue; }
    { const char *vetor[8];
      char copia[512];
      int nc = 0, status = 0;
      if (lista[meu].cabecalhos[0]) {
        char *l, *ctx = NULL;
        snprintf(copia, sizeof copia, "%s", lista[meu].cabecalhos);
        for (l = strtok_r(copia, "\n", &ctx); l && nc < 7; l = strtok_r(NULL, "\n", &ctx))
          vetor[nc++] = l;
      }
      vetor[nc] = NULL;
      corpo = rede_baixar_st(lista[meu].url, CANAL_PRAZO_S, nc ? vetor : NULL, &status);
      if (corpo) n = (long)strlen(corpo);
      // A REFUSAL IS NOT DEATH, WHEN THE ADDON ASKED FOR HEADERS.
      //
      // This is the path of the 17/09 report: a channel shows up in the guide and vanishes
      // on opening, with "could not open the source". Measured against the
      // reporter's addon: the CDN answers 403 without Referer/Origin/User-Agent and 200 with
      // them. The 403 body — 4.5 KB of HTML — arrived here, had no
      // #EXTINF, and the channel became class 2 (DEAD). All dead, none left
      // to play, error on screen.
      //
      // On the Samsung target this is not solved by sending the header from here: the
      // request goes out through XHR and the browser FORBIDS setting Referer, Origin and
      // User-Agent — they are headers controlled by the agent. The one that knows how to send them
      // on the TV is AVPlay, which is native. That is, this probe IS NOT AN AUTHORITY
      // on this source: it answers 403 to us and 200 to the player.
      //
      // So, when the addon DECLARED headers and the response was a refusal,
      // the source goes in as ALIVE and the player decides. With no declared
      // header, 403 still counts as dead — there the probe and the player
      // see the same thing.
      if (corpo && status >= 400 && lista[meu].cabecalhos[0]) {
        canalClasse[meu] = 1;
        printf("[fonte] %d respondeu HTTP %d, mas o addon exige cabecalho: quem decide e o player\n",
               meu, status);
        free(corpo);
        continue;
      }
    }
    if (!corpo) {
      // MUTE. MEASURED on the LG with the device's own curl: these FrostView proxy
      // URLs return NOTHING — `http=000`, 12 s of waiting, zero bytes.
      // It is not the home network: another URL on the same host answers 200 in 0.5 s.
      // A source that does not deliver the playlist within CANAL_PRAZO_S will not
      // deliver a segment to the pipeline either, so it falls to last resort — but it is
      // NOT discarded, because a truly bad network would look like this.
      canalClasse[meu] = 3;
      printf("[fonte] %d muda: playlist nao respondeu em %ds\n", meu, CANAL_PRAZO_S);
    } else if (strstr(corpo, "#EXTINF") || strstr(corpo, "#EXT-X-STREAM-INF")) {
      canalClasse[meu] = 1;
    } else if (n > CANAL_MORTA_MAX_B) {
      // TOO BIG TO BE THE KNOWN DEAD ONE. The measured dead one is a
      // 98 B playlist, header and nothing. On the C9 on 25/09 the HBO Mundi 4K
      // returned 71751 B without #EXTINF to the probe and PLAYED when picked by hand
      // (a relay that was still warming up, or a format the probe does not read).
      // A large body with no HLS mark proves nothing: the player decides.
      canalClasse[meu] = 4;
      printf("[fonte] %d incerta: %ld B sem segmento (%s); quem decide e o player\n",
             meu, n, tipoCorpo(corpo));
    } else {
      canalClasse[meu] = 2;
      printf("[fonte] %d morta: playlist com %ld B e nenhum segmento (%s)\n", meu, n,
             tipoCorpo(corpo));
    }
    free(corpo);
  }
}

int stream_canal_primeira_viva(int tentativas) {
  int total = stream_n(), q, criados = 0, escolhida = -1;
  pthread_t fios[CANAL_FIOS];
  if (total < 1) return -1;
  if (tentativas < 1 || tentativas > total) tentativas = total;
  canalClasse = calloc((size_t)tentativas, 1);
  if (!canalClasse) return -1;
  marco("canal: conferindo playlists");
  canalProx = 0; canalN = tentativas;
  for (q = 0; q < CANAL_FIOS && q < tentativas; q++)
    if (pthread_create(&fios[criados], NULL, fioCanal, NULL) == 0) criados++;
  if (!criados) fioCanal(NULL);
  for (q = 0; q < criados; q++) pthread_join(fios[q], NULL);

  // PREFERENCE BY CLASS, and within the class by ADDON ORDER — which for a live
  // channel is its ranking (FHD/HD/SD). Alive beats mute; mute beats nothing. Dead is not picked: it ALREADY
  // answered without a segment — but it stays at the end of the watchdog's queue (canalOrdem), because "dead" by the probe
  // has already played through the player.
  // Preference order: alive within the ceiling, alive above the ceiling, mute within
  // the ceiling, mute. The ceiling never takes the last source off the table.
  // The same rule builds the WHOLE QUEUE: alive, uncertain, mute (each one within
  // the ceiling before above it), the dead one last and, after the checked ones,
  // those that were left out of the probe in the addon's order. The chosen one is the head of
  // the queue, if it is not dead.
  { static const unsigned char ordemClasse[] = { 1, 4, 3, 2 };
    int c, t;
    canalOrdemN = 0;
    for (c = 0; c < 4; c++)
      for (t = 1; t >= 0; t--)
        for (q = 0; q < tentativas && canalOrdemN < CANAL_ORDEM_MAX; q++)
          if (canalClasse[q] == ordemClasse[c] && cabeNoTeto(&lista[q]) == t) {
            canalOrdemClasse[canalOrdemN] = canalClasse[q];
            canalOrdem[canalOrdemN++] = q;
          }
    for (q = tentativas; q < total && canalOrdemN < CANAL_ORDEM_MAX; q++) {
      canalOrdemClasse[canalOrdemN] = 0;
      canalOrdem[canalOrdemN++] = q;
    }
    pthread_mutex_lock(&verTrava);
    canalOrdemGeracao = listaGeracao;
    pthread_mutex_unlock(&verTrava);
    canalInformativa = 0;
    for (q = 0; q < tentativas; q++) if (canalClasse[q] == 1) canalInformativa = 1;
    if (canalOrdemN > 0 && canalOrdemClasse[0] != 2) escolhida = canalOrdem[0];
  }
  if (escolhida >= 0 && !cabeNoTeto(&lista[escolhida]))
    printf("[fonte] canal: nenhuma fonte dentro do teto de %dp; usando %dp\n",
           alturaMax(), lista[escolhida].altura);
  { int vivas = 0, mortas = 0, mudas = 0;
    int incertas = 0;
    for (q = 0; q < tentativas; q++) {
      if (canalClasse[q] == 1) vivas++;
      else if (canalClasse[q] == 2) mortas++;
      else if (canalClasse[q] == 3) mudas++;
      else if (canalClasse[q] == 4) incertas++;
    }
    printf("[fonte] canal: %d viva(s), %d incerta(s), %d morta(s), %d muda(s) de %d; escolhida %d\n",
           vivas, incertas, mortas, mudas, tentativas, escolhida); }
  marco(escolhida >= 0 ? "canal: fonte escolhida por playlist"
                       : "canal: nenhuma playlist utilizavel");
  // THE CHOSEN ONE'S CLASS stays available to the caller: a MUTE source that
  // got in for lack of options does not deserve the same deadline as an alive one. See
  // stream_canal_classe_escolhida and the watchdog in app.c.
  classeEscolhida = (escolhida >= 0) ? canalClasse[escolhida] : 0;
  free(canalClasse); canalClasse = NULL;
  return escolhida;
}

int stream_canal_classe_escolhida(void) { return classeEscolhida; }

static int ordemValida(void) {
  int ok;
  pthread_mutex_lock(&verTrava);
  ok = canalOrdemN > 0 && canalOrdemGeracao == listaGeracao;
  pthread_mutex_unlock(&verTrava);
  return ok;
}

int stream_canal_proxima(int atualIdx) {
  int q;
  if (ordemValida())
    for (q = 0; q < canalOrdemN; q++)
      if (canalOrdem[q] == atualIdx) return q + 1 < canalOrdemN ? canalOrdem[q + 1] : -1;
  // No queue (a list that did not go through the probe, or an index outside it): the addon's
  // order, as it always was.
  return atualIdx + 1 < stream_n() ? atualIdx + 1 : -1;
}

int stream_canal_prazo_longo(int idx) {
  int q;
  // A probe that found NO live one reported nothing: all mute/uncertain
  // is what you see when the relay is slow (HBO Mundi, 25/09: curl 28 at 3 s on
  // all, and the 4K opened in 11.8 s). There the short deadline only guaranteed failure.
  if (!ordemValida() || !canalInformativa) return 1;
  for (q = 0; q < canalOrdemN; q++)
    if (canalOrdem[q] == idx) return canalOrdemClasse[q] == 1 || canalOrdemClasse[q] == 4;
  return 1;
}

int stream_automatico(void) {
  if (!stream_n()) return -1;
  int melhor = -1;
  long maior = 0;
  for (int i = 1; i < n; i++) {
    if (automaticaExcluida(i)) continue;
    long p = pontos(&lista[i]);
    // `>` and not `>=`: on a tie the FIRST in the list stays, which is the order in which
    // the addon returned it — and it usually knows something the score does not see.
    if (melhor < 0 || p > maior) { maior = p; melhor = i; }
  }
  if (!automaticaExcluida(0) && (melhor < 0 || pontos(&lista[0]) > maior))
    melhor = 0;
  return melhor;
}


// Control zones: actions, addons, type, resolution, results.
static int grupo, filtro, tipoFiltro, qualidadeFiltro, filtroAux;
static int filtrosAbertos;
static float deslocAddon, velAddon;
#define FONTES_PROVEDORES_MAX 128
static char provedores[FONTES_PROVEDORES_MAX][96];
static int nProvedores;

static const char *nomeAddonFonte(const Stream *s) {
  // A source's provider field may be shorter than the installed
  // addon name (for example, "AIOStreams" vs "AIOStreams | Original Language").
  return s->addonNome[0] && strcmp(s->addonNome, "Plugin")
           ? s->addonNome : s->provedor;
}

static int passaFiltro(int i) {
  const Stream *s = &lista[i];
  if (filtro && strcmp(nomeAddonFonte(s), provedores[filtro])) return 0;
  // infoHash identifies the torrent origin even after debrid resolves the URL.
  if (tipoFiltro == 1 && !s->infoHash[0]) return 0;
  if (tipoFiltro == 2 && s->infoHash[0]) return 0;
  if (qualidadeFiltro == 1 && s->altura < 2160) return 0;
  if (qualidadeFiltro == 2 && (s->altura < 1080 || s->altura >= 2160)) return 0;
  if (qualidadeFiltro == 3 && (s->altura < 720 || s->altura >= 1080)) return 0;
  if (qualidadeFiltro == 4 && (s->altura <= 0 || s->altura >= 720)) return 0;
  return 1;
}

static void atualizarProvedores(void) {
  nProvedores = 1;
  snprintf(provedores[0],sizeof provedores[0],"Todos");
  for (int i=0;i<n;i++) {
    int j;
    const char *nome = nomeAddonFonte(&lista[i]);
    for(j=1;j<nProvedores;j++) if(!strcmp(provedores[j],nome)) break;
    if(j==nProvedores && nProvedores<FONTES_PROVEDORES_MAX)
      snprintf(provedores[nProvedores++],96,"%s",nome);
  }
  // The list above only contains addons that returned at least one valid source.
  // Two AIOStreams installations may exist and only one answer for the
  // title: keeping both here allows selecting the second and seeing zero sources,
  // instead of making it look uninstalled. Live channels query only
  // the origin addon, so the other installations are not added there.
  { const char *tipo = addons_tipo_alvo();
    if (!strcmp(tipo, "movie") || !strcmp(tipo, "series"))
      for (int i=0; i<addons_n() && nProvedores<FONTES_PROVEDORES_MAX; i++) {
        if (!addons_ativo(i) || !addons_fornece(i, ADD_STREAM)) continue;
        const char *nome = addons_nome(i);
        int j;
        for (j=1; j<nProvedores; j++) if (!strcmp(provedores[j], nome)) break;
        if (j==nProvedores)
          snprintf(provedores[nProvedores++],96,"%s",nome);
      }
  }
  if(filtro>=nProvedores) filtro=0;
}
static float larguraAddon(int i) {
  if (nProvedores <= 4)
    return (FOLHA_W-80.0f-(nProvedores-1)*12.0f)/nProvedores;
  return i ? 232.0f : 108.0f;
}
static int filtrado(int linha) {
  for(int i=0,j=0;i<n;i++)
    if(passaFiltro(i))
      if(j++==linha) return i;
  return -1;
}
static int nFiltrados(void) {
  int k=0;
  for(int i=0;i<n;i++) if(passaFiltro(i)) k++;
  return k;
}

// The source focus follows the same primary button as the menu: clean accent fill and
// a soft halo behind the target, with no gradient, translucency or glass reflection.
static void corFocoFonte(float *r, float *g, float *b) {
  ajustes_acento(r, g, b);
}

static void focoFonte(GfxRect r, float raio, float alfa) {
  float sr, sg, sb;
  if (alfa <= 0.01f) return;
  corFocoFonte(&sr, &sg, &sb);
  // Row rectangles are tall; half the pill's intensity keeps the
  // light visible without spreading a stain across several neighboring cards.
  botao_luz(r, 0.55f, alfa);
  gfx_cor(r, raio, sr, sg, sb, alfa);
}

// "NOW PLAYING" EQUALIZER. The native player does not expose per-frame audio
// amplitude, so this does NOT pretend to be a meter: it is a discreet visual
// signature that the source is active. The motion uses only already existing primitives
// and the draw clock; no allocation, texture or new thread.
static void desenharAudioBars(float x, float y, float alfa, int focado,
                              Uint32 agora) {
  static const float parado[FOLHA_AUDIO_N] = { .35f, .58f, .82f, .52f, .72f, .44f, .64f, .48f };
  float cr, cg, cb;
  int i;
  ajustes_acento_tinta(&cr, &cg, &cb);
  if (focado) cr = cg = cb = ajustes_acento_tinta(NULL, NULL, NULL);
  for (i = 0; i < FOLHA_AUDIO_N; i++) {
    float nivel = parado[i];
    float h;
    if (!ajustes_animacoes_reduzidas())
      nivel = .22f + .78f * (.5f + .5f * sinf((float)agora * .0042f + i * .82f));
    h = 10.0f + nivel * 32.0f;
    gfx_cor((GfxRect){ x + i * (FOLHA_AUDIO_BAR + FOLHA_AUDIO_GAP),
                       y + 42.0f - h, FOLHA_AUDIO_BAR, h },
            .5f, cr, cg, cb, alfa * .92f);
  }
}

void stream_folha_abrir(void) {
  int excl;
  aberta=1; escolha=-1; foco=0; grupo=3; filtro=0;
  filtrosAbertos=0;
  deslocAddon=velAddon=0;
  tipoFiltro=0; qualidadeFiltro=0; filtroAux=0; recarregar=0;
  atualizarProvedores();
  if(atual>=0) foco=atual;
  rolagem=0;velRol=0;
  // THE SHEET'S COUNT IN THE LOG (#132). The log had "[addons] X: N sources" and
  // "[addons] total N" on one side and nothing of what the sheet showed on the other: a
  // report of "only 1 source listed" had no way to say whether the drop was in the
  // addon, in the discard of torrents without debrid, or in the sheet.
  pthread_mutex_lock(&autoExclTrava);
  excl = nAutomaticasExcluidas;
  pthread_mutex_unlock(&autoExclTrava);
  printf("[fonte] folha: %d de %d na lista (%d addon(s); %d torrent(s) sem debrid "
         "descartado(s); %d ja recusada(s) pelo automatico, continuam na folha)\n",
         nFiltrados(), n, nProvedores - 1, descartadosSemDebrid, excl);
  fflush(stdout);
}
int stream_folha_aberta(void) { return aberta; }
int stream_folha_n(void) { return nFiltrados(); }
void stream_folha_evento(const SDL_Event *e) {
  if(!aberta || e->type!=SDL_KEYDOWN) return;
  SDL_Keycode k=e->key.keysym.sym;
  if(k==SDLK_ESCAPE || k==SDLK_AC_BACK || k==SDLK_BACKSPACE || k==SDLK_DELETE) {
    if(filtrosAbertos) { filtrosAbertos=0; grupo=3; foco=0; }
    else aberta=0;
    return;
  }
  if(k==SDLK_r) {recarregar=1;return;}
  int nf=nFiltrados();
  if(!filtrosAbertos) {
    if(k==SDLK_UP) {
      if(grupo==3 && foco>0) foco--;
      else if(grupo==3) grupo=0;
      else { grupo=-1; foco=0; }
    } else if(k==SDLK_DOWN) {
      if(grupo==-1) grupo=0;
      else if(grupo==0) { grupo=3; foco=0; }
      else if(foco<nf-1) foco++;
    } else if(grupo==-1 && (k==SDLK_LEFT || k==SDLK_RIGHT)) {
      foco=k==SDLK_RIGHT?1:0;
    } else if(grupo==0 && (k==SDLK_LEFT || k==SDLK_RIGHT)) {
      filtro+=k==SDLK_RIGHT?1:-1;
      if(filtro<0) filtro=0;
      if(filtro>=nProvedores) filtro=nProvedores-1;
      foco=0;rolagem=0;velRol=0;
    } else if(k==SDLK_RETURN || k==SDLK_KP_ENTER) {
      if(grupo==-1 && foco==0) { filtrosAbertos=1; grupo=1; filtroAux=tipoFiltro; foco=0; }
      else if(grupo==-1) { recarregar=1; grupo=3; foco=0; }
      else if(grupo==0) { grupo=3; foco=0; }
      else { escolha=filtrado(foco); if(escolha>=0) aberta=0; }
    }
    return;
  }
  if(k==SDLK_UP) {
    if(grupo==2) { grupo=1; filtroAux=tipoFiltro; }
    else if(grupo==-1) { grupo=2; filtroAux=qualidadeFiltro; }
  }
  if(k==SDLK_DOWN) {
    if(grupo==1) { grupo=2; filtroAux=qualidadeFiltro; }
    else if(grupo==2 && video_pode_forcar_sdr()) { grupo=-1; foco=0; }
  }
  if((grupo==1 || grupo==2) && (k==SDLK_LEFT || k==SDLK_RIGHT)) {
    filtroAux+=k==SDLK_RIGHT?1:-1;
    if(filtroAux<0) filtroAux=0;
    if(filtroAux>(grupo==1?2:4)) filtroAux=grupo==1?2:4;
  }
  if(k==SDLK_RETURN || k==SDLK_KP_ENTER) {
    if(grupo==-1) {
      // The image comes back (or not) on the player's own screen.
      if (video_pode_forcar_sdr()) { video_forcar_sdr(); aberta=0; }
    }
    else if(grupo==1) {
      tipoFiltro=filtroAux;
      foco=0;rolagem=0;velRol=0;
    }
    else if(grupo==2) {
      qualidadeFiltro=filtroAux;
      foco=0;rolagem=0;velRol=0;
    }
  }
}
void stream_folha_atualizar(float dt, Uint32 agora) {
  (void)agora;
  anim=anim_mola(anim,aberta?1:0,dt,NV_MOLA_TELA);
  atualizarProvedores();
  // Keeps the selected addon within range and allows reaching the last one.
  {
    float total=0,inicio=0;
    for(int i=0;i<nProvedores;i++) total+=larguraAddon(i)+(i?12.0f:0);
    for(int i=0;i<filtro;i++) inicio+=larguraAddon(i)+12.0f;
    float largura=larguraAddon(filtro);
    float visivel=FOLHA_W-80.0f;
    float alvo=inicio+(largura-visivel)*.5f;
    float max=total-visivel;
    if(max<0) max=0;
    if(alvo<0) alvo=0;
    if(alvo>max) alvo=max;
    deslocAddon=anim_mola2(&velAddon,deslocAddon,alvo,dt,NV_MOLA2_SCROLL);
  }
  int nf=nFiltrados();
  if(filtrosAbertos) return;
  if(grupo==3 && foco>=nf) foco=nf>0?nf-1:0;
  if(grupo!=3) return;
  float area=NV_TELA_H-FOLHA_TOPO-32;
  float max=nf*FOLHA_LINHA-area;
  float alvo=foco*FOLHA_LINHA-(area-FOLHA_LINHA)*.5f;
  if(alvo>max) alvo=max;
  if(alvo<0) alvo=0;
  rolagem=anim_mola2(&velRol,rolagem,alvo,dt,NV_MOLA2_SCROLL);
}
int stream_folha_escolheu(int *out) {
  if(escolha<0) return 0;
  if(out) *out=escolha;
  escolha=-1;return 1;
}
// POINTER (#99): the same variables as the arrows (group, focus, filter). The
// provider only switches on CLICK — switching on hover would change the list
// under the hand. Clicking outside the panel closes it, like Back.
static void ponteiroFolhaBotao(int i, int b) { (void)b; grupo = -1; foco = i; }
static void ponteiroFolhaSemHdr(int i, int b) { (void)i; (void)b; grupo=-1; foco=0; }
static void ponteiroFolhaLinha(int row, int b) { (void)b; grupo = 3; foco = row; }
static void ponteiroFolhaFiltro(int i, int b) {
  (void)b;
  if (i < 0 || i >= nProvedores) return;
  filtro = i; foco = 0; rolagem = 0; grupo = 0;
}
static void ponteiroFolhaAux(int i, int b) {
  (void)b;
  if(i<0 || i>7) return;
  grupo=i<3?1:2;
  filtroAux=i<3?i:i-3;
  if(i<3) tipoFiltro=i; else qualidadeFiltro=i-3;
  foco=0;rolagem=0;velRol=0;
}
static void ponteiroFolhaFora(int a, int b) {
  (void)a; (void)b;
  if(filtrosAbertos) { filtrosAbertos=0; grupo=3; foco=0; }
  else aberta=0;
}

void stream_folha_desenhar(Uint32 agora) {
  if(anim<.005f) return;
  const float x=NV_TELA_W-FOLHA_W-36.0f;
  GfxRect tela={0,0,NV_TELA_W,NV_TELA_H};
  // Full-screen visual route: the art identifies the title, and the readable
  // content sits in its own column. The list no longer covers the detail.
  gfx_cor(tela,0,.025f,.027f,.033f,anim);
  if (fundoTela[0]) {
    GLuint arte=tex_obter_hero(fundoTela);
    if (arte) {
      gfx_tex_aspect_atual=tex_aspecto(fundoTela);
      gfx_rect(tela,arte,GFX_CARD,0,0,0,0,0,0,0,anim);
      gfx_tex_aspect_atual=0;
    }
  }
  gfx_cor(tela,0,.008f,.009f,.012f,.80f*anim);
  gfx_cor((GfxRect){0,0,x-20,NV_TELA_H},0,.012f,.014f,.019f,.56f*anim);
  gfx_cor((GfxRect){x+14,162,FOLHA_W-28,NV_TELA_H-184},.026f,
          .047f,.051f,.060f,.95f*anim);
  txt_desenhar_alpha(txt_linha(TXT_COND_PAINEL_TITULO,"Fontes",240,241,243,255),x+40,52,anim);
  { char total[40];
    snprintf(total,sizeof total,i18n("%d fontes"),nFiltrados());
    txt_desenhar_alpha(txt_linha(TXT_COND_PG_FIM,total,165,170,180,255),x+203,67,anim); }
  {
    GLuint marca=logoTela[0]?tex_obter_larg_qualquer(logoTela,610):0;
    if(marca) {
      float aspect=tex_aspecto(logoTela),w=610,h=aspect>0?w/aspect:160;
      if(h>205){h=205;w=h*aspect;}
      gfx_rect((GfxRect){(x-w)*.5f,402,w,h},marca,
               tex_marca_escura(logoTela)?GFX_MARCA:GFX_TEXTO,
               0,0,0,0,1,1,1,anim);
    } else if(tituloTela[0]) {
      TxtLinha titulo=txt_linha_corta(TXT_COND_PAINEL_TITULO,tituloTela,247,248,250,255,x-130);
      txt_desenhar_alpha(titulo,(x-titulo.w)*.5f,425,anim);
    }
    if(contexto[0]) {
      TxtLinha ep=txt_linha_corta(TXT_COND_PAINEL_ITEM,contexto,220,222,228,255,x-130);
      txt_desenhar_alpha(ep,(x-ep.w)*.5f,645,anim);
    }
    TxtLinha dica=txt_linha(TXT_COND_PG_FIM,"Escolha uma fonte para reproduzir",170,174,182,255);
    txt_desenhar_alpha(dica,(x-dica.w)*.5f,706,anim);
  }
  int ptr = aberta && anim > .5f && ponteiro_ativo();
  if (ptr) ponteiro_alvo(0,0,x,NV_TELA_H,NULL,ponteiroFolhaFora,0,0);
  // The list is the main view. The addons remain visible above the sources.
  for(int i=0;i<2;i++) {
    GfxRect botao=i ? (GfxRect){x+FOLHA_W-220,52,180,50}
                    : (GfxRect){x+FOLHA_W-290,52,58,50};
    int sel=!filtrosAbertos && grupo==-1 && foco==i;
    if(ptr && !filtrosAbertos)
      ponteiro_alvo(botao.x,botao.y,botao.w,botao.h,ponteiroFolhaBotao,NULL,i,0);
    if(sel) focoFonte(botao,.3f,anim);
    else gfx_cor(botao,.3f,.075f,.079f,.092f,anim);
    int c=sel?ajustes_tinta_foco():224;
    if(i) {
      TxtLinha l=txt_linha(TXT_COND_PG_FIM,"Recarregar",c,c,c,255);
      txt_desenhar_alpha(l,botao.x+(botao.w-l.w)*.5f,66,anim);
    } else {
      float cor=c/255.0f;
      for(int j=0;j<3;j++)
        gfx_cor((GfxRect){botao.x+15,botao.y+13+j*12,28,2},.5f,cor,cor,cor,anim);
      gfx_cor((GfxRect){botao.x+23,botao.y+9,7,7},.5f,cor,cor,cor,anim);
      gfx_cor((GfxRect){botao.x+33,botao.y+21,7,7},.5f,cor,cor,cor,anim);
      gfx_cor((GfxRect){botao.x+20,botao.y+33,7,7},.5f,cor,cor,cor,anim);
    }
  }
  if(!filtrosAbertos && grupo==0) {
    float gx=x+40-deslocAddon;
    for(int i=0;i<filtro;i++) gx+=larguraAddon(i)+12.0f;
    if(gx>x+30 && gx<x+FOLHA_W-40)
      botao_luz((GfxRect){gx,184,larguraAddon(filtro),50},.55f,anim);
  }
  gfx_recorte(x+40,182,FOLHA_W-80,62);
  float tx=x+40-deslocAddon;
  for(int i=0;i<nProvedores;i++) {
    float w=larguraAddon(i);int sel=i==filtro;
    if(tx+w<x+40 || tx>x+FOLHA_W-40) {tx+=w+12;continue;}
    int c=sel&&grupo==0?ajustes_tinta_foco():sel?245:190;
    if(ptr && !filtrosAbertos) {
      float alvoX=tx<x+40?x+40:tx;
      float alvoFim=tx+w>x+FOLHA_W-40?x+FOLHA_W-40:tx+w;
      ponteiro_alvo(alvoX,184,alvoFim-alvoX,50,NULL,ponteiroFolhaFiltro,i,0);
    }
    if(sel && grupo==0 && !filtrosAbertos) {
      float cr,cg,cb; ajustes_acento(&cr,&cg,&cb);
      gfx_cor((GfxRect){tx,184,w,50},.5f,cr,cg,cb,anim);
    } else gfx_cor((GfxRect){tx,184,w,50},.5f,
                   sel?.092f:.075f,sel?.096f:.079f,sel?.110f:.092f,anim);
    TxtLinha l=txt_linha_corta(TXT_COND_PG_FIM,provedores[i],c,c,c,255,w-24);
    txt_desenhar_alpha(l,tx+(w-l.w)*.5f,198,anim);
    if(sel && grupo!=0) {
      float cr,cg,cb; ajustes_acento(&cr,&cg,&cb);
      gfx_cor((GfxRect){tx+16,238,w-32,2},1,cr,cg,cb,anim);
    }
    tx+=w+12;
  }
  gfx_sem_recorte();
  gfx_recorte(x+36,FOLHA_TOPO,FOLHA_W-72,NV_TELA_H-FOLHA_TOPO-32);
  int nf=nFiltrados();
  // THE SOURCE THE AUTOMATIC MODE WOULD PICK, marked. It is the answer to "if I do not
  // pick anything, what plays?" — which until now the sheet did not give: the person saw
  // thirty rows and the owner's score (MP4 4K DV first) decided
  // silently. The order is the same as stream_primeira_boa: the remembered one goes
  // first when it exists; otherwise, the highest score. The owner's request, 16/09.
  //
  // Computed ONCE per frame, outside the loop: stream_automatico walks the
  // whole list, and calling it per row would be n^2 on every frame.
  int automatica = preferida >= 0 && !automaticaExcluida(preferida)
                     ? preferida : stream_automatico();
  for(int row=0;row<nf;row++) {
    float y=FOLHA_TOPO+row*FOLHA_LINHA-rolagem;
    if(y+FOLHA_LINHA<FOLHA_TOPO || y>NV_TELA_H-32) continue;
    int i=filtrado(row),sel=grupo==3 && foco==row;
    int corTitulo,corProv,corDesc,corMeta;
    const Stream *s=&lista[i];
    // Full, quiet card; the solid focus uses ink computed from the accent.
    GfxRect r={x+40,y,FOLHA_W-80,FOLHA_LINHA-14};
    if (ptr && !filtrosAbertos) {
      // Only what the list's clipping lets be seen.
      float t = y < FOLHA_TOPO ? FOLHA_TOPO : y;
      float b = y + r.h > NV_TELA_H - 32 ? NV_TELA_H - 32 : y + r.h;
      if (b > t) ponteiro_alvo(r.x, t, r.w, b - t, ponteiroFolhaLinha, NULL, row, 0);
    }
    if(sel) focoFonte(r,.10f,anim);
    else gfx_cor(r,.10f,.062f,.066f,.079f,.92f*anim);
    // The colored material itself identifies the focus; do not overlay another dot.
    { int tinta=ajustes_tinta_foco(), tinta2=ajustes_tinta_foco2();
      int c1=sel?tinta:240, c2=sel?tinta2:175;
      int c3=sel?tinta2:194, c4=sel?tinta2:224;
      corTitulo=c1; corProv=c2; corDesc=c3; corMeta=c4; }
    float lx=x+62,w=FOLHA_W-124;
    char nome[sizeof s->rotulo],descricao[sizeof s->descricao];
    const char *addon = nomeAddonFonte(s);
    const char *subtitulo = addon;
    if (s->titulo[0] && (!strcmp(s->rotulo, s->provedor) || !strcmp(s->rotulo, addon)))
      subtitulo = s->titulo;
    snprintf(nome,sizeof nome,"%s",s->rotulo);snprintf(descricao,sizeof descricao,"%s",s->descricao);
    if (!strcmp(descricao, subtitulo) || !strcmp(descricao, nome)) descricao[0] = 0;
    // SDL_ttf nao interpreta controles; txt_bloco interpreta \n como quebra.
    for(char *p=nome;*p;p++)if((unsigned char)*p<32)*p=' ';
    for(char *p=descricao;*p;p++)if((unsigned char)*p<32 && *p!='\n')*p=' ';
    txt_desenhar_alpha(txt_linha_corta(TXT_COND_PAINEL_ITEM,nome,corTitulo,C8(corTitulo+1),C8(corTitulo+3),255,w),lx,y+16,anim);
    // THE REMEMBERED SOURCE, MARKED. Without the mark, whoever opens the sheet to check
    // keeps looking for their own source among dozens of rows — which is
    // the literal complaint of issue #56 ("search through many links to find the same
    // source again"). Anchored to the RIGHT of the same provider row: it is the only
    // empty space on the row, and right-aligned it pushes nothing.
    //
    // It does not appear on the one that is playing: there "Now playing" already takes up the
    // row and saying both things would be noise.
    //
    // THE PROVIDER ROW LOSES THE MARK'S WIDTH, and that is why it is drawn
    // BEFORE. Cutting both by the full width would let a long addon name
    // pass underneath the mark's text — and in Portuguese the mark is wider
    // than in English, so the defect would show up in only one of the two languages.
    //
    // THE MARK IS A PILL in the highlight color with dark text — the same
    // design as the focus in the rest of the app since 16/09 — and not loose text: at
    // three meters, 20 px colored text vanishes among four lines of
    // text; the pill is the only filled shape on the row and the eye goes to it.
    //
    // ON THE SELECTED ROW IT INVERTS, like everything else on the row. The accent
    // is white by default: an accent pill on a light row is an invisible pill
    // with loose dark text — worse than having no mark. It stays
    // FILLED, only swapping figure and ground (dark background, light text); a dark
    // outline would bring back precisely the outline the owner took out of the app on
    // the 16th, and at 3 m a 2 px stroke loses to a filled shape.
    float wProv = w;
    if (i != atual && (i == automatica || i == preferida)) {
      float ar, ag, ab;
      TxtLinha m;
      GfxRect pil;
      const char *rot = (i == preferida && i == automatica) ? "Sua escolha anterior · automática"
                      : (i == preferida) ? "Sua escolha anterior"
                      : "Escolha automática";
      ajustes_acento(&ar, &ag, &ab);
      // On a light row the pill wears the row's resting surface
      // (.135,.135,.14) with the light text of the other unselected rows.
      if (sel) { ar = .135f; ag = .135f; ab = .14f; }
      m = txt_linha(TXT_COND_MINI, rot, sel ? 234 : ajustes_tinta_foco(), sel ? 236 : ajustes_tinta_foco(), sel ? 242 : ajustes_tinta_foco(), 255);
      pil = (GfxRect){ lx + w - (float)m.w - 24.0f, y + 44.0f, (float)m.w + 24.0f, (float)m.h + 10.0f };
      gfx_cor(pil, NV_RAIO_PILL, ar, ag, ab, anim);
      txt_desenhar_alpha(m, pil.x + 12.0f, pil.y + 5.0f, anim);
      // 40 px AND NOT 24 OF SLACK. With 24 a long addon's name was cut
      // 23 px from the pill — two blocks of text touching that the eye reads as
      // one. Owner's report (16/09): "make the badge less stuck to the text".
      wProv = w - pil.w - 40.0f;
      if (wProv < 120.0f) wProv = 120.0f;
    }
    // The active source gets some breathing room for the equalizer. The label stays
    // text, so the translation of "Now playing" remains in the
    // language layer and does not become a different badge on each screen.
    if (i == atual) wProv -= FOLHA_AUDIO_W + 14.0f;
    if (wProv < 120.0f) wProv = 120.0f;
    txt_desenhar_alpha(txt_linha_corta(TXT_COND_PG_FIM,i==atual?"Reproduzindo agora":subtitulo,corProv,C8(corProv+3),C8(corProv+10),255,wProv),lx,y+46,anim);
    if (i == atual)
      desenharAudioBars(lx + w - FOLHA_AUDIO_W, y + 40.0f, anim, sel, agora);
    // Two lines keep the container and badges inside the card on the TV.
    txt_bloco(TXT_COND_PG_FIM,descricao,corDesc,C8(corDesc+3),C8(corDesc+8),lx,y+86,w,22,anim,2);
    float metaY = y+154.0f;
    char meta[192],qual[24]="";
    float mx = lx;
    const char *cont = containerDa(s);
    int ehMp4 = !strcmp(cont, "MP4");
    if(s->altura) snprintf(qual,sizeof qual," · %dp",s->altura);
    // MP4 HIGHLIGHTED: filled pill in the accent color in place of the loose acronym,
    // because on the LG it is the container worth choosing (see pontos()). The rest of the
    // meta line follows after it.
    if (ehMp4) {
      float ar, ag, ab;
      TxtLinha m;
      GfxRect pil;
      ajustes_acento(&ar, &ag, &ab);
      if (sel) { ar = .135f; ag = .135f; ab = .14f; }
      m = txt_linha(TXT_COND_MINI, "MP4", sel ? 234 : ajustes_tinta_foco(), sel ? 236 : ajustes_tinta_foco(), sel ? 242 : ajustes_tinta_foco(), 255);
      pil = (GfxRect){ lx, metaY - 4.0f, (float)m.w + 20.0f, (float)m.h + 8.0f };
      gfx_cor(pil, NV_RAIO_PILL, ar, ag, ab, anim);
      txt_desenhar_alpha(m, pil.x + 10.0f, pil.y + 4.0f, anim);
      mx = lx + pil.w + 10.0f;
    }
    snprintf(meta,sizeof meta,"%s%s%s%s",cont,qual,s->dolbyVision?" · Dolby Vision":"",s->dolbyAtmos?" · Atmos":"");
    if(s->tamanhoMB) {size_t p=strlen(meta);snprintf(meta+p,sizeof meta-p," · %.1f GB",s->tamanhoMB/1024.0);}
    { const char *texto = meta;
      // The acronym is already in the pill: the text starts after it and the " · " (4
      // bytes: space, U+00B7 in two bytes, space).
      if (ehMp4) { texto += 3; if (!strncmp(texto, " \xc2\xb7 ", 4)) texto += 4; }
      txt_desenhar_alpha(txt_linha_corta(TXT_COND_MINI,texto,corMeta,C8(corMeta+2),C8(corMeta+8),255,w-(mx-lx)),mx,metaY,anim); }
    // The focus keeps a dark card in any theme; the light logos stay
    // in the default treatment and do not switch to dark ink on the white accent.
    badges_desenhar(s->badges,lx,metaY+31.0f,w,26,anim);
  }
  if(!nf) {
    if (addons_estado()==ADD_BUSCANDO) {
      // Center of the list area, between the addon strip and the bottom edge.
      float cx=x+FOLHA_W*.5f;
      float cy=(FOLHA_TOPO+NV_TELA_H-32.0f)*.5f;
      int fase=(int)(agora/100u)%12;
      float ar,ag,ab; ajustes_acento(&ar,&ag,&ab);
      for(int j=0;j<12;j++) {
        float a=(j*6.2831853f)/12.0f;
        int dist=(j-fase+12)%12;
        float alfa=(.18f+.82f*(12-dist)/12.0f)*anim;
        gfx_cor((GfxRect){cx+28*cosf(a)-5,cy+28*sinf(a)-5,10,10},.5f,
                ar,ag,ab,alfa);
      }
    } else {
    // THE EMPTY SHEET SAYS THE CAUSE (B6/#107, D5). Only when the list is truly
    // empty (n == 0): a full list with a provider filter that matches
    // nothing stays on the generic phrase, because there the cause is the filter on screen.
    // Order: torrent discarded for lack of debrid first (if there was a source,
    // "the addons have none" would be false), then the query summary.
    char causa[160], frase[320];
    const char *s=n ? (filtro && !tipoFiltro && !qualidadeFiltro
                       ? i18n("Este add-on não trouxe fontes para este título.")
                       : i18n("Nenhuma fonte corresponde aos filtros."))
                    : "Nenhuma fonte direta disponível. Use Recarregar para tentar novamente.";
    if (n==0) {
      int tem = 0;
      if (descartadosSemDebrid > 0) {
        snprintf(causa,sizeof causa,i18n("%d fontes precisam de uma conta de debrid, e nenhuma está ligada"),descartadosSemDebrid);
        tem = 1;
      } else tem = addons_motivo_vazio(causa,sizeof causa);
      if (tem) { snprintf(frase,sizeof frase,"%s. %s",causa,i18n("Use Recarregar para tentar novamente.")); s=frase; }
    }
    txt_bloco(TXT_COND_PG_FIM,s,196,199,204,x+56,FOLHA_TOPO+40,FOLHA_W-112,28,anim,3);
    }
  }
  gfx_sem_recorte();
  if(filtrosAbertos) {
    // Layer over the list, within the same column. Back returns to the sources.
    gfx_cor((GfxRect){x+14,162,FOLHA_W-28,NV_TELA_H-184},.026f,
            .005f,.006f,.009f,.78f*anim);
    float ox=x+104, oy=280, ow=FOLHA_W-208;
    float oh=video_pode_forcar_sdr()?430:330;
    gfx_cor((GfxRect){ox,oy,ow,oh},.055f,.073f,.078f,.087f,anim);
    if(ptr) ponteiro_alvo(x+14,162,FOLHA_W-28,NV_TELA_H-184,
                          NULL,ponteiroFolhaFora,0,0);
    txt_desenhar_alpha(txt_linha(TXT_COND_PAINEL_ITEM,"Filtros",244,245,248,255),
                      ox+36,oy+24,anim);
    static const char *aux[8]={"Todas","Torrent","Diretas","Todas","4K","1080p","720p","480p"};
    for(int linha=0;linha<2;linha++) {
      float yy=oy+(linha?218:108);
      const char *rot=linha?"Resolução":"Tipo";
      txt_desenhar_alpha(txt_linha(TXT_COND_PG_FIM,rot,202,207,214,255),
                        ox+36,yy+13,anim);
      float ax=ox+224;
      for(int j=0;j<(linha?5:3);j++) {
        int ix=linha?j+3:j;
        float w=linha?102:142;
        int ativo=linha?qualidadeFiltro==j:tipoFiltro==j;
        int sel=grupo==(linha?2:1) && filtroAux==j;
        GfxRect chip={ax,yy,w,48};
        if(ptr) ponteiro_alvo(ax,yy,w,48,NULL,ponteiroFolhaAux,ix,0);
        if(sel) focoFonte(chip,.48f,anim);
        else gfx_cor(chip,.48f,ativo?.17f:.095f,ativo?.18f:.10f,
                     ativo?.20f:.115f,anim);
        int c=sel?ajustes_tinta_foco():ativo?246:194;
        TxtLinha label=txt_linha(TXT_COND_PG_FIM,aux[ix],c,c,c,255);
        txt_desenhar_alpha(label,ax+(w-label.w)*.5f,yy+12,anim);
        ax+=w+(linha?9:12);
      }
    }
    if(video_pode_forcar_sdr()) {
      GfxRect botao={ox+36,oy+334,210,54};
      int sel=grupo==-1;
      if(ptr) ponteiro_alvo(botao.x,botao.y,botao.w,botao.h,
                            ponteiroFolhaSemHdr,NULL,0,0);
      if(sel) focoFonte(botao,.4f,anim);
      else gfx_cor(botao,.4f,.095f,.10f,.115f,anim);
      int c=sel?ajustes_tinta_foco():230;
      TxtLinha label=txt_linha(TXT_COND_PG_FIM,"Sem HDR",c,c,c,255);
      txt_desenhar_alpha(label,botao.x+(botao.w-label.w)*.5f,botao.y+14,anim);
      txt_desenhar_alpha(txt_linha_corta(TXT_COND_PG_FIM,
        "Para imagem preta com áudio: reabre a fonte sem HDR nem Dolby Vision.",
        175,181,189,255,ow-280),ox+260,oy+348,anim);
    }
  }
}
