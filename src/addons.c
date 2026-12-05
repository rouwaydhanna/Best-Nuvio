#include "addons.h"
#include "idioma.h"
#include "linguas.h"
#include "streams.h"
#include "debrid.h"
#include "rede.h"
#include "js.h"
#include "marco.h"
#include "fontecache.h"
#include "plugins.h"
// Only for the SINGLE manifest cache (desc_manifesto_cache_obter/guardar): see
// the big note in sondar(), further below.
#include "descoberta.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <pthread.h>
#include <stdatomic.h>

// The limit is the same as the sync one. With 16, an account of 18 addons cut
// off precisely the Xperience instance used by the collections at the end of
// the list: the folder showed up, but said the addon was not installed. The
// common limit stays in the header.
#define ADD_MAX ADD_LIST_MAX

// `fonte` marks who actually delivers streams. Discovered from the manifest:
// Xperience declares resources catalog/meta/subtitles and NO stream, so it
// answered {"streams":[]} for everything. Querying one that does not provide
// is a round-trip thrown away on EVERY title opening.
// `ativo` exists because the list needs to SHOW what is turned off. Before, an
// addon turned off on the account was discarded on read, so there was no way
// to see it or turn it back on from the TV — only from the phone.
// `sondado` says whether the capabilities came from the MANIFEST or are the
// initial guess. The difference matters on screen: "I don't know yet" is
// different from "does not provide".
static struct {
  char nome[64], nomeBase[64]; char base[ADD_URL_MAX];
  // Some addons configure the instance through the manifest query. It must
  // accompany /stream and /subtitles, after the resource path.
  char query[ADD_URL_MAX];
  int fonte, catalogo, legenda, meta;
  int ativo, sondado;
  char id[96];   // manifest "id"; the account's collections point to it
  // Channel catalogs from the manifest (see addons_catalogos_canal). `canalLido`
  // separates "declares none" from "manifest not read yet".
  AddCatCanal canal[ADD_CANAL_MAX]; int nCanal, canalLido;
} addon[ADD_MAX];
static int nAddon;
static unsigned versaoLista;   // ver addons_versao

// Two configured installations of the same addon may have the same name in the
// manifest, but different URLs and sources. The name that accompanies each
// Stream must be unique; the sources sheet uses this name as the key of the
// filters.
static void atualizarNomes(void) {
  for (int i = 0; i < nAddon; i++) {
    const char *base = addon[i].nomeBase[0] ? addon[i].nomeBase : "Addon";
    int total = 0, ordem = 0;
    for (int j = 0; j < nAddon; j++)
      if (!strcmp(addon[j].nomeBase, base)) {
        total++;
        if (j <= i) ordem++;
      }
    if (total > 1)
      snprintf(addon[i].nome, sizeof addon[i].nome, "%.56s (%d)", base, ordem);
    else snprintf(addon[i].nome, sizeof addon[i].nome, "%s", base);
  }
}
static _Atomic AddEstado estado = ADD_PARADO;
static pthread_t fio;
static char alvoId[64], alvoTipo[16];
const char *addons_tipo_alvo(void) { return alvoTipo; }
// BASE OF THE ADDON THAT PUBLISHED THE TARGET, when known (channel coming from
// the guide). With it, the query goes ONLY to that addon. Empty = all, as it
// always was.
//
// WHY: a "Meu Futebol" channel asked FrostView, Debridio and AIOStreams for a
// source — and FrostView, down with 408 all day, held the response until its
// timeout. MEASURED on the C9 on 09/18, owner at the controls: FrostView on,
// tens of seconds and an error card; off, 1.6 s from key press to source. The
// channel was never theirs. There is no reason to ask whoever did not publish
// the channel — the channel id belongs to the addon that declared it, and
// another addon does not know it (Meu Futebol answers 404 to a foreign id,
// already measured today).
static char alvoBase[ADD_URL_MAX];
// THE COPY THAT THE THREAD READS. app.c calls addons_definir_origem(NULL)
// right after addons_buscar, and the thread only wakes up after that: reading
// alvoBase directly it found the origin empty and asked ALL the addons —
// MEASURED on the C9 on 09/18 (Debridio and AIOStreams queried per Meu Futebol
// channel with the origin defined). The search copies at dispatch; whatever the
// app zeroes afterward no longer matters.
static char fioBase[ADD_URL_MAX];
static int fioVivo;
static Stream *resultado;
static int nResultado;
static Stream *parcialResultado;
static int nParcial;
static _Atomic int parcialPronto;
static char pendId[64], pendTipo[16];
// The current target is being fetched by the guide's PREFETCH (fontecache.c),
// and not by `fio`: addons_buscar found it on the way and decided to wait
// instead of repeating. addons_estado is the one that harvests. See
// addons_buscar.
static int adotado;
static void dispararBusca(void);

// The addon's BASE from the stored URL (local file or account). The URL
// points to the manifest; the base is it without the suffix, and it is from
// it that <base>/catalog/..., <base>/stream/... and <base>/manifest.json come.
//
// THE RULE IS ONE, AND IT LIVES HERE. There were three copies of it (local
// file, account and the "did the list change?" comparison) and all three had
// the same hole: they only recognized "/manifest.json" at the EXACT END of the
// string. Bingecat delivers the URL as .../manifest.json?ver=N — with a query
// string — and the suffix did not match. The "base" ended up being the whole
// URL, and EVERY request became .../manifest.json?ver=N/catalog/movie/<id>.json.
// Its server answers that with the manifest itself (HTTP 200, body with
// "catalogs" and without "metas"), so lerCatalogo saw "answered, zero items"
// and the log said "catalogo vazio" (empty catalog) for all 21 catalogs,
// including "Because you watched Silo" — a catalog that, asked with the right
// base, returns 12 titles. And that is issue #24 in full: it was not a missing
// parameter, it was the URL.
//
// The base is separated from the query to build the path BEFORE the
// parameters. Some addons configure the instance through the query; discarding
// it made the source and subtitle queries hit another configuration.
static void baseNormalizada(const char *url, char *dst, size_t tam) {
  size_t k;
  char *q;
  snprintf(dst, tam, "%s", url);
  q = strchr(dst, '?');
  if (q) *q = 0;
  k = strlen(dst);
  if (k > 14 && !strcmp(dst + k - 14, "/manifest.json")) { k -= 14; dst[k] = 0; }
  // Trailing slash out in both cases: "<base>//catalog" is a different URL from
  // "<base>/catalog" for more than one server.
  while (k && dst[k - 1] == '/') dst[--k] = 0;
}

static void queryDaUrl(const char *url, char *dst, size_t tam) {
  const char *q = url ? strchr(url, '?') : NULL;
  snprintf(dst, tam, "%s", q ? q : "");
}

int addons_montar_url(int i, const char *recurso, char *dst, size_t tam) {
  int n;
  if (!dst || !tam || i < 0 || i >= nAddon || !recurso || recurso[0] != '/')
    return 0;
  n = snprintf(dst, tam, "%s%s%s", addon[i].base, recurso, addon[i].query);
  if (n < 0 || (size_t)n >= tam) { dst[0] = 0; return 0; }
  return 1;
}

// --- reading the configuration file -----------------------------------------

// Profile whose account sent the current list; 0 = package or nothing. See addons.h.
static int perfilLista;
void addons_marcar_da_conta(int perfil) { perfilLista = perfil > 0 ? perfil : 0; }
int  addons_perfil_da_lista(void) { return perfilLista; }

int addons_carregar(const char *dirArte) {
  char caminho[600], linha[ADD_URL_MAX + 256];
  FILE *f;
  perfilLista = 0;
  snprintf(caminho, sizeof caminho, "%s/addons.txt", dirArte ? dirArte : ".");
  f = fopen(caminho, "r");
  if (!f) { printf("[addons] sem %s\n", caminho); return 0; }
  nAddon = 0;
  while (nAddon < ADD_MAX && fgets(linha, sizeof linha, f)) {
    char *tab = strchr(linha, '\t');
    char *fim;
    // TAB and not "|" as the separator: addon names really contain "|"
    // ("AIOStreams | ElfHosted") and splitting at the first pipe corrupted the URL.
    if (!tab) continue;
    *tab = 0;
    fim = tab + 1 + strlen(tab + 1);
    while (fim > tab + 1 && (fim[-1] == '\n' || fim[-1] == '\r' || fim[-1] == ' ')) *--fim = 0;
    if (linha[0] == '#' || !tab[1]) continue;
    // Terceira coluna (opcional): 1 = fornece stream. Ausente vale 1, para
    // arquivo antigo continuar funcionando.
    addon[nAddon].fonte = 1;
    addon[nAddon].catalogo = 1;
    addon[nAddon].legenda = 0;
    addon[nAddon].meta = 1;
    { char *tab2 = strchr(tab + 1, '\t');
      if (tab2) {
        char *tab3;
        *tab2 = 0;
        tab3 = strchr(tab2 + 1, '\t');
        if (tab3) {
          char *tab4 = strchr(tab3 + 1, '\t');
          *tab3 = 0;
          if (tab4) { *tab4 = 0; addon[nAddon].legenda = atoi(tab4 + 1); }
          addon[nAddon].catalogo = atoi(tab3 + 1);
        }
        addon[nAddon].fonte = atoi(tab2 + 1);
      } }
    // ENABLED. The file has no enabled/disabled column — whoever writes it is
    // saying "use these". This line was missing, and the entry was born with
    // ativo=0 (the array is static, born zeroed): addons_consultar requires
    // `ativo && fonte`, so NO addon from the file was queried for source, for
    // subtitle (buscarLegendas loop) or for catalog (addons_tem_catalogo) —
    // they showed up in the list and were good for nothing. It only went
    // unreported because the account list arrives right after and replaces the
    // file's on almost every device; whoever has no account was left with
    // nothing.
    addon[nAddon].ativo = 1;
    snprintf(addon[nAddon].nomeBase, sizeof addon[nAddon].nomeBase, "%s", linha);
    baseNormalizada(tab + 1, addon[nAddon].base, sizeof addon[nAddon].base);
    queryDaUrl(tab + 1, addon[nAddon].query, sizeof addon[nAddon].query);
    nAddon++;
  }
  fclose(f);
  atualizarNomes();
  { int f = 0, k;
    for (k = 0; k < nAddon; k++) f += addon[k].fonte;
    printf("[addons] %d configurados, %d fornecem stream\n", nAddon, f); }
  return nAddon;
}

