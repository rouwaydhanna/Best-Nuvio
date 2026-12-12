#ifndef NV_SYNC_PROGRESS_H
#define NV_SYNC_PROGRESS_H
#include "watched_ep.h"
/* Profile-captured RPC transport. Pull publishes a snapshot for the UI thread;
 * push acknowledges precisely the revisions sent, including durable deletes. */
int sync_progress_pull(void);
int sync_progress_push(void);
int sync_progress_apply(int *matched);
int sync_progress_pulled(void);
int sync_progress_remove(const char *key2);
void sync_progress_forget(void);
int syncep_push(const char *imdb,const char *kind,const WatchedPair *pairs,int count,int watched);
int sync_watched_title(const char *imdb,const char *kind,int watched);
#endif
