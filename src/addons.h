// Bridge to the addons (Stremio protocol) — the real sources.
//
// An addon is a base URL; a title's sources come from
//   <base>/stream/<movie|series>/<id>.json
// and arrive as {"streams":[{name,title|description,url,behaviorHints},...]}.
// There is no authentication of its own: the key, when there is one, is
// already embedded in the path of the addon URL (which is why addons.txt is the
// owner's sensitive content and must not go into any repository).
//
// The search BLOCKS and runs on its own thread. The result enters through
// stream_definir_lista, and the screen only needs to look at addons_estado().
#ifndef NV_ADDONS_H
#define NV_ADDONS_H
#include <stddef.h>

// Limit shared by the account reader and by the in-memory list. Keeping both
// equal avoids discarding addons at the end of the order before resolving the
// sources of the collections that point to them.
#define ADD_LIST_MAX 32
#define ADD_URL_MAX 4096
#define ADD_REQUEST_URL_MAX (ADD_URL_MAX + 1024)

typedef enum { ADD_PARADO = 0, ADD_BUSCANDO, ADD_PRONTO, ADD_VAZIO } AddEstado;

// Reads art/addons.txt (name<TAB>url per line). Without it the list stays empty.
int  addons_carregar(const char *dirArte);

// List coming from the ACCOUNT, replacing the file. This is what makes the
// package distributable: as long as the list comes out of art/addons.txt, the
// .ipk carries the debrid keys of whoever built it embedded in the URLs.
//
// An EMPTY list is ignored on purpose. The server may answer empty because of a
// wrong profile, a badly handled 401 or an outage — and none of those is "the
// user removed all the addons". Replacing with empty would leave the person
// with no source at all and not understanding why.
typedef struct { char nome[64]; char url[ADD_URL_MAX]; int ativo; } AddonRemoto;
// Returns 1 when the list CHANGED and was applied; 0 when nothing changed, when
// it came empty, or when nothing in it was usable. The caller uses this to
// decide whether it is worth rebuilding the catalog — and not to know how many
// addons there are.
int  addons_definir_lista(const AddonRemoto *lista, int n);
// Type of the title of the source search in progress (movie, series, tv, channel).
// The sheet uses this to show the movie/series installations even without a source.
const char *addons_tipo_alvo(void);

// WHOSE LIST IT IS RIGHT NOW. The sync calls addons_marcar_da_conta(perfil)
// every time the account's response for the ACTIVE profile was applied —
// whether or not it changed the list —; addons_carregar (the package's
// art/addons.txt) and addons_esquecer go back to 0. addons_perfil_da_lista
// returns that profile, 0 when the list did not come from the account.
//
// It exists for the row pruning (fil_podar_catalogos): at startup the first
// round of discovery runs with the PACKAGE's list, and pruning with it erased
// the profile's choices about the addons that only its account has.
void addons_marcar_da_conta(int perfil);
int  addons_perfil_da_lista(void);

// Current list, so the sync can push back what this device has.
int  addons_exportar(AddonRemoto *saida, int max);

// Forgets the account's list. Called on LOGOUT: without this, the next person
// to use this TV browses with the previous one's addons — and since the debrid
// keys are embedded in the URLs, they also consume the previous one's
// subscription — until the first sync finishes. Being without a source for a
// few seconds is the correct behavior for "nobody logged in".
void addons_esquecer(void);
int  addons_n(void);
// Number that goes up on every change to the addon list (account, on/off,
// addition). app.c redoes the source search of the open title when it changes —
// it was the title opened before the account's list arrived that was being left
// without a source.
unsigned addons_versao(void);
const char *addons_base(int i);   // URL base, sem /manifest.json
// Builds the Stremio resource and puts the configured query back after the path.
int addons_montar_url(int i, const char *recurso, char *dst, size_t tam);
const char *addons_id_manifesto(int i);   // manifest "id"; "" until the probe reads it
const char *addons_nome_por_id(const char *id);   // display name; "" if there is none
const char *addons_base_por_id(const char *idManifesto);   // "" until the probe knows the id
int  addons_tem_catalogo(int i);  // 1 when the addon provides a catalog
int  addons_tem_meta(int i);      // 1 when the manifest declares meta

// Triggers the source search for `imdb` ("tt1234567", or "tt1234567:1:2" for an
// episode). Returns immediately; the result arrives through stream_definir_lista.
//
// CONSULTS THE CACHE BEFORE THE NETWORK (fontecache.h): a channel that the guide
// triggered answers with no thread at all, and a channel whose prefetch is on
// the network now is waited for instead of repeated. The network path is the usual one.
// Origin of the next target (base of the addon that published the channel). With
// it the search asks ONLY that addon; empty, it asks all. See alvoBase in addons.c.
void addons_definir_origem(const char *base);
void addons_buscar(const char *imdb, const char *tipo);

// The same query, SYNCHRONOUS AND REENTRANT, is addons_consultar — declared in
// fontecache.h, and not here, because the signature needs Stream (streams.h,
// which pulls in SDL) and this header is included by modules that the tests
// compile without SDL (tests/colecoes.sh). Defined in addons.c.

// --- external subtitles (OpenSubtitles) --------------------------------------
// A subtitle addon answers on /subtitles/<type>/<id>.json with
// {"subtitles":[{lang,url,subtitleFileName,...}]}. There are dozens per title, the
// UI virtualizes the list. We reserve entries for all the providers,
// even when the first returns dozens of files.
#define LEG_MAX 256