// Is the list that arrived EQUAL to the one already in effect?
//
// Without this question, `remontar` was triggered on every sync cycle just
// because the response arrived — and the response arrives every five minutes,
// identical. The result was a full discovery cycle (Trakt, all the manifests,
// all the catalogs) every five minutes, forever, and the home re-settling with
// it. It is also what republishes the catalog from under someone sitting on a
// title page.
static int listaIgual(const AddonRemoto *nova, int n) {
  int i, k = 0;
  for (i = 0; i < n && k < ADD_MAX; i++) {
    char base[ADD_URL_MAX];
    if (!nova[i].url[0]) continue;
    baseNormalizada(nova[i].url, base, sizeof base);
    if (k >= nAddon) return 0;
    if (strcmp(addon[k].base, base)) return 0;
    { char query[ADD_URL_MAX];
      queryDaUrl(nova[i].url, query, sizeof query);
      if (strcmp(addon[k].query, query)) return 0; }
    if (addon[k].ativo != (nova[i].ativo ? 1 : 0)) return 0;
    k++;
  }
  return k == nAddon;
}

int addons_definir_lista(const AddonRemoto *nova, int n) {
  int i, aceitos = 0;
  if (!nova || n <= 0) {
    // Empty does not replace. See the comment in the header: an empty response
    // cannot be told apart from a deletion, and the difference between the two
    // is the person being left with no source at all or not.
    printf("[addons] lista da conta veio vazia; mantendo a local (%d)\n", nAddon);
    return 0;
  }
  // NOTHING CHANGED: do not replace and say it did not change. Replacing would
  // be worse than useless — the loop below zeroes `sondado` and the manifest
  // `id`, so reapplying an identical list would throw away what the probe
  // learned and make the account's collections lose the addons' URL until the
  // next read.
  if (listaIgual(nova, n)) return 0;
  for (i = 0; i < n && aceitos < ADD_MAX; i++) {
    // An addon turned OFF also goes in: it shows up in the list and can be turned
    // back on here. It is just not queried (see ativoParaConsulta).
    if (!nova[i].url[0]) continue;
    // ZERO THE WHOLE ENTRY, and not just the fields the account brings.
    //
    // `id` (the manifest's) is only filled by the probe, and this loop never
    // touched it: on a second call — and it happens every sync cycle — the
    // slot inherited the id of the addon that was BEFORE it in that position,
    // now with a different base. addons_base_por_id started returning the WRONG
    // base for that id, and the ones that query this map are the account's
    // collection sources (colecoes.c): the folder opened another addon's
    // catalog, or none.
    memset(&addon[aceitos], 0, sizeof addon[aceitos]);
    snprintf(addon[aceitos].nomeBase, sizeof addon[aceitos].nomeBase, "%s",
             nova[i].nome[0] ? nova[i].nome : "Addon");
    baseNormalizada(nova[i].url, addon[aceitos].base, sizeof addon[aceitos].base);
    queryDaUrl(nova[i].url, addon[aceitos].query, sizeof addon[aceitos].query);
    // The account does not say what each addon provides; the manifest would, and
    // querying all of them at startup would cost one trip per addon. Assuming
    // it provides everything makes at most one extra empty query per title —
    // the opposite (assuming it does not provide) would hide real sources.
    // Until the manifest answers, it is assumed to provide everything —
    // including SUBTITLES, which used to stay at 0 and contradicted the comment
    // above. The effect of legenda=0 was worse than an extra query:
    // buscarLegendas skips whoever does not declare subtitles, so on a synced
    // account OpenSubtitles was never queried and there were no subtitles at
    // all.
    addon[aceitos].fonte = 1;
    addon[aceitos].catalogo = 1;
    addon[aceitos].legenda = 1;
    addon[aceitos].meta = 1;
    addon[aceitos].sondado = 0;
    addon[aceitos].canalLido = 0; addon[aceitos].nCanal = 0;
    addon[aceitos].ativo = nova[i].ativo ? 1 : 0;
    aceitos++;
  }
  if (aceitos == 0) {
    printf("[addons] a conta veio sem addons utilizaveis; mantendo a local\n");
    return 0;
  }
  nAddon = aceitos;
  atualizarNomes();
  printf("[addons] %d vindos da conta\n", nAddon);
  // SAY WHEN IT CUT. An addon that vanishes without a log line is
  // indistinguishable from an addon the account does not have.
  { int uteis = 0, q;
    for (q = 0; q < n; q++) if (nova[q].url[0]) uteis++;
    if (uteis > aceitos)
      printf("[addons] %d da conta ficaram de fora: o app guarda no maximo %d\n",
             uteis - aceitos, ADD_MAX); }
  versaoLista++;
  return 1;
}

int addons_exportar(AddonRemoto *saida, int max) {
  int i, k = 0;
  for (i = 0; i < nAddon && k < max; i++) {
    // The "(1)/(2)" suffix belongs to the interface only; do not write this
    // generated name back to the account, or the next sync accumulates
    // artificial nicknames.
    snprintf(saida[k].nome, sizeof saida[k].nome, "%s", addon[i].nomeBase);
    // The account stores the manifest URL. Exporting only the base removed this
    // suffix and could overwrite a valid configuration on the next sync.
    if (snprintf(saida[k].url, sizeof saida[k].url, "%s/manifest.json%s",
                 addon[i].base, addon[i].query) >= (int)sizeof saida[k].url)
      continue;
    saida[k].ativo = addon[i].ativo;
    k++;
  }
  return k;
}

void addons_esquecer(void) {
  memset(addon, 0, sizeof addon);
  nAddon = 0;
  perfilLista = 0;
  versaoLista++;
  printf("[addons] lista esquecida (saiu da conta)\n");
}

int addons_n(void) { return nAddon; }
// Goes up on every change to the LIST (account, on/off, addition, forget).
// Whoever already queried sources with the old list redoes the query when it
// sees the change.
unsigned addons_versao(void) { return versaoLista; }

// The manifest id ("com.frostview"), or "" while the probe has not read it. It
// is the prefix of the homeCatalogKey of this addon's catalogs — and that is
// why the ghost pruning in fileiras.c asks for it.
const char *addons_id_manifesto(int i) {
  return (i >= 0 && i < nAddon) ? addon[i].id : "";
}
// Display name by manifest id; "" when no addon in the list has that id
// (addon removed, or the probe has not read the manifest yet).
const char *addons_nome_por_id(const char *id) {
  int i;
  if (!id || !id[0]) return "";
  for (i = 0; i < nAddon; i++) if (addon[i].id[0] && !strcmp(addon[i].id, id)) return addon[i].nome;
  return "";
}

const char *addons_base(int i) {
  return (i >= 0 && i < nAddon) ? addon[i].base : "";
}

// Fourth column of addons.txt. Like the stream one, absent counts as 1 — an
// old file keeps working, it just makes one extra query that may come back
// empty.
int addons_tem_catalogo(int i) {
  return (i >= 0 && i < nAddon) ? (addon[i].ativo && addon[i].catalogo) : 0;
}
int addons_tem_meta(int i) {
  return (i >= 0 && i < nAddon) ? (addon[i].ativo && addon[i].meta) : 0;
}
AddEstado addons_estado(void) {
  AddEstado e = atomic_load(&estado);
  // The HTTP addons have already answered, but JS plugins may still be reading
  // providers. Show the direct sources now and release autoplay.
  if (atomic_exchange(&parcialPronto, 0)) {
    if (!pendId[0]) stream_definir_lista(parcialResultado, nParcial);
    free(parcialResultado);
    parcialResultado = NULL;
    nParcial = 0;
  }
  // Publishes on the UI thread: no drawing observes a partially written list.
  if (fioVivo && e != ADD_BUSCANDO) {
    pthread_join(fio, NULL);
    fioVivo = 0;
    if (!pendId[0]) stream_definir_lista(resultado, nResultado);
    free(resultado); resultado = NULL; nResultado = 0;
    if (pendId[0]) {
      char id[64], tipo[16];
      snprintf(id, sizeof id, "%s", pendId);
      snprintf(tipo, sizeof tipo, "%s", pendTipo);
      pendId[0] = 0;
      addons_buscar(id, tipo);
      return ADD_BUSCANDO;
    }
    e = atomic_load(&estado);
  }
  // The target is on its way via prefetch: harvest when it arrives. If the
  // prefetch gave up or brought nothing, the real search goes out from here —
  // the request never stays hanging on "buscando" (searching) because of a
  // shortcut that did not work.
  if (adotado && !fioVivo) {
    Stream *l; int n;
    int r = fontecache_pegar(alvoId, alvoTipo, &l, &n);
    if (r == FC_ACERTO) {
      adotado = 0;
      printf("[addons] %s: %d fontes do prefetch\n", alvoId, n);
      stream_definir_lista(l, n);
      free(l);
      estado = n ? ADD_PRONTO : ADD_VAZIO;
      return atomic_load(&estado);
    }
    if (r == FC_NADA) { adotado = 0; dispararBusca(); }
    return ADD_BUSCANDO;
  }
  // Main search idle: it is the pending prefetch's turn, if there is one.
  if (e != ADD_BUSCANDO && !fioVivo) fontecache_avancar();
  return e;
}

