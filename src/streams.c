#include "streams.h"
#include "lang.h"
#include "badges.h"
#include "source_badges.h"
#include <pthread.h>
#include "net.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "settings.h"   /* settings_quality: o teto de "Qualidade maxima" */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include <ctype.h>
#include <strings.h>
#include "addons.h"
#include "milestone.h"
#include "debrid.h"
#include "auto_source.h"
#include "video.h"
#include "buttons.h"
#include "pointer.h"
#include "tex_cache.h"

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
void stream_set_target(const char *id) {
  snprintf(targetRequest, sizeof targetRequest, "%s", id ? id : "");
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
void stream_sheet_context(const char *s) { snprintf(context, sizeof context, "%s", s ? s : ""); }
void stream_sheet_identity(const CatItem *item) {
  snprintf(titleScreen, sizeof titleScreen, "%s", item ? item->title_text : "");
  snprintf(logoScreen, sizeof logoScreen, "%s", item ? item->logo : "");
  snprintf(bgScreen, sizeof bgScreen, "%s", item ? item->backdrop : "");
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

Uint32 stream_age_ms(void) {
  return receivedEm ? SDL_GetTicks() - receivedEm : 0xFFFFFFFFu;
}

void stream_set_list(const Stream *l, int count) {
  int i, k = 0;
  receivedEm = SDL_GetTicks();
  Stream *new2 = l && count > 0 ? malloc(sizeof(Stream) * (size_t)count) : NULL;
  if (l && count > 0 && !new2) return;
  // A torrent without url only stays if there's debrid to resolve it; otherwise
  // it would be a line that never plays (the web's shouldListStream).
  for (i = 0; i < count && new2; i++)
    if (l[i].url[0] || debrid_active()) new2[k++] = l[i];
  if (new2 && count - k) printf("[source] %d torrents without debrid discarded\n", count - k);
  discardedNoDebrid = new2 ? count - k : 0;
  pthread_mutex_lock(&seeLock);
  free(list); list = new2; n = new2 ? k : 0; current = -1;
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

// Score of the owner's rule, strongest to weakest:
// MP4 4K Dolby Vision  >  4K Dolby Vision (any container) >  4K  >  Dolby
// Vision  >  resolution  >  arrival order
//
// Summing weights instead of comparing field by field keeps the rule in one
// place and
// readable: changing the preference is touching a number, not rewriting a chain
// of ifs where the order of comparisons becomes the hidden rule.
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

static long points(const Stream *s) {
  long p = 0;
  // DOLBY VISION ONLY SCORES IN MP4 — and this is measurement, not theory.
  //
  // Marked on the owner's device (LG C9, webOS 4.10) playing an MKV the addon
  // announced as DV:
  // pipeline hdr: HDR10 (source DV=1) THE TV DOWNGRADED to HDR10. It's the
  // behaviour already reported for Matroska — webOS triggers native DV on MP4
  // and falls to HDR10 on MKV — now confirmed here instead of cited.
  //
  // What that means in practice: on profile 5 the base layer is NOT HDR10
  // compatible (it's IPT-PQ), so decoding it as HDR10 produces exactly the
  // washed-out colors the owner reported. Preferring the DV version in MKV was
  // choosing, on purpose, the file that looks WORSE on this TV.
  //
  // There's no way to fix decoding through the URI path: Kodi only solves it by
  // discarding the enhancement layer and rewriting the RPU, which requires
  // demuxing and feeding the pipeline by buffer — another project, already
  // recorded in video.c. What IS within reach is to stop rewarding the source
  // that doesn't work.
  if (s->mp4 && s->height_px >= 2160 && s->dolbyVision) p += 100000;
  if (s->height_px >= 2160)                             p +=  20000;
  if (s->mp4 && s->dolbyVision)                      p +=  10000;
  // MP4 FIRST WITHIN THE SAME RESOLUTION TIER, owner's request (19/09):
  // on LG MP4 is the container that really plays Dolby Vision and stutters
  // least in the pipeline; between an MP4 and an MKV of the same height, the
  // MP4. It stays BELOW the 4K tier (20000) on purpose: a 1080p MP4 doesn't
  // jump ahead of a 4K MKV — trading resolution for container is another
  // decision.
  // Doesn't apply on Tizen: there AVPlay reads MKV without that downgrade.
#ifndef __EMSCRIPTEN__
  if (s->mp4)                                        p +=   5000;
#endif
  if (s->dolbyAtmos)                                 p +=   2000;
  p += s->height_px;
  // ABOVE THE CEILING goes to the end of the queue, not out of it: the ceiling
  // is a preference, not a filter. A list with only 4K and a 1080p ceiling must
  // keep playing — in 4K, with a log line saying why.
  if (!fitsNoCeiling(s)) p -= 1000000;
  // UNCACHED ON DEBRID goes after the cached ones, and also doesn't leave
  // the queue: automatic prefers what PLAYS NOW. Log 1163 (1.3.12,
  // AIOStreams+TorBox): verification accepted "⏳ FHD", the AIOStreams link
  // tells TorBox to download and returns an 8 s notice clip — which
  // verification can't tell apart from a movie. With the addon's own mark, the
  // cached one in the same list comes first. Smaller than the ceiling
  // (1000000):
  // a cached one above the ceiling still loses to an uncached one within it, as
  // it already lost to any source within it.
  if (s->outsideCache) p -= 500000;
  return p;
}

// THE SCORES OF THE WHOLE LIST, with the well-seeded guard (auto_source.c):
// a much worse-seeded source of the same quality does not win on MP4/DV alone.
// Same groups as the sheet (4K/1080p/720p/other), and a source above the cap
// or not cached is only compared with its own kind. Caller holds what it needs
// of the list steady (as before: points() read it unlocked in stream_auto).
static void pointsDaList(long *pts, int total) {
  int *grp = malloc(sizeof *grp * (size_t)(total > 0 ? total : 1));
  int *no = malloc(sizeof *no * (size_t)(total > 0 ? total : 1));
  int q;
  for (q = 0; q < total; q++) pts[q] = points(&list[q]);
  if (!grp || !no) { free(grp); free(no); return; }
  for (q = 0; q < total; q++) {
    const Stream *s = &list[q];
    int track = s->height_px >= 2160 ? 0 : s->height_px >= 1080 ? 1 : s->height_px >= 720 ? 2 : 3;
    no[q] = s->seeders;
    grp[q] = s->hasSeeders ? track * 4 + (!fitsNoCeiling(s)) * 2 + (s->outsideCache ? 1 : 0) : -1;
  }
  auto_source_seeds(total, grp, no, pts);
  free(grp); free(no);
}

long stream_points(const Stream *s) { return s ? points(s) : 0; }
int  stream_fits_no_ceiling(const Stream *s) { return s ? fitsNoCeiling(s) : 1; }

// A notice address and not content. These two were MEASURED on the device:
// AIOStreams sends to slate.m3u8/slate.mp4 ("This playback link couldn't be
// verified") when the link expired, and Debridio to downloading.mp4 when the
// file isn't cached on Real-Debrid yet. Both are valid ~120s MP4s that PLAY
// NORMALLY — there's no error to detect, only the address.
static int addressOfNotice(const char *u) {
  return strstr(u, "downloading.mp4") || strstr(u, "/slate") ||
         strstr(u, "slate.mp4") || strstr(u, "slate.m3u8") ? 1 : 0;
}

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

// A lista pode ser trocada por stream_set_list enquanto uma candidata e
// conferida fora da trava. A geracao diz se o indice ainda e da mesma lista;
// sem ela, a url resolvida de um episodio ia parar na linha de mesmo numero
// do episodio seguinte.
typedef struct { unsigned gen; int aborted; } Check;

static int verifyOne(int i, Check *c) {
  char end_pos[900], url[4096], cab[512];
  int fileIdx, ok = 0;
  char infoHash[48];
  pthread_mutex_lock(&seeLock);
  // Copia do que precisa, sob a trava: fora dela `lista[]` pode ser trocada.
  // Lista trocada por baixo: a candidata nao existe mais, e nada adiante dela
  // vale ser conferido — parar aqui e o que nao toca uma URL a toa.
  if (listGen != c->gen || i >= n) {
    c->aborted = 1;
    pthread_mutex_unlock(&seeLock);
    return 0;
  }
  snprintf(url, sizeof url, "%s", list[i].url);
  snprintf(cab, sizeof cab, "%s", list[i].headers);
  snprintf(infoHash, sizeof infoHash, "%s", list[i].infoHash);
  fileIdx = list[i].fileIdx;
  pthread_mutex_unlock(&seeLock);

  if (!url[0] && infoHash[0]) {
    // Link recem-saido do unrestrict: nao precisa da segunda viagem abaixo.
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
  } else if (!net_url_final(url, 10, end_pos, sizeof end_pos)) {
    printf("[source] %d didn't resolve\n", i);
  } else if (addressOfNotice(end_pos)) {
    printf("[source] %d is a notice (%.60s)\n", i, end_pos);
  } else if (playlistEmpty(end_pos, cab)) {
    printf("[source] %d has an empty playlist (channel off the air)\n", i);
  } else ok = 1;
  return ok;
}

// auto_source_first nao sabe de lista trocada: depois de uma conferencia
// abortada, as candidatas seguintes "falham" sem tocar a rede.
static int verifyOrStop(int i, void *u) {
  Check *c = u;
  return c->aborted ? 0 : verifyOne(i, c);
}
// Candidata que nao serviu sai da fila DESTA lista: a proxima escolha (o
// reenvio de tryNextSourceVOD em app.c) nao a confere de novo — seria
// mais um arquivo no painel do debrid por uma fonte que ja se sabe ruim.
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
  // Ja resolvida (pelo automatico, ou por uma escolha anterior desta lista):
  // e a url pronta, sem ir a rede.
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
  Check c = { 0, 0 };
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
  pointsDaList(pts, total);
  for (q = 0; q < total; q++) {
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

// A PRIMEIRA FONTE DE CANAL QUE ESTA VIVA, conferida em paralelo e por
// PLAYLIST, nao por pipeline.
//
// MEDIDO na LG, canal da FrostView com seis candidatas mortas: o canal ia
// DIRETO para a primeira da lista e o watchdog de app.c dava 12 s a cada uma
// antes de passar para a proxima — 12, 24, 36, 48, 60 s no log, quase dois
// minutos ate tocar. E o prazo nao pode ser curto: 12 s e o que um canal VIVO
// leva para abrir num 4K pesado.
//
// O barato aqui e que uma fonte morta se denuncia em MEIO SEGUNDO: o proxy
// responde 200 com uma playlist de 98 bytes, cabecalho e nenhum segmento (ver
// playlistEmpty). Entao, em vez de esperar o pipeline falhar, pergunta-se a
// playlist — as candidatas em paralelo, e a primeira viva vai para o player.
//
// ORDEM DA LISTA, e nao pontuacao: para canal ao vivo o addon ja manda
// FHD/HD/SD ordenado, e essa ordem e o ranking dele. (O caminho de filme, em
// stream_first_good, continua por pontuacao.)
//
// NAO chama net_url_final: o link de canal nao passa por debrid nem por
// redirecionamento de expiracao, e aquela chamada custa outro pedido com
// timeout de 10 s. Aqui o unico pedido e o da propria playlist, com 5 s.
// 8 fios e nao 4: a conferencia inteira precisa caber numa rodada so, senao a
// segunda leva outro CHANNEL_DEADLINE_S. Sao pedidos de poucos KB.
#define CHANNEL_THREADS   8
// 3 s. MEDIDO na LG: canal vivo devolve a playlist em 0,5 s; o proxy que
// pendurou nao devolve em 5, 12 nem 30 (curl do proprio aparelho: `http=000`,
// zero byte). Esperar mais so adia o inevitavel — e este prazo entra INTEIRO no
// tempo que a pessoa fica olhando para a tela preta quando o canal esta fora.
#define CHANNEL_DEADLINE_S 3
static int channelNext, channelN;
// Classe de cada candidata: 0 = nao conferida ainda, 1 = VIVA (playlist com
// segmento), 2 = MORTA (respondeu sem segmento), 3 = MUDA (nao respondeu),
// 4 = INCERTA (respondeu com corpo grande que nao e playlist — ver threadChannel).
static unsigned char *channelClass;
static int classChosen;
// A FILA INTEIRA, e nao so a primeira. MEDIDO na C9 em 25/09 (HBO Mundi,
// FrostView, 7 fontes): a sonda deu 2 "mortas" (a 4K entre elas) e 5 mudas,
// escolheu a 1 e o watchdog seguia `channelSourceIdx + 1` — 1, 2, 3... e a 0,
// que era a UNICA que abria (11,8 s ate loadCompleted, escolhida a mao na
// folha), nunca entrava. Agora a sonda deixa a ordem de tentativa pronta e o
// watchdog anda por ela; a morta vai para o fim, mas vai.
#define CHANNEL_ORDER_MAX 64
static int channelOrder[CHANNEL_ORDER_MAX], channelOrderN;
static unsigned char channelOrderClass[CHANNEL_ORDER_MAX];
static unsigned channelOrderGen;
static int channelInformative;
static pthread_mutex_t channelLock = PTHREAD_MUTEX_INITIALIZER;

// Acima disto, resposta sem segmento e INCERTA, nao morta (ver threadChannel).
#define CHANNEL_DEAD_MAX_B 4096

// So o TIPO do corpo, para o log — nunca o conteudo: playlist de canal traz
// usuario e senha do provedor nas urls dos segmentos.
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
      // RECUSA NAO E MORTE, QUANDO O ADDON PEDIU CABECALHO.
      //
      // Este e o caminho do relato de 17/09: canal aparece no guia e some ao
      // abrir, com "nao foi possivel abrir a fonte". Medido contra o addon do
      // relator: o CDN responde 403 sem Referer/Origin/User-Agent e 200 com
      // eles. O corpo do 403 — 4,5 KB de HTML — chegava aqui, nao tinha
      // #EXTINF, e o canal virava classe 2 (MORTA). Todas mortas, nenhuma para
      // tocar, erro na tela.
      //
      // No alvo Samsung isto nao se resolve mandando o cabecalho daqui: a
      // requisicao sai por XHR e o navegador PROIBE definir Referer, Origin e
      // User-Agent — sao cabecalhos controlados pelo agente. Quem sabe manda-los
      // na TV e o AVPlay, que e nativo. Ou seja, esta sonda NAO E AUTORIDADE
      // sobre esta fonte: ela responde 403 para nos e 200 para o player.
      //
      // Entao, quando o addon DECLAROU cabecalhos e a resposta foi recusa, a
      // fonte entra como VIVA e quem decide e o player. Sem cabecalho
      // declarado, 403 continua valendo como morta — ali a sonda e o player
      // veem a mesma coisa.
      if (body_text && status >= 400 && list[my].headers[0]) {
        channelClass[my] = 1;
        printf("[source] %d answered HTTP %d, but the addon requires a header: the player decides\n",
               my, status);
        free(body_text);
        continue;
      }
    }
    if (!body_text) {
      // MUDA. MEDIDO na LG com o curl do proprio aparelho: estas URLs do proxy
      // do FrostView nao devolvem NADA — `http=000`, 12 s de espera, zero byte.
      // Nao e a rede da casa: outra URL do mesmo host responde 200 em 0,5 s.
      // Fonte que nao entrega a playlist em CHANNEL_DEADLINE_S tambem nao vai
      // entregar segmento ao pipeline, entao ela cai para ultimo recurso — mas
      // NAO e descartada, porque uma rede ruim de verdade se pareceria com isto.
      channelClass[my] = 3;
      printf("[source] %d mute: playlist didn't answer in %ds\n", my, CHANNEL_DEADLINE_S);
    } else if (strstr(body_text, "#EXTINF") || strstr(body_text, "#EXT-X-STREAM-INF")) {
      channelClass[my] = 1;
    } else if (n > CHANNEL_DEAD_MAX_B) {
      // GRANDE DEMAIS PARA SER A MORTA CONHECIDA. A morta medida e uma
      // playlist de 98 B, cabecalho e nada. Na C9 em 25/09 a 4K da HBO Mundi
      // devolveu 71751 B sem #EXTINF a sonda e TOCOU quando escolhida a mao
      // (relay que ainda estava aquecendo, ou formato que a sonda nao le).
      // Corpo grande sem marca de HLS nao prova nada: quem decide e o player.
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

  // PREFERENCIA POR CLASSE, e dentro da classe pela ORDEM DO ADDON — que para
  // canal ao vivo e o ranking dele (FHD/HD/SD). Viva ganha de muda; muda ganha
  // de nada. Morta nao e escolhida: ela JA respondeu sem segmento — mas fica
  // no fim da fila do watchdog (channelOrder), porque "morta" pela sonda ja
  // tocou pelo player.
  // Ordem de preferencia: viva dentro do teto, viva acima do teto, muda dentro
  // do teto, muda. O teto nunca tira a ultima fonte da mesa.
  // A mesma regra monta a FILA INTEIRA: viva, incerta, muda (cada uma dentro
  // do teto antes de acima dele), a morta por ultimo e, depois das conferidas,
  // as que ficaram fora da sonda na ordem do addon. A escolhida e a cabeca da
  // fila, se nao for morta.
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
  // A CLASSE DA ESCOLHIDA fica disponivel para quem chamou: uma fonte MUDA que
  // entrou por falta de opcao nao merece o mesmo prazo de uma viva. Ver
  // stream_channel_class_chosen e o watchdog em app.c.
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
  // Sem fila (lista que nao passou pela sonda, ou indice fora dela): a ordem
  // do addon, como sempre foi.
  return currentIdx + 1 < stream_n() ? currentIdx + 1 : -1;
}

int stream_channel_deadline_long(int idx) {
  int q;
  // Sonda que nao achou NENHUMA viva nao informou nada: todas mudas/incertas
  // e o que se ve quando o relay e lento (HBO Mundi, 25/09: curl 28 a 3 s em
  // todas, e a 4K abriu em 11,8 s). Ai o prazo curto so garantia a falha.
  if (!orderValid() || !channelInformative) return 1;
  for (q = 0; q < channelOrderN; q++)
    if (channelOrder[q] == idx) return channelOrderClass[q] == 1 || channelOrderClass[q] == 4;
  return 1;
}

int stream_auto(void) {
  if (!stream_n()) return -1;
  int best = -1, total = n;
  long bigger = 0, *pts = malloc(sizeof *pts * (size_t)total);
  if (!pts) return -1;
  pointsDaList(pts, total);
  for (int i = 1; i < total; i++) {
    if (autoDeleted(i)) continue;
    // `>` e nao `>=`: em empate fica o PRIMEIRO da lista, que e a ordem em que
    // o addon devolveu — e ele costuma saber algo que a pontuacao nao ve.
    if (best < 0 || pts[i] > bigger) { bigger = pts[i]; best = i; }
  }
  if (!autoDeleted(0) && (best < 0 || pts[0] > bigger))
    best = 0;
  free(pts);
  return best;
}


// Zonas do controle: ações, addons, tipo, resolução, resultados.
static int group2, filter, kindFilter, qualityFilter, extraFilter, filterAux;
static int filtersOpen;
static float offsetAddon, velAddon;
#define SOURCES_PROVIDERS_MAX 128
static char providers[SOURCES_PROVIDERS_MAX][96];
static int nProviders;

static const char *nameAddonSource(const Stream *s) {
  // O campo provider de uma fonte pode ser mais curto que o nome do addon
  // instalado (por exemplo, "AIOStreams" vs "AIOStreams | Idioma Original").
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
  // infoHash identifica a origem torrent inclusive após o debrid resolver a URL.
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
// Show: 0 all, 1 MP4 only (what plays Dolby Vision on LG, see points()),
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
  // Os filtros representam apenas os addons que responderam com fontes para
  // este titulo. Um addon instalado sem resultado continua em Configuracoes,
  // mas nao aparece aqui como uma aba vazia.
  if(filter>=nProviders) filter=0;
}
static float widthAddon(int i) {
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
    if (g == 0 || (g != last && (groups > 1 || best >= 0))) {
      visCab[k] = (signed char)g; y += SHEET_CAB;
    }
    last = g;
    visY[k] = y;
    y += SHEET_LINE;
  }
  altVis = y;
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

// O foco da fonte segue o mesmo botao primario do menu: fill accent limpo e
// halo macio atras do alvo, sem degradê, translucidez ou reflexo de vidro.
static void colorFocusSource(float *r, float *g, float *b) {
  settings_accent(r, g, b);
}

static void focusSource(GfxRect r, float radius, float alpha) {
  float sr, sg, sb;
  if (alpha <= 0.01f) return;
  colorFocusSource(&sr, &sg, &sb);
  // Retangulos de linha sao altos; metade da intensidade da pilula mantem a
  // luz visivel sem espalhar uma mancha por varios cartoes vizinhos.
  button_light(r, 0.55f, alpha);
  gfx_color(r, radius, sr, sg, sb, alpha);
}

// EQUALIZADOR DO "REPRODUZINDO AGORA". O player nativo nao expoe amplitude
// de audio por quadro, entao isto NAO finge ser medidor: e uma assinatura visual
// discreta de que a fonte esta ativa. O movimento usa so primitivas ja existentes
// e o relogio do desenho; sem alocacao, textura ou fio novo.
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
  is_open_f=1; choice=-1; focus=0; group2=3; filter=0;
  filtersOpen=0;
  offsetAddon=velAddon=0;
  kindFilter=0; qualityFilter=0; extraFilter=0; filterAux=0; reload=0;
  updateProviders();
  buildVisible();
  for(int k=0;current>=0 && k<nVis;k++) if(vis[k]==current) { focus=k; break; }
  scroll=0;velRol=0;
  // A CONTAGEM DA FOLHA NO LOG (#132). O log tinha "[addons] X: N fontes" e
  // "[addons] total N" de um lado e nada do que a folha mostrou do outro: um
  // relato de "so 1 fonte listada" nao tinha como dizer se a queda foi no
  // addon, no descarte de torrent sem debrid ou na folha.
  pthread_mutex_lock(&autoExclLock);
  excl = nAutoDeleted;
  pthread_mutex_unlock(&autoExclLock);
  printf("[source] sheet: %d of %d in the list (%d addon(s); %d torrent(s) without debrid "
         "discarded; %d already refused by auto, still in the sheet)\n",
         nFiltered(), n, nProviders - 1, discardedNoDebrid, excl);
  fflush(stdout);
}
int stream_sheet_is_open(void) { return is_open_f; }
int stream_sheet_n(void) { return nFiltered(); }
void stream_sheet_event(const SDL_Event *e) {
  if(!is_open_f || e->type!=SDL_KEYDOWN) return;
  SDL_Keycode k=e->key.keysym.sym;
  if(k==SDLK_ESCAPE || k==SDLK_AC_BACK || k==SDLK_BACKSPACE || k==SDLK_DELETE) {
    if(filtersOpen) { filtersOpen=0; group2=3; focus=0; }
    else is_open_f=0;
    return;
  }
  if(k==SDLK_r) {reload=1;return;}
  buildVisible();
  int nf=nFiltered();
  if(!filtersOpen) {
    if(k==SDLK_UP) {
      if(group2==3 && focus>0) focus--;
      else if(group2==3) group2=0;
      else { group2=-1; focus=0; }
    } else if(k==SDLK_DOWN) {
      if(group2==-1) group2=0;
      else if(group2==0) { group2=3; focus=0; }
      else if(focus<nf-1) focus++;
    } else if(group2==-1 && (k==SDLK_LEFT || k==SDLK_RIGHT)) {
      focus=k==SDLK_RIGHT?1:0;
    } else if(group2==0 && (k==SDLK_LEFT || k==SDLK_RIGHT)) {
      filter+=k==SDLK_RIGHT?1:-1;
      if(filter<0) filter=0;
      if(filter>=nProviders) filter=nProviders-1;
      focus=0;scroll=0;velRol=0;
    } else if(k==SDLK_RETURN || k==SDLK_KP_ENTER) {
      if(group2==-1 && focus==0) { filtersOpen=1; group2=1; filterAux=kindFilter; focus=0; }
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
      // A imagem volta (ou nao) na propria tela do player.
      if (video_can_force_sdr()) { video_force_sdr(); is_open_f=0; }
    }
    else if(group2==1) {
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
  (void)now;
  anim=anim_spring(anim,is_open_f?1:0,dt,NV_SPRING_SCREEN);
  updateProviders();
  // Mantém o addon selecionado dentro da faixa e permite chegar ao último.
  {
    float total=0,start=0;
    for(int i=0;i<nProviders;i++) total+=widthAddon(i)+(i?12.0f:0);
    for(int i=0;i<filter;i++) start+=widthAddon(i)+12.0f;
    float width=widthAddon(filter);
    float visible=SHEET_W-80.0f;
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
  float area=NV_SCREEN_H-SHEET_TOP-32;
  float max=altVis-area;
  float target=visY[focus]-(area-SHEET_LINE)*.5f;
  // The first row of a group brings its header into view with it.
  if(visCab[focus]>=0) target-=SHEET_CAB*.5f;
  if(target>max) target=max;
  if(target<0) target=0;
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
// PONTEIRO (#99): as mesmas variaveis das setas (grupo, foco, filtro). O
// provedor so troca no CLIQUE — trocar ao passar por cima mudaria a lista
// debaixo da mao. Clicar fora do painel fecha, como o Voltar.
static void pointerSheetButton(int i, int b) { (void)b; group2 = -1; focus = i; }
static void pointerSheetNoHdr(int i, int b) { (void)i; (void)b; group2=-1; focus=0; }
static void pointerSheetLine(int row, int b) { (void)b; group2 = 3; focus = row; }
static void pointerSheetFilter(int i, int b) {
  (void)b;
  if (i < 0 || i >= nProviders) return;
  filter = i; focus = 0; scroll = 0; group2 = 0;
}
static void pointerSheetAux(int i, int b) {
  (void)b;
  if(i<0 || i>11) return;
  group2=i<3?1:i<8?2:4;
  filterAux=i<3?i:i<8?i-3:i-8;
  if(i<3) kindFilter=i; else if(i<8) qualityFilter=i-3; else extraFilter=i-8;
  focus=0;scroll=0;velRol=0;
}
static void pointerSheetOutside(int a, int b) {
  (void)a; (void)b;
  if(filtersOpen) { filtersOpen=0; group2=3; focus=0; }
  else is_open_f=0;
}

void stream_sheet_draw(Uint32 now) {
  if(anim<.005f) return;
  const float x=NV_SCREEN_W-SHEET_W-36.0f;
  GfxRect screen={0,0,NV_SCREEN_W,NV_SCREEN_H};
  // Rota visual de tela inteira: a arte identifica o titulo, e o conteudo
  // legivel fica em uma coluna propria. A lista nao cobre mais o detalhe.
  gfx_color(screen,0,.025f,.027f,.033f,anim);
  if (bgScreen[0]) {
    GLuint art_img=tex_get_hero(bgScreen);
    if (art_img) {
      gfx_tex_aspect_current=tex_aspect(bgScreen);
      gfx_rect(screen,art_img,GFX_CARD,0,0,0,0,0,0,0,anim);
      gfx_tex_aspect_current=0;
    }
  }
  gfx_color(screen,0,.008f,.009f,.012f,.80f*anim);
  gfx_color((GfxRect){0,0,x-20,NV_SCREEN_H},0,.012f,.014f,.019f,.56f*anim);
  gfx_color((GfxRect){x+14,162,SHEET_W-28,NV_SCREEN_H-184},.026f,
          .047f,.051f,.060f,.95f*anim);
  txt_draw_alpha(txt_line(TXT_COND_PANEL_TITLE,"Sources",240,241,243,255),x+40,52,anim);
  { char total[40];
    snprintf(total,sizeof total,i18n("%d sources"),nFiltered());
    txt_draw_alpha(txt_line(TXT_COND_PG_END,total,165,170,180,255),x+203,67,anim); }
  {
    GLuint brand=logoScreen[0]?tex_get_larg_any(logoScreen,610):0;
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
  int ptr = is_open_f && anim > .5f && pointer_active();
  if (ptr) pointer_target(0,0,x,NV_SCREEN_H,NULL,pointerSheetOutside,0,0);
  // A lista é a vista principal. Os addons seguem visíveis acima das fontes.
  for(int i=0;i<2;i++) {
    GfxRect button=i ? (GfxRect){x+SHEET_W-220,52,180,50}
                    : (GfxRect){x+SHEET_W-290,52,58,50};
    int sel=!filtersOpen && group2==-1 && focus==i;
    if(ptr && !filtersOpen)
      pointer_target(button.x,button.y,button.w,button.h,pointerSheetButton,NULL,i,0);
    if(sel) focusSource(button,.3f,anim);
    else gfx_color(button,.3f,.075f,.079f,.092f,anim);
    int c=sel?settings_ink_focus():224;
    if(i) {
      TxtLine l=txt_line(TXT_COND_PG_END,"Reload",c,c,c,255);
      txt_draw_alpha(l,button.x+(button.w-l.w)*.5f,66,anim);
    } else {
      float color=c/255.0f;
      for(int j=0;j<3;j++)
        gfx_color((GfxRect){button.x+15,button.y+13+j*12,28,2},.5f,color,color,color,anim);
      gfx_color((GfxRect){button.x+23,button.y+9,7,7},.5f,color,color,color,anim);
      gfx_color((GfxRect){button.x+33,button.y+21,7,7},.5f,color,color,color,anim);
      gfx_color((GfxRect){button.x+20,button.y+33,7,7},.5f,color,color,color,anim);
    }
  }
  if(!filtersOpen && group2==0) {
    float gx=x+40-offsetAddon;
    for(int i=0;i<filter;i++) gx+=widthAddon(i)+12.0f;
    if(gx>x+30 && gx<x+SHEET_W-40)
      button_light((GfxRect){gx,184,widthAddon(filter),50},.55f,anim);
  }
  gfx_crop(x+40,182,SHEET_W-80,62);
  float tx=x+40-offsetAddon;
  for(int i=0;i<nProviders;i++) {
    float w=widthAddon(i);int sel=i==filter;
    if(tx+w<x+40 || tx>x+SHEET_W-40) {tx+=w+12;continue;}
    int c=sel&&group2==0?settings_ink_focus():sel?245:190;
    if(ptr && !filtersOpen) {
      float targetX=tx<x+40?x+40:tx;
      float targetEnd=tx+w>x+SHEET_W-40?x+SHEET_W-40:tx+w;
      pointer_target(targetX,184,targetEnd-targetX,50,NULL,pointerSheetFilter,i,0);
    }
    if(sel && group2==0 && !filtersOpen) {
      float cr,cg,cb; settings_accent(&cr,&cg,&cb);
      gfx_color((GfxRect){tx,184,w,50},.5f,cr,cg,cb,anim);
    } else gfx_color((GfxRect){tx,184,w,50},.5f,
                   sel?.092f:.075f,sel?.096f:.079f,sel?.110f:.092f,anim);
    TxtLine l=txt_line_cut(TXT_COND_PG_END,providers[i],c,c,c,255,w-24);
    txt_draw_alpha(l,tx+(w-l.w)*.5f,198,anim);
    if(sel && group2!=0) {
      float cr,cg,cb; settings_accent(&cr,&cg,&cb);
      gfx_color((GfxRect){tx+16,238,w-32,2},1,cr,cg,cb,anim);
    }
    tx+=w+12;
  }
  gfx_no_crop();
  gfx_crop(x+36,SHEET_TOP,SHEET_W-72,NV_SCREEN_H-SHEET_TOP-32);
  buildVisible();
  int nf=nFiltered();
  // A FONTE QUE O AUTOMATICO ESCOLHERIA, marcada. E a resposta a "se eu nao
  // escolher nada, o que toca?" — que ate aqui a folha nao dava: a pessoa via
  // trinta linhas e a pontuacao do dono (MP4 4K DV primeiro) decidia em
  // silencio. A ordem e a mesma de stream_first_good: a lembrada vai na
  // frente quando existe; senao, a de maior pontuacao. Pedido do dono, 16/09.
  //
  // Calculado UMA vez por quadro, fora do laco: stream_auto percorre a
  // lista inteira, e chama-lo por linha seria n^2 a cada quadro.
  //
  // 1.6.22: it is the score's pick ("Best for this TV"), first in the list;
  // the remembered source keeps its own "Last used" mark.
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
      }
    }
    if(y+SHEET_LINE<SHEET_TOP || y>NV_SCREEN_H-32) continue;
    int i=filtered(row),sel=group2==3 && focus==row;
    int colorTitle,colorProv,colorDesc;
    const Stream *s=&list[i];
    // Cartao cheio e silencioso; o foco solido usa tinta calculada no accent.
    GfxRect r={x+40,y,SHEET_W-80,SHEET_LINE-14};
    if (ptr && !filtersOpen) {
      // So o que o recorte da lista deixa ver.
      float t = y < SHEET_TOP ? SHEET_TOP : y;
      float b = y + r.h > NV_SCREEN_H - 32 ? NV_SCREEN_H - 32 : y + r.h;
      if (b > t) pointer_target(r.x, t, r.w, b - t, pointerSheetLine, NULL, row, 0);
    }
    if(sel) focusSource(r,.10f,anim);
    else gfx_color(r,.10f,.062f,.066f,.079f,.92f*anim);
    // O proprio material colorido identifica o foco; nao sobrepor outro ponto.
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
    // SDL_ttf nao interpreta controles; txt_block interpreta \n como quebra.
    for(char *p=name_str;*p;p++)if((unsigned char)*p<32)*p=' ';
    for(char *p=description;*p;p++)if((unsigned char)*p<32 && *p!='\n')*p=' ';
    txt_draw_alpha(txt_line_cut(TXT_COND_PANEL_ITEM,name_str,colorTitle,C8(colorTitle+1),C8(colorTitle+3),255,w),lx,y+16,anim);
    // A FONTE LEMBRADA, MARCADA. Sem a marca, quem abre a folha para conferir
    // continua procurando a propria fonte entre dezenas de linhas — que e a
    // queixa literal do issue #56 ("search through many links to find the same
    // source again"). Ancorada a DIREITA da mesma linha do provedor: e o unico
    // espaco vazio da linha, e alinhada a direita ela nao empurra nada.
    //
    // Nao aparece na que esta tocando: ali "Reproduzindo agora" ja ocupa a
    // linha e dizer as duas coisas seria ruido.
    //
    // A LINHA DO PROVEDOR PERDE A LARGURA DA MARCA, e por isso ela e desenhada
    // ANTES. Cortar as duas pela largura inteira faria um nome de addon longo
    // passar por baixo do texto da marca — e em portugues a marca e mais larga
    // que em ingles, entao o defeito apareceria so num dos dois idiomas.
    //
    // A MARCA E UMA PILULA na cor de realce com texto escuro — o mesmo
    // desenho do foco no resto do app desde 16/09 — e nao texto solto: a
    // tres metros, texto colorido de 20 px some no meio de quatro linhas de
    // texto; a pilula e a unica forma cheia da linha e o olho vai nela.
    //
    // NA LINHA SELECIONADA ELA INVERTE, como todo o resto da linha. O acento
    // e branco por padrao: pilula de acento sobre linha clara e uma pilula
    // invisivel com texto escuro solto — pior do que nao ter marca. Continua
    // CHEIA, so troca figura e fundo (fundo escuro, texto claro); um contorno
    // escuro traria de volta justamente o contorno que o dono tirou do app no
    // dia 16/09, e a 3 m um traco de 2 px perde para uma forma cheia.
    float wProv = w;
    if (i != current && i == preferred) {
      float ar, ag, ab;
      TxtLine m;
      GfxRect pil;
      const char *rot = (i == preferred && i == auto_f) ? "Last used · best for this TV"
                      : (i == preferred) ? "Last used"
                      : "Best for this TV";
      settings_accent(&ar, &ag, &ab);
      // Sobre linha clara a pilula veste a superficie de repouso da linha
      // (.135,.135,.14) com o texto claro das demais linhas nao selecionadas.
      if (sel) { ar = .135f; ag = .135f; ab = .14f; }
      m = txt_line(TXT_COND_MINI, rot, sel ? 234 : settings_ink_focus(), sel ? 236 : settings_ink_focus(), sel ? 242 : settings_ink_focus(), 255);
      pil = (GfxRect){ lx + w - (float)m.w - 24.0f, y + 44.0f, (float)m.w + 24.0f, (float)m.h + 10.0f };
      gfx_color(pil, NV_RADIUS_PILL, ar, ag, ab, anim);
      txt_draw_alpha(m, pil.x + 12.0f, pil.y + 5.0f, anim);
      // 40 px E NAO 24 DE FOLGA. Com 24 o nome de um addon longo era cortado a
      // 23 px da pilula — dois blocos de texto encostados que o olho le como
      // um so. Relato do dono (16/09): "deixa a badge menos colado no texto".
      wProv = w - pil.w - 40.0f;
      if (wProv < 120.0f) wProv = 120.0f;
    }
    // A fonte ativa ganha um respiro para o equalizador. O rotulo continua
    // sendo texto, entao a traducao de "Reproduzindo agora" permanece na
    // camada de idioma e nao vira uma badge diferente em cada tela.
    if (i == current) wProv -= SHEET_AUDIO_W + 14.0f;
    if (wProv < 120.0f) wProv = 120.0f;
    txt_draw_alpha(txt_line_cut(TXT_COND_PG_END,i==current?"Now playing":subtitle,colorProv,C8(colorProv+3),C8(colorProv+10),255,wProv),lx,y+46,anim);
    if (i == current)
      drawAudioBars(lx + w - SHEET_AUDIO_W, y + 40.0f, anim, sel, now);
    // Duas linhas mantêm container e badges dentro do cartão na TV.
    txt_block(TXT_COND_PG_END,description,colorDesc,C8(colorDesc+3),C8(colorDesc+8),lx,y+86,w,22,anim,2);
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
    // MP4 EM DESTAQUE: pilula cheia na cor de acento, porque na LG e o
    // container que vale escolher (ver points()). Over the light focused row
    // it wears the resting surface, like the "Sua escolha anterior" mark.
    { float ar, ag, ab;
      int ehMp4 = !strcmp(cont, "MP4"), ink;
      TxtLine m;
      GfxRect pil;
      if (ehMp4) { settings_accent(&ar, &ag, &ab); ink = settings_ink_focus();
                   if (sel) { ar = .135f; ag = .135f; ab = .14f; ink = 236; } }
      else { ar = .227f; ag = .259f; ab = .322f; ink = 236; }
      m = txt_line(TXT_COND_MINI, cont, ink, ink, ink, 255);
      pil = (GfxRect){ lx, metaY, (float)m.w + 26.0f, SOURCE_BADGE_H };
      gfx_color(pil, NV_RADIUS_PILL, ar, ag, ab, anim);
      txt_draw_alpha(m, pil.x + 13.0f, pil.y + (SOURCE_BADGE_H - (float)m.h) * 0.5f, anim);
      mx = lx + pil.w + 8.0f; }
    ni = source_badges_info(s, info, 2);
    for (int k = 0; k < ni; k++) wInfo += source_badge_width(&info[k]) + (k ? 8.0f : 0.0f);
    if (ni) source_badges_draw(info, ni, lx + w - wInfo, metaY, wInfo + 1.0f, anim);
    ns = source_badges(s, 0, badges, SOURCE_BADGE_MAX);
    source_badges_draw(badges, ns, mx, metaY, w - (mx - lx) - (ni ? wInfo + 16.0f : 0.0f), anim);
    ns = source_badges(s, 1, badges, SOURCE_BADGE_MAX);
    if (ns) source_badges_draw(badges, ns, lx, metaY + SOURCE_BADGE_H + 8.0f, w, anim);
  }
  if(!nf) {
    if (addons_state()==ADD_FETCHING) {
      // Centro da area da lista, entre a faixa dos addons e a borda inferior.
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
    // A FOLHA VAZIA DIZ A CAUSA (B6/#107, D5). So quando a lista esta vazia
    // de verdade (n == 0): lista cheia com filtro de provedor que nao casa
    // nada fica na frase generica, porque ali a causa e o filtro na tela.
    // Ordem: torrent descartado por falta de debrid primeiro (se havia fonte,
    // "os addons nao tem" seria falso), depois o resumo da consulta.
    char cause[160], phrase[320];
    const char *s=n ? (filter && !kindFilter && !qualityFilter && !extraFilter
                       ? i18n("This add-on returned no sources for this title.")
                       : i18n("No source matches the filters."))
                    : "No direct source available. Use Reload to try again.";
    if (n==0) {
      int has = 0;
      if (discardedNoDebrid > 0) {
        snprintf(cause,sizeof cause,i18n("%d sources need a debrid account, and none is connected"),discardedNoDebrid);
        has = 1;
      } else has = addons_reason_empty(cause,sizeof cause);
      if (has) { snprintf(phrase,sizeof phrase,"%s. %s",cause,i18n("Use Reload to try again.")); s=phrase; }
    }
    txt_block(TXT_COND_PG_END,s,196,199,204,x+56,SHEET_TOP+40,SHEET_W-112,28,anim,3);
    }
  }
  gfx_no_crop();
  if(filtersOpen) {
    // Camada sobre a lista, dentro da mesma coluna. Voltar retorna às fontes.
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
        char rotChip[64];
        GfxRect chip={ax,yy,w,48};
        if(ptr) pointer_target(ax,yy,w,48,NULL,pointerSheetAux,ix,0);
        if(sel) focusSource(chip,.48f,anim);
        else gfx_color(chip,.48f,active?.17f:.095f,active?.18f:.10f,
                     active?.20f:.115f,anim);
        int c=sel?settings_ink_focus():active?246:count?194:120;
        snprintf(rotChip,sizeof rotChip,"%s %d",i18n(aux[ix]),count);
        TxtLine label=txt_line_cut(TXT_COND_PG_END,rotChip,c,c,c,255,w-16);
        txt_draw_alpha(label,ax+(w-label.w)*.5f,yy+12,anim);
        ax+=w+(line==1?9:12);
      }
    }
    if(video_can_force_sdr()) {
      GfxRect button={ox+36,oy+444,210,54};
      int sel=group2==-1;
      if(ptr) pointer_target(button.x,button.y,button.w,button.h,
                            pointerSheetNoHdr,NULL,0,0);
      if(sel) focusSource(button,.4f,anim);
      else gfx_color(button,.4f,.095f,.10f,.115f,anim);
      int c=sel?settings_ink_focus():230;
      TxtLine label=txt_line(TXT_COND_PG_END,"No HDR",c,c,c,255);
      txt_draw_alpha(label,button.x+(button.w-label.w)*.5f,button.y+14,anim);
      txt_draw_alpha(txt_line_cut(TXT_COND_PG_END,
        "For a black picture with audio: reopens the source without HDR or Dolby Vision.",
        175,181,189,255,ow-280),ox+260,oy+458,anim);
    }
  }
}
