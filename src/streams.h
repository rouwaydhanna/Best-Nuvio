// Playback source selection.
//
// Two things live here: the RULE for which stream to play when nobody chooses,
// and the SHEET that lists the sources when the user wants to choose by hand.
//
// The rule comes from the owner, and the order matters: MP4 in 4K with Dolby Vision first;
// failing that, the first in the list. "Automatic" must never stall for lack of the
// preferred one — an app that opens the source list every time the best format
// is missing hands the user a job that belongs to the machine.
//
// Real list from the addons. An empty response stays empty, with no sample sources.
#ifndef NV_STREAMS_H
#define NV_STREAMS_H
#include <SDL2/SDL.h>
#include <stdint.h>
#include "catalogo.h"

// The list grows as the addons respond; the UI virtualizes the rows.

typedef struct {
  char rotulo[192];     // Short source name
  char provedor[96];
  char addonNome[96];  // Name of the installed addon, preserved even if the source declares a provider
  char titulo[256];    // the source's title; may differ from name and description
  // 1024 and not 512. MEASURED: AIOStreams playback links are 525 to 547
  // characters long (two signed segments), and with 512 ALL of them were cut
  // silently. The server then answered with a 120s warning MP4 that PLAYS
  // NORMALLY — the app seemed to work and showed the error card. There is no
  // error to detect on that path, only the size of the field.
  char url[4096];
  int  altura;          // 2160, 1080, 720...
  int  dolbyVision;
  int  dolbyAtmos;
  uint64_t badges;     // classified once, never regex in the draw code
  int  mp4;             // 1 = MP4 progressivo; 0 = HLS ou outro
  long tamanhoMB;       // 0 quando desconhecido
  char descricao[2048];
  char arquivo[512];
  // WHAT THE ADDON DECLARES AS "the same source" across episodes:
  // behaviorHints.bingeGroup, the Stremio convention. Whoever sends the field
  // resolves the match across episodes with NO heuristic at all — it is the
  // addon itself saying "this stream is the same as that one". Empty is the normal case: many
  // addons do not send it, and fontepref.c falls back to the audio signature when it is missing.
  //
  // 128 is slack over what the convention produces ("torrentio|1080p",
  // "mediafusion|<service>|<quality>"): they are grouping labels, not free
  // text. Cut equally on both sides it still matches, for the same
  // reason as FONTEPREF_TRILHA.
  char bingeGroup[128];
  // Stream WITHOUT url, only with the torrent hash (Torrentio/Comet without debrid in the
  // URL). It only enters the list when debrid_ativo(); the url is filled in
  // during verification, by debrid_resolver.
  char infoHash[48];
  int  fileIdx;         // -1 when the addon did not say
  // HEADERS THE ADDON REQUIRES, from behaviorHints.proxyHeaders.request, one
  // "Name: value" line per header (the same format rede.h accepts).
  //
  // Not decoration: measured on 17/09 against the report's addon #, the CDN answers
  // 403 without Referer/Origin/User-Agent and 200 with them. Until now the parser entered
  // behaviorHints only to pick up bingeGroup and threw the rest away, so
  // EVERY addon that depends on Referer was broken on both targets.
  //
  // JS providers may send Referer, User-Agent and several additional
  // headers. A real provider exceeded 490 bytes; preserve the whole
  // line without silently cutting the User-Agent at the end.
  char cabecalhos[1024];
  // THE ADDON SAYS THE SOURCE IS NOT CACHED ON THE DEBRID (TorBox's "P2P"):
  // AIOStreams' "⏳", Torrentio's "[TB download]"/"[RD download]", "⬇" or
  // "uncached" in the name/description. Opening the link makes the service DOWNLOAD, and what
  // plays before it finishes is an ~8 s warning clip (records 1136, 2191,
  // 2501). It serves two purposes: the automatic mode puts these at the end of the queue (pontos()
  // in streams.c), and manual selection warns on screen that the service is
  // downloading. It excludes nothing: picked by hand, it plays as in 1.3.5.
  int  foraCache;
} Stream;

// Parser without network: the caller frees *saida. Returns -1 if allocation fails.
int stream_extrair(const char *json, const char *provedor, Stream **saida);
void stream_definir_atual(int indice);
int stream_atual(void);
void stream_folha_contexto(const char *texto);
// Identity of the sources route: copies the necessary fields of the opened title.
void stream_folha_identidade(const CatItem *item);
int stream_folha_recarregar(void);

// Replaces the current title's list. Call when the addons respond.
void stream_definir_lista(const Stream *lista, int n);

// WHOSE LIST IS IN MEMORY — issue #101.
//
// Up to 1.3.12 the list here was global AND ANONYMOUS: a vector of sources with
// no record of the episode it was requested for. Whoever used it (the automatic choice
// in app.c and the sources sheet) could only trust that whoever switched episodes also
// ordered the search to be redone. It took just ONE path not sending it for
// E6 to play E5's source — with no error in the log, because there is no error: the
// list was there, valid, from the wrong episode.
//
// The target is the same id that goes to the addons ("tt1234567:season:episode", or the
// channel id). stream_definir_alvo stamps the NEXT request; the list that
// arrives inherits the stamp, because whoever publishes (addons.c) does not know the target
// the app is on — it knows its own, which may already be stale.
//
// stream_lista_do_alvo also returns 0 when the list is empty or unstamped: in
// doubt the answer is "not yours", and the cost of erring on this
// side is one extra search.
void stream_definir_alvo(const char *id);
int  stream_lista_do_alvo(const char *id);
// Discards the list because it belongs to another target. `porque` only goes in the log.
void stream_invalidar(const char *porque);
int  stream_n(void);
const Stream *stream_item(int i);

