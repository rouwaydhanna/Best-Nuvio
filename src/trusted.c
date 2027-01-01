// See trusted.h.
#include "trusted.h"
#include "addons.h"
#include "anim.h"
#include "data.h"
#include "gfx.h"
#include "lang.h"
#include "layout.h"
#include "live_store.h"
#include "net.h"
#include "pointer.h"
#include "settings.h"
#include "text.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FILE_ "servers.txt"       // "proven", and "allow HOST" per line
#define MAX   32

static NetServer all[MAX];
static int n;
static unsigned seen;
static char about[96];            // the server the alert is about

static int under(const char *host, const char *name) {
  const size_t h = strcspn(host, ":"), k = strlen(name);
  return h >= k && !strncmp(host + h - k, name, k) && (h == k || host[h - k - 1] == '.');
}
int trusted_ours(const char *host) {
  static const char *const O[] = { "trakt.tv", "torbox.app", "real-debrid.com", "themoviedb.org", "tmdb.org", "strem.io", "metahub.space",
    "nuvio.tv", "supabase.co", "nordvpn.com", "github.com", "githubusercontent.com", "lge.com", "seekr.tv", "simkl.com", "mdblist.com",
    "premiumize.me", "alldebrid.com", "apple.com", "imdb.com" };
  for (size_t i = 0; i < sizeof O / sizeof *O; i++) if (under(host, O[i])) return 1;
  return 0;
}

void trusted_start(const char *dirArt) {
  char roots[600], *t = data_read(FILE_), *ctx = NULL;
  int proven = 0;
  for (char *l = t ? strtok_r(t, "\r\n", &ctx) : NULL; l; l = strtok_r(NULL, "\r\n", &ctx)) {
    if (!strcmp(l, "proven")) proven = 1;
    else if (!strncmp(l, "allow ", 6) && !trusted_ours(l + 6)) net_server_allow(l + 6, 1);
  }
  free(t);
  snprintf(roots, sizeof roots, "%s/net/roots.pem", dirArt);
  net_check(settings_server_check());
  net_check_start(roots, proven);
  n = net_servers(all, MAX); seen = net_servers_version();
}
void trusted_step(void) {
  static char last[MAX * 104 + 16];
  char text[sizeof last];
  const unsigned v = net_servers_version();
  size_t k;
  if (v == seen) return;
  seen = v;
  n = net_servers(all, MAX);
  k = (size_t)snprintf(text, sizeof text, "%s", net_check_proven() ? "proven\n" : "");
  for (int i = 0; i < n; i++) if (all[i].allowed) k += (size_t)snprintf(text + k, sizeof text - k, "allow %s\n", all[i].host);
  if (!strcmp(text, last)) return;
  snprintf(last, sizeof last, "%s", text);
  data_write(FILE_, text);
}
int trusted_count(int *allowed) {
  int r = 0;
  if (allowed) *allowed = 0;
  for (int i = 0; i < n; i++) if (all[i].allowed) { if (allowed) ++*allowed; } else r++;
  return r;
}