typedef struct {
  char rotulo[64];   // "Portugues (BR)  ·  Silo.S01E05.WEB"
  char idioma[8];
  char provedor[64];
  char url[600];
} Legenda;

void addons_buscar_legendas(const char *imdb, const char *tipo);

// REDOES the search for the title that is loaded right now, discarding the current list.
//
// addons_buscar_legendas DECLINES when the requested id is the one already in
// memory — and that is the right decision, otherwise every frame of the detail
// page would redo dozens of requests. But the list ALSO depends on the preferred
// language (gruposIdioma), and changing the language in Settings changed no id
// at all: the subtitle sheet kept showing exactly what the previous language
// left behind, which from the couch reads as "I changed the setting and nothing
// changes" (issue #9). Calling this is what makes the setting observable
// without weakening the guard.
//
// With no title loaded it does nothing.
void addons_legendas_reiniciar(void);

int  addons_n_legendas(void);
// 1 when the search for the requested title has FINISHED (the list no longer
// grows). 0 while the thread runs and also when nothing was requested: with no
// request, the in-memory list may belong to another title. Whoever turns on a
// subtitle by itself (faixas.c, #129) needs this distinction; the sheet does
// not, it only shows what there is.
int  addons_legendas_prontas(void);
const Legenda *addons_legenda(int i);


// --- list for the addons screen ---------------------------------------------
//
// The account may have an addon turned OFF, and it stays in the list: it
// disappears from queries but shows on screen, so it can be turned back on
// without picking up the phone.
enum { ADD_CATALOGO = 0, ADD_STREAM, ADD_LEGENDA };

const char *addons_nome(int i);
int  addons_ativo(int i);
int  addons_alternar(int i);          // devolve o estado NOVO
// Adds an addon without redoing the list (see the note in addons.c). 1 = got in,
// 0 = list full or already installed. The caller must call sync_sujar_addons().
int  addons_adicionar(const char *nome, const char *urlManifest);
// Does the addon provide this resource? Until the probe answers it is an
// optimistic guess; addons_sondado() says which of the two cases it is.
int  addons_fornece(int i, int oque);
int  addons_sondado(int i);
// Reads each addon's manifest on its own thread, once per list.
//
// IT ONLY SERVES AS A FALLBACK today, and the distinction matters: it used to be
// called from one place only — the addons screen in Settings (addonsui.c) — so
// whoever never opened that screen spent the WHOLE session with `addon[].id`
// empty. Since the manifest id is the key that addons_base_por_id uses, and
// since the account's collection sources store that id and no URL, EVERY
// account collection opened empty. It is the root cause of issue #10, and it was
// in none of the functions that seemed guilty. The normal path is now
// addons_manifesto_lido, below.
void addons_sondar_manifestos(void);

// THE MANIFEST OF ADDON `i`, ALREADY DOWNLOADED BY SOMEONE ELSE. Fills in id,
// name and capabilities from `corpo`.
//
// It exists to avoid downloading the same file twice: descoberta.c already
// reads every addon's manifest at startup, to enumerate the catalogs. Before
// this function there were two readers of the same file with different
// purposes, and the one that always ran (discovery's) threw away exactly the
// datum the other was missing.
//
// CONCURRENCY, stated and not hidden: it writes to `addon[i]` from the caller's
// thread, and other threads read this array without a lock — which was already
// true of the probe. The worst case is a half-read `id` in one frame; whoever
// depends on it (vertudo.c) rechecks per frame. `base`, which is the field the
// search threads use, is not touched here.
void addons_manifesto_lido(int i, const char *corpo);

// THE CHANNEL CATALOGS THAT THE MANIFEST DECLARES (type tv/channel/channels/
// live/iptv), read in the same pass as addons_manifesto_lido. It exists so the
// TV Guide does NOT download the manifest again: discovery already read them
// all at startup, in parallel, and the guide redid the same GETs serially —
// MEASURED as most of the wait for the guide to open. Returns how many it
// copied to `saida`; -1 when this addon's manifest has not been read yet (then
// the guide downloads it itself, as before).
typedef struct { char tipo[16], id[96], nome[96]; } AddCatCanal;
#define ADD_CANAL_MAX 4
int addons_catalogos_canal(int i, AddCatCanal *saida, int max);

// WHY THE LAST SEARCH BROUGHT NO SOURCE, in a short already-translated phrase
// ("4 add-ons responderam: nenhum tem este título", "Comet não respondeu",
// "Nenhum add-on de fontes instalado"). Returns 1 and writes to `dst`; 0 when
// the cause is not known (cache list, search in progress, or some addon brought
// a source). Call from the UI thread, after addons_estado() leaves
// ADD_BUSCANDO.
int addons_motivo_vazio(char *dst, unsigned n);

AddEstado addons_estado(void);
// IS A SOURCE SEARCH IN PROGRESS? A pure read, without the effects of
// addons_estado (which joins the thread and PUBLISHES the list — app.c avoids
// calling it during source verification, and whoever only wants to know whether
// the network can be used should not have that effect as a side effect). It is
// what fontecache.c asks before starting a prefetch.
int  addons_ocupado(void);
void addons_encerrar(void);

#endif
