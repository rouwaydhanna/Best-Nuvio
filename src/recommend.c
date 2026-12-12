// Recommendations between friends — see the long note in recommend.h for why
// the service is our own and why "realtime" here is polling.
//
// WHAT THIS FILE KEEPS ON DISK, and why not just the id: `recomendacoes.txt`
// carries title, poster, who sent it and the phrase. The Social tab needs to
// draw on the FIRST frame of startup, before there is a catalog and before the
// network answers — exactly the reason saved.c stores title and poster
// instead of a list of bare ids (see the note in saved.h). The cursor and the
// ETag stay in `recomendacoes-cursor.txt`: without persisting the ETag, the
// first poll after each startup would download the whole list just to find out
// that nothing changed.
//
// WHAT IT DOESN'T KEEP: token. The identity is built on each cycle from
// trakt.c or from session.c and goes only in the request header.
#include "imdb_ep.h"
#include "recommend.h"
#include "data.h"
#include "net.h"
#include "js.h"
#include "trakt.h"
#include "session.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "anim.h"
#include "layout.h"
#include "lang.h"
#include "settings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// EMPTY IS THE DEFAULT, and not an oversight: tools/env.sh only emits
// -DNV_REC_URL when NUVIO_REC_URL exists in local.properties, and the owner
// publishes builds without it. See recommend_active().
#ifndef NV_REC_URL
#define NV_REC_URL ""
#endif

#define REC_FILE        "recomendacoes.txt"
#define REC_FILE_CURSOR "recomendacoes-cursor.txt"
#define REC_FILE_CARD "recomendacoes-cartao.txt"
// Who I am to the service: stable id and pairing code. Separate from the other
// two because it has another lifetime — the list and the cursor change on every
// cycle, this changes once in the account's life.
#define REC_FILE_ME     "recomendacoes-eu.txt"
// THE ANSWER ABOUT APPEARING TO OTHERS, in its OWN file and not in a column of
// `recomendacoes-eu.txt`. The two have the same lifetime, but not the same
// owner: `eu` is returned by the server and rewritten on every startup, this
// is a choice of the PERSON and only they write it. One more field in the
// server's file would be one line of code less and one more chance for their
// answer to be overwritten by a network response.
#define REC_FILE_APPEAR "recomendacoes-aparecer.txt"

#define REC_INTERVAL_MS  60000u   // polling with the app open
#define REC_WAIT_MS      2000u   // no identity yet: try again soon
#define REC_CONTACTS_MS  600000u   // the contact list changes slowly
#define REC_TIME_NET       12    // segundos por requisicao

// Opening card, with the same feel as update.c's.
// WIDE AND WITH THE SMALLER POSTER, and the measure came out of the first
// capture: with 1120 width and a 260 poster, the text column was left with 704px
// and "Um Sonho de Liberdade" (The Shawshank Redemption) came out cut to "Um
// Sonho de...". The title is the only piece of data the person needs to read
// from here — if it doesn't fit, the card is no use.
#define RC_W        1280.0f
#define RC_H         470.0f
#define RC_X        ((NV_SCREEN_W - RC_W) * 0.5f)
#define RC_Y        ((NV_SCREEN_H - RC_H) * 0.5f)
#define RC_PAD        56.0f
#define RC_POSTER_W  220.0f
#define RC_POSTER_H  330.0f
#define RC_OPEN_MS  280.0f
#define RC_CLOSE_MS 160.0f
// Disc for the sender's photo, on the card. 56 is the smallest where the
// INITIAL still reads at 3 m — the same calculation that PS_AV_MIN does in
// profile_picker.c, except that there the disc is the whole screen and here it
// shares the row with the name.
#define RC_AVATAR     56.0f
#define RC_AVATAR_GAP 18.0f

// REC_BADGE_H and REC_BADGE_GAP live in recommend.h: whoever draws needs them
// to position the row of badges.
// The yellow IMDb mark, in the same proportion as detail.c's badge (60x30)
// reduced to fit the panel's 568px column. The measures live in
// recommend.h — see the comment there.

// The ready-made templates. The FINAL TEXT goes through i18n at drawing time,
// like everything else; what travels to the server is the INDEX, not the
// phrase — that way the same recommendation arrives in Portuguese on one TV
// and in English on the other.
static const char *MODELS[REC_MODELS] = {
  "Watch this tonight",
  "Best of the year",
  "Trust me",
  "You are going to cry",
  "Can we watch it together?",
  "I finished it, your turn"
};

// --- ESTADO, TODO ATRAS DO MUTEX ---------------------------------------------
static SDL_mutex *mtx;
static SDL_Thread *thread;
static int threadOn, threadStop;

static RecItem    items[REC_MAX];
static int        nItems;
static RecContact contacts[REC_CONTACTS_MAX];
static int        nContacts;
static long long  cursor;
static char       etagRec[96];
static int        registered;
static char       myId[96];
static char       myCode[16];

// APPEARING TO OTHER PEOPLE. `aparecer` is one of the three REC_APARECER_*;
// `appearPending` is -1 when there is nothing to tell the server, or 0/1 to
// send. They are two fields and not one because "their answer" and "what is
// left to notify" have different lifetimes: the answer is final on disk the
// instant they press OK, the notice can take three network cycles.
static int appear;
static int appearPending = -1;

static RecSuggestion suggestions[REC_SUGGESTIONS_MAX];
static int         nSuggestions;
// One at a time, like `removeId` and for the same reason: it is always an OK
// on a screen that waits for the answer.
static char        sugAdd[96];
// Asks for the suggestions list out of schedule (when opening the Social tab).
// Otherwise it follows the contacts' clock — see REC_CONTACTS_MS.
static int         requestSuggestions;

// CONTACT REQUESTS. There are three and none is a queue: linking by code,
// removing someone and rescanning Trakt happen one at a time, triggered by an
// OK on a screen that waits for the answer. A vector here would be unused
// structure — the same calculation that the note on the send `fila` already
// makes.
static char vincCode[16];
static char vincName[64];
static int  vincState;
static char removeId[96];
static int  requestTrakt, traktState, traktFound;

// Send queue: ONE at a time, on purpose. The flow is "I pick friend, I pick
// phrase, I confirm" — there is no way for the owner to trigger two before
// seeing the first one's result, and a real queue would be unused structure.
static struct {
  char imdb[24], kind[8], title_text[160], poster[512], year[16];
  char to[96], text[72];
  int  model;
  int  rating;                  // hundredths, like CatItem's `nota`
  int  full;
} queue;
static int sendState;
// Ids to confirm as seen on the server. Fits an entire poll (the server
// returns at most 50 at a time).
static long long watchedQueue[REC_MAX];
static int       nWatchedQueue;

static int      requestNow;
static Uint32   nextMs, contactsMs;

// GENERATION, incremented by recommend_forget. A cycle that was already in
// the air when someone logged out would come back with the list of whoever left
// and WRITE it back to disk — erasing everything and seeing it reappear seconds
// later is the worst kind of defect, because whoever saw it can't reproduce it.
// The thread reads the generation before the request and throws the response
// away if it changed.
static unsigned gen;

// Opening card (only the main thread touches this).
static int   cardIsOpen, cardShown;
static float cardEntry;
static RecItem cardItem;
static char  request[24];
static int   hasRequest;

int recommend_active(void) { return NV_REC_URL[0] != 0; }
int recommend_is_open(void) { return cardIsOpen; }

const char *recommend_model(int i) {
  return (i >= 0 && i < REC_MODELS) ? MODELS[i] : NULL;
}

const char *recommend_asked_open(void) {
  if (!hasRequest) return NULL;
  hasRequest = 0;
  return request;
}

// --- FILE --------------------------------------------------------------------
//
// One line per recommendation, fields separated by TAB and the TITLE LAST —
// the same format and the same reason as saved.c: TAB because a movie title
// has ";" and "|" and never a tab, and the last field doesn't need a separator
// after it. A field that is missing on reading becomes empty and the line stays
// valid, so that a future version with more columns doesn't invalidate the file
// of whoever already uses the app.
//
// v1: id criado visto modelo tipo ano de ofName imdb poster texto | titulo
// v2: ... os mesmos, mais NOTA e DEAVATAR                          | titulo
//
// THE NEW COLUMNS GO BEFORE THE TITLE because the title is the only field that
// can contain anything and so it is read as "the rest of the line".
//
// WHAT DECIDES THE VERSION IS THE TAB COUNT OF THE LINE ITSELF, and not the
// header "# nuvio recomendacoes vN". There are 11 tabs in v1 and 13 in v2,
// always — an empty field still spends its separator, and noTab guarantees no
// VALUE contains a tab. By the header, a file truncated at the first line (or
// copied without it) would be read with the wrong offset and the title would
// become the rating; by the count, each line explains itself. The header is
// still written as v2, for whoever opens the file with their eyes.
#define REC_TABS_V1 11
#define REC_TABS_V2 13

static int accountTabs(const char *s) {
  int n = 0;
  for (; *s; s++) if (*s == '\t') n++;
  return n;
}

// Strips TAB and line breaks from what came from the network. The server
// already limits size and free text to a-z0-9, but the display NAME comes from
// Trakt and Supabase without this cleaning — a name with a tab would split the
// line in two.
static void noTab(char *s) {
  for (; *s; s++) if (*s == '\t' || *s == '\n' || *s == '\r') *s = ' ';
}

