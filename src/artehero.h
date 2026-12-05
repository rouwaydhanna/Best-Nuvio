// THE ART THAT TAKES UP THE SCREEN: which URL to ask for when the drawing is
// 1920 px.
//
// The catalog stores ONE background url per title, and it comes from what the
// source sent: Cinemeta delivers the metahub backdrop (1920x1080), TMDB
// delivers a path that discovery rewrites to w1280 (1280x720) because it is the
// right size for a CARD. Drawing w1280 at 1920 enlarges 1.5x, and that is what
// is seen as "pixelated art on the highlight" — the file is whole, it is just
// small for the place where it is being used.
//
// Here lives the policy of which url to ask for WHEN THE DRAWING IS FULL
// SCREEN. It is not a cache and downloads nothing: it receives the item and
// returns the best known url, in a static buffer of its own.
//
// WHY NOT FIX IT IN DISCOVERY: the same url feeds the row card, where 1280 is
// too big and `original` (3840) would be a waste of decode measured in hundreds
// of milliseconds. Whoever knows the drawing's size is whoever draws.
#ifndef NV_ARTEHERO_H
#define NV_ARTEHERO_H

#include "catalogo.h"
#include <stddef.h>

// Best BACKGROUND url for a full-screen drawing. Returns NULL when the item has
// no art at all. The pointer is static: use it before the next call.
// HOW TO KNOW THAT AN ART DOES NOT COME.
//
// The policy prefers the CHEAPEST url that reaches 1920 — and the cheapest does
// not always exist for that title. Without an answer to "did this one fail?",
// the only way out would be to always ask for the most expensive, which is what
// made the highlight download TMDB's 3840x2160 when the metahub already served
// 1920 at a quarter of the decode.
//
// It receives the function instead of including tex_cache.h on purpose: this
// way the module stays a url policy, testable without SDL or GL. With nobody
// registering anything, nothing failed — which is the right behavior for a test.
void artehero_definir_falhou(int (*falhou)(const char *caminho));

// IMAGE QUALITY: 0 low, 1 standard, 2 high (comes from the Settings screen).
// On low, the full-screen art is the url the catalog stores — without going up
// to the large version. It is the difference between downloading 3840 px and
// downloading 1280.
void artehero_qualidade(int nivel);

const char *artehero_url(const CatItem *item);

// BACKGROUND SOURCE (setting "Background do hero"). The numbers are the INDEX
// saved in ajustes.txt ("heroFundoLocalV2 N") — order is a contract.
#define ARTEHERO_AUTO     0
#define ARTEHERO_CATALOGO 1   // the `background` that the addon/Cinemeta sent
#define ARTEHERO_METAHUB  2   // images.metahub.space by IMDb id
#define ARTEHERO_TMDB     3   // TMDB backdrop (virtual by id when missing)
#define ARTEHERO_TRAKT    4   // fanart do Trakt (idem)
// Fontes adicionais:
#define ARTEHERO_APPLE    5   // Apple TV key art (trailer search)
#define ARTEHERO_ANIME    6   // Kitsu/AniList, only for anime
#define ARTEHERO_N_ESCOLHAS 7 // quantas aparecem em "Background do hero"
// INTERNAL, outside Settings: TMDB's OTHER backdrop (/images, textless, which
// is not the default). It is what "TMDB" becomes with "Destaque com outra arte"
// (Highlight with other art) on — measured on 23/09, TMDB's default and Trakt's
// fanart are usually the SAME photo as the metahub background (the Cinemeta
// card), just re-encoded.
#define ARTEHERO_TMDB_OUTRO 8

// "Are these two urls the SAME image?" beyond the path comparison —
// main registers arte_mesma_imagem (downloaded bytes, artereserva.h). Without a
// registration, only the path counts (the test runs that way).
void artehero_definir_igual(int (*igual)(const char *a, const char *b));
// The real url of an already resolved virtual one, without network
// (arte_fonte_resolvida).
void artehero_definir_resolvida(int (*f)(const char *url, char *saida, size_t tam));

// FULL-SCREEN background of the requested source, or NULL when the item cannot
// have that source (no IMDb id and no url of its own). TMDB/Trakt with no url on
// the item return a virtual url (artereserva.h). `fonte` 0 = artehero_url().
const char *artehero_url_fonte(const CatItem *item, int fonte);

