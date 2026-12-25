#include "skeleton.h"
#include "episodes.h"
#include "settings.h"   /* settings_accent: the color of the confirmation check */
#include "lang.h"
#include "catalog.h"
#include "discovery.h"
#include "extras.h"
#include "gfx.h"
#include "tex_cache.h"
#include "text.h"
#include "layout.h"
#include "anim.h"
#include "reveal.h"
#include "watched_ep.h"
#include "watched.h"
#include "buttons.h"
#include <stdio.h>
#include <string.h>
#include "pointer.h"

#define EP_W 720.0f
#define EP_ROW 172.0f
#define EP_TOP 216.0f
static int is_open, title_text, currentT, currentE, season, focus, group2;
static int requestT, requestE;
static float anim, scroll;
// Speed of the 2nd-order scroll (anim_spring2): soft start, as on the home.
static float velScroll;
static int locateCurrent;
// WHERE THE FOCUS HAS TO BE, BY EPISODE NUMBER — issue #102.
//
// `foco` is a ROW, and a row depends on the list existing. When the catalog
// remounts with the sheet open (cat_set_all zeroes nEps on purpose, and
// the discovery republishes by itself from time to time), the list is empty for
// a few frames: the clamp below pulled `foco` to 0 and, when the episodes came
// back, the sheet was on the first one of the season. That is exactly the
// "goes back to E1 by itself if the person takes long" of the report — what
// holds the person still is the watched menu on top, not it that causes the
// jump.
//
// By keeping the episode NUMBER the focus survives the list disappearing: when
// it comes back, the row is found again.
static int targetE;
// THE FIRST FRAME'S SCROLL IS THE FINAL ONE, with no spring — the other half of
// #102. The sheet was born with scroll=0 and the spring took it to the current
// episode: to whoever looks, it "loads on E1 and then jumps". Opening already
// in place is not a faster animation, it is no animation.
static int noSpringScroll;

// --- WATCHED MENU ------------------------------------------------------------
//
// Holding OK on a row opens it. The three gestures the owner asked for — this
// episode, up to here, the whole season — are THE SAME BATCH at different sizes
// (watched_ep.h), and the direction (mark or unmark) comes from the state of the
// episode in focus: whoever is looking at a watched episode wants to unmark.
// VM_SOURCES only appears when the menu is opened FROM OUTSIDE (from the detail
// page): there the short tap on the card already opens the sources and the long
// press now opens this menu, so it has to carry the door it took over. Inside
// the episodes sheet the option does not exist — whoever opened the sheet came
// from the player and already has a source playing; offering it there would be
// a row that leads nowhere.
enum { VM_THIS = 0, VM_UNTIL, VM_TEMP, VM_SOURCES, VM_N };
// THE SEASON MENU (issue #108, "Pressing 'Season' brings up option to mark
// all as watched"): the same card, opened by the TAB and not by an episode, with
// only the two rows the owner asked for. vmModeTemp chooses which of the two;
// the options are their own indexes because there is no "this" nor "up to
// here" on a tab.
enum { VT_MARK = 0, VT_UNMARK, VT_N };
static int vmModeTemp;
static int vmHowmany[VM_N];   // size of each option's batch, from the opening
static int buildBatch(int idx, int mode, int t, int e, WatchedPair *out2, int max);
// Cap of one gesture's batch. 64 was the old one and cut off an anime season.
#define VM_BATCH 256
static int vmIsOpen, vmFocus, vmWatched;      // vmWatched: the gesture's direction
static Uint32 vmSince;                     // long press clock
static int vmHolding, vmConsume;
// CONFIRMATION ON SCREEN AFTER APPLYING: the menu doesn't vanish on the same
// frame; for DONE_MS it shows a check and "N episodios marcados" (N episodes
// marked) and only then closes. Without this, the only proof that the OK went
// in was looking for the "Visto" in the list, and #70 showed that the person
// pressed again.
#define DONE_MS 900
static int vmDone, vmDoneN, vmDoneWatched; static Uint32 vmDoneUntil;
static float vmFocusAnim[VM_N];   // eased focus per option (menuDraw)

// THE MENU'S TARGET IS EXPLICIT, and not read from the sheet's state.
//
// It depended on `titulo`, `foco`, `temporada` and epLine(foco) — all internal
// to this screen —, and so could only exist inside it. By storing the target
// the menu now also serves the detail page, where the sheet isn't even open.
static int  vmIdx = -1, vmT, vmE;
static char vmName[96];
// THE EPISODE'S THUMBNAIL, resolved ONCE at opening. The card shows the art of
// the episode it talks about — without it the menu is four lines of text that
// could be from any title. Searching the catalog every frame would cost a scan
// per episode 60 times a second to draw an image that doesn't change while the
// menu is open.
static char vmThumb[512];   // = CatEp.thumb e CatItem.backdrop; 400 cortava URL longa
static int  vmSo;        // 1 = opened on its own, over another screen
static int  vmSourcesPed; // consumido por episodes_menu_asked_sources()

static int vmOptions(void) { return vmModeTemp ? VT_N : vmSo ? VM_N : VM_N - 1; }

// Opens the menu for any episode. `t` is the season NUMBER, not the tab's
// index: the caller from outside has no tabs.
static void menuOpen(int idx, int t, int e, const char *name_str, int so) {
  const CatItem *ci = cat_item(idx);
  if (!ci || !ci->imdb[0]) return;
  vmIdx = idx; vmT = t; vmE = e; vmSo = so; vmModeTemp = 0;
  snprintf(vmName, sizeof vmName, "%s", name_str ? name_str : "");
  vmThumb[0] = 0;
  { int i;
    for (i = 0; i < cat_n_episodes(idx); i++) {
      const CatEp *ce = cat_episode(idx, i);
      if (ce && ce->season == t && ce->episode2 == e) {
        snprintf(vmThumb, sizeof vmThumb, "%s", ce->thumb);
        break;
      }
    } }
  // THE DIRECTION COMES FROM THE STATE: whoever is looking at a watched episode
  // wants to unmark. Unknown (-1) counts as not watched.
  vmWatched = watched_ep_state(cat_id_source(ci), t, e) == 1 ? 0 : 1;
  // vmConsume STAYS AT ZERO. The menu opens on the KEYUP of the long press — the
  // OK that opened it has already been RELEASED when we get here — and with 1
  // the next KEYDOWN, which is the real choice, was swallowed as if it were that
  // release. It was the "need to press twice on every option" of #70, since the
  // day the menu was born; the ctxmenu.c rule that this copied opens on KEYDOWN,
  // and there consuming the release makes sense.
  vmIsOpen = 1; vmFocus = 0; vmConsume = 0; vmSourcesPed = 0;
  vmDone = 0;
  memset(vmFocusAnim, 0, sizeof vmFocusAnim);
  vmHowmany[VM_THIS] = 1;
  vmHowmany[VM_UNTIL]  = buildBatch(idx, VM_UNTIL, t, e, NULL, 0);
  vmHowmany[VM_TEMP] = buildBatch(idx, VM_TEMP, t, e, NULL, 0);
  vmHowmany[VM_SOURCES] = 0;
}

