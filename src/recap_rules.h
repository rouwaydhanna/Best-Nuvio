// "WHERE WERE WE?": the rules, without a screen, a clock or a network, so that
// tests/recap.c can ask them anything. The card itself is recap.c.
#ifndef NV_RECAP_RULES_H
#define NV_RECAP_RULES_H

// Settings > Playback > Where were we?, by its place in the list.
enum { RECAP_OFF, RECAP_WEEK, RECAP_TWO_WEEKS, RECAP_MONTH };

// Has the show been left alone for long enough? `last` = when it was watched last, in
// milliseconds since 1970; 0 (never, or nobody knows) is a no.
int recap_due(long long last, long long now, int setting);

typedef struct { int season, episode; } RecapEp;
enum { RECAP_NONE, RECAP_LAST, RECAP_STOPPED };
// Which episode the card is about. `list` is the show's, in any order; `target` is what
// is about to play and `last` what was watched last (0 when nobody knows).
//   RECAP_STOPPED  a good part of the target was seen already: the card is about itself
//   RECAP_LAST     `last`, or without it the one right before the target
//   RECAP_NONE     nothing to remember: the first episode, a special, watching again
// `resume` is where the target goes on, in seconds: 0 when nothing of it is left to go on
// with, -1 when it was asked from the beginning. `dur` is its length (0 = not known).
int recap_pick(const RecapEp *list, int n, RecapEp target, RecapEp last,
               double resume, double dur, RecapEp *out);

// How long ago: one of these and how many of them.
enum { RECAP_AGO_DAYS, RECAP_AGO_WEEKS, RECAP_AGO_MONTHS, RECAP_AGO_YEAR, RECAP_AGO_YEARS };
int recap_ago(long long last, long long now, int *many);

// How long the card stays before the episode starts by itself, by what there is to read.
unsigned recap_read_ms(const char *text);

// TMDB's /images answer of an episode: up to `max` paths of its stills, without `thumb`,
// the picture the card already shows. 0 when there are fewer than two.
int recap_stills(const char *json, const char *thumb, char out[][64], int max);
#endif
