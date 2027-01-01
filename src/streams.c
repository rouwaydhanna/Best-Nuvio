#include "streams.h"
#include "app.h"
#include "lang.h"
#include "badges.h"
#include "source_badges.h"
#include <pthread.h>
#include "net.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "reveal.h"
#include "layout.h"
#include "settings.h"   /* settings_quality: o teto de "Qualidade maxima" */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include <ctype.h>
#include <strings.h>
#include <unistd.h>
#include "addons.h"
#include "milestone.h"
#include "debrid.h"
#include "auto_source.h"
#include "source_filter.h"
#include "source_rank.h"
#include "home_release.h"
#include "fake_sources.h"
#include "source_notice.h"
#include "orig_lang.h"
#include "progress.h"
#include "data.h"
#include <stdatomic.h>
#include "video.h"
#include "buttons.h"
#include "pointer.h"
#include "tex_cache.h"
#include "film_light.h"
#include "langs.h"
#include "player.h"
#include "source_card.h"
#include "source_pref.h"

#define SHEET_W       1030.0f
#define SHEET_LINE   238.0f
#define SHEET_TOP    260.0f
#define SHEET_AUDIO_W  88.0f
#define SHEET_AUDIO_N   8
#define SHEET_AUDIO_BAR 6.0f
#define SHEET_AUDIO_GAP 5.0f
// Channel 0..255 saturated: the secondary inks add a step to the channel, and
// over a dark accent the main one is already 255.
#define C8(v) ((v)>255?255:(v))

static Stream *list;
static int n = 0;
// How good each source of the list is (source_rank.h), and what that was judged by.
// Written by the UI thread under seeLock, like the list.
static long *rank;
static SourceWish wish;
static unsigned wishGen;
#define AUTO_EXCL_MAX 32
static int autoRemovedOnes[AUTO_EXCL_MAX];
static int nAutoDeleted;
static pthread_mutex_t autoExclLock = PTHREAD_MUTEX_INITIALIZER;
// Lock between the list and the verification threads (see Lote, below): the
// list swap and the threads' reads/writes in `lista[]` go through it.
static pthread_mutex_t seeLock = PTHREAD_MUTEX_INITIALIZER;
// Rises with each new list, under seeLock. Verification compares before saving
// the
// resolved url: an index from one list doesn't apply to the next (see
// verifyOne).
static unsigned listGen;
static int current = -1, reload;
static char context[320];
static char titleScreen[160], logoScreen[512], bgScreen[512];
// THE LIST'S TARGET — issue #101. See the long note in streams.h:
// `targetRequest` is the stamp of the next request and `targetList` that of the
// list in memory. 64 is the same size app.c uses to build "tt1234567:99:99" and
// for stalker/xtream channel ids, which are the largest that pass through here.
static char targetRequest[64], targetList[64];
static void rankAgain(int anyway);
static int minutesOf(const char *base, int season, int episode);
static int minutesOfTarget(void);
static void *askMinutes(void *id) { home_release_ask(id); free(id); return NULL; }
void stream_set_target(const char *id) {
  int other = strcmp(targetRequest, id ? id : "");
  snprintf(targetRequest, sizeof targetRequest, "%s", id ? id : "");
  // "Original" as the audio language: the best source depends on which one that is.
  if (other && !strncmp(targetRequest, "tt", 2)) orig_lang_request(targetRequest, strchr(targetRequest, ':') != NULL, 0);
  // And how long the film runs, without which nobody knows what is too heavy: a card of
  // Continue Watching has only its year.
  if (other && !strncmp(targetRequest, "tt", 2) && !strchr(targetRequest, ':') && !minutesOfTarget()) {
    pthread_t t;
    char *id = strdup(targetRequest);
    if (id && !pthread_create(&t, NULL, askMinutes, id)) pthread_detach(t);
    else free(id);
  }
}
int stream_list_of_target(const char *id) {
  if (!id || !*id || !targetList[0] || n < 1) return 0;
  return !strcmp(targetList, id);
}
void stream_set_current(int i) { current = i >= 0 && i < n ? i : -1; }
int stream_current(void) { return current; }

// THE SOURCE THE PERSON HAD ALREADY CHOSEN for this title, when it exists in
// this list. Who finds it is source_pref.c (the equality rule lives there);
// here it's just an index that goes to the FRONT of the verification queue.
//
// Why a stored index and not a parameter of stream_first_good: verification
// runs on its own thread, triggered by app.c with the list already ready, and
// adding a parameter would force the thread to carry the title id — which it
// doesn't have and shouldn't need.
static int preferred = -1;
void stream_prefer(int i) { preferred = (i >= 0 && i < n) ? i : -1; }
int stream_preferred(void) { return preferred; }
static int autoDeletedNoLock(int idx_) {
  int i;
  for (i = 0; i < nAutoDeleted; i++)
    if (autoRemovedOnes[i] == idx_) return 1;
  return 0;
}
static int autoDeleted(int idx_) {
  int result;
  pthread_mutex_lock(&autoExclLock);
  result = autoDeletedNoLock(idx_);
  pthread_mutex_unlock(&autoExclLock);
  return result;
}
int stream_auto_delete(int idx_) {
  int result = 0;
  pthread_mutex_lock(&autoExclLock);
  if (idx_ >= 0 && idx_ < n && !autoDeletedNoLock(idx_) &&
      nAutoDeleted < AUTO_EXCL_MAX) {
    autoRemovedOnes[nAutoDeleted++] = idx_;
    result = 1;
  }
  pthread_mutex_unlock(&autoExclLock);
  return result;
}
// Back into the queue: nothing better than it was left.
void stream_auto_restore(int idx_) {
  int k = 0;
  pthread_mutex_lock(&autoExclLock);
  for (int q = 0; q < nAutoDeleted; q++) if (autoRemovedOnes[q] != idx_) autoRemovedOnes[k++] = autoRemovedOnes[q];
  nAutoDeleted = k;
  pthread_mutex_unlock(&autoExclLock);
}
// Is there one left that can be in the wanted language, going by its name, and is ready to
// play? `but` turned out not to be.
// Would the next automatic choice play well, going by its name? Not another heavy one, and
// none that something serious is said against.
int stream_auto_fine(void) {
  int i = stream_auto(), r;
  pthread_mutex_lock(&seeLock);
  r = i >= 0 && i < n && !(source_against(&list[i], &wish) & ~(SOURCE_NOT_SEEDED | SOURCE_NOT_CLEAN | SOURCE_NOT_SURE));
  pthread_mutex_unlock(&seeLock);
  return r;
}
int stream_auto_speaks(int but) {
  int r = 0;
  pthread_mutex_lock(&seeLock);
  for (int i = 0; i < n && !r; i++)
    r = i != but && !autoDeleted(i) &&
        !(source_against(&list[i], &wish) & (SOURCE_NOT_LANGUAGE | SOURCE_NOT_SURE | SOURCE_NOT_HEARD | SOURCE_NOT_COLORED |
                                             SOURCE_NOT_READY | SOURCE_NOT_OPENED | SOURCE_NOT_PLAYABLE | SOURCE_NOT_WANTED));
  pthread_mutex_unlock(&seeLock);
  return r;
}
// Takes one out of the list for good: found out to be a fake while playing. The others
// move up, so whoever is checking an index of the old list has to start again (listGen).
void stream_remove(int i) {
  int q, k = 0;
  if (i < 0 || i >= n) return;
  pthread_mutex_lock(&seeLock);
  memmove(list + i, list + i + 1, sizeof *list * (size_t)(n - i - 1));
  if (rank) memmove(rank + i, rank + i + 1, sizeof *rank * (size_t)(n - i - 1));
  n--;
  listGen++;
  pthread_mutex_unlock(&seeLock);
  pthread_mutex_lock(&autoExclLock);
  for (q = 0; q < nAutoDeleted; q++)
    if (autoRemovedOnes[q] != i) autoRemovedOnes[k++] = autoRemovedOnes[q] - (autoRemovedOnes[q] > i);
  nAutoDeleted = k;
  pthread_mutex_unlock(&autoExclLock);
  current = -1;
  if (preferred == i) preferred = -1;
  else if (preferred > i) preferred--;
}
void stream_sheet_context(const char *s) { snprintf(context, sizeof context, "%s", s ? s : ""); }
void stream_sheet_identity(const CatItem *item) {
  snprintf(titleScreen, sizeof titleScreen, "%s", item ? item->title_text : "");
  snprintf(logoScreen, sizeof logoScreen, "%s", item ? item->logo : "");
  snprintf(bgScreen, sizeof bgScreen, "%s", item ? item->backdrop : "");
}
// What is playing, for the technical information: "Blu-ray remux, 55 Mbps, the best of 73".
void stream_about_current(char *dst, size_t size) {
  pthread_mutex_lock(&seeLock);
  dst[0] = 0;
  if (current >= 0 && current < n) {
    const Stream *s = &list[current];
    long top = -1;
    // What was tried and failed today isn't better.
    for (int i = 0; rank && i < n; i++) if (!autoDeleted(i) && rank[i] > top) top = rank[i];
    source_kind_text(s, &wish, dst, size);
    if (n > 1 && rank && rank[current] >= top) {
      size_t k = strlen(dst);
      snprintf(dst + k, size - k, k ? i18n(", the best of %d sources") : i18n("The best of %d sources"), n);
    }
  }
  pthread_mutex_unlock(&seeLock);
}
int stream_sheet_reload(void) { int r = reload; reload = 0; return r; }

static int is_open_f = 0, focus = 0, choice = -1;
static float anim = 0.0f, scroll = 0.0f;
// Speed of the scroll's 2nd order spring (anim_spring2): soft start and
// exponential tail, the SAME curve Home measures. The 1st order one that was
// here started at max speed and the first frame already jumped 12%.
static float velRol = 0.0f;
// Highlight line, in ITEM units (2.4 = between the third and fourth). The
// highlight slides between lines instead of jumping: with the dry jump the
// sheet seemed to change content on each key, and on a D-pad it's the
// highlight's continuity that says "it's still the same list, you just moved".


static const char *containerDa(const Stream *s) {
  if (s->mp4 || strstr(s->url, ".mp4") || strstr(s->label2, ".mp4")) return "MP4";
  if (strstr(s->url, ".mkv") || strstr(s->file, ".mkv") || strstr(s->description, ".mkv")) return "MKV";
  if (strstr(s->url, ".m3u8") || strstr(s->label2, "HLS")) return "HLS";
  // THE KEY GOES THROUGH i18n HERE, and not in the caller. The other three
  // returns are acronyms equal in both languages (MP4, MKV, HLS) and have
  // nothing to translate; only this one is a word. It stayed raw because the
  // caller builds the line with snprintf and the i18n sweep doesn't cover
  // function return values — it showed in the album photo in English, with
  // "ARQUIVO" in the middle of "Sources", "Reload" and "Automatic pick".
  return i18n("FILE");
}

static Uint32 receivedEm;
// Torrents the last list threw away for lack of debrid: with 0 in the list and
// this > 0, the cause of the empty sheet is "missing debrid account", not "the
// addons don't have it" (1.3.12: "145 torrents without debrid discarded" and
// empty sheet).
static int discardedNoDebrid;
// What "Hide bad sources" took out of the last list (source_filter.h).
static SourceHidden hidden;

Uint32 stream_age_ms(void) {
  return receivedEm ? SDL_GetTicks() - receivedEm : 0xFFFFFFFFu;
}

// The film's running time in minutes, 0 when nobody has said.
static int minutesOfTarget(void) {
  int min = minutesOf(targetRequest, 0, 0);
  return min > 0 ? min : home_release_minutes(targetRequest);
}

// --- sources that played a notice instead of the video (source_notice.h) ------------

static int lastNotice;     // of the best one tried in this list
int stream_last_notice(void) { return lastNotice; }
int stream_minutes(void) { return wish.minutes; }
static void setTrouble(Stream *s, int kind) {
  // "Still downloading" is what the add-on's own mark says as well.
  if (kind == NOTICE_LOADING) s->outsideCache = 1;
  else if (kind == NOTICE_NONE && s->trouble == NOTICE_LOADING) s->outsideCache = 0;
  s->trouble = kind;
}
// With seeLock held, from any thread. The refused account is not the source's trouble.
static void markTrouble(int i, int kind) {
  if (!lastNotice) lastNotice = kind;
  if (kind == NOTICE_ACCOUNT) return;
  setTrouble(&list[i], kind);
  fake_sources_set_trouble(targetList, &list[i], kind);
  if (rank) rank[i] = source_rank(&list[i], &wish);
  wishGen++;       // what the sheet says about it and about the best one changed
}
void stream_mark_trouble(int i, int kind) {
  if (i < 0 || i >= n || (kind == NOTICE_NONE && !list[i].trouble)) return;
  pthread_mutex_lock(&seeLock);
  if (i < n) markTrouble(i, kind);
  pthread_mutex_unlock(&seeLock);
}

// THE SOUND, FROM THE FILE ITSELF: a disc copy that begins with TrueHD, which this TV can't
// play, nearly always has another track. With seeLock held.
static void markMute(int i, int mute) {
  if (list[i].mute == mute) return;
  list[i].mute = mute;
  if (rank) rank[i] = source_rank(&list[i], &wish);
  wishGen++;
}
void stream_mark_mute(int i, int mute) {
  pthread_mutex_lock(&seeLock);
  if (i >= 0 && i < n) markMute(i, mute);
  pthread_mutex_unlock(&seeLock);
}

// `answer` = what the add-ons said about a movie or episode, which goes through
// "Hide bad sources"; `complete` = nobody is still answering.
static void setList(const Stream *l, int count, int answer, int complete) {
  int i, k = 0;
  receivedEm = SDL_GetTicks();
  Stream *new2 = l && count > 0 ? malloc(sizeof(Stream) * (size_t)count) : NULL;
  if (l && count > 0 && !new2) return;
  // A torrent without url only stays if there's debrid to resolve it; otherwise
  // it would be a line that never plays (the web's shouldListStream).
  for (i = 0; i < count && new2; i++)
    if (l[i].url[0] || debrid_active()) new2[k++] = l[i];
  lastNotice = NOTICE_NONE;
  for (i = 0; i < k && answer; i++) setTrouble(&new2[i], fake_sources_trouble(targetRequest, &new2[i]));
  if (new2 && count - k) printf("[source] %d torrents without debrid discarded\n", count - k);
  discardedNoDebrid = new2 ? count - k : 0;
  memset(&hidden, 0, sizeof hidden);
  if (new2 && answer && settings_hide_bad_sources()) {
    int before = k;
    int film = !strchr(targetRequest, ':');
    SourceRules rules = { film, film ? minutesOfTarget() : 0,
                          film ? home_release_early(targetRequest) : 0,
                          fake_sources_known, targetRequest };
    k = source_filter(new2, k, &rules, &hidden);
    // TOO FEW TO TRUST counts as none. While the plugins are still answering it
    // is only "not yet": the list waits empty and the search goes on.
    if (!source_enough(new2, k, &hidden)) { hidden.few = k; k = 0; }
    if (!k && !complete) memset(&hidden, 0, sizeof hidden);
    else if (k < before)
      printf("[source] bad ones hidden: %d cinema recordings, %d fakes, %d with few seeders, "
             "%d that say nothing%s, %d too few to trust; %d of %d stay\n",
             hidden.cam, hidden.fake, hidden.seeds, hidden.early,
             hidden.onlyCinema ? " (the film is only in cinemas)" : "", hidden.few, k, before);
  }
  long *newRank = new2 && k > 0 ? calloc((size_t)k, sizeof *newRank) : NULL;
  pthread_mutex_lock(&seeLock);
  free(list); list = new2; n = new2 ? k : 0; current = -1;
  free(rank); rank = newRank;
  listGen++;
  pthread_mutex_unlock(&seeLock);
  pthread_mutex_lock(&autoExclLock);
  nAutoDeleted = 0;
  pthread_mutex_unlock(&autoExclLock);
  // NEW LIST, OLD INDEX DOESN'T APPLY. The preferred one is a position in the
  // PREVIOUS list; kept, it would point to another source of the next episode —
  // the kind of defect that plays the wrong thing without any error in the log.
  preferred = -1;
  focus = 0;
  // THE LIST INHERITS THE REQUEST'S STAMP (issue #101). Who publishes is
  // addons.c, which only knows ITS target — and its may already be obsolete
  // when the response arrives. The stamp comes from whoever asked, in app.c,
  // and it's what lets any consumer ask "is this list for the episode I want?".
  snprintf(targetList, sizeof targetList, "%s", targetRequest);
  rankAgain(1);
}

