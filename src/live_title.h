// "From the start": which film or show a program on live TV is, by its title. TMDB is asked
// (it knows a film by its Swedish name too), or Cinemeta without a key. One question at a time.
#ifndef NV_LIVE_TITLE_H
#define NV_LIVE_TITLE_H

void live_title_look(const char *title, int year, int film);
// 0 = nothing (yet), 1 = found: `tmdb` or `imdb` is its id, -1 = nobody knows it. Once.
int  live_title_found(long *tmdb, char *imdb, unsigned size);
void live_title_forget(void);            // the person went on: the answer is not wanted any more

// Pure, for tests/live_title.c: the best of the results, or 0 and "".
long live_title_pick_tmdb(const char *json, const char *title, int year, int film);
void live_title_pick_meta(const char *json, const char *title, int year, char *imdb, unsigned size);
#endif
