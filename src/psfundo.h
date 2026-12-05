// THE PROFILE PICKER SCREEN'S BACKGROUND ART, coming from the catalog (issue #90).
//
// The profile screen already had an art layer, but it is SOMETHING ELSE: it
// comes from the account's `profile_background_url` (`perfis.h:fundoUrl`). Most
// accounts don't have that field, and for them the screen is plain black —
// which is literally the issue's complaint. This module is the SECOND source:
// given the catalog that is already in memory when the screen opens, it returns
// a stable list of art URLs.
//
// IT DOES NO NETWORK AND DOESN'T TOUCH DISK. The profile screen opens in the
// app's first second, competing with sync_iniciar() and with the manifests; the
// rule here is to use only what `cat_ler_cache` has already put in memory (the
// order is documented in catalogo.c: home_iniciar runs inside app_iniciar,
// before TELA_ESCOLHA_PERFIL). Empty catalog = empty list = the screen stays as
// it was.
//
// IT DUPLICATES home.c's draw (heroMontarSet) on purpose. Extracting the
// function to here would be right, but `src/home.c` is being edited in parallel
// and the extraction would be a guaranteed conflict. Unification is left for a
// commit of its own, when that file stabilizes.
#ifndef NV_PSFUNDO_H
#define NV_PSFUNDO_H

// Ten, the same HOME_HERO_LISTA as the home: it is how much different art a
// profile-picker session can show before someone presses OK.
#define PSFUNDO_MAX 10

// Builds the list if it doesn't exist yet, or if the catalog/the source
// changed. `fonte` has the same semantics as `fil_hero_fonte()`:
//   ""   the first ones of the catalog
//   "*"  a draw from the catalog
//   ...  the key (`CatFileira.chave`) of a row
// `semente` is used only in the draw; 0 = the list comes out in catalog order,
// which makes the module deterministic for tests.
void psfundo_garantir(const char *fonte, unsigned semente);

// Quantas artes a lista tem (0..PSFUNDO_MAX).
int psfundo_n(void);

// Full-screen art URL at position `pos`, or NULL out of range / without art.
// The buffer is this module's own and survives the next artehero_* call.
const char *psfundo_url(int pos);

// Catalog index at position `pos`, or -1. For whoever wants the title.
int psfundo_indice(int pos);

// WHICH POSITION THE ROTATION SHOWS at instant `agoraMs`, having started at
// `inicioMs` with a step of `intervaloMs`. PURE function and exported on
// purpose: it is the only way to test the rotation without GL and without a TV.
// Returns 0 when `n` <= 0 or the interval is invalid.
int psfundo_pos_no_tempo(unsigned agoraMs, unsigned inicioMs,
                         unsigned intervaloMs, int n);

// Forgets the list (the screen calls it on start; the next garantir rebuilds).
void psfundo_limpar(void);

#endif
