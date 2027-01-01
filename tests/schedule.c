// AGENDA: reading the TMDB /tv/<id> body, the phrase the title screen
// writes, and the reminders on disk.
//
//   bash tests/schedule.sh
//
// It includes src/schedule.c on purpose, as tests/update.c does: `readBodyTv`
// is static — it is the real parse, the same that extras.c runs with the body coming
// from the network — and exposing it only for the test would be extra API. The .sh compiles everything
// EXCEPT src/schedule.c.
//
// WHERE THIS TEST WRITES, and why it checks that before anything else:
// a test in this repository has already overwritten the owner's real data. Here the .sh
// exports NUVIO_DADOS to a temporary folder and the first check is that
// data_dir() is EXACTLY it. If it is not, the test aborts without writing anything.
#include "trakt.h"
#include "trakt_watched.h"
// What Trakt says of a show, when the test wants to say it: -1 = the real ones answer.
static int saysTrakt = -1, saysAired, saysDone;
static int test_active(void) { return saysTrakt >= 0 || trakt_active(); }
static int test_known(void) { return saysTrakt >= 0 || trakt_watched_known(); }
static int test_progress(const char *id, int *aired, int *done) {
  if (saysTrakt < 0) return trakt_series_progress(id, aired, done);
  *aired = saysAired; *done = saysDone;
  return saysTrakt;
}
#define trakt_active test_active
#define trakt_watched_known test_known
#define trakt_series_progress test_progress
#include "../src/schedule.c"
#include "dropped.h"
#include "profiles.h"
#include "settings.h"
#include <assert.h>
#include <unistd.h>

static int failures = 0;
#define CHECK(c, ...) do { if (!(c)) { failures++; printf("FAILED: " __VA_ARGS__); printf("\n"); } } while (0)

static char *readFile(const char *name_str) {
  FILE *f = fopen(name_str, "rb"); long n; char *s; size_t was_read;
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
  s = malloc((size_t)n + 1);
  if (!s) { fclose(f); return NULL; }
  was_read = fread(s, 1, (size_t)n, f); s[was_read] = 0; fclose(f);
  return s;
}

// --- THE FAKE NETWORK -------------------------------------------------------
//
// schedule_net_test swaps the thread's GET. Each URL lands on a fixture by host and
// path; the rest is 404 — a request the test did not foresee shows up as
// "fonte=nenhuma" in the log and fails the checks, instead of going out to the
// internet. The counters are the proof of ORDER: with TMDB answering, Cinemeta
// must not have been called.
static int nCinemeta, nTrakt, nTmdb;
static int traktNoNext;   // 1 = /next_episode responde 204

static char *fakeDownload(const char *url, int seconds, const char *const *cab, int *st) {
  (void)seconds;
  *st = 404;
  if (strstr(url, "v3-cinemeta.strem.io/meta/series/")) {
    nCinemeta++;
    if (strstr(url, "tt10986410") || strstr(url, "tt5550001") ||
        strstr(url, "tt5550002") || strstr(url, "tt5550003")) {
      *st = 200; return readFile("tests/fixtures/cinemeta_serie_voltando.json"); }
    if (strstr(url, "tt0944947")) { *st = 200; return readFile("tests/fixtures/cinemeta_serie_encerrada.json"); }
    return NULL;
  }
  if (strstr(url, "api.trakt.tv/shows/")) {
    nTrakt++;
    // THE APP KEY MUST GO. Without it Trakt answers 403 — and the
    // test would fail silently on the real network.
    { int i, has = 0;
      for (i = 0; cab && cab[i]; i++) if (strstr(cab[i], "trakt-api-key: ")) has = 1;
      if (!has) { *st = 403; return NULL; } }
    if (strstr(url, "tt10986410/next_episode")) {
      if (traktNoNext) { *st = 204; return strdup(""); }
      *st = 200; return readFile("tests/fixtures/trakt_next_episode.json"); }
    if (strstr(url, "tt10986410/last_episode")) {
      *st = 200; return readFile("tests/fixtures/trakt_last_episode.json"); }
    return NULL;
  }
  if (strstr(url, "api.themoviedb.org/3/find/")) {
    nTmdb++; *st = 200; return strdup("{\"tv_results\":[{\"id\":93740}]}"); }
  if (strstr(url, "/tv/93740/season/3?")) {     // the last two came out together
    nTmdb++; *st = 200; return strdup("{\"episodes\":[{\"episode_number\":6,\"air_date\":\"2026-09-05\"},"
      "{\"episode_number\":7,\"air_date\":\"2026-09-12\"},{\"episode_number\":8,\"air_date\":\"2026-09-12\"},"
      "{\"episode_number\":9,\"air_date\":\"2026-09-19\"}]}"); }
  if (strstr(url, "api.themoviedb.org/3/tv/93740")) {
    nTmdb++; *st = 200; return readFile("tests/fixtures/tmdb_tv_voltando.json"); }
  return NULL;
}

// "Restart the app": forgets what is in RAM and forces a re-read from disk.
// It is the only honest way to prove the reminder SURVIVED — checking the
// variable that was just written proves nothing about the file.
static void restart(void) {
  profileLoaded = -1;
  nCache = 0;
  nReminders = 0;
  nList = 0; nFollows = 0;
  cacheDirty = 0;
  schedule_start();
}