int addons_ocupado(void) {
  return fioVivo || adotado || atomic_load(&estado) == ADD_BUSCANDO;
}

// --- tolerant JSON reading --------------------------------------------------
// A full parser does not pay for itself here: the format is known and shallow,
// and what matters is never hanging on a missing field. Each function returns
// what it found or nothing, and the caller decides.

static const char *pulaEspaco(const char *p) {
  while (*p && (unsigned char)*p <= ' ') p++;
  return p;
}

// Copies the text value of "key" inside the object that starts at `obj`,
// honoring escapes. Returns 1 if found.
static int campoTexto(const char *obj, const char *fimObj, const char *chave,
                      char *dst, size_t tam) {
  char busca[48];
  const char *p;
  size_t k = 0;
  snprintf(busca, sizeof busca, "\"%s\"", chave);
  p = strstr(obj, busca);
  if (!p || p >= fimObj) return 0;
  p = pulaEspaco(p + strlen(busca));
  if (*p != ':') return 0;
  p = pulaEspaco(p + 1);
  if (*p != '"') return 0;
  p++;
  while (*p && *p != '"' && k + 1 < tam) {
    if (*p == '\\' && p[1]) {
      p++;
      // \u..... becomes "?" on purpose: the names come full of emoji and the text
      // is only for display. Decoding UTF-16 here would be work with no return.
      if (*p == 'u') { p += 5; dst[k++] = ' '; continue; }
      if (*p == 'n' || *p == 't' || *p == 'r') { p++; dst[k++] = ' '; continue; }
    }
    dst[k++] = *p++;
  }
  dst[k] = 0;
  return k > 0;
}

// Finds the end of the JSON object that starts at `p` (which points to '{').
static const char *fimObjeto(const char *p) {
  int prof = 0, texto = 0;
  for (; *p; p++) {
    if (texto) { if (*p == '\\') p++; else if (*p == '"') texto = 0; continue; }
    if (*p == '"') texto = 1;
    else if (*p == '{') prof++;
    else if (*p == '}' && --prof == 0) return p + 1;
  }
  return p;
}

// --- legendas ---------------------------------------------------------------

static Legenda legs[LEG_MAX];
static int nLegs;
static pthread_t fioLeg;
static int fioLegVivo, fioLegCriado, legParar;
static char legId[64], legTipo[16];
static unsigned legGeracao;
static pthread_mutex_t legTrava = PTHREAD_MUTEX_INITIALIZER;

int addons_n_legendas(void) {
  int n;
  pthread_mutex_lock(&legTrava); n = nLegs; pthread_mutex_unlock(&legTrava);
  return n;
}
int addons_legendas_prontas(void) {
  int r;
  pthread_mutex_lock(&legTrava); r = !fioLegVivo && legId[0]; pthread_mutex_unlock(&legTrava);
  return r;
}
const Legenda *addons_legenda(int i) {
  const Legenda *r = NULL;
  pthread_mutex_lock(&legTrava);
  if (i >= 0 && i < nLegs) r = &legs[i];
  pthread_mutex_unlock(&legTrava);
  return r;
}

// Language groups of the subtitle search, IN THE ORDER they appear.
//
// WHAT WAS HERE: two hardcoded lists ("pob","pt-br",... and "eng","en",...)
// with the comment "the user explicitly asked for these two groups". Every
// subtitle in another language was dropped without warning — whoever installs
// the package and speaks Spanish opened the player and found no subtitle at
// all.
//
// NOW: the groups come from the preference (this TV's Settings, otherwise the
// account). With NO preference at all, there is ONE empty group, and an empty
// group matches everything: the list comes out unfiltered. See linguas.h.
static int gruposIdioma(const char *g[2]) {
  const char *a = ling_legenda(), *b = ling_legenda2();
  int n = 0;
  if (a[0] && strcasecmp(a, "none")) g[n++] = a;
  if (b[0] && strcasecmp(b, "none") && !ling_casa(b, a)) g[n++] = b;
  if (!n) { g[n++] = ""; }
  return n;
}


static int pedidoMudou(unsigned geracao) {
  int mudou;
  pthread_mutex_lock(&legTrava);
  mudou = legParar || geracao != legGeracao;
  pthread_mutex_unlock(&legTrava);
  return mudou;
}

static void episodioPedido(const char *id, int *temporada, int *episodio) {
  const char *p = strchr(id, ':');
  *temporada = *episodio = 0;
  if (p) sscanf(p + 1, "%d:%d", temporada, episodio);
}

static int episodioCorreto(const char *obj, const char *fim, int temporada, int episodio) {
  int t, e;
  if (temporada <= 0 || episodio <= 0) return 1;
  t = (int)js_num(obj, fim, "season", -1);
  e = (int)js_num(obj, fim, "episode", -1);
  // Some older addons do not return the fields. When they do, they are a
  // guarantee: never show S2E3 on a search for S2E4.
  if ((t >= 0 && t != temporada) || (e >= 0 && e != episodio)) return 0;
  if (t >= 0 || e >= 0) return 1;
  // Some addons omit season/episode but return the episode in the file name.
  // Before, we accepted S02E03 on a search for S2E4 and then fabricated the
  // S2E4 label based on the request, hiding the error. If the name carries a
  // verifiable identity, it must match; a name without a marker is still
  // accepted.
  { char nome[160] = "", baixo[160]; size_t i;
    if (!js_texto(obj, fim, "subtitleFileName", nome, sizeof nome))
      js_texto(obj, fim, "movieReleaseName", nome, sizeof nome);
    for (i = 0; nome[i] && i + 1 < sizeof baixo; i++)
      baixo[i] = (char)tolower((unsigned char)nome[i]);
    baixo[i] = 0;
    for (i = 0; baixo[i]; i++) {
      int nt = -1, ne = -1;
      if (sscanf(baixo + i, "s%2de%2d", &nt, &ne) == 2 ||
          sscanf(baixo + i, "%2dx%2d", &nt, &ne) == 2)
        return nt == temporada && ne == episodio;
    }
  }
  return 1;
}

#define LEG_FIOS 4
#define LEG_POR_ADDON 32
typedef struct {
  char id[64], tipo[16];
  unsigned geracao;
  int indices[ADD_MAX], n, proximo;
  char *corpos[ADD_MAX];
  pthread_mutex_t trava;
} ConsultaLeg;

static void *fioLegendasAddon(void *u) {
  ConsultaLeg *c = u;
  for (;;) {
    int ordem, i;
    char url[ADD_REQUEST_URL_MAX];
    pthread_mutex_lock(&c->trava);
    ordem = c->proximo++;
    pthread_mutex_unlock(&c->trava);
    if (ordem >= c->n || pedidoMudou(c->geracao)) return NULL;
    i = c->indices[ordem];
    { char recurso[160];
      snprintf(recurso, sizeof recurso, "/subtitles/%s/%s.json", c->tipo, c->id);
      if (!addons_montar_url(i, recurso, url, sizeof url)) continue; }
    c->corpos[ordem] = rede_baixar(url, 12);
  }
}