static int nSeasons(void) {
  const CatItem *c = cat_item(title_text);
  return c && c->nSeasons > 0 ? c->nSeasons : 1;
}
static int numSeason(int i) {
  const CatItem *c = cat_item(title_text);
  return c && c->nSeasons > 0 ? c->seasons[i] : currentT;
}
static const CatEp *epLine(int line) {
  int n = cat_n_episodes(title_text);
  for (int i = 0, j = 0; i < n; i++) {
    const CatEp *ep = cat_episode(title_text, i);
    if (ep && ep->season == numSeason(season) && j++ == line) return ep;
  }
  return NULL;
}
static int nLines(void) {
  int n = 0;
  for (int i=0;i<cat_n_episodes(title_text);i++) {
    const CatEp *e=cat_episode(title_text,i);
    if(e && e->season==numSeason(season)) n++;
  }
  return n;
}
int episodes_season_watched(int idxCat, int t) {
  const CatItem *c = cat_item(idxCat);
  int i, n = cat_n_episodes(idxCat), total = 0;
  if (!c || !c->imdb[0]) return 0;
  for (i = 0; i < n; i++) {
    const CatEp *e = cat_episode(idxCat, i);
    if (!e || e->season != t) continue;
    if (watched_ep_state(cat_id_source(c), e->season, e->episode2) != 1) return 0;
    total++;
  }
  return total > 0;
}

static int before(const CatEp *e, int t, int n) {
  return e->season != t ? e->season < t : e->episode2 < n;
}
// TMDB calls an episode "next" until its day is over, so on the day a show came out
// the page counted none of it as aired, watched or not (Harry Potter, 2026-12-25). An
// episode that was watched is out, and so are the others with its date. Without one
// watched nothing changes: the hour is not known, and tonight's episode is still to air.
int episodes_unaired_from(int idxCat, int *t, int *e) {
  const CatItem *c = cat_item(idxCat);
  int nt = extras_schedule_season(), ne = extras_schedule_episode();
  int i, k, n = cat_n_episodes(idxCat), any = 0;
  *t = *e = 0;
  if (nt <= 0 || ne <= 0) return 0;
  for (i = 0; c && c->imdb[0] && i < n; i++) {
    const CatEp *ep = cat_episode(idxCat, i);
    int out = 0;
    if (!ep || before(ep, nt, ne)) continue;
    any = 1;
    for (k = 0; k < n && !out; k++) {
      const CatEp *o = cat_episode(idxCat, k);
      out = o && !before(o, nt, ne) && (k == i || (ep->data[0] && !strcmp(o->data, ep->data))) &&
            watched_ep_state(cat_id_source(c), o->season, o->episode2) == 1;
    }
    if (!out) { *t = ep->season; *e = ep->episode2; return 1; }
  }
  if (any) return 0;     // all of them are out
  *t = nt; *e = ne;
  return 1;
}

// A regular episode that has already aired; `t` and `n` from episodes_unaired_from.
static int epAired(const CatEp *e, int t, int n) {
  if (!e || e->season < 1 || e->episode2 < 1) return 0;
  return t <= 0 || before(e, t, n);
}

int episodes_show_complete(int idxCat) {
  const CatItem *c = cat_item(idxCat);
  int i, n = cat_n_episodes(idxCat), total = 0, ut, ue;
  if (!c || !c->imdb[0]) return 0;
  episodes_unaired_from(idxCat, &ut, &ue);
  for (i = 0; i < n; i++) {
    const CatEp *e = cat_episode(idxCat, i);
    if (!epAired(e, ut, ue)) continue;
    if (watched_ep_state(cat_id_source(c), e->season, e->episode2) != 1) return 0;
    total++;
  }
  return total > 0;
}

void episodes_show_marked(int idxCat, int watched) {
  const CatItem *c = cat_item(idxCat);
  int i, n = cat_n_episodes(idxCat), ut, ue;
  if (!c || !c->imdb[0] || !strcmp(c->kind, "movie")) return;
  if (!watched) { watched_ep_unmark_show(cat_id_source(c)); return; }
  episodes_unaired_from(idxCat, &ut, &ue);   // before the first mark, which would move it
  for (i = 0; i < n; i++) {
    const CatEp *e = cat_episode(idxCat, i);
    if (epAired(e, ut, ue)) watched_ep_set(cat_id_source(c), e->season, e->episode2, 1);
  }
}

// THE BATCH COMES FROM THE CATALOG AND THE MAP, TOGETHER.
//
// Before it came only from the map (watched_ep_season / watched_ep_until_here), and
// the map only ENUMERATES the series when Trakt answered
// /shows/<id>/progress/watched. Without Trakt it only knows what the account
// said was watched — so "Temporada inteira" showed "(0 episodios)" and the OK
// did nothing. It was the episodic half of "without traktv it's not giving me
// the watched".
//
// The catalog (Cinemeta `videos`) lists the episodes that exist; the map adds
// what Trakt knows and the catalog doesn't (specials). An episode that HAS NOT
// AIRED YET stays out (the TMDB schedule gives the visit, the same rule as
// epNotShown in detail.c): marking as watched what hasn't come out is the
// error Trakt accepts silently. Catalog season 0 stays out of "up to here" —
// the special only enters if the map brings it, as it already was.
//
// NULL `saida` = only count, as in watched_ep.h; the label needs the number.
// The rule lives in watched_ep_batch (pure, with a test); here only the catalog is
// joined.
static int buildBatch(int idx, int mode, int t, int e, WatchedPair *out2, int max) {
  static WatchedPair cat[VM_BATCH * 4];
  const CatItem *ci = cat_item(idx);
  int i, nc = 0, ut, ue;
  if (!ci || !ci->imdb[0]) return 0;
  if (mode == VM_THIS) {
    if (out2 && max > 0) { out2[0].season = (short)t; out2[0].episode2 = (short)e; }
    return 1;
  }
  for (i = 0; i < cat_n_episodes(idx) && nc < VM_BATCH * 4; i++) {
    const CatEp *ce = cat_episode(idx, i);
    if (!ce) continue;
    cat[nc].season = (short)ce->season;
    cat[nc].episode2 = (short)ce->episode2;
    nc++;
  }
  episodes_unaired_from(idx, &ut, &ue);
  return watched_ep_batch(cat_id_source(ci), mode == VM_UNTIL, t, e, cat, nc, ut, ue, out2, max);
}

