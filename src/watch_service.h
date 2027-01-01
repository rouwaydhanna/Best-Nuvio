#ifndef BN_WATCH_SERVICE_H
#define BN_WATCH_SERVICE_H
#include "catalog.h"
/* Account/provider snapshots and display enrichment are independent of
 * discovery. Only pump() publishes to the UI, on the application thread. */
void cw_service_refresh(void);
void cw_service_pump(int canPublish);
void cw_service_reset(void);
int cw_service_ready(int profile,unsigned addonsVersion);
/* out == NULL returns the complete snapshot count, for exact allocation. */
int cw_service_snapshot(CatItem *out,int max);
int cw_service_remove(const char *id,int season,int episode);
/* Undo of the last cw_service_remove, for the same id: record and card come back. */
int cw_service_restore(const char *id);
/* A show was given up on (dropped.h): its card leaves, its record stays. And its undo. */
int cw_service_drop(const char *id);
void cw_service_undrop(const char *id);
int cw_service_build(CatItem *out,int max,unsigned char *localized);
#endif
