// Profile and Stats: ONE SCREEN, no scrolling.
//
// The previous version was a 2180px document with four sections, ~49 numerals,
// ~43 colors and seven text styles. At 3 m none of it was readable: three nearly
// equal violets did three different jobs, the same pair of integers
// appeared in three encodings (tiles, proportion bar and percentage) and the
// only navigation text on the screen was at 15px, which text.c documents as
// a BADGE size and not a reading size.
//
// The rule for this screen now is: ~7 facts, two focus stops (the calendar and the
// most-watched list), ONE data accent (the violet of the streak and of the lit
// cells) and the focus ring in the THEME's accent, like the other twelve screens of the
// app. What was a third encoding of an already shown number was deleted, not
// restyled.
//
// With no scrolling there is no PF_DOC_H, scroll, velScroll, SECAO_Y or visible(): all
// the coordinates here are the final position on the 1080 screen.
#include "profile.h"
#include "lang.h"
#include "anim.h"
#include "gfx.h"
#include "layout.h"
#include "text.h"
#include "tex_cache.h"
#include "settings.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define PF_X             settings_content_x()
#define PF_W            (NV_SCREEN_W-PF_X-NV_LEGACY_CONTENT_RIGHT)

// BAND 1: page title, in the top margin as in settings.c.
// BAND 2: identity on the left and the four numbers on the right.
#define PF_SUMMARY_Y      196.0f
#define PF_AVATAR        108.0f
#define PF_NUM_N            4
// BAND 3: two section headers and, below, the two content columns.
#define PF_SECTION_Y       348.0f
#define PF_CONT_Y        406.0f
#define PF_DIR_X        (PF_X+PF_W*0.37f)
#define PF_DIR_W        (PF_W*0.63f)

// Calendar: 42px cells and 6 rows cover 31 days with any first
// day of the week (31+6 = 37 cells). No numeral inside: the cell is color.
#define PF_CEL            42.0f
#define PF_CEL_GAP        10.0f
#define PF_CAL_PAD        28.0f
#define PF_CAL_LINES      6
#define PF_CAL_TOP       74.0f   // top of the panel to the 1st row of cells
#define PF_CAL_W         (PF_CEL*7.0f+PF_CEL_GAP*6.0f+PF_CAL_PAD*2.0f)
#define PF_CAL_H         (PF_CAL_TOP+PF_CEL*PF_CAL_LINES \
                          +PF_CEL_GAP*(PF_CAL_LINES-1)+PF_CAL_PAD)
#define PF_CAL_SUB_Y     (PF_CONT_Y+PF_CAL_H+18.0f)
#define PF_GEN_Y         902.0f
#define PF_GEN_VIS          4

#define PF_CARD_H        122.0f
#define PF_CARD_GAP       22.0f
#define PF_CARD_ART_W   160.0f
#define PF_CARD_ART_H    90.0f
#define PF_CARD_PAD       18.0f

#define PF_NOTICE_H        54.0f
#define PF_NOTICE_Y       (NV_SCREEN_H-PF_NOTICE_H-12.0f)
// ONE footer line, in a FIXED position (settings.c:2612). Not four hints
// that teleport to the focused section.
#define PF_FOOTER_Y      (PF_NOTICE_Y-40.0f)
#define PF_CONTENT_H    (PF_FOOTER_Y-6.0f)

#define PF_SECTIONS          2   // 0 = calendario, 1 = mais vistos

// TEXT PALETTE: three levels, and only that. The previous fourteen grays collapsed
// into five perceptual bands anyway.
#define PF_STRONG   244
#define PF_MID   206
#define PF_WEAK   162
// DATA ACCENT, just one: the streak's numeral and the lit calendar cells.
// The FOCUS ring doesn't use this violet — it uses settings_accent(), the accent the
// person chose, as on the other screens.
#define PF_AC_R   0.745f
#define PF_AC_G   0.435f
#define PF_AC_B   0.878f

// Four hues SEPARATE from each other and from the interface violet. The old palette
// had eight, four of them in the same family as the accent — the genre pills
// looked like the same thing four times.
static const uint32_t PALETTE[PF_GEN_VIS] = {
  0x3C9FE8, 0xE8A33C, 0x4FC08D, 0xE8636F
};

