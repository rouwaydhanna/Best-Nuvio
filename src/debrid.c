#include "debrid.h"
#include "rede.h"
#include "js.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <unistd.h>
#include <stdatomic.h>

// The three bases. The version is EMBEDDED in the path on purpose: TorBox asks for
// /v1/ before /api/ (api.torbox.app/v1/api/...), and leaving that implicit in
// the assembly of each route is the kind of detail you get wrong once and pay for in
// silent 404s.
#define RD "https://api.real-debrid.com/rest/1.0"
#define TB "https://api.torbox.app/v1/api"
#define PM "https://www.premiumize.me/api"

enum { SRD, STB, SPM, SN };
static const char *nomeServ[SN] = { "Real-Debrid", "TorBox", "Premiumize" };

// ONE KEY PER SERVICE, and not just one. The account may bring more than one
// "debrid:*" credential (sync.c calls this function once per provider), and
// keeping only the last would make the result depend on the ORDER the server
// returns the rows — the worst kind of defect, because it changes on its own.
static char chave[SN][200];
static int  alvoT, alvoE;

// ACCOUNT REFUSAL PER SEARCH. recusado[q] stores the HTTP status of the refusal (0 =
// none); `geracao` goes up on every debrid_nova_busca. Atomic because
// debrid_resolver used to run on up to 4 threads of the verification at the same time; since
// #130 the verification is serial, but its thread is still another one than the
// draw's, and the lock costs nothing.
//
// THE GENERATION is what keeps a thread of the PREVIOUS search — a streams.c
// verification that is still within its deadline — from marking a refusal on the new search:
// it saved the generation on entry and only writes if it has not changed.
//
// THE LIMIT THAT WAS ACCEPTED HERE FELL WITH #130: with 4 threads, up to 4
// createtorrent went out before the first 403 came back. With serial
// verification, the first 403 marks the refusal before the next candidate.
static _Atomic unsigned geracao;
static _Atomic int recusado[SN];

// ACCOUNT WITHOUT A PLAN, and this is not "refusal of this search": it holds for the whole SESSION.
// Logs 1731-1774 (webOS 1.4.1): TorBox answered 403
// PLAN_RESTRICTED_FEATURE ("API feature not available on your plan") and
// Premiumize 200 with "Account not premium." — a free account on both. A
// plan does not change between one search and the next, and the per-search refusal made the same
// person pay 4 createtorrent for every title opened; Premiumize, which was not even
// recognized as an account error, was asked torrent by torrent (197
// lines). Only a new key (debrid_definir_chave) or logout clears it.
// `avisado` is each service's "already showed the warning", with the same lifetime.
static _Atomic int semPlano[SN];
static _Atomic int avisado[SN];

// Torrents that the current search found out of cache (debrid_fora_de_cache).
static _Atomic int foraCache;

// INTERNAL code of the resolvers: "out of cache", which for the caller is 0
// (did not play), but which the manual choice needs to tell apart from "failed" to know
// whether it is worth asking the service to download. It never leaves this file.
#define FORA 3

static int idServico(const char *s) {
  if (!strcasecmp(s, "realdebrid") || !strcasecmp(s, "real-debrid")) return SRD;
  if (!strcasecmp(s, "torbox")     || !strcasecmp(s, "tor-box"))     return STB;
  if (!strcasecmp(s, "premiumize") || !strcasecmp(s, "premiumize-me")
      || !strcasecmp(s, "premiumizeme")) return SPM;
  return -1;
}

void debrid_definir_chave(const char *servico, const char *k) {
  int q;
  if (!servico || !k || !*k) return;
  q = idServico(servico);
  if (q < 0) {
    printf("[debrid] %s: servico sem resolvedor aqui, ignorado\n", servico);
    return;
  }
  if (strcmp(chave[q], k)) { atomic_store(&semPlano[q], 0); atomic_store(&avisado[q], 0); }
  snprintf(chave[q], sizeof chave[q], "%s", k);
  printf("[debrid] chave do %s vinda da conta\n", nomeServ[q]);
}
// Only counts a service that CAN resolve: with all keys on accounts without a plan,
// streams.c drops the torrents without a url right in the list (as with no debrid) and the
// verification goes straight to the direct sources, instead of spending the batch on them.
int debrid_ativo(void) {
  int q;
  for (q = 0; q < SN; q++) if (chave[q][0] && !atomic_load(&semPlano[q])) return 1;
  return 0;
}
void debrid_esquecer(void) {
  int q;
  memset(chave, 0, sizeof chave); alvoT = alvoE = 0;
  atomic_store(&foraCache, 0);
  for (q = 0; q < SN; q++) {
    atomic_store(&recusado[q], 0);
    atomic_store(&semPlano[q], 0);
    atomic_store(&avisado[q], 0);
  }
}
void debrid_nova_busca(void) {
  int q;
  atomic_fetch_add(&geracao, 1u);
  atomic_store(&foraCache, 0);
  for (q = 0; q < SN; q++) atomic_store(&recusado[q], 0);
}
int debrid_recusa(char *dst, unsigned n) {
  int q;
  for (q = 0; q < SN; q++) {
    int st = atomic_load(&recusado[q]);
    if (!st && atomic_load(&semPlano[q])) {
      if (dst && n) snprintf(dst, n, "%s free-plan", nomeServ[q]);
      return 1;
    }
    if (!st) continue;
    if (dst && n) snprintf(dst, n, "%s %d", nomeServ[q], st);
    return 1;
  }
  return 0;
}

