// See live_add.h: adding channels from the phone, choosing which ones to keep, and "My channels".
// What is being chosen is live_pick.c; the phone's page for it is live_pick.html and .js, which
// tools/live-pick-page.py puts into live_pick_page.h.
#include "live_add.h"
#include "live_pick.h"
#include "live_pick_page.h"
#include "live_store.h"
#include "phone_link.h"
#include "qr_tex.h"
#include "field.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "eyes.h"
#include "layout.h"
#include "lang.h"
#include "pointer.h"
#include "settings.h"
#include "showcase.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#define LA_X        96.0f
#define LA_W      1728.0f
#define LA_TITLE_Y 120.0f
#define LA_LEAD_Y  226.0f
#define LA_BTN_Y   880.0f
#define LA_BTN_H    76.0f
#define LA_QR      400.0f
#define LA_QR_X   1100.0f
#define LA_QR_Y    290.0f
#define LA_OPEN_MS 600000u    // ten minutes without a text: the page does not stay up for nobody
#define LA_PICK_MS 1800000u   // somebody reading a long list of channels on the phone
#define LA_SOON_MS    300u    // a list that is read sooner than this never shows that it is being read

// The two lists: countries or kinds four across, and sources one under the other.
typedef struct { int cols, rows; float y, w, h, dx, dy; } Grid;
static const Grid TILES = { 4, 3, 324.0f, 414.0f, 152.0f, 438.0f, 172.0f };
static const Grid LINES = { 1, 4, 324.0f, LA_W, 104.0f, 0.0f, 120.0f };

enum { P_NONE, P_PHONE, P_READING, P_FAILED, P_CHOOSE, P_KINDS, P_ONPHONE, P_SOURCES };
#define TILED(p) ((p) == P_CHOOSE || (p) == P_KINDS)
enum { B_KEEP, B_ALL, B_OTHER, B_ONCE, B_PHONE, B_HERE, BUTTONS };    // while choosing
enum { WHY_SILENT, WHY_REFUSED, WHY_EMPTY, WHY_NO_ROOM, WHY_TOO_MANY };
enum { SAY_NONE, SAY_WAITING, SAY_VISITED, SAY_WRONG, SAY_NO_NET };

static int    is_open, page, shown;     // `shown` is the page on screen while another one is wanted
static int    from;                     // where Back goes from the countries: P_SOURCES or P_NONE
static float  anim, pageA, btnA[BUTTONS], actA, rowA[3];
static int    btn;                      // the button in focus
static int    inList, at, act;          // or the tile or line, and which of its two actions
static float  scroll, scrollV;
static Uint32 openedAt, okAt, scanAt;
static int    scanning;                 // 1 = the store reads, 2 = it has counted and waits for the choice
static int    known, typed, why, said, saying, kept, armed;
static float  sayA;
static GLuint tex, texPick;
static char   shownAddress[96], host[128];
static LivePaste last;                  // what is being read, for "Try again"
static float *tileA;
static int    byPhone;                  // the link came from there, so the choice goes back there
static int    pickId, nearNow;          // the choice as the phone knows it; whether a phone is looking
static Uint32 stale;                    // it was changed there: a page opened again must find it so
static float  nearA;
static int    warming;                  // frames a new page has waited, unseen, for its words to be made; 0 = it may show
static char   told[600];                // what the phone was told last

const char *live_add_number(int n, char *dst, unsigned size) {
  char raw[16];
  unsigned w = 0;
  int len = snprintf(raw, sizeof raw, "%d", n < 0 ? 0 : n);
  for (int i = 0; i < len && w + 2 < size; i++) {
    if (i && (len - i) % 3 == 0) dst[w++] = ',';
    dst[w++] = raw[i];
  }
  dst[w] = 0;
  return dst;
}
static const char *number(int n) {
  static char b[4][20]; static int i;
  i = (i + 1) & 3;
  return live_add_number(n, b[i], sizeof b[i]);
}

void live_add_name(const char *url, int kind, char *dst, unsigned size) {
  const char *h = strstr(url, "://"), *end, *file;
  int n, f;
  h = h ? h + 3 : url;
  { const char *user = strchr(h, '@'); if (user && user < h + strcspn(h, "/?#")) h = user + 1; }
  if (!strncmp(h, "www.", 4)) h += 4;
  n = (int)strcspn(h, "/:?#");
  snprintf(dst, size, "%.*s", n, h);
  if (kind != LS_LINK) return;
  // Two lists of the same place differ in their file: ".../countries/se.m3u". Only a short
  // one that is called like a list; anything else may be somebody's login.
  end = h + strcspn(h, "?#");
  for (file = end; file > h && file[-1] != '/'; file--) {}
  f = (int)(end - file);
  if (f > 5 && !strncasecmp(end - 5, ".m3u8", 5)) f -= 5;
  else if (f > 4 && !strncasecmp(end - 4, ".m3u", 4)) f -= 4;
  else return;
  if (f < 1 || f > 14 || file <= h + n) return;
  { unsigned l = (unsigned)strlen(dst); snprintf(dst + l, size - l, " \xC2\xB7 %.*s", f, file); }
}

// ------------------------------------------------------------- the pages

static void go(int p) {
  page = p; btn = 0; act = 0; armed = 0;
  inList = TILED(p) || p == P_SOURCES; at = 0;
}
static void freeGroups(void) { live_pick_stop(); free(tileA); tileA = NULL; }

