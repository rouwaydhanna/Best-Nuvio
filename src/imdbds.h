// IMDb RATINGS FROM IMDb's OWN DAILY DATASET (1.6.10).
//
// Why: in December 2026 IMDb's GraphQL API started answering 403 to the TV
// (seen in Roro's trailer log: "GET 403, POST 403"), so imdbep.c got no episode
// ratings and every chart fell back to Trakt (Severance S2 was off by up to a
// point). IMDb publishes the same ratings as a free daily file for personal,
// non-commercial use: datasets.imdbws.com/title.ratings.tsv.gz (~8 MB,
// "tconst  averageRating  numVotes" for every rated title, episodes included).
//
// The app downloads it straight from IMDb (no mirror, nothing redistributed),
// at most every three days, and keeps a sorted 5-byte-per-title binary file in
// the data folder (~8 MB). Lookups are a binary search on that file.
#ifndef NV_IMDBDS_H
#define NV_IMDBDS_H
#include <stddef.h>

enum { IMDBDS_NADA = 0, IMDBDS_BAIXANDO = 1, IMDBDS_PRONTO = 2, IMDBDS_FALHOU = 3 };

// BLOCKING: makes sure the file exists and is fresh, downloading it when it is
// missing or older than three days. Call it from a worker thread only. Returns
// 1 when lookups can be answered (possibly from a stale file).
int imdbds_garantir(void);

// IMDb rating of title `tt` ("tt0903747", series, movie or EPISODE) in tenths;
// 0 when unknown or the file is not there yet. Cheap (cached per id): safe to
// call every frame. A missing or stale file starts a background download.
int imdbds_nota(const char *tt);

int imdbds_estado(void);   // IMDBDS_*

// Exposed for tests.
unsigned imdbds_id(const char *tt);
long imdbds_ler_tsv(const char *tsv, size_t n, unsigned long long *out, long max);

#endif