void stream_set_list(const Stream *l, int count) { setList(l, count, 0, 1); }
int stream_set_found(const Stream *l, int count, int complete) {
  setList(l, count, 1, complete);
  return n;
}

int stream_reason_hidden(char *dst, unsigned size) {
  if (!dst || !size || n > 0) return 0;
  // The film's fault, not the sources': whatever is out there today is not worth a look.
  if (hidden.onlyCinema)
    snprintf(dst, size, "%s", i18n("Still only in cinemas, no real copy is out yet"));
  else if (hidden.few == 1) snprintf(dst, size, "%s", i18n("Only 1 good source found, too few to trust"));
  else if (hidden.few) snprintf(dst, size, i18n("Only %d good sources found, too few to trust"), hidden.few);
  else if (hidden.fake && hidden.cam) snprintf(dst, size, "%s", i18n("Only fakes and cinema recordings so far"));
  else if (hidden.fake && hidden.seeds)
    snprintf(dst, size, "%s", i18n("Only fakes and sources with fewer than 3 seeders"));
  else if (hidden.fake) snprintf(dst, size, "%s", i18n("Every source found so far is a fake"));
  else if (hidden.cam && hidden.seeds)
    snprintf(dst, size, "%s", i18n("Only cinema recordings and sources with fewer than 3 seeders"));
  else if (hidden.cam) snprintf(dst, size, "%s", i18n("Only cinema recordings (CAM) so far"));
  else if (hidden.seeds) snprintf(dst, size, "%s", i18n("Every source has fewer than 3 seeders"));
  else return 0;
  return 1;
}

void stream_invalidate(const char *because) {
  if (n > 0) {
    printf("[source] %d sources from %s discarded: %s\n", n,
           targetList[0] ? targetList : "(no target)", because ? because : "");
    fflush(stdout);
  }
  stream_set_list(NULL, 0);
  targetList[0] = 0;
}

int stream_n(void) {
  return n;
}

const Stream *stream_item(int i) {
  return i >= 0 && i < n ? &list[i] : NULL;
}

// QUALITY CEILING CHOSEN IN SETTINGS, which until now did nothing.
//
// "Maximum quality" (Automatic / 4K / 1080p / 720p) was saved, synced with the
// account and read by NOBODY: `settings_quality()` had no consumer in source
// choice. Whoever set 1080p kept opening the 4K source — including on live
// channels, where the 4K is first in the addon's list and, on a connection that
// can't sustain it, it's exactly the one that's slow or doesn't open.
//
// Returns 0 for "no ceiling".
static int heightMax(void) {
  const char *q = settings_quality();
  if (!q || !q[0]) return 0;
  if (!strcmp(q, "4K"))    return 2160;
  if (!strcmp(q, "1080p")) return 1080;
  if (!strcmp(q, "720p"))  return 720;
  return 0;                                  // "Automatica"
}

// 1 when the source fits the ceiling. A source WITHOUT declared height fits:
// most channels state no resolution, and refusing what's unknown would leave
// the person without a source because of a field the addon didn't fill.
static int fitsNoCeiling(const Stream *s) {
  int ceiling = heightMax();
  return !ceiling || !s->height_px || s->height_px <= ceiling;
}

// --- WHAT THE LIST IS JUDGED BY (source_rank.h) --------------------------------

#define SPEED_FILE "speed.txt"   // kbps, from the speed test
static atomic_int speedKnown = -1;
static int speedKbps(void) {
  int k = atomic_load(&speedKnown);
  if (k < 0) {
    char *t = data_read(SPEED_FILE);
    k = t ? atoi(t) : 0;
    if (k < 0) k = 0;
    free(t);
    atomic_store(&speedKnown, k);
  }
  return k;
}

// WHAT FILMS HAVE SHOWN (stall_watch.h): the weight of the one that kept stopping, and when,
// and the heaviest one that played through. The first is forgotten after a month and with a
// new speed test: it may have been a bad evening.
#define WEIGHT_FILE "film-weight.txt"
#define WEIGHT_LASTS (30L * 24 * 3600)
static struct { int read, stopped, played; long at; } weight;
static void weightRead(void) {
  char *t;
  if (weight.read) return;
  weight.read = 1;
  if ((t = data_read(WEIGHT_FILE)) != NULL && sscanf(t, "%d %ld %d", &weight.stopped, &weight.at, &weight.played) < 3)
    weight.stopped = weight.played = 0;
  free(t);
}
static void weightWrite(void) {
  char t[64];
  snprintf(t, sizeof t, "%d %ld %d\n", weight.stopped, weight.at, weight.played);
  data_write(WEIGHT_FILE, t);
}
// The most this connection carries, as far as is known, and the most a film has had here.
static int carried(void) {
  int most = speedKbps();
  weightRead();
  if (weight.stopped && labs((long)time(NULL) - weight.at) < WEIGHT_LASTS && (!most || weight.stopped * 9 / 10 < most))
    most = weight.stopped * 9 / 10;
  return most;
}
void stream_weight_stopped(int kbps) {
  // A light film that stops says that its server is slow, not what the TV can take.
  if (kbps < 25000) return;
  weightRead();
  weight.stopped = kbps; weight.at = (long)time(NULL);
  if (weight.played >= kbps) weight.played = 0;
  weightWrite();
  rankAgain(0);
}
void stream_weight_played(int kbps) {
  int lift;
  weightRead();
  lift = weight.stopped && kbps > weight.stopped * 9 / 10;
  if (kbps <= weight.played && !lift) return;
  if (lift) weight.stopped = 0;
  if (kbps > weight.played) weight.played = kbps;
  weightWrite();
  rankAgain(0);
}
void stream_set_speed(int kbps) {
  char t[16];
  if (kbps <= 0) return;
  atomic_store(&speedKnown, kbps);
  snprintf(t, sizeof t, "%d\n", kbps);
  data_write(SPEED_FILE, t);
  weightRead();
  if (weight.stopped) { weight.stopped = 0; weightWrite(); }
}

// How long a title runs, in minutes. 0 = not known yet. An episode that doesn't say it
// runs as long as its show's episodes do. A title can be in the catalog twice, and only
// the one whose page was opened knows more than the year.
static int minutesOf(const char *base, int season, int episode) {
  int usual = 0;
  for (int i = 0, all = cat_n(); i < all; i++) {
    const CatItem *c = cat_item(i);
    const char *t;
    if (!c || strcmp(cat_id_source(c), base)) continue;
    // "2006 · 130 min", but also "2022 · 3 seasons".
    if (!usual && strstr(c->meta, "min") && (t = strstr(c->meta, "\xc2\xb7")) != NULL) usual = cat_minutes(t + 2);
    for (int k = 0, m = episode ? cat_n_episodes(i) : 0; k < m; k++) {
      const CatEp *e = cat_episode(i, k);
      if (e && e->season == season && e->episode2 == episode && cat_minutes(e->duration)) return cat_minutes(e->duration);
    }
  }
  return usual;
}

// Judges the list again when what it is judged by changed: the title's language and its
// running time arrive after the sources, and the settings may be changed meanwhile.
static void rankAgain(int anyway) {
  SourceWish w;
  char base[64];
  int season = 0, episode = 0;
  const char *id = n > 0 && targetList[0] ? targetList : targetRequest;
  memset(&w, 0, sizeof w);
  prog_content_id(base, sizeof base, id, &season, &episode);
  if (!strncmp(base, "tt", 2)) {
    char own[8];
    orig_lang_of(base, own, sizeof own);
    snprintf(w.original, sizeof w.original, "%s", own);
    snprintf(w.audio, sizeof w.audio, "%s", lang_audio_for(own));
    w.own = lang_audio_is_original();
    w.series = episode > 0;
    w.minutes = minutesOf(base, season, episode);
    if (!w.minutes && !w.series) w.minutes = home_release_minutes(base);
  }
  w.speedKbps = carried();
  w.provenKbps = weight.played;
  w.maxHeight = heightMax();
  w.vision = video_own_films();
  w.truehd = video_own_truehd();
  if (!anyway && !memcmp(&w, &wish, sizeof w)) return;
  pthread_mutex_lock(&seeLock);
  // Looked at with the other player in mind: a copy with nothing but TrueHD is one to look at again.
  for (int i = 0; w.truehd != wish.truehd && i < n; i++) if (list[i].facts.truehd) list[i].mute = 0;
  wish = w;
  wishGen++;
  for (int i = 0; rank && i < n; i++) rank[i] = source_rank(&list[i], &wish);
  pthread_mutex_unlock(&seeLock);
}

// WHY THE BEST ONE IS THE BEST, and what is against the others: worked out when the
// list, what it is judged by or the source asked about changes, not in every frame.
static const char *aboutSource(int i, int best) {
  static struct { unsigned list, wish; int i, best, out, english; char text[160]; } kept[2];
  int k = i == best, out, english = settings_lang_english();
  pthread_mutex_lock(&autoExclLock); out = nAutoDeleted; pthread_mutex_unlock(&autoExclLock);
  if (i < 0 || i >= n) return "";
  if (kept[k].list == listGen && kept[k].wish == wishGen && kept[k].i == i && kept[k].best == best &&
      kept[k].out == out && kept[k].english == english) return kept[k].text;
  kept[k].list = listGen; kept[k].wish = wishGen; kept[k].i = i; kept[k].best = best;
  kept[k].out = out; kept[k].english = english;
  if (i == best) {
    unsigned char *failed = calloc((size_t)n, 1);
    for (int j = 0; failed && j < n; j++) failed[j] = (unsigned char)autoDeleted(j);
    source_why(list, n, best, failed, &wish, kept[k].text, sizeof kept[k].text);
    free(failed);
  } else source_drawback(&list[i], &wish, kept[k].text, sizeof kept[k].text);
  return kept[k].text;
}

// For a list that is not the open title's: only what the names say.
long stream_points(const Stream *s) {
  SourceWish w;
  if (!s) return 0;
  memset(&w, 0, sizeof w);
  w.maxHeight = heightMax();
  w.vision = video_own_films();
  w.truehd = video_own_truehd();
  return source_rank(s, &w);
}
int  stream_fits_no_ceiling(const Stream *s) { return s ? fitsNoCeiling(s) : 1; }


// AN HLS PLAYLIST WITHOUT A SINGLE SEGMENT is a DEAD source, and it passed
// verification.
//
// MEASURED on the LG, a FrostView channel the owner reported as "doesn't play
// anymore": the proxy returns HTTP 200, `application/vnd.apple.mpegurl`, 98
// bytes:
// #EXTM3U
// #EXT-X-VERSION:3
// #EXT-X-TARGETDURATION:2
// #EXT-X-MEDIA-SEQUENCE:0
// #EXT-X-PLAYLIST-TYPE:LIVE Header and nothing more — no #EXTINF, no .ts, no
// variant. The origin (praia13.com) answers 522, i.e. the channel went down and
// the proxy started serving a skeleton. net_url_final only asks "does the URL
// resolve?", and it does:
// the source was marked OK, went to the pipeline, and webOS answered `errorCode
// 100 "Playing error"` — which is the symptom with no clue at all. Another
// channel of the same addon returns 1585 bytes and plays, so this separates
// dead source from live source on the same server.
//
// Only for .m3u8: the cost is a GET of a few KB on the source that was going to
// be used anyway, and only happens on the candidate that got this far. MP4 is
// still judged by the address, as before.
static int playlistEmpty(const char *url, const char *headers) {
  char *body_text;
  const char *vec[8];
  char copy[512];
  long n = 0;
  int empty, status = 0, nc = 0;
  if (!strstr(url, ".m3u8") && !strstr(url, "m3u8")) return 0;
  // The headers the addon required (behaviorHints.proxyHeaders). Without them a
  // CDN that checks Referer returns 403 — measured: 403 without, 200 with.
  if (headers && *headers) {
    char *l, *ctx = NULL;
    snprintf(copy, sizeof copy, "%s", headers);
    for (l = strtok_r(copy, "\n", &ctx); l && nc < 7; l = strtok_r(NULL, "\n", &ctx))
      vec[nc++] = l;
  }
  vec[nc] = NULL;
  body_text = net_download_st(url, 8, nc ? vec : NULL, &status);
  if (body_text) n = (long)strlen(body_text);
  if (!body_text) return 0;    // didn't download: not proof of empty, let it pass
  // A STATUS OUTSIDE 2xx ISN'T AN EMPTY PLAYLIST — IT'S A REFUSAL, AND THE BODY
  // IS THE ERROR PAGE.
  //
  // This branch is the defect of the 17/09 report on the Samsung target. There
  // the request goes out via XHR, and the browser FORBIDS setting Referer,
  // Origin and User-Agent:
  // the headers above are silently ignored and the CDN answers 403. The 403
  // body (4.5 KB of HTML) came back as if it were the playlist, had no #EXTINF,
  // and the channel was marked "off air" BEFORE AVPlay tried — which is what
  // really knows how to send headers on the TV. The screen said "couldn't open
  // the source" without ever having tried to open it.
  //
  // Letting it pass is right: this function exists to discard a provably dead
  // channel, and 403 doesn't prove that.
  if (status && (status < 200 || status >= 300)) {
    printf("[source] playlist answered HTTP %d, not judging (could be a header the player sends)\n",
           status);
    free(body_text);
    return 0;
  }
  // One segment (#EXTINF) or one variant (#EXT-X-STREAM-INF) is enough. The
  // master list only has variants; the media one only has segments.
  empty = !strstr(body_text, "#EXTINF") && !strstr(body_text, "#EXT-X-STREAM-INF");
  if (empty)
    printf("[source] playlist without a segment (%ld B)\n", n);
  free(body_text);
  return empty;
}

// CANDIDATE VERIFICATION: IN SERIES, AND ONLY UNTIL THE FIRST ONE THAT WORKS —
// #130.
//
// HISTORY, so nobody undoes it for speed. Up to 1.4.3 this was a batch of 4
// threads over up to 8 candidates (+ the preferred one). The choice rule was
// the same ("the highest scored that resolves"), except the 4 threads went out
// TOGETHER and each, on finishing, took the next in the queue while the first
// still had no answer. With the first being a slow torrent on TorBox (cache,
// createtorrent, up to 3 looks at mylist, requestdl), the other three threads
// went through 4, 5, 6... Result in the #130 reporter's panel: SIX Lioness
// files loaded for ONE playback — and each counts against the service's monthly
// quota.
//
// Checking a debrid candidate isn't just asking. The GET with Range that
// net_url_final does on the AIOStreams playback link is what tells AIOStreams
// to add the torrent to the account; the infoHash without url goes through
// debrid_resolve, which does createtorrent/addMagnet. In both cases the
// person's account gains a file.
//
// WHAT SERIES COSTS IN TIME: nothing, when the first works — the batch also
// waited for the verdict of the FIRST IN ORDER before deciding (issue #61).
// Only when there are failures ahead do they add up instead of overlapping, and
// the typical failure (uncached, notice, 4xx) answers in seconds.
//
// The queue is built by auto_source.c: in "First in list" mode it has ONE
// candidate, and no other URL is touched.
#define SEE_MAX  16

// The list can be swapped by stream_set_list while a candidate is checked
// outside the lock. The generation says whether the index is still from the
// same list; without it, one episode's resolved url ended up on the
// same-numbered line of the next episode.
typedef struct { unsigned gen; int aborted, waited; } Check;

static volatile int checkStop;
void stream_check_stop(int yes) { checkStop = yes; }

