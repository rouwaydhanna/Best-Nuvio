// A SHOW SEEN IN FULL AND WATCHED AGAIN.
//
// Trakt's next_episode is the first episode never watched, so on a second time through there
// is none, or only one that has not aired. The show left Continue Watching after every
// episode (found 2026-12-25). What tells a second time through is in Trakt's own progress:
// the episode watched last is followed by one that was watched before it.
#ifndef NV_REWATCH_H
#define NV_REWATCH_H

// Left alone for longer than this, a show seen in full is finished again.
#define REWATCH_MS (30LL * 24 * 3600 * 1000)

// `body` is Trakt's /shows/<id>/progress/watched, `plays` the show's count in
// /sync/watched/shows. 1 and the episode after the one watched last when the show is being
// watched again; 0 when it is not, and after the last episode. Specials don't count.
int rewatch_next(const char *body, int plays, long long nowMs, int *season, int *episode);

#endif
