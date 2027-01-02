// THE CHANNELS of Live TV: where they come from, and the list made out of them.
//
// A SOURCE is what the person added (live_paste.h). What it answers is kept on the disk as it
// came (live-list-<id>.txt, one line a stream), so opening Live TV never waits for the net.
// The LIST is made from those files by a thread and handed over whole: once it is out nothing
// in it changes, so drawing reads it without a lock. 20,000 streams take some 5 MB.
//
// Copies of a channel in other qualities are one channel with several streams, the best first.
// Nothing here runs, and nothing is in memory, while Live TV is off.
#ifndef NV_LIVE_STORE_H
#define NV_LIVE_STORE_H
#include "live_paste.h"
#include "live_names.h"

typedef unsigned long long LiveKey;      // a channel, the same in every list and on every day
typedef struct {
  LiveKey key;
  unsigned name, plain, logo, gid;       // places in LiveList.text (plain: for the search)
  unsigned hint;                         // the address of its first stream: Pluto's guide knows it
  int   stream, nStreams;                // the best one, and how many
  short group;                           // in LiveList.group
  unsigned char kind;                    // LK_* of the channel itself
  unsigned char tone;                    // which of the colors is its own
  unsigned char topic, once;             // LT_*, and whether it runs one show all day
  short from;                            // the source that named it
} LiveChan;
typedef struct { unsigned url, agent, referer; int next; short source; signed char quality; } LiveStream;
typedef struct { char key[72], name[72]; int country, n; } LiveGroup;   // country -1: the list's own word
typedef struct LiveList {
  char *text; LiveChan *chan; LiveStream *stream; LiveGroup *group;
  int n, nStreams, nGroups, held;        // held: who still reads it, see live_list_hold
} LiveList;
#define LIVE_TEXT(l, at) ((l)->text + (at))

// What a person takes out of the groups they keep: whole kinds, the channels that run one show
// all day, and single ones. `in` are single channels that come although the rest says no.
typedef struct {
  unsigned topics;                       // a bit for each LT_* that stays away
  int once;                              // 1 = the one-show channels stay away
  LiveKey *in, *out;                     // sorted
  int nIn, nOut;
} LiveFilter;
void  live_filter_read(const char *but, LiveFilter *f);     // from LiveSource.but
char *live_filter_write(const LiveFilter *f);               // NULL = it lets everything through
void  live_filter_free(LiveFilter *f);
void  live_filter_sort(LiveFilter *f);
int   live_filter_takes(const LiveFilter *f, int group, LiveKey k, int topic, int once);   // group: it is wanted

#define LIVE_SOURCES 8
typedef struct {
  int  id, kind;                         // LS_*
  char url[768], user[128], password[128], mac[24];
  char guide[512];                       // the guide the list itself names, "" = none
  long long at;                          // when it was last read
  int  streams;                          // in the whole of it
  char *keep;                            // the groups wanted, "\nSE\nNO\n"; NULL = all of them
  char *but;                             // what of those stays away after all: see LiveFilter. NULL = nothing
} LiveSource;

void live_store_start(void);             // Live TV is on: reads what is on the disk
void live_store_stop(void);              // it is off: lets go of everything
void live_store_pump(void);              // once a frame, main thread: takes over a finished list
const LiveList *live_list(void);         // NULL until there is one. Main thread
LiveList *live_list_hold(void);          // for a thread that reads it longer: give it back
void live_list_release(LiveList *l);     // with this, from any thread
unsigned live_list_serial(void);         // another number when the list is another one
int  live_store_busy(void);              // a list is being read
int  live_store_loaded(void);            // the disk was read: an empty list is an empty list
void live_store_refresh(int now);        // reads the sources again when they are a day old

int  live_find(const LiveList *l, LiveKey key);          // index, -1
int  live_stream(const LiveList *l, int chan, int i);    // its i-th stream, -1
// The address to play. A portal is asked for it, which takes a moment: not on the main thread.
int  live_address(int source, const char *kept, char *url, unsigned size);

int  live_sources(void);
const LiveSource *live_source(int i);
int  live_login_guide(int i, char *url, unsigned size);          // the guide of a login
const char *live_source_name(int i, char *dst, unsigned size);   // the host, without the login

// ADDING. `live_scan` reads a new source and counts its groups; live_scan_state says how it is
// going, live_scan_keep decides what stays. live_scan_source does the same for one that is
// there, without the net.
enum { SCAN_NONE = 0, SCAN_RUNS, SCAN_READY, SCAN_EMPTY, SCAN_REFUSED, SCAN_SILENT, SCAN_NO_ROOM };
typedef struct { char key[72], name[72]; int country, n, on; } ScanGroup;
int  live_scan(const LivePaste *what);
int  live_scan_source(int i);
int  live_scan_state(int *soFar);        // streams read until now
int  live_scan_groups(ScanGroup **g, int *channels, int *copies);
const LiveList *live_scan_list(void);    // all of it, to choose from; gone after keep or drop
const char *live_scan_but(void);         // what stays away of it until now (LiveSource.but), NULL = nothing
void live_scan_keep(const LiveFilter *f);   // with the `on` of each group, NULL = all of those; the list is made again
void live_scan_drop(void);
void live_source_remove(int i);

// Without threads, for the tests.
LiveList *live_build(const LiveSource *s, int nSources);
void      live_free(LiveList *l);
int       live_read_m3u(const char *from, const char *to, char *guide, unsigned size);   // files; how many streams
#endif