static void part(const char *name, const char *type, const char *s) { phone_link_part(name, type, strdup(s), strlen(s)); }
static int linkUp(void) {
  PhoneWords w = { i18n("Channels for your TV"),
                   i18n("Paste what you were given: a link, or an address with a username and password. It goes straight to your TV and stays there."),
                   i18n("Link or login"), i18n("Send to TV"),
                   i18n("There is no link and no login in that. Copy all of it again and paste it here."),
                   i18n("Sent"), i18n("Your TV is reading the channels."),
                   i18n("This page is closed. Open the card on the TV again and scan its new code."),
                   i18n("Send something else"), "pick" };
  char pick[120];
  if (phone_link_address()[0]) return 1;
  shownAddress[0] = told[0] = 0;
  if (!phone_link_start(&w)) return 0;
  snprintf(pick, sizeof pick, "%s/pick", phone_link_address());
  if (!qr_tex(&tex, phone_link_address()) || !qr_tex(&texPick, pick)) { phone_link_stop(); return 0; }
  snprintf(shownAddress, sizeof shownAddress, "%s", phone_link_address() + 7);
  part("pick", "text/html", LIVE_PICK_HTML); part("pick.js", "text/javascript", LIVE_PICK_JS);
  return 1;
}
static void phonePage(void) {
  int was = phone_link_address()[0] != 0;
  go(P_PHONE);
  openedAt = SDL_GetTicks();
  if (linkUp() && was) { said = phone_link_visited() ? SAY_VISITED : SAY_WAITING; return; }
  said = saying = shownAddress[0] ? SAY_WAITING : SAY_NO_NET; sayA = 1.0f;
}
// The choice goes on, or begins, on the phone: it gets the list as it is ticked here now.
static void givePhone(void) {
  size_t n;
  char *d = live_pick_json(host, pickId, &n);
  stale = 0;
  if (d) phone_link_part("d", "application/json", d, n);
}
static void onPhone(void) {
  go(P_ONPHONE);
  openedAt = SDL_GetTicks();
  pickId++;
  if (linkUp()) givePhone();
}

static void opens(void) {
  if (is_open) return;
  live_store_start();
  is_open = 1; scanning = 0; okAt = openedAt = SDL_GetTicks(); from = P_NONE;
  scroll = scrollV = pageA = nearA = 0.0f; shown = P_NONE; byPhone = 0;
}
void live_add_open(void) { opens(); phonePage(); }
void live_add_sources_open(void) {
  opens();
  if (live_sources()) go(P_SOURCES); else phonePage();
}
int live_add_is_open(void) { return is_open; }
int live_add_kept(void) { int k = kept; kept = 0; return k; }

static void close_(void) {
  if (!is_open) return;
  is_open = 0;
  if (scanning) live_scan_drop();
  scanning = 0;
  if (field_is_open()) field_dismiss();
  phone_link_stop();
  memset(&last, 0, sizeof last);        // a login is not kept around
}
void live_add_dismiss(void) { close_(); anim = 0.0f; freeGroups(); }

// The tiles: the list's countries or groups, or the kinds of channels.
static int mostlyCountries(void) {
  int n = 0, all = live_pick_groups();
  for (int i = 0; i < all; i++) n += live_pick_group(i)->country >= 0;
  return n * 2 > all;
}
static int nTiles(int p) { return p == P_KINDS ? live_pick_kinds() : live_pick_groups(); }
static int tileOn(int i) { return shown == P_KINDS ? live_pick_kind_on(live_pick_kind(i)) : live_pick_group(i)->on; }
static int tilesOn(void) { return shown == P_KINDS ? live_pick_kinds_on() : live_pick_groups_on(); }

// ------------------------------------------------------------- reading

static const char *const WHAT[] = { "No answer from %s", "%s didn't accept the login", "No channels at %s", "No room for the channels of %s", "There is no room for %s" };
static const char *const DO[] = {
  "Check that the address is right and whole. If it is, the service may be down for a moment.",
  "Check the username and the password. Some services only take one TV at a time, and a login can run out.",
  "The address answers, but what it sends is no channel list. Check that you copied the right link.",
  "The TV has no free space left for the list. Remove an app you don't use, and try again.",
  "Live TV keeps eight links and logins. Remove one under My channels first." };
static void fail(int w) { scanning = 0; why = w; go(P_FAILED); }
static int same(const LiveSource *s, const LivePaste *p) {
  return s->kind == p->kind && !strcmp(s->url, p->url) && !strcmp(s->user, p->user) &&
         !strcmp(s->password, p->password) && !strcmp(s->mac, p->mac);
}
static void scan(void) {
  known = 0;
  for (int i = 0; i < live_sources(); i++) if (same(live_source(i), &last)) known = 1;
  live_add_name(last.url, last.kind, host, sizeof host);
  from = P_NONE;
  if (!live_scan(&last)) { fail(WHY_TOO_MANY); return; }
  scanning = 1; scanAt = SDL_GetTicks();
}
static int begin(const char *text) {
  LivePaste p;
  if (!live_paste_read(text, &p)) return 0;
  // Sent twice by an impatient thumb: it is already being read, or already here to choose from.
  if (scanning && !memcmp(&p, &last, sizeof p)) return 1;
  last = p;
  scan();
  return 1;
}

static void chosen(void) {        // the store has counted: what is likely wanted is ticked already
  char region[3] = "";
  int n;
  freeGroups();
  showcase_region_read(region);
  if (!live_pick_start(region, !known)) { live_scan_drop(); fail(WHY_EMPTY); return; }
  n = live_pick_groups() > LT_N ? live_pick_groups() : LT_N;
  if (!(tileA = calloc((size_t)n, sizeof *tileA))) { freeGroups(); live_scan_drop(); fail(WHY_NO_ROOM); return; }
  scanning = 2;
  // From the phone, or from My channels: the phone has the room for it. What was typed here
  // was typed by somebody without one.
  if (byPhone) { onPhone(); if (shownAddress[0]) return; }
  go(live_pick_groups() > 1 || live_pick_kinds() < 2 ? P_CHOOSE : P_KINDS);
  if (nTiles(page) == 1) inList = 0;
}
static void keep(void) {
  int c;
  if (scanning != 2 || !(c = live_pick_keep())) return;
  scanning = 0;
  if (from == P_SOURCES) { go(P_SOURCES); return; }
  kept = c;
  close_();
}