static char *field(char **p) {
  char *ini = *p, *t;
  if (!ini) return (char *)"";
  t = strchr(ini, '\t');
  if (t) { *t = 0; *p = t + 1; } else { *p = NULL; }
  return ini;
}

// Call with the mutex HELD.
static void write_out(void) {
  // 1400 AND NOT 1000 since v2: poster (512) + ofAvatar (256) + title (160) +
  // de (96) + ofName (64) + the rest already pass 1100 bytes on a full line, and
  // with the old cap the last line would come out cut in the middle of a URL.
  size_t cap = (size_t)REC_MAX * 1400u + 64u;
  char *buf = (char *)malloc(cap);
  size_t k = 0;
  int i;
  if (!buf) return;
  k += (size_t)snprintf(buf + k, cap - k, "# nuvio recomendacoes v2\n");
  for (i = 0; i < nItems && k + 1 < cap; i++)
    k += (size_t)snprintf(buf + k, cap - k,
                          "%lld\t%lld\t%d\t%d\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t"
                          "%d\t%s\t%s\n",
                          items[i].id, items[i].created, items[i].watched,
                          items[i].model, items[i].kind, items[i].year,
                          items[i].of, items[i].ofName, items[i].imdb,
                          items[i].poster, items[i].text,
                          items[i].rating, items[i].ofAvatar, items[i].title_text);
  data_write(REC_FILE, buf);
  free(buf);
}

// Call with the mutex HELD. The ETag goes along with the cursor because the two
// only make sense as a pair: an ETag stored with the wrong cursor asks for a
// 304 for a different question than the one that was asked.
static void writeCursor(void) {
  char s[160];
  snprintf(s, sizeof s, "%lld\t%s\n", cursor, etagRec);
  data_write(REC_FILE_CURSOR, s);
}

// Call with the mutex HELD.
static void writeMe(void) {
  char t[160];
  snprintf(t, sizeof t, "%s\t%s\n", myId, myCode);
  data_write(REC_FILE_ME, t);
}

// Call with the mutex HELD. `data_write` and not `data_write_light`: this is
// an answer from the PERSON and not re-obtainable data. Losing the poster list
// costs a download; losing a "no" costs asking again someone who had already
// answered — and a consent question that reappears teaches people to answer
// without reading.
static void writeAppear(void) {
  char s[32];
  snprintf(s, sizeof s, "%d\n", appear);
  data_write(REC_FILE_APPEAR, s);
}

void recommend_start(void) {
  char *b, *line, *next;
  if (!recommend_active()) return;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  nItems = 0;
  b = data_read(REC_FILE);
  for (line = b; line && *line && nItems < REC_MAX; line = next) {
    char *p, *end_pos = strchr(line, '\n');
    RecItem *r;
    int tabs;
    next = end_pos ? end_pos + 1 : NULL;
    if (end_pos) *end_pos = 0;
    if (line[0] == '#' || !line[0]) continue;
    // BEFORE field(), which swaps each TAB for a terminator.
    tabs = accountTabs(line);
    p = line;
    r = &items[nItems];
    memset(r, 0, sizeof *r);
    r->id     = atoll(field(&p));
    r->created = atoll(field(&p));
    r->watched  = atoi(field(&p));
    r->model = atoi(field(&p));
    snprintf(r->kind,   sizeof r->kind,   "%s", field(&p));
    snprintf(r->year,    sizeof r->year,    "%s", field(&p));
    snprintf(r->of,     sizeof r->of,     "%s", field(&p));
    snprintf(r->ofName, sizeof r->ofName, "%s", field(&p));
    snprintf(r->imdb,   sizeof r->imdb,   "%s", field(&p));
    snprintf(r->poster, sizeof r->poster, "%s", field(&p));
    snprintf(r->text,  sizeof r->text,  "%s", field(&p));
    // v1 DOESN'T HAVE THESE TWO, and it is not a corrupted file: it is the cache
    // written by the version installed today on the owner's TV. Without this
    // detour, his title would be read as the rating and the list would open with
    // four rows without a name.
    if (tabs >= REC_TABS_V2) {
      r->rating = atoi(field(&p));
      snprintf(r->ofAvatar, sizeof r->ofAvatar, "%s", field(&p));
    }
    snprintf(r->title_text, sizeof r->title_text, "%s", p ? p : "");
    if (r->id <= 0 || strncmp(r->imdb, "tt", 2)) continue;   // linha inutil
    nItems++;
  }
  free(b);
  b = data_read(REC_FILE_CURSOR);
  if (b) {
    char *p = b, *endLine = strchr(b, '\n');
    if (endLine) *endLine = 0;
    cursor = atoll(field(&p));
    snprintf(etagRec, sizeof etagRec, "%s", p ? p : "");
    free(b);
  }
  // THE CODE COMES FROM DISK BEFORE THE NETWORK. `registrado` stays 0 on
  // purpose: the cycle still calls /v1/eu (it is what updates the person's
  // `visto` on the server). What this block avoids is the friends screen opening
  // with the code field blank for a second or two every time the TV turns on.
  b = data_read(REC_FILE_ME);
  if (b) {
    char *p = b, *endLine = strchr(b, '\n');
    if (endLine) *endLine = 0;
    snprintf(myId, sizeof myId, "%s", field(&p));
    snprintf(myCode, sizeof myCode, "%s", p ? p : "");
    free(b);
  }
  // THE ANSWER ABOUT APPEARING COMES FROM DISK AND NOT FROM THE NETWORK, and that
  // is why it is read here and not in the first cycle: the Social tab can open in
  // the first second, and a "not asked" state for lack of a server answer would
  // show the consent screen again to someone who already answered.
  appear = REC_APPEAR_NOT_ASKED;
  b = data_read(REC_FILE_APPEAR);
  if (b) {
    int v = atoi(b);
    if (v == REC_APPEAR_NOT || v == REC_APPEAR_YES) appear = v;
    free(b);
  }
  printf("[recommend] %d in the local list, cursor %lld, appear %d\n",
         nItems, cursor, appear);
  fflush(stdout);
  SDL_UnlockMutex(mtx);
}

int recommend_n(void) {
  int n;
  if (!recommend_active() || !mtx) return 0;
  SDL_LockMutex(mtx); n = nItems; SDL_UnlockMutex(mtx);
  return n;
}

int recommend_n_new(void) {
  int i, n = 0;
  if (!recommend_active() || !mtx) return 0;
  SDL_LockMutex(mtx);
  for (i = 0; i < nItems; i++) if (!items[i].watched) n++;
  SDL_UnlockMutex(mtx);
  return n;
}

int recommend_item(int i, RecItem *out2) {
  int ok = 0;
  if (!recommend_active() || !mtx || !out2) return 0;
  SDL_LockMutex(mtx);
  if (i >= 0 && i < nItems) { *out2 = items[i]; ok = 1; }
  SDL_UnlockMutex(mtx);
  return ok;
}

int recommend_contacts(RecContact *out2, int max) {
  int i, n;
  if (!recommend_active() || !mtx || !out2 || max < 1) return 0;
  SDL_LockMutex(mtx);
  n = nContacts < max ? nContacts : max;
  for (i = 0; i < n; i++) out2[i] = contacts[i];
  SDL_UnlockMutex(mtx);
  return n;
}

int recommend_appear(void) {
  int v;
  // WITHOUT THE SERVICE THERE IS NO QUESTION. A package without NUVIO_REC_URL has
  // no Social tab, and returning "not asked" here would make the consent screen
  // exist in an app where it can't lead anywhere.
  if (!recommend_active() || !mtx) return REC_APPEAR_NOT;
  SDL_LockMutex(mtx); v = appear; SDL_UnlockMutex(mtx);
  return v;
}

void recommend_answer_appear(int yes) {
  if (!recommend_active()) return;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  appear = yes ? REC_APPEAR_YES : REC_APPEAR_NOT;
  appearPending = yes ? 1 : 0;
  writeAppear();
  SDL_UnlockMutex(mtx);
  // ASKS FOR A CYCLE NOW because a "yes" only counts once the server knows, and
  // its visible effect (the suggestions) comes in the same cycle.
  recommend_request_now();
}

int recommend_n_suggestions(void) {
  int n;
  if (!recommend_active() || !mtx) return 0;
  SDL_LockMutex(mtx); n = nSuggestions; SDL_UnlockMutex(mtx);
  return n;
}

int recommend_suggestion(int i, RecSuggestion *out2) {
  int ok = 0;
  if (!recommend_active() || !mtx || !out2) return 0;
  SDL_LockMutex(mtx);
  if (i >= 0 && i < nSuggestions) { *out2 = suggestions[i]; ok = 1; }
  SDL_UnlockMutex(mtx);
  return ok;
}

int recommend_add_suggested(const char *id) {
  if (!recommend_active() || !id || !id[0]) return 0;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  if (sugAdd[0]) { SDL_UnlockMutex(mtx); return 0; }
  snprintf(sugAdd, sizeof sugAdd, "%s", id);
  // REMOVES FROM THE LOCAL LIST AT ONCE, as recommend_remove_contact does with
  // the removed contact and for the same reason: without this the name stays
  // suggested for up to 200 ms, which is plenty of time for a second OK to send
  // the same request.
  { int i, k = 0;
    for (i = 0; i < nSuggestions; i++)
      if (strcmp(suggestions[i].id, id)) suggestions[k++] = suggestions[i];
    nSuggestions = k; }
  SDL_UnlockMutex(mtx);
  recommend_request_now();
  return 1;
}