// NUMBER COLUMNS, as a fraction of PF_W: x of each one and its usable width.
// They are NOT equal on purpose. With a uniform step "39h 44min" in 56px came out
// truncated as "39h…", and the last column cut off precisely the "no mês" that is the
// streak's caveat. The last one goes to the right margin.
static const float PF_NUM_FX[PF_NUM_N] = { 0.34f, 0.56f, 0.68f, 0.80f };
static const float PF_NUM_FW[PF_NUM_N] = { 0.21f, 0.11f, 0.11f, 0.20f };

static ProfileData data;
static int is_open, quit, loading, hasData;
static int hasIdentity;
static int section, item, chosen = -1;
static int day, requestUpdate;
static char error[160];
#define PF_LOADING PROFILE_STATE_LOADING
#define PF_UPDATING PROFILE_STATE_UPDATING
#define PF_READY PROFILE_STATE_READY
#define PF_STALE PROFILE_STATE_STALE
#define PF_ERROR PROFILE_STATE_ERROR
static ProfileState state=PROFILE_STATE_LOADING;
static float entry, focusCal, focusItem[PROFILE_MAX_HIGHLIGHTS];

static int limit(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
static void rgb(uint32_t c, float *r, float *g, float *b) {
  *r = ((c >> 16) & 255) / 255.0f;
  *g = ((c >> 8) & 255) / 255.0f;
  *b = (c & 255) / 255.0f;
}
static void text(TxtStyle e, const char *s, int color, float x, float y, float a) {
  txt_draw_alpha(txt_line(e, s ? s : "", color, color, color, 255), x, y, a);
}
static void cut(TxtStyle e,const char *s,int c,float x,float y,float w,float a) {
  txt_draw_alpha(txt_line_cut(e,s,c,c,c,255,w),x,y,a);
}
// THE FOCUS GLOW is local, not a decorative layer over the whole screen. The
// slack uses the surface's height to keep the same look on cards and on
// cells; a single blotch per frame stays within the fill-rate limit.
static void glowFocus(GfxRect r, float f, float a) {
  float ar, ag, ab;
  GfxRect light;
  if (f <= 0.01f) return;
  settings_accent(&ar, &ag, &ab);
  light.x = r.x - r.h * 0.9f; light.y = r.y - r.h * 0.9f;
  light.w = r.w + r.h * 1.8f; light.h = r.h * 2.8f;
  gfx_rect(light, 0, GFX_SHADOW, 1.0f, 0, 0, 0.5f,
           ar, ag, ab, 0.35f * f * a);
}

// A content list uses a low surface at rest and a highlight fill
// in focus. The old ring left the row in the same heavy gray as the legacy
// screens and, in focus, looked like a button with no intermediate state.
static int surfaceLine(GfxRect r, float radius, float f, float a) {
  float ar, ag, ab;
  settings_accent(&ar, &ag, &ab);
  glowFocus(r, f, a);
  if (f > 0.01f) gfx_color(r, radius, ar, ag, ab, f * a);
  if (f < 0.99f)
    gfx_color(r, radius, 0.10f, 0.11f, 0.13f, (1.0f - f) * a);
  return f > 0.5f ? settings_ink_focus() : PF_STRONG;
}
static void number(char *s, size_t n, int v) { snprintf(s, n, "%d", v < 0 ? 0 : v); }
static void time_(char *s, size_t n, int minutes) {
  if (minutes < 0) minutes = 0;
  if (minutes < 60) snprintf(s, n, "%d min", minutes);
  else snprintf(s, n, "%dh %02dmin", minutes / 60, minutes % 60);
}
// How many highlights fit: the right column has a fixed height and doesn't scroll.
static int nCards(void) {
  return data.nHighlights < PROFILE_MAX_HIGHLIGHTS ? data.nHighlights
                                                 : PROFILE_MAX_HIGHLIGHTS;
}

int profile_start(void) {
  memset(&data, 0, sizeof(data));
  is_open = quit = hasData = hasIdentity = loading = 0;
  state = PF_LOADING;
  section = item = 0; chosen = -1;
  day = requestUpdate = 0; error[0] = 0;
  entry = focusCal = 0;
  memset(focusItem, 0, sizeof(focusItem));
  return 1;
}
void profile_end(void) { profile_start(); }
void profile_open(void) {
  // ALWAYS opens on the first stop. Checking `dados` here doesn't work: the screen is
  // opened before the snapshot arrives from the worker, so nDays is still 0 and the focus
  // was born in the right column. Whoever fixes the impossible state is
  // profile_set_data, which knows what arrived.
  is_open = 1; quit = 0; chosen = -1; item = 0; section = 0;
  requestUpdate = 0;
}
void profile_close(void) { is_open = 0; quit = 1; }
int profile_is_open(void) { return is_open; }
int profile_wants_quit(void) { int q = quit; quit = 0; return q; }
void profile_set_loading(int v) {
  loading = !!v;
  if(loading) state=hasData?PF_UPDATING:PF_LOADING;
}
void profile_set_error(const char *m) {
  snprintf(error,sizeof(error),"%s",m&&m[0]?m:"Could not refresh the history.");
  loading=0; state=hasData?PF_STALE:PF_ERROR;
}
void profile_set_state(ProfileState new_one, const char *m) {
  if (m && m[0]) snprintf(error, sizeof error, "%s", m);
  else if (new_one == PROFILE_STATE_READY || new_one == PROFILE_STATE_NO_ACTIVITY) error[0] = 0;
  loading = new_one == PROFILE_STATE_LOADING || new_one == PROFILE_STATE_UPDATING;
  state = new_one;
  if ((new_one == PROFILE_STATE_PRIVATE || new_one == PROFILE_STATE_DISCONNECTED || new_one == PROFILE_STATE_UNAVAILABLE) && hasData)
    state = PROFILE_STATE_STALE;
}
ProfileState profile_state(void) { return state; }
int profile_asked_update(void) { int p=requestUpdate; requestUpdate=0; return p; }

void profile_set_data(const ProfileData *d) {
  if (!d) {
    memset(&data,0,sizeof(data));hasData=hasIdentity=loading=0;
    section=item=day=0;
    chosen=-1;error[0]=0;state=PROFILE_STATE_LOADING;return;
  }
  data = *d;
  // The producer may fill fixed buffers up to the last byte. Closing all of them
  // here keeps the text and texture calls safe even with a truncated
  // payload coming from the network.
  data.name_str[sizeof(data.name_str)-1] = 0;
  data.user[sizeof(data.user)-1] = 0;
  data.avatar[sizeof(data.avatar)-1] = 0;
  data.period[sizeof(data.period)-1] = 0;
  data.notice[sizeof(data.notice)-1] = 0;
  if(data.minutes<0)data.minutes=0;
  if(data.plays<0)data.plays=0;
  if(data.movies<0)data.movies=0;
  if(data.episodes<0)data.episodes=0;
  // Monthly calendar: at most 31 days, even if the array has 42 slots.
  data.nDays = limit(data.nDays, 0, 31);
  data.firstDayWeek = limit(data.firstDayWeek, 0, 6);
  data.nGenres = limit(data.nGenres, 0, PROFILE_MAX_GENRES);
  data.nHighlights = limit(data.nHighlights, 0, PROFILE_MAX_HIGHLIGHTS);
  for (int i=0; i<data.nGenres; i++) {
    data.genres[i].name_str[sizeof(data.genres[i].name_str)-1] = 0;
    if(data.genres[i].amount<0)data.genres[i].amount=0;
  }
  for (int i=0; i<data.nHighlights; i++) {
    ProfileHighlight *p=&data.highlights[i];
    p->id[sizeof(p->id)-1]=0; p->title_text[sizeof(p->title_text)-1]=0;
    p->detail[sizeof(p->detail)-1]=0; p->poster[sizeof(p->poster)-1]=0;
    p->backdrop[sizeof(p->backdrop)-1]=0;
  }
  hasIdentity = data.name_str[0] || data.user[0] || data.avatar[0];
  hasData = hasIdentity || data.minutes > 0 || data.plays > 0 ||
             data.movies > 0 || data.episodes > 0 || data.nHighlights > 0;
  loading = 0;
  error[0]=0; state=hasData?(data.plays||data.nHighlights?PF_READY:PROFILE_STATE_NO_ACTIVITY):PF_ERROR; chosen=-1;
  day=limit(day,0,data.nDays?data.nDays-1:0);
  if(!hasData)section=0;
  if (item >= nCards()) item = nCards() ? nCards() - 1 : 0;
  // A stop only exists if it has a focusable child. Without a calendar the focus falls on the
  // cards; without cards it goes back to the calendar. (On the old screen sections 0 and
  // 3 had no child at all: focusing on them only moved a 14px dot.)
  if (section == 0 && data.nDays == 0 && nCards() > 0) section = 1;
  if (section == 1 && nCards() == 0) section = 0;
}

int profile_item_selected(ProfileHighlight *out2) {
  if (chosen < 0 || chosen >= data.nHighlights) return 0;
  if (out2) *out2 = data.highlights[chosen];
  chosen = -1;
  return 1;
}

void profile_event(const SDL_Event *e) {
  if (!is_open || !e || e->type != SDL_KEYDOWN) return;
  SDL_Keycode k = e->key.keysym.sym;
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE || k == SDLK_DELETE) {
    profile_close(); return;
  }
  if(k==SDLK_r || ((!hasData || error[0]) &&
     (k==SDLK_RETURN || k==SDLK_KP_ENTER))) {
    if(!loading)requestUpdate=1;
    return;
  }
  if (!hasData) return;
  // TWO real stops, side by side: the calendar on the left and the list of
  // most-watched on the right. Left/right switches column when the current column
  // ends; inside the calendar the arrows move day by day, with
  // continuity between weeks.
  if (section == 0 && data.nDays > 0) {
    if (k==SDLK_LEFT)  { if (day>0) { day--; return; } profile_close(); return; }
    if (k==SDLK_RIGHT) { if (day+1<data.nDays) { day++; return; }
                         if (nCards()) section=1; return; }
    if (k==SDLK_UP)    { if (day>=7) day-=7; return; }
    if (k==SDLK_DOWN)  { if (day+7<data.nDays) day+=7; return; }
    return;
  }
  if (section == 1) {
    if (k==SDLK_LEFT)  { if (data.nDays>0) section=0; else profile_close(); return; }
    if (k==SDLK_UP)    { if (item>0) item--; return; }
    if (k==SDLK_DOWN)  { if (item+1<nCards()) item++; return; }
    if (k==SDLK_RETURN || k==SDLK_KP_ENTER || k==SDLK_SPACE) {
      if (nCards() > 0) chosen = item;
      return;
    }
    return;
  }
  if (k == SDLK_LEFT) profile_close();
}

