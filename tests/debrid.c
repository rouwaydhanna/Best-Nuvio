// The three debrid resolvers (Real-Debrid, TorBox, Premiumize) against a FAKE
// network that returns each API's response format, and the parser accepting a
// torrent without url. No SDL, no network.
//
// The fake network DISPATCHES BY ROUTE instead of always answering the same
// thing: it's the only way for the test to prove each service went down the
// right path — checkcached before createtorrent on TorBox, cache/check before
// directdl on Premiumize — and not just that "something returned a URL".
//
// STDOUT IS CAPTURED during the tests and checked at the end: none of the
// three keys may appear in what the app prints. The test's own progress
// messages go out through stderr, which isn't captured.
#include "../src/debrid.h"
#include "../src/streams.h"
#include "../src/net.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>

#define K_RD "CHAVE-RD-SEGREDO-1"
#define K_TB "CHAVE-TB-SEGREDO-2"
#define K_PM "CHAVE-PM-SEGREDO-3"

#define OK(s) fprintf(stderr, "ok  %s\n", s)

// ---------------------------------------------------------------- rede falsa

static int   pmEmCache = 1, tbEmCache = 1;     // what the cache query says
static char  bodySelectRD[100];               // files=<id> do Real-Debrid
static char  ctCreateTB[120];                   // Content-Type do createtorrent
static char  urlRequestdl[900];                // the URL with the token in the query
static char  bodyCacheCheckPM[600], bodyDirectdlPM[600];
static int   hitTB[4];        // checkcached, createtorrent, mylist, requestdl
static int   hitPM[2];        // cache/check, directdl
static int   hitRDUnrestrict;
// TorBox's createtorrent: 0 = normal 201, 1 = ACCOUNT 403 (plan), 2 = 403 that
// says "not cached" (about the torrent, not the account)
static int   tbCreate403;
// 3 = account 403 that PASSES (ACTIVE_LIMIT): refusal for this search only.
// Free-account Premiumize: directdl answers 200 "Account not premium."
// (records 1731-1774, real text).
static int   pmNoPlan;
// TorBox "P2P": the value of add_only_if_cached from the last createtorrent
// (1 = "true") and whether mylist says the torrent is still downloading.
static int   tbSoCache = -1, tbDownloading;

static char *dup2s(const char *s) { return strdup(s); }

