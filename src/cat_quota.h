// WHICH CATALOGS OF AN ADDON THE QUOTA READS (issue #126).
//
// The per-addon quota in discovery.c lets each addon declare up to N catalogs.
// Until 1.4.5 the N were the FIRST ones in the manifest, and the reporter's Ultra MAX
// declares 174 with a quota of 32: the catalog the person wanted was among the 142
// cut, and nothing they did on the TV or the account brought it back.
//
// Here lives only the RULE, pure (no network, no rows.c, no cat_order.c), so it can
// be tested alone in tests/cat_quota.sh. Whoever knows each catalog's level
// is discovery.c (prioCatalog); whoever decides which ones get in is this function.
#ifndef NV_CAT_QUOTA_H
#define NV_CAT_QUOTA_H

// Priority level of a catalog, from strongest to weakest. It is the
// same precedence with which the home is assembled (sortCandidates).
enum {
  QUOTA_CHOSEN_TV = 0,   // on and on the home by the choice made ON THE TV
  QUOTA_ORDER_ACCOUNT,        // in the account's catalog order, at its position
  QUOTA_ORDER_LOCAL,        // in the order of the old fileiras.txt
  QUOTA_MANIFEST,          // no choice: the manifest order
  QUOTA_OFF           // off in some of the choices: it only gets the leftovers
};

typedef struct {
  int level;   // COTA_*
  int pos;     // position within the level (the choice's); 0 when there is none
} QuotaPrio;

// Marks in `escolhido[i]` (1/0) the `max` catalogs that the quota reads, out of the `n`
// ELIGIBLE ones in manifest order. A tie in level and position keeps the manifest
// order. With n <= max it marks all. Returns how many of the marked are
// beyond the manifest's `max` position — the ones the old rule would have cut.
int quota_choose(const QuotaPrio *pr, int n, int max, char *chosen);

// A GUARANTEED SLOT ON THE HOME FOR THE NEW ADDON (#37), and ONLY for it.
//
// The #37 rule was "an addon with zero rows in the window takes the slot of the
// second row of whoever has two". It held for ANY addon, and on the owner's C9 (24/09)
// it pulled into positions 11-13 rows of Pluto TV, Minha TV, FrostView and
// Fenix TV — addons OFF on the account — and of Meu Futebol, which he had
// removed from the home on the TV, over an order of his own. The report: "my order
// is not followed; I remove the rows and they come back".
//
// The owner's decision, and the rule here:
//   - with an OWN ORDER (the person moved something on the TV) there is no guaranteed
//     slot at all: their order wins entirely;
//   - without one, only the NEW addon gets a slot: on in the account, which this profile
//     has never seen on this TV and about which the person has decided nothing (none
//     of its rows turned off, on the TV or in the account). Whoever decides `novo` is the
//     caller (discovery.c, with rows.c and cat_order.c);
//   - the row that gets in is never a disabled one.
//
// `ordem` are the `nOrder` candidates (indices) in the final order; `addonOf[c]` is the
// addon of candidate c (-1 without an addon) and `desligado[c]` says whether it is out
// by choice. `janela` is how many positions the home asks for. It edits `ordem` in
// place and writes, for the log, the addon and the candidate of each slot given in
// `slotAddon`/`slotCand` (up to `maxSlots`; may be NULL). Returns how many.
typedef struct { int active, new_one; } QuotaAddon;
int quota_slot_guaranteed(int *order, int nOrder, const int *addonOf,
                        const char *off, const QuotaAddon *ad, int nAd,
                        int window, int orderOwn,
                        int *slotAddon, int *slotCand, int maxSlots);

#endif