// ------------------------------------------------------------- the keys

static int nList(void) { return TILED(page) ? nTiles(page) : page == P_SOURCES ? live_sources() : 0; }
static const Grid *grid(int p) { return p == P_SOURCES ? &LINES : &TILES; }

static int buttonIs[BUTTONS];             // B_* of each, while choosing
static int buttons(const char *w[BUTTONS]) {
  int n = 0;
  static char keepWord[80];
  #define ADD(id, word) (buttonIs[n] = (id), w[n++] = (word))
  switch (shown) {
    case P_PHONE: w[n++] = "Type it here instead"; break;
    case P_READING: w[n++] = "Cancel"; break;
    case P_FAILED:
      if (why == WHY_TOO_MANY) { w[n++] = "My channels"; break; }
      w[n++] = "Try again"; w[n++] = "Type it here instead"; break;
    case P_CHOOSE: case P_KINDS: case P_ONPHONE: {
      int c = live_pick_n(), k = TILED(shown) ? nTiles(shown) : 0;
      if (c) snprintf(keepWord, sizeof keepWord, c == 1 ? "Keep %s channel" : "Keep %s channels", number(c));
      else snprintf(keepWord, sizeof keepWord, "%s", "Choose at least one");
      if (shown == P_ONPHONE) { ADD(B_HERE, "Choose here instead"); if (c) ADD(B_KEEP, keepWord); break; }
      ADD(B_KEEP, keepWord);
      if (k > 1) ADD(B_ALL, tilesOn() == k ? "Choose none" : "Choose all");
      if (shown == P_KINDS ? live_pick_groups() > 1 : live_pick_kinds() > 1) ADD(B_OTHER, shown == P_CHOOSE ? "Kinds" : mostlyCountries() ? "Countries" : "Groups");
      if (live_pick_once_n()) ADD(B_ONCE, live_pick_once_out() ? "Bring back one-show channels" : "Leave out one-show channels");
      ADD(B_PHONE, "Use your phone");
      break; }
    case P_SOURCES: w[n++] = "Add channels"; w[n++] = live_store_busy() ? "Reading\xE2\x80\xA6" : "Read all again"; break;
    default: break;
  }
  #undef ADD
  return n;
}

static void typeIt(void) {
  typed = 1;
  field_open("Link or login", "A link, or the address, the username and the password with a space between them.", FIELD_MAX, 0);
}
static void press(int b) {
  switch (page) {
    case P_PHONE: typeIt(); break;
    case P_READING: live_scan_drop(); scanning = 0; phonePage(); break;
    case P_FAILED:
      if (why == WHY_TOO_MANY) { go(P_SOURCES); break; }
      if (b) typeIt(); else scan();
      break;
    case P_CHOOSE: case P_KINDS: case P_ONPHONE:
      switch (buttonIs[b]) {
        case B_KEEP: keep(); break;
        case B_ALL: { int on = tilesOn() != nTiles(page); if (page == P_KINDS) live_pick_kinds_all(on); else live_pick_groups_all(on); } break;
        case B_OTHER: go(page == P_KINDS ? P_CHOOSE : P_KINDS); break;
        case B_ONCE: live_pick_once_turn(); break;
        case B_PHONE: onPhone(); break;
        case B_HERE: go(live_pick_groups() > 1 || live_pick_kinds() < 2 ? P_CHOOSE : P_KINDS); if (nTiles(page) == 1) inList = 0; break;
        default: break;
      }
      break;
    case P_SOURCES:
      if (!b) phonePage(); else if (!live_store_busy()) live_store_refresh(1);
      break;
    default: break;
  }
}
static void choose(void) {      // OK on a tile or on a line
  if (page == P_CHOOSE) { live_pick_group_turn(at); return; }
  if (page == P_KINDS) { live_pick_kind_turn(live_pick_kind(at)); return; }
  if (!act) {
    const LiveSource *s = live_source(at);
    if (!s || !live_scan_source(at)) return;
    live_add_name(s->url, s->kind, host, sizeof host);
    scanning = 1; known = byPhone = 1; from = P_SOURCES; scanAt = SDL_GetTicks();
    return;
  }
  if (!armed) { armed = 1; return; }
  armed = 0; act = 0;
  live_source_remove(at);
  if (at >= live_sources()) at = live_sources() - 1;
  if (at < 0) { at = 0; close_(); }
}
static void back(void) {
  const Grid *g = grid(page);
  if (armed) { armed = 0; return; }
  // Far down a long list the button is a long way off: Back goes there first.
  if (TILED(page) && inList && at / g->cols >= g->rows && live_pick_n()) { inList = 0; btn = 0; return; }
  if (page == P_KINDS && live_pick_groups() > 1) { go(P_CHOOSE); return; }
  if (page == P_READING || page == P_ONPHONE || TILED(page)) {
    live_scan_drop(); scanning = 0;
    if (from == P_SOURCES) { go(P_SOURCES); return; }
  }
  close_();
}

