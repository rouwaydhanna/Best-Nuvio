#include "schedule.h"
#include "dropped.h"
#include "data.h"
#include "profiles.h"
#include "catalog.h"
#include "progress.h"
#include "discovery.h"
#include "lang.h"
#include "net.h"
#include "js.h"
#include "air_date.h"
#include "trakt.h"
#include "trakt_watched.h"
#include "watched_ep.h"
#include "saved.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <pthread.h>

// ---------------------------------------------------------------------------
// STATE
//
// Two files per profile, for the same reason as fileirasui-p<N>.txt: on a
// living-room TV one person's calendar is not another's, and the reminder
// even less so. Profile <= 0 (nobody has chosen yet) uses the name without a suffix.
//
//   agenda-p<N>.txt     CACHE of what TMDB said. Re-obtainable: losing it only
//                       costs one request. That is why it goes through data_write_light.
//   lembretes-p<N>.txt  THE OWNER'S INTENT. Not re-obtainable from anywhere —
//                       it goes through data_write, the atomic one, like the session.
// ---------------------------------------------------------------------------
#define AG_CACHE_MAX 320

typedef struct {
  char imdb[24];
  char title_text[160];
  char poster[512];
  int  status;
  int  season, episode2;
  char nameEp[120];
  char dataNext[12];
  char dataUlt[12];
  long long watched;        // time(NULL) of the record; 0 = never
  // The five from the same /tv/<id> body. See the note in schedule.h: they came in
  // because the Agenda screen needed more than title and day, and they came for free.
  char synopsis[400];
  char kindEp[24];
  char net[64];
  int  duration;
  int  seasons;
  // First genre of the series (TMDB genres[0].name or Cinemeta genres[0]). It
  // only shows on screen when the CATALOG does not have the item — the series
  // that came from progress or from a reminder and that, without this, was left
  // with an empty support line. Last field of the TSV line, per the writeCache rule.
  char genre_name[48];
  // Season/episode of the LAST aired episode (dataUlt), for the Home's "New
  // episode" tag: with only the date, "did you watch it?" has no answer.
  // Appended after genero in the TSV line; older lines read 0 (unknown).
  int  ultT, ultE;
  // AIRING INSTANT of the next episode (UTC seconds), from Trakt's first_aired,
  // and the S/E it belongs to: valid only while temporada/episodio still match,
  // so a date that moved on (another source, the title page) never keeps a stale
  // time. premiereT = -1: asked Trakt, it had no instant. TSV fields 19-21.
  long long premiere;
  int  premiereT, premiereE;
  // MOVIE record (fields 22-23): filme = 1, lanc = AgLanc of dataNext (or
  // AG_LANC_EM_POSTER with no dataNext). dataUlt = the latest release that passed.
  int  movie, lanc;
  char digital[12];     // field 24: AgItem.digital
  // Fields 25-30: AgItem.firstE, opens, before, the S/E of the last episode they
  // were read for, and AgItem.lastAt. Another last episode since then = not known.
  int  firstE, opens, before, dropT, dropE;
  long long lastAt;
} AgReg;

static AgReg cache[AG_CACHE_MAX];
static int   nCache;
static int   cacheDirty;

// What was said about a title's reminder (schedule.h). `notified`:
//   REM_OFF    turned off;
//   REM_ASKED  asked for on the day `data`: whatever comes out from then on is told;
//   REM_TOLD   what came out on the day `data` was told.
// A postponed episode comes out on another day, so it is told again by itself.
// Files from before 2.23.0 have no REM_OFF, and in `data` the next date.
enum { REM_OFF = -1, REM_ASKED = 0, REM_TOLD = 1 };
typedef struct { char imdb[24]; char data[12]; int notified; } AgReminder;
#define AG_REMIND_MAX 120
static AgReminder reminders[AG_REMIND_MAX];
static int nReminders;

static AgItem list[AG_MAX];
static int    nList;
// EVERYTHING FOLLOWED, before the Schedule's filter (ended shows, movies with
// no release to come). The lookup thread and the bell read this one, so an
// ended show is still refreshed (a revival) and its finale still rings.
static AgItem follows[AG_MAX];
static int    nFollows;

static int profileLoaded = -1;
static char todayForced[12];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int threadLive;

// ---------------------------------------------------------------------------
// datas
// ---------------------------------------------------------------------------
static int ehIso(const char *s) {
  int i;
  if (!s || strlen(s) < 10) return 0;
  for (i = 0; i < 10; i++) {
    if (i == 4 || i == 7) { if (s[i] != '-') return 0; }
    else if (s[i] < '0' || s[i] > '9') return 0;
  }
  return 1;
}

// Days since 1970-01-01 by the civil formula (Howard Hinnant). It does NOT use
// mktime on purpose: mktime interprets the date in the DEVICE's time zone, and
// on a TV the time zone is usually wrong — "premieres today" would become
// "premieres tomorrow" because of a badly configured -03:00. Here the
// computation is purely calendar, which is what a premiere date is.
static long daysCivil(int a, int m, int d) {
  long y = a;
  long was, yoe, doy, doe;
  y -= m <= 2;
  was = (y >= 0 ? y : y - 399) / 400;
  yoe = y - was * 400;                                    // [0, 399]
  doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;   // [0, 365]
  doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;            // [0, 146096]
  return was * 146097 + doe - 719468;
}

static long daysOfIso(const char *s) {
  int a, m, d;
  if (!ehIso(s)) return 0;
  a = (s[0]-'0')*1000 + (s[1]-'0')*100 + (s[2]-'0')*10 + (s[3]-'0');
  m = (s[5]-'0')*10 + (s[6]-'0');
  d = (s[8]-'0')*10 + (s[9]-'0');
  if (m < 1 || m > 12 || d < 1 || d > 31) return 0;
  return daysCivil(a, m, d);
}

void schedule_set_today(const char *iso) {
  if (iso && ehIso(iso)) snprintf(todayForced, sizeof todayForced, "%.10s", iso);
  else todayForced[0] = 0;
}

const char *schedule_today(void) {
  static char today[12];
  static time_t last;
  time_t now;
  struct tm tmv;
  if (todayForced[0]) return todayForced;
  now = time(NULL);
  // ONE CONVERSION PER SECOND. The Agenda screen calls schedule_days/schedule_when
  // dozens of times per frame and each one went through localtime_r, which in
  // the TV's libc looks up the time zone on every call; the day does not change
  // within the same second.
  if (now == last && today[0]) return today;
  last = now;
  // localtime is right HERE and only here: "today" for whoever is looking at the
  // TV is the day on its clock. The comparison between two dates is already civil (daysOfIso).
  if (!localtime_r(&now, &tmv)) { today[0] = 0; return today; }
  snprintf(today, sizeof today, "%04d-%02d-%02d",
           tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday);
  return today;
}

int schedule_days(const char *iso) {
  long a, b;
  if (!ehIso(iso)) return AG_NO_DATA;
  a = daysOfIso(iso);
  b = daysOfIso(schedule_today());
  if (!a || !b) return AG_NO_DATA;
  return (int)(a - b);
}

void schedule_when(const char *iso, char *dst, size_t size) {
  int d;
  if (!dst || !size) return;
  dst[0] = 0;
  d = schedule_days(iso);
  if (d == AG_NO_DATA) return;
  // Near = a word; far = the full date. The cutoff at 7 days is the same as the
  // web's episode panel: within the week the day of the week does not help on a
  // TV (nobody checks the calendar), the COUNT does.
  if (d == 0)      snprintf(dst, size, "%s", i18n("hoje"));
  else if (d == 1) snprintf(dst, size, "%s", i18n("tomorrow"));
  else if (d > 1 && d <= 7) snprintf(dst, size, i18n("in %d days"), d);
  else if (d == -1) snprintf(dst, size, "%s", i18n("ontem"));
  // Full date — the SAME function as the rest of the app (discovery.c), which
  // already translates the month and the word order. There is no second date
  // formatter here on purpose: two diverge, and they diverge silently.
  else desc_data_long(iso, dst, size);
}

// ---------------------------------------------------------------------------
// the calendar pieces
//
// The timeline draws the day as a large numeral, the month as a section header
// and the day of the week as support. They are three cuts of the SAME date, and
// they live here for the reason schedule_when already records: a second date
// formatter diverges, and it diverges silently.
// ---------------------------------------------------------------------------
int schedule_day(const char *iso) {
  if (!ehIso(iso)) return 0;
  return (iso[8] - '0') * 10 + (iso[9] - '0');
}
int schedule_month(const char *iso) {
  if (!ehIso(iso)) return 0;
  return (iso[5] - '0') * 10 + (iso[6] - '0');
}
int schedule_year(const char *iso) {
  if (!ehIso(iso)) return 0;
  return (iso[0]-'0')*1000 + (iso[1]-'0')*100 + (iso[2]-'0')*10 + (iso[3]-'0');
}

int schedule_week(const char *iso) {
  long d;
  if (!ehIso(iso)) return -1;
  d = daysOfIso(iso);
  if (!d) return -1;
  // 1970-01-01 was a THURSDAY (4, counting Sunday = 0). C's negative remainder
  // forces the "+ 7" before the second modulo — without it a date before 1970
  // would return a negative index and read outside the table of names.
  return (int)(((d % 7) + 4 + 7) % 7);
}

const char *schedule_month_name(int month) {
  // THE SAME as desc_data_long, byte for byte: the translation table already
  // has these keys and a second list here would be the one that gets left behind.
  static const char *MONTH[12] = {
    "janeiro", "fevereiro", "mar\xc3\xa7o", "abril", "maio", "junho",
    "julho", "agosto", "setembro", "outubro", "novembro", "dezembro"
  };
  if (month < 1 || month > 12) return "";
  return MONTH[month - 1];
}

const char *schedule_week_name(int day) {
  // ABBREVIATED on purpose: the full name does not fit under the day numeral and,
  // on the timeline, the day of the week is support — whoever looks for "when"
  // has already read "em 3 dias" (in 3 days) next to it.
  // The "\xc3\xa1" of "s\xc3\xa1b" closes in its OWN string: in C the hexadecimal escape is
  // greedy and "\xc3\xa1b" would be read as ONE character 0xA1B, not as "\xc3\xa1" plus 'b'.
  static const char *NO[7] = { "dom", "seg", "ter", "qua", "qui", "sex", ("s\xc3\xa1" "b") };
  if (day < 0 || day > 6) return "";
  return NO[day];
}

void schedule_missing(const char *iso, char *dst, size_t size) {
  int d;
  if (!dst || !size) return;
  dst[0] = 0;
  d = schedule_days(iso);
  if (d == AG_NO_DATA || d < 0) return;
  if (d == 0)      { snprintf(dst, size, "%s", i18n("hoje")); return; }
  if (d == 1)      { snprintf(dst, size, "%s", i18n("amanh\xc3\xa3")); return; }
  // Under two weeks in days: "em 1 semanas" (in 1 weeks) read as a typo.
  if (d < 14)      { snprintf(dst, size, i18n("in %d days"), d); return; }
  // ROUNDS DOWN, and the exact date is drawn next to it in the numeral: what this
  // phrase does is give the SCALE of the wait from afar ("weeks" versus
  // "months"), not replace the day. Rounding to the nearest would make
  // "in 2 months" appear over a 45-day numeral, which reads as an error.
  if (d < 56)      { snprintf(dst, size, i18n("in %d weeks"), d / 7); return; }
  { int m = d / 30;
    if (m < 2) m = 2;
    snprintf(dst, size, i18n("in %d months"), m); }
}

int schedule_milestone(const AgItem *it, char *dst, size_t size) {
  if (!dst || !size) return 0;
  dst[0] = 0;
  if (!it || !it->kindEp[0]) return 0;
  // TMDB's `episode_type` has four values and three of them are milestones. It is
  // NOT inferred from the episode number: a season with 8, 10 or 23 episodes has
  // no predictable "last", and a series that changes size between seasons would
  // make the inference lie precisely in the season the owner is on.
  if (!strcmp(it->kindEp, "premiere"))
    snprintf(dst, size, "%s", i18n("Season premiere"));
  else if (!strcmp(it->kindEp, "finale"))
    snprintf(dst, size, "%s", i18n("Season finale"));
  else if (!strcmp(it->kindEp, "mid_season"))
    snprintf(dst, size, "%s", i18n("Midseason return"));
  else return 0;
  return 1;
}

void schedule_support(const AgItem *it, char *dst, size_t size) {
  size_t u = 0;
  if (!dst || !size) return;
  dst[0] = 0;
  if (!it) return;
  // " \xc2\xb7 " is the middle dot that the rest of the app uses as a meta separator.
  // The first piece goes in without it — always joining and then trimming the
  // start has already left an orphan separator on the left of another screen in
  // this repository.
  if (it->net[0])
    u += (size_t)snprintf(dst + u, size - u, "%s", it->net);
  if (it->duration > 0 && u + 1 < size)
    u += (size_t)snprintf(dst + u, size - u, "%s", u ? " \xc2\xb7 " : "");
  if (it->duration > 0 && u < size)
    u += (size_t)snprintf(dst + u, size - u, i18n("%d min"), it->duration);
  if (it->seasons > 0 && u + 1 < size)
    u += (size_t)snprintf(dst + u, size - u, "%s", u ? " \xc2\xb7 " : "");
  if (it->seasons > 0 && u < size)
    snprintf(dst + u, size - u,
             it->seasons == 1 ? i18n("%d season") : i18n("%d seasons"),
             it->seasons);
}

// ---------------------------------------------------------------------------
// situacao
// ---------------------------------------------------------------------------
static int prefixSame(const char *s, const char *p) {
  size_t i;
  for (i = 0; p[i]; i++) {
    char a = s[i], b = p[i];
    if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
    if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
    if (a != b) return 0;
  }
  return 1;
}

