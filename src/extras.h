// What the title screen TABS show besides the cast: Trakt rating,
// Trakt comments and related titles.
//
// All of this already exists in the web app (renderExternalRatingsRow, the comments
// section and the "Mais como este" tab), and none of the three had a source in the port
// — that is why the tabs fell back to "Sem informacao" (No information). All the requests talk to
// api.trakt.tv by IMDb id, with no identifier translation in between: Trakt
// resolves "tt1234567" directly, and TMDB does not.
#ifndef NV_EXTRAS_H
#define NV_EXTRAS_H
#include <stddef.h>

#define EX_COMENT_MAX 8
#define EX_REL_MAX   12

// Requests everything for a title. Does not block: fires a thread. Repeating with the same
// `imdb` does not redo the request. `serie` chooses between /shows and /movies.
// `tmdbId` is the title's id on TMDB (0 when unknown). It serves only the COLLECTION,
// which TMDB exposes only by its own id — there is no path through IMDb.
void extras_pedir(const char *imdb, int serie, long tmdbId);

// Trakt rating in 0..100 (0 = hasn't arrived yet or doesn't exist) and how many
// voted. The web shows the same rating mdbList returns for "trakt".
int  extras_nota_trakt(void);
int  extras_votos_trakt(void);

// RATING SOURCES, in the order the web lists them (renderExternalRatingsRow,
// metaDetailsScreen.js:3410). All but IMDb and Trakt come from mdbList, which
// needs the owner's key in art/mdblist.txt; without the file they stay at 0 and
// the row shows only the two we get on our own.
typedef enum {
  EX_TRAKT, EX_IMDB, EX_TMDB, EX_TOMATOES, EX_AUDIENCE, EX_METACRITIC,
  EX_LETTERBOXD, EX_NFONTES
} ExFonte;

// Reads art/mdblist.txt. Without it the module works with Trakt and IMDb only.
void extras_carregar(const char *dirArte);

// 1 when there is an mdbList key (account or art/mdblist.txt). The Settings
// screen shows only the state — the characters never leave this module.
int  extras_mdblist_tem_chave(void);

// The mdblist key coming from the ACCOUNT. Same reason as TMDB: as long as it came from
// art/mdblist.txt (which even has mode 0600), the package distributes the key of
// whoever built it.
void extras_definir_chave(const char *chave);

// The source's rating, RAW multiplied by 10 (imdb comes with one decimal place and
// has to fit in an integer). 0 = none. Divide by 10 and use
// extras_fonte_percentual() to know whether the result is "6.2" or "66%".
int  extras_nota(int fonte);
int  extras_fonte_percentual(int fonte);
const char *extras_fonte_marca(int fonte);
// ABSOLUTE path of the brand file. See the note in extras.c: relative does not
// work because the app's working directory is not the art folder.
const char *extras_caminho_marca(int fonte);
// Brand by file NAME, for those that are not a rating source (Trakt's
// wordmark, "trakt_wordmark").
const char *extras_caminho_marca_nome(const char *nome);

// Comments: most liked first, which is the order of `comments/likes`.
int  extras_n_comentarios(void);
const char *extras_comentario_usuario(int i);
const char *extras_comentario_texto(int i);
int  extras_comentario_curtidas(int i);
// Rating by WHOEVER COMMENTED (Trakt's user_rating), 0..10; 0 when they did not rate.
// The reference shows "10/10  17 curtidas" (17 likes) in the card footer.
int  extras_comentario_nota(int i);

// EPISODE COMMENTS, for the "Série | Episódio" selector that the reference
// shows above the cards.
//
// They are a SEPARATE query on Trakt
// (/shows/<id>/seasons/<t>/episodes/<e>/comments/likes), not a slice of the
// series list — the two sets do not overlap. Done ON DEMAND: one
// trip per episode, and only when the owner chooses the "Episódio" tab.
//
// `imdbSerie` accepts both "tt1234567" and the "tt1234567:2:4" that the episode
// list uses; the part after the first ':' is ignored.
void extras_pedir_comentarios_ep(const char *imdbSerie, int temporada, int episodio);
int  extras_n_comentarios_ep(void);
// 1 while the query is in flight. Whoever draws uses this to show
// "loading" instead of "no comments" — the two states are the empty list,
// and confusing them makes the episode look like it has no comments at all.
int  extras_comentarios_ep_carregando(void);