char *net_post_st(const char *url, int s, const char *const *cab,
                     const char *body_text, int *st) {
  int k;
  char ct[120] = "";
  (void)s;
  for (k = 0; cab && cab[k]; k++)
    if (!strncmp(cab[k], "Content-Type:", 13)) snprintf(ct, sizeof ct, "%s", cab[k]);

  // --- Real-Debrid
  if (strstr(url, "real-debrid.com")) {
    assert(strstr(ct, "x-www-form-urlencoded"));
    if (strstr(url, "addMagnet"))   { *st = 201; return dup2s("{\"id\":\"ABC123\",\"uri\":\"x\"}"); }
    if (strstr(url, "selectFiles")) { *st = 204;
      snprintf(bodySelectRD, sizeof bodySelectRD, "%s", body_text); return dup2s(""); }
    if (strstr(url, "unrestrict"))  { *st = 200; hitRDUnrestrict = 1;
      return dup2s("{\"download\":\"https://x.download.real-debrid.com/d/QQ/Show.S02E05.mkv\","
                   "\"filename\":\"Show.S02E05.mkv\"}"); }
  }
  // --- TorBox: createtorrent is the only POST
  if (strstr(url, "api.torbox.app")) {
    assert(strstr(url, "/v1/api/torrents/createtorrent"));
    snprintf(ctCreateTB, sizeof ctCreateTB, "%s", ct);
    // the body is real multipart, with the two fields the API asks for
    assert(strstr(body_text, "name=\"magnet\""));
    assert(strstr(body_text, "magnet:?xt=urn:btih:deadbeef"));
    assert(strstr(body_text, "name=\"add_only_if_cached\""));
    tbSoCache = strstr(body_text, "name=\"add_only_if_cached\"\r\n\r\ntrue\r\n") ? 1 : 0;
    hitTB[1]++;
    // The account body carries the KEY ITSELF on purpose: the real API shouldn't
    // echo it, and the test proves that, if it does, the log doesn't carry it.
    if (tbCreate403 == 1) { *st = 403;
      return dup2s("{\"success\":false,\"error\":\"PLAN_RESTRICTED_FEATURE\","
                   "\"detail\":\"Your plan does not allow this. key=" K_TB "\",\"data\":null}"); }
    if (tbCreate403 == 3) { *st = 403;
      return dup2s("{\"success\":false,\"error\":\"ACTIVE_LIMIT\","
                   "\"detail\":\"Too many active downloads.\",\"data\":null}"); }
    if (tbCreate403 == 2) { *st = 403;
      return dup2s("{\"success\":false,\"error\":\"DOWNLOAD_NOT_CACHED\","
                   "\"detail\":\"Torrent is not cached.\",\"data\":null}"); }
    *st = 201;
    return dup2s("{\"success\":true,\"error\":null,\"detail\":\"Found cached torrent\","
                 "\"data\":{\"hash\":\"deadbeef\",\"torrent_id\":77,\"auth_id\":\"z\"}}");
  }
  // --- Premiumize
  if (strstr(url, "premiumize.me")) {
    assert(strstr(ct, "x-www-form-urlencoded"));
    if (strstr(url, "cache/check")) {
      hitPM[0]++; *st = 200;
      snprintf(bodyCacheCheckPM, sizeof bodyCacheCheckPM, "%s", body_text);
      return dup2s(pmEmCache
        ? "{\"status\":\"success\",\"response\":[true],\"transcoded\":[false],"
          "\"filename\":[\"Show S02\"],\"filesize\":[\"3900000000\"]}"
        : "{\"status\":\"success\",\"response\":[false],\"transcoded\":[false],"
          "\"filename\":[null],\"filesize\":[0]}");
    }
    if (strstr(url, "transfer/directdl")) {
      hitPM[1]++; *st = 200;
      snprintf(bodyDirectdlPM, sizeof bodyDirectdlPM, "%s", body_text);
      if (pmNoPlan)
        return dup2s("{\"status\":\"error\",\"message\":\"Account not premium.\"}");
      return dup2s("{\"status\":\"success\",\"content\":["
        "{\"path\":\"Show S02/Show.S02E04.1080p.mkv\",\"size\":2000000000,"
         "\"link\":\"https://a.pm.me/dl/AAA/E04.mkv\",\"stream_link\":\"https://a.pm.me/st/AAA\"},"
        "{\"path\":\"Show S02/Show.S02E05.1080p.mkv\",\"size\":1900000000,"
         "\"link\":\"https://a.pm.me/dl/BBB/E05.mkv\",\"stream_link\":\"https://a.pm.me/st/BBB\"},"
        "{\"path\":\"Show S02/sample.txt\",\"size\":10,"
         "\"link\":\"https://a.pm.me/dl/CCC/sample.txt\"}]}");
    }
  }
  *st = 404; return dup2s("{}");
}

