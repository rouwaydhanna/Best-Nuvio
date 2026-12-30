// INTRO, RECAP AND CREDITS MARKERS.
//
// The source is TheIntroDB (api.theintrodb.org/v3/media), and the switch was
// made for a concrete reason: the previous service (api.introdb.app) is
// indexed BY EPISODE — without `season` and `episode` it doesn't answer. A
// movie, therefore, had no marker at all and fell back to posplay.c's
// proportional estimate. The web app has the same limitation, for the same
// reason (skipIntroRepository.js requires both numbers before calling).
//
// TheIntroDB accepts `imdb_id` alone and returns a MOVIE marker. Checked live
// before writing this file:
//
//   GET /v3/media?imdb_id=tt0111161
//   {"tmdb_id":278,"type":"movie","credits":[{"start_ms":8300000,"end_ms":null}]}
//
// (Shawshank: credits at 8300 s of an 8520 s movie.) For a series, with
// season/episode, `intro` also comes:
//
//   {"type":"tv","intro":[{"start_ms":272500,"end_ms":366000}],
//    "credits":[{"start_ms":3503000,"end_ms":null}]}
//
// NO KEY and no sign-up. An unknown title answers 404 with
// {"error":"media not found"}, which here becomes "zero markers".
#ifndef NV_INTRO_H
#define NV_INTRO_H
// `fim` ZERO MEANS "UNTIL THE END OF THE MEDIA", which is how the API
// represents the credits' `end_ms: null`. Whoever consumes it has to handle
// this case — see intro_active.
typedef struct { double start,end_pos; int kind; } IntroSpan;
enum { INTRO_INTRO=1, INTRO_SUMMARY=2, INTRO_CREDITS=3 };
// `temporada` and `episodio` ZERO = movie: the query goes out with only the imdb.
void intro_request(const char *imdb,int season,int episode2);
void intro_disable(void);
int  intro_active(double posSec,double *end_pos,int *kind);
// All the marked spans, in seconds. Returns how many (the player's bar shows them).
int  intro_spans(IntroSpan *out2, int max);
// Second at which the credits start, or 0 when there is no marker. Serves
// posplay.c, which needs the INSTANT and not "am I inside".
double intro_credits_sec(void);
// Second at which those credits end, 0 when they run to the end of the file (or nobody
// knows). Something after them is one more scene.
double intro_credits_end(void);
int  intro_extract(const char *json,IntroSpan *out2,int max);
#endif
