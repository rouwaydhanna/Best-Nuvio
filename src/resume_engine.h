#ifndef NV_RESUME_ENGINE_H
#define NV_RESUME_ENGINE_H
#include "progress.h"
/* Inputs are snapshots. Metadata enriches an identity; it never selects it. */
enum { CW_ACCOUNT=0, CW_TRAKT=1, CW_SIMKL=2 };
typedef struct {
  ProgLog progress; int source2, following;
  int opened; /* set by cw_select: only seconds in, of a title already in the row */
} CwState;
/* Latest state for each exact content identity, then recent first.
 * Completed series are returned as seeds for explicit next-episode lookup.
 * A start of a few seconds never hides what was known about its title. */
int cw_select(CwState *inputs,int n,int *indices,int max);
int cw_state_visible(const CwState *input);
#endif