char *net_download_st(const char *url, int s, const char *const *cab, int *st) {
  (void)s; (void)cab; *st = 200;

  if (strstr(url, "real-debrid.com")) {
    assert(strstr(url, "torrents/info/ABC123"));
    return dup2s("{\"id\":\"ABC123\",\"status\":\"downloaded\",\"files\":["
      "{\"id\":1,\"path\":\"/Show.S02E04.1080p.mkv\",\"bytes\":2000000000,\"selected\":0},"
      "{\"id\":2,\"path\":\"/Show.S02E05.1080p.mkv\",\"bytes\":1900000000,\"selected\":0},"
      "{\"id\":3,\"path\":\"/sample.txt\",\"bytes\":10,\"selected\":0}],"
      "\"links\":[\"https://real-debrid.com/d/LINK1\"]}");
  }
  if (strstr(url, "api.torbox.app")) {
    if (strstr(url, "torrents/checkcached")) {
      hitTB[0]++;
      // hash ALWAYS in lowercase: the test sends "DEADBEEF" and the API compares text
      assert(strstr(url, "hash=deadbeef") && strstr(url, "format=list"));
      return dup2s(tbEmCache
        ? "{\"success\":true,\"error\":null,\"data\":"
          "[{\"name\":\"Show S02\",\"size\":3900000000,\"hash\":\"deadbeef\"}]}"
        : "{\"success\":true,\"error\":null,\"data\":[]}");
    }
    if (strstr(url, "torrents/mylist")) {
      hitTB[2]++;
      assert(strstr(url, "id=77"));
      // Downloading: TorBox has already listed the files (read the metadata), but the
      // download hasn't finished — requestdl would fail.
      if (tbDownloading)
        return dup2s("{\"success\":true,\"data\":{\"id\":77,\"name\":\"Show S02\","
          "\"download_state\":\"downloading\",\"download_finished\":false,"
          "\"download_present\":false,\"progress\":0.37,\"files\":["
          "{\"id\":1,\"name\":\"Show S02/Show.S02E05.1080p.mkv\",\"size\":1900000000}]}}");
      return dup2s("{\"success\":true,\"data\":{\"id\":77,\"name\":\"Show S02\","
        "\"download_finished\":true,\"files\":["
        "{\"id\":0,\"name\":\"Show S02/Show.S02E04.1080p.mkv\",\"size\":2000000000,"
         "\"short_name\":\"Show.S02E04.1080p.mkv\",\"mimetype\":\"video/x-matroska\"},"
        "{\"id\":1,\"name\":\"Show S02/Show.S02E05.1080p.mkv\",\"size\":1900000000,"
         "\"short_name\":\"Show.S02E05.1080p.mkv\",\"mimetype\":\"video/x-matroska\"},"
        "{\"id\":2,\"name\":\"Show S02/sample.txt\",\"size\":10,"
         "\"short_name\":\"sample.txt\",\"mimetype\":\"text/plain\"}]}}");
    }
    if (strstr(url, "torrents/requestdl")) {
      hitTB[3]++;
      snprintf(urlRequestdl, sizeof urlRequestdl, "%s", url);
      return dup2s("{\"success\":true,\"error\":null,\"detail\":\"ok\","
                   "\"data\":\"https://store-1.torbox.app/dl/ZZZ/Show.S02E05.1080p.mkv\"}");
    }
  }
  *st = 404; return dup2s("{}");
}

// o parser puxa badges; duble
void source_facts(Stream *s) { (void)s; }   // which one is best: tests/source_rank.c
unsigned long long badges_detect(const char *t) { (void)t; return 0; }

// ---------------------------------------------------------------- testes

static void noKeys(void) {
  char url[4096] = "";
  assert(!debrid_active());
  assert(!debrid_resolve("deadbeef", -1, url, sizeof url));
  debrid_set_key("offcloud", "k");     // service nobody resolves here
  assert(!debrid_active());
  OK("no key doesn't resolve, and an unknown service is still ignored");
}

static void realDebrid(void) {
  char url[4096] = "";
  debrid_forget();
  debrid_set_key("real-debrid", K_RD);
  assert(debrid_active());

  debrid_set_episode(2, 5);
  assert(debrid_resolve("DEADBEEF", -1, url, sizeof url));
  assert(!strcmp(url, "https://x.download.real-debrid.com/d/QQ/Show.S02E05.mkv"));
  assert(!strcmp(bodySelectRD, "files=2"));   // S02E05, and not the biggest (S02E04)
  assert(hitRDUnrestrict);
  OK("Real-Debrid resolves 2x05 by the file name");

  debrid_set_episode(0, 0);
  assert(debrid_resolve("DEADBEEF", -1, url, sizeof url));
  assert(!strcmp(bodySelectRD, "files=1"));   // filme: maior video, sample.txt fora
  OK("Real-Debrid: filme escolhe o maior video");

  // THE RESOLVED URL IS A CREDENTIAL: whoever has the "/d/QQ/" downloads on the
  // requester's account. This test links the REAL net_url_public
  // (src/net_url.c) instead of a stub — with a stub, a regression that started
  // printing the whole link would come out green.
  { char sec[120];
    const char *pub = net_url_public(url, sec, sizeof sec);
    assert(!strstr(pub, "/d/QQ"));
    assert(!strstr(pub, "Show.S02E05.mkv"));
    assert(strstr(pub, "x.download.real-debrid.com"));  // the host stays: it's what diagnoses
    assert(strstr(pub, "/...")); }
  OK("the Real-Debrid link doesn't go whole into the log");
}

