#include "autosync.h"
#include "sub_pref.h"
#include "sub_memo.h"
#include "data.h"
#include "tracks.h"
#include "audio_kind.h"
#include "lang.h"
#include "player.h"
#include "video.h"
#include "addons.h"
#include "gfx.h"
#include "text.h"
#include "anim.h"
#include "reveal.h"
#include "layout.h"
#include "subtitle.h"
#include "subtitle_engine.h"
#include "guests.h"
#include "ass_render.h"
#include "settings.h"
#include "catalog.h"
#include "streams.h"
#include "film_light.h"
#include "subtitle_match.h"
#include "subtitle_catalog.h"
#include "langs.h"
#include "layout.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <math.h>

// Enhanced's webOS panel measures 640px and sits 64px from the right edge.
#define FX_LINE   76.0f
#define FX_OPTION   104.0f
#define FX_X       1216.0f
#define FX_W       640.0f
#define FX_MAX_GROUPS (SUB_MAX + 2)

static int is_open_f, column, focus[3];
// Scroll for audio and style; languages and subtitle options have their own
// windows.
static int scroll[3];
// How many lines fit in the panel. Computed in the drawing (depends on the
// height chosen there) and read by key handling, which runs first.
static int visible_ones = 8;
// Autosync: run pending for the addon subtitle just chosen; run asked by hand.
static int autoPending, autoRequestManual;
// SUBTITLE TIMING (subtitle sync): key of the subtitle on screen in sub_memo.c
// ("" = nothing to remember), whether the subtitle on screen was picked by the
// app (then autosync may swap it for a better one of the same language), and
// the quick timing card (CH +/-).
static char syncKey[SUB_MEMO_KEY];
static int subChoiceAuto, hintSyncShown, syncDirty, embeddedChecked;
// FOLLOW-UP CHECKS: after autosync lined the subtitle up against the embedded
// track, the film is checked again further on (a cut or an ad break the
// subtitle lacks shows up only later). checkUntil = media time compared so far.
static int check;
static double checkUntil;
static AutosyncRef checkRef;
static Uint32 syncChangedEm;
static int timeIsOpen;
static Uint32 timeUntil;
static float timeAnim;
static void storeSync(int origin);
static void restoreSync(int i);
static int startAutosync(int manual);
static void openTime(int withDeadline);
static void adjustScroll(void);
static float anim;
static int pageStyle, pageMix, focusHeader, focusLang, focusOption, focusOptions;
static int scrollLang, scrollOption;
static int styleSide = -1;
// 1.6 sheet: focus is on the Audio column (else languages/options, see focusOptions).
static int inAudio;
static int syncSpeech, syncCaptured, syncN, syncFocus, syncNotice;
static int syncOffset, syncStart, syncTotal;
static double syncTime;
static SubtitleCue syncCues[7];

static int loadLines(int offset) {
  return subtitle_lines(player_sub_time_file(syncTime),
                       offset, syncCues, 7, &syncFocus,
                       &syncStart, &syncTotal);
}

static void colorFocusTrack(float *r, float *g, float *b) {
  float ar, ag, ab, lum, k = 0.74f;
  settings_accent(&ar, &ag, &ab);
  lum = 0.2126f * ar + 0.7152f * ag + 0.0722f * ab;
  if (lum > 0.88f) k = 0.88f;
  *r = 0.055f + (ar - 0.055f) * k;
  *g = 0.058f + (ag - 0.058f) * k;
  *b = 0.068f + (ab - 0.068f) * k;
}

// Which EXTERNAL subtitle (OpenSubtitles) is in effect, as an index of the
// combined list — or -1 when the active one is embedded or there's none.
//
// This lives here and not in video.c because the pipeline doesn't return that
// info: video_subtitle_external sends setSubtitleSource with the URL and
// video.c's subCurrent stays untouched, pointing to the EMBEDDED subtitle from
// before. Without this variable, choosing an OpenSubtitles subtitle made the
// "active" mark stay on another line (or on "Off") and the sheet reopened with
// focus in the wrong place — the right subtitle played, only the sheet lied
// about which it was.
static int subExternal = -1;
static char subExternalUrl[4096],subExternalProvider[64];

static double catchUntil;   // film second where borrowed subtitles go off (tracks_catch_up); 0 = none
static int subAuto;            // 1 = to be decided; 2 = nothing so far, still listening
static Uint32 subAutoSince;
static unsigned subAutoSeen;   // the add-ons' list that had nothing (2)
static int audioAuto;          // the app may still switch the audio by itself
static unsigned audioSeen;     // the tracks and the wish it decided on (0 = nothing yet)
static Uint32 audioSince;      // the first frame with audio tracks
static Uint32 audioMissing;    // since when none of them is in the wanted language
static int audioTold;          // and that was reported
static int ehPgs(const VideoTrack *f) { return f && !strcmp(f->codec,"S_HDMV/PGS"); }
static int ehAss(const VideoTrack *f) { return f && (!strcmp(f->codec,"S_TEXT/ASS") || !strcmp(f->codec,"S_TEXT/SSA")); }
int tracks_subtitle_embedded_in_tv(void) {
#if (defined(__arm__) && !defined(__ANDROID__)) || defined(__EMSCRIPTEN__)
  return subtitle_engine_native();
#else
  return 0; /* Mac/Media3 deliver cues to the app, not to a native video plane. */
#endif
}
void tracks_restart(void) {
  if (syncDirty) storeSync(SUB_MEMO_MANUAL);
  autosync_cancel();
  syncKey[0]=0;subChoiceAuto=syncDirty=timeIsOpen=embeddedChecked=0;
  catchUntil=0;
  subExternal=-1;subExternalUrl[0]=0;autoPending=autoRequestManual=0;check=0;is_open_f=syncSpeech=0;subAuto=audioAuto=1;subAutoSince=0;audioSeen=0;audioSince=audioMissing=0;audioTold=0;
  subtitle_engine_reset();
}
void tracks_new_source(void) {
  // An add-on subtitle the viewer picked is drawn by the app, over any file.
  if (subExternalUrl[0] && !subChoiceAuto) { audioAuto = 1; audioSeen = 0; audioSince = audioMissing = 0; audioTold = 0; return; }
  tracks_restart();
}
void tracks_pick_audio(int i) { audioAuto = 0; video_choose_audio(i); }
static int subtitleActive(void) {
  if(subExternalUrl[0]) {
    for(int i=0;i<addons_n_subtitles();i++) {
      const Subtitle *l=addons_subtitle(i);
      if(l && !strcmp(l->url,subExternalUrl) && !strcmp(l->provider,subExternalProvider))return video_n_subtitle()+i;
    }
    return -1; // pending lookup must not mark an unrelated option as active
  }
  if(subExternal>=0)return subExternal;
  int selected=subtitle_engine_selected();
  return selected>=0?selected:video_subtitle_current();
}

// Separate panels: 0 = Audio, 1 = Subtitles. Each has a header and pages.
static int mode;
// The subtitle panel has languages and tracks stacked; Style is another page.
#define FX_COL_STYLE 2
#define FX_N_STYLE   12
#define FX_EST_SOURCE  8
#define FX_EST_SYNC   9
#define FX_EST_AUTO   10

typedef struct { char code[32]; char name_str[72]; int total; } FxGroup;
static FxGroup groups[FX_MAX_GROUPS];
static int nGroups, orderSub[SUB_MAX], orderN;
static unsigned orderVersion=(unsigned)-1;
static int compareOption(const void *a,const void *b) {
  int x=*(const int *)a,y=*(const int *)b;
  const Subtitle *l=addons_subtitle(x),*r=addons_subtitle(y);
  int n=l && r?subtitle_option_compare(l,r):0;
  return n?n:x-y;
}
static int evidenceSubtitle(int idx_) {
  const Stream *s = stream_item(stream_current());
  const Subtitle *l = addons_subtitle(idx_);
  const char *source2;
  double fps;
  int fileMatch, releaseMatch;
  if (!s || !l) return 0;
  source2 = s->file[0] ? s->file :
          s->title_text[0] && (strstr(s->title_text, ".mkv") || strstr(s->title_text, ".mp4"))
            ? s->title_text :
          (strstr(s->url, ".mkv") || strstr(s->url, ".mp4")) ? s->url : NULL;
  if (!source2) return 0;
  fps = video_fps_current();
  fileMatch = subtitle_release_match(source2, l->file, fps, l->fps, 1);
  releaseMatch = subtitle_release_match(source2, l->release, fps, l->fps, 1);
  if (!fileMatch && !releaseMatch) return 0;
  return (fileMatch ? 2 : 1) + (fps > 0 && l->fps > 0 ? 2 : 0);
}

static int priorityGroup(const FxGroup *group2) {
  const char *first = lang_subtitle(), *second = lang_subtitle2();
  if (first && *first && strcasecmp(first, "none")) {
    if (!strcasecmp(group2->code, lang_group_code(first))) return 0;
    if (lang_match(group2->code, first)) return 1;
  }
  if (second && *second && strcasecmp(second, "none")) {
    if (!strcasecmp(group2->code, lang_group_code(second))) return 2;
    if (lang_match(group2->code, second)) return 3;
  }
  return !strcmp(group2->code, "und") ? 5 : 4;
}

static void buildGroups(void) {
  unsigned version=addons_subtitles_version();
  int total=addons_n_subtitles();if(total>SUB_MAX)total=SUB_MAX;
  if(version!=orderVersion || total!=orderN) {
    orderVersion=version;orderN=total;
    for(int i=0;i<total;i++)orderSub[i]=i;
    qsort(orderSub,(size_t)total,sizeof orderSub[0],compareOption);
  }
  char focusPrev[32] = "";
  if (focusLang >= 0 && focusLang < nGroups)
    snprintf(focusPrev, sizeof focusPrev, "%s", groups[focusLang].code);
  nGroups = 1;
  memset(groups, 0, sizeof groups);
  snprintf(groups[0].name_str, sizeof groups[0].name_str, "%s", i18n("None"));
  if (video_n_subtitle() > 0) {
    snprintf(groups[1].code, sizeof groups[1].code, "embedded");
    snprintf(groups[1].name_str, sizeof groups[1].name_str, "%s", i18n("Embedded"));
    groups[1].total = video_n_subtitle();
    nGroups++;
  }
  for (int i = 0; i < addons_n_subtitles(); i++) {
    const Subtitle *l = addons_subtitle(i);
    const char *cod = l ? l->lang : "";
    if (!cod || !*cod) cod = "und";
    // The favorites filter limits external searches. The selected track stays
    // visible so the sheet never looks like it lost the selection.
    if (!lang_subtitle_visible(cod) && video_n_subtitle() + i != subtitleActive()) continue;
    cod = lang_group_code(cod);
    int g;
    for (g = video_n_subtitle() > 0 ? 2 : 1; g < nGroups; g++)
      if (!strcasecmp(groups[g].code, cod)) break;
    if (g == nGroups) {
      if (nGroups >= FX_MAX_GROUPS) continue;
      snprintf(groups[g].code, sizeof groups[g].code, "%s", cod);
      snprintf(groups[g].name_str, sizeof groups[g].name_str, "%s",
               !strcmp(cod, "und") ? i18n("Idioma desconhecido") : i18n(lang_name(cod)));
      nGroups++;
    }
    groups[g].total++;
  }
  // Off, Embedded, preferred languages and then the others in alphabetical
  // order. Unknown goes last.
  for (int i = video_n_subtitle() > 0 ? 2 : 1; i < nGroups; i++) {
    FxGroup current = groups[i];
    int j = i;
    while (j > (video_n_subtitle() > 0 ? 2 : 1)) {
      int pa = priorityGroup(&current), pb = priorityGroup(&groups[j-1]);
      if (pa > pb || (pa == pb && strcasecmp(current.name_str, groups[j-1].name_str) >= 0)) break;
      groups[j] = groups[j-1];
      j--;
    }
    groups[j] = current;
  }
  if (focusPrev[0])
    for (int g = 0; g < nGroups; g++)
      if (!strcmp(focusPrev, groups[g].code)) { focusLang = g; break; }
  if (focusLang >= nGroups) focusLang = nGroups - 1;
}

static int groupDaTrack(int i) {
  const Subtitle *l;
  const char *cod;
  if (i < 0) return 0;
  if (i < video_n_subtitle()) return video_n_subtitle() > 0 ? 1 : 0;
  l = addons_subtitle(i - video_n_subtitle());
  cod = l ? l->lang : "";
  if (!cod || !*cod) cod = "und";
  cod = lang_group_code(cod);
  for (int g = video_n_subtitle() > 0 ? 2 : 1; g < nGroups; g++)
    if (!strcasecmp(groups[g].code, cod)) return g;
  return 0;
}

/* A single subtitle per language gets the badge. Matching by file counts more
 * than an alternative release; declared FPS breaks ties. A tie keeps the order. */
static int bestSubtitleGroup(int group2) {
  int best = -1, evidence = 0;
  for (int j = 0; j < addons_n_subtitles(); j++) {
    int i = video_n_subtitle() + j;
    int current;
    if (groupDaTrack(i) != group2) continue;
    current = evidenceSubtitle(j);
    if (current > evidence) { best = i; evidence = current; }
  }
  return best;
}

static int trackDaOption(int group2, int option) {
  if (group2 <= 0 || group2 >= nGroups) return -1;
  if (video_n_subtitle() > 0 && group2 == 1)
    return option >= 0 && option < video_n_subtitle() ? option : -1;
  for (int j = 0; j < orderN; j++) {
    int i = video_n_subtitle() + orderSub[j];
    if (groupDaTrack(i) != group2) continue;
    if (option-- == 0) return i;
  }
  return -1;
}

static int nLines(int col);

void tracks_open(void) { tracks_open_em(0); }

// Opens the panel requested by the player's icon, on the tracks page.
void tracks_open_em(int col) {
  int n;
  is_open_f = 1;
  mode = (col == 1) ? 1 : 0;
  column = mode;                 // audio -> col 0; legenda -> col 1
  inAudio = !mode;
  pageStyle = pageMix = 0;
  syncSpeech = 0;
  styleSide = -1;
  focusHeader = 0;
  scrollLang = scrollOption = 0;
  buildGroups();
  focusLang = groupDaTrack(subtitleActive());
  focusOptions = focusLang > 0;
  focusOption = 0;
  for (int i = 0; i < groups[focusLang].total; i++)
    if (trackDaOption(focusLang, i) == subtitleActive()) { focusOption = i; break; }
  focus[0] = video_audio_current();
  // The subtitle may be off (-1); the column's first line is always "Off", so
  // the list index is shifted by one.
  focus[1] = subtitleActive() + 1;
  // The sheet can open while the video and several searches still compete for
  // RAM. The MKV probe stays on the first use of an embedded track (apply),
  // when codec/ordinal are actually needed to play it.
  if (mode) txt_prune_inactive(120);
  // Clamp on both columns. The subtitle list GROWS during the session
  // (OpenSubtitles ones arrive later) and the audio one only exists after
  // sourceInfo:
  // keeping an index from before and reopening without checking puts focus
  // outside the vector.
  { int c; for (c = 0; c < 3; c++) {
      n = nLines(c);
      if (focus[c] >= n) focus[c] = n > 0 ? n - 1 : 0;
      if (focus[c] < 0)  focus[c] = 0;
    scroll[c] = 0;
    } }
}