void live_add_event(const SDL_Event *e) {
  const Grid *g = grid(page);
  const char *w[BUTTONS];
  SDL_Keycode k;
  int n, nb, page_ = 0;
  if (!is_open) return;
  if (field_is_open()) { field_event(e); return; }
  if (e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym; openedAt = SDL_GetTicks();
  if (e->key.keysym.scancode == NV_SCANCODE_CH_UP || k == SDLK_PAGEUP) page_ = -1;
  if (e->key.keysym.scancode == NV_SCANCODE_CH_DOWN || k == SDLK_PAGEDOWN) page_ = 1;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE) { back(); return; }
  if (page != shown) return;            // what the keys would act on is not to be seen yet
  n = nList(); nb = buttons(w);
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    // The OK that opened the page may still be down (phone_card.c).
    Uint32 since = openedAt - okAt;
    okAt = openedAt;
    if (e->key.repeat || since < (inList && TILED(page) ? 120u : 400u)) return;
    if (scanning == 1 && page != P_READING) return;
    if (inList && n) choose(); else press(btn);
    return;
  }
  if (!inList || !n) {
    armed = 0;
    if (k == SDLK_LEFT && btn > 0) btn--;
    else if (k == SDLK_RIGHT && btn < nb - 1) btn++;
    else if ((k == SDLK_UP || page_ < 0) && n) { inList = 1; at = (n - 1) / g->cols * g->cols; act = 0; }
    return;
  }
  if (k != SDLK_LEFT && k != SDLK_RIGHT && k != SDLK_UP && k != SDLK_DOWN && !page_) return;
  armed = 0;
  if (page_) {
    int to = at + page_ * g->cols * g->rows;
    if (to >= n) { if (at / g->cols == (n - 1) / g->cols) { inList = 0; btn = 0; return; } to = n - 1; }
    at = to < 0 ? at % g->cols : to;
    return;
  }
  if (page == P_SOURCES) {
    if (k == SDLK_LEFT) act = 0;
    if (k == SDLK_RIGHT) act = 1;
  } else {
    if (k == SDLK_LEFT && at % g->cols) at--;
    if (k == SDLK_RIGHT && at % g->cols < g->cols - 1 && at < n - 1) at++;
  }
  if (k == SDLK_UP && at >= g->cols) { at -= g->cols; act = 0; }
  if (k == SDLK_DOWN) {
    act = 0;
    if (at / g->cols < (n - 1) / g->cols) { at += g->cols; if (at > n - 1) at = n - 1; }
    else { inList = 0; btn = 0; }
  }
}

// ------------------------------------------------------------- every frame

// What the phone asks for over and over: where this is.
static void tellPhone(void) {
  char s[sizeof told];
  int n = 0;
  if (!shownAddress[0]) return;
  if (scanning == 1) {
    if (live_scan_state(&n) != SCAN_RUNS) n = 0;
    snprintf(s, sizeof s, "{\"at\":\"read\",\"n\":%d}", n);
  } else if (scanning == 2) snprintf(s, sizeof s, "{\"at\":\"%s\",\"id\":%d}", page == P_ONPHONE ? "pick" : "tv", pickId);
  else if (page == P_FAILED) {
    char t[200];
    snprintf(t, sizeof t, WHAT[why], host);      // a host's name has no quotes in it: live_paste.c
    for (char *c = t; *c; c++) if (*c == '"' || *c == '\\' || (unsigned char)*c < ' ') *c = ' ';
    snprintf(s, sizeof s, "{\"at\":\"fail\",\"title\":\"%s\",\"text\":\"%s\"}", t, DO[why]);
  } else snprintf(s, sizeof s, "{\"at\":\"%s\"}", page == P_SOURCES && pickId ? "done" : "none");
  if (!strcmp(s, told)) return;
  snprintf(told, sizeof told, "%s", s);
  part("s", "application/json", s);
}

static void listen_(void) {
  static char text[PHONE_TEXT_MAX];
  Uint32 now = SDL_GetTicks();
  int r;
  if (shownAddress[0] && phone_link_take(text, sizeof text)) {
    int ok = begin(text);
    printf("[live] a text of %d characters from the phone: %s\n", (int)strlen(text), ok ? "understood" : "no link and no login"); fflush(stdout);
    memset(text, 0, sizeof text);
    typed = 0; openedAt = now;
    if (ok) { if (field_is_open()) field_dismiss(); byPhone = 1; if (scanning == 2 && page != P_ONPHONE) onPhone(); }
    else said = SAY_WRONG;
    tellPhone();                          // the page that opens now finds it
    phone_link_answer(ok);
  }
  { char *body;
    if (phone_link_sent(&body)) {
      // While the choice is being made here, the phone may only take it back or be done with it.
      if (scanning == 2 && (page == P_ONPHONE || strstr(body, "&do="))) {
        openedAt = now;
        switch (live_pick_post(body, pickId)) { case PICK_DONE: keep(); break; case PICK_RESUME: onPhone(); break; case PICK_SET: stale = now | 1; break; default: break; }
      }
      free(body);
    }
    if (stale && (Sint32)(now - stale) > 700 && scanning == 2) givePhone(); }
  if (said == SAY_WAITING && phone_link_visited()) said = SAY_VISITED;
  r = field_result();
  if (r == FIELD_READY && field_text()[0]) {
    int ok = begin(field_text());
    printf("[live] typed, %d characters: %s\n", (int)strlen(field_text()), ok ? "understood" : "no link and no login"); fflush(stdout);
    // LG's keyboard drops what is pasted into it after 31 characters (phone_link.h).
    typed = strlen(field_text()) == 31 ? 2 : 1;
    if (ok) byPhone = 0;
    if (!ok) { if (page != P_PHONE) phonePage(); said = SAY_WRONG; }
  }
}