int debrid_fora_de_cache(void) { return atomic_load(&foraCache); }

int debrid_sem_plano(void) {
  int q, m = 0;
  for (q = 0; q < SN; q++)
    if (chave[q][0] && atomic_load(&semPlano[q])) m |= 1 << q;
  return m;
}

// FIXED phrases per service, one translation key each (idioma_tab.h): text
// assembled with %s would never match the table.
const char *debrid_sem_plano_frase(int mascara) {
  int tb = (mascara & (1 << STB)) != 0, pm = (mascara & (1 << SPM)) != 0;
  int rd = (mascara & (1 << SRD)) != 0;
  if (tb + pm + rd > 1)
    return "Suas contas de debrid são gratuitas e não permitem uso pela API — as fontes torrent ficam de fora";
  if (tb) return "Sua conta TorBox é gratuita e não permite uso pela API — fontes torrent do TorBox ficam de fora";
  if (pm) return "Sua conta Premiumize é gratuita e não permite uso pela API — fontes torrent do Premiumize ficam de fora";
  if (rd) return "Sua conta Real-Debrid não é premium e não permite uso pela API — fontes torrent do Real-Debrid ficam de fora";
  return NULL;
}

int debrid_sem_plano_novo(void) {
  int q, m = 0;
  for (q = 0; q < SN; q++) {
    int zero = 0;
    if (!chave[q][0] || !atomic_load(&semPlano[q])) continue;
    if (atomic_compare_exchange_strong(&avisado[q], &zero, 1)) m |= 1 << q;
  }
  return m;
}
void debrid_definir_episodio(int t, int e) { alvoT = t; alvoE = e; }

// ---------------------------------------------------------------- http

static void urlenc(char *dst, unsigned n, const char *s) {
  unsigned k = 0;
  for (; *s && k + 4 < n; s++) {
    unsigned char c = (unsigned char)*s;
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') dst[k++] = (char)c;
    else k += (unsigned)snprintf(dst + k, n - k, "%%%02X", c);
  }
  dst[k] = 0;
}

// The three services accept the key as "Authorization: Bearer" — it is what each one's
// documentation recommends, including Premiumize's, which still
// accepts ?apikey= for compatibility and says in plain text that the header exists
// precisely so the key does NOT end up in a server log or in Referer.
// The only exception is TorBox's requestdl, further below.
static char *get_auth(const char *base, const char *rota, int qual, int *st) {
  char url[900], auth[260];
  const char *cab[2];
  snprintf(url, sizeof url, "%s/%s", base, rota);
  snprintf(auth, sizeof auth, "Authorization: Bearer %s", chave[qual]);
  cab[0] = auth; cab[1] = NULL;
  return rede_baixar_st(url, 15, cab, st);
}
static char *post_form(const char *base, const char *rota, int qual,
                       const char *corpo, int *st) {
  char url[900], auth[260];
  const char *cab[3];
  snprintf(url, sizeof url, "%s/%s", base, rota);
  snprintf(auth, sizeof auth, "Authorization: Bearer %s", chave[qual]);
  cab[0] = auth; cab[1] = "Content-Type: application/x-www-form-urlencoded"; cab[2] = NULL;
  return rede_postar_st(url, 15, cab, corpo, st);
}
static int ok2xx(const char *r, int st) { return r && st >= 200 && st < 300; }

// ---------------------------------------------------------------- diagnostics
//
// THE ERROR RESPONSE'S BODY GOES TO THE LOG. In log 1541 (webOS 1.4.0)
// TorBox answered `createtorrent: HTTP 403` eight times and the log only had the
// number: TorBox's JSON carries `error` (code) and `detail` (phrase), and that is where
// the difference lay between "key without a plan", "active torrent limit"
// and "add_only_if_cached refused". Without the body you cannot choose.
//
// 160 BYTES: it fits TorBox's {"success":false,"error":"...","detail":"..."}
// and Real-Debrid's {"error":"...","error_code":N} whole, and a WAF
// HTML page shows the <title>, which is what identifies it.
//
// THE KEY IS CUT FROM THE TEXT even though it should not be there: it goes in the
// Authorization header (or in requestdl's query), not in the body — but an API that
// echoes the request in the error would put it in the log, and the log leaves the TV. The cut runs on
// a window of 160 + 200 bytes (200 = the largest key size) BEFORE truncating,
// so that a key crossing byte 160 does not leave its beginning in the log.
//
// ONLY NON-2xx RESPONSES GO RAW. A 2xx body may carry a direct link (RD's `links`
// in torrents/info is a credential, see rede_url_publica); from a 2xx that did not
// work only the error fields (error/detail/message) come out, passed through the
// same cut.
#define CORPO_LOG 160