int tracks_is_open(void) { return is_open_f; }
// The film is over: nothing is left of the panel, not even its way out, which
// would play over the page underneath.
void tracks_close(void) { is_open_f = 0; anim = 0.0f; }

static int nSubtitles(void) {
  int n = video_n_subtitle() + addons_n_subtitles();
  return n;
}

static int nLines(int col) {
  if (col == FX_COL_STYLE) return FX_N_STYLE;
  if (col == 0) { int n = video_n_audio(); return n + 1; }   // +1: playback speed
  return nSubtitles() + 1;   // +1 for the "Off" line
}

// --- STYLE COLUMN --------------------------------------------------------
//
// Eight "label: value" lines. OK cycles the value and applies IMMEDIATELY. The
// last line restores the whole set without requiring dozens of presses on the
// remote.
static const char *const EST_ROT[FX_N_STYLE] = {
  "Size", "Bold", "Color", "Opacity", "Background", "Position", "Outline", "Delay",
  "Subtitle font", "Sync by speech", "Sync automatically", "Restore default"
};
static const char *const EST_BG[5] = { "None", "Dark 25%", "Dark 50%",
                                          "Dark 75%", "Dark 100%" };
static const char *const EST_OPAC[4]  = { "100%", "75%", "50%", "25%" };

static void valueStyle(int line, char *dst, size_t size) {
  const VideoSubtitleStyle *e = player_sub_style();
  switch (line) {
    case 0:
      snprintf(dst, size, "%d%%", e->size2);
      break;
    case 1: snprintf(dst, size, "%s", i18n(e->bold_on ? "On" : "Off")); break;
    case 2: snprintf(dst, size, "%s", VIDEO_SUB_COLORS_PT[e->color % VIDEO_SUB_NCORES]); break;
    case 3: snprintf(dst, size, "%s", EST_OPAC[e->opacity > 3 ? 3 : e->opacity]); break;
    case 4: snprintf(dst, size, "%s", EST_BG[e->bg > 4 ? 4 : e->bg]); break;
    case 5: snprintf(dst, size, "%d", e->pos2); break;
    case 6: snprintf(dst, size, "%s", i18n(e->border ? "On" : "Off")); break;
    case 7: {
      int a = e->delayMs;
      if (!a) snprintf(dst, size, "0 s");
      else    snprintf(dst, size, "%+.2f s", a / 1000.0f);
      break; }
    case FX_EST_SOURCE:
      snprintf(dst, size, "%s", TXT_FAMILIES_PT[e->source2 >= 0 && e->source2 < TXT_FAMILY_N
                                                ? e->source2 : TXT_FAMILY_NETFLIX]);
      break;
    case FX_EST_SYNC: snprintf(dst, size, "%s", i18n("Open")); break;
    case FX_EST_AUTO:
      snprintf(dst, size, "%s", i18n(autosync_working() ? "Syncing…"
                                    : "Compares with a reference subtitle"));
      break;
    default: snprintf(dst, size, "Apply"); break;
  }
}

static int backIndex(int value, int delta, int n) {
  return (value + delta + n) % n;
}

static void adjustStyle(int line, int dir) {
  VideoSubtitleStyle *e = player_sub_style();
  switch (line) {
    case 0:
      e->size2 += dir * 10;
      if (e->size2 > 200) e->size2 = 50;
      if (e->size2 < 50) e->size2 = 200;
      break;
    case 1: e->bold_on = !e->bold_on; break;
    // The chosen color applies to simple subtitles and to ASS dialogue.
    case 2: e->color     = backIndex(e->color,dir,VIDEO_SUB_NCORES); player_sub_style_did_play(PLR_SUB_COLOR); break;
    case 3: e->opacity = backIndex(e->opacity,dir,4); break;
    case 4: e->bg   = backIndex(e->bg,dir,5); break;
    case 5:
      e->pos2 += dir * 5;
      if (e->pos2 < -20) e->pos2 = -20;
      if (e->pos2 > 50) e->pos2 = 50;
      break;
    case 6: e->border   = e->border ? 0 : 2; break;
    // Range and step follow Enhanced. At the edge we keep the value, without
    // jumping from +180 s to -180 s on pressing once more.
    case 7:
      e->delayMs += dir * 100;
      if (e->delayMs > 180000) e->delayMs = 180000;
      if (e->delayMs < -180000) e->delayMs = -180000;
      syncDirty = 1; syncChangedEm = SDL_GetTicks();
      break;
    case FX_EST_SOURCE: {
      // Subtitle-font order: Netflix Sans first (the default), then the others.
      static const int ORDER[TXT_FAMILY_N] = {
        TXT_FAMILY_NETFLIX, TXT_FAMILY_INTER, TXT_FAMILY_DMSANS, TXT_FAMILY_OPENSANS,
        TXT_FAMILY_ROBOTO_COND, TXT_FAMILY_LG, TXT_FAMILY_DROID };
      int pos = 0;
      for (int k = 0; k < TXT_FAMILY_N; k++) if (ORDER[k] == e->source2) pos = k;
      e->source2 = ORDER[backIndex(pos, dir ? dir : 1, TXT_FAMILY_N)];
      break; }
    case FX_EST_SYNC: return;
    case FX_EST_AUTO: return;
    default:
      *e = (VideoSubtitleStyle){ 100, 0, 0, 5, 2, 0, 0, 0, TXT_FAMILY_NETFLIX };
      // Restaurar o estilo padrao do app.
      player_sub_style_did_play(PLR_SUB_NOTHING);
      break;
  }
  player_sub_style_changed();
}

static const int STYLE_LINE[TRACKS_STYLE_N] = {
  0, 2, FX_EST_SOURCE, 1, 6, 4, 3, 5, FX_N_STYLE - 1 };
const char *tracks_style_label(int i) { return EST_ROT[STYLE_LINE[i]]; }
void tracks_style_value(int i, char *dst, size_t size) { valueStyle(STYLE_LINE[i], dst, size); }
void tracks_style_adjust(int i, int dir) { adjustStyle(STYLE_LINE[i], dir); }

// Label of line `i` of the subtitle column. Up to video_n_subtitle() they're
// the embedded ones; then come the OpenSubtitles ones.
static const char *labelSubtitle(int i,const char **brand) {
  int embedded=video_n_subtitle();
  if(i<embedded) {
    const VideoTrack *f=video_subtitle(i);
    *brand=subtitle_engine_selected()==i && subtitle_engine_loading()?i18n("Embedded · loading"):
      ehPgs(f)?i18n("Embedded · PGS"):ehAss(f)?i18n("Embedded · ASS"):i18n("Embedded");
    // The TV is drawing this track (the app could not extract it): say so and
    // why, since then only some subtitle settings reach it.
    // A PGS track has no TV fallback: when its window failed, say why.
    if(subtitle_engine_selected()==i && subtitle_engine_image() && subtitle_engine_reason()[0]) {
      static char m[128];
      snprintf(m,sizeof m,i18n("Embedded · PGS · failed (%s)"),subtitle_engine_reason());
      *brand=m;
    }
    if(subtitle_engine_selected()==i && subtitle_engine_native() && subtitle_engine_reason()[0]) {
      static char m[128];
      snprintf(m,sizeof m,i18n("Embedded · drawn by the TV (%s)"),subtitle_engine_reason());
      *brand=m;
    }
    return f?f->label2:"";
  }
  const Subtitle *l=addons_subtitle(i-embedded);*brand=l&&l->provider[0]?l->provider:i18n("Subtitle");return l?i18n(l->label2):"";
}
static void chooseSubtitle(int i) {
  catchUntil = 0;
  if (syncDirty) storeSync(SUB_MEMO_MANUAL);
  autosync_cancel();autoPending=0;
  player_sub_sync_clear();subExternal=-1;subExternalUrl[0]=0;
  if(i>=video_n_subtitle()) {
    const Subtitle *l=addons_subtitle(i-video_n_subtitle());
    if(l&&l->url[0]){subExternal=i;autoPending=1;snprintf(subExternalUrl,sizeof subExternalUrl,"%s",l->url);snprintf(subExternalProvider,sizeof subExternalProvider,"%s",l->provider);subtitle_engine_select_headers(-1,l->url,l->headers);}
  } else subtitle_engine_select(i,NULL);
  restoreSync(i);
}

// PLAYBACK SPEED: the last row of the Audio page. Left/right step through the
// list; OK moves to the next speed and wraps around.
static const double FX_SPEEDS[] = { 0.5, 0.75, 1.0, 1.25, 1.5, 1.75, 2.0 };
#define FX_N_SPEEDS ((int)(sizeof FX_SPEEDS / sizeof *FX_SPEEDS))
static int indexSpeed(void) {
  double v = video_speed_current();
  int best = 2;
  for (int i = 0; i < FX_N_SPEEDS; i++)
    if (fabs(FX_SPEEDS[i] - v) < fabs(FX_SPEEDS[best] - v)) best = i;
  return best;
}
static void changeSpeed(int step, int circular) {
  int i = indexSpeed() + step;
  if (circular) i = (i + FX_N_SPEEDS) % FX_N_SPEEDS;
  if (i < 0) i = 0;
  if (i >= FX_N_SPEEDS) i = FX_N_SPEEDS - 1;
  video_speed(FX_SPEEDS[i]);
}
// Remembers the language the viewer picked on this title (sub_pref.c). OK on "Off"
// with nothing on turns nothing off: it must not keep this title without subtitles
// from then on. `wasOff` is how it was before the choice.
static void rememberChoice(int i, int wasOff) {
  const CatItem *ci = cat_item(player_index());
  const char *lang = NULL;
  if (!ci || !ci->imdb[0] || player_id_channel()[0]) return;
  if (i < 0) lang = wasOff ? NULL : "none";
  else if (i < video_n_subtitle()) { const VideoTrack *f = video_subtitle(i); lang = f ? f->lang : NULL; }
  else { const Subtitle *l = addons_subtitle(i - video_n_subtitle()); lang = l ? l->lang : NULL; }
  if (lang && lang[0]) sub_pref_store(ci->imdb, lang);
}

static void apply(void) {
  if (column == 0) {
    if (focus[0] == video_n_audio()) { changeSpeed(1, 1); return; }
    if (video_n_audio() > 0) tracks_pick_audio(focus[0]);
  } else {
    // The person chose: automatic doesn't touch it anymore this session, even
    // if the choice was "Off".
    int wasOff = subtitleActive() < 0;
    subAuto = 0;
    subChoiceAuto = 0;
    chooseSubtitle(focus[1] - 1);
    rememberChoice(focus[1] - 1, wasOff);
  }
}

// AUTOMATIC SUBTITLE (#129). Runs every frame while `subAuto` is up, and only
// decides when it can decide well (lang_subtitle_auto). The deadlines exist
// because the two lists may never "close": the MKV probe only fires with a
// healthy buffer, and on a slow source that takes time; the subtitles thread
// queries each addon with a 25 s ceiling. Once the deadline passes, it decides
// with what there is.
#define FX_AUTO_EMB_MS  30000u   // wait for the embedded ones' languages
#define FX_AUTO_END_MS  60000u   // give up for good: a subtitle turned on at minute 5 startles
#define FX_AUTO_PROBE_MS 10000u  // a source that never gets 20 s ahead: read the languages anyway
// Language of embedded track i for the automatic pick. Many files leave the
// tag empty ("und"); the track name often says it ("English", "English SDH").
static const char *langEmbedded(int i) {
  static char cod[NV_TRACK_MAX][16];
  const VideoTrack *f = video_subtitle(i);
  if (!f || i < 0 || i >= NV_TRACK_MAX) return "";
  if (f->lang[0] && strcasecmp(f->lang, "und") && strcmp(f->lang, "(null)")) return f->lang;
  subtitle_language(f->label2, NULL, cod[i], sizeof cod[i]);
  return strcmp(cod[i], "und") ? cod[i] : "";
}

// ONLY PART OF WHAT IS SAID: forced subtitles (signs, lines in another language) and
// the commentary's. Files list them before the whole one of the same language, and
// turned on by itself such a track looks like no subtitle at all.
static int partial(const VideoTrack *f) {
  static const char *const words[] = { "forced", "signs", "songs", "commentary" };
  if (!f) return 0;
  if (f->forced) return 1;
  for (const char *p = f->label2; *p; p++)
    for (size_t k = 0; k < sizeof words / sizeof *words; k++)
      if (!strncasecmp(p, words[k], strlen(words[k]))) return 1;
  return 0;
}

// EMBEDDED WINS (Roro prefers them): when the app turned on an addon subtitle
// because the file's languages were not known yet, and an embedded track of
// the same language shows up later, switch to it once.
static void preferEmbedded(void) {
  const CatItem *ci;
  const char *pref;
  if (embeddedChecked || subAuto || !subChoiceAuto || subExternal < 0 || is_open_f) return;
  if (!video_mkv_probed() || !video_n_subtitle()) return;
  embeddedChecked = 1;
  ci = cat_item(player_index());
  pref = ci && ci->imdb[0] ? sub_pref_of_title(ci->imdb) : NULL;
  if (!pref) pref = lang_subtitle();
  if (!pref || !*pref || !strcasecmp(pref, "none")) return;
  for (int i = 0; i < video_n_subtitle() && i < NV_TRACK_MAX; i++) {
    const char *l = langEmbedded(i);
    if (l[0] && !partial(video_subtitle(i)) && lang_subtitle_visible(l) && lang_match(l, pref)) {
      printf("[subtitle] auto: swapping the addon one for embedded %d (%s)\n", i, l);
      fflush(stdout);
      subChoiceAuto = 0;
      chooseSubtitle(i);
      return;
    }
  }
}

