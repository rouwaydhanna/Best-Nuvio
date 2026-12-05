// "NEXT" rules (Next Up) for the "Continuar assistindo" (Continue watching) row.
//
// Ported from the web app, where they live in three PURE RULE modules (none
// touches the interface) inside js/ui/screens/home/:
//
//   nextUpEpisodeAnchor.js:22    findAbsoluteEpisodeAnchorIndex
//   nextUpWatchingPolicy.js:16   NEXT_UP_NEW_RELEASE_WINDOW_MS
//   nextUpWatchingPolicy.js:29   shouldSurfaceNextUpForUntrackedSeries
//   nextUpCandidateResolver.js:3 resolveNextUpCandidates (cap of 24 lookups)
//
// and in the sweep that consumes them, homeScreen.js:11416-11482
// (resolveNextUpEpisode) — the rule of the three modules only makes sense
// together with it.
//
// WHAT THE RULE SOLVES. The history says which episode the person stopped at,
// not which is the next. When the seeded episode HAS ALREADY ENDED, the
// "Continue" card is offering something they have already seen; the next item
// of the single episode list — which crosses the seasons, so the end of one
// season naturally falls into the start of the following — is what they want to
// watch. With the last season finished there is no next, and the right thing is
// to offer nothing.
//
// THE UNTRACKED SERIES POLICY exists because the seed comes from the history
// and never from the tracker's list: without it, a series finished years ago
// stays forever offering the episode after the last one seen. A tracker models
// a franchise as one entry per season/cour, so "finished" means THAT entry
// finished, while the addon's list goes to the end of the franchise. The only
// case that counts is NEWS: an episode that premieres within 60 days of now,
// in either direction. The rest is back catalog that the person already
// decided not to watch.
//
// --- WHAT NATIVE LACKS, AND THE CHOSEN PATH ---------------------------------
//
// 1. `watchProgressRepository.isTrackedAsWatching` (homeScreen.js:11563) does
//    not exist here: the native app doesn't keep Trakt's "watching" list, only
//    /sync/playback. Without that signal, EVERY series is treated as UNTRACKED
//    and the 60-day policy always applies — the conservative path, which errs
//    on the side of not showing.
//
// 2. There is no progress timestamp (CatItem doesn't keep `updatedAt`). 0
//    goes in, which is JS's own default (nextUpWatchingPolicy.js:30).
//
// 3. There is no PER-EPISODE progress map nor a set of watched episodes:
//    CatItem keeps ONE season/episode pair and ONE progress. So the detours of
//    homeScreen.js:11463-11472 (skip an already watched episode, give up when
//    the candidate is already in progress) have no data to run on and were left
//    out; the sweep here is the step after the anchor, and nothing more.
//
// 4. `showUnairedNextUp` and the new-season window
//    (shouldShowNextUpEpisodeForContinueWatching, homeScreen.js:1853) were not
//    ported: they are interface preferences, and the 60-day window already
//    limits the future on both sides.
//
// 5. The episode's date arrives in LONG FORM ("27 de janeiro de 2023"), built
//    by desc_data_extenso; the web receives ISO. A date that can't be read
//    becomes "no date", and with no date nothing is shown — same as the JS,
//    which returns false when `parseReleaseEpochMs` gives null
//    (nextUpWatchingPolicy.js:36).
#ifndef NV_PROXIMO_H
#define NV_PROXIMO_H
#include <limits.h>
#include "catalogo.h"

// Window in which an episode still counts as news, and not as back catalog.
// nextUpWatchingPolicy.js:16 — 60 days.
#define PROX_JANELA_NOVIDADE_MS (60LL * 24LL * 60LL * 60LL * 1000LL)

// Cap on lookups per round. resolveNextUpCandidates cuts the candidate list to
// `maxLookups` BEFORE going out to the network (nextUpCandidateResolver.js:12).
// Here it serves as a cap on row items that deserve the work, for the same
// reason: each one costs an episode list.
#define PROX_MAX_BUSCAS 24

// From what percent the seeded episode counts as FINISHED. It is the same
// threshold the home already uses to hide a finished title from the other rows
// (home.c:1741); two different numbers for "finished" would make the same
// series look finished in one row and in progress in the other.
#define PROX_CONCLUIDO 90

typedef struct {
  int  temporada, episodio;
  char nome[120];
  char data[40];
} ProxSugestao;

// Index of `episodio` read as an ABSOLUTE number, or -1 when that reading
// doesn't apply. 1:1 port of findAbsoluteEpisodeAnchorIndex
// (nextUpEpisodeAnchor.js:22).
//
// It only exists for the case of Simkl without TVDB mapping, which reports the
// running anime count as season 1 (One Piece episode 66 arrives as S1E66, while
// the addon's season 1 ends at 8). Absolute numbering ALWAYS arrives as season
// 1, and the episode list already comes sorted and without specials, so the
// absolute number is a 1-based index into it. Never call it for a series whose
// numbering already matches the addon's.
int prox_ancora_absoluta(const CatEp *eps, int n, int temporada, int episodio);

// Index of the seeded episode in the list, or -1. Tries the season/episode pair
// and, only when `absolutaSimkl`, falls back to the absolute reading above
// (homeScreen.js:11421-11433).
int prox_ancora(const CatEp *eps, int n, int temporada, int episodio,
                int absolutaSimkl);

// "There is no date". It can't be -1 nor 0: a date BEFORE 1970 is a legitimate
// negative number, and 0 is January 1st, 1970 — both would show up as the
// absence of a date if the sentinel were one of them.
#define PROX_SEM_DATA LLONG_MIN

// Date in long form ("27 de janeiro de 2023") or ISO ("2023-01-27") in ms since
// the epoch, UTC. Returns PROX_SEM_DATA when it can't be read — including when
// only the year is left, which is what desc_data_extenso lets through with a
// short ISO.
long long prox_data_ms(const char *data);

// shouldSurfaceNextUpForUntrackedSeries (nextUpWatchingPolicy.js:29), 1:1.
// `lancamentoMs` == PROX_SEM_DATA is the `null` of parseReleaseEpochMs over
// there.
int prox_mostrar_nao_acompanhada(long long semeadoEmMs, long long lancamentoMs,
                                 long long agoraMs);

// The whole rule applied to an item of the "Continue" row. Returns 1 and fills
// `saida` when the card should start offering the NEXT episode; 0 when nothing
// changes.
int prox_para_item(const CatItem *ci, const CatEp *eps, int n,
                   long long agoraMs, ProxSugestao *saida);

#endif