// A LINK IS ASKED FOR ONCE, BY ITSELF, AND AGAIN WHEN THE ANSWER CAME TOO EARLY.
//
// Roro, 2026-12-25, Harry Potter S1E1: a source TorBox had ready played "Failed opening
// torrent", and TorBox says it was added to the account in that same minute. The first
// request for a link is what makes the add-on add the torrent, and for a moment it is there
// without its files (resolveTB in debrid.c looks three times, a second apart, for the same
// reason). Picked by hand, the link was asked for twice in the same instant, by the subtitle
// search and by the TV's player: one added it, the other was told that it had failed.
//
// So: one request, and nobody else gets the link before it has been answered. When a source
// that is said to be ready (`patient`) leads to a notice, it is asked again after 2 and 4 s.
//
// 1 = leads to a video, 0 = no answer, -1 = to a notice, in `*notice`.
static int askLink(const char *url, int patient, char *end, unsigned size, int *notice, volatile int *stop, volatile int *waiting) {
  int times, ms;
  for (times = 1; ; times++) {
    if (!net_url_final_cancel(url, 10, end, size, stop)) return 0;
    *notice = source_notice(end);
    if (*notice == NOTICE_NONE) return 1;
    if (!patient || times == 3 || (*notice != NOTICE_FAILED && *notice != NOTICE_LOADING)) return -1;
    printf("[source] said to be ready and leads to a notice (%.60s): asking again\n", end);
    fflush(stdout);
    if (waiting) *waiting = 1;
    for (ms = 0; ms < times * 2000; ms += 50) {
      if (stop && *stop) return -1;
      usleep(50000);
    }
  }
}
// The way around the add-on: the account's own debrid key, when there is one.
static int askDebrid(int i, unsigned gen, char *url, unsigned size) {
  char hash[41] = "", direct[4096];
  int fileIdx = -1;
  if (!debrid_active()) return 0;
  pthread_mutex_lock(&seeLock);
  if (listGen == gen && i < n) { source_hash(&list[i], hash); fileIdx = list[i].fileIdx; }
  pthread_mutex_unlock(&seeLock);
  if (!hash[0] || !debrid_resolve(hash, fileIdx, direct, sizeof direct)) return 0;
  pthread_mutex_lock(&seeLock);
  if (listGen == gen && i < n) snprintf(list[i].url, sizeof list[i].url, "%s", direct);
  pthread_mutex_unlock(&seeLock);
  snprintf(url, size, "%s", direct);
  printf("[source] %d: the add-on couldn't, the debrid service itself could\n", i);
  return 1;
}
int stream_ask_chosen(int i, unsigned gen, char *url, unsigned size, volatile int *stop, volatile int *waiting) {
  char end[900];
  int r, ready = 0, notice = NOTICE_NONE;
  if (strncmp(url, "http", 4)) return NOTICE_NONE;
  pthread_mutex_lock(&seeLock);
  if (listGen == gen && i >= 0 && i < n) ready = !list[i].outsideCache;
  pthread_mutex_unlock(&seeLock);
  r = askLink(url, ready, end, sizeof end, &notice, stop, waiting);
  if (r > 0) source_notice_learn(url, NOTICE_NONE);
  if (r >= 0 || (stop && *stop)) return NOTICE_NONE;
  if (askDebrid(i, gen, url, size)) return NOTICE_NONE;
  printf("[source] %d is a notice (%.60s)\n", i, end);
  fflush(stdout);
  return notice;
}

// A COPY THAT NAMES TRUEHD: does it carry another track in the wanted language, one this TV
// plays (or that one itself, when our own film player sends it to the soundbar)? The start of the file says so, asked of the server the link led to and not of the
// add-on again. 0 = no, and it stays marked. What can't be read counts as yes: the player
// notices by itself (player_silent).
static int hasSound(int i, Check *c, const char *address) {
  MkvTrack *t = malloc(sizeof *t * MKV_MAX_TRACKS);
  char audio[sizeof wish.audio], *head = NULL;
  long size = 0;
  int r = -1, own;
  pthread_mutex_lock(&seeLock);
  snprintf(audio, sizeof audio, "%s", wish.audio);
  own = wish.truehd;
  pthread_mutex_unlock(&seeLock);
  if (t && (head = net_download_span(address, 6, 0, MKV_HEAD - 1, &size)) != NULL)
    r = source_has_sound(t, mkv_tracks_of_span((unsigned char *)head, size, t, MKV_MAX_TRACKS, NULL, 0, NULL), audio, own);
  free(head); free(t);
  printf("[source] %d begins with TrueHD: %s\n", i, r > 0 ? own ? "it has a track that is heard here" : "there is another track for this TV" : r < 0 ? "couldn't look inside" : "no other track, left out");
  pthread_mutex_lock(&seeLock);
  if (listGen == c->gen && i < n && r >= 0) markMute(i, r ? SOURCE_HEARD : SOURCE_MUTE);
  pthread_mutex_unlock(&seeLock);
  return r != 0;
}

static int verifyOne(int i, Check *c) {
  char end_pos[900], url[4096], cab[512];
  int fileIdx, ready, r = 1, waited = 0, notice = NOTICE_NONE, ok = 0, truehd;
  char infoHash[48];
  end_pos[0] = 0;
  pthread_mutex_lock(&seeLock);
  // Copy what's needed, under the lock: outside it `lista[]` can be swapped.
  // List swapped underneath: the candidate no longer exists, and nothing after
  // it is worth checking — stopping here is what avoids touching a URL for
  // nothing.
  if (listGen != c->gen || i >= n) {
    c->aborted = 1;
    pthread_mutex_unlock(&seeLock);
    return 0;
  }
  snprintf(url, sizeof url, "%s", list[i].url);
  snprintf(cab, sizeof cab, "%s", list[i].headers);
  snprintf(infoHash, sizeof infoHash, "%s", list[i].infoHash);
  fileIdx = list[i].fileIdx;
  truehd = list[i].facts.truehd && !list[i].mute;
  // Only the two best ones are worth waiting for: a whole list of failures would take minutes.
  ready = !list[i].outsideCache && c->waited < 2;
  pthread_mutex_unlock(&seeLock);

  if (!url[0] && infoHash[0]) {
    // Link fresh from unrestrict: doesn't need the second trip below.
    if (debrid_resolve(infoHash, fileIdx, url, sizeof url)) {
      pthread_mutex_lock(&seeLock);
      if (listGen == c->gen && i < n) {
        snprintf(list[i].url, sizeof list[i].url, "%s", url);
        ok = 1;
      } else c->aborted = 1;
      pthread_mutex_unlock(&seeLock);
    } else printf("[source] %d torrent didn't resolve on debrid\n", i);
  } else if (!url[0]) {
    ok = 0;
  } else if (!(r = askLink(url, ready, end_pos, sizeof end_pos, &notice, &checkStop, &waited))) {
    printf("[source] %d didn't resolve\n", i);
  } else if (r < 0 && checkStop) {
    // Not asked to the end: nothing is known against it.
  } else if (r < 0 && ready && askDebrid(i, c->gen, url, sizeof url)) {
    ok = 1;
  } else if (r < 0) {
    printf("[source] %d is a notice (%.60s)\n", i, end_pos);
    pthread_mutex_lock(&seeLock);
    if (listGen == c->gen && i < n) markTrouble(i, notice);
    pthread_mutex_unlock(&seeLock);
  } else if (playlistEmpty(end_pos, cab)) {
    printf("[source] %d has an empty playlist (channel off the air)\n", i);
  } else { ok = 1; source_notice_learn(url, NOTICE_NONE); }
  if (ok && truehd && !hasSound(i, c, end_pos[0] ? end_pos : url)) ok = 0;
  c->waited += waited;
  return ok;
}

// auto_source_first doesn't know about a swapped list: after an aborted check,
// the next candidates "fail" without touching the network.
static int verifyOrStop(int i, void *u) {
  Check *c = u;
  int ok;
  if (checkStop) c->aborted = 1;
  if (c->aborted) return 0;
  ok = verifyOne(i, c);
  // Stopped midway: this source did not fail, it was not asked to the end.
  if (checkStop) { c->aborted = 1; return 0; }
  return ok;
}
// A candidate that didn't work leaves THIS list's queue: the next choice
// (tryNextSourceVOD's resend in app.c) doesn't check it again — it would be one
// more file in the debrid panel for a source already known to be bad.
static void failedOne(int i, void *u) {
  Check *c = u;
  if (!c->aborted) stream_auto_delete(i);
}

unsigned stream_list_gen(void) {
  unsigned g;
  pthread_mutex_lock(&seeLock);
  g = listGen;
  pthread_mutex_unlock(&seeLock);
  return g;
}

unsigned stream_shown_gen(void) {
  unsigned g;
  pthread_mutex_lock(&seeLock);
  g = listGen + wishGen;
  pthread_mutex_unlock(&seeLock);
  return g;
}

int stream_resolve_chosen(int i, unsigned gen, char *url, unsigned nu,
                              char *service, unsigned ns, int *pct) {
  char infoHash[48];
  int fileIdx, r;
  if (url && nu) url[0] = 0;
  if (!url || !nu) return 0;
  pthread_mutex_lock(&seeLock);
  if (listGen != gen || i < 0 || i >= n) {
    pthread_mutex_unlock(&seeLock);
    return -1;
  }
  // Already resolved (by automatic, or by an earlier choice in this list):
  // it's the ready url, without going to the network.
  if (list[i].url[0]) {
    snprintf(url, nu, "%s", list[i].url);
    pthread_mutex_unlock(&seeLock);
    return 1;
  }
  snprintf(infoHash, sizeof infoHash, "%s", list[i].infoHash);
  fileIdx = list[i].fileIdx;
  pthread_mutex_unlock(&seeLock);
  if (!infoHash[0]) return 0;

  r = debrid_resolve_chosen(infoHash, fileIdx, url, nu, service, ns, pct);
  if (r == 1) {
    pthread_mutex_lock(&seeLock);
    if (listGen == gen && i < n)
      snprintf(list[i].url, sizeof list[i].url, "%s", url);
    else r = -1;
    pthread_mutex_unlock(&seeLock);
    if (r < 0) url[0] = 0;
  } else if (r == DEBRID_DOWNLOADING) {
    printf("[source] %d chosen torrent is downloading on %s (%d%%)\n", i,
           service && service[0] ? service : "debrid", pct ? *pct : -1);
  } else {
    printf("[source] %d chosen torrent didn't resolve on debrid\n", i);
  }
  return r;
}

int stream_first_good(int attempts) {
  int queue[SEE_MAX], nf, q, played = 0, chosen, total, pref;
  int mode = settings_source_first() ? AUTO_SOURCE_FIRST : AUTO_SOURCE_BEST;
  long *pts;
  unsigned char *above, *excl;
  Check c = { 0, 0, 0 };
  attempts = auto_source_attempts(mode, attempts);
  pthread_mutex_lock(&seeLock);
  total = n;
  pref = preferred;
  c.gen = listGen;
  if (total < 1) { pthread_mutex_unlock(&seeLock); return -1; }
  if (attempts > total) attempts = total;
  if (attempts > SEE_MAX) attempts = SEE_MAX;
  pts = malloc(sizeof *pts * (size_t)total);
  above = calloc((size_t)total, 1);
  excl = calloc((size_t)total, 1);
  if (!pts || !above || !excl) {
    pthread_mutex_unlock(&seeLock);
    free(pts); free(above); free(excl);
    return -1;
  }
  for (q = 0; q < total; q++) {
    pts[q] = rank ? rank[q] : 0;
    above[q] = (unsigned char)!fitsNoCeiling(&list[q]);
    excl[q] = (unsigned char)autoDeleted(q);
  }
  pthread_mutex_unlock(&seeLock);
  nf = auto_source_queue(mode, total, pref, pts, above, excl, attempts, queue);
  free(pts); free(above); free(excl);
  if (nf < 1) return -1;

  milestone("fonte: verificacao inicio");
  chosen = auto_source_first(queue, nf, verifyOrStop, failedOne, &c, &played);
  if (c.aborted) chosen = -1;
  milestone(chosen >= 0 ? "fonte: verificacao ok" : "fonte: verificacao sem resultado");
  printf("[source] verification (%s): %d of %d candidate(s) checked%s\n",
         mode == AUTO_SOURCE_FIRST ? "first in the list" : "best source",
         played, nf, c.aborted ? ", list swapped midway" : "");
  if (chosen >= 0) printf("[source] %d ok\n", chosen);
  return chosen;
}

// THE FIRST CHANNEL SOURCE THAT'S ALIVE, checked in parallel and by PLAYLIST,
// not by pipeline.
//
// MEASURED on the LG, a FrostView channel with six dead candidates: the channel
// went STRAIGHT to the first in the list and app.c's watchdog gave each 12 s
// before moving to the next — 12, 24, 36, 48, 60 s in the log, almost two
// minutes until playing. And the deadline can't be short: 12 s is what a LIVE
// channel takes to open on a heavy 4K.
//
// The cheap part here is that a dead source gives itself away in HALF A SECOND:
// the proxy answers 200 with a 98-byte playlist, header and no segment (see
// playlistEmpty). So, instead of waiting for the pipeline to fail, the playlist
// is asked — the candidates in parallel, and the first live one goes to the
// player.
//
// LIST ORDER, not score: for a live channel the addon already sends FHD/HD/SD
// sorted, and that order is its ranking. (The movie path, in stream_first_good,
// still goes by score.)
//
// DOESN'T call net_url_final: a channel link doesn't go through debrid or
// expiry redirects, and that call costs another request with a 10 s timeout.
// Here the only request is the playlist's own, with 5 s.
// 8 threads and not 4: the whole check needs to fit in a single round,
// otherwise the second takes another CHANNEL_DEADLINE_S. They're requests of a
// few KB.
#define CHANNEL_THREADS   8
// 3 s. MEASURED on the LG: a live channel returns the playlist in 0.5 s; a
// proxy that hung doesn't return in 5, 12 or 30 (curl from the device itself:
// `http=000`, zero bytes). Waiting longer only postpones the inevitable — and
// this deadline goes WHOLE into the time the person stares at the black screen
// when the channel is down.
#define CHANNEL_DEADLINE_S 3
static int channelNext, channelN;
// Class of each candidate: 0 = not checked yet, 1 = LIVE (playlist with segment),
// 2 = DEAD (answered without segment), 3 = MUTE (didn't answer), 4 = UNCERTAIN
// (answered with a large body that isn't a playlist — see threadChannel).
static unsigned char *channelClass;
static int classChosen;
// THE WHOLE QUEUE, and not just the first. MEASURED on the C9 on 25/09 (HBO
// Mundi, FrostView, 7 sources): the probe gave 2 "dead" (the 4K among them) and
// 5 mute, chose 1 and the watchdog followed `channelSourceIdx + 1` — 1, 2, 3...
// and 0, which was the ONLY one that opened (11.8 s to loadCompleted, chosen by
// hand in the sheet), never got in. Now the probe leaves the try order ready
// and the watchdog walks it; the dead one goes to the end, but it goes.
#define CHANNEL_ORDER_MAX 64
static int channelOrder[CHANNEL_ORDER_MAX], channelOrderN;
static unsigned char channelOrderClass[CHANNEL_ORDER_MAX];
static unsigned channelOrderGen;
static int channelInformative;
static pthread_mutex_t channelLock = PTHREAD_MUTEX_INITIALIZER;

// Above this, a response without segment is UNCERTAIN, not dead (see
// threadChannel).
#define CHANNEL_DEAD_MAX_B 4096

// Only the body's TYPE, for the log — never the content: a channel playlist
// carries the provider's user and password in the segment urls.
static const char *kindBody(const char *c) {
  if (strstr(c, "#EXTM3U")) return "m3u";
  if (strstr(c, "<MPD") || strstr(c, "<mpd")) return "mpd";
  if (strstr(c, "<html") || strstr(c, "<HTML") || strstr(c, "<!DOCTYPE") ||
      strstr(c, "<!doctype")) return "html";
  if (c[0] == '{' || c[0] == '[') return "json";
  return "outro";
}