AgStatus schedule_status_of(const char *raw) {
  if (!raw || !raw[0]) return AG_UNKNOWN;
  // Both spellings: TMDB writes "Returning Series" and "Canceled"; Trakt writes
  // everything in lowercase and uses "canceled" too. "Cancelled" with two l's
  // shows up in old TMDB bodies — both go in.
  if (prefixSame(raw, "returning")) return AG_RETURNING;
  if (prefixSame(raw, "continuing")) return AG_RETURNING;   // grafia do Trakt
  if (prefixSame(raw, "cancel"))    return AG_CANCELLED;
  if (prefixSame(raw, "ended"))     return AG_FINISHED;
  if (prefixSame(raw, "in produc")) return AG_PRODUCTION;
  if (prefixSame(raw, "post produc")) return AG_PRODUCTION;   // filmes
  if (prefixSame(raw, "planned"))   return AG_PRODUCTION;
  if (prefixSame(raw, "upcoming"))  return AG_PRODUCTION;
  if (prefixSame(raw, "pilot"))     return AG_PRODUCTION;
  return AG_UNKNOWN;
}

// ---------------------------------------------------------------------------
// arquivos
// ---------------------------------------------------------------------------
static const char *file(const char *base) {
  static char name_str[64];
  int p = profiles_active();
  if (p <= 0) { snprintf(name_str, sizeof name_str, "%s.txt", base); return name_str; }
  snprintf(name_str, sizeof name_str, "%s-p%d.txt", base, p);
  return name_str;
}

// TSV field: tab and line break become a space. A title with a tab inside
// splits the line in two and the next file reads garbage.
static void clean(char *dst, size_t size, const char *s) {
  size_t i = 0;
  if (!size) return;
  if (!s) { dst[0] = 0; return; }
  for (; s[i] && i + 1 < size; i++)
    dst[i] = (s[i] == '\t' || s[i] == '\n' || s[i] == '\r') ? ' ' : s[i];
  dst[i] = 0;
}

// Next field of the line, up to the tab. Returns the pointer to after the
// separator, or NULL at the end of the line.
static const char *field(const char *p, char *dst, size_t size) {
  size_t i = 0;
  if (!size) return NULL;
  if (!p) { dst[0] = 0; return NULL; }
  while (p[i] && p[i] != '\t' && p[i] != '\n') i++;
  { size_t n = i < size - 1 ? i : size - 1;
    memcpy(dst, p, n); dst[n] = 0; }
  if (p[i] == '\t') return p + i + 1;
  return NULL;
}

// THE NEW FIELDS GO AT THE END OF THE LINE, and that is not tidiness: `field()`
// returns NULL when the line ends and the following readers receive "" without
// error. An agenda-p<N>.txt written by the previous version is still read — it
// loses the synopsis and gets it back on the thread's next pass. Inserting in
// the MIDDLE would silently shift all the following fields, and the symptom
// would be a date in place of the episode name.
#define AG_LINE_BYTES 1600

static void writeCache(void) {
  char *txt;
  size_t cap = (size_t)nCache * AG_LINE_BYTES + 64, used = 0;
  int i;
  if (!cacheDirty) return;
  txt = malloc(cap);
  if (!txt) return;
  txt[0] = 0;
  for (i = 0; i < nCache; i++) {
    char t[160], po[512], ne[120], si[400], re[64], ge[48];
    clean(t, sizeof t, cache[i].title_text);
    clean(po, sizeof po, cache[i].poster);
    clean(ne, sizeof ne, cache[i].nameEp);
    clean(si, sizeof si, cache[i].synopsis);
    clean(re, sizeof re, cache[i].net);
    clean(ge, sizeof ge, cache[i].genre_name);
    used += (size_t)snprintf(txt + used, cap - used,
                              "%s\t%s\t%s\t%d\t%d\t%d\t%s\t%s\t%s\t%lld"
                              "\t%s\t%s\t%s\t%d\t%d\t%s\t%d\t%d"
                              "\t%lld\t%d\t%d\t%d\t%d\t%s\t%d\t%d\t%d\t%d\t%d\t%lld\n",
                              cache[i].imdb, t, po, cache[i].status,
                              cache[i].season, cache[i].episode2, ne,
                              cache[i].dataNext, cache[i].dataUlt,
                              cache[i].watched,
                              si, cache[i].kindEp, re,
                              cache[i].duration, cache[i].seasons, ge,
                              cache[i].ultT, cache[i].ultE,
                              cache[i].premiere, cache[i].premiereT, cache[i].premiereE,
                              cache[i].movie, cache[i].lanc, cache[i].digital,
                              cache[i].firstE, cache[i].opens, cache[i].before,
                              cache[i].dropT, cache[i].dropE, cache[i].lastAt);
    if (used + AG_LINE_BYTES >= cap) break;
  }
  data_write_light(file("agenda"), txt);
  free(txt);
  cacheDirty = 0;
}

static void readCache(void) {
  char *s = data_read(file("agenda"));
  const char *p;
  nCache = 0;
  if (!s) return;
  p = s;
  while (*p && nCache < AG_CACHE_MAX) {
    AgReg r;
    char n[24];
    const char *q = p;
    memset(&r, 0, sizeof r);
    q = field(q, r.imdb, sizeof r.imdb);
    q = field(q, r.title_text, sizeof r.title_text);
    q = field(q, r.poster, sizeof r.poster);
    q = field(q, n, sizeof n); r.status = atoi(n);
    q = field(q, n, sizeof n); r.season = atoi(n);
    q = field(q, n, sizeof n); r.episode2 = atoi(n);
    q = field(q, r.nameEp, sizeof r.nameEp);
    q = field(q, r.dataNext, sizeof r.dataNext);
    q = field(q, r.dataUlt, sizeof r.dataUlt);
    q = field(q, n, sizeof n); r.watched = atoll(n);
    q = field(q, r.synopsis, sizeof r.synopsis);
    q = field(q, r.kindEp, sizeof r.kindEp);
    q = field(q, r.net, sizeof r.net);
    q = field(q, n, sizeof n); r.duration = atoi(n);
    q = field(q, n, sizeof n); r.seasons = atoi(n);
    q = field(q, r.genre_name, sizeof r.genre_name);
    q = field(q, n, sizeof n); r.ultT = atoi(n);
    q = field(q, n, sizeof n); r.ultE = atoi(n);
    q = field(q, n, sizeof n); r.premiere = atoll(n);
    q = field(q, n, sizeof n); r.premiereT = atoi(n);
    q = field(q, n, sizeof n); r.premiereE = atoi(n);
    q = field(q, n, sizeof n); r.movie = atoi(n);
    q = field(q, n, sizeof n); r.lanc = atoi(n);
    q = field(q, r.digital, sizeof r.digital);
    q = field(q, n, sizeof n); r.firstE = atoi(n);
    q = field(q, n, sizeof n); r.opens = atoi(n);
    q = field(q, n, sizeof n); r.before = atoi(n);
    q = field(q, n, sizeof n); r.dropT = atoi(n);
    q = field(q, n, sizeof n); r.dropE = atoi(n);
    q = field(q, n, sizeof n); r.lastAt = atoll(n);
    (void)q;
    if (r.imdb[0]) cache[nCache++] = r;
    while (*p && *p != '\n') p++;
    if (*p == '\n') p++;
  }
  free(s);
}

static void writeReminders(void) {
  char txt[AG_REMIND_MAX * 48 + 8];
  size_t used = 0;
  int i;
  txt[0] = 0;
  for (i = 0; i < nReminders; i++)
    used += (size_t)snprintf(txt + used, sizeof txt - used, "%s\t%s\t%d\n",
                              reminders[i].imdb, reminders[i].data,
                              reminders[i].notified);
  data_write(file("lembretes"), txt);
}

static void readReminders(void) {
  char *s = data_read(file("lembretes"));
  const char *p;
  nReminders = 0;
  if (!s) return;
  p = s;
  while (*p && nReminders < AG_REMIND_MAX) {
    AgReminder l;
    char n[16];
    const char *q = p;
    memset(&l, 0, sizeof l);
    q = field(q, l.imdb, sizeof l.imdb);
    q = field(q, l.data, sizeof l.data);
    if (q) { field(q, n, sizeof n); l.notified = atoi(n); }
    if (l.imdb[0]) reminders[nReminders++] = l;
    while (*p && *p != '\n') p++;
    if (*p == '\n') p++;
  }
  free(s);
}

void schedule_start(void) {
  int p = profiles_active();
  if (p == profileLoaded) return;
  pthread_mutex_lock(&lock);
  cacheDirty = 0;
  profileLoaded = p;
  readCache();
  readReminders();
  pthread_mutex_unlock(&lock);
  nList = 0; nFollows = 0;
}

void schedule_reload(void) {
  pthread_mutex_lock(&lock); profileLoaded = -1; pthread_mutex_unlock(&lock);
  schedule_start();
}

void schedule_forget(void) {
  int p;
  pthread_mutex_lock(&lock);
  nCache = 0; nReminders = 0; nList = 0; nFollows = 0; cacheDirty = 0;
  data_erase("agenda.txt");
  data_erase("lembretes.txt");
  for (p = 1; p <= 8; p++) {
    char name_str[48];
    snprintf(name_str, sizeof name_str, "agenda-p%d.txt", p);    data_erase(name_str);
    snprintf(name_str, sizeof name_str, "lembretes-p%d.txt", p); data_erase(name_str);
  }
  profileLoaded = -1;
  pthread_mutex_unlock(&lock);
}

// ---------------------------------------------------------------------------
// registro
// ---------------------------------------------------------------------------
static AgReg *findLocked(const char *imdb) {
  int i;
  if (!imdb || !imdb[0]) return NULL;
  for (i = 0; i < nCache; i++)
    if (!strcmp(cache[i].imdb, imdb)) return &cache[i];
  return NULL;
}

// The id the app uses for an episode is composite ("tt123:4:9"). The agenda
// record is the SERIES' — cut at the first ':'.
static void seriesOf(char *dst, size_t size, const char *imdb) {
  size_t i = 0;
  if (!size) return;
  if (!imdb) { dst[0] = 0; return; }
  while (imdb[i] && imdb[i] != ':' && i + 1 < size) { dst[i] = imdb[i]; i++; }
  dst[i] = 0;
}

// The record for `id`, created when missing. Call with the lock held.
static AgReg *getLocked(const char *id) {
  AgReg *r = findLocked(id);
  if (r) return r;
  if (nCache >= AG_CACHE_MAX) {
    // Cap hit: discard the OLDEST record, which is the one that costs least to
    // fetch again. Without this rule the cache froze at the first full state
    // and new series never got in.
    int i, worst = 0;
    for (i = 1; i < nCache; i++)
      if (cache[i].watched < cache[worst].watched) worst = i;
    r = &cache[worst];
  } else {
    r = &cache[nCache++];
  }
  memset(r, 0, sizeof *r);
  snprintf(r->imdb, sizeof r->imdb, "%s", id);
  return r;
}

void schedule_register(const char *imdb, const char *title_text, const char *poster,
                      const char *statusRaw, int season, int episode2,
                      const char *nameEp, const char *dataNext,
                      const char *dataUlt) {
  char id[24];
  AgReg *r;
  seriesOf(id, sizeof id, imdb);
  if (!id[0]) return;
  pthread_mutex_lock(&lock);
  r = getLocked(id);
  // An empty field does NOT erase what was already there: the detail parse may
  // arrive without a poster (the series came from Trakt) and the calendar would
  // lose the art it already had.
  if (title_text && title_text[0]) snprintf(r->title_text, sizeof r->title_text, "%s", title_text);
  if (poster && poster[0]) snprintf(r->poster, sizeof r->poster, "%s", poster);
  if (statusRaw && statusRaw[0]) r->status = (int)schedule_status_of(statusRaw);
  // The next-episode block comes whole or not at all: when TMDB returns
  // next_episode_to_air = null the series STOPPED having a next one (it aired,
  // or ended), and keeping the old date is exactly the lie this module exists
  // not to tell.
  if (dataNext && ehIso(dataNext)) {
    snprintf(r->dataNext, sizeof r->dataNext, "%.10s", dataNext);
    r->season = season; r->episode2 = episode2;
    if (nameEp) snprintf(r->nameEp, sizeof r->nameEp, "%s", nameEp);
  } else if (statusRaw && statusRaw[0]) {
    r->dataNext[0] = 0; r->nameEp[0] = 0;
    r->season = 0; r->episode2 = 0;
  }
  if (dataUlt && ehIso(dataUlt)) snprintf(r->dataUlt, sizeof r->dataUlt, "%.10s", dataUlt);
  r->watched = (long long)time(NULL);
  cacheDirty = 1;
  writeCache();
  pthread_mutex_unlock(&lock);
}

void schedule_register_extra(const char *imdb, const char *synopsis,
                            const char *kindEp, const char *net,
                            const char *genre_name, int duration, int seasons) {
  char id[24];
  AgReg *r;
  seriesOf(id, sizeof id, imdb);
  if (!id[0]) return;
  pthread_mutex_lock(&lock);
  r = findLocked(id);
  // WITHOUT CREATING A RECORD. These fields are support: if schedule_register has
  // not passed through here yet, there is no date or status, and an agenda row
  // with a network and a runtime but no day is nothing the screen knows how to draw.
  if (!r) { pthread_mutex_unlock(&lock); return; }
  if (synopsis && synopsis[0]) snprintf(r->synopsis, sizeof r->synopsis, "%s", synopsis);
  if (kindEp && kindEp[0])   snprintf(r->kindEp, sizeof r->kindEp, "%s", kindEp);
  if (net && net[0])       snprintf(r->net, sizeof r->net, "%s", net);
  if (genre_name && genre_name[0])   snprintf(r->genre_name, sizeof r->genre_name, "%s", genre_name);
  if (duration > 0)    r->duration = duration;
  if (seasons > 0) r->seasons = seasons;
  cacheDirty = 1;
  writeCache();
  pthread_mutex_unlock(&lock);
}

