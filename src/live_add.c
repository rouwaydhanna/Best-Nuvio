// See live_add.h: adding channels from the phone, choosing countries, and "My channels".
#include "live_add.h"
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
#define LA_SOON_MS    300u    // a list that is read sooner than this never shows that it is being read

// The two lists: countries four across, and sources one under the other.
typedef struct { int cols, rows; float y, w, h, dx, dy; } Grid;
static const Grid TILES = { 4, 3, 324.0f, 414.0f, 152.0f, 438.0f, 172.0f };
static const Grid LINES = { 1, 5, 244.0f, LA_W, 104.0f, 0.0f, 120.0f };

enum { P_NONE, P_PHONE, P_READING, P_FAILED, P_CHOOSE, P_SOURCES };
enum { WHY_SILENT, WHY_REFUSED, WHY_EMPTY, WHY_NO_ROOM, WHY_TOO_MANY };
enum { SAY_NONE, SAY_WAITING, SAY_VISITED, SAY_WRONG, SAY_NO_NET };

static int    is_open, page, shown;     // `shown` is the page on screen while another one is wanted
static int    from;                     // where Back goes from the countries: P_SOURCES or P_NONE
static float  anim, pageA, btnA[3], actA, rowA[3];
static int    btn;                      // the button in focus
static int    inList, at, act;          // or the tile or line, and which of its two actions
static float  scroll, scrollV;
static Uint32 openedAt, okAt, scanAt;
static int    scanning;                 // 1 = the store reads, 2 = it has counted and waits for the choice
static int    known, typed, why, said, saying, kept, armed;
static float  sayA;
static GLuint tex;
static char   shownAddress[96], host[128];
static LivePaste last;                  // what is being read, for "Try again"
// Our own copy of what the store counted: its one is gone as soon as the choice is made,
// and the page still has to fade.
static ScanGroup *group;
static int   *order, nGroup, nChannels, nCopies;
static float *tileA;

const char *live_add_number(int n, int english, char *dst, unsigned size) {
  char raw[16];
  unsigned w = 0;
  int len = snprintf(raw, sizeof raw, "%d", n < 0 ? 0 : n);
  for (int i = 0; i < len && w + 2 < size; i++) {
    if (i && (len - i) % 3 == 0) dst[w++] = english ? ',' : '.';
    dst[w++] = raw[i];
  }
  dst[w] = 0;
  return dst;
}
static const char *number(int n) {
  static char b[4][20]; static int i;
  i = (i + 1) & 3;
  return live_add_number(n, settings_lang_english(), b[i], sizeof b[i]);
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
  inList = p == P_CHOOSE || p == P_SOURCES; at = 0;
}
static void freeGroups(void) { free(group); free(order); free(tileA); group = NULL; order = NULL; tileA = NULL; nGroup = 0; }

static void phonePage(void) {
  PhoneWords w = { i18n("Channels for your TV"),
                   i18n("Paste what you were given: a link, or an address with a username and password. It goes straight to your TV and stays there."),
                   i18n("Link or login"), i18n("Send to TV"),
                   i18n("There is no link and no login in that. Copy all of it again and paste it here."),
                   i18n("Sent"), i18n("Your TV is reading the channels. Choose the ones you want there."),
                   i18n("This page is closed. Open the card on the TV again and scan its new code."),
                   i18n("Send something else") };
  go(P_PHONE);
  openedAt = SDL_GetTicks();
  if (phone_link_address()[0]) { said = phone_link_visited() ? SAY_VISITED : SAY_WAITING; return; }
  shownAddress[0] = 0;
  if (phone_link_start(&w)) {
    if (qr_tex(&tex, phone_link_address())) snprintf(shownAddress, sizeof shownAddress, "%s", phone_link_address() + 7);
    else phone_link_stop();
  }
  said = saying = shownAddress[0] ? SAY_WAITING : SAY_NO_NET; sayA = 1.0f;
}

