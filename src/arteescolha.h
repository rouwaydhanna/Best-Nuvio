// THE ART THE PERSON PICKED BY HAND, per title and per profile (#142).
//
// WHY IT EXISTS: the automatic policy (artehero.h) is right almost always, but
// "almost" has a face: TMDB's default backdrop with the movie's giant name
// behind our logo, the dark photo that kills the live Color, the Polish logo
// that TMDB marked as language-less. No rule fixes the taste of whoever is on
// the couch — the "Trocar arte" (Change art) screen on the title page
// (trocaarte.h) lets the person point at the photo and the logo, and this
// module REMEMBERS the choice.
//
// WHAT IT STORES: title id -> background url and logo url, each optional. An
// empty url = "Automatico" (the usual rule). A title with both empty leaves the
// table.
//
// THE KEY IS THE TITLE, NOT THE EPISODE: "tt0903747:2:3" becomes "tt0903747" —
// the chosen background applies to the whole series, including the Continue
// watching highlight (which is an episode). Anime addon ids ("kitsu:7442:3")
// cut at the SECOND ':' for the same reason.
//
// ONE FILE PER PROFILE (arte-escolhida-p<N>.txt), like fontepref-p<N>.txt and
// fileirasui-p<N>.txt: the photo the parent chose is not the child's. Deleted
// on logout (sync_esquecer_usuario), together with saved items and the
// remembered source.
//
// COST PER FRAME: the home asks per drawn title, several times per frame
// (artehero_url_destaque, the card's logo). An empty table returns on the
// first line; with choices, an FNV hash and a strcmp — never a sweep.
// No SDL and no network: only dados.h, so the test compiles on its own.
#ifndef NV_ARTEESCOLHA_H
#define NV_ARTEESCOLHA_H
#include <stddef.h>

// Table ceiling. 160 titles x ~800 bytes = ~128 KB static — Samsung has
// already hit the WASM's 256 MiB heap, and nobody hand-picks art for 160
// titles. When full, the new choice takes the place of the OLDEST.
#define ARTEESC_MAX 160
// A url fits with room to spare: TMDB ~70, Apple virtual with encoded title
// ~250.
#define ARTEESC_URL 384

// Reads the current profile's file (once; the queries call it by themselves).
void arteesc_iniciar(void);
// Profile switch: drops the table; the new profile's file is read on the next
// query. Same shape as fontepref_definir_perfil.
void arteesc_definir_perfil(int perfil);
// Deletes the file of ALL profiles and empties the table (logout).
void arteesc_esquecer(void);

// "tt123:2:4" -> "tt123"; "kitsu:7442:3" -> "kitsu:7442". `dst` empty when the
// id does not work as a key.
void arteesc_chave(const char *id, char *dst, size_t n);

// This title's choice, or NULL when it is Automatic. `id` may come with an
// episode. The pointer is valid until the next write to the table.
const char *arteesc_fundo(const char *id);
const char *arteesc_logo(const char *id);

// Saves the choice and the file. `url` NULL or "" = back to Automatic.
// Returns 1 when the table changed.
int arteesc_definir_fundo(const char *id, const char *url);
int arteesc_definir_logo(const char *id, const char *url);

int arteesc_n(void);

#endif