static void *buscarLegendas(void *u) {
  (void)u;
  for (;;) {
    Legenda *achadas = calloc(LEG_MAX, sizeof *achadas);
    Legenda *porAddon[ADD_MAX] = {0};
    int contagem[ADD_MAX] = {0};
    ConsultaLeg c = {0};
    char id[64], tipo[16];
    unsigned geracao;
    int nAchadas = 0, temporada, episodio, i, k;

    if (!achadas) {
      pthread_mutex_lock(&legTrava);
      fioLegVivo = 0;
      pthread_mutex_unlock(&legTrava);
      return NULL;
    }

    pthread_mutex_lock(&legTrava);
    if (legParar) { fioLegVivo = 0; pthread_mutex_unlock(&legTrava); free(achadas); return NULL; }
    snprintf(id, sizeof id, "%s", legId);
    snprintf(tipo, sizeof tipo, "%s", legTipo);
    geracao = legGeracao;
    pthread_mutex_unlock(&legTrava);
    episodioPedido(id, &temporada, &episodio);

    snprintf(c.id, sizeof c.id, "%s", id);
    snprintf(c.tipo, sizeof c.tipo, "%s", tipo);
    c.geracao = geracao;
    for (i = 0; i < nAddon; i++)
      if (addon[i].ativo && addon[i].legenda) c.indices[c.n++] = i;
    pthread_mutex_init(&c.trava, NULL);
    if (c.n) {
      pthread_t fios[LEG_FIOS];
      int feitos = 0;
      for (i = 0; i < c.n && i < LEG_FIOS; i++)
        if (pthread_create(&fios[feitos], NULL, fioLegendasAddon, &c) == 0) feitos++;
      if (!feitos) fioLegendasAddon(&c);
      for (i = 0; i < feitos; i++) pthread_join(fios[i], NULL);
    }
    pthread_mutex_destroy(&c.trava);

    if (!pedidoMudou(geracao)) for (i = 0; i < c.n; i++) {
      const char *p = c.corpos[i] ? js_array(c.corpos[i], NULL, "subtitles") : NULL;
      const char *grupos[2];
      int nGrupos = gruposIdioma(grupos), gi;
      if (!p) continue;
      porAddon[i] = calloc(LEG_POR_ADDON, sizeof(Legenda));
      if (!porAddon[i]) continue;
      // Preferred and alternate first, but other languages remain
      // accessible. Each addon gets room before the results are merged.
      for (gi = 0; gi <= nGrupos && contagem[i] < LEG_POR_ADDON; gi++) {
        const char *q = p;
        while (q && contagem[i] < LEG_POR_ADDON) {
          const char *f = js_fim(q);
          char l[16] = "", nome[120] = "";
          Legenda *d = &porAddon[i][contagem[i]];
          int grupo = -1, g;
          js_texto(q, f, "lang", l, sizeof l);
          for (g = 0; g < nGrupos; g++) if (ling_casa(l, grupos[g])) { grupo = g; break; }
          if (l[0] && ling_legenda_visivel(l) &&
              (gi == grupo || (gi == nGrupos && grupo < 0)) &&
              episodioCorreto(q, f, temporada, episodio) &&
              js_texto(q, f, "url", d->url, sizeof d->url)) {
            js_texto(q, f, "subtitleFileName", nome, sizeof nome);
            if (!nome[0]) js_texto(q, f, "movieReleaseName", nome, sizeof nome);
            snprintf(d->idioma, sizeof d->idioma, "%s", l);
            snprintf(d->provedor, sizeof d->provedor, "%s", addon[c.indices[i]].nome);
            if (temporada > 0 && episodio > 0)
              snprintf(d->rotulo, sizeof d->rotulo, i18n("T%dE%d  \xc2\xb7  %s%s%.22s"),
                       temporada, episodio, i18n(ling_nome(l)), nome[0] ? "  \xc2\xb7  " : "", nome);
            else
              snprintf(d->rotulo, sizeof d->rotulo, "%s%s%.36s",
                       i18n(ling_nome(l)), nome[0] ? "  \xc2\xb7  " : "", nome);
            contagem[i]++;
          }
          q = js_prox(f);
        }
      }
      printf("[legendas] %s: %d resultado(s)\n", addon[c.indices[i]].nome, contagem[i]);
    }
    // Rounds keep the first addon from taking up the global limit alone.
    for (k = 0; k < LEG_POR_ADDON && nAchadas < LEG_MAX; k++)
      for (i = 0; i < c.n && nAchadas < LEG_MAX; i++)
        if (k < contagem[i]) achadas[nAchadas++] = porAddon[i][k];
    for (i = 0; i < c.n; i++) { free(porAddon[i]); free(c.corpos[i]); }

    pthread_mutex_lock(&legTrava);
    if (legParar) { fioLegVivo = 0; pthread_mutex_unlock(&legTrava); free(achadas); return NULL; }
    if (geracao != legGeracao) { pthread_mutex_unlock(&legTrava); free(achadas); continue; }
    memcpy(legs, achadas, (size_t)nAchadas * sizeof *achadas);
    nLegs = nAchadas;
    fioLegVivo = 0;
    pthread_mutex_unlock(&legTrava);
    free(achadas);
    printf("[legendas] %s: %d\n", id, nAchadas);
    fflush(stdout);
    return NULL;
  }
}


// ------------------------------------------------------------ lista e sonda

int addons_ativo(int i)   { return (i >= 0 && i < nAddon) ? addon[i].ativo : 0; }
int addons_sondado(int i) { return (i >= 0 && i < nAddon) ? addon[i].sondado : 0; }
int addons_catalogos_canal(int i, AddCatCanal *saida, int max) {
  int k;
  if (i < 0 || i >= nAddon || !addon[i].canalLido) return -1;
  for (k = 0; k < addon[i].nCanal && k < max; k++) saida[k] = addon[i].canal[k];
  return k;
}
const char *addons_nome(int i) {
  return (i >= 0 && i < nAddon) ? addon[i].nome : "";
}
int addons_fornece(int i, int oque) {
  if (i < 0 || i >= nAddon) return 0;
  if (oque == ADD_CATALOGO) return addon[i].catalogo;
  if (oque == ADD_STREAM)   return addon[i].fonte;
  return addon[i].legenda;
}
int addons_alternar(int i) {
  if (i < 0 || i >= nAddon) return 0;
  addon[i].ativo = !addon[i].ativo;
  versaoLista++;
  printf("[addons] %s: %s\n", addon[i].nome, addon[i].ativo ? "ligado" : "desligado");
  fflush(stdout);
  return addon[i].ativo;
}

// ADDS ONE ADDON, without going through addons_definir_lista.
//
// WHY NOT REUSE addons_definir_lista: it REDOES the whole list, and with that
// zeroes `sondado` and the manifest `id` of ALL the addons — including those
// that were already probed and had nothing to do with the installation. The
// manifest id is the key the account's collections use (addons_base_por_id),
// so losing it makes a collection open empty until the next probe. It also
// logs "[addons] N vindos da conta" (N from the account), which would be a lie
// for a list that came from the guide.
//
// Capabilities are born ASSUMED as in the file loader (source and catalog yes,
// subtitle no) and `sondado` at 0: the manifest probe corrects them later, and
// until then the cost of assuming is one empty query.
//
// Returns 1 if it got in, 0 if the list is full or the addon already exists.
// Comparison by NORMALIZED base, and not by the raw URL: "<base>", "<base>/"
// and "<base>/manifest.json" are the same addon.
int addons_adicionar(const char *nome, const char *urlManifest) {
  char nova[ADD_URL_MAX], query[ADD_URL_MAX];
  int i;
  if (!urlManifest || !*urlManifest) return 0;
  if (nAddon >= ADD_MAX) {
    printf("[addons] nao coube: a lista ja tem %d\n", ADD_MAX);
    fflush(stdout);
    return 0;
  }
  baseNormalizada(urlManifest, nova, sizeof nova);
  queryDaUrl(urlManifest, query, sizeof query);
  if (!nova[0]) return 0;
  for (i = 0; i < nAddon; i++) {
    char base[ADD_URL_MAX];
    baseNormalizada(addon[i].base, base, sizeof base);
    if (!strcmp(base, nova) && !strcmp(addon[i].query, query)) {
      printf("[addons] ja instalado: %s\n", addon[i].nome);
      fflush(stdout);
      return 0;
    }
  }
  memset(&addon[nAddon], 0, sizeof addon[nAddon]);
  snprintf(addon[nAddon].nomeBase, sizeof addon[nAddon].nomeBase, "%s",
           nome && *nome ? nome : nova);
  snprintf(addon[nAddon].base, sizeof addon[nAddon].base, "%s", nova);
  snprintf(addon[nAddon].query, sizeof addon[nAddon].query, "%s", query);
  addon[nAddon].fonte = 1;
  addon[nAddon].catalogo = 1;
  addon[nAddon].meta = 1;
  addon[nAddon].legenda = 0;
  addon[nAddon].ativo = 1;
  addon[nAddon].sondado = 0;
  addon[nAddon].canalLido = 0; addon[nAddon].nCanal = 0;
  nAddon++;
  atualizarNomes();
  versaoLista++;
  printf("[addons] instalado pelo guia: %s (%s)\n",
         addon[nAddon - 1].nome, nova);
  fflush(stdout);
  return 1;
}

// MANIFEST PROBE. Until it answers, the app assumes every addon provides
// everything — and that assumption costs at most one empty query. The manifest
// tells the truth, and it is what the screen shows: without it the list could
// only repeat the assumption, which is the same as not informing anything.
//
// Runs on its own thread and ONCE per list: it is N trips, and making them at
// startup would delay the first screen by one per configured addon.
static pthread_t fioSonda;
static int sondaViva;