void live_add_update(float dt) {
  const Grid *g = grid(shown);
  float target;
  if (is_open) {
    Uint32 now = SDL_GetTicks();
    live_store_start();
    live_store_pump();
    listen_();
    if (scanning == 1) {
      switch (live_scan_state(NULL)) {
        case SCAN_RUNS: if (now - scanAt > LA_SOON_MS && page != P_READING) { go(P_READING); } openedAt = now; break;
        case SCAN_READY:   chosen(); break;
        case SCAN_REFUSED: fail(WHY_REFUSED); break;
        case SCAN_NO_ROOM: fail(WHY_NO_ROOM); break;
        case SCAN_EMPTY:   fail(WHY_EMPTY); break;
        default:           fail(WHY_SILENT); break;
      }
    }
    // Signed: a page that opened during this frame did so after `now`.
    if ((Sint32)(now - openedAt) > (Sint32)(page == P_ONPHONE ? LA_PICK_MS : LA_OPEN_MS) && !field_is_open()) close_();
    if (is_open) { nearNow = phone_link_near(); tellPhone(); }      // closed: it fades as it was
  }
  if (is_open) field_update(dt);
  anim = anim_policy_reduced ? (float)is_open : anim_ramp(anim, is_open ? 1.0f : 0.0f, dt, 260.0f);
  if (!is_open && anim <= 0.0f && tileA) freeGroups();
  nearA = anim_ramp(nearA, nearNow ? 1.0f : 0.0f, dt, 260.0f);
  // One page at a time: the old one leaves before the new one comes.
  if (is_open && page != shown) {
    pageA = anim_policy_reduced || shown == P_NONE ? 0.0f : anim_ramp(pageA, 0.0f, dt, 130.0f);
    if (pageA <= 0.0f) {
      shown = page; scroll = scrollV = 0.0f; g = grid(shown); warming = 1;
      if (shown == P_ONPHONE) nearA = nearNow ? 1.0f : 0.0f;
      for (int i = 0; i < BUTTONS; i++) btnA[i] = !inList && i == btn ? 1.0f : 0.0f;
      if (TILED(shown)) for (int i = 0; i < nTiles(shown); i++) tileA[i] = inList && i == at ? 1.0f : 0.0f;
    }
  } else if (is_open && !warming) pageA = anim_policy_reduced ? 1.0f : anim_ramp(pageA, 1.0f, dt, 220.0f);
  sayA = anim_ramp(sayA, said == saying ? 1.0f : 0.0f, dt, 160.0f);
  if (said != saying && (sayA <= 0.0f || anim_policy_reduced)) saying = said;
  for (int i = 0; i < BUTTONS; i++) btnA[i] = anim_spring(btnA[i], !inList && i == btn ? 1.0f : 0.0f, dt, NV_SPRING_FOCUS);
  if (TILED(shown) && tileA) for (int i = 0; i < nTiles(shown); i++) tileA[i] = anim_spring(tileA[i], inList && i == at ? 1.0f : 0.0f, dt, NV_SPRING_FOCUS);
  if (shown == P_SOURCES) {
    rowA[0] = anim_spring(rowA[0], inList ? (float)at : rowA[0], dt, NV_SPRING_FOCUS);
    rowA[1] = anim_spring(rowA[1], inList ? 1.0f : 0.0f, dt, NV_SPRING_FOCUS);
    actA = anim_spring(actA, (float)act, dt, NV_SPRING_FOCUS);
  }
  // By whole rows, and only as far as it takes to see the one in focus.
  { static int top;
    int row = at / g->cols, last_ = page == shown && nList() ? (nList() - 1) / g->cols : 0;
    if (page != shown || (scroll == 0.0f && scrollV == 0.0f && row < g->rows)) top = 0;
    if (inList && page == shown) { if (row < top) top = row; if (row >= top + g->rows) top = row - g->rows + 1; }
    if (top > last_ - g->rows + 1) top = last_ - g->rows + 1;
    if (top < 0) top = 0;
    target = (float)top * g->dy; }
  if (page == shown) scroll = anim_spring2_reduced(&scrollV, scroll, target, dt, NV_SPRING2_SCROLL, anim_policy_reduced);
}

// ------------------------------------------------------------- drawing

static void pointList(int i, int a) { inList = 1; at = i; act = a; }
static void pointButton(int i, int unused) { (void)unused; inList = 0; btn = i; }

// Words with a number in them change while they are on screen, and new ones can take a frame to
// be made: until then the ones before stay. `was` is theirs, one for each place.
static const char *steady(TxtStyle style, const char *s, char *was, size_t size) {
  if (strcmp(s, was) && (warming || !was[0] || txt_line(style, s, 221, 220, 225, 255).w)) snprintf(was, size, "%s", s);
  return was;
}
// A word that turns from light to dark as its button lights up.
static float pill(float x, float y, float h, const char *s, float f, float a) {
  TxtLine rest = txt_line(TXT_TW_WORD, i18n(s), 236, 237, 241, 255), on = txt_line(TXT_TW_WORD, i18n(s), 20, 20, 24, 255);
  const float w = rest.w + 72.0f;
  gfx_color((GfxRect){ x, y, w, h }, 26.0f / h, 1, 1, 1, anim_mix(0.14f, 0.97f, f) * a);
  txt_draw_alpha(rest, x + 36.0f, y + (h - rest.h) * 0.5f, a * (1.0f - f));
  txt_draw_alpha(on, x + 36.0f, y + (h - on.h) * 0.5f, a * f);
  if (f > 0.5f) eyes_watch(x + w * 0.5f, y + h * 0.5f);
  return w;
}
static void title(const char *s, float a) {
  txt_draw_alpha(txt_line_cut(TXT_TITLE1, s, 248, 248, 251, 255, LA_W), LA_X, LA_TITLE_Y - 8.0f, a);
}
static float lead(const char *s, float w, float a) {
  return txt_block(TXT_DK_LABEL, s, 221, 220, 225, LA_X, LA_LEAD_Y, w, 42.0f, a, 4);
}
static float step(int n, const char *s, float y, float a) {
  char num[4]; TxtLine l;
  snprintf(num, sizeof num, "%d", n);
  gfx_color((GfxRect){ LA_X, y - 5.0f, 52, 52 }, 0.5f, 1, 1, 1, 0.14f * a);
  l = txt_line(TXT_TW_WORD, num, 246, 247, 250, 255);
  txt_draw_alpha(l, LA_X + (52.0f - l.w) * 0.5f, y - 5.0f + (52.0f - l.h) * 0.5f, a);
  return y + txt_block(TXT_DK_LABEL, i18n(s), 236, 237, 241, LA_X + 76.0f, y, 720.0f, 42.0f, a, 3) + 38.0f;
}
static void code(GLuint tex, const char *more, float a) {
  char s[120];
  TxtLine l;
  if (!shownAddress[0]) return;
  gfx_color((GfxRect){ LA_QR_X, LA_QR_Y, LA_QR, LA_QR }, 0.05f, 1, 1, 1, a);
  gfx_tex_aspect_current = 0.0f;
  gfx_rect((GfxRect){ LA_QR_X + 8, LA_QR_Y + 8, LA_QR - 16, LA_QR - 16 }, tex, GFX_SNAP, 0, 0, 0, 0, 0, 0, 0, a);
  snprintf(s, sizeof s, "%s%s", shownAddress, more);
  l = txt_line_cut(TXT_CAPTION, s, 169, 168, 173, 255, LA_QR + 80.0f);
  txt_draw_alpha(l, LA_QR_X + (LA_QR - l.w) * 0.5f, LA_QR_Y + LA_QR + 20.0f, a);
}