void profile_update(float dt, Uint32 now) {
  (void)now;
  int reduced=settings_animations_reduced();
  entry = anim_spring(entry, is_open ? 1.0f : 0.0f, dt, NV_SPRING_SCREEN);
  if (!is_open && entry < 0.002f) entry = 0;
  focusCal = anim_spring(focusCal, section == 0 ? 1.0f : 0.0f, dt, NV_SPRING_FOCUS);
  for (int i = 0; i < PROFILE_MAX_HIGHLIGHTS; i++)
    focusItem[i] = anim_spring(focusItem[i], section == 1 && i == item ? 1.0f : 0.0f,
                            dt, NV_SPRING_FOCUS);
  if(reduced) {
    entry=is_open?1:0;
    focusCal=(section==0);
    for(int i=0;i<PROFILE_MAX_HIGHLIGHTS;i++)focusItem[i]=(section==1&&i==item);
  }
}

// SECTION header in the house standard: TXT_HEADLINE, no violet dot and no
// navigation hint dangling off it (settings.c:2578, detail.c:3115).
static void titleSection(const char *s, float x, float a) {
  text(TXT_HEADLINE, s, PF_MID, x, PF_SECTION_Y, a);
}

static void titlePage(float a) {
  TxtLine t = txt_line(TXT_TITLE1, "Profile & Stats", PF_STRONG, PF_STRONG, PF_STRONG, 255);
  txt_draw_alpha(t, PF_X, NV_MARGIN_Y, a);
  // The period sits BESIDE the title, aligned at the baseline, like the Settings'
  // context line: it's the label of the cut, not one more piece of data.
  if (data.period[0]) {
    TxtLine p = txt_line(TXT_CAPTION, data.period, PF_WEAK, PF_WEAK, PF_WEAK, 255);
    txt_draw_alpha(p, PF_X + PF_W - p.w,
                       NV_MARGIN_Y + t.h - p.h - 12.0f, a);
  }
}