static void torbox(void) {
  char url[4096] = "";
  debrid_forget();
  memset(hitTB, 0, sizeof hitTB);
  debrid_set_key("torbox", K_TB);
  assert(debrid_active());          // debrid_active holds for all three now

  tbEmCache = 1;
  debrid_set_episode(2, 5);
  assert(debrid_resolve("DEADBEEF", -1, url, sizeof url));
  assert(!strcmp(url, "https://store-1.torbox.app/dl/ZZZ/Show.S02E05.1080p.mkv"));
  assert(hitTB[0] == 1 && hitTB[1] == 1 && hitTB[2] == 1 && hitTB[3] == 1);
  // TorBox's fields are name/size, not path/bytes: if chooseFile had stayed
  // tied to RD's names, no file would match and file_id=-1
  assert(strstr(urlRequestdl, "file_id=1"));     // the S02E05, not the biggest
  assert(strstr(urlRequestdl, "torrent_id=77"));
  assert(strstr(ctCreateTB, "multipart/form-data; boundary="));
  OK("TorBox: checkcached -> createtorrent -> mylist -> requestdl, file by SxxEyy");

  // not cached: stops at the first query and does NOT send a create — the
  // house rule is to never ask the service to start downloading
  memset(hitTB, 0, sizeof hitTB);
  tbEmCache = 0; url[0] = 0;
  assert(!debrid_resolve("DEADBEEF", -1, url, sizeof url));
  assert(!url[0]);
  assert(hitTB[0] == 1 && hitTB[1] == 0 && hitTB[2] == 0 && hitTB[3] == 0);
  OK("TorBox not cached returns 0 without creating a torrent");
  tbEmCache = 1;
}

// TORBOX "P2P" (Reddit report, 1.4.4: "TorBox P2P videos don't work, they were
// working fine in 1.3.5"). Torrent not cached on TorBox:
//   - AUTOMATIC stays cache-only: creates nothing, counts as out;
//   - MANUAL CHOICE tells TorBox to download (add_only_if_cached=false) and,
//     while it downloads, returns DEBRID_DOWNLOADING with the progress; when done,
//     plays through requestdl.
static void torboxP2P(void) {
  char url[4096] = "", serv[32] = "";
  int pct = 0;
  debrid_forget();
  debrid_set_key("torbox", K_TB);
  debrid_set_episode(2, 5);
  debrid_new_search();
  tbEmCache = 0; tbCreate403 = 0;

  memset(hitTB, 0, sizeof hitTB);
  assert(!debrid_resolve("DEADBEEF", -1, url, sizeof url));
  assert(hitTB[0] == 1 && hitTB[1] == 0);
  assert(debrid_outside_of_cache() == 1);
  OK("P2P TorBox: automatic doesn't order a download, and counts the uncached torrent");

  memset(hitTB, 0, sizeof hitTB);
  tbDownloading = 1; tbSoCache = -1; url[0] = 0;
  assert(debrid_resolve_chosen("DEADBEEF", -1, url, sizeof url, serv, sizeof serv, &pct)
         == DEBRID_DOWNLOADING);
  assert(!url[0]);
  assert(!strcmp(serv, "TorBox") && pct == 37);
  assert(tbSoCache == 0);                      // told it to DOWNLOAD, not "only if cached"
  assert(hitTB[0] == 1 && hitTB[1] == 1);  // checkcached once, one createtorrent
  assert(hitTB[3] == 0);                     // requestdl de torrent inacabado falharia
  OK("P2P TorBox: manual pick creates the torrent without add_only_if_cached and says 37% downloading");

  memset(hitTB, 0, sizeof hitTB);
  tbDownloading = 0; url[0] = 0;
  assert(debrid_resolve_chosen("DEADBEEF", -1, url, sizeof url, serv, sizeof serv, &pct) == 1);
  assert(!strcmp(url, "https://store-1.torbox.app/dl/ZZZ/Show.S02E05.1080p.mkv"));
  assert(strstr(urlRequestdl, "file_id=1"));
  OK("P2P TorBox: terminado o download, a mesma escolha toca");

  // Cached: manual choice is the same as automatic (add_only_if_cached=true)
  memset(hitTB, 0, sizeof hitTB);
  tbEmCache = 1; tbSoCache = -1;
  assert(debrid_resolve_chosen("DEADBEEF", -1, url, sizeof url, serv, sizeof serv, &pct) == 1);
  assert(tbSoCache == 1 && hitTB[1] == 1);
  OK("manual pick of a cached torrent doesn't ask for a download");

  // Cached on Premiumize and not on TorBox: plays through Premiumize and TorBox
  // is NOT told to download.
  debrid_set_key("premiumize", K_PM);
  memset(hitTB, 0, sizeof hitTB); memset(hitPM, 0, sizeof hitPM);
  tbEmCache = 0; pmEmCache = 1; pmNoPlan = 0; url[0] = 0;
  assert(debrid_resolve_chosen("DEADBEEF", -1, url, sizeof url, serv, sizeof serv, &pct) == 1);
  assert(strstr(url, "a.pm.me") && hitTB[1] == 0);
  OK("escolha manual: em cache noutro servico ganha de mandar o TorBox baixar");

  // An account without a plan is still out on manual choice too
  debrid_forget();
  debrid_set_key("torbox", K_TB);
  tbCreate403 = 1; tbEmCache = 1;
  assert(!debrid_resolve("DEADBEEF", -1, url, sizeof url));
  tbEmCache = 0;
  memset(hitTB, 0, sizeof hitTB);
  assert(debrid_resolve_chosen("DEADBEEF", -1, url, sizeof url, serv, sizeof serv, &pct) == 0);
  assert(hitTB[0] == 0 && hitTB[1] == 0);
  OK("manual pick respects an account without a plan");
  tbCreate403 = 0; tbEmCache = 1; pmEmCache = 1;
  debrid_forget();
}