const AgItem *schedule_log(const char *imdb) {
  static AgItem it;
  char id[24];
  AgReg *r;
  seriesOf(id, sizeof id, imdb);
  pthread_mutex_lock(&lock);
  r = findLocked(id);
  if (!r) { pthread_mutex_unlock(&lock); return NULL; }
  memset(&it, 0, sizeof it);
  snprintf(it.imdb, sizeof it.imdb, "%s", r->imdb);
  snprintf(it.title_text, sizeof it.title_text, "%s", r->title_text);
  snprintf(it.poster, sizeof it.poster, "%s", r->poster);
  it.status = r->status;
  it.season = r->season; it.episode2 = r->episode2;
  snprintf(it.nameEp, sizeof it.nameEp, "%s", r->nameEp);
  snprintf(it.dataNext, sizeof it.dataNext, "%s", r->dataNext);
  snprintf(it.dataUlt, sizeof it.dataUlt, "%s", r->dataUlt);
  snprintf(it.synopsis, sizeof it.synopsis, "%s", r->synopsis);
  snprintf(it.kindEp, sizeof it.kindEp, "%s", r->kindEp);
  snprintf(it.net, sizeof it.net, "%s", r->net);
  snprintf(it.genre_name, sizeof it.genre_name, "%s", r->genre_name);
  it.duration = r->duration; it.seasons = r->seasons;
  if (r->premiere > 0 && r->premiereT == r->season && r->premiereE == r->episode2)
    it.premiere = r->premiere;
  it.movie = r->movie; it.lanc = r->lanc;
  snprintf(it.digital, sizeof it.digital, "%s", r->digital);
  it.known = 1;
  if (r->ultT > 0 && r->ultE > 0) {
    it.lastT = r->ultT; it.lastE = r->ultE;
    if (r->dropT == r->ultT && r->dropE == r->ultE) {
      it.firstE = r->firstE; it.opens = r->opens; it.before = r->before; it.lastAt = r->lastAt;
    }
  }
  pthread_mutex_unlock(&lock);
  it.reminder = schedule_reminder(id);
  return &it;
}

// ---------------------------------------------------------------------------
// title page phrase
// ---------------------------------------------------------------------------
int schedule_phrase(const char *imdb, char *dst, size_t size) {
  const AgItem *r;
  char when[64];
  if (!dst || !size) return 0;
  dst[0] = 0;
  r = schedule_log(imdb);
  if (!r) return 0;

  // A followed MOVIE: its next release, or "in theaters" while no streaming
  // date is out. A movie that is out everywhere says nothing.
  if (r->movie) {
    int d = r->dataNext[0] ? schedule_days(r->dataNext) : AG_NO_DATA;
    if (d != AG_NO_DATA && d >= 0 &&
        (r->lanc == AG_LANC_CINEMA || r->lanc == AG_LANC_DIGITAL)) {
      schedule_when(r->dataNext, when, sizeof when);
      if (!when[0]) return 0;
      snprintf(dst, size, r->lanc == AG_LANC_CINEMA ? i18n("In theaters · %s")
                                                   : i18n("Digital release · %s"), when);
      return 1;
    }
    if (r->lanc == AG_LANC_EM_POSTER) {
      snprintf(dst, size, "%s", i18n("In theaters · no digital release date yet"));
      return 1;
    }
    return 0;
  }

  if (r->dataNext[0]) {
    int d = schedule_days(r->dataNext);
    schedule_when(r->dataNext, when, sizeof when);
    if (d == AG_NO_DATA || !when[0]) return 0;
    if (r->season > 0 && r->episode2 > 0) {
      // The T/E is translated too: in English the abbreviation is S/E. Same rule as
      // the "Retomar T2E3" (Resume S2E3) label on the primary button (detail.c).
      if (d < 0) snprintf(dst, size, i18n("S%dE%d aired on %s"),
                          r->season, r->episode2, when);
      else snprintf(dst, size, i18n("Next episode S%dE%d · %s"),
                    r->season, r->episode2, when);
    } else {
      snprintf(dst, size, i18n("Next episode · %s"), when);
    }
    return 1;
  }

  // No date. There is only something to say when the STATUS is known — and then
  // the phrase is about the series having ended, never an invented date.
  switch (r->status) {
    case AG_FINISHED:
      if (r->dataUlt[0]) {
        schedule_when(r->dataUlt, when, sizeof when);
        snprintf(dst, size, i18n("Show ended · last episode on %s"), when);
      } else snprintf(dst, size, "%s", i18n("Show ended"));
      return 1;
    case AG_CANCELLED:
      if (r->dataUlt[0]) {
        schedule_when(r->dataUlt, when, sizeof when);
        snprintf(dst, size, i18n("Show cancelled · last episode on %s"), when);
      } else snprintf(dst, size, "%s", i18n("Show cancelled"));
      return 1;
    case AG_RETURNING:
      snprintf(dst, size, "%s", i18n("No date announced for the next episode"));
      return 1;
    case AG_PRODUCTION:
      snprintf(dst, size, "%s", i18n("In production · no date announced"));
      return 1;
    default:
      return 0;
  }
}

// ---------------------------------------------------------------------------
// lembretes
// ---------------------------------------------------------------------------
// What was said about it: a copy of its line, or 0 when nothing was.
static int said(const char *id, AgReminder *out) {
  int i, has = 0;
  pthread_mutex_lock(&lock);
  for (i = 0; i < nReminders && !has; i++)
    if (!strcmp(reminders[i].imdb, id)) { *out = reminders[i]; has = 1; }
  pthread_mutex_unlock(&lock);
  return has;
}

// Reminded about without asking. What was saved or unsaved a moment ago counts before the
// list is made again.
static int isFollowed(const char *id) {
  int i;
  if (saved_has(id)) return 1;
  for (i = 0; i < nFollows; i++)
    if (!strcmp(follows[i].imdb, id))
      return follows[i].started || (follows[i].follow && !saved_removed_ms(id));
  return 0;
}

int schedule_reminder(const char *imdb) {
  AgReminder l;
  char id[24];
  seriesOf(id, sizeof id, imdb);
  if (!id[0] || dropped_has(id)) return 0;
  return said(id, &l) ? l.notified != REM_OFF : isFollowed(id);
}

int schedule_can_remember(const char *imdb) {
  const AgItem *r = schedule_log(imdb);
  int d;
  if (!r || !r->dataNext[0] || (!r->movie && dropped_has(r->imdb))) return 0;
  d = schedule_days(r->dataNext);
  return d != AG_NO_DATA && d >= 0;
}

int schedule_digital_to_come(const char *imdb, char day[12]) {
  const AgItem *r = schedule_log(imdb);
  const char *iso;
  if (day) day[0] = 0;
  if (!r || !r->movie) return 0;
  // A record from before the day was kept has it only while it is the next one.
  iso = r->digital[0] ? r->digital : r->lanc == AG_LANC_DIGITAL ? r->dataNext : "";
  if (iso[0]) {
    int d = schedule_days(iso);
    if (d == AG_NO_DATA || d <= 0) return 0;
    if (day) snprintf(day, 12, "%.10s", iso);
    return 1;
  }
  return r->lanc == AG_LANC_CINEMA || r->lanc == AG_LANC_EM_POSTER ||
         (r->status == AG_PRODUCTION && !r->dataUlt[0]);
}

static char keptIds[16][24];
static int  nKept, keeping;
void schedule_keep(int on) { keeping = on; nKept = 0; }
static int isKept(const char *id) {
  int i;
  for (i = 0; i < nKept; i++) if (!strcmp(keptIds[i], id)) return 1;
  return 0;
}

int schedule_toggle_reminder(const char *imdb) {
  char id[24];
  int i, on, follow;
  const AgItem *r;
  seriesOf(id, sizeof id, imdb);
  if (!id[0]) return 0;
  r = schedule_log(id);
  on = schedule_reminder(id);
  follow = isFollowed(id);
  pthread_mutex_lock(&lock);
  for (i = 0; i < nReminders && strcmp(reminders[i].imdb, id); i++) {}
  if (i < nReminders) reminders[i] = reminders[--nReminders];
  if (on && keeping && nKept < 16 && !isKept(id)) snprintf(keptIds[nKept++], sizeof keptIds[0], "%s", id);
  // Followed is on by itself, not followed is off: only the other way round is a line.
  if (on == follow && nReminders < AG_REMIND_MAX && (on || (r && r->dataNext[0]))) {
    AgReminder *l = &reminders[nReminders++];
    memset(l, 0, sizeof *l);
    snprintf(l->imdb, sizeof l->imdb, "%s", id);
    snprintf(l->data, sizeof l->data, "%s", schedule_today());
    l->notified = on ? REM_OFF : REM_ASKED;
    on = !on;
  } else on = follow;
  writeReminders();
  pthread_mutex_unlock(&lock);
  return on;
}

// Trakt had everything as watched: its count is from before the new ones came out. While some
// are left it can't say which, so that settles it only where the episode has no number.
static int caughtUp(const char *id, int unnumbered) {
  int aired = 0, done = 0, r = trakt_active() ? trakt_series_progress(id, &aired, &done) : 0;
  return r == 1 || (unnumbered && r == 2 && aired > 0 && aired - done <= 1);
}

// THE RULE of what is worth a reminder (schedule.h, "EVERYTHING FOLLOWED").
static int dropState(const AgDrop *d, int before) {
  const char *id = d->it->imdb;
  if (d->season <= 0) return caughtUp(id, 1) ? AG_DROP_DUE : AG_DROP_BEHIND;
  if (watched_ep_state(id, d->season, d->first) == 1 || watched_ep_state(id, d->season, d->last) == 1)
    return AG_DROP_SEEN;
  if (d->opens && d->season == 1) return AG_DROP_DUE;
  if (d->opens ? before > 0 && watched_ep_state(id, d->season - 1, before) == 1
               : watched_ep_state(id, d->season, d->first - 1) == 1) return AG_DROP_DUE;
  return caughtUp(id, 0) ? AG_DROP_DUE : AG_DROP_BEHIND;
}

// `all`: also of the shows whose reminder is off.
static int cameOut(AgDrop *out2, int max, int days, int all) {
  int i, n = 0;
  long long now = todayForced[0] ? daysOfIso(todayForced) * 86400LL + 86399 : (long long)time(NULL);
  // Until Trakt has said what was watched, everybody looks behind.
  if (!all && trakt_active() && !trakt_watched_known()) return 0;
  for (i = 0; i < nFollows && n < max; i++) {
    const AgItem *it = &follows[i];
    AgDrop d;
    AgReminder l;
    int days_, before, told = said(it->imdb, &l);
    if (it->movie || (!it->reminder && !all)) continue;
    memset(&d, 0, sizeof d);
    d.it = it;
    days_ = it->dataNext[0] ? schedule_days(it->dataNext) : AG_NO_DATA;
    // Its day has come and the record is from before that. Its hour too, where it is known.
    if (days_ != AG_NO_DATA && days_ <= 0 && it->premiere <= now) {
      d.when = it->dataNext;
      d.season = it->season; d.first = d.last = it->episode2;
      d.opens = d.first == 1;
      before = it->lastT == d.season - 1 ? it->lastE : 0;
    } else {
      days_ = it->dataUlt[0] ? schedule_days(it->dataUlt) : AG_NO_DATA;
      if (days_ == AG_NO_DATA || it->lastAt > now) continue;
      d.when = it->dataUlt;
      d.season = it->lastT; d.last = it->lastE;
      d.first = it->firstE > 0 ? it->firstE : it->lastE;
      d.opens = it->firstE > 0 ? it->opens : d.first == 1;
      before = it->before;
    }
    if (days_ > 0 || days_ < -days) continue;
    d.told = told && l.notified == REM_TOLD && !strcmp(d.when, l.data);
    d.state = dropState(&d, before);
    if (d.state == AG_DROP_BEHIND && told &&
        (l.notified == REM_ASKED ? strcmp(d.when, l.data) >= 0 : !strcmp(d.when, l.data)))
      d.state = AG_DROP_DUE;                       // asked for
    out2[n++] = d;
  }
  return n;
}
int schedule_drops(AgDrop *out2, int max, int days) { return cameOut(out2, max, days, 0); }
int schedule_out_now(AgDrop *out2, int max) { return cameOut(out2, max, 1, 1); }

void schedule_mark_notified(const char *imdb) {
  char id[24];
  int i;
  const char *day = NULL;
  seriesOf(id, sizeof id, imdb);
  for (i = 0; i < nFollows && !day; i++)
    if (!strcmp(follows[i].imdb, id)) {
      int d = follows[i].dataNext[0] ? schedule_days(follows[i].dataNext) : AG_NO_DATA;
      day = d != AG_NO_DATA && d <= 0 ? follows[i].dataNext : follows[i].dataUlt;
    }
  if (!day || !day[0]) return;
  pthread_mutex_lock(&lock);
  for (i = 0; i < nReminders && strcmp(reminders[i].imdb, id); i++) {}
  if (i < nReminders && reminders[i].notified != REM_OFF) {
    snprintf(reminders[i].data, sizeof reminders[i].data, "%.10s", day);
    reminders[i].notified = REM_TOLD;
    writeReminders();
  }
  pthread_mutex_unlock(&lock);
}

int schedule_due(const AgItem **out2, int max) {
  static AgDrop v[AG_MAX];
  int i, n = 0, q = schedule_drops(v, AG_MAX, AG_DROP_DAYS);
  for (i = 0; i < q && n < max; i++) {
    AgReminder l;
    if (v[i].state != AG_DROP_DUE || !said(v[i].it->imdb, &l)) continue;
    if (l.notified == REM_TOLD && !strcmp(l.data, v[i].when)) continue;
    out2[n++] = v[i].it;
  }
  return n;
}

// ---------------------------------------------------------------------------
// montagem do calendario
// ---------------------------------------------------------------------------
static int ehSeriesCat(const CatItem *ci) {
  return ci && (!strcmp(ci->kind, "series") || ci->nSeasons > 0);
}

static int alreadyFollows(const char *imdb) {
  int i;
  for (i = 0; i < nFollows; i++) if (!strcmp(follows[i].imdb, imdb)) return 1;
  return 0;
}