// Applies the gesture: builds the batch, changes the local state at once, and
// sends the rest to a thread (watched.c — Trakt, Simkl and account, whichever is
// linked). Returns 0 when there is nothing to do — the case of marking what is
// already marked, which must not spend a request.
//
// WHEN SOMETHING CHANGED, THE WHOLE BATCH GOES, and not only what changed
// locally: the map may say "watched" for one destination (Trakt) and the other
// (Simkl) not know. One request per destination, with all the episodes — never
// one per episode. If nothing changed locally, nothing goes out (the earlier
// rule; the menu says "ja estava", already was).
static int applyWatched(int mode, int watched) {
  const CatItem *ci = cat_item(vmIdx);
  WatchedPair batch[VM_BATCH];
  int n, changed;
  if (!ci || !ci->imdb[0]) return 0;
  // THE EPISODE'S SEASON (vmT), and not the selected tab's. They are the same
  // thing inside the sheet, and outside it there is no tab at all.
  n = buildBatch(vmIdx, mode, vmT, vmE, batch, VM_BATCH);
  if (n < 1) return 0;
  changed = watched_ep_mark_batch(cat_id_source(ci), batch, n, watched);
  if (!changed) return 0;
  // An episode taken back means the show is no longer fully watched. The other
  // way (the last one marked) is noticed by the title page.
  if (!watched && cat_item_history(ci)) cat_item_set_watched(ci, 0);
  watched_episodes(cat_id_source(ci), ci->kind[0] ? ci->kind : "series", batch, n, watched,
                  watched_dests());
  return changed;
}

// Opens the menu of SEASON `t` (number, not tab index). The focus is born on
// "Desmarcar" (Unmark) only when the whole season is already watched: it is the
// only case where marking would change nothing.
static void menuOpenSeason(int idx, int t, int so) {
  const CatItem *ci = cat_item(idx);
  WatchedPair batch[VM_BATCH];
  int n, i, watched2 = 0;
  if (!ci || !ci->imdb[0] || t < 0) return;
  menuOpen(idx, t, 0, ci->title_text, so);
  if (!vmIsOpen) return;
  vmModeTemp = 1;
  snprintf(vmThumb, sizeof vmThumb, "%s", ci->backdrop);
  n = buildBatch(idx, VM_TEMP, t, 0, batch, VM_BATCH);
  for (i = 0; i < n; i++)
    if (watched_ep_state(cat_id_source(ci), batch[i].season, batch[i].episode2) == 1) watched2++;
  vmFocus = (n > 0 && watched2 == n) ? VT_UNMARK : VT_MARK;
}

void episodes_open(int idx, int t, int e) {
  title_text = idx; currentT = t; currentE = e; is_open = 1;
  season = focus = 0; group2 = 1; requestE = 0; scroll = 0;
  vmIsOpen = 0; vmHolding = 0; vmConsume = 0;
  locateCurrent = 1; targetE = e; noSpringScroll = 1;
  for (int i = 0; i < nSeasons(); i++) if (numSeason(i) == t) season = i;
  for (int i = 0; i < nLines(); i++) if (epLine(i)->episode2 == e) focus = i;
  desc_episodes(title_text, t);
}
void episodes_focus(int t, int e) {
  for (int i = 0; i < nSeasons(); i++) if (numSeason(i) == t) season = i;
  group2 = 1; focus = 0; scroll = 0;
  locateCurrent = 1; targetE = e; noSpringScroll = 1;
  for (int i = 0; i < nLines(); i++) if (epLine(i)->episode2 == e) focus = i;
  desc_episodes(title_text, t);
}
int episodes_is_open(void) { return is_open; }
int   episodes_focus_line(void) { return focus; }
float episodes_scroll(void) { return scroll; }
// Only the player calls it, when it leaves: a panel sliding out would do it over
// the page underneath.
void episodes_close(void) { is_open = 0; anim = 0.0f; }
// OK was pressed on an episode and the app has not taken it yet.
int episodes_choosing(void) { return requestE != 0; }
int episodes_chose(int *t, int *e) {
  if (!requestE) return 0;
  *t = requestT; *e = requestE; requestE = 0; return 1;
}
// The menu itself, separate from who hosts it: the sheet calls from here, and
// the detail page calls through episodes_menu_event(). The two rules below
// the poster menu learned the hard way (see ctxmenu.c): auto-repeat is never a
// second choice, and the OK that OPENED the menu chooses nothing.
// THE MENU, DRAWN WHEREVER IT IS TOLD. Inside the sheet it is centered over its
// COLUMN (centering on NV_SCREEN_W would put the menu over the empty space on the
// left, far from the episode it refers to); opened over the detail page, the
// box is the whole screen. The height comes from the number of options, which
// changes with that.
// POINTER (#99) on the watched menu: the option under the cursor gets focus
// (vmFocus, the same as up/down), click is the OK, a click outside closes the
// menu.
static void pointerVmOption(int i, int b) { (void)b; if (i >= 0 && i < vmOptions()) vmFocus = i; }
static void pointerVmOutside(int a, int b) { (void)a; (void)b; vmIsOpen = 0; }

// OPEN/CLOSE AND FOCUS ARE SPRINGS (Roro, 2026-12-07: the menu "feels buggy",
// make it nicer with animations). The card rises and fades in, the options
// follow in a short stagger, and the focused pill eases instead of flipping.
// The springs live here so both hosts (sheet and detail page) get them.
static float vmEntry;
static Uint32 vmTick;

