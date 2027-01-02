// WHICH CHANNELS OF A LIST TO KEEP, while somebody is choosing: countries (or the list's own
// groups), kinds, the channels that run one show all day, and single ones. The TV (live_add.c)
// and the page on the phone (live_pick.html) work on this one state, so that either can go on
// where the other stopped. No drawing and no network: tests/live_pick.c.
#ifndef NV_LIVE_PICK_H
#define NV_LIVE_PICK_H
#include "live_store.h"
#include <stddef.h>

// Takes what the store has counted (SCAN_READY). `fresh`: the list is new, so what is likely
// wanted is ticked: the country that most of it is from, or else that of `region`, without the
// one-show channels.
int  live_pick_start(const char *region, int fresh);
void live_pick_stop(void);
int  live_pick_keep(void);               // hands it to the store; how many channels stay

int  live_pick_n(void);                  // would stay now
int  live_pick_all(void);                // in the whole list
int  live_pick_copies(void);

int  live_pick_groups(void);             // how many; ticked ones first, as they were at the start
const ScanGroup *live_pick_group(int i); // `n` is what ticking it brings with the other choices as they are
int  live_pick_groups_on(void);
void live_pick_group_turn(int i);
void live_pick_groups_all(int on);

int  live_pick_kinds(void);              // the kinds that are in this list
int  live_pick_kind(int i);              // LT_*
int  live_pick_kind_n(int t);
int  live_pick_kind_on(int t);
int  live_pick_kinds_on(void);
void live_pick_kind_turn(int t);
void live_pick_kinds_all(int on);

int  live_pick_once_n(void);             // how many one-show channels the other choices leave
int  live_pick_once_out(void);           // they stay away
void live_pick_once_turn(void);

// For the phone. `id` tells this choice from the one before.
char *live_pick_json(const char *host, int id, size_t *n);
enum { PICK_NOT = 0, PICK_SET, PICK_DONE, PICK_RESUME };
int  live_pick_post(const char *body, int id);
#endif