// "https://a.b:1/x" and "a.b:1"
static int same(const char *url, const char *host) {
  const char *h = strstr(url, "://");
  size_t k = strlen(host);
  if (!h || strncmp(url, "https", 5)) return 0;
  return !strncasecmp(h + 3, host, k) && (!h[3 + k] || strchr("/?#", h[3 + k]) || !strncmp(h + 3 + k, ":443", 4));
}
// Who it is for the person: the add-on's name, or its address.
static const char *nameOf(const NetServer *s, int *matters) {
  *matters = 1;
  for (int i = 0; i < addons_n(); i++) if (same(addons_base(i), s->host) || same(addons_base(i), s->from)) return addons_name(i);
  for (int i = 0; i < live_sources(); i++) { const LiveSource *l = live_source(i); if (l && (same(l->url, s->host) || same(l->url, s->from))) return s->host; }
  *matters = trusted_ours(s->host) || trusted_ours(s->from);
  return s->host;
}
static const char *whyText(int why) {
  switch (why) {
    case NET_WHY_EXPIRED: return "Its certificate has run out";
    case NET_WHY_EARLY:   return "Its certificate isn't valid yet";
    case NET_WHY_NAME:    return "Its certificate is for another name";
    case NET_WHY_SELF:    return "It made its own certificate";
    case 0:               return "Not seen since you allowed it";
    default:              return "Nobody known vouches for it";
  }
}
int trusted_notice(char *id, unsigned nId, char *title, unsigned nTitle, char *text, unsigned nText) {
  int dates = 0;
  about[0] = 0;
  // Several that are out of date at once: that is the clock of the TV.
  for (int i = 0; i < n; i++) dates += !all[i].allowed && (all[i].why == NET_WHY_EXPIRED || all[i].why == NET_WHY_EARLY);
  if (dates >= 3) {
    snprintf(id, nId, "servers:clock");
    snprintf(title, nTitle, "%s", i18n("Is the TV's clock right?"));
    snprintf(text, nText, "%s", i18n("Several servers look out of date at once, so Roroflix doesn't talk to them. Set the date and time in the TV's own settings."));
    return 1;
  }
  for (int i = 0; i < n; i++) {
    int matters, ours;
    const char *name;
    if (all[i].allowed) continue;
    name = nameOf(&all[i], &matters);
    if (!matters) continue;
    ours = trusted_ours(all[i].host);
    snprintf(id, nId, "servers:%.60s", all[i].host);
    snprintf(title, nTitle, i18n("%s can't prove who it is"), name);
    snprintf(text, nText, "%s. %s", i18n(whyText(all[i].why)), i18n(ours ?
             "Somebody may be in between, so Roroflix sends it nothing. It tries again by itself." :
             "Roroflix sends it nothing until that is put right. Allow it only if you know why."));
    if (!ours) snprintf(about, sizeof about, "%s", all[i].host);
    return 1;
  }
  return 0;
}
int trusted_can_allow(void) { return about[0] != 0; }
void trusted_allow(void) {
  if (!about[0]) return;
  net_server_allow(about, 1);
  about[0] = 0;
  trusted_step();
  addons_probe_manifests();
}

// --- the card -----------------------------------------------------------------
#define TC_W   1000.0f
#define TC_PAD   56.0f
#define TC_ROW   84.0f
#define SHOWN     6
static int is_open, focus;                  // the last one is Close
static float anim, top, focusA[MAX + 1];
static Uint32 okAt;
static NetServer list[MAX];                 // as it was when the card opened: nothing moves under the thumb
static int nList;

int  trusted_card_is_open(void) { return is_open; }
void trusted_card_open(void) {
  if (is_open) return;
  trusted_step();
  nList = n; memcpy(list, all, sizeof list);
  is_open = 1; focus = 0; top = 0; okAt = SDL_GetTicks();
  memset(focusA, 0, sizeof focusA); focusA[0] = 1.0f;
}
static void close_(void) { is_open = 0; }
void trusted_card_dismiss(void) { close_(); anim = 0.0f; }
static void turn(int i) {
  if (trusted_ours(list[i].host)) return;
  list[i].allowed = !list[i].allowed;
  net_server_allow(list[i].host, list[i].allowed);
  trusted_step();
  if (list[i].allowed) addons_probe_manifests();
}
void trusted_card_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!is_open || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE) { close_(); return; }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    Uint32 now = SDL_GetTicks(), since = now - okAt;      // the OK that opened the card may still be down
    okAt = now;
    if (e->key.repeat || since < 400u) return;
    if (focus == nList) close_(); else turn(focus);
    return;
  }
  if (k == SDLK_UP && focus > 0) focus--;
  if (k == SDLK_DOWN && focus < nList) focus++;
}
void trusted_card_update(float dt) {
  static float aim;                         // the row at the top
  if (focus < nList) { if ((float)focus < aim) aim = (float)focus; if ((float)focus > aim + SHOWN - 1) aim = (float)(focus - SHOWN + 1); }
  if (!is_open && anim <= 0.0f) aim = 0.0f;
  top = anim_spring(top, aim, dt, NV_SPRING_SCROLL);
  anim = anim_spring(anim, is_open ? 1.0f : 0.0f, dt, NV_SPRING_SCREEN);
  if (!is_open && anim < 0.004f) anim = 0.0f;
  for (int i = 0; i <= nList; i++) focusA[i] = anim_spring(focusA[i], i == focus ? 1.0f : 0.0f, dt, NV_SPRING_FOCUS);
}
static void pointAt(int i, int unused) { (void)unused; focus = i; }