// CATCH A MISSED LINE. The language is the subtitle one in Settings when there
// is one; whoever keeps subtitles off gets the language being spoken, which is
// what "what did they say?" asks for. Text before picture (PGS) tracks: they
// are on screen sooner. The pick is never remembered for the title.
#define FX_CATCH_MIN   4.0
#define FX_CATCH_MAX  45.0
static int catchPick(void) {
  const char *want = lang_subtitle();
  int i, pgs = -1, best = -1, ev = -1;
  if (!want || !*want || !strcasecmp(want, "none")) {
    const VideoTrack *a = video_audio(video_audio_current());
    want = a ? a->lang : NULL;
  }
  if (!want || !*want || !strcasecmp(want, "und") || !strcmp(want, "(null)")) want = "en";
  for (i = 0; i < video_n_subtitle() && i < NV_TRACK_MAX; i++) {
    const char *l = langEmbedded(i);
    if (!l[0] || partial(video_subtitle(i)) || !lang_match(l, want)) continue;
    if (!ehPgs(video_subtitle(i))) return i;
    if (pgs < 0) pgs = i;
  }
  for (i = 0; i < addons_n_subtitles() && i < SUB_MAX; i++) {
    const Subtitle *l = addons_subtitle(i);
    int e;
    if (!l || !l->lang[0] || !lang_match(l->lang, want)) continue;
    e = evidenceSubtitle(i);
    if (e > ev) { ev = e; best = video_n_subtitle() + i; }
  }
  return best >= 0 ? best : pgs;
}
void tracks_catch_up(double from, double to) {
  int i;
  if (catchUntil > 0) {
    // Already helping: going back again just moves the end if it is further on.
    if (from > catchUntil && from - to <= FX_CATCH_MAX) catchUntil = from;
    return;
  }
  if (!settings_subtitle_catch_up() || is_open_f || subAuto == 1) return;
  if (from - to < FX_CATCH_MIN || from - to > FX_CATCH_MAX) return;
  if (subtitleActive() >= 0 || subExternalUrl[0]) return;
  i = catchPick();
  if (i < 0) return;
  printf("[subtitle] catch up: track %d until %.0f s\n", i, from);
  fflush(stdout);
  chooseSubtitle(i);
  catchUntil = from;
  player_toast(i18n("Subtitles on until you catch up"), 2600);
}
// Two seconds past the point they went back from: the line there has ended.
static void catchUpStep(void) {
  if (catchUntil <= 0) return;
  if (!player_is_open() || !player_with_video()) { catchUntil = 0; return; }
  if (is_open_f || video_pos() < catchUntil + 2.0) return;
  chooseSubtitle(-1);
}

// Language of audio track i: what the file writes down, or what the track is called.
// A copy: the simulator hands out one record for all of the tracks.
static const char *langAudio(int i) {
  static char cod[NV_TRACK_MAX][8];
  const VideoTrack *f = video_audio(i);
  if (!f || i < 0 || i >= NV_TRACK_MAX) return "";
  if (f->lang[0] && strcasecmp(f->lang, "und") && strcmp(f->lang, "(null)")) {
    snprintf(cod[i], sizeof cod[i], "%s", f->lang);
    return cod[i];
  }
  subtitle_language(f->label2, NULL, cod[i], sizeof cod[i]);
  return strcmp(cod[i], "und") ? cod[i] : "";
}

// 0 for the codes that name no language: several at once, none, not coded.
static int spoken(const char *l) { return strcasecmp(l, "mul") && strcasecmp(l, "zxx") && strcasecmp(l, "mis") && strcasecmp(l, "qaa"); }

const char *tracks_audio_missing(Uint32 now) {
  if (!audioAuto || audioTold || !audioMissing || !player_with_video()) return NULL;
  if (now - audioMissing < 500u) return NULL;   // the list may still be filling
  audioTold = 1;
  return lang_audio();
}

// AUDIO IN THE WANTED LANGUAGE. video.c picks when the TV lists the tracks, and that can
// be too early: the title's own language may still be on its way (orig_lang.c), and so may
// what the file says of a track the TV knows no language of. So this decides again
// whenever one of the two changes, until the viewer picks a track.
//
// THE BEST OF THE SAME LANGUAGE. A file often has the film's sound twice, and now and then
// the smaller one or a commentary comes first. Going by what the TV and the file say:
// better = no commentary, then Atmos, then more than two channels, then without loss.
static int audioWorth(int i) {
  const VideoTrack *f = video_audio(i);
  int k = audio_kind(f->codec);
  return (f->aside ? 0 : 100) + (f->atmos || f->calledAtmos ? 20 : 0) + (f->channels >= 6 ? 10 : f->channels == 0 ? 5 : 0) +
         (k == AK_TRUEHD ? 2 : k == AK_DTSHD || k == AK_FLAC || k == AK_PCM ? 1 : 0) - (video_audio_leaves(i) ? 8 : 0);   // which would cost Dolby Vision
}
static int audioBest(int i, const char *const *lang, int n) {
  const VideoTrack *was = video_audio(i);
  int best = i, top;
  if (!was || !lang[i][0]) return i;
  top = audioWorth(i);
  { int own = was->original;
    for (int k = 0; k < n; k++) {
      const VideoTrack *f = video_audio(k);
      int worth;
      if (!f || k == i || !lang[k][0] || !lang_match(lang[k], lang[i]) || f->original < own) continue;
      if ((worth = audioWorth(k)) > top) { best = k; top = worth; }
    } }
  return best;
}
#define FX_AUDIO_PROBE_MS 2000u   // a track without a language: read the file's header
static void audioAutoStep(Uint32 now) {
  const char *lang[NV_TRACK_MAX], *pref = lang_audio();
  int n = video_n_audio(), i, own = -1, untold = 0;
  unsigned seen = 2166136261u;
  if (!audioAuto || !(player_with_video() || video_can_land())) return;
  if (n < 1) { audioSeen = 0; audioSince = audioMissing = 0; return; }   // none yet, or a new load
  if (player_id_channel()[0]) { audioAuto = 0; return; }
  if (!audioSince) audioSince = now ? now : 1u;
  if (lang_audio_waits()) return;
  if (n > NV_TRACK_MAX) n = NV_TRACK_MAX;
  for (i = 0; i < n; i++) {
    const VideoTrack *f = video_audio(i);
    lang[i] = langAudio(i);
    if (!lang[i][0]) untold = 1;
    if (own < 0 && f && f->original) own = i;
    for (const char *p = lang[i]; *p; p++) seen = (seen ^ (unsigned char)*p) * 16777619u;
    seen = (seen ^ (f && f->original ? 2u : 1u) ^ (f && f->aside ? 4u : 0) ^ (f && f->calledAtmos ? 8u : 0)) * 16777619u;
  }
  for (const char *p = pref; *p; p++) seen = (seen ^ (unsigned char)*p) * 16777619u;
  if (untold && n > 1 && (pref[0] || lang_audio_is_original()) && video_mkv_probed() == 0 &&
      now - audioSince >= FX_AUDIO_PROBE_MS && video_buffer_end() - video_pos() >= 6.0)
    video_probe_mkv_now();
  if (seen == audioSeen) return;
  audioSeen = seen;
  audioMissing = 0;
  i = lang_audio_auto(pref, lang, n, video_audio_current());
  // Nobody knows the title's language, or no track says it has it: the file's own word for
  // which one is the original.
  if (i == LANG_AUTO_NOTHING && lang_audio_is_original() && own >= 0 && own != video_audio_current()) {
    int cur = video_audio_current();
    if (!pref[0] || cur < 0 || cur >= n || !lang[cur][0] || !lang_match(lang[cur], pref)) i = own;
  }
  if (i == LANG_AUTO_NOTHING) {
    int has = untold || own >= 0 || !pref[0] || !strcasecmp(pref, "none");
    for (int k = 0; k < n && !has; k++) has = lang_match(lang[k], pref) || spoken(lang[k]) == 0;
    if (!has) { audioMissing = now ? now : 1u; return; }
    // The language is right already.
    i = video_audio_current();
    if (i < 0 || i >= n || audioBest(i, lang, n) == i) return;
  }
  i = audioBest(i, lang, n);
  if (i == video_audio_current()) return;
  printf("[audio] auto: '%s' -> track %d of %d (%s)\n", pref, i + 1, n, lang[i][0] ? lang[i] : "called original");
  fflush(stdout);
  video_choose_audio(i);
}

static void subtitleAuto(Uint32 now) {
  const char *emb[NV_TRACK_MAX], *add[SUB_MAX];
  const CatItem *ci;
  int nEmb, nAdd = 0, embClosed, addClosed = 1, i, r, wants;
  Uint32 passed;
  if (!subAuto || is_open_f || !player_is_open() || !player_with_video()) return;
  if (catchUntil > 0) return;   // the borrowed ones go off by themselves first
  // A live channel has no addon subtitle nor a file language worth anything.
  if (player_id_channel()[0]) { subAuto = 0; return; }
  // The track list only exists after sourceInfo (LG) / readTracks (Tizen).
  // Before it the probe "already came back" for lack of a pending one (see
  // video_mkv_probed) and the embedded ones would look closed and empty.
  //
  // NOT "now | 1u", which it was: on an even tick that is the NEXT one, so
  // `passed` wrapped around to 4294967295 ms, every deadline was over on the first
  // frame, and the decision was taken with nothing known yet. One film in two
  // opened without its subtitle (Ray Gunn, 2026-12-23).
  if (!subAutoSince) subAutoSince = now ? now : 1u;
  passed = now - subAutoSince;
  if (subAuto == 2 && addons_subtitles_version() == subAutoSeen && passed < FX_AUTO_END_MS) return;
  if (!video_n_audio() && !video_n_subtitle() && passed < 8000u) return;
  nEmb = video_n_subtitle();
  if (nEmb > NV_TRACK_MAX) nEmb = NV_TRACK_MAX;
  for (i = 0; i < nEmb; i++) emb[i] = partial(video_subtitle(i)) ? "" : langEmbedded(i);
  embClosed = video_mkv_probed() != 0 || passed >= FX_AUTO_EMB_MS;
  if (!embClosed && nEmb && passed >= FX_AUTO_PROBE_MS && video_buffer_end() - video_pos() >= 6.0)
    video_probe_mkv_now();
  // Only trusts the addons' list when it's THIS title's: without imdb the app
  // asks for no subtitle at all (app.c), and what's in memory is the previous
  // one's.
  ci = cat_item(player_index());
  if (ci && ci->imdb[0]) {
    nAdd = addons_n_subtitles();
    if (nAdd > SUB_MAX) nAdd = SUB_MAX;
    for (i = 0; i < nAdd; i++) { const Subtitle *l = addons_subtitle(i); add[i] = l ? l->lang : ""; }
    addClosed = addons_subtitles_ready() && !player_subtitles_pending();
  }
  if (passed >= FX_AUTO_END_MS) embClosed = addClosed = 1;
  // A choice the viewer made on THIS title before (sub_pref.c) wins over the
  // global subtitle language.
  const char *pref = ci && ci->imdb[0] ? sub_pref_of_title(ci->imdb) : NULL;
  if (pref && !strcmp(pref, "none")) {
    subAuto = 0;
    if (subtitle_engine_selected() >= 0 || subExternal >= 0) chooseSubtitle(-1);
    return;
  }
  if (!pref) { if (lang_subtitle_waits()) return; pref = lang_subtitle(); }
  r = lang_subtitle_auto(pref, emb, nEmb, embClosed, add, nAdd, addClosed);
  if (r == LANG_AUTO_WAIT) return;
  wants = pref[0] && strcasecmp(pref, "none");
  if (r == LANG_AUTO_NOTHING) {
    if (wants && subAuto == 1) {
      printf("[subtitle] auto: nothing in '%s' (%d embedded, %d from addon)\n", pref, nEmb, nAdd);
      fflush(stdout);
    }
    // Still listening until the deadline: an add-on asked again (the account's
    // list arrived, the network came back) may bring one yet.
    subAuto = wants && passed < FX_AUTO_END_MS ? 2 : 0;
    subAutoSeen = addons_subtitles_version();
    if (!wants) return;
    // Nothing whole anywhere: the partial one of that language beats none.
    for (i = 0; i < nEmb; i++) emb[i] = langEmbedded(i);
    r = lang_subtitle_auto(pref, emb, nEmb, 1, NULL, 0, 1);
    if (r < 0) return;
  } else subAuto = 0;
  // SAME LANGUAGE, BEST MATCH: the language rule takes the first addon line of
  // that language; a subtitle named after this exact release is timed for it,
  // so it goes first.
  if (r >= nEmb) {
    // Copy: lang_group_code may return a rotating buffer that the calls in
    // the loop overwrite (that made every language "match").
    char g[16];
    int best = r, ev = evidenceSubtitle(r - nEmb);
    snprintf(g, sizeof g, "%s", lang_group_code(add[r - nEmb]));
    for (i = 0; i < nAdd; i++) {
      int e;
      if (!add[i] || strcasecmp(lang_group_code(add[i]), g)) continue;
      e = evidenceSubtitle(i);
      if (e > ev) { ev = e; best = nEmb + i; }
    }
    r = best;
  }
  if (r == subtitle_engine_selected() || (r>=nEmb && r==subExternal)) return;
  printf("[subtitle] auto: '%s' -> %s %d (%s) at %u ms\n", pref,
         r < nEmb ? "embedded" : "addon", r < nEmb ? r : r - nEmb,
         r < nEmb ? emb[r] : add[r - nEmb], (unsigned)passed);
  fflush(stdout);
  chooseSubtitle(r);
  subChoiceAuto = r >= nEmb;
}