// Calendar order, and it is the whole screen:
//   1. what has a date, from nearest to furthest — including the ones that
//      already aired TODAY (d == 0), which are the reason the reminder exists;
//   2. what has no date, grouped by status (returning, in production,
//      unknown, ended, canceled) and then by title.
// A date that has passed does not go in: a calendar that shows yesterday is a history.
static int keyOrder(const AgItem *a) {
  if (a->dataNext[0]) {
    int d = schedule_days(a->dataNext);
    if (d != AG_NO_DATA && d >= 0) return d;
  }
  // Films in theaters come right after the dates, together: they have a heading of their own.
  if (a->lanc == AG_LANC_EM_POSTER) return 99999;
  switch (a->status) {
    case AG_RETURNING:     return 100000;
    case AG_PRODUCTION:     return 100001;
    case AG_UNKNOWN: return 100002;
    case AG_FINISHED:    return 100003;
    case AG_CANCELLED:    return 100004;
  }
  return 100005;
}

// filme: 1 movie, 0 series, -1 = whatever the record says (on the list only for its reminder).
// comecou: this source proves the owner STARTED the show (Continue watching,
// local progress, Trakt history) — a watchlist entry doesn't.
static void puts_(const char *imdb, const char *title_text, const char *poster, int movie,
                int started) {
  AgItem *it;
  const AgItem *r;
  char id[24];
  int i;
  seriesOf(id, sizeof id, imdb);
  if (!id[0] || (movie <= 0 && dropped_has(id))) return;   // given up on: not followed by any door
  for (i = 0; i < nFollows; i++)
    if (!strcmp(follows[i].imdb, id)) { if (started) follows[i].started = 1; return; }
  if (nFollows >= AG_MAX) return;
  it = &follows[nFollows++];
  memset(it, 0, sizeof *it);
  it->movie = movie > 0;
  it->started = started;
  it->follow = movie >= 0;
  snprintf(it->imdb, sizeof it->imdb, "%s", id);
  if (title_text) snprintf(it->title_text, sizeof it->title_text, "%s", title_text);
  if (poster) snprintf(it->poster, sizeof it->poster, "%s", poster);
  r = schedule_log(id);
  if (r) {
    it->status = r->status;
    it->season = r->season; it->episode2 = r->episode2;
    snprintf(it->nameEp, sizeof it->nameEp, "%s", r->nameEp);
    snprintf(it->dataNext, sizeof it->dataNext, "%s", r->dataNext);
    snprintf(it->dataUlt, sizeof it->dataUlt, "%s", r->dataUlt);
    snprintf(it->synopsis, sizeof it->synopsis, "%s", r->synopsis);
    snprintf(it->kindEp, sizeof it->kindEp, "%s", r->kindEp);
    snprintf(it->net, sizeof it->net, "%s", r->net);
    snprintf(it->genre_name, sizeof it->genre_name, "%s", r->genre_name);
    it->duration = r->duration; it->seasons = r->seasons;
    it->premiere = r->premiere;
    it->known = 1;
    if (movie < 0) it->movie = r->movie;
    it->lanc = r->lanc;
    snprintf(it->digital, sizeof it->digital, "%s", r->digital);
    it->lastT = r->lastT; it->lastE = r->lastE;
    it->firstE = r->firstE; it->opens = r->opens; it->before = r->before; it->lastAt = r->lastAt;
    // The cache is what has the good title when the catalog has not published yet —
    // it is the first-startup case, in which the screen opens before discovery.
    if (!it->title_text[0] && r->title_text[0])
      snprintf(it->title_text, sizeof it->title_text, "%s", r->title_text);
    if (!it->poster[0] && r->poster[0])
      snprintf(it->poster, sizeof it->poster, "%s", r->poster);
  }
  { AgReminder l;
    int has = said(id, &l);
    it->asked = has && l.notified != REM_OFF;
    it->reminder = has ? it->asked : it->follow; }
}

// Bumped only when what the list SAYS changes: schedule_build runs every frame
// on the Home (agendaviso), and a counter of calls would rebuild the Home rows
// every frame. Today's date is in the hash so the Schedule row rolls at midnight.
static unsigned revList, hashList;
unsigned schedule_list_revision(void) { return revList; }
static void hashMore(unsigned *h, const void *p, size_t n) {
  const unsigned char *b = (const unsigned char *)p;
  while (n--) *h = (*h ^ *b++) * 16777619u;
}

// WHAT THE SCHEDULE SHOWS of everything followed (Roro, 12/08/2026: "it
// shouldn't contain ended shows. Why would I need that in my schedule?" and
// "shows marked No date that I don't think will ever get a date").
//   - anything with a date still to come, always;
//   - a MOVIE only with a release to come, in theaters now (streaming date not
//     out yet) or still in production;
//   - ENDED / CANCELED series: no (they stay in `segue`, see above);
//   - "Returning" with no date: only while its last episode is under two years
//     old. TMDB keeps abandoned shows "Returning Series" for years; a real gap
//     between seasons is rarely longer (and a show actually being made says
//     "In Production", which always stays);
//   - unknown status: only while being looked up, or with an episode in the
//     last year.
#define AG_RETURNING_DAYS 730
#define AG_UNKNOWN_DAYS 365
#define AG_TRAKT_VIEWS 100
static int viewsLoading;

// STARTED AND CAUGHT UP (Roro, 12/09: "if I am not up to date or haven't
// watched a single episode of a show then it's not relevant to show the next
// episode"). With Trakt: every aired episode watched — or the only unwatched
// ones are the latest drop (aired in the last 7 days, at most 3), so tonight's
// episode doesn't vanish from the Schedule the moment it airs. Without Trakt:
// started on this TV or in Continue watching. 0 = not known yet.
// -1 = waiting for Trakt's answer.
#define AG_EM_DAY_DAYS 7
static int emDay(const AgItem *it) {
  if (trakt_active()) {
    int a = 0, f = 0, r = trakt_series_progress(it->imdb, &a, &f);
    if (r == 1) return 1;
    if (r == 2) {
      int du = it->dataUlt[0] ? schedule_days(it->dataUlt) : AG_NO_DATA;
      return du != AG_NO_DATA && du <= 0 && du >= -AG_EM_DAY_DAYS && a - f <= 3;
    }
    return r == 0 ? -1 : 0;
  }
  return it->started;
}

static int visibleStatus(const AgItem *it) {
  int d = it->dataNext[0] ? schedule_days(it->dataNext) : AG_NO_DATA;
  int du = it->dataUlt[0] ? schedule_days(it->dataUlt) : AG_NO_DATA;
  if (d != AG_NO_DATA && d >= 0) return 1;
  if (it->movie)
    return it->lanc == AG_LANC_EM_POSTER ||
           (it->status == AG_PRODUCTION && !it->dataUlt[0]);
  switch (it->status) {
    case AG_FINISHED:
    case AG_CANCELLED: return 0;
    case AG_PRODUCTION:  return 1;
    case AG_RETURNING:  return du == AG_NO_DATA || du >= -AG_RETURNING_DAYS;
    default:
      return !it->known || (du != AG_NO_DATA && du >= -AG_UNKNOWN_DAYS);
  }
}

static int visible(const AgItem *it) {
  if (!visibleStatus(it)) return 0;
  // A reminder that was asked for stays. Movies have no "caught up".
  if (it->movie || it->asked || isKept(it->imdb)) return 1;
  return emDay(it) == 1;
}

static int longOut(const char *imdb) {
  char day[12];
  int d;
  if (trakt_watchlist_released(imdb, day) != 1) return 0;
  d = schedule_days(day);
  return d != AG_NO_DATA && d < -365;
}

static void putsSaved(int series2) {
  int i;
  for (i = saved_n() - 1; i >= 0 && nFollows < AG_MAX; i--) {
    const SavedItem *s = saved_item(i);
    if (!s || !s->id[0] || !strcmp(s->kind, "series") != series2) continue;
    if (!series2 && strcmp(s->kind, "movie")) continue;
    if (cat_index_by_imdb(s->id) >= 0) continue;   // already seen above
    puts_(s->id, s->title_text, s->poster, !series2, 0);
  }
}

int schedule_build(void) {
  int i, n;
  nFollows = 0;

  // 1. The SINGLE "want to watch" mark (local saved + Trakt watchlist +
  //    account library). See saved.h: there is ONE read destination.
  n = cat_n();
  for (i = 0; i < n && nFollows < AG_MAX; i++) {
    const CatItem *ci = cat_item(i);
    if (!ci || !ci->inList || !ehSeriesCat(ci) || !ci->imdb[0]) continue;
    puts_(ci->imdb, ci->title_text, ci->poster, 0, 0);
  }
  // Saved on this TV and not in the catalog right now: saved all the same.
  putsSaved(1);

  // 1b. The series in Continue watching / Up next. With Trakt (or the Nuvio
  //     account) as the source, what the owner watches on other devices has
  //     no local progress record, and those shows were missing here — Roro's
  //     Schedule row stayed empty on 1.5.76.
  { int r, nf = cat_n_rows();
    for (r = 0; r < nf && nFollows < AG_MAX; r++) {
      const CatRow *cf = cat_row(r);
      int c;
      if (!cf || strcmp(cf->key2, "continue_watching")) continue;
      for (c = 0; c < cf->n && nFollows < AG_MAX; c++) {
        const CatItem *ci = cat_item(cf->ini + c);
        if (!ci || !ci->imdb[0] || !ehSeriesCat(ci)) continue;
        puts_(ci->imdb, ci->title_text, ci->poster, 0, 1);
      }
    } }

  // 1c. EVERY SHOW WATCHED ON TRAKT in the last three years (Roro, 12/09:
  //     Blue Eye Samurai, season 1 fully marked watched, only appeared after
  //     adding it to a Trakt list; Continue watching leaves out a show whose
  //     next episode has no date or is more than a week away, and that was the
  //     only door for Trakt history). Most recent first, at most AG_TRAKT_VIEWS.
  viewsLoading = 0;
  if (trakt_active()) {
    static char ids[AG_TRAKT_VIEWS][24];
    int q = trakt_series_views(ids, AG_TRAKT_VIEWS, 3 * 365), k;
    if (q < 0) viewsLoading = 1;
    for (k = 0; k < q && nFollows < AG_MAX; k++) {
      int idc = cat_index_by_imdb(ids[k]);
      const CatItem *ci = idc >= 0 ? cat_item(idc) : NULL;
      puts_(ids[k], ci ? ci->title_text : NULL, ci ? ci->poster : NULL, 0, 1);
    }
  }

  // 2. What the owner is WATCHING: progress stored in the active profile. Someone
  //    in the middle of season 3 follows the series without ever having pressed "+".
  { ProgLog regs[PROG_MAX];
    int q = prog_read(regs, PROG_MAX), k;
    for (k = 0; k < q && nFollows < AG_MAX; k++) {
      int idc;
      const CatItem *ci;
      if (strcmp(regs[k].kind, "series") && regs[k].season <= 0) continue;
      if (!regs[k].contentId[0]) continue;
      idc = cat_index_by_imdb(regs[k].contentId);
      ci = idc >= 0 ? cat_item(idc) : NULL;
      puts_(regs[k].contentId, ci ? ci->title_text : NULL, ci ? ci->poster : NULL, 0, 1);
    } }

  // 3. Series that only the CACHE knows (the catalog has not published yet, or
  //    the title left the list but the reminder remains). A reminder that
  //    disappears from the screen without the owner turning it off is worse
  //    than one extra row.
  { char ids[AG_REMIND_MAX][24];
    int k, q = 0;
    pthread_mutex_lock(&lock);
    for (k = 0; k < nReminders; k++)
      if (reminders[k].notified != REM_OFF) snprintf(ids[q++], sizeof ids[0], "%s", reminders[k].imdb);
    pthread_mutex_unlock(&lock);
    for (k = 0; k < q && nFollows < AG_MAX; k++) puts_(ids[k], NULL, NULL, -1, 0);
    for (k = 0; k < nKept && nFollows < AG_MAX; k++) puts_(keptIds[k], NULL, NULL, -1, 0); }

  // 4. MOVIES on the watchlist, last: a long watchlist must not push followed
  //    series out of the AG_MAX slots. The ones that may still have a release
  //    ahead go before the ones Trakt dates over a year back.
  { int pass;
    for (pass = 0; pass < 2; pass++) {
      for (i = 0; i < n && nFollows < AG_MAX; i++) {
        const CatItem *ci = cat_item(i);
        if (!ci || !ci->inList || ehSeriesCat(ci) || !ci->imdb[0]) continue;
        if (strcmp(ci->kind, "movie") || longOut(ci->imdb) != pass) continue;
        puts_(ci->imdb, ci->title_text, ci->poster, 1, 0);
      }
      if (!pass) putsSaved(0);
    } }

  nList = 0;
  for (i = 0; i < nFollows; i++)
    if (visible(&follows[i])) list[nList++] = follows[i];

  // Sorts by straight insertion: the list has dozens of items and it happens once
  // per screen opening.
  for (i = 1; i < nList; i++) {
    AgItem key2 = list[i];
    int ck = keyOrder(&key2), j = i - 1;
    while (j >= 0) {
      int cj = keyOrder(&list[j]);
      if (cj < ck || (cj == ck && strcmp(list[j].title_text, key2.title_text) <= 0)) break;
      list[j + 1] = list[j];
      j--;
    }
    list[j + 1] = key2;
  }
  { unsigned h = 2166136261u;
    const char *today_d = schedule_today();
    hashMore(&h, today_d, strlen(today_d));
    for (i = 0; i < nList; i++) {
      hashMore(&h, list[i].imdb, strlen(list[i].imdb));
      hashMore(&h, list[i].dataNext, strlen(list[i].dataNext));
      hashMore(&h, list[i].title_text, strlen(list[i].title_text));
      hashMore(&h, list[i].poster, strlen(list[i].poster));
      hashMore(&h, &list[i].premiere, sizeof list[i].premiere);
      hashMore(&h, &list[i].season, sizeof list[i].season);
      hashMore(&h, &list[i].episode2, sizeof list[i].episode2);
      hashMore(&h, &list[i].lanc, sizeof list[i].lanc);
    }
    // The followed set too: the lookup loop in app.c re-runs on a revision,
    // and a new watchlist movie (hidden until looked up) must start one.
    for (i = 0; i < nFollows; i++) hashMore(&h, follows[i].imdb, strlen(follows[i].imdb));
    if (h != hashList || !revList) { hashList = h; revList++; } }
  return nList;
}