// B3, record 1541: TorBox with createtorrent 403 x8 in the same search, and
// Premiumize only asked after each one.
static void torbox403(void) {
  char url[4096] = "", rec[64] = "";
  debrid_forget();
  debrid_set_key("torbox", K_TB);
  debrid_set_key("premiumize", K_PM);
  debrid_set_episode(2, 5);
  debrid_new_search();

  // ACCOUNT 403: the first torrent tries TorBox, gets 403, and falls to
  // Premiumize in the same call
  memset(hitTB, 0, sizeof hitTB); memset(hitPM, 0, sizeof hitPM);
  tbCreate403 = 3; pmEmCache = 1;
  assert(debrid_resolve("DEADBEEF", -1, url, sizeof url));
  assert(strstr(url, "a.pm.me"));
  assert(hitTB[1] == 1 && hitPM[0] == 1);
  assert(debrid_refuses(rec, sizeof rec));
  assert(!strcmp(rec, "TorBox 403"));
  // the following torrents of the SAME search don't even ask TorBox
  url[0] = 0;
  assert(debrid_resolve("DEADBEEF", -1, url, sizeof url));
  assert(debrid_resolve("DEADBEEF", -1, url, sizeof url));
  assert(hitTB[0] == 1 && hitTB[1] == 1);
  assert(hitPM[0] == 3);
  OK("TorBox account 403: stops in this search and moves on to Premiumize");

  // new search: TorBox is tried again (the account may have been fixed)
  debrid_new_search();
  assert(!debrid_refuses(rec, sizeof rec));
  tbCreate403 = 0;
  assert(debrid_resolve("DEADBEEF", -1, url, sizeof url));
  assert(strstr(url, "torbox.app"));
  assert(hitTB[1] == 2);
  OK("debrid_nova_busca esquece a recusa");

  // 403 that says "not cached" is about the TORRENT: the next one tries again
  debrid_new_search();
  memset(hitTB, 0, sizeof hitTB);
  tbCreate403 = 2; pmEmCache = 0;
  assert(!debrid_resolve("DEADBEEF", -1, url, sizeof url));
  assert(!debrid_resolve("DEADBEEF", -1, url, sizeof url));
  assert(hitTB[1] == 2);
  assert(!debrid_refuses(rec, sizeof rec));
  OK("'not cached' 403 doesn't block the service");
  tbCreate403 = 0; pmEmCache = 1;
  debrid_forget();
}