static void drawPhone(float a) {
  static const char *const SAY[] = { "", "Waiting for your phone\xE2\x80\xA6", "The page is open on your phone.",
    "There was no link and no login in that. Copy all of it again and send it once more.",
    "This TV isn't on a network that your phone could reach. Type it here instead." };
  float y = 290.0f;
  int warm = saying == SAY_WRONG || saying == SAY_NO_NET;
  title(i18n("Add channels"), a);
  if (shownAddress[0]) {
    y = step(1, "Point your phone's camera at the code. It has to be on the same Wi-Fi as this TV.", y, a);
    y = step(2, "Paste what you were given: a link, or an address with a username and password.", y, a);
    y = step(3, "Choose the channels you want, on your phone or here.", y, a);
  }
  if (saying) txt_block(TXT_DK_SUB, i18n(SAY[saying]), warm ? 255 : 184, warm ? 196 : 186, warm ? 107 : 194,
                        LA_X, y + 14.0f, 800.0f, 40.0f, a * anim_smooth(sayA), 3);
  code(tex, "", a);
}

static void drawReading(float a, Uint32 now) {
  char s[160];
  TxtLine l;
  int n = 0;
  if (live_scan_state(&n) != SCAN_RUNS) n = 0;
  if (eyes_quiet()) eyes_waiting(NV_SCREEN_W * 0.5f, 400.0f, 64.0f, a, 0.3f, 0, now);
  l = txt_line(TXT_TITLE2, i18n("Reading the channels\xE2\x80\xA6"), 248, 248, 251, 255);
  txt_draw_alpha(l, (NV_SCREEN_W - l.w) * 0.5f, 530.0f, a);
  if (n) snprintf(s, sizeof s, i18n("%s so far, from %s"), number(n), host);
  else snprintf(s, sizeof s, "%s", host);
  l = txt_line_cut(TXT_DK_LABEL, s, 200, 201, 208, 255, LA_W);
  txt_draw_alpha(l, (NV_SCREEN_W - l.w) * 0.5f, 620.0f, a);
}

static void drawFailed(float a) {
  char s[200];
  float y;
  snprintf(s, sizeof s, i18n(WHAT[why]), host);
  title(s, a);
  y = LA_LEAD_Y + 30.0f;
  y += txt_block(TXT_DK_LABEL, i18n(DO[why]), 221, 220, 225, LA_X, y, 860.0f, 44.0f, a, 4) + 30.0f;
  if (typed == 2 && why != WHY_TOO_MANY)
    txt_block(TXT_DK_LABEL, i18n("The TV's keyboard may have cut what you pasted. Your phone sends all of it."), 255, 196, 107, LA_X, y, 860.0f, 44.0f, a, 3);
  else if (shownAddress[0] && why != WHY_TOO_MANY)
    txt_block(TXT_DK_LABEL, i18n("The page on your phone is still open, so you can send it again from there."), 184, 186, 194, LA_X, y, 860.0f, 44.0f, a, 3);
  if (why != WHY_TOO_MANY) code(tex, "", a);
}

static void crop(const Grid *g) { gfx_crop(0.0f, g->y - 18.0f, NV_SCREEN_W, (float)g->rows * g->dy + 16.0f); }
static void bar(const Grid *g, int n, float a) {
  float window = (float)g->rows * g->dy - (g->dy - g->h), all = (float)((n - 1) / g->cols + 1) * g->dy, h, y;
  if (n <= g->cols * g->rows) return;
  h = window * window / all;
  y = g->y + (window - h) * anim_clamp(scroll / (all - (float)g->rows * g->dy), 0.0f, 1.0f);
  gfx_color((GfxRect){ LA_X + LA_W + 32.0f, g->y, 4, window }, 2.0f / window, 1, 1, 1, 0.12f * a);
  gfx_color((GfxRect){ LA_X + LA_W + 32.0f, y, 4, h }, 2.0f / h, 1, 1, 1, 0.7f * a);
}