static void corpoSeguro(const char *r, char *dst, unsigned n) {
  char jan[CORPO_LOG + sizeof chave[0] + 1];
  size_t L = strlen(r), i;
  int q;
  if (L > sizeof jan - 1) L = sizeof jan - 1;
  memcpy(jan, r, L); jan[L] = 0;
  // line break and tab become space: one log line per failure
  for (i = 0; i < L; i++) if ((unsigned char)jan[i] < ' ') jan[i] = ' ';
  for (q = 0; q < SN; q++) {
    size_t K = strlen(chave[q]);
    char *p;
    if (!K) continue;
    while ((p = strstr(jan, chave[q])) != NULL) {
      memcpy(p, "***", 3);
      memmove(p + 3, p + K, strlen(p + K) + 1);
    }
  }
  if (strlen(jan) > CORPO_LOG) jan[CORPO_LOG] = 0;
  snprintf(dst, n, "%s", jan);
}

// strcasestr is not standard C and webOS's toolchain does not declare it
// without _GNU_SOURCE; it is three uses, not worth the define.
static int contem(const char *r, const char *s) {
  size_t L = strlen(s);
  for (; r && *r; r++) if (!strncasecmp(r, s, L)) return 1;
  return 0;
}

// ACCOUNT ERROR OR TORRENT ERROR? The rule:
//   - the body says the item is not in cache -> the TORRENT's: the next
//     torrent of the same search may be, keep trying the service;
//   - 401, 403 or 429 -> the ACCOUNT's: key, plan or limit hold the same for
//     every torrent, and repeating only spends up to 15 s per attempt;
//   - TorBox's account error codes at any status (ACTIVE_LIMIT,
//     MONTHLY_LIMIT, COOLDOWN_LIMIT, PLAN_RESTRICTED_FEATURE, BAD_TOKEN,
//     AUTH_ERROR, NO_AUTH — list from TorBox's documentation/SDK, NOT
//     yet checked against a real response: the new log is what will show
//     which of them the 403 in log 1541 carries);
//   - the rest (400, 404, 5xx, no response) -> the torrent's.
// It holds for the three services: Real-Debrid's 403 "permission_denied" is also
// the account's.
// ACCOUNT WITHOUT A PLAN THAT ALLOWS THE API. The texts are the ones the services
// actually sent (logs 1731-1774): TorBox `"error":
// "PLAN_RESTRICTED_FEATURE"` with HTTP 403, Premiumize `"Account not
// premium."` with HTTP 200. If Real-Debrid sends a text like those, it goes through the
// same path — but no log has shown RD like this yet; its 403
// remains a per-search refusal, as before.
int debrid_eh_sem_plano(int st, const char *r) {
  (void)st;
  if (!r) return 0;
  return strstr(r, "PLAN_RESTRICTED") != NULL || contem(r, "not premium")
      || contem(r, "not_premium") || contem(r, "premium account required");
}

static int erroDeConta(int st, const char *r) {
  if (r && (contem(r, "not cached") || contem(r, "not_cached")
            || contem(r, "uncached")))
    return 0;
  if (st == 401 || st == 403 || st == 429) return 1;
  if (debrid_eh_sem_plano(st, r)) return 1;
  if (r && (strstr(r, "ACTIVE_LIMIT") || strstr(r, "MONTHLY_LIMIT")
            || strstr(r, "COOLDOWN_LIMIT") || strstr(r, "PLAN_RESTRICTED")
            || strstr(r, "BAD_TOKEN") || strstr(r, "AUTH_ERROR")
            || strstr(r, "NO_AUTH")))
    return 1;
  return 0;
}

// Logs a call's failure and returns what the resolver returns: 0
// (this torrent failed) or -st (failed because of the ACCOUNT; debrid_resolver stops
// using the service in this search). `rota` is the call's name, NEVER the URL — the
// requestdl one carries the token.
static int falha(int q, const char *rota, int st, const char *r) {
  char txt[CORPO_LOG + 1];
  if (!r) {
    printf("[debrid] %s %s: HTTP %d sem corpo\n", nomeServ[q], rota, st);
  } else if (st < 200 || st >= 300) {
    corpoSeguro(r, txt, sizeof txt);
    printf("[debrid] %s %s: HTTP %d (%u bytes) %s\n", nomeServ[q], rota, st,
           (unsigned)strlen(r), txt);
  } else {
    char campo[CORPO_LOG + 1], e[64] = "", d[CORPO_LOG + 1] = "";
    if (js_texto(r, NULL, "error", campo, sizeof campo)) corpoSeguro(campo, e, sizeof e);
    if (js_texto(r, NULL, "detail", campo, sizeof campo)
        || js_texto(r, NULL, "message", campo, sizeof campo))
      corpoSeguro(campo, d, sizeof d);
    printf("[debrid] %s %s: HTTP %d sem o esperado; error=%s detail=%s\n",
           nomeServ[q], rota, st, e[0] ? e : "-", d[0] ? d : "-");
  }
  if (debrid_eh_sem_plano(st, r)) {
    int zero = 0;
    if (atomic_compare_exchange_strong(&semPlano[q], &zero, 1))
      printf("[debrid] %s: conta sem plano para a API; fora pelo resto da sessao\n",
             nomeServ[q]);
  }
  return erroDeConta(st, r) ? -(st > 0 ? st : 1) : 0;
}