// ACCOUNT WITHOUT A PLAN, records 1731-1774: TorBox 403 PLAN_RESTRICTED_FEATURE
// and Premiumize "Account not premium.". Unlike the 403 above, it holds for the
// SESSION: a new search doesn't ask again, and with both like that debrid stops
// counting as active (streams.c discards the torrents without url).
static void noPlan(void) {
  char url[4096] = "", rec[64] = "";
  int i;
  debrid_forget();
  debrid_set_key("torbox", K_TB);
  debrid_set_key("premiumize", K_PM);
  debrid_new_search();
  memset(hitTB, 0, sizeof hitTB); memset(hitPM, 0, sizeof hitPM);
  tbCreate403 = 1; pmEmCache = 1; pmNoPlan = 0;
  assert(debrid_resolve("DEADBEEF", -1, url, sizeof url));   // PM still works
  assert(hitTB[1] == 1);
  assert(debrid_no_plan() == 2);                  // bit do TorBox
  assert(debrid_active());
  // new search does NOT return TorBox
  for (i = 0; i < 3; i++) { debrid_new_search(); url[0] = 0;
    assert(debrid_resolve("DEADBEEF", -1, url, sizeof url)); }
  assert(hitTB[0] == 1 && hitTB[1] == 1);
  assert(debrid_refuses(rec, sizeof rec) && !strcmp(rec, "TorBox free-plan"));
  OK("TorBox PLAN_RESTRICTED_FEATURE: out for the session, not just the search");

  // warning: only once
  assert(debrid_no_plan_new() == 2);
  assert(debrid_no_plan_new() == 0);
  assert(strstr(debrid_no_plan_phrase(2), "TorBox account is free"));
  OK("no-plan account warning goes out once per session");

  // Free Premiumize: directdl's 200 "Account not premium." is an ACCOUNT one
  pmNoPlan = 1;
  debrid_new_search();
  memset(hitPM, 0, sizeof hitPM);
  for (i = 0; i < 5; i++) { url[0] = 0; assert(!debrid_resolve("DEADBEEF", -1, url, sizeof url)); }
  assert(hitPM[1] == 1);                          // once, not five times
  assert(debrid_no_plan() == (2 | 4));
  assert(!debrid_active());
  assert(strstr(debrid_no_plan_phrase(4), "Premiumize account is free"));
  assert(strstr(debrid_no_plan_phrase(6), "debrid accounts are free"));
  assert(debrid_no_plan_new() == 4);
  OK("Premiumize 'Account not premium.': out for the session; no service, debrid inactive");

  // a NEW key for the service counts again (the person subscribed)
  debrid_set_key("premiumize", "outra-chave-pm");
  assert(!(debrid_no_plan() & 4));
  assert(debrid_active());
  pmNoPlan = 0; tbCreate403 = 0;
  debrid_forget();
  assert(!debrid_no_plan());
  OK("new key or logout clears the no-plan account");
}

static void premiumize(void) {
  char url[4096] = "";
  debrid_forget();
  memset(hitPM, 0, sizeof hitPM);
  debrid_set_key("premiumize", K_PM);
  assert(debrid_active());

  pmEmCache = 1;
  debrid_set_episode(2, 5);
  assert(debrid_resolve("deadbeef", -1, url, sizeof url));
  // "link" and not "stream_link" (the transcoded one)
  assert(!strcmp(url, "https://a.pm.me/dl/BBB/E05.mkv"));
  assert(hitPM[0] == 1 && hitPM[1] == 1);
  assert(strstr(bodyCacheCheckPM, "items%5B%5D=magnet%3A%3Fxt%3Durn%3Abtih%3Adeadbeef"));
  assert(strstr(bodyDirectdlPM, "src=magnet%3A%3Fxt%3Durn%3Abtih%3Adeadbeef"));
  OK("Premiumize: cache/check -> transfer/directdl, link do S02E05");

  debrid_set_episode(0, 0);
  url[0] = 0;
  assert(debrid_resolve("deadbeef", -1, url, sizeof url));
  assert(!strcmp(url, "https://a.pm.me/dl/AAA/E04.mkv"));   // maior video; sample.txt fora
  OK("Premiumize: filme escolhe o maior video");

  memset(hitPM, 0, sizeof hitPM);
  pmEmCache = 0; url[0] = 0;
  assert(!debrid_resolve("deadbeef", -1, url, sizeof url));
  assert(!url[0]);
  assert(hitPM[0] == 1 && hitPM[1] == 0);   // doesn't even get to ask for the link
  OK("Premiumize uncached returns 0 without asking for directdl");
  pmEmCache = 1;
}