int schedule_n(void) { return nList; }
const AgItem *schedule_list(int i) {
  return (i >= 0 && i < nList) ? &list[i] : NULL;
}

// ---------------------------------------------------------------------------
// BACKGROUND UPDATE — this module's only network request
//
// One lookup per FOLLOWED series whose record is missing or older than 12 h.
// This IS a new request: without it the calendar would only know the series the
// owner opened on the title screen. The cost is proportional to the list of
// those followed, not to the catalog, and it happens when the Agenda screen
// opens — not at startup.
//
// A SINGLE, sequential thread on purpose: they are dozens of short requests and
// the TV has a modest network stack; firing them all together is what has
// already brought discovery down on an old device.
//
// THE THREE SOURCES (09/22/2026, report from the owner's Samsung: "lots of
// titles with no image and with 'TV show', and it isn't mapping the dates").
// Until now the thread only talked to TMDB and returned immediately without the
// key — and the TMDB setting comes OFF for whoever arrives from the web app
// (discovery.c). Result: every series that was not in the catalog was left
// with the fallback name ("TV Show" in English, the i18n of "Serie" in
// schedule_ui.c), a gray rectangle and no date. Now:
//
//   1. TMDB /tv/<id>, with a key. It is the richest (network, status,
//      episode_type with the milestone, seasons) and it keeps being in charge
//      when it exists.
//   2. Trakt /shows/<imdb>/next_episode and /last_episode ?extended=full, with
//      Trakt linked. Gives season/number/title/overview/runtime/episode_type
//      and `first_aired`. 204 = there is no episode — and that IS an answer
//      (the series has no next one), different from a network failure. MEASURED
//      on 09/22/2026 with the application key: tt10986410 next -> 200 (T4E8,
//      first_aired 2026-09-23T01:00Z), tt0944947 next -> 204.
//   3. Cinemeta /meta/series/<imdb>.json, with no key and no account — the same
//      host that discovery.c already uses, open CORS on Tizen. Gives name,
//      poster, status ("Continuing"/"Ended"), genres, runtime ("57 min") and
//      videos[] with season/episode/released. MEASURED on 09/22/2026:
//      tt10986410 has T4E8 on 2026-09-23T08:00Z; tt7631058 has T3E1..E4 all on
//      2026-11-11.
//
// Each following one only FILLS IN what the previous left empty. With TMDB
// answering nothing else is requested (it brings everything); without it,
// Trakt decides the dates and Cinemeta completes name, poster, status and
// genre — which the episode Trakt does not bring. Without Trakt, Cinemeta
// alone decides everything: ONE request per series.
// ---------------------------------------------------------------------------
#define AG_VALIDITY_S (12 * 3600)
#define AG_NET_S 15

// The next episode's airing instant (see AgReg.estreia). Thread-safe.
static void registerPremiere(const char *imdb, long long inst, int t, int e) {
  char id[24];
  AgReg *r;
  seriesOf(id, sizeof id, imdb);
  if (!id[0]) return;
  pthread_mutex_lock(&lock);
  r = findLocked(id);
  if (r && (r->premiere != inst || r->premiereT != t || r->premiereE != e)) {
    r->premiere = inst; r->premiereT = t; r->premiereE = e; cacheDirty = 1;
    writeCache();
  }
  pthread_mutex_unlock(&lock);
}

// How long a record stays fresh. 12 h for anything that can still move; an
// ENDED show is only checked weekly (for a revival), and a movie that is out
// everywhere every two weeks — a long watchlist would otherwise cost a lookup
// per movie twice a day for nothing.
static long long validity(const AgReg *r) {
  if (r->movie) {
    if (r->dataNext[0]) {
      int d = schedule_days(r->dataNext);
      return (d != AG_NO_DATA && d > 14) ? 3 * 24 * 3600 : AG_VALIDITY_S;
    }
    if (r->lanc == AG_LANC_EM_POSTER || r->status == AG_PRODUCTION) return AG_VALIDITY_S;
    return 14 * 24 * 3600;
  }
  if (!r->dataNext[0] && (r->status == AG_FINISHED || r->status == AG_CANCELLED))
    return 7 * 24 * 3600;
  return AG_VALIDITY_S;
}

static int needsFetch(const char *imdb) {
  AgReg *r;
  int needs;
  pthread_mutex_lock(&lock);
  r = findLocked(imdb);
  needs = !r || (long long)time(NULL) - r->watched > validity(r);
  // Records cached before the last episode's NUMBER was kept (ultT == 0): one
  // early refresh when that episode is recent, so the Home's "New episode" tag
  // doesn't wait out the 12 h validity.
  if (r && !needs && !r->movie && !r->ultT && r->dataUlt[0]) {
    int d = schedule_days(r->dataUlt);
    if (d != AG_NO_DATA && d <= 0 && d >= -14) needs = 1;
  }
  // Records cached before the airing TIME was kept: one early refresh for an
  // episode in the next 14 days, so the Home's Schedule row gets its times
  // without waiting out the 12 h. premiereT -1 = Trakt was asked and had none.
  if (r && !needs && !r->movie && !r->premiereT && r->dataNext[0] && r->season > 0 &&
      trakt_active()) {
    int d = schedule_days(r->dataNext);
    if (d != AG_NO_DATA && d >= 0 && d <= 14) needs = 1;
  }
  pthread_mutex_unlock(&lock);
  return needs;
}

static AgDownload downloadTest;
void schedule_net_test(AgDownload f) { downloadTest = f; }

// GET with the code. Returns the body only for 2xx: 4xx/5xx become NULL as in
// net_download, but the caller still sees the code — and Trakt's 204 ("there is
// no next one") is the only response in this module that is information with no body.
static char *download(const char *url, const char *const *cab, int *st) {
  int s = 0;
  char *c = downloadTest ? downloadTest(url, AG_NET_S, cab, &s)
                        : net_download_st(url, AG_NET_S, cab, &s);
  if (st) *st = s;
  if (c && (s < 200 || s >= 300)) { free(c); c = NULL; }
  return c;
}

// What the sources gathered for ONE series, before going to the cache. Same
// fields as AgReg; `prox`/`ult` = some source has already ASSERTED the
// next/last episode (including "there is none"), and the following ones no
// longer touch it.
typedef struct {
  char title_text[160], poster[512], status[32];
  int  temp, ep;
  char nameEp[120], dataNext[16], dataUlt[16];
  char synopsis[400], kindEp[24], net[64], genre_name[48];
  int  duration, seasons;
  int  ultT, ultE;
  int  firstE, opens, before;   // AgItem's, of ultT/ultE
  long long lastAt;
  long long premiere;       // UTC seconds of the next episode; 0 = no instant
  int  premiereT, premiereE, premiereRequested;
  int  next, ult;
  const char *source2;       // quem decidiu o proximo; NULL = ninguem
  // Movies: first theatrical and first digital release day (ISO), and whether
  // the source KNOWS about digital releases at all (TMDB release_dates, Trakt
  // releases). Without it "in theaters, no streaming date" can't be said.
  char cinema[16], digital[16];
  int  knowsDigital;
} AgSearch;

static void copyIfEmpty(char *dst, size_t size, const char *src) {
  if (!dst[0] && src && src[0]) snprintf(dst, size, "%s", src);
}

// --- 1. TMDB ----------------------------------------------------------------
//
// Reads status / next_episode_to_air / last_episode_to_air from a /tv/<id> body.
// Same shape as the parse in extras.c — whoever changes one must look at the other.
// THE WHOLE BODY, and not just the date.
//
// Until this revision this parse read four fields and discarded the rest — and
// the rest is exactly what the Agenda screen was missing: the episode synopsis,
// whether it is a premiere or season finale, how long it runs, which network
// it airs on and how many seasons the series has. All of that was already
// inside the SAME body, which this module's thread had already paid for.
// Reading more costs no request; the alternative was to ask for news or a
// quote from an API this app does not have.
// Returns 1 when the body brought `status` or a date — it is what authorizes
// the record; a TMDB error body has neither.
static int tmdbRead(AgSearch *b, const char *body_text) {
  const char *end_pos = body_text + strlen(body_text);
  const char *bl;
  js_text(body_text, end_pos, "status", b->status, sizeof b->status);
  bl = strstr(body_text, "\"next_episode_to_air\"");
  if (bl) {
    const char *o = strchr(bl, '{');
    // `null` comes before any following '{' when there is no next one — the
    // guard is the comma/line break between the key and the object.
    const char *null = strstr(bl, "null");
    if (o && (!null || null > o)) {
      const char *of = js_end(o);
      b->temp = (int)js_num(o, of, "season_number", 0.0);
      b->ep   = (int)js_num(o, of, "episode_number", 0.0);
      js_text(o, of, "air_date", b->dataNext, sizeof b->dataNext);
      js_text(o, of, "name", b->nameEp, sizeof b->nameEp);
      js_text(o, of, "overview", b->synopsis, sizeof b->synopsis);
      js_text(o, of, "episode_type", b->kindEp, sizeof b->kindEp);
      b->duration = (int)js_num(o, of, "runtime", 0.0);
    }
  }
  bl = strstr(body_text, "\"last_episode_to_air\"");
  if (bl) {
    const char *o = strchr(bl, '{');
    const char *null = strstr(bl, "null");
    if (o && (!null || null > o)) {
      const char *of = js_end(o);
      js_text(o, of, "air_date", b->dataUlt, sizeof b->dataUlt);
      b->ultT = (int)js_num(o, of, "season_number", 0.0);
      b->ultE = (int)js_num(o, of, "episode_number", 0.0);
      // SYNOPSIS OF THE LAST only when there is no next one: the ended series and the
      // one that waited for an announcement are the two rows on the screen that
      // would be left with only the name, and what can be said of them truthfully
      // is the episode that HAS already aired.
      if (!b->synopsis[0]) js_text(o, of, "overview", b->synopsis, sizeof b->synopsis);
      if (!b->kindEp[0])  js_text(o, of, "episode_type", b->kindEp, sizeof b->kindEp);
      if (b->duration <= 0) b->duration = (int)js_num(o, of, "runtime", 0.0);
    }
  }
  b->seasons = (int)js_num(body_text, end_pos, "number_of_seasons", 0.0);
  if (b->ultT > 1) {
    const char *o;
    for (o = js_array(body_text, end_pos, "seasons"); o && *o == '{'; o = js_next(js_end(o)))
      if ((int)js_num(o, js_end(o), "season_number", -1.0) == b->ultT - 1)
        b->before = (int)js_num(o, js_end(o), "episode_count", 0.0);
  }
  // THE NETWORK is the first of networks[]. A series may have several
  // (co-production), and the first is the one TMDB treats as the main one — and
  // it is the same one that the logo row on the title screen draws first.
  // js_text_root_em and not js_text: inside the network object there is
  // "logo_path" and "origin_country" before the "name" in some bodies, and the
  // raw read would pick the wrong field if a nested "name" ever shows up.
  { const char *o = js_array(body_text, end_pos, "networks");
    if (o) js_text_root_em(o, js_end(o), "name", b->net, sizeof b->net); }
  // THE GENRE by the same path: genres[0].name, already in the language requested in the URL.
  { const char *o = js_array(body_text, end_pos, "genres");
    if (o && *o == '{') js_text_root_em(o, js_end(o), "name", b->genre_name, sizeof b->genre_name); }
  // `episode_run_time` is an ARRAY of integers ("[52]") and serves as a fallback
  // when the episode object does not bring its own runtime — TMDB only fills in
  // the episode's runtime after it airs, and the agenda talks about an episode
  // that has NOT aired yet.
  if (b->duration <= 0) {
    const char *k = strstr(body_text, "\"episode_run_time\"");
    if (k) { const char *c = strchr(k, '['); if (c) b->duration = atoi(c + 1); }
  }
  // NAME AND POSTER FROM THE BODY ITSELF (a followed series that is not in the
  // catalog): without this the Agenda drew "Serie" and a gray rectangle for a
  // series with the right season, episode and network (C9 photo, 09/21/2026).
  // `name` and `poster_path` are at the root of /tv.
  { char pp[200] = "";
    js_text_root_em(body_text, end_pos, "name", b->title_text, sizeof b->title_text);
    js_text_root_em(body_text, end_pos, "poster_path", pp, sizeof pp);
    if (pp[0] == '/') snprintf(b->poster, sizeof b->poster, "https://image.tmdb.org/t/p/w342%s", pp); }
  // `status` always comes in the TMDB body; it is what authorizes erasing an old
  // date in schedule_register. Without it nothing can be concluded.
  if (!b->status[0] && !b->dataNext[0]) return 0;
  b->next = b->ult = 1;
  b->source2 = "tmdb";
  return 1;
}

// WHAT ELSE CAME OUT THE DAY OF THE LAST EPISODE. The show's own body only names the last
// one, and of a season that came out whole that is its finale. One request more, and only
// while it is news (the reminders need it) and it isn't the season's first anyway.
static void tmdbDrop(AgSearch *b, long idT, const char *key2, const char *today) {
  char url[300], *c;
  const char *v;
  long ago = daysOfIso(today) - daysOfIso(b->dataUlt);
  int e;
  if (b->ultT <= 0 || b->ultE <= 0) return;
  if (b->ultE == 1) { b->firstE = b->opens = 1; return; }
  if (!ehIso(b->dataUlt) || !ehIso(today) || ago < 0 || ago > AG_DROP_DAYS) return;
  snprintf(url, sizeof url, "https://api.themoviedb.org/3/tv/%ld/season/%d?api_key=%s", idT, b->ultT, key2);
  c = download(url, NULL, NULL);
  if (!c) return;
  for (v = js_array(c, NULL, "episodes"), e = 0; v && *v == '{'; v = js_next(js_end(v)), e++) {
    char day[16] = "";
    int number = (int)js_num(v, js_end(v), "episode_number", 0.0);
    js_text_root_em(v, js_end(v), "air_date", day, sizeof day);
    if (number <= 0 || strcmp(day, b->dataUlt) || (b->firstE && b->firstE < number)) continue;
    b->firstE = number; b->opens = e == 0;
  }
  free(c);
}