static void capacidadesDoManifesto(int i, const char *corpo) {
  const char *r = strstr(corpo, "\"resources\"");
  int cat = 0, str = 0, leg = 0, meta = 0;
  // THE ID AND THE NAME COME FIRST, BEFORE ANY EARLY RETURN.
  //
  // They were at the end of the function, after three `return`s that depend on
  // "resources" — a field the protocol asks for but that real addons sometimes
  // omit or write in a way this reader cannot reach. In that case the addon
  // stayed FOREVER without an id, addons_base_por_id returned "" and the
  // account's collection folders opened without any row (issue #10). The
  // capabilities remain an optimistic assumption when the field cannot be
  // read, which is what `sondado` distinguishes.
  // The ROOT "id", and not the first "id" in the document: a Stremio manifest
  // has "id" also inside catalogs[] and behaviorHints. See js_texto_raiz in
  // js.h, which is where this reader lives now — TMDB needed the same.
  // The HOST, redacted, BEFORE the rest. Without it there is no way to tell
  // where an addon speaks from, and "from where?" is the first question when
  // an addon works on one device and not on another. The path is left out
  // because credentials travel in it — Xperience embeds a JWT there; see
  // rede_url_publica in rede.h.
  { char seg[120];
    printf("[addons] %s: de %s\n", addon[i].nome,
           rede_url_publica(addons_base(i), seg, sizeof seg)); }
  if (js_texto_raiz(corpo, "id", addon[i].id, sizeof addon[i].id))
    printf("[addons] %s: id do manifesto = %s\n", addon[i].nome, addon[i].id);
  // js_texto_raiz, and not js_texto: exactly the same trap that the comment
  // above describes for the "id", repeated in the next instruction. A Stremio
  // manifest has "name" also inside each catalogs[], and the loose reader picks
  // the FIRST one in the document. Bingecat declares a catalog named "search"
  // and the whole addon started being called "search" — in the log, in the
  // Settings rows sheet and anywhere that shows where the row came from.
  { char nome[64];
    if (js_texto_raiz(corpo, "name", nome, sizeof nome) && nome[0]) {
      size_t tam = strlen(nome);
      // The configured nickname can distinguish two instances: "AIOStreams |
      // Idioma Original" and "AIOStreams | PT-BR". The manifest's short name
      // must not erase that distinction. Generic or incorrect names, like the
      // old "search", are fixed by the manifest.
      if (!addon[i].nomeBase[0] || !strcmp(addon[i].nomeBase, "Addon") ||
          !strcmp(addon[i].nomeBase, "search") ||
          strncmp(addon[i].nomeBase, nome, tam) ||
          (addon[i].nomeBase[tam] && addon[i].nomeBase[tam] != ' ' &&
           addon[i].nomeBase[tam] != '|'))
        snprintf(addon[i].nomeBase, sizeof addon[i].nomeBase, "%s", nome);
      atualizarNomes();
    } }
  // CHANNEL CATALOGS, before the early return on "resources": a manifest
  // without readable resources still declares catalogs[], and the guide needs
  // them.
  { const char *p = js_array(corpo, NULL, "catalogs");
    addon[i].nCanal = 0;
    while (p && addon[i].nCanal < ADD_CANAL_MAX) {
      const char *f = js_fim(p);
      AddCatCanal c;
      memset(&c, 0, sizeof c);
      js_texto(p, f, "type", c.tipo, sizeof c.tipo);
      js_texto(p, f, "id",   c.id,   sizeof c.id);
      js_texto_raiz_em(p, f, "name", c.nome, sizeof c.nome);
      if (c.id[0] && (!strcasecmp(c.tipo, "channel") || !strcasecmp(c.tipo, "tv") ||
                      !strcasecmp(c.tipo, "channels") || !strcasecmp(c.tipo, "live") ||
                      !strcasecmp(c.tipo, "iptv")))
        addon[i].canal[addon[i].nCanal++] = c;
      p = js_prox(f);
    }
    addon[i].canalLido = 1; }
  if (!r) {
    printf("[addons] %s: manifesto sem \"resources\" legivel; capacidades ficam supostas\n",
           addon[i].nome);
    fflush(stdout);
    return;
  }
  // Skip the KEY and go to the value. MEASURED on the TV: js_fim on the quote
  // of "resources" returns the pointer itself, the snippet was left empty and
  // EVERY addon became catalogo=0 stream=0 legenda=0 — the first source search
  // (before the probe) found 38, and from the second on no addon was queried.
  r = strchr(r + 11, ':');
  if (!r) return;
  r++;
  while (*r == ' ' || *r == '\n' || *r == '\t') r++;
  // The field accepts two forms in the Stremio protocol: list of strings
  // ("catalog") and list of objects ({"name":"stream",...}). Looking for the
  // loose NAME covers both without writing two parsers.
  //
  // CASE-INSENSITIVE (#83): some manifests use "Stream"/"Catalog". A
  // case-sensitive strstr marked stream=0 and the addon vanished from the
  // sources sheet.
  { const char *fim = js_fim(r);
    if (!fim) fim = corpo + strlen(corpo);
    { size_t n = (size_t)(fim - r);
      char *trecho = malloc(n + 1);
      size_t k;
      if (!trecho) return;
      memcpy(trecho, r, n); trecho[n] = 0;
      for (k = 0; k < n; k++)
        trecho[k] = (char)tolower((unsigned char)trecho[k]);
      cat = strstr(trecho, "catalog")   != NULL;
      str = strstr(trecho, "stream")    != NULL;
      leg = strstr(trecho, "subtitles") != NULL;
      meta = strstr(trecho, "meta")     != NULL;
      free(trecho); } }
  addon[i].catalogo = cat;
  addon[i].fonte    = str;
  addon[i].legenda  = leg;
  addon[i].meta     = meta;
  addon[i].sondado  = 1;
  printf("[addons] %s: catalogo=%d stream=%d legenda=%d\n",
         addon[i].nome, cat, str, leg);
  fflush(stdout);
}

// UNIFICATION WITH THE DISCOVERY MANIFEST CACHE (descoberta.c: maniCache).
//
// Before, this probe downloaded manifest.json on its own, not knowing that
// discovery (desc_iniciar/desc_repetir) had often just downloaded the SAME
// manifest at the same list version — two identical GETs, sometimes in the
// same startup round. `desc_manifesto_cache_obter` first avoids the download
// when discovery has already done the work; `_guardar` at the end leaves the
// body available for discovery to reuse, if it asks later (same url + same
// addons_versao()).
//
// THREAD: it is still the probe's own thread (fioSonda). The cache itself is
// protected by a lock inside descoberta.c (maniTrava) — the two public
// functions take and release that lock by themselves, so calling from here,
// from a thread different from discovery's, is safe by construction. No
// network is born inside the lock: only a memcpy of a small buffer.
static void *sondar(void *u) {
  int i;
  unsigned versao = addons_versao();
  (void)u;
  for (i = 0; i < nAddon; i++) {
    char url[ADD_REQUEST_URL_MAX], *corpo;
    if (addon[i].sondado) continue;
    if (!addons_montar_url(i, "/manifest.json", url, sizeof url)) continue;
    corpo = desc_manifesto_cache_obter(url, versao);
    if (corpo) {
      printf("[addons] %s: manifesto do cache da descoberta (sem rede)\n", addon[i].nome);
    } else {
      corpo = rede_baixar(url, 12);
      if (!corpo) {
        // No response does NOT become "provides nothing": a good addon would end up
        // erased from the list by a network failure. It stays as it was, unprobed.
        printf("[addons] manifesto sem resposta: %s\n", addon[i].nome);
        continue;
      }
      // Leaves the copy for discovery, if it asks later. It does not take
      // ownership of `corpo`: the probe is still its owner and frees it below, as always.
      desc_manifesto_cache_guardar(url, versao, corpo);
    }
    capacidadesDoManifesto(i, corpo);
    free(corpo);
  }
  sondaViva = 0;
  return NULL;
}

void addons_manifesto_lido(int i, const char *corpo) {
  if (i < 0 || i >= nAddon || !corpo || !*corpo) return;
  capacidadesDoManifesto(i, corpo);
}

void addons_sondar_manifestos(void) {
  if (sondaViva || nAddon <= 0) return;
  sondaViva = 1;
  if (pthread_create(&fioSonda, NULL, sondar, NULL) != 0) sondaViva = 0;
  else pthread_detach(fioSonda);
}

void addons_legendas_reiniciar(void) {
  char id[64], tp[16];
  pthread_mutex_lock(&legTrava);
  snprintf(id, sizeof id, "%s", legId);
  snprintf(tp, sizeof tp, "%s", legTipo);
  // Zeroing the target is what disarms the "same request" guard just below; the
  // new generation makes the live thread, if any, discard what it had already gathered.
  legId[0] = 0; legTipo[0] = 0;
  nLegs = 0;
  legGeracao++;
  pthread_mutex_unlock(&legTrava);
  if (id[0]) addons_buscar_legendas(id, tp[0] ? tp : "movie");
}

