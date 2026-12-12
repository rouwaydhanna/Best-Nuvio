// THE PROFILE PICKER SCREEN'S BACKGROUND ART, coming from the catalog (issue #90).
//
// The profile screen already had an art layer, but it is SOMETHING ELSE: it
// comes from the account's `profile_background_url` (`profiles.h:bgUrl`). Most
// accounts don't have that field, and for them the screen is plain black —
// which is literally the issue's complaint. This module is the SECOND source:
// given the catalog that is already in memory when the screen opens, it returns
// a stable list of art URLs.
//
// IT DOES NO NETWORK AND DOESN'T TOUCH DISK. The profile screen opens in the
// app's first second, competing with sync_start() and with the manifests; the
// rule here is to use only what `cat_read_cache` has already put in memory (the
// order is documented in catalog.c: home_start runs inside app_start,
// before SCREEN_CHOICE_PROFILE). Empty catalog = empty list = the screen stays as
// it was.
//
// IT DUPLICATES home.c's draw (heroBuildSet) on purpose. Extracting the
// function to here would be right, but `src/home.c` is being edited in parallel
// and the extraction would be a guaranteed conflict. Unification is left for a
// commit of its own, when that file stabilizes.
#ifndef NV_PS_BG_H
#define NV_PS_BG_H

// Ten, the same HOME_HERO_LIST as the home: it is how much different art a
// profile-picker session can show before someone presses OK.
#define PS_BG_MAX 10

// Builds the list if it doesn't exist yet, or if the catalog/the source
// changed. `fonte` has the same semantics as `row_hero_source()`:
//   ""   the first ones of the catalog
//   "*"  a draw from the catalog
//   ...  the key (`CatRow.chave`) of a row
// `semente` is used only in the draw; 0 = the list comes out in catalog order,
// which makes the module deterministic for tests.
void ps_bg_ensure(const char *source2, unsigned seed);

// Quantas artes a lista tem (0..PS_BG_MAX).
int ps_bg_n(void);

// Full-screen art URL at position `pos`, or NULL out of range / without art.
// The buffer is this module's own and survives the next artehero_* call.
const char *ps_bg_url(int pos);

// Catalog index at position `pos`, or -1. For whoever wants the title.
int ps_bg_index(int pos);

// WHICH POSITION THE ROTATION SHOWS at instant `nowMs`, having started at
// `startMs` with a step of `intervalMs`. PURE function and exported on
// purpose: it is the only way to test the rotation without GL and without a TV.
// Returns 0 when `n` <= 0 or the interval is invalid.
int ps_bg_pos_no_time(unsigned nowMs, unsigned startMs,
                         unsigned intervalMs, int n);

// Forgets the list (the screen calls it on start; the next garantir rebuilds).
void ps_bg_clear(void);

#endif