void tracks_event(const SDL_Event *e) {
  SDL_Keycode k;
  if (!is_open_f || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (syncSpeech) {
    if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE) {
      syncSpeech = 0;
    } else if (!syncCaptured && (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE)) {
      // Captures on the same clock that draws the subtitle. posSec alone is the
      // pipeline's last sample and can lag up to a whole update.
      syncTime = player_pos_subtitle_sec();
      syncOffset = 0;
      syncN = loadLines(syncOffset);
      syncNotice = syncN == 0;
      if (syncN) syncCaptured = 1;
    } else if (syncCaptured) {
      int step = k == SDLK_UP ? -1 : k == SDLK_DOWN ? 1
                : k == SDLK_LEFT || k == SDLK_PAGEUP ? -7
                : k == SDLK_RIGHT || k == SDLK_PAGEDOWN ? 7 : 0;
      if (step) {
        int prev = syncStart + syncFocus;
        syncN = loadLines(syncOffset + step);
        if (syncN) {
          syncOffset += syncStart + syncFocus - prev;
          syncNotice = 0;
        } else {
          syncCaptured = 0;
          syncNotice = 1;
        }
      } else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
        // Delay is a single offset on the media clock; compensate for remote reaction time.
        int setting;
        setting = player_sub_sync_speech(syncTime, syncCues[syncFocus].start);
        if (!setting) { syncNotice = 3; return; }
        player_toast(i18n("Subtitle delay adjusted"),4500);
        storeSync(SUB_MEMO_MANUAL);
        syncSpeech = 0;
      }
    }
    return;
  }
  buildGroups();
  if (focusLang <= 0 || !groups[focusLang].total) focusOptions = 0;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE) {
    if (pageStyle || pageMix) {
      pageStyle = pageMix = 0;
      focusHeader = 0;
      column = inAudio ? 0 : 1;
    } else is_open_f = 0;
    return;
  }
  if (focusHeader) {
    // 1.6 sheet header: the timing button (2) sits left of settings (1).
    if (!pageStyle && k == SDLK_LEFT) { focusHeader = 2; return; }
    if (!pageStyle && k == SDLK_RIGHT) { focusHeader = 1; return; }
    if (focusHeader == 2 && (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE)) {
      focusHeader = 0;
      if (subtitleActive() < 0) { player_toast(i18n("Turn on a subtitle to adjust its timing."), 3000); return; }
      is_open_f = 0;
      openTime(0);
      return;
    }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
      // The settings button of the 1.6 sheet: subtitle style, sync and font.
      if (!pageStyle) { mode = 1; pageStyle = 1; column = FX_COL_STYLE; styleSide = -1; }
      else { pageStyle = 0; column = inAudio ? 0 : 1; }
      focusHeader = 0;
      return;
    }
    if (k == SDLK_DOWN) focusHeader = 0;
    return;
  }
  if (pageMix) {
    if (k == SDLK_UP) focusHeader = 1;
    return;
  }
  if (pageStyle) {
    if (k == SDLK_UP) {
      if (focus[FX_COL_STYLE] > 0) focus[FX_COL_STYLE]--;
      else focusHeader = 1;
    } else if (k == SDLK_DOWN && focus[FX_COL_STYLE] < FX_N_STYLE - 1)
      focus[FX_COL_STYLE]++;
    else if (k == SDLK_LEFT) {
      styleSide = -1;
      if (focus[FX_COL_STYLE] == 7 || focus[FX_COL_STYLE] == FX_EST_SOURCE)
        adjustStyle(focus[FX_COL_STYLE], -1);
    }
    else if (k == SDLK_RIGHT) {
      styleSide = 1;
      if (focus[FX_COL_STYLE] == 7 || focus[FX_COL_STYLE] == FX_EST_SOURCE)
        adjustStyle(focus[FX_COL_STYLE], 1);
    }
    else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
      if (focus[FX_COL_STYLE] == FX_EST_AUTO) {
        if (subExternal < 0) player_toast(i18n("Pick an addon subtitle first."), 4000);
        else if (!autosync_working()) {
          int r = startAutosync(1);
          if (!r) player_toast(i18n("No reference subtitle to compare with. Use CH + / CH − to adjust."), 6000);
          else if (r > 0) autoRequestManual = 1;
        }
      } else if (focus[FX_COL_STYLE] == FX_EST_SYNC) {
        syncSpeech = 1; syncCaptured = syncN = syncNotice = 0;
        syncOffset = syncStart = syncTotal = 0;
      } else adjustStyle(focus[FX_COL_STYLE],styleSide);
    }
    adjustScroll();
    return;
  }
  // THE 1.6 SHEET: three columns side by side, Audio | subtitle languages |
  // the subtitles of the focused language. LEFT/RIGHT walk the columns, UP
  // from a first row reaches the settings button at the top right.
  {
    int nA = video_n_audio();
    int hasOptions = focusLang > 0 && groups[focusLang].total > 0;
    if (k == SDLK_LEFT) {
      if (focusOptions) focusOptions = 0;
      else inAudio = 1;
    } else if (k == SDLK_RIGHT) {
      if (inAudio) inAudio = 0;
      else if (hasOptions) focusOptions = 1;
    } else if (k == SDLK_UP) {
      if (inAudio) { if (focus[0] > 0) focus[0]--; else focusHeader = 1; }
      else if (focusOptions) { if (focusOption > 0) focusOption--; else focusHeader = 1; }
      else if (focusLang > 0) { focusLang--; focusOption = scrollOption = 0; }
      else focusHeader = 1;
    } else if (k == SDLK_DOWN) {
      if (inAudio) { if (focus[0] < nA - 1) focus[0]++; }
      else if (focusOptions) { if (focusOption < groups[focusLang].total - 1) focusOption++; }
      else if (focusLang < nGroups - 1) { focusLang++; focusOption = scrollOption = 0; }
    } else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
      if (inAudio) {
        column = 0;
        if (nA > 0 && focus[0] < nA) apply();
      } else {
        int track;
        column = 1;
        if (focusOptions) track = trackDaOption(focusLang, focusOption);
        else track = focusLang ? trackDaOption(focusLang, 0) : -1;
        if (track >= -1 && (track >= 0 || !focusLang)) {
          focus[1] = track + 1;
          apply();
          if (!focusOptions && track >= 0) { focusOptions = 1; focusOption = 0; }
        }
      }
    }
    column = inAudio ? 0 : 1;
  }
}

// --- SUBTITLE TIMING -------------------------------------------------------
// The key of subtitle `i` (combined list index) for sub_memo.c: title or
// episode, the subtitle (provider id, else its URL) and the source (exact size,
// else file name), since the same subtitle can be off by a different amount
// on another release.
static void keyDaTrack(int i, char *dst, size_t size) {
  const CatItem *ci = cat_item(player_index());
  const Stream *st = stream_item(stream_current());
  char title_text[96], sub[4700], source2[600];
  int t = 0, e = 0;
  dst[0] = 0;
  if (i < 0 || !ci || !ci->imdb[0] || player_id_channel()[0]) return;
  player_episode_current(&t, &e);
  if (t > 0 && e > 0) snprintf(title_text, sizeof title_text, "%s:%d:%d", ci->imdb, t, e);
  else snprintf(title_text, sizeof title_text, "%s", ci->imdb);
  if (i < video_n_subtitle()) snprintf(sub, sizeof sub, "emb%d", i);
  else {
    const Subtitle *l = addons_subtitle(i - video_n_subtitle());
    if (!l || !l->url[0]) return;
    snprintf(sub, sizeof sub, "%s:%s", l->provider, l->id[0] ? l->id : l->url);
  }
  source2[0] = 0;
  if (st && st->videoSize) snprintf(source2, sizeof source2, "%llu", (unsigned long long)st->videoSize);
  else if (st && st->file[0]) snprintf(source2, sizeof source2, "%s", st->file);
  else if (st) snprintf(source2, sizeof source2, "%s:%s", st->provider, st->title_text[0] ? st->title_text : st->label2);
  sub_memo_key(dst, size, title_text, sub, source2);
}

static void storeSync(int origin) {
  const VideoSubtitleStyle *e = player_sub_style();
  syncDirty = 0;
  if (!syncKey[0]) return;
  if (origin == SUB_MEMO_MANUAL) check = 0;   // the viewer took over
  { double ini[PLAYER_SUB_MAX_PIECES], ex[PLAYER_SUB_MAX_PIECES];
    int np = player_sub_pieces(ini, ex);
    sub_memo_store_pieces(syncKey, e->delayMs, player_sub_scale(), origin, np, ini, ex); }
}

// A subtitle just switched on: the timing that lined it up last time comes
// back, and then autosync has nothing to do.
static void restoreSync(int i) {
  int ms = 0, origin = 0;
  double scale = 1.0;
  keyDaTrack(i, syncKey, sizeof syncKey);
  syncDirty = 0;
  check = 0;
  if (!syncKey[0] || !sub_memo_fetch(syncKey, &ms, &scale, &origin)) return;
  autoPending = 0;
  { double ini[SUB_MEMO_MAX_PIECES], ex[SUB_MEMO_MAX_PIECES];
    int np = sub_memo_pieces(syncKey, ini, ex);
    if (!ms && scale == 1.0 && !np) return;
    player_sub_pieces_set(np, ini, ex); }
  player_sub_style()->delayMs = ms;
  player_sub_scale_set(scale);
  player_sub_style_changed();
  { char msg[96];
    snprintf(msg, sizeof msg, i18n("Subtitle timing restored (%+.1f s)"), ms / 1000.0);
    player_toast(msg, 3500); }
}

static int ordinalText(int *number) {
  *number = 0;
  for (int i = 0; i < video_n_subtitle(); i++) {
    const VideoTrack *f = video_subtitle(i);
    if (f && !strncmp(f->codec, "S_TEXT/", 7)) { *number = f->numberMkv; return video_subtitle_ordinal_mkv(i); }
  }
  return -1;
}

static void copyTarget(AutosyncTarget *a, int idx_, const Subtitle *l) {
  a->idx_ = idx_;
  snprintf(a->url, sizeof a->url, "%s", l ? l->url : "");
  snprintf(a->cab, sizeof a->cab, "%s", l ? l->headers : "");
}

// The embedded text track as a reference (0 when the file has none).
static int refEmbedded(AutosyncRef *r) {
  int number, ord = ordinalText(&number);
  const char *vu = video_url_current();
  if (ord < 0 || !vu || !vu[0]) return 0;
  memset(r, 0, sizeof *r);
  r->kind = AS_REF_EMBEDDED; r->ordinal = ord; r->number = number;
  snprintf(r->cab, sizeof r->cab, "%s", video_headers_current());
  snprintf(r->url, sizeof r->url, "%s", vu);
  return 1;
}

// AUTOSYNC (autosync.c). References, best first: the text subtitle embedded in
// the file, then addon subtitles named after this exact release (any
// language). Targets: the subtitle on screen; when the app picked it (not the
// viewer), other subtitles of the same language follow, release matches
// first, so a badly timed pick is swapped for one that fits. Returns 1 when a
// run started, 0 when there is no reference, -1 to try again later.
static int startAutosync(int manual) {
  static AutosyncRef refs[AUTOSYNC_MAX_REF];
  static AutosyncTarget targets[AUTOSYNC_MAX_TARGET];
  int nRefs = 0, nTargets = 0, embedded = 0, current = subExternal - video_n_subtitle();
  int used[AUTOSYNC_MAX_REF];
  double pos = player_pos_subtitle_sec();
  const Subtitle *la = addons_subtitle(current);
  if (current < 0 || !la) return 0;
  if (refEmbedded(&refs[0])) {
    // The embedded window is read around the playhead: too early in the
    // film it would hold almost no speech.
    if (pos < 30.0 && !manual) return -1;
    used[nRefs++] = -1; embedded = 1;
  }
  // A subtitle named after this release is already timed for it: comparing it
  // with another such subtitle proves nothing.
  if (!evidenceSubtitle(current)) {
    while (nRefs < 3) {
      int best = -1, ev = 0;
      for (int j = 0; j < addons_n_subtitles() && j < SUB_MAX; j++) {
        int e, already = 0;
        if (j == current) continue;
        for (int k = 0; k < nRefs; k++) if (used[k] == j) already = 1;
        if (already) continue;
        e = evidenceSubtitle(j);
        if (e > ev) { ev = e; best = j; }
      }
      if (best < 0) break;
      { const Subtitle *l = addons_subtitle(best);
        refs[nRefs].kind = AS_REF_ADDON; refs[nRefs].ordinal = -1;
        snprintf(refs[nRefs].url, sizeof refs[nRefs].url, "%s", l->url);
        snprintf(refs[nRefs].cab, sizeof refs[nRefs].cab, "%s", l->headers); }
      used[nRefs++] = best;
    }
  }
  if (!nRefs) {
    // CONSENSUS: no subtitle is known to fit this video; the others of the
    // title vote (same language first, then any: speech times do not depend
    // on the language).
    char g[16];
    snprintf(g, sizeof g, "%s", lang_group_code(la->lang));
    for (int pass = 0; pass < 2; pass++)
      for (int j = 0; j < addons_n_subtitles() && j < SUB_MAX && nRefs < AUTOSYNC_MAX_REF; j++) {
        const Subtitle *l = addons_subtitle(j);
        int same, already = 0;
        if (j == current || !l || !l->url[0] || !strcmp(l->url, la->url)) continue;
        same = !strcasecmp(lang_group_code(l->lang), g);
        if (same != (pass == 0)) continue;
        for (int k = 0; k < nRefs; k++) if (!strcmp(refs[k].url, l->url)) already = 1;
        if (already) continue;
        memset(&refs[nRefs], 0, sizeof refs[nRefs]);
        refs[nRefs].kind = AS_REF_CONSENSUS; refs[nRefs].ordinal = -1;
        snprintf(refs[nRefs].url, sizeof refs[nRefs].url, "%s", l->url);
        snprintf(refs[nRefs].cab, sizeof refs[nRefs].cab, "%s", l->headers);
        nRefs++;
      }
    if (nRefs < 2) return 0;
    copyTarget(&targets[nTargets++], subExternal, NULL);
    printf("[autosync] no reference: consensus of %d subtitle(s)\n", nRefs);
    fflush(stdout);
    return autosync_start_job(pos, refs, nRefs, targets, nTargets) ? 1 : -1;
  }
  copyTarget(&targets[nTargets++], subExternal, NULL);
  if (subChoiceAuto && !manual) {
    char g[16];   // copied: see subtitleAuto
    snprintf(g, sizeof g, "%s", lang_group_code(la->lang));
    // Release matches of the language first, then the addon's own order.
    for (int pass = 0; pass < 2; pass++)
      for (int j = 0; j < addons_n_subtitles() && j < SUB_MAX && nTargets < 6; j++) {
        const Subtitle *l = addons_subtitle(j);
        int already = j == current;
        if (!l || !l->url[0] || strcasecmp(lang_group_code(l->lang), g)) continue;
        if ((evidenceSubtitle(j) > 0) != (pass == 0)) continue;
        for (int k = 0; k < nRefs; k++) if (used[k] == j) already = 1;
        for (int k = 1; k < nTargets; k++) if (targets[k].idx_ == video_n_subtitle() + j) already = 1;
        if (!already) copyTarget(&targets[nTargets++], video_n_subtitle() + j, l);
      }
  }
  printf("[autosync] %d reference(s)%s, %d target(s)%s\n", nRefs, embedded ? " (embedded)" : "",
         nTargets, manual ? ", manual" : "");
  fflush(stdout);
  return autosync_start_job(pos, refs, nRefs, targets, nTargets) ? 1 : -1;
}

// The CH +/- hint is shown ONCE on this TV, ever (Roro: seeing it every time
// is annoying); the file remembers it across launches.
static void hintSync(void) {
  if (hintSyncShown || subExternal < 0) return;
  hintSyncShown = 1;
  { char *already = data_read("legdica.txt");
    if (already) { free(already); return; } }
  data_write("legdica.txt", "1\n");
  player_toast(i18n("Subtitles out of sync? Press CH + / CH − to shift them."), 6000);
}

