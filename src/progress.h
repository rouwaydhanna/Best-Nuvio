#ifndef NV_PROGRESS_H
#define NV_PROGRESS_H
#include <stdint.h>

/* Portable Nuvio watch state. Display identity is never a stream lookup ID.
 * Times at this boundary are seconds; cloud/storage use integer milliseconds. */
#define PROG_MAX 2048

typedef struct {
  int profile;
  char key2[96], contentId[64], kind[16], videoId[128];
  int season, episode2;
  double posSec, durSec;
  long long lastWatchedMs;
  int pending, removed_one;
  uint64_t revision;
  long long remoteMs;
  double percent; /* -1 = absent, 0..100 = provider percentage */
  int again; /* it had been watched before this time. Only known on this TV; it stays with the record */
  int taken; /* with removed_one: the person took it out of Continue Watching. Marking as unwatched removes too */
  char title_text[160], nameEpisode[120];
  char poster[512], backdrop[512], logo[512];
} ProgLog;

void prog_content_id(char *dst, unsigned n, const char *id, int *t, int *e);
void prog_key(char *dst, unsigned n, const char *id, int t, int e);
double prog_fraction(const ProgLog *r);
int prog_progress(const ProgLog *r);
int prog_done(const ProgLog *r);
int prog_read(ProgLog *out2, int max);
// NULL output counts the records without copying or allocating the whole
// history.
int prog_read_profile(int profile, ProgLog *out2, int max);
int prog_by_key(const char *key2, ProgLog *out2);
int prog_write_log_local(const ProgLog *r);
int prog_write_local(const char *id, int t, int e, double pos, double dur);
void prog_enrich(const ProgLog *r);
int prog_apply_remote(const ProgLog *r);
int prog_apply_snapshot(int profile, const ProgLog *r, int n);
int prog_pending(ProgLog *out2, int max);
int prog_pending_profile(int profile, ProgLog *out2, int max, int erased);
void prog_confirm(const ProgLog *sent, int n);
void prog_remove(const char *key2);
void prog_mark_removed(const char *id);
// UNDO of prog_mark_removed: `take` keeps this title's records as they are now
// (one title at a time), `restore` drops the deletion and puts them back.
void prog_undo_take(const char *id);
int prog_undo_restore(const char *id);
int prog_removed_wins(const char *id, long long instantMs);
// When this title's place was removed, 0 = it was not, or it has been played since.
long long prog_removed_ms(const char *id);
// "Remove from Continue Watching": call it after prog_mark_removed. prog_taken_ms is then
// when, and 0 again once the title is played; prog_taken_n counts them.
void prog_take_out(const char *id);
long long prog_taken_ms(const char *id);
int prog_taken_n(void);
void prog_forget_all(void);
void prog_invalidate(void);
long long prog_now_ms(void);
void prog_set_clock(long long (*clock_)(void));
unsigned prog_revision(void);
#endif
