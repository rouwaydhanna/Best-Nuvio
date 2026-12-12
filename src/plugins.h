#ifndef NV_PLUGINS_H
#define NV_PLUGINS_H
#include "streams.h"

#define PLUGIN_REPO_MAX 32
typedef struct { char name_str[96], url[768], kind[40]; int active; } PluginRepo;

void plugins_set_list(const PluginRepo *list, int n);
void plugins_forget(void);
int plugins_n(void);
int plugins_active(void);
unsigned plugins_version(void);
int plugins_copy_list(PluginRepo *dest, int capacity);
int plugins_global_active(void);
int plugins_grouped(void);
void plugins_set_global(int active);
void plugins_set_grouping(int grouped);
// Repositories added on this TV are stored per account and profile; a disabled
// remote line can be re-enabled locally after an explicit choice.
void plugins_local_profile(const char *owner, int profile);
int plugins_add_local(const char *url);
int plugins_remove_local(const char *url);
int plugins_eh_local(const char *url);
// Queries the account's JS providers in the local webOS executor. The call
// blocks and belongs only to the source search thread.
int plugins_query(const char *imdb, const char *kind, Stream **out2);

#endif