static void order(void) {
  char url[4096] = "";
  // With TorBox and Premiumize both cached, TorBox wins: the order is fixed
  // (Real-Debrid, TorBox, Premiumize) so the log is predictable.
  debrid_forget();
  memset(hitPM, 0, sizeof hitPM);
  debrid_set_key("premiumize", K_PM);
  debrid_set_key("torbox", K_TB);
  debrid_set_episode(2, 5);
  assert(debrid_resolve("DEADBEEF", -1, url, sizeof url));
  assert(strstr(url, "torbox.app"));
  assert(hitPM[0] == 0);          // didn't even get to ask Premiumize
  OK("with two keys TorBox comes before Premiumize");

  // And with all three, Real-Debrid comes before everybody.
  debrid_set_key("realdebrid", K_RD);
  memset(hitTB, 0, sizeof hitTB);
  url[0] = 0;
  assert(debrid_resolve("DEADBEEF", -1, url, sizeof url));
  assert(strstr(url, "real-debrid.com"));
  assert(hitTB[0] == 0);
  OK("with the three keys Real-Debrid resolves first");

  debrid_forget();
  assert(!debrid_active());
}

static void parser(void) {
  Stream *v = NULL;
  int n = stream_extract(
    "{\"streams\":[{\"name\":\"Torrentio\",\"title\":\"Show S02E05 1080p\",\"infoHash\":\"abcdef0123\",\"fileIdx\":1},"
    "{\"name\":\"X\",\"externalUrl\":\"https://cdn/x.mp4\"},"
    "{\"name\":\"Y\",\"url\":\"magnet:?xt=urn:btih:ff\"},"
    "{\"name\":\"Z\",\"title\":\"cached\",\"clientResolve\":{\"type\":\"debrid\",\"service\":\"realdebrid\",\"infoHash\":\"0011\",\"isCached\":true}}]}",
    "Torrentio", &v);
  assert(n == 3);
  assert(!v[0].url[0] && !strcmp(v[0].infoHash, "abcdef0123") && v[0].fileIdx == 1);
  assert(!strcmp(v[1].url, "https://cdn/x.mp4") && !v[1].infoHash[0]);
  assert(!v[2].url[0] && !strcmp(v[2].infoHash, "0011"));
  free(v);
  OK("parser: infoHash no topo e em clientResolve, externalUrl, magnet fora");

  // "Not cached" marks that addons really send (records 1136/2191/2501: "⏳ UHD"
  // from AIOStreams; "[TB download]" from Torrentio).
  n = stream_extract(
    "{\"streams\":[{\"name\":\"\xe2\x8f\xb3 FHD\",\"url\":\"https://aio/p/1\"},"
    "{\"name\":\"\xe2\x9a\xa1 FHD\",\"url\":\"https://aio/p/2\"},"
    "{\"name\":\"[TB download] Torrentio\\n1080p\",\"url\":\"https://t/r/3\"},"
    "{\"name\":\"[TB+] Torrentio\\n1080p WEB-DL\",\"url\":\"https://t/r/4\"},"
    "{\"name\":\"Comet\",\"description\":\"Uncached\",\"url\":\"https://c/5\"}]}",
    "AIOStreams", &v);
  assert(n == 5);
  assert(v[0].outsideCache && !v[1].outsideCache && v[2].outsideCache && !v[3].outsideCache && v[4].outsideCache);
  free(v);
  OK("parser: marks uncached (⏳, [TB download], uncached) and not the cached one (⚡, [TB+])");

  n = stream_extract(
    "{\"streams\":[{\"name\":\"FrostStream\",\"title\":\"Auto\","
    "\"description\":\"Narcos: México\\nT03:E10\\nSpace\\nPortuguês\","
    "\"url\":\"https://cdn/frost.mp4\"},"
    "{\"name\":\"Narcos Mexico S03:E10\",\"provider\":\"AIOStreams\","
    "\"description\":\"4K · 19.9 Mbps\\nDebridio\","
    "\"url\":\"https://cdn/aio.mp4\"}]}",
    "AIOStreams | Idioma Original", &v);
  assert(n == 2);
  assert(!strcmp(v[0].title_text, "Auto"));
  assert(!strcmp(v[0].description, "Narcos: México\nT03:E10\nSpace\nPortuguês"));
  assert(!strcmp(v[1].provider, "AIOStreams"));
  assert(!strcmp(v[1].addonName, "AIOStreams | Idioma Original"));
  free(v);
  OK("parser: title and source lines, full addon name separate from the provider");
}