const char *recommend_my_code(void) {
  // STATIC AND COPIED, and not a pointer to `myCode`: the network thread
  // rewrites that vector when /v1/eu answers, and whoever draws would hold a
  // pointer to memory that changes underneath it. It is 16 bytes.
  static char copy[16];
  if (!recommend_active() || !mtx) return "";
  SDL_LockMutex(mtx);
  snprintf(copy, sizeof copy, "%s", myCode);
  SDL_UnlockMutex(mtx);
  return copy;
}

int recommend_link(const char *code) {
  char clean[16];
  size_t k = 0;
  if (!recommend_active() || !code) return 0;
  // THE CLEANING IS HERE, and not on the server: the TV's keyboard only delivers
  // a-z0-9, but a code dictated over the phone arrives with a space in the middle
  // and with the capital letter of someone who read it from a photo. Exactly six
  // characters or nothing — that way the 400 of "codigo invalido" (invalid code)
  // never leaves the device.
  for (; *code && k + 1 < sizeof clean; code++) {
    char c = *code;
    if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) clean[k++] = c;
  }
  clean[k] = 0;
  if (k != 6) return 0;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  if (vincCode[0] || vincState == REC_VINC_GOING) { SDL_UnlockMutex(mtx); return 0; }
  snprintf(vincCode, sizeof vincCode, "%s", clean);
  vincName[0] = 0;
  vincState = REC_VINC_GOING;
  SDL_UnlockMutex(mtx);
  recommend_request_now();
  return 1;
}

int recommend_link_state(void) {
  int e;
  if (!mtx) return REC_VINC_NOTHING;
  SDL_LockMutex(mtx); e = vincState; SDL_UnlockMutex(mtx);
  return e;
}

const char *recommend_link_name(void) {
  static char copy[64];
  if (!mtx) return "";
  SDL_LockMutex(mtx);
  snprintf(copy, sizeof copy, "%s", vincName);
  SDL_UnlockMutex(mtx);
  return copy;
}

void recommend_link_clear(void) {
  if (!mtx) return;
  SDL_LockMutex(mtx);
  if (vincState != REC_VINC_GOING) { vincState = REC_VINC_NOTHING; vincName[0] = 0; }
  SDL_UnlockMutex(mtx);
}

int recommend_search_trakt(void) {
  if (!recommend_active()) return 0;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  if (traktState == REC_TRAKT_GOING) { SDL_UnlockMutex(mtx); return 0; }
  requestTrakt = 1;
  traktState = REC_TRAKT_GOING;
  traktFound = 0;
  SDL_UnlockMutex(mtx);
  recommend_request_now();
  return 1;
}

int recommend_trakt_state(void) {
  int e;
  if (!mtx) return REC_TRAKT_NOTHING;
  SDL_LockMutex(mtx); e = traktState; SDL_UnlockMutex(mtx);
  return e;
}

int recommend_trakt_found(void) {
  int n;
  if (!mtx) return 0;
  SDL_LockMutex(mtx); n = traktFound; SDL_UnlockMutex(mtx);
  return n;
}

void recommend_trakt_clear(void) {
  if (!mtx) return;
  SDL_LockMutex(mtx);
  if (traktState != REC_TRAKT_GOING) traktState = REC_TRAKT_NOTHING;
  SDL_UnlockMutex(mtx);
}

int recommend_remove_contact(const char *id) {
  if (!recommend_active() || !id || !id[0]) return 0;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  if (removeId[0]) { SDL_UnlockMutex(mtx); return 0; }
  snprintf(removeId, sizeof removeId, "%s", id);
  // REMOVES FROM THE LOCAL LIST AT ONCE. The server's confirmation arrives on the
  // next cycle and the list is reread after it; without this the removed name
  // stays on screen for up to 200 ms, which is enough time for the person to
  // press OK again and send the same removal twice.
  { int i, k = 0;
    for (i = 0; i < nContacts; i++)
      if (strcmp(contacts[i].id, id)) contacts[k++] = contacts[i];
    nContacts = k; }
  SDL_UnlockMutex(mtx);
  recommend_request_now();
  return 1;
}

void recommend_mark_views(void) {
  int i, changed = 0;
  if (!recommend_active() || !mtx) return;
  SDL_LockMutex(mtx);
  for (i = 0; i < nItems; i++) {
    if (items[i].watched) continue;
    items[i].watched = 1;
    changed = 1;
    if (nWatchedQueue < REC_MAX) watchedQueue[nWatchedQueue++] = items[i].id;
  }
  if (changed) { write_out(); requestNow = 1; }
  SDL_UnlockMutex(mtx);
}

int recommend_send_state(void) {
  int e;
  if (!mtx) return REC_SEND_NOTHING;
  SDL_LockMutex(mtx); e = sendState; SDL_UnlockMutex(mtx);
  return e;
}

void recommend_send_clear(void) {
  if (!mtx) return;
  SDL_LockMutex(mtx);
  if (sendState != REC_SEND_GOING) sendState = REC_SEND_NOTHING;
  SDL_UnlockMutex(mtx);
}

void recommend_forget(void) {
  if (!mtx) { data_erase(REC_FILE); data_erase(REC_FILE_CURSOR);
              data_erase(REC_FILE_CARD); data_erase(REC_FILE_ME);
              data_erase(REC_FILE_APPEAR); return; }
  SDL_LockMutex(mtx);
  gen++;
  nItems = 0;
  nContacts = 0;
  nSuggestions = 0;
  sugAdd[0] = 0;
  requestSuggestions = 0;
  // THE ANSWER GOES BACK TO "NOT ASKED", and not to "no". Whoever logs in later
  // answered nothing, and inheriting the "no" of whoever left would hide the
  // question from someone who never saw it. Inheriting the "yes" would be worse
  // still. The server keeps the answer PER IDENTITY, so the one who left keeps
  // theirs, and the one who logs in has theirs reread at the first registration.
  appear = REC_APPEAR_NOT_ASKED;
  appearPending = -1;
  nWatchedQueue = 0;
  cursor = 0;
  etagRec[0] = 0;
  myId[0] = 0;
  myCode[0] = 0;
  registered = 0;
  queue.full = 0;
  sendState = REC_SEND_NOTHING;
  // THE CONTACT REQUESTS ALSO DIE HERE. A link-by-code in the air when someone
  // logs out would come back linking the WRONG person — the header's identity
  // is already that of the next account.
  vincCode[0] = 0; vincName[0] = 0; vincState = REC_VINC_NOTHING;
  removeId[0] = 0;
  requestTrakt = 0; traktState = REC_TRAKT_NOTHING; traktFound = 0;
  SDL_UnlockMutex(mtx);
  data_erase(REC_FILE);
  data_erase(REC_FILE_CURSOR);
  data_erase(REC_FILE_CARD);
  data_erase(REC_FILE_ME);
  data_erase(REC_FILE_APPEAR);
  cardIsOpen = 0;
  cardShown = 0;
}

// --- NETWORK -----------------------------------------------------------------
//
// Everything from here down runs ON THE THREAD, with one annotated exception.
// The mutex is taken only to read the identity and to publish the result —
// never during the request, otherwise the drawing would freeze for the length of
// the network time.

// Thread buffers. STATIC and not on the stack because the Supabase token is up
// to 3000 characters and a thread's stack on webOS is no place for that; only
// the network thread touches them, and there is only one.
static char threadAut[3200];
static char threadVia[32];
static char threadUrl[600];

// Builds the two headers that EVERY route of the service requires. Preference
// for Trakt when both exist: it is the only identity that already has a ready
// friends list (users/me/following), so it becomes contacts without the owner
// typing any code. 0 when there is no identity — and "there is none" is a
// normal state, not an error: the app may be in the first second of startup.
static int identity(const char **cab) {
  const char *tcab[4];
  char key2[160];
  if (trakt_active() && trakt_headers(tcab, threadAut, sizeof threadAut,
                                        key2, sizeof key2)) {
    snprintf(threadVia, sizeof threadVia, "X-Nuvio-Auth: trakt");
  } else if (session_token()[0]) {
    snprintf(threadAut, sizeof threadAut, "Authorization: Bearer %s", session_token());
    snprintf(threadVia, sizeof threadVia, "X-Nuvio-Auth: nuvio");
  } else {
    return 0;
  }
  cab[0] = threadAut;
  cab[1] = threadVia;
  cab[2] = NULL;
  return 1;
}

static void url(const char *path_str) {
  snprintf(threadUrl, sizeof threadUrl, "%s%s", NV_REC_URL, path_str);
}

// Escapes into a JSON string. Only what's necessary: quotes, backslash and the
// control characters. A complete generator would be more code than the whole
// app uses.
static void jsonEsc(char *dst, size_t size, const char *s) {
  size_t k = 0;
  if (!s) s = "";
  for (; *s && k + 7 < size; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"' || c == '\\') { dst[k++] = '\\'; dst[k++] = (char)c; }
    else if (c < 0x20)         { k += (size_t)snprintf(dst + k, size - k, "\\u%04x", c); }
    else                        dst[k++] = (char)c;
  }
  dst[k] = 0;
}