static void menuDraw(float x, float larg, float anim) {
  { Uint32 now = SDL_GetTicks();
    float dt = vmTick ? (float)(now - vmTick) / 1000.0f : 0.0f;
    int red = settings_animations_reduced();
    if (dt > 0.1f) dt = 0.1f;
    vmTick = now;
    vmEntry = red ? (vmIsOpen ? 1.0f : 0.0f)
                    : anim_spring(vmEntry, vmIsOpen ? 1.0f : 0.0f, dt, NV_SPRING_SCREEN);
    for (int i = 0; i < VM_N; i++)
      vmFocusAnim[i] = red ? (i == vmFocus ? 1.0f : 0.0f)
                          : anim_spring(vmFocusAnim[i], i == vmFocus ? 1.0f : 0.0f, dt, NV_SPRING_FOCUS);
  }
  if (!vmIsOpen && vmEntry < 0.01f) return;
  anim *= vmEntry;
  {
    const CatItem *ci=cat_item(vmIdx);
    // CENTERED OVER THE SHEET, and not over the screen. The sheet takes only the
    // EP_W on the right; centering on NV_SCREEN_W put the menu over the empty space
    // on the left, far from the episode it refers to — visible in the review
    // capture.
    //
    // CAP ON THE WIDTH. Inside the sheet `larg` is its column and the menu fits
    // snug; over the detail page `larg` is the whole screen, and without a cap
    // the menu became a 1848 px strip crossing everything — seen in the review
    // capture. The cap is the width it already had in the sheet, so both places
    // show the SAME menu.
    //
    // THE HEIGHT IS ADDED UP, and not hardcoded. Before it was `120+n*62+62`, a
    // number that didn't say where it came from, and the key hint touched the
    // last pill — 8 px of slack in the TV capture, which on screen reads as text
    // stuck to the button. Now each piece enters the calculation with a name.
    const float PAD=32.0f, TH_W=176.0f, TH_H=99.0f, OPT_H=54.0f, OPT_STEP=62.0f;
    float ar, ag, ab;
    float ink = settings_accent_ink(&ar, &ag, &ab);
    int focusTxt = (int)(ink * 255.0f + 0.5f);
    const float CAB_H=TH_H+22.0f;              // cabecalho: a miniatura manda
    float mw=larg-72.0f;
    float optTop, mh;
    char cab[140];
    int i;
    if (mw > EP_W-72.0f) mw = EP_W-72.0f;
    optTop = PAD + CAB_H;
    mh = optTop + (float)(vmOptions()-1)*OPT_STEP + OPT_H
         + PAD;
    if (vmDone) mh = optTop + 60.0f + PAD;   // only the check and the phrase
    { GfxRect m={x+(larg-mw)*.5f,(NV_SCREEN_H-mh)*.5f+(1.0f-vmEntry)*36.0f,mw,mh};
    if (pointer_active() && anim > .5f) {
      pointer_layer();
      if (!vmDone) pointer_target(0, 0, NV_SCREEN_W, NV_SCREEN_H, NULL, pointerVmOutside, 0, 0);
      pointer_target(m.x, m.y, m.w, m.h, NULL, NULL, 0, 0);
    }
    // Veu proprio: a lista atras tem texto pequeno em tres colunas.
    gfx_color((GfxRect){0,0,NV_SCREEN_W,NV_SCREEN_H},0,0,0,0,.72f*anim);
    // Opaque, neutral card; the accent stays reserved for the focused option, with
    // no light going through the panel and tinting the art behind.
    gfx_color(m,.05f,.052f,.055f,.068f,.99f*anim);

    // HEADER WITH THE EPISODE'S ART. Without a thumbnail the text takes the whole
    // line, instead of leaving a hole the size of the image that didn't come.
    { float tx=m.x+PAD, tw=mw-PAD*2.0f;
      GLuint th=vmThumb[0]?tex_get_larg(vmThumb,TH_W):0;
      // The menu header shows the still of the SAME episode: blurred by the same
      // rule as the list (#133), otherwise the menu gave away what it hides.
      // Without a ready copy yet, the text takes the line for one frame.
      if (th && !vmModeTemp && settings_blur_not_watched()) {
        const CatItem *cv = cat_item(vmIdx);
        if (!(cv && watched_ep_state(cv->imdb, vmT, vmE) == 1))
          th = gfx_blurred(th, vmThumb);
      }
      if (th) {
        GfxRect r={m.x+PAD,m.y+PAD,TH_W,TH_H};
        gfx_tex_aspect_current=tex_aspect(vmThumb);
        gfx_rect(r,th,GFX_CARD,0,0,0,10.0f/TH_H,0,0,0,anim);
        gfx_tex_aspect_current=0.0f;
        tx=m.x+PAD+TH_W+22.0f; tw=mw-(TH_W+22.0f)-PAD*2.0f;
      }
      // IN THE SEASON MENU the superscript is the season and the big line is the
      // series: there is no episode to talk about, and the direction is in the
      // options.
      if (vmModeTemp) {
        char under[48];
        snprintf(under,sizeof under,i18n("Season %d"),vmT);
        txt_draw_alpha(txt_line(TXT_CAPTION2,under,174,178,188,255),
                           tx,m.y+PAD+6.0f,anim);
        snprintf(cab,sizeof cab,"%s",vmName);
      } else {
      txt_draw_alpha(txt_line(TXT_CAPTION2,
          vmWatched?i18n("MARK AS WATCHED"):i18n("MARK AS UNWATCHED"),
          174,178,188,255),tx,m.y+PAD+6.0f,anim);
      snprintf(cab,sizeof cab,i18n("S%dE%d · %s"),vmT,vmE,vmName);
      }
      txt_draw_alpha(txt_line_cut(TXT_HEADLINE,cab,245,248,255,255,tw),
                         tx,m.y+PAD+36.0f,anim);
      (void)tw; }

    if (vmDone) {
      // The confirmation takes the options' area: a big check in the accent color
      // and the phrase with the NUMBER that the action changed.
      float ar, ag, ab;
      char fr[120];
      GfxRect ck={m.x+PAD,m.y+optTop+8.0f,44.0f,44.0f};
      settings_accent(&ar,&ag,&ab);
      gfx_color((GfxRect){ck.x-8.0f,ck.y-8.0f,60.0f,60.0f},0.5f,ar,ag,ab,anim);
      gfx_icon(ck,"check",focusTxt/255.0f,focusTxt/255.0f,focusTxt/255.0f,anim);
      if (vmDoneN < 1) snprintf(fr,sizeof fr,"%s",i18n("Nothing to change: it already was"));
      else if (vmDoneWatched) snprintf(fr,sizeof fr,vmDoneN==1?i18n("%d episode marked as watched"):i18n("%d episodes marked as watched"),vmDoneN);
      else snprintf(fr,sizeof fr,vmDoneN==1?i18n("%d episode unmarked"):i18n("%d episodes unmarked"),vmDoneN);
      txt_draw_alpha(txt_line_cut(TXT_PLR_BODY,fr,240,242,247,255,mw-PAD*2.0f-72.0f),
                         m.x+PAD+72.0f,m.y+optTop+8.0f+(44.0f-28.0f)*.5f,anim);
      if (SDL_GetTicks() >= vmDoneUntil) { vmIsOpen = 0; vmDone = 0; }
    } else
    for(i=0;i<vmOptions();i++) {
      // Stagger: each option arrives 6% of the spring later and 14 px lower.
      float ai=(vmEntry-(float)i*0.06f)/(1.0f-(float)i*0.06f);
      if (ai<0.0f) ai=0.0f;
      if (ai>1.0f) ai=1.0f;
      GfxRect r={m.x+24,m.y+optTop+(float)i*OPT_STEP+(1.0f-ai)*14.0f,mw-48,OPT_H};
      float f=vmFocusAnim[i];
      if (anim > .5f) pointer_target(r.x, r.y, r.w, r.h, pointerVmOption, NULL, i, 0);
      const char *nameIcon;
      char rot[120];
      int howmany;
      // THE NUMBER IN THE LABEL, and not only the verb: "mark 7 episodes" is a
      // different decision from "mark 1", and the person has to see which of the
      // two they are about to take. It comes from the map, which is the same one
      // the action will use. THE SAME buildBatch as the action: counting from one
      // source and acting on another would make the label promise one number and
      // the OK change another. COUNTED ONCE, at opening (vmHowmany): the
      // calculation scans the whole map and catalog and deduplicates, and doing
      // that per option at 60 frames per second was wasted work — the batch
      // doesn't change while the menu is open.
      howmany=vmModeTemp?vmHowmany[VM_TEMP]:(i<VM_SOURCES?vmHowmany[i]:0);
      (void)ci;
      if(vmModeTemp) {
        // The two phrases of the owner's request, and the number with them: it is the
        // same rule as "Temporada inteira (N episodios)" — the person sees the
        // size of the gesture before applying it.
        snprintf(rot,sizeof rot,
                 i==VT_MARK?i18n("Mark season as watched (%d)")
                             :i18n("Unmark season (%d)"),howmany);
        nameIcon=i==VT_MARK?"visto":"naovisto";
      } else if(i==VM_THIS) {
        // THE LABEL CHANGES WITH THE DIRECTION. The two halves of the ternary were
        // identical ("Este episódio" on both sides) and neither went through
        // i18n — in English the line came out in Portuguese.
        snprintf(rot,sizeof rot,"%s",
                 vmWatched?i18n("Mark this episode"):i18n("Unmark this episode"));
        nameIcon=vmWatched?"visto":"naovisto";
      } else if(i==VM_UNTIL) {
        snprintf(rot,sizeof rot,
                 howmany==1?i18n("Up to here (%d episode)")
                          :i18n("Up to here (%d episodes)"),howmany);
        nameIcon="avancar";
      } else if(i==VM_TEMP) {
        snprintf(rot,sizeof rot,
                 howmany==1?i18n("Whole season (%d episode)")
                          :i18n("Whole season (%d episodes)"),howmany);
        nameIcon="episodios";
      } else {
        snprintf(rot,sizeof rot,"%s",i18n("Sources for this episode"));
        nameIcon="fontes";
      }
      // The same primary button as the app: solid accent, ink by contrast and
      // a short light behind the target, with no glass, ring or second frame.
      button_pill(r,rot,nameIcon,f,1,1,anim*ai);
    } }
  }
}