// Skeleton: the SAME rectangles, at the SAME coordinates as the real content, in
// NV_COR_ESQUELETO. The previous one put blocks at 144/214/342 and nothing appeared there,
// so the whole screen jumped when the data arrived.
static void drawLoading(Uint32 now, float a) {
  float pulse = settings_animations_reduced()?.55f:.48f+.12f*sinf((float)now*.004f);
  float p = pulse * a;
  #define PF_LEFT(r_,radius_) gfx_color((r_),(radius_),NV_COLOR_SKELETON_R, \
                                   NV_COLOR_SKELETON_G,NV_COLOR_SKELETON_B,p)
  titlePage(a);
  PF_LEFT(((GfxRect){PF_X,PF_SUMMARY_Y,PF_AVATAR,PF_AVATAR}), .5f);
  PF_LEFT(((GfxRect){PF_X+132,PF_SUMMARY_Y+4,300,40}), NV_RADIUS_BADGE);
  PF_LEFT(((GfxRect){PF_X+132,PF_SUMMARY_Y+54,170,22}), NV_RADIUS_BADGE);
  for (int i=0;i<PF_NUM_N;i++) {
    float x = PF_X + PF_W*PF_NUM_FX[i], w = PF_W*PF_NUM_FW[i];
    PF_LEFT(((GfxRect){x,PF_SUMMARY_Y-6,w*.62f,58}), NV_RADIUS_BADGE);
    PF_LEFT(((GfxRect){x,PF_SUMMARY_Y+66,w*.80f,22}), NV_RADIUS_BADGE);
  }
  PF_LEFT(((GfxRect){PF_X,PF_SECTION_Y+4,240,34}), NV_RADIUS_BADGE);
  PF_LEFT(((GfxRect){PF_DIR_X,PF_SECTION_Y+4,240,34}), NV_RADIUS_BADGE);
  PF_LEFT(((GfxRect){PF_X,PF_CONT_Y,PF_CAL_W,PF_CAL_H}), NV_RADIUS_CARD);
  PF_LEFT(((GfxRect){PF_X,PF_CAL_SUB_Y,PF_CAL_W*.62f,22}), NV_RADIUS_BADGE);
  PF_LEFT(((GfxRect){PF_X,PF_CAL_SUB_Y+NV_LD_CAPTION,PF_CAL_W*.78f,22}), NV_RADIUS_BADGE);
  for (int i=0;i<PF_GEN_VIS;i++) {
    float gw = PF_W*0.36f*.5f;
    PF_LEFT(((GfxRect){PF_X+(i%2)*gw,PF_GEN_Y+(i/2)*NV_LD_CAPTION+6,14,14}), NV_RADIUS_BADGE);
    PF_LEFT(((GfxRect){PF_X+(i%2)*gw+26,PF_GEN_Y+(i/2)*NV_LD_CAPTION,gw*.55f,22}), NV_RADIUS_BADGE);
  }
  for (int i=0;i<PROFILE_MAX_HIGHLIGHTS;i++)
    PF_LEFT(((GfxRect){PF_DIR_X,PF_CONT_Y+i*(PF_CARD_H+PF_CARD_GAP),
                      PF_DIR_W,PF_CARD_H}), NV_RADIUS_CARD);
  #undef PF_LEFT
}