// Index of the stream the automatic mode picks, or -1 if the list is empty.
int  stream_automatico(void);
// Excludes a candidate that was already handed to the player and stalled in the pipeline.
// The exclusion only applies to the current list; a new response clears the memory.
int  stream_automatico_excluir(int indice);

// THE REMEMBERED SOURCE FOR THIS TITLE, when it exists in this list. Who decides
// which one it is (provider + audio track) is fontepref.c; here it is an index that
// stream_primeira_boa puts IN FRONT of the verification queue, and that the sheet
// marks on screen. -1 turns it off.
//
// It does not replace stream_automatico(): the preferred one is a CANDIDATE, verified
// like the others. If it vanished from the list, or the link does not resolve, the score takes over
// without anyone needing to choose anything.
//
// The new list zeroes this (stream_definir_lista): yesterday's list index
// points to a different source today.
void stream_preferir(int indice);
int  stream_preferida(void);

// How many ms ago the list arrived. Debrid services' playback links
// are SIGNED AND EXPIRE: using a link from minutes ago makes the server
// redirect to a warning video ("This playback link couldn't be
// verified", 120s, 720p) that PLAYS NORMALLY — that is, it fails looking like
// success. Renewing before playing is what avoids this.
Uint32 stream_idade_ms(void);

// Walks the sources in rule order and returns the first whose link resolves
// to REAL content, testing up to `tentativas`. -1 if none works.
// BLOCKS — call from its own thread.
//
// IN SERIES, ONE URL AT A TIME, and stops at the first that works (issue #130): each
// checked debrid candidate becomes a file in the person's account. With
// "Automatic source" on "First in list" `tentativas` becomes 1 — only the source
// that will play is checked. Those that fail leave this list's queue
// (stream_automatico_excluir) and are not checked again.
int  stream_primeira_boa(int tentativas);

// 1 when the source's text says "not cached" (see Stream.foraCache).
// Public for the parser and the test; the list already arrives with the field filled in.
int  stream_texto_fora_de_cache(const char *texto);

// THE AUTOMATIC SOURCE'S SCORE ("Best source" mode) and the ceiling of
// "Maximum quality", for whoever needs to sort a list that is NOT the opened title's:
// the diagnostics speed test measures first the source that the automatic mode
// would choose, with the same rule, without copying it.
long stream_pontos(const Stream *s);
int  stream_cabe_no_teto(const Stream *s);

// TORRENT WITHOUT URL PICKED BY HAND IN THE SHEET. Manual selection called
// player_definir_fonte(s->url) with an EMPTY url — and player_definir_fonte quietly
// returns on an empty url: the player stayed on "loading" forever. Only the
// automatic mode went through debrid_resolver (records 1739, 2325: "fonte
// escolhida: Torrentio 1080p" and no "[video] URL" line afterwards).
//
// BLOCKS (debrid network) — call from its own thread. Resolves with
// debrid_resolver_escolhido, which MAY make the service download an uncached
// torrent, because the person was the one who chose. `geracao` is that of
// stream_lista_geracao() at the moment of the choice: a list swapped in the middle returns
// -1 without writing anything.
//   1  -> `url` ready (and written to the row, for next time)
//   2  -> DEBRID_BAIXANDO: `servico` and `pct` say who is downloading and how much is left
//   0  -> failed; -1 -> list swapped
unsigned stream_lista_geracao(void);
int  stream_resolver_escolhida(int i, unsigned geracao, char *url, unsigned nu,
                               char *servico, unsigned ns, int *pct);

// LIVE CHANNEL: the first source in the list whose PLAYLIST has a segment, with the
// candidates checked in parallel. It exists because the movie verification
// (stream_primeira_boa) costs a 10 s rede_url_final per candidate, and because
// handing over the first without checking cost 12 s of watchdog PER DEAD SOURCE —
// measured at almost two minutes on a channel with six dead ones. See the long note in the
// definition. Returns -1 when none answered with a segment.
int  stream_canal_primeira_viva(int tentativas);

// Class of the source that stream_canal_primeira_viva just chose:
// 1 = ALIVE (playlist with segment), 3 = MUTE (did not answer in time), 0 = none.
// It lets the caller give a shorter deadline to one that already proved to be bad.
int  stream_canal_classe_escolhida(void);

// The next source to try after `atual`, in the queue the probe built
// (alive, uncertain, mute, dead; ceiling before above it). -1 = finished. Without a
// valid queue for the current list, the addon's order (atual + 1).
int  stream_canal_proxima(int atual);
// 1 when source `idx` deserves the full opening deadline: alive, uncertain, or
// a probe that found none alive (reported nothing). 0 = mute/dead in a
// list where others answered, short deadline.
int  stream_canal_prazo_longo(int idx);

// --- sources sheet (the list that rises over the player/detail) ---
void stream_folha_abrir(void);
int  stream_folha_aberta(void);
// HOW MANY ROWS THE SHEET SHOWS NOW — issue #132 ("only 1 source listed"). The
// sheet lists the WHOLE list from stream_definir_lista; only the filters the
// person turns on IN THE SHEET ITSELF (provider, "MP4") remove rows. The automatic
// mode's verification, "Automatic source" (Best/First in list), the candidates that
// failed (stream_automatico_excluir) and the uncached source do NOT hide
// anything. tests/fontes_lista.sh pins this down; opening the sheet writes the count to the
// log ("[fonte] folha: N de M na lista"), so the next report can say where it dropped.
int  stream_folha_n(void);
void stream_folha_evento(const SDL_Event *e);
void stream_folha_atualizar(float dt, Uint32 agora);
void stream_folha_desenhar(Uint32 agora);
// Returns 1 once when the user has chosen, with the index in *escolhido.
int  stream_folha_escolheu(int *escolhido);

#endif
