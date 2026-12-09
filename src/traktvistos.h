// EVERYTHING WATCHED ON TRAKT, not only the latest plays.
//
// Roro's report (2026-12-08): "You Can See Everything" had the watched check on
// the Home, The Dark Knight and The Shawshank Redemption did not, though Trakt
// has both as watched. The only Trakt source of "watched" the app had was
// /sync/history?limit=300 (trakt.c carregarHistoricoReal): the 300 most recent
// plays, so anything watched longer ago never got a mark. Episodes were worse:
// the episode map (vistoep) was never fed from Trakt at all.
//
// This module reads the COMPLETE state instead:
//   /sync/watched/movies                 every watched movie
//   /sync/watched/shows?extended=full    every watched episode, plus each
//                                        show's aired_episodes, so a show whose
//                                        aired episodes are all watched counts
//                                        as watched (Trakt's own rule)
// and re-reads them only when /sync/last_activities says they changed.
//
// The network runs on its own thread; what it learned is applied on the UI
// thread (traktvistos_pump), into cat_historico (titles: Home check, context
// menu) and vistoep (episodes: title page, episode lists, new-episode tag).
// What disappeared from Trakt since the last read is unmarked again.
#ifndef NV_TRAKTVISTOS_H
#define NV_TRAKTVISTOS_H
#include <time.h>

// Call once per frame on the UI thread. Cheap when nothing is due.
void traktvistos_pump(void);

// What Settings > Services shows about this sync.
enum { TV_NUNCA = 0, TV_RODANDO, TV_OK, TV_ERRO };
typedef struct {
  int estado;          // TV_*
  int erroHttp;        // last error: HTTP status, 0 = no answer, -1 = a list failed
  time_t quando;       // last fully successful sync (0 = none yet)
  int filmes, series, concluidas, episodios, lista;   // -: 0 until read
} TvEstado;
void traktvistos_estado(TvEstado *out);
// "Sync now": every list is downloaded again on the next frame.
void traktvistos_sincronizar_agora(void);

// Parsers, public for the tests. Each returns a malloc'd array (caller frees)
// and its size in *n, or NULL.
// `id` is the IMDb id, or "tmdb:<n>" when Trakt has none; `tmdb` is the TMDB
// id (0 = unknown). Cards from TMDB-based rows are keyed "tmdb:<n>", so a
// title is marked under both.
typedef struct { char id[24]; long tmdb; } TvTitulo;
typedef struct { char id[16]; short temp, ep; } TvEpisodio;
TvTitulo *traktvistos_ler_filmes(const char *json, int *n);
// Shows: every watched episode (season 0 included) into *eps, once under the
// IMDb id and once under "tmdb:<n>"; the shows whose aired episodes are all
// watched (caught up, ended or still airing) into the return value.
TvTitulo *traktvistos_ler_series(const char *json, int *n,
                                 TvEpisodio **eps, int *nEps);

#endif