// 1 while the extras search is running. Whoever draws uses it to show
// a skeleton instead of an empty section.
int  extras_carregando(void);
const char *extras_comentario_ep_usuario(int i);
const char *extras_comentario_ep_texto(int i);
int  extras_comentario_ep_curtidas(int i);
int  extras_comentario_ep_nota(int i);

// RATINGS PER EPISODE, for the panel the web shows for a SERIES in place of the
// cards (renderSeriesRatingsPanel, metaDetailsScreen.js:3843): a row of
// seasons and a grid of "E<n> / rating" pills, colored by band.
//
// It comes from ONE call: /shows/<id>/seasons?extended=episodes,full returns all
// seasons with each episode's rating included. Requesting episode by episode
// would be dozens of calls to draw one tab.
// 64 and not 12: in step with CAT_TEMP_MAX (#79) — the ratings tab cut off South
// Park at S12 too.
#define EX_TEMP_MAX 64
#define EX_EP_MAX   30
int  extras_n_temporadas(void);
int  extras_temporada_numero(int t);
// TMDB poster URL (w185) of season `numero` (0 = Specials); 0 when unknown.
int  extras_poster_temporada(int numero, char *url, size_t n);
int  extras_n_eps(int t);
int  extras_ep_numero(int t, int i);
// Episode rating in TENTHS (72 = 7.2); 0 = no rating.
int  extras_ep_nota(int t, int i);

// COLLECTION (franchise) of the movie, for the tab the web calls by its name.
// Comes from /movie/<id> -> belongs_to_collection -> /collection/<id>. The parts
// carry only the TMDB id, so opening one of them goes through the same path as an
// actor's credit (desc_pedir_titulo_tmdb).
#define EX_COL_MAX 12
const char *extras_colecao_nome(void);
int  extras_n_colecao(void);
const char *extras_colecao_titulo(int i);
const char *extras_colecao_ano(int i);
long extras_colecao_tmdb(int i);

// PRODUCERS AND NETWORKS, for the row of logos on the detail page — on the web it is
// renderCompanySections ("Production"/"Network"). Comes from the main body
// of /movie|tv/<id>: no extra trip. `rede` distinguishes NETWORK (series
// only) from COMPANY, which is the TMDB source type that OK opens in vertudo.
// logo is an absolute URL (image.tmdb.org w185) and stays "" when the logo is .svg —
// the package does not decode svg; whoever draws falls back to the name.
int         extras_n_estudios(void);
// ORIGINAL LANGUAGE of the title ("it", "ja", "en"...), or "" when unknown.
// Comes from TMDB's `original_language`, in the same body the sheet already downloads.
// Serves the "Áudio: Original" setting — see linguas.h.
const char *extras_idioma_original(void);

const char *extras_estudio_nome(int i);
const char *extras_estudio_logo(int i);
long        extras_estudio_tmdb(int i);
int         extras_estudio_rede(int i);

// EPISODES ALREADY WATCHED, from Trakt (/shows/<id>/progress/watched). The episode
// card gets a mask and a check when the owner has already seen it. Without this, whoever
// follows a series had no way to know where they left off by looking at the list.
int  extras_ep_visto(int temporada, int episodio);
// 1 only after receiving the history for this title. Without a response, do not infer
// that all episodes are unwatched.
int extras_progresso_pronto(void);
int extras_proximo_episodio(int *temporada, int *episodio);
// HOW MUCH OF THE SERIES HAS BEEN SEEN. The two counters come from the TOP of the same
// /progress/watched response that is already downloaded — zero extra requests. Returns
// 0, writing nothing, while the history has not arrived or when the series
// has no aired episode.
int extras_progresso_serie(int *vistosEp, int *exibidos);