void trusted_card_draw(void) {
  const int rows = nList < 1 ? 1 : nList > SHOWN ? SHOWN : nList;
  const float a = anim_smooth(anim), h = TC_PAD * 2 + 150.0f + TC_ROW * (float)rows + 84.0f;
  const float x = (NV_SCREEN_W - TC_W) * .5f, y = (NV_SCREEN_H - h) * .5f + (1.0f - a) * 30.0f;
  const float tx = x + TC_PAD, tw = TC_W - 2 * TC_PAD, ry = y + TC_PAD + 150.0f, by = y + h - TC_PAD - 64.0f;
  TxtLine l;
  if (anim < .01f) return;
  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0, 0, 0, 0, .68f * a);
  gfx_color((GfxRect){ x, y, TC_W, h }, 28.0f / h, .075f, .078f, .088f, a);   // as phone_card.c
  l = txt_line(TXT_TITLE3, i18n("Blocked servers"), 246, 248, 255, 255);
  txt_draw_alpha(l, tx, y + TC_PAD - 6.0f, a);
  txt_block(TXT_BODY, i18n("These can't prove who they are, so Roroflix sends them nothing. OK allows one. Do that only if you know why."), 200, 203, 212, tx, y + TC_PAD + 54.0f, tw, 34.0f, a, 2);
  for (int i = 0; i < nList; i++) {
    const float at = (float)i - top, on = focusA[i], ours = (float)trusted_ours(list[i].host);
    const float in = at < 0 ? 1.0f + at * 2.0f : at > SHOWN - 1 ? 1.0f - (at - (SHOWN - 1)) * 2.0f : 1.0f, ra = a * (in < 0 ? 0 : in);
    const GfxRect r = { tx - 20.0f, ry + at * TC_ROW, tw + 40.0f, TC_ROW - 8.0f };
    const char *state = i18n(ours > 0 ? "Never allowed" : list[i].allowed ? "Allowed" : "Blocked");
    TxtLine s;
    if (ra < .01f) continue;
    gfx_color(r, 16.0f / r.h, 1, 1, 1, anim_mix(0.0f, .12f, on) * ra);
    s = txt_line(TXT_CALLOUT, state, 255, 255, 255, 255);
    txt_draw_alpha(s, r.x + r.w - 20.0f - s.w, r.y + (r.h - s.h) * .5f, (list[i].allowed ? .95f : .6f) * ra);
    l = txt_line_cut(TXT_CALLOUT, list[i].host, 238, 240, 246, 255, tw - s.w - 40.0f);
    txt_draw_alpha(l, tx, r.y + 9.0f, ra);
    l = txt_line_cut(TXT_CAPTION, i18n(whyText(list[i].why)), 160, 164, 174, 255, tw - s.w - 40.0f);
    txt_draw_alpha(l, tx, r.y + 42.0f, ra);
    if (is_open && in >= 1.0f) pointer_target(r.x, r.y, r.w, r.h, pointAt, NULL, i, 0);
  }
  { const float on = focusA[nList];
    TxtLine rest = txt_line(TXT_BODY, i18n("Close"), 236, 237, 241, 255), lit = txt_line(TXT_BODY, i18n("Close"), 20, 20, 24, 255);
    const float w = rest.w + 56.0f;
    gfx_color((GfxRect){ tx, by, w, 64.0f }, NV_RADIUS_PILL, 1, 1, 1, anim_mix(.10f, .97f, on) * a);
    txt_draw_alpha(rest, tx + 28.0f, by + (64.0f - rest.h) * .5f, a * (1.0f - on));
    txt_draw_alpha(lit, tx + 28.0f, by + (64.0f - lit.h) * .5f, a * on);
    if (is_open) pointer_target(tx, by, w, 64.0f, pointAt, NULL, nList, 0); }
}