void addons_buscar_legendas(const char *imdb, const char *tipo) {
  int serie, juntar = 0;
  char id[64], tp[16];
  if (!nAddon || !imdb || !*imdb) return;
  serie = tipo && !strcmp(tipo, "series");
  if (serie && !strchr(imdb, ':'))
    snprintf(id, sizeof id, "%s:1:1", imdb);
  else
    snprintf(id, sizeof id, "%s", imdb);
  snprintf(tp, sizeof tp, "%s", serie ? "series" : "movie");

  pthread_mutex_lock(&legTrava);
  if (!strcmp(id, legId) && !strcmp(tp, legTipo) && (fioLegVivo || nLegs > 0)) {
    pthread_mutex_unlock(&legTrava);
    return;
  }
  snprintf(legId, sizeof legId, "%s", id);
  snprintf(legTipo, sizeof legTipo, "%s", tp);
  legGeracao++;
  nLegs = 0;
  if (fioLegVivo) { pthread_mutex_unlock(&legTrava); return; }
  juntar = fioLegCriado;
  pthread_mutex_unlock(&legTrava);

  if (juntar) pthread_join(fioLeg, NULL);
  pthread_mutex_lock(&legTrava);
  fioLegCriado = 0;
  legParar = 0;
  fioLegVivo = 1;
  if (pthread_create(&fioLeg, NULL, buscarLegendas, NULL) != 0) fioLegVivo = 0;
  else fioLegCriado = 1;
  pthread_mutex_unlock(&legTrava);
}

// ONE THREAD PER SOURCE ADDON.
//
// MEASURED ON THE TV, in the owner's session: 16.5 s between opening the title
// and having a source chosen (detail_abrir 51098 -> fonte escolhida 67659).
// They were SERIAL queries with a 25 s timeout each; one slow addon delays all
// the others, and the screen stays on "buscando" (searching) the whole time.
//
// The addons are independent and `extrair` only writes into the bucket it
// receives, so each one reads into its own. The ORDER is preserved at the join:
// it decides which source the automatic mode sees first, and swapping the
// order would swap the chosen source.
//
// FOUR ON TIZEN TOO. On 1.3.4-rc1 it was 2 there (#72): the hypothesis was
// that the threads/Workers were stalling the main thread. The data disproved
// it — the cause was image decoding, and with it off the main thread rc1 got
// smooth with the same addons. What was left of 2 threads was the side effect:
// with six addons and one of them stuck for 25 s, the source list only
// closed on the third round ("some streams take a very long time to open,
// especially the first time", rawldon on rc1). The network thread spends its
// life waiting on the socket; it is not what costs.
// NV_ADD_FIOS via -D: the #80 comparison build (rawldon: "v1.3.4, now
// it's back to freezing") goes back to 2 on Tizen to isolate whether this was it.
#ifdef NV_ADD_FIOS
#define ADD_FIOS NV_ADD_FIOS
#elif defined(__EMSCRIPTEN__)
// 2 ON TIZEN (1.3.5): rc1 (2 threads) was "smooth" on the AU7000 and 1.3.4 (4
// threads, together with the 3-frame GIF) went back to freezing (#80). It is
// not proven which of the two it was; both go back to the rc1 value and the
// [navegador] longtask is what tells them apart.
#define ADD_FIOS 2
#else
#define ADD_FIOS 4
#endif

typedef struct {
  int    idx;                 // qual addon
  Stream *achados;
  int    n;
  int    respondeu;           // 1 = a body came (even with 0 sources)
  int    reconfigurar;        // the addon returned a notice in place of a video
} BaldeFonte;

// WHAT THE LAST REAL SEARCH SAW, so the empty sources sheet can state the cause
// (B6/#107 and D5). The sheet only said "Nenhuma fonte direta disponivel" (No
// direct source available), and three different situations gave that same phrase:
//   - id 1504 (#107): 4 source addons queried, all 4 answered
//     {"streams":[]} (14 bytes) — the title does not exist in them;
//   - id 1220 (rep. 22 §2): the account has 2 addons and NONE declares stream —
//     there was nobody to ask;
//   - addon down (FrostView with 408, 09/18): "no response".
// Each one calls for a different action from whoever is on the couch (wait,
// install an addon, reload), and the single phrase did not say which.
//
// Written by the `buscar` thread BEFORE the atomic_store of `estado`, read by
// the UI after it sees the state change: the same order that already publishes
// `resultado`.
// `valido` = 0 when the list came from the cache/prefetch (it is not known who
// answered) — then the sheet falls back to the generic phrase.
typedef struct {
  int valido;
  int instalados, comFonte, ligadosComFonte;   // da lista
  int consultados, responderam, semResposta, comFontes;   // da consulta
  char mudo[64], vazio[64], reconfigurar[64];
} Resumo;
static Resumo resumo;

// A WHOLE QUERY, with everything its threads share. It used to be a handful of
// statics (baldes, proxBalde, alvoId, alvoTipo), which tied the module to ONE
// query at a time: the prefetch of the guide's neighbors (fontecache.c) needs
// to query without touching the real search's target, so the state now
// travels here and each query has its own. The lock is per query too: two
// simultaneous queries do not contend for anything.
typedef struct {
  const char *id, *tipo, *tipoAlt;
  BaldeFonte *baldes;
  int nBaldes, proxBalde;
  int (*cancelado)(void *);   // NULL = nunca cancela
  void *ctx;
  pthread_mutex_t trava;
} Consulta;

// THE CHANNEL TYPE NAME THAT THE ADDON'S MANIFEST USES: "tv", "channel" or
// NULL (manifest not read, or no channel catalog). It comes from catalogs[],
// which capacidadesDoManifesto already stores for the guide: FrostView declares
// "channel", IPTV Bridge and Meu Futebol "tv". It returns the literal, never
// the addon's field, because the reading thread holds no lock.
static const char *tipoCanalDeclarado(int i) {
  int k;
  if (i < 0 || i >= nAddon || !addon[i].canalLido) return NULL;
  for (k = 0; k < addon[i].nCanal; k++) {
    if (!strcasecmp(addon[i].canal[k].tipo, "channel")) return "channel";
    if (!strcasecmp(addon[i].canal[k].tipo, "tv")) return "tv";
  }
  return NULL;
}

static int contemSemCaixa(const char *texto, const char *trecho) {
  size_t n = strlen(trecho);
  if (!texto || !n) return 0;
  for (; *texto; texto++)
    if (!strncasecmp(texto, trecho, n)) return 1;
  return 0;
}

static int avisoConfiguracaoObsoleta(const Stream *s) {
  return s && (contemSemCaixa(s->rotulo, "OBSOLETE CONFIGURATION") ||
               contemSemCaixa(s->titulo, "OBSOLETE CONFIGURATION") ||
               contemSemCaixa(s->descricao, "OBSOLETE CONFIGURATION"));
}

static int filtrarAvisos(Stream *fontes, int n, int *reconfigurar) {
  int i, k = 0;
  for (i = 0; i < n; i++) {
    if (avisoConfiguracaoObsoleta(&fontes[i])) {
      *reconfigurar = 1;
      continue;
    }
    if (k != i) fontes[k] = fontes[i];
    k++;
  }
  return k;
}

