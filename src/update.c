// UPDATE card — "1.0.54 is out, and this is what changed".
//
// WHY IT EXISTS: the app is installed by hand (.ipk via the Homebrew Channel,
// .wgt signed by the user) and there is no store to notify. Whoever installed
// 1.0.50 stays on it until they read GitHub on their own — and the reports of
// an already fixed defect ("still doing the same thing") are partly this.
//
// WHERE IT COMES FROM: the repository's latest release, through GitHub's public
// API (60 queries per hour per IP without a token — one per app opening does not
// come close). `tag_name` gives the version, `body` is the notes in Markdown.
// The notes are shown as text: "##" headings become section lines, "- **x**"
// becomes "• x", the rest of the markup drops. The "## Notes" section (how to
// install) and what comes after it are left out: it is boilerplate on every
// release.
//
// ONCE PER VERSION: the marker file stores the tag shown. New release, new tag,
// new card; the same one does not come back.
//
// The sibling is whatsnew.c: same central card, same closing rule.
#include "update.h"
#include "data.h"
#include "net.h"
#include "gfx.h"
#include "buttons.h"
#include "text.h"
#include "anim.h"
#include "layout.h"
#include "lang.h"
#include "settings.h"
#include "app_id.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef NV_VERSION
#define NV_VERSION "dev"
#endif

// Best Nuvio: the feed upstream uses (betternuvio.vercel.app/releases/latest.json)
// announces and installs Better Nuvio builds, not this fork's. The update check
// stays OFF until this fork has its own feed; build with
// -DNV_ATUALIZACAO_URL='"https://.../latest.json"' to turn it back on.
#ifdef NV_UPDATE_URL
#define AT_URL   NV_UPDATE_URL
#else
#define AT_URL   ""
#endif
#define AT_FILE   "atualizacao-vista.txt"
#define AT_PAGE "https://betternuvio.vercel.app/apps.json"
#define AT_APPID  NV_APP_ID
#define AT_LUNA_PUB "/usr/bin/luna-send-pub"
#define AT_LOG_INST "/tmp/nuvio-instalar.log"
#define AT_HB_DIR   "/media/developer/apps/usr/palm/applications/org.webosbrew.hbchannel"

#define AT_W        1240.0f
#define AT_H         760.0f
#define AT_X        ((NV_SCREEN_W - AT_W) * 0.5f)
#define AT_Y        ((NV_SCREEN_H - AT_H) * 0.5f)
#define AT_PAD        64.0f
#define AT_OPEN_MS   280.0f
#define AT_CLOSE_MS  160.0f
// Stored NOTES lines (section, paragraph or item). It was 14, and with the notes
// not scrolling that did not matter: the card already cut off before. Now the
// notes area scrolls, so the ceiling only protects the buffer.
#define AT_LINES_MAX  48
#define AT_LEADING    34.0f
// FIXED FOOTER: the buttons (or the page's address) live in the card's last
// AT_FOOTER_H px and the notes NEVER go down to there. See update_draw.
#define AT_FOOTER_H  132.0f
// One up/down press scrolls three lines of notes.
#define AT_STEP     (AT_LEADING * 3.0f)
// Lines per item. With scrolling there is no reason to cut an item in the
// middle; the ceiling only keeps a giant paragraph from becoming a wall.
#define AT_ITEM_LINES 8

static SDL_mutex *mtx;
static SDL_Thread *thread;
static int fired, ready, is_open, shown;
static float entry;
static char tagNew[32];          // "1.0.54", empty if there is nothing newer
static char ratings[6144];          // text already cleaned, lines separated by \n
// URL of the release's .ipk. Empty when the release did not attach one (or when
// this target does not know how to install, and then it is not even looked for).
static char ipkUrl[512];
static char ipkHash[80];          // sha256 in hex; empty when the release does not say