// POST /v1/eu. Creates the person on the first call from each TV and returns
// the stable id. Without it no other route has anyone to answer.
static int register_(const char **cab) {
  char *r;
  char id[96] = "", code[16] = "";
  int st = 0, desc = 0;
  url("/v1/eu");
  r = net_post_st(threadUrl, REC_TIME_NET, cab, "", &st);
  if (r && st >= 200 && st < 300) {
    // WHAT THE SERVER KEPT ABOUT APPEARING. It is the authority per IDENTITY,
    // and this device may be the second one of the same person.
    desc = (int)js_num(r, r + strlen(r), "descobrivel", 0.0) ? 1 : 0;
    js_text_root(r, "id", id, sizeof id);
    // THE CODE ALWAYS COMES IN THIS RESPONSE and the client ignored it. It was the
    // only place where it exists: there is no route to ask "what is my code?"
    // afterwards, because /v1/eu already is that.
    js_text_root(r, "codigo", code, sizeof code);
  }
  free(r);
  if (!id[0]) {
    printf("[recommend] /v1/eu didn't answer (HTTP %d)\n", st);
    fflush(stdout);
    return 0;
  }
  SDL_LockMutex(mtx);
  snprintf(myId, sizeof myId, "%s", id);
  if (code[0]) snprintf(myCode, sizeof myCode, "%s", code);
  registered = 1;
  writeMe();
  // ONE-WAY RECONCILIATION, and the direction matters.
  //
  // If this device never asked and the server already says 1, the person
  // answered YES on another TV: adopting that is the right answer, and it is the
  // only path through which `aparecer` becomes YES without someone pressing OK
  // here. The opposite does NOT hold: server at 0 with this device at "not
  // asked" stays "not asked", because 0 is also the state of someone who never
  // answered anything and adopting it as "no" would erase the question without
  // it having been asked.
  //
  // When this device HAS an answer and the server disagrees, the one here rules
  // — it is newer by construction: it was either given on this TV, or came from
  // an earlier /v1/eu.
  if (appear == REC_APPEAR_NOT_ASKED) {
    if (desc) { appear = REC_APPEAR_YES; writeAppear(); }
  } else if (desc != (appear == REC_APPEAR_YES)) {
    appearPending = (appear == REC_APPEAR_YES) ? 1 : 0;
  }
  SDL_UnlockMutex(mtx);
  printf("[recommend] registered as %s, code %s, discoverable %d\n",
         id, code[0] ? code : "?", desc);
  fflush(stdout);
  return 1;
}

// Builds `{"slugs":[...]}` with whoever the owner follows on Trakt, and returns
// how many went in. 0 when Trakt isn't linked or the list came back empty — and
// in that case `corpo` is left with a valid `{}`, because the two routes that
// use it accept a body without slugs (the suggestions one still has the
// friend-of-friend branch).
//
// THE LIST IS CACHED BY REC_CONTACTS_MS. It is now requested by TWO routes
// (suggestions and the manual Trakt link), and the Social tab asks for a cycle
// every time it opens: without the cache, opening and closing the panel three
// times would cost three downloads of `users/me/following` from Trakt, which has
// a request limit per application — not per device.
static char     threadSlugs[6000];
static int      threadSlugsN;
static Uint32   threadSlugsMs;
static int      threadSlugsHas;

static int bodySlugsTrakt(char *body_text, size_t size) {
  const char *tcab[4];
  char aut[3200], key2[160], *list;
  const char *p;
  size_t k;
  int n = 0;
  if (threadSlugsHas && (Sint32)(SDL_GetTicks() - threadSlugsMs) < 0) {
    snprintf(body_text, size, "%s", threadSlugs);
    return threadSlugsN;
  }
  snprintf(body_text, size, "{}");
  if (!trakt_active()) return 0;
  if (!trakt_headers(tcab, aut, sizeof aut, key2, sizeof key2)) return 0;
  list = net_download_with("https://api.trakt.tv/users/me/following", 10, tcab);
  if (!list) return 0;
  k = (size_t)snprintf(body_text, size, "{\"slugs\":[");
  p = strchr(list, '[');
  p = p ? p + 1 : NULL;
  while (p && *p && n < 200 && k + 80 < size) {
    const char *f, *u;
    char slug[96] = "";
    while (*p && (unsigned char)*p <= ' ') p++;
    if (*p != '{') break;
    f = js_end(p);
    u = strstr(p, "\"user\"");
    if (u && u < f) {
      const char *ui = strchr(u, '{');
      if (ui) js_text(ui, js_end(ui), "slug", slug, sizeof slug);
    }
    if (slug[0]) {
      char esc[128];
      jsonEsc(esc, sizeof esc, slug);
      k += (size_t)snprintf(body_text + k, size - k, "%s\"%s\"", n ? "," : "", esc);
      n++;
    }
    p = js_next(f);
  }
  free(list);
  snprintf(body_text + k, size - k, "]}");
  if (!n) { snprintf(body_text, size, "{}"); return 0; }
  snprintf(threadSlugs, sizeof threadSlugs, "%s", body_text);
  threadSlugsN = n;
  threadSlugsHas = 1;
  threadSlugsMs = SDL_GetTicks() + REC_CONTACTS_MS;
  return n;
}

// POST /v1/contatos/trakt with the slugs of whoever the owner follows.
//
// ONLY VIA THE "PROCURAR AMIGOS DO TRAKT" (Search Trakt friends) BUTTON, and no
// longer in the first cycle. See the long note in cycle().
static int linkTrakt(const char **cab) {
  char body_text[6000];
  int n = bodySlugsTrakt(body_text, sizeof body_text);
  if (!n) return 0;
  url("/v1/contatos/trakt");
  { int st = 0, linked = 0;
    char *r = net_post_st(threadUrl, REC_TIME_NET, cab, body_text, &st);
    // HOW MANY OF THEM ALREADY USE THE SERVICE, which is the only answer that
    // matters to the screen: "2 followed offered" is the client's work, "0
    // linked" is what the person needs to read to understand why the list is
    // still empty.
    if (r && st >= 200 && st < 300)
      linked = (int)js_num(r, r + strlen(r), "vinculados", 0.0);
    printf("[recommend] %d Trakt follows offered, %d linked (HTTP %d)\n",
           n, linked, st);
    fflush(stdout);
    free(r);
    return linked; }
}

static void readContacts(const char **cab) {
  char *r;
  const char *p;
  RecContact new_ones[REC_CONTACTS_MAX];
  int n = 0, st = 0;
  url("/v1/contatos");
  r = net_download_st(threadUrl, REC_TIME_NET, cab, &st);
  if (!r || st < 200 || st >= 300) { free(r); return; }
  p = js_array(r, NULL, "contatos");
  while (p && *p == '{' && n < REC_CONTACTS_MAX) {
    const char *f = js_end(p);
    memset(&new_ones[n], 0, sizeof new_ones[n]);
    js_text(p, f, "id",     new_ones[n].id,     sizeof new_ones[n].id);
    js_text(p, f, "nome",   new_ones[n].name_str,   sizeof new_ones[n].name_str);
    js_text(p, f, "avatar", new_ones[n].avatar, sizeof new_ones[n].avatar);
    js_text(p, f, "origem", new_ones[n].origin, sizeof new_ones[n].origin);
    noTab(new_ones[n].name_str);
    // A contact without a name is not a broken contact: whoever never filled in
    // the profile on Trakt shows up with just the slug, and the slug is what the
    // owner recognizes.
    if (!new_ones[n].name_str[0] && new_ones[n].id[0]) {
      const char *dp = strchr(new_ones[n].id, ':');
      snprintf(new_ones[n].name_str, sizeof new_ones[n].name_str, "%s", dp ? dp + 1 : new_ones[n].id);
    }
    if (new_ones[n].id[0]) n++;
    p = js_next(f);
  }
  free(r);
  SDL_LockMutex(mtx);
  memcpy(contacts, new_ones, sizeof(RecContact) * (size_t)n);
  nContacts = n;
  SDL_UnlockMutex(mtx);
}

// POST /v1/descobrivel. Only goes out when there is an answer to give:
// `appearPending` is -1 in the common case and the whole cycle costs one
// integer test.
//
// A FAILURE DOESN'T UNDO THE ANSWER ON DISK, and that is why the pending one IS
// only cleared with the server confirming. With the network down, the choice
// stays saved here and the notice goes out on the next cycle; the person isn't
// asked again and also doesn't end up with the screen saying "yes" while the
// server thinks "no".
static void sendAppear(const char **cab) {
  char body_text[48];
  char *r;
  int wants, st = 0;
  SDL_LockMutex(mtx);
  wants = appearPending;
  SDL_UnlockMutex(mtx);
  if (wants < 0) return;
  snprintf(body_text, sizeof body_text, "{\"descobrivel\":%d}", wants ? 1 : 0);
  url("/v1/descobrivel");
  r = net_post_st(threadUrl, REC_TIME_NET, cab, body_text, &st);
  printf("[recommend] appear=%d HTTP %d\n", wants, st);
  fflush(stdout);
  free(r);
  if (st >= 200 && st < 300) {
    SDL_LockMutex(mtx);
    // ONLY CLEARS IF NOBODY CHANGED THEIR MIND IN THE MEANTIME. The person may
    // have pressed the switch again while this request was in the air; clearing
    // blindly would lose the second answer, which is the one that counts.
    if (appearPending == wants) appearPending = -1;
    SDL_UnlockMutex(mtx);
  }
}

