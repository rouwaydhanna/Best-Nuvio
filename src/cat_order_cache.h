// Local cache of the catalog order that comes from the account.
//
// The RPC is read-only on the native side: the TV receives the order from the web, but has no
// screen to send it back. Keeping the last accepted response is what makes the
// preference survive a package update or a boot without network.
#ifndef NV_CAT_ORDER_CACHE_H
#define NV_CAT_ORDER_CACHE_H

// Loads the profile's cache, if it exists and belongs to the given user.
// Returns 1 when a valid order changed the state of cat_order.c.
int cat_order_cache_load(int profile, const char *user);

// Stores a remote response that cat_order_read() has just accepted.
// Returns 1 when the file was written.
int cat_order_cache_write(int profile, const char *user, const char *reply);

// Removes the caches of all profiles. Called on sign-out so as not to leak the previous
// account's order to the next account on this device.
void cat_order_cache_forget(void);

#endif
