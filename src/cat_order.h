// The order of the home rows, as the person left it in the web app.
//
// The app already called `sync_pull_home_catalog_settings` and only COUNTED the
// response: whoever organized the home on the phone saw the TV ignore everything. Here the response
// becomes an ordered list of keys and a set of disabled keys, which
// discovery consumes at the same point where it already applied art/fileiras.txt.
//
// READ-ONLY, on purpose. The native reorder screen keeps
// local choices; pushing back would send the list the device managed to build — which is
// smaller than the real one whenever an addon is slow to respond — and would wipe the
// person's configuration on the other devices. The lock is in PLANO-CONTA-SYNC.md.
//
// THE RULE THAT MUST NOT BE FORGOTTEN: union, not replacement. The remote only
// knows the catalogs that existed when it was saved; applying the raw order
// ERASES the ones that appeared later. Measured on the OLED65C9 as
// `{"localItems":54,"remoteItems":43}` on every startup — 54 never equaled 43,
// the home was rewritten and reinvalidated on every boot and never converged. So
// whoever applies it (discovery.c) puts the remote order first, ignoring what does not
// exist locally, and keeps the unknown locals at the END, in the order they already had.
#ifndef NV_CAT_ORDER_H
#define NV_CAT_ORDER_H

// 64 like PREF_MAX in discovery.c: the home draws 16 rows (CAT_ROW_MAX) and
// the saved order may cite catalogs this device does not even have installed.
#define CAT_ORDER_MAX   64
#define CAT_ORDER_KEY 192

// Reads the RPC's raw response. Accepts `[{"settings_json":{...}}]`, the bare
// object, and both forms of the blob (modern with `items[]`, legacy with arrays of
// keys). Returns 1 when what was read CHANGES what was already applied — it is the
// only case where reassembling the home is worthwhile; a response equal to the previous
// round's must not cost a reassembly on every sync cycle.
//
// An empty response (no order and no hidden) does NOT tear down what was already there: an
// empty blob is "the person never configured it", not "the person erased everything".
int cat_order_read(const char *replyJson);

int         cat_order_has_order(void);
int         cat_order_n(void);
const char *cat_order_key(int i);        // "" fora da faixa
// An empty list saved by the account is a valid choice (zero catalogs).
int         cat_order_has_config(void);
int         cat_order_selected(const char *key2);
unsigned    cat_order_revision(void);

// 1 when the account turned this row off. Checks BOTH keys like the web:
// the short one (<addonId>_<tipo>_<catalogoId>) and the disable one, which carries the base
// URL and the catalog name.
int cat_order_hidden(const char *key2, const char *keyDisable);

// THE RULE, in one place. Takes the local keys in the order they already had and
// writes to `saida` their INDICES in the final order: first the ones the remote
// knows, in the remote's order; then all the others, at the end, in the original
// order. Nothing is discarded — the returned count is always `nLocal`
// (capped by `max`), and a remote key that does not exist locally does not go in.
//
// Returns how many indices it wrote. With no remote order, it is the identity.
int cat_order_merge(const char *const *local, int nLocal, int *out2, int max);

// The blob's two booleans. `tem_*` answers whether the key EXISTED: absent is not
// `false`, it is "keep what is on the TV".
int cat_order_has_hide_not_released(void);
int cat_order_hide_not_released(void);
int cat_order_has_hide_underline(void);
int cat_order_hide_underline(void);

// Forgets the configuration read. Call on logout along with the rest: the home order
// belongs to whoever left.
void cat_order_forget(void);

#endif