// INSTALLING FROM INSIDE THE APP only exists on webOS, and the reason is
// platform-related: here the app runs as ROOT (webosbrew) and reaches luna-send,
// which is what talks to the appInstallService. On Tizen the .wgt lives in an
// isolated browser runtime, with no API to install a widget — there the card
// stays only a notice. On Mac there is nothing to install.
//
// THE CAPTURE NEEDS THE CASE OF THE LG RUNNING ON THE MAC. This card only exists
// when there is a new version, and the branch with buttons and bar only exists
// where there is an installer — that is, photographing it for real would
// require holding a release, a TV and the Homebrew Channel at the same time.
// NV_AT_INSTALLS is the only way for the harness to reach that branch; it is NOT
// defined by any product build (see tools/env.sh and tools/arm.sh), only by
// tests/update_shot.sh.
#if defined(NV_AT_INSTALLS)
#define AT_INSTALLS NV_AT_INSTALLS
#elif !defined(__EMSCRIPTEN__) && !defined(__APPLE__) && !defined(__ANDROID__)
#define AT_INSTALLS 1
#else
#define AT_INSTALLS 0
#endif

enum { AT_STOPPED = 0, AT_DOWNLOADING, AT_INSTALLING, AT_READY, AT_FAILED };
// How far the installer has gone (0..100) and what step it is on. Both come from
// the service's own log, which publishes `progress` and `statusText` on every
// round — without that the screen would sit on a frozen phrase for two minutes,
// which is exactly the time when the person thinks it hung.
static float instPct;
static char  instStep[48];
static int state;
static int focus;                  // 0 = "Update now", 1 = "Later"
// SCROLLING THE NOTES. Report from mackojanko (Samsung Tizen 6.0, 1.4.5): "when
// the notice appears I can't scroll down and I don't see the update button". The
// notes of 1.4.4 and 1.4.5 are long, and the drawing loop only stopped STARTING items near the
// footer — the last item, with up to 3 lines, went down over the buttons (and, on
// Tizen, over the address and the "OK to close"), and up/down did nothing. Now
// the footer is fixed, the notes are clipped in the top area and up/down scroll
// that area. `scrollTarget` is where the remote sent it, `rolar` is where the
// drawing is (it moves toward the target); `ratingsH` is the height of the whole
// text measured in the previous frame and `viewH` that of the visible window.
static float scroll, scrollTarget, ratingsH, viewH;
static SDL_Thread *threadInst;

const char *update_new(void) { return tagNew; }
int update_is_open(void) { return is_open; }

// "1.0.54" > "1.0.53"? Compares number by number; what is not a number is 0.
static int moreNew(const char *a, const char *b) {
  while (*a || *b) {
    long in = strtol(a, (char **)&a, 10), nb = strtol(b, (char **)&b, 10);
    if (in != nb) return in > nb;
    if (*a == '.') a++;
    if (*b == '.') b++;
    if (!*a && !*b) break;
    if ((*a && *a != '.' && (*a < '0' || *a > '9')) ||
        (*b && *b != '.' && (*b < '0' || *b > '9'))) break;
  }
  return 0;
}

// Copies the value of the JSON string `chave` decoding escapes for real —
// js_text swaps \n for a space, and here the LINE BREAK is the structure of the
// notes. \uXXXX becomes a space (emoji in the notes do not deserve a UTF-16
// decoder).
static int textJson(const char *body_text, const char *key2, char *dst, size_t size) {
  char search[64];
  const char *p;
  size_t k = 0;
  snprintf(search, sizeof search, "\"%s\":", key2);
  p = strstr(body_text, search);
  if (!p) return 0;
  p += strlen(search);
  while (*p == ' ') p++;
  if (*p != '"') return 0;
  p++;
  while (*p && *p != '"' && k + 1 < size) {
    if (*p == '\\') {
      p++;
      if (*p == 'n') dst[k++] = '\n';
      else if (*p == 'r' || *p == 't') { /* nothing */ }
      else if (*p == 'u') { int q; dst[k++] = ' '; for (q = 0; q < 4 && p[1]; q++) p++; }
      else if (*p) dst[k++] = *p;
      if (*p) p++;
      continue;
    }
    dst[k++] = *p++;
  }
  dst[k] = 0;
  return 1;
}

