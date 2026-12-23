// THE ORIGINAL LANGUAGE OF A TITLE ("en", "ja"...), by its id.
//
// WHY IT IS A MODULE. "Audio language: Original" used to read it from the title
// page (extras.c), whose answer takes two trips to TMDB after the page opens.
// Resume, from Home, opens the page and the player in the same frame: the answer
// was never there yet, the setting did nothing, and a file with a dub as its
// first track played the dub (Ray Gunn in Czech, 2026-12-23). With the TMDB
// setting off a film never got an answer at all.
//
// A title's original language never changes, so an answer is kept on disk: the
// second time a title plays it is known before the film opens.
#ifndef NV_ORIG_LANG_H
#define NV_ORIG_LANG_H

// Looks the title up, unless it is known or already being looked up. `imdb` may
// carry an episode ("tt1:2:3"). `tmdbId` (0 = unknown) serves the titles that have
// no IMDb id. Uses the package's TMDB key, whatever the TMDB setting says: this
// serves the audio setting, it is not the enrichment that one turns on.
void orig_lang_request(const char *imdb, int series, long tmdbId);

// Copies the language of the title to `dst`. 1 = known; 0 = still being looked
// up; -1 = nobody knows it. `dst` is "" for the last two.
int  orig_lang_of(const char *imdb, char *dst, unsigned size);

// Somebody else found it out along the way (the title page's own request).
void orig_lang_learn(const char *imdb, const char *lang);

#endif