static void opens(void) {
  if (is_open) return;
  live_store_start();
  is_open = 1; scanning = 0; okAt = openedAt = SDL_GetTicks(); from = P_NONE;
  scroll = scrollV = pageA = 0.0f; shown = P_NONE;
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

// ------------------------------------------------------------- reading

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

static void chosen(void) {        // the store has counted: our copy, with what is likely wanted ticked
  ScanGroup *g;
  char region[3] = "";
  int home, n = live_scan_groups(&g, &nChannels, &nCopies), w = 0, on = 0;
  freeGroups();
  group = malloc(sizeof *group * (size_t)(n + 1)); order = malloc(sizeof *order * (size_t)(n + 1)); tileA = calloc((size_t)n + 1, sizeof *tileA);
  if (!group || !order || !tileA || !n) { freeGroups(); live_scan_drop(); fail(n ? WHY_NO_ROOM : WHY_EMPTY); return; }
  nGroup = n;
  memcpy(group, g, sizeof *group * (size_t)n);
  showcase_region_read(region);
  home = live_country_of_code(region);
  for (int i = 0; i < n; i++) on += group[i].on;
  if (!on) for (int i = 0; i < n; i++) if (n == 1 || (home >= 0 && group[i].country == home)) { group[i].on = 1; on++; }
  // What is ticked comes first, so that nobody has to look for it among eighty countries.
  for (int i = 0; i < n; i++) if (group[i].on) order[w++] = i;
  for (int i = 0; i < n; i++) if (!group[i].on) order[w++] = i;
  scanning = 2;
  go(P_CHOOSE);
  if (n == 1) inList = 0;
}
static int wanted(int *channels) {
  int n = 0, c = 0;
  for (int i = 0; i < nGroup; i++) if (group[i].on) { n++; c += group[i].n; }
  if (channels) *channels = c;
  return n;
}
static void keep(void) {
  ScanGroup *g;
  int c, n = live_scan_groups(&g, NULL, NULL);
  if (scanning != 2 || !wanted(&c) || n != nGroup) return;
  for (int i = 0; i < n; i++) g[i].on = group[i].on;
  live_scan_keep();
  scanning = 0;
  if (from == P_SOURCES) { go(P_SOURCES); return; }
  kept = c;
  close_();
}

// ------------------------------------------------------------- the keys

static int nList(void) { return page == P_CHOOSE ? nGroup : page == P_SOURCES ? live_sources() : 0; }
static const Grid *grid(int p) { return p == P_SOURCES ? &LINES : &TILES; }

static int buttons(const char *w[3]) {
  int n = 0, c;
  static char keepWord[80];
  switch (shown) {
    case P_PHONE: w[n++] = "Type it here instead"; break;
    case P_READING: w[n++] = "Cancel"; break;
    case P_FAILED:
      if (why == WHY_TOO_MANY) { w[n++] = "My channels"; break; }
      w[n++] = "Try again"; w[n++] = "Type it here instead"; break;
    case P_CHOOSE: {
      int k = wanted(&c);
      if (k) snprintf(keepWord, sizeof keepWord, i18n(c == 1 ? "Keep %s channel" : "Keep %s channels"), number(c));
      else snprintf(keepWord, sizeof keepWord, "%s", i18n("Choose at least one"));
      w[n++] = keepWord;
      if (nGroup > 1) w[n++] = k == nGroup ? "Choose none" : "Choose all";
      break; }
    case P_SOURCES: w[n++] = "Add channels"; w[n++] = live_store_busy() ? "Reading\xE2\x80\xA6" : "Read all again"; break;
    default: break;
  }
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
    case P_CHOOSE:
      if (!b) { keep(); break; }
      { int on = wanted(NULL) != nGroup; for (int i = 0; i < nGroup; i++) group[i].on = on; }
      break;
    case P_SOURCES:
      if (!b) phonePage(); else if (!live_store_busy()) live_store_refresh(1);
      break;
    default: break;
  }
}
static void choose(void) {      // OK on a tile or on a line
  if (page == P_CHOOSE) { group[order[at]].on ^= 1; return; }
  if (!act) {
    const LiveSource *s = live_source(at);
    if (!s || !live_scan_source(at)) return;
    live_add_name(s->url, s->kind, host, sizeof host);
    scanning = 1; known = 1; from = P_SOURCES; scanAt = SDL_GetTicks();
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
  if (page == P_CHOOSE && inList && at / g->cols >= g->rows && wanted(NULL)) { inList = 0; btn = 0; return; }
  if (page == P_READING || page == P_CHOOSE) {
    live_scan_drop(); scanning = 0;
    if (from == P_SOURCES) { go(P_SOURCES); return; }
  }
  close_();
}

void live_add_event(const SDL_Event *e) {
  const Grid *g = grid(page);
  const char *w[3];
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
    if (e->key.repeat || since < (inList && page == P_CHOOSE ? 120u : 400u)) return;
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

static void listen_(void) {
  static char text[PHONE_TEXT_MAX];
  Uint32 now = SDL_GetTicks();
  int r;
  if (shownAddress[0] && phone_link_take(text, sizeof text)) {
    int ok = begin(text);
    printf("[live] a text of %d characters from the phone: %s\n", (int)strlen(text), ok ? "understood" : "no link and no login"); fflush(stdout);
    memset(text, 0, sizeof text);
    phone_link_answer(ok);
    typed = 0; openedAt = now;
    if (ok) { if (field_is_open()) field_dismiss(); } else said = SAY_WRONG;
  }
  if (said == SAY_WAITING && phone_link_visited()) said = SAY_VISITED;
  r = field_result();
  if (r == FIELD_READY && field_text()[0]) {
    int ok = begin(field_text());
    printf("[live] typed, %d characters: %s\n", (int)strlen(field_text()), ok ? "understood" : "no link and no login"); fflush(stdout);
    // LG's keyboard drops what is pasted into it after 31 characters (phone_link.h).
    typed = strlen(field_text()) == 31 ? 2 : 1;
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
    if (now - openedAt > LA_OPEN_MS && !field_is_open()) close_();
  }
  if (is_open) field_update(dt);
  anim = anim_policy_reduced ? (float)is_open : anim_ramp(anim, is_open ? 1.0f : 0.0f, dt, 260.0f);
  if (!is_open && anim <= 0.0f && group) freeGroups();
  // One page at a time: the old one leaves before the new one comes.
  if (is_open && page != shown) {
    pageA = anim_policy_reduced || shown == P_NONE ? 0.0f : anim_ramp(pageA, 0.0f, dt, 130.0f);
    if (pageA <= 0.0f) {
      shown = page; scroll = scrollV = 0.0f; g = grid(shown);
      for (int i = 0; i < 3; i++) btnA[i] = !inList && i == btn ? 1.0f : 0.0f;
      for (int i = 0; i < nGroup; i++) tileA[i] = inList && shown == P_CHOOSE && order[i] == order[at] ? 1.0f : 0.0f;
    }
  } else if (is_open) pageA = anim_policy_reduced ? 1.0f : anim_ramp(pageA, 1.0f, dt, 220.0f);
  sayA = anim_ramp(sayA, said == saying ? 1.0f : 0.0f, dt, 160.0f);
  if (said != saying && (sayA <= 0.0f || anim_policy_reduced)) saying = said;
  for (int i = 0; i < 3; i++) btnA[i] = anim_spring(btnA[i], !inList && i == btn ? 1.0f : 0.0f, dt, NV_SPRING_FOCUS);
  if (shown == P_CHOOSE) for (int i = 0; i < nGroup; i++) tileA[i] = anim_spring(tileA[i], inList && i == at ? 1.0f : 0.0f, dt, NV_SPRING_FOCUS);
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
static void code(float a) {
  TxtLine l;
  if (!shownAddress[0]) return;
  gfx_color((GfxRect){ LA_QR_X, LA_QR_Y, LA_QR, LA_QR }, 0.05f, 1, 1, 1, a);
  gfx_tex_aspect_current = 0.0f;
  gfx_rect((GfxRect){ LA_QR_X + 8, LA_QR_Y + 8, LA_QR - 16, LA_QR - 16 }, tex, GFX_SNAP, 0, 0, 0, 0, 0, 0, 0, a);
  l = txt_line_cut(TXT_CAPTION, shownAddress, 169, 168, 173, 255, LA_QR + 80.0f);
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
    y = step(3, "Choose the countries you want here on the TV.", y, a);
  }
  if (saying) txt_block(TXT_DK_SUB, i18n(SAY[saying]), warm ? 255 : 184, warm ? 196 : 186, warm ? 107 : 194,
                        LA_X, y + 14.0f, 800.0f, 40.0f, a * anim_smooth(sayA), 3);
  code(a);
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
  static const char *const WHAT[] = { "No answer from %s", "%s didn't accept the login", "No channels at %s", "No room for the channels of %s", "There is no room for %s" };
  static const char *const DO[] = {
    "Check that the address is right and whole. If it is, the service may be down for a moment.",
    "Check the username and the password. Some services only take one TV at a time, and a login can run out.",
    "The address answers, but what it sends is no channel list. Check that you copied the right link.",
    "The TV has no free space left for the list. Remove an app you don't use, and try again.",
    "Live TV keeps eight links and logins. Remove one under My channels first." };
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
  if (why != WHY_TOO_MANY) code(a);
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

static void drawChoose(float a) {
  const Grid *g = &TILES;
  char s[400];
  int countries = 0;
  for (int i = 0; i < nGroup; i++) countries += group[i].country >= 0;
  snprintf(s, sizeof s, i18n(nChannels == 1 ? "%s channel" : "%s channels"), number(nChannels));
  title(s, a);
  s[0] = 0;
  if (known) snprintf(s, sizeof s, "%s ", host);
  else if (nCopies > 0) snprintf(s, sizeof s, i18n("%s more were copies in another quality. They are kept behind the same channel."), number(nCopies));
  if (known) snprintf(s, sizeof s, i18n("From %s."), host);
  { size_t k = strlen(s);
    if (nGroup > 1) snprintf(s + k, sizeof s - k, "%s%s", k ? " " : "", i18n(countries * 2 > nGroup ? "Which countries do you want?" : "Which groups do you want?")); }
  txt_draw_alpha(txt_line_cut(TXT_DK_LABEL, s, 221, 220, 225, 255, LA_W), LA_X, LA_LEAD_Y, a);
  crop(g);
  for (int i = 0; i < nGroup; i++) {
    const ScanGroup *q = &group[order[i]];
    GfxRect r = { LA_X + (float)(i % g->cols) * g->dx, g->y + (float)(i / g->cols) * g->dy - scroll, g->w, g->h };
    float f = tileA[i], k = a;
    int c = q->on ? 255 : 196;
    if (r.y + r.h < g->y - 20.0f || r.y > g->y + (float)g->rows * g->dy) continue;
    gfx_color(r, 26.0f / r.h, 1, 1, 1, (q->on ? 0.20f : 0.08f) * k);
    if (f > 0.01f && !eyes_card(r, 26.0f / r.h, f, k)) gfx_ring_outside(r, 26.0f / r.h, 0.0f, 5.0f, 1, 1, 1, f * k);
    if (f > 0.5f) eyes_watch(r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    txt_draw_alpha(txt_line_cut(TXT_DK_CARD, i18n(q->name), c, c, c, 255, r.w - 92.0f), r.x + 28.0f, r.y + 30.0f, k);
    snprintf(s, sizeof s, i18n(q->n == 1 ? "%s channel" : "%s channels"), number(q->n));
    c = q->on ? 226 : 172;
    txt_draw_alpha(txt_line_cut(TXT_DK_SUB, s, c, c, c, 255, r.w - 56.0f), r.x + 28.0f, r.y + 82.0f, k);
    if (q->on) gfx_icon((GfxRect){ r.x + r.w - 56.0f, r.y + 26.0f, 32, 32 }, "check", 0.33f, 0.84f, 0.55f, k);
    if (is_open && page == shown) pointer_target(r.x, r.y, r.w, r.h, pointList, NULL, i, 0);
  }
  gfx_no_crop();
  bar(g, nGroup, a);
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
    const char *word[2] = { "Countries", armed && i == at ? "OK again to remove" : "Remove" };
    if (!q || y + g->h < g->y - 20.0f || y > g->y + (float)g->rows * g->dy) continue;
    live_add_name(q->url, q->kind, names, sizeof names);
    txt_draw_alpha(txt_line_cut(TXT_DK_CARD, names, 250, 250, 252, 255, 1080.0f), LA_X, y + 12.0f, a);
    keptNames(q, names, sizeof names); readWhen(q, when, sizeof when);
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
  const char *w[3];
  float x = LA_X;
  int n;
  if (anim < 0.01f) return;
  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0, 0.024f, 0.023f, 0.035f, a);
  if (p > 0.01f) {
    switch (shown) {
      case P_PHONE:   drawPhone(p); break;
      case P_READING: drawReading(p, now); break;
      case P_FAILED:  drawFailed(p); break;
      case P_CHOOSE:  drawChoose(p); break;
      case P_SOURCES: drawSources(p); break;
      default: break;
    }
    n = buttons(w);
    if (shown == P_READING) x = (NV_SCREEN_W - txt_line(TXT_TW_WORD, i18n(w[0]), 236, 237, 241, 255).w - 72.0f) * 0.5f;
    for (int i = 0; i < n; i++) {
      float k = pill(x, LA_BTN_Y, LA_BTN_H, w[i], btnA[i], p);
      if (is_open && page == shown) pointer_target(x, LA_BTN_Y, k, LA_BTN_H, pointButton, NULL, i, 0);
      x += k + 16.0f;
    }
    if (shown == P_CHOOSE && inList && at / TILES.cols >= TILES.rows && wanted(NULL)) {
      TxtLine l = txt_line(TXT_DK_SUB, i18n("Back goes to the button"), 169, 168, 173, 255);
      txt_draw_alpha(l, x + 16.0f, LA_BTN_Y + (LA_BTN_H - l.h) * 0.5f, p);
    }
  }
  field_draw(now);
}