static void minusc(char *s) { for (; *s; s++) *s = (char)tolower((unsigned char)*s); }

// Lowercase copy of the hash. TorBox stores the infohash in lowercase and the
// cache query compares TEXT: a hash that the addon sent in uppercase
// comes back "not in cache" even when it is.
static void hashMin(char *dst, unsigned n, const char *h) {
  snprintf(dst, n, "%s", h);
  minusc(dst);
}

// ---------------------------------------------------------------- arquivo

static int ehVideo(const char *nome) {
  static const char *ext[] = { ".mp4", ".mkv", ".webm", ".avi", ".mov", ".m4v", ".ts", ".m2ts", ".wmv", NULL };
  size_t L = strlen(nome); int i;
  for (i = 0; ext[i]; i++) {
    size_t e = strlen(ext[i]);
    if (L > e && !strcasecmp(nome + L - e, ext[i])) return 1;
  }
  return 0;
}

// Same order as the web's selectDebridFile: SxxEyy pattern > fileIdx > largest
// video. Returns the chosen ELEMENT (pointer to its '{', inside
// `files`) or NULL.
//
// WHY IT RETURNS THE ELEMENT AND NOT AN id. The three services name the fields
// their own way — RD sends "path"/"bytes" and the file has "id"; TorBox sends
// "name"/"size" with "id"; Premiumize sends "path"/"size" and has NO id
// at all, the direct link comes inside the element itself. By returning the element,
// each resolver takes from it what its service uses and the ORDER OF CHOICE — which
// is the only thing that cannot diverge among the three — is written only
// once. The field names come in as parameters for the same reason.
static const char *escolherArquivo(const char *files, int fileIdx,
                                   const char *kNome, const char *kTam) {
  char pad1[16] = "", pad2[16] = "";
  const char *p, *melhor = NULL; int idx = 0; double melhorTam = -1;
  if (alvoT > 0 && alvoE > 0) {
    snprintf(pad1, sizeof pad1, "s%02de%02d", alvoT, alvoE);
    snprintf(pad2, sizeof pad2, "%dx%02d", alvoT, alvoE);
  }
  for (p = files; p && *p == '{'; p = js_prox(js_fim(p)), idx++) {
    const char *f = js_fim(p);
    char nome[600]; double tam;
    if (!js_texto(p, f, kNome, nome, sizeof nome)) continue;
    tam = js_num(p, f, kTam, 0);
    minusc(nome);
    if (!ehVideo(nome)) continue;
    if (pad1[0] && (strstr(nome, pad1) || strstr(nome, pad2))) return p;
    if (idx == fileIdx && fileIdx >= 0) { melhor = p; melhorTam = 1e18; continue; }
    if (tam > melhorTam) { melhor = p; melhorTam = tam; }
  }
  return melhor;
}

// ---------------------------------------------------------------- Real-Debrid
//
// Rotas (api.real-debrid.com/rest/1.0, documentacao oficial "REST API"):
//   POST torrents/addMagnet, GET torrents/info/<id>,
//   POST torrents/selectFiles/<id>, POST unrestrict/link.