static void menuEvent(const SDL_Event *ev) {
  SDL_Keycode ko = ev->key.keysym.sym;
  int ehOk = (ko == SDLK_RETURN || ko == SDLK_KP_ENTER || ko == SDLK_SPACE);
  if (ev->type == SDL_KEYUP && ehOk) { vmConsume = 0; return; }
  if (ev->type != SDL_KEYDOWN) return;
  if (ehOk && (ev->key.repeat || vmConsume)) return;
  if (ko == SDLK_UP)   { if (vmFocus > 0) vmFocus--; return; }
  if (ko == SDLK_DOWN) { if (vmFocus < vmOptions() - 1) vmFocus++; return; }
  if (vmDone) { vmIsOpen = 0; vmDone = 0; return; }   // qualquer tecla encerra a confirmacao
  if (ehOk) {
    if (vmModeTemp) {
      int v = vmFocus == VT_MARK;
      vmDoneN = applyWatched(VM_TEMP, v);
      vmDoneWatched = v;
      vmDone = 1; vmDoneUntil = SDL_GetTicks() + DONE_MS;
      return;
    }
    if (vmFocus == VM_SOURCES) { vmSourcesPed = 1; vmIsOpen = 0; return; }
    vmDoneN = applyWatched(vmFocus, vmWatched);
    vmDoneWatched = vmWatched;
    vmDone = 1; vmDoneUntil = SDL_GetTicks() + DONE_MS;
    return;
  }
  vmIsOpen = 0;   // any other key closes
}