// Applies a full map (base delay, scale, pieces) to the subtitle on screen.
static void applyMap(const AutosyncResult *r) {
  VideoSubtitleStyle *e = player_sub_style();
  e->delayMs = r->delayMs;
  player_sub_scale_set(r->scale);
  player_sub_pieces_set(r->pieces.n, r->pieces.start, r->pieces.extra);
  player_sub_style_changed();
}

// Media time of file time t under the player's current map.
static double mediaCurrent(double t) {
  AutosyncPieces p;
  memset(&p, 0, sizeof p);
  p.scale = player_sub_scale(); p.lag = player_sub_style()->delayMs / 1000.0;
  p.n = player_sub_pieces(p.start, p.extra);
  return autosync_pieces_media(&p, t);
}

static void autoSync(void) {
  AutosyncResult r;
  double pos = player_pos_subtitle_sec();
  if (autoPending && subExternal >= 0 && subtitle_state() == SUB_READY &&
      !autosync_working()) {
    int ini = startAutosync(0);
    if (ini >= 0) autoPending = 0;
    if (ini == 0 && !evidenceSubtitle(subExternal - video_n_subtitle())) hintSync();
  }
  if (syncDirty) check = 0;
  // FOLLOW-UP: 5 minutes past what was compared, check again around the
  // playhead. Lines already compared keep their timing.
  if (check && subExternal >= 0 && !autoPending && !autosync_working() &&
      subtitle_state() == SUB_READY && pos > checkUntil + 300.0) {
    AutosyncPieces current;
    memset(&current, 0, sizeof current);
    current.scale = player_sub_scale(); current.lag = player_sub_style()->delayMs / 1000.0;
    current.n = player_sub_pieces(current.start, current.extra);
    if (autosync_start_check(pos, &checkRef, &current, checkUntil)) {
      printf("[autosync] check at %.0fs (checked up to %.0fs)\n", pos, checkUntil);
      fflush(stdout);
      // A failed check must not repeat every frame: count it as done.
      checkUntil = pos;
    }
  }
  // An unsaved hand adjustment is written once the viewer stops pressing.
  if (syncDirty && !timeIsOpen && SDL_GetTicks() - syncChangedEm > 2500u) storeSync(SUB_MEMO_MANUAL);
  if (!autosync_result(&r)) return;
  if (r.check) {
    // Follow-up check result: only a real change is applied.
    double before = mediaCurrent(player_sub_time_file(pos)), after;
    if (!r.ok || !check || subExternal < 0) return;
    if (r.checkedUntil > checkUntil) checkUntil = r.checkedUntil;
    { AutosyncPieces p = r.pieces;
      after = autosync_pieces_media(&p, player_sub_time_file(pos)); }
    if (fabs(after - before) > 0.1 ||
        r.pieces.n != player_sub_pieces(NULL, NULL)) {
      char msg[128];
      applyMap(&r);
      if (fabs(after - before) > 0.1) {
        snprintf(msg, sizeof msg, i18n("Subtitle re-synced from here on (%+.1f s)"), after - before);
        player_toast(msg, 4000);
      }
      storeSync(SUB_MEMO_AUTO);
    }
    return;
  }
  if (r.ok) {
    char msg[160];
    if (r.idx_ != subExternal && r.idx_ >= video_n_subtitle()) {
      // Another subtitle of the language fits this video: switch to it.
      printf("[autosync] switching to subtitle %d, which matched\n", r.idx_ - video_n_subtitle());
      fflush(stdout);
      chooseSubtitle(r.idx_);
      autoPending = 0;
    }
    if (autoRequestManual || r.delayMs > 100 || r.delayMs < -100 || r.scale != 1.0 || r.pieces.n) {
      applyMap(&r);
      if (r.kindRef == AS_REF_CONSENSUS)
        snprintf(msg, sizeof msg, i18n("Subtitle synced to match %d other subtitles (%+.1f s)"),
                 r.votes, r.delayMs / 1000.0);
      else if (r.pieces.n)
        snprintf(msg, sizeof msg, i18n("Subtitle synced in %d parts (made for another cut)"), r.pieces.n + 1);
      else if (r.scale != 1.0)
        snprintf(msg, sizeof msg, i18n("Subtitle synced (%+.1f s, frame rate fixed)"), r.delayMs / 1000.0);
      else snprintf(msg, sizeof msg, i18n("Subtitle synced (%+.1f s)"), r.delayMs / 1000.0);
      player_toast(msg, 4500);
    }
    storeSync(SUB_MEMO_AUTO);
    // Against the embedded track only a window was compared: keep checking.
    check = r.kindRef == AS_REF_EMBEDDED && refEmbedded(&checkRef);
    checkUntil = r.checkedUntil;
  } else if (autoRequestManual)
    player_toast(i18n("Couldn't sync reliably. Use CH + / CH − to adjust."), 6000);
  else hintSync();
  autoRequestManual = 0;
}

// --- QUICK TIMING CARD -------------------------------------------------------
// CH + / CH − (PAGE UP / DOWN on a keyboard) open this card at any moment of
// playback without changing anything; while it is open they shift the
// subtitle by 0.1 s. It also opens from the timing button of Audio and
// subtitles. On the card: UP/DOWN pick the row, LEFT/RIGHT 0.1 s or the
// previous/next subtitle, OK or BACK closes. It stays open until closed, so
// several delays or subtitles can be tried in a row. The card sits at the top so the line being fixed
// stays visible at the bottom.
#define FX_TIME_MS 15000u
int tracks_time_is_open(void) { return timeIsOpen || timeAnim > .01f; }

static void changeDelay(int ms) {
  VideoSubtitleStyle *e = player_sub_style();
  e->delayMs += ms;
  if (e->delayMs > 180000) e->delayMs = 180000;
  if (e->delayMs < -180000) e->delayMs = -180000;
  // The viewer took over: an automatic run in flight must not undo this.
  autosync_cancel(); autoPending = 0; check = 0;
  player_sub_style_changed();
  syncDirty = 1; syncChangedEm = SDL_GetTicks();
}

static void openTime(int withDeadline) {
  timeIsOpen = 1;
  timeUntil = withDeadline ? SDL_GetTicks() + FX_TIME_MS : 0;
  player_hide_controls();
}

static void closeTime(void) {
  timeIsOpen = 0;
  if (syncDirty) storeSync(SUB_MEMO_MANUAL);
}

// SUBTITLE ROW of the card: the previous/next subtitle of the same group as
// the one on screen (same language, or the embedded tracks), wrapping around.
static int timeLine;   // 0 timing, 1 subtitle
static void swapSubtitleNeighbor(int dir) {
  int active = subtitleActive(), g, total, o = 0, new2;
  buildGroups();
  g = groupDaTrack(active);
  if (active < 0 || g <= 0 || g >= nGroups || (total = groups[g].total) < 2) {
    player_toast(i18n("No other subtitle in this language."), 2500);
    return;
  }
  for (int k = 0; k < total; k++) if (trackDaOption(g, k) == active) { o = k; break; }
  new2 = trackDaOption(g, (o + dir + total) % total);
  if (new2 < 0 || new2 == active) return;
  // The viewer chose: no automatic swap afterwards, only a timing check.
  subAuto = 0; subChoiceAuto = 0;
  chooseSubtitle(new2);
  rememberChoice(new2, 0);
}

static void pickFill(TracksPick *p, int i, int active, int more) {
  const char *brand = "";
  p->id = i; p->on = i == active; p->more = more;
  snprintf(p->name_str, sizeof p->name_str, "%s", labelSubtitle(i, &brand));
  snprintf(p->from, sizeof p->from, "%s", i < video_n_subtitle() ? i18n("In the file") : brand);
}
int tracks_picks(TracksPick *out, int max) {
  int active = subtitleActive(), n = 0, own = video_n_subtitle(), left;
  buildGroups();
  memset(out, 0, (size_t)max * sizeof *out);
  out[n].id = -1; out[n].on = active < 0;
  snprintf(out[n++].name_str, sizeof out->name_str, "%s", i18n("Off"));
  // The file's own: the wanted languages first, then the rest up to three, and always
  // the one that is on. The order never depends on which one that is.
  for (int pass = 0; pass < 2; pass++) {
    left = 3;
    for (int i = 0; i < own && i < NV_TRACK_MAX; i++) {
      const char *l = langEmbedded(i);
      int wanted = l[0] && ((lang_subtitle() && lang_match(l, lang_subtitle())) ||
                            (lang_subtitle2() && lang_match(l, lang_subtitle2())));
      if (wanted != !pass) continue;
      if ((left-- > 0 || i == active) && n < max) pickFill(&out[n++], i, active, 0);
    }
  }
  // One card per language from the add-ons.
  left = 3;
  for (int g = own > 0 ? 2 : 1; g < nGroups && n < max; g++) {
    int mine = active >= own && groupDaTrack(active) == g, i = mine ? active : bestSubtitleGroup(g);
    if (left-- <= 0 && !mine) continue;
    if (i < 0) i = trackDaOption(g, 0);
    if (i >= 0) pickFill(&out[n++], i, active, groups[g].total > 1);
  }
  return n;
}
void tracks_pick(int id) {
  int active = subtitleActive();
  if (id >= 0 && id == active) { swapSubtitleNeighbor(1); return; }
  subAuto = 0; subChoiceAuto = 0;
  chooseSubtitle(id);
  rememberChoice(id, active < 0);
}
void tracks_sub_name(char *dst, size_t size) {
  const char *brand;
  int i = subtitleActive();
  snprintf(dst, size, "%s", i < 0 ? i18n("Off") : labelSubtitle(i, &brand));
}
void tracks_delay(int ms) { changeDelay(ms); }

int tracks_time_event(const SDL_Event *ev) {
  SDL_Keycode k;
  int sc, ch;
  if (ev->type != SDL_KEYDOWN) return 0;
  k = ev->key.keysym.sym; sc = ev->key.keysym.scancode;
  ch = sc == NV_SCANCODE_CH_UP ? 1 : sc == NV_SCANCODE_CH_DOWN ? -1
     : k == SDLK_PAGEUP ? 1 : k == SDLK_PAGEDOWN ? -1 : 0;
  if (timeIsOpen) {
    int side = k == SDLK_RIGHT ? 1 : k == SDLK_LEFT ? -1 : 0;
    if (timeUntil) timeUntil = SDL_GetTicks() + FX_TIME_MS;
    if (ch) { changeDelay(ch * 100); return 1; }
    if (k == SDLK_UP || k == SDLK_DOWN) { timeLine = k == SDLK_DOWN; return 1; }
    if (side) {
      if (timeLine) swapSubtitleNeighbor(side);
      else changeDelay(side * 100);
      return 1;
    }
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE || k == SDLK_ESCAPE ||
        k == SDLK_AC_BACK || k == SDLK_BACKSPACE || sc == NV_SCANCODE_BACK) { closeTime(); return 1; }
    return 0;
  }
  if (!ch || is_open_f || !player_is_open() || player_mini_active() || player_id_channel()[0]) return 0;
  if (subtitleActive() < 0) {
    player_toast(i18n("Turn on a subtitle to adjust its timing."), 3000);
    return 1;
  }
  // The first press only opens the card; presses while it is open shift.
  timeLine = 0;
  openTime(0);
  return 1;
}

static void updateTime(float dt) {
  if (timeIsOpen && (subtitleActive() < 0 || !player_is_open())) closeTime();
  if (timeIsOpen && timeUntil && (Sint32)(SDL_GetTicks() - timeUntil) >= 0) closeTime();
  timeAnim = anim_spring(timeAnim, timeIsOpen ? 1.0f : 0.0f, dt, NV_SPRING_SCREEN);
}

// The same card in film light: two lines, the chosen one full of the scene's color.
static void drawTimeLight(float a) {
  static RevealFocus on[2];
  const VideoSubtitleStyle *e = player_sub_style();
  const float *lit = film_light(FILM_LIT);
  GfxRect c = { (NV_SCREEN_W - 1060) * .5f, 44 - 20 * (1 - a), 1060, 300 };
  int active = subtitleActive();
  const char *brand = NULL, *name = active >= 0 ? labelSubtitle(active, &brand) : "";
  char value[32], sub[128];
  a = anim_clamp(a, 0, 1);
  film_card(c, 36, 1, a);
  film_frame(c, 36, 0, a);
  snprintf(value, sizeof value, e->delayMs % 100 ? "%+.2f s" : e->delayMs ? "%+.1f s" : "0.0 s", e->delayMs / 1000.0);
  for (int i = 0; i < 2; i++) {
    GfxRect r = { c.x + 20, c.y + 20 + i * 110, c.w - 40, 102 };
    float f = reveal_focus(&on[i], timeLine == i, SDL_GetTicks()), ink[3], soft[3], x = r.x + 28;
    TxtLine hint = film_line(TXT_DK_SUB, i ? i18n("◀ ▶  switch") : "◀ ▶  0.1 s", 0), l;
    film_fill(r, 24, f, a);
    film_between(ink, i ? FILM_WHITE : lit, FILM_INK, f);
    film_between(soft, FILM_SOFT, FILM_INK, f);
    if (i) {
      snprintf(sub, sizeof sub, "%s%s%s", i18n("Subtitle"), brand && *brand ? " · " : "", brand ? brand : "");
      film_ink_on(film_line(TXT_DK_SUB, sub, 700), x, r.y + 46, 34, soft, a);
      film_ink_on(film_line(TXT_DK_CARD, name, 700), x, r.y + 90, 44, ink, a);
    } else {
      l = film_line(TXT_DK_VALUE, value, 0);
      film_ink(l, x, r.y + (r.h - l.h) * .5f, ink, a);
      snprintf(sub, sizeof sub, "%s%s", i18n(!e->delayMs ? "Original timing" : e->delayMs > 0 ? "Subtitles later" : "Subtitles earlier"),
               player_sub_scale() != 1.0 ? i18n(" · frame rate fixed") : "");
      x += fmaxf(l.w, 190) + 28;
      film_ink_on(film_line(TXT_DK_SUB, i18n("Subtitle timing"), 520), x, r.y + 48, 34, soft, a);
      film_ink_on(film_line(TXT_DK_LABEL, sub, 520), x, r.y + 88, 38, soft, a);
    }
    film_ink(hint, r.x + r.w - 28 - hint.w, r.y + (r.h - hint.h) * .5f, ink, a * f);
  }
  { const char *hints[3] = { i18n("▲ ▼ pick a row"), "CH + / CH −  0.1 s", i18n("OK done") };
    float x = c.x + 48;
    for (int i = 0; i < 3; i++) {
      TxtLine l = film_line(TXT_DK_SUB, hints[i], 0);
      film_ink_on(l, x, c.y + 286, 38, FILM_SOFT, a);
      x += l.w + 48;
    } }
}