static void *threadChannel(void *u) {
  (void)u;
  for (;;) {
    int my;
    char *body_text;
    long n = 0;
    pthread_mutex_lock(&channelLock);
    if (channelNext >= channelN) { pthread_mutex_unlock(&channelLock); return NULL; }
    my = channelNext++;
    pthread_mutex_unlock(&channelLock);
    if (!list[my].url[0]) { channelClass[my] = 2; continue; }
    { const char *vec[8];
      char copy[512];
      int nc = 0, status = 0;
      if (list[my].headers[0]) {
        char *l, *ctx = NULL;
        snprintf(copy, sizeof copy, "%s", list[my].headers);
        for (l = strtok_r(copy, "\n", &ctx); l && nc < 7; l = strtok_r(NULL, "\n", &ctx))
          vec[nc++] = l;
      }
      vec[nc] = NULL;
      body_text = net_download_st(list[my].url, CHANNEL_DEADLINE_S, nc ? vec : NULL, &status);
      if (body_text) n = (long)strlen(body_text);
      // REFUSAL ISN'T DEATH, WHEN THE ADDON ASKED FOR HEADERS.
      //
      // This is the path of the 17/09 report: a channel shows in the guide and
      // vanishes on open, with "couldn't open the source". Measured against the
      // reporter's addon: the CDN answers 403 without Referer/Origin/User-Agent
      // and 200 with them. The 403 body — 4.5 KB of HTML — arrived here, had no
      // #EXTINF, and the channel became class 2 (DEAD). All dead, none to play,
      // error on screen.
      //
      // On the Samsung target this can't be solved by sending the header from
      // here: the request goes out via XHR and the browser FORBIDS setting
      // Referer, Origin and User-Agent — they're agent-controlled headers. What
      // knows how to send them on the TV is AVPlay, which is native. That is,
      // this probe IS NOT AN AUTHORITY
      // on this source: it answers 403 to us and 200 to the player.
      //
      // So, when the addon DECLARED headers and the response was a refusal, the
      // source goes in as LIVE and the player decides. Without declared headers,
      // 403 still counts as dead — there the probe and the player see the same
      // thing.
      if (body_text && status >= 400 && list[my].headers[0]) {
        channelClass[my] = 1;
        printf("[source] %d answered HTTP %d, but the addon requires a header: the player decides\n",
               my, status);
        free(body_text);
        continue;
      }
    }
    if (!body_text) {
      // MUTE. MEASURED on the LG with the device's own curl: these FrostView
      // proxy URLs return NOTHING — `http=000`, 12 s of waiting, zero bytes.
      // It isn't the home network: another URL on the same host answers 200 in
      // 0.5 s. A source that doesn't deliver the playlist in CHANNEL_DEADLINE_S
      // won't deliver segments to the pipeline either, so it falls to last
      // resort — but is NOT discarded, because a really bad network would look
      // like this.
      channelClass[my] = 3;
      printf("[source] %d mute: playlist didn't answer in %ds\n", my, CHANNEL_DEADLINE_S);
    } else if (strstr(body_text, "#EXTINF") || strstr(body_text, "#EXT-X-STREAM-INF")) {
      channelClass[my] = 1;
    } else if (n > CHANNEL_DEAD_MAX_B) {
      // TOO BIG TO BE THE KNOWN DEAD ONE. The measured dead one is a 98 B
      // playlist, header and nothing. On the C9 on 25/09 HBO Mundi's 4K
      // returned 71751 B without #EXTINF to the probe and PLAYED when chosen by
      // hand (relay still warming up, or a format the probe doesn't read). A
      // large body without an HLS mark proves nothing: the player decides.
      channelClass[my] = 4;
      printf("[source] %d uncertain: %ld B without a segment (%s); the player decides\n",
             my, n, kindBody(body_text));
    } else {
      channelClass[my] = 2;
      printf("[source] %d dead: playlist with %ld B and no segment (%s)\n", my, n,
             kindBody(body_text));
    }
    free(body_text);
  }
}

int stream_channel_first_live(int attempts) {
  int total = stream_n(), q, created = 0, chosen = -1;
  pthread_t threads[CHANNEL_THREADS];
  if (total < 1) return -1;
  if (attempts < 1 || attempts > total) attempts = total;
  channelClass = calloc((size_t)attempts, 1);
  if (!channelClass) return -1;
  milestone("canal: conferindo playlists");
  channelNext = 0; channelN = attempts;
  for (q = 0; q < CHANNEL_THREADS && q < attempts; q++)
    if (pthread_create(&threads[created], NULL, threadChannel, NULL) == 0) created++;
  if (!created) threadChannel(NULL);
  for (q = 0; q < created; q++) pthread_join(threads[q], NULL);

  // PREFERENCE BY CLASS, and within the class by the ADDON'S ORDER — which for
  // a live channel is its ranking (FHD/HD/SD). Live beats mute; mute beats
  // nothing. Dead isn't chosen: it ALREADY answered without a segment — but it
  // stays at the end of the watchdog's queue (channelOrder), because "dead" by
  // the probe has already played via the player.
  // Preference order: live within the ceiling, live above the ceiling, mute
  // within the ceiling, mute. The ceiling never takes the last source off the
  // table.
  // The same rule builds the WHOLE QUEUE: live, uncertain, mute (each within
  // the ceiling before above it), dead last and, after the checked ones, those
  // left out of the probe in the addon's order. The chosen one is the head of
  // the queue, if it isn't dead.
  { static const unsigned char orderClass[] = { 1, 4, 3, 2 };
    int c, t;
    channelOrderN = 0;
    for (c = 0; c < 4; c++)
      for (t = 1; t >= 0; t--)
        for (q = 0; q < attempts && channelOrderN < CHANNEL_ORDER_MAX; q++)
          if (channelClass[q] == orderClass[c] && fitsNoCeiling(&list[q]) == t) {
            channelOrderClass[channelOrderN] = channelClass[q];
            channelOrder[channelOrderN++] = q;
          }
    for (q = attempts; q < total && channelOrderN < CHANNEL_ORDER_MAX; q++) {
      channelOrderClass[channelOrderN] = 0;
      channelOrder[channelOrderN++] = q;
    }
    pthread_mutex_lock(&seeLock);
    channelOrderGen = listGen;
    pthread_mutex_unlock(&seeLock);
    channelInformative = 0;
    for (q = 0; q < attempts; q++) if (channelClass[q] == 1) channelInformative = 1;
    if (channelOrderN > 0 && channelOrderClass[0] != 2) chosen = channelOrder[0];
  }
  if (chosen >= 0 && !fitsNoCeiling(&list[chosen]))
    printf("[source] channel: no source within the cap of %dp; using %dp\n",
           heightMax(), list[chosen].height_px);
  { int live = 0, dead = 0, mute = 0;
    int uncertain = 0;
    for (q = 0; q < attempts; q++) {
      if (channelClass[q] == 1) live++;
      else if (channelClass[q] == 2) dead++;
      else if (channelClass[q] == 3) mute++;
      else if (channelClass[q] == 4) uncertain++;
    }
    printf("[source] channel: %d live, %d uncertain, %d dead, %d mute of %d; chosen %d\n",
           live, uncertain, dead, mute, attempts, chosen); }
  milestone(chosen >= 0 ? "canal: fonte escolhida por playlist"
                       : "canal: nenhuma playlist utilizavel");
  // THE CHOSEN ONE'S CLASS is available to the caller: a MUTE source that got
  // in for lack of options doesn't deserve the same deadline as a live one. See
  // stream_channel_class_chosen and the watchdog in app.c.
  classChosen = (chosen >= 0) ? channelClass[chosen] : 0;
  free(channelClass); channelClass = NULL;
  return chosen;
}

int stream_channel_class_chosen(void) { return classChosen; }

static int orderValid(void) {
  int ok;
  pthread_mutex_lock(&seeLock);
  ok = channelOrderN > 0 && channelOrderGen == listGen;
  pthread_mutex_unlock(&seeLock);
  return ok;
}

int stream_channel_next(int currentIdx) {
  int q;
  if (orderValid())
    for (q = 0; q < channelOrderN; q++)
      if (channelOrder[q] == currentIdx) return q + 1 < channelOrderN ? channelOrder[q + 1] : -1;
  // No queue (a list that didn't go through the probe, or index outside it):
  // the addon's order, as it always was.
  return currentIdx + 1 < stream_n() ? currentIdx + 1 : -1;
}

int stream_channel_deadline_long(int idx) {
  int q;
  // A probe that found NO live one reported nothing: all mute/uncertain is what
  // you see when the relay is slow (HBO Mundi, 25/09: curl 28 at 3 s on all,
  // and the 4K opened in 11.8 s). There the short deadline only guaranteed
  // failure.
  if (!orderValid() || !channelInformative) return 1;
  for (q = 0; q < channelOrderN; q++)
    if (channelOrder[q] == idx) return channelOrderClass[q] == 1 || channelOrderClass[q] == 4;
  return 1;
}

static int listIsOf(const char *idBase) {
  size_t l = idBase ? strlen(idBase) : 0;
  if (!l || strcmp(targetList, targetRequest)) return 0;
  return !strncmp(targetList, idBase, l) && (!targetList[l] || targetList[l] == ':');
}
int stream_none_for(const char *idBase) { return n < 1 && listIsOf(idBase); }
int stream_would_play(const char *idBase) {
  int i;
  if (n < 1 || !listIsOf(idBase)) return -1;
  i = stream_preferred();
  if (i >= 0 && i < n && !autoDeleted(i)) return i;
  if (settings_source_first()) return 0;
  return stream_auto();
}

int stream_auto(void) {
  int best = -1, total = n;
  unsigned char *failed;
  if (total < 1 || !(failed = calloc((size_t)total, 1))) return -1;
  for (int i = 0; i < total; i++) failed[i] = (unsigned char)autoDeleted(i);
  // The same queue Play walks (stream_first_good): what the sheet calls the best one is
  // what starts by itself. On a tie the first of the list stays, the add-on's own order.
  if (auto_source_queue(AUTO_SOURCE_BEST, total, -1, rank, NULL, failed, 1, &best) < 1) best = -1;
  free(failed);
  return best;
}


// Control zones: actions, addons, type, resolution, results.
static int group2, filter, kindFilter, qualityFilter, extraFilter, filterAux;
static int filtersOpen;
static float offsetAddon, velAddon;
#define SOURCES_PROVIDERS_MAX 128
static char providers[SOURCES_PROVIDERS_MAX][96];
static int nProviders;

static const char *nameAddonSource(const Stream *s) {
  // A source's provider field may be shorter than the installed addon's name
  // (for example, "AIOStreams" vs "AIOStreams | Original Language").
  return s->addonName[0] && strcmp(s->addonName, "Plugin")
           ? s->addonName : s->provider;
}

// DUBBED: the addon's own words for a dub in the name, title or description.
// Whole-word "dub"/"dubbed"/"dublado"/"dual audio", any case. A guess from
// text like every other badge here: a release that says nothing is not
// counted as dubbed.
static int wordEm(const char *t, const char *w) {
  size_t lw = strlen(w);
  for (const char *p = t; p && *p; p++) {
    if (strncasecmp(p, w, lw)) continue;
    if (p > t && isalnum((unsigned char)p[-1])) continue;
    if (isalnum((unsigned char)p[lw])) continue;
    return 1;
  }
  return 0;
}
static int ehDubbed(const Stream *s) {
  static const char *ws[] = { "dub", "dubbed", "dubs", "dublado", "dublada",
                              "dual audio", "dual-audio", NULL };
  for (int k = 0; ws[k]; k++)
    if (wordEm(s->label2, ws[k]) || wordEm(s->title_text, ws[k]) ||
        wordEm(s->description, ws[k])) return 1;
  return 0;
}

// Each filter row on its own, so the chips can count what they would show
// with the OTHER rows as they are (Nuvio-KE 1.1 style counts).
static int passesKind(const Stream *s, int t) {
  // infoHash identifies the torrent origin even after debrid resolves the URL.
  if (t == 1 && !s->infoHash[0]) return 0;
  if (t == 2 && s->infoHash[0]) return 0;
  return 1;
}
static int passesQuality(const Stream *s, int q) {
  if (q == 1 && s->height_px < 2160) return 0;
  if (q == 2 && (s->height_px < 1080 || s->height_px >= 2160)) return 0;
  if (q == 3 && (s->height_px < 720 || s->height_px >= 1080)) return 0;
  if (q == 4 && (s->height_px <= 0 || s->height_px >= 720)) return 0;
  return 1;
}
// Show: 0 all, 1 MP4 only (what plays Dolby Vision on LG, see source_rank.c),
// 2 cached (not marked as "the debrid service will download it first"),
// 3 dubbed.
static int passesExtra(const Stream *s, int x) {
  if (x == 1 && !s->mp4) return 0;
  if (x == 2 && s->outsideCache) return 0;
  if (x == 3 && !ehDubbed(s)) return 0;
  return 1;
}
static int passesFilterWith(int i, int t, int q, int x) {
  const Stream *s = &list[i];
  if (filter && strcmp(nameAddonSource(s), providers[filter])) return 0;
  return passesKind(s, t) && passesQuality(s, q) && passesExtra(s, x);
}
static int passesFilter(int i) {
  return passesFilterWith(i, kindFilter, qualityFilter, extraFilter);
}

static void updateProviders(void) {
  nProviders = 1;
  snprintf(providers[0],sizeof providers[0],"All");
  for (int i=0;i<n;i++) {
    int j;
    const char *name_str = nameAddonSource(&list[i]);
    for(j=1;j<nProviders;j++) if(!strcmp(providers[j],name_str)) break;
    if(j==nProviders && nProviders<SOURCES_PROVIDERS_MAX)
      snprintf(providers[nProviders++],96,"%s",name_str);
  }
  // The filters represent only the addons that answered with sources for this
  // title. An installed addon with no results stays in Settings, but doesn't
  // appear here as an empty tab.
  if(filter>=nProviders) filter=0;
}
// THE LOOK OF THE PLAYER (film_light.h, "drawn in film light" below): the sheet follows
// Settings > Playback > Player controls, on the title page as well, because picking a
// source is the last step before the film. Channels keep the older one.
static int inLight(void) { return settings_player_light() && !player_id_channel()[0]; }
// THE PANEL (2.19): it opens out of the word that was pressed, at the right of the picture.
// The best source says why it is; the others only what is different about them. What is
// known of the one in focus stands at the left, over the picture.
static const GfxRect LT_PANEL = { 896, 40, 928, 1000 };
#define LT_X     (LT_PANEL.x + 24)     // the list
#define LT_W     (LT_PANEL.w - 48)
#define LT_H    118.0f                 // one source
#define LT_BEST  92.0f                 // the best one, plus LT_TICK for each of its lines
#define LT_TICK  42.0f
#define LT_END   (LT_PANEL.y + LT_PANEL.h - 64)   // under it the line about the connection
#define LT_SIDE  96.0f                 // what is known of the one in focus
#define LT_SIDE_W 720.0f
static GfxRect askedFrom, opensFrom;
void stream_sheet_from(GfxRect r) { askedFrom = r; }
// One add-on alone needs no row to choose from.
static int hasStrip(void) { return !inLight() || nProviders > 2; }
static float ltTop(void) { return LT_PANEL.y + (hasStrip() ? 190.0f : 112.0f); }
static float stepLine(void) { return inLight() ? LT_H + 12.0f : SHEET_LINE; }
static float topList(void)  { return inLight() ? ltTop() : SHEET_TOP; }
static float widthStrip(void) { return inLight() ? LT_W : SHEET_W - 80.0f; }

// What the best one has to say: worked out when the list or what it is judged by changes.
static char ticks[4][SOURCE_TICK];
static int  nTicks;
static void readTicks(int best) {
  static unsigned forList, forWish;
  static int forBest = -2, forOut, english;
  int out, en = settings_lang_english();
  unsigned char *failed;
  pthread_mutex_lock(&autoExclLock); out = nAutoDeleted; pthread_mutex_unlock(&autoExclLock);
  if (forList == listGen && forWish == wishGen && forBest == best && forOut == out && english == en) return;
  forList = listGen; forWish = wishGen; forBest = best; forOut = out; english = en;
  failed = calloc((size_t)(n > 0 ? n : 1), 1);
  for (int j = 0; failed && j < n; j++) failed[j] = (unsigned char)autoDeleted(j);
  nTicks = source_ticks(list, n, best, failed, &wish, ticks, 4);
  free(failed);
}

