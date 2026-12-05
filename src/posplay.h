// POST-PLAYBACK: what appears when the title is ending.
//
// Ported from the web app 1.0.6's `postPlayRecommendationController`, which in
// turn came from Android TV. The rules for WHEN to appear are the ones from
// there, measured in the source and not chosen here:
//   - MOVIE: when progress passes 90% of the duration
//     (DEFAULT_POST_PLAY_MOVIE_THRESHOLD_PERCENT).
//   - SERIES: in the last seconds, with a countdown of 5
//     (POST_PLAY_RECOMMENDATION_FINAL_COUNTDOWN_SECONDS).
//   - In any case, at the end of the stream.
//
// WHAT IT SHOWS differs from the web, and on purpose:
//   - SERIES -> the NEXT EPISODE, with a countdown to play by itself. It is
//     what matters most in a series, and we have the data: the episode list is
//     now single and covers all seasons.
//   - MOVIE -> the RELATED titles that extras.c already fetches from Trakt when
//     the title opens. No trailer: there is no YouTube player in this port, and
//     the web uses a local proxy that we don't have.
#ifndef NV_POSPLAY_H
#define NV_POSPLAY_H
#include <SDL2/SDL.h>

// Called per frame by the player, with the current position and duration.
// `janelaSerie` says whether the series is already in the "next episode"
// window — the credits rolling or the final two minutes. The one that knows
// this is the player, which reads the intro markers; the panel only decides
// what to show.
void posplay_atualizar(float dt, Uint32 agora, double posSeg, double durSeg,
                       int ehSerie, int idxCatalogo, int janelaSerie);
int  posplay_visivel(void);
// The MOVIE rule alone, stateless: 1 when the related titles should come up.
// `creditosSeg` is the marker (0 = none). Never before half the duration; a
// marker outside the last quarter is refused (#115). posplay_atualizar adds
// to it the requirement that the duration be stable.
int  posplay_regra_filme(double posSeg, double durSeg, double creditosSeg);

// Opens the related titles on request (the player's button), without waiting
// for the end of the movie. Returns 0 when there is no related title to show.
// Needed because dismissal sticks: without this door, one Back would erase the
// related titles of that movie forever.
int  posplay_abrir_relacionados(int idxCatalogo);
// 0 did not consume; 1 consumed; 2 consumed AND the player must show the
// controls (it is DOWN: takes the panel out of the way and gives back the time
// bar).
int  posplay_evento(const SDL_Event *e);
// `baseY` is the line ABOVE which the panel fits entirely — the top of what
// the player already draws. Anchoring by the base, and not by a fixed y, is
// what keeps the panel from falling on top of the time bar.
void posplay_desenhar(Uint32 agora, float baseY);
// Closes and zeroes. Called when the player opens something else.
void posplay_fechar(void);

// Requests for the router, consumed once:
// next episode (season/episode) or related title (index).
int  posplay_pediu_episodio(int *temporada, int *episodio);
int  posplay_pediu_titulo(void);
#endif