static void drawEmpty(float a) {
  const char *title_text = "No plays in this period";
  const char *body_text = "Connect Trakt and watch a movie or episode. This summary only uses the history that is available.";
  GfxRect btn={PF_X,452,330,72};
  if (state == PROFILE_STATE_PRIVATE) {
    title_text = "Private profile or unshared history";
    body_text = "Trakt did not expose a public history for this account.";
  } else if (state == PROFILE_STATE_DISCONNECTED) {
    title_text = "Trakt disconnected";
    body_text = "Link Trakt to load identity, recent activity and stats.";
  } else if (state == PROFILE_STATE_UNAVAILABLE || state == PROFILE_STATE_ERROR) {
    title_text = "Profile unavailable";
    body_text = error[0] ? error : "Could not confirm this summary right now.";
  }
  titlePage(a);
  cut(TXT_TITLE2, title_text, PF_STRONG, PF_X, 248, PF_W*.72f, a);
  txt_block(TXT_BODY, body_text, PF_MID, PF_MID, PF_MID,
            PF_X, 340, 840, NV_LD_BODY, a, 3);
  // The screen's single button, always in focus: filled in the highlight color with
  // text by the theme's rule, with a short glow and no ring.
  { float ar,ag,ab; settings_accent(&ar,&ag,&ab);
    glowFocus(btn,1.0f,a);
    gfx_color(btn,NV_RADIUS_PILL,ar,ag,ab,a); }
  text(TXT_DET_BUTTON,"OK · Try again",settings_ink_focus(),PF_X+28,472,a);
}