// The .ipk INSIDE assets[]. textJson finds the FIRST occurrence of a key and
// serves for "tag_name"/"body", which are at the root; here the key repeats once
// per attachment (the .ipk and the .wgt) and what decides is the SUFFIX. Hence
// the loop: it sweeps all occurrences and keeps the one ending in ".ipk".
// SUFFIX OF THE ATTACHMENT THIS BUILD MUST DOWNLOAD.
//
// Since v1.1.0 the release carries TWO .ipk — the normal one and the
// "-highcache" one, which only changes the texture ceiling (NV_TEX_MB_FIXED). The
// package id and the version are the SAME in both, so installing one over the
// other swaps the variant without saying anything.
//
// And that is what was happening: findIpk returned the FIRST attachment ending
// in ".ipk", and GitHub lists in alphabetical order, where "_arm-highcache.ipk"
// comes before "_arm.ipk" ('-' is less than '.'). That is, "Update now"
// installed the highcache on EVERY LG, including whoever never chose it.
//
// TWO NAMES PER VARIANT, since 20/09/2026. Releases 1.3.1 and 1.3.2 uploaded the
// attachments as "NuvioTV-1.3.N-webos.ipk" / "-webos-highcache.ipk" — a more
// readable name, but "-webos.ipk" does not end in "_arm.ipk", so every normal LG
// was left WITHOUT the "Atualizar agora" (Update now) button for two versions
// (the highcache did not notice: "-webos-highcache.ipk" still ends in
// "-highcache.ipk"). 1.3.3 goes back to the contract name, and this code now
// accepts both so the next pretty name does not break it again. The rule that
// does not change: the normal one NEVER matches a name that has "highcache".
#ifdef NV_TEX_MB_FIXED
#  define AT_SUFFIX "-highcache.ipk"
#  define AT_SUFFIX2 "-highcache.ipk"
#else
#  define AT_SUFFIX "_arm.ipk"
#  define AT_SUFFIX2 "-webos.ipk"
#endif

static int endsEm(const char *s, size_t n, const char *suffix) {
  size_t k = strlen(suffix);
  if (n >= k && !strncmp(s + n - k, suffix, k)) return 1;
  k = strlen(AT_SUFFIX2);
  return n >= k && !strncmp(s + n - k, AT_SUFFIX2, k);
}

// `sufixo` is mandatory. There is NO fallback for "any .ipk": a release without
// this variant's attachment is a reason NOT to offer the button and to send the
// person to the page — silently switching variants is precisely the defect.
static int findIpk(const char *body_text, char *dst, size_t size,
                   char *hash, size_t sizeHash, const char *suffix) {
  const char *p = body_text;
  const char *key2 = "\"browser_download_url\":";
  dst[0] = 0;
  if (hash && sizeHash) hash[0] = 0;
  while ((p = strstr(p, key2)) != NULL) {
    const char *ini;
    size_t n;
    p += strlen(key2);
    while (*p == ' ') p++;
    if (*p != '"') continue;
    ini = ++p;
    while (*p && *p != '"') p++;
    n = (size_t)(p - ini);
    if (n > 4 && n < size && endsEm(ini, n, suffix)) {
      memcpy(dst, ini, n); dst[n] = 0;
      // THE SAME ATTACHMENT'S SHA-256, and it is mandatory in practice: without it
      // the Homebrew Channel installer compares the computed hash against
      // `undefined` and answers `returnValue: false` with "Invalid file
      // checksum" — MEASURED on C9, and the file even ended up installed, which is
      // worse: success reported as failure.
      //
      // The field comes BEFORE browser_download_url inside the same attachment
      // (the order of GitHub's JSON is ... size, digest, download_count, ...,
      // browser_download_url), so the search goes BACKWARDS from the url. Going
      // forward would pick up the NEXT attachment's digest.
      if (hash && sizeHash) {
        const char *d = NULL, *q = body_text;
        while (q < ini) {
          const char *r = strstr(q, "\"digest\":");
          if (!r || r > ini) break;
          d = r; q = r + 8;
        }
        if (d) {
          d = strchr(d + 8, '"');
          if (d) {
            const char *e;
            d++;
            if (!strncmp(d, "sha256:", 7)) d += 7;   // only the hex matters
            e = strchr(d, '"');
            if (e && (size_t)(e - d) < sizeHash) {
              memcpy(hash, d, (size_t)(e - d)); hash[e - d] = 0;
            }
          }
        }
      }
      return 1;
    }
  }
  return 0;
}