int main(void) {
  const char *dirExpected = getenv("NUVIO_DADOS");
  char *j;

  data_start(".");

  // --- THE CHECK THAT COMES BEFORE EVERYTHING ---------------------------------
  if (!dirExpected || !dirExpected[0]) {
    printf("FAILED: NUVIO_DADOS isn't set. Run through tests/schedule.sh.\n");
    return 1;
  }
  if (strcmp(data_dir(), dirExpected)) {
    printf("FAILED: dados_dir() is [%s], expected [%s]. Aborting BEFORE writing.\n",
           data_dir(), dirExpected);
    return 1;
  }
  printf("dados em %s\n", data_dir());

  // Pinned clock: without this the test passes today and fails in two weeks, and the
  // failure would not be the code's.
  schedule_set_today("2026-09-16");

  // --- datas ---------------------------------------------------------------
  CHECK(schedule_days("2026-09-16") == 0, "hoje = 0");
  CHECK(schedule_days("2026-09-17") == 1, "amanha = 1");
  CHECK(schedule_days("2026-09-19") == 3, "19/09 = 3 dias");
  CHECK(schedule_days("2026-09-12") == -4, "12/09 = -4 dias");
  CHECK(schedule_days("2026-10-16") == 30, "um mes = 30 dias");
  CHECK(schedule_days("2027-09-16") == 365, "um ano = 365 dias");
  CHECK(schedule_days("") == AG_NO_DATA, "empty isn't a date");
  CHECK(schedule_days("a definir") == AG_NO_DATA, "text isn't a date");
  // Year rollover and leap year: the computation is civil, not mktime.
  schedule_set_today("2026-12-31");
  CHECK(schedule_days("2027-01-01") == 1, "31/12 -> 01/01 = 1 dia");
  schedule_set_today("2028-02-28");
  CHECK(schedule_days("2028-03-01") == 2, "2028 e bissexto: 28/02 -> 01/03 = 2");
  schedule_set_today("2026-09-16");

  // THE TEXT CHECKS ARE AGAINST i18n, and not against the Portuguese word
  // hardcoded here. The app runs in both languages and the translation table
  // is merged from outside this work; comparing with "hoje" would make the test
  // break the day the key enters the table and the build is in English.
  // What is proved is the PATH (the right key, the right function), not the word.
  { char q[80], esp[80];
    printf("build language: %s\n", settings_lang_english() ? "en" : "pt");
    schedule_when("2026-09-16", q, sizeof q);
    CHECK(!strcmp(q, i18n("hoje")), "when today: [%s]", q);
    schedule_when("2026-09-17", q, sizeof q);
    CHECK(!strcmp(q, i18n("tomorrow")), "when tomorrow: [%s]", q);
    schedule_when("2026-09-19", q, sizeof q);
    snprintf(esp, sizeof esp, i18n("in %d days"), 3);
    CHECK(!strcmp(q, esp), "when in 3 days: [%s] vs [%s]", q, esp);
    // Far away: the long-form date, through the SAME desc_data_long as the rest of the app.
    // This is the check that guarantees a second date formatter was not
    // born here — two diverge, and they diverge silently.
    schedule_when("2026-11-04", q, sizeof q);
    desc_data_long("2026-11-04", esp, sizeof esp);
    CHECK(!strcmp(q, esp), "when far = desc_data_extenso: [%s] vs [%s]", q, esp);
    CHECK(!strchr(q, '/'), "no numeric date: [%s]", q);
    if (!settings_lang_english())
      CHECK(!strcmp(q, "4 de novembro de 2026"), "por extenso em pt: [%s]", q); }

  // --- the calendar pieces -------------------------------------------------
  // The timeline draws the day numeral, the month as a header and the weekday
  // as support. Each piece is a slice of the date, and getting one wrong puts the numeral
  // of one day under the name of another month.
  CHECK(schedule_day("2026-09-16") == 16, "dia");
  CHECK(schedule_month("2026-09-16") == 9, "mes");
  CHECK(schedule_year("2026-09-16") == 2026, "ano");
  CHECK(schedule_day("not a date") == 0, "dia de entrada invalida");
  // 16/09/2026 is a WEDNESDAY. Checked against the calendar, not against the
  // function: a weekday formula tested against itself passes wrong.
  CHECK(schedule_week("2026-09-16") == 3, "quarta, veio %d", schedule_week("2026-09-16"));
  CHECK(schedule_week("2026-09-20") == 0, "domingo, veio %d", schedule_week("2026-09-20"));
  CHECK(schedule_week("2026-09-19") == 6, "sabado, veio %d", schedule_week("2026-09-19"));
  CHECK(schedule_week("lixo") == -1, "semana de entrada invalida");
  CHECK(!strcmp(schedule_month_name(9), "setembro"), "nome do mes 9: [%s]", schedule_month_name(9));
  CHECK(schedule_month_name(0)[0] == 0 && schedule_month_name(13)[0] == 0, "month out of range");
  CHECK(schedule_week_name(-1)[0] == 0 && schedule_week_name(7)[0] == 0, "week out of range");

  // --- how long to go, in short form for ANY distance ----------------------
  // Unlike schedule_when: from one week on it returns the long-form date,
  // which on the timeline is already drawn in the numeral beside it.
  { char f[64];
    schedule_missing("2026-09-16", f, sizeof f);
    CHECK(!strcmp(f, i18n("hoje")), "falta hoje: [%s]", f);
    schedule_missing("2026-09-17", f, sizeof f);
    CHECK(!strcmp(f, i18n("tomorrow")), "falta amanha: [%s]", f);
    schedule_missing("2026-09-20", f, sizeof f);
    CHECK(strstr(f, "4") != NULL, "falta 4 dias: [%s]", f);
    // 04/11/2026 is 49 days: exactly SEVEN weeks.
    schedule_missing("2026-11-04", f, sizeof f);
    CHECK(strstr(f, "7") != NULL, "falta 7 semanas: [%s]", f);
    printf("falta (04/11): %s\n", f);
    // 16/03/2027 is 181 days: six months. Must not fall into "in 25 weeks".
    schedule_missing("2027-03-16", f, sizeof f);
    CHECK(strstr(f, "6") != NULL, "falta 6 meses: [%s]", f);
    printf("falta (16/03/27): %s\n", f);
    // A date that HAS ALREADY PASSED has no wait: its station shows status, not a
    // countdown. Returning "em -3 dias" would be the usual invented metadata.
    schedule_missing("2026-09-10", f, sizeof f);
    CHECK(f[0] == 0, "the past has no time left: [%s]", f);
    schedule_missing("lixo", f, sizeof f);
    CHECK(f[0] == 0, "invalid input has no time left: [%s]", f); }

  // --- status, in both spellings ------------------------------------------
  CHECK(schedule_status_of("Returning Series") == AG_RETURNING, "TMDB Returning Series");
  CHECK(schedule_status_of("returning series") == AG_RETURNING, "Trakt returning series");
  CHECK(schedule_status_of("continuing") == AG_RETURNING, "Trakt continuing");
  CHECK(schedule_status_of("Ended") == AG_FINISHED, "TMDB Ended");
  CHECK(schedule_status_of("ended") == AG_FINISHED, "Trakt ended");
  CHECK(schedule_status_of("Canceled") == AG_CANCELLED, "TMDB Canceled");
  CHECK(schedule_status_of("Cancelled") == AG_CANCELLED, "spelling with two l's");
  CHECK(schedule_status_of("In Production") == AG_PRODUCTION, "In Production");
  CHECK(schedule_status_of("Planned") == AG_PRODUCTION, "Planned");
  CHECK(schedule_status_of("") == AG_UNKNOWN, "empty = unknown");
  CHECK(schedule_status_of("Quem Sabe") == AG_UNKNOWN, "status novo = desconhecida");

  // --- RETURNING SERIES: the date comes from the body, with no request at all -
  j = readFile("tests/fixtures/tmdb_tv_voltando.json");
  CHECK(j != NULL, "fixture tmdb_tv_voltando.json");
  if (j) {
    const AgItem *r;
    char phrase[200];
    readBodyTv("tt10255564", "Fundação", j);
    free(j);
    r = schedule_log("tt10255564");
    CHECK(r != NULL, "registered the returning series");
    if (r) {
      CHECK(!strcmp(r->dataNext, "2026-09-19"), "air_date do proximo: [%s]", r->dataNext);
      CHECK(r->season == 3, "temporada 3, veio %d", r->season);
      CHECK(r->episode2 == 9, "episodio 9, veio %d", r->episode2);
      CHECK(!strcmp(r->nameEp, "The Last Empress"), "nome do episodio: [%s]", r->nameEp);
      // THE LAST EPISODE MUST NOT BECOME THE NEXT. Both blocks have
      // `air_date` and `name`; reading the wrong one would put 12/09 (past) as the premiere.
      CHECK(!strcmp(r->dataUlt, "2026-09-12"), "ultimo ao ar: [%s]", r->dataUlt);
      CHECK(r->status == AG_RETURNING, "situacao voltando, veio %d", r->status);
      // THE FIVE FIELDS THE PARSE USED TO THROW AWAY. They come from the SAME body and are
      // what the Agenda timeline draws. One test per field because each
      // comes from a different place in the JSON, and whoever breaks one does not break
      // the others — the symptom would be one row of the screen going blank.
      CHECK(!strcmp(r->synopsis, "O Império responde."), "sinopse do proximo: [%s]", r->synopsis);
      CHECK(!strcmp(r->kindEp, "standard"), "episode_type do proximo: [%s]", r->kindEp);
      CHECK(!strcmp(r->net, "Apple TV+"), "networks[0].name: [%s]", r->net);
      // the EPISODE's runtime, and not episode_run_time — which in this fixture is "[]",
      // the real case of a series whose TMDB has no average duration.
      CHECK(r->duration == 58, "runtime do proximo, veio %d", r->duration);
      CHECK(r->seasons == 3, "number_of_seasons, veio %d", r->seasons);
      // "standard" is NOT a milestone: an ordinary episode has nothing to announce, and
      // writing "Episódio" there would be noise dressed as data.
      { char m[80];
        CHECK(!schedule_milestone(r, m, sizeof m), "standard doesn't become a milestone: [%s]", m); }
      { char ap[200];
        schedule_support(r, ap, sizeof ap);
        CHECK(strstr(ap, "Apple TV+") != NULL, "apoio traz a rede: [%s]", ap);
        CHECK(strstr(ap, "58") != NULL, "apoio traz a duracao: [%s]", ap);
        printf("apoio (volta): %s\n", ap); }
      // THE SYNOPSIS CROSSES THE DISK. The cache is TSV and the new fields went to
      // the END of the line; if writing and reading disagree, the screen comes out
      // without a synopsis and nobody finds out until looking at a capture.
      { const AgItem *r2;
        restart();
        r2 = schedule_log("tt10255564");
        CHECK(r2 && !strcmp(r2->synopsis, "O Império responde."),
                "sinopse sobreviveu ao disco: [%s]", r2 ? r2->synopsis : "(nulo)");
        CHECK(r2 && r2->duration == 58 && r2->seasons == 3,
                "duracao e temporadas sobreviveram ao disco"); }
      // NEW EPISODE (new_episode.c): the last aired episode's NUMBER is kept and
      // survives the disk; "today" is 09-16, S3E8 aired 09-12.
      { int t = 0, e = 0;
        CHECK(schedule_ep_recent("tt10255564", 7, &t, &e), "S3E8 saiu ha 4 dias");
        CHECK(t == 3 && e == 8, "ultimo ao ar = S3E8, veio S%dE%d", t, e);
        CHECK(!schedule_ep_recent("tt10255564", 3, &t, &e), "outside the 3-day window");
        CHECK(schedule_ep_recent("tt10255564:3:9", 7, &t, &e), "id composto tambem"); }
    }
    CHECK(schedule_phrase("tt10255564", phrase, sizeof phrase), "there is a sentence for the returning series");
    printf("frase (volta): %s\n", phrase);
    { char esp[200], q[80];
      schedule_when("2026-09-19", q, sizeof q);
      snprintf(esp, sizeof esp, i18n("Next episode S%dE%d · %s"), 3, 9, q);
      CHECK(!strcmp(phrase, esp), "frase do proximo: [%s] vs [%s]", phrase, esp); }
    // The COMPOSITE episode id ("tt...:3:9") must land on the same record.
    CHECK(schedule_log("tt10255564:3:9") != NULL, "id composto acha a serie");
  }

  // --- ENDED SERIES: says it ended, does NOT show a premiere date ---------
  j = readFile("tests/fixtures/tmdb_tv_encerrada.json");
  CHECK(j != NULL, "fixture tmdb_tv_encerrada.json");
  if (j) {
    const AgItem *r;
    char phrase[200];
    readBodyTv("tt0903747", "Breaking Bad", j);
    free(j);
    r = schedule_log("tt0903747");
    CHECK(r != NULL, "registrou a serie encerrada");
    if (r) {
      // THIS IS THE CENTRAL CHECK OF THE WORK: next_episode_to_air is null,
      // and the record MUST be left without a date. Falling back to `last_episode_to_air`
      // here would show "próximo episódio em 2013" on a series that ended.
      CHECK(r->dataNext[0] == 0, "ended has no next date: [%s]", r->dataNext);
      CHECK(r->status == AG_FINISHED, "situacao encerrada, veio %d", r->status);
      CHECK(!strcmp(r->dataUlt, "2013-09-29"), "ultimo ao ar: [%s]", r->dataUlt);
      // WITH NO NEXT, the synopsis and the type come from the LAST — and it is the only
      // true thing that can be said of a series that ended.
      CHECK(!strcmp(r->synopsis, "O acerto de contas."), "sinopse do ultimo: [%s]", r->synopsis);
      CHECK(r->duration == 55, "runtime do ultimo, veio %d", r->duration);
      { char m[80];
        CHECK(schedule_milestone(r, m, sizeof m), "finale vira marco");
        printf("marco (encerrada): %s\n", m); }
    }
    CHECK(schedule_phrase("tt0903747", phrase, sizeof phrase), "there is a sentence for the ended one");
    printf("frase (encerrada): %s\n", phrase);
    { char esp[200], q[80];
      schedule_when("2013-09-29", q, sizeof q);
      snprintf(esp, sizeof esp, i18n("Show ended · last episode on %s"), q);
      // The phrase MUST be the "ended" branch's — not the next episode's
      // with the last one's date in its place, which is the error to be prevented.
      CHECK(!strcmp(phrase, esp), "ended sentence: [%s] vs [%s]", phrase, esp); }
    { char esp[200], q[80];
      schedule_when("2013-09-29", q, sizeof q);
      snprintf(esp, sizeof esp, i18n("Next episode S%dE%d · %s"), 5, 16, q);
      CHECK(strcmp(phrase, esp) != 0, "doesn't promise a next episode: [%s]", phrase); }
    CHECK(!schedule_can_remember("tt0903747"), "ended doesn't get a reminder button");
  }

  // --- SERIE CANCELADA -----------------------------------------------------
  j = readFile("tests/fixtures/tmdb_tv_cancelada.json");
  CHECK(j != NULL, "fixture tmdb_tv_cancelada.json");
  if (j) {
    const AgItem *r;
    char phrase[200];
    readBodyTv("tt9999991", "Série Cancelada", j);
    free(j);
    r = schedule_log("tt9999991");
    CHECK(r && r->dataNext[0] == 0, "canceled has no next date");
    CHECK(r && r->status == AG_CANCELLED, "situacao cancelada");
    CHECK(schedule_phrase("tt9999991", phrase, sizeof phrase), "there is a sentence for the canceled one");
    printf("frase (cancelada): %s\n", phrase);
    { char esp[200], q[80];
      schedule_when("2023-05-26", q, sizeof q);
      snprintf(esp, sizeof esp, i18n("Show cancelled · last episode on %s"), q);
      CHECK(!strcmp(phrase, esp), "canceled sentence: [%s] vs [%s]", phrase, esp); }
    CHECK(!schedule_can_remember("tt9999991"), "canceled doesn't get a reminder button");
  }

  // A series that returns but has no announced date: the phrase exists and does NOT invent
  // any day. It is the case TMDB returns between seasons.
  schedule_register("tt7777777", "Entre temporadas", "", "Returning Series",
                   0, 0, "", "", "2026-05-02");
  { char phrase[200];
    CHECK(schedule_phrase("tt7777777", phrase, sizeof phrase), "there is a sentence for 'no date'");
    printf("sentence (no date): %s\n", phrase);
    CHECK(!strcmp(phrase, i18n("No date announced for the next episode")),
            "says there is no date: [%s]", phrase);
    CHECK(!schedule_can_remember("tt7777777"), "no date doesn't get a button"); }

  // Unknown title: there is NO phrase. The line disappears, instead of inventing.
  { char phrase[200];
    CHECK(!schedule_phrase("tt0000001", phrase, sizeof phrase), "title without a record has no sentence");
    CHECK(phrase[0] == 0, "e a frase sai vazia"); }

  // --- REMINDER: turns on, and survives a restart --------------------------
  CHECK(schedule_can_remember("tt10255564"), "data futura permite lembrete");
  CHECK(schedule_toggle_reminder("tt10255564") == 1, "ligou o lembrete");
  CHECK(schedule_reminder("tt10255564") == 1, "lembrete ligado em memoria");
  restart();
  CHECK(schedule_reminder("tt10255564") == 1, "lembrete SOBREVIVEU ao reinicio");
  { const AgItem *r = schedule_log("tt10255564");
    CHECK(r != NULL, "o cache tambem sobreviveu");
    CHECK(r && !strcmp(r->dataNext, "2026-09-19"),
            "with the date: [%s]", r ? r->dataNext : "(nulo)"); }

  // Desligar tambem grava.
  CHECK(schedule_toggle_reminder("tt10255564") == 0, "desligou o lembrete");
  restart();
  CHECK(schedule_reminder("tt10255564") == 0, "desligado SOBREVIVEU ao reinicio");
  schedule_toggle_reminder("tt10255564");   // turn on again for the rest

  // --- PER-PROFILE ISOLATION ----------------------------------------------
  // Profile 2 must see neither profile 1's reminder nor its calendar.
  // On a living-room TV this is not a detail: it is another person's series list.
  CHECK(profiles_active() == 1, "the test starts on profile 1 (got %d)", profiles_active());
  profiles_set_active(2);
  restart();
  CHECK(schedule_reminder("tt10255564") == 0, "profile 2 does NOT see profile 1's reminder");
  CHECK(schedule_log("tt10255564") == NULL, "profile 2 does NOT see profile 1's cache");
  schedule_register("tt1520211", "The Walking Dead", "", "Ended", 0, 0, "", "",
                   "2022-11-20");
  CHECK(schedule_log("tt1520211") != NULL, "profile 2 writes its own");

  profiles_set_active(1);
  restart();
  CHECK(schedule_reminder("tt10255564") == 1, "profile 1 gets its reminder back");
  CHECK(schedule_log("tt1520211") == NULL, "profile 1 does NOT see what profile 2 wrote");

  // --- EXPIRED REMINDER ----------------------------------------------------
  // The calendar is built from the catalog, and the test runs without any catalog: what
  // holds the line up here is the third schedule_build source — whoever has a
  // reminder enters the list even if the catalog has not published.
  schedule_register("tt10255564", "Fundação", "", "Returning Series", 3, 9,
                   "The Last Empress", "2026-09-16", "2026-09-12");
  schedule_build();
  { const AgItem *dev[4];
    int q = schedule_due(dev, 4);
    CHECK(q == 1, "um lembrete vencido hoje, veio %d", q);
    if (q == 1) CHECK(!strcmp(dev[0]->imdb, "tt10255564"), "e o certo");
    schedule_mark_notified("tt10255564");
    q = schedule_due(dev, 4);
    CHECK(q == 0, "notified only once, got %d", q);
    // Postponed after all: it comes out on another day, and is told then.
    schedule_register("tt10255564", NULL, NULL, "Returning Series", 3, 9, "The Last Empress", "2026-09-26", "2026-09-12");
    schedule_build();
    CHECK(schedule_due(dev, 4) == 0, "postponed: not out yet");
    schedule_set_today("2026-09-26");
    watched_ep_set("tt10255564", 3, 8, 1);
    schedule_build();
    CHECK(schedule_due(dev, 4) == 1, "and on its new day it is told");
    watched_ep_forget();
    schedule_set_today("2026-09-16"); }

  // A still-future date does not expire.
  schedule_register("tt10255564", NULL, NULL, "Returning Series", 3, 9,
                   "The Last Empress", "2026-09-19", "2026-09-12");
  schedule_build();
  { const AgItem *dev[4];
    CHECK(schedule_due(dev, 4) == 0, "future date isn't due"); }

  // --- CALENDAR ORDER ------------------------------------------------------
  // Those with a date come before those without, from the nearest to the
  // furthest. It is what makes the screen a calendar and not a list.
  schedule_register("tt2222222", "Later", "", "Returning Series", 1, 2, "",
                   "2026-10-20", "");
  schedule_register("tt3333333", "Antes", "", "Returning Series", 1, 5, "",
                   "2026-09-17", "");
  schedule_register("tt4444444", "Acabou", "", "Ended", 0, 0, "", "", "2020-01-01");
  { int i;
    for (i = 0; i < nReminders; i++) { }   /* nothing: only the reminders pull the list */
    schedule_toggle_reminder("tt2222222");
    schedule_toggle_reminder("tt3333333");
    schedule_build();
    CHECK(schedule_n() >= 3, "o calendario montou %d linhas", schedule_n());
    { int pA = -1, pD = -1, pF = -1;
      for (i = 0; i < schedule_n(); i++) {
        const AgItem *it = schedule_list(i);
        if (!strcmp(it->imdb, "tt3333333")) pA = i;
        if (!strcmp(it->imdb, "tt2222222")) pD = i;
        if (!strcmp(it->imdb, "tt4444444")) pF = i;
      }
      CHECK(pA >= 0 && pD >= 0, "both with a date went in");
      CHECK(pA < pD, "17/09 before 20/10 (%d < %d)", pA, pD);
      if (pF >= 0) CHECK(pD < pF, "no date after the dated ones (%d < %d)", pD, pF); } }

  // =========================================================================
  // NO TMDB KEY: the owner's Samsung Agenda (22/09/2026)
  // =========================================================================
  // The TMDB setting comes turned off for people arriving from the web app. Before this
  // revision the thread returned at once and the series was left without name, poster and
  // date. Now Cinemeta answers by itself.
  schedule_net_test(fakeDownload);
  CHECK(!desc_key_tmdb()[0], "the test starts WITHOUT a TMDB key");
  CHECK(!trakt_active(), "and without Trakt");
  nCinemeta = nTrakt = nTmdb = 0;
  fetchSeries("tt10986410", "", "", 0, desc_key_tmdb(), "2026-09-16");
  CHECK(nCinemeta == 1 && nTrakt == 0 && nTmdb == 0,
          "no key and no Trakt: ONE request, to Cinemeta (cm=%d tr=%d tm=%d)", nCinemeta, nTrakt, nTmdb);
  { const AgItem *r = schedule_log("tt10986410");
    CHECK(r != NULL, "Cinemeta registrou a serie");
    if (r) {
      // NEXT BY DATE, and not by vector order: in the T4E8 fixture (23/09)
      // comes BEFORE T4E7 (10/09, past), and the special T0E3 (17/09) is earlier
      // than both but is season 0.
      CHECK(!strcmp(r->dataNext, "2026-09-23"), "next by date: [%s]", r->dataNext);
      CHECK(r->season == 4 && r->episode2 == 8, "T4E8, veio T%dE%d", r->season, r->episode2);
      CHECK(!strcmp(r->nameEp, "Follow the Anger"), "nome do episodio: [%s]", r->nameEp);
      CHECK(!strcmp(r->dataUlt, "2026-09-10"), "ultimo = maior data passada: [%s]", r->dataUlt);
      // What was missing on the screen: a name in place of "TV Show" and a poster in place
      // of the gray rectangle. "small" goes up to "medium", the rest of the app's URL.
      CHECK(!strcmp(r->title_text, "Ted Lasso"), "series name: [%s]", r->title_text);
      CHECK(!strcmp(r->poster, "https://images.metahub.space/poster/medium/tt10986410/img"),
              "cartaz do Cinemeta: [%s]", r->poster);
      CHECK(r->status == AG_RETURNING, "Continuing = voltando, veio %d", r->status);
      CHECK(!strcmp(r->genre_name, "Comedy"), "genero: [%s]", r->genre_name);
      CHECK(r->duration == 30, "runtime \"30 min\", veio %d", r->duration);
      CHECK(r->seasons == 4, "seasons by the highest season, got %d", r->seasons);
      CHECK(!strcmp(r->synopsis, "As Greyhounds enfrentam um reves."), "sinopse: [%s]", r->synopsis);
      CHECK(schedule_can_remember("tt10986410"), "data do Cinemeta permite lembrete");
    }
    // The genre crosses the disk: it is the NEW field at the end of the TSV line.
    restart();
    r = schedule_log("tt10986410");
    CHECK(r && !strcmp(r->genre_name, "Comedy") && !strcmp(r->title_text, "Ted Lasso"),
            "genero e nome sobreviveram ao disco: [%s]", r ? r->genre_name : "(nulo)"); }

  // Ended per Cinemeta: no future video IS the claim that there is no
  // next — and the old date that was in the cache must vanish.
  schedule_register("tt0944947", "", "", "Returning Series", 9, 1, "Velho", "2026-10-01", "");
  fetchSeries("tt0944947", "", "", 0, "", "2026-09-16");
  { const AgItem *r = schedule_log("tt0944947");
    char phrase[200];
    CHECK(r && r->dataNext[0] == 0, "ended per Cinemeta: no next [%s]", r ? r->dataNext : "");
    CHECK(r && r->status == AG_FINISHED, "Ended = encerrada");
    CHECK(r && !strcmp(r->dataUlt, "2019-05-20"), "ultimo: [%s]", r ? r->dataUlt : "");
    CHECK(r && !strcmp(r->title_text, "Game of Thrones"), "nome: [%s]", r ? r->title_text : "");
    CHECK(schedule_phrase("tt0944947", phrase, sizeof phrase) && strstr(phrase, "2019"),
            "ended sentence with the last one: [%s]", phrase); }

  // A series that NO source knows: nothing written. Without a record,
  // needsFetch tries again on the next opening instead of freezing for 12 h.
  fetchSeries("tt0000404", "", "", 0, "", "2026-09-16");
  CHECK(schedule_log("tt0000404") == NULL, "no source = nothing stored");

  // THE REAL THREAD, end to end: queue built on the main thread, search on the
  // thread, and schedule_updating() goes back to 0 at the end.
  // The thread reads the FOLLOWED list (segue), not the visible one.
  nFollows = 0;
  memset(&follows[0], 0, sizeof follows[0]);
  snprintf(follows[0].imdb, sizeof follows[0].imdb, "tt5550001");
  nFollows = 1;
  nCinemeta = 0;
  schedule_update_consecutive();
  { int k; for (k = 0; k < 500 && schedule_updating(); k++) usleep(10000); }
  CHECK(!schedule_updating(), "o fio terminou");
  CHECK(nCinemeta == 1, "the thread asked Cinemeta without a key (got %d)", nCinemeta);
  { const AgItem *r = schedule_log("tt5550001");
    CHECK(r && !strcmp(r->dataNext, "2026-09-23") && r->poster[0] && r->title_text[0],
            "o fio gravou data, cartaz e nome"); }
  // Fresh record = no thread (and no request) on the next opening.
  nCinemeta = 0;
  schedule_update_consecutive();
  CHECK(!schedule_updating() && nCinemeta == 0, "fresh: nothing requested");

  // --- TRAKT ON: it decides the dates, Cinemeta fills in -------------------
  // TZ pinned: `first_aired` is a UTC instant and becomes the DAY ON THE TV'S CLOCK.
  // 2026-09-23T01:00Z in Sao Paulo is 22/09 at 22:00 — slicing the string would give
  // 23, and tonight's episode would show up as "tomorrow".
  setenv("TZ", "America/Sao_Paulo", 1); tzset();
  trakt_set("token-de-teste", "cliente-de-teste");
  CHECK(trakt_active(), "Trakt linked for the test");
  nCinemeta = nTrakt = nTmdb = 0;
  fetchSeries("tt10986410", "", "", 0, "", "2026-09-16");
  CHECK(nTrakt == 2 && nCinemeta == 1 && nTmdb == 0,
          "Trakt (next+last) and Cinemeta to complete (tr=%d cm=%d tm=%d)", nTrakt, nCinemeta, nTmdb);
  { const AgItem *r = schedule_log("tt10986410");
    CHECK(r && !strcmp(r->dataNext, "2026-09-22"), "Trakt date in the TV's time zone: [%s]", r ? r->dataNext : "");
    CHECK(r && !strcmp(r->dataUlt, "2026-09-15"), "Trakt's last in the TV's time zone: [%s]", r ? r->dataUlt : "");
    CHECK(r && !strcmp(r->synopsis, "As Greyhounds enfrentam um reves (Trakt)."), "sinopse do Trakt: [%s]", r ? r->synopsis : "");
    CHECK(r && r->duration == 52, "runtime do Trakt, veio %d", r ? r->duration : -1);
    CHECK(r && !strcmp(r->kindEp, "finale"), "season_finale vira finale: [%s]", r ? r->kindEp : "");
    CHECK(r && !strcmp(r->title_text, "Ted Lasso") && r->poster[0], "nome e cartaz do Cinemeta"); }
  // 204 = Trakt CLAIMS there is no next, and Cinemeta must not invent
  // one with its own date.
  traktNoNext = 1;
  fetchSeries("tt10986410", "", "", 0, "", "2026-09-16");
  { const AgItem *r = schedule_log("tt10986410");
    CHECK(r && r->dataNext[0] == 0, "204 do Trakt ganha do Cinemeta: [%s]", r ? r->dataNext : ""); }
  traktNoNext = 0;
  trakt_forget();

  // --- WITH A KEY: TMDB keeps leading -------------------------------------
  desc_tmdb_set("0123456789abcdef0123456789abcdef");
  if (!desc_key_tmdb()[0]) {
    CHECK(0, "desc_chave_tmdb() empty after desc_tmdb_definir (TMDB setting off in the test?)");
  } else {
    nCinemeta = nTrakt = nTmdb = 0;
    fetchSeries("tt10255564", "", "", 0, desc_key_tmdb(), "2026-09-16");
    CHECK(nTmdb == 3 && nCinemeta == 0 && nTrakt == 0,
            "with a key: only TMDB (find, tv, the season that is news), no Cinemeta (tm=%d cm=%d tr=%d)", nTmdb, nCinemeta, nTrakt);
    { const AgItem *r = schedule_log("tt10255564");
      CHECK(r && !strcmp(r->dataNext, "2026-09-19"), "data do TMDB: [%s]", r ? r->dataNext : "");
      CHECK(r && !strcmp(r->net, "Apple TV+"), "rede so o TMDB tem: [%s]", r ? r->net : "");
      CHECK(r && !strcmp(r->genre_name, "Sci-Fi & Fantasy"), "genres[0].name do TMDB: [%s]", r ? r->genre_name : "");
      CHECK(r && strstr(r->poster, "image.tmdb.org"), "cartaz do TMDB: [%s]", r ? r->poster : "");
      restart();
      r = schedule_log("tt10255564");
      CHECK(r && r->lastT == 3 && r->lastE == 8 && r->firstE == 7 && !r->opens,
            "episodes 7 and 8 on one day, from the disk: S%dE%d first %d opens %d",
            r ? r->lastT : -1, r ? r->lastE : -1, r ? r->firstE : -1, r ? r->opens : -1); }
    // Weeks later that day is no news: one request less.
    nTmdb = 0;
    fetchSeries("tt10255564", "", "", 0, desc_key_tmdb(), "2026-10-16");
    CHECK(nTmdb == 2, "old news isn't asked about, got %d", nTmdb);
  }
  schedule_net_test(NULL);

  // =========================================================================
  // MOVIES AND WHAT THE SCHEDULE HIDES (Roro, 12/08/2026)
  // =========================================================================
  { // TMDB /movie with release_dates: the region's theatrical and digital days.
    const char *body_text =
      "{\"title\":\"Filme X\",\"status\":\"Post Production\",\"runtime\":121,"
      "\"poster_path\":\"/x.jpg\",\"release_date\":\"2026-12-01\","
      "\"genres\":[{\"id\":1,\"name\":\"Drama\"}],"
      "\"release_dates\":{\"results\":["
      "{\"iso_3166_1\":\"FR\",\"release_dates\":[{\"release_date\":\"2026-11-20T00:00:00.000Z\",\"type\":3}]},"
      "{\"iso_3166_1\":\"US\",\"release_dates\":[{\"release_date\":\"2026-12-19T00:00:00.000Z\",\"type\":3},"
      "{\"release_date\":\"2027-02-03T00:00:00.000Z\",\"type\":4},"
      "{\"release_date\":\"2026-12-02T00:00:00.000Z\",\"type\":1}]}]}}";
    AgSearch b;
    char next[12], ult[12];
    int lanc;
    memset(&b, 0, sizeof b);
    CHECK(tmdbMovieRead(&b, body_text, "US"), "corpo de filme lido");
    CHECK(!strcmp(b.cinema, "2026-12-19"), "US theatrical, not the premiere or France: [%s]", b.cinema);
    CHECK(!strcmp(b.digital, "2027-02-03"), "digital US: [%s]", b.digital);
    CHECK(!strcmp(b.title_text, "Filme X") && b.duration == 121, "titulo e duracao");
    decideMovie(&b, "2026-12-09", next, &lanc, ult);
    CHECK(!strcmp(next, "2026-12-19") && lanc == AG_LANC_CINEMA, "before theaters: theaters [%s] %d", next, lanc);
    decideMovie(&b, "2027-01-10", next, &lanc, ult);
    CHECK(!strcmp(next, "2027-02-03") && lanc == AG_LANC_DIGITAL, "entre os dois: streaming [%s] %d", next, lanc);
    CHECK(!strcmp(ult, "2026-12-19"), "o cinema passou: [%s]", ult);
    decideMovie(&b, "2027-03-01", next, &lanc, ult);
    CHECK(!next[0] && lanc == AG_LANC_NONE, "after both: nothing to show");
    b.digital[0] = 0;
    decideMovie(&b, "2027-01-10", next, &lanc, ult);
    CHECK(!next[0] && lanc == AG_LANC_EM_POSTER, "in theaters, no streaming date (%d)", lanc);
    memset(&b, 0, sizeof b);
    CHECK(tmdbMovieRead(&b, body_text, "FR") && !strcmp(b.cinema, "2026-11-20"), "regiao FR: [%s]", b.cinema);
    CHECK(!strcmp(b.digital, "2027-02-03"), "no digital in FR: the US one [%s]", b.digital); }

  { // THE REMINDER OF A MOVIE'S PAGE: until the digital release, with or without its day.
    AgSearch b;
    char day[12];
    const AgItem *due[4];
    memset(&b, 0, sizeof b);
    b.source2 = "tmdb"; b.knowsDigital = 1;
    snprintf(b.title_text, sizeof b.title_text, "Movie Y");
    snprintf(b.cinema, sizeof b.cinema, "2026-12-25");
    snprintf(b.digital, sizeof b.digital, "2027-02-14");
    schedule_set_today("2026-12-09");
    registerMovie("tt7000001", "Movie Y", &b, "2026-12-09");
    CHECK(schedule_digital_to_come("tt7000001", day) && !strcmp(day, "2027-02-14"), "before theaters, the digital day: [%s]", day);
    schedule_set_today("2027-01-20");
    registerMovie("tt7000001", "Movie Y", &b, "2027-01-20");
    CHECK(schedule_digital_to_come("tt7000001", day) && !strcmp(day, "2027-02-14"), "in theaters, the digital day: [%s]", day);
    restart();
    CHECK(schedule_digital_to_come("tt7000001", day) && !strcmp(day, "2027-02-14"), "the day is on disk: [%s]", day);
    schedule_set_today("2027-02-14");
    CHECK(!schedule_digital_to_come("tt7000001", day), "on the day it is out");
    b.digital[0] = 0;
    schedule_set_today("2027-01-20");
    registerMovie("tt7000001", "Movie Y", &b, "2027-01-20");
    CHECK(schedule_digital_to_come("tt7000001", day) && !day[0], "in theaters with no day yet: [%s]", day);
    snprintf(b.cinema, sizeof b.cinema, "1994-10-14");
    registerMovie("tt7000002", "Old one", &b, "2027-01-20");
    CHECK(!schedule_digital_to_come("tt7000002", NULL), "an old movie without a digital day is out");
    CHECK(!schedule_digital_to_come("tt7000003", NULL), "no record: nothing to say");
    // Only a recent one is asked about.
    schedule_net_test(fakeDownload);
    nCinemeta = nTrakt = nTmdb = 0;
    schedule_look_up_movie("tt7000004", "Old one", 0, 1994);
    CHECK(!triedRecent("tt7000004"), "1994: not asked");
    schedule_look_up_movie("tt7000001", "Movie Y", 0, 2026);
    CHECK(!triedRecent("tt7000001"), "a fresh record: not asked");
    // Its day is the bell's, never the "new episode" card.
    snprintf(b.cinema, sizeof b.cinema, "2027-01-20");
    registerMovie("tt7000001", "Movie Y", &b, "2027-01-20");
    schedule_toggle_reminder("tt7000001");
    schedule_build();
    { int q = schedule_due(due, 4), i;
      for (i = 0; i < q; i++) CHECK(!due[i]->movie, "a movie is not a due episode: %s", due[i]->imdb); }
    schedule_toggle_reminder("tt7000001");
    schedule_net_test(NULL);
    schedule_set_today(NULL); }

  // =========================================================================
  // REMINDED WITHOUT ASKING (Roro, 2026-12-31)
  // =========================================================================
  { AgDrop v[8];
    AgSearch b;
    CatItem ci;
    const char *id = "tt8800001";
#define DROP(what, wanted) do { int q_; schedule_build(); q_ = schedule_drops(v, 8, AG_DROP_DAYS); \
      CHECK(q_ == 1 && v[0].state == (wanted), "%s: %d, state %d", what, q_, q_ ? v[0].state : -1); } while (0)
#define NO_DROP(what) do { schedule_build(); CHECK(schedule_drops(v, 8, AG_DROP_DAYS) == 0, "%s", what); } while (0)
    nReminders = 0; nCache = 0; writeReminders(); watched_ep_forget();
    schedule_set_today("2027-02-10");
    memset(&ci, 0, sizeof ci);
    snprintf(ci.imdb, sizeof ci.imdb, "%s", id);
    snprintf(ci.title_text, sizeof ci.title_text, "A show");
    snprintf(ci.kind, sizeof ci.kind, "series");
    saved_set(&ci, 1);

    // Season 2 begins today; season 1 had 8 episodes.
    schedule_register(id, "A show", "", "Returning Series", 2, 1, "Back", "2027-02-10", "2026-03-01");
    schedule_register_ult(id, 1, 8);
    schedule_build();
    CHECK(schedule_reminder(id), "saved: its reminder is on");
    DROP("season 1 not watched", AG_DROP_BEHIND);
    watched_ep_set(id, 1, 7, 1);
    DROP("all but its finale", AG_DROP_BEHIND);
    watched_ep_set(id, 1, 8, 1);
    DROP("season 1 watched", AG_DROP_DUE);
    CHECK(v[0].opens && v[0].season == 2 && v[0].first == 1, "and it is the new season");
    dropped_add(id);                                  // given up on, and still saved
    NO_DROP("dropped: not a word");
    CHECK(!schedule_reminder(id) && !schedule_can_remember(id), "dropped: no reminder to turn on either");
    dropped_back(id);
    DROP("back again: it is told", AG_DROP_DUE);
    schedule_set_today("2027-02-09");
    NO_DROP("the day before: nothing");
    schedule_set_today("2027-02-10");

    // The next week. The record knows what came out as "last" now.
    schedule_set_today("2027-02-17");
    memset(&b, 0, sizeof b);
    snprintf(b.status, sizeof b.status, "Returning Series");
    snprintf(b.dataUlt, sizeof b.dataUlt, "2027-02-17"); b.ultT = 2; b.ultE = 2; b.firstE = 2;
    snprintf(b.dataNext, sizeof b.dataNext, "2027-02-24"); b.temp = 2; b.ep = 3;
    writeSearch(id, "A show", &b);
    DROP("episode 1 not watched: not a word about 2", AG_DROP_BEHIND);
    watched_ep_set(id, 2, 1, 1);
    DROP("episode 1 watched: 2 is told", AG_DROP_DUE);
    CHECK(!v[0].opens && v[0].first == 2 && v[0].last == 2, "episode 2, and only it");
    watched_ep_set(id, 2, 2, 1);
    DROP("2 watched somewhere else", AG_DROP_SEEN);
    schedule_set_today("2027-02-24");
    DROP("3 is out, the record is a week old", AG_DROP_DUE);
    CHECK(v[0].first == 3, "episode 3, got %d", v[0].first);
    schedule_set_today("2027-03-20");
    NO_DROP("a month later it is no news");

    // A whole season on one day: one reminder, by the season before it.
    memset(&b, 0, sizeof b);
    snprintf(b.status, sizeof b.status, "Returning Series");
    snprintf(b.dataUlt, sizeof b.dataUlt, "2027-03-19");
    b.ultT = 3; b.ultE = 8; b.firstE = 1; b.opens = 1; b.before = 3;
    writeSearch(id, "A show", &b);
    DROP("season 2 not finished", AG_DROP_BEHIND);
    // Trakt's count from before the season came out: some left, and fewer than came out now.
    saysTrakt = 2; saysAired = 11; saysDone = 10;
    DROP("one left on Trakt, from the season before", AG_DROP_BEHIND);
    saysAired = saysDone = 0;
    DROP("Trakt with no answer", AG_DROP_BEHIND);
    saysTrakt = 1; saysAired = saysDone = 11;
    DROP("all watched on Trakt, which numbers it otherwise", AG_DROP_DUE);
    saysTrakt = -1;
    watched_ep_set(id, 2, 3, 1);
    restart();
    DROP("season 2 watched, season 3 is out whole", AG_DROP_DUE);
    CHECK(v[0].opens && v[0].first == 1 && v[0].last == 8, "eight episodes, one reminder");
    // TMDB says "out" when the day begins; Trakt knows the hour.
    b.lastAt = daysOfIso("2027-03-21") * 86400LL;
    writeSearch(id, "A show", &b);
    NO_DROP("its hour hasn't come");
    b.lastAt = 0;
    writeSearch(id, "A show", &b);

    // Turned off for this one show, across a restart, and on again.
    CHECK(schedule_toggle_reminder(id) == 0 && !schedule_reminder(id), "turned off");
    restart();
    NO_DROP("off: not a word");
    CHECK(!schedule_reminder(id), "still off after a restart");
    CHECK(schedule_toggle_reminder(id) == 1 && nReminders == 0, "on again, as everything");
    DROP("and it is told", AG_DROP_DUE);
    // Unsaved, and nothing of it was started here: no reminder.
    saved_set(&ci, 0);
    CHECK(!schedule_reminder(id), "unsaved: off at once");
    NO_DROP("unsaved: not a word");

    // The very first episode of a saved show has nothing before it.
    snprintf(ci.imdb, sizeof ci.imdb, "tt8800002"); saved_set(&ci, 1);
    schedule_register("tt8800002", "New one", "", "Returning Series", 1, 1, "Pilot", "2027-03-20", "");
    DROP("a show that begins", AG_DROP_DUE);
    schedule_register("tt8800002", "New one", "", "Returning Series", 1, 2, "Two", "2027-03-20", "2027-03-13");
    schedule_register_ult("tt8800002", 1, 1);
    DROP("and its second one, with the first not watched", AG_DROP_BEHIND);
    saved_set(&ci, 0);

    // Asked for on a show nobody follows: the first thing that comes out is told whatever was
    // watched, and from then on it goes by the same rule.
    schedule_register("tt8800003", "Asked", "", "Returning Series", 4, 5, "Five", "2027-03-22", "2027-03-15");
    CHECK(schedule_toggle_reminder("tt8800003") == 1, "asked for");
    schedule_set_today("2027-03-22");
    DROP("asked: told", AG_DROP_DUE);
    CHECK(!v[0].told, "not said yet");
    schedule_mark_notified("tt8800003");
    restart();
    DROP("the same day, after it was said", AG_DROP_DUE);
    CHECK(v[0].told, "said already: not new again");
    schedule_register("tt8800003", "Asked", "", "Returning Series", 4, 6, "Six", "2027-03-29", "2027-03-22");
    schedule_set_today("2027-03-29");
    DROP("the next one, with that one not watched", AG_DROP_BEHIND);
    nReminders = 0; watched_ep_forget();
    schedule_set_today(NULL); }

  { // The Schedule's filter.
    AgItem it;
    schedule_set_today("2026-12-09");
    memset(&it, 0, sizeof it); it.known = 1; it.started = 1;
    it.status = AG_FINISHED; snprintf(it.dataUlt, sizeof it.dataUlt, "2026-12-01");
    CHECK(!visible(&it), "encerrada fica fora");
    it.status = AG_CANCELLED;
    CHECK(!visible(&it), "cancelada fica fora");
    it.status = AG_FINISHED; snprintf(it.dataNext, sizeof it.dataNext, "2026-12-20");
    CHECK(visible(&it), "ended with the finale still to come stays");
    memset(&it, 0, sizeof it); it.known = 1; it.started = 1; it.status = AG_RETURNING;
    snprintf(it.dataUlt, sizeof it.dataUlt, "2025-06-01");
    CHECK(visible(&it), "voltando, ultimo ha 6 meses: fica");
    snprintf(it.dataUlt, sizeof it.dataUlt, "2023-06-01");
    CHECK(!visible(&it), "voltando, ultimo ha 3 anos: fora");
    it.status = AG_PRODUCTION;
    CHECK(visible(&it), "em producao fica");
    it.started = 0;
    CHECK(!visible(&it), "never started (only on the list): out");
    it.reminder = 1;
    CHECK(!visible(&it), "the reminder everything has doesn't bring it in");
    it.asked = 1;
    CHECK(visible(&it), "with a reminder stays even without starting");
    it.reminder = it.asked = 0; it.started = 1;
    it.status = AG_UNKNOWN; it.dataUlt[0] = 0;
    CHECK(!visible(&it), "unknown with nothing: out");
    it.known = 0;
    CHECK(visible(&it), "not fetched yet: stays (fetching)");
    memset(&it, 0, sizeof it); it.known = 1; it.movie = 1;
    CHECK(!visible(&it), "filme lancado: fora");
    it.lanc = AG_LANC_EM_POSTER;
    CHECK(visible(&it), "filme em cartaz: fica");
    { AgItem show; memset(&show, 0, sizeof show); show.status = AG_RETURNING;
      it.status = AG_UNKNOWN;
      CHECK(keyOrder(&it) < keyOrder(&show), "in theaters: before the shows with no date"); }
    it.lanc = AG_LANC_DIGITAL; snprintf(it.dataNext, sizeof it.dataNext, "2027-01-05");
    CHECK(visible(&it), "movie with streaming to come: stays");
    schedule_set_today(NULL); }

  if (failures) { printf("FAILED: %d\n", failures); return 1; }
  puts("PASS: agenda (datas, situacao, parse do TMDB, lembretes, perfis).");
  return 0;
}