// TECHNICAL SHEET of the movie, for the "Detalhes do Filme" section.
//
// All of this comes from the SAME /movie/<id> call the collection already made — the body
// has always carried status, runtime, release_date and the countries, and the parse read
// only belongs_to_collection and threw the rest away. With
// `append_to_response=release_dates,videos` the same trip now also brings
// the age rating and the trailers. No new network request.
//
// Empty ("" or 0) when it has not arrived yet or TMDB does not have the field. Whoever
// draws must OMIT the line in that case, never write a fallback value:
// see the note about the hardcoded rating in descoberta.c.
const char *extras_ficha_status(void);          // "Released", "Post Production"
int         extras_ficha_duracao(void);         // minutos; 0 = nao ha
const char *extras_ficha_paises(void);          // "United States of America, Canada"
const char *extras_ficha_classificacao(void);   // "R", "PG-13", "14"
const char *extras_ficha_lancamento(void);      // "2026-01-15"

// TRAILERS. The YouTube id, name and thumbnail come from TMDB's /movie/<id> or /tv/<id>
// (append_to_response=videos, include_video_language=<ui>,en,null);
// a series with no video on the title falls back to the most recent season. The card is focusable and OK opens the video in the
// platform's native app: webOS browser (luna-send), Tizen tab
// (window.open) or desktop browser (open).
#define EX_TRAILER_MAX 6
int         extras_n_trailers(void);
const char *extras_trailer_yt(int i);        // id do video ("dQw4w9WgXcQ")
const char *extras_trailer_nome(int i);      // "Official Trailer"
// Thumbnail URL. Predictable from the id, with no API call — it is the same
// path the web uses (metaDetailsScreen.js:5728). Pass it straight to tex_obter:
// the texture cache downloads and stores any URL on its own.
const char *extras_trailer_miniatura(int i);
// Opens the trailer in the native app (browser/YouTube). No return value.
void        extras_trailer_abrir(int i);

// Fetches only TMDB's `videos` for the hero trailer. This queue is separate
// from the detail page extras: switching the featured title does not clear credits,
// sheet or trailers that another screen is still drawing. The request is
// single-flight per IMDb and has a generation, so a response for an old
// featured title is never published on the new title.
void        extras_hero_trailer_pedir(const char *imdb, int serie, long tmdbId);
// Copies a valid id into `dst` only when the complete response belongs to the
// requested IMDb. The snapshot under the lock keeps home from combining n and the pointer
// of two generations during an A -> B -> A switch.
int         extras_hero_trailer_obter(const char *imdb, char *dst, unsigned cap);
#ifdef NUVIO_TRAILER_TEST
int         extras_hero_trailer_parse(const char *json, char *dst, unsigned cap);
#endif

// SERIES SCHEDULE — when the next episode airs, and the series' status.
//
// It comes from the SAME /tv/<id> body that already carried networks, "more like this" and the list
// of seasons: `status`, `next_episode_to_air` and `last_episode_to_air`
// have always been there and were being discarded. NO NEW NETWORK REQUEST on the
// title page — the same math as the movie's technical sheet, above.
//
// Empty when it has not arrived or when TMDB does not have the field, and then whoever draws
// OMITS the line. An ended series returns `status` with an empty date: that is the case in
// which the interface says "Série encerrada" (Series ended) instead of an invented date.
//
// These fields are also handed to agenda.c, which stores them per profile — the
// accessors here exist for the test and for whoever wants the raw data of the visit
// in progress.
const char *extras_agenda_status(void);       // "Returning Series", "Ended"
const char *extras_agenda_data(void);         // "2026-09-18"; "" = nao ha
const char *extras_agenda_data_ultimo(void);  // last episode that aired
const char *extras_agenda_nome_ep(void);
int         extras_agenda_temporada(void);
int         extras_agenda_episodio(void);

// Related titles, for the "Mais como este" tab.
int  extras_n_relacionados(void);
const char *extras_relacionado_titulo(int i);
const char *extras_relacionado_ano(int i);
const char *extras_relacionado_imdb(int i);
// Poster of the related title (URL). Comes from Trakt's `extended=images`, which returns the
// path without a scheme — the https is added here.
const char *extras_relacionado_poster(int i);

#endif