// Band 2: who it is (left) and the FOUR numbers that remained (right).
// All in the SAME style — before, the total watched used TXT_TITLE1 (76), the
// streak used TXT_TITLE1 too and the counters TXT_TITLE2 (56), larger than
// the section headers.
static void drawSummary(float a) {
  char b[64], t[64];
  const char *rot[PF_NUM_N];
  char val[PF_NUM_N][64];
  float ident = PF_X + PF_AVATAR + 24.0f;

  { GfxRect av={PF_X,PF_SUMMARY_Y,PF_AVATAR,PF_AVATAR};
    GLuint tx=data.avatar[0]?tex_get_larg(data.avatar,PF_AVATAR+40.0f):0;
    gfx_color(av,.5f,NV_COLOR_SKELETON_R,NV_COLOR_SKELETON_G,NV_COLOR_SKELETON_B,a);
    if(tx){gfx_tex_aspect_current=tex_aspect(data.avatar);
           gfx_rect(av,tx,GFX_AVATAR,0,0,0,0,1,1,1,a);gfx_tex_aspect_current=0;}
    else gfx_icon((GfxRect){PF_X+24,PF_SUMMARY_Y+24,60,60},"menu_profile",
                   .82f,.83f,.86f,a);
  }
  if (data.name_str[0] || data.user[0]) {
    float w = PF_X + PF_W*PF_NUM_FX[0] - ident - 24.0f;
    if (data.name_str[0]) {
      cut(TXT_HEADLINE,data.name_str,PF_STRONG,ident,PF_SUMMARY_Y+16,w,a);
      if (data.user[0]) {
        snprintf(b,sizeof(b),"@%s",data.user);
        cut(TXT_CAPTION,b,PF_WEAK,ident,PF_SUMMARY_Y+16+NV_LD_HEADLINE,w,a);
      }
    } else {
      snprintf(b,sizeof(b),"@%s",data.user);
      cut(TXT_HEADLINE,b,PF_STRONG,ident,PF_SUMMARY_Y+16,w,a);
    }
  }

  if (data.minutes > 0) { time_(t,sizeof t,data.minutes);
                           snprintf(val[0],sizeof val[0],"%s",t);
                           rot[0]="assistidos"; }
  else { number(val[0],sizeof val[0],data.plays); rot[0]="plays"; }
  number(val[1],sizeof val[1],data.movies);     rot[1]="filmes";
  number(val[2],sizeof val[2],data.episodes);  rot[2]="episodes";
  number(val[3],sizeof val[3],data.streakCurrent);
  rot[3]=data.streakComplete?"day streak":"day streak this month";

  for (int i=0;i<PF_NUM_N;i++) {
    float x = PF_X + PF_W*PF_NUM_FX[i], w = PF_W*PF_NUM_FW[i];
    // The ONLY numeral with an accent is the streak — the promise of "one violet, and only
    // on data" is kept here and in the lit calendar cells.
    if (i==3) txt_draw_alpha(
        txt_line_cut(TXT_TITLE2,val[i],(int)(PF_AC_R*255),(int)(PF_AC_G*255),
                        (int)(PF_AC_B*255),255,w),x,PF_SUMMARY_Y,a);
    else cut(TXT_TITLE2,val[i],PF_STRONG,x,PF_SUMMARY_Y,w,a);
    cut(TXT_CAPTION,rot[i],PF_WEAK,x,PF_SUMMARY_Y+NV_LD_TITLE2,w,a);
  }
}