static void *fioFontes(void *u) {
  Consulta *c = u;
  for (;;) {
    int meu, i, n;
    char url[ADD_REQUEST_URL_MAX], *corpo;
    const char *t1, *t2;
    Stream *achados;
    pthread_mutex_lock(&c->trava);
    if (c->proxBalde >= c->nBaldes) { pthread_mutex_unlock(&c->trava); return NULL; }
    meu = c->proxBalde++;
    pthread_mutex_unlock(&c->trava);
    // Cancellation between one addon and the next: the download in progress is not
    // interrupted (libcurl), but the next one does not even start.
    if (c->cancelado && c->cancelado(c->ctx)) continue;
    i = c->baldes[meu].idx;
    // THE NAME THAT THE MANIFEST DECLARES GOES FIRST (issue #112). See
    // tipoCanalDeclarado: FrostView declares "channel" and the app used to ask
    // "tv" first, spending a whole trip per opened channel only to receive the
    // empty list that now triggers the second name right below.
    { const char *dec = c->tipoAlt && c->tipoAlt[0] ? tipoCanalDeclarado(i) : NULL;
      t1 = c->tipo; t2 = c->tipoAlt;
      if (dec && !strcmp(dec, c->tipoAlt)) { t1 = c->tipoAlt; t2 = c->tipo; } }
    { char recurso[160];
      snprintf(recurso, sizeof recurso, "/stream/%s/%s.json", t1, c->id);
      if (!addons_montar_url(i, recurso, url, sizeof url)) continue; }
    // 12 s and not 25: with the addons in parallel the timeout is no longer summed,
    // but it is still how long the owner waits for the slowest one.
    corpo = rede_baixar(url, 12);
    achados = NULL; n = 0;
    if (corpo) n = stream_extrair(corpo, addon[i].nome, &achados);
    if (n > 0) n = filtrarAvisos(achados, n, &c->baldes[meu].reconfigurar);
    // A LIVE CHANNEL HAS TWO TYPE NAMES IN THE PROTOCOL, and different addons
    // use different names.
    //
    // MEASURED on 09/18 against the addon of a report ("channel shows up in
    // the guide and does not open", with "Could not open the source" on screen):
    //   /stream/tv/meufutebol:premiereclubes.json       -> 200
    //   /stream/channel/meufutebol:premiereclubes.json  -> 404
    // Its manifest declares "types":["tv"]. The app ALWAYS asked "channel"
    // (app.c), so the response was 404, "no response", no source, and the
    // error showed up without the player ever having tried.
    //
    // Swapping "channel" for "tv" just moves the defect to whoever uses the
    // other name. So the SECOND name is asked of the addon that did not bring a
    // source with the first — AND "DID NOT BRING" INCLUDES THE EMPTY LIST, not
    // only the lack of a response (issue #112). MEASURED on 09/22 with curl
    // against FrostView TV, manifest "types":["channel"]:
    //   /stream/tv/cs:channel:axn.json       -> 200 {"streams":[]}  (14 bytes)
    //   /stream/channel/cs:channel:axn.json  -> 200 with 4 sources
    // The empty 200 went through the old `if (!corpo)`, the second name was
    // never asked and EVERY FrostView channel gave "nenhuma fonte serve" (no
    // source works) — on both targets, because this path has no platform
    // branch (the #112 log is from a Samsung, but the URL is built the same on
    // LG). With and without Origin: null and User-Agent the response is the
    // same, byte for byte.
    if (n <= 0 && t2 && t2[0] && !(c->cancelado && c->cancelado(c->ctx))) {
      char *alt;
      { char recurso[160];
        snprintf(recurso, sizeof recurso, "/stream/%s/%s.json", t2, c->id);
        if (!addons_montar_url(i, recurso, url, sizeof url)) continue; }
      alt = rede_baixar(url, 12);
      if (alt) {
        Stream *a2 = NULL;
        int n2 = stream_extrair(alt, addon[i].nome, &a2);
        if (n2 > 0) n2 = filtrarAvisos(a2, n2, &c->baldes[meu].reconfigurar);
        // The second only replaces the first when it brings a source, or when the
        // first did not even answer: a 404 on the second name does not erase the
        // "answered empty" of the first, which is what the error message will cite.
        if (n2 > 0 || !corpo) {
          free(achados); free(corpo);
          achados = a2; n = n2; corpo = alt;
          printf("[addons] %s: respondeu como \"%s\" (nao como \"%s\")\n",
                 addon[i].nome, t2, t1);
        } else { free(a2); free(alt); }
      }
    }
    if (!corpo) { free(achados); printf("[addons] %s: sem resposta\n", addon[i].nome); continue; }
    c->baldes[meu].respondeu = 1;
    c->baldes[meu].n = n;
    c->baldes[meu].achados = achados;
    printf("[addons] %s: %d fontes (%u bytes)\n",
           addon[i].nome, c->baldes[meu].n, (unsigned)strlen(corpo));
    // A SHORT RESPONSE WITH NO SOURCE GOES TO THE LOG. In report 1504 there was
    // "Torrentio TB: 0 fontes (75 bytes)": 75 bytes is not {"streams":[]}
    // (14), and it is probably the addon saying why (invalid debrid key,
    // limit) — but the log did not keep the text. Up to 200 bytes because
    // above that it is a real list that the parser refused, and what is
    // missing there is something else; 80 bytes fit an addon error message.
    // An addon body does not carry its key (it goes in the URL path, which is
    // not printed here); a line break becomes a space to stay on one line.
    if (c->baldes[meu].n == 0 && c->baldes[meu].reconfigurar)
      printf("[addons] %s: servidor pediu reconfiguracao\n", addon[i].nome);
    else if (c->baldes[meu].n == 0 && strlen(corpo) <= 200) {
      char amostra[81];
      size_t k;
      snprintf(amostra, sizeof amostra, "%s", corpo);
      for (k = 0; amostra[k]; k++)
        if ((unsigned char)amostra[k] < ' ') amostra[k] = ' ';
      printf("[addons] %s: resposta sem fonte: %s\n", addon[i].nome, amostra);
    }
    free(corpo);
  }
}

// The second live channel type name; "" for the others. See fioFontes.
static const char *tipoAlternativo(const char *tipo) {
  if (!strcmp(tipo, "tv"))      return "channel";
  if (!strcmp(tipo, "channel")) return "tv";
  return "";
}

static int consultar(const char *id, const char *tipo, const char *base, int fios,
                     int (*cancelado)(void *), void *ctx, Stream **saida,
                     Resumo *rs) {
  Consulta c;
  Stream *achados = NULL;
  int n = 0, i, q;
  *saida = NULL;
  if (!id || !*id || !tipo || !*tipo || nAddon <= 0) return 0;
  memset(&c, 0, sizeof c);
  c.id = id; c.tipo = tipo; c.tipoAlt = tipoAlternativo(tipo);
  c.cancelado = cancelado; c.ctx = ctx;
  pthread_mutex_init(&c.trava, NULL);
  c.baldes = calloc((size_t)nAddon, sizeof(BaldeFonte));
  if (c.baldes) {
    // ONLY THE ORIGIN ADDON, when it is known which one. Comparison by normalized
    // base — "<base>" and "<base>/manifest.json" are the same addon.
    if (base && *base) {
      char alvo[ADD_URL_MAX], mine[ADD_URL_MAX];
      baseNormalizada(base, alvo, sizeof alvo);
      for (i = 0; i < nAddon; i++) {
        if (!addon[i].ativo || !addon[i].fonte) continue;
        baseNormalizada(addon[i].base, mine, sizeof mine);
        if (!strcmp(mine, alvo)) c.baldes[c.nBaldes++].idx = i;
      }
    }
    // No known origin, or an origin that is no longer in the list: all of them,
    // as always. Better to ask too many than to ask nobody.
    if (c.nBaldes == 0)
      for (i = 0; i < nAddon; i++)
        if (addon[i].ativo && addon[i].fonte) c.baldes[c.nBaldes++].idx = i;
  }

  // WHO WAS LEFT OUT, AND WHY (issue #83).
  //
  // An addon that is not queried prints NOTHING: neither "N fontes" nor "sem
  // resposta" (no response). In the user's log it vanishes, and "turned off on
  // the account" becomes indistinguishable from "queried and did not answer" —
  // which is exactly the doubt of #83 ("either the addons aren't being searched
  // or frostview might be overriding the two others"). MEASURED in the 1.3.12
  // logs in D1: in id 1383 the PenguPlay manifest says stream=1 and it does not
  // appear in ANY of the session's seven queries; there is no way to tell, from
  // the log, whether it was `ativo` or `fonte` that barred it.
  //
  // ONCE PER LIST VERSION, and not per query: the same response on every title
  // opening would be noise, and the list only changes when it changes.
  //
  // ONLY ON THE BROAD SEARCH. With a known origin (guide channel) the query
  // goes on purpose to a single addon, and counting "1 of 16" there would be a
  // false alarm.
  //
  // The two statics are left without a lock on purpose: the prefetch and the
  // real search may enter here at the same time, and the worst that happens is
  // the sheet coming out twice. A lock to avoid repeating one log line would
  // cost more than it is worth.
  { static unsigned ultimaFolha;
    static int folhaFeita;
    if (!(base && *base) && (!folhaFeita || ultimaFolha != versaoLista)) {
      ultimaFolha = versaoLista; folhaFeita = 1;
      for (i = 0; i < nAddon; i++) {
        if (addon[i].ativo && addon[i].fonte) continue;
        printf("[addons] fora da busca de fontes: %s (%s)\n", addon[i].nome,
               !addon[i].ativo ? "desligado" :
               addon[i].sondado ? "o manifesto nao declara stream"
                                : "ainda sem manifesto");
      }
      printf("[addons] %d de %d consultados por fonte\n", c.nBaldes, nAddon);
      fflush(stdout);
    } }

  if (c.baldes && c.nBaldes > 0) {
    pthread_t f[ADD_FIOS];
    int criados = 0;
    if (fios > ADD_FIOS) fios = ADD_FIOS;
    for (q = 0; q < fios && q < c.nBaldes; q++)
      if (pthread_create(&f[criados], NULL, fioFontes, &c) == 0) criados++;
    if (!criados) fioFontes(&c);          // no threads: serial, same result
    for (q = 0; q < criados; q++) pthread_join(f[q], NULL);
    // Joins IN THE ORDER OF THE ADDONS, which is the order in which the owner installed them.
    for (q = 0; q < c.nBaldes; q++) {
      int k = c.baldes[q].n;
      if (rs) {
        const char *nome = addon[c.baldes[q].idx].nome;
        rs->consultados++;
        if (!c.baldes[q].respondeu) {
          if (!rs->semResposta++) snprintf(rs->mudo, sizeof rs->mudo, "%s", nome);
        } else if (k > 0) rs->comFontes++;
        else if (c.baldes[q].reconfigurar && !rs->reconfigurar[0])
          snprintf(rs->reconfigurar, sizeof rs->reconfigurar, "%s", nome);
        else if (!rs->responderam++) snprintf(rs->vazio, sizeof rs->vazio, "%s", nome);
      }
      if (k > 0) {
        Stream *tmp = realloc(achados, sizeof(Stream) * (size_t)(n + k));
        if (tmp) { achados = tmp;
          memcpy(achados + n, c.baldes[q].achados, sizeof(Stream) * (size_t)k);
          n += k;
        } else printf("[addons] memoria insuficiente para %d fontes\n", k);
      }
      free(c.baldes[q].achados);
    }
  }
  free(c.baldes);
  pthread_mutex_destroy(&c.trava);
  // Cancelled, the list may be half done: it is not a response, it is garbage.
  if (cancelado && cancelado(ctx)) { free(achados); return -1; }
  *saida = achados;
  return n;
}

int addons_consultar(const char *id, const char *tipo, const char *base, int fios,
                     int (*cancelado)(void *), void *ctx, Stream **saida) {
  return consultar(id, tipo, base, fios, cancelado, ctx, saida, NULL);
}