int main(void) {
  static char capt[200000];
  const char *fpath = "/tmp/nuvio-debrid-saida.txt";
  int old, f; FILE *was_read; size_t reads;

  // Captures the APP's stdout. Everything debrid.c prints goes to the file, and
  // at the end we check that no key came out through there. The OK() calls write
  // to stderr on purpose, so they stay visible.
  fflush(stdout);
  old = dup(1);
  f = open(fpath, O_RDWR | O_CREAT | O_TRUNC, 0600);
  assert(old >= 0 && f >= 0);
  assert(dup2(f, 1) >= 0);

  noKeys();
  realDebrid();
  torbox();
  torbox403();
  torboxP2P();
  noPlan();
  premiumize();
  order();
  parser();

  fflush(stdout);
  assert(dup2(old, 1) >= 0);
  close(old); close(f);

  was_read = fopen(fpath, "r");
  assert(was_read);
  reads = fread(capt, 1, sizeof capt - 1, was_read);
  capt[reads] = 0;
  fclose(was_read);
  remove(fpath);

  // NO KEY IN WHAT THE APP PRINTS. Holds for all three, and also for TorBox's
  // requestdl URL, which carries the token in the query because the API offers
  // no other way — it can't leak through a diagnostic printf.
  assert(!strstr(capt, K_RD));
  assert(!strstr(capt, K_TB));
  assert(!strstr(capt, K_PM));
  assert(!strstr(capt, "token="));
  assert(strstr(urlRequestdl, "token=" K_TB));   // the test actually went through there
  // nor the path of the three services' resolved URLs
  assert(!strstr(capt, "/d/QQ"));
  assert(!strstr(capt, "/dl/ZZZ"));
  assert(!strstr(capt, "/dl/BBB"));
  // but the host stays, which is what diagnoses which service answered
  assert(strstr(capt, "store-1.torbox.app"));
  assert(strstr(capt, "a.pm.me"));
  OK("no key and no link path goes out on the app's stdout");

  // THE 403 BODY IS IN THE LOG, with the line in the format searched for in D1,
  // and the key it carried became ***.
  assert(strstr(capt, "[debrid] TorBox createtorrent: HTTP 403 ("));
  assert(strstr(capt, "PLAN_RESTRICTED_FEATURE"));
  assert(strstr(capt, "key=***"));
  assert(strstr(capt, "Torrent is not cached."));
  assert(strstr(capt, "[debrid] TorBox: refused by the account (HTTP 403), off for the rest of this search"));
  assert(strstr(capt, "[debrid] TorBox: account without an API plan; off for the rest of the session"));
  assert(strstr(capt, "[debrid] Premiumize: account without an API plan; off for the rest of the session"));
  // the line searched for in D1 when someone says "P2P doesn't play"
  assert(strstr(capt, "[debrid] TorBox: deadbeef downloading on TorBox (37%, state=downloading); stays in the account, "));
  OK("403 body in the log, without the key");

  puts("debrid: tudo ok");
  return 0;
}