void tracks_time_draw(Uint32 now) {
  const VideoSubtitleStyle *e = player_sub_style();
  float a = timeAnim, fr, fg, fb;
  char value[32], sub[96], name_str[200];
  (void)now;
  if (a < .01f) return;
  if (player_light()) { drawTimeLight(a); return; }
  colorFocusTrack(&fr, &fg, &fb);
  GfxRect c = { (NV_SCREEN_W - 760) * .5f, 48.0f - 16.0f * (1.0f - a), 760.0f, 262.0f };
  gfx_color(c, .12f, .045f, .048f, .056f, .97f * a);
  gfx_ring(c, .12f, 1, 1, 1, 1, .14f * a);
  // Row 0: timing.
  { GfxRect l = { c.x + 16, c.y + 16, c.w - 32, 112 };
    if (!timeLine) gfx_color(l, .18f, 1, 1, 1, .07f * a);
    txt_draw_alpha(txt_line(TXT_PG_LABEL, i18n("Subtitle timing"), 170, 170, 175, 255),
                       l.x + 20, l.y + 10, a);
    if (!e->delayMs) snprintf(value, sizeof value, "0.0 s");
    else if (e->delayMs % 100) snprintf(value, sizeof value, "%+.2f s", e->delayMs / 1000.0);
    else snprintf(value, sizeof value, "%+.1f s", e->delayMs / 1000.0);
    TxtLine v = txt_line(TXT_TITLE2, value, 255, 255, 255, 255);
    txt_draw_alpha(v, l.x + 20, l.y + 42, a);
    snprintf(sub, sizeof sub, "%s%s",
             i18n(!e->delayMs ? "Original timing" : e->delayMs > 0 ? "Subtitles later" : "Subtitles earlier"),
             player_sub_scale() != 1.0 ? i18n(" · frame rate fixed") : "");
    txt_draw_alpha(txt_line(TXT_PG_END, sub, 200, 200, 205, 255), l.x + 36 + v.w, l.y + 62, a);
    if (!timeLine) {
      TxtLine d = txt_line(TXT_PG_END, "◀ ▶  0.1 s", 235, 235, 240, 255);
      txt_draw_alpha(d, l.x + l.w - 20 - d.w, l.y + 62, a);
    } }
  // Row 1: which subtitle.
  { GfxRect l = { c.x + 16, c.y + 136, c.w - 32, 76 };
    const char *brand = NULL, *rot;
    int active = subtitleActive();
    if (timeLine) gfx_color(l, .24f, 1, 1, 1, .07f * a);
    rot = active >= 0 ? labelSubtitle(active, &brand) : "";
    snprintf(name_str, sizeof name_str, "%s%s%s", rot, brand && *brand ? " · " : "", brand ? brand : "");
    txt_draw_alpha(txt_line(TXT_PG_LABEL, i18n("Subtitle"), 170, 170, 175, 255), l.x + 20, l.y + 8, a);
    txt_draw_alpha(txt_line_cut(TXT_BODY, name_str, 245, 245, 245, 255, l.w - 200), l.x + 20, l.y + 34, a);
    if (timeLine) {
      TxtLine d = txt_line(TXT_PG_END, i18n("◀ ▶  switch"), 235, 235, 240, 255);
      txt_draw_alpha(d, l.x + l.w - 20 - d.w, l.y + 40, a);
    } }
  { const char *hints[3] = { i18n("▲ ▼ pick a row"), "CH + / CH −  0.1 s", i18n("OK done") };
    float x = c.x + 36;
    for (int i = 0; i < 3; i++) {
      TxtLine l = txt_line(TXT_PG_END, hints[i], 140, 140, 145, 255);
      txt_draw_alpha(l, x, c.y + 224, a);
      x += l.w + 44;
    } }
  (void)fr; (void)fg; (void)fb;
}

// Names keep their capital when a subtitle in all caps is rewritten (sub_case.c). The
// cast and the guests arrive when they arrive, so the list is made again every second.
static void subtitleNames(Uint32 now) {
  static Uint32 last;
  static Guest guest[GUESTS_MAX];
  static char roles[(CAT_CAST_MAX + GUESTS_MAX) * 65 + 1];
  const CatItem *c;
  size_t n = 0;
  int season = 0, episode2 = 0, m;
  subtitle_normal_case(settings_subtitle_normal_case());
  if (last && now - last < 1000) return;
  last = now ? now : 1u;
  c = cat_item(player_index());
  player_episode_current(&season, &episode2);
  roles[0] = 0;
  if (c) {
    m = season > 0 ? guests_copy(c->imdb, season, episode2, guest, GUESTS_MAX) : 0;
    for (int i = 0; i < c->nCast; i++) n += (size_t)snprintf(roles + n, sizeof roles - n, "%s\n", c->cast[i].role);
    for (int i = 0; i < m; i++) n += (size_t)snprintf(roles + n, sizeof roles - n, "%s\n", guest[i].role);
  }
  subtitle_names(roles);
}
void tracks_update(float dt,Uint32 now) {
  anim=anim_spring(anim,is_open_f?1.0f:0.0f,dt,NV_SPRING_SCREEN);
  audioAutoStep(now);
  subtitleAuto(now);
  catchUpStep();
  preferEmbedded();
  autoSync();
  updateTime(dt);
  subtitleNames(now);
  subtitle_engine_tick(player_pos_subtitle_sec(), player_sub_style()->delayMs);
  if(subtitle_engine_take_error())player_toast(i18n("Could not load this subtitle"),5000);
}

static void adjustScroll(void) {
  int n = nLines(column), f = focus[column], *r = &scroll[column];
  if (visible_ones < 1) return;
  if (f < *r) *r = f;
  else if (f >= *r + visible_ones) *r = f - visible_ones + 1;
  if (*r > n - visible_ones) *r = n - visible_ones;
  if (*r < 0) *r = 0;
}

static void linePanelLook(float x, float y, float w, const char *rot,
                         const char *sub, int focused, int active, int erased,
                         int recommended, float a) {
  GfxRect r = { x, y, w, 70 };
  float fr, fg, fb;
  colorFocusTrack(&fr, &fg, &fb);
  if (focused) {
    gfx_color(r, .27f, fr, fg, fb, a);
    gfx_ring(r, .27f, 2, fr, fg, fb, a);
  } else if (active) gfx_color(r, .27f, fr, fg, fb, .13f * a);
  int c = focused ? settings_ink_focus() : erased ? 128 : 245;
  int s = focused ? settings_ink_focus2() : erased ? 112 : 170;
  float textW = w - (recommended > 0 ? (active ? 222 : 182) : (active ? 104 : 52));
  txt_draw_alpha(txt_line_cut(TXT_BODY, rot, c,c,c,255,textW),
                    x+22, y+(sub && *sub ? 6 : 19), a);
  if (sub && *sub)
    txt_draw_alpha(txt_line_cut(TXT_PG_END, sub, s,s,s,255,textW),
                      x+22, y+37, a);
  if (recommended > 0) {
    float bx = x+w-(active ? 202.f : 164.f);
    GfxRect badge = {bx,y+17,142,36};
    gfx_color(badge,.24f,.10f,.75f,.24f,.24f*a);
    gfx_ring(badge,.24f,1,.14f,.94f,.35f,.82f*a);
    TxtLine text = txt_line(TXT_PG_LABEL,i18n("Matches video"),
                               130,244,160,255);
    txt_draw_alpha(text,bx+(142-text.w)*.5f,y+21,a);
  }
  if (active)
    txt_draw_alpha(txt_line(TXT_BODY,"✓",c,c,c,255),x+w-43,y+17,a);
}

// One record per place on the screen, for the sheets that have a single list.
#define FX_FOCUS_N 32
static RevealFocus panelFocus[FX_FOCUS_N], stepFocus[FX_FOCUS_N][2], headFocus, round16[3], line16K[3][FX_FOCUS_N];
static void linePanel(float x, float y, float w, const char *rot,
                         const char *sub, int focused, int active, int erased,
                         int recommended, float a) {
  float f = reveal_focus(&panelFocus[(int)(y / FX_LINE) % FX_FOCUS_N], focused, SDL_GetTicks());
  if (f < 1.0f) linePanelLook(x, y, w, rot, sub, 0, active, erased, recommended, a);
  if (f > 0.0f) linePanelLook(x, y, w, rot, sub, 1, active, erased, recommended, a * f);
}

static void lineStyle(float x, float y, float w, int i, int focused, float a) {
  char value[64];
  int erased = 0;
  valueStyle(i,value,sizeof value);
  if (i == FX_EST_SYNC || i == FX_EST_AUTO || i == FX_N_STYLE-1) {
    linePanel(x,y,w,i18n(EST_ROT[i]),value,focused,0,erased,-1,a);
    return;
  }
  GfxRect less = {x+8,y+9,52,52}, more = {x+w-60,y+9,52,52};
  GfxRect step[2] = {less,more};
  float fr,fg,fb; colorFocusTrack(&fr,&fg,&fb);
  for (int j=0;j<2;j++) {
    int sel = focused && !erased && (j ? styleSide>0 : styleSide<0);
    float f = reveal_focus(&stepFocus[i % FX_FOCUS_N][j], sel, SDL_GetTicks());
    gfx_color(step[j],.3f,.15f,.15f,.15f,.75f*a);
    gfx_ring(step[j],.3f,2,.8f,.8f,.8f,.18f*a*(1.f-f));
    if (f > 0.0f) {
      gfx_color(step[j],.3f,fr,fg,fb,f*a);
      gfx_ring(step[j],.3f,2,fr,fg,fb,f*a);
    }
    const char *symbol = j ? "+" : "−";
    TxtLine t = txt_line(TXT_BODY,symbol,
                           erased?110:235,erased?110:235,erased?110:235,255);
    txt_draw_ink(TXT_BODY,symbol,0,erased?110:235,settings_ink_focus(),f,step[j].x+(step[j].w-t.w)*.5f,
                        step[j].y+(step[j].h-t.h)*.5f,a);
  }
  int c=erased?128:245, sub=erased?112:170;
  TxtLine l=txt_line_cut(TXT_BODY,i18n(EST_ROT[i]),c,c,c,255,w-160);
  txt_draw_alpha(l,x+(w-l.w)*.5f,y+5,a);
  l=txt_line_cut(TXT_PG_END,value,sub,sub,sub,255,w-160);
  txt_draw_alpha(l,x+(w-l.w)*.5f,y+38,a);
}

static int scrollTo(int focusLine, int total, int vis, int current) {
  if (vis < 1) return 0;
  if (focusLine < current) current = focusLine;
  if (focusLine >= current + vis) current = focusLine - vis + 1;
  if (current > total - vis) current = total - vis;
  return current < 0 ? 0 : current;
}

// --- THE 1.6 SHEET -----------------------------------------------------------
//
// Measured on Roro's recording of Better Nuvio 1.6.18: no panel box. The film
// (paused) darkens toward the bottom, "Audio and subtitles" sits at the left
// margin over three columns: AUDIO, SUBTITLES (languages with a count) and the
// focused language's tracks. The focused row is a white pill with dark text;
// the chosen one carries a check. A round settings button at the right opens
// the subtitle style page.
#define F16_TITLE_Y 548.0f
#define F16_CAB_Y    628.0f
#define F16_LIN_Y    670.0f
#define F16_LIN_H    76.0f
#define F16_END      1060.0f
static const float F16_X[3] = { 96.0f, 580.0f, 1064.0f };
static const float F16_W[3] = { 448.0f, 448.0f, 760.0f };

static void line16Look(float x, float y, float w, const char *rot, const char *sub,
                    const char *dir, int focused, int active, int recommended, float a) {
  GfxRect r = { x, y, w, F16_LIN_H - 8.0f };
  int c = focused ? 22 : 242, s2 = focused ? 90 : 160;
  float end_pos = x + w - 22.0f;
  if (focused) gfx_color(r, .24f, 1, 1, 1, .95f * a);
  else if (active) gfx_color(r, .24f, 1, 1, 1, .09f * a);
  if (active) {
    float cc = c / 255.0f;
    gfx_icon((GfxRect){ end_pos - 26.0f, y + (r.h - 26.0f) * 0.5f, 26.0f, 26.0f }, "check", cc, cc, cc, a);
    end_pos -= 58.0f;
  }
  if (dir && *dir) {
    TxtLine d = txt_line(TXT_PG_END, dir, s2, s2, s2, 255);
    txt_draw_alpha(d, end_pos - d.w, y + (r.h - d.h) * 0.5f, a);
    end_pos -= d.w + 18.0f;
  }
  if (recommended) {
    TxtLine l = txt_line(TXT_PG_LABEL, i18n("Matches video"), focused ? 20 : 130, focused ? 120 : 244, focused ? 50 : 160, 255);
    GfxRect badge = { end_pos - l.w - 20.0f, y + (r.h - 32.0f) * 0.5f, l.w + 20.0f, 32.0f };
    gfx_color(badge, .5f, .10f, .75f, .24f, .22f * a);
    txt_draw_alpha(l, badge.x + 10.0f, badge.y + (32.0f - l.h) * 0.5f, a);
    end_pos = badge.x - 14.0f;
  }
  { float tw = end_pos - (x + 22.0f);
    TxtLine t = txt_line_cut(TXT_BODY, rot ? rot : "", c, c, c, 255, tw);
    if (sub && *sub) {
      TxtLine u = txt_line_cut(TXT_PG_END, sub, s2, s2, s2, 255, tw);
      float tot = t.h + u.h, y0 = y + (r.h - tot) * 0.5f;
      txt_draw_alpha(t, x + 22.0f, y0, a);
      txt_draw_alpha(u, x + 22.0f, y0 + t.h, a);
    } else txt_draw_alpha(t, x + 22.0f, y + (r.h - t.h) * 0.5f, a); }
}

// The focused look comes in over the resting one, which leaves once covered.
static void line16(RevealFocus *k, float x, float y, float w, const char *rot, const char *sub,
                    const char *dir, int focused, int active, int recommended, float a) {
  float f = reveal_focus(k, focused, SDL_GetTicks());
  if (f < 1.0f) line16Look(x, y, w, rot, sub, dir, 0, active, recommended, a);
  if (f > 0.0f) line16Look(x, y, w, rot, sub, dir, 1, active, recommended, a * f);
}