static float widthAddon(int i) {
  if (inLight()) return film_pill_w(NULL, i ? providers[i] : i18n(providers[0]));
  if (nProviders <= 4)
    return (SHEET_W-80.0f-(nProviders-1)*12.0f)/nProviders;
  return i ? 232.0f : 108.0f;
}
// THE SHEET'S ORDER (Nuvio Legacy 2.0 "Best for this TV", Roro 10/12):
// the source the automatic choice would play on this TV goes FIRST, then the
// rest grouped by resolution (4K, 1080p, 720p, other), each group in the
// addon's own order. A header names each group when there is more than one.
// Rebuilt per call (lists are a few hundred rows at most): the list, the
// filters and the automatic exclusions can all change between frames.
#define SHEET_CAB 58.0f
static int *vis, capVis, nVis, bestVis = -1;
static float *visY, altVis;
static signed char *visCab;   // group header drawn ABOVE this row, or -1
static int groupQuality(const Stream *s) {
  if (s->height_px >= 2160) return 1;
  if (s->height_px >= 1080) return 2;
  if (s->height_px >= 720)  return 3;
  return 4;
}
static void buildVisible(void) {
  int best, groups = 0, watched[5] = {0}, last = -1;
  float y = 0.0f;
  if (capVis < n) {
    int c = n + 16;
    int *nv = realloc(vis, (size_t)c * sizeof *nv);
    float *ny = nv ? realloc(visY, (size_t)c * sizeof *ny) : NULL;
    signed char *nc = ny ? realloc(visCab, (size_t)c) : NULL;
    if (nv) vis = nv;
    if (ny) visY = ny;
    if (nc) visCab = nc;
    if (!nv || !ny || !nc) { nVis = 0; altVis = 0; bestVis = -1; return; }
    capVis = c;
  }
  nVis = 0;
  best = stream_auto();
  if (best >= 0 && !passesFilter(best)) best = -1;
  bestVis = best;
  if (inLight()) readTicks(best);
  if (best >= 0) vis[nVis++] = best;
  for (int g = 1; g <= 4; g++)
    for (int i = 0; i < n; i++)
      if (i != best && passesFilter(i) && groupQuality(&list[i]) == g) {
        if (!watched[g]) { watched[g] = 1; groups++; }
        vis[nVis++] = i;
      }
  for (int k = 0; k < nVis; k++) {
    int g = (k == 0 && best >= 0) ? 0 : groupQuality(&list[vis[k]]);
    visCab[k] = -1;
    // The best one always gets its "Best for this TV" header (also when it is
    // the one playing, where a pill would fight "Now playing"); the groups
    // below it get one only when there is more than one group to tell apart.
    // In the panel a source is called "4K HDR" itself, and only the best one has a header.
    if (g == 0 || (!inLight() && g != last && (groups > 1 || best >= 0))) {
      visCab[k] = (signed char)g; y += SHEET_CAB;
    }
    last = g;
    visY[k] = y;
    y += stepLine() + (inLight() && g == 0 ? LT_BEST + nTicks * LT_TICK - LT_H : 0);
  }
  altVis = y;
}
int stream_order(int *out2, int max) {
  int best = stream_auto(), k = 0;
  if (best >= 0 && max > 0) out2[k++] = best;
  for (int g = 1; g <= 4; g++)
    for (int i = 0; i < n && k < max; i++)
      if (i != best && groupQuality(&list[i]) == g) out2[k++] = i;
  return k;
}
static int filtered(int line) {
  return line >= 0 && line < nVis ? vis[line] : -1;
}
static int nFiltered(void) {
  return nVis;
}
// How many sources a chip would show, with the other filter rows as they are.
static int countWith(int t, int q, int x) {
  int k = 0;
  for (int i = 0; i < n; i++) if (passesFilterWith(i, t, q, x)) k++;
  return k;
}

// The source's focus follows the menu's same primary button: clean accent fill
// and soft halo behind the target, without gradient, translucency or glass
// reflection.
static void colorFocusSource(float *r, float *g, float *b) {
  settings_accent(r, g, b);
}

static void focusSource(GfxRect r, float radius, float alpha) {
  float sr, sg, sb;
  if (alpha <= 0.01f) return;
  colorFocusSource(&sr, &sg, &sb);
  // Row rectangles are tall; half the pill's intensity keeps the light visible
  // without spreading a blotch over several neighbouring cards.
  button_light(r, 0.55f, alpha);
  gfx_color(r, radius, sr, sg, sb, alpha);
}

// "NOW PLAYING" EQUALIZER. The native player doesn't expose audio amplitude per
// frame, so this does NOT pretend to be a meter: it's a discreet visual signature
// that the source is active. The movement uses only existing primitives and the
// drawing clock; no new allocation, texture or thread.
static void drawAudioBars(float x, float y, float alpha, int focused,
                              Uint32 now) {
  static const float stopped[SHEET_AUDIO_N] = { .35f, .58f, .82f, .52f, .72f, .44f, .64f, .48f };
  float cr, cg, cb;
  int i;
  settings_accent_ink(&cr, &cg, &cb);
  if (focused) cr = cg = cb = settings_accent_ink(NULL, NULL, NULL);
  for (i = 0; i < SHEET_AUDIO_N; i++) {
    float level = stopped[i];
    float h;
    if (!settings_animations_reduced())
      level = .22f + .78f * (.5f + .5f * sinf((float)now * .0042f + i * .82f));
    h = 10.0f + level * 32.0f;
    gfx_color((GfxRect){ x + i * (SHEET_AUDIO_BAR + SHEET_AUDIO_GAP),
                       y + 42.0f - h, SHEET_AUDIO_BAR, h },
            .5f, cr, cg, cb, alpha * .92f);
  }
}

void stream_sheet_open(void) {
  int excl;
  opensFrom=askedFrom; askedFrom=(GfxRect){0,0,0,0};
  is_open_f=1; choice=-1; focus=0; group2=3; filter=0;
  filtersOpen=0;
  offsetAddon=velAddon=0;
  kindFilter=0; qualityFilter=0; extraFilter=0; filterAux=0; reload=0;
  rankAgain(0);
  updateProviders();
  buildVisible();
  for(int k=0;current>=0 && k<nVis;k++) if(vis[k]==current) { focus=k; break; }
  scroll=0;velRol=0;
  // THE SHEET'S COUNT IN THE LOG (#132). The log had "[addons] X: N sources"
  // and "[addons] total N" on one side and nothing of what the sheet showed on
  // the other: a report of "only 1 source listed" had no way to say whether the
  // drop was in the addon, in discarding torrents without debrid or in the
  // sheet.
  pthread_mutex_lock(&autoExclLock);
  excl = nAutoDeleted;
  pthread_mutex_unlock(&autoExclLock);
  printf("[source] sheet: %d of %d in the list (%d addon(s); %d torrent(s) without debrid "
         "discarded; %d bad one(s) hidden; %d already refused by auto, still in the sheet)\n",
         nFiltered(), n, nProviders - 1, discardedNoDebrid,
         hidden.cam + hidden.seeds + hidden.few, excl);
  if (bestVis >= 0)
    printf("[source] best: %d (%dp, %ld MB, against=%d) because: %s; audio wanted '%s', original '%s', %d min, %d kbps measured\n",
           bestVis, list[bestVis].height_px, list[bestVis].sizeMB, source_against(&list[bestVis], &wish),
           aboutSource(bestVis, bestVis), wish.audio, wish.original, wish.minutes, wish.speedKbps);
  fflush(stdout);
}
int stream_sheet_is_open(void) { return is_open_f; }
// The list, or the filters over it, changes under a fade: what was there leaves
// while the new one comes in. Only with the sheet settled, which covers the video.
// Over the film there is no picture of the sheet alone to fade out: the new list comes in.
static float listIn=1.0f;
static int overFilm(void) { return inLight() && player_is_open() && player_with_video() && !player_loading(); }
static void listFades(void) {
  if(overFilm()) listIn=0.0f;
  else if(anim>.98f) app_snap_sheet();
}
static void closeFilters(void) { listFades(); filtersOpen=0; group2=3; focus=0; }
int stream_sheet_n(void) { return nFiltered(); }
void stream_sheet_event(const SDL_Event *e) {
  if(!is_open_f || e->type!=SDL_KEYDOWN) return;
  SDL_Keycode k=e->key.keysym.sym;
  if(k==SDLK_ESCAPE || k==SDLK_AC_BACK || k==SDLK_BACKSPACE || k==SDLK_DELETE) {
    if(filtersOpen) closeFilters();
    else is_open_f=0;
    return;
  }
  if(k==SDLK_r) {reload=1;return;}
  buildVisible();
  int nf=nFiltered();
  if(!filtersOpen) {
    if(k==SDLK_UP) {
      if(group2==3 && focus>0) focus--;
      else if(group2==3 && hasStrip()) group2=0;
      else { group2=-1; focus=0; }
    } else if(k==SDLK_DOWN) {
      if(group2==-1 && hasStrip()) group2=0;
      else if(group2<=0) { group2=3; focus=0; }
      else if(focus<nf-1) focus++;
    } else if(group2==-1 && (k==SDLK_LEFT || k==SDLK_RIGHT)) {
      focus=k==SDLK_RIGHT?1:0;
    } else if(group2==0 && (k==SDLK_LEFT || k==SDLK_RIGHT)) {
      int was=filter;
      filter+=k==SDLK_RIGHT?1:-1;
      if(filter<0) filter=0;
      if(filter>=nProviders) filter=nProviders-1;
      if(filter!=was) listFades();
      focus=0;scroll=0;velRol=0;
    } else if(k==SDLK_RETURN || k==SDLK_KP_ENTER) {
      if(group2==-1 && focus==0) { listFades(); filtersOpen=1; group2=1; filterAux=kindFilter; focus=0; }
      else if(group2==-1) { reload=1; group2=3; focus=0; }
      else if(group2==0) { group2=3; focus=0; }
      else { choice=filtered(focus); if(choice>=0) is_open_f=0; }
    }
    return;
  }
  if(k==SDLK_UP) {
    if(group2==2) { group2=1; filterAux=kindFilter; }
    else if(group2==4) { group2=2; filterAux=qualityFilter; }
    else if(group2==-1) { group2=4; filterAux=extraFilter; }
  }
  if(k==SDLK_DOWN) {
    if(group2==1) { group2=2; filterAux=qualityFilter; }
    else if(group2==2) { group2=4; filterAux=extraFilter; }
    else if(group2==4 && video_can_force_sdr()) { group2=-1; focus=0; }
  }
  if((group2==1 || group2==2 || group2==4) && (k==SDLK_LEFT || k==SDLK_RIGHT)) {
    int maxAux=group2==1?2:group2==2?4:3;
    filterAux+=k==SDLK_RIGHT?1:-1;
    if(filterAux<0) filterAux=0;
    if(filterAux>maxAux) filterAux=maxAux;
  }
  if(k==SDLK_RETURN || k==SDLK_KP_ENTER) {
    if(group2==-1) {
      // The image comes back (or not) on the player screen itself.
      if (video_can_force_sdr()) { video_force_sdr(); is_open_f=0; }
    }
    else listFades();
    if(group2==1) {
      kindFilter=filterAux;
      focus=0;scroll=0;velRol=0;
    }
    else if(group2==2) {
      qualityFilter=filterAux;
      focus=0;scroll=0;velRol=0;
    }
    else if(group2==4) {
      extraFilter=filterAux;
      focus=0;scroll=0;velRol=0;
    }
  }
}
void stream_sheet_update(float dt, Uint32 now) {
  static Uint32 judged;
  if (now - judged >= 500u) { judged = now; if (n > 0) rankAgain(0); }
  anim=anim_spring(anim,is_open_f?1:0,dt,NV_SPRING_SCREEN);
  listIn=anim_ramp(listIn,1.0f,dt,260.0f);
  // With a film open the player keeps the light; here it is the title picture's.
  if(anim>.005f && inLight() && !player_is_open()) film_light_step(dt,bgScreen,0.0,0.0);
  updateProviders();
  // Keeps the selected addon inside the strip and allows reaching the last one.
  {
    float total=0,start=0;
    for(int i=0;i<nProviders;i++) total+=widthAddon(i)+(i?12.0f:0);
    for(int i=0;i<filter;i++) start+=widthAddon(i)+12.0f;
    float width=widthAddon(filter);
    float visible=widthStrip();
    float target=start+(width-visible)*.5f;
    float max=total-visible;
    if(max<0) max=0;
    if(target<0) target=0;
    if(target>max) target=max;
    offsetAddon=anim_spring2(&velAddon,offsetAddon,target,dt,NV_SPRING2_SCROLL);
  }
  buildVisible();
  int nf=nFiltered();
  if(filtersOpen) return;
  if(group2==3 && focus>=nf) focus=nf>0?nf-1:0;
  if(group2!=3 || !nf) return;
  float area=(inLight()?LT_END:NV_SCREEN_H-32)-topList();
  float max=altVis-area;
  float target=visY[focus]-(area-stepLine())*.5f;
  if(inLight() && focus==0) target=0;
  // The first row of a group brings its header into view with it.
  if(visCab[focus]>=0) target-=SHEET_CAB*.5f;
  if(target>max) target=max;
  if(target<0) target=0;
  // In film light it comes to rest with a whole line at the top, under the add-ons.
  if(inLight()) for(int k=0;k<nf;k++) {
    float top=visY[k]-(visCab[k]>=0?SHEET_CAB:0);
    if(top>=target-.5f) { target=top; break; }
  }
  scroll=anim_spring2(&velRol,scroll,target,dt,NV_SPRING2_SCROLL);
}
// The player's error card asks for the next source as if it had been
// picked in the sheet, so it goes down the very same path (1.6.22).
void stream_sheet_force(int i) { if (i >= 0 && i < n) choice = i; }
int stream_sheet_chose(int *out) {
  if(choice<0) return 0;
  if(out) *out=choice;
  choice=-1;return 1;
}
// POINTER (#99): the same variables as the arrows (group, focus, filter). The
// provider only changes on CLICK — changing on hover would change the list
// under the hand. Clicking outside the panel closes, like Back.
static void pointerSheetButton(int i, int b) { (void)b; group2 = -1; focus = i; }
static void pointerSheetNoHdr(int i, int b) { (void)i; (void)b; group2=-1; focus=0; }
static void pointerSheetLine(int row, int b) { (void)b; group2 = 3; focus = row; }
static void pointerSheetFilter(int i, int b) {
  (void)b;
  if (i < 0 || i >= nProviders) return;
  if (i != filter) listFades();
  filter = i; focus = 0; scroll = 0; group2 = 0;
}
static void pointerSheetAux(int i, int b) {
  (void)b;
  if(i<0 || i>11) return;
  listFades();
  group2=i<3?1:i<8?2:4;
  filterAux=i<3?i:i<8?i-3:i-8;
  if(i<3) kindFilter=i; else if(i<8) qualityFilter=i-3; else extraFilter=i-8;
  focus=0;scroll=0;velRol=0;
}
static void pointerSheetOutside(int a, int b) {
  (void)a; (void)b;
  if(filtersOpen) closeFilters();
  else is_open_f=0;
}

#define SHEET_FOCUS_N 64
static RevealFocus lineFocus[SHEET_FOCUS_N], chipFocus[SHEET_FOCUS_N], auxFocus[3][5], topFocus[2],
                   stripFocus, sdrFocus;