// Notes Markdown -> screen lines. Returns in `dst`, lines separated by \n.
static void clearRatings(const char *md, char *dst, size_t size) {
  size_t k = 0;
  const char *p = md;
  int lines = 0;
  while (*p && k + 2 < size && lines < AT_LINES_MAX) {
    const char *end_pos = strchr(p, '\n');
    size_t n = end_pos ? (size_t)(end_pos - p) : strlen(p);
    char line[1024];
    size_t i, j = 0;
    if (n >= sizeof line) n = sizeof line - 1;
    memcpy(line, p, n); line[n] = 0;
    p = end_pos ? end_pos + 1 : p + n;
    // recorta espaco a direita
    while (n > 0 && (line[n - 1] == ' ' || line[n - 1] == '\r')) line[--n] = 0;
    if (!n) continue;
    if (!strncmp(line, "---", 3)) break;
    if (line[0] == '#') {
      const char *t = line;
      while (*t == '#') t++;
      while (*t == ' ') t++;
      // "Notes" is the fixed footer of every release: install, sign.
      if (!strncmp(t, "Notes", 5) || !strncmp(t, "Notas", 5)) break;
      // `t` points inside `linha`: snprintf on the same area has undefined
      // behavior and could corrupt the section title.
      { char title_text[sizeof line];
        snprintf(title_text, sizeof title_text, "%s", t);
        j = (size_t)snprintf(line, sizeof line, "\x01%s", title_text); }
      if (j >= sizeof line) j = sizeof line - 1;
    } else {
      char lim[1024];
      const char *s = line;
      if (*s == '-' || *s == '*') { s++; while (*s == ' ') s++; j = (size_t)snprintf(lim, sizeof lim, "\xe2\x80\xa2 "); }
      for (i = 0; s[i] && j + 4 < sizeof lim; i++) {
        if (s[i] == '*' || s[i] == '`') continue;
        lim[j++] = s[i];
      }
      lim[j] = 0;
      memcpy(line, lim, j + 1);
    }
    if (k + j + 1 >= size) break;
    memcpy(dst + k, line, j); k += j;
    dst[k++] = '\n';
    lines++;
  }
  dst[k] = 0;
}

static int threadQuery(void *arg) {
  char *body_text;
  char tag[48] = "", body[8192] = "";
  (void)arg;
  body_text = net_download(AT_URL, 12);
  if (!body_text) { printf("[update] no reply from GitHub\n"); fflush(stdout); }
  else {
    textJson(body_text, "tag_name", tag, sizeof tag);
    textJson(body_text, "body", body, sizeof body);
    // With no attachment for this build's variant, ipkUrl stays empty and
    // canInstall() returns 0: the card appears with only the page's URL.
    if (AT_INSTALLS) findIpk(body_text, ipkUrl, sizeof ipkUrl, ipkHash, sizeof ipkHash, AT_SUFFIX);
    free(body_text);
  }
  SDL_LockMutex(mtx);
  if (tag[0]) {
    const char *v = tag[0] == 'v' ? tag + 1 : tag;
    if (moreNew(v, NV_VERSION)) {
      snprintf(tagNew, sizeof tagNew, "%s", v);
      clearRatings(body, ratings, sizeof ratings);
    }
    printf("[update] installed %s, on GitHub %s%s\n", NV_VERSION, v,
           tagNew[0] ? " -- NEW" : "");
    fflush(stdout);
  }
  ready = 1;
  SDL_UnlockMutex(mtx);
  return 0;
}