void episodes_event(const SDL_Event *ev) {
  if (!is_open) return;
  { SDL_Keycode ko = ev->key.keysym.sym;
    int ehOk = (ko == SDLK_RETURN || ko == SDLK_KP_ENTER || ko == SDLK_SPACE);

    // THE MENU EATS THE KEY WHILE IT IS ON. Same rule as the poster menu: it is
    // the most recent thing on the screen and it is what the person is looking
    // at.
    if (vmIsOpen) { menuEvent(ev); return; }

    // LONG PRESS ON THE SEASON TAB (issue #108): opens the season menu. The short
    // tap keeps going down to the list, and was moved to KEYUP for the same
    // reason as the episode row below — only the release knows the duration.
    if (ehOk && group2 == 0) {
      if (ev->type == SDL_KEYDOWN && !ev->key.repeat) {
        vmHolding = 1; vmSince = SDL_GetTicks(); return;
      }
      if (ev->type == SDL_KEYUP) {
        int wasHere = vmHolding;
        Uint32 dur = wasHere ? SDL_GetTicks() - vmSince : 0;
        vmHolding = 0;
        if (!wasHere) return;
        if (dur >= NV_HOLD_MS) { menuOpenSeason(title_text, numSeason(season), 0); return; }
        group2 = 1;
        if (!nLines()) desc_episodes(title_text, numSeason(season));
        return;
      }
    }
    // LONG PRESS ON AN EPISODE ROW. Only in the list group: over the header there
    // is no episode to mark.
    if (ehOk && group2 == 1) {
      if (ev->type == SDL_KEYDOWN && !ev->key.repeat) {
        vmHolding = 1; vmSince = SDL_GetTicks(); return;
      }
      if (ev->type == SDL_KEYUP) {
        // THE GUARD CHECKS WHETHER IT WAS PRESSED HERE, and not the duration.
        // Releasing without having pressed on this layer is not a click — the
        // one on top may have closed on KEYDOWN and the KEYUP leaked down to here;
        // it is the same guard that home.c, detail.c and ctxmenu.c already have,
        // for the same defect.
        //
        // TESTING `dur != 0` INSTEAD SWALLOWS THE QUICK TAP: press and release in
        // the same millisecond give dur=0, which is legitimate. That is how the
        // first version was, and tests/player.sh caught it on the first round.
        int wasHere = vmHolding;
        Uint32 dur = wasHere ? SDL_GetTicks() - vmSince : 0;
        vmHolding = 0;
        if (!wasHere) return;
        if (dur >= NV_HOLD_MS) {
          const CatEp *e2 = epLine(focus);
          if (e2) menuOpen(title_text, e2->season, e2->episode2, e2->name_str, 0);
          return;
        }
        // SHORT TAP OPENS THE EPISODE, and the action happens HERE and not in the
        // old branch down below: the KEYUP is the only moment that knows the
        // DURATION, and it is what separates opening from holding. Leaving that to
        // the KEYDOWN would make the long press never exist, because the episode
        // would already have opened.
        { const CatEp *e2 = epLine(focus);
          if (e2) {
            if (e2->season != currentT || e2->episode2 != currentE) {
              requestT = e2->season; requestE = e2->episode2;
            }
            is_open = 0;
          } }
        return;
      }
    }
    if (ev->type == SDL_KEYUP) { vmHolding = 0; return; }
  }
  if (ev->type != SDL_KEYDOWN) return;
  SDL_Keycode k = ev->key.keysym.sym;
  // THE OK WAS ALREADY DECIDED ON THE KEYUP above (it is the only way to know
  // the DURATION). Letting the KEYDOWN fall into the old branch would open the
  // episode before the long press could exist.
  if ((k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) && group2 >= 0)
    return;
  if(k==SDLK_r) { desc_episodes(title_text,numSeason(season)); return; }
  if (k == SDLK_ESCAPE || k == SDLK_BACKSPACE || k == SDLK_DELETE || k == SDLK_AC_BACK) {
    is_open = 0; return;
  }
  int nt = nSeasons(), n = nLines();
  if (k == SDLK_UP) { if (group2 == 1 && focus > 0) focus--; else group2--; }
  if (k == SDLK_DOWN) { if (group2 < 1) group2++; else if (focus < n - 1) focus++; }
  if (group2 < -1) group2 = -1;
  if (group2 == 0 && (k == SDLK_LEFT || k == SDLK_RIGHT)) {
    int new2 = season + (k == SDLK_RIGHT ? 1 : -1);
    if (new2 >= 0 && new2 < nt) {
      season = new2; focus = 0; scroll = 0;
      // SWITCHING TABS IS AN EXPLICIT REQUEST to restart the list: here the top
      // is the right place, and the target becomes the first episode of the new
      // season (the synchronizer in episodes_update writes it on the next
      // frame, when the list is already its own).
      locateCurrent = 0; noSpringScroll = 1;
      desc_episodes(title_text, numSeason(season));
    }
  }
  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    if (group2 == -1) is_open = 0;
    else if (group2 == 0) {
      group2 = 1;
      if (!n) desc_episodes(title_text,numSeason(season));
    }
    else {
      const CatEp *ep = epLine(focus);
      if (ep) {
        if (ep->season != currentT || ep->episode2 != currentE) {
          requestT = ep->season; requestE = ep->episode2;
        }
        is_open = 0;
      }
    }
  }
}
void episodes_update(float dt) {
  anim = anim_spring(anim, is_open ? 1 : 0, dt, NV_SPRING_SCREEN);
  if(!is_open && anim<.005f) return;
  desc_episodes_pending();
  int n = nLines();
  // THE LIST VANISHED: IT IS NOT "GO BACK TO THE START", IT IS "WAIT" — issue
  // #102. Rearms the location instead of letting the clamp below zero the focus;
  // whoever knows where the person was is targetE, and it doesn't depend on the
  // list.
  if (!n) locateCurrent = 1;
  else if (locateCurrent) {
    for (int i = 0; i < n; i++) {
      const CatEp *l = epLine(i);
      if (l && l->episode2 == targetE) { focus = i; break; }
    }
    // NO SPRING on the frame where the row is found: the list arrived after the
    // sheet opened, and animating from here is the jump the report describes.
    locateCurrent = 0; noSpringScroll = 1;
  }
  if (focus >= n) focus = n > 0 ? n - 1 : 0;
  // THE TARGET FOLLOWS THE FOCUS while the list exists — and as soon as the
  // person moves with the d-pad (or switches tabs) it updates what will be found
  // again later.
  if (n) { const CatEp *l = epLine(focus); if (l) targetE = l->episode2; }
  float area = NV_SCREEN_H - EP_TOP - 36;
  float max = n * EP_ROW - area;
  float target = scroll;
  if(focus*EP_ROW<scroll) target=focus*EP_ROW;
  if((focus+1)*EP_ROW>scroll+area) target=(focus+1)*EP_ROW-area;
  if (target > max) target = max;
  if (target < 0) target = 0;
  if (noSpringScroll) { scroll = target; velScroll = 0.0f; }
  else scroll = anim_spring2(&velScroll, scroll, target, dt, NV_SPRING2_SCROLL);
  noSpringScroll = 0;
}
// POINTER (#99) on the sheet: row and "Fechar" (Close) focus like the arrows;
// the season tab switches only on CLICK (switching on hover would reload the
// list from under the hand). Clicking outside the panel closes it.
static void pointerEpLine(int i, int b) { (void)b; if (i >= 0 && i < nLines()) { group2 = 1; focus = i; } }
static void pointerEpClose(int a, int b) { (void)a; (void)b; group2 = -1; }
static void pointerEpOutside(int a, int b) { (void)a; (void)b; is_open = 0; }
static void pointerEpSeason(int i, int b) {
  (void)b;
  if (i < 0 || i >= nSeasons()) return;
  group2 = 0;
  if (i == season) return;
  season = i; focus = 0; scroll = 0;
  locateCurrent = 0; noSpringScroll = 1;
  desc_episodes(title_text, numSeason(season));
}

#define EP_FOCUS_N 64
static RevealFocus lineFocus[EP_FOCUS_N], closeFocus;