// THE CARD'S AND THE HIGHLIGHT'S RULE (settings "Background do hero" and
// "Destaque com outra arte", 22/09):
//
//   Other art OFF (default, the 19/09 request): the lying-down card, highlight
//   and detail show THE SAME PHOTO — the chosen source's, or the catalog's on
//   Automatic. The highlight asks for the large size of the same photo, the card
//   for its own; on standard quality it is the same file (zero new downloads).
//
//   Other art ON: the card keeps the CATALOG art; highlight and detail use the
//   chosen source (TMDB becomes TMDB's OTHER backdrop). If it is Automatic,
//   does not exist for the title, already failed or is the same photo as the
//   card (same path or same bytes), the first OTHER photo applies in the order
//   Apple TV, TMDB other, anime, TMDB, IMDb/Metahub, catalog. With none, the
//   card's.
//
// The upright poster does not change: the choice is for BACKGROUND, and the
// portrait has no counterpart in the background sources. A url that already
// failed (tex_falhou) is never returned when another exists — the drawing does
// not get stuck on a 404.
const char *artehero_url_card_fonte(const CatItem *item, int fonte, int diferente);
const char *artehero_url_destaque(const CatItem *item, int fonte, int diferente);

// The url that the item stores, with no policy — for whoever draws small.
const char *artehero_url_card(const CatItem *item);

// THE STILL OF THE EPISODE IN PROGRESS, at full-screen size, or NULL.
//
// Owner's request: "when it is the episode, put the episode's photo". A series
// "Continue watching" item is an EPISODE — and showing the series' generic art
// on the highlight wastes the only image that says where the person stopped.
//
// The url is deterministic and costs no query: the metahub answers by
// id+season+episode and redirects to TMDB. MEASURED on 17/09 with curl on the
// same series: `.../w780.jpg` arrives at 780x439, `.../w1280.jpg` at 1280x720
// and `.../original.jpg` at 1920x1080 — which is why the full-screen one asks
// for `original`.
//
// NOT EVERY EPISODE HAS A STILL: the TV's log already showed 404 for some.
// Whoever draws checks with tex_falhou() and falls back to the title's art;
// here only the url of whoever has an IMDb id and a known episode is built.
const char *artehero_url_episodio(const CatItem *item);

// THE TITLE'S LOGO at the drawing's size. Returns the received url when it is
// not TMDB's (metahub and package files pass through intact). The `original`
// that Cinemeta sends is 4127 px wide for a 1000 drawing — the measurement is
// in the .c.
const char *artehero_url_logo(const char *logo);
// The same, knowing the width the logo will be drawn at (layout px): picks the
// smallest TMDB size that covers the drawing. 0 = as above.
const char *artehero_url_logo_larg(const char *logo, float larg);

// Visual selection of the session: detail/player and Home share the first
// canonical URL of the same IMDb/type. Another identity never inherits this
// snapshot. With no logo at open, the first logo to arrive may fill it.
void artehero_logo_sessao_iniciar(const CatItem *item);
const char *artehero_logo_sessao(const CatItem *item);
// Registers the hero logo that the Home is actually drawing. Neighboring cards
// do not call this function and therefore do not replace the selection.
const char *artehero_logo_sessao_observar(const CatItem *item);
// Uses the snapshot when it belongs to the item; outside of it, keeps the
// card's drawing-width policy.
const char *artehero_logo_sessao_larg(const CatItem *item, float larg);

// THE HAND-PICKED ART (#142, arteescolha.h) WINS OVER ALL THE POLICY ABOVE.
//
// Registered by main like the others (definir_falhou, definir_igual): this way
// this module stays free of any disk dependency, and its test keeps compiling
// on its own. Both functions receive the item's id (imdb, with or without
// episode) and return the chosen url or NULL (Automatic).
//
// WHERE IT APPLIES: artehero_url and artehero_url_destaque (home highlight, full
// screen, detail, player, Continue watching — the episode's still loses to it,
// see arte_hero_do_item in home.c) and the session logos (hero, open card,
// detail, player). THE LYING-DOWN CARD DOES NOT CHANGE: the choice is for full
// screen, and the card keeps the file the row already downloaded.
//
// A choice that already failed (tex_falhou) does not trap the screen on a 404:
// it yields NULL, and the automatic policy comes back, without erasing the
// choice from disk.
void artehero_definir_escolha(const char *(*fundo)(const char *id),
                              const char *(*logo)(const char *id));
// The background chosen for this item at full-screen size, or NULL.
const char *artehero_url_escolhida(const CatItem *item);
// A stored background url, at full-screen size (TMDB by quality).
const char *artehero_url_escolha_grande(const char *u);
// The chosen logo, already at artehero_url_logo's size, or NULL.
const char *artehero_logo_escolhido(const CatItem *item);
// The choice screen needs to see the AUTOMATIC of a title that already has a
// choice (the "Automatico" thumbnail): between suspender(1) and suspender(0)
// the functions above return NULL.
void artehero_escolha_suspender(int sim);
// The key under which this item's choice is stored: the imdb (with episode,
// which arteescolha cuts) or, without it, "tmdb:m<id>"/"tmdb:t<id>". "" = no
// key.
void artehero_id_escolha(const CatItem *item, char *dst, size_t n);

#endif