// `pct` receives the progress (0-100) of the torrent that RD kept downloading, when
// it was not ready after the three looks; the manual choice shows that.
static int resolverRD(const char *infoHash, int fileIdx, char *url, unsigned n,
                      int *pct) {
  char corpo[700], enc[600], rota[120], tid[64], status[32], link[600];
  char *r; int st = 0, id, tent;
  const char *files, *links, *el;

  snprintf(corpo, sizeof corpo, "magnet:?xt=urn:btih:%s", infoHash);
  urlenc(enc, sizeof enc, corpo);
  snprintf(corpo, sizeof corpo, "magnet=%s", enc);
  r = post_form(RD, "torrents/addMagnet", SRD, corpo, &st);
  if (!ok2xx(r, st) || !js_texto(r, NULL, "id", tid, sizeof tid)) {
    int v = falha(SRD, "addMagnet", st, r); free(r); return v;
  }
  free(r);

  snprintf(rota, sizeof rota, "torrents/info/%s", tid);
  r = get_auth(RD, rota, SRD, &st);
  if (!ok2xx(r, st) || !(files = js_array(r, NULL, "files"))) {
    int v = falha(SRD, "info", st, r); free(r); return v;
  }
  el = escolherArquivo(files, fileIdx, "path", "bytes");
  id = el ? (int)js_num(el, js_fim(el), "id", -1) : -1;
  free(r);
  if (id < 0) { printf("[debrid] torrent sem video utilizavel\n"); return 0; }

  snprintf(rota, sizeof rota, "torrents/selectFiles/%s", tid);
  snprintf(corpo, sizeof corpo, "files=%d", id);
  r = post_form(RD, rota, SRD, corpo, &st);
  if (!(st == 204 || st == 202 || (st >= 200 && st < 300))) {
    int v = falha(SRD, "selectFiles", st, r); free(r); return v;
  }
  free(r);

  // In cache RD marks "downloaded" almost instantly; out of cache it
  // would START DOWNLOADING — and that is not "play now". Three looks and it gives up.
  link[0] = 0;
  for (tent = 0; tent < 3 && !link[0]; tent++) {
    snprintf(rota, sizeof rota, "torrents/info/%s", tid);
    r = get_auth(RD, rota, SRD, &st);
    if (ok2xx(r, st) && pct) *pct = (int)js_num(r, NULL, "progress", -1);
    if (ok2xx(r, st) && js_texto(r, NULL, "status", status, sizeof status)
        && !strcmp(status, "downloaded") && (links = js_array(r, NULL, "links"))
        && *links == '"') {
      const char *fim = strchr(links + 1, '"');
      if (fim && (size_t)(fim - links - 1) < sizeof link) {
        memcpy(link, links + 1, (size_t)(fim - links - 1)); link[fim - links - 1] = 0;
      }
    } else if (r && !ok2xx(r, st)) {
      // only the non-2xx stops: 2xx "not downloaded yet" is the case of the three looks
      int v = falha(SRD, "info", st, r); free(r); return v;
    }
    free(r);
    if (!link[0]) sleep(1);
  }
  if (!link[0]) {
    printf("[debrid] %s nao esta em cache no Real-Debrid\n", infoHash);
    // ponytail: the torrent stays in RD's list. Deleting requires DELETE
    // /torrents/delete/<id>, and rede_apagar already exists — but removing here changes the
    // visible behavior of the account of whoever uses it, and that is a decision for whoever
    // is in charge, not a side effect of a resolver fix.
    return FORA;
  }

  urlenc(enc, sizeof enc, link);
  snprintf(corpo, sizeof corpo, "link=%s", enc);
  r = post_form(RD, "unrestrict/link", SRD, corpo, &st);
  if (!ok2xx(r, st) || !js_texto(r, NULL, "download", url, n)) {
    int v = falha(SRD, "unrestrict", st, r); free(r); return v;
  }
  free(r);
  return 1;
}

// ---------------------------------------------------------------- TorBox
//
// Routes (api.torbox.app/v1/api, official docs at api-docs.torbox.app and
// the official SDK torbox-sdk-py/src/torbox_api/services/torrents.py):
//   GET  torrents/checkcached?hash=&format=list   (get_torrent_cached_availability)
//   POST torrents/createtorrent                   (create_torrent)
//   GET  torrents/mylist?id=&bypass_cache=true    (get_torrent_list)
//   GET  torrents/requestdl?token=&torrent_id=&file_id=  (request_download_link)
//
// createtorrent goes out as multipart/form-data and NOT urlencoded: that is
// what the official SDK sends (set_body(request_body, "multipart/form-data"))
// and the docs don't promise the other format works. Building the multipart
// by hand here is ugly, but it is the only confirmed format — and guessing
// urlencoded would give a 4xx that only shows up on the machines of people
// who have TorBox.
#define BND "----nuvio-debrid"

// `soCache` 1 = add_only_if_cached (the automatic path); 0 = the user picked
// a torrent that is not cached and TorBox must DOWNLOAD it — TorBox's "P2P".
static char *tb_criar(const char *magnet, int soCache, int *st) {
  char url[300], auth[260], corpo[1200];
  const char *cab[3];
  snprintf(url, sizeof url, TB "/torrents/createtorrent");
  snprintf(auth, sizeof auth, "Authorization: Bearer %s", chave[STB]);
  cab[0] = auth;
  cab[1] = "Content-Type: multipart/form-data; boundary=" BND;
  cab[2] = NULL;
  // add_only_if_cached=true is what enforces this project's rule: the service
  // REFUSES what is not cached instead of starting to download. The cache
  // query above already filtered, but between one call and the other the item
  // can drop out of the cache, and without this the TV would sit waiting for
  // a download to start.
  snprintf(corpo, sizeof corpo,
           "--" BND "\r\nContent-Disposition: form-data; name=\"magnet\"\r\n\r\n%s\r\n"
           "--" BND "\r\nContent-Disposition: form-data; name=\"add_only_if_cached\"\r\n\r\n%s\r\n"
           "--" BND "--\r\n", magnet, soCache ? "true" : "false");
  return rede_postar_st(url, 15, cab, corpo, st);
}

