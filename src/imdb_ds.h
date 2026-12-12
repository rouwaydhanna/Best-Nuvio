// IMDb RATINGS FROM IMDb's OWN DAILY DATASET (1.6.10).
//
// Why: in December 2026 IMDb's GraphQL API started answering 403 to the TV
// (seen in Roro's trailer log: "GET 403, POST 403"), so imdb_ep.c got no episode
// ratings and every chart fell back to Trakt (Severance S2 was off by up to a
// point). IMDb publishes the same ratings as a free daily file for personal,
// non-commercial use: datasets.imdbws.com/title.ratings.tsv.gz (~8 MB,
// "tconst  averageRating  numVotes" for every rated title, episodes included).
//
// The app downloads it straight from IMDb (no mirror, nothing redistributed),
// at most every three days, and keeps a sorted 5-byte-per-title binary file in
// the data folder (~8 MB). Lookups are a binary search on that file.
#ifndef NV_IMDB_DS_H
#define NV_IMDB_DS_H
#include <stddef.h>

enum { IMDB_DS_NOTHING = 0, IMDB_DS_DOWNLOADING = 1, IMDB_DS_READY = 2, IMDB_DS_FAILED = 3 };

// BLOCKING: makes sure the file exists and is fresh, downloading it when it is
// missing or older than three days. Call it from a worker thread only. Returns
// 1 when lookups can be answered (possibly from a stale file).
int imdb_ds_ensure(void);

// IMDb rating of title `tt` ("tt0903747", series, movie or EPISODE) in tenths;
// 0 when unknown or the file is not there yet. Cheap (cached per id): safe to
// call every frame. A missing or stale file starts a background download.
int imdb_ds_rating(const char *tt);

int imdb_ds_state(void);   // IMDBDS_*

// Exposed for tests.
unsigned imdb_ds_id(const char *tt);
long imdb_ds_read_tsv(const char *tsv, size_t n, unsigned long long *out, long max);

#endif
