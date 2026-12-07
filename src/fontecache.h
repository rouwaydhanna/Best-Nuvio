// Cache of sources PER CHANNEL, and the prefetch of neighbors in the guide.
//
// WHAT IT SHORTENS, and what it does not fix. Opening a channel asks the sources of
// all addons and only then plays; zapping is repeating that wait on every channel.
// With the upper and lower neighbors already asked while the person is still
// reading the guide, the zap to them does not wait for the network. This does NOT touch the
// time an addon takes to answer — the "source takes minutes" report
// still holds for the first channel, for whoever jumps three at once and for
// every channel whose list is not here. The cache removes the wait in the common case;
// the slowness itself lives in the addons and in addons.c.
//
// WHY IT IS A SEPARATE MODULE. addons.c holds ONE target at a time (alvoId,
// resultado, estado, pendId): fetching the neighbor through that path would trample the
// search for the channel the person just requested. So the neighbor's search runs
// through addons_consultar — the same query, but reentrant, touching nothing of
// that — and the result stays here, keyed by id, until someone asks for it.
//
// RULES, all visible from here:
//   - Live channel only (type "tv"/"channel"). Movies and series already have their own
//     link renewal in app.c (NV_LINK_VALIDO_MS) and do not zap.
//   - SHORT validity (FONTECACHE_VALIDADE_MS): the channel link is signed and
//     expires; see stream_idade_ms in streams.h.
//   - A HIT CONSUMES the entry. The stored list is a "next step ready",
//     never a source to try again: whoever reopens a channel that just
//     failed goes to the network, as before.
//   - An EMPTY list does not enter. Zero sources is indistinguishable from the network being down,
//     and the real request has to go and see for itself.
//   - The prefetch only STARTS with the main search idle and the player stopped, and
//     YIELDS (fontecache_ceder) as soon as a real request goes to the network.
#ifndef NV_FONTECACHE_H
#define NV_FONTECACHE_H
#include "streams.h"

// --- the guide call -----------------------------------------------------------
//
// The guide's focus changed: `idAntes` and `idDepois` are the ids of the neighboring channels
// (the one above and the one below in the published list — the same ones CH-/CH+ would give).
// Either may be NULL or "" (end of the list). Returns right away; nothing
// blocks. Calling on every move is cheap and expected: the start
// only happens when the focus RESTS (FONTECACHE_ESPERA_MS), so holding the arrow
// triggers nothing along the way.
//
// REACH: one neighbor on each side, and that is all. Each prefetch is a request to
// EACH source addon for a channel the person may never open; two per
// focus stop is what covers CH+ and CH- without turning reading the guide into a
// network crawler. The whole row would cost N times that per stop.
// `base*` is the addon that published each channel (GCanal.base in the guide): the prefetch
// asks only it. NULL/empty = all of them.
void fontecache_engatilhar(const char *idAntes, const char *baseAntes,
                           const char *idDepois, const char *baseDepois);

// --- the addons.c side ----------------------------------------------------------

// THE QUERY TO THE ADDONS, SYNCHRONOUS AND REENTRANT — defined in addons.c and
// declared here because addons.h cannot depend on streams.h (see there).
// Asks all source addons for `id`/`tipo` with up to `fios` threads in
// parallel and returns the list in *saida (the caller frees it with free). It does not touch
// the target, the state nor the result of addons_buscar — which is what lets the
// prefetch run alongside a real search without trampling it. BLOCKS: call
// from its own thread.
//
// `cancelado(ctx)`, when given, is queried between one addon and the next; returning
// 1, the remaining addons are not asked, what has already come is discarded and the
// function returns -1 with *saida NULL. Returns the number of sources (0 = no
// addon answered with a source) in the other cases.
int  addons_consultar(const char *id, const char *tipo, const char *base, int fios,
                      int (*cancelado)(void *), void *ctx, Stream **saida);
// The same query to every source addon, also telling how many of them answered
// at all (with or without sources): 0 answers means "network down", not "none
// has it". Used by disponivel.c.
int  addons_consultar_contando(const char *id, const char *tipo, int fios,
                               int (*cancelado)(void *), void *ctx, Stream **saida,
                               int *responderam);

enum { FC_NADA = 0, FC_ACERTO, FC_EM_CURSO };

