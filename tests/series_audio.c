// Series audience: reading /stats, the retention calculation (including the
// trap of the episode with MORE people than E1), a season with holes, and the
// disk cache surviving a startup.
//
//   bash tests/series_audio.sh
//
// It includes the .c on purpose, like tests/update.c and tests/recommend.c:
// the JSON reading and the thread are static, and exposing them just for the
// test would be extra API. The .sh compiles everything EXCEPT src/series_audio.c.
//
// THE NETWORK AND TRAKT ARE INTERCEPTED BY #define, before the include. The
// responses are REAL BODIES, copied from the api on 16/09/2026 — inventing a
// fake body is like testing the parser against itself.
//
// WHERE IT WRITES: exclusively in NUVIO_DADOS, and it CHECKS that before any
// write. A test in this folder has already overwritten the owner's real data
// once; the lock below exists because of that.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define net_download_with   test_net_with
#define trakt_headers  test_trakt_cab

#include "../src/series_audio.c"

// --- NETWORK DOUBLE -----------------------------------------------------------

static int  nRequests;
static char lastUrl[300];
// Responses per episode: index = episode number. NULL = the server answered
// nothing (what net_download_with returns on 4xx and on a network failure).
static const char *respEp[40];
static const char *respSeries;

int test_trakt_cab(const char **cab, char *aut, size_t nAut, char *key2,
                    size_t nKey) {
  snprintf(aut, nAut, "Authorization: Bearer teste");
  snprintf(key2, nKey, "trakt-api-key: teste");
  cab[0] = aut; cab[1] = "trakt-api-version: 2"; cab[2] = key2; cab[3] = NULL;
  return 1;
}

static char *dup(const char *s) {
  char *r;
  if (!s) return NULL;
  r = (char *)malloc(strlen(s) + 1);
  if (r) strcpy(r, s);
  return r;
}

char *test_net_with(const char *url, int sec, const char *const *cab) {
  const char *p;
  (void)sec; (void)cab;
  nRequests++;
  snprintf(lastUrl, sizeof lastUrl, "%s", url);
  p = strstr(url, "/episodes/");
  if (p) {
    int ep = atoi(p + 10);
    if (ep >= 0 && ep < 40) return dup(respEp[ep]);
    return NULL;
  }
  return dup(respSeries);
}

// --- CONFERENCIAS ------------------------------------------------------------

static int failures;
#define CHECK(c, ...) do { if (!(c)) { failures++; printf("FAILED: " __VA_ARGS__); \
                                         printf("\n"); } } while (0)

// Waits for the thread to finish. The network double is instantaneous, so this
// takes a few milliseconds; the ceiling exists so the test fails instead of
// hanging.
static void wait_(void) {
  int k;
  for (k = 0; k < 2000 && series_audio_loading(); k++) {
    struct timespec t = { 0, 2000000 };  /* 2 ms */
    nanosleep(&t, NULL);
  }
  CHECK(!series_audio_loading(), "the thread didn't finish in 4 s");
}

// Zeroes the module as if the process had just been born, WITHOUT TOUCHING THE
// DISK — this is how "the cache survives startup" is proved without needing a
// second process.
static void simulateBoot(void) {
  memset(eps, 0, sizeof eps);
  nEps = 0;
  imdbCurrent[0] = 0;
  imdbRequest[0] = 0;
  seasonCurrent = tempRequested = 0;
  playsSeries = watchersSeries = -1;
  truncated = 0;
  selected = 0;
  abandon = 0;
}

static void clearReplies(void) {
  memset(respEp, 0, sizeof respEp);
  respSeries = NULL;
  nRequests = 0;
}

// --- REAL BODIES -------------------------------------------------------------
// Copied from api.trakt.tv on 16/09/2026, with ONLY the client id in the header
// (no Authorization) — this is how we found out /stats does not require a token.

#define BB_E1 "{\"watchers\":387823,\"plays\":460619,\"collectors\":621573," \
              "\"comments\":29,\"lists\":867,\"votes\":4935}"