static int tmdbFetch(AgSearch *b, const char *imdb, long idT, const char *key2, const char *today) {
  char url[400];
  char *body_text;
  int ok;
  if (idT <= 0) {
    // Same path as extras.c: the TMDB id only exists in the catalog after
    // enrichment, and /find resolves by IMDb with no translation in between.
    snprintf(url, sizeof url,
             "https://api.themoviedb.org/3/find/%s?api_key=%s"
             "&external_source=imdb_id", imdb, key2);
    body_text = download(url, NULL, NULL);
    if (body_text) {
      const char *v = js_array(body_text, NULL, "tv_results");
      if (v) idT = (long)js_num(v, js_end(v), "id", 0.0);
      free(body_text);
    }
    if (idT <= 0) return 0;
  }
  snprintf(url, sizeof url, "https://api.themoviedb.org/3/tv/%ld?api_key=%s&language=%s",
           idT, key2, desc_tmdb_lang());
  body_text = download(url, NULL, NULL);
  if (!body_text) return 0;
  ok = tmdbRead(b, body_text);
  free(body_text);
  if (ok) tmdbDrop(b, idT, key2, today);
  return ok;
}

// --- 2. TRAKT ---------------------------------------------------------------
//
// `first_aired` is a UTC INSTANT ("2026-09-23T01:00:00.000Z" is the night of the
// 22nd in New York and 10 pm on the 22nd in Brasilia). The date the Agenda draws
// is the DAY ON THE TV'S CLOCK — the same localtime as schedule_today(), otherwise
// tonight's episode would show up as "tomorrow". Cutting the first 10
// characters would be the day in Greenwich, wrong for all of Brazil after 9 pm.
static void dayLocalOfUtc(const char *iso, char *dst, size_t size) {
  long long ms = js_ms_iso(iso);
  time_t t;
  struct tm tmv;
  dst[0] = 0;
  if (ms <= 0) return;
  t = (time_t)(ms / 1000);
  if (!localtime_r(&t, &tmv)) return;
  snprintf(dst, size, "%04d-%02d-%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday);
}

// Trakt's `episode_type` has seven values; schedule_milestone knows TMDB's three.
// "mid_season_*" becomes "mid_season" (the return of the mid-season), any
// "*_premiere" becomes "premiere" and any "*_finale" becomes "finale".
static void kindOfTrakt(const char *raw, char *dst, size_t size) {
  dst[0] = 0;
  if (!raw[0]) return;
  if (!strncmp(raw, "mid_season", 10))   snprintf(dst, size, "mid_season");
  else if (strstr(raw, "premiere"))      snprintf(dst, size, "premiere");
  else if (strstr(raw, "finale"))        snprintf(dst, size, "finale");
  else                                   snprintf(dst, size, "%s", raw);
}

// A Trakt episode. -1 = failed (network, 4xx: nothing is concluded); 0 = 204,
// the series HAS NO such episode; 1 = read. `data` comes out as the local day.
static int traktEpisode(const char *imdb, const char *which, const char *const *cab,
                         int *temp, int *ep, char *name_str, size_t tName,
                         char *synopsis, size_t tSin, char *kind, size_t tKind,
                         int *duration, char *data, size_t tData,
                         long long *instant) {
  char url[200], raw[40] = "", kindRaw[32] = "";
  char *c;
  int st = 0;
  const char *end_pos;
  snprintf(url, sizeof url, "https://api.trakt.tv/shows/%s/%s?extended=full", imdb, which);
  c = download(url, cab, &st);
  if (st == 204) { free(c); return 0; }
  if (!c) return -1;
  end_pos = c + strlen(c);
  if (*c != '{') { free(c); return st >= 200 && st < 300 ? 0 : -1; }
  // ROOT keys: "title" and "overview" do not appear nested in this body (only
  // `ids` is an object), but js_text_root_em costs the same and does not
  // depend on that remaining true.
  *temp = (int)js_num(c, end_pos, "season", 0.0);
  *ep   = (int)js_num(c, end_pos, "number", 0.0);
  if (name_str)    js_text_root_em(c, end_pos, "title", name_str, tName);
  if (synopsis) js_text_root_em(c, end_pos, "overview", synopsis, tSin);
  js_text_root_em(c, end_pos, "episode_type", kindRaw, sizeof kindRaw);
  if (kind) kindOfTrakt(kindRaw, kind, tKind);
  if (duration) *duration = (int)js_num(c, end_pos, "runtime", 0.0);
  js_text_root_em(c, end_pos, "first_aired", raw, sizeof raw);
  dayLocalOfUtc(raw, data, tData);
  if (instant) { long long ms = js_ms_iso(raw); *instant = ms > 0 ? ms / 1000 : 0; }
  free(c);
  return 1;
}

static void traktFetch(AgSearch *b, const char *imdb, const char *today) {
  const char *cab[3];
  char key2[160];
  int r;
  // Only with Trakt LINKED (owner's request), but with the PUBLIC headers:
  // /shows/<id>/next_episode answers with just the application key, and the
  // person's token on a 401 would trigger traktauth's renewal for a request that
  // did not even need it.
  if (!trakt_active() || !trakt_headers_public(cab, key2, sizeof key2)) return;
  if (!b->next) {
    int t = 0, e = 0, dur = 0;
    char name_str[120] = "", sin[400] = "", kind[24] = "", data[16] = "";
    long long inst = 0;
    r = traktEpisode(imdb, "next_episode", cab, &t, &e, name_str, sizeof name_str,
                      sin, sizeof sin, kind, sizeof kind, &dur, data, sizeof data,
                      &inst);
    if (r >= 0) { b->next = 1; b->source2 = "trakt"; b->premiereRequested = 1; }
    if (r == 1 && ehIso(data) && inst > 0) {
      b->premiere = inst; b->premiereT = t; b->premiereE = e;
    }
    // An episode WITHOUT first_aired (announced, no day) is not a date: it stays
    // "sem data anunciada" (no date announced) by status, as TMDB does with a null air_date.
    if (r == 1 && ehIso(data)) {
      b->temp = t; b->ep = e;
      snprintf(b->dataNext, sizeof b->dataNext, "%s", data);
      snprintf(b->nameEp, sizeof b->nameEp, "%s", name_str);
      copyIfEmpty(b->synopsis, sizeof b->synopsis, sin);
      copyIfEmpty(b->kindEp, sizeof b->kindEp, kind);
      if (b->duration <= 0) b->duration = dur;
    }
  }
  // THE AIRING TIME for the Home's Schedule row. TMDB, when it decided the next
  // episode, only has the DAY; Trakt's first_aired is the real instant. One
  // extra request, and only for an episode in the next 14 days (the row's
  // horizon), only when it is the SAME S/E TMDB named. And for one that TMDB calls the last
  // one since today or yesterday: it does so when the day begins, hours before the episode,
  // and as long as Trakt has it as the next one it isn't out.
  if (b->next && !b->premiereRequested && ehIso(today)) {
    long h = daysOfIso(today), d = b->dataNext[0] && b->temp > 0 ? daysOfIso(b->dataNext) - h : 99;
    long ago = b->dataUlt[0] && b->ultT > 0 ? h - daysOfIso(b->dataUlt) : 99;
    if ((d >= -1 && d <= 14) || (ago >= 0 && ago <= 1)) {
      int t = 0, e = 0;
      char data[16] = "";
      long long inst = 0;
      r = traktEpisode(imdb, "next_episode", cab, &t, &e, NULL, 0, NULL, 0,
                        NULL, 0, NULL, data, sizeof data, &inst);
      if (r >= 0) b->premiereRequested = 1;
      if (r == 1 && inst > 0 && t == b->temp && e == b->ep) {
        b->premiere = inst; b->premiereT = t; b->premiereE = e;
      } else if (r == 1 && inst > 0 && t == b->ultT && e <= b->ultE && e >= (b->firstE ? b->firstE : b->ultE))
        b->lastAt = inst;
    }
  }
  if (!b->ult) {
    int t = 0, e = 0, dur = 0;
    char sin[400] = "", kind[24] = "", data[16] = "";
    r = traktEpisode(imdb, "last_episode", cab, &t, &e, NULL, 0,
                      sin, sizeof sin, kind, sizeof kind, &dur, data, sizeof data,
                      NULL);
    if (r >= 0) b->ult = 1;
    if (r == 1 && ehIso(data)) {
      snprintf(b->dataUlt, sizeof b->dataUlt, "%s", data);
      b->ultT = t; b->ultE = e;
      // Same rule as TMDB: the synopsis of the LAST only when there is no next one.
      if (!b->dataNext[0]) copyIfEmpty(b->synopsis, sizeof b->synopsis, sin);
      if (!b->dataNext[0]) copyIfEmpty(b->kindEp, sizeof b->kindEp, kind);
      if (b->duration <= 0) b->duration = dur;
    }
  }
}

// --- 3. CINEMETA ------------------------------------------------------------
//
// `released` is a UTC instant like Trakt's, but it is NOT the airing time:
// Cinemeta puts the TVDB date at a fixed time per series (05:00Z, 08:00Z,
// 11:00Z in the 09/22 measurements). Converting to the TV's time zone would
// feign a precision the field does not have; the DAY is what it says, and
// air_date.h reads it (for American shows it can be the day after).
//
// Season 0 (specials) is left out of both dates: Severance has T0E15 in
// 2025, and a behind-the-scenes special is nobody's "next episode".
// Date tie (season released all on the same day, Rings of Power T3): the next
// one is the one with the lowest season/episode.
//
// `hoje` comes from the caller, and not from schedule_days(): this parse runs on
// the THREAD, and schedule_today() rewrites a static buffer once per second on the
// main thread. ISO compares by strcmp, so there is no computation to do.
static int cinemetaRead(AgSearch *b, const char *body_text, const char *today) {
  const char *m = strstr(body_text, "\"meta\"");
  const char *end_pos, *v;
  char s[160];
  int foundSomething = 0;
  int pT = 0, pE = 0, maxT = 0;
  char pData[12] = "", pName[120] = "", pSin[400] = "", uData[12] = "";
  int uT = 0, uE = 0, american = air_american(body_text);
  if (!m || !(m = strchr(m, '{'))) return 0;
  end_pos = js_end(m);
  s[0] = 0;
  if (js_text_root_em(m, end_pos, "name", s, sizeof s) && s[0]) {
    copyIfEmpty(b->title_text, sizeof b->title_text, s); foundSomething = 1; }
  s[0] = 0;
  if (!b->poster[0] && js_text_root_em(m, end_pos, "poster", b->poster, sizeof b->poster)) {
    // The metahub "small" becomes "medium": it is the SAME URL that the Library,
    // social and Continue already request (account_lib.c, social.c, trakt.c), so
    // the poster comes out of the texture cache instead of being a second copy.
    char *k = strstr(b->poster, "/poster/small/");
    if (k) {
      char rest[512];
      snprintf(rest, sizeof rest, "%s", k + strlen("/poster/small/"));
      snprintf(k, sizeof b->poster - (size_t)(k - b->poster), "/poster/medium/%s", rest);
    }
  }
  if (!b->status[0]) js_text_root_em(m, end_pos, "status", b->status, sizeof b->status);
  if (!b->genre_name[0]) {
    const char *g = js_array(m, end_pos, "genres");
    if (g && *g == '"') {
      size_t n = 0;
      for (g++; *g && *g != '"' && n + 1 < sizeof b->genre_name; g++) b->genre_name[n++] = *g;
      b->genre_name[n] = 0;
    }
  }
  if (b->duration <= 0) {
    if (js_text_root_em(m, end_pos, "runtime", s, sizeof s)) b->duration = atoi(s);
  }
  for (v = js_array(m, end_pos, "videos"); v && v < end_pos; ) {
    const char *vf = js_end(v);
    char rel[40] = "", day[12];
    int t = (int)js_num(v, vf, "season", 0.0);
    int e = (int)js_num(v, vf, "episode", 0.0);
    if (t > maxT) maxT = t;
    js_text_root_em(v, vf, "released", rel, sizeof rel);
    if (t > 0 && ehIso(rel) && ehIso(today)) {
      air_day(rel, american, day);
      if (strcmp(day, today) >= 0) {
        int c = pData[0] ? strcmp(day, pData) : -1;
        if (c < 0 || (c == 0 && (t < pT || (t == pT && e < pE)))) {
          snprintf(pData, sizeof pData, "%s", day);
          pT = t; pE = e;
          pName[0] = 0; pSin[0] = 0;
          js_text_root_em(v, vf, "name", pName, sizeof pName);
          js_text_root_em(v, vf, "overview", pSin, sizeof pSin);
        }
      } else if (strcmp(day, uData) > 0 ||
                 (!strcmp(day, uData) && (t > uT || (t == uT && e > uE)))) {
        snprintf(uData, sizeof uData, "%s", day);
        uT = t; uE = e;
      }
    }
    v = js_next(vf);
  }
  if (b->seasons <= 0) b->seasons = maxT;
  // The video list is the whole grid that Cinemeta knows: none in the future in
  // it IS the assertion that there is no next one — as long as a `videos` came
  // (a body without it asserts nothing).
  if (js_array(m, end_pos, "videos")) {
    if (!b->next) {
      b->next = 1; b->source2 = "cinemeta";
      if (pData[0]) {
        snprintf(b->dataNext, sizeof b->dataNext, "%s", pData);
        b->temp = pT; b->ep = pE;
        snprintf(b->nameEp, sizeof b->nameEp, "%s", pName);
        copyIfEmpty(b->synopsis, sizeof b->synopsis, pSin);
      }
    }
    if (!b->ult) {
      b->ult = 1;
      if (uData[0]) {
        snprintf(b->dataUlt, sizeof b->dataUlt, "%s", uData);
        b->ultT = uT; b->ultE = uE;
      }
    }
    foundSomething = 1;
  }
  // The same as tmdbDrop, from the list that is already here.
  if (b->ultT > 0 && b->ultE > 0 && !b->firstE) {
    char last[12] = "", day[12];
    int turn, low = 0;
    for (turn = 0; turn < 2; turn++)
      for (v = js_array(m, end_pos, "videos"); v && v < end_pos; v = js_next(js_end(v))) {
        const char *vf = js_end(v);
        char rel[40] = "";
        int t = (int)js_num(v, vf, "season", 0.0), e = (int)js_num(v, vf, "episode", 0.0);
        if (!turn && t == b->ultT - 1 && t > 0 && e > b->before) b->before = e;
        if (t != b->ultT || e <= 0) continue;
        if (!low || e < low) low = e;
        js_text_root_em(v, vf, "released", rel, sizeof rel);
        if (!ehIso(rel)) continue;
        air_day(rel, american, day);
        if (!turn) { if (e == b->ultE) snprintf(last, sizeof last, "%s", day); }
        else if (last[0] && !strcmp(day, last) && (!b->firstE || e < b->firstE)) b->firstE = e;
      }
    b->opens = b->firstE > 0 && b->firstE == low;
  }
  return foundSomething || b->status[0];
}

static void cinemetaFetch(AgSearch *b, const char *imdb, const char *today) {
  char url[160];
  char *body_text;
  snprintf(url, sizeof url, "https://v3-cinemeta.strem.io/meta/series/%s.json", imdb);
  body_text = download(url, NULL, NULL);
  if (!body_text) return;
  cinemetaRead(b, body_text, today);
  free(body_text);
}

static void registerDrop(const char *imdb, const AgSearch *b) {
  char id[24];
  AgReg *r;
  seriesOf(id, sizeof id, imdb);
  pthread_mutex_lock(&lock);
  r = findLocked(id);
  if (r) {
    r->firstE = b->firstE; r->opens = b->opens; r->before = b->before;
    r->dropT = b->ultT; r->dropE = b->ultE; r->lastAt = b->lastAt; cacheDirty = 1;
    writeCache();
  }
  pthread_mutex_unlock(&lock);
}

// From AgSearch to the cache. The caller's `titulo` (the catalog's) wins over
// what the source brought. Nothing useful = nothing written: with no record,
// needsFetch tries again on the next opening instead of freezing an empty
// series for 12 h.
static int writeSearch(const char *imdb, const char *title_text, const AgSearch *b) {
  if (!b->status[0] && !b->dataNext[0] && !b->dataUlt[0] &&
      !b->title_text[0] && !b->poster[0]) return 0;
  schedule_register(imdb, (title_text && title_text[0]) ? title_text : b->title_text,
                   b->poster[0] ? b->poster : NULL, b->status, b->temp, b->ep,
                   b->nameEp, b->dataNext, b->dataUlt);
  schedule_register_extra(imdb, b->synopsis, b->kindEp, b->net, b->genre_name,
                         b->duration, b->seasons);
  if (b->premiereRequested) {
    if (b->premiere > 0) registerPremiere(imdb, b->premiere, b->premiereT, b->premiereE);
    else registerPremiere(imdb, 0, -1, -1);
  }
  // -1 = "asked, the source had no number": stops needsFetch re-asking.
  if (b->dataUlt[0])
    schedule_register_ult(imdb, b->ultT > 0 ? b->ultT : -1, b->ultE > 0 ? b->ultE : -1);
  if (b->ultT > 0 && b->ultE > 0) registerDrop(imdb, b);
  return 1;
}

// The earlier /tv parse, with the same signature: tests/schedule.c calls it with
// the TMDB fixtures.
static void readBodyTv(const char *imdb, const char *title_text, const char *body_text) {
  AgSearch b;
  memset(&b, 0, sizeof b);
  if (tmdbRead(&b, body_text)) writeSearch(imdb, title_text, &b);
}

// One series, through the three sources, and the record in the cache.
static void fetchSeries(const char *imdb, const char *title_text, const char *poster,
                        long idT, const char *key2, const char *today) {
  AgSearch b;
  memset(&b, 0, sizeof b);
  if (key2 && key2[0]) tmdbFetch(&b, imdb, idT, key2, today);
  traktFetch(&b, imdb, today);
  // Cinemeta comes in when the DATE is missing, or when what the screen draws is
  // missing and neither the catalog nor the previous source gave it (name,
  // poster) or the `status` that authorizes erasing an old date. With TMDB
  // answering, none of that is missing.
  if (!b.next || !b.ult || !b.status[0] ||
      (!(title_text && title_text[0]) && !b.title_text[0]) ||
      (!(poster && poster[0]) && !b.poster[0]))
    cinemetaFetch(&b, imdb, today);
  // ONE LINE PER SERIES, and it is what the Samsung's next log has to show:
  // where the date came from and what it was. `fonte=nenhuma` (source=none) =
  // all three failed (no network, or a series none of them knows).
  printf("[schedule] %s: source=%s next=%s last=%s\n", imdb,
         b.source2 ? b.source2 : "none",
         b.dataNext[0] ? b.dataNext : "none",
         b.dataUlt[0] ? b.dataUlt : "none");
  writeSearch(imdb, title_text, &b);
}


// ---------------------------------------------------------------------------
// MOVIES (Roro, 12/08/2026: "the schedule only shows me upcoming shows and not
// movies"). A followed movie's "next episode" is its next RELEASE: in theaters,
// then on streaming. Same three sources, same order, each filling what the
// previous left empty.
// ---------------------------------------------------------------------------

// The country whose release dates count: the one the Discover tab uses
// (vitrine-regiao.txt), else the US — streaming addons mostly follow US dates.
static void regionMovies(char out[3]) {
  char *s = data_read("vitrine-regiao.txt");
  out[0] = 'U'; out[1] = 'S'; out[2] = 0;
  if (s && s[0] && s[1] && s[0] != '\n') {
    out[0] = (char)(s[0] >= 'a' && s[0] <= 'z' ? s[0] - 32 : s[0]);
    out[1] = (char)(s[1] >= 'a' && s[1] <= 'z' ? s[1] - 32 : s[1]);
  }
  free(s);
}

// THE DIGITAL DAY IS THE EARLIEST of the region's and the US's: from then on it can be
// watched at home, and it is the day the phone alert rings (tools/phone_alerts.py).
// Another country's counts only when those two have none.
//
// Keeps the EARLIEST valid ISO day in dst.
static void moreEarly(char *dst, size_t size, const char *iso) {
  if (!iso || !ehIso(iso)) return;
  if (!dst[0] || strncmp(iso, dst, 10) < 0) snprintf(dst, size, "%.10s", iso);
}

// /movie/<id>?append_to_response=release_dates. release_dates.results[] has
// one object per country, each with release_dates[] of {release_date, type}:
// 1 premiere, 2 limited theatrical, 3 theatrical, 4 digital, 5 physical, 6 TV.
// In theaters the region's dates win, then the US's, then the earliest anywhere; for
// the digital day see moreEarly.
static int tmdbMovieRead(AgSearch *b, const char *body_text, const char *region) {
  const char *end_pos = body_text + strlen(body_text);
  char pp[200] = "", rel[40] = "";
  char cR[16] = "", dR[16] = "", cU[16] = "", dU[16] = "", cA[16] = "", dA[16] = "";
  const char *bl, *o;
  js_text_root_em(body_text, end_pos, "status", b->status, sizeof b->status);
  js_text_root_em(body_text, end_pos, "title", b->title_text, sizeof b->title_text);
  js_text_root_em(body_text, end_pos, "overview", b->synopsis, sizeof b->synopsis);
  js_text_root_em(body_text, end_pos, "poster_path", pp, sizeof pp);
  if (pp[0] == '/') snprintf(b->poster, sizeof b->poster, "https://image.tmdb.org/t/p/w342%s", pp);
  js_text_root_em(body_text, end_pos, "release_date", rel, sizeof rel);
  b->duration = (int)js_num(body_text, end_pos, "runtime", 0.0);
  { const char *g = js_array(body_text, end_pos, "genres");
    if (g && *g == '{') js_text_root_em(g, js_end(g), "name", b->genre_name, sizeof b->genre_name); }
  bl = strstr(body_text, "\"release_dates\"");
  o = bl ? js_array(bl, end_pos, "results") : NULL;
  if (o) b->knowsDigital = 1;
  for (; o && o < end_pos; ) {
    const char *of = js_end(o), *d;
    char country[8] = "";
    js_text_root_em(o, of, "iso_3166_1", country, sizeof country);
    for (d = js_array(o, of, "release_dates"); d && d < of; ) {
      const char *df = js_end(d);
      char day[40] = "";
      int kind = (int)js_num(d, df, "type", 0.0);
      js_text_root_em(d, df, "release_date", day, sizeof day);
      if (kind == 2 || kind == 3) {
        if (!strcmp(country, region)) moreEarly(cR, sizeof cR, day);
        if (!strcmp(country, "US"))   moreEarly(cU, sizeof cU, day);
        moreEarly(cA, sizeof cA, day);
      } else if (kind == 4) {
        if (!strcmp(country, region)) moreEarly(dR, sizeof dR, day);
        if (!strcmp(country, "US"))   moreEarly(dU, sizeof dU, day);
        moreEarly(dA, sizeof dA, day);
      }
      d = js_next(df);
    }
    o = js_next(of);
  }
  snprintf(b->cinema, sizeof b->cinema, "%s", cR[0] ? cR : cU[0] ? cU : cA);
  moreEarly(b->digital, sizeof b->digital, dR);
  moreEarly(b->digital, sizeof b->digital, dU);
  if (!b->digital[0]) snprintf(b->digital, sizeof b->digital, "%s", dA);
  if (!b->cinema[0] && ehIso(rel)) snprintf(b->cinema, sizeof b->cinema, "%.10s", rel);
  if (!b->status[0] && !b->title_text[0]) return 0;
  b->source2 = "tmdb";
  return 1;
}

static int tmdbMovieFetch(AgSearch *b, const char *imdb, long idT, const char *key2,
                           const char *region) {
  char url[400];
  char *body_text;
  int ok;
  if (idT <= 0) {
    snprintf(url, sizeof url,
             "https://api.themoviedb.org/3/find/%s?api_key=%s"
             "&external_source=imdb_id", imdb, key2);
    body_text = download(url, NULL, NULL);
    if (body_text) {
      const char *v = js_array(body_text, NULL, "movie_results");
      if (v) idT = (long)js_num(v, js_end(v), "id", 0.0);
      free(body_text);
    }
    if (idT <= 0) return 0;
  }
  snprintf(url, sizeof url,
           "https://api.themoviedb.org/3/movie/%ld?api_key=%s&language=%s"
           "&append_to_response=release_dates", idT, key2, desc_tmdb_lang());
  body_text = download(url, NULL, NULL);
  if (!body_text) return 0;
  ok = tmdbMovieRead(b, body_text, region);
  free(body_text);
  return ok;
}

// Trakt: /movies/<imdb>?extended=full ("released" = the US theatrical day,
// status, runtime) and /movies/<imdb>/releases/<country> with release_type
// theatrical/digital/physical.
static void traktMovieFetch(AgSearch *b, const char *imdb, const char *region) {
  const char *cab[3];
  char key2[160], url[200], country[3];
  char *c;
  int st = 0;
  if (!trakt_active() || !trakt_headers_public(cab, key2, sizeof key2)) return;
  if (!b->status[0] || !b->cinema[0]) {
    snprintf(url, sizeof url, "https://api.trakt.tv/movies/%s?extended=full", imdb);
    c = download(url, cab, &st);
    if (c && *c == '{') {
      const char *end_pos = c + strlen(c);
      char rel[40] = "";
      if (!b->source2) b->source2 = "trakt";
      if (!b->status[0]) js_text_root_em(c, end_pos, "status", b->status, sizeof b->status);
      if (!b->title_text[0]) js_text_root_em(c, end_pos, "title", b->title_text, sizeof b->title_text);
      if (!b->synopsis[0]) js_text_root_em(c, end_pos, "overview", b->synopsis, sizeof b->synopsis);
      if (b->duration <= 0) b->duration = (int)js_num(c, end_pos, "runtime", 0.0);
      js_text_root_em(c, end_pos, "released", rel, sizeof rel);
      if (!b->cinema[0] && ehIso(rel)) snprintf(b->cinema, sizeof b->cinema, "%.10s", rel);
    }
    free(c);
  }
  if (b->knowsDigital) return;
  country[0] = (char)(region[0] + 32); country[1] = (char)(region[1] + 32); country[2] = 0;
  { int back;
    for (back = 0; back < 2; back++) {
      const char *v;
      char cin[16] = "", dig[16] = "";
      if (back == 1) { if (!strcmp(country, "us")) break; snprintf(country, sizeof country, "us"); }
      snprintf(url, sizeof url, "https://api.trakt.tv/movies/%s/releases/%s", imdb, country);
      c = download(url, cab, &st);
      if (!c) continue;
      for (v = js_root_array(c); v; ) {
        const char *vf = js_end(v);
        char kind[24] = "", day[40] = "";
        js_text_root_em(v, vf, "release_type", kind, sizeof kind);
        js_text_root_em(v, vf, "release_date", day, sizeof day);
        if (!strcmp(kind, "theatrical") || !strcmp(kind, "limited")) moreEarly(cin, sizeof cin, day);
        else if (!strcmp(kind, "digital")) moreEarly(dig, sizeof dig, day);
        v = js_next(vf);
      }
      if (cin[0] || dig[0]) {
        if (cin[0] && !b->knowsDigital) snprintf(b->cinema, sizeof b->cinema, "%s", cin);
        b->knowsDigital = 1;
        moreEarly(b->digital, sizeof b->digital, dig);
      }
      free(c);
    }
  }
}

// Cinemeta /meta/movie: name, poster, "released" (theatrical) and, sometimes,
// "dvdRelease". It doesn't know streaming dates well, so it never says
// "in theaters now".
static void cinemetaMovieFetch(AgSearch *b, const char *imdb) {
  char url[160], rel[40] = "", dvd[40] = "";
  char *body_text;
  const char *m, *end_pos;
  snprintf(url, sizeof url, "https://v3-cinemeta.strem.io/meta/movie/%s.json", imdb);
  body_text = download(url, NULL, NULL);
  if (!body_text) return;
  m = strstr(body_text, "\"meta\"");
  if (m && (m = strchr(m, '{'))) {
    end_pos = js_end(m);
    if (!b->source2) b->source2 = "cinemeta";
    if (!b->title_text[0]) js_text_root_em(m, end_pos, "name", b->title_text, sizeof b->title_text);
    if (!b->poster[0]) js_text_root_em(m, end_pos, "poster", b->poster, sizeof b->poster);
    js_text_root_em(m, end_pos, "released", rel, sizeof rel);
    js_text_root_em(m, end_pos, "dvdRelease", dvd, sizeof dvd);
    if (!b->cinema[0] && ehIso(rel)) snprintf(b->cinema, sizeof b->cinema, "%.10s", rel);
    if (!b->digital[0] && ehIso(dvd)) snprintf(b->digital, sizeof b->digital, "%.10s", dvd);
  }
  free(body_text);
}

// How long a theatrical run counts as "in theaters now" while no streaming
// date is out.
#define AG_EM_POSTER_DAYS 120

// From the two release days to what the Schedule draws. The NEAREST release
// still to come is next; the latest one that passed is dataUlt.
static void decideMovie(const AgSearch *b, const char *today, char *next, int *lanc,
                         char *ult) {
  long h = daysOfIso(today);
  long c = b->cinema[0] ? daysOfIso(b->cinema) : 0;
  long d = b->digital[0] ? daysOfIso(b->digital) : 0;
  next[0] = 0; ult[0] = 0; *lanc = AG_LANC_NONE;
  if (c && c >= h && (!d || d < h || c <= d)) { snprintf(next, 12, "%s", b->cinema); *lanc = AG_LANC_CINEMA; }
  else if (d && d >= h) { snprintf(next, 12, "%s", b->digital); *lanc = AG_LANC_DIGITAL; }
  if (c && c < h) snprintf(ult, 12, "%s", b->cinema);
  if (d && d < h && (!ult[0] || strcmp(b->digital, ult) > 0)) snprintf(ult, 12, "%s", b->digital);
  if (!next[0] && c && c < h && h - c <= AG_EM_POSTER_DAYS && !d && b->knowsDigital)
    *lanc = AG_LANC_EM_POSTER;
}

static void registerMovie(const char *imdb, const char *title_text, const AgSearch *b,
                           const char *today) {
  char next[12], ult[12];
  int lanc;
  AgReg *r;
  if (!b->source2 && !b->title_text[0] && !b->cinema[0]) return;
  decideMovie(b, today, next, &lanc, ult);
  pthread_mutex_lock(&lock);
  r = getLocked(imdb);
  r->movie = 1;
  if (title_text && title_text[0]) snprintf(r->title_text, sizeof r->title_text, "%s", title_text);
  else if (b->title_text[0]) snprintf(r->title_text, sizeof r->title_text, "%s", b->title_text);
  if (b->poster[0]) snprintf(r->poster, sizeof r->poster, "%s", b->poster);
  r->status = (int)schedule_status_of(b->status);
  snprintf(r->dataNext, sizeof r->dataNext, "%s", next);
  snprintf(r->dataUlt, sizeof r->dataUlt, "%s", ult);
  r->lanc = lanc;
  // Without a source that knows about digital releases, the day it had stays.
  if (b->knowsDigital || b->digital[0]) snprintf(r->digital, sizeof r->digital, "%.10s", b->digital);
  r->season = r->episode2 = 0;
  r->nameEp[0] = 0;
  if (b->synopsis[0]) snprintf(r->synopsis, sizeof r->synopsis, "%s", b->synopsis);
  if (b->genre_name[0])  snprintf(r->genre_name, sizeof r->genre_name, "%s", b->genre_name);
  if (b->duration > 0) r->duration = b->duration;
  r->watched = (long long)time(NULL);
  cacheDirty = 1;
  writeCache();
  pthread_mutex_unlock(&lock);
}

static void fetchMovie(const char *imdb, const char *title_text, long idT,
                        const char *key2, const char *today, const char *region) {
  AgSearch b;
  char next[12], ult[12];
  int lanc;
  memset(&b, 0, sizeof b);
  if (key2 && key2[0]) tmdbMovieFetch(&b, imdb, idT, key2, region);
  traktMovieFetch(&b, imdb, region);
  if (!b.cinema[0] || !b.title_text[0] || !b.poster[0]) cinemetaMovieFetch(&b, imdb);
  decideMovie(&b, today, next, &lanc, ult);
  printf("[schedule] %s (movie): source=%s theater=%s digital=%s -> %s %d\n", imdb,
         b.source2 ? b.source2 : "none", b.cinema[0] ? b.cinema : "-",
         b.digital[0] ? b.digital : "-", next[0] ? next : "no", lanc);
  registerMovie(imdb, title_text, &b, today);
}

// THE QUEUE IS COPIED ON THE MAIN THREAD, before the thread is born. Until now
// the thread read `lista` directly, and schedule_build (main thread, on every
// alternating reminder) rewrites the same list — the copy at the start of the
// thread raced against it. threadLive guarantees only one queue at a time, so the
// vectors can be static.
static char queueImdb[AG_MAX][24];
static char queueTitle[AG_MAX][160];
static char queuePoster[AG_MAX][512];
static long queueTmdb[AG_MAX];
static int  queueMovie[AG_MAX];
static int  nQueue;
static char queueToday[12];
static char queueRegion[3];
static int  versionThread;

static void *threadSchedule(void *arg) {
  int i;
  // THE AGENDA USES THE TMDB KEY EVEN WITH THE "TMDB" SETTING OFF (owner's
  // decision, 09/22). The setting exists so the CATALOG does not turn into TMDB
  // for whoever came from the web app; here TMDB only enriches the list of
  // followed series — network, season milestone, next-episode date — and
  // without it half the rows were left with nothing on the Samsung. A package
  // with no key at all falls back to Trakt and Cinemeta as before.
  const char *key2 = desc_key_tmdb_fallback();
  (void)arg;
  for (i = 0; i < nQueue; i++) {
    if (queueMovie[i])
      fetchMovie(queueImdb[i], queueTitle[i], queueTmdb[i], key2, queueToday, queueRegion);
    else
      fetchSeries(queueImdb[i], queueTitle[i], queuePoster[i], queueTmdb[i], key2, queueToday);
  }
  pthread_mutex_lock(&lock);
  threadLive = 0;
  versionThread++;
  pthread_mutex_unlock(&lock);
  return NULL;
}

// TRIED IN THIS RUN: a series queued in the last 10 minutes is not queued
// again, and does not count as pending. A series no source knows (or no
// network) stayed "stale" forever: the Home's startup hold would wait for it
// on every launch, and each new list revision would fetch it again.
#define AG_TRIED 256
static struct { char imdb[24]; long long em; } tried[AG_TRIED];
static int nTried;
static int triedRecent(const char *imdb) {
  int i;
  long long now = (long long)time(NULL);
  for (i = 0; i < nTried; i++)
    if (!strcmp(tried[i].imdb, imdb)) return now - tried[i].em < 600;
  return 0;
}
static void markTried(const char *imdb) {
  int i;
  for (i = 0; i < nTried; i++) if (!strcmp(tried[i].imdb, imdb)) break;
  if (i == nTried) {
    if (nTried < AG_TRIED) nTried++;
    else i = (int)(time(NULL) % AG_TRIED);
  }
  snprintf(tried[i].imdb, sizeof tried[i].imdb, "%s", imdb);
  tried[i].em = (long long)time(NULL);
}

void schedule_update_consecutive(void) {
  pthread_t f;
  int i;
  // WITHOUT THE KEY GUARD: Cinemeta asks for no key at all, and it was this line
  // that left the Agenda empty with the TMDB setting off. The tests do not
  // touch the network because they swap the GET for schedule_net_test.
  pthread_mutex_lock(&lock);
  if (threadLive) { pthread_mutex_unlock(&lock); return; }
  pthread_mutex_unlock(&lock);
  nQueue = 0;
  snprintf(queueToday, sizeof queueToday, "%s", schedule_today());
  regionMovies(queueRegion);
  for (i = 0; i < nFollows && nQueue < AG_MAX; i++) {
    int idc;
    const CatItem *ci;
    if (!needsFetch(follows[i].imdb) || triedRecent(follows[i].imdb)) continue;
    markTried(follows[i].imdb);
    snprintf(queueImdb[nQueue], sizeof queueImdb[nQueue], "%s", follows[i].imdb);
    snprintf(queueTitle[nQueue], sizeof queueTitle[nQueue], "%s", follows[i].title_text);
    snprintf(queuePoster[nQueue], sizeof queuePoster[nQueue], "%s", follows[i].poster);
    idc = cat_index_by_imdb(follows[i].imdb);
    ci = idc >= 0 ? cat_item(idc) : NULL;
    queueTmdb[nQueue] = ci ? ci->tmdb : 0;
    queueMovie[nQueue] = follows[i].movie;
    nQueue++;
  }
  // Nothing to fetch = no thread. It is also what keeps the captures (cache all
  // "fresh") away from the network.
  if (!nQueue) return;
  pthread_mutex_lock(&lock);
  threadLive = 1;
  pthread_mutex_unlock(&lock);
  if (pthread_create(&f, NULL, threadSchedule, NULL) != 0) {
    pthread_mutex_lock(&lock); threadLive = 0; pthread_mutex_unlock(&lock);
    return;
  }
  pthread_detach(f);
}

typedef struct { char imdb[24], title_text[160], today[12], region[3]; long tmdb; } MovieAsk;
static void *threadMovie(void *arg) {
  MovieAsk *a = arg;
  fetchMovie(a->imdb, a->title_text, a->tmdb, desc_key_tmdb_fallback(), a->today, a->region);
  free(a);
  pthread_mutex_lock(&lock);
  versionThread++;
  pthread_mutex_unlock(&lock);
  return NULL;
}

#define AG_LOOK_UP_YEARS 2
void schedule_look_up_movie(const char *imdb, const char *title_text, long tmdb, int year) {
  MovieAsk *a;
  pthread_t f;
  if (!imdb || strncmp(imdb, "tt", 2) || strchr(imdb, ':')) return;
  if (year > 0 && year < schedule_year(schedule_today()) - AG_LOOK_UP_YEARS) return;
  schedule_start();
  if (!needsFetch(imdb) || triedRecent(imdb)) return;
  a = calloc(1, sizeof *a);
  if (!a) return;
  markTried(imdb);
  snprintf(a->imdb, sizeof a->imdb, "%s", imdb);
  if (title_text) snprintf(a->title_text, sizeof a->title_text, "%s", title_text);
  snprintf(a->today, sizeof a->today, "%s", schedule_today());
  regionMovies(a->region);
  a->tmdb = tmdb;
  if (pthread_create(&f, NULL, threadMovie, a) == 0) pthread_detach(f);
  else free(a);
}

int schedule_version(void) {
  int v;
  pthread_mutex_lock(&lock);
  v = versionThread;
  pthread_mutex_unlock(&lock);
  return v;
}

int schedule_pending(void) {
  int i, q = viewsLoading;
  for (i = 0; i < nFollows; i++) {
    if (needsFetch(follows[i].imdb) && !triedRecent(follows[i].imdb)) q++;
    // Trakt's "caught up?" answer still on its way (the Home's startup hold).
    else if (!follows[i].movie && !follows[i].asked && visibleStatus(&follows[i]) &&
             emDay(&follows[i]) < 0) q++;
  }
  return q;
}

int schedule_updating(void) {
  int v;
  pthread_mutex_lock(&lock);
  v = threadLive;
  pthread_mutex_unlock(&lock);
  return v;
}

// ---------------------------------------------------------------------------
// LAST AIRED EPISODE NUMBER and the "New episode" question (schedule.h)
// ---------------------------------------------------------------------------
void schedule_register_ult(const char *imdb, int season, int episode2) {
  char id[24];
  AgReg *r;
  if (!season || !episode2) return;
  seriesOf(id, sizeof id, imdb);
  if (!id[0]) return;
  pthread_mutex_lock(&lock);
  r = findLocked(id);
  if (r && (r->ultT != season || r->ultE != episode2)) {
    r->ultT = season; r->ultE = episode2; cacheDirty = 1;
    writeCache();
  }
  pthread_mutex_unlock(&lock);
}

int schedule_ep_recent(const char *imdb, int days, int *season, int *episode2) {
  char id[24];
  AgReg *r;
  int ok = 0;
  seriesOf(id, sizeof id, imdb);
  if (!id[0]) return 0;
  pthread_mutex_lock(&lock);
  r = findLocked(id);
  if (r) {
    // The NEXT episode's day has come (the record is from before it aired), or
    // the LAST one aired within the window. Same two cases as schedule_drops.
    int d = r->dataNext[0] ? schedule_days(r->dataNext) : AG_NO_DATA;
    if (d != AG_NO_DATA && d <= 0 && d >= -days && r->season > 0 && r->episode2 > 0) {
      *season = r->season; *episode2 = r->episode2; ok = 1;
    } else if (r->dataUlt[0] && r->ultT > 0 && r->ultE > 0) {
      d = schedule_days(r->dataUlt);
      if (d != AG_NO_DATA && d <= 0 && d >= -days) {
        *season = r->ultT; *episode2 = r->ultE; ok = 1;
      }
    }
  }
  pthread_mutex_unlock(&lock);
  return ok;
}