static void header16(int col, const char *rot, float a) {
  char up[96]; int i = 0;
  for (; rot[i] && i < (int)sizeof up - 1; i++) up[i] = (rot[i] >= 'a' && rot[i] <= 'z') ? rot[i] - 32 : rot[i];
  up[i] = 0;
  txt_draw_alpha(txt_line_cut(TXT_PG_LABEL, up, 175, 175, 180, 255, F16_W[col] - 22.0f),
                     F16_X[col] + 6.0f, F16_CAB_Y, a);
}

// Where a subtitle comes from, and what is known of it.
static void subOfTrack(int i, const char *brand, char *sub, size_t size) {
  if (!brand) brand = i < video_n_subtitle() ? i18n("Embedded") : "OpenSubtitles";
  if (i >= video_n_subtitle()) {
    const Subtitle *l = addons_subtitle(i - video_n_subtitle());
    const char *meta = l ? subtitle_metadata(l) : "";
    snprintf(sub, size, "%s%s%s", brand, meta && *meta ? " · " : "", meta ? meta : "");
  } else snprintf(sub, size, "%s", brand);
}

static int optLang; static float optK; static Uint32 optAt;   // the column of tracks
static void drawSheet16(float a) {
  int vis = (int)((F16_END - F16_LIN_Y) / F16_LIN_H);
  int activeGroup = groupDaTrack(subtitleActive()), nA = video_n_audio();
  // Film darkened: a light wash over everything plus a deep veil from the
  // middle down, so the columns read on any scene.
  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0, 0, 0, 0, .22f * a);
  gfx_rect((GfxRect){ 0, 360, NV_SCREEN_W, NV_SCREEN_H - 360 }, 0, GFX_VEIL_LOW, 0, 0, 0, 0.0f, 0, 0, 0, .96f * a);
  gfx_rect((GfxRect){ 0, 620, NV_SCREEN_W, NV_SCREEN_H - 620 }, 0, GFX_VEIL_LOW, 0, 0, 0, 0.0f, 0, 0, 0, .55f * a);
  txt_draw_alpha(txt_line(TXT_PLR_TITLE, i18n("Audio and subtitles"), 255, 255, 255, 255),
                     F16_X[0], F16_TITLE_Y, a);
  // Header buttons: subtitle timing, then settings (style, sync, font).
  for (int q = 2; q >= 1; q--) {
    GfxRect b = { 1824.0f - 64.0f - (q == 2 ? 84.0f : 0.0f), F16_TITLE_Y + 4.0f, 64.0f, 64.0f };
    float f = reveal_focus(&round16[q], focusHeader == q, SDL_GetTicks());
    float t = 1.0f - .92f * f;
    gfx_color(b, .5f, 1, 1, 1, (.16f + .79f * f) * a);
    gfx_icon((GfxRect){ b.x + 17.0f, b.y + 17.0f, 30.0f, 30.0f },
              q == 2 ? "plr_timer" : "plr_sliders-horizontal", t, t, t, a);
    if (f > 0.0f) {
      TxtLine l = txt_line(TXT_PG_END, i18n(q == 2 ? "Subtitle timing" : "Subtitle settings"),
                             235, 235, 235, 255);
      float x0 = 1824.0f - 64.0f - 84.0f;
      txt_draw_alpha(l, x0 - 18.0f - l.w, b.y + (b.h - l.h) * 0.5f, a * f);
    }
  }
  // AUDIO
  header16(0, i18n("Audio"), a);
  if (!nA)
    txt_block(TXT_PG_END, i18n("No audio tracks available for this source."),
              160, 160, 165, F16_X[0] + 6.0f, F16_LIN_Y + 16.0f, F16_W[0] - 12.0f, 28, a, 2);
  else {
    scroll[0] = scrollTo(focus[0] < nA ? focus[0] : nA - 1, nA, vis, scroll[0]);
    gfx_crop(F16_X[0], F16_LIN_Y, F16_W[0], F16_END - F16_LIN_Y);
    for (int i = scroll[0]; i < nA && i < scroll[0] + vis; i++) {
      const VideoTrack *f = video_audio(i);
      line16(&line16K[0][i % FX_FOCUS_N], F16_X[0], F16_LIN_Y + (i - scroll[0]) * F16_LIN_H, F16_W[0],
              f ? f->label2 : "", f ? i18n(lang_name(f->lang)) : "", NULL,
              !focusHeader && inAudio && focus[0] == i, i == video_audio_current(), 0, a);
    }
    gfx_no_crop();
  }
  // SUBTITLES: languages
  header16(1, i18n("Subtitles"), a);
  scrollLang = scrollTo(focusLang, nGroups, vis, scrollLang);
  gfx_crop(F16_X[1], F16_LIN_Y, F16_W[1], F16_END - F16_LIN_Y);
  for (int g = scrollLang; g < nGroups && g < scrollLang + vis; g++) {
    char n[16] = "";
    if (g) snprintf(n, sizeof n, "%d", groups[g].total);
    line16(&line16K[1][g % FX_FOCUS_N], F16_X[1], F16_LIN_Y + (g - scrollLang) * F16_LIN_H, F16_W[1], groups[g].name_str, NULL, n,
            !focusHeader && !inAudio && !focusOptions && focusLang == g,
            g == activeGroup, 0, a);
  }
  gfx_no_crop();
  // Tracks of the focused language.
  // They follow the focus with a short fade: the old ones out, then the new ones in.
  { Uint32 now = SDL_GetTicks();
    float ms = now - optAt > 400u ? 1000.0f : (float)(now - optAt);
    if (ms > 33.0f && ms < 1000.0f) ms = 33.0f;
    optAt = now;
    if (focusOptions || anim_policy_reduced || ms >= 1000.0f) { optLang = focusLang; optK = 1.0f; }
    else if (optLang != focusLang) { optK -= ms / 90.0f; if (optK <= 0.0f) { optK = 0.0f; optLang = focusLang; } }
    else optK = anim_clamp(optK + ms / 140.0f, 0.0f, 1.0f);
    a *= optK; }
  if (optLang <= 0 || optLang >= nGroups || !groups[optLang].total) return;
  header16(2, groups[optLang].name_str, a);
  if (optLang == focusLang) {
    if (focusOption >= groups[optLang].total) focusOption = groups[optLang].total - 1;
    if (focusOption < 0) focusOption = 0;
  }
  scrollOption = scrollTo(focusOption, groups[optLang].total, vis, scrollOption);
  { int best = bestSubtitleGroup(optLang);
    gfx_crop(F16_X[2], F16_LIN_Y, F16_W[2], F16_END - F16_LIN_Y);
    for (int o = scrollOption; o < groups[optLang].total && o < scrollOption + vis; o++) {
      int i = trackDaOption(optLang, o);
      const char *brand = NULL, *rot = labelSubtitle(i, &brand);
      char sub[200];
      subOfTrack(i, brand, sub, sizeof sub);
      line16(&line16K[2][o % FX_FOCUS_N], F16_X[2], F16_LIN_Y + (o - scrollOption) * F16_LIN_H, F16_W[2], rot, sub, NULL,
              !focusHeader && !inAudio && focusOptions && focusOption == o, i == subtitleActive(),
              i == best, a);
    }
    gfx_no_crop(); }
}

// --- THE SAME SHEET IN "FILM LIGHT" ------------------------------------------
//
// The look of the player since 2.1 (film_light.h): the same columns, lines and keys, in
// letters that read from the sofa and in the color of the scene.
#define FL_TITLE 404.0f       // the bottom of its box, as on the design page
#define FL_HEAD  478.0f
#define FL_LIST  492.0f
#define FL_STEP   94.0f
#define FL_END  1060.0f
#define FL_ROUND  24.0f
static const float FL_X[3] = { 96.0f, 560.0f, 1024.0f };
static const float FL_W[3] = { 436.0f, 436.0f, 800.0f };
static float lightStyle, lightSpeech;                 // how much of the style page, and of the box over it
static float flDt;                                    // seconds since the last frame, 0 = it just opened
static float flAt[4], flV[4];                         // how far each list is scrolled, in lines: 3 = the style
static RevealFocus flCol[3], flPill[3], flLine[FX_FOCUS_N];

static void lightClock(void) {
  static Uint32 at;
  Uint32 now = SDL_GetTicks(), ms = now - at;
  flDt = !at || ms > 400u ? 0.0f : (ms > 33u ? 33u : ms ? ms : 1u) / 1000.0f;
  at = now;
}
// The first line of a list, on its way there.
static float glide(int list, int to) {
  if (flDt <= 0.0f || anim_policy_reduced) { flV[list] = 0.0f; flAt[list] = (float)to; }
  else flAt[list] = anim_spring2(&flV[list], flAt[list], (float)to, flDt, NV_SPRING2_SCROLL);
  if (fabsf(flAt[list] - to) < .003f) flAt[list] = (float)to;
  return flAt[list];
}

// One line: its name, what comes with it below, how many at the right, a dot when it is on.
static void lineLight(RevealFocus *k, float x, float y, float w, const char *name, const char *sub,
                      const char *count, int focused, int active, int best, float a) {
  static const float MATCH[3] = { .56f, .93f, .66f };
  const float *lit = film_light(FILM_LIT);
  GfxRect r = { x, y, w, FL_STEP - 10.0f };
  float f = reveal_focus(k, focused, SDL_GetTicks()), ink[3], soft[3], right = x + w - 26.0f, room;
  TxtLine l;
  film_fill(r, FL_ROUND, f, a);
  if (active) {
    GfxRect dot = { right - 22.0f, y + (r.h - 22.0f) * .5f, 22, 22 };
    film_between(ink, lit, FILM_INK, f);
    film_glow(dot, 11, 22, .6f * (1 - f) * a);
    gfx_color(dot, .5f, ink[0], ink[1], ink[2], a);
    right -= 44.0f;
  }
  film_between(soft, FILM_SOFT, FILM_INK, f);
  if (count && *count) {
    l = film_line(TXT_DK_LABEL, count, 0);
    film_ink(l, right - l.w, y + (r.h - l.h) * .5f, soft, a);
    right -= l.w + 18.0f;
  }
  if (best) {
    l = film_line(TXT_DK_SUB, i18n("Matches video"), 0);
    film_between(ink, MATCH, FILM_INK, f);
    film_ink(l, right - l.w, y + (r.h - l.h) * .5f, ink, a);
    right -= l.w + 18.0f;
  }
  room = right - (x + 26.0f);
  film_between(ink, active ? lit : FILM_WHITE, FILM_INK, f);
  if (sub && *sub) {
    l = film_line(TXT_DK_CARD, name ? name : "", room);
    film_ink_on(l, x + 26.0f, y + 47.0f, 42, ink, a);
    film_ink_on(film_line(TXT_DK_SUB, sub, room), x + 26.0f, y + 78.0f, 34, soft, a);
  } else {
    l = film_line(TXT_DK_TEXT, name ? name : "", room);
    film_ink(l, x + 26.0f, y + (r.h - l.h) * .5f, ink, a);
  }
}
static void headLight(int col, const char *text, float a) {
  film_ink_on(film_line(TXT_DK_LABEL, text, FL_W[col] - 30), FL_X[col] + 26, FL_HEAD, 38, film_light(FILM_LIT), a);
}

static void drawSheetLight(float a) {
  int vis = (int)((FL_END - FL_LIST) / FL_STEP), nA = video_n_audio();
  int activeGroup = groupDaTrack(subtitleActive());
  float at, col[3];
  film_shade(a);
  film_ink_on(film_line(TXT_DK_NAME, i18n("Audio and subtitles"), 1000), FL_X[0], FL_TITLE, 92, FILM_WHITE, a);
  { const char *label[3] = { NULL, i18n("Subtitle settings"), i18n("Subtitle timing") };
    float x = NV_SCREEN_W - 96.0f;
    for (int q = 1; q <= 2; q++) {
      const char *icon = q == 2 ? "plr_timer" : "plr_sliders-horizontal";
      x -= film_pill_w(icon, label[q]);
      film_pill(x, FL_TITLE - 82, icon, label[q], reveal_focus(&flPill[q], focusHeader == q, SDL_GetTicks()), 0, a);
      x -= 16.0f;
    } }
  // The column one is in stands out from the others.
  for (int c = 0; c < 3; c++) {
    int in = !focusHeader && (c == 0 ? inAudio : !inAudio && (c == 2) == (focusOptions != 0));
    col[c] = a * (.62f + .38f * reveal_focus(&flCol[c], in || focusHeader, SDL_GetTicks()));
  }

  headLight(0, i18n("Audio"), col[0]);
  if (!nA)
    txt_block(TXT_DK_SUB, i18n("No audio tracks available for this source."),
              207, 207, 212, FL_X[0] + 26, FL_LIST + 20, FL_W[0] - 52, 38, col[0], 3);
  scroll[0] = scrollTo(focus[0] < nA ? focus[0] : nA - 1, nA, vis, scroll[0]);
  at = glide(0, scroll[0]);
  // Nothing is cut off: a line fades on its way in and out, and the light around the one
  // in focus reaches out of the list.
  for (int i = 0; i < nA; i++) {
    const VideoTrack *f = video_audio(i);
    if (i < at - 1.0f || i > at + vis) continue;
    lineLight(&line16K[0][i % FX_FOCUS_N], FL_X[0], FL_LIST + (i - at) * FL_STEP, FL_W[0], f ? f->label2 : "",
              f ? i18n(lang_name(f->lang)) : "", NULL, !focusHeader && inAudio && focus[0] == i,
              i == video_audio_current(), 0, col[0] * anim_clamp(at + vis + 1 - i, 0, 1) * anim_clamp(i - at + 1, 0, 1));
  }

  headLight(1, i18n("Subtitles"), col[1]);
  scrollLang = scrollTo(focusLang, nGroups, vis, scrollLang);
  at = glide(1, scrollLang);
  for (int g = 0; g < nGroups; g++) {
    char n[16] = "";
    if (g < at - 1.0f || g > at + vis) continue;
    if (g) snprintf(n, sizeof n, "%d", groups[g].total);
    lineLight(&line16K[1][g % FX_FOCUS_N], FL_X[1], FL_LIST + (g - at) * FL_STEP, FL_W[1], groups[g].name_str, NULL, n,
              !focusHeader && !inAudio && !focusOptions && focusLang == g, g == activeGroup, 0,
              col[1] * anim_clamp(at + vis + 1 - g, 0, 1) * anim_clamp(g - at + 1, 0, 1));
  }

  // The tracks of the language in focus: the old ones out, then the new ones in.
  if (focusOptions || anim_policy_reduced || flDt <= 0.0f) { optLang = focusLang; optK = 1.0f; }
  else if (optLang != focusLang) { optK -= flDt / .09f; if (optK <= 0.0f) { optK = 0.0f; optLang = focusLang; flAt[2] = 0.0f; } }
  else optK = anim_clamp(optK + flDt / .14f, 0.0f, 1.0f);
  if (optLang <= 0 || optLang >= nGroups || !groups[optLang].total) return;
  col[2] *= optK;
  headLight(2, groups[optLang].name_str, col[2]);
  if (optLang == focusLang) {
    if (focusOption >= groups[optLang].total) focusOption = groups[optLang].total - 1;
    if (focusOption < 0) focusOption = 0;
  }
  scrollOption = scrollTo(focusOption, groups[optLang].total, vis, scrollOption);
  at = glide(2, scrollOption);
  { int best = bestSubtitleGroup(optLang);
    for (int o = 0; o < groups[optLang].total; o++) {
      const char *brand = NULL, *name;
      char sub[200];
      int i;
      if (o < at - 1.0f || o > at + vis) continue;
      i = trackDaOption(optLang, o);
      name = labelSubtitle(i, &brand);
      subOfTrack(i, brand, sub, sizeof sub);
      lineLight(&line16K[2][o % FX_FOCUS_N], FL_X[2], FL_LIST + (o - at) * FL_STEP, FL_W[2], name, sub, NULL,
                !focusHeader && !inAudio && focusOptions && focusOption == o, i == subtitleActive(), i == best,
                col[2] * anim_clamp(at + vis + 1 - o, 0, 1) * anim_clamp(o - at + 1, 0, 1));
    } }
}

