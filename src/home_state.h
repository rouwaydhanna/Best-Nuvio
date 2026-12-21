#ifndef NV_HOME_STATE_H
#define NV_HOME_STATE_H

#include "catalog.h"

// Structural state of the Home, separate from the body of items. The file is
// private to the user/profile/language/local configuration and serves as a
// guard against a partial response erasing the persisted structure.
void home_state_start(void);

// THE PARTS OF THE CONTEXT, separated by what each one invalidates (see the
// comment on hashSettings in home_state.c). `identidade` goes in whole (owner,
// profile, language) so the comparison doesn't depend on a hash; the rest is a hash.
typedef struct {
  char identity[448];
  int profile;
  unsigned addons;       // bases and on/off: WHAT is fetched
  unsigned settings;      // limit, CW style, highlight source...
  unsigned rows;     // escolhas de rows.c (oculta/forma/tamanho/ordem)
  unsigned orderAccount;   // account's catordem
  unsigned collections;     // folders and sources of the collections
} HomeContext;

#define HOME_STATE_CHANGED_IDENTITY   0x01
#define HOME_STATE_CHANGED_ADDONS       0x02
#define HOME_STATE_CHANGED_SETTINGS      0x04
#define HOME_STATE_CHANGED_ROWS     0x08
#define HOME_STATE_CHANGED_ORDER_ACCOUNT  0x10
#define HOME_STATE_CHANGED_COLLECTIONS     0x20
// Changed WHAT was fetched: the in-flight assembly's data is no longer usable.
#define HOME_STATE_CHANGED_SOURCE (HOME_STATE_CHANGED_IDENTITY | HOME_STATE_CHANGED_ADDONS)
// Changed only HOW what was fetched is arranged: publishes and reassembles without the network.
#define HOME_STATE_CHANGED_STRUCT (HOME_STATE_CHANGED_SETTINGS | HOME_STATE_CHANGED_ROWS | \
                                    HOME_STATE_CHANGED_ORDER_ACCOUNT | HOME_STATE_CHANGED_COLLECTIONS)

void home_state_context(HomeContext *c);
// HOMEESTADO_MUDOU_* bits of what differs between `antes` and `agora`.
int home_state_changes(const HomeContext *before, const HomeContext *now);
// "collections+rows", for the log. Returns `buf`.
const char *home_state_changes_text(int changes, char *buf, unsigned size);

unsigned home_state_gen(void);
int home_state_context_valid(void);
int home_state_has_row(const char *key2);
int home_state_order_row(const char *key2);
int home_state_amount_rows(void);
void home_state_save(const CatRow *rows_, int n);
/* Generation-scoped variants for asynchronous discovery publishers. */
int home_state_save_if_gen(const CatRow *rows_, int n, unsigned gen);
int home_state_identity_gen(unsigned gen, char *owner, unsigned sizeOwner,
                                  int *profile);
void home_state_forget(void);

#endif
