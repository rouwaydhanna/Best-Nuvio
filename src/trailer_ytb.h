// YOUTUBE TRAILER WITHOUT THE TMDB SETTING (Roro, 09/12: the notice said
// "YouTube: TMDB is off in Settings" on Spider-Man: Beyond the Spider-Verse,
// with IMDb answering 403 to the TV). The trailer button's last step needs
// only the YouTube key of the title's trailer, which TMDB lists for almost
// every title. The "TMDB" setting gates enrichment (cast, ratings...), not
// this: the lookup uses the app's TMDB key directly, like the art fallback
// (desc_key_tmdb_fallback), and only when the button found nothing else.
#ifndef NV_TRAILER_YTB_H
#define NV_TRAILER_YTB_H

// Asks (own thread) for the YouTube trailer of a title: `id` is "tt..." or
// "tmdb:<n>", `tmdb` the TMDB id when known (else 0), `serie` 0/1.
// Idempotent for the same id.
void        trailer_ytb_request(const char *id, long tmdb, int series2);
// 0 asking, 1 answered. `key` gets the YouTube id ("" when none).
int         trailer_ytb_state(const char *id, const char **key);
// Why there is none, short and in English, for the notice.
const char *trailer_ytb_reason(void);

#endif