// TELLS THE SYSTEM TO INSTALL the release's .ipk.
//
// MEASURED ON C9, and it is what brought down the first version of this: the app
// does NOT run as root. The file it writes comes out with uid 5152, and
// `/usr/bin/luna-send` is `-rwx------ root root` — the call died with "can't
// execute 'luna-send': Permission denied" in the nohup log, after already
// downloading 36 MB. Root on this TV is what I have over SSH; the app stays in
// the jail.
//
// What the app can reach: `/usr/bin/luna-send-pub` (-rwxr-xr-x) and, through it,
// the Homebrew Channel service, which THIS one runs as root and exists precisely
// to install ipk. It has the install/uninstall/exec/spawn methods, and install
// accepts `ipkUrl` — so we pass the release URL directly and do not even
// download: it does the downloading, with no 36 MB passing through our heap.
//
// Without the Homebrew Channel installed there is no path at all, and the card
// goes back to being just a notice (see canInstall).
static int threadInstall(void *arg) {
  char cmd[900];
  (void)arg;
  { char extra[110] = "";
    if (ipkHash[0]) snprintf(extra, sizeof extra, ",\"ipkHash\":\"%s\"", ipkHash);
    snprintf(cmd, sizeof cmd,
      "nohup %s -i -f luna://org.webosbrew.hbchannel.service/install "
      "'{\"ipkUrl\":\"%s\"%s,\"subscribe\":true}' "
      "> %s 2>&1 &", AT_LUNA_PUB, ipkUrl, extra, AT_LOG_INST); }
  printf("[update] installing %s\n", ipkUrl);
  fflush(stdout);
  if (system(cmd) != 0) {
    SDL_LockMutex(mtx); state = AT_FAILED; SDL_UnlockMutex(mtx);
    printf("[update] the installer didn't accept the request\n"); fflush(stdout);
    return 0;
  }
  // FOLLOWS THE LOG. The service answers by subscribe and luna-send keeps
  // writing each response to the file; reading the file is simpler and more
  // robust than opening the bus here — and the file is only a few KB.
  //
  // 8-minute ceiling: it is ~36 MB on a TV, and going past that is a sign the
  // response is not coming anymore. Without a ceiling the thread would stay
  // alive forever.
  { Uint32 until = SDL_GetTicks() + 8 * 60 * 1000;
    while (SDL_GetTicks() < until) {
      FILE *f = fopen(AT_LOG_INST, "rb");
      SDL_Delay(300);
      if (!f) continue;
      { static char buf[8192];
        size_t n = fread(buf, 1, sizeof buf - 1, f);
        const char *p, *ult;
        float pct = -1.0f;
        char step[48] = "";
        int end_pos = 0, error = 0;
        fclose(f);
        buf[n] = 0;
        // THE FILE GROWS, so what counts is the LAST occurrence of each field —
        // the first is the start of the download, and would stay frozen.
        for (p = buf, ult = NULL; (p = strstr(p, "\"progress\":")) != NULL; p += 11) ult = p;
        if (ult) pct = (float)atof(ult + 11);
        for (p = buf, ult = NULL; (p = strstr(p, "\"statusText\":")) != NULL; p += 13) ult = p;
        if (ult) {
          const char *ini = strchr(ult + 13, '"');
          if (ini) {
            const char *e = strchr(++ini, '"');
            size_t k = e ? (size_t)(e - ini) : 0;
            if (k && k < sizeof step) { memcpy(step, ini, k); step[k] = 0; }
          }
        }
        if (strstr(buf, "\"finished\": true") || strstr(buf, "\"finished\":true")) end_pos = 1;
        if (strstr(buf, "\"errorText\"")) error = 1;
        SDL_LockMutex(mtx);
        if (pct >= 0.0f) instPct = pct;
        if (step[0]) snprintf(instStep, sizeof instStep, "%s", step);
        if (end_pos)       state = AT_READY;
        else if (error) state = AT_FAILED;
        SDL_UnlockMutex(mtx);
        if (end_pos || error) {
          printf("[update] installer finished: %s\n", end_pos ? "ok" : "failed");
          fflush(stdout);
          return 0;
        } } } }
  SDL_LockMutex(mtx); state = AT_FAILED; SDL_UnlockMutex(mtx);
  printf("[update] installer didn't answer in time\n"); fflush(stdout);
  return 0;
}

// 1 when there is something to install: a target that knows how, a release with
// an attached .ipk and no installation in progress.
// The Homebrew Channel must BE on the device: without it the service does not
// exist and the button would promise what does not happen. Checked once, on
// first use.
static int hasInstaller(void) {
  static int watched = -1;
  FILE *f;
#if defined(NV_AT_INSTALLS)
  // In the harness there is no Homebrew Channel on disk to find; whoever forced
  // AT_INSTALLS is saying precisely "stage the TV that has it".
  return NV_AT_INSTALLS;
#endif
  if (watched >= 0) return watched;
  f = fopen(AT_HB_DIR "/appinfo.json", "r");
  watched = f != NULL;
  if (f) fclose(f);
  return watched;
}

static int canInstall(void) {
  return AT_INSTALLS && ipkUrl[0] && state == AT_STOPPED && hasInstaller();
}

// How much can scroll: what is left of the notes beyond the window. 0 = it all
// fits.
static float scrollMax(void) {
  float m = ratingsH - viewH;
  return m > 0.0f ? m : 0.0f;
}

// Each opening starts at the top of the notes and with focus on the update
// button.
static void restartView(void) {
  focus = 0;
  scroll = scrollTarget = 0.0f;
}

