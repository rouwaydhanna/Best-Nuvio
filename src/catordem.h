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
// whoever applies it (descoberta.c) puts the remote order first, ignoring what does not
// exist locally, and keeps the unknown locals at the END, in the order they already had.
#ifndef NV_CATORDEM_H
#define NV_CATORDEM_H

// 64 like PREF_MAX in descoberta.c: the home draws 16 rows (CAT_FIL_MAX) and
// the saved order may cite catalogs this device does not even have installed.
#define CATORD_MAX   64
#define CATORD_CHAVE 192

// Reads the RPC's raw response. Accepts `[{"settings_json":{...}}]`, the bare
// object, and both forms of the blob (modern with `items[]`, legacy with arrays of
// keys). Returns 1 when what was read CHANGES what was already applied — it is the
// only case where reassembling the home is worthwhile; a response equal to the previous
// round's must not cost a reassembly on every sync cycle.
//
// An empty response (no order and no hidden) does NOT tear down what was already there: an
// empty blob is "the person never configured it", not "the person erased everything".
int catordem_ler(const char *respostaJson);

int         catordem_tem_ordem(void);
int         catordem_n(void);
const char *catordem_chave(int i);        // "" fora da faixa
// An empty list saved by the account is a valid choice (zero catalogs).
int         catordem_tem_configuracao(void);
int         catordem_selecionada(const char *chave);
unsigned    catordem_revisao(void);

// 1 when the account turned this row off. Checks BOTH keys like the web:
// the short one (<addonId>_<tipo>_<catalogoId>) and the disable one, which carries the base
// URL and the catalog name.
int catordem_oculta(const char *chave, const char *chaveDesativar);

// THE RULE, in one place. Takes the local keys in the order they already had and
// writes to `saida` their INDICES in the final order: first the ones the remote
// knows, in the remote's order; then all the others, at the end, in the original
// order. Nothing is discarded — the returned count is always `nLocais`
// (capped by `max`), and a remote key that does not exist locally does not go in.
//
// Returns how many indices it wrote. With no remote order, it is the identity.
int catordem_unir(const char *const *locais, int nLocais, int *saida, int max);

// The blob's two booleans. `tem_*` answers whether the key EXISTED: absent is not
// `false`, it is "keep what is on the TV".
int catordem_tem_ocultar_nao_lancados(void);
int catordem_ocultar_nao_lancados(void);
int catordem_tem_ocultar_sublinhado(void);
int catordem_ocultar_sublinhado(void);

// Forgets the configuration read. Call on logout along with the rest: the home order
// belongs to whoever left.
void catordem_esquecer(void);

#endif