// One line of the list, as it looks with the focus or without it.
static void drawEpLine(const CatEp *ep, int sel, float x, float y, float a) {
  float ar, ag, ab, ink = settings_accent_ink(&ar, &ag, &ab);
  int focusTxt = (int)(ink * 255.0f + 0.5f);
  GfxRect row = { x+40, y, EP_W-80, EP_ROW-14 };
  // Each episode gets a dark base, almost merged into the panel; the focus
  // rises to plum. The short difference preserves the rhythm of the cards
  // without stacking borders or letting the pink accent dominate the sheet.
  if (sel) {
    if (ink < .5f) {
      // A white accent asks for a light surface: the dark ink returned by
      // settings_accent_ink now has real contrast, not just theoretical.
      gfx_color(row,.12f,.78f,.79f,.82f,.98f*a);
    } else {
      gfx_color(row,.12f,.088f+ar*.055f,.075f+ag*.035f,
              .09f+ab*.045f,.98f*a);
    }
  } else {
    gfx_color(row,.12f,.062f,.066f,.079f,.92f*a);
  }
  const CatItem *ci=cat_item(title_text);
  const char *art_img=ep->thumb[0]?ep->thumb:(ci?ci->backdrop:"");
  GLuint tex=tex_get_larg(art_img,184);
  // A still that doesn't exist (neither metahub nor TMDB): the series' background,
  // with the badge's T%dE%d on top, instead of the empty frame. See detail.c.
  if(!tex&&ep->thumb[0]&&tex_failed(ep->thumb)&&ci){
    const char *res=ci->backdrop[0]?ci->backdrop:ci->poster;
    GLuint t3=res[0]?tex_get_larg(res,184):0;
    if(t3){art_img=res;tex=t3;}
  }
  GfxRect tr={x+54,y+14,184,130};
  gfx_color(tr,.10f,sel?.16f:.145f,sel?.17f:.15f,sel?.20f:.17f,a);
  // BLURRING UNWATCHED (#133), with the same rule as the detail card:
  // only what the map states as watched stays sharp — and what is playing
  // now, which the person is already seeing. Without a ready copy, the
  // background stays.
  if(tex&&settings_blur_not_watched()&&
     !(ep->season==currentT&&ep->episode2==currentE)&&
     !(ci&&watched_ep_state(cat_id_source(ci),ep->season,ep->episode2)==1))
    tex=gfx_blurred(tex,art_img);
  if(tex){gfx_tex_aspect_current=tex_aspect(art_img);gfx_rect(tr,tex,GFX_CARD,0,0,0,.10f,0,0,0,a);gfx_tex_aspect_current=0;}
  char num[40];snprintf(num,sizeof num,i18n("S%dE%d"),ep->season,ep->episode2);
  gfx_color((GfxRect){tr.x+8,tr.y+92,72,30},.15f,
          sel?.045f:.025f,sel?.048f:.025f,sel?.06f:.03f,.92f*a);
  { int badgeTxt = sel && ink < .5f ? 242 : sel ? focusTxt : 240;
    txt_draw_alpha(txt_line(TXT_MINI,num,badgeTxt,badgeTxt,
                                 sel && ink < .5f ? 245 : badgeTxt,255),
                       tr.x+15,tr.y+97,a); }
  float tx=x+260, w=EP_W-310;
  txt_draw_alpha(txt_line_cut(TXT_PANEL_ITEM,ep->name_str[0]?ep->name_str:num,
                                     sel?focusTxt:242,sel?focusTxt:243,
                                     sel?focusTxt:245,255,w),tx,y+16,a);
  int current=ep->season==currentT && ep->episode2==currentE;
  // THE STATE COMES FROM THE MAP, and no longer from extras.c's [20][40]
  // matrix. The matrix only stores the "yes": it doesn't distinguish "didn't
  // watch" from "don't know", and silently cut off season 21 and episode 40.
  // The map distinguishes, and it is what the batch-marking actions change —
  // drawing from one source and acting on another would make the row not
  // change after the gesture.
  const CatItem *cim=cat_item(title_text);
  int watched=cim?watched_ep_state(cim->imdb,ep->season,ep->episode2):-1;
  char state[96];
  if(current) snprintf(state,sizeof state,"Now playing");
  else if(watched==1) snprintf(state,sizeof state,i18n("✓ Watched%s%s"),ep->duration[0]?" · ":"",ep->duration);
  else snprintf(state,sizeof state,"%s%s%s",ep->data,ep->data[0]&&ep->duration[0]?" · ":"",ep->duration);
  if (current)
    gfx_color((GfxRect){tx-18,y+25,8,8},.5f,ar,ag,ab,.95f*a);
  { int er,eg,eb;
    if (current) { er=sel?focusTxt:(int)(ar*255.0f+0.5f); eg=sel?focusTxt:(int)(ag*255.0f+0.5f); eb=sel?focusTxt:(int)(ab*255.0f+0.5f); }
    else if (watched==1) er=eg=eb=sel?focusTxt:198;
    else er=eg=eb=sel?focusTxt:180;
    TxtLine le=txt_line_cut(TXT_PG_END,state,er,eg,eb,255,w);
    txt_draw_alpha(le,tx,y+48,a);
    // TMDB vote per episode (issue #87), in the same dark badge that the episode
    // card on the detail page uses for Trakt and TMDB.
    if(ep->rating>0){
      char value[32];
      snprintf(value,sizeof value,settings_lang_english()?"TMDB %d.%d":"TMDB %d,%d",ep->rating/10,ep->rating%10);
      TxtLine ln=txt_line(TXT_PG_END,value,229,231,236,255);
      GfxRect badge={tx+le.w+10,y+45,ln.w+14,26};
      gfx_color(badge,.18f,sel?.08f:.15f,sel?.085f:.15f,sel?.10f:.17f,.94f*a);
      txt_draw_alpha(ln,badge.x+7,y+48,a);
    } }
  txt_block(TXT_PG_END,ep->synopsis,sel?focusTxt*.78f:186,sel?focusTxt*.80f:188,
           sel?focusTxt*.84f:194,tx,y+78,w,25,a,3);
}