// One call, under one lock, so that "just arrived" and "still
// downloading" are not lost between two questions:
//   FC_ACERTO    *lista/*n receive a copy (the caller frees it with free) and the
//                entry is CONSUMED.
//   FC_EM_CURSO  the prefetch for this id is on the network now and was NOT cancelled:
//                worth waiting for it instead of repeating the same requests.
//   FC_NADA      there is nothing: go to the network.
int  fontecache_pegar(const char *id, const char *tipo, Stream **lista, int *n);

// Stores a list that the main search just received (the channel that is
// on the air), for the zap back. Copies; the caller remains owner of `lista`.
// An empty list, a type that is not a channel or a list larger than the per-entry ceiling does not
// enter — and that is said in the log.
void fontecache_guardar(const char *id, const char *tipo, const Stream *lista, int n);

// A REAL REQUEST GOES TO THE NETWORK NOW. The prefetch in progress, if any, stops
// asking the remaining addons and discards what it gathered: a half list
// must not stay stored as if it were whole. The download already in flight
// finishes on its own (libcurl does not interrupt), so the cost of cancelling is
// at most ONE more response arriving.
void fontecache_ceder(void);
// The same for the Home availability lookup (disponivel.h); declared here so
// addons.c can call it next to fontecache_ceder.
void disp_ceder(void);

// The main search is IDLE in this frame: if there is a pending prefetch and the
// conditions allow, it starts. addons_estado calls this every frame; it is what makes
// the second neighbor be fetched after the first, and what makes a request
// triggered during a real search happen when it ends.
// The CALLER guarantees the main search is idle: this function does not
// ask, because it is called from inside addons_estado.
void fontecache_avancar(void);

// Cancels and waits for the prefetch thread, and empties the cache. addons_encerrar calls it.
void fontecache_encerrar(void);

// Quantas entradas VALIDAS ha agora. Diagnostico e teste.
int  fontecache_n(void);

// --- dimensions, exposed because the test exercises them --------------------------
//
// CEILING OF ENTRIES AND SOURCES, with the math. sizeof(Stream) is 7680 bytes
// (url[4096] + descricao[2048] + arquivo[512] + cabecalhos[512] + the rest;
// measured with the Mac compiler, and the alignment on ARM/Wasm does not change the
// order of magnitude). The worst case of the whole cache is
//   FONTECACHE_MAX * FONTECACHE_FONTES_MAX * 7680 = 4 * 16 * 7680 = 491,520 B,
// 480 KiB, or 0.18% of Tizen's fixed 256 MiB heap. The memory is only requested
// when the entry is used (malloc per entry), so the common case is smaller.
//
// Four entries: the channel on the air (stored by the real search, for the zap
// back), the two neighbors, and one spare so the neighbor that was just
// left behind does not evict what is still useful.
//
// Sixteen sources per channel: a live channel rarely goes past ten, and whoever
// goes past sixteen is not cut — it is left out of the cache, so the cache
// never hands over a list different from the one the network would hand over.
#define FONTECACHE_MAX        4
#define FONTECACHE_FONTES_MAX 16

// VALIDITY. Half of NV_LINK_VALIDO_MS (60 s, app.c): stream_definir_lista
// restarts stream_idade_ms from zero when the cache is served, so the app has
// no way to know that the list already had an age. Thirty seconds of cache plus the
// time to open stay below what the app already accepts for a link. More than
// that is handing over an expired link that looks fresh — which is exactly the failure
// mode stream_idade_ms exists to avoid.
#define FONTECACHE_VALIDADE_MS 30000

// FOCUS REST before starting. The auto-repeat of the arrow on the LG remote
// is around 100 ms; 350 ms only happens when the person has stopped on a channel.
#define FONTECACHE_ESPERA_MS 350

// Prefetch network threads: two, and not the ADD_FIOS (4) of the real search. The
// prefetch shares the same link with the real request, which may arrive at any
// moment; half the threads is half the concurrency it imposes.
#define FONTECACHE_FIOS 2

// --- the Home spotlight's Resume (Roro's pick, 2026-12-07) -------------------
//
// While the spotlight is focused on a title to resume, its episode's sources
// are asked in the background (same rest, same yield to a real search), so
// pressing Resume finds them here and plays without waiting on the addons.
// Validity is shorter than a debrid link's life (minutes, see NV_LINK_VALIDO_MS
// in app.c); a list older than the refresh age is fetched again when the
// spotlight asks again. One slot: only the title on screen matters.
void fontecache_engatilhar_vod(const char *id, const char *tipo);
#define FONTECACHE_VALIDADE_VOD_MS  150000
#define FONTECACHE_REFRESCO_VOD_MS  90000
#define FONTECACHE_FIOS_VOD 3

#endif