// The style of the subtitles, at the right: the film and the subtitle on it stay in view.
#define FL_BOX_X 1128.0f
#define FL_BOX_W  728.0f
#define FL_BOX_Y   56.0f
static void drawStyleLight(float a) {
  const float *lit = film_light(FILM_LIT);
  GfxRect box = { FL_BOX_X + (1.0f - a) * 60.0f, FL_BOX_Y, FL_BOX_W, NV_SCREEN_H - 2 * FL_BOX_Y };
  float x = box.x + 28, w = box.w - 56, top = box.y + 116, step = (box.y + box.h - 24 - top) / FX_N_STYLE;
  const char *back = i18n("Subtitles");
  gfx_rect((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0, GFX_FILM_VEIL, .64f, 0, 0, 0, 0, 0, 0, .6f * a);
  film_card(box, 32, 1, a);
  film_frame(box, 32, 0, a);
  film_ink_on(film_line(TXT_DK_TITLE, i18n("Subtitle style"), w - film_pill_w(NULL, back) - 40), x + 20, box.y + 88, 56, FILM_WHITE, a);
  film_pill(box.x + box.w - 28 - film_pill_w(NULL, back), box.y + 28, NULL, back,
            reveal_focus(&flPill[0], focusHeader != 0, SDL_GetTicks()), 0, a);
  visible_ones = FX_N_STYLE; column = FX_COL_STYLE; adjustScroll();
  for (int i = 0; i < FX_N_STYLE; i++) {
    GfxRect r = { x, top + i * step, w, step - 6 };
    float f = reveal_focus(&flLine[i], !focusHeader && !syncSpeech && focus[FX_COL_STYLE] == i, SDL_GetTicks());
    float ink[3], soft[3], cy = r.y + r.h * .5f, right = r.x + r.w - 20;
    int steps = i != FX_EST_SYNC && i != FX_EST_AUTO && i != FX_N_STYLE - 1;
    char value[64];
    TxtLine l;
    valueStyle(i, value, sizeof value);
    // What it does and "Apply" say nothing the name has not said.
    if (i == FX_EST_AUTO && !autosync_working()) value[0] = 0;
    if (i == FX_N_STYLE - 1 || i == FX_EST_SYNC) value[0] = 0;
    film_fill(r, 20, f, a);
    film_between(ink, FILM_WHITE, FILM_INK, f);
    film_between(soft, lit, FILM_INK, f);
    l = film_line(TXT_DK_LABEL, i18n(EST_ROT[i]), 340);
    film_ink(l, r.x + 20, cy - l.h * .5f, ink, a);
    if (steps) {
      // Two round buttons with the value between them; the side one is on is full.
      float mid = right - 156;
      for (int j = 0; j < 2; j++) {
        GfxRect b = { j ? right - 44 : right - 312, cy - 22, 44, 44 };
        float on = f * reveal_focus(&stepFocus[i % FX_FOCUS_N][j], j ? styleSide > 0 : styleSide < 0, SDL_GetTicks()), mark[3];
        gfx_color(b, .5f, ink[0], ink[1], ink[2], .12f * a);
        gfx_color(b, .5f, FILM_INK[0], FILM_INK[1], FILM_INK[2], on * a);
        film_between(mark, ink, lit, on);
        gfx_color((GfxRect){ b.x + 13, cy - 2, 18, 4 }, .5f, mark[0], mark[1], mark[2], a);
        if (j) gfx_color((GfxRect){ b.x + 20, cy - 9, 4, 18 }, 2.0f / 18, mark[0], mark[1], mark[2], a);
      }
      l = film_line(TXT_DK_SUB, value, 212);
      film_ink(l, mid - l.w * .5f, cy - l.h * .5f, soft, a);
    } else if (value[0]) {
      l = film_line(TXT_DK_SUB, value, 300);
      film_ink(l, right - l.w, cy - l.h * .5f, soft, a);
    }
  }
}

// "Sync by speech": OK when a line is heard, then which line it was.
static void drawSpeechLight(float a) {
  static RevealFocus on[7];
  GfxRect box = { 300, 130, 1320, 820 };
  float x = box.x + 56, w = box.w - 112;
  gfx_color((GfxRect){ 0, 0, NV_SCREEN_W, NV_SCREEN_H }, 0, 0, 0, 0, .72f * a);
  film_card(box, 36, 1, a);
  film_frame(box, 36, 0, a);
  film_ink_on(film_line(TXT_DK_TITLE, i18n("Sync by speech"), w), x, box.y + 100, 56, FILM_WHITE, a);
  if (!syncCaptured)
    txt_block(TXT_DK_TEXT, syncNotice ? i18n("No lines available. Choose a subtitle rendered by the app.")
                                      : i18n("Press OK when the line starts and pick the matching line."),
              255, 255, 255, x, box.y + 200, w, 52, a, 3);
  else {
    char counter[48];
    TxtLine l;
    snprintf(counter, sizeof counter, "%d / %d", syncStart + syncFocus + 1, syncTotal);
    l = film_line(TXT_DK_LABEL, counter, 0);
    film_ink_on(film_line(TXT_DK_LABEL, i18n("Select the line you heard:"), w - 220), x, box.y + 156, 38, FILM_SOFT, a);
    film_ink_on(l, x + w - l.w, box.y + 156, 38, film_light(FILM_LIT), a);
    for (int i = 0; i < syncN; i++) {
      GfxRect r = { x - 20, box.y + 178 + i * 76, w + 40, 70 };
      float f = reveal_focus(&on[i], i == syncFocus, SDL_GetTicks()), ink[3];
      int min = (int)syncCues[i].start / 60;
      char text[890];
      snprintf(text, sizeof text, "%02d:%05.2f  %s", min, syncCues[i].start - min * 60, syncCues[i].text);
      for (char *p = text; *p; p++) if (*p == '\n' || *p == '\r') *p = ' ';
      film_fill(r, 20, f, a);
      film_between(ink, FILM_WHITE, FILM_INK, f);
      l = film_line(TXT_DK_CARD, text, r.w - 40);
      film_ink(l, r.x + 20, r.y + (r.h - l.h) * .5f, ink, a);
    }
  }
  film_ink_on(film_line(TXT_DK_SUB, syncNotice == 3
                ? i18n("Lines don't match or the initial offset is over 3 min. Try another line.")
                : i18n("↑↓ lines · ←→ skip 7 · OK confirm · Back cancel"), w),
              x, box.y + box.h - 36, 36, syncNotice == 3 ? film_light(FILM_LIT) : FILM_SOFT, a);
}

void tracks_draw(Uint32 now) {
  (void)now;
  if (anim < .01f) return;
  txt_boost(8);   // a line that takes the focus needs its words in the other ink at once
  float a = anim, h, y, contentX = FX_X + 32, contentW = FX_W - 64;
  int nAudio = video_n_audio();
  buildGroups();
  if (focusLang >= nGroups) focusLang = nGroups - 1;
  if (player_light() && !pageMix) {
    // One leaves while the other comes in.
    lightClock();
    lightStyle = flDt <= 0.0f ? (float)pageStyle : anim_ramp(lightStyle, pageStyle ? 1.0f : 0.0f, flDt, 200.0f);
    lightSpeech = flDt <= 0.0f ? (float)syncSpeech : anim_ramp(lightSpeech, syncSpeech ? 1.0f : 0.0f, flDt, 180.0f);
    if (lightStyle < 1.0f) drawSheetLight(a * (1.0f - lightStyle));
    if (lightStyle > 0.0f) drawStyleLight(a * lightStyle);
    if (lightSpeech > 0.0f) drawSpeechLight(a * lightSpeech);
    return;
  }
  if (!pageStyle && !pageMix && !syncSpeech) { drawSheet16(a); return; }
  if (mode) h = pageStyle || focusLang > 0 ? 850 : 152 + nGroups*FX_LINE;
  else h = pageMix ? 340 : fmaxf(260,152+nAudio*FX_LINE);
  if (h > (mode ? 850 : 720)) h = mode ? 850 : 720;
  y = 1024 - h;
  gfx_color((GfxRect){0,0,NV_SCREEN_W,NV_SCREEN_H},0,0,0,0,.58f*a);
  gfx_color((GfxRect){FX_X,y,FX_W,h},.06f,.02f,.02f,.02f,.96f*a);
  const char *title_text = mode ? pageStyle ? i18n("SUBTITLE STYLE") : i18n("SUBTITLES")
                           : pageMix ? i18n("MIXING") : i18n("AUDIO");
  const char *action = mode ? pageStyle ? i18n("Subtitles") : i18n("Settings")
                         : pageMix ? i18n("Audio") : i18n("Settings");
  txt_draw_alpha(txt_line(TXT_PG_LABEL,title_text,172,172,172,255),
                    contentX+20,y+42,a);
  GfxRect bot = { FX_X+FX_W-210, y+27, 174, 52 };
  { float fr,fg,fb, f = reveal_focus(&headFocus, focusHeader != 0, SDL_GetTicks());
    TxtLine bt = txt_line(TXT_PG_LABEL,action,242,242,242,255);
    colorFocusTrack(&fr,&fg,&fb);
    gfx_color(bot,.3f,.12f,.12f,.12f,.70f*a);
    gfx_ring(bot,.3f,2,.7f,.7f,.7f,.28f*a*(1.f-f));
    if (f > 0.0f) {
      gfx_color(bot,.3f,fr,fg,fb,f*a);
      gfx_ring(bot,.3f,2,fr,fg,fb,f*a);
    }
    txt_draw_ink(TXT_PG_LABEL,action,0,242,settings_ink_focus(),f,
                 bot.x+(bot.w-bt.w)*.5f,bot.y+(bot.h-bt.h)*.5f,a); }
  gfx_color((GfxRect){contentX+8,y+96,contentW-16,1},0,1,1,1,.18f*a);
  float start = y+116, end_pos = y+h-28;
  if (pageMix) {
    linePanel(contentX,start,contentW,i18n("Audio amplification"),
                i18n("Unavailable on this device"),0,0,1,-1,a);
    linePanel(contentX,start+FX_LINE,contentW,
                i18n("Save amplification: Off"),
                i18n("Audio mixing is unavailable in the native player"),0,0,1,-1,a);
    return;
  }
  if (pageStyle) {
    int vis = (int)((end_pos-start)/FX_LINE);
    if (vis < 1) vis = 1;
    visible_ones = vis; column = FX_COL_STYLE; adjustScroll();
    gfx_crop(contentX,start,contentW,end_pos-start);
    for (int i = scroll[FX_COL_STYLE]; i < FX_N_STYLE && i < scroll[FX_COL_STYLE]+vis; i++) {
      lineStyle(contentX,start+(i-scroll[FX_COL_STYLE])*FX_LINE,
                  contentW,i,!focusHeader && focus[FX_COL_STYLE]==i,a);
    }
    gfx_no_crop();
    if (syncSpeech) {
      GfxRect box = { 340, 165, 1240, 750 };
      gfx_color((GfxRect){0,0,NV_SCREEN_W,NV_SCREEN_H},0,0,0,0,.82f*a);
      gfx_color(box,.04f,.055f,.055f,.065f,a);
      txt_draw_alpha(txt_line(TXT_TITLE3,i18n("Sync by speech"),255,255,255,255),
                        box.x+56,box.y+42,a);
      if (!syncCaptured) {
        const char *notice = syncNotice
          ? i18n("No lines available. Choose a subtitle rendered by the app.")
          : i18n("Press OK when the line starts and pick the matching line.");
        txt_block(TXT_BODY,notice,205,205,210,box.x+56,box.y+180,
                  box.w-112,42,a,3);
      } else {
        txt_draw_alpha(txt_line(TXT_BODY,i18n("Select the line you heard:"),205,205,210,255),
                          box.x+56,box.y+122,a);
        char counter[48];
        snprintf(counter,sizeof counter,"%d / %d",syncStart+syncFocus+1,syncTotal);
        TxtLine cont = txt_line(TXT_PG_LABEL,counter,180,180,185,255);
        txt_draw_alpha(cont,box.x+box.w-56-cont.w,box.y+122,a);
        for (int i = 0; i < syncN; i++) {
          GfxRect line = {box.x+48,box.y+192+i*69,box.w-96,62};
          if (i == syncFocus) {
            float fr,fg,fb; colorFocusTrack(&fr,&fg,&fb);
            gfx_color(line,.08f,fr,fg,fb,a);
          }
          char rot[890];
          int min = (int)syncCues[i].start / 60;
          double sec = syncCues[i].start - min*60;
          snprintf(rot,sizeof rot,"%02d:%05.2f  %s",min,sec,syncCues[i].text);
          for (char *p = rot; *p; p++) if (*p == '\n' || *p == '\r') *p = ' ';
          txt_draw_alpha(txt_line_cut(TXT_BODY,rot,235,235,240,255,line.w-32),
                            line.x+16,line.y+10,a);
        }
      }
      txt_draw_alpha(txt_line(TXT_PG_END,
                        syncNotice == 3
                          ? i18n("Lines don't match or the initial offset is over 3 min. Try another line.")
                          : i18n("↑↓ lines · ←→ skip 7 · OK confirm · Back cancel"),
                        syncNotice == 3 ? 230 : 165,
                        syncNotice == 3 ? 170 : 165,
                        syncNotice == 3 ? 120 : 170,255),
                        box.x+56,box.y+box.h-52,a);
    }
    return;
  }
}