// POST /v1/sugestoes. The body carries the Trakt slugs (cached) and nothing
// else — the friend-of-friend branch is a server JOIN over the contacts table,
// which this device doesn't have and won't have.
static void readSuggestions(const char **cab) {
  char body_text[6000];
  char *r;
  const char *p;
  RecSuggestion new_ones[REC_SUGGESTIONS_MAX];
  unsigned ger;
  int n = 0, st = 0;
  SDL_LockMutex(mtx);
  ger = gen;
  SDL_UnlockMutex(mtx);
  bodySlugsTrakt(body_text, sizeof body_text);
  url("/v1/sugestoes");
  r = net_post_st(threadUrl, REC_TIME_NET, cab, body_text, &st);
  if (!r || st < 200 || st >= 300) { free(r); return; }
  p = js_array(r, NULL, "sugestoes");
  while (p && *p == '{' && n < REC_SUGGESTIONS_MAX) {
    const char *f = js_end(p);
    memset(&new_ones[n], 0, sizeof new_ones[n]);
    js_text(p, f, "id",      new_ones[n].id,      sizeof new_ones[n].id);
    js_text(p, f, "nome",    new_ones[n].name_str,    sizeof new_ones[n].name_str);
    js_text(p, f, "avatar",  new_ones[n].avatar,  sizeof new_ones[n].avatar);
    js_text(p, f, "origem",  new_ones[n].origin,  sizeof new_ones[n].origin);
    js_text(p, f, "viaNome", new_ones[n].viaName, sizeof new_ones[n].viaName);
    noTab(new_ones[n].name_str);
    noTab(new_ones[n].viaName);
    // Without a name, the slug. Same rule as readContacts: whoever never filled in
    // the profile on Trakt shows up with just the slug, and the slug is what is
    // recognized.
    if (!new_ones[n].name_str[0] && new_ones[n].id[0]) {
      const char *dp = strchr(new_ones[n].id, ':');
      snprintf(new_ones[n].name_str, sizeof new_ones[n].name_str, "%s", dp ? dp + 1 : new_ones[n].id);
    }
    if (new_ones[n].id[0]) n++;
    p = js_next(f);
  }
  free(r);
  SDL_LockMutex(mtx);
  // Logged out while this was in the air: another person's suggestion on the
  // screen of whoever just logged in would be the worst kind of leak of this
  // feature.
  if (ger == gen) {
    memcpy(suggestions, new_ones, sizeof(RecSuggestion) * (size_t)n);
    nSuggestions = n;
  }
  SDL_UnlockMutex(mtx);
}

// POST /v1/contatos/sugerido. Returns 1 when it linked — the caller rereads the
// contacts list afterwards.
static int addSuggested(const char **cab, const char *id) {
  char body_text[6200], slugs[6000], esc[120];
  char *r;
  int st = 0, ok;
  jsonEsc(esc, sizeof esc, id);
  // THE SLUGS GO ALONG because the server RECALCULATES the suggestions before
  // linking, and without them the Trakt branch doesn't exist in that
  // recalculation — someone followed on Trakt would be refused with a 403 at the
  // moment of adding, after having appeared on screen. The friend-of-friend
  // branch needs nothing.
  bodySlugsTrakt(slugs, sizeof slugs);
  { const char *inner = strchr(slugs, '[');
    if (inner) {
      const char *end_pos = strrchr(slugs, ']');
      size_t size = end_pos && end_pos > inner ? (size_t)(end_pos - inner + 1) : 0;
      snprintf(body_text, sizeof body_text, "{\"id\":\"%s\",\"slugs\":%.*s}",
               esc, (int)size, inner);
    } else {
      snprintf(body_text, sizeof body_text, "{\"id\":\"%s\"}", esc);
    } }
  url("/v1/contatos/sugerido");
  r = net_post_st(threadUrl, REC_TIME_NET, cab, body_text, &st);
  ok = r && st >= 200 && st < 300 && strstr(r, "\"ok\"") != NULL;
  printf("[recommend] add suggested HTTP %d%s\n", st, ok ? "" : " -- failed");
  fflush(stdout);
  free(r);
  return ok;
}

// Inserts `r` at the right position by DESCENDING id. Call with the mutex HELD.
//
// IT IS NOT "ALWAYS AT THE TOP", and the difference shows on the first read:
// the server returns the page in DESCENDING order (ORDER BY r.id DESC), so
// stacking each item at the top would deliver the page inverted — the oldest
// recommendation on top, which is exactly the row nobody wants to see first.
//
// A duplicate (same id) doesn't go in twice: the cursor avoids the common case,
// but an old disk cache with the cursor zeroed doesn't.
static int insert(const RecItem *r) {
  int i, k;
  for (i = 0; i < nItems; i++) if (items[i].id == r->id) return 0;
  for (k = 0; k < nItems && items[k].id > r->id; k++) { }
  // List full and the newcomer is older than all: it doesn't go in. The one that
  // drops off the bottom when it goes in is always the oldest, and not the last
  // read.
  if (k >= REC_MAX) return 0;
  if (nItems < REC_MAX) nItems++;
  if (k < nItems - 1)
    memmove(&items[k + 1], &items[k],
            sizeof(RecItem) * (size_t)(nItems - 1 - k));
  items[k] = *r;
  return 1;
}

// Reads ONE item from the JSON. Separate from readRecs because it is the only
// part the test can exercise without a network — see tests/recommend.c.
static void readItem(const char *p, const char *f, RecItem *r) {
  memset(r, 0, sizeof *r);
  r->id     = (long long)js_num(p, f, "id", 0.0);
  r->created = (long long)js_num(p, f, "criado", 0.0);
  r->model = (int)js_num(p, f, "modelo", 0.0);
  r->rating   = (int)js_num(p, f, "nota", 0.0);
  r->watched  = (int)js_num(p, f, "visto", 0.0);
  // OUT OF RANGE BECOMES 0 and not a badge with "25,5": the server already
  // refuses, but the disk cache may have come from a future version, and drawing
  // garbage is worse than not drawing.
  if (r->rating < 0 || r->rating > 100) r->rating = 0;
  js_text(p, f, "de",     r->of,     sizeof r->of);
  js_text(p, f, "deNome", r->ofName, sizeof r->ofName);
  js_text(p, f, "deAvatar", r->ofAvatar, sizeof r->ofAvatar);
  js_text(p, f, "imdb",   r->imdb,   sizeof r->imdb);
  js_text(p, f, "tipo",   r->kind,   sizeof r->kind);
  js_text(p, f, "titulo", r->title_text, sizeof r->title_text);
  js_text(p, f, "poster", r->poster, sizeof r->poster);
  js_text(p, f, "ano",    r->year,    sizeof r->year);
  js_text(p, f, "texto",  r->text,  sizeof r->text);
  noTab(r->ofName);
  noTab(r->ofAvatar);
  noTab(r->title_text);
  noTab(r->text);
  if (!r->kind[0]) snprintf(r->kind, sizeof r->kind, "movie");
  if (!r->ofName[0] && r->of[0]) {
    const char *dp = strchr(r->of, ':');
    snprintf(r->ofName, sizeof r->ofName, "%s", dp ? dp + 1 : r->of);
  }
}

// GET /v1/rec?desde=<cursor>, with If-None-Match. Returns 1 when it talked to
// the server (including on the 304, which is the NORMAL response and not a
// failure).
static int readRecs(const char **cab) {
  const char *cabs[4];
  char cabEtag[160];
  char etagNew[96] = "";
  char *r;
  const char *p;
  long long since;
  unsigned ger;
  int st = 0, new_ones = 0;

  SDL_LockMutex(mtx);
  ger = gen;
  since = cursor;
  cabs[0] = cab[0]; cabs[1] = cab[1]; cabs[2] = NULL; cabs[3] = NULL;
  if (etagRec[0]) {
    snprintf(cabEtag, sizeof cabEtag, "If-None-Match: %s", etagRec);
    cabs[2] = cabEtag;
  }
  SDL_UnlockMutex(mtx);

  // BUILT IN TWO STEPS, and not in a single snprintf. "desde" is the name of the
  // parameter the server expects, and also a word in Portuguese: in a single
  // format the i18n sweep (tools/i18n-scan.py) flags this URL as an
  // untranslated phrase. Separating the fixed text from the number removes the
  // false positive without inventing a parameter name that the server doesn't
  // know.
  url("/v1/rec?desde=");
  { size_t k = strlen(threadUrl);
    snprintf(threadUrl + k, sizeof threadUrl - k, "%lld", since); }
  r = net_download_etag(threadUrl, REC_TIME_NET, cabs, &st,
                       etagNew, sizeof etagNew);
  // 304: nothing changed since last time, and it is the common case. No body, no
  // work, and the stored ETag remains valid.
  if (st == 304) { free(r); return 1; }
  if (!r || st < 200 || st >= 300) {
    free(r);
    return st != 0;
  }
  p = js_array(r, NULL, "itens");
  while (p && *p == '{') {
    const char *f = js_end(p);
    RecItem it;
    readItem(p, f, &it);
    if (it.id > 0 && it.imdb[0]) {
      SDL_LockMutex(mtx);
      if (ger == gen) {
        if (insert(&it)) new_ones++;
        if (it.id > cursor) cursor = it.id;
      }
      SDL_UnlockMutex(mtx);
    }
    p = js_next(f);
  }
  SDL_LockMutex(mtx);
  // Logged out while this was in the air: nothing that came back is this
  // person's, and saving would undo the logout.
  if (ger != gen) { SDL_UnlockMutex(mtx); free(r); return 1; }
  snprintf(etagRec, sizeof etagRec, "%s", etagNew);
  if (new_ones) write_out();
  writeCursor();
  SDL_UnlockMutex(mtx);
  free(r);
  if (new_ones) {
    printf("[recommend] %d new; cursor %lld\n", new_ones, cursor);
    fflush(stdout);
  }
  return 1;
}