static void drawActivity(float a) {
  static const char *daysNo[7]={"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
  GfxRect panel={PF_X,PF_CONT_Y,PF_CAL_W,PF_CAL_H};
  float x0=PF_X+PF_CAL_PAD, y0=PF_CONT_Y+PF_CAL_TOP;
  int max=0;
  char b[96];

  titleSection("Activity rhythm", PF_X, a);
  // The grid is a reading surface, not a legacy gray panel. The
  // contrast comes from the cells and the focus, so the base stays cool and low.
  gfx_color(panel,NV_RADIUS_CARD,0.10f,0.11f,0.13f,.96f*a);
  for(int c=0;c<7;c++) {
    TxtLine l=txt_line(TXT_CAPTION,daysNo[c],PF_WEAK,PF_WEAK,PF_WEAK,255);
    txt_draw_alpha(l,x0+c*(PF_CEL+PF_CEL_GAP)+(PF_CEL-l.w)*.5f,
                       PF_CONT_Y+PF_CAL_PAD+2.0f,a);
  }
  for(int i=0;i<data.nDays;i++) if(data.activity[i]>max) max=data.activity[i];
  for(int i=0;i<data.nDays;i++) {
    int p=data.firstDayWeek+i, col=p%7, lin=p/7;
    GfxRect c={x0+col*(PF_CEL+PF_CEL_GAP),y0+lin*(PF_CEL+PF_CEL_GAP),PF_CEL,PF_CEL};
    if(lin>=PF_CAL_LINES) break;
    // TWO intensities, not five. The selected day abandons the data violet
    // and uses the theme's highlight, like the focus of a row; the 6% scale
    // fits in the 10px gap between cells and makes the selection legible from afar.
    { float f = i == day ? focusCal : 0.0f;
      float esc = 1.0f + 0.06f * f;
      GfxRect dc = { c.x - c.w * (esc - 1.0f) * 0.5f,
                     c.y - c.h * (esc - 1.0f) * 0.5f,
                     c.w * esc, c.h * esc };
      float cr, cg, cb, ca;
      if (!data.activity[i]) {
        cr = 0.145f; cg = 0.15f; cb = 0.17f; ca = 1.0f;
      } else if (max > 1 && data.activity[i] * 2 <= max) {
        cr = PF_AC_R; cg = PF_AC_G; cb = PF_AC_B; ca = 0.52f;
      } else {
        cr = PF_AC_R; cg = PF_AC_G; cb = PF_AC_B; ca = 1.0f;
      }
      glowFocus(dc, f, a);
      if (f > 0.01f) {
        float ar, ag, ab; settings_accent(&ar, &ag, &ab);
        gfx_color(dc,NV_RADIUS_BADGE,ar,ag,ab,f*a);
      }
      if (f < 0.99f)
        gfx_color(dc,NV_RADIUS_BADGE,cr,cg,cb,ca*(1.0f-f)*a);
    }
  }
  if(data.nDays)snprintf(b,sizeof(b),i18n("Day %d: %u plays"),day+1,data.activity[day]);
  else snprintf(b,sizeof(b),"Daily activity unavailable");
  cut(TXT_CAPTION,b,PF_MID,PF_X,PF_CAL_SUB_Y,PF_CAL_W,a);
  snprintf(b,sizeof(b),i18n("%d of %d active days this month"),data.daysActiveMonth,data.nDays);
  cut(TXT_CAPTION,b,PF_WEAK,PF_X,PF_CAL_SUB_Y+NV_LD_CAPTION,PF_CAL_W,a);
}

// Genres: ONLY the pills, in two rows of two. The eight-color proportional strip
// that sat above them said the same thing worse, and four of the eight
// colors were the same interface violet.
static void drawGenres(float a) {
  int n = data.nGenres < PF_GEN_VIS ? data.nGenres : PF_GEN_VIS;
  float w = PF_W*0.36f*.5f;
  if (!n) return;
  for (int i=0;i<n;i++) {
    float r,g,bl;
    float xx=PF_X+(i%2)*w, yy=PF_GEN_Y+(i/2)*NV_LD_CAPTION;
    char rot[80];
    rgb(data.genres[i].color?data.genres[i].color:PALETTE[i],&r,&g,&bl);
    gfx_color((GfxRect){xx,yy+6,14,14},NV_RADIUS_BADGE,r,g,bl,a);
    // i18n ON THE NAME, BEFORE COMPOSING. The translation happens inside txt_line,
    // on the WHOLE string — and "Comédia · 32" never matches any key.
    // It was the defect in photo 06-profile.png: the whole screen in English with
    // "Comédia", "Mistério" and "Terror" in the middle. Same family as commit 81216de.
    snprintf(rot,sizeof(rot),"%s · %d",i18n(data.genres[i].name_str),
             data.genres[i].amount);
    cut(TXT_CAPTION,rot,PF_MID,xx+26,yy,w-46,a);
  }
}

static void drawHighlights(float a) {
  int n = nCards();
  titleSection("Most watched", PF_DIR_X, a);
  if(!n) { text(TXT_BODY,"Nothing stands out in this period.",PF_WEAK,
                 PF_DIR_X,PF_CONT_Y+8,a); return; }
  for(int i=0;i<n;i++) {
    float f=focusItem[i];
    GfxRect r={PF_DIR_X,PF_CONT_Y+i*(PF_CARD_H+PF_CARD_GAP),PF_DIR_W,PF_CARD_H};
    float tx0=r.x+PF_CARD_PAD+PF_CARD_ART_W+NV_HOME_TEXT_GUTTER;
    float tw=r.x+r.w-PF_CARD_PAD-tx0;
    GfxRect mini={r.x+PF_CARD_PAD,r.y+(PF_CARD_H-PF_CARD_ART_H)*.5f,
                  PF_CARD_ART_W,PF_CARD_ART_H};
    const char *art=data.highlights[i].backdrop[0]?data.highlights[i].backdrop
                                                  :data.highlights[i].poster;
    GLuint tex=art[0]?tex_get_larg(art,mini.w):0;
    char line[200];
    // The focus is now the surface itself, not a blue border around the
    // old gray. The tint follows the spring so it never flashes light on light
    // in the middle of the transition.
    int inkTitle = surfaceLine(r,NV_RADIUS_CARD,f,a);
    int inkMeta = f > 0.5f ? settings_ink_focus2() : PF_WEAK;
    if(tex){gfx_tex_aspect_current=tex_aspect(art);
            gfx_rect(mini,tex,GFX_CARD,f,0,0,NV_RADIUS_CARD,1,1,1,a);
            gfx_tex_aspect_current=0;}
    else gfx_color(mini,NV_RADIUS_CARD,NV_COLOR_SKELETON_R,NV_COLOR_SKELETON_G,
                 NV_COLOR_SKELETON_B,a);
    cut(TXT_CALLOUT,data.highlights[i].title_text,inkTitle,tx0,r.y+30,tw,a);
    // ONE line of support, not two overlapping ones (the previous two were 25px
    // from each other against NV_LD_CAPTION 29 — NEGATIVE leading — and the lower one
    // still overflowed the card). The ranking's "#N" is gone: the list's order IS
    // the position. The duration went with it: it's plays x runtime, the same number
    // beside it again, and it was what made the line need truncation.
    snprintf(line,sizeof line,i18n("%d plays"),data.highlights[i].plays);
    if(data.highlights[i].detail[0]) {
      char together[240];
      snprintf(together,sizeof together,"%s  ·  %s",data.highlights[i].detail,line);
      cut(TXT_CAPTION,together,inkMeta,tx0,r.y+30+NV_LD_CALLOUT,tw,a);
    } else cut(TXT_CAPTION,line,inkMeta,tx0,r.y+30+NV_LD_CALLOUT,tw,a);
  }
}

void profile_draw(Uint32 now) {
  if (entry <= .002f) return;
  float a=entry;
  gfx_color((GfxRect){0,0,NV_SCREEN_W,NV_SCREEN_H},0,
          NV_COLOR_BG_R,NV_COLOR_BG_G,NV_COLOR_BG_B,a);
  // ONE clip, opened here and closed here. The previous version called
  // gfx_no_crop() at the end of the highlights, which TURNS OFF the scissor instead of
  // restoring the outer clip — it only caused no defect because it was the last
  // drawing on the screen.
  gfx_crop(0,0,NV_SCREEN_W,PF_CONTENT_H);
  if(loading && !hasData) drawLoading(now,a);
  else if(!hasData) drawEmpty(a);
  else {
    titlePage(a);
    drawSummary(a);
    drawActivity(a);
    drawGenres(a);
    drawHighlights(a);
  }
  gfx_no_crop();

  if (hasData)
    text(TXT_CAPTION,"Arrows: navigate  ·  OK: open  ·  Back: menu",
          PF_WEAK,PF_X,PF_FOOTER_Y,a);
  else
    text(TXT_CAPTION,"OK: try again  ·  Back: menu",
          PF_WEAK,PF_X,PF_FOOTER_Y,a);

  char noticeBuf[320];
  const char *notice=NULL;
  if(error[0]){
    if(state==PF_STALE)snprintf(noticeBuf,sizeof noticeBuf,i18n("Refresh unavailable · showing the last summary received. %s"),error);
    else snprintf(noticeBuf,sizeof noticeBuf,"%s",error);
    notice=noticeBuf;
  } else if(loading)notice="Refreshing history without dropping what is already shown…";
  else notice=data.notice[0]?data.notice:data.partial?"Partial history: the totals count only the records loaded so far.":NULL;
  if(notice){
    gfx_color((GfxRect){PF_X,PF_NOTICE_Y,PF_W,PF_NOTICE_H},NV_RADIUS_PILL,
            0.10f,0.11f,0.13f,.96f*a);
    TxtLine l=txt_line_cut(TXT_CAPTION,notice,PF_MID,PF_MID,PF_MID,255,PF_W-40);
    txt_draw_alpha(l,PF_X+20,PF_NOTICE_Y+(PF_NOTICE_H-l.h)*.5f,a);
  }
}