// One source of the list, as it looks with the focus or without it.
static void drawSourceLine(int i, int sel, int auto_f, float x, float y, float a, Uint32 now) {
  int colorTitle,colorProv,colorDesc;
  const Stream *s=&list[i];
  // Cartao cheio e silencioso; o foco solido usa tinta calculada no accent.
  GfxRect r={x+40,y,SHEET_W-80,SHEET_LINE-14};
  if(sel) focusSource(r,.10f,a);
  else gfx_color(r,.10f,.062f,.066f,.079f,.92f*a);
  // The colored material itself identifies focus; don't overlay another dot.
  { int ink=settings_ink_focus(), ink2=settings_ink_focus2();
    int c1=sel?ink:240, c2=sel?ink2:175;
    int c3=sel?ink2:194;
    colorTitle=c1; colorProv=c2; colorDesc=c3; }
  float lx=x+62,w=SHEET_W-124;
  char name_str[sizeof s->label2],description[sizeof s->description];
  const char *addon = nameAddonSource(s);
  const char *subtitle = addon;
  if (s->title_text[0] && (!strcmp(s->label2, s->provider) || !strcmp(s->label2, addon)))
    subtitle = s->title_text;
  snprintf(name_str,sizeof name_str,"%s",s->label2);snprintf(description,sizeof description,"%s",s->description);
  // Seeders and size are badges now: drop their emoji fragments from the text.
  source_clear_description(description);
  if (!strcmp(description, subtitle) || !strcmp(description, name_str)) description[0] = 0;
  // SDL_ttf doesn't interpret control chars; txt_block interprets \n as a
  // break.
  for(char *p=name_str;*p;p++)if((unsigned char)*p<32)*p=' ';
  for(char *p=description;*p;p++)if((unsigned char)*p<32 && *p!='\n')*p=' ';
  txt_draw_alpha(txt_line_cut(TXT_COND_PANEL_ITEM,name_str,colorTitle,C8(colorTitle+1),C8(colorTitle+3),255,w),lx,y+16,a);
  // THE REMEMBERED SOURCE, MARKED. Without the mark, whoever opens the sheet
  // to check keeps looking for their own source among dozens of lines — which
  // is the literal complaint of issue #56 ("search through many links to find
  // the same source again"). Anchored on the RIGHT of the same provider line:
  // it's the line's only empty space, and right-aligned it pushes nothing.
  //
  // Doesn't appear on the one playing: there "Now playing" already takes the
  // line and saying both would be noise.
  //
  // THE PROVIDER LINE LOSES THE MARK'S WIDTH, and that's why it's drawn
  // BEFORE. Cutting both by the full width would make a long addon name pass
  // under the mark's text — and in Portuguese the mark is wider than in
  // English, so the defect would only show in one of the two languages.
  //
  // THE MARK IS A PILL in the accent color with dark text — the same design
  // as focus in the rest of the app since 16/09 — and not loose text: at
  // three meters, 20 px colored text disappears among four lines of text; the
  // pill is the line's only filled shape and the eye goes to it.
  //
  // ON THE SELECTED LINE IT INVERTS, like the rest of the line. The accent
  // is white by default: an accent pill over a light line is an invisible
  // pill with loose dark text — worse than having no mark. It stays FILLED,
  // only swapping figure and ground (dark background, light text); a dark
  // outline would bring back exactly the outline the owner removed from the
  // app on 16/09, and at 3 m a 2 px stroke loses to a filled shape.
  float wProv = w;
  if (i != current && i == preferred) {
    float ar, ag, ab;
    TxtLine m;
    GfxRect pil;
    const char *rot = (i == preferred && i == auto_f) ? "Last used · best for this TV"
                    : (i == preferred) ? "Last used"
                    : "Best for this TV";
    settings_accent(&ar, &ag, &ab);
    // Over a light line the pill wears the line's resting surface
    // (.135,.135,.14) with the light text of the other unselected lines.
    if (sel) { ar = .135f; ag = .135f; ab = .14f; }
    m = txt_line(TXT_COND_MINI, rot, sel ? 234 : settings_ink_focus(), sel ? 236 : settings_ink_focus(), sel ? 242 : settings_ink_focus(), 255);
    pil = (GfxRect){ lx + w - (float)m.w - 24.0f, y + 44.0f, (float)m.w + 24.0f, (float)m.h + 10.0f };
    gfx_color(pil, NV_RADIUS_PILL, ar, ag, ab, a);
    txt_draw_alpha(m, pil.x + 12.0f, pil.y + 5.0f, a);
    // 40 px AND NOT 24 OF SLACK. With 24 a long addon name was cut 23 px from
    // the pill — two blocks of text touching that the eye reads as one.
    // Owner's report (16/09): "make the badge less stuck to the text".
    wProv = w - pil.w - 40.0f;
    if (wProv < 120.0f) wProv = 120.0f;
  }
  // The active source gets breathing room for the equalizer. The label stays
  // text, so the translation of "Now playing" remains in the language layer
  // and doesn't become a different badge on each screen.
  if (i == current) wProv -= SHEET_AUDIO_W + 14.0f;
  if (wProv < 120.0f) wProv = 120.0f;
  txt_draw_alpha(txt_line_cut(TXT_COND_PG_END,i==current?"Now playing":subtitle,colorProv,C8(colorProv+3),C8(colorProv+10),255,wProv),lx,y+46,a);
  if (i == current)
    drawAudioBars(lx + w - SHEET_AUDIO_W, y + 40.0f, a, sel, now);
  // Two lines keep container and badges inside the card on the TV.
  txt_block(TXT_COND_PG_END,description,colorDesc,C8(colorDesc+3),C8(colorDesc+8),lx,y+86,w,22,a,2);
  // COLORED BADGES (Roro, 1.5.43: "all white text, a bit bland"). Two rows
  // of filled pills, colored by family (source_badges.h): the first says what
  // the PICTURE is (container, resolution, DV/HDR, source, codec) with size
  // and seeders anchored on the right; the second says what the SOUND is and
  // which service the release came from. Filled pills read on the dark row
  // and on the light focused row alike, so nothing flips to dark ink here.
  float metaY = y+146.0f;
  float mx = lx;
  const char *cont = containerDa(s);
  SourceBadge badges[SOURCE_BADGE_MAX], info[2];
  int ns, ni;
  float wInfo = 0.0f;
  // MP4 HIGHLIGHTED: filled pill in the accent color, because on LG it's the
  // container worth choosing (see source_rank.c), until our own film player is on. Over the light focused row it
  // wears the resting surface, like the "Sua escolha anterior" mark.
  { float ar, ag, ab;
    int ehMp4 = !strcmp(cont, "MP4") && !wish.vision, ink;
    TxtLine m;
    GfxRect pil;
    if (ehMp4) { settings_accent(&ar, &ag, &ab); ink = settings_ink_focus();
                 if (sel) { ar = .135f; ag = .135f; ab = .14f; ink = 236; } }
    else { ar = .227f; ag = .259f; ab = .322f; ink = 236; }
    m = txt_line(TXT_COND_MINI, cont, ink, ink, ink, 255);
    pil = (GfxRect){ lx, metaY, (float)m.w + 26.0f, SOURCE_BADGE_H };
    gfx_color(pil, NV_RADIUS_PILL, ar, ag, ab, a);
    txt_draw_alpha(m, pil.x + 13.0f, pil.y + (SOURCE_BADGE_H - (float)m.h) * 0.5f, a);
    mx = lx + pil.w + 8.0f; }
  ni = source_badges_info(s, info, 2);
  for (int k = 0; k < ni; k++) wInfo += source_badge_width(&info[k]) + (k ? 8.0f : 0.0f);
  if (ni) source_badges_draw(info, ni, lx + w - wInfo, metaY, wInfo + 1.0f, a);
  ns = source_badges(s, 0, badges, SOURCE_BADGE_MAX);
  source_badges_draw(badges, ns, mx, metaY, w - (mx - lx) - (ni ? wInfo + 16.0f : 0.0f), a);
  ns = source_badges(s, 1, badges, SOURCE_BADGE_MAX);
  if (ns) source_badges_draw(badges, ns, lx, metaY + SOURCE_BADGE_H + 8.0f, w, a);
}

// THE EMPTY SHEET SAYS THE CAUSE (B6/#107, D5). Only when the list is
// really empty (n == 0): a full list with a provider filter that matches
// nothing stays on the generic sentence, because there the cause is the
// filter on screen.
// Order: torrents discarded for lack of debrid first (if there were
// sources, "the addons don't have it" would be false), then the query
// summary.
static const char *reasonEmpty(char *phrase, size_t size) {
  char cause[160];
  const char *then="Use Reload to try again.";
  const char *s=n ? (filter && !kindFilter && !qualityFilter && !extraFilter
                     ? i18n("This add-on returned no sources for this title.")
                     : i18n("No source matches the filters."))
                  : "No direct source available. Use Reload to try again.";
  if (n==0) {
    int has = 0;
    if (discardedNoDebrid > 0) {
      snprintf(cause,sizeof cause,i18n("%d sources need a debrid account, and none is connected"),discardedNoDebrid);
      has = 1;
    } else if (stream_reason_hidden(cause,sizeof cause)) {
      has = 1; then = "To see them anyway, turn off \"Hide bad sources\" in Settings, Playback.";
    } else has = addons_reason_empty(cause,sizeof cause);
    if (has) { snprintf(phrase,size,"%s. %s",cause,i18n(then)); s=phrase; }
  }
  return s;
}

// --- DRAWN IN FILM LIGHT -----------------------------------------------------
//
// The same list, groups, add-ons, filters and keys, for the player that came with 2.1.
// A line says what the player's own source cards say (source_card.h), so that six fit
// where there were three; the rest of what the add-on wrote stands at the right, for the
// one in focus.

// A fact in its own color (source_badges.h): the ground has it, the letters a hint of it.
static float tagLight(float x, float y, const SourceBadge *b, float a) {
  const float c[3] = { b->r, b->g, b->b };
  TxtLine l = film_line(TXT_DK_SUB, b->txt, 0);
  GfxRect r = { x, y, l.w + 30.0f, 42 };
  float ink[3];
  gfx_color(r, 12.0f / 42, c[0], c[1], c[2], .50f * a);
  film_between(ink, c, FILM_WHITE, .78f);
  film_ink(l, x + 15, y + (42 - l.h) * .5f, ink, a);
  return r.w;
}
static const char *stateOf(int i) {
  return i == current ? "Playing" : i == preferred ? "Last used" : i == bestVis ? "Best for this TV" : NULL;
}

static const float AMBER[3] = { 1.0f, .72f, .34f };
// How much of the connection it takes, and a mark where it would start to stall.
static void weightBar(GfxRect r, int i, float a) {
  int kbps = source_kbps(&list[i], &wish), most = source_limit_kbps(&list[i], &wish);
  const float *lit = film_light(FILM_LIT);
  float w;
  if (kbps <= 0 || most <= 0) return;
  w = r.w * anim_clamp(kbps / (most * 1.4f), .02f, 1);
  gfx_color(r, .5f, 1, 1, 1, .12f * a);
  if (kbps > most) gfx_color((GfxRect){ r.x, r.y, w, r.h }, .5f, AMBER[0], AMBER[1], AMBER[2], a);
  else gfx_color((GfxRect){ r.x, r.y, w, r.h }, .5f, lit[0], lit[1], lit[2], .85f * a);
  gfx_color((GfxRect){ r.x + r.w / 1.4f - 1.5f, r.y - 5, 3, r.h + 10 }, 0, 1, 1, 1, .62f * a);
}
static const char *differenceOf(int i, int *warn) {
  static struct { unsigned list, wish; int i, best, english, warn; char text[160]; } kept[16];
  int k = i % 16, en = settings_lang_english();
  if (kept[k].list != listGen || kept[k].wish != wishGen || kept[k].i != i || kept[k].best != bestVis || kept[k].english != en) {
    kept[k].list = listGen; kept[k].wish = wishGen; kept[k].i = i; kept[k].best = bestVis; kept[k].english = en;
    kept[k].warn = source_difference(&list[i], bestVis >= 0 ? &list[bestVis] : NULL, &wish, kept[k].text, sizeof kept[k].text);
  }
  *warn = kept[k].warn;
  return kept[k].text;
}
static void rowInLight(int i, float y, float h, float f, float dim, float a) {
  const float *lit = film_light(FILM_LIT);
  const SourceCard *c = source_card_of(i);
  GfxRect r = { LT_X, y, LT_W, h };
  const char *state = i == current || i == preferred ? stateOf(i) : NULL;
  char name[64];
  float x = LT_X + 28, right = LT_X + LT_W - 28;
  int warn = 0;
  TxtLine l;
  if (f > .01f) film_glow(r, 24, 60, .6f * f * a);
  film_card(r, 24, 1, a);
  a *= dim;
  source_title(&list[i], &wish, name, sizeof name);
  film_ink_on(film_line(TXT_DK_CARD, name, 520), x, y + 58, 44, i == current ? lit : FILM_WHITE, a);
  // At the right the file's size, and what it is to this TV.
  l = film_line(TXT_DK_SUB, c->size, 0);
  film_ink_on(l, right - l.w, y + 56, 38, FILM_SOFT, a);
  right -= l.w;
  if (state) {
    l = film_line(TXT_DK_SUB, i18n(state), 0);
    right -= l.w + 28;
    film_ink_on(l, right, y + 56, 38, lit, a);
    if (i == current) {
      GfxRect dot = { right - 30, y + 30, 18, 18 };
      film_glow(dot, 9, 22, .6f * a);
      gfx_color(dot, .5f, lit[0], lit[1], lit[2], a);
    }
  }
  // Under the size how many share it: few on a 4K file is what a fake looks like.
  right = LT_X + LT_W - 28;
  if (c->seeds[0]) {
    float base = y + (i == bestVis ? 104 : 95);
    unsigned h = c->seedsHealth;
    l = film_line(TXT_DK_SUB, c->seeds, 0);
    right -= l.w;
    film_ink_on(l, right, base, 38, FILM_SOFT, a);
    right -= 26;
    gfx_color((GfxRect){ right, base - 26, 14, 14 }, .5f, (h >> 16) / 255.0f, (h >> 8 & 255) / 255.0f, (h & 255) / 255.0f, a);
    right -= 24;
  }
  if (i == bestVis) {
    for (int k = 0; k < nTicks; k++) {
      float ty = y + 66 + k * LT_TICK;
      gfx_icon((GfxRect){ x + 1, ty + 9, 24, 24 }, "check", lit[0], lit[1], lit[2], a);
      film_ink_on(film_line(TXT_DK_LABEL, ticks[k], (k ? LT_X + LT_W - 28 : right) - x - 42), x + 42, ty + 38, 38, FILM_WHITE, a * .94f);
    }
  } else {
    char say[160];
    snprintf(say, sizeof say, "%s", differenceOf(i, &warn));
    if (!say[0]) snprintf(say, sizeof say, "%s", c->sound);       // no best one to compare it with
    // Its last words go before it is cut in the middle of one.
    while (film_line(TXT_DK_LABEL, say, 0).w > right - x && source_card_shorten(say)) {}
    film_ink_on(film_line(TXT_DK_LABEL, say, right - x), x, y + 95, 38, warn ? AMBER : FILM_SOFT, a);
  }
  weightBar((GfxRect){ x, y + h - 16, LT_W - 56, 4 }, i, a);
}