// READY FOR requestdl? When cached, mylist already comes with
// download_finished (or download_present) true. A torrent TorBox is still
// downloading brings the file list as soon as it reads the metadata — and
// its requestdl fails. So when the user asked for a download, a listed file
// is not enough: the flag is what counts.
static int tbPronto(const char *r) {
  char b[16];
  return (js_bruto(r, NULL, "download_finished", b, sizeof b) && !strncmp(b, "true", 4))
      || (js_bruto(r, NULL, "download_present", b, sizeof b) && !strncmp(b, "true", 4));
}

// `baixar` 0: cached only (the automatic path). 1: the user picked the
// torrent and TorBox must download what it doesn't have — no checkcached
// (the caller already asked) and no add_only_if_cached. `pct` receives the
// progress while the torrent is still downloading.
static int resolverTB(const char *infoHash, int fileIdx, char *url, unsigned n,
                      int baixar, int *pct) {
  char h[80], magnet[300], rota[600];
  char *r; int st = 0, fid = -1, tent, tid, pronto = !baixar;
  const char *files, *el;

  hashMin(h, sizeof h, infoHash);
  if (baixar) goto criar;

  // 1) Only content ALREADY CACHED plays right away. `data` comes back as a
  //    list of {name,size,hash}; a missing or empty list means not cached,
  //    and then nothing is requested from the service.
  snprintf(rota, sizeof rota, "torrents/checkcached?hash=%s&format=list", h);
  r = get_auth(TB, rota, STB, &st);
  // A non-2xx here is NOT "not cached": that is how 1.4.0 wrote it, and a
  // rejected key (401/403) showed up in the log as if the content just
  // wasn't there.
  if (!ok2xx(r, st)) { int v = falha(STB, "checkcached", st, r); free(r); return v; }
  if (!js_array(r, NULL, "data")) {
    printf("[debrid] TorBox: %s fora de cache (HTTP %d)\n", h, st);
    free(r); return FORA;
  }
  free(r);

criar:
  snprintf(magnet, sizeof magnet, "magnet:?xt=urn:btih:%s", h);
  r = tb_criar(magnet, !baixar, &st);
  tid = ok2xx(r, st) ? (int)js_num(r, NULL, "torrent_id", -1) : -1;
  // THE 403 FROM RECORD 1541 COMES OUT HERE. The line still starts with
  // "TorBox createtorrent: HTTP" (what you search for in D1), now with the
  // body.
  //
  // HYPOTHESIS DISCARDED BEFORE WRITING THIS: "the app's libcurl sends no
  // User-Agent and TorBox's WAF refuses clients without a UA" (measured with
  // Trakt: 401 with UA, 403 without). Doesn't apply — rede.c:617 (GET) and
  // rede.c:768 (POST with status) put "Nuvio/1.0 (webOS)" on EVERY libcurl
  // request, and on Tizen the XHR doesn't let you set the UA and the browser
  // sends its own. If the new body comes back as a WAF HTML page instead of
  // TorBox's JSON, the question goes back to the UA (the value, not its
  // absence).
  // When told to download with the account at its active-download limit,
  // TorBox QUEUES the torrent and returns `queued_id` in place of
  // `torrent_id` (field from the docs, NOT checked against a real response).
  // It is not a failure: it is "downloading", just still in the queue.
  if (tid < 0 && baixar && ok2xx(r, st) && js_num(r, NULL, "queued_id", -1) >= 0) {
    printf("[debrid] TorBox: %s na fila de downloads do TorBox; fica na conta\n", h);
    if (pct) *pct = -1;
    free(r); return DEBRID_BAIXANDO;
  }
  if (tid < 0) {
    // "Not cached" on createtorrent in the automatic path (the item left the
    // cache between the two calls) is also just not cached, not a failure.
    int foraC = !baixar && r && (contem(r, "not cached") || contem(r, "not_cached"));
    int v = falha(STB, "createtorrent", st, r); free(r);
    return v == 0 && foraC ? FORA : v;
  }
  free(r);

  // 3) The fields here are "name"/"size", not RD's "path"/"bytes" — that is
  //    why escolherArquivo receives the names. Three 1 s peeks, as in RD:
  //    when cached the list is already there, and if it isn't it's not worth
  //    freezing the TV. When told to download: the same three peeks, but
  //    only a READY torrent (tbPronto) counts. What TorBox is still
  //    downloading becomes DEBRID_BAIXANDO with the progress — the TV isn't
  //    stuck for minutes on a network thread, and the torrent stays in the
  //    account so the next pick plays it.
  { char estado[48] = "";
    double prog = -1;
    for (tent = 0; tent < 3 && (fid < 0 || !pronto); tent++) {
      snprintf(rota, sizeof rota, "torrents/mylist?id=%d&bypass_cache=true", tid);
      r = get_auth(TB, rota, STB, &st);
      if (ok2xx(r, st)) {
        if (baixar) {
          pronto = tbPronto(r);
          prog = js_num(r, NULL, "progress", -1);
          js_texto(r, NULL, "download_state", estado, sizeof estado);
        }
        if ((files = js_array(r, NULL, "files"))
            && (el = escolherArquivo(files, fileIdx, "name", "size")) != NULL)
          fid = (int)js_num(el, js_fim(el), "id", -1);
      } else if (r) {
        int v = falha(STB, "mylist", st, r); free(r); return v;
      }
      free(r);
      if (fid < 0 || !pronto) sleep(1);
    }
    if (baixar && !pronto) {
      // TorBox's progress is a 0-1 fraction; some old client sent 0-100
      int p = prog < 0 ? -1 : prog <= 1.0 ? (int)(prog * 100 + 0.5) : (int)prog;
      if (pct) *pct = p;
      printf("[debrid] TorBox: %s baixando no TorBox (%d%%, estado=%s); fica na conta, "
             "a proxima escolha toca quando terminar\n", h, p, estado[0] ? estado : "-");
      return DEBRID_BAIXANDO;
    }
  }
  if (fid < 0) { printf("[debrid] TorBox: sem video utilizavel em %s\n", h); return 0; }

  // 4) THIS IS THE ONLY ROUTE THAT CARRIES THE KEY IN THE QUERY, and not by
  //    our choice: request_download_link puts `token` in add_query, not in a
  //    header. So this URL can never go to the log, neither whole nor in
  //    part — what comes out at the end of debrid_resolver is only the
  //    response passed through rede_url_publica.
  { char u[1200]; const char *cab[1];
    cab[0] = NULL;
    snprintf(u, sizeof u, TB "/torrents/requestdl?token=%s&torrent_id=%d&file_id=%d&redirect=false",
             chave[STB], tid, fid);
    r = rede_baixar_st(u, 15, cab, &st); }
  if (!ok2xx(r, st) || !js_texto_raiz(r, "data", url, n)) {
    // "requestdl" and not the URL: the URL carries the token (see above)
    int v = falha(STB, "requestdl", st, r); free(r); return v;
  }
  free(r);
  return 1;
}