void update_verify(void) {
  if (fired) return;
  fired = 1;
  if (!mtx) mtx = SDL_CreateMutex();
  if (!AT_URL[0]) return;  // no feed of our own yet: never check upstream
  thread = SDL_CreateThread(threadQuery, "nv-atualizacao", NULL);
  if (thread) SDL_DetachThread(thread);
}

void update_show_if_any(void) {
  char *watched;
  if (shown || is_open) return;
  SDL_LockMutex(mtx);
  if (!ready || !tagNew[0]) { SDL_UnlockMutex(mtx); return; }
  SDL_UnlockMutex(mtx);
  shown = 1;
  watched = data_read(AT_FILE);
  if (watched) {
    int same = !strncmp(watched, tagNew, strlen(tagNew)) &&
                (watched[strlen(tagNew)] == '\n' || watched[strlen(tagNew)] == 0);
    free(watched);
    if (same) return;
  }
  is_open = 1;
  restartView();
}

// Closes and NOTES the version seen: the card is once per tag.
static void close_(void) {
  char s[40];
  is_open = 0;
  snprintf(s, sizeof s, "%s\n", tagNew);
  data_write(AT_FILE, s);
}

void update_open(void) {
  if (!mtx) return;
  SDL_LockMutex(mtx);
  if (tagNew[0]) { is_open = 1; shown = 1; restartView(); }
  SDL_UnlockMutex(mtx);
}

void update_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!is_open || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  // BACK always closes, even during the download: whoever gave up midway is not
  // stuck staring at a bar. The thread ends on its own and, if it does get to
  // install, the system kills the app anyway.
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      e->key.keysym.scancode == NV_SCANCODE_BACK) { close_(); return; }
  // UP/DOWN SCROLL THE NOTES, in any state (including downloading): the footer
  // does not depend on them, so scrolling never takes the button off screen.
  if (k == SDLK_UP || k == SDLK_DOWN) {
    scrollTarget += k == SDLK_DOWN ? AT_STEP : -AT_STEP;
    if (scrollTarget > scrollMax()) scrollTarget = scrollMax();
    if (scrollTarget < 0.0f) scrollTarget = 0.0f;
    return;
  }
  if (state == AT_INSTALLING) return;
  if (canInstall() && (k == SDLK_LEFT || k == SDLK_RIGHT)) {
    focus = k == SDLK_LEFT ? 0 : 1;
    return;
  }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE ||
      k == SDLK_DELETE) {
    if (canInstall() && focus == 0) {
      SDL_Thread *t;
      SDL_LockMutex(mtx); state = AT_INSTALLING; SDL_UnlockMutex(mtx);
      t = SDL_CreateThread(threadInstall, "nv-instalar", NULL);
      if (t) { SDL_DetachThread(t); threadInst = t; }
      else { SDL_LockMutex(mtx); state = AT_FAILED; SDL_UnlockMutex(mtx); }
      return;
    }
    close_();
  }
}

void update_update(float dt, Uint32 now) {
  (void)now;
  if (!is_open && entry < 0.002f) { entry = 0.0f; return; }
  entry = anim_ramp(entry, is_open ? 1.0f : 0.0f, dt,
                       is_open ? AT_OPEN_MS : AT_CLOSE_MS);
  // Smooth scrolling, but short (~120 ms to arrive): whoever holds the arrow
  // wants to see the text move, not wait.
  { float d = scrollTarget - scroll, f = dt * 1000.0f / 120.0f;
    if (f > 1.0f) f = 1.0f;
    scroll = (d > -0.5f && d < 0.5f) ? scrollTarget : scroll + d * f; }
}