void episodes_draw(void) {
  Uint32 now = SDL_GetTicks();
  if (anim < .005f) return;
  txt_boost(8);   // a line that takes the focus needs its words in the other ink at once
  float x = NV_SCREEN_W - EP_W + (1 - anim) * EP_W;
  float ar, ag, ab;
  float ink = settings_accent_ink(&ar, &ag, &ab);
  int focusTxt = (int)(ink * 255.0f + 0.5f);
  gfx_color((GfxRect){0,0,NV_SCREEN_W,NV_SCREEN_H},0,.02f,.02f,.025f,.35f*anim);
  gfx_color((GfxRect){x,0,EP_W,NV_SCREEN_H},.025f,.038f,.041f,.052f,anim);
  // The hierarchy comes from typography and surfaces, not from a halo at the top:
  // the colored light washed out the background and competed with the focused
  // season and row.
  txt_draw_alpha(txt_line(TXT_PANEL_TITLE,"Episodes",240,241,243,255),x+40,44,anim);
  int ptr = is_open && anim > .5f && !vmIsOpen && pointer_active();
  if (ptr) {
    pointer_target(0, 0, x, NV_SCREEN_H, NULL, pointerEpOutside, 0, 0);
    pointer_target(x, 0, EP_W, NV_SCREEN_H, NULL, NULL, 0, 0);
    pointer_target(x+EP_W-146, 44, 110, 50, pointerEpClose, NULL, 0, 0);
  }
  { float f = reveal_focus(&closeFocus, group2==-1, now);
    // Ghost action: no permanent box, the surface appears only when it gets
    // focus, with the same restrained tone used by the season selection.
    if (f > 0.0f)
      gfx_color((GfxRect){x+EP_W-146,44,110,50},.3f,
              ink>.5f?.15f+ar*.10f:.78f,
              ink>.5f?.065f+ag*.03f:.79f,
              ink>.5f?.09f+ab*.045f:.82f,anim*f);
    txt_draw_ink(TXT_PG_LABEL,"Close",0,190,focusTxt,f,x+EP_W-130,55,anim); }
  gfx_crop(x+36,120,EP_W-72,64);
  int first = season > 1 ? season - 1 : 0;
  for (int i = first; i < nSeasons() && i < first+3; i++) {
    float tx = x+40+(i-first)*212;
    int sel = i == season;
    if (ptr) pointer_target(tx, 120, 196, 64, NULL, pointerEpSeason, i, 0);
    int br=sel?focusTxt:210, bg=sel?focusTxt:210, bb=sel?focusTxt:210;
    // The season is a tab, not a filled button: the accent on the text and the
    // short stroke show the selection without competing with the list's
    // thumbnails.
    char s[48]; snprintf(s,sizeof s,i18n("Season %d"),numSeason(i));
    TxtLine l=txt_line(TXT_PG_LABEL,s,br,bg,bb,255);
    // Whole season watched: the same check as the title page's season tabs.
    float ck = episodes_season_watched(title_text, numSeason(i)) ? 26.0f : 0.0f;
    float lx = tx+(196-l.w-ck)*.5f;
    if (ck > 0.0f)
      gfx_icon((GfxRect){lx,138+(l.h-18)*.5f,18,18},"check",
               br/255.0f,bg/255.0f,bb/255.0f,anim);
    txt_draw_alpha(l,lx+ck,138,anim);
    if (sel) {
      float rail = l.w + 16.0f;
      gfx_color((GfxRect){tx+(196-rail)*.5f,180,rail,3},1.5f,ar,ag,ab,
              anim*(group2==0?1.0f:.62f));
    }
  }
  gfx_no_crop();
  gfx_crop(x+36,EP_TOP,EP_W-72,NV_SCREEN_H-EP_TOP-32);
  int n=nLines();
  for (int i=0;i<n;i++) {
    float y=EP_TOP+i*EP_ROW-scroll;
    if (y+EP_ROW<EP_TOP || y>NV_SCREEN_H-32) continue;
    const CatEp *ep=epLine(i);
    int sel=group2==1 && i==focus;
    GfxRect row={x+40,y,EP_W-80,EP_ROW-14};
    if (ptr) {
      float t = y < EP_TOP ? EP_TOP : y;
      float b = y + row.h > NV_SCREEN_H - 32 ? NV_SCREEN_H - 32 : y + row.h;
      if (b > t) pointer_target(row.x, t, row.w, b - t, pointerEpLine, NULL, i, 0);
    }
    // The focused look comes in over the resting one, which leaves once covered.
    { float f = reveal_focus(&lineFocus[i % EP_FOCUS_N], sel, now);
      if (f < 1.0f) drawEpLine(ep, 0, x, y, anim);
      if (f > 0.0f) drawEpLine(ep, 1, x, y, anim * f); }
  }
  if(!n && settings_style16() && desc_episodes_loading(title_text)) {
    // 1.6: three episode rows taking shape while the list loads.
    for(int k=0;k<3;k++) {
      float yk=EP_TOP+40+k*150;
      gfx_skeleton((GfxRect){x+56,yk,240,135},.12f,NV_COLOR_SKELETON_R,NV_COLOR_SKELETON_G,NV_COLOR_SKELETON_B,anim);
      left_bar(x+320,yk+10,320,26,anim);
      left_lines(x+320,yk+56,EP_W-440,2,30,anim*.8f);
    }
  } else
  if(!n) txt_block(TXT_PG_END,desc_episodes_loading(title_text)?
    "Loading episodes…":"Episodes unavailable. Pick the season and press OK to try again.",
    196,198,204,x+56,EP_TOP+40,EP_W-112,28,anim,4);
  gfx_no_crop();
  if(n) {
    char counter[48];snprintf(counter,sizeof counter,i18n("%d of %d episodes"),focus+1,n);
    txt_draw_alpha(txt_line(TXT_MINI,counter,170,173,181,255),x+40,NV_SCREEN_H-26,anim);
  }
  // GESTURE HINT, written on the screen. A long press doesn't discover itself on
  // a D-pad — it was the lesson of the poster menu, which got the same line.
  if(n && group2==1 && !vmIsOpen) {
    txt_draw_alpha(txt_line(TXT_MINI,"Hold OK to mark as watched",
                                 174,177,186,255),x+300,NV_SCREEN_H-26,anim*.9f);
  }
  // The same hint on the tab: the season gesture doesn't discover itself either.
  if(group2==0 && !vmIsOpen) {
    txt_draw_alpha(txt_line(TXT_MINI,i18n("Hold OK to mark the season"),
                                 174,177,186,255),x+300,NV_SCREEN_H-26,anim*.9f);
  }

  menuDraw(x, EP_W, anim);
  
}

// --- THE MENU ALONE, OVER ANOTHER SCREEN -------------------------------------
//
// The detail page uses this. See the comment on VM_SOURCES: there the short tap
// on the card opens the sources and the long press now opens this menu, so it
// carries the door it took over.
void episodes_menu_watched(int idxCat, int season, int episode2,
                          const char *name_str) {
  menuOpen(idxCat, season, episode2, name_str, 1);
}
void episodes_menu_season(int idxCat, int season) {
  menuOpenSeason(idxCat, season, 1);
}
int  episodes_batch(int idxCat, int season, WatchedPair *out2, int max) {
  return buildBatch(idxCat, VM_TEMP, season, 0, out2, max);
}
int  episodes_menu_mode_season(void) { return vmIsOpen && vmModeTemp; }
int  episodes_menu_is_open(void) { return vmIsOpen && vmSo; }
int  episodes_menu_is_open_any(void) { return vmIsOpen; }
void episodes_menu_event(const SDL_Event *e) {
  if (vmIsOpen && vmSo) menuEvent(e);
}
void episodes_menu_draw(void) {
  if (vmSo) menuDraw(0.0f, (float)NV_SCREEN_W, 1.0f);
}
void episodes_menu_consume_ok(void) { if (vmIsOpen) vmConsume = 1; }
int  episodes_menu_asked_sources(void) { int v = vmSourcesPed; vmSourcesPed = 0; return v; }