// ---------------------------------------------------------------- Premiumize
//
// Routes (www.premiumize.me/api, official docs):
//   POST cache/check          items[]=<link>  -> {"status","response":[bool],...}
//   POST transfer/directdl    src=<link>      -> {"status","content":[{path,size,link}]}
//
// There is no "select file" step as in RD: directdl already returns ALL the
// torrent's files with the direct link for each, and the choice is local.

static int resolverPM(const char *infoHash, int fileIdx, char *url, unsigned n) {
  char magnet[300], enc[500], corpo[600], bruto[64];
  char *r; int st = 0, emCache;
  const char *cont, *el;

  snprintf(magnet, sizeof magnet, "magnet:?xt=urn:btih:%s", infoHash);
  urlenc(enc, sizeof enc, magnet);

  // The whole magnet as the item, not the bare hash: the docs describe the
  // parameter as "links to check", and the directdl just below receives this
  // same text in `src` — using the same form in both keeps "is cached" and
  // "give me the link" from talking about different things.
  snprintf(corpo, sizeof corpo, "items%%5B%%5D=%s", enc);
  r = post_form(PM, "cache/check", SPM, corpo, &st);
  // Premiumize reports an account error as 200 {"status":"error",
  // "message":...}, with no "response": falha() covers both (raw non-2xx,
  // 2xx with only the message).
  if (!ok2xx(r, st) || !js_bruto(r, NULL, "response", bruto, sizeof bruto)) {
    int v = falha(SPM, "cache/check", st, r); free(r); return v;
  }
  // The "response" array is of BOOLEANS, and js_array only knows how to open
  // an array of objects or of text — hence the raw read.
  emCache = 1;
  {
    const char *q = bruto;
    if (*q == '[') q++;
    while (*q && (unsigned char)*q <= ' ') q++;
    emCache = !strncmp(q, "true", 4);
  }
  free(r);
  if (!emCache) {
    printf("[debrid] Premiumize: %s fora de cache (HTTP %d)\n", infoHash, st);
    return FORA;
  }

  snprintf(corpo, sizeof corpo, "src=%s", enc);
  r = post_form(PM, "transfer/directdl", SPM, corpo, &st);
  if (!ok2xx(r, st) || !(cont = js_array(r, NULL, "content"))) {
    int v = falha(SPM, "directdl", st, r); free(r); return v;
  }
  el = escolherArquivo(cont, fileIdx, "path", "size");
  // "link" and not "stream_link": the latter is the transcoded version, which
  // doesn't always exist and isn't always the file that was asked for.
  if (!el || !js_texto(el, js_fim(el), "link", url, n)) {
    printf("[debrid] Premiumize: sem video utilizavel em %s\n", infoHash);
    free(r); return 0;
  }
  free(r);
  return 1;
}

// ---------------------------------------------------------------- resolver