// Counts of the LIST (not of the query), for "there is nobody to ask".
static void resumoDaLista(Resumo *rs) {
  int i;
  memset(rs, 0, sizeof *rs);
  rs->valido = 1;
  rs->instalados = nAddon;
  for (i = 0; i < nAddon; i++) {
    if (!addon[i].fonte) continue;
    rs->comFonte++;
    if (addon[i].ativo) rs->ligadosComFonte++;
  }
}

// Short phrases, one per cause. `responderam` counts only whoever answered
// WITHOUT a source: whoever brought a source does not explain an empty list (if
// there is a source and the list is empty, the cause is the discard of torrents
// without debrid, and streams.c is the one that says so).
//
// CHANNEL HAS ITS OWN PHRASE (issue #112). "does not have this title" reads as
// if the channel did not exist in the addon; what FrostView says with
// {"streams":[]} is that RIGHT NOW there is no link for it — the same channels
// have a source again later.
int addons_motivo_vazio(char *dst, unsigned n) {
  const Resumo *r = &resumo;
  int canal = !strcmp(alvoTipo, "tv") || !strcmp(alvoTipo, "channel");
  if (!dst || !n || !r->valido) return 0;
  if ((!r->instalados || !r->comFonte) && !plugins_ativos())
    snprintf(dst, n, "%s", i18n("Nenhum add-on de fontes instalado"));
  else if (!r->ligadosComFonte && !plugins_ativos())
    snprintf(dst, n, "%s", i18n("Os add-ons de fontes estão desligados"));
  else if (!r->consultados || r->comFontes)
    return 0;
  else if (r->reconfigurar[0])
    snprintf(dst, n, i18n("Reconfigure %s no site do add-on"), r->reconfigurar);
  else if (!r->semResposta && canal)
    r->responderam == 1
      ? snprintf(dst, n, i18n("%s não tem fonte para este canal agora"), r->vazio)
      : snprintf(dst, n, i18n("%d add-ons responderam: nenhum tem fonte para este canal agora"), r->responderam);
  else if (!r->semResposta)
    r->responderam == 1
      ? snprintf(dst, n, i18n("%s respondeu: não tem este título"), r->vazio)
      : snprintf(dst, n, i18n("%d add-ons responderam: nenhum tem este título"), r->responderam);
  else if (!r->responderam)
    r->semResposta == 1
      ? snprintf(dst, n, i18n("%s não respondeu"), r->mudo)
      : snprintf(dst, n, i18n("%d add-ons não responderam"), r->semResposta);
  else
    snprintf(dst, n, i18n("%d sem este título · %d sem resposta"),
             r->responderam, r->semResposta);
  return 1;
}

static void *buscar(void *u) {
  Stream *achados = NULL;
  int n;
  (void)u;
  Resumo rs;
  marco("addons: consulta inicio");
  resumoDaLista(&rs);
  n = consultar(alvoId, alvoTipo, fioBase, ADD_FIOS, NULL, NULL, &achados, &rs);
  if (n < 0) n = 0;
  if ((!strcmp(alvoTipo,"movie") || !strcmp(alvoTipo,"series")) && plugins_ativos()) {
    if (n > 0 && achados) {
      parcialResultado = malloc((size_t)n * sizeof *parcialResultado);
      if (parcialResultado) {
        memcpy(parcialResultado, achados, (size_t)n * sizeof *parcialResultado);
        nParcial = n;
        atomic_store(&parcialPronto, 1);
      }
    }
    Stream *extras=NULL;
    int ne=plugins_consultar(alvoId,alvoTipo,&extras);
    if(ne>0) {
      Stream *junto=realloc(achados,(size_t)(n+ne)*sizeof *junto);
      if(junto) {achados=junto;memcpy(achados+n,extras,(size_t)ne*sizeof *extras);n+=ne;}
      free(extras);
    }
  }
  resumo = rs;
  marco(n ? "addons: fontes recebidas" : "addons: nenhuma fonte");
  // The channel that goes on air stays in the cache for the zap BACK. Movie
  // and series do not go in (fontecache_guardar decides by type).
  fontecache_guardar(alvoId, alvoTipo, achados, n);
  resultado = achados; nResultado = n;
  printf("[addons] total %d\n", n);
  fflush(stdout);
  atomic_store(&estado, n ? ADD_PRONTO : ADD_VAZIO);
  return NULL;
}

// The real search of the current target goes to the network. Called with fioVivo == 0.
static void dispararBusca(void) {
  // A real request has priority: the prefetch in progress (of ANOTHER channel —
  // this one's would have been adopted in addons_buscar) drops the addons that
  // are still missing.
  fontecache_ceder();
  estado = ADD_BUSCANDO;
  fioVivo = 1;
  snprintf(fioBase, sizeof fioBase, "%s", alvoBase);
  alvoBase[0] = 0;   // consumed: origin belongs to the request, not to the session
  if (pthread_create(&fio, NULL, buscar, NULL) != 0) { fioVivo = 0; estado = ADD_PARADO; }
}

// Says which addon the NEXT target came from. Call BEFORE addons_buscar; the
// following search consumes it and zeroes it — origin belongs to the request,
// not to the session.
void addons_definir_origem(const char *base) {
  snprintf(alvoBase, sizeof alvoBase, "%s", base ? base : "");
}

void addons_buscar(const char *imdb, const char *tipo) {
  int serie;
  if (!imdb || !*imdb) return;
  resumo.valido = 0;
  // A debrid account refusal is valid per search: the new one tries all again.
  debrid_nova_busca();
  if (!nAddon && !plugins_ativos()) {
    stream_definir_lista(NULL, 0); resumoDaLista(&resumo); estado = ADD_VAZIO; return;
  }
  if (fioVivo) {
    if (strcmp(imdb, alvoId) || strcmp(tipo ? tipo : "movie", alvoTipo)) {
      snprintf(pendId, sizeof pendId, "%s", imdb);
      snprintf(pendTipo, sizeof pendTipo, "%s", tipo ? tipo : "movie");
    }
    return;
  }
  // A new request undoes the wait for the previous one's prefetch; the prefetch
  // itself continues or yields depending on what comes below.
  adotado = 0;
  stream_definir_lista(NULL, 0);
  serie = tipo && !strcmp(tipo, "series");
  // A series WITHOUT an episode returns an empty list, with HTTP 200 and no error
  // at all (measured: 14 bytes of response). The identifier must be
  // "tt1234567:season:episode". Since the catalog does not yet bring an
  // episode list, it assumes T1E1 — and it is the same place where the real
  // episode goes in when there is one.
  if (serie && !strchr(imdb, ':'))
    snprintf(alvoId, sizeof alvoId, "%s:1:1", imdb);
  else
    snprintf(alvoId, sizeof alvoId, "%s", imdb);
  snprintf(alvoTipo, sizeof alvoTipo, "%s", tipo && *tipo ? tipo : "movie");
  { int t = 0, e = 0; const char *dp = strchr(alvoId, ':');
    if (dp) sscanf(dp + 1, "%d:%d", &t, &e);
    debrid_definir_episodio(t, e); }
  // THE CACHE BEFORE THE NETWORK. A channel that the guide triggered (or that
  // just went off air) answers from here, with no thread at all; a channel
  // whose prefetch is on the network RIGHT NOW is adopted — waiting for what is
  // already on its way is shorter than repeating the same requests, and
  // addons_estado publishes when it arrives.
  { Stream *l; int n;
    int r = fontecache_pegar(alvoId, alvoTipo, &l, &n);
    if (r == FC_ACERTO) {
      printf("[addons] %s: %d fontes do cache\n", alvoId, n);
      stream_definir_lista(l, n);
      free(l);
      estado = n ? ADD_PRONTO : ADD_VAZIO;
      return;
    }
    if (r == FC_EM_CURSO) {
      printf("[addons] %s: prefetch em curso, esperando por ele\n", alvoId);
      adotado = 1;
      estado = ADD_BUSCANDO;
      return;
    } }
  dispararBusca();
}

void addons_encerrar(void) {
  int juntarLeg;
  fontecache_encerrar();
  adotado = 0;
  if (fioVivo) pthread_join(fio, NULL);
  fioVivo = 0;
  free(parcialResultado); parcialResultado = NULL; nParcial = 0;
  atomic_store(&parcialPronto, 0);
  pthread_mutex_lock(&legTrava);
  legParar = 1; legGeracao++; juntarLeg = fioLegCriado;
  pthread_mutex_unlock(&legTrava);
  if (juntarLeg) pthread_join(fioLeg, NULL);
  pthread_mutex_lock(&legTrava);
  fioLegCriado = fioLegVivo = 0; nLegs = 0;
  pthread_mutex_unlock(&legTrava);
  free(resultado); resultado = NULL; nResultado = 0;
  estado = ADD_PARADO;
}

// The account's collection sources carry addonId (the manifest "id"), not the
// URL. Only the probe knows the id, so the answer is empty until it passes
// through that addon — the caller tries again later.
const char *addons_base_por_id(const char *id) {
  int i;
  if (!id || !*id) return "";
  for (i = 0; i < nAddon; i++)
    if (addon[i].id[0] && !strcmp(addon[i].id, id)) return addon[i].base;
  return "";
}