// THE FILE'S NAME, EXACTLY (Roro, 2027-01-01: "Where is the full file name?"). It stood here
// with spaces for its dots and without its ending, cut after three lines. A name has hardly
// any spaces, so the lines are made here: as much as fits, broken behind a dot or a dash.
static void nameFile(const Stream *s, char *d, size_t size) {
  const char *from = s->file[0] ? s->file : s->title_text[0] ? s->title_text : s->description;
  char line[512];
  size_t k = 0, n = 0, cut = 0;
  while (*from == '\n' || *from == ' ') from++;
  while (*from && *from != '\n' && k + 2 < size && n + 5 < sizeof line) {
    do line[n++] = *from++; while (((unsigned char)*from & 0xC0) == 0x80 && n + 5 < sizeof line);
    line[n] = 0;
    if (txt_measure_emphasis(TXT_DK_LABEL, line, TXT_FAMILY_INTER, 0) > LT_SIDE_W) {
      if (!cut) for (cut = n - 1; cut > 1 && ((unsigned char)line[cut] & 0xC0) == 0x80;) cut--;
      if (k + cut + 2 >= size) break;
      memcpy(d + k, line, cut); k += cut;
      while (k && d[k - 1] == ' ') k--;
      d[k++] = '\n';
      memmove(line, line + cut, n - cut + 1); n -= cut; cut = 0;
    }
    if (n && strchr(" ._-])", line[n - 1])) cut = n;
  }
  if (k + n + 1 > size) n = size - k - 1;
  memcpy(d + k, line, n); d[k + n] = 0;
}
static float factLight(float y, const char *label, const char *value, float a) {
  float h;
  if (!value[0]) return y;
  film_ink_on(film_line(TXT_DK_SUB, i18n(label), 0), LT_SIDE, y + 34, 34, film_light(FILM_LIT), a);
  h = txt_block(TXT_DK_LABEL, value, 255, 255, 255, LT_SIDE, y + 36, LT_SIDE_W, 38, a, 3);
  return y + 36 + (h > 38 ? h : 38) + 22;
}
static void sideInLight(int i, float y, float a) {
  const Stream *s = &list[i];
  const SourceCard *c = source_card_of(i);
  const char *state = stateOf(i);
  char text[600], lang[SOURCE_LANGS_MAX][6];
  SourceBadge tag[SOURCE_BADGE_MAX];
  int many = 0, nl = source_languages(s, lang, SOURCE_LANGS_MAX, &many), nt = source_badges(s, 0, tag, SOURCE_BADGE_MAX);
  if (state) {
    film_ink_on(film_line(TXT_DK_CARD, i18n(state), 0), LT_SIDE, y + 44, 44, film_light(FILM_LIT), a);
    y += 60;
  }
  { static char name[600];              // measured once: this is drawn every frame
    static unsigned of;
    static int at = -1;
    if (at != i || of != listGen) { at = i; of = listGen; nameFile(s, name, sizeof name); }
    film_ink_on(film_line(TXT_DK_SUB, i18n("File name"), 0), LT_SIDE, y + 34, 34, film_light(FILM_LIT), a);
    y += 36;
    for (const char *p = name; *p;) {    // line by line: the name is nobody's to translate
      char line[512];
      size_t k = strcspn(p, "\n");
      snprintf(line, sizeof line, "%.*s", (int)k, p);
      film_ink_on(film_line(TXT_DK_LABEL, line, 0), LT_SIDE, y + 38, 38, FILM_WHITE, a);
      y += 40;
      p += k + (p[k] == '\n');
    }
    y += 20; }
  { float x = LT_SIDE;                  // the picture's kind, in its colors
    for (int k = 0; k < nt; k++) {
      if (x + film_line(TXT_DK_SUB, tag[k].txt, 0).w + 30 > LT_SIDE + LT_SIDE_W) break;
      x += tagLight(x, y, &tag[k], a) + 10;
    }
    if (nt) y += 42 + 24; }
  // "FILE" would only say that nobody knows what kind it is.
  snprintf(text, sizeof text, "%s", strcmp(containerDa(s), i18n("FILE")) ? containerDa(s) : "");
  for (int k = 0; k < nt; k++)
    if (!strcmp(tag[k].txt, "HEVC") || !strcmp(tag[k].txt, "AV1") || !strcmp(tag[k].txt, "AVC"))
      snprintf(text + strlen(text), sizeof text - strlen(text), "%s%s", text[0] ? ", " : "", tag[k].txt);
  if (c->size[0]) snprintf(text + strlen(text), sizeof text - strlen(text), "%s%s", text[0] ? ", " : "", c->size);
  y = factLight(y, "File", text, a);
  y = factLight(y, "Sound", c->sound, a);
  text[0] = 0;
  for (int k = 0; k < nl; k++)
    snprintf(text + strlen(text), sizeof text - strlen(text), "%s%s", k ? ", " : "", i18n(lang_name(lang[k])));
  if (!nl && many) snprintf(text, sizeof text, "%s", i18n(many == 2 ? "Dual audio" : "Several languages"));
  y = factLight(y, "Languages", text, a);
  snprintf(text, sizeof text, "%s%s%s", nameAddonSource(s), c->state[0] ? ", " : "", c->state);
  factLight(y, "Add-on", text, a);
}

static void filtersInLight(int ptr, float a, Uint32 now) {
  static const char *NAME[3] = { "Type", "Resolution", "Show" };
  static const char *CHIP[3][5] = { { "All", "Torrent", "Direct" }, { "All", "4K", "1080p", "720p", "480p" },
                                    { "All", "MP4 only", "Cached", "Dubbed" } };
  static const int CHIPS[3] = { 3, 5, 4 }, GROUP[3] = { 1, 2, 4 }, FIRST[3] = { 0, 3, 8 };
  for (int line = 0; line < 3; line++) {
    float y = ltTop() + 8 + line * 156, x = LT_X;
    int chosen = line == 2 ? extraFilter : line ? qualityFilter : kindFilter;
    film_ink_on(film_line(TXT_DK_CARD, i18n(NAME[line]), 0), x, y + 44, 44, film_light(FILM_LIT), a);
    for (int j = 0; j < CHIPS[line]; j++) {
      int count = line == 2 ? countWith(kindFilter, qualityFilter, j) : line ? countWith(kindFilter, j, extraFilter)
                                                                            : countWith(j, qualityFilter, extraFilter);
      float f = reveal_focus(&auxFocus[line][j], group2 == GROUP[line] && filterAux == j, now), w;
      char label[64];
      snprintf(label, sizeof label, "%s  %d", i18n(CHIP[line][j]), count);
      w = film_pill_w(NULL, label);
      film_pill(x, y + 62, NULL, label, f, chosen == j, a * (count || chosen == j || f > .5f ? 1.0f : .5f));
      if (ptr) pointer_target(x, y + 62, w, 64, NULL, pointerSheetAux, FIRST[line] + j, 0);
      x += w + 10;
    }
  }
  if (video_can_force_sdr()) {
    float y = ltTop() + 3 * 156 + 20, w = film_pill_w(NULL, i18n("No HDR"));
    film_pill(LT_X, y, NULL, i18n("No HDR"), reveal_focus(&sdrFocus, group2 == -1, now), 0, a);
    if (ptr) pointer_target(LT_X, y, w, 64, pointerSheetNoHdr, NULL, 0, 0);
    txt_block(TXT_DK_SUB, i18n("For a black picture with audio: reopens the source without HDR or Dolby Vision."),
              207, 207, 212, LT_X + w + 28, y - 4, LT_W - w - 28, 36, a, 3);
  }
}

static void drawInLight(Uint32 now) {
  static RevealFocus side;
  static int shown = -1;
  static unsigned shownGen, sideGen;
  static int sideNew = -1, sideWaited;
  static float sideK, filterK;
  static Uint32 last;
  GfxRect screen = { 0, 0, NV_SCREEN_W, NV_SCREEN_H };
  float a = anim_clamp(anim, 0, 1), dt = now - last > 400u ? 0.0f : anim_clamp((now - last) / 1000.0f, 0, .033f), listA, inList, sideY = 96, in, whole;
  GfxRect p;
  int ptr = is_open_f && anim > .5f && pointer_active(), nf, want;
  last = now;
  if (a < .99f) txt_boost(10);
  // Over the film while it plays; before that, and on the title page, over its picture.
  if (!overFilm()) {
    gfx_color(screen, 0, .025f, .027f, .033f, a);
    if (bgScreen[0]) {
      GLuint art = tex_get_hero(bgScreen);
      if (art) {
        gfx_tex_aspect_current = tex_aspect(bgScreen);
        gfx_rect(screen, art, GFX_HERO_FULL, 0, 0, 1.0f, 0, 0, 0, 0, a);
        gfx_tex_aspect_current = 0;
      }
    }
  }
  if (overFilm()) { film_shade(a); gfx_color(screen, 0, 0, 0, 0, .30f * a); }
  else gfx_color(screen, 0, 0, 0, 0, .46f * a);
  buildVisible();
  nf = nFiltered();
  filterK = dt <= 0.0f ? (float)filtersOpen : anim_ramp(filterK, filtersOpen ? 1.0f : 0.0f, dt, 200.0f);
  listA = a * listIn * (1.0f - filterK);

  // Out of the word that was pressed; without one, out of the right edge.
  { GfxRect b = opensFrom.w > 1 ? opensFrom : (GfxRect){ NV_SCREEN_W + 8, LT_PANEL.y + 120, 80, LT_PANEL.h - 240 };
    const float *deep = film_light(FILM_DEEP);
    float round_;
    p = (GfxRect){ anim_mix(b.x, LT_PANEL.x, a), anim_mix(b.y, LT_PANEL.y, a), anim_mix(b.w, LT_PANEL.w, a), anim_mix(b.h, LT_PANEL.h, a) };
    round_ = 34.0f / (p.w < p.h ? p.w : p.h);
    if (round_ > .5f) round_ = .5f;
    in = anim_clamp(a * 5, 0, 1);
    gfx_rect((GfxRect){ p.x - 50, p.y - 30, p.w + 100, p.h + 90 }, 0, GFX_SHADOW, 1, 0, 0, .5f, 0, 0, 0, .55f * in);
    gfx_color(p, round_, .045f + deep[0] * .25f, .047f + deep[1] * .25f, .055f + deep[2] * .25f, .965f * in);
    gfx_ring(p, round_, 1.5f, 1, 1, 1, .10f * in); }
  // What is in it comes once there is room for it.
  whole = a;
  a = anim_smooth(anim_clamp((a - .55f) / .4f, 0, 1));
  listA = a * listIn * (1.0f - filterK);

  { TxtLine t = film_line(TXT_DK_TITLE, i18n("Sources"), 400);
    char many[48];
    film_ink_on(t, LT_X + 4, LT_PANEL.y + 82, 56, FILM_WHITE, a);
    snprintf(many, sizeof many, "%d", nf);
    film_ink_on(film_line(TXT_DK_TITLE, many, 0), LT_X + 4 + t.w + 18, LT_PANEL.y + 82, 56, film_light(FILM_LIT), a); }
  { const char *label[2] = { i18n("Filters"), i18n("Reload") }, *icon[2] = { "plr_sliders-horizontal", NULL };
    float x = LT_X + LT_W - film_pill_w(icon[1], label[1]), y = LT_PANEL.y + 24;
    for (int b = 1; b >= 0; b--) {
      float w = film_pill_w(icon[b], label[b]);
      film_pill(x, y, icon[b], label[b], reveal_focus(&topFocus[b], !filtersOpen && group2 == -1 && focus == b, now),
                b == 0 && (filtersOpen || kindFilter || qualityFilter || extraFilter), a);
      if (ptr && !filtersOpen) pointer_target(x, y, w, 64, pointerSheetButton, NULL, b, 0);
      if (b) x -= film_pill_w(icon[0], label[0]) + 12;
    } }

  // The add-ons that answered, one after the other.
  gfx_crop(LT_X - 8, LT_PANEL.y, LT_W + 16, LT_PANEL.h);
  if (hasStrip()) { float strip = reveal_focus(&stripFocus, group2 == 0 && !filtersOpen, now), x = LT_X - offsetAddon;
    for (int i = 0; i < nProviders; i++) {
      float w = widthAddon(i), on = reveal_focus(&chipFocus[i % SHEET_FOCUS_N], i == filter, now);
      if (x + w > LT_X - 8 && x < LT_X + LT_W + 8) {
        film_pill(x, LT_PANEL.y + 108, NULL, i ? providers[i] : i18n(providers[0]), on * strip, on, a * (1.0f - filterK));
        if (ptr && !filtersOpen) pointer_target(x, LT_PANEL.y + 108, w, 64, NULL, pointerSheetFilter, i, 0);
      }
      x += w + 12;
    } }
  gfx_no_crop();

  inList = reveal_focus(&side, group2 == 3 && !filtersOpen, now);
  if (listA > .003f) {
    gfx_crop(LT_PANEL.x + 2, ltTop() - 18, LT_PANEL.w - 4, LT_END - ltTop() + 18);
    for (int pass = 0; pass < 2; pass++)
      for (int row = 0; row < nf; row++) {
        int i = filtered(row), sel = group2 == 3 && focus == row;
        float y = ltTop() + visY[row] - scroll, f, k, h = i == bestVis ? LT_BEST + nTicks * LT_TICK : LT_H;
        if (y + h < ltTop() - 60 || y - SHEET_CAB > LT_END) continue;
        // Under the add-ons a line fades, instead of being cut.
        k = listA * anim_clamp((y + h - ltTop()) / 66, 0, 1) * anim_clamp((LT_END - y) / 70, 0, 1);
        if (!pass && visCab[row] >= 0) {
          TxtLine head = film_line(TXT_DK_LABEL, i18n("Best for this TV"), 0);
          film_ink_on(head, LT_X + 6, y - 10, 38, film_light(FILM_LIT), listA * anim_clamp((y - ltTop()) / 40, 0, 1));
        }
        if (sel != pass) continue;               // the one in focus last, its light over the others
        f = reveal_focus(&lineFocus[row % SHEET_FOCUS_N], sel, now);
        rowInLight(i, y, h, f, 1.0f - .24f * inList * (1 - f), k);
        film_frame((GfxRect){ LT_X, y, LT_W, h }, 24, f, k);
        if (ptr && !filtersOpen && y + h > ltTop() && y < LT_END) {
          float t = y < ltTop() ? ltTop() : y;
          pointer_target(LT_X, t, LT_W, (y + h > LT_END ? LT_END : y + h) - t, pointerSheetLine, NULL, row, 0);
        }
      }
    gfx_no_crop();
    if (nf) {                    // what the mark on the thin lines is
      int i = filtered(focus < nf && group2 == 3 ? focus : 0), most = source_limit_kbps(&list[i], &wish);
      char say[96];
      snprintf(say, sizeof say, i18n("%d Mbps is the most that plays well here"), (most + 500) / 1000);
      gfx_color((GfxRect){ LT_X + 28, LT_PANEL.y + LT_PANEL.h - 41, 3, 18 }, 0, 1, 1, 1, .62f * listA);
      film_ink_on(film_line(TXT_DK_SUB, say, LT_W - 80), LT_X + 44, LT_PANEL.y + LT_PANEL.h - 13, 38, FILM_SOFT, listA);
    }
  }
  if (!nf && listA > .003f) {
    if (addons_state() == ADD_FETCHING) {
      const float *lit = film_light(FILM_LIT);
      for (int j = 0; j < 12; j++) {
        float at = j * 6.2831853f / 12, k = (.18f + .82f * (12 - (j - (int)(now / 100u) % 12 + 12) % 12) / 12.0f) * listA;
        gfx_color((GfxRect){ LT_X + LT_W * .5f + 34 * cosf(at) - 6, 600 + 34 * sinf(at) - 6, 12, 12 }, .5f, lit[0], lit[1], lit[2], k);
      }
    } else {
      char phrase[400];
      txt_block(TXT_DK_TEXT, reasonEmpty(phrase, sizeof phrase), 255, 255, 255, LT_X + 4, ltTop() + 30, LT_W - 40, 52, listA, 5);
    }
  }

  if (ptr) pointer_target(0, 0, LT_PANEL.x, NV_SCREEN_H, NULL, pointerSheetOutside, 0, 0);

  // The title, and under it the one in focus: the words change under a fade.
  { GLuint brand = logoScreen[0] ? tex_get_larg_any(logoScreen, 610) : 0;
    if (brand) {
      float ar = tex_aspect(logoScreen), w = 360, h = ar > 0 ? w / ar : 90;
      if (h > 112) { h = 112; w = h * ar; }
      gfx_tex_aspect_current = 0;
      gfx_rect((GfxRect){ LT_SIDE, sideY + 112 - h, w, h }, brand, tex_brand_dark(logoScreen) ? GFX_BRAND : GFX_TEXT, 0, 0, 0, 0, 1, 1, 1, whole);
    } else film_ink_on(film_line(TXT_DK_TITLE, titleScreen, LT_SIDE_W), LT_SIDE, sideY + 104, 56, FILM_WHITE, a);
    sideY += 124;
    if (context[0]) film_ink_on(film_line(TXT_DK_LABEL, context, LT_SIDE_W), LT_SIDE, sideY + 38, 38, FILM_SOFT, a);
    sideY += context[0] ? 78 : 26; }
  want = nf ? filtered(group2 == 3 && focus < nf ? focus : 0) : -1;
  if (shownGen != listGen) { shownGen = listGen; shown = want; }
  if (dt <= 0.0f || anim_policy_reduced) { shown = want; sideK = 1.0f; }
  else if (shown != want) { sideK -= dt / .09f; if (sideK <= 0.0f) { sideK = 0.0f; shown = want; } }
  else sideK = anim_clamp(sideK + dt / .16f, 0, 1);
  // Its words show together, once all of them are there: a note that got its second line
  // later pushed the ones under it down.
  if (shown >= 0 && shown < n) {
    unsigned long before = txt_refused;
    if (sideNew != shown || sideGen != listGen) { sideNew = shown; sideGen = listGen; sideWaited = 0; }
    if (sideWaited >= 0 && sideWaited < 12) {
      txt_boost(4);
      sideInLight(shown, sideY, 0.0f);
      if (txt_refused == before) sideWaited = -1; else { sideWaited++; sideK = 0.0f; }
    }
    if (sideK > 0.0f) sideInLight(shown, sideY, a * sideK * (1.0f - filterK));
  }

  if (filterK > .003f) filtersInLight(ptr && filtersOpen, a * filterK, now);
}