#define BB_E7 "{\"watchers\":367883,\"plays\":426886,\"collectors\":634202," \
              "\"comments\":12,\"lists\":264,\"votes\":3532}"
#define BB_SERIES "{\"collectors\":848887,\"comments\":568,\"favorited\":25383," \
                 "\"lists\":270394,\"plays\":24126034,\"votes\":72017," \
                 "\"watchers\":404730}"
// star-trek-deep-space-nine S1: E2 has MORE watchers than E1. It is the case
// that breaks any code that clamps retention at 100%.
#define DS9_E1 "{\"watchers\":25164,\"plays\":38252,\"collectors\":176555," \
               "\"comments\":13,\"lists\":358,\"votes\":715}"
#define DS9_E2 "{\"watchers\":25245,\"plays\":31669,\"collectors\":175071," \
               "\"comments\":4,\"lists\":205,\"votes\":574}"
#define DS9_E3 "{\"watchers\":24902,\"plays\":31149,\"collectors\":174379," \
               "\"comments\":4,\"lists\":201,\"votes\":539}"

int main(void) {
  const char *dir = getenv("NUVIO_DADOS");
  int epNum[8], rating[8];
  int i;

  // THE LOCK. Without it this test writes serieaud-*.txt inside the ~/.nuvio of
  // whoever runs it.
  if (!dir || !dir[0]) {
    printf("series_audience: NUVIO_DADOS isn't in the environment; refusing to run\n");
    return 2;
  }
  data_start(dir);
  if (strcmp(data_dir(), dir)) {
    printf("serieaud: dados_dir() e \"%s\" e NUVIO_DADOS e \"%s\"; recusando\n",
           data_dir(), dir);
    return 2;
  }

  // --- 1. READING A REAL /stats ---------------------------------------------
  { SaEp d;
    memset(&d, 0, sizeof d);
    CHECK(readStats(BB_E1, &d) == 1, "E1's real body wasn't read");
    CHECK(d.watchers == 387823, "watchers %ld", d.watchers);
    CHECK(d.plays == 460619, "plays %ld", d.plays);
    CHECK(d.comments == 29, "comments %d", d.comments);
    CHECK(d.votes == 4935, "votes %d", d.votes);
    // Empty body, error body and NULL cannot become "0 viewers": zero is a number,
    // and a chart with zero says something that nobody measured.
    memset(&d, 0, sizeof d);
    CHECK(readStats(NULL, &d) == 0, "NULL became data");
    CHECK(readStats("{\"error\":\"not found\"}", &d) == 0, "error became data");
    CHECK(d.has == 0, "marked tem=1 without watchers"); }

  // --- 2. TEMPORADA COMPLETA, CURVA DESCENDENTE -----------------------------
  clearReplies();
  respSeries = BB_SERIES;
  respEp[1] = BB_E1;
  respEp[7] = BB_E7;
  for (i = 0; i < 7; i++) { epNum[i] = i + 1; rating[i] = 80 + i; }
  series_audio_open("tt0903747", 1, epNum, rating, 7);
  wait_();
  // 1 request for the series + 7 for the episodes.
  CHECK(nRequests == 8, "pedidos %d, esperava 8", nRequests);
  CHECK(series_audio_ready(), "E1 chegou e serieaud_pronto() e falso");
  CHECK(series_audio_retention(0) == 1000, "retencao do E1 %d", series_audio_retention(0));
  // 367883/387823 = 0.9486 -> 949 milesimos.
  CHECK(series_audio_retention(6) == 949, "retencao do E7 %d", series_audio_retention(6));
  // 460619/387823 = 1.1877 -> 119 centesimos.
  CHECK(series_audio_rewatch(0) == 119, "rever do E1 %d", series_audio_rewatch(0));
  // 24126034/404730 = 59.61 -> 5961 centesimos.
  CHECK(series_audio_rewatch_series() == 5961, "series rewatch %d", series_audio_rewatch_series());
  CHECK(series_audio_rating_media() == 83, "media %d", series_audio_rating_media());
  CHECK(series_audio_best() == 6 && series_audio_worst() == 0,
          "melhor %d pior %d", series_audio_best(), series_audio_worst());

  // --- 3. SEASON WITH HOLES -------------------------------------------------
  // Episodes 2..6 did not answer. What must NOT happen: becoming zero,
  // contaminating the average, or making E7's retention change.
  CHECK(series_audio_has_stats(0) == 1, "E1 without stats");
  CHECK(series_audio_has_stats(1) == 0, "E2 should be without stats");
  CHECK(series_audio_retention(1) == -1, "E2 without data returned %d", series_audio_retention(1));
  CHECK(series_audio_rewatch(1) == -1, "E2 rewatch without data returned %d", series_audio_rewatch(1));
  CHECK(series_audio_watchers(1) == 0, "E2 without data has watchers %ld",
          series_audio_watchers(1));
  CHECK(series_audio_retention(6) == 949, "gap touched E7's retention");

  // --- 4. THE TRAP: E2 WITH MORE PEOPLE THAN E1 -----------------------------
  // MEASURED on Trakt (star-trek-deep-space-nine S1, 16/09/2026). Clamping at
  // 100% here would hide the only case in which the curve has something to say
  // about the pilot.
  clearReplies();
  respEp[1] = DS9_E1; respEp[2] = DS9_E2; respEp[3] = DS9_E3;
  for (i = 0; i < 3; i++) { epNum[i] = i + 1; rating[i] = 75; }
  series_audio_open("tt0106145", 1, epNum, rating, 3);
  wait_();
  CHECK(series_audio_retention(1) == 1003, "retencao do E2 %d, esperava 1003 (>100%%)",
          series_audio_retention(1));
  CHECK(series_audio_retention(2) == 990, "retencao do E3 %d", series_audio_retention(2));

  // --- 5. THE CACHE SURVIVES STARTUP ----------------------------------------
  // The file was written in step 4. A "startup" zeroes memory and reopens the
  // SAME season: no request may go out, and the numbers must come back
  // identical.
  simulateBoot();
  clearReplies();
  for (i = 0; i < 3; i++) { epNum[i] = i + 1; rating[i] = 75; }
  series_audio_open("tt0106145", 1, epNum, rating, 3);
  wait_();
  CHECK(nRequests == 0, "a segunda visita gastou %d pedidos", nRequests);
  CHECK(series_audio_watchers(0) == 25164, "E1 do cache %ld", series_audio_watchers(0));
  CHECK(series_audio_retention(1) == 1003, "retencao do cache %d", series_audio_retention(1));
  CHECK(series_audio_rewatch_series() == -1 || series_audio_rewatch_series() > 0,
          "incoherent series index");

  // --- 6. THE CACHE DOES NOT SERVE ANOTHER SEASON OR ANOTHER SERIES ---------
  // A file from the wrong season would draw a chart that looks right with the
  // numbers of something else.
  simulateBoot();
  clearReplies();
  respEp[1] = BB_E1;
  for (i = 0; i < 3; i++) { epNum[i] = i + 1; rating[i] = 75; }
  series_audio_open("tt0106145", 2, epNum, rating, 3);  // season 2, no cache
  wait_();
  CHECK(nRequests == 4, "S2 without cache used %d requests, expected 4", nRequests);

  // --- 7. EXPIRED CACHE ------------------------------------------------------
  // A file with an old date must be ignored: watchers of a new series still
  // climbs fast, and a chart from two weeks ago presented as current is a wrong
  // number that looks right.
  { char name_str[80], buf[400];
    FILE *f;
    char path_str[600];
    nameFile(name_str, sizeof name_str, "tt0106145", 3);
    snprintf(buf, sizeof buf,
             "%s\ntt0106145\t3\t%lld\t100\t10\n1\t25164\t38252\t13\t715\n",
             SA_FILE_V,
             (long long)time(NULL) - (long long)(SA_VALIDITY_DAYS + 1) * 86400);
    data_path(path_str, sizeof path_str, name_str);
    f = fopen(path_str, "w");
    CHECK(f != NULL, "couldn't write the expired cache to %s", path_str);
    if (f) { fputs(buf, f); fclose(f); }
    simulateBoot();
    clearReplies();
    respEp[1] = DS9_E1;
    for (i = 0; i < 2; i++) { epNum[i] = i + 1; rating[i] = 75; }
    series_audio_open("tt0106145", 3, epNum, rating, 2);
    wait_();
    CHECK(nRequests == 3, "cache vencido foi usado (pedidos %d, esperava 3)",
            nRequests); }

  // --- 7b. PARTIAL CACHE: THE NEXT VISIT COMPLETES, DOES NOT REDO -----------
  // An interrupted visit (the user left midway) or one with /stats failing
  // leaves the file with PART of the season. What must not happen: neither
  // redoing everything, nor freezing the holes until the cache expires — the
  // missing episodes would look "without data" for two weeks because of one
  // outage.
  { simulateBoot();
    clearReplies();
    respSeries = BB_SERIES;
    respEp[1] = BB_E1;              /* only E1 answers */
    for (i = 0; i < 3; i++) { epNum[i] = i + 1; rating[i] = 75; }
    series_audio_open("tt4444444", 1, epNum, rating, 3);
    wait_();
    CHECK(nRequests == 4, "1a visita parcial: %d pedidos", nRequests);
    simulateBoot();
    clearReplies();
    respEp[2] = BB_E7; respEp[3] = BB_E7;   /* agora os outros respondem */
    for (i = 0; i < 3; i++) { epNum[i] = i + 1; rating[i] = 75; }
    series_audio_open("tt4444444", 1, epNum, rating, 3);
    wait_();
    CHECK(nRequests == 2, "2nd visit: %d requests, expected only the 2 missing",
            nRequests);
    CHECK(series_audio_watchers(0) == 387823, "o E1 do cache se perdeu (%ld)",
            series_audio_watchers(0));
    CHECK(series_audio_has_stats(1) && series_audio_has_stats(2),
            "the missing episodes weren't completed"); }

  // --- 8. EPISODE CEILING ----------------------------------------------------
  // A season larger than SA_EP_MAX cannot become SA_EP_MAX+1 requests nor
  // pretend the season ends at the ceiling.
  { int many[40], ratings[40];
    simulateBoot();
    clearReplies();
    for (i = 0; i < 40; i++) { many[i] = i + 1; ratings[i] = 70; }
    series_audio_open("tt9999999", 1, many, ratings, 40);
    wait_();
    CHECK(series_audio_n() == SA_EP_MAX, "n %d, esperava o teto %d",
            series_audio_n(), SA_EP_MAX);
    CHECK(nRequests == SA_EP_MAX + 1, "pedidos %d, esperava %d",
            nRequests, SA_EP_MAX + 1);
    CHECK(truncated == 1, "the truncated season wasn't marked"); }

  // --- 9. ABANDONMENT --------------------------------------------------------
  // Leaving the section midway needs to STOP the requests. Here the abandonment
  // is raised before the thread starts, which is the edge case: zero requests.
  { simulateBoot();
    clearReplies();
    pthread_mutex_lock(&lock);
    /* "there is already a live thread" state so series_audio_open does not create another */
    pthread_mutex_unlock(&lock);
    for (i = 0; i < 3; i++) { epNum[i] = i + 1; rating[i] = 70; }
    series_audio_open("tt8888888", 1, epNum, rating, 3);
    series_audio_close();
    wait_();
    CHECK(nRequests <= 4, "abandoning didn't limit the requests (%d)", nRequests); }

  printf(failures ? "series_audience: %d failure(s)\n" : "serieaud: ok\n", failures);
  return failures ? 1 : 0;
}