static void sendQueue(const char **cab) {
  char body_text[2200];
  char t[400], po[1100], ti[64], an[48], pa[260], tx[200];
  char *r;
  int st = 0, ok;
  SDL_LockMutex(mtx);
  if (!queue.full) { SDL_UnlockMutex(mtx); return; }
  jsonEsc(t,  sizeof t,  queue.title_text);
  jsonEsc(po, sizeof po, queue.poster);
  jsonEsc(ti, sizeof ti, queue.kind);
  jsonEsc(an, sizeof an, queue.year);
  jsonEsc(pa, sizeof pa, queue.to);
  jsonEsc(tx, sizeof tx, queue.text);
  snprintf(body_text, sizeof body_text,
           "{\"para\":\"%s\",\"imdb\":\"%s\",\"tipo\":\"%s\",\"titulo\":\"%s\","
           "\"poster\":\"%s\",\"ano\":\"%s\",\"modelo\":%d,\"nota\":%d,"
           "\"texto\":\"%s\"}",
           pa, queue.imdb, ti, t, po, an, queue.model, queue.rating, tx);
  queue.full = 0;
  sendState = REC_SEND_GOING;
  SDL_UnlockMutex(mtx);

  url("/v1/rec");
  r = net_post_st(threadUrl, REC_TIME_NET, cab, body_text, &st);
  ok = r && st >= 200 && st < 300 && strstr(r, "\"ok\"");
  printf("[recommend] send HTTP %d%s\n", st, ok ? "" : " -- failed");
  fflush(stdout);
  free(r);
  SDL_LockMutex(mtx);
  sendState = ok ? REC_SEND_OK : REC_SEND_CRASH;
  SDL_UnlockMutex(mtx);
}

// THE THREE CONTACT REQUESTS, in a single cycle: link by code, remove someone
// and rescan the Trakt follows.
//
// THE LIST IS REREAD AFTER EACH ONE, and not patched up here: the server is the
// one who knows the name of whoever joined and their origin, and a copy built
// from memory would diverge from the real list at the first name difference.
// It costs one GET that only happens when someone pressed OK on a friends
// screen.
static void handleContacts(const char **cab) {
  char code[16], remove_[96], suggested[96];
  int wantsTrakt, changed = 0;

  SDL_LockMutex(mtx);
  snprintf(code,   sizeof code,   "%s", vincCode);   vincCode[0] = 0;
  snprintf(remove_,  sizeof remove_,  "%s", removeId);    removeId[0] = 0;
  snprintf(suggested, sizeof suggested, "%s", sugAdd); sugAdd[0] = 0;
  wantsTrakt = requestTrakt; requestTrakt = 0;
  SDL_UnlockMutex(mtx);

  // ADDING A SUGGESTION USES THE SAME STATE AS "LINK BY CODE"
  // (REC_VINC_*), and not a similar pair of enums: the two actions end the same
  // way for whoever is looking — "so-and-so became a contact" or "it didn't
  // work" — and two state machines for one phrase would diverge at the first
  // fix, as the drawing of the template phrase diverged before rec_phrase.
  if (suggested[0]) {
    int ok = addSuggested(cab, suggested);
    SDL_LockMutex(mtx);
    vincState = ok ? REC_VINC_OK : REC_VINC_CRASH;
    vincName[0] = 0;
    // REREADS THE SUGGESTIONS IN THE SAME CYCLE, and not ten minutes from now.
    // Whoever came in as a contact has to leave the suggested list, and whoever
    // the server refused (the person revoked between the screen and the OK) has
    // to leave too.
    requestSuggestions = 1;
    SDL_UnlockMutex(mtx);
    changed = 1;
  }

  if (code[0]) {
    char body_text[64], name_str[64] = "", *r;
    int st = 0, state;
    snprintf(body_text, sizeof body_text, "{\"codigo\":\"%s\"}", code);
    url("/v1/contatos");
    r = net_post_st(threadUrl, REC_TIME_NET, cab, body_text, &st);
    if (st >= 200 && st < 300 && r) {
      // "nome" only exists inside "contato" in this response, so the first
      // occurrence is the right one.
      js_text(r, r + strlen(r), "nome", name_str, sizeof name_str);
      state = REC_VINC_OK;
      changed = 1;
    } else if (st == 404) {
      state = REC_VINC_NOT_FOUND;
    } else if (st == 400) {
      // THE SERVER GIVES 400 FOR TWO CASES and the body is the only way to tell them
      // apart: "codigo invalido" (invalid code; recommend_link already
      // prevents it from leaving here) and "esse codigo e seu" (that code is
      // yours). Saying "codigo nao encontrado" (code not found) to someone who
      // typed their own code sends the person to check something that is right.
      state = (r && strstr(r, "seu")) ? REC_VINC_ME_SAME : REC_VINC_CRASH;
    } else {
      state = REC_VINC_CRASH;
    }
    printf("[recommend] link by code HTTP %d\n", st);
    fflush(stdout);
    free(r);
    SDL_LockMutex(mtx);
    vincState = state;
    snprintf(vincName, sizeof vincName, "%s", name_str);
    SDL_UnlockMutex(mtx);
  }

  if (remove_[0]) {
    char body_text[160], esc[120];
    int st = 0;
    jsonEsc(esc, sizeof esc, remove_);
    snprintf(body_text, sizeof body_text, "{\"id\":\"%s\"}", esc);
    url("/v1/contatos/remover");
    free(net_post_st(threadUrl, REC_TIME_NET, cab, body_text, &st));
    printf("[recommend] remove contact HTTP %d\n", st);
    fflush(stdout);
    changed = 1;
  }

  if (wantsTrakt) {
    int found = 0, state;
    if (!trakt_active()) {
      // WITHOUT TRAKT THERE IS NOTHING TO SEARCH, and this is not a failure: whoever
      // logged in with only a Nuvio account has no follows list anywhere. The
      // screen says that instead of spinning forever.
      state = REC_TRAKT_NO_ACCOUNT;
    } else {
      found = linkTrakt(cab);
      state = REC_TRAKT_READY;
      changed = 1;
    }
    SDL_LockMutex(mtx);
    traktState = state;
    traktFound = found;
    SDL_UnlockMutex(mtx);
  }

  if (changed) readContacts(cab);
}

// POST /v1/rec/visto. The badge already went away locally when the tab opened;
// this is only so the person's OTHER devices agree. Failing here undoes
// nothing — the local mark is what rules on screen.
static void confirmViews(const char **cab) {
  char body_text[900];
  size_t k;
  int i, n;
  long long copy[REC_MAX];
  SDL_LockMutex(mtx);
  n = nWatchedQueue;
  for (i = 0; i < n; i++) copy[i] = watchedQueue[i];
  nWatchedQueue = 0;
  SDL_UnlockMutex(mtx);
  if (n < 1) return;
  k = (size_t)snprintf(body_text, sizeof body_text, "{\"ids\":[");
  for (i = 0; i < n && k + 24 < sizeof body_text; i++)
    k += (size_t)snprintf(body_text + k, sizeof body_text - k, "%s%lld",
                          i ? "," : "", copy[i]);
  snprintf(body_text + k, sizeof body_text - k, "]}");
  url("/v1/rec/visto");
  free(net_post_st(threadUrl, REC_TIME_NET, cab, body_text, NULL));
}

// A complete cycle. 1 when it talked to the server (or tried); 0 when there
// wasn't even an identity to try with, which is the case in the first second of
// startup.
static int cycle(void) {
  const char *cab[3];
  int reg, wantsSug;
  if (!identity(cab)) return 0;
  SDL_LockMutex(mtx);
  reg = registered;
  SDL_UnlockMutex(mtx);
  if (!reg) {
    if (!register_(cab)) return 1;   // server down; try again on the next one
    // THE AUTOMATIC LINK OF THE TRAKT FOLLOWS LEFT HERE, and the swap is
    // deliberate. It turned into a contact, without anyone pressing anything,
    // every person the owner follows on Trakt who also uses the service — on both
    // sides, and at every app startup. The request that originated this change
    // says "mostrar os que instalaram o app ... e adicionar como amigo" (show
    // those who installed the app ... and add as a friend): showing and adding are
    // two steps, and the second belongs to whoever is looking.
    //
    // WHAT DIDN'T CHANGE: the /v1/contatos/trakt route still exists and still
    // links at once — it is the "procurar amigos do Trakt" (search Trakt friends)
    // button on the friends screen, which is an action that someone takes. What
    // ceased to exist is the silent sweep at startup. Reverting is putting one
    // line back here.
    readContacts(cab);
    readSuggestions(cab);
    contactsMs = SDL_GetTicks() + REC_CONTACTS_MS;
  } else if ((Sint32)(SDL_GetTicks() - contactsMs) >= 0) {
    readContacts(cab);
    readSuggestions(cab);
    contactsMs = SDL_GetTicks() + REC_CONTACTS_MS;
  }
  sendAppear(cab);
  sendQueue(cab);
  handleContacts(cab);
  confirmViews(cab);
  SDL_LockMutex(mtx);
  wantsSug = requestSuggestions; requestSuggestions = 0;
  SDL_UnlockMutex(mtx);
  // OUTSIDE THE TEN-MINUTE CLOCK only when someone asked: opening the Social tab
  // or accepting a suggestion. The 60 s polling does NOT ask for suggestions —
  // the list of people the person may know doesn't change minute by minute, and
  // each request costs a JOIN on the server and, on the Trakt branch, a cache
  // read.
  if (wantsSug) readSuggestions(cab);
  readRecs(cab);
  return 1;
}