void stream_sheet_draw(Uint32 now) {
  if(anim<.005f) return;
  if(inLight()) { drawInLight(now); return; }
  const float x=NV_SCREEN_W-SHEET_W-36.0f;
  GfxRect screen={0,0,NV_SCREEN_W,NV_SCREEN_H};
  // 2.0: the picture and the logo stay where the title page has them.
  const int one=settings_one_row();
  // Full-screen visual route: the art identifies the title, and the readable
  // content sits in its own column. The list no longer covers the detail page.
  gfx_color(screen,0,.025f,.027f,.033f,anim);
  if (bgScreen[0]) {
    GLuint art_img=tex_get_hero(bgScreen);
    if (art_img) {
      gfx_tex_aspect_current=tex_aspect(bgScreen);
      if(one) gfx_rect(screen,art_img,GFX_HERO_FULL,0,0,1.0f,0,0,0,0,anim);
      else gfx_rect(screen,art_img,GFX_CARD,0,0,0,0,0,0,0,anim);
      gfx_tex_aspect_current=0;
    }
  }
  gfx_color(screen,0,.008f,.009f,.012f,(one?.58f:.80f)*anim);
  if(!one) gfx_color((GfxRect){0,0,x-20,NV_SCREEN_H},0,.012f,.014f,.019f,.56f*anim);
  gfx_color((GfxRect){x+14,162,SHEET_W-28,NV_SCREEN_H-184},.026f,
          .047f,.051f,.060f,.95f*anim);
  txt_draw_alpha(txt_line(TXT_COND_PANEL_TITLE,"Sources",240,241,243,255),x+40,52,anim);
  { char total[40];
    snprintf(total,sizeof total,i18n("%d sources"),nFiltered());
    txt_draw_alpha(txt_line(TXT_COND_PG_END,total,165,170,180,255),x+203,67,anim); }
  {
    GLuint brand=logoScreen[0]?tex_get_larg_any(logoScreen,one?NV_ONE_LOGO_W:610):0;
    if(one) {
      const float lx=settings_content_x();
      float y=NV_ONE_TEXT_Y;
      if(brand) {
        float aspect=tex_aspect(logoScreen),h=NV_ONE_LOGO_H,w=h*(aspect>0?aspect:4.0f);
        if(w>NV_ONE_LOGO_W){w=NV_ONE_LOGO_W;h=w/(aspect>0?aspect:4.0f);}
        gfx_rect((GfxRect){lx,NV_ONE_LOGO_BASE-h,w,h},brand,
                 tex_brand_dark(logoScreen)?GFX_BRAND:GFX_TEXT,0,0,0,0,1,1,1,anim);
      } else if(titleScreen[0]) {
        TxtLine t=txt_line_cut(TXT_COND_TITLE1,titleScreen,255,255,255,255,x-lx-40);
        txt_draw_alpha(t,lx,NV_ONE_LOGO_BASE-(float)t.h,anim);
      }
      if(context[0]) {
        int ir,ig,ib;
        settings_accent_text(&ir,&ig,&ib);
        txt_draw_alpha(txt_line_cut(TXT_COND_CALLOUT,context,ir,ig,ib,255,x-lx-40),lx,y,anim);
        y+=42.0f;
      }
      txt_draw_alpha(txt_line(TXT_COND_HERO_META,"Choose a source to play",205,207,212,255),lx,y,anim);
    } else {
    if(brand) {
      float aspect=tex_aspect(logoScreen),w=610,h=aspect>0?w/aspect:160;
      if(h>205){h=205;w=h*aspect;}
      gfx_rect((GfxRect){(x-w)*.5f,402,w,h},brand,
               tex_brand_dark(logoScreen)?GFX_BRAND:GFX_TEXT,
               0,0,0,0,1,1,1,anim);
    } else if(titleScreen[0]) {
      TxtLine title_text=txt_line_cut(TXT_COND_PANEL_TITLE,titleScreen,247,248,250,255,x-130);
      txt_draw_alpha(title_text,(x-title_text.w)*.5f,425,anim);
    }
    if(context[0]) {
      TxtLine ep=txt_line_cut(TXT_COND_PANEL_ITEM,context,220,222,228,255,x-130);
      txt_draw_alpha(ep,(x-ep.w)*.5f,645,anim);
    }
    TxtLine hint=txt_line(TXT_COND_PG_END,"Choose a source to play",170,174,182,255);
    txt_draw_alpha(hint,(x-hint.w)*.5f,706,anim);
    }
  }
  int ptr = is_open_f && anim > .5f && pointer_active();
  if (ptr) pointer_target(0,0,x,NV_SCREEN_H,NULL,pointerSheetOutside,0,0);
  // The list is the main view. The addons stay visible above the sources.
  for(int i=0;i<2;i++) {
    GfxRect button=i ? (GfxRect){x+SHEET_W-220,52,180,50}
                    : (GfxRect){x+SHEET_W-290,52,58,50};
    int sel=!filtersOpen && group2==-1 && focus==i;
    float f=reveal_focus(&topFocus[i],sel,now);
    if(ptr && !filtersOpen)
      pointer_target(button.x,button.y,button.w,button.h,pointerSheetButton,NULL,i,0);
    gfx_color(button,.3f,.075f,.079f,.092f,anim);
    focusSource(button,.3f,anim*f);
    if(i) {
      TxtLine l=txt_line(TXT_COND_PG_END,"Reload",224,224,224,255);
      txt_draw_ink(TXT_COND_PG_END,"Reload",0,224,settings_ink_focus(),f,button.x+(button.w-l.w)*.5f,66,anim);
    } else {
      float color=anim_mix(224.0f,(float)settings_ink_focus(),f)/255.0f;
      for(int j=0;j<3;j++)
        gfx_color((GfxRect){button.x+15,button.y+13+j*12,28,2},.5f,color,color,color,anim);
      gfx_color((GfxRect){button.x+23,button.y+9,7,7},.5f,color,color,color,anim);
      gfx_color((GfxRect){button.x+33,button.y+21,7,7},.5f,color,color,color,anim);
      gfx_color((GfxRect){button.x+20,button.y+33,7,7},.5f,color,color,color,anim);
    }
  }
  float stripF=reveal_focus(&stripFocus,group2==0&&!filtersOpen,now);
  if(stripF>0.0f) {
    float gx=x+40-offsetAddon;
    for(int i=0;i<filter;i++) gx+=widthAddon(i)+12.0f;
    if(gx>x+30 && gx<x+SHEET_W-40)
      button_light((GfxRect){gx,184,widthAddon(filter),50},.55f,anim*stripF);
  }
  gfx_crop(x+40,182,SHEET_W-80,62);
  float tx=x+40-offsetAddon;
  for(int i=0;i<nProviders;i++) {
    float w=widthAddon(i);int sel=i==filter;
    if(tx+w<x+40 || tx>x+SHEET_W-40) {tx+=w+12;continue;}
    // How much it is chosen, and how much of that is the focus.
    float on=reveal_focus(&chipFocus[i%SHEET_FOCUS_N],sel,now), f=on*stripF;
    if(ptr && !filtersOpen) {
      float targetX=tx<x+40?x+40:tx;
      float targetEnd=tx+w>x+SHEET_W-40?x+SHEET_W-40:tx+w;
      pointer_target(targetX,184,targetEnd-targetX,50,NULL,pointerSheetFilter,i,0);
    }
    float cr,cg,cb; settings_accent(&cr,&cg,&cb);
    gfx_color((GfxRect){tx,184,w,50},.5f,
            .075f+.017f*on,.079f+.017f*on,.092f+.018f*on,anim);
    if(f>0.0f) gfx_color((GfxRect){tx,184,w,50},.5f,cr,cg,cb,anim*f);
    TxtLine l=txt_line_cut(TXT_COND_PG_END,providers[i],190,190,190,255,w-24);
    txt_draw_ink(TXT_COND_PG_END,providers[i],w-24,190,stripF>.5f?settings_ink_focus():245,
                 stripF>.5f?f:on,tx+(w-l.w)*.5f,198,anim);
    if(on>f) gfx_color((GfxRect){tx+16,238,w-32,2},1,cr,cg,cb,anim*(on-f));
    tx+=w+12;
  }
  gfx_no_crop();
  gfx_crop(x+36,SHEET_TOP,SHEET_W-72,NV_SCREEN_H-SHEET_TOP-32);
  buildVisible();
  int nf=nFiltered();
  // THE SOURCE AUTOMATIC WOULD CHOOSE, marked. It's the answer to "if I choose
  // nothing, what plays?" — which until now the sheet didn't give: the person
  // saw thirty lines and the owner's score (MP4 4K DV first) decided silently.
  // The order is the same as stream_first_good: the remembered one goes first
  // when it exists; otherwise, the highest score. Owner's request, 16/09.
  //
  // Computed ONCE per frame, outside the loop: stream_auto walks the whole
  // list, and calling it per line would be n^2 every frame.
  //
  // 1.6.22: it is the score's pick ("Best for this TV"), first in the list; the
  // remembered source keeps its own "Last used" mark.
  int auto_f = bestVis;
  for(int row=0;row<nf;row++) {
    float y=SHEET_TOP+visY[row]-scroll;
    if(visCab[row]>=0 && y>SHEET_TOP-SHEET_CAB && y-SHEET_CAB<NV_SCREEN_H-32) {
      static const char *names[5]={"Best for this TV","4K","1080p","720p","Other"};
      int g=visCab[row], count=0;
      char cab[96];
      for(int k=row;k<nf && (k==row || visCab[k]<0);k++) count++;
      if(g) {
        snprintf(cab,sizeof cab,"%s  ·  %d",i18n(names[g]),count);
        txt_draw_alpha(txt_line(TXT_COND_PG_END,cab,176,181,190,255),x+46,y-SHEET_CAB+14,anim);
      } else {
        // The best one's header in the accent ink, with a check: it is the
        // answer to "which one should I pick?".
        float ar,ag,ab; settings_accent(&ar,&ag,&ab);
        TxtLine l=txt_line(TXT_COND_PG_END,names[0],(int)(ar*255),(int)(ag*255),(int)(ab*255),255);
        gfx_color((GfxRect){x+46,y-SHEET_CAB+24,10,10},.5f,ar,ag,ab,anim);
        txt_draw_alpha(l,x+66,y-SHEET_CAB+14,anim);
        txt_draw_alpha(txt_line_cut(TXT_COND_PG_END,aboutSource(filtered(row),filtered(row)),176,181,190,255,SHEET_W-160-l.w),
                       x+66+l.w+24,y-SHEET_CAB+14,anim);
      }
    }
    if(y+SHEET_LINE<SHEET_TOP || y>NV_SCREEN_H-32) continue;
    int i=filtered(row),sel=group2==3 && focus==row;
    // Cartao cheio e silencioso; o foco solido usa tinta calculada no accent.
    GfxRect r={x+40,y,SHEET_W-80,SHEET_LINE-14};
    if (ptr && !filtersOpen) {
      // Only what the list's clipping lets show.
      float t = y < SHEET_TOP ? SHEET_TOP : y;
      float b = y + r.h > NV_SCREEN_H - 32 ? NV_SCREEN_H - 32 : y + r.h;
      if (b > t) pointer_target(r.x, t, r.w, b - t, pointerSheetLine, NULL, row, 0);
    }
    // The focused look comes in over the resting one, which leaves once covered.
    { float f=reveal_focus(&lineFocus[row%SHEET_FOCUS_N],sel,now);
      if(f<1.0f) drawSourceLine(i,0,auto_f,x,y,anim,now);
      if(f>0.0f) drawSourceLine(i,1,auto_f,x,y,anim*f,now); }
  }
  if(!nf) {
    if (addons_state()==ADD_FETCHING) {
      // Center of the list area, between the addons strip and the bottom edge.
      float cx=x+SHEET_W*.5f;
      float cy=(SHEET_TOP+NV_SCREEN_H-32.0f)*.5f;
      int phase=(int)(now/100u)%12;
      float ar,ag,ab; settings_accent(&ar,&ag,&ab);
      for(int j=0;j<12;j++) {
        float a=(j*6.2831853f)/12.0f;
        int dist=(j-phase+12)%12;
        float alpha=(.18f+.82f*(12-dist)/12.0f)*anim;
        gfx_color((GfxRect){cx+28*cosf(a)-5,cy+28*sinf(a)-5,10,10},.5f,
                ar,ag,ab,alpha);
      }
    } else {
    char phrase[400];
    const char *s=reasonEmpty(phrase,sizeof phrase);
    txt_block(TXT_COND_PG_END,s,196,199,204,x+56,SHEET_TOP+40,SHEET_W-112,28,anim,3);
    }
  }
  gfx_no_crop();
  if(filtersOpen) {
    // Layer over the list, inside the same column. Back returns to the sources.
    gfx_color((GfxRect){x+14,162,SHEET_W-28,NV_SCREEN_H-184},.026f,
            .005f,.006f,.009f,.78f*anim);
    float ox=x+104, oy=280, ow=SHEET_W-208;
    float oh=video_can_force_sdr()?540:440;
    gfx_color((GfxRect){ox,oy,ow,oh},.055f,.073f,.078f,.087f,anim);
    if(ptr) pointer_target(x+14,162,SHEET_W-28,NV_SCREEN_H-184,
                          NULL,pointerSheetOutside,0,0);
    txt_draw_alpha(txt_line(TXT_COND_PANEL_ITEM,"Filters",244,245,248,255),
                      ox+36,oy+24,anim);
    static const char *aux[12]={"All","Torrent","Direct","All","4K","1080p","720p","480p",
                                "All","MP4 only","Cached","Dubbed"};
    for(int line=0;line<3;line++) {
      float yy=oy+(line==2?328:line?218:108);
      const char *rot=line==2?"Show":line?"Resolution":"Type";
      int nChips=line==2?4:line?5:3, groupLine=line==2?4:line?2:1;
      txt_draw_alpha(txt_line(TXT_COND_PG_END,rot,202,207,214,255),
                        ox+36,yy+13,anim);
      float ax=ox+224;
      for(int j=0;j<nChips;j++) {
        int ix=line==2?j+8:line?j+3:j;
        // Each chip says how many sources it would show (Nuvio-KE 1.1).
        int count=line==2?countWith(kindFilter,qualityFilter,j)
               :line?countWith(kindFilter,j,extraFilter)
               :countWith(j,qualityFilter,extraFilter);
        float w=line==2?140:line?110:142;
        int active=line==2?extraFilter==j:line?qualityFilter==j:kindFilter==j;
        int sel=group2==groupLine && filterAux==j;
        float f=reveal_focus(&auxFocus[line][j],sel,now);
        char rotChip[64];
        GfxRect chip={ax,yy,w,48};
        if(ptr) pointer_target(ax,yy,w,48,NULL,pointerSheetAux,ix,0);
        gfx_color(chip,.48f,active?.17f:.095f,active?.18f:.10f,
                     active?.20f:.115f,anim);
        focusSource(chip,.48f,anim*f);
        int c=active?246:count?194:120;
        snprintf(rotChip,sizeof rotChip,"%s %d",i18n(aux[ix]),count);
        TxtLine label=txt_line_cut(TXT_COND_PG_END,rotChip,c,c,c,255,w-16);
        txt_draw_ink(TXT_COND_PG_END,rotChip,w-16,c,settings_ink_focus(),f,ax+(w-label.w)*.5f,yy+12,anim);
        ax+=w+(line==1?9:12);
      }
    }
    if(video_can_force_sdr()) {
      GfxRect button={ox+36,oy+444,210,54};
      int sel=group2==-1;
      if(ptr) pointer_target(button.x,button.y,button.w,button.h,
                            pointerSheetNoHdr,NULL,0,0);
      float f=reveal_focus(&sdrFocus,sel,now);
      gfx_color(button,.4f,.095f,.10f,.115f,anim);
      focusSource(button,.4f,anim*f);
      TxtLine label=txt_line(TXT_COND_PG_END,"No HDR",230,230,230,255);
      txt_draw_ink(TXT_COND_PG_END,"No HDR",0,230,settings_ink_focus(),f,
                   button.x+(button.w-label.w)*.5f,button.y+14,anim);
      txt_draw_alpha(txt_line_cut(TXT_COND_PG_END,
        "For a black picture with audio: reopens the source without HDR or Dolby Vision.",
        175,181,189,255,ow-280),ox+260,oy+458,anim);
    }
  }
}
