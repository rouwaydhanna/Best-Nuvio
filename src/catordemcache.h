// Local cache of the catalog order that comes from the account.
//
// The RPC is read-only on the native side: the TV receives the order from the web, but has no
// screen to send it back. Keeping the last accepted response is what makes the
// preference survive a package update or a boot without network.
#ifndef NV_CATORD_CACHE_H
#define NV_CATORD_CACHE_H

// Loads the profile's cache, if it exists and belongs to the given user.
// Returns 1 when a valid order changed the state of catordem.c.
int catordem_cache_carregar(int perfil, const char *usuario);

// Stores a remote response that catordem_ler() has just accepted.
// Returns 1 when the file was written.
int catordem_cache_gravar(int perfil, const char *usuario, const char *resposta);

// Removes the caches of all profiles. Called on sign-out so as not to leak the previous
// account's order to the next account on this device.
void catordem_cache_esquecer(void);

#endif