static int threadLoop(void *arg) {
  (void)arg;
  while (!threadStop) {
    Uint32 now = SDL_GetTicks();
    int act;
    SDL_LockMutex(mtx);
    act = requestNow || (Sint32)(now - nextMs) >= 0;
    requestNow = 0;
    SDL_UnlockMutex(mtx);
    if (act) {
      int spoke = cycle();
      nextMs = SDL_GetTicks() + (spoke ? REC_INTERVAL_MS : REC_WAIT_MS);
    }
    // 200 ms is the granularity of reaction to a send or to the tab opening. With
    // polling at 60 s, the loop wakes up 300 times to make one request — and each
    // wake-up is an integer read behind the mutex.
    SDL_Delay(200);
  }
  return 0;
}

void recommend_verify(void) {
  if (!recommend_active()) return;
  if (!mtx) mtx = SDL_CreateMutex();
  // LEAVING EARLY IS THE POINT OF THIS FUNCTION, and not a micro-optimization.
  // app.c calls it in the `homeReady` block, which runs once PER FRAME; marking
  // `requestNow` here would make the thread run a cycle every 200 ms — 300 times
  // the agreed polling, against the same server, from all the TVs.
  if (threadOn) return;
  threadOn = 1;
  SDL_LockMutex(mtx);
  requestNow = 1;
  SDL_UnlockMutex(mtx);
  thread = SDL_CreateThread(threadLoop, "nv-recomenda", NULL);
  if (thread) SDL_DetachThread(thread);
  else {
    threadOn = 0;
    printf("[recommend] no thread to talk to the service\n");
    fflush(stdout);
  }
}

void recommend_request_now(void) {
  if (!recommend_active()) return;
  recommend_verify();            // ensures the thread is up
  if (!mtx) return;
  SDL_LockMutex(mtx);
  requestNow = 1;
  // THE SUGGESTIONS FOLLOW THE MANUAL REQUEST, and not the 60 s polling. Whoever
  // calls this function is always an action by someone in the room — opening the
  // Social tab, linking someone, answering the consent question — and after any
  // of them the suggested list may have changed. The periodic polling still
  // doesn't ask for any of that.
  requestSuggestions = 1;
  SDL_UnlockMutex(mtx);
}

int recommend_send(const CatItem *ci, const char *toId, int model,
                     const char *text) {
  if (!recommend_active() || !ci || !ci->imdb[0] || !toId || !toId[0])
    return 0;
  if (model != -1 && (model < 0 || model >= REC_MODELS)) return 0;
  if (!mtx) mtx = SDL_CreateMutex();
  SDL_LockMutex(mtx);
  if (queue.full || sendState == REC_SEND_GOING) { SDL_UnlockMutex(mtx); return 0; }
  memset(&queue, 0, sizeof queue);
  snprintf(queue.imdb,   sizeof queue.imdb,   "%s", ci->imdb);
  snprintf(queue.kind,   sizeof queue.kind,   "%s", ci->kind[0] ? ci->kind : "movie");
  snprintf(queue.title_text, sizeof queue.title_text, "%s", ci->title_text);
  snprintf(queue.poster, sizeof queue.poster, "%s", ci->poster);
  // THE YEAR IS THE FIRST FOUR DIGITS OF META. CatItem has no year field — it
  // keeps "2022 · 3 temporadas" in `meta` — and sending the whole line would
  // fill the server's `ano` column with text that nobody reads.
  { int i, k = 0;
    for (i = 0; ci->meta[i] && k < 4; i++)
      if (ci->meta[i] >= '0' && ci->meta[i] <= '9') queue.year[k++] = ci->meta[i];
      else if (k) break;
    queue.year[k] = 0;
    if (k != 4) queue.year[0] = 0; }
  // THE RATING COMES FROM HERE, from the CatItem of whoever SENDS, and not from
  // the catalog of whoever receives: the recommended title may not exist in the
  // friend's catalog — and that is precisely the case where a recommendation is
  // useful. The unit is CatItem's (hundredths, 83 = 8.3); out of range becomes 0
  // and the badge goes away.
  queue.rating = (ci->rating >= 0 && ci->rating <= 100) ? ci->rating : 0;
  snprintf(queue.to,  sizeof queue.to,  "%s", toId);
  snprintf(queue.text, sizeof queue.text, "%s", text ? text : "");
  queue.model = model;
  queue.full = 1;
  sendState = REC_SEND_GOING;
  SDL_UnlockMutex(mtx);
  recommend_request_now();
  return 1;
}

// --- CARTAO DE ABERTURA ------------------------------------------------------

void recommend_show_if_any(void) {
  char *watched;
  long long last = 0;
  int i, found = -1;
  if (!recommend_active() || !mtx) return;
  if (cardShown || cardIsOpen) return;
  SDL_LockMutex(mtx);
  for (i = 0; i < nItems; i++)
    if (!items[i].watched) { found = i; break; }   // the list already comes newest first
  if (found >= 0) cardItem = items[found];
  SDL_UnlockMutex(mtx);
  if (found < 0) return;
  cardShown = 1;
  // ONCE PER RECOMMENDATION. The mark keeps the highest id already announced; a
  // recommendation older than it never opens a card again.
  watched = data_read(REC_FILE_CARD);
  if (watched) { last = atoll(watched); free(watched); }
  if (cardItem.id <= last) return;
  { char s[48];
    snprintf(s, sizeof s, "%lld\n", cardItem.id);
    data_write(REC_FILE_CARD, s); }
  cardIsOpen = 1;
}

void recommend_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!cardIsOpen || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    cardIsOpen = 0;
    snprintf(request, sizeof request, "%s", cardItem.imdb);
    hasRequest = 1;
    recommend_mark_views();
    return;
  }
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE || e->key.keysym.scancode == NV_SCANCODE_BACK) {
    // CLOSING IS NOT READING. The badge stays on the tab; whoever dismissed the
    // card didn't say they had seen the recommendation, they said they don't want
    // to decide now.
    cardIsOpen = 0;
  }
}

void recommend_update(float dt, Uint32 now) {
  (void)now;
  if (!cardIsOpen && cardEntry < 0.002f) { cardEntry = 0.0f; return; }
  cardEntry = anim_ramp(cardEntry, cardIsOpen ? 1.0f : 0.0f, dt,
                             cardIsOpen ? RC_OPEN_MS : RC_CLOSE_MS);
}

// "há 2 h" (2 h ago). THE WHOLE PHRASE goes through i18n as a FORMAT, not
// assembled from pieces: "há" and "atrás" (ago) swap places in the translation
// (same rule as saved_panel.c).
void rec_when_text(char *dst, size_t size, long long whenS) {
  long long d = (long long)time(NULL) - whenS;
  if (whenS <= 0) { dst[0] = 0; return; }
  if (d < 0) d = 0;
  // "agora mesmo" (right now) and not "agora" (now): a key of ONE common word is a
  // real risk in this system, because the table's key is Portuguese itself and
  // any dynamic text identical to it would also be translated (see the note in
  // lang.h). Two words make the collision unlikely.
  if (d < 90)          snprintf(dst, size, "%s", i18n("just now"));
  else if (d < 5400)   snprintf(dst, size, i18n("%d min ago"), (int)(d / 60));
  else if (d < 172800) snprintf(dst, size, i18n("%d h ago"),   (int)(d / 3600));
  else                 snprintf(dst, size, i18n("%d days ago"), (int)(d / 86400));
}

// "Segue no Trakt" (Follows on Trakt) / "Amigo de Gustavo" (Friend of Gustavo).
// THE WHOLE PHRASE goes through i18n as a FORMAT, and not assembled from "Amigo
// de" + name: in English the preposition and the order change, and the table's
// key is always a whole string.
void rec_suggestion_origin(char *dst, size_t size, const RecSuggestion *s) {
  if (!dst || size < 2) return;
  dst[0] = 0;
  if (!s) return;
  if (!strcmp(s->origin, "trakt")) {
    // "VOCE SEGUE" (YOU FOLLOW), with the subject. `users/me/following` is whoever
    // the owner follows, and not whoever follows them — "Segue no Trakt" alone
    // reads as the opposite, and the phrase exists precisely for the person to
    // decide whether they know the suggested one.
    snprintf(dst, size, "%s", i18n("You follow on Trakt"));
    return;
  }
  // WITHOUT THE INTERMEDIARY'S NAME there is still something to say, and saying
  // it matters: the phrase is the only thing on the row that explains why a
  // stranger is being suggested. Empty happens when whoever makes the bridge
  // never filled in their profile.
  if (s->viaName[0]) snprintf(dst, size, i18n("Friend of %s"), s->viaName);
  else               snprintf(dst, size, "%s", i18n("Friend of one of your contacts"));
}

// Recommendation phrase: the translated template, or the free text as it came.
const char *rec_phrase(const RecItem *r) {
  if (!r) return "";
  if (r->model >= 0 && r->model < REC_MODELS) return i18n(MODELS[r->model]);
  return r->text;
}

// --- THE THREE MARKS OF THE ROW ----------------------------------------------