void update_draw(Uint32 now) {
  float a = anim_smooth(entry), dy, y, x, w;
  char buf[160];
  const char *p;
  (void)now;
  if (entry < 0.002f) return;

  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0.0f, 0, 0, 0, 0.72f * entry);
  dy = (1.0f - a) * 36.0f;
  // FLOATING CARD in the "new look" (menu.c, 21/09/2026): 28 px corners by the
  // shorter side (the height), translucent background and ONE diffuse light in
  // the highlight color coming in from the top-left corner, attached to the
  // card's corners (GFX_LIGHT). With the full-screen veil already paid for, the
  // light is the second and last large layer of this screen.
  { GfxRect c = { AT_X, AT_Y + dy, AT_W, AT_H };
    float ar, ag, ab; settings_accent(&ar, &ag, &ab);
    gfx_color(c, 28.0f / AT_H, 0.055f, 0.058f, 0.068f, 0.94f * a);
    gfx_light_corner(c, 28.0f / AT_H, AT_H * 0.1f, -AT_H * 0.1f, AT_H * 0.65f, ar, ag, ab, 0.22f * a);
    gfx_crop(AT_X, AT_Y + dy, AT_W, AT_H); }

  x = AT_X + AT_PAD; w = AT_W - 2.0f * AT_PAD;
  y = AT_Y + dy + 56.0f;
  { TxtLine t = txt_line(TXT_CAPTION2, i18n("UPDATE AVAILABLE"),
                           150, 154, 165, 255);
    txt_draw_alpha(t, x, y, a * 0.92f); }
  y += 30.0f;
  snprintf(buf, sizeof buf, i18n("Best Nuvio %s"), tagNew);
  { TxtLine t = txt_line(TXT_TITLE1, buf, 246, 247, 252, 255);
    txt_draw_alpha(t, x, y, a); y += t.h + 6.0f; }
  // THE VARIANT ON THE CARD. Without this the person reads "You are on 1.1.2" and
  // lands on a page with two .ipk files, not knowing which one is theirs.
#ifdef NV_TEX_MB_FIXED
  snprintf(buf, sizeof buf, i18n("You are on %s · high cache"), NV_VERSION);
#else
  snprintf(buf, sizeof buf, i18n("You are on %s"), NV_VERSION);