// One pass over the services with a key, in FIXED ORDER. `baixarTB` 1 =
// TorBox enters "download" mode (manual choice, second pass); `so` >= 0
// limits the pass to one service. Returns 1 (url ready), DEBRID_BAIXANDO
// (who and how much in *qb/*pct), or 0. `*fora` receives the mask of the
// services that answered "not cached".
static int volta(const char *infoHash, int fileIdx, char *url, unsigned n,
                 int baixarTB, int so, int *qb, int *pct, int *fora) {
  int q;
  unsigned g = atomic_load(&geracao);

  // FIXED ORDER: Real-Debrid, TorBox, Premiumize; the FIRST ONE TO RESOLVE
  // wins, not the first one that has a key. Someone with two accounts usually
  // has a main one, and from here there is no way to know which — so the
  // order is always the same (predictable in the log, which is what you read
  // in a bug report) and each one only costs a cache query when it doesn't
  // have the content.
  for (q = 0; q < SN; q++) {
    int deu, p = -1;
    if (!chave[q][0] || (so >= 0 && q != so)) continue;
    // Refused by the account in this search: don't even try, move on to the
    // next service. This is what was missing in record 1541 — Premiumize
    // was only asked after each TorBox 403, torrent by torrent.
    if (atomic_load(&recusado[q]) || atomic_load(&semPlano[q])) continue;
    url[0] = 0;
    deu = (q == SRD) ? resolverRD(infoHash, fileIdx, url, n, &p)
        : (q == STB) ? resolverTB(infoHash, fileIdx, url, n, baixarTB, &p)
                     : resolverPM(infoHash, fileIdx, url, n);
    if (deu < 0) {
      int zero = 0;
      // only the first thread to see the refusal writes the line, and only if the
      // search is still the same one (see `geracao`)
      if (atomic_load(&geracao) == g
          && atomic_compare_exchange_strong(&recusado[q], &zero, -deu))
        printf("[debrid] %s: recusa da conta (HTTP %d), fora do resto desta busca\n",
               nomeServ[q], -deu);
      url[0] = 0;
      continue;
    }
    if (deu == FORA) {
      if (fora) *fora |= 1 << q;
      // Real-Debrid has already STARTED downloading (addMagnet + selectFiles): for
      // the manual choice that is "downloading", with the progress it gave.
      if (q == SRD && qb && *qb < 0) { *qb = SRD; if (pct) *pct = p; }
      url[0] = 0;
      continue;
    }
    if (deu == DEBRID_BAIXANDO) {
      if (qb && *qb < 0) { *qb = q; if (pct) *pct = p; }
      url[0] = 0;
      continue;
    }
    if (deu && url[0]) {
      // THIS URL'S PATH IS THE CREDENTIAL: it is the direct link the service
      // returns, and whoever has it downloads using the requester's account.
      // See rede_url_publica in rede.h. It applies to all three — RD's
      // /d/<key>/, TorBox's signed link and Premiumize's.
      char seg[120];
      printf("[debrid] %s: %s -> %s\n", nomeServ[q], infoHash,
             rede_url_publica(url, seg, sizeof seg));
      return 1;
    }
    url[0] = 0;
  }
  return qb && *qb >= 0 ? DEBRID_BAIXANDO : 0;
}

int debrid_resolver(const char *infoHash, int fileIdx, char *url, unsigned n) {
  int fora = 0, r;
  if (!infoHash || !*infoHash || !url || n == 0) return 0;
  r = volta(infoHash, fileIdx, url, n, 0, -1, NULL, NULL, &fora);
  if (r != 1 && fora) atomic_fetch_add(&foraCache, 1);
  return r == 1;
}

int debrid_resolver_escolhido(const char *infoHash, int fileIdx, char *url,
                              unsigned n, char *servico, unsigned ns, int *pct) {
  int fora = 0, qb = -1, p = -1, r;
  if (servico && ns) servico[0] = 0;
  if (pct) *pct = -1;
  if (!infoHash || !*infoHash || !url || n == 0) return 0;
  printf("[debrid] escolha manual do torrent %s: em cache primeiro, depois baixar\n",
         infoHash);
  // 1a volta: em cache em qualquer servico — exatamente como o automatico.
  r = volta(infoHash, fileIdx, url, n, 0, -1, &qb, &p, &fora);
  // 2nd pass: TorBox answered "not cached" and the user wants THIS torrent:
  // tell it to download. Only TorBox needs this — Real-Debrid already started
  // downloading in the 1st pass (addMagnet), and Premiumize stays as it was
  // (nobody asked for its transfer/create and it has no test).
  if (r != 1 && (fora & (1 << STB))) {
    int qb2 = -1, p2 = -1;
    r = volta(infoHash, fileIdx, url, n, 1, STB, &qb2, &p2, NULL);
    if (r == DEBRID_BAIXANDO) { qb = qb2; p = p2; }
  }
  if (r == 1) return 1;
  if (qb >= 0) {
    if (servico && ns) snprintf(servico, ns, "%s", nomeServ[qb]);
    if (pct) *pct = p;
    return DEBRID_BAIXANDO;
  }
  return 0;
}
