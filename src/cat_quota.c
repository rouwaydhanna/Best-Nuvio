// Rule of the per-addon catalog quota. See cat_quota.h.
#include "cat_quota.h"
#include <stdlib.h>
#include <string.h>

static int smaller(const QuotaPrio *pr, int a, int b) {
  if (pr[a].level != pr[b].level) return pr[a].level < pr[b].level;
  if (pr[a].pos != pr[b].pos) return pr[a].pos < pr[b].pos;
  return a < b;
}

int quota_choose(const QuotaPrio *pr, int n, int max, char *chosen) {
  int *ord, i, j, promoted = 0;
  if (!pr || !chosen || n < 1) return 0;
  if (max < 0) max = 0;
  if (n <= max) { memset(chosen, 1, (size_t)n); return 0; }
  memset(chosen, 0, (size_t)n);
  ord = (int *)malloc(sizeof(int) * (size_t)n);
  if (!ord) {
    // No memory to sort: the old rule, the first ones in the manifest.
    memset(chosen, 1, (size_t)max);
    return 0;
  }
  // Insertion over INDICES: in the worst case (Xperience, ~600 catalogs) it is
  // ~90 thousand integer comparisons, once per discovery round.
  for (i = 0; i < n; i++) {
    for (j = i - 1; j >= 0 && smaller(pr, i, ord[j]); j--) ord[j + 1] = ord[j];
    ord[j + 1] = i;
  }
  for (i = 0; i < max; i++) chosen[ord[i]] = 1;
  free(ord);
  for (i = max; i < n; i++) if (chosen[i]) promoted++;
  return promoted;
}

int quota_slot_guaranteed(int *order, int nOrder, const int *addonOf,
                        const char *off, const QuotaAddon *ad, int nAd,
                        int window, int orderOwn,
                        int *slotAddon, int *slotCand, int maxSlots) {
  int i, given = 0;
  if (!order || !addonOf || !off || !ad || orderOwn) return 0;
  if (window > nOrder) window = nOrder;
  for (i = 0; i < nAd && window > 1; i++) {
    int q, target = -1, yield = -1;
    if (!ad[i].active || !ad[i].new_one) continue;
    for (q = 0; q < window; q++) if (addonOf[order[q]] == i) break;
    if (q < window) continue;                   // already has a slot
    for (q = window; q < nOrder; q++)
      if (addonOf[order[q]] == i && !off[order[q]]) { target = q; break; }
    if (target < 0) continue;                     // nothing of it that can go in
    // Gives up the LAST position in the window whose addon already appears before it: whoever
    // loses is the second row of whoever has two, never someone's only one.
    { int r, s;
      for (r = window - 1; r > 0 && yield < 0; r--) {
        int ar = addonOf[order[r]];
        if (ar < 0) continue;
        for (s = 0; s < r; s++) if (addonOf[order[s]] == ar) { yield = r; break; }
      } }
    if (yield < 0) continue;                    // ninguem tem duas
    { int mov = order[target], w;
      for (w = target; w > yield; w--) order[w] = order[w - 1];
      order[yield] = mov;
      if (given < maxSlots) {
        if (slotAddon) slotAddon[given] = i;
        if (slotCand) slotCand[given] = mov;
      } }
    given++;
  }
  return given;
}
