// Profile of a cast PERSON and their filmography.
//
// It's the web app's `openCastDetail` (metaDetailsScreen.js:6165), which opens the screen
// castDetailScreen with TMDB's /person/<id>?append_to_response=combined_credits.
// The port showed the cast and stopped there: clicking a face led
// nowhere.
#ifndef NV_PESSOA_H
#define NV_PESSOA_H

#define PES_MAX 24

// Requests the profile of `tmdbId`. Doesn't block. Repeating with the same id doesn't redo it.
void pessoa_pedir(long tmdbId, const char *nomeConhecido, const char *foto);

// 1 when there is already something to draw.
int  pessoa_pronta(void);
// 1 ready, 0 still loading, -1 the lookup failed (asking again retries).
int  pessoa_estado(void);
// Tests and preview: reads a TMDB /person?append_to_response=combined_credits
// reply as if it had come from the network. Returns the credits kept.
int  pessoa_definir_json(long tmdbId, const char *nomeConhecido, const char *json);
// 1 when a credit's character is the person themself ("Self", "Herself - Guest").
int  pessoa_papel_eh_si_mesmo(const char *papel);
const char *pessoa_nome(void);
const char *pessoa_foto(void);
const char *pessoa_bio(void);
// "Atuacao", "Direcao"... TMDB's known_for_department, translated.
const char *pessoa_area(void);

// Filmography, already sorted by popularity (the same order as the web).
int  pessoa_n_creditos(void);
const char *pessoa_credito_titulo(int i);
const char *pessoa_credito_papel(int i);
const char *pessoa_credito_ano(int i);
const char *pessoa_credito_poster(int i);
// The title's IMDb id, when TMDB provides it; empty when not. Without it there is no
// way to open the title page, so the card stays as information only.
const char *pessoa_credito_imdb(int i);
// The title's id on TMDB and "movie"/"tv". The combined_credits credit does NOT bring
// imdb_id; it's by these two that one gets to the id Cinemeta understands.
long pessoa_credito_tmdb(int i);
const char *pessoa_credito_tipo(int i);

#endif