#endif
  { TxtLine t = txt_line(TXT_CAPTION, buf, 176, 180, 190, 255);
    txt_draw_alpha(t, x, y, a * 0.9f); y += t.h + 28.0f; }

  // NOTES, line by line; \x01 marks a section. Fixed window between the header
  // and the footer, clipped: what does not fit is left for scrolling, never on
  // top of the buttons. The total height comes from the drawing itself and
  // applies to the next frame (the text does not change while the card is open).
  { float top = y, base = AT_Y + dy + AT_H - AT_FOOTER_H, y0;
  viewH = base - top;
  if (scrollTarget > scrollMax()) scrollTarget = scrollMax();
  if (scroll > scrollMax()) scroll = scrollMax();
  gfx_crop(AT_X, top, AT_W, viewH);
  y = y0 = top - scroll;
  p = ratings;
  while (*p) {
    const char *end_pos = strchr(p, '\n');
    size_t n = end_pos ? (size_t)(end_pos - p) : strlen(p);
    char line[512];
    if (n >= sizeof line) n = sizeof line - 1;
    memcpy(line, p, n); line[n] = 0;
    p = end_pos ? end_pos + 1 : p + n;
    if (line[0] == '\x01') {
      y += 10.0f;
      { TxtLine t = txt_line(TXT_CALLOUT, i18n(line + 1), 246, 247, 252, 255);
        txt_draw_alpha(t, x, y, a); y += t.h + 10.0f; }
    } else {
      y += txt_block(TXT_BODY, line, 200, 204, 214, x, y, w, AT_LEADING,
                     a * 0.95f, AT_ITEM_LINES) + 10.0f;
    }
  }
  ratingsH = y - y0;
  // HINT THAT THERE IS MORE: the end of the window fades into the bottom of the
  // card (instead of cutting a line in half) and a thin track on the right shows
  // where you are.
  if (scrollMax() > 0.5f) {
    float ar, ag, ab, tH = viewH - 16.0f, pH, pY;
    if (scroll < scrollMax() - 0.5f) {
      GfxRect veil = { AT_X, base - 72.0f, AT_W, 72.0f };
      gfx_rect(veil, 0, GFX_VEIL_LOW, 0, 0, 0, 0.0f, 0.055f, 0.058f, 0.068f, a);
    }
    gfx_crop(AT_X, AT_Y + dy, AT_W, AT_H);
    settings_accent(&ar, &ag, &ab);
    pH = tH * viewH / ratingsH;
    if (pH < 40.0f) pH = 40.0f;
    pY = top + 8.0f + (tH - pH) * (scroll / scrollMax());
    // The SDF radius is relative to HEIGHT: NV_RADIUS_PILL on an upright track turns
    // into a lens. Half the width over the height is what gives the pill.
    gfx_color((GfxRect){ AT_X + AT_W - 30.0f, top + 8.0f, 6.0f, tH },
            3.0f / tH, 1.0f, 1.0f, 1.0f, 0.12f * a);
    gfx_color((GfxRect){ AT_X + AT_W - 30.0f, pY, 6.0f, pH },
            3.0f / pH, ar, ag, ab, 0.9f * a);
  }
  gfx_crop(AT_X, AT_Y + dy, AT_W, AT_H); }

  // FOOTER. Where there is a way to install, it becomes two buttons; where there
  // is not, it stays as the page address, the only useful thing to say. FIXED
  // position, below the notes window: however long they are, the button is
  // always on screen.
  y = AT_Y + dy + AT_H - 96.0f;
  if (state == AT_INSTALLING || state == AT_READY) {
    // BAR AND PERCENTAGE, not a static sentence. The number and the step come from
    // the installer itself (progress/statusText); until it has said anything the
    // bar stays empty instead of inventing motion.
    float pct, larg = w * 0.62f;
    char step[48];
    SDL_LockMutex(mtx);
    pct = state == AT_READY ? 100.0f : instPct;
    snprintf(step, sizeof step, "%s", instStep);
    SDL_UnlockMutex(mtx);
    if (pct < 0.0f) pct = 0.0f;
    if (pct > 100.0f) pct = 100.0f;
    { const char *msg = state == AT_READY
        ? i18n("Updated. Close and reopen the app to use it.")
        : (!strncmp(step, "Verif", 5) ? i18n("Checking the file...")
        : (!strncmp(step, "Install", 7) ? i18n("Installing...")
        :  i18n("Downloading the update...")));
      TxtLine t = txt_line(TXT_CALLOUT, msg, 232, 236, 246, 255);
      txt_draw_alpha(t, x, y, a); }
    { GfxRect rail = { x, y + 46.0f, larg, 10.0f };
      GfxRect full  = { x, y + 46.0f, larg * (pct / 100.0f), 10.0f };
      float ar, ag, ab;
      settings_accent(&ar, &ag, &ab);
      gfx_color(rail, NV_RADIUS_PILL, 1.0f, 1.0f, 1.0f, 0.14f * a);
      // Less than half a bar height is not drawn: a 2 px rectangle with a rounded
      // corner becomes a crooked little dot at the left edge.
      if (full.w > 12.0f) gfx_color(full, NV_RADIUS_PILL, ar, ag, ab, a);
      { char n[16];
        TxtLine t;
        snprintf(n, sizeof n, "%d%%", (int)(pct + 0.5f));
        t = txt_line(TXT_CAPTION, n, 200, 204, 214, 255);
        txt_draw_alpha(t, x + larg + 20.0f, y + 40.0f, a * 0.95f); } }
  } else if (canInstall()) {
    const char *rot[2];
    float bx = x;
    int i;
    rot[0] = i18n("Update now");
    rot[1] = i18n("Later");
    // THE TABLE PILL (buttons.h): "Atualizar agora" is the primary (72 px,
    // filled), "Depois" the secondary (56 px, outline), aligned by the base.
    for (i = 0; i < 2; i++) {
      int primary = (i == 0);
      float h = primary ? BUTTON_H_PRIMARY : BUTTON_H_SECONDARY;
      GfxRect b = { bx, y + (BUTTON_H_PRIMARY - h), button_width(rot[i], NULL, primary), h };
      button_pill(b, rot[i], NULL, i == focus ? 1.0f : 0.0f, primary, 0, a);
      bx += b.w + BUTTON_GAP;
    }
  } else {
    TxtLine t = txt_line(TXT_CAPTION,
        state == AT_FAILED ? i18n("Could not update from here.") : AT_PAGE,
        176, 180, 190, 255);
    txt_draw_alpha(t, x, y + 16.0f, a * 0.9f);
  }
  if (state != AT_INSTALLING && state != AT_READY) {
    int more = scrollMax() > 0.5f;
    TxtLine t = txt_line(TXT_CAPTION2,
        canInstall()
          ? (more ? i18n("↑ ↓  More notes   ·   Back to close") : i18n("Back to close"))
          : (more ? i18n("↑ ↓  More notes   ·   OK to close") : i18n("OK to close")),
        150, 154, 165, 255);
    txt_draw_alpha(t, AT_X + AT_W - AT_PAD - t.w, y + 24.0f, a * 0.85f);
  }
  gfx_no_crop();
}