// What is left out, and the question.
static void chooseLead(char *s, size_t size) {
  int once = live_pick_once_out() ? live_pick_once_n() : 0, more = live_pick_copies(), k = 0;
  s[0] = 0;
  if (known) k = snprintf(s, size, "From %s. ", host);
  if (once) k += snprintf(s + k, size - (size_t)k, once == 1 ? "%s that runs one show all day is left out. " : "%s that run one show all day are left out. ", number(once));
  else if (more > 0 && !known) k += snprintf(s + k, size - (size_t)k, "%s more were copies in another quality. They are kept behind the same channel. ", number(more));
  if (shown == P_KINDS) snprintf(s + k, size - (size_t)k, "Which kinds do you want?");
  else if (live_pick_groups() > 1) snprintf(s + k, size - (size_t)k, mostlyCountries() ? "Which countries do you want?" : "Which groups do you want?");
}
static void drawChoose(float a) {
  const Grid *g = &TILES;
  const int all = nTiles(shown);
  char s[400];
  snprintf(s, sizeof s, live_pick_all() == 1 ? "%s channel" : "%s channels", number(live_pick_all()));
  title(s, a);
  chooseLead(s, sizeof s);
  { static char was[400];
    txt_draw_alpha(txt_line_cut(TXT_DK_LABEL, steady(TXT_DK_LABEL, s, was, sizeof was), 221, 220, 225, 255, LA_W), LA_X, LA_LEAD_Y, a); }
  if (!tileA) return;
  crop(g);
  for (int i = 0; i < all; i++) {
    const int on = tileOn(i), n = shown == P_KINDS ? live_pick_kind_n(live_pick_kind(i)) : live_pick_group(i)->n;
    const char *name = shown == P_KINDS ? live_topic_name(live_pick_kind(i)) : live_pick_group(i)->name;
    GfxRect r = { LA_X + (float)(i % g->cols) * g->dx, g->y + (float)(i / g->cols) * g->dy - scroll, g->w, g->h };
    float f = tileA[i], k = a;
    int c = on ? 255 : 196;
    if (r.y + r.h < g->y - 20.0f || r.y > g->y + (float)g->rows * g->dy) continue;
    gfx_color(r, 26.0f / r.h, 1, 1, 1, (on ? 0.20f : 0.08f) * k);
    if (f > 0.01f && !eyes_card(r, 26.0f / r.h, f, k)) gfx_ring_outside(r, 26.0f / r.h, 0.0f, 5.0f, 1, 1, 1, f * k);
    if (f > 0.5f) eyes_watch(r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    txt_draw_alpha(txt_line_cut(TXT_DK_CARD, name, c, c, c, 255, r.w - 92.0f), r.x + 28.0f, r.y + 30.0f, k);
    snprintf(s, sizeof s, n == 1 ? "%s channel" : "%s channels", number(n));
    c = on ? 226 : 172;
    txt_draw_alpha(txt_line_cut(TXT_DK_SUB, s, c, c, c, 255, r.w - 56.0f), r.x + 28.0f, r.y + 82.0f, k);
    if (on) gfx_icon((GfxRect){ r.x + r.w - 56.0f, r.y + 26.0f, 32, 32 }, "check", 0.33f, 0.84f, 0.55f, k);
    if (is_open && page == shown) pointer_target(r.x, r.y, r.w, r.h, pointList, NULL, i, 0);
  }
  gfx_no_crop();
  bar(g, all, a);
}

// The choice is being made on the phone: what it comes to, as it is ticked there.
static void drawOnPhone(float a) {
  char s[200];
  const float here = anim_smooth(nearA), away = 1.0f - here;
  title("Choose on your phone", a);
  if (!shownAddress[0]) { lead("This TV isn't on a network that your phone could reach. Choose here instead.", 860.0f, a); return; }
  snprintf(s, sizeof s, "%s of %s from %s", number(live_pick_n()), number(live_pick_all()), host);
  { static char was[200];
    txt_draw_alpha(txt_line_cut(TXT_DK_LABEL, steady(TXT_DK_LABEL, s, was, sizeof was), 221, 220, 225, 255, LA_W), LA_X, LA_LEAD_Y, a); }
  if (here > 0.01f) {
    float y = 330.0f;
    y += txt_block(TXT_DK_LABEL, "Your phone has the list. Tick countries and kinds there, or look for single channels.", 236, 237, 241, LA_X, y, 860.0f, 42.0f, a * here, 3) + 24.0f;
    txt_block(TXT_DK_SUB, "The number above follows what you do.", 184, 186, 194, LA_X, y, 860.0f, 40.0f, a * here, 2);
  }
  if (away > 0.01f) {
    float y = 330.0f;
    y = step(1, "Point your phone's camera at the code. It has to be on the same Wi-Fi as this TV.", y, a * away);
    y = step(2, "Tick countries and kinds, or look for single channels.", y, a * away);
    step(3, "Press Keep there, and they are in Live TV.", y, a * away);
    code(texPick, "/pick", a * away);
  }
}

// "Sweden, Norway and 3 more", from the store's own words for what is kept.
static void keptNames(const LiveSource *s, char *dst, unsigned size) {
  int n = 0;
  unsigned w = 0;
  dst[0] = 0;
  if (!s->keep) { snprintf(dst, size, "%s", i18n("Everything in it")); return; }
  for (const char *k = s->keep; *k; ) {
    char word[80];
    int l, c;
    while (*k == '\n') k++;
    l = (int)strcspn(k, "\n");
    if (!l) break;
    snprintf(word, sizeof word, "%.*s", l, k);
    k += l;
    if (!strcmp(word, "-")) { snprintf(dst, size, "%s", "Single channels"); return; }
    if (++n > 3) continue;
    c = strncmp(word, "g:", 2) ? live_country_of_code(word) : -1;
    w += (unsigned)snprintf(dst + w, size - w, "%s%s", n > 1 ? ", " : "", c >= 0 ? i18n(live_country_name(c)) : !strncmp(word, "g:", 2) ? i18n(word + 2) : word);
    if (w >= size) w = size - 1;
  }
  if (n > 3) snprintf(dst + w, size - w, i18n(" and %d more"), n - 3);
}
static void readWhen(const LiveSource *s, char *dst, unsigned size) {
  time_t now = time(NULL), t = (time_t)s->at;
  struct tm a, b;
  int days;
  if (!s->at) { snprintf(dst, size, "%s", i18n(live_store_busy() ? "Reading\xE2\x80\xA6" : "No answer the last time")); return; }
  localtime_r(&now, &a); localtime_r(&t, &b);
  days = (int)((now - t) / 86400);
  if (a.tm_yday == b.tm_yday && a.tm_year == b.tm_year) snprintf(dst, size, i18n("Read today at %02d:%02d"), b.tm_hour, b.tm_min);
  else if (days < 2) snprintf(dst, size, "%s", i18n("Read yesterday"));
  else snprintf(dst, size, i18n("Read %d days ago"), days);
}

static void drawSources(float a) {
  const Grid *g = &LINES;
  const LiveList *l = live_list();
  int n = live_sources();
  char s[400], names[260], when[80];
  title(i18n("My channels"), a);
  if (l) { snprintf(s, sizeof s, i18n(l->n == 1 ? "%s channel in Live TV" : "%s channels in Live TV"), number(l->n)); lead(s, LA_W, a); }
  crop(g);
  if (rowA[1] > 0.01f && n) gfx_color((GfxRect){ LA_X - 24.0f, g->y + rowA[0] * g->dy - scroll, LA_W + 48.0f, g->h }, 26.0f / g->h, 1, 1, 1, 0.12f * rowA[1] * a);
  for (int i = 0; i < n; i++) {
    const LiveSource *q = live_source(i);
    float y = g->y + (float)i * g->dy - scroll, f = rowA[1] * anim_clamp(1.0f - (rowA[0] > i ? rowA[0] - i : i - rowA[0]), 0.0f, 1.0f), x;
    const char *word[2] = { "Change", armed && i == at ? "OK again to remove" : "Remove" };
    if (!q || y + g->h < g->y - 20.0f || y > g->y + (float)g->rows * g->dy) continue;
    live_add_name(q->url, q->kind, names, sizeof names);
    txt_draw_alpha(txt_line_cut(TXT_DK_CARD, names, 250, 250, 252, 255, 1080.0f), LA_X, y + 12.0f, a);
    keptNames(q, names, sizeof names);
    if (q->but && strstr(q->but, "once")) { size_t k = strlen(names); snprintf(names + k, sizeof names - k, ", no one-show channels"); }
    readWhen(q, when, sizeof when);
    snprintf(s, sizeof s, "%s \xC2\xB7 %s \xC2\xB7 %s", i18n(q->kind == LS_LINK ? "Link" : q->kind == LS_LOGIN ? "Login" : "Portal"), names, when);
    { int warm = !q->at && !live_store_busy();
      txt_draw_alpha(txt_line_cut(TXT_DK_SUB, s, warm ? 255 : 184, warm ? 196 : 186, warm ? 107 : 194, 255, 1080.0f), LA_X, y + 56.0f, a); }
    if (f < 0.01f) continue;
    x = LA_X + LA_W;
    for (int b = 1; b >= 0; b--) {
      float w = txt_line(TXT_TW_WORD, i18n(word[b]), 236, 237, 241, 255).w + 72.0f;
      x -= w;
      pill(x, y + (g->h - 68.0f) * 0.5f, 68.0f, word[b], b ? actA : 1.0f - actA, a * f);
      if (is_open && page == shown) pointer_target(x, y + 18.0f, w, 68.0f, pointList, NULL, i, b);
      x -= 14.0f;
    }
  }
  gfx_no_crop();
  bar(g, n, a);
}

void live_add_draw(Uint32 now) {
  const float a = anim_smooth(anim), p = a * anim_smooth(pageA);
  const char *w[BUTTONS];
  const unsigned long refused = txt_refused;
  static char word[BUTTONS][80];          // on each button now, see steady()
  float x = LA_X;
  int n;
  if (anim < 0.01f) return;
  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0, 0.024f, 0.023f, 0.035f, a);
  if (p > 0.01f || warming) {
    if (warming) txt_boost(8);
    switch (shown) {
      case P_PHONE:   drawPhone(p); break;
      case P_READING: drawReading(p, now); break;
      case P_FAILED:  drawFailed(p); break;
      case P_CHOOSE: case P_KINDS: drawChoose(p); break;
      case P_ONPHONE: drawOnPhone(p); break;
      case P_SOURCES: drawSources(p); break;
      default: break;
    }
    n = buttons(w);
    if (shown == P_READING) x = (NV_SCREEN_W - txt_line(TXT_TW_WORD, i18n(w[0]), 236, 237, 241, 255).w - 72.0f) * 0.5f;
    for (int i = n; i < BUTTONS; i++) word[i][0] = 0;
    for (int i = 0; i < n; i++) {
      float k;
      if (strcmp(w[i], word[i]) && (warming || !word[i][0] || (txt_line(TXT_TW_WORD, w[i], 236, 237, 241, 255).w && txt_line(TXT_TW_WORD, w[i], 20, 20, 24, 255).w)))
        snprintf(word[i], sizeof word[i], "%s", w[i]);
      k = pill(x, LA_BTN_Y, LA_BTN_H, word[i], btnA[i], p);
      if (is_open && page == shown) pointer_target(x, LA_BTN_Y, k, LA_BTN_H, pointButton, NULL, i, 0);
      x += k + 16.0f;
    }
    if (TILED(shown) && inList && at / TILES.cols >= TILES.rows && live_pick_n()) {
      TxtLine l = txt_line(TXT_DK_SUB, i18n("Back goes to the button"), 169, 168, 173, 255);
      txt_draw_alpha(l, x + 16.0f, LA_BTN_Y + (LA_BTN_H - l.h) * 0.5f, p);
    }
  }
  if (warming && (txt_refused == refused || ++warming > 20)) warming = 0;
  field_draw(now);
}