// First CHARACTER, and not first byte: "Álvaro" has two bytes in the first
// letter and cutting at the byte produces an invalid glyph. Copied from
// profile_picker.c on purpose — there it is static, and exporting a function from a
// profile screen to a network module would be the wrong dependency.
static void recInitial(const char *name_str, char *dst, size_t size) {
  size_t z = 1;
  if (size < 5) { if (size) dst[0] = 0; return; }
  if (!name_str || !name_str[0]) { dst[0] = '?'; dst[1] = 0; return; }
  while (z < 4 && (name_str[z] & 0xc0) == 0x80) z++;
  memcpy(dst, name_str, z);
  dst[z] = 0;
}

// THE DISC COLOR COMES FROM THE ID, and not from chance nor the device's accent.
//
// profile_picker.c uses the color that the ACCOUNT stores for each profile; a contact
// of this service has no color at all on the server, and inventing a new one on
// every frame would make the same friend change color between two rows. A hash of
// the stable id solves both: the color is always the same for the same person,
// and two different people almost always land on different discs.
//
// The six colors are those of the accent palette that settings.c already offers,
// and not a new rainbow: they were already chosen to have contrast against the
// background's #0D0D0D and for the white letter to read on top.
static void recColorOfId(const char *id, float *r, float *g, float *b) {
  static const float PALETTE[6][3] = {
    { 0.180f, 0.490f, 0.910f },   // azul
    { 0.400f, 0.733f, 0.416f },   // verde
    { 0.855f, 0.420f, 0.290f },   // coral
    { 0.560f, 0.420f, 0.850f },   // violeta
    { 0.910f, 0.650f, 0.200f },   // ambar
    { 0.180f, 0.680f, 0.700f },   // turquesa
  };
  unsigned h = 2166136261u;       // FNV-1a: eight lines fewer than an md5 and
  const char *p = id ? id : "";   // with the only property that matters here
  for (; *p; p++) { h ^= (unsigned char)*p; h *= 16777619u; }
  h %= 6u;
  *r = PALETTE[h][0]; *g = PALETTE[h][1]; *b = PALETTE[h][2];
}

void rec_avatar(GfxRect a, const char *url, const char *name_str, const char *id,
                float alpha) {
  GLuint photo = (url && url[0]) ? tex_get_larg(url, a.w) : 0;
  // DARK SOCKET UNDERNEATH ALWAYS, like profile_picker.c: while the photo doesn't
  // arrive from the network, its place is a disc and not a hole with the panel's
  // background showing — and a round hole reads as a defect.
  gfx_rect(a, 0, GFX_DISK, 0, 0, 0, 0, 0.09f, 0.09f, 0.10f, alpha);
  if (photo) {
    gfx_tex_aspect_current = tex_aspect(url);
    gfx_rect(a, photo, GFX_AVATAR, 0, 0, 0, 0, 1, 1, 1, alpha);
    gfx_tex_aspect_current = 0.0f;
    return;
  }
  { float cr, cg, cb;
    char ini[8];
    TxtLine l;
    recColorOfId(id && id[0] ? id : name_str, &cr, &cg, &cb);
    gfx_rect(a, 0, GFX_DISK, 0, 0, 0, 0, cr, cg, cb, alpha);
    recInitial(name_str, ini, sizeof ini);
    l = txt_line(a.w >= 48.0f ? TXT_CALLOUT : TXT_CAPTION2, ini, 255, 255, 255, 255);
    txt_draw_alpha(l, a.x + (a.w - l.w) * 0.5f, a.y + (a.h - l.h) * 0.5f, alpha); }
}

float rec_badge_kind(float x, float y, const char *kind, int dark, float alpha) {
  // "Série" and "Filme" ARE ALREADY TABLE KEYS — the same ones metaTexto uses in
  // the Salvos tab. Reusing them is what makes the Social tab and the Salvos tab
  // say "Série" with the same word in any language.
  //
  // THE DRAWING IS THAT OF THE SINGLE TABLE (badges.h, 21/09/2026): neutral on
  // the panel, and the SOBRE_REALCE variant when the row is in focus — the
  // focus's light pill swallowed a white fill at 0.10, so `escuro` switches the
  // style and not just the color.
  int series2 = kind && !strncmp(kind, "series", 6);
  return badge_draw(x, y, series2 ? "TV Show" : "Filme",
                        dark ? BADGE_ABOUT_HIGHLIGHT : BADGE_NEUTRAL, alpha);
}

float rec_badge_imdb(float x, float y, int rating, int dark, float alpha) {
  // The brand from the single table: yellow #F5C518 and black "IMDb" everywhere
  // (home, Continue card, detail, here). The decimal separator by language
  // lives inside badge_imdb.
  return badge_imdb(x, y, rating, dark, alpha);
}

void recommend_draw(Uint32 now) {
  float a, dy, x, y;
  char buf[320];
  (void)now;
  if (cardEntry < 0.002f) return;
  a = anim_smooth(cardEntry);
  dy = (1.0f - a) * 36.0f;

  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0,
          0.72f * cardEntry);
  { GfxRect c = { RC_X, RC_Y + dy, RC_W, RC_H };
    gfx_color(c, 0.030f, 0.075f, 0.078f, 0.088f, 0.98f * a); }
  gfx_crop(RC_X, RC_Y + dy, RC_W, RC_H);

  { GfxRect p = { RC_X + RC_PAD, RC_Y + dy + (RC_H - RC_POSTER_H) * 0.5f,
                  RC_POSTER_W, RC_POSTER_H };
    GLuint tex = cardItem.poster[0] ? tex_get(cardItem.poster) : 0;
    if (tex) {
      gfx_tex_aspect_current = tex_aspect(cardItem.poster);
      gfx_rect(p, tex, GFX_CARD, 0.0f, 0.0f, 0.0f, 0.06f, 0, 0, 0, a);
      gfx_tex_aspect_current = 0.0f;
    } else {
      gfx_color(p, 0.06f, NV_COLOR_SKELETON_R, NV_COLOR_SKELETON_G,
              NV_COLOR_SKELETON_B, a);
    } }

  x = RC_X + RC_PAD + RC_POSTER_W + 44.0f;
  y = RC_Y + dy + 66.0f;
  { TxtLine t = txt_line(TXT_CAPTION2, i18n("A RECOMMENDATION FROM A FRIEND"),
                           150, 154, 165, 255);
    txt_draw_alpha(t, x, y, a * 0.92f); y += t.h + 14.0f; }
  // THE FACE OF WHOEVER SENT IT NEXT TO THE NAME. It was only the name, and a
  // name alone on a card that appears at startup doesn't say who it is from until
  // the person READS — the photo says it before. Without a photo (Nuvio account)
  // the disc carries the initial, exactly as profile_picker.c does with a profile
  // without a photo.
  { GfxRect av = { x, y + 2.0f, RC_AVATAR, RC_AVATAR };
    float tx2 = x + RC_AVATAR + RC_AVATAR_GAP;
    rec_avatar(av, cardItem.ofAvatar, cardItem.ofName, cardItem.of, a);
    // Whole format in i18n: in English the name comes before the verb and after the
    // object, and a phrase patched together here would come out in the wrong
    // order.
    snprintf(buf, sizeof buf, i18n("Recommended by %s"), cardItem.ofName);
    { TxtLine t = txt_line_cut(TXT_CALLOUT, buf, 200, 204, 214, 255,
                                   RC_W - (tx2 - RC_X) - RC_PAD);
      txt_draw_alpha(t, tx2, y + (RC_AVATAR - t.h) * 0.5f, a * 0.95f); }
    y += RC_AVATAR + 14.0f; }
  { TxtLine t = txt_line_cut(TXT_TITLE2, cardItem.title_text, 246, 247, 252,
                                 255, RC_W - (x - RC_X) - RC_PAD);
    txt_draw_alpha(t, x, y, a); y += t.h + 16.0f; }
  { const char *phrase = rec_phrase(&cardItem);
    if (phrase[0]) {
      snprintf(buf, sizeof buf, "\xe2\x80\x9c%s\xe2\x80\x9d", phrase);
      y += txt_block(TXT_BODY, buf, 214, 218, 228, x, y,
                     RC_W - (x - RC_X) - RC_PAD, 38.0f, a * 0.96f, 2) + 16.0f;
    } }
  // MOVIE OR SERIES, THE RATING AND THE WHEN, ON THE SAME LINE. They are the
  // three things you glance at and none of them deserves a row of its own —
  // together they cost the same 30px that the "há 2 h" alone used to cost.
  { float sx = x;
    sx += rec_badge_kind(sx, y, cardItem.kind, 0, a * 0.95f) + REC_BADGE_GAP;
    { int ni = imdb_ep_rating_title(cardItem.imdb);
      float w = rec_badge_imdb(sx, y, ni > 0 ? ni : cardItem.rating, 0, a * 0.95f);
      if (w > 0.0f) sx += w + REC_BADGE_GAP + 6.0f; }
    rec_when_text(buf, sizeof buf, cardItem.created);
    if (buf[0]) {
      TxtLine t = txt_line(TXT_CAPTION, buf, 150, 154, 165, 255);
      txt_draw_alpha(t, sx, y + (REC_BADGE_H - t.h) * 0.5f, a * 0.85f);
    } }

  y = RC_Y + dy + RC_H - 70.0f;
  { TxtLine t = txt_line(TXT_CAPTION2, i18n("OK to open"), 200, 204, 214, 255);
    txt_draw_alpha(t, x, y, a * 0.9f); }
  { TxtLine t = txt_line(TXT_CAPTION2, i18n("Back for later"),
                           150, 154, 165, 255);
    txt_draw_alpha(t, RC_X + RC_W - RC_PAD - t.w, y, a * 0.85f); }
  gfx_no_crop();
}
