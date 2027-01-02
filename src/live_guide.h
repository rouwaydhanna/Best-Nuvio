// WHAT IS ON, for the channels of Live TV: two days of it, from the public guide of each
// country that was kept (live_country_guide), from the guide the list names, or from a link of
// one's own.
//
// A guide of a country is some 15 MB of text with programs of hundreds of channels. It is read
// while it arrives, on a thread of low priority, and only what belongs to a channel of ours
// stays: 32 bytes a program and its title. The long texts go to a file and come back one at a
// time, when somebody looks at the program.
// A list of the whole world is some 80 guides, 150 MB to fetch. Whoever has no programs yet gets
// those that were read so far every few seconds.
#ifndef NV_LIVE_GUIDE_H
#define NV_LIVE_GUIDE_H
#include "live_store.h"
#include <time.h>

typedef struct {
  unsigned start, stop;                  // seconds since 1970
  unsigned title, text;                  // places: the titles in memory, the text in the file (0 = none)
  unsigned short year, episode;          // 0 = not said
  unsigned char season, kind;            // LK_*
  unsigned char pad[2];
} LiveProg;

void live_guide_start(void);
void live_guide_stop(void);
void live_guide_pump(void);              // once a frame, after live_store_pump
unsigned live_guide_serial(void);        // another number when there are other programs
int  live_guide_ready(void);             // the disk was read, or there is nothing on it
int  live_guide_busy(void);              // it is being fetched
// Their countries are read before the others: what is watched (the last channel, favorites).
void live_guide_first(const LiveKey *k, int n);
void live_guide_own(const char *url);    // a guide of one's own, "" = found by itself
int  live_guide_channels(void);          // how many of the channels have programs

// By the channel's index in live_list(). Main thread.
int  live_progs(int chan, const LiveProg **first);
int  live_prog_at(int chan, time_t t);   // index, -1: nothing known for that moment
const char *live_prog_title(const LiveProg *p);
int  live_prog_text(const LiveProg *p, char *dst, unsigned size);

// Without threads, for the tests: a whole guide file against a list. `country` -1 = any.
typedef struct LiveGuide LiveGuide;
LiveGuide *live_guide_read(const LiveList *l, const char *const *files, const int *country, int n, time_t now);
void live_guide_use(LiveGuide *g, const LiveList *l);
#endif
