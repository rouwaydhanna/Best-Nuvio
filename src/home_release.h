// CAN THIS FILM BE WATCHED AT HOME YET? For "Hide bad sources" (source_filter.h): while a
// film is only in cinemas, a file that does not say where it comes from is a recording or
// a fake, however many seeders it has.
//
// WHO SAYS SO: TMDB, one request per film (two when only the IMDb id is known),
//   /movie/<id>?append_to_response=release_dates,watch/providers
// It is out when any country has a digital, disc or TV release that has passed, or a
// service that streams or rents it; or when the cinemas had it more than half a year ago,
// because for small films TMDB often never hears of the home release.
//
// ASKED ONLY WHEN IT MATTERS: when the add-ons brought few sources that say where they
// come from (SOURCE_HOME_SURE). A film with dozens of them is out, whatever TMDB knows.
#ifndef NV_HOME_RELEASE_H
#define NV_HOME_RELEASE_H

// 1 = no home release yet, 0 = it is out, -1 = not known. From memory. Any thread.
int  home_release_early(const char *imdb);
// Its running time in minutes, for titles whose card does not have it. 0 = not known.
int  home_release_minutes(const char *imdb);
// Finds out, when what is known is missing or old. BLOCKS on the network, a few seconds at
// most: never from the main thread. Nothing without a TMDB key.
void home_release_ask(const char *imdb);

// The answer alone, for tests: TMDB's body, and today as "2026-12-25".
int  home_release_read(const char *body, const char *today, int *minutes);
// Test hook: another network, and nothing remembered.
void home_release_test(char *(*get)(const char *url, int seconds), const char *key);
#endif
